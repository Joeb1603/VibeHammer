// M118 (D-120): battlefield roles and the mission file. The six deployment maps of the mission pack's layouts
// (data/deployments/), zones of any shape (convex parts minus circle cut-outs, core/geometry/region), the Attacker and
// the Defender, territories, No Man's Land, table quarters, the centre, typed objectives (home, central, expansion),
// mission files (data/missions/), and set-up on a map (03.02, 24.32 Scouts, 24.20 Infiltrators, 20.04 ingress). D-009's
// within and wholly within throughout.

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <limits>
#include <string>
#include <variant>
#include <vector>

#include "core/data/datasheet.hpp"
#include "core/data/load_error.hpp"
#include "core/data/scenario_loader.hpp"
#include "core/engine/engine.hpp"
#include "core/engine/replay.hpp"
#include "core/geometry/region.hpp"
#include "core/geometry/units.hpp"
#include "core/serialization/json.hpp"
#include "core/state/battlefield_roles.hpp"
#include "core/state/deployment.hpp"
#include "core/state/deployment_map.hpp"
#include "core/state/pre_battle.hpp"
#include "core/state/queries.hpp"
#include "core/state/reserves.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using wh40k::test::at;
using wh40k::test::decider;
using wh40k::test::in;
using wh40k::test::neutral_action;
using wh40k::test::rejection;
using wh40k::test::repo_root;
using wh40k::test::starts_with;
using Json = nlohmann::json;

namespace {

constexpr const char* kSnD = "tests/data/scenarios/m118_search_and_destroy_44x60.json";
constexpr const char* kDoW = "tests/data/scenarios/m118_dawn_of_war_44x60.json";
constexpr const char* kObjectives = "data/scenarios/incursion_objectives_44x60.json";
constexpr const char* kHouse = "data/missions/house_d084.json";
const std::vector<std::string> kMaps{"tipping_point",    "search_and_destroy", "crucible_of_battle",
                                     "hammer_and_anvil", "dawn_of_war",        "sweeping_engagement"};

// The fixtures' units (the rosters', in file order): Side A 1-5, Side B 6-14.
constexpr UnitId kChaosLord{2};
constexpr UnitId kGenestealers{7};
constexpr UnitId kScreamerKiller{8};
constexpr UnitId kTyrannofex{11};

DatasheetResolver resolver() {
    return [](const std::string& f) { return load_datasheet(repo_root() / f); };
}
JsonFileResolver files() {
    return [](const std::string& p) { return read_json_file(repo_root() / p); };
}
Json json_of(const std::string& path) { return read_json_file(repo_root() / path); }
GameState build(const Json& j) { return build_game_state(j, resolver(), files()); }
GameState fixture(const char* path = kSnD) { return build(json_of(path)); }

std::string load_problem(const Json& j) {
    try {
        (void)build(j);
    } catch (const DataError& e) {
        return e.what();
    }
    return "";
}

std::string map_problem(const Json& j) {
    try {
        (void)parse_deployment_map_file(j, "test map");
    } catch (const DataError& e) {
        return e.what();
    }
    return "";
}

bool has(const std::string& s, const std::string& part) { return s.find(part) != std::string::npos; }

std::string map_path(const std::string& id) { return "data/deployments/" + id + ".json"; }

// The S&D fixture's armies on another map, without a mission (decided on points destroyed, D-076).
Json on_map(const std::string& id) {
    Json j = json_of(kSnD);
    j["deployment_map"] = map_path(id);
    j.erase("mission");
    j["result"] = "points_destroyed";
    return j;
}

DeploymentMapFile map_file(const std::string& id) { return load_deployment_map_file(repo_root() / map_path(id)); }

BasePose disc(float x_in, float y_in, float diameter_mm = 1.0f) {
    return BasePose{at(x_in, y_in), Base{BaseShape::Round, diameter_mm, 0.0f}, 0.0f};
}
BasePose disc_mm(double x, double y, float diameter_mm) {
    return BasePose{Position{static_cast<float>(x), static_cast<float>(y), 0.0f}, Base{BaseShape::Round, diameter_mm, 0.0f},
                    0.0f};
}

double polygon_area(const std::vector<Position>& p) {
    double a = 0.0;
    for (std::size_t i = 0; i < p.size(); ++i) {
        const Position& u = p[i];
        const Position& v = p[(i + 1) % p.size()];
        a += static_cast<double>(u.x) * v.y - static_cast<double>(v.x) * u.y;
    }
    return 0.5 * a;
}

std::vector<Position> box(float x0, float y0, float x1, float y1) {
    return {Position{x0, y0, 0.0f}, Position{x1, y0, 0.0f}, Position{x1, y1, 0.0f}, Position{x0, y1, 0.0f}};
}

// Starts the game and answers every DeployUnits decision with the engine's proposal (legal_actions' first action for
// the side), failing on CannotSetUp, until the deployment step is over.
void deploy_all(GameState& gs) {
    if (!gs.pending) (void)start_game(gs);
    for (int guard = 0; guard < 64 && gs.pending && std::holds_alternative<decision::DeployUnits>(gs.pending->kind);
         ++guard) {
        const Side side = gs.pending->side;
        const GameAction a = legal_actions(gs, side).front();
        ASSERT_TRUE(std::holds_alternative<action::DeployUnit>(a)) << "no spot for a unit of side " << int(side);
        const ValidationResult v = validate_action(gs, side, a);
        ASSERT_TRUE(v.ok()) << v.reasons.front();
        (void)apply_action(gs, side, a);
    }
}

// Unit `id` (waiting to be set up), its models at these points (inches), facing 0.
action::DeployUnit place(const GameState& gs, UnitId id, const std::vector<std::pair<float, float>>& points) {
    const Unit* u = find_undeployed(gs, id);
    if (u == nullptr) u = find_in_reserves(gs, id);
    action::DeployUnit a{id, {}};
    if (u == nullptr) {
        ADD_FAILURE() << "unit " << id.v << " is not waiting";
        return a;
    }
    for (std::size_t i = 0; i < u->models.size() && i < points.size(); ++i) {
        a.models.push_back(ModelPlacement{u->models[i].id, at(points[i].first, points[i].second), 0.0f});
    }
    return a;
}

bool has_reason(const std::vector<std::string>& reasons, const std::string& prefix) {
    return std::any_of(reasons.begin(), reasons.end(), [&](const std::string& r) { return starts_with(r, prefix); });
}

// The Search and Destroy cut-out: the circle of 9" radius at the centre of the battlefield.
const double kCx = in(22.0f);
const double kCy = in(30.0f);
const double kR = in(9.0f);

// A one-model unit (round base) of `id` set up with its base's edge `gap_mm` from the cut-out circle, on the ray from
// the centre at `deg` degrees (-45: into the south-east quarter, Side B's on the S&D fixture).
action::DeployUnit against_the_cutout(const GameState& gs, UnitId id, double gap_mm, double deg = -45.0) {
    const Unit* u = find_undeployed(gs, id);
    action::DeployUnit a{id, {}};
    if (u == nullptr || u->models.size() != 1) {
        ADD_FAILURE() << "unit " << id.v << " is not a one-model unit waiting";
        return a;
    }
    const double d = kR + 0.5 * u->models[0].base.diameter_mm + gap_mm;
    const double rad = deg * 3.14159265358979323846 / 180.0;
    a.models.push_back(ModelPlacement{
        u->models[0].id,
        Position{static_cast<float>(kCx + d * std::cos(rad)), static_cast<float>(kCy + d * std::sin(rad)), 0.0f}, 0.0f});
    return a;
}

// The distance from point (x, y) to the S&D Attacker's zone, by brute force: the rectangle (0, 30")-(22", 60") minus
// the open 9" disc at the centre (its boundary sampled finely).
double brute_snd_attacker_distance(double x, double y) {
    const double x0 = 0.0;
    const double x1 = in(22.0f);
    const double y0 = in(30.0f);
    const double y1 = in(60.0f);
    const double qx = std::clamp(x, x0, x1);
    const double qy = std::clamp(y, y0, y1);
    if (std::hypot(qx - kCx, qy - kCy) >= kR) return std::hypot(x - qx, y - qy);
    double best = std::numeric_limits<double>::infinity();
    constexpr int kSamples = 20000;
    for (int i = 0; i <= kSamples; ++i) {  // the arc inside the rectangle: angles 90..180 degrees
        const double a = (90.0 + 90.0 * i / kSamples) * 3.14159265358979323846 / 180.0;
        best = std::min(best, std::hypot(x - (kCx + kR * std::cos(a)), y - (kCy + kR * std::sin(a))));
    }
    const auto edge = [&](double ax, double ay, double bx, double by) {
        for (int i = 0; i <= kSamples; ++i) {
            const double px = ax + (bx - ax) * i / kSamples;
            const double py = ay + (by - ay) * i / kSamples;
            if (std::hypot(px - kCx, py - kCy) >= kR) best = std::min(best, std::hypot(x - px, y - py));
        }
    };
    edge(x0, y0, x1, y0);
    edge(x1, y0, x1, y1);
    return best;
}

}  // namespace

