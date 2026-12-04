#pragma once

// M118 (D-120): battlefield roles and the regions the mission pack's cards name (docs/gdmissions/missions/): the
// Attacker and the Defender and their battlefield edges (the Tournament Companion's step 5), each side's deployment
// zone (a strip, D-008, or a deployment map's zone of any shape), the territories (D-120, own decision: the side of the
// layout's dashed line that holds a player's zone), No Man's Land (own decision: everything outside both zones), the
// table quarters, the centre of the battlefield, and home, central and expansion objectives. Read-only queries for the
// engine, the client and the bots; D-009's within and wholly within throughout (EPS_MM tolerance).
//
// Without a deployment map a side's zone is its strip, measured exactly as before M118 (a box: wholly_within(Rect),
// and the box as a polygon for "within" and distances), so every older game plays bit for bit as before.

#include <array>
#include <cstddef>
#include <optional>
#include <string_view>
#include <vector>

#include "core/geometry/pose.hpp"
#include "core/geometry/primitives.hpp"
#include "core/geometry/region.hpp"
#include "core/geometry/terrain_shape.hpp"
#include "core/model/unit.hpp"
#include "core/state/game_state.hpp"
#include "core/state/mission.hpp"

namespace wh40k::core {

// ---- Roles and edges (the Tournament Companion's step 5) ----

enum class BattleRole : std::uint8_t { Attacker, Defender };

// The Attacker and the Defender: nullopt without a deployment map (no roles).
[[nodiscard]] std::optional<Side> attacker_side(const GameState& state);
[[nodiscard]] std::optional<Side> defender_side(const GameState& state);
[[nodiscard]] std::optional<BattleRole> role_of(const GameState& state, Side side);
// A side's battlefield edge: its role's edge on a deployment map, its strip's edge otherwise.
[[nodiscard]] BattlefieldEdge battlefield_edge_of(const GameState& state, Side side);

// ---- Regions ----

// A part of the battlefield measured with D-009: a region of any shape (a map's zone or territory), or a box (a strip
// zone, a table quarter), which is measured as before M118.
struct RegionRef {
    const RegionGeometry* geometry = nullptr;  // a map's region; null for a box
    Rect rect;                                 // the box (when geometry is null), or the region's bounds
    TerrainShape rect_shape;                   // the box as a polygon (what "within" and distances measure)
};

// A side's deployment zone. On a map it refers to the state's geometry (valid while the state is).
[[nodiscard]] RegionRef zone_of(const GameState& state, Side side);
// A side's territory (D-120): nullopt without a deployment map.
[[nodiscard]] std::optional<RegionRef> territory_of(const GameState& state, Side side);
// The four table quarters: the battlefield cut in two across its width and across its depth, in the order south-west,
// south-east, north-west, north-east.
[[nodiscard]] std::array<RegionRef, 4> table_quarters(const GameState& state);
// The centre of the battlefield.
[[nodiscard]] Position battlefield_centre(const GameState& state);

// D-009 for a base: some part within (EPS_MM), every part within, and the distance (0 when they meet).
[[nodiscard]] bool pose_within(const RegionRef& region, const BasePose& pose);
[[nodiscard]] bool pose_wholly_within(const RegionRef& region, const BasePose& pose);
[[nodiscard]] float pose_distance(const RegionRef& region, const BasePose& pose);
// D-009 for a unit: within when any of its models is, wholly within when every one is (and it has models).
[[nodiscard]] bool unit_within(const RegionRef& region, const Unit& unit);
[[nodiscard]] bool unit_wholly_within(const RegionRef& region, const Unit& unit);
// D-009 for a terrain area's or an objective's shape (D-120, own decision: an area is within a region when any part of
// it is, wholly within when all of it is).
[[nodiscard]] bool area_within(const RegionRef& region, const TerrainShape& shape);
[[nodiscard]] bool area_wholly_within(const RegionRef& region, const TerrainShape& shape);

// ---- No Man's Land (D-120, own decision: everything outside both deployment zones) ----
// Within: some part of it is outside both zones (it is wholly within neither); wholly within: no part of it is within
// either zone.
[[nodiscard]] bool pose_within_no_mans_land(const GameState& state, const BasePose& pose);
[[nodiscard]] bool pose_wholly_within_no_mans_land(const GameState& state, const BasePose& pose);
[[nodiscard]] bool unit_within_no_mans_land(const GameState& state, const Unit& unit);
[[nodiscard]] bool unit_wholly_within_no_mans_land(const GameState& state, const Unit& unit);
[[nodiscard]] bool area_within_no_mans_land(const GameState& state, const TerrainShape& shape);
[[nodiscard]] bool area_wholly_within_no_mans_land(const GameState& state, const TerrainShape& shape);

// ---- Distances to the centre and the edges (01.04: to the closest part of the base) ----
// Some model of the unit within `mm` of the centre of the battlefield.
[[nodiscard]] bool unit_within_centre(const GameState& state, const Unit& unit, float mm);
// Some model of the unit within `mm` of that battlefield edge.
[[nodiscard]] bool unit_within_edge(const GameState& state, const Unit& unit, BattlefieldEdge edge, float mm);
// The gap between a base and a battlefield edge (0 when it touches it).
[[nodiscard]] float edge_gap(const GameState& state, const BasePose& pose, BattlefieldEdge edge);

// ---- Objectives (14.01: measured to the closest part of the objective itself) ----
// The objective itself: an objective marker's 40 mm disc (14.01.01), otherwise its area (a terrain objective's area is
// the objective's circle, D-087).
[[nodiscard]] TerrainShape objective_shape(const ObjectiveArea& objective);
[[nodiscard]] bool objective_within(const RegionRef& region, const ObjectiveArea& objective);
[[nodiscard]] bool objective_wholly_within(const RegionRef& region, const ObjectiveArea& objective);
[[nodiscard]] bool objective_within_no_mans_land(const GameState& state, const ObjectiveArea& objective);
// D-120 (own decision): a side's home objective is the Home objective within its deployment zone. nullopt without one.
[[nodiscard]] std::optional<std::size_t> home_objective(const GameState& state, Side side);
// The indices of the mission's objectives of this kind, in mission order (empty without a mission).
[[nodiscard]] std::vector<std::size_t> objectives_of_kind(const GameState& state, ObjectiveKind kind);

// D-120: refuses (DataError, naming `where`) a state whose battlefield roles break the format: a deployment map
// without an Attacker or an Attacker without a map; a side with a strip zone on a map, or without one off a map.
void check_battlefield_roles_data(const GameState& state, std::string_view where);

}  // namespace wh40k::core
