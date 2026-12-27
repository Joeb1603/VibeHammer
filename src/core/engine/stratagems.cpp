// D-096 (M95): reaction windows (01.03.02 Rules Sequencing, app-only) and the stratagems used in them (15): spending
// CP (15.01), Command Re-roll (15.02, just after a roll) and Insane Bravery (15.04, just before a battle-shock roll).
// D-097 (M96): windows that follow no roll: at the end of the opponent's Movement phase (15.08 Fire Overwatch) and
// Charge phase (15.11 Heroic Intervention), and just after an enemy unit has fought (15.12 Counteroffensive).
// D-099 (M97): 15.05 Explosives is used at the Shoot decision (no window) and 15.06 Crushing Impact in a window just
// after a friendly unit ends a charge move; both start an effect (effects.cpp) once their CP are paid.
//
// Every roll point rolls its dice, emits its event (as in M94), then calls after_roll: a window opens there if a side
// can use a stratagem (the roll waits in FlowState::window), otherwise the roll is applied at once. Closing the window
// applies the roll (apply_roll), with the dice as they stand after any re-roll. Declining changes nothing, so a game in
// which every window is declined is exactly the M94 game (the closure, D-096 part 6). The windows that follow no roll
// open with open_window and change nothing either when declined.

#include <algorithm>
#include <array>
#include <stdexcept>
#include <string>
#include <utility>
#include <variant>

#include "core/engine/engine.hpp"
#include "core/engine/internal.hpp"
#include "core/geometry/distance.hpp"
#include "core/model/keywords.hpp"
#include "core/rules/charge.hpp"
#include "core/rules/fight.hpp"
#include "core/rules/record_effects.hpp"
#include "core/rules/record_stratagems.hpp"
#include "core/rules/shooting.hpp"
#include "core/rules/stratagem_effects.hpp"
#include "core/rules/stratagem_targets.hpp"
#include "core/state/mission_pack.hpp"
#include "core/state/deployment.hpp"
#include "core/state/queries.hpp"
#include "core/state/reserves.hpp"
#include "core/state/transports.hpp"

