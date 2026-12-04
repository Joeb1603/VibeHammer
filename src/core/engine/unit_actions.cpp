// M108 (D-110): 16.01 Performing Actions: a unit starts an action at the Shoot step (its player's decision), performs it
// and completes it at its timing (COMPLETES), unless it makes a move (excluding pile-in and consolidation moves), leaves
// the battlefield or is battle-shocked first (16.01 Completing an Action, 01.07, FAQ Q16). The queries are in
// core/rules/unit_actions.hpp.

#include <string>
#include <utility>

#include "core/engine/engine.hpp"
#include "core/engine/internal.hpp"
#include "core/model/keywords.hpp"
#include "core/rules/unit_actions.hpp"

namespace wh40k::core::detail {

namespace {

ActionRecord& record_of(GameState& state, Side side) {
    ActionRecord& rec = state.action_records[side_index(side)];
    if (rec.started_this_turn.size() < state.actions.size()) rec.started_this_turn.resize(state.actions.size(), 0);
    if (rec.completed.size() < state.actions.size()) rec.completed.resize(state.actions.size(), 0);
    return rec;
}

// 16.01: the action is completed and its EFFECT triggered: the side's record (the effect the engine applies, D-110).
void complete_action(GameState& state, Unit& unit, Events& events) {
    const std::size_t action = unit.performing->action;
    unit.performing.reset();
    ++record_of(state, unit.side).completed[action];
    record_action_completed(state, unit.id, unit.side, action);  // M119 (D-121): per unit and turn
    events.push_back(event::ActionCompleted{unit.id, action, state.actions[action].name});
}

}  // namespace

void append_start_actions(const GameState& state, Side side, std::vector<GameAction>& out) {
    for (const auto& [unit, action] : startable_actions(state, side)) out.push_back(action::StartAction{unit, action});
}

ValidationResult validate_details(const GameState& state, Side side, const action::StartAction& a) {
    const Unit* u = state.find_unit(a.unit);
    if (u == nullptr) return ValidationResult::failure("16.01: " + unit_label(a.unit) + " does not exist");
    if (u->side != side) return ValidationResult::failure("16.01: " + unit_label(a.unit) + " is not a friendly unit");
    if (auto problem = start_action_problem(state, *u, a.action)) return ValidationResult::failure(std::move(*problem));
    return ValidationResult::success();
}

void apply_details(GameState& state, Side, const action::StartAction& a, DiceSource&, Events& events) {
    Unit& u = *state.find_unit(a.unit);
    u.turn_flags.started_action = true;  // 16.01: not eligible to shoot or declare a charge until the end of the turn
    u.performing = PerformingAction{a.action};
    ++record_of(state, u.side).started_this_turn[a.action];  // USE LIMIT
    events.push_back(event::ActionStarted{a.unit, a.action, state.actions[a.action].name});
    if (state.actions[a.action].completes == ActionCompletes::Immediately) complete_action(state, u, events);
}

void end_action(GameState& state, Unit& unit, std::string reason, Events& events) {
    if (!unit.performing) return;
    const std::size_t action = unit.performing->action;
    unit.performing.reset();
    events.push_back(event::ActionNotCompleted{unit.id, action, state.actions.at(action).name, std::move(reason)});
}

void action_after_move(GameState& state, UnitId unit, MoveType type, Events& events) {
    Unit* u = state.find_unit(unit);
    if (u == nullptr || !u->performing || !move_ends_action(type)) return;
    end_action(state, *u, "16.01: " + unit_label(unit) + " made a move (" + std::string(move_type_name(type)) + ')', events);
}

void action_after_battle_shock(GameState& state, Unit& unit, Events& events) {
    if (!unit.performing || !unit.battle_shocked) return;
    // 01.07: "any action it has started cannot be completed"; FAQ Q16: it stops performing it.
    end_action(state, unit, "01.07: " + unit_label(unit.id) + " is battle-shocked", events);
}

void complete_actions_at_end_of_turn(GameState& state, Events& events) {
    for (Unit& u : state.units) {
        if (!u.performing) continue;
        const ActionDefinition& def = state.actions.at(u.performing->action);
        if (def.completes != ActionCompletes::EndOfTurn) continue;
        if (is_destroyed(u)) {
            end_action(state, u, "16.01: " + unit_label(u.id) + " left the battlefield", events);
        } else if (u.battle_shocked) {
            end_action(state, u, "01.07: " + unit_label(u.id) + " is battle-shocked", events);
        } else {
            complete_action(state, u, events);
        }
    }
    // USE LIMIT "once per turn": the turn ends.
    for (ActionRecord& rec : state.action_records) {
        for (int& n : rec.started_this_turn) n = 0;
    }
}

}  // namespace wh40k::core::detail