// ==== D120_DeploymentMaps: the six maps ====

TEST(D120_DeploymentMaps, EveryMapFileLoads) {
    const std::vector<std::string> names{"Tipping Point",    "Search and Destroy", "Crucible of Battle",
                                         "Hammer and Anvil", "Dawn of War",        "Sweeping Engagement"};
    for (std::size_t i = 0; i < kMaps.size(); ++i) {
        const DeploymentMapFile f = map_file(kMaps[i]);
        EXPECT_EQ(f.map.name, names[i]);
        EXPECT_FLOAT_EQ(f.battlefield.width_mm, in(44.0f));
        EXPECT_FLOAT_EQ(f.battlefield.depth_mm, in(60.0f));
        ASSERT_TRUE(f.map.geometry);
        EXPECT_FALSE(f.map.geometry->attacker_zone.inside.empty());
        EXPECT_FALSE(f.map.geometry->defender_territory.inside.empty());
        EXPECT_EQ(f.map.defender_edge, opposite_edge(f.map.attacker_edge));
    }
    EXPECT_EQ(map_file("dawn_of_war").map.attacker_edge, BattlefieldEdge::West);
    EXPECT_EQ(map_file("sweeping_engagement").map.defender_edge, BattlefieldEdge::East);
    EXPECT_EQ(map_file("search_and_destroy").map.attacker_edge, BattlefieldEdge::North);
}

TEST(D120_DeploymentMaps, SamplePointsMatchTheMeasuredLayouts) {
    struct Case {
        std::string map;
        std::vector<std::pair<float, float>> attacker_in, attacker_out, defender_in, defender_out;
    };
    const std::vector<Case> cases{
        {"tipping_point", {{10, 44}, {30, 50}, {2, 59}}, {{30, 44}, {10, 38}, {22.5f, 46}}, {{30, 16}, {5, 5}},
         {{10, 16}, {21.5f, 14}}},
        {"search_and_destroy", {{5, 55}, {12, 31}, {21, 45}}, {{20, 32}, {14, 31}, {23, 45}, {5, 29}},
         {{40, 5}, {32, 29.5f}}, {{24, 28}, {21, 5}}},
        {"crucible_of_battle", {{5, 55}, {1, 31.5f}}, {{40, 35}, {10, 35}}, {{40, 5}, {43, 28}}, {{5, 25}, {30, 25}}},
        {"hammer_and_anvil", {{22, 50}, {1, 43}}, {{22, 40}}, {{22, 10}}, {{22, 20}}},
        {"dawn_of_war", {{6, 30}, {11.5f, 59}}, {{14, 30}}, {{38, 30}, {32.5f, 1}}, {{30, 30}}},
        {"sweeping_engagement", {{4, 10}, {12, 40}}, {{12, 10}, {16, 40}}, {{32, 10}, {40, 40}}, {{32, 40}, {28, 10}}},
    };
    for (const Case& c : cases) {
        const DeploymentMapFile f = map_file(c.map);
        const MapGeometry& g = *f.map.geometry;
        for (const auto& [x, y] : c.attacker_in) EXPECT_TRUE(region_wholly_within(g.attacker_zone, disc(x, y))) << c.map << " " << x << "," << y;
        for (const auto& [x, y] : c.attacker_out) EXPECT_FALSE(region_within(g.attacker_zone, disc(x, y))) << c.map << " " << x << "," << y;
        for (const auto& [x, y] : c.defender_in) EXPECT_TRUE(region_wholly_within(g.defender_zone, disc(x, y))) << c.map << " " << x << "," << y;
        for (const auto& [x, y] : c.defender_out) EXPECT_FALSE(region_within(g.defender_zone, disc(x, y))) << c.map << " " << x << "," << y;
    }
}

TEST(D120_DeploymentMaps, ZonesAreApartOnTheirEdgesAndWhollyWithinTheirTerritories) {
    for (const std::string& id : kMaps) {
        const DeploymentMapFile f = map_file(id);
        const MapGeometry& g = *f.map.geometry;
        for (const TerrainShape& piece : g.attacker_zone.inside) {
            EXPECT_GT(region_distance(g.defender_zone, piece), 1.0f) << id;
            EXPECT_TRUE(region_wholly_within(g.attacker_territory, piece)) << id;
            EXPECT_FALSE(region_within(g.defender_territory, piece) &&
                         region_distance(g.defender_territory, piece) == 0.0f &&
                         !region_wholly_within(g.attacker_territory, piece))
                << id;
        }
        for (const TerrainShape& piece : g.defender_zone.inside) {
            EXPECT_TRUE(region_wholly_within(g.defender_territory, piece)) << id;
        }
        // Each zone reaches its own battlefield edge; the two territories cover the battlefield.
        const auto reaches = [&](const RegionGeometry& z, BattlefieldEdge e) {
            switch (e) {
                case BattlefieldEdge::North: return z.bounds.max_y >= f.battlefield.depth_mm - EPS_MM;
                case BattlefieldEdge::South: return z.bounds.min_y <= EPS_MM;
                case BattlefieldEdge::East: return z.bounds.max_x >= f.battlefield.width_mm - EPS_MM;
                case BattlefieldEdge::West: return z.bounds.min_x <= EPS_MM;
            }
            return false;
        };
        EXPECT_TRUE(reaches(g.attacker_zone, f.map.attacker_edge)) << id;
        EXPECT_TRUE(reaches(g.defender_zone, f.map.defender_edge)) << id;
        const double field = static_cast<double>(f.battlefield.width_mm) * f.battlefield.depth_mm;
        EXPECT_NEAR(region_area(g.attacker_territory) + region_area(g.defender_territory), field, field * 1e-6) << id;
    }
}

TEST(D120_DeploymentMaps, TheZonesAreasAreTheLayouts) {
    const double sq_in = static_cast<double>(in(1.0f)) * in(1.0f);
    const auto area_in = [&](const std::string& id, bool attacker) {
        const DeploymentMapFile f = map_file(id);
        const MapGeometry& g = *f.map.geometry;
        return region_area(attacker ? g.attacker_zone : g.defender_zone) / sq_in;
    };
    EXPECT_NEAR(area_in("tipping_point", true), 44.0 * 12.0 + 22.0 * 8.0, 0.01);
    EXPECT_NEAR(area_in("hammer_and_anvil", false), 44.0 * 18.0, 0.01);
    EXPECT_NEAR(area_in("dawn_of_war", true), 12.0 * 60.0, 0.01);
    EXPECT_NEAR(area_in("crucible_of_battle", true), 0.5 * 44.0 * 30.0, 0.01);
    EXPECT_NEAR(area_in("sweeping_engagement", false), 14.0 * 30.0 + 8.0 * 30.0, 0.01);
    // A quarter less a quarter of the 9" circle (the polygon about it: a hair less).
    const double snd = 22.0 * 30.0 - 0.25 * 3.14159265358979323846 * 81.0;
    EXPECT_NEAR(area_in("search_and_destroy", true), snd, 0.01);
    EXPECT_LE(area_in("search_and_destroy", true), snd);
}

