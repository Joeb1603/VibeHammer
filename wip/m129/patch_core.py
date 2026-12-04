"""M129 (D-131): a terrain objective of any convex shape (14.01: the terrain area is the objective).

Run from the repo root: python3 <this file>. Each replacement must match exactly once.
"""
import pathlib
import sys

ROOT = pathlib.Path(".")


def sub(path, old, new, count=1):
    p = ROOT / path
    s = p.read_text()
    n = s.count(old)
    if n != count:
        sys.exit(f"{path}: expected {count} match(es), found {n}:\n{old[:200]}")
    p.write_text(s.replace(old, new))


# ---- the state ----
sub("src/core/state/mission.hpp", '#include "core/geometry/primitives.hpp"\n',
    '#include "core/geometry/primitives.hpp"\n#include "core/geometry/terrain_shape.hpp"\n')
sub("src/core/state/mission.hpp",
    """    // M118 (D-120): home, central or expansion. JSON "kind", omitted when Unspecified.
    ObjectiveKind kind = ObjectiveKind::Unspecified;
    friend bool operator==(const ObjectiveArea&, const ObjectiveArea&) = default;
};
""",
    """    // M118 (D-120): home, central or expansion. JSON "kind", omitted when Unspecified.
    ObjectiveKind kind = ObjectiveKind::Unspecified;
    // M129 (D-131, 14.01): a terrain objective of any convex shape: its terrain area's polygon (a mission pack layout's
    // baseplate). Every rule measures the polygon; `centre` is its vertex mean and `diameter_mm` the circle round its
    // vertices about that centre (objective_from_polygon), for the labels and the bot's estimates. JSON "shape",
    // omitted for a circle, so every older file reads and writes as before.
    std::optional<TerrainShape> shape;
    friend bool operator==(const ObjectiveArea&, const ObjectiveArea&) = default;
};

// M129 (D-131): an objective whose area is the convex polygon `vertices` (mm, counter-clockwise): `shape` set, `centre`
// the vertex mean, `diameter_mm` twice the furthest vertex's distance from it.
[[nodiscard]] ObjectiveArea objective_from_polygon(std::string name, std::vector<Position> vertices);
""")

# objective_from_polygon lives with the kinds' names (objectives.cpp).
sub("src/core/state/objectives.cpp", "std::string_view objective_kind_name(ObjectiveKind kind) {\n",
    """ObjectiveArea objective_from_polygon(std::string name, std::vector<Position> vertices) {
    ObjectiveArea a;
    a.name = std::move(name);
    a.shape = polygon_shape(std::move(vertices));
    a.centre = shape_inner_point(*a.shape);
    double furthest = 0.0;
    for (const Position& v : a.shape->vertices) {
        const double dx = static_cast<double>(v.x) - a.centre.x;
        const double dy = static_cast<double>(v.y) - a.centre.y;
        furthest = std::max(furthest, std::sqrt(dx * dx + dy * dy));
    }
    a.diameter_mm = static_cast<float>(2.0 * furthest);
    return a;
}

std::string_view objective_kind_name(ObjectiveKind kind) {
""")

# ---- JSON (state) ----
sub("src/core/serialization/json.cpp",
    """    if (v.kind != ObjectiveKind::Unspecified) j["kind"] = std::string(objective_kind_name(v.kind));  // D-120
}""",
    """    if (v.kind != ObjectiveKind::Unspecified) j["kind"] = std::string(objective_kind_name(v.kind));  // D-120
    if (v.shape) j["shape"] = *v.shape;  // M129 (D-131): omitted for a circle
}""")
sub("src/core/serialization/json.cpp",
    """        v.kind = *k;
    }
}
void to_json(Json& j, const Mission& v) {""",
    """        v.kind = *k;
    }
    v.shape.reset();
    if (j.contains("shape")) {  // M129 (D-131): a terrain objective's polygon
        TerrainShape s = j.at("shape").get<TerrainShape>();
        if (s.is_circle()) throw DataError("state JSON: D-131: an objective's 'shape' is a polygon");
        v.shape = std::move(s);
    }
}
void to_json(Json& j, const Mission& v) {""")

# ---- the measures ----
sub("src/core/state/objectives.cpp",
    """float objective_gap_mm(const BasePose& pose, const ObjectiveArea& area) {
    return base_distance(pose, objective_area_pose(area));
}""",
    """float objective_gap_mm(const BasePose& pose, const ObjectiveArea& area) {
    // M129 (D-131): a terrain objective of any convex shape is measured to its polygon (14.01: the closest part of it).
    if (area.shape) return std::max(0.0f, shape_signed_distance(pose, *area.shape));
    return base_distance(pose, objective_area_pose(area));
}""")
sub("src/core/state/objectives.cpp", '#include "core/geometry/pose.hpp"\n',
    '#include "core/geometry/pose.hpp"\n#include "core/geometry/terrain_shape.hpp"\n')
