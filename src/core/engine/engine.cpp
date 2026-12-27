#include "core/engine/engine.hpp"

#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>
#include <variant>

#include "core/engine/internal.hpp"
#include "core/state/transports.hpp"

namespace wh40k::core {

namespace detail {

std::string side_label(Side side) { return side == Side::A ? "Side A" : "Side B"; }
std::string unit_label(UnitId id) { return "unit " + std::to_string(id.v); }

}  // namespace detail

namespace {

using detail::Events;

// Which decision each action answers.
bool answers(const DecisionKind& d, const GameAction& a) {
    return std::visit(
        [&d](const auto& act) {
            using T = std::decay_t<decltype(act)>;
            if constexpr (std::is_same_v<T, action::StartMove>)
                return std::holds_alternative<decision::MoveUnits>(d) ||
                       std::holds_alternative<decision::DisembarkedMove>(d);  // D-113: 18.04 Tactical's move
            else if constexpr (std::is_same_v<T, action::ProposeModelMove> || std::is_same_v<T, action::CommitUnitMove> ||
                               std::is_same_v<T, action::ResetUnitMove>)
                return std::holds_alternative<decision::MoveModels>(d);
            else if constexpr (std::is_same_v<T, action::Shoot>)
                return std::holds_alternative<decision::Shoot>(d) || std::holds_alternative<decision::SnapShoot>(d) ||
                       std::holds_alternative<decision::RuleShoot>(d);  // M168b (D-175): a rule's shooting
            else if constexpr (std::is_same_v<T, action::EndShootStep>)
                return std::holds_alternative<decision::Shoot>(d);
            else if constexpr (std::is_same_v<T, action::DeclareCharge> || std::is_same_v<T, action::EndChargeStep>)
                return std::holds_alternative<decision::Charge>(d);
            else if constexpr (std::is_same_v<T, action::StartChargeMove> || std::is_same_v<T, action::SkipChargeMove>)
                return std::holds_alternative<decision::SelectChargeTargets>(d);
            else if constexpr (std::is_same_v<T, action::StartPileIn>)
                return std::holds_alternative<decision::PileIn>(d) || std::holds_alternative<decision::OverrunPileIn>(d);
            else if constexpr (std::is_same_v<T, action::SkipPileIn>) return std::holds_alternative<decision::OverrunPileIn>(d);
            else if constexpr (std::is_same_v<T, action::EndPileIns>) return std::holds_alternative<decision::PileIn>(d);
            else if constexpr (std::is_same_v<T, action::SelectToFight>)
                return std::holds_alternative<decision::SelectUnitToFight>(d) ||
                       std::holds_alternative<decision::ForcedFight>(d);
            else if constexpr (std::is_same_v<T, action::PassFight>)
                return std::holds_alternative<decision::SelectUnitToFight>(d);
            else if constexpr (std::is_same_v<T, action::Fight> || std::is_same_v<T, action::SelectRandomAttackWeapons>)
                return std::holds_alternative<decision::DeclareMeleeAttacks>(d);  // D-104: the random A first
            else if constexpr (std::is_same_v<T, action::RemoveModelForCoherency>)
                return std::holds_alternative<decision::RestoreCoherency>(d);
            else if constexpr (std::is_same_v<T, action::StartConsolidation> ||
                               std::is_same_v<T, action::EndConsolidations>)
                return std::holds_alternative<decision::Consolidate>(d);
            else if constexpr (std::is_same_v<T, action::SelectAttackBatch>)
                return std::holds_alternative<decision::SelectAttackBatch>(d);
            else if constexpr (std::is_same_v<T, action::DeclareAllocationOrder>)
                return std::holds_alternative<decision::DeclareAllocationOrder>(d);
            else if constexpr (std::is_same_v<T, action::OrderCasualties>)
                return std::holds_alternative<decision::OrderCasualties>(d);
            else if constexpr (std::is_same_v<T, action::RerollWoundRolls>)
                return std::holds_alternative<decision::RerollWoundRolls>(d);
            else if constexpr (std::is_same_v<T, action::DeployUnit>)
                // M110 (D-112): also an ingress move (20.04) in Move Units and 15.07's IngressMove, and 24.31's set-up
                // from strategic reserves in the Resolve Pre-battle Abilities step.
                // M111 (D-113): and a disembark move's or an emergency disembark move's set-up (18.04, 18.05).
                return std::holds_alternative<decision::DeployUnits>(d) || std::holds_alternative<decision::MoveUnits>(d) ||
                       std::holds_alternative<decision::IngressMove>(d) ||
                       std::holds_alternative<decision::PreBattleAbilities>(d) ||
                       std::holds_alternative<decision::DisembarkSetUp>(d) ||
                       std::holds_alternative<decision::EmergencyDisembark>(d) ||
                       std::holds_alternative<decision::SetUpByRule>(d);  // M168b (D-175): a rule's set-up
            else if constexpr (std::is_same_v<T, action::CannotSetUp>)
                return std::holds_alternative<decision::DeployUnits>(d) ||
                       std::holds_alternative<decision::EmergencyDisembark>(d) ||  // D-113 (18.05)
                       std::holds_alternative<decision::SetUpByRule>(d);          // D-175
            else if constexpr (std::is_same_v<T, action::RetargetAttacks>)
                return std::holds_alternative<decision::RetargetAttacks>(d);
            else if constexpr (std::is_same_v<T, action::RollDice>)
                return std::holds_alternative<decision::RollDice>(d);  // D-095
            else if constexpr (std::is_same_v<T, action::UseStratagem>)
                // D-096; D-099 (M97): 15.05 Explosives also answers the Shoot decision (10.02).
                // M150 (D-152): and a faction stratagem the Consolidate decision (12.07: Overrun). M181 (D-198, F1): and
                // the Pile In decision (12.03: DEVOUT PUSH), and an Overrun's additional pile-in (12.06; the review of
                // M181).
                return std::holds_alternative<decision::UseStratagems>(d) || std::holds_alternative<decision::Shoot>(d) ||
                       std::holds_alternative<decision::Consolidate>(d) ||
                       std::holds_alternative<decision::PileIn>(d) ||
                       std::holds_alternative<decision::OverrunPileIn>(d);  // 12.06
            else if constexpr (std::is_same_v<T, action::DeclineStratagems>)
                return std::holds_alternative<decision::UseStratagems>(d);  // D-096
            else if constexpr (std::is_same_v<T, action::SelectModelAndEnemy>)
                return std::holds_alternative<decision::SelectModelAndEnemy>(d);  // D-099
            else if constexpr (std::is_same_v<T, action::SelectPrecisionGroup>)
                return std::holds_alternative<decision::SelectPrecisionGroup>(d);  // D-103
            else if constexpr (std::is_same_v<T, action::ChooseAutomaticWounds>)
                return std::holds_alternative<decision::ChooseAutomaticWounds>(d);  // D-104
            else if constexpr (std::is_same_v<T, action::SelectDeadlyDemise>)
                return std::holds_alternative<decision::SelectDeadlyDemise>(d);  // D-106
            else if constexpr (std::is_same_v<T, action::StartScoutMove> || std::is_same_v<T, action::SkipScoutMove>)
                return std::holds_alternative<decision::PreBattleAbilities>(d);  // D-108
            else if constexpr (std::is_same_v<T, action::StartAction>)
                return std::holds_alternative<decision::Shoot>(d);  // D-110: 16.01 at the Shoot step (10.02)
            else if constexpr (std::is_same_v<T, action::Embark> || std::is_same_v<T, action::DeclineEmbark>)
                return std::holds_alternative<decision::Embark>(d);  // D-113 (18.02)
            else if constexpr (std::is_same_v<T, action::StartDisembark>)
                return std::holds_alternative<decision::MoveUnits>(d);  // D-113 (18.04)
            else if constexpr (std::is_same_v<T, action::CancelDisembark>)
                return std::holds_alternative<decision::DisembarkSetUp>(d);  // D-113 (03.02.01)
            else if constexpr (std::is_same_v<T, action::TakeToTheSkies>)
                return std::holds_alternative<decision::TakeToTheSkies>(d);  // D-115 (21.03)
            else if constexpr (std::is_same_v<T, action::GainMobile>)
                return std::holds_alternative<decision::GainMobile>(d);  // D-117 (24.35)
            else if constexpr (std::is_same_v<T, action::RemoveOperationMarker>)
                return std::holds_alternative<decision::RemoveOperationMarker>(d);  // D-122 (16.01)
            else if constexpr (std::is_same_v<T, action::SelectCardItems>)
                return std::holds_alternative<decision::SelectCardItems>(d);  // D-124
            else if constexpr (std::is_same_v<T, action::ChooseAttacker>)
                return std::holds_alternative<decision::ChooseAttacker>(d);  // D-128
            else if constexpr (std::is_same_v<T, action::ChooseSecondaryMissions>)
                return std::holds_alternative<decision::ChooseSecondaryMissions>(d);  // D-129
            else if constexpr (std::is_same_v<T, action::ResolveSecondary>)
                return std::holds_alternative<decision::ResolveSecondary>(d);  // D-129
            else if constexpr (std::is_same_v<T, action::StartSurgeMove> || std::is_same_v<T, action::DeclineSurgeMove>)
                return std::holds_alternative<decision::SurgeMove>(d);  // D-115 (21.02)
            else if constexpr (std::is_same_v<T, action::UseRule>)
                return std::holds_alternative<decision::UseStratagems>(d);  // D-149: a record's re-roll in the window
            else if constexpr (std::is_same_v<T, action::ChooseRuleOption>)
                return std::holds_alternative<decision::ChooseRuleOption>(d);  // D-150
            else if constexpr (std::is_same_v<T, action::SelectRuleTargets>)
                return std::holds_alternative<decision::SelectRuleTargets>(d);  // D-150
            else if constexpr (std::is_same_v<T, action::HealWound>)
                return std::holds_alternative<decision::HealWound>(d);  // D-151
            else if constexpr (std::is_same_v<T, action::Redeploy>)
                return std::holds_alternative<decision::Redeploy>(d);  // D-152 (app 03.02.03)
            else if constexpr (std::is_same_v<T, action::ReturnModel>)
                return std::holds_alternative<decision::ReturnModel>(d);  // D-151
            else if constexpr (std::is_same_v<T, action::StopReturningModels>) {
                const auto* r = std::get_if<decision::ReturnModel>(&d);  // D-151: only "up to"
                return r != nullptr && r->optional;
            }
            else if constexpr (std::is_same_v<T, action::PlaceMarker>)
                return std::holds_alternative<decision::PlaceMarker>(d);  // D-175
            else if constexpr (std::is_same_v<T, action::DeclineRuleShooting>)
                return std::holds_alternative<decision::RuleShoot>(d);  // D-175
            else static_assert(sizeof(T) == 0, "unhandled action");
        },
        a);
}

std::vector<GameEvent> start_game_impl(GameState& state, DiceSource& dice) {
    if (state.flow.stage != Stage::NotStarted) {
        throw std::logic_error("start_game: the game has already started");
    }
    Events events;
    if (is_mission_pack(state)) {
        // M126 (D-128): the Companion's mission sequence: the Attacker and Defender first (step 5), then deployment.
        detail::enter_stage(state, Stage::DetermineRoles, dice, events);
    } else if (!state.undeployed.empty()) {
        // D-081 (amends D-003): units to set up by hand first; battle round 1 starts after the last one.
        detail::enter_stage(state, Stage::Deploy, dice, events);
    } else {
        // D-003: straight into round 1; M106 (D-108): first the Resolve Pre-battle Abilities step if a unit can scout.
        // M150 (D-152): first the Redeploy stage, with a rule that triggers "after both players have deployed".
        detail::after_deployment(state, dice, events);
    }
    detail::advance(state, dice, events);
    return events;
}

// 04 ... 12: the work of an action, on `state` in place, up to the next decision (a RollDice included, D-095).
// Precondition: validated.
std::vector<GameEvent> apply_in_place(GameState& state, Side side, const GameAction& action, DiceSource& dice) {
    Events events;
    state.pending.reset();
    std::visit([&](const auto& a) { detail::apply_details(state, side, a, dice, events); }, action);
    detail::advance(state, dice, events);
    return events;
}

// D-095: the same, then every RollDice that follows answered from the same dice (the roll closure).
std::vector<GameEvent> apply_in_place_rolling(GameState& state, Side side, const GameAction& action, DiceSource& dice) {
    Events events = apply_in_place(state, side, action, dice);
    detail::roll_through(state, dice, events);
    return events;
}

std::vector<GameEvent> start_game_rolling(GameState& state, DiceSource& dice) {
    Events events = start_game_impl(state, dice);
    detail::roll_through(state, dice, events);
    return events;
}

void require_valid(const GameState& state, Side side, const GameAction& action) {
    const ValidationResult v = validate_action(state, side, action);
    if (!v.ok()) {
        throw std::logic_error("apply_action: invalid action: " + v.reasons.front());
    }
}

}  // namespace

// start_game and apply_action change the state in place (so callers' references into it behave as they
// always have) but keep a backup: if the engine throws (a programmer error), the state is restored and
// the exception rethrown, so it is never left half-applied (D-026).
template <typename Work>
std::vector<GameEvent> with_rollback(GameState& state, Work work) {
    GameState backup = state;
    try {
        return work();
    } catch (...) {
        state = std::move(backup);
        throw;
    }
}

// M54: the same with the caller's scratch copy (copy assignment reuses its strings and vectors).
template <typename Work>
std::vector<GameEvent> with_rollback(GameState& state, GameState& backup, Work work) {
    backup = state;
    try {
        return work();
    } catch (...) {
        state = std::move(backup);
        throw;
    }
}

std::vector<GameEvent> start_game(GameState& state) {
    SeededDice dice(state.dice);  // the backup restores the dice position too
    return with_rollback(state, [&] { return start_game_rolling(state, dice); });
}

std::vector<GameEvent> start_game(GameState& state, DiceSource& dice) {
    return with_rollback(state, [&] { return start_game_rolling(state, dice); });
}

std::vector<GameEvent> start_game_paced(GameState& state) {
    SeededDice dice(state.dice);
    return with_rollback(state, [&] { return start_game_impl(state, dice); });
}

std::vector<GameEvent> start_game_paced(GameState& state, DiceSource& dice) {
    return with_rollback(state, [&] { return start_game_impl(state, dice); });
}

Side turn_side(const GameState& state) {
    return state.flow.turn_in_round == 0 ? state.first_turn : opponent(state.first_turn);
}

Side active_side(const GameState& state) {
    switch (state.flow.stage) {
        case Stage::NotStarted:
        case Stage::Deploy:     // D-081: setting the armies up is nobody's turn
        case Stage::PreBattle:  // D-108: nor is the Resolve Pre-battle Abilities step (01.03's exceptions are in turns)
        case Stage::DetermineRoles:      // D-128: nor are the mission sequence's roll-offs
        case Stage::DetermineFirstTurn:
        case Stage::SelectSecondaries:   // D-129: nor is step 6
        case Stage::StartOfBattleRound:
        case Stage::EndOfBattleRound:
        case Stage::GameOver:
            // 01.03: while it is neither player's turn, the player who takes the first turn.
            return state.first_turn;
        default:
            break;
    }
    if (state.flow.activation) {
        // 01.03: while a unit is selected to move/shoot/fight, its controlling player.
        if (const Unit* u = state.find_unit(state.flow.activation->unit)) {
            return u->side;
        }
    }
    return turn_side(state);
}

std::optional<PendingDecision> compute_decision(const GameState& state) {
    if (state.flow.stage == Stage::NotStarted || state.flow.stage == Stage::GameOver) {
        return std::nullopt;
    }
    if (state.flow.window) {
        return detail::window_decision(state);  // D-096: an open window comes first
    }
    if (state.flow.feel_no_pain) {
        return detail::feel_no_pain_decision(state);  // D-106: 24.12's roll for a set of mortal wounds
    }
    if (current_disembark(state) != nullptr && !detail::disembark_waits_for_rules(state)) {
        // D-113: a disembark move, or an emergency disembark (before any deadly demise: 24.08's example).
        if (auto d = detail::disembark_decision(state)) return d;
    }
    if (detail::fight_on_death_in_progress(state)) {
        return detail::fight_on_death_decision(state);  // M151 (D-153): app 05.04.05's D6
    }
    if (detail::deadly_demise_in_progress(state)) {
        // D-106: 24.08 (a decision is always pending while one is resolved: advance ends each before it stops).
        if (auto d = detail::deadly_demise_decision(state)) return d;
    }
    if (state.flow.snap_shooter) {
        return detail::snap_shoot_decision(state);  // D-097: Fire Overwatch's unit shoots next
    }
    if (state.flow.rule_shooter) {
        if (auto d = detail::rule_shoot_decision(state)) return d;  // D-175: a rule's unit shoots next (Guns Blazing)
    }
    if (state.flow.ingress) {
        return detail::ingress_decision(state);  // D-112: Rapid Ingress's unit makes its ingress move next
    }
    if (state.flow.effect) {
        return detail::effect_decision(state);  // D-099: 15.05 / 15.06's effect runs to its end
    }
    if (detail::surge_offer_pending(state)) {
        if (auto d = detail::surge_decision(state)) return d;  // D-115: a surge move offered (21.01)
    }
    if (state.flow.embark_clears_charge) {
        return detail::embark_decision(state);  // D-234: a charge target embarks before the charging unit moves
    }
    if (state.flow.attack) {
        return detail::attack_decision(state);
    }
    if (state.flow.move) {
        return detail::move_decision(state);
    }
    if (state.flow.charge) {
        return detail::charge_decision(state);
    }
    if (state.flow.fight) {
        return detail::fight_decision(state);
    }
    if (!state.flow.forced_fights.empty()) {
        return detail::forced_fight_decision(state);
    }
    if (detail::set_back_up_pending(state)) {
        if (auto d = detail::set_back_up_decision(state)) return d;  // D-175: a model set back up, at the phase's end
    }
    return detail::stage_decision(state);
}

std::vector<GameAction> legal_actions(const GameState& state, Side side) {
    if (!state.pending || state.pending->side != side) {
        return {};
    }
    return std::visit([&state](const auto& d) { return detail::legal_for(state, d); }, state.pending->kind);
}

ValidationResult validate_action(const GameState& state, Side side, const GameAction& action) {
    if (state.flow.stage == Stage::NotStarted) {
        return ValidationResult::failure("07.01: the battle has not started (start_game first)");
    }
    if (state.flow.stage == Stage::GameOver || state.result) {
        return ValidationResult::failure("D-007: the game is over");
    }
    if (!state.pending) {
        throw std::logic_error("validate_action: the game is running but no decision is pending");
    }
    const PendingDecision& pending = *state.pending;
    // M61: the rule as it applies now (06.02 for a casualty decision over mortal wounds, D-072).
    if (side != pending.side) {
        return ValidationResult::failure(std::string(decision_rule(state, pending)) + ": waiting for " +
                                         describe(state, pending) + "; " + detail::side_label(side) + " cannot act now");
    }
    if (!answers(pending.kind, action)) {
        return ValidationResult::failure(std::string(action_rule(action)) + ": " + std::string(action_name(action)) +
                                         " is not possible now; waiting for " + describe(state, pending));
    }
    return std::visit([&](const auto& a) { return detail::validate_details(state, side, a); }, action);
}

std::vector<GameEvent> apply_action(GameState& state, Side side, const GameAction& action, DiceSource& dice) {
    require_valid(state, side, action);
    return with_rollback(state, [&] { return apply_in_place_rolling(state, side, action, dice); });
}

std::vector<GameEvent> apply_action(GameState& state, Side side, const GameAction& action, DiceSource& dice,
                                    GameState& backup) {
    require_valid(state, side, action);
    return with_rollback(state, backup, [&] { return apply_in_place_rolling(state, side, action, dice); });
}

std::vector<GameEvent> apply_action(GameState& state, Side side, const GameAction& action) {
    require_valid(state, side, action);
    SeededDice dice(state.dice);
    return with_rollback(state, [&] { return apply_in_place_rolling(state, side, action, dice); });
}

std::vector<GameEvent> apply_action_paced(GameState& state, Side side, const GameAction& action, DiceSource& dice) {
    require_valid(state, side, action);
    return with_rollback(state, [&] { return apply_in_place(state, side, action, dice); });
}

std::vector<GameEvent> apply_action_paced(GameState& state, Side side, const GameAction& action, DiceSource& dice,
                                          GameState& backup) {
    require_valid(state, side, action);
    return with_rollback(state, backup, [&] { return apply_in_place(state, side, action, dice); });
}

std::vector<GameEvent> apply_action_paced(GameState& state, Side side, const GameAction& action) {
    require_valid(state, side, action);
    SeededDice dice(state.dice);
    return with_rollback(state, [&] { return apply_in_place(state, side, action, dice); });
}

bool roll_pending(const GameState& state) {
    return state.pending.has_value() && std::holds_alternative<decision::RollDice>(state.pending->kind);
}

}  // namespace wh40k::core
