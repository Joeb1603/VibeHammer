#include "fallback.hpp"

#include <algorithm>
#include <variant>

#include "casualty_order.hpp"
#include "casualty_plan.hpp"
#include "core/engine/engine.hpp"
#include "core/engine/move_not_made.hpp"
#include "core/engine/movement.hpp"
#include "core/rules/shooting.hpp"
#include "deploy_policy.hpp"
#include "melee_plan.hpp"

namespace wh40k::ai {

namespace {

template <typename A>
std::optional<core::GameAction> first_of(const std::vector<core::GameAction>& legal) {
    for (const core::GameAction& a : legal) {
        if (std::holds_alternative<A>(a) && !core::is_template(a)) return a;
    }
    return std::nullopt;
}

// 09.04: the first Remain Stationary the Move Units step lists (the units on the battlefield, then those in strategic
// reserves, then the embarked ones). M214 (D-245): asked of the engine one by one instead of listing every unit's moves.
std::optional<core::GameAction> remain_stationary(const core::GameState& state) {
    const core::Side side = state.pending->side;
    const auto stays = [&](const core::Unit& u) -> std::optional<core::GameAction> {
        if (u.side != side || u.phase_flags.selected_to_move) return std::nullopt;
        core::GameAction a = core::action::StartMove{u.id, core::MoveType::RemainStationary, std::nullopt};
        if (!core::validate_action(state, side, a).ok()) return std::nullopt;
        return a;
    };
    for (const core::Unit& u : state.units) {
        if (auto a = stays(u)) return a;
    }
    for (const core::Unit& u : state.reserves) {
        if (auto a = stays(u)) return a;
    }
    for (const core::EmbarkedUnit& e : state.embarked) {
        if (auto a = stays(e.unit)) return a;
    }
    return std::nullopt;
}

// The kind's preferred always-legal answer.
std::optional<core::GameAction> preferred(const core::GameState& state, LegalAnswers& legal) {
    using namespace core;
    const DecisionKind& kind = state.pending->kind;
    if (std::holds_alternative<decision::MoveUnits>(kind)) return remain_stationary(state);
    if (std::holds_alternative<decision::MoveModels>(kind)) {
        if (move_end_problems(state).empty()) return action::CommitUnitMove{};
        // M162 (D-168): a rule's move with no model moved that would not stand is not made: commit it. M182b (D-202):
        // a pile-in or consolidation of a rolled distance too (D-198).
        if (commit_not_made(state)) return action::CommitUnitMove{};
        return action::ResetUnitMove{};
    }
    if (std::holds_alternative<decision::Shoot>(kind)) return action::EndShootStep{};
    if (const auto* d = std::get_if<decision::SnapShoot>(&kind)) {
        // M96 (D-097): Fire Overwatch's snap shot can't be skipped: each model's first option at the first option's
        // target (one weapon a model, D-016's fill: 24.07 and 15.09's one target always hold).
        const core::Unit* u = state.find_unit(d->unit);
        if (u == nullptr) return std::nullopt;
        const std::vector<ShotDeclaration> options = shot_options(state, *u, ShootingType::Snap);
        if (options.empty()) return std::nullopt;
        action::Shoot s{d->unit, ShootingType::Snap, {}};
        for (const Model& m : u->models) {
            for (const ShotDeclaration& o : options) {
                if (o.model == m.id && o.target == options.front().target) {
                    s.shots.push_back(o);
                    break;
                }
            }
        }
        return s;
    }
    if (std::holds_alternative<decision::Charge>(kind)) return action::EndChargeStep{};
    if (const auto* d = std::get_if<decision::SelectChargeTargets>(&kind)) return action::SkipChargeMove{d->unit};
    if (std::holds_alternative<decision::PileIn>(kind)) return action::EndPileIns{};
    if (const auto* d = std::get_if<decision::OverrunPileIn>(&kind)) return action::SkipPileIn{d->unit};
    if (std::holds_alternative<decision::SelectUnitToFight>(kind)) {
        if (auto pass = first_of<action::PassFight>(legal.list())) return pass;
        return first_of<action::SelectToFight>(legal.list());
    }
    if (std::holds_alternative<decision::ForcedFight>(kind)) return first_of<action::SelectToFight>(legal.list());
    if (const auto* d = std::get_if<decision::DeclareMeleeAttacks>(&kind)) {
        // M102 (D-104): a random A is rolled first (the weapons the engine offers), then the fight is declared.
        if (auto roll = first_of<action::SelectRandomAttackWeapons>(legal.list())) return roll;
        return client::MeleePlan(state, d->unit).expand();
    }
    if (std::holds_alternative<decision::Consolidate>(kind)) return action::EndConsolidations{};
    if (const auto* d = std::get_if<decision::RestoreCoherency>(&kind)) {
        // D-058 (M47): the default order's first model, else the first offered.
        if (const std::optional<ModelId> m = client::default_coherency_removal(state, d->unit)) {
            return action::RemoveModelForCoherency{d->unit, *m};
        }
        return first_of<action::RemoveModelForCoherency>(legal.list());
    }
    if (std::holds_alternative<decision::SelectAttackBatch>(kind)) return first_of<action::SelectAttackBatch>(legal.list());
    if (std::holds_alternative<decision::DeclareAllocationOrder>(kind)) {
        return first_of<action::DeclareAllocationOrder>(legal.list());
    }
    if (const auto* d = std::get_if<decision::OrderCasualties>(&kind)) {
        return client::CasualtyPlan(state, d->target).action();
    }
    // 24.38 (D-072): re-roll every failed wound roll (listed first).
    if (std::holds_alternative<decision::RerollWoundRolls>(kind)) return first_of<action::RerollWoundRolls>(legal.list());
    // 24.28 (M101, D-103): the first visible CHARACTER (listed first), or none when there is none.
    if (std::holds_alternative<decision::SelectPrecisionGroup>(kind)) {
        return first_of<action::SelectPrecisionGroup>(legal.list());
    }
    // 24.23 (M102, D-104): every critical hit wounds automatically (listed first).
    if (std::holds_alternative<decision::ChooseAutomaticWounds>(kind)) {
        return first_of<action::ChooseAutomaticWounds>(legal.list());
    }
    // 04.03.03 (M92, D-093): the first offered new target (every lost weapon that can target it).
    if (std::holds_alternative<decision::RetargetAttacks>(kind)) return first_of<action::RetargetAttacks>(legal.list());
    // D-081 (M74): the lowest-id unit at the engine's proposal, or CannotSetUp when it has no legal spot.
    if (std::holds_alternative<decision::DeployUnits>(kind)) {
        if (auto d = deploy_policy(state, state.pending->side, legal.list())) return d->action;
        return std::nullopt;
    }
    // D-095 (M94): make the roll (its one answer). GameSession rolls for a bot's side itself, so the bot only meets one
    // when a roll is pending after a load or an undo.
    if (const auto* d = std::get_if<decision::RollDice>(&kind)) return action::RollDice{d->roll, d->unit};
    if (std::holds_alternative<decision::UseStratagems>(kind)) return action::DeclineStratagems{};  // M95 (D-096)
    // M97 (D-099): 15.05 / 15.06's selection: the first legal pair (model order, then unit order).
    if (std::holds_alternative<decision::SelectModelAndEnemy>(kind)) {
        return first_of<action::SelectModelAndEnemy>(legal.list());
    }
    // M104 (D-106): 24.02 for 24.08: the first Deadly Demise instance (datasheet order).
    if (std::holds_alternative<decision::SelectDeadlyDemise>(kind)) return first_of<action::SelectDeadlyDemise>(legal.list());
    // M111 (D-113): don't embark; a disembark's set-up at the engine's proposal, else cancel (or, for an emergency
    // disembark with nothing to place, CannotSetUp); a Tactical Disembark's move is a Normal move.
    if (std::holds_alternative<decision::Embark>(kind)) {
        if (auto d = first_of<action::DeclineEmbark>(legal.list())) return d;
        return first_of<action::Embark>(legal.list());  // M174b (D-189, TP1): a rule's embark, no choice but the TRANSPORT
    }
    if (std::holds_alternative<decision::DisembarkSetUp>(kind) || std::holds_alternative<decision::EmergencyDisembark>(kind)) {
        if (auto d = first_of<action::DeployUnit>(legal.list())) return d;
        if (auto c = first_of<action::CancelDisembark>(legal.list())) return c;
        return first_of<action::CannotSetUp>(legal.list());
    }
    if (std::holds_alternative<decision::DisembarkedMove>(kind)) return first_of<action::StartMove>(legal.list());
    // M113 (D-115): stay on the ground (listed first); no surge move.
    if (std::holds_alternative<decision::TakeToTheSkies>(kind)) return first_of<action::TakeToTheSkies>(legal.list());
    // M115 (D-117): don't gain MOBILE (listed first).
    if (std::holds_alternative<decision::GainMobile>(kind)) return first_of<action::GainMobile>(legal.list());
    if (std::holds_alternative<decision::SurgeMove>(kind)) return first_of<action::DeclineSurgeMove>(legal.list());
    // M120 (D-122): Sensor Sweep's marker: the first one (the bot starts no action, D-110; met only after a load).
    if (std::holds_alternative<decision::RemoveOperationMarker>(kind)) {
        return first_of<action::RemoveOperationMarker>(legal.list());
    }
    // M122 (D-124): a mission card's selection: the first answer (the most items, the first candidates; M134 values it).
    if (std::holds_alternative<decision::SelectCardItems>(kind)) return first_of<action::SelectCardItems>(legal.list());
    // M126 (D-128): the roll-off's winner: itself the Attacker (listed first; M134 values it).
    if (std::holds_alternative<decision::ChooseAttacker>(kind)) return first_of<action::ChooseAttacker>(legal.list());
    // M127 (D-129): Tactical missions; keep a card drawn; no swap; achieve (gain the VP); no discards (each listed
    // first; M134 values them).
    if (std::holds_alternative<decision::ChooseSecondaryMissions>(kind)) {
        return first_of<action::ChooseSecondaryMissions>(legal.list());
    }
    if (std::holds_alternative<decision::ResolveSecondary>(kind)) return first_of<action::ResolveSecondary>(legal.list());
    // M148 (D-150): a triggered rule's choice and selection: the first listed (D-136's way; M154's chooser values them
    // with its rule_choices key on, off by default, D-156).
    if (std::holds_alternative<decision::ChooseRuleOption>(kind)) return first_of<action::ChooseRuleOption>(legal.list());
    if (std::holds_alternative<decision::SelectRuleTargets>(kind)) return first_of<action::SelectRuleTargets>(legal.list());
    // M149 (D-151): a heal's model and a returned model's set-up: the first listed (StopReturningModels first where the
    // return is "up to"; M154, D-156: positional, not weighed; normal_answer returns a model its own use returns).
    if (std::holds_alternative<decision::HealWound>(kind)) return first_of<action::HealWound>(legal.list());
    if (std::holds_alternative<decision::ReturnModel>(kind)) {
        if (!legal.list().empty()) return legal.list().front();
    }
    // M150 (D-152): a redeploy: no unit (listed first; M154, D-156: positional, not weighed).
    if (std::holds_alternative<decision::Redeploy>(kind)) return first_of<action::Redeploy>(legal.list());
    // M168b (D-175): a rule's set-up and marker at the engine's proposal (positional, not weighed), else CannotSetUp.
    if (std::holds_alternative<decision::SetUpByRule>(kind)) {
        if (auto d = first_of<action::DeployUnit>(legal.list())) return d;
        return first_of<action::CannotSetUp>(legal.list());
    }
    if (std::holds_alternative<decision::PlaceMarker>(kind)) return first_of<action::PlaceMarker>(legal.list());
    if (const auto* d = std::get_if<decision::RuleShoot>(&kind)) {
        // M168b (D-175): a rule's shooting (Guns Blazing) at its one target: every weapon that can, else one weapon a
        // model, else no shooting.
        const Unit* u = state.find_unit(d->unit);
        for (const GameAction& l : legal.list()) {
            const auto* t = std::get_if<action::Shoot>(&l);
            if (u == nullptr || t == nullptr || t->unit != d->unit) continue;
            std::vector<ShotDeclaration> options = shot_options(state, *u, t->type);
            // M203 (D-233, ST3): a rule's shooting at any target names its own unit (no restriction).
            if (d->target != d->unit) {
                std::erase_if(options, [d](const ShotDeclaration& o) { return o.target != d->target; });
            }
            for (const bool every : {true, false}) {
                action::Shoot s{d->unit, t->type, {}};
                for (const ShotDeclaration& o : options) {
                    const bool taken = std::any_of(s.shots.begin(), s.shots.end(), [&](const ShotDeclaration& x) {
                        return x.model == o.model && (!every || x.weapon_index == o.weapon_index);
                    });
                    if (!taken) s.shots.push_back(o);
                }
                if (!s.shots.empty() && validate_action(state, state.pending->side, s).ok()) return s;
            }
        }
        return first_of<action::DeclineRuleShooting>(legal.list());
    }
    return std::nullopt;
}

// Accepted by the engine, and (for a commit) not going to send the models back (D-054: no silent reverts).
std::optional<std::string> problem(const core::GameState& state, core::Side side, const core::GameAction& a) {
    if (core::is_template(a)) return std::string("D-054: ") + std::string(core::action_name(a)) + " is a template";
    const core::ValidationResult v = core::validate_action(state, side, a);
    if (!v.ok()) return v.reasons.front();
    // M182b (D-202): a rule's move or a rolled fight move with no model moved that would not stand is not made
    // (D-168, D-198): that commit ends the move, it is no revert.
    if (std::holds_alternative<core::action::CommitUnitMove>(a) && !core::commit_not_made(state)) {
        const std::vector<std::string> p = core::move_end_problems(state);
        if (!p.empty()) return p.front();
    }
    return std::nullopt;
}

}  // namespace

const std::vector<core::GameAction>& LegalAnswers::list() {
    if (given_ != nullptr) return *given_;
    if (!listed_) listed_ = core::legal_actions(state_, state_.pending->side);
    return *listed_;
}

std::optional<core::GameAction> preferred_answer(const core::GameState& state, const std::vector<core::GameAction>& legal) {
    LegalAnswers answers(state, legal);
    return preferred_answer(state, answers);
}

std::optional<core::GameAction> preferred_answer(const core::GameState& state, LegalAnswers& legal) {
    if (!state.pending) return std::nullopt;
    return preferred(state, legal);
}

FallbackResult fallback_action(const core::GameState& state, core::Side side) {
    FallbackResult out;
    if (!state.pending || state.pending->side != side) {
        out.problems.push_back("D-054: the bot has no decision to answer");
        return out;
    }
    LegalAnswers legal(state);
    std::vector<core::GameAction> candidates;
    if (auto p = preferred(state, legal)) candidates.push_back(*p);
    for (const core::GameAction& a : legal.list()) {
        if (!core::is_template(a)) candidates.push_back(a);
    }
    for (const core::GameAction& a : candidates) {
        if (auto why = problem(state, side, a)) {
            out.problems.push_back(std::string(core::action_name(a)) + ": " + *why);
            continue;
        }
        out.action = a;
        out.reason = "Fallback: " + std::string(core::action_name(a));
        out.problems.clear();
        return out;
    }
    if (candidates.empty()) out.problems.push_back("D-054: no legal action to fall back on");
    return out;
}

bool LoopGuard::visit(std::uint64_t state_hash) {
    if (seen_.size() > (1u << 16)) seen_.clear();  // bounded; a game has far fewer decisions
    return ++seen_[state_hash] >= kLoopLimit;
}

}  // namespace wh40k::ai
