// D-081 (M74): the deployment step. The sides alternate setting up one unit at a time (DeployUnits), starting with the
// side that takes the second turn; a unit with no legal spot left counts as destroyed (CannotSetUp). The rules for a
// set-up and the engine's proposals are the read-only queries in core/state/deployment.hpp.

#include <algorithm>
#include <utility>
#include <variant>

#include "core/engine/engine.hpp"
#include "core/engine/internal.hpp"
#include "core/rules/record_effects.hpp"
#include "core/state/transports.hpp"
#include "core/geometry/pose.hpp"
#include "core/state/deployment.hpp"
#include "core/state/queries.hpp"
#include "core/state/reserves.hpp"

namespace wh40k::core::detail {

namespace {

ValidationResult from_problems(std::vector<std::string> problems) {
    ValidationResult r;
    r.reasons = std::move(problems);
    return r;
}

}  // namespace

void start_first_battle_round(GameState& state, DiceSource& dice, Events& events) {
    state.flow.battle_round = 1;
    state.flow.turn_in_round = 0;
    enter_stage(state, Stage::StartOfBattleRound, dice, events);
}

std::optional<PendingDecision> deploy_decision(const GameState& state) {
    if (const std::optional<Side> side = side_to_deploy(state)) return PendingDecision{*side, decision::DeployUnits{}};
    return std::nullopt;
}

// D-004: for the deploying side's units waiting to be set up, in id order, one fully specified action each (its
// proposal, or CannotSetUp when the engine finds no legal spot), then one template each (every model's place open).
std::vector<GameAction> legal_for(const GameState& state, const decision::DeployUnits&) {
    std::vector<GameAction> out;
    if (!state.pending) return out;
    const std::vector<SetUpProposal> proposals = deployment_proposals(state, state.pending->side);
    out.reserve(proposals.size() * 2);
    for (const SetUpProposal& p : proposals) {
        if (p.action) {
            out.push_back(*p.action);
        } else {
            out.push_back(action::CannotSetUp{p.unit});
        }
    }
    for (const SetUpProposal& p : proposals) out.push_back(action::DeployUnit{p.unit, {}});
    return out;
}

ValidationResult validate_details(const GameState& state, Side side, const action::DeployUnit& a) {
    // M111 (D-113): a disembark move's or an emergency disembark move's set-up (18.04, 18.05).
    if (std::holds_alternative<decision::DisembarkSetUp>(state.pending->kind) ||
        std::holds_alternative<decision::EmergencyDisembark>(state.pending->kind)) {
        return validate_disembark_set_up(state, side, a);
    }
    if (const auto* d = std::get_if<decision::SetUpByRule>(&state.pending->kind)) {
        // M168b (D-175): a rule's set-up: that unit, in its step's area.
        if (a.unit != d->unit) {
            return ValidationResult::failure("D-175: " + record_name(state, d->record) + " sets up " + unit_label(d->unit) +
                                             ", not " + unit_label(a.unit));
        }
        return from_problems(set_up_problems(state, side, a));
    }
    if (find_embarked(state, a.unit) != nullptr) {
        return ValidationResult::failure("18.03: " + unit_label(a.unit) + " is embarked within a TRANSPORT: select it to "
                                         "make a disembark move first (StartDisembark)");
    }
    // M110 (D-112): a unit in strategic reserves, or a set-up answering another decision (an ingress move, 24.31).
    if (find_in_reserves(state, a.unit) != nullptr || !std::holds_alternative<decision::DeployUnits>(state.pending->kind)) {
        return validate_reserves_set_up(state, side, a);
    }
    return from_problems(set_up_problems(state, side, a));
}

ValidationResult validate_details(const GameState& state, Side side, const action::CannotSetUp& a) {
    if (std::holds_alternative<decision::EmergencyDisembark>(state.pending->kind)) {
        return validate_emergency_cannot(state, side, a);  // M111 (D-113): 18.05, no model can be set up
    }
    if (const auto* d = std::get_if<decision::SetUpByRule>(&state.pending->kind); d != nullptr && a.unit != d->unit) {
        return ValidationResult::failure("D-175: " + record_name(state, d->record) + " sets up " + unit_label(d->unit) +
                                         ", not " + unit_label(a.unit));
    }
    return from_problems(cannot_set_up_problems(state, side, a.unit));
}

// M168b (D-175): the unit a rule's SetUpByRule decision is setting up. Read from the rule being resolved: the pending
// decision is gone by the time an action is applied (apply_in_place resets it first).
namespace {
bool placed_by_rule(const GameState& state, UnitId unit) {
    return state.flow.rule_running && state.flow.rule_running->placing == std::optional<UnitId>(unit);
}
}  // namespace

// 03.02: the unit's models are placed; it is on the battlefield from now on.
void apply_details(GameState& state, Side side, const action::DeployUnit& a, DiceSource&, Events& events) {
    if (placed_by_rule(state, a.unit)) {
        rule_set_up(state, side, a, events);  // M168b (D-175)
        return;
    }
    if (find_embarked(state, a.unit) != nullptr) {
        apply_disembark_set_up(state, side, a, events);  // M111 (D-113): 18.04 / 18.05
        return;
    }
    if (find_in_reserves(state, a.unit) != nullptr) {
        apply_reserves_set_up(state, side, a, events);  // M110 (D-112): 20.04's ingress move or 24.31's set-up
        return;
    }
    Unit& unit = move_onto_battlefield(state, state.undeployed, a.unit);
    for (const ModelPlacement& p : a.models) {
        Model* m = find_model(unit, p.model);
        m->position = p.position;
        // D-074: a round base has no facing; an oval's is stored modulo 180.
        m->facing_deg = m->base.shape == BaseShape::Round ? 0.0f : footprint_facing_deg(p.facing_deg);
    }
    events.push_back(event::UnitSetUp{a.unit, side});
    report_unreadable_infiltrators(unit, events);  // D-108: an older state's unreadable 24.20, set up without it
}

// D-081: no legal spot was left, so the unit is not set up and counts as destroyed (Rules Appendix: Destroyed): it goes
// into `units` with no models. Its points, starting wounds and starting strength stay as built, so the opponent scores
// its full points (D-076).
void apply_details(GameState& state, Side side, const action::CannotSetUp& a, DiceSource&, Events& events) {
    if (find_embarked(state, a.unit) != nullptr) {
        apply_emergency_cannot(state, side, a, events);  // M111 (D-113): 18.05, every model destroyed
        return;
    }
    if (placed_by_rule(state, a.unit)) {
        rule_not_set_up(state, side, a.unit, events);  // M168b (D-175)
        return;
    }
    if (redeploying_unit(state) == a.unit) {
        return_redeployed_unit(state, side, a.unit, events);  // M150 (D-152)
        return;
    }
    Unit& unit = move_onto_battlefield(state, state.undeployed, a.unit);
    unit.models.clear();
    events.push_back(event::UnitNotSetUp{a.unit, side});
    unit_destroyed(state, a.unit, std::nullopt, false, events);  // before the battle: not recorded (D-121)
}

}  // namespace wh40k::core::detail