namespace wh40k::core {

namespace detail {

namespace {

constexpr const auto& kStratagems = kAllStratagems;  // D-114 (M112): every stratagem, in enum order

template <typename T>
bool contains(const std::vector<T>& v, const T& x) {
    return std::find(v.begin(), v.end(), x) != v.end();
}

StratagemWindow& window_of(GameState& state) {
    if (!state.flow.window) throw std::logic_error("D-096: no window is open");
    return *state.flow.window;
}

const StratagemWindow& window_of(const GameState& state) {
    if (!state.flow.window) throw std::logic_error("D-096: no window is open");
    return *state.flow.window;
}

// D-007's test (as advance.cpp's): a side with no models on the battlefield has lost. M110 (D-112): not while it has a
// unit in strategic reserves. D-271: never in a mission-pack game, whose battle goes on to its end (D-128).
bool side_has_models(const GameState& state, Side side) {
    if (is_mission_pack(state)) return true;
    return std::any_of(state.units.begin(), state.units.end(),
                       [side](const Unit& u) { return u.side == side && !is_destroyed(u); }) ||
           std::any_of(state.reserves.begin(), state.reserves.end(), [side](const Unit& u) { return u.side == side; });
}

bool is_roll_window(const StratagemWindow& w) {
    return w.timing == WindowTiming::AfterRoll || w.timing == WindowTiming::BeforeRoll;
}

bool is_roll_stratagem(Stratagem s) { return s == Stratagem::CommandReroll || s == Stratagem::InsaneBravery; }

RollKind roll_of(const StratagemWindow& w) {
    if (!w.roll) throw std::logic_error("D-097: this window follows no roll");
    return *w.roll;
}

UnitId unit_of(const StratagemWindow& w) {
    if (!w.unit) throw std::logic_error("D-097: this window is for no unit");
    return *w.unit;
}

// D-097: the modes a stratagem is used in (Heroic Intervention's two), or the one "no mode".
std::vector<std::optional<StratagemMode>> modes_of(Stratagem s) {
    if (has_modes(s)) return {StratagemMode::LeapToDefend, StratagemMode::IntoTheFray};
    return {std::nullopt};
}

std::string named(Stratagem s, std::optional<StratagemMode> mode) {
    std::string name(stratagem_name(s));
    if (mode) name += " (" + std::string(stratagem_mode_name(*mode)) + ")";
    return name;
}

// M174b (D-189, ST1): a record that bars `unit` from being targeted with `s` ("cannot be targeted by controlling player
// stratagems", "cannot be targeted with the X stratagem").
std::optional<std::string> no_stratagems_problem(const GameState& state, const Unit& unit, Stratagem s) {
    if (!records_in_play(state)) return std::nullopt;
    const std::optional<std::uint32_t> ri = record_no_stratagems(state, unit, s);
    if (!ri) return std::nullopt;
    return "15.01 (D-189): " + record_name(state, *ri) + ": " + unit_label(unit.id) + " can't be targeted with " +
           std::string(stratagem_label(state, s));
}

// 15.02 / 01.05.02: the dice a pick of die `die` re-rolls, as [first, last): a charge roll in full; a characteristic
// roll made by adding several dice together (a random A or D) whole; any other die alone.
std::pair<std::size_t, std::size_t> reroll_group(const GameState& state, const StratagemWindow& w, std::size_t die) {
    switch (roll_of(w)) {
        case RollKind::Charge:
        case RollKind::Damage:  // one attack's D (D-069): its dice are added together
        case RollKind::BattleShock:  // M147 (D-149): 2D6 or 3D6 added together (a record's re-roll)
            return {0, w.faces.size()};
        case RollKind::RandomAttacks: {
            // One roll per selection (D-069), each its expression's dice, in order; M102 (D-104): then its random
            // [RAPID FIRE] X, a roll of its own.
            const AttackBatch& batch = state.flow.attack.value().batches.at(w.batch);
            std::size_t first = 0;
            for (const RandomAttackDice& r : batch.random_attacks) {
                for (const DiceExpr* e : {&r.attacks, r.rapid_fire ? &*r.rapid_fire : nullptr}) {
                    if (e == nullptr || e->num_dice == 0) continue;
                    const std::size_t last = first + static_cast<std::size_t>(e->num_dice);
                    if (die < last) return {first, last};
                    first = last;
                }
            }
            return {die, die + 1};
        }
        case RollKind::MeleeAttacks: {
            // M102 (D-104): one roll per selected weapon, each its expression's dice, in order.
            std::size_t first = 0;
            for (const MeleeRandomAttacks& e : state.flow.fight.value().random_attacks) {
                const std::size_t last = first + static_cast<std::size_t>(e.attacks.num_dice);
                if (die < last) return {first, last};
                first = last;
            }
            return {die, die + 1};
        }
        default:
            return {die, die + 1};
    }
}

// The dice a player can pick for Command Re-roll: the first die of each roll none of whose dice has been re-rolled.
// M147 (D-149): nor set to a value by a record (01.05.08; own decision).
std::vector<std::size_t> pickable_dice(const GameState& state, const StratagemWindow& w) {
    std::vector<std::size_t> out;
    std::size_t i = 0;
    while (i < w.faces.size()) {
        const auto [first, last] = reroll_group(state, w, i);
        bool fresh = true;
        for (std::size_t k = first; k < last; ++k) fresh = fresh && !contains(w.rerolled, k) && !contains(w.set_dice, k);
        if (fresh) out.push_back(first);
        i = std::max(last, i + 1);
    }
    return out;
}

// Each stratagem's WHEN, as its refusal.
std::string when_text(Stratagem s) {
    switch (s) {
        case Stratagem::CommandReroll:
            return "15.02: Command Re-roll is used just after an advance, charge, damage, hazard, hit, save or wound "
                   "roll, or a roll for the number of attacks";
        case Stratagem::InsaneBravery:
            return "15.04: Insane Bravery is used in the Battle-shock step of your Command phase, just before a "
                   "battle-shock roll";
        case Stratagem::FireOverwatch:
            return "15.08: Fire Overwatch is used at the end of your opponent's Movement phase";
        case Stratagem::HeroicIntervention:
            return "15.11: Heroic Intervention is used at the end of your opponent's Charge phase";
        case Stratagem::Counteroffensive:
            return "15.12: Counteroffensive is used in the Fight step of your opponent's Fight phase, just after an "
                   "enemy unit has resolved its attacks";
        case Stratagem::Explosives:
            return "15.05: Explosives is used in your Shooting phase, when you select the next unit to shoot (10.02)";
        case Stratagem::CrushingImpact:
            return "15.06: Crushing Impact is used in your Charge phase, just after a friendly MONSTER/VEHICLE unit "
                   "ends a charge move";
        case Stratagem::RapidIngress:
            return "15.07: Rapid Ingress is used at the end of your opponent's Movement phase";
        case Stratagem::EpicChallenge:
            return "15.03: Epic Challenge is used in the Fight phase, just after a friendly CHARACTER unit is selected "
                   "to fight";
        case Stratagem::Smokescreen:
            return "15.10: Smokescreen is used at the start of your opponent's Shooting phase";
    }
    return "15.01: unknown stratagem";
}

// 10.07 (M101, D-103): the batch's hit rolls are an [INDIRECT FIRE] weapon's in indirect shooting, whose unmodified 1-5
// (or 1-3) fail. M207 (D-237): not a rule's shooting that needs an unmodified 6 by itself, whose hit rolls can be
// re-rolled (the selections of the batch say so).
bool indirect_hit_rolls(const AttackFlow& f, std::size_t batch) {
    const AttackBatch& b = f.batches[batch];
    if (!f.context.hits_on_sixes) return b.profile.unmodified_hit_fails_to > 1;
    return std::any_of(b.selections.begin(), b.selections.end(),
                       [&f](std::size_t i) { return f.selections[i].hit_fails_to > 1; });
}

// M95: a roll window's stratagems (15.02, 15.04), their target the window's unit. The reasons and their order are
// M95's (tests pin the first reason).
// M149 (D-151): `cost`: what this use costs (15.01.01's changes); absent: the stratagem's own.
// M180 (D-197): `regardless`: a 15.01.01 change lets this use ignore 15.01's once per phase (Cherub).
std::optional<std::string> roll_problem(const GameState& state, Side side, Stratagem s, const StratagemWindow& w,
                                        std::optional<int> cost = std::nullopt, bool regardless = false) {
    const std::string name(stratagem_name(s));
    const std::string rule(stratagem_rule(s));
    const std::size_t i = side_index(side);
    const StratagemRecord& rec = state.stratagems[i];
    const UnitId target = unit_of(w);
    // M111 (D-113): a unit embarked within a TRANSPORT is a unit of its army too (a disembark's hazard roll, a
    // battle-shock roll in its Command phase: app 01.02.04).
    const Unit* u = find_unit_anywhere(state, target);
    if (u == nullptr || u->side != side || is_destroyed(*u)) {
        return rule + ": " + name + " targets " + side_label(side) + "'s own unit (" + unit_label(target) + " is not)";
    }
    if (state.command_points[i] < cost.value_or(stratagem_cost(s))) {
        return "15.01: " + side_label(side) + " has " + std::to_string(state.command_points[i]) + " CP; " + name +
               " costs " + std::to_string(cost.value_or(stratagem_cost(s))) + "CP";
    }
    if (!regardless && contains(rec.used_this_phase, s)) {
        return "15.01: " + side_label(side) + " has already used " + name + " this phase";
    }
    if (once_per_battle(s) && contains(rec.used_this_battle, s)) {
        return rule + ": " + name + " can be used only once per battle, and " + side_label(side) + " has used it";
    }
    if (contains(rec.targeted_this_phase, target)) {
        return "15.01: " + unit_label(target) + " has already been targeted by a stratagem of " + side_label(side) +
               " this phase";
    }
    if (u->battle_shocked && !record_shocked_target(state, *u)) {  // M203 (D-233, ST3)
        return "01.07: " + unit_label(target) + " is battle-shocked, so its player can't target it with stratagems";
    }
    if (auto p = no_stratagems_problem(state, *u, s)) return p;  // M174b (D-189, ST1)
    switch (s) {
        case Stratagem::CommandReroll:
            // 15.02 WHEN: just after one of its rolls (never a battle-shock roll). D-115: nor a surge move's distance,
            // which 15.02 doesn't list (M168b, D-175: its window opens only for a record's re-roll).
            if (w.timing != WindowTiming::AfterRoll || roll_of(w) == RollKind::BattleShock || roll_of(w) == RollKind::Surge) {
                return when_text(s);
            }
            // 15.09 (D-097): snap shooting's hit rolls are never re-rolled.
            if (roll_of(w) == RollKind::Hit && state.flow.attack && state.flow.attack->context.snap_shooting) {
                return "15.09: you cannot re-roll hit rolls when snap shooting";
            }
            // 10.07 (M101, D-103): "You cannot re-roll hit rolls" of an [INDIRECT FIRE] weapon in indirect shooting.
            if (roll_of(w) == RollKind::Hit && state.flow.attack && w.batch < state.flow.attack->batches.size() &&
                indirect_hit_rolls(*state.flow.attack, w.batch)) {
                return "10.07: you cannot re-roll the hit rolls of an [INDIRECT FIRE] weapon in indirect shooting";
            }
            if (pickable_dice(state, w).empty()) {
                return "D-011: every die of this roll has already been re-rolled (a die is re-rolled only once)";
            }
            return std::nullopt;
        case Stratagem::InsaneBravery:
            // 15.04 WHEN: the Battle-shock step of your Command phase, just before a battle-shock roll.
            if (w.timing != WindowTiming::BeforeRoll || roll_of(w) != RollKind::BattleShock ||
                state.flow.stage != Stage::BattleShock || side != turn_side(state)) {
                return when_text(s);
            }
            return std::nullopt;
        default:
            return when_text(s);
    }
}

// D-097: the WHEN of the stratagems used at the windows that follow no roll (no unit needed).
std::optional<std::string> reaction_when(const GameState& state, Side side, Stratagem s, const StratagemWindow& w) {
    const bool opponents_turn = side != turn_side(state);
    switch (s) {
        case Stratagem::FireOverwatch:
        case Stratagem::RapidIngress:  // D-112 (M110): 15.07's WHEN is 15.08's
            if (w.timing == WindowTiming::EndOfPhase && state.flow.stage == Stage::EndOfMovementPhase && opponents_turn) {
                return std::nullopt;
            }
            break;
        case Stratagem::HeroicIntervention:
            if (w.timing == WindowTiming::EndOfPhase && state.flow.stage == Stage::EndOfChargePhase && opponents_turn) {
                return std::nullopt;
            }
            break;
        case Stratagem::Counteroffensive:
            if (w.timing == WindowTiming::AfterAttacks && state.flow.stage == Stage::Fight && opponents_turn && w.unit) {
                const Unit* fought = state.find_unit(*w.unit);
                if (fought != nullptr && fought->side != side) return std::nullopt;  // "an enemy unit"
            }
            break;
        case Stratagem::EpicChallenge:
            // D-114 (M112): the Fight phase of either turn (its Fight step, or the Consolidate step's forced fights,
            // 12.08), just after a friendly unit is selected to fight.
            if (w.timing == WindowTiming::AfterSelectedToFight && phase_of(state.flow.stage) == Phase::Fight && w.unit) {
                const Unit* selected = state.find_unit(*w.unit);
                if (selected != nullptr && selected->side == side) return std::nullopt;
            }
            break;
        case Stratagem::Smokescreen:
            // D-114: the start of your opponent's Shooting phase.
            if (w.timing == WindowTiming::StartOfPhase && state.flow.stage == Stage::StartOfShootingPhase &&
                opponents_turn) {
                return std::nullopt;
            }
            break;
        case Stratagem::CrushingImpact:
            // D-099: your Charge phase (its Charge step: a heroic charge comes in the opponent's), just after a
            // friendly unit ends a charge move.
            if (w.timing == WindowTiming::AfterChargeMove && state.flow.stage == Stage::Charge && !opponents_turn &&
                w.unit) {
                const Unit* charged = state.find_unit(*w.unit);
                if (charged != nullptr && charged->side == side) return std::nullopt;
            }
            break;
        default:
            break;
    }
    return when_text(s);
}

// D-097: 15.08 TARGET (one friendly unengaged unit, excluding TITANIC units) and what the user's ruling adds: it must be
// able to shoot using snap shooting at something (15.09: one visible eligible enemy unit within 24").
std::optional<std::string> fire_overwatch_problem(const GameState& state, const Unit& u) {
    const std::string who = unit_label(u.id);
    if (is_engaged(state, u)) return "15.08: Fire Overwatch targets an unengaged unit, and " + who + " is engaged";
    if (has_keyword(u, "TITANIC")) return "15.08: Fire Overwatch can't target a TITANIC unit (" + who + ")";
    if (auto p = unit_shoot_problem(state, u)) return p;
    if (!has_shot_option(state, u, ShootingType::Snap)) {
        return "15.09: " + who + " has no visible, eligible enemy unit within 24\" to snap shoot at (D-097)";
    }
    return std::nullopt;
}

// D-097: 15.11 TARGET (one friendly unengaged unit within 12" of one or more enemy units; a VEHICLE only if it is a
// CHARACTER/WALKER), 11.02's eligibility to declare a charge (FAQ Q71), and the user's ruling: the mode can select a
// charge target (Leap to Defend: an enemy unit that made a charge move this phase within 12"; Into the Fray: an enemy
// unit within 6").
std::optional<std::string> heroic_intervention_problem(const GameState& state, const Unit& u, StratagemMode mode) {
    const std::string who = unit_label(u.id);
    if (has_keyword(u, "VEHICLE") && !has_keyword(u, "CHARACTER") && !has_keyword(u, "WALKER")) {
        return "15.11: Heroic Intervention can select a VEHICLE unit only if it is a CHARACTER or WALKER unit (" + who +
               " is not)";
    }
    if (auto p = declare_charge_problem(state, u)) return p;  // 11.02: unengaged, within 12", ...
    const float reach = inches_to_mm(mode == StratagemMode::IntoTheFray ? 6.0f : 12.0f);
    for (const Unit& enemy : state.units) {
        if (enemy.side == u.side || is_destroyed(enemy)) continue;
        if (mode == StratagemMode::LeapToDefend && !enemy.turn_flags.made_charge_move) continue;
        if (const auto d = unit_distance(u, enemy); d && within(*d, reach)) return std::nullopt;
    }
    if (mode == StratagemMode::LeapToDefend) {
        return "15.11: Leap to Defend: no enemy unit that made a charge move this phase is within 12\" of " + who;
    }
    return "15.11: Into the Fray: no enemy unit is within 6\" of " + who;
}

// D-099 (M97): 15.06 TARGET (that MONSTER/VEHICLE unit: the window's) and what D-097's ruling adds: an enemy unit is
// engaged with it, and a model of it engaged with that unit (crushing_impact_pairs).
std::optional<std::string> crushing_impact_problem(const GameState& state, const Unit& u, const StratagemWindow& w) {
    const std::string who = unit_label(u.id);
    if (!w.unit || u.id != *w.unit) {
        return "15.06: Crushing Impact targets the unit that has just ended its charge move (" +
               (w.unit ? unit_label(*w.unit) : std::string("none")) + "), not " + who;
    }
    const bool monster_or_vehicle =
        std::any_of(u.models.begin(), u.models.end(), [&u](const Model& m) { return is_monster_or_vehicle(u, m); });
    if (!monster_or_vehicle) return "15.06: Crushing Impact targets a MONSTER/VEHICLE unit (" + who + " is not)";
    if (crushing_impact_pairs(state, u, true).empty()) {
        return "15.06: no model of " + who + " is engaged with an enemy unit (D-099)";
    }
    return std::nullopt;
}

// M110 (D-112): 15.07 RESTRICTIONS (not in the first battle round), TARGET (one friendly unit in strategic reserves,
// excluding AIRCRAFT), 15.01's one-stratagem-per-unit record, 01.07, and D-097's ruling extended: the engine finds a
// legal set-up for its ingress move (20.04), so the effect can do something. M174 (D-187, TK1): a use with its unit's
// token (`by_token`) is set up within the token's range instead, a set-up `discount_problem` has found.
std::optional<std::string> rapid_ingress_problem(const GameState& state, Side side, UnitId target,
                                                 const StratagemRecord& rec, bool by_token = false) {
    if (state.flow.battle_round < kFirstIngressRound) {
        return std::string("15.07: Rapid Ingress can't be used during the first battle round");
    }
    const Unit* u = find_in_reserves(state, target);
    if (u == nullptr || u->side != side) {
        return "15.07: Rapid Ingress targets one of " + side_label(side) + "'s units in strategic reserves (" +
               unit_label(target) + " is not)";
    }
    if (contains(rec.targeted_this_phase, target)) {
        return "15.01: " + unit_label(target) + " has already been targeted by a stratagem of " + side_label(side) +
               " this phase";
    }
    if (u->battle_shocked && !record_shocked_target(state, *u)) {  // M203 (D-233, ST3)
        return "01.07: " + unit_label(target) + " is battle-shocked, so its player can't target it with stratagems";
    }
    if (auto p = no_stratagems_problem(state, *u, Stratagem::RapidIngress)) return p;  // M174b (D-189, ST1)
    if (std::any_of(u->models.begin(), u->models.end(), [u](const Model& m) { return model_has_keyword(*u, m, "AIRCRAFT"); })) {
        return "15.07: Rapid Ingress can't target an AIRCRAFT unit (" + unit_label(target) + ")";
    }
    if (!by_token && !propose_set_up(state, target)) {
        return "15.07: the engine finds no legal set-up for " + unit_label(target) + "'s ingress move (20.04, D-112)";
    }
    return std::nullopt;
}

// D-097: the stratagems used at the windows that follow no roll (15.08, 15.11, 15.12; D-099: 15.06), their target
// `target` (the player's pick) in `mode`; `discount`, the use's 15.01.01 change (M174, D-187: a token's set-up).
std::optional<std::string> reaction_problem(const GameState& state, Side side, Stratagem s, const StratagemWindow& w,
                                            UnitId target, std::optional<StratagemMode> mode,
                                            std::optional<int> use_cost = std::nullopt, bool regardless = false,
                                            std::optional<RuleBlockRef> discount = std::nullopt) {
    if (auto p = reaction_when(state, side, s, w)) return p;
    const std::string name = named(s, mode);
    const std::string rule(stratagem_rule(s));
    const std::size_t i = side_index(side);
    const StratagemRecord& rec = state.stratagems[i];
    const int cost = use_cost.value_or(stratagem_use_cost(s, mode));  // M149 (D-151): 15.01.01
    if (state.command_points[i] < cost) {
        return "15.01: " + side_label(side) + " has " + std::to_string(state.command_points[i]) + " CP; " + name +
               " costs " + std::to_string(cost) + "CP";
    }
    // M161 (D-167, S2): unless a rule lets this use ignore it ("regardless of any other uses of that stratagem").
    if (!regardless && contains(rec.used_this_phase, s)) {
        return "15.01: " + side_label(side) + " has already used " + std::string(stratagem_name(s)) + " this phase";
    }
    if (s == Stratagem::RapidIngress) {  // its unit is in reserves
        return rapid_ingress_problem(state, side, target, rec, discount_uses_token(state, discount));
    }
    const Unit* u = state.find_unit(target);
    if (u == nullptr || u->side != side || is_destroyed(*u)) {
        return rule + ": " + std::string(stratagem_name(s)) + " targets one of " + side_label(side) + "'s units (" +
               unit_label(target) + " is not)";
    }
    if (contains(rec.targeted_this_phase, target)) {
        return "15.01: " + unit_label(target) + " has already been targeted by a stratagem of " + side_label(side) +
               " this phase";
    }
    if (u->battle_shocked && !record_shocked_target(state, *u)) {  // M203 (D-233, ST3)
        return "01.07: " + unit_label(target) + " is battle-shocked, so its player can't target it with stratagems";
    }
    if (auto p = no_stratagems_problem(state, *u, s)) return p;  // M174b (D-189, ST1)
    switch (s) {
        case Stratagem::FireOverwatch:
            return fire_overwatch_problem(state, *u);
        case Stratagem::HeroicIntervention:
            if (!mode) return std::string("15.11: Heroic Intervention needs its mode: Leap to Defend or Into the Fray");
            return heroic_intervention_problem(state, *u, *mode);
        case Stratagem::Counteroffensive:
            if (!eligible_to_fight(state, *u)) {
                return "15.12: Counteroffensive targets a unit that is eligible to fight (12.04); " + unit_label(target) +
                       " is not";
            }
            return std::nullopt;
        case Stratagem::CrushingImpact:
            return crushing_impact_problem(state, *u, w);
        case Stratagem::EpicChallenge:
            // 15.03 TARGET: "That CHARACTER unit": the unit just selected to fight (the window's).
            if (!w.unit || u->id != *w.unit) {
                return "15.03: Epic Challenge targets the unit that has just been selected to fight (" +
                       (w.unit ? unit_label(*w.unit) : std::string("none")) + "), not " + unit_label(u->id);
            }
            return epic_challenge_problem(state, *u);
        case Stratagem::Smokescreen:
            return smokescreen_problem(state, *u);  // 15.10 TARGET and D-114
        default:
            return when_text(s);
    }
}

// 15.01 and the stratagem's WHEN / TARGET / RESTRICTIONS: why `side` can't use `s` in the window now (on `target`, in
// `mode`), or nullopt. A roll window's target is its unit; the other windows' is the player's pick.
std::optional<std::string> problem(const GameState& state, Side side, Stratagem s, const StratagemWindow& w,
                                   std::optional<UnitId> target = std::nullopt,
                                   std::optional<StratagemMode> mode = std::nullopt,
                                   std::optional<int> cost = std::nullopt, bool regardless = false,
                                   std::optional<RuleBlockRef> discount = std::nullopt) {
    if (is_roll_stratagem(s) != is_roll_window(w)) return when_text(s);
    if (is_roll_stratagem(s)) return roll_problem(state, side, s, w, cost, regardless);
    if (!target) return std::string(stratagem_rule(s)) + ": select the friendly unit " + std::string(stratagem_name(s)) +
                        " targets";
    return reaction_problem(state, side, s, w, *target, mode, cost, regardless, discount);
}

// M149 (D-151): the lowest cost a use of `s` (in `mode`) by `side` can have now (15.01.01's unspent changes): a cheap
// bound before any unit is looked at; each target is then checked at its own cheapest cost.
int lowest_cost(const GameState& state, Side side, Stratagem s, std::optional<StratagemMode> mode) {
    const int base = stratagem_use_cost(s, mode);
    if (base <= 0) return base;
    return std::max(0, base - best_discount(state, side));
}

// M149 (D-151): the cheapest a use of `s` costing `base` on `targets` can be (15.01.01: each rule that can change it
// there). M161 (D-167, S1): the opponent's increases first.
int cheapest_cost(const GameState& state, Side side, Stratagem s, int base, const std::vector<UnitId>& targets) {
    const int own = stated_cost(state, side, base, targets);  // M167 (D-173): Striding Colossus
    base = own + stratagem_increase(state, side, targets);
    int out = base;
    for (const RuleBlockRef& d : stratagem_discounts(state, side, base, targets, s)) {
        out = std::min(out, discounted_cost(state, base, d));
    }
    return capped_stratagem_cost(own, out);
}

// M161 (D-167, S2): `side` can use `s` (in `mode`) on `target` in `w`: at its own cost, or with a 15.01.01 change (one
// that lets it ignore 15.01's once per phase too; M174, D-187: one that sets it up by its token).
bool reaction_usable(const GameState& state, Side side, Stratagem s, const StratagemWindow& w, UnitId target,
                     std::optional<StratagemMode> mode, int base) {
    if (!reaction_problem(state, side, s, w, target, mode, cheapest_cost(state, side, s, base, {target}))) return true;
    if (!records_in_play(state)) return false;
    const int own = stated_cost(state, side, base, {target});  // M167 (D-173): Striding Colossus
    const int increased = own + stratagem_increase(state, side, {target});
    for (const RuleBlockRef& d : stratagem_discounts(state, side, increased, {target}, s)) {
        const bool regardless = discount_regardless(state, d);
        if ((regardless || discount_uses_token(state, d)) &&
            !reaction_problem(state, side, s, w, target, mode,
                              capped_stratagem_cost(own, discounted_cost(state, increased, d)), regardless, d)) {
            return true;
        }
    }
    return false;
}

// M180 (D-197): `side` can use roll stratagem `s` in `w` with a 15.01.01 change that lets it ignore 15.01's once per
// phase too ("even if you have already targeted a different unit with that Stratagem this phase": Cherub), as
// reaction_usable's second half.
bool roll_usable_regardless(const GameState& state, Side side, Stratagem s, const StratagemWindow& w) {
    if (!records_in_play(state)) return false;
    const UnitId target = unit_of(w);
    const int own = stated_cost(state, side, stratagem_cost(s), {target});
    const int increased = own + stratagem_increase(state, side, {target});
    for (const RuleBlockRef& d : stratagem_discounts(state, side, increased, {target}, s)) {
        if (discount_regardless(state, d) &&
            !roll_problem(state, side, s, w, capped_stratagem_cost(own, discounted_cost(state, increased, d)), true)) {
            return true;
        }
    }
    return false;
}

// M180 (D-197): `side` can use roll stratagem `s` in `w`: at its cheapest cost, or with a change that ignores once per
// phase (roll_usable_regardless).
bool roll_usable(const GameState& state, Side side, Stratagem s, const StratagemWindow& w) {
    if (!roll_problem(state, side, s, w, cheapest_cost(state, side, s, stratagem_cost(s), {unit_of(w)}))) return true;
    return roll_usable_regardless(state, side, s, w);
}

// D-097: the friendly units `side` can target with `s` in `mode` in the window, in unit order.
std::vector<UnitId> targets_of(const GameState& state, Side side, Stratagem s, const StratagemWindow& w,
                               std::optional<StratagemMode> mode) {
    std::vector<UnitId> out;
    if (reaction_when(state, side, s, w)) return out;  // cheap: no unit is looked at outside the WHEN
    if (state.command_points[side_index(side)] < lowest_cost(state, side, s, mode)) return out;  // M149: 15.01.01
    const int base = stratagem_use_cost(s, mode);
    // M110 (D-112): 15.07 targets a unit in strategic reserves.
    for (const Unit& u : s == Stratagem::RapidIngress ? state.reserves : state.units) {
        if (u.side == side && reaction_usable(state, side, s, w, u.id, mode, base)) out.push_back(u.id);
    }
    return out;
}

// ---- M147 (D-149): the records' re-rolls (app 01.05.02) and roll changes (app 01.05.08) of the window's roll ----

std::optional<RecordRoll> record_roll_of(RollKind k) {
    switch (k) {
        case RollKind::Hit: return RecordRoll::Hit;
        case RollKind::Wound: return RecordRoll::Wound;
        case RollKind::Save: return RecordRoll::Save;
        case RollKind::Damage: return RecordRoll::Damage;
        case RollKind::Advance: return RecordRoll::Advance;
        case RollKind::Charge: return RecordRoll::Charge;
        case RollKind::BattleShock: return RecordRoll::BattleShock;
        case RollKind::Surge: return RecordRoll::Surge;  // M168b (D-175): Synaptic Goading
        // M174b (D-189, RR1): "Rolls to determine the A of a weapon" and "Hazard rolls" (Nightforged Battery).
        case RollKind::RandomAttacks: return RecordRoll::Attacks;
        case RollKind::MeleeAttacks: return RecordRoll::Attacks;
        case RollKind::Hazard: return RecordRoll::Hazard;
        default: return std::nullopt;
    }
}

std::optional<RecordRoll> block_roll(const RecordBlock& b) {
    if (const auto* r = std::get_if<RecordReroll>(&b)) return r->roll;
    if (const auto* x = std::get_if<RecordSetRoll>(&b)) return x->roll;
    return std::nullopt;
}

// The player who makes the window's roll (its unit's controlling player): a record's re-roll there is theirs.
std::optional<Side> roller_of(const GameState& state, const StratagemWindow& w) {
    if (!w.unit) return std::nullopt;
    const Unit* u = find_unit_anywhere(state, *w.unit);
    if (u == nullptr) return std::nullopt;
    return u->side;
}

// 15.09 / 10.07: "you cannot re-roll hit rolls" when snap shooting, or with an [INDIRECT FIRE] weapon in indirect
// shooting: no rule re-rolls them (Command Re-roll's own refusals say so too).
bool hit_rerolls_barred(const GameState& state, const StratagemWindow& w) {
    if (roll_of(w) != RollKind::Hit || !state.flow.attack) return false;
    const AttackFlow& f = *state.flow.attack;
    return f.context.snap_shooting ||
           (w.batch < f.batches.size() && indirect_hit_rolls(f, w.batch));
}

// The records' re-roll and set blocks that hold for the window's roll, in record order: an attack's hit, wound and
// damage rolls the attack's own (decided when its batch was gathered); a save roll's the target's (a bearer's when its
// model alone is the current allocation group, own decision); the others the unit's.
std::vector<RuleBlockRef> window_roll_rules(const GameState& state, const StratagemWindow& w) {
    std::vector<RuleBlockRef> out;
    if (!records_in_play(state) || w.timing != WindowTiming::AfterRoll || !w.roll || !w.unit) return out;
    const std::optional<RecordRoll> roll = record_roll_of(*w.roll);
    if (!roll) return out;
    if (*roll == RecordRoll::Hit || *roll == RecordRoll::Wound || *roll == RecordRoll::Damage) {
        if (!state.flow.attack || w.batch >= state.flow.attack->batches.size()) return out;
        for (const RuleBlockRef& ref : state.flow.attack->batches[w.batch].profile.roll_rules) {
            if (block_roll(record_block(state, ref)) == roll) out.push_back(ref);
        }
        return out;
    }
    const Unit* u = find_unit_anywhere(state, *w.unit);
    if (u == nullptr) return out;
    if (*roll == RecordRoll::Charge) {
        // M168 (D-174): a re-roll for a charge "that targets" units of a filter: while such an enemy unit is an eligible
        // charge target at the widest roll (12", 11.02).
        for (const RuleBlockRef& ref : record_roll_rules(state, *u, nullptr, *roll)) {
            const auto* x = std::get_if<RecordReroll>(&record_block(state, ref));
            if (x != nullptr && x->charge_target) {
                const std::vector<UnitId> near = eligible_charge_targets(
                    state, *u, 12, state.flow.charge ? state.flow.charge->heroic : std::nullopt);
                if (std::none_of(near.begin(), near.end(), [&](UnitId t) {
                        const Unit* e = state.find_unit(t);
                        return e != nullptr && record_unit_matches(state, *x->charge_target, u->side, *e);
                    })) {
                    continue;
                }
            }
            out.push_back(ref);
        }
        return out;
    }
    const Model* model = nullptr;
    if (*roll == RecordRoll::Save) {
        const std::optional<ModelId> lone = save_roll_model(state);
        model = lone ? find_model(*u, *lone) : nullptr;
        if (model == nullptr) {
            // Only the unit's own rules: a bearer's holds when its model alone takes the saves.
            for (const RuleBlockRef& ref : record_roll_rules(state, *u, nullptr, *roll)) {
                if (record_effect(state, ref).who == RecordWho::Unit) out.push_back(ref);
            }
            return out;
        }
    }
    return record_roll_rules(state, *u, model, *roll);
}

// The dice block `b` can change in the window now: a re-roll's the dice not re-rolled or set before (01.05.02; a roll of
// several dice added together by its first die, re-rolled whole), "ones" only the 1s; a set's the dice not set before.
std::vector<std::size_t> rule_dice(const GameState& state, const StratagemWindow& w, const RecordBlock& b) {
    std::vector<std::size_t> out;
    if (const auto* r = std::get_if<RecordReroll>(&b)) {
        if (hit_rerolls_barred(state, w)) return out;
        for (const std::size_t first : pickable_dice(state, w)) {
            // "ones" the 1s; M174b (D-189, RR1): "ones_and_twos" the 1s and 2s ("wound rolls of 1 and 2").
            if (const int limit = reroll_face_limit(r->dice); limit != 0 && w.faces[first] > limit) continue;
            out.push_back(first);
        }
        return out;
    }
    for (std::size_t i = 0; i < w.faces.size(); ++i) {
        if (!contains(w.set_dice, i)) out.push_back(i);
    }
    return out;
}

bool is_whole_roll(const GameState& state, const StratagemWindow& w) {
    if (w.faces.empty()) return false;
    const auto [first, last] = reroll_group(state, w, 0);
    return first == 0 && last == w.faces.size() && w.faces.size() > 1;
}

// 01.03.01: the use a limited effect of `ref` by `side` counts as.
RuleUse use_of(const GameState& state, const RuleBlockRef& ref, Side side, const StratagemWindow& w) {
    const RecordEffect& e = record_effect(state, ref);
    std::optional<UnitId> unit = record_use_unit(state, ref.record, side, unit_of(w));
    // M177 (D-193, the review): an army's passive effect for each unit ("who": "unit": Medusa's Wrath's one re-roll
    // each time a unit is selected) is limited per unit, not once for the whole army.
    if (!unit && !e.trigger && e.who == RecordWho::Unit) unit = unit_of(w);
    // M178 (D-195, F4): a shared limit counts as that effect's.
    return RuleUse{ref.record, e.limit_as.value_or(ref.effect), side, unit, e.limit};
}

bool limit_used(const GameState& state, const RuleUse& use) {
    return std::any_of(state.rule_uses.begin(), state.rule_uses.end(), [&use](const RuleUse& u) {
        return u.record == use.record && u.effect == use.effect && u.side == use.side && u.unit == use.unit && !u.option;
    });
}

// Why `side` can't use rule block `ref` on the window's roll now, or nullopt.
std::optional<std::string> rule_problem(const GameState& state, Side side, const StratagemWindow& w,
                                        const RuleBlockRef& ref) {
    if (!state.army_rules || ref.record >= state.army_rules->records.size() ||
        ref.effect >= state.army_rules->records[ref.record].effects.size() ||
        ref.block >= state.army_rules->records[ref.record].effects[ref.effect].blocks.size()) {
        return std::string("D-149: no such rule block");
    }
    const std::string name = record_name(state, ref.record);
    if (w.timing != WindowTiming::AfterRoll || !w.roll) {
        return "D-149: " + name + " is used just after its roll (app 01.05.02)";
    }
    const std::vector<RuleBlockRef> rules = window_roll_rules(state, w);
    if (std::find(rules.begin(), rules.end(), ref) == rules.end()) {
        return "D-149: " + name + " doesn't apply to " + std::string(roll_kind_name(*w.roll)) + " roll of " +
               unit_label(unit_of(w));
    }
    if (roller_of(state, w) != side) {
        return "D-149: " + name + " is the rule of the player making the roll (app 01.03.01)";
    }
    const RecordEffect& e = record_effect(state, ref);
    if (!roll_rule_optional(state, ref)) {
        return "D-149: " + name + "'s re-roll is mandatory: it is made with the roll (RollDice)";
    }
    if (e.limit != RuleLimit::None && limit_used(state, use_of(state, ref, side, w))) {
        return "D-149: " + name + " can be used " + std::string(limit_words(e.limit)) + " (app 01.03.01), and " +
               side_label(side) + " has used it";
    }
    if (rule_dice(state, w, record_block(state, ref)).empty()) {
        if (std::holds_alternative<RecordReroll>(record_block(state, ref)) && hit_rerolls_barred(state, w)) {
            return state.flow.attack->context.snap_shooting
                       ? std::string("15.09: you cannot re-roll hit rolls when snap shooting")
                       : std::string("10.07: you cannot re-roll the hit rolls of an [INDIRECT FIRE] weapon in indirect "
                                     "shooting");
        }
        return "D-149: no die of this roll can be re-rolled or set by " + name +
               " (app 01.05.02: a dice is never re-rolled more than once)";
    }
    return std::nullopt;
}

// The optional rule blocks `side` can use on the window's roll now.
std::vector<RuleBlockRef> rule_options(const GameState& state, Side side, const StratagemWindow& w) {
    std::vector<RuleBlockRef> out;
    if (!records_in_play(state) || w.timing != WindowTiming::AfterRoll || roller_of(state, w) != side) return out;
    for (const RuleBlockRef& ref : window_roll_rules(state, w)) {
        if (!rule_problem(state, side, w, ref)) out.push_back(ref);
    }
    return out;
}

// The records' mandatory re-rolls due on the window's roll: the 1s of each mandatory "ones" re-roll (01.05.02: each die
// once), and the rules that re-roll them.
struct MandatoryRerolls {
    std::vector<std::size_t> dice;  // ascending
    std::vector<std::string> rules;
};
MandatoryRerolls mandatory_rerolls(const GameState& state, const StratagemWindow& w) {
    MandatoryRerolls out;
    for (const RuleBlockRef& ref : window_roll_rules(state, w)) {
        const RecordBlock& b = record_block(state, ref);
        if (roll_rule_optional(state, ref) || !std::holds_alternative<RecordReroll>(b)) continue;
        const std::vector<std::size_t> dice = rule_dice(state, w, b);
        if (dice.empty()) continue;
        for (const std::size_t d : dice) {
            if (!contains(out.dice, d)) out.dice.insert(std::upper_bound(out.dice.begin(), out.dice.end(), d), d);
        }
        const std::string name = record_name(state, ref.record);
        if (!contains(out.rules, name)) out.rules.push_back(name);
    }
    return out;
}

// The answers UseRule takes for `ref` (legal_for's listing): "any" the failed dice first, then each die alone;
// optional "ones" every 1 first, then each alone; "one" and a set each die (a roll of dice added together once).
std::vector<std::vector<std::size_t>> rule_answers(const GameState& state, const StratagemWindow& w,
                                                   const RuleBlockRef& ref) {
    std::vector<std::vector<std::size_t>> out;
    const RecordBlock& b = record_block(state, ref);
    const std::vector<std::size_t> dice = rule_dice(state, w, b);
    if (const auto* r = std::get_if<RecordReroll>(&b); r != nullptr && r->dice != RecordDice::One) {
        std::vector<std::size_t> first = dice;  // "ones": every 1 (M174b, D-189: "ones_and_twos" every 1 and 2)
        if (r->dice == RecordDice::Any) {
            first.clear();
            for (const std::size_t d : failed_attack_dice(state, roll_of(w), w.batch, w.faces)) {
                if (contains(dice, d)) first.push_back(d);
            }
        }
        if (!first.empty()) out.push_back(first);
        if (dice.size() > 1 || first.empty()) {
            for (const std::size_t d : dice) out.push_back({d});
        }
        return out;
    }
    for (const std::size_t d : dice) out.push_back({d});
    return out;
}

// M149 (D-151): the moment a window is, for the faction stratagems' WHEN.
StratagemMoment moment_of(const StratagemWindow& w) {
    StratagemMoment m{w.timing, w.unit, false, w.moved, false};
    m.how = w.how;  // M159 (D-165)
    m.battle_shock = w.battle_shock;
    m.passed = w.passed;
    m.victim = w.victim;  // M162 (D-168)
    m.hit = w.hit;
    m.last_model = w.last_model;  // M168 (D-174)
    m.wounded = w.wounded;
    m.lost_models = w.lost_models;  // M175 (D-191, F3)
    m.targets = w.targets;          // M176 (D-192, F1)
    m.left = w.left;                // M176 (D-192, F6)
    return m;
}

// M149 (D-151): the answers that use core stratagem `s` as `a` (its target, die, mode and model): without a change to
// its cost (when it can pay it), then with each 15.01.01 rule that can change it.
void add_core_uses(const GameState& state, Side side, const StratagemWindow& w, const action::UseStratagem& a,
                   std::vector<GameAction>& out) {
    if (!records_in_play(state)) {
        out.push_back(a);  // the callers' checks were at its own cost: nothing can change it
        return;
    }
    // M161 (D-167, S1): the opponent's increases first.
    const int own = stated_cost(state, side, stratagem_use_cost(a.stratagem, a.mode), {a.unit});  // M167 (D-173)
    const int base = own + stratagem_increase(state, side, {a.unit});
    const std::optional<UnitId> target = is_roll_stratagem(a.stratagem) ? std::optional<UnitId>{} : a.unit;
    if (!problem(state, side, a.stratagem, w, target, a.mode, capped_stratagem_cost(own, base))) out.push_back(a);
    for (const RuleBlockRef& d : stratagem_discounts(state, side, base, {a.unit}, a.stratagem)) {
        if (problem(state, side, a.stratagem, w, target, a.mode,
                    capped_stratagem_cost(own, discounted_cost(state, base, d)),
                    discount_regardless(state, d), d)) {
            continue;
        }
        action::UseStratagem x = a;
        x.discount = d;
        out.push_back(std::move(x));
    }
}

// M149 (D-151): the answers that use faction stratagem `s` at `moment`: each target set, without a change to its cost,
// then with each 15.01.01 rule that can change it.
void add_faction_uses(const GameState& state, Side side, Stratagem s, const StratagemMoment& moment,
                      std::vector<GameAction>& out) {
    const int base = stratagem_base_cost(state, s, std::nullopt);
    for (const std::vector<UnitId>& t : faction_target_sets(state, side, s, moment)) {
        // M168 (D-174, Codex on PR 125): a TARGET model of the unit: one answer per model (Eye of the Gods).
        std::vector<std::optional<ModelId>> models{std::nullopt};
        if (stratagem_targets_model(state, s)) {
            models.clear();
            const Unit* u = state.find_unit(t.front());
            if (u != nullptr) {
                for (const ModelId m : stratagem_target_models(state, s, *u)) models.emplace_back(m);
            }
        }
        for (const std::optional<ModelId>& model : models) {
            action::UseStratagem a{s, t.front(), std::nullopt};
            a.model = model;
            a.also.assign(t.begin() + 1, t.end());
            if (!faction_stratagem_problem(state, side, s, moment, t, std::nullopt)) out.push_back(a);
            // M177 (D-193, F2): `s`, so a change of named faction stratagems is offered for them.
            for (const RuleBlockRef& d : stratagem_discounts(state, side, base, t, s)) {
                if (faction_stratagem_problem(state, side, s, moment, t, d)) continue;
                action::UseStratagem x = a;
                x.discount = d;
                out.push_back(std::move(x));
            }
        }
    }
}

bool can_use_any(const GameState& state, Side side, const StratagemWindow& w) {
    if (!rule_options(state, side, w).empty()) return true;  // M147 (D-149): a record's optional re-roll
    if (!w.triggered.empty() && !triggered_options(state, side, w).empty()) return true;  // M148 (D-150)
    for (const Stratagem s : kStratagems) {
        if (is_roll_stratagem(s) != is_roll_window(w)) continue;
        if (is_roll_stratagem(s)) {
            if (roll_usable(state, side, s, w)) return true;  // M149 (D-151): 15.01.01; M180 (D-197): regardless
            continue;
        }
        if (reaction_when(state, side, s, w)) continue;
        for (const std::optional<StratagemMode> mode : modes_of(s)) {
            if (state.command_points[side_index(side)] < lowest_cost(state, side, s, mode)) continue;  // M149: 15.01.01
            const int base = stratagem_use_cost(s, mode);
            for (const Unit& u : s == Stratagem::RapidIngress ? state.reserves : state.units) {  // D-112
                if (u.side == side && reaction_usable(state, side, s, w, u.id, mode, base)) return true;
            }
        }
    }
    // M149 (D-151): the side's faction stratagems whose WHEN is this window.
    return !is_roll_window(w) && can_use_faction_stratagem(state, side, moment_of(w));
}

// 01.03.02: the sides with a stratagem to use in `w`, the active player first.
std::vector<Side> window_sides(const GameState& state, const StratagemWindow& w) {
    return sequence_sides(active_side(state), {can_use_any(state, Side::A, w), can_use_any(state, Side::B, w)});
}

// The roll's consequence, with its dice as they now stand (each roll module's own; M94's code).
void apply_roll(GameState& state, const StratagemWindow& w, Events& events) {
    const RollKind roll = roll_of(w);
    switch (roll) {
        case RollKind::Advance:
            apply_move_roll(state, roll, w.faces);
            return;
        case RollKind::Charge:
            apply_charge_roll(state, w.faces, events);
            return;
        case RollKind::Hazard:
            if (current_disembark(state) != nullptr) {
                apply_disembark_hazard_roll(state, w.faces);  // D-113: 18.04 Combat / 18.05
            } else if (state.flow.attack) {
                apply_attack_roll(state, roll, w.batch, w.faces, events);  // [HAZARDOUS] (24.15)
            } else {
                apply_move_roll(state, roll, w.faces);  // Desperate Escape (09.07)
            }
            return;
        case RollKind::RandomAttacks:
        case RollKind::Hit:
        case RollKind::Wound:
        case RollKind::Save:
        case RollKind::Damage:
            apply_attack_roll(state, roll, w.batch, w.faces, events);
            return;
        case RollKind::MeleeAttacks:  // M102 (D-104)
            apply_melee_attacks_roll(state, w.faces);
            return;
        case RollKind::BattleShock:  // M147 (D-149): a record can re-roll it (15.02 doesn't)
            apply_battle_shock_faces(state, unit_of(w), w.faces, events);
            return;
        case RollKind::Surge:  // M168b (D-175): a record can re-roll it (15.02 doesn't)
            apply_surge_roll(state, w.faces, events);
            return;
        case RollKind::Explosives:      // D-099: 15.02 lists neither stratagem's roll
        case RollKind::CrushingImpact:
        case RollKind::SustainedHits:   // D-104: nor this one
        case RollKind::FeelNoPain:      // D-106: nor these (24.12, 24.08)
        case RollKind::DeadlyDemise:
        case RollKind::DeadlyDemiseWounds:
        case RollKind::Mobile:  // D-117: 15.02 doesn't list it
        case RollKind::RollOff:  // D-128: 15.02 doesn't list it (a roll-off)
        case RollKind::SecondaryDraw:  // D-129: 15.02 doesn't list it (a card drawn)
        case RollKind::Reroll:  // D-149: a re-roll of the window's own roll
        case RollKind::RuleTest:  // D-150: a triggered rule's rolls open no window (own decision)
        case RollKind::RuleMortalWounds:
        case RollKind::RuleRoll:
        case RollKind::FightOnDeath:  // D-153: 15.02 doesn't list it (own decision: no window)
        case RollKind::SetBackUp:     // D-175: nor this one (own decision: no window)
        case RollKind::FightMove:     // D-198: 15.02 doesn't list it (own decision: no window)
            break;
    }
    throw std::logic_error("D-096: a " + std::string(roll_kind_name(roll)) + " roll has no window after it");
}

// The roll's event, rebuilt from its dice (after a re-roll).
event::RerolledRoll rerolled_result(const GameState& state, const StratagemWindow& w) {
    const UnitId unit = unit_of(w);
    switch (roll_of(w)) {
        case RollKind::Advance:
            return event::AdvanceRolled{unit, w.faces.at(0), false};
        case RollKind::Charge:
            return charge_roll_result(state, unit, w.faces);
        case RollKind::Hazard: {
            // D-113; M160 (D-166, M6): a Desperate Escape's modifier (none for a disembark's hazard rolls).
            const Unit& u = *find_unit_anywhere(state, unit);
            // M174b (D-189, RR1): an attacking unit's [HAZARDOUS] rolls, each with its weapon's modifier.
            if (state.flow.attack && state.flow.attack->attacker == unit) {
                return event::HazardRollsMade{unit, judge_hazard_rolls_each(u, w.faces, state.flow.attack->hazard_modifiers)};
            }
            const int modifier = state.flow.move && state.flow.move->unit == unit ? desperate_escape_modifier(state, u) : 0;
            return event::HazardRollsMade{unit, judge_hazard_rolls(u, w.faces, modifier)};
        }
        case RollKind::RandomAttacks:
        case RollKind::Hit:
        case RollKind::Wound:
        case RollKind::Save:
        case RollKind::Damage:
            return attack_roll_result(state, roll_of(w), w.batch, w.faces);
        case RollKind::MeleeAttacks:  // M102 (D-104)
            return melee_attacks_roll_result(state, w.faces);
        case RollKind::BattleShock:  // M147 (D-149): a record's re-roll
            return battle_shock_roll_result(state, unit, w.faces);
        case RollKind::Surge:  // M168b (D-175): a record's re-roll
            return surge_roll_result(state, w.faces);
        case RollKind::Explosives:  // D-099: never re-rolled (15.02)
        case RollKind::CrushingImpact:
        case RollKind::SustainedHits:  // D-104
        case RollKind::FeelNoPain:     // D-106
        case RollKind::DeadlyDemise:
        case RollKind::DeadlyDemiseWounds:
        case RollKind::Mobile:  // D-117: 15.02 doesn't list it
        case RollKind::RollOff:  // D-128: 15.02 doesn't list it (a roll-off)
        case RollKind::SecondaryDraw:  // D-129: 15.02 doesn't list it (a card drawn)
        case RollKind::Reroll:  // D-149: a re-roll of the window's own roll
        case RollKind::RuleTest:  // D-150: a triggered rule's rolls open no window (own decision)
        case RollKind::RuleMortalWounds:
        case RollKind::RuleRoll:
        case RollKind::FightOnDeath:  // D-153: 15.02 doesn't list it (own decision: no window)
        case RollKind::SetBackUp:     // D-175: nor this one (own decision: no window)
        case RollKind::FightMove:     // D-198: 15.02 doesn't list it (own decision: no window)
            break;
    }
    throw std::logic_error("D-096: an Explosives or Crushing Impact roll is not re-rolled");
}

// Closes the window: an AfterRoll window applies its roll; a BeforeRoll window offers the next battle-shock test's
// window when Insane Bravery has taken the test (otherwise the test's RollDice follows). D-097: a window that follows
// no roll has nothing to apply.
void close_window(GameState& state, Events& events) {
    const StratagemWindow w = std::move(window_of(state));  // moved out: the window is gone from the state now
    state.flow.window.reset();
    switch (w.timing) {
        case WindowTiming::AfterRoll:
            apply_roll(state, w, events);
            return;
        case WindowTiming::BeforeRoll: {
            const std::vector<UnitId>& owed = state.flow.battle_shock_tests;
            if (!owed.empty() && owed.front() != unit_of(w)) offer_battle_shock_window(state);
            return;
        }
        case WindowTiming::AttackAllocated:  // M148 (D-150): the attack's allocation is answered
            if (state.flow.attack && state.flow.attack->current) {
                state.flow.attack->current->allocations_answered = w.batch + 1;
            }
            return;
        case WindowTiming::EndOfPhase:
        case WindowTiming::AfterAttacks:
        case WindowTiming::AfterChargeMove:  // D-099
        case WindowTiming::AfterSelectedToFight:  // D-114
        case WindowTiming::StartOfPhase:
        case WindowTiming::AfterSelectedToShoot:  // M148 (D-150): the triggered rules' windows
        case WindowTiming::CommandAbilities:
        case WindowTiming::StartOfBattleRound:
        case WindowTiming::StartOfTurn:
        case WindowTiming::EndOfTurn:
        case WindowTiming::AfterShooting:
        case WindowTiming::AfterDestroyed:
        case WindowTiming::AfterTargetsSelected:  // M149 (D-151)
        case WindowTiming::AfterMoveEnded:        // M150 (D-152)
        case WindowTiming::AfterFighting:  // M159 (D-165)
        case WindowTiming::AfterDestroys:  // M159 (D-165)
        case WindowTiming::AfterDestroysModel:  // M159 (D-165)
        case WindowTiming::AfterModelDestroyed:  // M159 (D-165)
        case WindowTiming::AfterSetUp:  // M159 (D-165)
        case WindowTiming::BeforeMortalWounds:  // M168b (D-175)
        case WindowTiming::BeforeSurge:         // M168b (D-175)
        case WindowTiming::AfterChargeTargetsSelected:  // M174 (D-187)
        case WindowTiming::AfterChargeDeclared:  // M159 (D-165)
        case WindowTiming::AfterSelectedToMove:  // M159 (D-165)
        case WindowTiming::StartOfMoveUnits:  // M159 (D-165)
        case WindowTiming::AfterTest:  // M159 (D-165)
        case WindowTiming::AfterTargeted:  // M159 (D-165)
        case WindowTiming::AfterRuleUsed:  // M164 (D-170)
        case WindowTiming::BeforeDeadlyDemise:  // M168 (D-174)
            return;
    }
}

// After an answer: the side keeps the window while it still has a stratagem to use there; then the next side with one
// answers; with none left, the window closes.
void continue_window(GameState& state, bool side_done, Events& events) {
    StratagemWindow& w = window_of(state);
    if (side_done || !can_use_any(state, w.sides.front(), w)) w.sides.erase(w.sides.begin());
    while (!w.sides.empty() && !can_use_any(state, w.sides.front(), w)) w.sides.erase(w.sides.begin());
    if (w.sides.empty()) close_window(state, events);
}

// 15.02 EFFECT: the die picked is rolled again (a charge roll, or a roll of dice added together, in full), before any
// modifier (D-011); the roll's event is rebuilt from the new dice.
void command_reroll(GameState& state, std::optional<std::size_t> die, DiceSource& dice, Events& events) {
    StratagemWindow& w = window_of(state);
    const std::vector<int> before = w.faces;
    const auto [first, last] = reroll_group(state, w, die.value_or(0));
    for (std::size_t k = first; k < last; ++k) {
        w.faces[k] = dice.roll_d6();
        w.rerolled.insert(std::upper_bound(w.rerolled.begin(), w.rerolled.end(), k), k);
    }
    event::DiceRerolled e{roll_of(w), unit_of(w), die, before, w.faces, rerolled_result(state, w)};
    events.push_back(std::move(e));
}

}  // namespace

void close_window_for_effect(GameState& state, Events& events) {
    // M181b (D-199, W1): the window opens again for its sides once the stratagem's effect is resolved (advance), so a
    // second use there is offered (D-192's known limit). Own decision: a window closed while another waits to reopen is
    // not kept (no stock effect nests one: Crushing Impact is used in your own Charge phase, Heroic Intervention in your
    // opponent's).
    StratagemWindow w = window_of(state);
    close_window(state, events);
    if (!state.flow.reopen_window) state.flow.reopen_window = std::move(w);
}

// 15.12 EFFECT: Fights First until the end of the phase, and the next unit its player selects to fight. Used in the
// Resolve Remaining Combats step, play returns to Resolve Fights First Combats at once (D-097, the user's ruling).
// M175 (D-191, F5): a record's "fight_next" step too.
void counteroffensive(GameState& state, UnitId unit) {
    state.find_unit(unit)->phase_flags.fights_first = true;
    if (!state.flow.fight_sequence) return;
    FightSequence& seq = *state.flow.fight_sequence;
    seq.next_to_fight = unit;
    if (seq.sub_step == FightSubStep::Remaining) seq.sub_step = FightSubStep::FightsFirst;
}

// D-099 (M97): 15.05 Explosives, used at the Shoot decision (10.02) of the player's own turn: its WHEN, 15.01's cost and
// records, 01.07, its TARGET (one friendly unengaged EXPLOSIVES/GRENADES unit that is eligible to shoot and did not make
// an advance move this turn) and D-097's ruling (a pair exists). The reasons in that order.
bool at_shoot_step(const GameState& state, Side side) {
    return state.flow.stage == Stage::Shoot && side == turn_side(state) && !state.flow.window && !state.flow.effect &&
           !state.flow.attack && !state.flow.activation && !state.flow.snap_shooter;
}

std::optional<std::string> explosives_problem(const GameState& state, Side side, UnitId target, std::optional<int> cost) {
    const Stratagem s = Stratagem::Explosives;
    // WHEN: your Shooting phase, at the Shoot step's decision (no unit selected, no attack, window or effect).
    if (!at_shoot_step(state, side)) return when_text(s);
    const std::size_t i = side_index(side);
    const StratagemRecord& rec = state.stratagems[i];
    const int pay = cost.value_or(stratagem_cost(s));  // M149 (D-151): 15.01.01
    if (state.command_points[i] < pay) {
        return "15.01: " + side_label(side) + " has " + std::to_string(state.command_points[i]) + " CP; Explosives costs " +
               std::to_string(pay) + "CP";
    }
    if (contains(rec.used_this_phase, s)) return "15.01: " + side_label(side) + " has already used Explosives this phase";
    const Unit* u = state.find_unit(target);
    if (u == nullptr || u->side != side || is_destroyed(*u)) {
        return "15.05: Explosives targets one of " + side_label(side) + "'s units (" + unit_label(target) + " is not)";
    }
    const std::string who = unit_label(target);
    if (contains(rec.targeted_this_phase, target)) {
        return "15.01: " + who + " has already been targeted by a stratagem of " + side_label(side) + " this phase";
    }
    if (u->battle_shocked && !record_shocked_target(state, *u)) {  // M203 (D-233, ST3)
        return "01.07: " + who + " is battle-shocked, so its player can't target it with stratagems";
    }
    if (auto p = no_stratagems_problem(state, *u, s)) return p;  // M174b (D-189, ST1)
    const bool keyword =
        std::any_of(u->models.begin(), u->models.end(), [u](const Model& m) { return is_explosives_or_grenades(*u, m); });
    if (!keyword) return "15.05: Explosives targets an EXPLOSIVES/GRENADES unit (" + who + " is not)";
    if (is_engaged(state, *u)) return "15.05: Explosives targets an unengaged unit, and " + who + " is engaged";
    if (auto p = unit_shoot_problem(state, *u)) return p;  // 10.02 eligible to shoot; 09.07 not after falling back
    if (u->turn_flags.advanced) return "15.05: " + who + " made an advance move this turn";
    if (explosives_pairs(state, *u, true).empty()) {
        return "15.05: no model of " + who + " has an unengaged enemy unit within 8\" and visible to it (D-099)";
    }
    return std::nullopt;
}

std::vector<UnitId> explosives_targets(const GameState& state, Side side) {
    std::vector<UnitId> out;
    // Cheap refusals first: outside the WHEN, without the CP or once used, no unit is looked at.
    const std::size_t i = side_index(side);
    const int base = stratagem_cost(Stratagem::Explosives);
    if (state.flow.stage != Stage::Shoot || side != turn_side(state) ||
        state.command_points[i] < std::max(0, base - best_discount(state, side)) ||
        contains(state.stratagems[i].used_this_phase, Stratagem::Explosives)) {
        return out;
    }
    for (const Unit& u : state.units) {
        // D-109 (M107): one EXPLOSIVES/GRENADES model is enough (19.03: an attached unit's models have their own).
        if (u.side != side || is_destroyed(u) ||
            std::none_of(u.models.begin(), u.models.end(), [&u](const Model& m) { return is_explosives_or_grenades(u, m); })) {
            continue;
        }
        if (!explosives_problem(state, side, u.id, cheapest_cost(state, side, Stratagem::Explosives, base, {u.id}))) {
            out.push_back(u.id);
        }
    }
    return out;
}

void append_shoot_step_stratagems(const GameState& state, Side side, std::vector<GameAction>& out) {
    const int base = stratagem_cost(Stratagem::Explosives);
    for (const UnitId u : explosives_targets(state, side)) {
        const action::UseStratagem a{Stratagem::Explosives, u, std::nullopt};
        if (!records_in_play(state)) {
            out.push_back(a);
            continue;
        }
        const int own = stated_cost(state, side, base, {u});  // M167 (D-173): Striding Colossus
        const int increased = own + stratagem_increase(state, side, {u});  // M161 (D-167, S1)
        if (!explosives_problem(state, side, u, capped_stratagem_cost(own, increased))) out.push_back(a);
        for (const RuleBlockRef& d : stratagem_discounts(state, side, increased, {u}, Stratagem::Explosives)) {
            if (explosives_problem(state, side, u, capped_stratagem_cost(own, discounted_cost(state, increased, d)))) {
                continue;
            }
            action::UseStratagem x = a;
            x.discount = d;
            out.push_back(std::move(x));
        }
    }
    // M149 (D-151): the faction stratagems used "in your Shooting phase" (Let the Galaxy Burn), after Explosives.
    if (!at_shoot_step(state, side)) return;
    for (const Stratagem s : faction_stratagems(state, side)) {
        add_faction_uses(state, side, s, StratagemMoment{std::nullopt, std::nullopt, true, std::nullopt, false}, out);
    }
}

bool at_consolidate_step(const GameState& state, Side side) {
    return state.pending && state.pending->side == side &&
           std::holds_alternative<decision::Consolidate>(state.pending->kind) && !state.flow.window &&
           !state.flow.move && !state.flow.activation;
}

void append_consolidate_step_stratagems(const GameState& state, Side side, std::vector<GameAction>& out) {
    // M150 (D-152): "just before a unit from your army Consolidates" (Overrun), at the Consolidate decision.
    if (!records_in_play(state) || !at_consolidate_step(state, side)) return;
    for (const Stratagem s : faction_stratagems(state, side)) {
        add_faction_uses(state, side, s, StratagemMoment{std::nullopt, std::nullopt, false, std::nullopt, true}, out);
    }
}

std::optional<UnitId> at_overrun_pile_in(const GameState& state, Side side) {
    if (!state.pending || state.pending->side != side || state.flow.window || state.flow.move) return std::nullopt;
    const auto* d = std::get_if<decision::OverrunPileIn>(&state.pending->kind);
    return d != nullptr ? std::optional<UnitId>(d->unit) : std::nullopt;
}

bool at_pile_in_step(const GameState& state, Side side) {
    if (at_overrun_pile_in(state, side)) return true;  // the review of M181: 12.06's additional pile-in move
    return state.pending && state.pending->side == side &&
           std::holds_alternative<decision::PileIn>(state.pending->kind) && !state.flow.window && !state.flow.move &&
           !state.flow.activation;
}

void append_pile_in_step_stratagems(const GameState& state, Side side, std::vector<GameAction>& out) {
    // M181 (D-198, F1): "when a unit from your army is selected to make a pile-in move" (DEVOUT PUSH), at the Pile In
    // decision; the review of M181: and at an Overrun's additional pile-in move (12.06), for its unit.
    if (!records_in_play(state) || !at_pile_in_step(state, side)) return;
    StratagemMoment moment;
    moment.pile_in_step = true;
    moment.overrun_pile_in = at_overrun_pile_in(state, side);
    for (const Stratagem s : faction_stratagems(state, side)) add_faction_uses(state, side, s, moment, out);
}

// D-096: the open window's roll as its event, judged from its dice now (window_info's result).
event::RerolledRoll window_roll_result(const GameState& state) { return rerolled_result(state, *state.flow.window); }

namespace {

// The window just after the roll: opened if a side can use a stratagem (or, M147, a record's optional re-roll) there,
// else the roll is applied at once (as in M94).
void open_after(GameState& state, StratagemWindow w, Events& events) {
    w.sides = window_sides(state, w);
    if (w.sides.empty()) {
        apply_roll(state, w, events);  // no side can use a stratagem here: as in M94
        return;
    }
    state.flow.window = std::move(w);
}

// M147 (D-149): once the mandatory re-rolls are made: a wound roll's [TWIN-LINKED] choice (24.38, D-072: an optional
// re-roll of the attacker's, its own decision before the window), then the window.
void after_mandatory(GameState& state, StratagemWindow w, Events& events) {
    if (w.roll == RollKind::Wound && state.flow.attack && park_twin_linked_rerolls(state, w.batch, w.faces, w.rerolled)) {
        return;
    }
    open_after(state, std::move(w), events);
}

}  // namespace

void after_roll(GameState& state, RollKind roll, UnitId unit, std::size_t batch, std::vector<int> faces,
                std::vector<std::size_t> rerolled, Events& events) {
    StratagemWindow w{WindowTiming::AfterRoll, roll, unit, batch, {}, std::move(faces), std::move(rerolled)};
    if (records_in_play(state)) {
        // M147 (D-149): 01.03.02: the roller's mandatory rules first: the records' re-rolls of its 1s, a roll of its own
        // (D-095: the roller makes it, RollDice{Reroll}).
        MandatoryRerolls due = mandatory_rerolls(state, w);
        if (!due.dice.empty()) {
            w.reroll_due = std::move(due.dice);
            state.flow.window = std::move(w);
            return;
        }
    }
    after_mandatory(state, std::move(w), events);
}

void open_roll_window(GameState& state, RollKind roll, UnitId unit, std::size_t batch, std::vector<int> faces,
                      std::vector<std::size_t> rerolled, Events& events) {
    StratagemWindow w{WindowTiming::AfterRoll, roll, unit, batch, {}, std::move(faces), std::move(rerolled)};
    open_after(state, std::move(w), events);
}

void make_mandatory_rerolls(GameState& state, DiceSource& dice, Events& events) {
    StratagemWindow w = std::move(window_of(state));
    state.flow.window.reset();
    if (w.reroll_due.empty()) throw std::logic_error("D-149: no re-roll is due");
    const MandatoryRerolls due = mandatory_rerolls(state, w);  // as when it was due: nothing has changed since
    const std::vector<int> before = w.faces;
    std::vector<std::size_t> changed;
    for (const std::size_t die : w.reroll_due) {
        const auto [first, last] = reroll_group(state, w, die);
        for (std::size_t k = first; k < last; ++k) {
            w.faces[k] = dice.roll_d6();  // 01.05.02: before any modifier
            w.rerolled.insert(std::upper_bound(w.rerolled.begin(), w.rerolled.end(), k), k);
            changed.push_back(k);
        }
    }
    w.reroll_due.clear();
    events.push_back(event::RollChangedByRule{roll_of(w), unit_of(w), due.rules, std::move(changed), before, w.faces,
                                              std::nullopt, rerolled_result(state, w)});
    after_mandatory(state, std::move(w), events);
}

void describe_mandatory_rerolls(const GameState& state, RollDiceInfo& info) {
    const StratagemWindow& w = window_of(state);
    const MandatoryRerolls due = mandatory_rerolls(state, w);
    info.rerolling = w.roll;
    info.reroll_dice = w.reroll_due;
    info.reroll_rules = due.rules;
    info.dice = static_cast<int>(w.reroll_due.size());
    info.expression = "D6";
}

void end_rule_uses(GameState& state, RuleLimit scope) {
    std::erase_if(state.rule_uses, [scope](const RuleUse& u) { return u.limit == scope; });
}

void offer_battle_shock_window(GameState& state) {
    if (state.flow.stage != Stage::BattleShock || state.flow.battle_shock_tests.empty()) return;
    StratagemWindow w{WindowTiming::BeforeRoll, RollKind::BattleShock, state.flow.battle_shock_tests.front(), 0, {},
                      {}, {}};
    w.sides = window_sides(state, w);
    if (!w.sides.empty()) state.flow.window = std::move(w);
}

void open_window(GameState& state, WindowTiming timing, std::optional<UnitId> unit) {
    // D-007 comes first: no window once the battle is over, or when a side has no models left (the game then ends).
    if (state.result || !side_has_models(state, Side::A) || !side_has_models(state, Side::B)) return;
    StratagemWindow w{timing, std::nullopt, unit, 0, {}, {}, {}};
    w.sides = window_sides(state, w);
    if (!w.sides.empty()) state.flow.window = std::move(w);
}

void open_offer_window(GameState& state, StratagemWindow w) {
    // D-007 first, as open_window; then its one side (01.03.02's turn in the queue), if it has something to use. M149
    // (D-151): a window set aside while a faction stratagem's effect was resolved opens again for its sides in order.
    if (state.result || !side_has_models(state, Side::A) || !side_has_models(state, Side::B)) return;
    while (!w.sides.empty() && !can_use_any(state, w.sides.front(), w)) w.sides.erase(w.sides.begin());
    if (w.sides.empty()) return;
    state.flow.window = std::move(w);
}

std::optional<PendingDecision> window_decision(const GameState& state) {
    if (!state.flow.window) return std::nullopt;
    const StratagemWindow& w = *state.flow.window;
    if (!w.reroll_due.empty()) {
        // M147 (D-149): the records' mandatory re-rolls, made by the roller (D-095).
        return PendingDecision{roller_of(state, w).value(), decision::RollDice{RollKind::Reroll, unit_of(w)}};
    }
    if (w.sides.empty()) throw std::logic_error("D-096: an open window has no side to answer");
    return PendingDecision{w.sides.front(), decision::UseStratagems{w.timing, w.unit}};
}

void end_phase_stratagems(GameState& state) {
    for (StratagemRecord& r : state.stratagems) {
        r.used_this_phase.clear();  // 15.01: "in the same phase"
        r.targeted_this_phase.clear();
    }
}

std::vector<GameAction> legal_for(const GameState& state, const decision::UseStratagems&) {
    const StratagemWindow& w = window_of(state);
    std::vector<GameAction> out{action::DeclineStratagems{}};  // D-096: the decline first (the rules are optional)
    const Side side = w.sides.front();
    // M149 (D-151): each answer as before, then (army rules on) the same answer with each 15.01.01 rule that can change
    // its cost (add_core_uses).
    for (const Stratagem s : kStratagems) {
        if (is_roll_stratagem(s) != is_roll_window(w)) continue;
        if (is_roll_stratagem(s)) {
            if (!roll_usable(state, side, s, w)) continue;  // M180 (D-197): or with a change that ignores once per phase
            if (s == Stratagem::CommandReroll && roll_of(w) != RollKind::Charge) {
                for (const std::size_t die : pickable_dice(state, w)) {
                    add_core_uses(state, side, w, action::UseStratagem{s, unit_of(w), die}, out);
                }
            } else {
                add_core_uses(state, side, w, action::UseStratagem{s, unit_of(w), std::nullopt}, out);
            }
            continue;
        }
        // D-097: by stratagem, by mode, by friendly unit; D-114: by model for 15.03.
        for (const std::optional<StratagemMode> mode : modes_of(s)) {
            for (const UnitId u : targets_of(state, side, s, w, mode)) {
                if (selects_model(s)) {
                    for (const ModelId m : epic_challenge_models(*state.find_unit(u))) {
                        add_core_uses(state, side, w, action::UseStratagem{s, u, std::nullopt, mode, m}, out);
                    }
                } else {
                    add_core_uses(state, side, w, action::UseStratagem{s, u, std::nullopt, mode}, out);
                }
            }
        }
    }
    // M149 (D-151): the side's faction stratagems whose WHEN is this window, after the core ten.
    if (!is_roll_window(w)) {
        for (const Stratagem s : faction_stratagems(state, side)) add_faction_uses(state, side, s, moment_of(w), out);
    }
    // M147 (D-149): the records' optional re-rolls and roll changes, after the stratagems.
    for (const RuleBlockRef& ref : rule_options(state, side, w)) {
        for (std::vector<std::size_t>& dice : rule_answers(state, w, ref)) {
            out.push_back(action::UseRule{ref.record, ref.effect, ref.block, std::move(dice)});
        }
    }
    // M148 (D-150): the triggered rules of this moment, after the stratagems (01.03.02: in any order the player picks).
    if (!w.triggered.empty()) {
        for (const TriggeredRule& r : triggered_options(state, side, w)) {
            out.push_back(action::UseRule{r.record, r.effect, 0, {}, r.unit});
        }
    }
    return out;
}

namespace {

// M149 (D-151): a faction stratagem's answer: at the Shoot decision (its WHEN "your Shooting phase") or in a window.
ValidationResult validate_faction(const GameState& state, Side side, const action::UseStratagem& a) {
    const std::string name = stratagem_label(state, a.stratagem);
    if (faction_stratagem_record(state, a.stratagem) == nullptr) {
        return ValidationResult::failure("15.01: no stratagem " + name + " in this game (D-151)");
    }
    if (a.die || a.mode) return ValidationResult::failure("15.01: " + name + " picks no die or mode (D-151)");
    // M168 (D-174, Codex on PR 125): a TARGET model of the unit is selected with the stratagem (Eye of the Gods).
    if (stratagem_targets_model(state, a.stratagem)) {
        if (!a.model) return ValidationResult::failure("15.01 (D-174): select the model of " + unit_label(a.unit) + " " +
                                                       name + " targets");
        const Unit* u = state.find_unit(a.unit);
        const std::vector<ModelId> models = u != nullptr ? stratagem_target_models(state, a.stratagem, *u)
                                                         : std::vector<ModelId>{};
        if (std::find(models.begin(), models.end(), *a.model) == models.end()) {
            return ValidationResult::failure("15.01 (D-174): model " + std::to_string(a.model->v) + " of " +
                                             unit_label(a.unit) + " is no model " + name + " can target");
        }
    } else if (a.model) {
        return ValidationResult::failure("15.01: " + name + " picks no model (D-151)");
    }
    StratagemMoment moment;
    if (!state.flow.window) {
        // M150 (D-152): or the Consolidate decision.
        if (at_shoot_step(state, side)) {
            moment.shoot_step = true;
        } else if (at_consolidate_step(state, side)) {
            moment.consolidate_step = true;
        } else if (at_pile_in_step(state, side)) {
            moment.pile_in_step = true;  // M181 (D-198, F1)
            moment.overrun_pile_in = at_overrun_pile_in(state, side);  // the review of M181: 12.06
        } else {
            return ValidationResult::failure("15.01 (D-151): " + name + "'s WHEN is not now");
        }
    } else {
        if (is_roll_window(*state.flow.window)) {
            return ValidationResult::failure("15.01 (D-151): " + name + "'s WHEN is not now");
        }
        moment = moment_of(*state.flow.window);
    }
    std::vector<UnitId> targets{a.unit};
    targets.insert(targets.end(), a.also.begin(), a.also.end());
    if (auto p = faction_stratagem_problem(state, side, a.stratagem, moment, targets, a.discount)) {
        return ValidationResult::failure(std::move(*p));
    }
    return ValidationResult::success();
}

}  // namespace

ValidationResult validate_details(const GameState& state, Side side, const action::UseStratagem& a) {
    if (!is_core_stratagem(a.stratagem)) return validate_faction(state, side, a);  // M149 (D-151)
    const std::string name(stratagem_name(a.stratagem));
    const std::string rule(stratagem_rule(a.stratagem));
    if (a.mode && !has_modes(a.stratagem)) return ValidationResult::failure(rule + ": " + name + " has no modes");
    if (!a.also.empty()) return ValidationResult::failure(rule + ": " + name + " targets one unit (D-151)");
    // M149 (D-151): 15.01.01: a rule that changes this use's cost (Lord of Chaos, Will of the Hive Mind).
    std::optional<int> cost;
    const bool regardless = discount_regardless(state, a.discount);  // M161 (D-167, S2)
    if (records_in_play(state)) {
        // M161 (D-167, S1): the opponent's increases first. M167 (D-173): the stated cost multiplied first.
        const int own = stated_cost(state, side, stratagem_use_cost(a.stratagem, a.mode), {a.unit});
        const int base = own + stratagem_increase(state, side, {a.unit});
        if (a.discount) {
            if (auto p = discount_problem(state, side, base, {a.unit}, *a.discount, a.stratagem)) {
                return ValidationResult::failure(std::move(*p));
            }
        }
        cost = capped_stratagem_cost(own, discounted_cost(state, base, a.discount));
    } else if (a.discount) {
        return ValidationResult::failure("15.01.01 (D-151): no rule changes a stratagem's cost (army rules are off)");
    }
    if (!state.flow.window) {
        // D-099 (M97): the Shoot decision (10.02), where only 15.05 Explosives is used.
        if (a.stratagem != Stratagem::Explosives) return ValidationResult::failure(when_text(a.stratagem));
        if (a.die) return ValidationResult::failure("15.05: Explosives picks no die");
        if (a.model) return ValidationResult::failure("15.05: Explosives selects no model with the stratagem");
        if (auto p = explosives_problem(state, side, a.unit, cost)) return ValidationResult::failure(std::move(*p));
        return ValidationResult::success();
    }
    const StratagemWindow& w = window_of(state);
    if (!is_roll_window(w)) {
        // D-097: a window that follows no roll: the player picks the target, and Heroic Intervention its mode.
        if (a.die) return ValidationResult::failure(rule + ": " + name + " picks no die");
        if (has_modes(a.stratagem) && !a.mode) {
            return ValidationResult::failure("15.11: select Heroic Intervention's mode (Leap to Defend or Into the "
                                             "Fray) before the charge roll");
        }
        if (a.model && !selects_model(a.stratagem)) {
            return ValidationResult::failure(rule + ": " + name + " selects no model with the stratagem");
        }
        if (auto p = problem(state, side, a.stratagem, w, a.unit, a.mode, cost, regardless, a.discount)) {
            return ValidationResult::failure(std::move(*p));
        }
        if (selects_model(a.stratagem)) {
            // 15.03 EFFECT (D-114): "Select one CHARACTER model in your unit", with the stratagem.
            if (!a.model) return ValidationResult::failure("15.03: select the CHARACTER model of " + unit_label(a.unit) +
                                                           " whose melee weapons gain [PRECISION]");
            const std::vector<ModelId> models = epic_challenge_models(*state.find_unit(a.unit));
            if (std::find(models.begin(), models.end(), *a.model) == models.end()) {
                return ValidationResult::failure("15.03: model " + std::to_string(a.model->v) + " is not a CHARACTER model of " +
                                                 unit_label(a.unit) + " with a melee weapon without [PRECISION]");
            }
        }
        return ValidationResult::success();
    }
    if (a.unit != unit_of(w)) {
        return ValidationResult::failure("15.01: this window is for " + unit_label(unit_of(w)) + "'s roll, not " +
                                         unit_label(a.unit) + "'s");
    }
    if (auto p = problem(state, side, a.stratagem, w, std::nullopt, std::nullopt, cost, regardless)) {  // M180 (D-197)
        return ValidationResult::failure(std::move(*p));
    }
    if (a.stratagem == Stratagem::CommandReroll) {
        if (roll_of(w) == RollKind::Charge) {
            if (a.die) return ValidationResult::failure("15.02: a charge roll is re-rolled in full; no die is picked");
            return ValidationResult::success();
        }
        if (!a.die) return ValidationResult::failure("15.02: pick the die of the roll to re-roll");
        if (*a.die >= w.faces.size()) {
            return ValidationResult::failure("15.02: die " + std::to_string(*a.die) + " is not one of the roll's " +
                                             std::to_string(w.faces.size()) + " dice");
        }
        const auto [first, last] = reroll_group(state, w, *a.die);
        for (std::size_t k = first; k < last; ++k) {
            if (contains(w.rerolled, k)) {
                return ValidationResult::failure("D-011: die " + std::to_string(k) +
                                                 " has already been re-rolled (a die is re-rolled only once)");
            }
            if (contains(w.set_dice, k)) {
                return ValidationResult::failure("D-149: die " + std::to_string(k) +
                                                 " was set to a value (01.05.08), so it is not re-rolled (own decision)");
            }
        }
        return ValidationResult::success();
    }
    if (a.die) return ValidationResult::failure(rule + ": " + name + " picks no die");
    if (a.model) return ValidationResult::failure(rule + ": " + name + " selects no model with the stratagem");
    return ValidationResult::success();
}

ValidationResult validate_details(const GameState&, Side, const action::DeclineStratagems&) {
    return ValidationResult::success();
}

// M203 (D-233, CN4): "if this unit was targeted with the X Stratagem this phase": the core stratagem's name is noted on
// each of its targets (UnitPhaseFlags::stratagems), only for a record that reads it.
void note_stratagem_target(GameState& state, const action::UseStratagem& a) {
    if (!is_core_stratagem(a.stratagem) || !any_record(state, &RuleRecord::reads_stratagems)) return;
    const auto note = [&](Unit& u) {
        if (u.id == a.unit || std::find(a.also.begin(), a.also.end(), u.id) != a.also.end()) {
            u.phase_flags.stratagems.emplace_back(stratagem_key(a.stratagem));
        }
    };
    for (Unit& u : state.units) note(u);
    for (Unit& u : state.reserves) note(u);
    for (EmbarkedUnit& e : state.embarked) note(e.unit);
}

namespace {

// Adds the triggered rule `r` to the window `w`, unless it offers it already.
void add_unlisted(StratagemWindow& w, TriggeredRule r) {
    const bool listed = std::any_of(w.triggered.begin(), w.triggered.end(), [&r](const TriggeredRule& x) {
        return x.record == r.record && x.effect == r.effect && x.side == r.side && x.unit == r.unit;
    });
    if (!listed) w.triggered.push_back(std::move(r));
}

// M207 (D-237): a stratagem used among the Command phase's rules that changes the Orders its TARGETs issue (VOX-RELAY's
// embarked OFFICER, FLEXIBLE COMMAND) lets them issue those Orders in this window: their rules that issue Orders are
// heard again, those the window doesn't offer yet added to it.
void offer_orders_again(const GameState& state, Side side, Stratagem s, const std::vector<UnitId>& targets,
                        StratagemWindow& w) {
    if (w.timing != WindowTiming::CommandAbilities) return;
    const std::vector<RecordEffect>& fx = state.army_rules->records.at(stratagem_record(s).value()).effects;
    if (std::none_of(fx.begin(), fx.end(), [](const RecordEffect& e) {
            return std::any_of(e.blocks.begin(), e.blocks.end(),
                               [](const RecordBlock& b) { return std::holds_alternative<RecordOrders>(b); });
        })) {
        return;
    }
    Trigger t;
    t.kind = RecordTrigger::CommandPhase;
    for (TriggeredRule& r : triggered_rules(state, t)) {
        const RecordEffect& e = state.army_rules->records.at(r.record).effects.at(r.effect);
        if (r.side != side || !e.optional || !r.unit || std::find(targets.begin(), targets.end(), *r.unit) == targets.end() ||
            std::none_of(e.steps.begin(), e.steps.end(),
                         [](const RecordStep& st) { return std::holds_alternative<RecordIssueOrder>(st); })) {
            continue;
        }
        add_unlisted(w, std::move(r));
    }
}

}  // namespace

void offer_set_up_rules(GameState& state, UnitId unit) {
    if (!state.flow.reopen_window || state.flow.reopen_window->timing != WindowTiming::EndOfPhase ||
        !any_record(state, &RuleRecord::reads_set_up_phase)) {
        return;
    }
    Trigger t;
    t.kind = RecordTrigger::EndOfPhase;
    for (TriggeredRule& r : triggered_rules(state, t)) {
        const RuleRecord& rec = state.army_rules->records.at(r.record);
        if (r.unit != unit || !rec.reads_set_up_phase || !rec.effects.at(r.effect).optional) continue;
        add_unlisted(*state.flow.reopen_window, std::move(r));
    }
}

void apply_details(GameState& state, Side side, const action::UseStratagem& a, DiceSource& dice, Events& events) {
    // 15.01: 1. select the target; 2. pay the CP; 3. resolve the effect.
    const std::size_t i = side_index(side);
    StratagemRecord& rec = state.stratagems[i];
    // M149 (D-151): 15.01.01: the rule that changes this use's cost is used (01.03.01, once per battle round).
    // M161 (D-167, S1): the opponent's increases first (each its use, within its limit).
    std::vector<UnitId> all_targets{a.unit};
    all_targets.insert(all_targets.end(), a.also.begin(), a.also.end());
    const std::vector<RuleBlockRef> increases = stratagem_increases(state, side, all_targets);
    const int own = stated_cost(state, side, stratagem_base_cost(state, a.stratagem, a.mode), all_targets);  // M167 (D-173)
    int base = own;
    for (const RuleBlockRef& r : increases) base += *record_effect(state, r).stratagem_cost;
    const int cost = capped_stratagem_cost(own, discounted_cost(state, base, a.discount));
    for (const RuleBlockRef& r : increases) {
        // A use is spent only within a limit (01.03.01); without one the increase holds each time (D-167 section 7).
        const RuleLimit limit = record_effect(state, r).limit;
        if (limit != RuleLimit::None) {
            state.rule_uses.push_back(RuleUse{r.record, r.effect, opponent(side), std::nullopt, limit});
        }
    }
    state.command_points[i] -= cost;
    // M176 (D-192, F10): a use that "does not prevent any uses of that stratagem on other units this phase" (Grimnar's
    // Mark) is not counted against 15.01's once per phase.
    if (!a.discount || !record_effect(state, *a.discount).cost_uncounted) rec.used_this_phase.push_back(a.stratagem);
    rec.targeted_this_phase.push_back(a.unit);
    for (const UnitId u : a.also) rec.targeted_this_phase.push_back(u);
    note_stratagem_target(state, a);  // M203 (D-233, CN4)
    // M168b (D-175): a faction stratagem's own once-per-battle restriction too.
    if (once_per_battle(a.stratagem) ||
        (!is_core_stratagem(a.stratagem) &&
         state.army_rules->records.at(*stratagem_record(a.stratagem)).stratagem->once_per_battle)) {
        rec.used_this_battle.push_back(a.stratagem);
    }
    event::StratagemUsed used{side, a.stratagem, a.unit, cost, state.command_points[i], a.mode};
    if (!is_core_stratagem(a.stratagem)) used.name = stratagem_label(state, a.stratagem);
    used.also = a.also;
    if (a.discount) {
        const RecordEffect& e = record_effect(state, *a.discount);
        // M178 (D-195, F8): a "limit_for": "unit" change's use is its target's.
        state.rule_uses.push_back(RuleUse{a.discount->record, a.discount->effect, side,
                                          e.limit_unit ? std::optional<UnitId>(a.unit) : std::nullopt, e.limit});
        // The review of PR 166 (D-195): a change of its own unit's uses (no "units") is used by that unit, the use's
        // target, as D-168's "used" reads it ("If you do: ... hit on unmodified hit rolls of 4+": Sentinel Protocols).
        if (e.trigger && !e.trigger->units &&
            std::any_of(state.army_rules->records.begin(), state.army_rules->records.end(),
                        [](const RuleRecord& r) { return r.reads_used; })) {
            if (Unit* u = state.find_unit(a.unit); u != nullptr) {
                const std::string name = record_name(state, a.discount->record);
                if (!detail::contains(u->phase_flags.rules_used, name)) u->phase_flags.rules_used.push_back(name);
            }
        }
        used.discount = record_name(state, a.discount->record);
        if (!e.steps.empty()) {
            // M168 (D-174): the price of its use, its unit's (Brutal Example's Bodyguard model), resolved once the
            // stratagem's effect is (own decision: queued after it; Codex on PR 125: after the shooting it allows, the
            // rules triggered as its unit is selected to shoot first).
            TriggeredRule r{a.discount->record, a.discount->effect, side, a.unit, {}, {}};
            state.flow.rule_queue.push_back(QueuedRule{std::nullopt, r, true});
        }
    }
    // M181 (D-198, F3): "each time you target this model's unit with a Stratagem" (Power of the Rosette): its rules,
    // resolved once the stratagem's effect is (as a cost change's price); the review of M181: a unit in Strategic
    // Reserves or embarked too (Rapid Ingress).
    if (trigger_in_play(state, RecordTrigger::StratagemTargets)) {
        for (const UnitId target : all_targets) {
            const Unit* u = find_unit_anywhere(state, target);
            if (u == nullptr || u->side != side) continue;
            Trigger t;
            t.kind = RecordTrigger::StratagemTargets;
            t.unit = target;
            for (TriggeredRule& r : triggered_rules(state, t)) {
                state.flow.rule_queue.push_back(QueuedRule{std::nullopt, std::move(r), true});
            }
        }
    }
    events.push_back(std::move(used));
    if (!is_core_stratagem(a.stratagem)) {
        // M149 (D-151): its EFFECT; a window it was used in opens again after its steps (or goes on at once).
        std::vector<UnitId> targets{a.unit};
        targets.insert(targets.end(), a.also.begin(), a.also.end());
        if (!state.flow.window) {
            (void)start_faction_stratagem(state, side, a.stratagem, targets, std::nullopt, events, a.model);
            return;
        }
        StratagemWindow w = *state.flow.window;
        state.flow.window.reset();
        if (start_faction_stratagem(state, side, a.stratagem, targets, w, events, a.model)) return;
        offer_orders_again(state, side, a.stratagem, targets, w);
        state.flow.window = std::move(w);
        continue_window(state, false, events);
        return;
    }
    switch (a.stratagem) {
        case Stratagem::CommandReroll:
            command_reroll(state, a.die, dice, events);
            break;
        case Stratagem::InsaneBravery:
            pass_battle_shock_automatically(state, a.unit, events);
            break;
        case Stratagem::FireOverwatch:
            // 15.08 EFFECT: the unit shoots using snap shooting (the SnapShoot decision follows).
            close_window_for_effect(state, events);
            state.flow.snap_shooter = a.unit;
            return;
        case Stratagem::HeroicIntervention:
            // 15.11 EFFECT: resolve a charge (11.02) in the mode chosen before the charge roll.
            close_window_for_effect(state, events);
            declare_charge(state, a.unit, a.mode, events);
            return;
        case Stratagem::Counteroffensive:
            counteroffensive(state, a.unit);
            break;
        case Stratagem::Explosives:
            // 15.05 EFFECT (D-099): the selection, the roll and the mortal wounds follow; then the Shoot decision again.
            // It answers the Shoot decision, so there is no window to continue.
            start_effect(state, Stratagem::Explosives, a.unit);
            return;
        case Stratagem::CrushingImpact:
            // 15.06 EFFECT (D-099): the window closes, as Fire Overwatch's and Heroic Intervention's do; the effect follows.
            close_window_for_effect(state, events);
            start_effect(state, Stratagem::CrushingImpact, a.unit);
            return;
        case Stratagem::RapidIngress:
            // 15.07 EFFECT (D-112): the window closes, as Fire Overwatch's does; the unit's ingress move follows (20.04).
            close_window_for_effect(state, events);
            state.flow.ingress = a.unit;
            // M174 (D-187, TK1): its use with a token (Teleport Homer): the set-up is within the token's range.
            if (a.discount && !record_effect(state, *a.discount).cost_marker.empty()) state.flow.ingress_marker = a.discount;
            return;
        case Stratagem::EpicChallenge:
            // 15.03 EFFECT (D-114): until the end of the phase, the model's melee weapons have [PRECISION].
            state.find_unit(a.unit)->phase_flags.epic_challenge = a.model.value();
            events.push_back(event::EpicChallengeAccepted{a.unit, *a.model});
            break;
        case Stratagem::Smokescreen:
            // 15.10 EFFECT (D-114): until the end of the phase, the benefit of cover (13.08) against the attacks it names.
            state.find_unit(a.unit)->phase_flags.smokescreen = true;
            events.push_back(event::SmokescreenDeployed{a.unit});
            break;
    }
    continue_window(state, false, events);
}

void apply_details(GameState& state, Side, const action::DeclineStratagems&, DiceSource&, Events& events) {
    continue_window(state, true, events);
}

// ---- M147 (D-149): UseRule, a record's optional re-roll or roll change ----

ValidationResult validate_details(const GameState& state, Side side, const action::UseRule& a) {
    if (!state.flow.window) {
        return ValidationResult::failure("D-149: a rule's re-roll is used just after its roll (app 01.05.02)");
    }
    const StratagemWindow& w = *state.flow.window;
    if (!is_roll_window(w)) {  // M148 (D-150): a triggered rule's use
        if (auto p = triggered_use_problem(state, side, w, a)) return ValidationResult::failure(std::move(*p));
        return ValidationResult::success();
    }
    if (a.unit) return ValidationResult::failure("D-149: a rule's re-roll names no unit");
    const RuleBlockRef ref{a.record, a.effect, a.block};
    if (auto p = rule_problem(state, side, w, ref)) return ValidationResult::failure(std::move(*p));
    const std::string name = record_name(state, ref.record);
    const RecordBlock& b = record_block(state, ref);
    if (a.dice.empty()) return ValidationResult::failure("D-149: pick the dice " + name + " re-rolls or sets");
    const bool one = std::holds_alternative<RecordSetRoll>(b) || std::get<RecordReroll>(b).dice == RecordDice::One;
    if (one && a.dice.size() != 1) {
        return ValidationResult::failure("D-149: " + name + " re-rolls or sets one die (" +
                                         (is_whole_roll(state, w) ? std::string("this roll's dice are added together: its "
                                                                                "first die stands for the whole roll")
                                                                  : std::string("pick it")) +
                                         ")");
    }
    const std::vector<std::size_t> allowed = rule_dice(state, w, b);
    std::vector<std::size_t> seen;
    for (const std::size_t d : a.dice) {
        if (d >= w.faces.size()) {
            return ValidationResult::failure("D-149: die " + std::to_string(d) + " is not one of the roll's " +
                                             std::to_string(w.faces.size()) + " dice");
        }
        if (contains(seen, d)) {
            return ValidationResult::failure("D-149: die " + std::to_string(d) +
                                             " is listed twice (app 01.05.02: a dice is never re-rolled more than once)");
        }
        seen.push_back(d);
        if (contains(allowed, d)) continue;
        if (std::holds_alternative<RecordSetRoll>(b)) {
            return ValidationResult::failure("D-149: die " + std::to_string(d) + " has already been set (01.05.08)");
        }
        if (contains(w.rerolled, d)) {
            return ValidationResult::failure("D-149: die " + std::to_string(d) +
                                             " has already been re-rolled (app 01.05.02: a dice is never re-rolled "
                                             "more than once)");
        }
        if (contains(w.set_dice, d)) {
            return ValidationResult::failure("D-149: die " + std::to_string(d) +
                                             " was set to a value (01.05.08), so it is not re-rolled (own decision)");
        }
        if (const int limit = reroll_face_limit(std::get<RecordReroll>(b).dice); limit != 0 && w.faces[d] > limit) {
            return ValidationResult::failure("D-149: " + name + " re-rolls " + (limit == 1 ? "1s" : "1s and 2s") +
                                             ", and die " + std::to_string(d) + " is a " + std::to_string(w.faces[d]));
        }
        return ValidationResult::failure("D-149: a roll of several dice added together is re-rolled whole (app "
                                         "01.05.02): pick its first die (" +
                                         std::to_string(reroll_group(state, w, d).first) + ")");
    }
    return ValidationResult::success();
}

void apply_details(GameState& state, Side side, const action::UseRule& a, DiceSource& dice, Events& events) {
    StratagemWindow& w = window_of(state);
    if (!is_roll_window(w)) {  // M148 (D-150)
        use_triggered_rule(state, side, a, events);
        if (state.flow.window) continue_window(state, false, events);  // AttackAllocated's window goes on
        return;
    }
    const RuleBlockRef ref{a.record, a.effect, a.block};
    const RecordEffect& e = record_effect(state, ref);
    if (e.limit != RuleLimit::None) state.rule_uses.push_back(use_of(state, ref, side, w));  // 01.03.01
    const RecordBlock& b = record_block(state, ref);
    const std::vector<int> before = w.faces;
    std::vector<std::size_t> changed;
    std::optional<int> set_to;
    if (const auto* x = std::get_if<RecordSetRoll>(&b)) {
        // 01.05.08: the die is set to the value; the rules that take effect had it been rolled take effect.
        const std::size_t d = a.dice.front();
        w.faces[d] = x->value;
        w.set_dice.insert(std::upper_bound(w.set_dice.begin(), w.set_dice.end(), d), d);
        changed.push_back(d);
        set_to = x->value;
    } else {
        // 01.05.02: each die once, before modifiers; a roll of several dice added together in full.
        for (const std::size_t die : a.dice) {
            const auto [first, last] = reroll_group(state, w, die);
            for (std::size_t k = first; k < last; ++k) {
                w.faces[k] = dice.roll_d6();
                w.rerolled.insert(std::upper_bound(w.rerolled.begin(), w.rerolled.end(), k), k);
                changed.push_back(k);
            }
        }
        std::sort(changed.begin(), changed.end());
    }
    events.push_back(event::RollChangedByRule{roll_of(w), unit_of(w), {record_name(state, ref.record)},
                                              std::move(changed), before, w.faces, set_to, rerolled_result(state, w)});
    // M168 (D-174): a Charge roll re-rolled "that targets" units of a filter: the targets include one.
    if (const auto* x = std::get_if<RecordReroll>(&b); x != nullptr && x->charge_target && state.flow.charge) {
        state.flow.charge->target_rule = ref;
    }
    continue_window(state, false, events);
}

}  // namespace detail

bool window_pending(const GameState& state) {
    return state.pending.has_value() && std::holds_alternative<decision::UseStratagems>(state.pending->kind);
}

std::optional<StratagemMoment> window_moment(const GameState& state) {
    // M181b (D-199, W3): the open window's moment, as the engine reads a faction stratagem's WHEN and TARGET there.
    if (!state.flow.window) return std::nullopt;
    return detail::moment_of(*state.flow.window);
}

std::optional<WindowInfo> window_info(const GameState& state) {
    if (!window_pending(state) || !state.flow.window) return std::nullopt;
    const StratagemWindow& w = *state.flow.window;
    WindowInfo info;
    info.timing = w.timing;
    info.roll = w.roll;
    info.unit = w.unit;
    info.side = state.pending->side;
    info.command_points = state.command_points[side_index(info.side)];
    info.faces = w.faces;
    if (!detail::is_roll_window(w)) {
        // D-097: one option per stratagem and mode with a target, its use cost, and the units it can target.
        for (const Stratagem s : detail::kStratagems) {
            if (detail::is_roll_stratagem(s)) continue;
            for (const std::optional<StratagemMode> mode : detail::modes_of(s)) {
                std::vector<UnitId> targets = detail::targets_of(state, info.side, s, w, mode);
                if (targets.empty()) continue;
                std::vector<ModelId> models;  // D-114: 15.03's CHARACTER models (its one target, the window's unit)
                if (selects_model(s)) models = epic_challenge_models(*state.find_unit(targets.front()));
                info.options.push_back(StratagemOption{s, detail::named(s, mode), std::string(stratagem_rule(s)),
                                                       stratagem_use_cost(s, mode), mode, std::move(targets),
                                                       std::move(models)});
            }
        }
        // M149 (D-151): the side's faction stratagems it can use now, with every unit an answer targets.
        for (const Stratagem s : faction_stratagems(state, info.side)) {
            std::vector<GameAction> uses;
            detail::add_faction_uses(state, info.side, s, detail::moment_of(w), uses);
            std::vector<UnitId> targets;
            for (const GameAction& g : uses) {
                const auto& u = std::get<action::UseStratagem>(g);
                if (!detail::contains(targets, u.unit)) targets.push_back(u.unit);
                for (const UnitId x : u.also) {
                    if (!detail::contains(targets, x)) targets.push_back(x);
                }
            }
            if (targets.empty()) continue;
            std::sort(targets.begin(), targets.end(), [](UnitId a, UnitId b) { return a.v < b.v; });
            info.options.push_back(StratagemOption{s, stratagem_label(state, s), "15.01",
                                                   stratagem_base_cost(state, s, std::nullopt), std::nullopt,
                                                   std::move(targets), {}});
        }
        // M148 (D-150): the triggered rules the side can use now (UseRule with the unit).
        for (const TriggeredRule& r : detail::triggered_options(state, info.side, w)) {
            RuleOption o;
            o.ref = RuleBlockRef{r.record, r.effect, 0};
            o.name = record_name(state, r.record);
            o.limit = record_effect(state, o.ref).limit;
            o.unit = r.unit;
            o.triggered = true;
            info.rule_options.push_back(std::move(o));
        }
        return info;
    }
    for (const Stratagem s : detail::kStratagems) {
        if (!detail::is_roll_stratagem(s)) continue;
        // M166 (D-172): offered at its own cost with the opponent's increases (M161), as legal_for lists the use without
        // a 15.01.01 change (one with a change is an answer of its own, StratagemPicks::discounted).
        std::optional<int> cost;
        if (records_in_play(state)) {
            const int own = stated_cost(state, info.side, stratagem_cost(s), {detail::unit_of(w)});  // M167 (D-173)
            cost = capped_stratagem_cost(own, own + stratagem_increase(state, info.side, {detail::unit_of(w)}));
        }
        // M180 (D-197): or usable only with a change that ignores once per phase (as a reaction's targets_of; a change
        // that only lowers the cost is StratagemPicks::discounted's, D-172).
        if (!detail::roll_problem(state, info.side, s, w, cost) ||
            detail::roll_usable_regardless(state, info.side, s, w)) {
            info.options.push_back(StratagemOption{s, std::string(stratagem_name(s)), std::string(stratagem_rule(s)),
                                                   cost.value_or(stratagem_cost(s))});
        }
    }
    // M147 (D-149): the records' optional re-rolls and roll changes of the roll (the roller's).
    for (const RuleBlockRef& ref : detail::rule_options(state, info.side, w)) {
        RuleOption o;
        o.ref = ref;
        o.name = record_name(state, ref.record);
        const RecordBlock& b = record_block(state, ref);
        if (const auto* x = std::get_if<RecordSetRoll>(&b)) {
            o.set_to = x->value;
        } else {
            o.dice = std::get<RecordReroll>(b).dice;
        }
        o.limit = record_effect(state, ref).limit;
        o.pickable.assign(w.faces.size(), false);
        for (const std::size_t d : detail::rule_dice(state, w, b)) {
            const auto [first, last] =
                o.set_to ? std::pair<std::size_t, std::size_t>{d, d + 1} : detail::reroll_group(state, w, d);
            for (std::size_t k = first; k < last; ++k) o.pickable[k] = true;
        }
        o.whole_roll = !o.set_to && detail::is_whole_roll(state, w);
        if (o.dice == RecordDice::Any && !o.set_to) {
            for (const std::size_t d : detail::failed_attack_dice(state, *w.roll, w.batch, w.faces)) {
                if (d < o.pickable.size() && o.pickable[d]) o.failed.push_back(d);
            }
        }
        info.rule_options.push_back(std::move(o));
    }
    const RollKind roll = detail::roll_of(w);
    info.pickable.assign(w.faces.size(), false);
    if (roll != RollKind::Charge && roll != RollKind::BattleShock) {  // M147: 15.02 never re-rolls a battle-shock roll
        for (const std::size_t die : detail::pickable_dice(state, w)) {
            const auto [first, last] = detail::reroll_group(state, w, die);
            for (std::size_t k = first; k < last; ++k) info.pickable[k] = true;
        }
    }
    info.whole_roll = roll == RollKind::Charge;
    if (w.timing == WindowTiming::AfterRoll) info.result = detail::window_roll_result(state);
    if (w.timing == WindowTiming::BeforeRoll) {
        // The unit's player makes the roll (08.03: the active player's units).
        const Unit* u = state.find_unit(detail::unit_of(w));
        info.next_roll =
            detail::describe_roll(state, decision::RollDice{roll, detail::unit_of(w)}, u != nullptr ? u->side : info.side);
    }
    return info;
}

std::optional<std::string> forecast_stratagem_problem(const GameState& state, Side side, Stratagem stratagem,
                                                      WindowTiming timing, std::optional<UnitId> window_unit,
                                                      UnitId target, std::optional<StratagemMode> mode) {
    // D-100 (M98): the window as open_window would build it (no roll, no dice), and the check its offers come from.
    const StratagemWindow w{timing, std::nullopt, window_unit, 0, {}, {}, {}};
    if (detail::is_roll_stratagem(stratagem) || detail::is_roll_window(w)) return detail::when_text(stratagem);
    // D-007 comes first, as in open_window: no window once the battle is over or a side has no models left.
    if (state.result || !detail::side_has_models(state, Side::A) || !detail::side_has_models(state, Side::B)) {
        return std::string("D-007: the battle is over, so no window opens");
    }
    // M167 (D-173): the stated cost multiplied (Striding Colossus), as every cost check of the window reads it.
    std::optional<int> cost;
    if (records_in_play(state)) cost = stated_cost(state, side, stratagem_use_cost(stratagem, mode), {target});
    return detail::reaction_problem(state, side, stratagem, w, target, mode, cost);
}

}  // namespace wh40k::core