TEST(D120_DeploymentMaps, BrokenMapsAreRefused) {
    const Json snd = json_of(map_path("search_and_destroy"));
    const Json tp = json_of(map_path("tipping_point"));
    // An L as one polygon: not convex.
    Json j = tp;
    j["attacker"]["zone"]["parts"] = Json::array({{{"polygon_in", {{0, 40}, {22, 40}, {22, 48}, {44, 48}, {44, 60}, {0, 60}}}}});
    EXPECT_TRUE(has(map_problem(j), "D-120: the Attacker's zone part 1 is not a convex polygon")) << map_problem(j);
    // Overlapping parts.
    j = snd;
    j["attacker"]["zone"]["parts"].push_back({{"polygon_in", {{0, 30}, {10, 30}, {10, 40}, {0, 40}}}});
    EXPECT_TRUE(has(map_problem(j), "overlaps part 1")) << map_problem(j);
    // A zone across the territory line.
    j = json_of(map_path("dawn_of_war"));
    j["territory_line_in"] = {{10, 0}, {10, 60}};
    EXPECT_TRUE(has(map_problem(j), "crosses the territory line")) << map_problem(j);
    // Edges that are not opposite.
    j = snd;
    j["defender"]["edge"] = "west";
    EXPECT_TRUE(has(map_problem(j), "must be opposite battlefield edges")) << map_problem(j);
    // Unknown keys, a wrong kind, a part off the battlefield, the zones overlapping, a line end inside the battlefield.
    j = snd;
    j["colour"] = "red";
    EXPECT_TRUE(has(map_problem(j), "D-120")) << map_problem(j);
    j = snd;
    j["kind"] = "vibehammer-mission";
    EXPECT_TRUE(has(map_problem(j), "D-120")) << map_problem(j);
    j = snd;
    j["attacker"]["zone"]["parts"][0]["polygon_in"] = {{0, 30}, {22, 30}, {22, 61}, {0, 61}};
    EXPECT_TRUE(has(map_problem(j), "is not wholly on the battlefield")) << map_problem(j);
    j = snd;
    j["defender"]["zone"]["parts"][0]["polygon_in"] = {{10, 0}, {44, 0}, {44, 40}, {10, 40}};
    EXPECT_FALSE(map_problem(j).empty());
    j = snd;
    j["territory_line_in"] = {{0, 0}, {30, 40}};
    EXPECT_TRUE(has(map_problem(j), "each end of the territory line is a point on a battlefield edge")) << map_problem(j);
    // Nothing left after the cut-outs.
    j = snd;
    j["attacker"]["zone"]["cutouts"] = {{{"circle_in", {{"x", 11}, {"y", 45}, {"diameter", 60}}}}};
    EXPECT_TRUE(has(map_problem(j), "has nothing left after its cut-outs")) << map_problem(j);
    // The well-formed files load.
    EXPECT_EQ(map_problem(snd), "");
    EXPECT_EQ(map_problem(tp), "");
}

TEST(D120_DeploymentMaps, AScenarioOnAMapIsChecked) {
    // The battlefield must be the map's.
    Json j = json_of(kSnD);
    j["battlefield"] = {{"width_in", 60.0}, {"depth_in", 44.0}};
    EXPECT_TRUE(has(load_problem(j), "D-120")) << load_problem(j);
    // A map needs the Attacker, and the Attacker a map.
    j = json_of(kSnD);
    j.erase("attacker");
    EXPECT_TRUE(has(load_problem(j), "D-120")) << load_problem(j);
    j = json_of(kObjectives);
    j["attacker"] = "A";
    EXPECT_TRUE(has(load_problem(j), "D-120")) << load_problem(j);
    // No strip zone on a map; hand deployment only.
    j = json_of(kSnD);
    j["sides"]["A"]["deployment_zone"] = {{"edge", "north"}, {"depth_in", 12}};
    EXPECT_TRUE(has(load_problem(j), "D-120")) << load_problem(j);
    j = json_of(kSnD);
    j.erase("deployment");
    EXPECT_TRUE(has(load_problem(j), "D-120")) << load_problem(j);
    // A map file that is not one, and a missing file.
    j = json_of(kSnD);
    j["deployment_map"] = kHouse;
    EXPECT_TRUE(has(load_problem(j), "D-120")) << load_problem(j);
    j = json_of(kSnD);
    j["deployment_map"] = "data/deployments/no_such_map.json";
    EXPECT_FALSE(load_problem(j).empty());
    // The two-argument build refuses a file reference.
    EXPECT_THROW((void)build_game_state(json_of(kSnD), resolver()), DataError);
    // The fixtures load, and load_scenario resolves the paths against the repository.
    EXPECT_EQ(load_problem(json_of(kSnD)), "");
    EXPECT_EQ(load_problem(json_of(kDoW)), "");
    EXPECT_EQ(load_scenario(repo_root() / kSnD, repo_root()), fixture());
}

// ==== D120_Region: zones of any shape ====

TEST(D120_Region, ConvexDifferenceCoversExactlyTheDifference) {
    const std::vector<Position> a = box(0.0f, 0.0f, 100.0f, 100.0f);
    const auto total = [](const std::vector<std::vector<Position>>& pieces) {
        double s = 0.0;
        for (const auto& p : pieces) {
            EXPECT_TRUE(is_convex_ccw(p));
            s += polygon_area(p);
        }
        return s;
    };
    EXPECT_NEAR(total(region_detail::convex_difference(a, box(25.0f, 25.0f, 75.0f, 75.0f))), 7500.0, 1e-3);
    EXPECT_NEAR(total(region_detail::convex_difference(a, box(50.0f, -10.0f, 150.0f, 110.0f))), 5000.0, 1e-3);
    EXPECT_NEAR(total(region_detail::convex_difference(a, box(200.0f, 0.0f, 300.0f, 100.0f))), 10000.0, 1e-3);
    EXPECT_TRUE(region_detail::convex_difference(a, box(-1.0f, -1.0f, 101.0f, 101.0f)).empty());
    // The pieces don't overlap.
    const auto pieces = region_detail::convex_difference(a, box(25.0f, 25.0f, 75.0f, 75.0f));
    for (std::size_t i = 0; i < pieces.size(); ++i) {
        for (std::size_t k = 0; k < i; ++k) EXPECT_FALSE(region_detail::convex_polygons_overlap(pieces[i], pieces[k], 1e-6));
    }
}

TEST(D120_Region, TheCutOutsPolygonStaysWithinHalfTheTolerance) {
    for (const double r : {5.0, 50.0, 228.6, 1000.0}) {
        const int n = region_detail::circumscribed_sides(r, 0.5 * EPS_MM);
        EXPECT_LE(r / std::cos(3.14159265358979323846 / n) - r, 0.5 * EPS_MM) << r;
        EXPECT_GE(n, 8);
    }
}

TEST(D120_Region, WhollyWithinAtTheCircleIsExact) {
    const DeploymentMapFile f = map_file("search_and_destroy");
    const MapGeometry& g = *f.map.geometry;
    const double dir_x = -std::sqrt(0.5);  // into the Attacker's quarter (north-west)
    const double dir_y = std::sqrt(0.5);
    const auto at_gap = [&](double gap_mm) {
        const double d = kR + 16.0 + gap_mm;
        return disc_mm(kCx + d * dir_x, kCy + d * dir_y, 32.0f);
    };
    EXPECT_TRUE(region_wholly_within(g.attacker_zone, at_gap(0.005)));
    EXPECT_TRUE(region_wholly_within(g.attacker_zone, at_gap(-0.005)));  // overlapping by less than EPS_MM
    EXPECT_FALSE(region_wholly_within(g.attacker_zone, at_gap(-0.02)));  // by more
    EXPECT_TRUE(region_within(g.attacker_zone, at_gap(-0.02)));
    EXPECT_TRUE(region_within(g.attacker_zone, at_gap(-20.0)));
    EXPECT_FALSE(region_wholly_within(g.attacker_zone, at_gap(-20.0)));
}

