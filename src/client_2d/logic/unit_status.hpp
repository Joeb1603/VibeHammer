#pragma once

// Look A (D-190): whether a unit is in combat, and how far the nearest enemy unit is, for the action panel's selected
// unit and the board's hover. Display only (D-024): core's own queries (03.04's engaged_enemy_units, D-009's
// unit_distance), read, never changed. No raylib.

#include <optional>
#include <string>
#include <vector>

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

}  // namespace wh40k::client
