#pragma once

// M108 (D-110): 16.01 Performing Actions as pure queries over GameState: whether a unit is eligible to start an action
// (16.01 Starting an Action, with 10.04-10.07 / 15.09 After Shooting, 09.06 / 09.07 After Moving and 01.07), whether it
// can start a given one now (its STARTS, UNITS and USE LIMIT), and which moves end one (16.01 Completing an Action). The
// engine's part is engine/unit_actions.cpp; the action data is core/state/unit_actions.hpp.

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/rules/move_types.hpp"
#include "core/state/game_state.hpp"

namespace wh40k::core {

// 16.01 Starting an Action: why `unit` is not eligible to start an action, or nullopt if it is. Rule-cited, the first
// reason that applies in 16.01's order (not on the battlefield; AIRCRAFT/FORTIFICATION; battle-shocked, 01.07; OC 0 or
// '-'; engaged unless TITANIC; an advance or fall-back move this turn, 09.06 / 09.07; another action started this turn),
// then 10.04-10.07 / 15.09 After Shooting (it shot this phase).
[[nodiscard]] std::optional<std::string> start_action_eligibility_problem(const GameState& state, const Unit& unit);

// 16.01: why `unit` cannot start action `action` (an index into GameState::actions) now, or nullopt if it can: its
// eligibility above, then the action's STARTS (the unit's player's Shooting phase, at the Shoot step, from its first
// battle round), UNITS (its keywords; within range of an objective) and USE LIMIT (once per turn).
[[nodiscard]] std::optional<std::string> start_action_problem(const GameState& state, const Unit& unit,
                                                              std::size_t action);

// M120 (D-122): the same with the subject the unit starts it with (an action with an ActionSubject needs one; one
// without must have none): the checks above, then the subject's (UNITS: within range of that objective, within that
// terrain area, or an enemy unit within range and visible; its kind, home objective, markers, territory, zone and tag;
// USE LIMIT's different subject this phase), then the card's RESTRICTIONS.
[[nodiscard]] std::optional<std::string> start_action_problem(const GameState& state, const Unit& unit,
                                                              std::size_t action,
                                                              const std::optional<MissionSubject>& subject);

// M120 (D-122): the subjects `unit` can start `action` with now, in index order (objectives and terrain areas) or unit
// order (enemy units); a single nullopt for an action without a subject; empty when it can't start it.
[[nodiscard]] std::vector<std::optional<MissionSubject>> action_subjects(const GameState& state, const Unit& unit,
                                                                         std::size_t action);

// Every (unit, action) `side` can start now (with some subject), in unit order then action order.
[[nodiscard]] std::vector<std::pair<UnitId, std::size_t>> startable_actions(const GameState& state, Side side);

// M120 (D-122): why the unit performing an action does not complete it at the end of the turn (its COMPLETES
// condition: it doesn't control that objective, 14.02's controlling; an enemy unit is within that terrain area), or
// nullopt when it does. Battle-shock and leaving the battlefield are the engine's (16.01, 01.07).
[[nodiscard]] std::optional<std::string> completion_problem(const GameState& state, const Unit& unit);

// M120 (D-122): the client's "objective 1 (Centre)", "terrain area 4 (North-east ruin)", "unit 7".
[[nodiscard]] std::string subject_label(const GameState& state, const MissionSubject& subject);

// 16.01 Completing an Action: "makes a move (excluding pile-in and consolidation moves)". 09.04 Remain Stationary moves
// no model, so it is not a move here (D-110 part 4).
[[nodiscard]] bool move_ends_action(MoveType type);

// 16.01: "If a unit starts an action, until the end of the turn: it is not eligible to shoot (excluding TITANIC units)".
[[nodiscard]] bool action_bars_shooting(const Unit& unit);
// M174b (D-189, AC1): and no record lets the unit shoot after starting an action.
[[nodiscard]] bool action_bars_shooting(const GameState& state, const Unit& unit);
// 01.07: a battle-shocked unit's action "cannot be completed" (FAQ Q16: it stops performing it). M174b (D-189, AC1): not
// for a unit a record lets start an action while battle-shocked (FAQ Q17: it can also continue doing it).
[[nodiscard]] bool battle_shock_ends_action(const GameState& state, const Unit& unit);
// 16.01: "... it is not eligible to declare a charge".
[[nodiscard]] bool action_bars_charge(const Unit& unit);

// M108 (D-110): the actions' data, checked by the scenario loader and the state JSON (DataError, prefixed with
// `where`): each action named, the names distinct, from_battle_round from 1 to 99, within_objective_range only with a
// mission; each performing unit's action and each record's length within GameState::actions, no count below 0.
// M120 (D-122): the names distinct per side (two cards' Sensor Sweep, one per player); an Objective subject needs a
// mission, a TerrainArea subject terrain, the territory conditions a deployment map; tags and markers need mission
// state; an EnemyUnit subject a range above 0 and no marker; the fields of one subject kind only on it; a marker removed
// only at the end of the turn; a performing unit's subject as its action asks, in range.
void check_actions_data(const GameState& state, std::string_view where);

}  // namespace wh40k::core
