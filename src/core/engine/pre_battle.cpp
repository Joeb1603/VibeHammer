// M106 (D-108): the Resolve Pre-battle Abilities step (24.31 Scouts, 24.32 Scout Move), after deployment and before
// battle round 1. The players alternate one unit at a time, starting with the player who takes the first turn (FAQ
// Q54); each unit with Scouts wholly within its deployment zone makes a scout move (MoveType::Scout, through the usual
// MoveModels sub-machine) or not. The queries are in core/state/pre_battle.hpp.

#include <algorithm>
#include <string>

#include "core/engine/engine.hpp"
#include "core/engine/internal.hpp"
#include "core/rules/core_abilities.hpp"
#include "core/state/pre_battle.hpp"
#include "core/state/deployment.hpp"
#include "core/state/queries.hpp"
#include "core/state/reserves.hpp"

namespace wh40k::core::detail {

namespace {

// The unit's pre-battle ability is resolved: it leaves the step's list and counts for its side.
void resolve(GameState& state, UnitId unit, Side side) {
    PreBattleStep& step = state.flow.pre_battle.value();
    std::erase(step.units, unit);
    step.resolved[side_index(side)] += 1;
}

// Why `side` can't resolve `unit`'s pre-battle ability now, or nullopt.
std::optional<std::string> unit_problem(const GameState& state, Side side, UnitId id, const char* rule) {
    const Unit* u = state.find_unit(id);
    if (u == nullptr) u = find_in_reserves(state, id);  // M110 (D-112): 24.31's strategic reserves option
    if (u == nullptr) return std::string(rule) + ": " + unit_label(id) + " does not exist";
    if (u->side != side) return std::string(rule) + ": " + unit_label(id) + " is not a friendly unit";
    if (!pre_battle_pending(state, id)) {
        return std::string(rule) + ": " + unit_label(id) + " has no pre-battle ability left to resolve (24.31)";
    }
    return std::nullopt;
}

}  // namespace

void start_pre_battle_or_first_round(GameState& state, DiceSource& dice, Events& events) {
    report_unreadable_scouts(state, events);  // D-108: an older state's "Scouts" without its X
    std::vector<UnitId> units = scout_move_units(state);
    if (units.empty()) {
        start_first_battle_round(state, dice, events);  // no unit can make a scout move: as before M106
        return;
    }
    state.flow.pre_battle = PreBattleStep{std::move(units), {}};
    enter_stage(state, Stage::PreBattle, dice, events);
}

std::optional<PendingDecision> pre_battle_decision(const GameState& state) {
    if (const std::optional<Side> side = side_to_resolve(state)) {
        return PendingDecision{*side, decision::PreBattleAbilities{}};
    }
    return std::nullopt;
}

// D-004: for the deciding side's units still to resolve, in id order: the skip first (so the first legal action, which
// the fallback takes, changes nothing), then the scout move.
std::vector<GameAction> legal_for(const GameState& state, const decision::PreBattleAbilities&) {
    std::vector<GameAction> out;
    if (!state.pending || !state.flow.pre_battle) return out;
    for (const UnitId id : state.flow.pre_battle->units) {
        if (const Unit* r = find_in_reserves(state, id)) {
            // M110 (D-112): 24.31's strategic reserves option: stay there (the skip), or set it up wholly within the zone
            // (the engine's proposal, then the template).
            if (r->side != state.pending->side) continue;
            out.push_back(action::SkipScoutMove{id});
            if (auto p = propose_set_up(state, id)) out.push_back(std::move(*p));
            out.push_back(action::DeployUnit{id, {}});
            continue;
        }
        const Unit* u = state.find_unit(id);
        if (u == nullptr || u->side != state.pending->side) continue;
        out.push_back(action::SkipScoutMove{id});
        if (can_make_scout_move(state, *u)) out.push_back(action::StartScoutMove{id});
    }
    return out;
}

ValidationResult validate_details(const GameState& state, Side side, const action::StartScoutMove& a) {
    if (auto p = unit_problem(state, side, a.unit, "24.32")) return ValidationResult::failure(*p);
    if (find_in_reserves(state, a.unit) != nullptr) {
        // M110 (D-112): 24.31 "you can do one of the following": in strategic reserves, its option is the set-up.
        return ValidationResult::failure("24.31: " + unit_label(a.unit) + " is in strategic reserves: it can be set up "
                                         "wholly within its deployment zone (or stay there), not make a scout move");
    }
    const Unit& u = *state.find_unit(a.unit);
    if (!wholly_within_own_deployment_zone(state, u)) {
        return ValidationResult::failure("24.32: " + unit_label(a.unit) +
                                         " is not wholly within its deployment zone, so it can't make a scout move");
    }
    if (!can_make_scout_move(state, u)) {
        return ValidationResult::failure("02.02: " + unit_label(a.unit) + " has a model with M '-' and cannot move");
    }
    return ValidationResult::success();
}

ValidationResult validate_details(const GameState& state, Side side, const action::SkipScoutMove& a) {
    if (auto p = unit_problem(state, side, a.unit, "24.31")) return ValidationResult::failure(*p);
    return ValidationResult::success();
}

// 24.32 Effect: the unit moves as described in Moving (03); 03.01: its models one at a time (MoveModels).
void apply_details(GameState& state, Side, const action::StartScoutMove& a, DiceSource& dice, Events& events) {
    begin_move(state, action::StartMove{a.unit, MoveType::Scout, std::nullopt}, dice, events);
}

// 24.31 "you can": no scout move; the unit's pre-battle ability is resolved, and its player's turn is used.
void apply_details(GameState& state, Side side, const action::SkipScoutMove& a, DiceSource&, Events& events) {
    resolve(state, a.unit, side);
    events.push_back(event::ScoutMoveSkipped{a.unit, side});
}

void scout_move_committed(GameState& state, UnitId unit) {
    const Unit* u = state.find_unit(unit);
    if (u == nullptr) return;
    resolve(state, unit, u->side);
}

}  // namespace wh40k::core::detail
