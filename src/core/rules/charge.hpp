#pragma once

// 11 Charge phase rules as pure queries over GameState: who may declare a charge (11.02), which enemy
// units can be charge targets (11.04 Before Moving) and the charge move's While/After Moving
// conditions (11.04). The engine runs the charge through engine/charge.cpp and the movement
// sub-machine (engine/movement.cpp).

#include <optional>
#include <span>
#include <string>
#include <vector>

#include "core/geometry/pose.hpp"
#include "core/state/game_state.hpp"
#include "core/state/stratagems.hpp"

namespace wh40k::core {

// 11.02: a unit must be within 12" of one or more enemy units to declare a charge; charge targets
// must also be within 12" (11.04 Before Moving).
inline constexpr float kChargeRangeInches = 12.0f;

// 11.02 Declare Charge: why `unit` is not eligible to declare a charge now, or nullopt if it is.
// Rule-cited.
[[nodiscard]] std::optional<std::string> declare_charge_problem(const GameState& state, const Unit& unit);

// M166 (D-172): [HARPOONED]'s bonus to the unit's charge rolls.
inline constexpr int kHarpoonBonus = 2;
// M166 (D-172): the enemy MONSTER and VEHICLE units `unit` can use [HARPOONED] on as it declares a charge: hit by an
// attack made by one of its [HARPOONED] weapons this turn (UnitTurnFlags::harpooned), on the battlefield, within 12" of
// it and selectable as its charge target (23.04), in the order first hit.
[[nodiscard]] std::vector<UnitId> harpoon_targets(const GameState& state, const Unit& unit);
// M166 (D-172): why `unit` can't use [HARPOONED] on `target` as it declares a charge, or nullopt.
[[nodiscard]] std::optional<std::string> harpoon_problem(const GameState& state, const Unit& unit, UnitId target);

// 11.04 Before Moving: the enemy units within 12" of `unit` and within `charge_roll` inches (the
// maximum distance), edge to edge (D-009), in GameState order.
[[nodiscard]] std::vector<UnitId> eligible_charge_targets(const GameState& state, const Unit& unit, int charge_roll,
                                                     std::optional<StratagemMode> heroic = std::nullopt);

// The lowest 2D6 that puts every one of `targets` within the distance of `unit`'s charge (11.04 Before Moving), were they
// its targets, read as the engine reads a roll: in the charge in progress Into the Fray's 6 (15.11) and then 21.03's 2",
// then a record's modifier for that set and [HARPOONED]'s bonus. 2 to 12; 13 when no roll can. Read-only, for display
// (D-024). nullopt: no targets, or a unit has no models.
[[nodiscard]] std::optional<int> charge_roll_needed(const GameState& state, const Unit& unit,
                                                    const std::vector<UnitId>& targets);

// 11.04: how far, in inches, the unit's charge move at `targets` can go once its Charge roll is made, with the same
// modifiers and the roll's limits (02.02.01's 12; 15.11 Into the Fray's 6); nullopt before the roll. Read-only.
[[nodiscard]] std::optional<int> charge_reach_in(const GameState& state, const Unit& unit,
                                                 const std::vector<UnitId>& targets);

// 11.04 While Moving: does a model moved from `start` to `end` (keeping its current facing) end its move closer to
// one or more of `targets` (edge to edge, to the closest model of each target; "closer" means by more than EPS_MM)?
[[nodiscard]] bool ends_closer_to_a_charge_target(const GameState& state, const Model& model, const Position& start,
                                                  const Position& end, std::span<const UnitId> targets);

// D-074 part 2 (M65): the same for a base that may turn, from the `start` pose to the `end` pose. A rotation does not
// count as moving closer (agreed for 12.03 / 12.08; applied to 11.04 as the conservative extension): the end distance
// must be more than EPS_MM below the start distance measured from the start position both at the start facing and at
// the end facing. A round base measures the same at every facing, so it is the test above.
[[nodiscard]] bool ends_closer_to_a_charge_target(const GameState& state, const BasePose& start, const BasePose& end,
                                                  std::span<const UnitId> targets);

// D-074 part 2: `after` is closer than the start of a move from `start` to `end` facing (the rule above), measured to
// `target`: more_than(before at the start facing, after) and more_than(before at the end facing, after).
[[nodiscard]] bool ends_closer_to_unit(const BasePose& start, const BasePose& end, const Unit& target);

// 11.04 After Moving: the unit is engaged with every charge target and with no other enemy unit.
// Rule-cited problems; empty means both conditions hold.
[[nodiscard]] std::vector<std::string> charge_after_moving_problems(const GameState& state, const Unit& unit,
                                                                   std::span<const UnitId> targets);

// 24.13: a unit is a Fights First unit while every model in it has Fights First: from a charge move this turn (11.04
// After Moving), Counteroffensive this phase (15.12, D-097), or its datasheet (M105, D-107: has_fights_first).
[[nodiscard]] bool is_fights_first_unit(const Unit& unit);
// M161 (D-167, G1): with a conditional grant of Fights First read now (the engine's form).
[[nodiscard]] bool is_fights_first_unit(const GameState& state, const Unit& unit);

}  // namespace wh40k::core
