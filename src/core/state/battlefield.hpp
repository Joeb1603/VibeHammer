#pragma once

// The battlefield and its edges (D-008), lifted out of game_state.hpp in M118 so the deployment map (D-120,
// core/state/deployment_map.hpp) can name an edge. game_state.hpp includes this file, so every reader sees them as
// before.

#include <cstdint>

namespace wh40k::core {

enum class BattlefieldEdge : std::uint8_t { North, South, East, West };

struct Battlefield {
    float width_mm = 0.0f;  // along x (west -> east)
    float depth_mm = 0.0f;  // along y (south -> north)
    friend bool operator==(const Battlefield&, const Battlefield&) = default;
};

// The edge across the battlefield from `edge`.
[[nodiscard]] constexpr BattlefieldEdge opposite_edge(BattlefieldEdge edge) noexcept {
    switch (edge) {
        case BattlefieldEdge::North: return BattlefieldEdge::South;
        case BattlefieldEdge::South: return BattlefieldEdge::North;
        case BattlefieldEdge::East: return BattlefieldEdge::West;
        case BattlefieldEdge::West: return BattlefieldEdge::East;
    }
    return BattlefieldEdge::South;
}

}  // namespace wh40k::core
