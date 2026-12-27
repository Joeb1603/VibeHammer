// M108 (D-110): 16.01 Performing Actions: a unit starts an action at the Shoot step (its player's decision), performs it
// and completes it at its timing (COMPLETES), unless it makes a move (excluding pile-in and consolidation moves), leaves
// the battlefield or is battle-shocked first (16.01 Completing an Action, 01.07, FAQ Q16). The queries are in
// core/rules/unit_actions.hpp. M120 (D-122): the mission pack's actions: a subject selected at the start, COMPLETES'
// conditions, and the EFFECT's tags and operation markers (core/engine/mission_state.hpp), with a marker's removal as
// its player's decision in the End of Turn step.

#include <stdexcept>
#include <string>
#include <utility>

#include "core/engine/action_forecast.hpp"
#include "core/engine/engine.hpp"
#include "core/engine/internal.hpp"
#include "core/engine/mission_state.hpp"
#include "core/model/keywords.hpp"
#include "core/rules/unit_actions.hpp"
#include "core/state/mission_queries.hpp"

namespace wh40k::core::detail {

namespace {

ActionRecord& record_of(GameState& state, Side side) {
    ActionRecord& rec = state.action_records[side_index(side)];
    if (rec.started_this_turn.size() < state.actions.size()) rec.started_this_turn.resize(state.actions.size(), 0);
    if (rec.completed.size() < state.actions.size()) rec.completed.resize(state.actions.size(), 0);
    return rec;
}

// 16.01: the action is completed and its EFFECT triggered: the side's record (the effect the engine applies, D-110);
// M120 (D-122): then the card's effects on its subject, in the card's order: its tag, its operation marker, and the
// marker it removes (`marker`, the player's selection).
void complete_action(GameState& state, Unit& unit, Events& events, std::optional<std::size_t> marker = std::nullopt) {
    const std::size_t action = unit.performing->action;
    const std::optional<MissionSubject> subject = unit.performing->subject;
    unit.performing.reset();
    ++record_of(state, unit.side).completed[action];
    record_action_completed(state, unit.id, unit.side, action);  // M119 (D-121): per unit and turn
    events.push_back(event::ActionCompleted{unit.id, action, state.actions[action].name});
    const ActionDefinition& def = state.actions[action];
    if (!def.effect_tag.empty() && subject) {
        MissionTag tag;
        tag.name = def.effect_tag;
        tag.subject = *subject;
        tag.owner = unit.side;
        tag.lifetime = def.effect_tag_lifetime;
        events.push_back(add_tag(state, std::move(tag)));
    }
    if (def.effect_place_marker && subject) events.push_back(place_operation_marker(state, unit.side, *subject));
    if (def.effect_remove_marker && marker) events.push_back(remove_operation_marker(state, *marker));
}

// M120 (D-122): an End of Turn completion that would succeed (on the battlefield, not battle-shocked, its COMPLETES
// condition met).
bool completes_now(const GameState& state, const Unit& u) {
    return u.performing && state.actions.at(u.performing->action).completes == ActionCompletes::EndOfTurn &&
           !is_destroyed(u) && !battle_shock_ends_action(state, u) && !completion_problem(state, u);
}

}  // namespace

void append_start_actions(const GameState& state, Side side, std::vector<GameAction>& out) {
    for (const auto& [unit, action] : startable_actions(state, side)) {
        // M120 (D-122): one answer per subject the unit can start it with.
        for (const std::optional<MissionSubject>& s : action_subjects(state, *state.find_unit(unit), action)) {
            out.push_back(action::StartAction{unit, action, s});
        }
    }
}

ValidationResult validate_details(const GameState& state, Side side, const action::StartAction& a) {
    const Unit* u = state.find_unit(a.unit);
    if (u == nullptr) return ValidationResult::failure("16.01: " + unit_label(a.unit) + " does not exist");
    if (u->side != side) return ValidationResult::failure("16.01: " + unit_label(a.unit) + " is not a friendly unit");
    if (auto problem = start_action_problem(state, *u, a.action, a.subject)) {
        return ValidationResult::failure(std::move(*problem));
    }
    return ValidationResult::success();
}

void apply_details(GameState& state, Side, const action::StartAction& a, DiceSource&, Events& events) {
    Unit& u = *state.find_unit(a.unit);
    u.turn_flags.started_action = true;  // 16.01: not eligible to shoot or declare a charge until the end of the turn
    u.performing = PerformingAction{a.action, a.subject};
    ActionRecord& rec = record_of(state, u.side);
    ++rec.started_this_turn[a.action];  // USE LIMIT
    // M120 (D-122): USE LIMIT's "a different objective" this phase.
    if (state.actions[a.action].different_subject && a.subject) rec.subjects_this_phase.push_back({a.action, *a.subject});
    events.push_back(event::ActionStarted{a.unit, a.action, state.actions[a.action].name});
    if (state.actions[a.action].completes == ActionCompletes::Immediately) complete_action(state, u, events);
}

std::optional<PendingDecision> remove_marker_decision(const GameState& state) {
    if (state.actions.empty() || markers_on_battlefield(state) == 0) return std::nullopt;
    for (const Unit& u : state.units) {
        if (!completes_now(state, u) || !state.actions[u.performing->action].effect_remove_marker) continue;
        return PendingDecision{u.side, decision::RemoveOperationMarker{u.id, u.performing->action}};
    }
    return std::nullopt;
}

std::vector<GameAction> legal_for(const GameState& state, const decision::RemoveOperationMarker& d) {
    std::vector<GameAction> out;
    const int n = markers_on_battlefield(state);
    for (int i = 0; i < n; ++i) out.push_back(action::RemoveOperationMarker{d.unit, static_cast<std::size_t>(i)});
    return out;
}

ValidationResult validate_details(const GameState& state, Side, const action::RemoveOperationMarker& a) {
    const auto& d = std::get<decision::RemoveOperationMarker>(state.pending->kind);
    if (a.unit != d.unit) {
        return ValidationResult::failure("16.01: the decision is unit " + std::to_string(d.unit.v) + "'s action, not " +
                                         unit_label(a.unit) + "'s");
    }
    if (a.marker >= static_cast<std::size_t>(markers_on_battlefield(state))) {
        return ValidationResult::failure("16.01: there is no operation marker " + std::to_string(a.marker) +
                                         " on the battlefield (D-121)");
    }
    return ValidationResult::success();
}

void apply_details(GameState& state, Side, const action::RemoveOperationMarker& a, DiceSource&, Events& events) {
    complete_action(state, *state.find_unit(a.unit), events, a.marker);
}

void end_phase_actions(GameState& state) {
    for (ActionRecord& rec : state.action_records) rec.subjects_this_phase.clear();  // M120 (D-122): "this phase"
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
    orders_after_battle_shock(state, unit, events);  // M202 (D-232, OR1)
    if (!unit.performing || !battle_shock_ends_action(state, unit)) return;
    // 01.07: "any action it has started cannot be completed"; FAQ Q16: it stops performing it (M174b, D-189: unless a
    // record lets it start one while battle-shocked, FAQ Q17).
    end_action(state, unit, "01.07: " + unit_label(unit.id) + " is battle-shocked", events);
}

void complete_actions_at_end_of_turn(GameState& state, Events& events) {
    for (Unit& u : state.units) {
        if (!u.performing) continue;
        const ActionDefinition& def = state.actions.at(u.performing->action);
        if (def.completes != ActionCompletes::EndOfTurn) continue;
        if (is_destroyed(u)) {
            end_action(state, u, "16.01: " + unit_label(u.id) + " left the battlefield", events);
        } else if (battle_shock_ends_action(state, u)) {
            end_action(state, u, "01.07: " + unit_label(u.id) + " is battle-shocked", events);
        } else if (auto problem = completion_problem(state, u)) {
            end_action(state, u, std::move(*problem), events);  // M120 (D-122): COMPLETES' condition is not met
        } else {
            complete_action(state, u, events);  // M120: a marker removal with no marker on the battlefield removes none
        }
    }
    // USE LIMIT "once per turn": the turn ends.
    for (ActionRecord& rec : state.action_records) {
        for (int& n : rec.started_this_turn) n = 0;
    }
}

}  // namespace wh40k::core::detail

namespace wh40k::core {

void complete_action_on_scratch(GameState& scratch, UnitId unit, std::size_t action,
                                const std::optional<MissionSubject>& subject, std::optional<std::size_t> marker) {
    Unit* u = scratch.find_unit(unit);
    if (u == nullptr || action >= scratch.actions.size()) {
        throw std::logic_error("D-293: complete_action_on_scratch needs a unit on the battlefield and an action");
    }
    u->performing = PerformingAction{action, subject};
    detail::Events events;
    detail::complete_action(scratch, *u, events, marker);
}

}  // namespace wh40k::core