TEST(D120_Region, RoundBasesMatchBruteForceAroundTheCutOut) {
    const DeploymentMapFile f = map_file("search_and_destroy");
    const MapGeometry& g = *f.map.geometry;
    const RegionGeometry& zone = g.attacker_zone;
    constexpr float kDiameter = 32.0f;
    const double r = 0.5 * kDiameter;
    int checked = 0;
    for (double x = in(8.0f); x <= in(26.0f); x += 19.7) {
        for (double y = in(24.0f); y <= in(42.0f); y += 19.7) {
            const BasePose pose = disc_mm(x, y, kDiameter);
            const double point = brute_snd_attacker_distance(x, y);
            const double expect = std::max(0.0, point - r);
            EXPECT_NEAR(region_distance(zone, pose), expect, 0.02) << x << "," << y;
            if (std::abs(expect - EPS_MM) > 0.05) EXPECT_EQ(region_within(zone, pose), expect <= EPS_MM) << x << "," << y;
            // Wholly within: the disc in the quarter and clear of the circle (EPS_MM).
            const double margin = std::min({x - r, in(22.0f) - (x + r), y - r - in(30.0f), in(60.0f) - (y + r),
                                            std::hypot(x - kCx, y - kCy) - kR - r});
            if (std::abs(margin + EPS_MM) > 0.05) {
                EXPECT_EQ(region_wholly_within(zone, pose), margin >= -EPS_MM) << x << "," << y;
            }
            ++checked;
        }
    }
    EXPECT_GT(checked, 300);
}

TEST(D120_Region, OvalsAtTheInnerCornerOfAnL) {
    const DeploymentMapFile f = map_file("tipping_point");
    const MapGeometry& g = *f.map.geometry;
    const RegionGeometry& zone = g.attacker_zone;  // (0,48)-(44,60) and (0,40)-(22,48)
    const Base oval{BaseShape::Oval, 35.0f, 60.0f};
    for (float x = 18.0f; x <= 26.0f; x += 0.5f) {
        for (float y = 44.0f; y <= 52.0f; y += 0.5f) {
            for (const float facing : {0.0f, 45.0f, 90.0f, 135.0f}) {
                const BasePose pose{at(x, y), oval, facing};
                const bool wholly = region_wholly_within(zone, pose);
                const bool within = region_within(zone, pose);
                const float d = region_distance(zone, pose);
                if (wholly) EXPECT_TRUE(within) << x << "," << y << " " << facing;
                EXPECT_EQ(within, d <= EPS_MM) << x << "," << y << " " << facing;
            }
        }
    }
    // Across the seam between the two parts: wholly within; in the notch: not.
    EXPECT_TRUE(region_wholly_within(zone, BasePose{at(10.0f, 48.0f), oval, 90.0f}));
    EXPECT_TRUE(region_wholly_within(zone, BasePose{at(20.5f, 49.5f), oval, 45.0f}));
    EXPECT_FALSE(region_within(zone, BasePose{at(26.0f, 44.0f), oval, 0.0f}));
    // At facing 90 its length runs west to east (D-074): it reaches x < 22"; at facing 0 it doesn't.
    EXPECT_TRUE(region_within(zone, BasePose{at(23.0f, 46.0f), oval, 90.0f}));
    EXPECT_FALSE(region_wholly_within(zone, BasePose{at(23.0f, 46.0f), oval, 90.0f}));
    EXPECT_FALSE(region_within(zone, BasePose{at(23.0f, 46.0f), oval, 0.0f}));
}

// ==== D009_WithinWhollyWithin: zones, territories, quarters, No Man's Land ====

TEST(D009_WithinWhollyWithin, TouchingAZoneOfAMapIsWithinIt) {
    const GameState gs = fixture(kDoW);
    const RegionRef a = zone_of(gs, Side::A);  // the west 12"
    const BasePose touching{Position{in(12.0f) + 16.0f, in(30.0f), 0.0f}, Base{BaseShape::Round, 32.0f, 0.0f}, 0.0f};
    EXPECT_TRUE(pose_within(a, touching));
    EXPECT_FALSE(pose_wholly_within(a, touching));
    EXPECT_FLOAT_EQ(pose_distance(a, touching), 0.0f);
    const BasePose apart{Position{in(12.0f) + 16.5f, in(30.0f), 0.0f}, Base{BaseShape::Round, 32.0f, 0.0f}, 0.0f};
    EXPECT_FALSE(pose_within(a, apart));
    EXPECT_NEAR(pose_distance(a, apart), 0.5f, 1e-3f);
    EXPECT_TRUE(pose_wholly_within(a, disc(11.0f, 30.0f, 32.0f)));
}

TEST(D009_WithinWhollyWithin, NoMansLandIsOutsideBothZones) {
    const GameState gs = fixture(kDoW);
    EXPECT_TRUE(pose_within_no_mans_land(gs, disc(12.0f, 30.0f, 32.0f)));  // across the zone's edge
    EXPECT_FALSE(pose_wholly_within_no_mans_land(gs, disc(12.0f, 30.0f, 32.0f)));
    EXPECT_TRUE(pose_wholly_within_no_mans_land(gs, disc(22.0f, 30.0f, 32.0f)));
    EXPECT_FALSE(pose_within_no_mans_land(gs, disc(6.0f, 30.0f, 32.0f)));
    EXPECT_FALSE(pose_within_no_mans_land(gs, disc(38.0f, 30.0f, 32.0f)));
    // On S&D the circle at the centre is No Man's Land.
    const GameState snd = fixture();
    EXPECT_TRUE(pose_wholly_within_no_mans_land(snd, disc(22.0f, 30.0f, 32.0f)));
    EXPECT_TRUE(pose_wholly_within_no_mans_land(snd, disc(33.0f, 45.0f, 32.0f)));
    EXPECT_FALSE(pose_within_no_mans_land(snd, disc(5.0f, 55.0f, 32.0f)));
    // Without a map: the strips.
    const GameState legacy = load_scenario(repo_root() / kObjectives, repo_root());
    EXPECT_TRUE(pose_wholly_within_no_mans_land(legacy, disc(22.0f, 30.0f, 32.0f)));
    EXPECT_FALSE(pose_within_no_mans_land(legacy, disc(22.0f, 6.0f, 32.0f)));
}

TEST(D009_WithinWhollyWithin, TerritoriesAndTableQuarters) {
    const GameState gs = fixture();
    const RegionRef a = territory_of(gs, Side::A).value();
    const RegionRef b = territory_of(gs, Side::B).value();
    EXPECT_TRUE(pose_wholly_within(a, disc(5.0f, 55.0f, 32.0f)));
    EXPECT_FALSE(pose_within(a, disc(40.0f, 5.0f, 32.0f)));
    EXPECT_TRUE(pose_wholly_within(b, disc(40.0f, 5.0f, 32.0f)));
    // The centre is on the line: within both, wholly within neither.
    EXPECT_TRUE(pose_within(a, disc(22.0f, 30.0f, 32.0f)));
    EXPECT_TRUE(pose_within(b, disc(22.0f, 30.0f, 32.0f)));
    EXPECT_FALSE(pose_wholly_within(a, disc(22.0f, 30.0f, 32.0f)));
    // Quarters: south-west, south-east, north-west, north-east.
    const auto q = table_quarters(gs);
    EXPECT_TRUE(pose_wholly_within(q[0], disc(5.0f, 5.0f, 32.0f)));
    EXPECT_TRUE(pose_wholly_within(q[1], disc(40.0f, 5.0f, 32.0f)));
    EXPECT_TRUE(pose_wholly_within(q[2], disc(5.0f, 55.0f, 32.0f)));
    EXPECT_TRUE(pose_wholly_within(q[3], disc(40.0f, 55.0f, 32.0f)));
    for (const RegionRef& r : q) {
        EXPECT_TRUE(pose_within(r, disc(22.0f, 30.0f, 32.0f)));
        EXPECT_FALSE(pose_wholly_within(r, disc(22.0f, 30.0f, 32.0f)));
    }
    EXPECT_FALSE(pose_within(q[0], disc(40.0f, 55.0f, 32.0f)));
    // A unit: within when any model is, wholly within when every one is.
    Unit u = gs.undeployed.front();
    u.models.resize(2);
    u.models[0].position = at(5.0f, 5.0f);
    u.models[1].position = at(25.0f, 5.0f);
    EXPECT_TRUE(unit_within(q[0], u));
    EXPECT_FALSE(unit_wholly_within(q[0], u));
    u.models[1].position = at(8.0f, 5.0f);
    EXPECT_TRUE(unit_wholly_within(q[0], u));
    u.models.clear();
    EXPECT_FALSE(unit_wholly_within(q[0], u));
}

