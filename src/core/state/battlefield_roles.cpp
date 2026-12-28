#include "core/state/battlefield_roles.hpp"

#include <algorithm>
#include <stdexcept>
#include <string>

#include "core/data/load_error.hpp"
#include "core/geometry/distance.hpp"
#include "core/geometry/oval.hpp"
#include "core/geometry/within_range.hpp"
#include "core/state/queries.hpp"

namespace wh40k::core {

namespace {

[[noreturn]] void fail(std::string_view where, const std::string& what) {
    throw DataError(std::string(where) + ": D-120: " + what);
}

RegionRef box_ref(const Rect& r) {
    RegionRef out;
    out.rect = r;
    // The same polygon (and vertex order) as the set-up view's before M118, so the same arithmetic.
    out.rect_shape = polygon_shape({Position{r.min_x, r.min_y, 0.0f}, Position{r.max_x, r.min_y, 0.0f},
                                    Position{r.max_x, r.max_y, 0.0f}, Position{r.min_x, r.max_y, 0.0f}});
    return out;
}

RegionRef geometry_ref(const RegionGeometry& g) {
    RegionRef out;
    out.geometry = &g;
    out.rect = g.bounds;
    return out;
}

const MapGeometry& map_geometry(const GameState& state) {
    if (!state.deployment_map || !state.deployment_map->geometry || !state.attacker) {
        throw std::logic_error("D-120: a deployment map without its geometry or its Attacker");
    }
    return *state.deployment_map->geometry;
}

}  // namespace

std::optional<Side> attacker_side(const GameState& state) {
    if (!state.deployment_map) return std::nullopt;
    return state.attacker;
}

std::optional<Side> defender_side(const GameState& state) {
    const std::optional<Side> a = attacker_side(state);
    if (!a) return std::nullopt;
    return opponent(*a);
}

std::optional<BattleRole> role_of(const GameState& state, Side side) {
    const std::optional<Side> a = attacker_side(state);
    if (!a) return std::nullopt;
    return side == *a ? BattleRole::Attacker : BattleRole::Defender;
}

BattlefieldEdge battlefield_edge_of(const GameState& state, Side side) {
    if (const std::optional<BattleRole> r = role_of(state, side)) {
        return *r == BattleRole::Attacker ? state.deployment_map->attacker_edge : state.deployment_map->defender_edge;
    }
    return state.side(side).deployment_zone.value().edge;
}

RegionRef zone_of(const GameState& state, Side side) {
    if (state.deployment_map) {
        const MapGeometry& g = map_geometry(state);
        return geometry_ref(side == *state.attacker ? g.attacker_zone : g.defender_zone);
    }
    return box_ref(zone_rect(state.battlefield, state.side(side).deployment_zone.value()));
}

std::optional<RegionRef> territory_of(const GameState& state, Side side) {
    if (!state.deployment_map) return std::nullopt;
    const MapGeometry& g = map_geometry(state);
    return geometry_ref(side == *state.attacker ? g.attacker_territory : g.defender_territory);
}

std::array<RegionRef, 4> table_quarters(const GameState& state) {
    const float w = state.battlefield.width_mm;
    const float d = state.battlefield.depth_mm;
    const float hw = 0.5f * w;
    const float hd = 0.5f * d;
    return {box_ref(Rect{0.0f, 0.0f, hw, hd}), box_ref(Rect{hw, 0.0f, w, hd}), box_ref(Rect{0.0f, hd, hw, d}),
            box_ref(Rect{hw, hd, w, d})};
}

Position battlefield_centre(const GameState& state) {
    return Position{0.5f * state.battlefield.width_mm, 0.5f * state.battlefield.depth_mm, 0.0f};
}

bool pose_within(const RegionRef& region, const BasePose& pose) {
    if (region.geometry != nullptr) return region_within(*region.geometry, pose);
    return within_shape(pose, region.rect_shape);
}

bool pose_wholly_within(const RegionRef& region, const BasePose& pose) {
    if (region.geometry != nullptr) return region_wholly_within(*region.geometry, pose);
    return wholly_within(region.rect, pose);
}

float pose_distance(const RegionRef& region, const BasePose& pose) {
    if (region.geometry != nullptr) return region_distance(*region.geometry, pose);
    return std::max(0.0f, shape_signed_distance(pose, region.rect_shape));
}

bool unit_within(const RegionRef& region, const Unit& unit) {
    return std::any_of(unit.models.begin(), unit.models.end(),
                       [&](const Model& m) { return pose_within(region, pose_of(m)); });
}

bool unit_wholly_within(const RegionRef& region, const Unit& unit) {
    return !unit.models.empty() && std::all_of(unit.models.begin(), unit.models.end(), [&](const Model& m) {
        return pose_wholly_within(region, pose_of(m));
    });
}

bool area_within(const RegionRef& region, const TerrainShape& shape) {
    if (region.geometry != nullptr) return region_within(*region.geometry, shape);
    return shapes_signed_distance(shape, region.rect_shape) <= EPS_MM;
}

bool area_wholly_within(const RegionRef& region, const TerrainShape& shape) {
    if (region.geometry != nullptr) return region_wholly_within(*region.geometry, shape);
    return shape_wholly_within(shape, region.rect);
}

bool pose_within_no_mans_land(const GameState& state, const BasePose& pose) {
    return !pose_wholly_within(zone_of(state, Side::A), pose) && !pose_wholly_within(zone_of(state, Side::B), pose);
}

bool pose_wholly_within_no_mans_land(const GameState& state, const BasePose& pose) {
    return !pose_within(zone_of(state, Side::A), pose) && !pose_within(zone_of(state, Side::B), pose);
}

bool unit_within_no_mans_land(const GameState& state, const Unit& unit) {
    return std::any_of(unit.models.begin(), unit.models.end(),
                       [&](const Model& m) { return pose_within_no_mans_land(state, pose_of(m)); });
}

bool unit_wholly_within_no_mans_land(const GameState& state, const Unit& unit) {
    return !unit.models.empty() && std::all_of(unit.models.begin(), unit.models.end(), [&](const Model& m) {
        return pose_wholly_within_no_mans_land(state, pose_of(m));
    });
}

bool area_within_no_mans_land(const GameState& state, const TerrainShape& shape) {
    return !area_wholly_within(zone_of(state, Side::A), shape) && !area_wholly_within(zone_of(state, Side::B), shape);
}

bool area_wholly_within_no_mans_land(const GameState& state, const TerrainShape& shape) {
    return !area_within(zone_of(state, Side::A), shape) && !area_within(zone_of(state, Side::B), shape);
}

float edge_gap(const GameState& state, const BasePose& pose, BattlefieldEdge edge) {
    const BaseExtents e = base_extents(pose.base, pose.facing_deg);
    float gap = 0.0f;
    switch (edge) {
        case BattlefieldEdge::North: gap = state.battlefield.depth_mm - (pose.position.y + e.half_y_mm); break;
        case BattlefieldEdge::South: gap = pose.position.y - e.half_y_mm; break;
        case BattlefieldEdge::East: gap = state.battlefield.width_mm - (pose.position.x + e.half_x_mm); break;
        case BattlefieldEdge::West: gap = pose.position.x - e.half_x_mm; break;
    }
    return std::max(0.0f, gap);
}

bool unit_within_centre(const GameState& state, const Unit& unit, float mm) {
    const BasePose centre{battlefield_centre(state), Base{BaseShape::Round, 0.0f, 0.0f}, 0.0f};
    return std::any_of(unit.models.begin(), unit.models.end(),
                       [&](const Model& m) { return bases_within(pose_of(m), centre, mm); });
}

bool unit_within_edge(const GameState& state, const Unit& unit, BattlefieldEdge edge, float mm) {
    return std::any_of(unit.models.begin(), unit.models.end(),
                       [&](const Model& m) { return within(edge_gap(state, pose_of(m), edge), mm); });
}

TerrainShape objective_shape(const ObjectiveArea& objective) {
    if (objective.shape) return *objective.shape;  // M129 (D-131)
    return circle_shape(objective.centre, objective.marker ? kObjectiveMarkerDiameterMm : objective.diameter_mm);
}

bool objective_within(const RegionRef& region, const ObjectiveArea& objective) {
    return area_within(region, objective_shape(objective));
}

bool objective_wholly_within(const RegionRef& region, const ObjectiveArea& objective) {
    return area_wholly_within(region, objective_shape(objective));
}

bool objective_within_no_mans_land(const GameState& state, const ObjectiveArea& objective) {
    return area_within_no_mans_land(state, objective_shape(objective));
}

std::optional<std::size_t> home_objective(const GameState& state, Side side) {
    if (!state.mission) return std::nullopt;
    const RegionRef zone = zone_of(state, side);
    for (std::size_t i = 0; i < state.mission->objectives.size(); ++i) {
        const ObjectiveArea& o = state.mission->objectives[i];
        if (o.kind == ObjectiveKind::Home && objective_within(zone, o)) return i;
    }
    return std::nullopt;
}

std::vector<std::size_t> objectives_of_kind(const GameState& state, ObjectiveKind kind) {
    std::vector<std::size_t> out;
    if (!state.mission) return out;
    for (std::size_t i = 0; i < state.mission->objectives.size(); ++i) {
        if (state.mission->objectives[i].kind == kind) out.push_back(i);
    }
    return out;
}

void check_battlefield_roles_data(const GameState& state, std::string_view where) {
    if (state.deployment_map.has_value() != state.attacker.has_value()) {
        fail(where, state.deployment_map ? "a deployment map needs an \"attacker\" (\"A\" or \"B\")"
                                         : "an \"attacker\" needs a deployment map");
    }
    for (const Side s : {Side::A, Side::B}) {
        const std::string name = s == Side::A ? "side A" : "side B";
        if (state.deployment_map && state.side(s).deployment_zone) {
            fail(where, name + " has a deployment_zone strip; on a deployment map the map gives the zones");
        }
        if (!state.deployment_map && !state.side(s).deployment_zone) {
            fail(where, name + " needs a deployment_zone (or the scenario a deployment map)");
        }
    }
}

}  // namespace wh40k::core
