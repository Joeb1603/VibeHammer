#include "core/state/deployment_map.hpp"

#include <algorithm>
#include <cmath>
#include <span>
#include <string>
#include <vector>

#include "core/data/load_error.hpp"
#include "core/geometry/oval.hpp"
#include "core/geometry/units.hpp"

namespace wh40k::core {

namespace {

// D-120: bounds on the format, far above any real map.
constexpr std::size_t kMaxZoneParts = 16;
constexpr std::size_t kMaxZoneCutouts = 4;
// Two parts (of one zone or of both) "overlap" when they share more than this area (mm^2): parts that touch along an
// edge or at a corner share none.
constexpr double kOverlapAreaMm2 = 1.0;

[[noreturn]] void fail(std::string_view where, const std::string& what) {
    throw DataError(std::string(where) + ": D-120: " + what);
}

Rect field_rect(const Battlefield& field) { return Rect{0.0f, 0.0f, field.width_mm, field.depth_mm}; }

std::vector<Position> rect_polygon(const Rect& r) {
    return {Position{r.min_x, r.min_y, 0.0f}, Position{r.max_x, r.min_y, 0.0f}, Position{r.max_x, r.max_y, 0.0f},
            Position{r.min_x, r.max_y, 0.0f}};
}

// The signed distance of p from the territory line (positive on its left), mm.
double line_side(const std::array<Position, 2>& line, const Position& p) {
    const oval_detail::Vec a = oval_detail::to_vec(line[0]);
    const oval_detail::Vec d = oval_detail::to_vec(line[1]) - a;
    return oval_detail::cross(d, oval_detail::to_vec(p) - a) / oval_detail::length(d);
}

bool on_battlefield_edge(const Position& p, const Battlefield& field) {
    const bool inside = p.x >= -EPS_MM && p.y >= -EPS_MM && p.x <= field.width_mm + EPS_MM && p.y <= field.depth_mm + EPS_MM;
    const bool edge = std::abs(p.x) <= EPS_MM || std::abs(p.y) <= EPS_MM || std::abs(p.x - field.width_mm) <= EPS_MM ||
                      std::abs(p.y - field.depth_mm) <= EPS_MM;
    return inside && edge;
}

bool reaches_edge(const RegionGeometry& zone, BattlefieldEdge edge, const Battlefield& field) {
    switch (edge) {
        case BattlefieldEdge::North: return zone.bounds.max_y >= field.depth_mm - EPS_MM;
        case BattlefieldEdge::South: return zone.bounds.min_y <= EPS_MM;
        case BattlefieldEdge::East: return zone.bounds.max_x >= field.width_mm - EPS_MM;
        case BattlefieldEdge::West: return zone.bounds.min_x <= EPS_MM;
    }
    return false;
}

void check_zone(const ZoneShape& zone, const Battlefield& field, std::string_view where, const std::string& label) {
    if (zone.parts.empty() || zone.parts.size() > kMaxZoneParts) {
        fail(where, label + " has " + std::to_string(zone.parts.size()) + " parts; a zone has 1.." +
                        std::to_string(kMaxZoneParts));
    }
    if (zone.cutouts.size() > kMaxZoneCutouts) {
        fail(where, label + " has " + std::to_string(zone.cutouts.size()) + " cut-outs; at most " +
                        std::to_string(kMaxZoneCutouts));
    }
    const Rect r = field_rect(field);
    for (std::size_t i = 0; i < zone.parts.size(); ++i) {
        const TerrainShape& p = zone.parts[i];
        const std::string part = label + " part " + std::to_string(i + 1);
        if (p.is_circle()) fail(where, part + " is a circle; a part is a convex polygon (a circle is a cut-out)");
        if (p.vertices.size() < kMinPolygonVertices || p.vertices.size() > kMaxPolygonVertices) {
            fail(where, part + " has " + std::to_string(p.vertices.size()) + " vertices; a part has " +
                            std::to_string(kMinPolygonVertices) + ".." + std::to_string(kMaxPolygonVertices));
        }
        for (const Position& v : p.vertices) {
            if (!std::isfinite(v.x) || !std::isfinite(v.y) || v.z != 0.0f) fail(where, part + " has a vertex off the plane");
        }
        if (!is_convex_ccw(p.vertices)) fail(where, part + " is not a convex polygon (an L is two parts)");
        if (!shape_wholly_within(p, r)) fail(where, part + " is not wholly on the battlefield");
        for (std::size_t j = 0; j < i; ++j) {
            if (region_detail::convex_polygons_overlap(p.vertices, zone.parts[j].vertices, kOverlapAreaMm2)) {
                fail(where, part + " overlaps part " + std::to_string(j + 1) + " (the parts' interiors are disjoint)");
            }
        }
    }
    for (std::size_t i = 0; i < zone.cutouts.size(); ++i) {
        const TerrainShape& c = zone.cutouts[i];
        const std::string cut = label + " cut-out " + std::to_string(i + 1);
        if (!c.is_circle()) fail(where, cut + " is not a circle");
        if (!std::isfinite(c.centre.x) || !std::isfinite(c.centre.y) || !(c.diameter_mm > 0.0f) ||
            !std::isfinite(c.diameter_mm)) {
            fail(where, cut + " needs a finite centre and a diameter greater than 0");
        }
    }
}

}  // namespace

std::string_view battlefield_edge_name(BattlefieldEdge edge) {
    switch (edge) {
        case BattlefieldEdge::North: return "north";
        case BattlefieldEdge::South: return "south";
        case BattlefieldEdge::East: return "east";
        case BattlefieldEdge::West: return "west";
    }
    return "south";
}

void build_map_geometry(DeploymentMap& map, const Battlefield& field) {
    const Rect r = field_rect(field);
    auto g = std::make_shared<MapGeometry>();
    g->attacker_zone = build_region(map.attacker_zone.parts, map.attacker_zone.cutouts, r);
    g->defender_zone = build_region(map.defender_zone.parts, map.defender_zone.cutouts, r);
    // A territory: the battlefield on its zone's side of the line. The attacker's side is the side of the attacker
    // zone's vertex farthest from the line (check_and_build_map: every vertex is on that side, or on the line).
    double far = 0.0;
    for (const TerrainShape& p : map.attacker_zone.parts) {
        for (const Position& v : p.vertices) {
            const double s = line_side(map.territory_line, v);
            if (std::abs(s) > std::abs(far)) far = s;
        }
    }
    const std::vector<Position> field_poly = rect_polygon(r);
    const std::vector<Position> left = region_detail::clip_to_left(field_poly, map.territory_line[0], map.territory_line[1]);
    const std::vector<Position> right = region_detail::clip_to_left(field_poly, map.territory_line[1], map.territory_line[0]);
    const std::vector<Position>& attacker = far >= 0.0 ? left : right;
    const std::vector<Position>& defender = far >= 0.0 ? right : left;
    if (!attacker.empty()) {
        const TerrainShape s = polygon_shape(attacker);
        g->attacker_territory = build_region(std::span<const TerrainShape>(&s, 1), {}, r);
    }
    if (!defender.empty()) {
        const TerrainShape s = polygon_shape(defender);
        g->defender_territory = build_region(std::span<const TerrainShape>(&s, 1), {}, r);
    }
    map.geometry = std::move(g);
}

void check_and_build_map(DeploymentMap& map, const Battlefield& field, std::string_view where) {
    if (map.name.empty()) fail(where, "a deployment map needs a name");
    if (map.defender_edge != opposite_edge(map.attacker_edge)) {
        fail(where, std::string("the Attacker's edge (") + std::string(battlefield_edge_name(map.attacker_edge)) +
                        ") and the Defender's (" + std::string(battlefield_edge_name(map.defender_edge)) +
                        ") must be opposite battlefield edges");
    }
    check_zone(map.attacker_zone, field, where, "the Attacker's zone");
    check_zone(map.defender_zone, field, where, "the Defender's zone");
    for (const TerrainShape& a : map.attacker_zone.parts) {
        for (const TerrainShape& d : map.defender_zone.parts) {
            if (region_detail::convex_polygons_overlap(a.vertices, d.vertices, kOverlapAreaMm2)) {
                fail(where, "the Attacker's and the Defender's zones overlap");
            }
        }
    }
    const auto& line = map.territory_line;
    for (const Position& p : line) {
        if (!std::isfinite(p.x) || !std::isfinite(p.y) || p.z != 0.0f || !on_battlefield_edge(p, field)) {
            fail(where, "each end of the territory line is a point on a battlefield edge");
        }
    }
    if (std::hypot(line[1].x - line[0].x, line[1].y - line[0].y) < 1.0f) {
        fail(where, "the territory line's two ends are the same point");
    }
    // Each zone wholly on its own side of the line (on it at most), the two on different sides.
    std::array<double, 2> sides{};
    for (int z = 0; z < 2; ++z) {
        const ZoneShape& zone = z == 0 ? map.attacker_zone : map.defender_zone;
        double lo = 0.0;
        double hi = 0.0;
        for (const TerrainShape& p : zone.parts) {
            for (const Position& v : p.vertices) {
                const double s = line_side(line, v);
                lo = std::min(lo, s);
                hi = std::max(hi, s);
            }
        }
        const std::string label = z == 0 ? "the Attacker's zone" : "the Defender's zone";
        if (lo < -static_cast<double>(EPS_MM) && hi > static_cast<double>(EPS_MM)) {
            fail(where, label + " crosses the territory line");
        }
        sides[static_cast<std::size_t>(z)] = hi > static_cast<double>(EPS_MM) ? 1.0 : (lo < -static_cast<double>(EPS_MM) ? -1.0 : 0.0);
    }
    if (sides[0] == 0.0 || sides[1] == 0.0 || sides[0] == sides[1]) {
        fail(where, "the territory line must have the Attacker's zone on one side and the Defender's on the other");
    }
    build_map_geometry(map, field);
    const MapGeometry& g = *map.geometry;
    for (int z = 0; z < 2; ++z) {
        const RegionGeometry& zone = z == 0 ? g.attacker_zone : g.defender_zone;
        const std::string label = z == 0 ? "the Attacker's zone" : "the Defender's zone";
        if (zone.inside.empty()) fail(where, label + " has nothing left after its cut-outs");
        if (!reaches_edge(zone, z == 0 ? map.attacker_edge : map.defender_edge, field)) {
            fail(where, label + " doesn't reach its own battlefield edge");
        }
    }
    if (g.attacker_territory.inside.empty() || g.defender_territory.inside.empty()) {
        fail(where, "the territory line must cut the battlefield in two");
    }
}

}  // namespace wh40k::core