// ==== D120_Roles: the Attacker and the Defender ====

TEST(D120_Roles, TheAttackerAndTheDefenderAndTheirEdges) {
    const GameState snd = fixture();
    EXPECT_EQ(attacker_side(snd), Side::A);
    EXPECT_EQ(defender_side(snd), Side::B);
    EXPECT_EQ(role_of(snd, Side::A), BattleRole::Attacker);
    EXPECT_EQ(role_of(snd, Side::B), BattleRole::Defender);
    EXPECT_EQ(battlefield_edge_of(snd, Side::A), BattlefieldEdge::North);
    EXPECT_EQ(battlefield_edge_of(snd, Side::B), BattlefieldEdge::South);
    // Side B as the Attacker: the roles and edges change sides.
    Json j = json_of(kDoW);
    j["attacker"] = "B";
    j.erase("mission");
    j["result"] = "points_destroyed";
    const GameState dow = build(j);
    EXPECT_EQ(attacker_side(dow), Side::B);
    EXPECT_EQ(battlefield_edge_of(dow, Side::B), BattlefieldEdge::West);
    EXPECT_EQ(battlefield_edge_of(dow, Side::A), BattlefieldEdge::East);
    EXPECT_TRUE(pose_wholly_within(zone_of(dow, Side::B), disc(6.0f, 30.0f)));
    EXPECT_TRUE(pose_wholly_within(territory_of(dow, Side::A).value(), disc(30.0f, 30.0f)));
    // Without a map: no roles, no territories; a side's edge is its strip's.
    const GameState legacy = load_scenario(repo_root() / kObjectives, repo_root());
    EXPECT_FALSE(attacker_side(legacy));
    EXPECT_FALSE(defender_side(legacy));
    EXPECT_FALSE(role_of(legacy, Side::A));
    EXPECT_FALSE(territory_of(legacy, Side::A));
    EXPECT_EQ(battlefield_edge_of(legacy, Side::A), BattlefieldEdge::South);
    EXPECT_EQ(battlefield_edge_of(legacy, Side::B), BattlefieldEdge::North);
    EXPECT_EQ(zone_of(legacy, Side::A).rect, zone_rect(legacy.battlefield, *legacy.side(Side::A).deployment_zone));
}

TEST(D120_Roles, TheCentreAndTheEdges) {
    const GameState gs = fixture();
    EXPECT_EQ(battlefield_centre(gs), at(22.0f, 30.0f));
    Unit u = gs.undeployed.front();
    u.models.resize(1);
    u.models[0].base = Base{BaseShape::Round, 32.0f, 0.0f};
    u.models[0].position = Position{in(22.0f) + in(3.0f) + 16.0f, in(30.0f), 0.0f};  // its edge 3" from the centre
    EXPECT_TRUE(unit_within_centre(gs, u, in(3.0f)));
    EXPECT_FALSE(unit_within_centre(gs, u, in(2.9f)));
    u.models[0].position = Position{in(10.0f), in(59.0f), 0.0f};  // 25.4 - 16 = 9.4 mm from the north edge
    EXPECT_NEAR(edge_gap(gs, pose_of(u.models[0]), BattlefieldEdge::North), 9.4f, 1e-3f);
    EXPECT_TRUE(unit_within_edge(gs, u, BattlefieldEdge::North, in(1.0f)));
    EXPECT_FALSE(unit_within_edge(gs, u, BattlefieldEdge::North, in(0.3f)));
    EXPECT_FALSE(unit_within_edge(gs, u, BattlefieldEdge::South, in(6.0f)));
    EXPECT_TRUE(unit_within_edge(gs, u, BattlefieldEdge::West, in(10.0f)));
    // An oval by its extent across the edge.
    u.models[0].base = Base{BaseShape::Oval, 92.0f, 120.0f};
    u.models[0].position = Position{in(10.0f), in(60.0f) - 60.0f, 0.0f};
    u.models[0].facing_deg = 0.0f;  // its length south to north (D-074): it touches the north edge
    EXPECT_NEAR(edge_gap(gs, pose_of(u.models[0]), BattlefieldEdge::North), 0.0f, 1e-3f);
    u.models[0].facing_deg = 90.0f;  // its length west to east: 60 - 46 mm from the north edge
    EXPECT_NEAR(edge_gap(gs, pose_of(u.models[0]), BattlefieldEdge::North), 14.0f, 1e-3f);
}

// ==== D120_Objectives: home, central and expansion objectives ====

TEST(D120_Objectives, KindsAndHomeObjectives) {
    const GameState gs = fixture();
    const Mission& m = *gs.mission;
    ASSERT_EQ(m.objectives.size(), 5u);
    EXPECT_EQ(m.objectives[0].kind, ObjectiveKind::Central);
    EXPECT_EQ(m.objectives[1].kind, ObjectiveKind::Home);
    EXPECT_EQ(m.objectives[3].kind, ObjectiveKind::Expansion);
    EXPECT_EQ(home_objective(gs, Side::A), 1u);
    EXPECT_EQ(home_objective(gs, Side::B), 2u);
    EXPECT_EQ(objectives_of_kind(gs, ObjectiveKind::Expansion), (std::vector<std::size_t>{3, 4}));
    EXPECT_EQ(objectives_of_kind(gs, ObjectiveKind::Central), (std::vector<std::size_t>{0}));
    EXPECT_TRUE(objectives_of_kind(gs, ObjectiveKind::Unspecified).empty());
    EXPECT_EQ(objective_kind_from_name("expansion"), ObjectiveKind::Expansion);
    EXPECT_EQ(objective_kind_name(ObjectiveKind::Home), "home");
    EXPECT_FALSE(objective_kind_from_name("flank"));
    // An untyped mission (D-084's inline block) has no home objective.
    const GameState legacy = load_scenario(repo_root() / kObjectives, repo_root());
    EXPECT_FALSE(home_objective(legacy, Side::A));
    // The same block from the house mission file: its homes are within the strips.
    Json j = json_of(kObjectives);
    j["mission"] = kHouse;
    const GameState house = build(j);
    EXPECT_EQ(home_objective(house, Side::A), 1u);
    EXPECT_EQ(home_objective(house, Side::B), 2u);
}

TEST(D120_Objectives, AHomeObjectiveIsWithinExactlyOneZoneAndEachSideHasAtMostOne) {
    Json j = json_of(kSnD);
    j["mission"]["objectives"][1]["x_in"] = 30;  // the Attacker's home in No Man's Land
    j["mission"]["objectives"][1]["y_in"] = 45;
    EXPECT_TRUE(has(load_problem(j), "D-120")) << load_problem(j);
    j = json_of(kSnD);
    j["mission"]["objectives"][2]["x_in"] = 5;  // both homes in the Attacker's zone
    j["mission"]["objectives"][2]["y_in"] = 55;
    EXPECT_TRUE(has(load_problem(j), "D-120")) << load_problem(j);
    j = json_of(kSnD);
    j["mission"]["objectives"][3]["kind"] = "flank";
    EXPECT_TRUE(has(load_problem(j), "D-120")) << load_problem(j);
    j = json_of(kSnD);
    j["mission"]["objectives"][3]["kind"] = "home";  // a second home, in No Man's Land
    EXPECT_FALSE(load_problem(j).empty());
}