sub("src/core/state/objectives.cpp",
    """        if (a.name.empty()) fail(where, "an objective needs a name");
        if (!(a.diameter_mm > 0.0f)) fail(where, label + " needs a diameter greater than 0");""",
    """        if (a.name.empty()) fail(where, "an objective needs a name");
        if (a.shape) {
            // M129 (D-131): a terrain objective's polygon: 3-16 vertices, convex and counter-clockwise, wholly on the
            // battlefield, not a marker, its centre and diameter derived from it (objective_from_polygon).
            const std::vector<Position>& v = a.shape->vertices;
            if (a.marker) fail(where, label + ": D-131: an objective marker (14.01.01) has no polygon");
            if (v.size() < kMinPolygonVertices || v.size() > kMaxPolygonVertices || !is_convex_ccw(v)) {
                fail(where, label + ": D-131: an objective's polygon is convex, counter-clockwise, with 3 to 16 vertices");
            }
            if (!shape_wholly_within(*a.shape, Rect{0.0f, 0.0f, state.battlefield.width_mm, state.battlefield.depth_mm})) {
                fail(where, label + " is not wholly within the battlefield");
            }
            const ObjectiveArea derived = objective_from_polygon(a.name, v);
            if (!(derived.centre == a.centre) || derived.diameter_mm != a.diameter_mm) {
                fail(where, label + ": D-131: an objective's centre and diameter are its polygon's");
            }
        }
        if (!(a.diameter_mm > 0.0f)) fail(where, label + " needs a diameter greater than 0");""")

sub("src/core/state/battlefield_roles.cpp",
    """TerrainShape objective_shape(const ObjectiveArea& objective) {
    return circle_shape(""",
    """TerrainShape objective_shape(const ObjectiveArea& objective) {
    if (objective.shape) return *objective.shape;  // M129 (D-131)
    return circle_shape(""")

# 14.01: the area linked to an objective is the objective's own shape.
sub("src/core/state/terrain.cpp",
    """            if (!(area.shape == circle_shape(objective->centre, objective->diameter_mm))) {
                fail(where, label + " must be objective '" + *area.objective + "''s circle");""",
    """            if (!(area.shape == (objective->shape ? *objective->shape
                                                  : circle_shape(objective->centre, objective->diameter_mm)))) {
                fail(where, label + " must be objective '" + *area.objective + "''s area (its circle, or D-131 its polygon)");""")

# ---- the loader: "polygon_in" on an objective (a mission file's or a layout's) ----
sub("src/core/data/scenario_loader.cpp", """Mission parse_mission(const Json& j, const std::string& where = "mission") {""",
    """TerrainShape parse_terrain_shape(const Json& j, const std::string& where);  // below (D-087)

Mission parse_mission(const Json& j, const std::string& where = "mission") {""")
sub("src/core/data/scenario_loader.cpp",
    """        if (file) refuse_unknown_keys(o, {"name", "x_in", "y_in", "diameter_in", "marker", "vp", "kind"}, owhere);""",
    """        if (file) refuse_unknown_keys(o, {"name", "x_in", "y_in", "diameter_in", "polygon_in", "marker", "vp", "kind"}, owhere);""")
sub("src/core/data/scenario_loader.cpp",
    """        const Json& name = require(o, "name", owhere);
        if (!name.is_string()) fail(owhere + ": field 'name' must be a string");
        a.name = name.get<std::string>();
        a.centre = Position{""",
    """        const Json& name = require(o, "name", owhere);
        if (!name.is_string()) fail(owhere + ": field 'name' must be a string");
        a.name = name.get<std::string>();
        if (o.contains("polygon_in")) {
            // M129 (D-131): a terrain objective of any convex shape, its area's polygon in inches (either winding).
            for (const char* key : {"x_in", "y_in", "diameter_in", "marker"}) {
                if (o.contains(key)) fail(owhere + ": D-131: an objective with 'polygon_in' takes no '" + key + "'");
            }
            const TerrainShape s = parse_terrain_shape(Json{{"polygon_in", o.at("polygon_in")}}, owhere);
            ObjectiveArea shaped = objective_from_polygon(a.name, s.vertices);
            shaped.kind = a.kind;
            a = std::move(shaped);
            const Json& vp = require(o, "vp", owhere);
            a.vp[side_index(Side::A)] = require_int(vp, "A", owhere + ".vp");
            a.vp[side_index(Side::B)] = require_int(vp, "B", owhere + ".vp");
            m.objectives.push_back(std::move(a));
            continue;
        }
        a.centre = Position{""")
sub("src/core/data/scenario_loader.cpp",
    """            area.shape = circle_shape(objective->centre, objective->diameter_mm);""",
    """            area.shape = objective->shape ? *objective->shape : circle_shape(objective->centre, objective->diameter_mm);""")
sub("src/core/data/scenario_loader.cpp",
    """            refuse_unknown_keys(o, {"name", "x_in", "y_in", "diameter_in", "marker", "kind"}, owhere);""",
    """            refuse_unknown_keys(o, {"name", "x_in", "y_in", "diameter_in", "polygon_in", "marker", "kind"}, owhere);""")

print("core patched")
