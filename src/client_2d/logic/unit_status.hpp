#pragma once

// Look A (D-190): whether a unit is in combat, and how far the nearest enemy unit is, for the action panel's selected
// unit and the board's hover. Display only (D-024): core's own queries (03.04's engaged_enemy_units, D-009's
// unit_distance), read, never changed. No raylib.

#include <optional>
#include <string>
#include <vector>

#include "core/engine/actions.hpp"
#include "core/state/game_state.hpp"

namespace wh40k::client {

struct UnitStatus {
    std::vector<core::UnitId> engaged_with;    // 03.04: the enemy units it is engaged with, in GameState order
    std::optional<core::UnitId> nearest_enemy;  // the closest enemy unit on the battlefield (the first when tied)
    std::optional<float> nearest_mm;            // edge to edge (01.04)
    friend bool operator==(const UnitStatus&, const UnitStatus&) = default;
    [[nodiscard]] bool engaged() const { return !engaged_with.empty(); }
};

// nullopt for a unit not on the battlefield (or with no models).
[[nodiscard]] std::optional<UnitStatus> unit_status(const core::GameState& state, core::UnitId unit);

// "In combat with Legionaries 1" or "Not in combat: the nearest enemy, Legionaries 1, is 2.08\" away" (to a hundredth of
// an inch, rounded down, so a unit just out of Engagement Range's 2" reads 2.0x", not 2.1"); "No enemy units on the
// battlefield" when there are none.
[[nodiscard]] std::string unit_status_text(const core::GameState& state, const UnitStatus& status);

// Look A (D-190): the unit the game is busy with now, whichever side it belongs to, and what it is doing ("Moving",
// "Advancing", "Falling back", "Charging", "Shooting", "Fighting"), so the board can mark it (Joe's ask of 2026-12-22:
// see which unit the enemy selected). Read from the engine's flow (the attacks, fight, charge, move or activation in
// progress, in that order); nullopt between units.
struct BusyUnit {
    core::UnitId unit;
    std::string doing;
    friend bool operator==(const BusyUnit&, const BusyUnit&) = default;
};
[[nodiscard]] std::optional<BusyUnit> busy_unit(const core::GameState& state);

// Look A's army list (D-190): one word for what a unit has done or is doing this turn, as its flags record it:
// busy_unit's word while the game is busy with it, then "Fought", "Shot", "Charged", "Advanced", "Fell back", "Moved",
// "Stationary"; empty when it has done none of them. The state records that a unit remained stationary only where a rule
// reads it, so `stationary` says it from the game's events (stationary_this_turn).
[[nodiscard]] std::string unit_activity_word(const core::GameState& state, core::UnitId unit, bool stationary = false);

// Look A (D-190): where a Shoot or Fight would send each model's attacks, so a hovered weapon choice can be drawn on the
// board before it is picked (the review's finding 5: no shot goes where the player didn't look). One line per model
// and target, in declaration order, with the weapon's name; empty for any other action.
struct FireLine {
    core::ModelId model;
    core::UnitId target;
    std::string weapon;
    // M211b (D-244): a [PLASMA WARHEAD] flies at its marker (D-240), not at the unit its declaration names.
    std::optional<core::Position> marker{};
    friend bool operator==(const FireLine&, const FireLine&) = default;
};
[[nodiscard]] std::vector<FireLine> fire_lines(const core::GameState& state, const core::GameAction& action);

}  // namespace wh40k::client