TEST(D120_Objectives, ObjectivesAndAreasInTerritoriesAndNoMansLand) {
    const GameState gs = fixture();
    const Mission& m = *gs.mission;
    EXPECT_TRUE(objective_within_no_mans_land(gs, m.objectives[0]));   // the Centre, in the cut-out
    EXPECT_TRUE(objective_within_no_mans_land(gs, m.objectives[3]));   // an expansion
    EXPECT_FALSE(objective_within_no_mans_land(gs, m.objectives[1]));  // a home, wholly within its zone
    EXPECT_TRUE(objective_wholly_within(zone_of(gs, Side::A), m.objectives[1]));
    EXPECT_TRUE(objective_wholly_within(territory_of(gs, Side::A).value(), m.objectives[3]));
    EXPECT_TRUE(objective_wholly_within(territory_of(gs, Side::B).value(), m.objectives[4]));
    EXPECT_TRUE(objective_within(territory_of(gs, Side::A).value(), m.objectives[0]));  // the line runs through it
    EXPECT_TRUE(objective_within(territory_of(gs, Side::B).value(), m.objectives[0]));
    // The objective itself, not its range: a marker's 40 mm disc.
    EXPECT_FLOAT_EQ(objective_shape(m.objectives[0]).diameter_mm, kObjectiveMarkerDiameterMm);
    // A terrain area's shape (D-120: within when any part of it is).
    const TerrainShape area = circle_shape(at(22.0f, 30.0f), in(4.0f));
    EXPECT_TRUE(area_within(territory_of(gs, Side::A).value(), area));
    EXPECT_FALSE(area_wholly_within(territory_of(gs, Side::A).value(), area));
    EXPECT_TRUE(area_wholly_within_no_mans_land(gs, area));
    const TerrainShape across = polygon_shape(box(in(10.0f), in(28.0f), in(14.0f), in(32.0f)));  // into A's zone
    EXPECT_TRUE(area_within(zone_of(gs, Side::A), across));
    EXPECT_FALSE(area_wholly_within(zone_of(gs, Side::A), across));
    EXPECT_TRUE(area_within_no_mans_land(gs, across));
    EXPECT_FALSE(area_wholly_within_no_mans_land(gs, across));
}

// ==== D120_Mission: the mission file ====

TEST(D120_Mission, TheHouseMissionIsD084sBlockWithKindsAndAName) {
    Json file = json_of(kHouse);
    EXPECT_EQ(file.at("kind"), "vibehammer-mission");
    EXPECT_EQ(file.at("name"), "House mission");
    EXPECT_EQ(file.at("rule"), "D-084");
    const std::vector<std::string> kinds{"central", "home", "home"};
    for (std::size_t i = 0; i < kinds.size(); ++i) {
        EXPECT_EQ(file["objectives"][i].at("kind"), kinds[i]);
        file["objectives"][i].erase("kind");
    }
    for (const char* k : {"kind", "name", "rule", "source"}) file.erase(k);
    EXPECT_EQ(file, json_of(kObjectives).at("mission"));
}

TEST(D120_Mission, AScenarioNamingItPlaysTheSameGame) {
    Json j = json_of(kObjectives);
    j["mission"] = kHouse;
    GameState with_file = build(j);
    const GameState inline_block = load_scenario(repo_root() / kObjectives, repo_root());
    EXPECT_EQ(with_file.mission->name, "House mission");
    const auto strip = [](GameState gs) {
        gs.mission->name.clear();
        for (ObjectiveArea& o : gs.mission->objectives) o.kind = ObjectiveKind::Unspecified;
        return gs;
    };
    EXPECT_EQ(strip(with_file), inline_block);
    // The same random game, action for action.
    GameState a = with_file;
    GameState b = inline_block;
    a.dice = DiceState{84, 0};
    b.dice = DiceState{84, 0};
    (void)start_game(a);
    (void)start_game(b);
    wh40k::test::TestRng rng(118);
    for (int i = 0; i < 400 && b.pending; ++i) {
        const GameAction act = wh40k::test::random_action(b, rng);
        const Side side = decider(b);
        ASSERT_TRUE(validate_action(a, side, act).ok());
        (void)apply_action(a, side, act);
        (void)apply_action(b, side, act);
        ASSERT_EQ(strip(a), b) << "after step " << i;
    }
}

TEST(D120_Mission, AScenarioOnAMapNamingAMissionFile) {
    // The S&D fixture's inline block is tests/data/missions/m118_search_and_destroy.json's, without its kind, name and
    // source: naming the file builds the same state but for the mission's name.
    Json j = json_of(kSnD);
    j["mission"] = "tests/data/missions/m118_search_and_destroy.json";
    GameState with_file = build(j);
    EXPECT_EQ(with_file.mission->name, "M118 test mission");
    with_file.mission->name.clear();
    EXPECT_EQ(with_file, fixture());
    EXPECT_EQ(home_objective(with_file, Side::A), 1u);
    EXPECT_EQ(objectives_of_kind(with_file, ObjectiveKind::Expansion), (std::vector<std::size_t>{3, 4}));
}

TEST(D120_Mission, BrokenMissionFilesAreRefused) {
    Json j = json_of(kObjectives);
    Json file = json_of(kHouse);
    file["kind"] = "vibehammer-deployment";
    j["mission"] = file;
    EXPECT_TRUE(has(load_problem(j), "D-120")) << load_problem(j);
    file = json_of(kHouse);
    file["scoring"] = Json::array();
    j["mission"] = file;
    EXPECT_FALSE(load_problem(j).empty());
    file = json_of(kHouse);
    file.erase("name");
    j["mission"] = file;
    EXPECT_FALSE(load_problem(j).empty());
    file = json_of(kHouse);
    file["objectives"][0]["colour"] = "red";
    j["mission"] = file;
    EXPECT_FALSE(load_problem(j).empty());
    // An inline block names no mission; a path to something else is refused.
    j = json_of(kObjectives);
    j["mission"]["name"] = "Inline";
    EXPECT_TRUE(has(load_problem(j), "D-120")) << load_problem(j);
    j = json_of(kObjectives);
    j["mission"] = map_path("dawn_of_war");
    EXPECT_TRUE(has(load_problem(j), "D-120")) << load_problem(j);
    // A mission file's block inline (a custom battle copies it) loads, with its name.
    j = json_of(kObjectives);
    j["mission"] = json_of(kHouse);
    EXPECT_EQ(build(j).mission->name, "House mission");
    // load_mission_block reads a mission file as its own block.
    EXPECT_EQ(load_mission_block(repo_root() / kHouse), json_of(kHouse));
    EXPECT_EQ(load_mission_block(repo_root() / kObjectives), json_of(kObjectives).at("mission"));
}

// ==== D120_Json: the state's new fields ====

TEST(D120_Json, AMapTheAttackerKindsAndANameRoundTrip) {
    GameState gs = fixture();
    gs.mission->name = "Test";
    const Json j = gs;
    EXPECT_TRUE(j.contains("deployment_map"));
    EXPECT_EQ(j.at("attacker"), "A");
    EXPECT_FALSE(j.at("sides").at(0).contains("deployment_zone"));
    EXPECT_EQ(j.at("mission").at("objectives").at(1).at("kind"), "home");
    EXPECT_EQ(j.at("mission").at("name"), "Test");
    const GameState back = j.get<GameState>();
    EXPECT_EQ(back, gs);
    ASSERT_TRUE(back.deployment_map->geometry);
    EXPECT_TRUE(pose_wholly_within(zone_of(back, Side::A), disc(5.0f, 55.0f)));
    EXPECT_EQ(Json(back).dump(), j.dump());
}

TEST(D120_Json, AStateWithoutThemWritesNoneOfTheirKeys) {
    const GameState gs = load_scenario(repo_root() / kObjectives, repo_root());
    const Json j = gs;
    EXPECT_FALSE(j.contains("deployment_map"));
    EXPECT_FALSE(j.contains("attacker"));
    EXPECT_TRUE(j.at("sides").at(0).contains("deployment_zone"));
    EXPECT_FALSE(j.at("mission").contains("name"));
    for (const Json& o : j.at("mission").at("objectives")) EXPECT_FALSE(o.contains("kind"));
}

TEST(D120_Json, BrokenRolesAreRefused) {
    const Json good = fixture();
    Json j = good;
    j.erase("attacker");
    EXPECT_THROW((void)j.get<GameState>(), DataError);
    j = good;
    j["sides"][0]["deployment_zone"] = Json(DeploymentZone{BattlefieldEdge::North, in(12.0f)});
    EXPECT_THROW((void)j.get<GameState>(), DataError);
    j = good;
    j.erase("deployment_map");
    EXPECT_THROW((void)j.get<GameState>(), DataError);  // an Attacker without a map
    j.erase("attacker");
    EXPECT_THROW((void)j.get<GameState>(), DataError);  // and the sides without zones
    j = good;
    j["deployment_map"]["attacker_edge"] = "east";
    EXPECT_THROW((void)j.get<GameState>(), DataError);
    j = good;
    j["mission"]["objectives"][0]["kind"] = "flank";
    EXPECT_THROW((void)j.get<GameState>(), DataError);
}

