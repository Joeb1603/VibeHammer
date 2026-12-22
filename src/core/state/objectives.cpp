#include "core/state/objectives.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <string>

#include "core/data/load_error.hpp"
#include "core/geometry/distance.hpp"
#include "core/geometry/oval.hpp"
#include "core/geometry/pose.hpp"
#include "core/geometry/terrain_shape.hpp"
#include "core/rules/leadership.hpp"
#include "core/state/battlefield_roles.hpp"
#include "core/state/points_destroyed.hpp"
#include "core/state/queries.hpp"

namespace wh40k::core {

namespace {

[[noreturn]] void fail(std::string_view where, const std::string& what) {
    throw DataError(std::string(where) + ": D-084: " + what);
}

}  // namespace

BasePose objective_area_pose(const ObjectiveArea& area) {
    return BasePose{Position{area.centre.x, area.centre.y, 0.0f}, Base{BaseShape::Round, area.diameter_mm, 0.0f}, 0.0f};
}

float objective_gap_mm(const BasePose& pose, const ObjectiveArea& area) {
    // M129 (D-131): a terrain objective of any convex shape is measured to its polygon (14.01: the closest part of it).
    if (area.shape) return std::max(0.0f, shape_signed_distance(pose, *area.shape));
    return base_distance(pose, objective_area_pose(area));
}

const ObjectiveArea* move_objective(const GameState& state, const MoveInProgress& move) {
    if (!move.objective || !state.mission || *move.objective >= state.mission->objectives.size()) return nullptr;
    return &state.mission->objectives[*move.objective];
}

std::vector<std::size_t> objectives_within(const GameState& state, const Unit& unit, float inches) {
    std::vector<std::size_t> out;
    if (!state.mission) return out;
    const float range = inches_to_mm(inches);
    for (std::size_t i = 0; i < state.mission->objectives.size(); ++i) {
        const ObjectiveArea& area = state.mission->objectives[i];
        for (const Model& m : unit.models) {
            // 14.01 / 14.01.01: measured to the closest part of the objective; a marker's is 3" inside its range circle.
            const float gap = objective_gap_mm(pose_of(m), area) + (area.marker ? kObjectiveMarkerRangeMm : 0.0f);
            if (within(gap, range)) {
                out.push_back(i);
                break;
            }
        }
    }
    return out;
}

bool within_objective(const BasePose& pose, const ObjectiveArea& area) {
    // D-009: any part of the base within the area, i.e. the closest parts of the base and the area at most 0 apart.
    return within(objective_gap_mm(pose, area), 0.0f);
}

bool model_within_objective(const Model& model, const ObjectiveArea& area) {
    return within_objective(pose_of(model), area);
}

bool unit_within_range_of_objective(const GameState& state, const Unit& unit) {
    if (!state.mission) return false;
    for (const ObjectiveArea& area : state.mission->objectives) {
        for (const Model& m : unit.models) {
            if (model_within_objective(m, area)) return true;
        }
    }
    return false;
}

std::array<int, 2> level_of_control(const GameState& state, const ObjectiveArea& area) {
    std::array<int, 2> levels{};
    for (const Unit& u : state.units) {
        for (const Model& m : u.models) {
            // D-184: the range first (cheap); a model's OC reads the records in play (auras, conditional keywords).
            if (!model_within_objective(m, area)) continue;
            const std::optional<int> oc = objective_control(state, u, m);  // 01.07: '-' while battle-shocked
            if (!oc || *oc <= 0) continue;                         // 02.02: '-' cannot control objectives
            levels[side_index(u.side)] += *oc;
        }
    }
    return levels;
}

ControlOutcome determine_control(const ObjectiveArea& area, const std::array<int, 2>& levels, bool end_of_phase) {
    if (area.secured_by) {
        // 14.03: it remains under their control until their opponent's level is greater at the end of a phase.
        const Side owner = *area.secured_by;
        const Side other = opponent(owner);
        if (end_of_phase && levels[side_index(other)] > levels[side_index(owner)]) {
            return ControlOutcome{other, std::nullopt};
        }
        return ControlOutcome{owner, owner};
    }
    // 14.02: the higher level controls it; equal levels (0 and 0 included): neither player.
    const int a = levels[side_index(Side::A)];
    const int b = levels[side_index(Side::B)];
    if (a > b) return ControlOutcome{Side::A, std::nullopt};
    if (b > a) return ControlOutcome{Side::B, std::nullopt};
    return ControlOutcome{std::nullopt, std::nullopt};
}

std::vector<UnitId> controlling_units(const GameState& state, std::size_t index) {
    std::vector<UnitId> out;
    if (!state.mission || index >= state.mission->objectives.size()) return out;
    const ObjectiveArea& area = state.mission->objectives[index];
    if (!area.controller) return out;
    for (const Unit& u : state.units) {
        if (u.side != *area.controller) continue;
        const bool in_range =
            std::any_of(u.models.begin(), u.models.end(), [&area](const Model& m) { return model_within_objective(m, area); });
        if (!in_range) continue;  // D-184: the range first (cheap); a model's OC reads the records in play
        const bool has_oc = std::any_of(u.models.begin(), u.models.end(), [&state, &u](const Model& m) {
            const std::optional<int> oc = objective_control(state, u, m);
            return oc && *oc >= 1;
        });
        if (has_oc) out.push_back(u.id);
    }
    return out;
}

std::array<int, 2> kill_vp(const GameState& state) {
    std::array<int, 2> out{};
    if (!state.mission) return out;
    const Mission& m = *state.mission;
    const PointsTally tally = points_destroyed(state);
    for (std::size_t i = 0; i < 2; ++i) {
        // floor(floor(x / D) / k) == floor(x / (D k)) for positive integers, without forming D x k.
        const std::int64_t whole_points = tally.destroyed[i] / tally.denominator;
        const std::int64_t steps = whole_points / m.kill_points;
        out[i] = static_cast<int>(steps * m.kill_vp);  // bounded by check_mission_data
    }
    return out;
}

VpTally vp_tally(const GameState& state) {
    VpTally t;
    t.objectives = state.mission->objective_vp;
    t.kills = kill_vp(state);
    for (const ScoringCard& c : state.mission->cards) {  // M121 (D-123): the mission cards' VP
        for (const int vp : c.vp_by_round) t.cards[side_index(c.side)] += vp;
    }
    for (std::size_t i = 0; i < 2; ++i) t.total[i] = t.objectives[i] + t.kills[i] + t.cards[i];
    return t;
}

ObjectiveArea objective_from_polygon(std::string name, std::vector<Position> vertices) {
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
    switch (kind) {
        case ObjectiveKind::Unspecified: return "unspecified";
        case ObjectiveKind::Home: return "home";
        case ObjectiveKind::Central: return "central";
        case ObjectiveKind::Expansion: return "expansion";
    }
    return "unspecified";
}

std::optional<ObjectiveKind> objective_kind_from_name(std::string_view name) {
    for (const ObjectiveKind k : {ObjectiveKind::Home, ObjectiveKind::Central, ObjectiveKind::Expansion}) {
        if (objective_kind_name(k) == name) return k;
    }
    return std::nullopt;
}

void check_mission_data(const GameState& state, std::string_view where) {
    const bool rule = state.result_rule == ResultRule::Mission;
    if (rule != state.mission.has_value()) {
        fail(where, rule ? "result \"mission\" needs a \"mission\" block"
                         : "a \"mission\" block needs result \"mission\"");
    }
    if (!state.mission) return;
    const Mission& m = *state.mission;
    if (m.first_scoring_round < 1 || m.first_scoring_round > state.battle_rounds) {
        fail(where, "first_scoring_round " + std::to_string(m.first_scoring_round) + " is not a battle round (1.." +
                        std::to_string(state.battle_rounds) + ")");
    }
    if (m.kill_points < 1 || m.kill_points > kMaxKillPoints) {
        fail(where, "kill_vp points " + std::to_string(m.kill_points) + " must be 1.." + std::to_string(kMaxKillPoints));
    }
    if (m.kill_vp < 0 || m.kill_vp > kMaxKillVp) {
        fail(where, "kill_vp vp " + std::to_string(m.kill_vp) + " must be 0.." + std::to_string(kMaxKillVp));
    }
    if (m.objectives.empty() || m.objectives.size() > kMaxObjectives) {
        fail(where, "a mission has 1.." + std::to_string(kMaxObjectives) + " objectives, not " +
                        std::to_string(m.objectives.size()));
    }
    for (const ObjectiveArea& a : m.objectives) {
        const std::string label = "objective '" + a.name + "'";
        if (a.name.empty()) fail(where, "an objective needs a name");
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
        if (!(a.diameter_mm > 0.0f)) fail(where, label + " needs a diameter greater than 0");
        const float r = a.diameter_mm * 0.5f;
        // A circle wholly on the battlefield; a polygon's derived circle (round its corners) may reach past an edge
        // its polygon stays inside (D-131), so only the polygon is checked for it, above.
        if (!a.shape && (a.centre.x - r < -EPS_MM || a.centre.y - r < -EPS_MM ||
                         a.centre.x + r > state.battlefield.width_mm + EPS_MM ||
                         a.centre.y + r > state.battlefield.depth_mm + EPS_MM)) {
            fail(where, label + " is not wholly within the battlefield");
        }
        for (const int vp : a.vp) {
            if (vp < 0 || vp > kMaxObjectiveVp) {
                fail(where, label + " has VP " + std::to_string(vp) + "; VP must be 0.." + std::to_string(kMaxObjectiveVp));
            }
        }
    }
    for (const int vp : m.objective_vp) {
        if (vp < 0) fail(where, "objective VP scored can't be negative (" + std::to_string(vp) + ")");
    }
    // M118 (D-120, own decision): a home objective lies within exactly one side's deployment zone (it is that side's
    // home objective), and each side has at most one.
    std::array<int, 2> homes{};
    for (const ObjectiveArea& a : m.objectives) {
        if (a.kind != ObjectiveKind::Home) continue;
        const bool in_a = objective_within(zone_of(state, Side::A), a);
        const bool in_b = objective_within(zone_of(state, Side::B), a);
        if (in_a == in_b) {
            throw DataError(std::string(where) + ": D-120: home objective '" + a.name + "' is within " +
                            (in_a ? "both deployment zones" : "neither deployment zone") +
                            " (a home objective is within its own side's zone)");
        }
        if (++homes[in_a ? 0 : 1] == 2) {
            throw DataError(std::string(where) + ": D-120: side " + (in_a ? "A" : "B") +
                            " has two home objectives (each side has at most one)");
        }
    }
    // Every total stays far below INT_MAX: at most kMaxObjectives x kMaxObjectiveVp per scoring (32,000) over the
    // battle rounds, and kill VP at most (the sum of every unit's points / kill_points) x kill_vp.
    std::int64_t points = 0;
    for (const Unit& u : state.units) points += u.points;
    for (const Unit& u : state.undeployed) points += u.points;
    for (const Unit& u : state.reserves) points += u.points;  // M110 (D-112)
    for (const EmbarkedUnit& e : state.embarked) points += e.unit.points;  // M111 (D-113)
    const std::int64_t kill_max = (points / m.kill_points) * m.kill_vp;
    const std::int64_t scoring_max = std::int64_t{state.battle_rounds} * static_cast<std::int64_t>(m.objectives.size()) *
                                     kMaxObjectiveVp;
    if (kill_max + scoring_max + m.objective_vp[0] + m.objective_vp[1] > std::int64_t{1} << 30) {
        fail(where, "the mission's VP could pass 2^30");
    }
}

}  // namespace wh40k::core
