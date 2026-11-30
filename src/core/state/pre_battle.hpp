#pragma once

// M106 (D-108): the Resolve Pre-battle Abilities step (24.31 Scouts, 24.32 Scout Move) and 24.20 Infiltrators' set-up
// distance. Read-only queries for the engine, the client logic and the bots. Deterministic: functions of the state only.

#include <optional>
#include <string>
#include <vector>

#include "core/geometry/units.hpp"
#include "core/state/game_state.hpp"
#include "core/types/ids.hpp"

namespace wh40k::core {

// 24.32 After Moving: "Your unit must be more than 8" horizontally from all enemy units." 24.20: "more than 8"
// horizontally from your opponent's deployment zone and all enemy units".
inline constexpr float kScoutKeepAwayMm = 8.0f * MM_PER_INCH;
inline constexpr float kInfiltratorsKeepAwayMm = 8.0f * MM_PER_INCH;

// D-009: every model of the unit is wholly within its own side's deployment zone (false for a unit with no models).
[[nodiscard]] bool wholly_within_own_deployment_zone(const GameState& state, const Unit& unit);

// 24.31 / 24.32: the unit can make a scout move in the Resolve Pre-battle Abilities step: it has models, a readable
// Scouts instance (every model has it: abilities are per unit, D-105), is wholly within its deployment zone, and every
// model can move (02.02: M '-' can't). M111 (D-113): or a DEDICATED TRANSPORT whose embarked models all have Scouts
// (24.31's third option; scout_move_distance_mm).
[[nodiscard]] bool can_make_scout_move(const GameState& state, const Unit& unit);

// M110 (D-112): 24.31's strategic reserves option: `unit` is in strategic reserves, has models and a readable Scouts
// instance (every model has it), so in the Resolve Pre-battle Abilities step it can be set up wholly within its zone.
[[nodiscard]] bool can_set_up_from_reserves(const GameState& state, const Unit& unit);

// The units of both sides that can make a scout move now, or (M110) be set up from strategic reserves by 24.31, in id
// order (the step's units at its start).
[[nodiscard]] std::vector<UnitId> scout_move_units(const GameState& state);

// D-108: the side that resolves its next pre-battle ability: while both sides have units left, the first-turn player
// when they have resolved no more than the other (FAQ Q54: the players alternate, starting with the player who will take
// the first turn), else the other; once one side has none left, the other resolves the rest. nullopt outside the step
// or with nothing left to resolve.
[[nodiscard]] std::optional<Side> side_to_resolve(const GameState& state);

// Whether `unit` is still to resolve its pre-battle ability (the step is in progress and lists it).
[[nodiscard]] bool pre_battle_pending(const GameState& state, UnitId unit);

// 24.32 After Moving for `unit` where its models stand: each model within 8" of an enemy model (edge to edge, D-009),
// as rule-cited reasons ("24.32: unit 7 must end its scout move more than 8\" horizontally from every enemy unit (model
// 40 is 7.50\" from unit 3)"), the closest pair per enemy unit. Empty when it is more than 8" from every enemy unit.
[[nodiscard]] std::vector<std::string> scout_move_end_problems(const GameState& state, const Unit& unit);

}  // namespace wh40k::core