// ==== 03.02 Setting up on a map (D-081, D-120) ====

TEST(R03_02_SetUp, EveryProposalOnEveryMapIsLegal) {
    for (const std::string& id : kMaps) {
        GameState gs = build(on_map(id));
        deploy_all(gs);
        EXPECT_TRUE(gs.undeployed.empty()) << id;
        ASSERT_EQ(gs.units.size(), 14u) << id;
        for (const Unit& u : gs.units) {
            EXPECT_TRUE(unit_wholly_within(zone_of(gs, u.side), u)) << id << " unit " << u.id.v;
        }
    }
}

TEST(R03_02_SetUp, OnAnEastOrWestZoneTheRanksRunAlongTheEdge) {
    GameState gs = fixture(kDoW);
    (void)start_game(gs);
    ASSERT_EQ(decider(gs), Side::B);  // the side taking the second turn sets up first (D-081)
    const std::optional<action::DeployUnit> rex = propose_set_up(gs, kTyrannofex);
    ASSERT_TRUE(rex);
    EXPECT_FLOAT_EQ(rex->models.front().facing_deg, 90.0f);  // its length across the edge, as at facing 0 on a strip
    EXPECT_GE(rex->models.front().position.x, in(32.0f));
    EXPECT_TRUE(set_up_problems(gs, Side::B, *rex).empty());
    // The 10 Termagants: the fewest coherent ranks (one of 10) along the edge, north to south, at the zone's front
    // (x = 32").
    const std::optional<action::DeployUnit> gants = propose_set_up(gs, UnitId{6});
    ASSERT_TRUE(gants);
    float min_x = in(44.0f);
    float min_y = in(60.0f);
    float max_y = 0.0f;
    for (const ModelPlacement& p : gants->models) {
        min_x = std::min(min_x, p.position.x);
        min_y = std::min(min_y, p.position.y);
        max_y = std::max(max_y, p.position.y);
    }
    EXPECT_NEAR(min_x - 14.25f, in(32.0f), 0.01f);
    for (const ModelPlacement& p : gants->models) EXPECT_FLOAT_EQ(p.position.x, min_x);
    EXPECT_GT(max_y - min_y, 8.0f * 28.5f);
}

TEST(R03_02_SetUp, AModelOverlappingTheCutOutIsRefused) {
    GameState gs = fixture();
    (void)start_game(gs);
    ASSERT_EQ(decider(gs), Side::B);
    const action::DeployUnit clear = against_the_cutout(gs, kScreamerKiller, 0.1);
    EXPECT_TRUE(set_up_problems(gs, Side::B, clear).empty());
    const action::DeployUnit over = against_the_cutout(gs, kScreamerKiller, -0.5);
    const std::vector<std::string> reasons = set_up_problems(gs, Side::B, over);
    ASSERT_EQ(reasons.size(), 1u);
    EXPECT_TRUE(starts_with(reasons.front(), "D-009:")) << reasons.front();
    EXPECT_TRUE(has(reasons.front(), "is not wholly within Side B's deployment zone")) << reasons.front();
    // Within the tolerance of D-009 (0.01 mm) it is still wholly within.
    EXPECT_TRUE(set_up_problems(gs, Side::B, against_the_cutout(gs, kScreamerKiller, -0.005)).empty());
}

TEST(R03_02_SetUp, AcrossTheInnerCornerOfAnL) {
    GameState gs = build(on_map("tipping_point"));
    (void)start_game(gs);
    ASSERT_EQ(decider(gs), Side::B);
    (void)apply_action(gs, Side::B, legal_actions(gs, Side::B).front());
    ASSERT_EQ(decider(gs), Side::A);  // the Attacker: the north L
    // The 40 mm Chaos Lord by the inner corner (22", 48"): 0.71" from it, its radius 0.79": the corner is outside.
    EXPECT_FALSE(set_up_problems(gs, Side::A, place(gs, kChaosLord, {{21.5f, 48.5f}})).empty());
    EXPECT_TRUE(set_up_problems(gs, Side::A, place(gs, kChaosLord, {{21.2f, 48.8f}})).empty());
    EXPECT_TRUE(set_up_problems(gs, Side::A, place(gs, kChaosLord, {{10.0f, 48.0f}})).empty());  // across the seam
    EXPECT_FALSE(set_up_problems(gs, Side::A, place(gs, kChaosLord, {{22.3f, 47.7f}})).empty());  // in the notch
}

TEST(R03_02_SetUp, CannotSetUpOnlyWhenNothingFits) {
    // A map whose Attacker's zone is a 3" square in the north-west corner: the Chaos Lord fits, 10 Legionaries don't.
    Json tiny = json_of(map_path("search_and_destroy"));
    tiny["name"] = "Tiny";
    tiny["attacker"]["zone"] = {{"parts", {{{"polygon_in", {{0, 57}, {3, 57}, {3, 60}, {0, 60}}}}}}};
    Json j = on_map("search_and_destroy");
    j["deployment_map"] = "tiny.json";
    const JsonFileResolver with_tiny = [&](const std::string& p) {
        return p == "tiny.json" ? tiny : read_json_file(repo_root() / p);
    };
    // The loader refuses it (D-081: each unit has a legal spot alone).
    try {
        (void)build_game_state(j, resolver(), with_tiny);
        ADD_FAILURE() << "the tiny map loaded";
    } catch (const DataError& e) {
        EXPECT_TRUE(has(e.what(), "D-081: unit 1 cannot be set up in its deployment zone even alone")) << e.what();
    }
    // The same zone on a state already in its deployment step.
    GameState gs = build(on_map("search_and_destroy"));
    (void)start_game(gs);
    (void)apply_action(gs, Side::B, legal_actions(gs, Side::B).front());
    ASSERT_EQ(decider(gs), Side::A);
    gs.deployment_map->attacker_zone =
        ZoneShape{{polygon_shape(box(0.0f, in(57.0f), in(3.0f), in(60.0f)))}, {}};
    check_and_build_map(*gs.deployment_map, gs.battlefield, "test");
    const std::vector<SetUpProposal> proposals = deployment_proposals(gs, Side::A);
    ASSERT_EQ(proposals.size(), 5u);
    EXPECT_FALSE(proposals[0].action);  // Legionaries
    EXPECT_TRUE(proposals[1].action);   // the Chaos Lord
    EXPECT_TRUE(cannot_set_up_problems(gs, Side::A, UnitId{1}).empty());
    EXPECT_FALSE(cannot_set_up_problems(gs, Side::A, kChaosLord).empty());
    const std::vector<GameAction> legal = legal_actions(gs, Side::A);
    EXPECT_TRUE(std::holds_alternative<action::CannotSetUp>(legal.front()));
}

// ==== 24.32 Scouts and 24.20 Infiltrators on a map ====

TEST(R24_32_Scouts, WhollyWithinItsZoneOfAnyShape) {
    GameState gs = fixture();
    deploy_all(gs);
    ASSERT_TRUE(gs.pending);
    ASSERT_TRUE(std::holds_alternative<decision::PreBattleAbilities>(gs.pending->kind));
    ASSERT_TRUE(gs.flow.pre_battle);
    const auto& units = gs.flow.pre_battle->units;
    EXPECT_NE(std::find(units.begin(), units.end(), kGenestealers), units.end());
    const Unit* g = gs.find_unit(kGenestealers);
    ASSERT_NE(g, nullptr);
    EXPECT_TRUE(wholly_within_own_deployment_zone(gs, *g));
    Unit moved = *g;
    for (Model& m : moved.models) m.position = at(22.0f, 25.0f);  // into the cut-out
    EXPECT_FALSE(wholly_within_own_deployment_zone(gs, moved));
}

