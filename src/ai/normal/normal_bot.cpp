#include "normal/normal_bot.hpp"

#include <algorithm>
#include <cstdio>
#include <optional>
#include <string>
#include <utility>
#include <variant>

#include "analysis/odds.hpp"
#include "core/engine/engine.hpp"
#include "core/state/transports.hpp"
#include "fallback.hpp"
#include "normal/action_picks.hpp"
#include "normal/card_picks.hpp"
#include "normal/charge.hpp"
#include "normal/defaults.hpp"
#include "normal/defense.hpp"
#include "normal/doctrines.hpp"
#include "normal/fight.hpp"
#include "normal/flying.hpp"
#include "normal/movement.hpp"
#include "normal/reserves.hpp"
#include "normal/rule_answers.hpp"
#include "normal/rule_chooser.hpp"
#include "normal/orders.hpp"
#include "normal/rule_positions.hpp"
#include "normal/shooting.hpp"
#include "normal/stratagems.hpp"
#include "normal/target_marker.hpp"
#include "normal/transports.hpp"
#include "unit_style.hpp"

namespace wh40k::ai {

namespace {

using core::GameAction;
using core::GameState;

PolicyResult single(GameAction a, std::string reason) { return PolicyResult{std::move(a), std::move(reason), {}}; }

bool is_fight_move(const GameState& gs) {
    return gs.flow.move &&
           (gs.flow.move->type == core::MoveType::PileIn || gs.flow.move->type == core::MoveType::Consolidation);
}

// One decision's odds: the bot keeps no state between decisions but its plan memo.
analysis::OddsCache odds_cache(const GameState& gs, const normal::MoveWeights& weights) {
    analysis::OddsCache cache;
    cache.set_records(analysis::records_view(gs, weights.army_rule_odds));  // M154 (D-156): null without records
    cache.set_reads({weights.attack_facts > 0.0, weights.target_marker > 0.0});  // M211 (D-241)
    return cache;
}

// M91 (D-092): the Shoot decision's terrain (its sight, shared by the aim, the plan and the hold-fire score).
std::optional<normal::ShootTerrain> shoot_terrain(const GameState& gs, const normal::MoveWeights& weights) {
    if (!normal::cover_on(gs, weights)) return std::nullopt;
    return normal::ShootTerrain{std::make_shared<analysis::TerrainSight>(gs), weights};
}

// The best shot at the Shoot decision (nullopt: none worth making). M87 (D-086): with the objective part of the aim,
// under a mission.
std::optional<normal::ShootingChoice> best_shot(analysis::OddsCache& cache, const GameState& gs,
                                                const std::vector<GameAction>& legal, const normal::MoveWeights& weights,
                                                const normal::ShootTerrain* terrain,
                                                std::vector<core::UnitId>* held = nullptr) {
    const double fire = normal::objectives_on(gs, weights) ? weights.objective_fire : 0.0;
    return normal::choose_shooting(cache, gs, legal, fire, terrain, held, weights.deadly_demise,
                                   normal::kill_cards_weight(weights));
}

// The bot's own answer, or nullopt for the defaults'.
std::optional<PolicyResult> normal_answer(const GameState& gs, core::Side side, const std::vector<GameAction>& legal,
                                          std::uint64_t seed, const normal::MoveWeights& weights) {
    using namespace core;
    analysis::OddsCache cache = odds_cache(gs, weights);
    const DecisionKind& kind = gs.pending->kind;
    if (auto o = normal::decide_orders(gs, side, legal, weights)) return o;  // M202 (D-232): Orders
    // M211 (D-241): a target marker's rule used, and its marker placed, where next turn's missile is worth most.
    if (weights.target_marker > 0.0) {
        if (auto m = normal::decide_target_marker(cache, gs, side, legal)) return m;
    }
    // M95 (D-096): a reaction window, only with a stratagem key on (otherwise the session declines it).
    if (std::holds_alternative<decision::UseStratagems>(kind)) {
        // M182b (D-202): a Combat Doctrine's use (normal/doctrines.hpp) with the rule_answers key on; the window opens
        // again once the rule is resolved, with what it still offers.
        if (weights.rule_answers > 0.0) {
            if (auto r = normal::decide_doctrines(gs, side, legal, weights)) return r;
        }
        return normal::decide_stratagems(cache, gs, side, weights, seed);
    }
    if (const auto* snap = std::get_if<decision::SnapShoot>(&kind)) {
        // M96 (D-097): 15.08 Fire Overwatch's snap shot, at the one target worth the most (15.09).
        if (const auto c = normal::plan_snap_shooting(cache, gs, snap->unit)) {
            return single(action::Shoot{c->unit, c->type, c->shots}, "Snap shooting (15.09): " + normal::describe_shooting(gs, *c));
        }
        return std::nullopt;  // the fallback's one-target snap shot
    }
    if (std::holds_alternative<decision::SelectModelAndEnemy>(kind)) {
        // M97 (D-099): 15.05 / 15.06's selection: the enemy unit (Explosives) or the pair (Crushing Impact) worth the most.
        if (const auto pick = normal::best_effect_pair(gs, weights.army_rule_odds)) return single(pick->action, pick->why);
        return std::nullopt;  // the fallback's first legal pair
    }
    if (std::holds_alternative<decision::RemoveOperationMarker>(kind) && normal::mission_actions_on(gs, weights)) {
        if (auto r = normal::decide_remove_marker(gs, side, legal)) return r;  // D-293
    }
    if (std::holds_alternative<decision::Shoot>(kind)) {
        const std::optional<normal::ShootTerrain> terrain = shoot_terrain(gs, weights);
        // D-293 (mission_actions): the mission's actions first (16.01: a unit that has shot can't start one).
        if (auto r = normal::decide_mission_action(cache, gs, side, legal, seed, weights, terrain ? &*terrain : nullptr)) return r;
        // M97 (D-099): 15.05 Explosives first (its unit can still shoot afterwards, and can't use it once it has shot).
        if (weights.explosives > 0.0) {
            if (const auto pick = normal::best_explosives(gs, legal, weights.army_rule_odds); pick && pick->value >= normal::kExplosivesMinShare) {
                return single(pick->action, pick->why);
            }
        }
        std::vector<UnitId> held;
        if (const auto c = best_shot(cache, gs, legal, weights, terrain ? &*terrain : nullptr, &held)) {
            return single(action::Shoot{c->unit, c->type, c->shots}, normal::describe_shooting(gs, *c));
        }
        // M211 (D-241): no shot worth making: a unit selected to shoot with no weapon for its target marker (D-240).
        if (weights.target_marker > 0.0) {
            if (auto m = normal::marker_shoot(cache, gs, legal)) return m;
        }
        if (!held.empty()) {
            std::string names;
            for (const UnitId id : held) names += (names.empty() ? "" : ", ") + client::unit_display_name(gs, id);
            return single(action::EndShootStep{}, "End shooting: " + names + " hold fire to stay hidden (13.09, M91)");
        }
        return single(action::EndShootStep{}, "End shooting: no shot is worth anything");
    }
    if (std::holds_alternative<decision::SelectAttackBatch>(kind)) {
        const std::size_t b = normal::choose_attack_batch(cache, gs, legal);
        return single(action::SelectAttackBatch{b}, "Resolve attack batch " + std::to_string(b) +
                                                        " next: the order with the most expected damage (04.03)");
    }
    if (std::holds_alternative<decision::RetargetAttacks>(kind)) {
        // 04.03.03 (M92, D-093): the new target with the most expected damage.
        double value = 0.0;
        action::RetargetAttacks r = normal::choose_retarget(cache, gs, legal, &value);
        char buf[96];
        std::snprintf(buf, sizeof buf, " (expected value %.2f, 04.03.03)", value);
        if (r.retargets.empty()) return single(std::move(r), "Select no new targets: none is worth anything (04.03.03)");
        return single(std::move(r), "New targets for the weapons whose target is gone" + std::string(buf));
    }
    if (std::holds_alternative<decision::DeclareAllocationOrder>(kind)) {
        if (auto o = normal::allocation_order(cache, gs, legal)) {
            return single(*o, "Allocation order: the least valuable models first (05.03)");
        }
        return std::nullopt;
    }
    if (std::holds_alternative<decision::OrderCasualties>(kind)) {
        if (auto o = normal::casualty_order(cache, gs)) {
            const auto& d = std::get<decision::OrderCasualties>(kind);
            return single(action::OrderCasualties{d.target, o->priority}, o->reason);
        }
        return std::nullopt;
    }
    if (const auto* d = std::get_if<decision::RestoreCoherency>(&kind)) {
        std::string why;
        if (auto m = normal::coherency_removal(cache, gs, d->unit, &why)) {
            return single(action::RemoveModelForCoherency{d->unit, *m}, why);
        }
        return std::nullopt;
    }
    if (std::holds_alternative<decision::SelectUnitToFight>(kind) || std::holds_alternative<decision::ForcedFight>(kind)) {
        return normal::decide_fight_selection(cache, gs, side, legal, seed, weights);
    }
    if (const auto* d = std::get_if<decision::DeclareMeleeAttacks>(&kind)) {
        // M102 (D-104): the bot rolls its random-A melee weapons first (the engine's offer), then plans with the A.
        for (const GameAction& a : legal) {
            if (std::holds_alternative<action::SelectRandomAttackWeapons>(a)) {
                return single(a, "Roll the random A of the melee weapons first, before selecting targets (04.02, D-104)");
            }
        }
        return normal::decide_melee(cache, gs, d->unit);
    }
    if (std::holds_alternative<decision::PileIn>(kind)) return normal::decide_pile_in(cache, gs, side, legal, seed, weights);
    if (std::holds_alternative<decision::OverrunPileIn>(kind)) {
        return normal::decide_overrun_pile_in(cache, gs, side, legal, seed, weights);
    }
    if (std::holds_alternative<decision::Consolidate>(kind)) {
        return normal::decide_consolidation(cache, gs, side, legal, seed, weights);
    }
    if (std::holds_alternative<decision::MoveModels>(kind) && is_fight_move(gs)) {
        return normal::continue_fight_move(gs, side, seed);
    }
    // M42: charges (11.02, 11.04).
    if (std::holds_alternative<decision::Charge>(kind)) return normal::decide_charge(cache, gs, side, legal, seed, weights);
    if (std::holds_alternative<decision::SelectChargeTargets>(kind)) {
        return normal::decide_charge_targets(cache, gs, side, legal, seed, weights);
    }
    if (std::holds_alternative<decision::MoveModels>(kind) && gs.flow.move &&
        gs.flow.move->type == MoveType::Charge) {
        return normal::continue_charge_move(gs, side, seed);
    }
    // M43: the Movement phase (09.02-09.07): the move type and the whole planned move, and the MoveModels of
    // Normal, Advance and Fall-back moves (replanned from the move's start).
    if (std::holds_alternative<decision::MoveUnits>(kind)) {
        // M110 (D-112): the units on the battlefield move first; then each unit in strategic reserves arrives
        // (normal/reserves.hpp). Without reserves `board` is `legal`, so nothing changes.
        std::vector<GameAction> board;
        for (const GameAction& a : legal) {
            if (const auto* m = std::get_if<action::StartMove>(&a); m != nullptr && gs.find_unit(m->unit) != nullptr) {
                board.push_back(a);
            }
        }
        if (board.size() == legal.size()) return normal::decide_move_units(cache, gs, side, legal, seed, nullptr, nullptr, weights);
        if (!board.empty()) return normal::decide_move_units(cache, gs, side, board, seed, nullptr, nullptr, weights);
        // M111 (D-113): then the units in strategic reserves arrive, and last the embarked units disembark or stay (so
        // after their TRANSPORT's own move). Without embarked units `arrivals` is `legal`, so nothing changes.
        std::vector<GameAction> arrivals;
        std::vector<GameAction> aboard;
        for (const GameAction& a : legal) {
            UnitId unit{};
            if (const auto* m = std::get_if<action::StartMove>(&a)) unit = m->unit;
            if (const auto* d = std::get_if<action::DeployUnit>(&a)) unit = d->unit;
            if (const auto* d = std::get_if<action::StartDisembark>(&a)) unit = d->unit;
            (find_embarked(gs, unit) != nullptr ? aboard : arrivals).push_back(a);
        }
        if (!arrivals.empty()) return normal::decide_arrival(cache, gs, side, arrivals, seed, weights);
        std::optional<PolicyResult> out = normal::decide_disembark(gs, aboard, weights);
        if (weights.rule_answers > 0.0) {  // M182b (D-202): app 18.06's Assault Disembark in place of a Rapid one
            if (auto assault = normal::assault_disembark(gs, aboard, out)) return assault;
        }
        return out;
    }
    // M113 (D-115): 21.03's declaration and 21.02's surge move (normal/flying.hpp); a surge move's models by the auto move.
    if (std::holds_alternative<decision::TakeToTheSkies>(kind)) return normal::decide_take_to_the_skies(gs, legal);
    if (std::holds_alternative<decision::GainMobile>(kind)) return normal::decide_gain_mobile(gs, legal);  // M115
    if (std::holds_alternative<decision::SurgeMove>(kind)) {
        std::optional<PolicyResult> surge = normal::decide_surge_move(gs, legal, weights);
        // M182b (D-202): a surge move it makes goes to the closest objective instead (D-189's MV1) where that pays.
        if (weights.rule_answers > 0.0 && surge && std::holds_alternative<action::StartSurgeMove>(surge->action)) {
            if (auto instead = normal::surge_objective_instead(gs, legal, weights)) return instead;
        }
        return surge;
    }
    if (weights.rule_answers > 0.0 && std::holds_alternative<decision::MoveModels>(kind)) {
        if (auto r = normal::continue_objective_surge(gs, side, seed)) return r;  // M182b (D-202): no surge target
    }
    if (std::holds_alternative<decision::MoveModels>(kind) && gs.flow.move && gs.flow.move->type == MoveType::Surge) {
        return normal::continue_charge_move(gs, side, seed);
    }
    // M111 (D-113): 18.02, 18.04 and 18.05's decisions.
    if (std::holds_alternative<decision::Embark>(kind)) return normal::decide_embark(gs, legal, weights);
    if (std::holds_alternative<decision::DisembarkSetUp>(kind) || std::holds_alternative<decision::EmergencyDisembark>(kind)) {
        return normal::decide_disembark_set_up(gs, legal);
    }
    if (std::holds_alternative<decision::DisembarkedMove>(kind)) return normal::decide_disembarked_move(legal);
    if (std::holds_alternative<decision::IngressMove>(kind)) {
        return normal::decide_arrival(cache, gs, side, legal, seed, weights);  // M110 (D-112): 15.07's ingress move
    }
    if (std::holds_alternative<decision::MoveModels>(kind) && gs.flow.move &&
        (gs.flow.move->type == MoveType::Normal || gs.flow.move->type == MoveType::Advance ||
         gs.flow.move->type == MoveType::FallBack || gs.flow.move->type == MoveType::Scout)) {
        return normal::continue_unit_move(cache, gs, side, weights);
    }
    // M106 (D-108): the Resolve Pre-battle Abilities step: a scout move (24.32) or none.
    if (std::holds_alternative<decision::PreBattleAbilities>(kind)) {
        return normal::decide_pre_battle(cache, gs, side, legal, seed, weights);
    }
    // D-182: a mission card's selection by the scoring forecast of each answer.
    if (std::holds_alternative<decision::SelectCardItems>(kind) && weights.card_picks > 0.0) {
        return normal::decide_card_items(gs, side, legal, seed, cache.records());
    }
    // M182b (D-202): batch 4.3's answers (normal/rule_answers.hpp), with the rule_answers key on: a rule's shooting made
    // normal beside snap, a token set up anywhere, a choice of an objective or a terrain feature (the chooser still
    // weighs a choice against it with its rule_choices key on, normal_policy).
    if (weights.rule_answers > 0.0) {
        if (std::holds_alternative<decision::RuleShoot>(kind)) {
            if (auto r = normal::decide_rule_shoot(gs, side, legal)) return r;
        }
        if (std::holds_alternative<decision::PlaceMarker>(kind)) {
            if (auto r = normal::decide_anywhere_marker(gs, side, legal, weights)) return r;
        }
        if (std::holds_alternative<decision::ChooseRuleOption>(kind)) {
            if (auto r = normal::decide_rule_option(gs, side, legal, weights)) return r;
        }
        // M182b (D-202): a Combat Doctrine's choice, and a selection a doctrine step makes doctrines active for.
        if (std::holds_alternative<decision::ChooseRuleOption>(kind) || std::holds_alternative<decision::SelectRuleTargets>(kind)) {
            if (auto r = normal::decide_doctrines(gs, side, legal, weights)) return r;
        }
    }
    // M169 (D-176): a rule's set-up and marker (normal/rule_positions.hpp), with the rule_positions key on.
    if (weights.rule_positions > 0.0) {
        if (std::holds_alternative<decision::SetUpByRule>(kind)) {
            if (auto r = normal::decide_rule_set_up(cache, gs, side, legal, seed, weights)) return r;
        }
        if (std::holds_alternative<decision::PlaceMarker>(kind)) {
            if (auto r = normal::decide_place_marker(gs, side, legal)) return r;
        }
    }
    // M154 (D-156): a model a rule returns (app 01.02.03: Endless Swarm, D-151) is set up where first listed, as the
    // chooser's playouts did when they valued the use; with the keys off the first listed answer (StopReturningModels
    // where the return is "up to"), as M149.
    if (std::holds_alternative<decision::ReturnModel>(kind) && (weights.rule_uses > 0.0 || weights.faction_stratagems > 0.0)) {
        for (const GameAction& a : legal) {
            if (std::holds_alternative<action::ReturnModel>(a) && !is_template(a)) {
                return single(a, "returns the model where first listed (D-156)");
            }
        }
    }
    return std::nullopt;
}

}  // namespace

PolicyResult normal_policy(const GameState& gs, core::Side side, const std::vector<GameAction>& legal,
                           std::uint64_t seed, const normal::MoveWeights& given) {
    const normal::MoveWeights weights = normal::mission_weights(gs, given);  // D-293
    std::optional<PolicyResult> r = normal_answer(gs, side, legal, seed, weights);
    if (!r) r = normal::default_answer(gs, side, legal, seed);
    // M168b (D-175): a rule's set-up, marker and shooting (positional, not weighed): the defaults' answer where the
    // engine takes it, else the one the chooser's playouts take (fallback.hpp's preferred_answer: the engine's proposal;
    // every weapon at the rule's one target), never the fallback's (the Shooting phase's plan can aim a rule's shooting
    // at another unit).
    const core::DecisionKind& kind = gs.pending->kind;
    if ((std::holds_alternative<core::decision::SetUpByRule>(kind) || std::holds_alternative<core::decision::PlaceMarker>(kind) ||
         std::holds_alternative<core::decision::RuleShoot>(kind)) &&
        (core::is_template(r->action) || !core::validate_action(gs, side, r->action).ok())) {
        if (auto a = preferred_answer(gs, legal)) r = PolicyResult{std::move(*a), "the rule's answer (D-175)", {}};
    }
    // M166 (D-172): the policy reads a window's offers (window_info); a use of one that isn't among the bot's answers
    // (`legal`, without the uses Bot::decide keeps from it) is taken with a 15.01.01 cost change where that key is on
    // and the use is listed with one (the same effect for the CP the side has: an opponent's increase, M161), and is
    // otherwise declined (the window's first answer). The chooser then weighs the records' answers against that.
    if (const auto* u = std::get_if<core::action::UseStratagem>(&r->action);
        u != nullptr && std::holds_alternative<core::decision::UseStratagems>(gs.pending->kind) &&
        std::find(legal.begin(), legal.end(), r->action) == legal.end() && !legal.empty()) {
        std::optional<GameAction> twin;
        for (const GameAction& a : legal) {
            const auto* d = std::get_if<core::action::UseStratagem>(&a);
            if (u->discount || d == nullptr || !d->discount) continue;
            core::action::UseStratagem plain = *d;
            plain.discount.reset();
            if (plain == *u) {
                twin = a;
                break;
            }
        }
        if (twin) {
            r = PolicyResult{std::move(*twin), r->reason + " (with a cost change, 15.01.01; D-172)", {}};
        } else {
            r = PolicyResult{legal.front(), r->reason + ": declined, not an answer of the bot's (D-172)", {}};
        }
    }
    // M154 (D-156): the chooser weighs the army rules' answers the decision offers (none without records in play, so a
    // game without army rules never gets here) against the policy's own, by simulating each.
    // M182b (D-202): with the rule_answers key on, the chooser doesn't weigh a Combat Doctrine's answers (its playouts make
    // no moves or charges, so a doctrine shows them nothing and its once-per-battle use would go by noise): a doctrine's
    // answer (normal/doctrines.hpp) stands, and a window's other answers are weighed without its doctrine uses (declined:
    // kept for a turn they help).
    std::optional<std::vector<GameAction>> weighed;
    if (weights.rule_answers > 0.0) {
        if (normal::is_doctrine_answer(gs, r->action)) return std::move(*r);
        weighed = normal::without_doctrine_uses(gs, legal);
    }
    // M211 (D-241): nor a target marker's use: the playouts end before its missile is fired.
    if (weights.target_marker > 0.0) {
        if (normal::is_target_marker_answer(gs, r->action)) return std::move(*r);
        if (auto rest = normal::without_target_marker_uses(gs, weighed ? *weighed : legal)) weighed = std::move(rest);
    }
    // M212 (D-242): nor the use of a rule that issues Orders at no cost: the window opens again after it, and weighing its
    // other rules before each OFFICER's took minutes of a large army's Command phase.
    if (weights.orders > 0.0 && normal::is_free_orders_answer(gs, r->action)) return std::move(*r);
    const std::vector<GameAction>& answers = weighed ? *weighed : legal;
    if (normal::chooser_applies(gs, answers, weights)) {
        // M211 (D-241): a stratagem that unlocks targets (D-240) is weighed with the shot it unlocks.
        const auto plan = [&](const core::GameState& after) -> std::optional<core::action::Shoot> {
            analysis::OddsCache cache = odds_cache(after, weights);
            const std::optional<normal::ShootTerrain> terrain = shoot_terrain(after, weights);
            const auto c = best_shot(cache, after, core::legal_actions(after, side), weights, terrain ? &*terrain : nullptr);
            if (!c) return std::nullopt;
            return core::action::Shoot{c->unit, c->type, c->shots};
        };
        const std::vector<normal::RuleLine> lines = normal::unlocked_lines(gs, side, answers, seed, weights, plan);
        if (auto c = normal::choose_rule_answer(gs, side, answers, r->action, seed, weights, lines)) {
            return PolicyResult{std::move(c->action), std::move(c->reason), {}};
        }
    }
    return std::move(*r);
}

}  // namespace wh40k::ai
