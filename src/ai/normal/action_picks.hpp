#pragma once

// D-293 (mission_actions): the bot's decisions about the mission's actions, by the values of normal/mission_actions.hpp.

#include <cstdint>
#include <optional>
#include <vector>

#include "analysis/odds.hpp"
#include "bot.hpp"
#include "core/engine/actions.hpp"
#include "core/state/game_state.hpp"

namespace wh40k::ai::normal {

struct MoveWeights;
struct ShootTerrain;

// At the Shoot step: the action worth the most more than its unit's shooting (priced with the decision's aim, `terrain`
// as in choose_shooting) and charge, or nullopt.
[[nodiscard]] std::optional<PolicyResult> decide_mission_action(analysis::OddsCache& cache, const core::GameState& state,
                                                                core::Side side, const std::vector<core::GameAction>& legal,
                                                                std::uint64_t seed, const MoveWeights& weights,
                                                                const ShootTerrain* terrain = nullptr);

// Sensor Sweep's RemoveOperationMarker: the marker whose removal scores the most, else the one furthest from our units
// (the last one left is the one the cards score for standing on).
[[nodiscard]] std::optional<PolicyResult> decide_remove_marker(const core::GameState& state, core::Side side,
                                                               const std::vector<core::GameAction>& legal);

}  // namespace wh40k::ai::normal