TEST(R24_20_Infiltrators, MeasuredToTheEnemyZoneOfAnyShape) {
    GameState gs = fixture();
    for (Unit& u : gs.undeployed) {
        if (u.id == kGenestealers) u.abilities.push_back(make_ability_text("Infiltrators", "stand-in (M118)"));
    }
    (void)start_game(gs);
    ASSERT_EQ(decider(gs), Side::B);
    // In the cut-out at (24", 25"): 5.4" from the corner of the Attacker's quarter, but 12" from its zone (the zone's
    // nearest point is the arc's end at (13", 30")).
    const action::DeployUnit in_circle = place(gs, kGenestealers, {{23.0f, 25.0f}, {24.3f, 25.0f}, {25.6f, 25.0f},
                                                                   {23.65f, 26.2f}, {24.95f, 26.2f}});
    EXPECT_TRUE(set_up_problems(gs, Side::B, in_circle).empty());
    // West of the circle, 5" from the arc's end: within 8".
    const action::DeployUnit near = place(gs, kGenestealers, {{15.0f, 25.0f}, {16.3f, 25.0f}, {17.6f, 25.0f},
                                                              {15.65f, 23.8f}, {16.95f, 23.8f}});
    const std::vector<std::string> reasons = set_up_problems(gs, Side::B, near);
    ASSERT_FALSE(reasons.empty());
    EXPECT_TRUE(starts_with(reasons.front(), "24.20:")) << reasons.front();
    // The area for the client: the zones' bounds on a map.
    const std::optional<InfiltratorsArea> area = infiltrators_area(gs, kGenestealers);
    ASSERT_TRUE(area);
    EXPECT_TRUE(area->map);
    EXPECT_EQ(area->enemy_zone, zone_of(gs, Side::A).rect);
}

// ==== 20.04 Ingress on a map ====

TEST(R20_04_Ingress, NotWithinTheOpponentsZoneOfAnyShapeAndTheAnchorIsTheRolesEdge) {
    Json j = json_of(kSnD);
    j["points_limit"] = 1000;
    j["sides"]["B"]["units"][1]["reserves"] = true;  // the first Genestealers
    GameState gs = build(j);
    EXPECT_EQ(reserves_anchor(gs, Side::B), at(22.0f, 0.0f));  // the Defender's (south) edge
    EXPECT_EQ(reserves_anchor(gs, Side::A), at(22.0f, 60.0f));
    (void)start_game(gs);
    const auto move_units_b2 = [](const GameState& s) {
        return s.flow.battle_round == 2 && s.pending && s.pending->side == Side::B &&
               std::holds_alternative<decision::MoveUnits>(s.pending->kind);
    };
    for (int i = 0; i < 4000 && gs.pending && !move_units_b2(gs); ++i) {
        (void)apply_action_paced(gs, decider(gs), neutral_action(gs));
    }
    ASSERT_TRUE(move_units_b2(gs));
    ASSERT_NE(find_in_reserves(gs, kGenestealers), nullptr);
    // Along the north edge in the Attacker's quarter: within its zone, refused before battle round 3.
    const auto north_row = [&](float x0) {
        return place(gs, kGenestealers, {{x0, 59.0f}, {x0 + 1.3f, 59.0f}, {x0 + 2.6f, 59.0f}, {x0 + 3.9f, 59.0f},
                                         {x0 + 5.2f, 59.0f}});
    };
    const std::vector<std::string> west = rejection(gs, Side::B, north_row(2.0f));
    EXPECT_TRUE(has_reason(west, "20.04:")) << (west.empty() ? "" : west.front());
    EXPECT_TRUE(std::any_of(west.begin(), west.end(),
                            [](const std::string& r) { return has(r, "within Side A's deployment zone"); }));
    // In the north-east quarter (No Man's Land), more than 8" from every enemy unit: legal.
    wh40k::test::expect_valid(gs, Side::B, north_row(36.0f));
    const std::optional<IngressArea> area = ingress_area(gs, kGenestealers);
    ASSERT_TRUE(area);
    EXPECT_TRUE(area->map);
    EXPECT_TRUE(area->enemy_zone_barred);
    EXPECT_EQ(area->enemy_zone, zone_of(gs, Side::A).rect);
}

// ==== D120_Replay: tests/replays/m118_search_and_destroy.json ====

namespace {

std::filesystem::path m118_path() { return repo_root() / "tests/replays/m118_search_and_destroy.json"; }

// The S&D fixture, seed 118: the Defender (Side B) sets up first (the Attacker takes the first turn), its first unit the
// Screamer-killer by hand against the cut-out, every other unit at the engine's proposal; every other answer neutral, to
// the first Move Units decision of battle round 1.
Match m118_match() {
    GameState initial = load_scenario(repo_root() / kSnD, repo_root());
    initial.dice = DiceState{118, 0};
    Match match(std::move(initial), RollMode::Paced);
    bool by_hand = false;
    for (int guard = 0; guard < 2000; ++guard) {
        const GameState& gs = match.state();
        if (!gs.pending) break;
        if (gs.flow.battle_round == 1 && std::holds_alternative<decision::MoveUnits>(gs.pending->kind)) break;
        GameAction a = neutral_action(gs);
        if (!by_hand && std::holds_alternative<decision::DeployUnits>(gs.pending->kind)) {
            a = against_the_cutout(gs, kScreamerKiller, 0.1);
            by_hand = true;
        } else if (window_pending(gs)) {
            a = action::DeclineStratagems{};
        } else if (const auto* d = std::get_if<decision::RollDice>(&gs.pending->kind)) {
            a = action::RollDice{d->roll, d->unit};
        }
        const ValidationResult v = match.submit(gs.pending->side, a);
        if (!v.ok()) {
            ADD_FAILURE() << v.reasons.front();
            break;
        }
    }
    return match;
}

Replay m118_replay(const Match& match) {
    Replay replay = match.to_replay(
        "M118 (D-120): the rosters' armies on the Search and Destroy deployment map "
        "(tests/data/scenarios/m118_search_and_destroy_44x60.json, seed 118): Side A the Attacker (north-west), Side B the "
        "Defender (south-east), each zone a quarter with the 9\" circle at the centre cut out. Side B sets up first, its "
        "Screamer-killer by hand 0.1 mm from the circle; every other unit at the engine's proposal (the scan in the "
        "zone's own frame); every other answer neutral. It stops at Side A's first Move Units decision.");
    replay.initial.state.reset();
    replay.initial.scenario = kSnD;
    replay.initial.seed = 118;
    return replay;
}

}  // namespace

TEST(D120_Replay, TheM118ReplayDeploysOnSearchAndDestroy) {
    const Replay saved = load_replay(m118_path());
    EXPECT_EQ(saved.format, kReplayFormatLastCoreStratagems);  // format 7 (8 since M126, D-128)
    ASSERT_TRUE(saved.initial.scenario);
    const ReplayResult r = run_replay(saved, repo_root());
    ASSERT_TRUE(r.ok()) << *r.failed_step << ": " << r.reasons.front();
    EXPECT_EQ(replay_expectation(r.final_state), saved.expect);
    EXPECT_EQ(r.final_state.units.size(), 14u);
    for (const Unit& u : r.final_state.units) {
        EXPECT_TRUE(unit_wholly_within(zone_of(r.final_state, u.side), u)) << u.id.v;
    }
    const Match match = m118_match();
    EXPECT_EQ(match.steps(), saved.steps);
}

// Writes tests/replays/m118_search_and_destroy.json. Run on purpose only:
//   wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D120_Replay.DISABLED_RegenerateM118Replay
TEST(D120_Replay, DISABLED_RegenerateM118Replay) {
    const Replay replay = m118_replay(m118_match());
    const ReplayResult r = run_replay(replay, repo_root());
    ASSERT_TRUE(r.ok()) << *r.failed_step << ": " << r.reasons.front();
    save_replay(replay, m118_path());
}

// The cost of the scan on a map: legal_actions at the first DeployUnits decision (every unit waiting). Run on purpose:
//   wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D120_Timing.DISABLED_LegalActionsOnAMap
TEST(D120_Timing, DISABLED_LegalActionsOnAMap) {
    for (const std::string& id : kMaps) {
        GameState gs = build(on_map(id));
        (void)start_game(gs);
        const auto t0 = std::chrono::steady_clock::now();
        const std::vector<GameAction> legal = legal_actions(gs, decider(gs));
        const auto t1 = std::chrono::steady_clock::now();
        std::printf("%-20s %zu actions, %.1f ms\n", id.c_str(), legal.size(),
                    std::chrono::duration<double, std::milli>(t1 - t0).count());
    }
}
