// M129 (D-131): a terrain objective of any convex shape (14.01: "the terrain area is the objective"; the mission pack's
// layouts put their objectives on rectangular baseplates): ObjectiveArea::shape, measured by every rule that measures an
// objective (objective_gap_mm: control 14.02, within range, 12.08 Objective Consolidation and its reach), read from a
// layout's or a mission's "polygon_in", saved as "shape" (omitted for a circle), and layout_preview_state (a layout as a
// game state with no units, for the terrain editor and the layouts' tests). D131_Replay: tests/replays/m129_polygon.json.

#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include "core/data/army_list.hpp"
#include "core/data/load_error.hpp"
#include "core/data/scenario_loader.hpp"
#include "core/engine/engine.hpp"
#include "core/engine/movement.hpp"
#include "core/engine/replay.hpp"
#include "core/geometry/terrain_shape.hpp"
#include "core/serialization/json.hpp"
#include "core/state/battlefield_roles.hpp"
#include "core/state/objectives.hpp"
#include "core/state/queries.hpp"
#include "core/state/terrain.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using wh40k::test::at;
using wh40k::test::decider;
using wh40k::test::in;
using wh40k::test::neutral_action;
using wh40k::test::objective_consolidation_state;
using wh40k::test::repo_root;
using Json = nlohmann::json;

namespace {

constexpr std::size_t kMarines = 0;
constexpr float kMarineRadius = 16.0f;
constexpr const char* kLayout = "tests/data/layouts/m126_hammer_and_anvil.json";
constexpr const char* kPolygonLayout = "tests/data/layouts/m129_polygon.json";
constexpr const char* kPackFixture = "tests/data/scenarios/m129_polygon_objectives.json";

UnitId marines(const GameState& gs) { return gs.units[kMarines].id; }
const Model& marine(const GameState& gs, std::size_t i) { return gs.units[kMarines].models[i]; }

Json read_json(const std::string& path) {
    std::ifstream f(repo_root() / path);
    return Json::parse(f);
}
JsonFileResolver files() {
    return [](const std::string& path) { return read_json(path); };
}

// The M90 fixture (its five Intercessors on a row at y 4", x 6" to 14") with its objective a 6" by 4" rectangle from
// x 8" to 14", its south edge `gap_in` north of the bases' front.
float south_edge_mm(float gap_in) { return in(wh40k::test::kObjectiveRowYIn) + kMarineRadius + in(gap_in); }
std::vector<Position> rectangle(float gap_in) {
    const float s = south_edge_mm(gap_in);
    return {Position{in(8.0f), s, 0.0f}, Position{in(14.0f), s, 0.0f}, Position{in(14.0f), s + in(4.0f), 0.0f},
            Position{in(8.0f), s + in(4.0f), 0.0f}};
}
GameState polygon_state(float gap_in = 2.0f) {
    GameState gs = objective_consolidation_state(gap_in);
    ObjectiveArea a = objective_from_polygon("Plate", rectangle(gap_in));
    a.vp = {1, 1};
    gs.mission->objectives[0] = a;
    return gs;
}

Position shifted(const Model& m, float dx_in, float dy_in) {
    return Position{m.position.x + in(dx_in), m.position.y + in(dy_in), 0.0f};
}

// A layout with one rectangular terrain objective (a baseplate) and a wall on it.
Json polygon_layout() {
    return Json::parse(R"({
      "kind": "vibehammer-layout", "name": "D-131 test layout", "deployment_map": "data/deployments/hammer_and_anvil.json",
      "objectives": [
        {"name": "Plate", "kind": "central", "polygon_in": [[19, 28], [25, 28], [25, 32], [19, 32]]}
      ],
      "terrain": {"areas": [
        {"name": "Plate", "objective": "Plate", "features": [
          {"name": "Plate wall", "category": "dense", "height_in": 5, "polygon_in": [[19, 28], [25, 28], [25, 28.5], [19, 28.5]]}
        ]}
      ]}
    })");
}

}  // namespace

// ==== The shape ====

TEST(D131_PolygonObjective, ItsCentreAndDiameterAreThePolygons) {
    const ObjectiveArea a = objective_from_polygon("Plate", {at(19.0f, 28.0f), at(25.0f, 28.0f), at(25.0f, 32.0f), at(19.0f, 32.0f)});
    ASSERT_TRUE(a.shape.has_value());
    EXPECT_EQ(a.shape->vertices.size(), 4u);
    EXPECT_NEAR(a.centre.x, in(22.0f), 1e-3f);
    EXPECT_NEAR(a.centre.y, in(30.0f), 1e-3f);
    EXPECT_NEAR(a.diameter_mm, 2.0f * std::hypot(in(3.0f), in(2.0f)), 1e-2f);  // the circle round its corners
    EXPECT_FALSE(a.marker);
    EXPECT_EQ(objective_shape(a), *a.shape);
}

TEST(R14_01_TerrainObjective, TheGapIsMeasuredToThePolygon) {
    const GameState gs = polygon_state(2.0f);
    const ObjectiveArea& a = gs.mission->objectives[0];
    // Straight south of the plate: the gap to its south edge.
    EXPECT_NEAR(objective_gap_mm(pose_of(marine(gs, 2)), a), in(2.0f), 0.01f);
    // Beyond its west end (x 6" vs the edge at 8"): to its south-west corner.
    const float dx = in(8.0f) - marine(gs, 0).position.x;
    const float dy = south_edge_mm(2.0f) - marine(gs, 0).position.y;
    EXPECT_NEAR(objective_gap_mm(pose_of(marine(gs, 0)), a), std::hypot(dx, dy) - kMarineRadius, 0.01f);
    // Inside: 0.
    Model inside = marine(gs, 2);
    inside.position = at(10.0f, (south_edge_mm(2.0f) / 25.4f) + 2.0f);
    EXPECT_EQ(objective_gap_mm(pose_of(inside), a), 0.0f);
    EXPECT_TRUE(model_within_objective(inside, a));
}

TEST(R14_02_ObjectiveControl, AModelInTheCircleRoundThePolygonButOffItDoesNotCount) {
    GameState gs = polygon_state(2.0f);
    const ObjectiveArea& a = gs.mission->objectives[0];
    // 0.5" south of the middle of its south edge: inside the circle round the corners (it reaches 1.6" past the
    // long edges), outside the plate.
    Model& m = gs.units[kMarines].models[0];
    m.position = Position{a.centre.x, south_edge_mm(2.0f) - in(0.5f) - kMarineRadius, 0.0f};
    EXPECT_LT(std::hypot(m.position.x - a.centre.x, m.position.y - a.centre.y), 0.5f * a.diameter_mm);
    EXPECT_FALSE(model_within_objective(m, a));
    EXPECT_EQ(level_of_control(gs, a)[0], 0);
    m.position = Position{in(8.0f) + in(1.0f), south_edge_mm(2.0f) + in(1.0f), 0.0f};  // on the plate
    EXPECT_TRUE(model_within_objective(m, a));
    EXPECT_GT(level_of_control(gs, a)[0], 0);
}

// ==== 12.08 Objective Consolidation onto a polygon ====

TEST(R12_08_ObjectiveConsolidation, APolygonObjectiveWithin3InchesMayBeChosen) {
    GameState near_state = polygon_state(2.0f);
    EXPECT_EQ(objectives_within(near_state, near_state.units[kMarines], 3.0f), (std::vector<std::size_t>{0}));
    GameState far_state = polygon_state(3.5f);
    EXPECT_TRUE(objectives_within(far_state, far_state.units[kMarines], 3.0f).empty());
}

TEST(R12_08_ObjectiveConsolidation, ThePolygonsReachIsWithinRangeOrCloser) {
    GameState gs = polygon_state(2.0f);
    apply_action(gs, Side::A, action::StartConsolidation{marines(gs), {}, 0});
    ASSERT_TRUE(gs.flow.move.has_value());
    const auto reach = move_reach(gs, marine(gs, 2).id);
    ASSERT_TRUE(reach.has_value());
    ASSERT_EQ(reach->required_any.size(), 1u);
    EXPECT_TRUE(reach->required_any[0].empty());
    ASSERT_EQ(reach->required_any_terrain.size(), 1u);
    const ObjectiveArea& a = gs.mission->objectives[0];
    const float before = objective_gap_mm(pose_of(marine(gs, 2)), a);
    EXPECT_EQ(reach->required_any_terrain[0],
              (std::vector<ReachTerrain>{ReachTerrain{marine(gs, 2).base, 0.0f, *a.shape, Position{}, EPS_MM, 0, 0},
                                         ReachTerrain{marine(gs, 2).base, 0.0f, *a.shape, Position{}, before - EPS_MM, 0, 0}}));
    // A circle objective's reach has no terrain group (as before M129).
    GameState circle = objective_consolidation_state(2.0f);
    apply_action(circle, Side::A, action::StartConsolidation{marines(circle), {}, 0});
    EXPECT_TRUE(move_reach(circle, marine(circle, 2).id)->required_any_terrain.empty());
}

TEST(R12_08_ObjectiveConsolidation, AMoveOntoThePolygonIsAllowedAndAwayFromItRefused) {
    GameState gs = polygon_state(2.0f);
    apply_action(gs, Side::A, action::StartConsolidation{marines(gs), {}, 0});
    const auto propose = [&](std::size_t i, Position to) {
        return validate_action(gs, Side::A, action::ProposeModelMove{marine(gs, i).id, {to}});
    };
    EXPECT_FALSE(propose(2, shifted(marine(gs, 2), 0.0f, -1.0f)).ok());  // further
    EXPECT_TRUE(propose(2, shifted(marine(gs, 2), 0.0f, 1.0f)).ok());    // closer
    // The west Intercessor (x 6", 2" west of the plate's south-west corner): west, away from the corner, is refused;
    // north, towards it, is allowed.
    EXPECT_FALSE(propose(0, shifted(marine(gs, 0), -1.0f, 0.0f)).ok());
    EXPECT_TRUE(propose(0, shifted(marine(gs, 0), 0.0f, 1.0f)).ok());
    const GameAction onto = action::ProposeModelMove{marine(gs, 2).id, {shifted(marine(gs, 2), 0.0f, 2.05f)}};
    ASSERT_TRUE(validate_action(gs, Side::A, onto).ok());
    apply_action(gs, Side::A, onto);
    EXPECT_TRUE(move_end_problems(gs).empty());
    apply_action(gs, Side::A, action::CommitUnitMove{});
    EXPECT_TRUE(gs.units[kMarines].phase_flags.consolidated);
    EXPECT_TRUE(model_within_objective(marine(gs, 2), gs.mission->objectives[0]));
}

// ==== The data ====

TEST(D131_Serialization, APolygonObjectiveRoundTripsAndACircleHasNoShape) {
    const GameState gs = polygon_state(2.0f);
    const Json j = gs;
    ASSERT_TRUE(j.at("mission").at("objectives")[0].contains("shape"));
    const GameState back = j.get<GameState>();
    EXPECT_EQ(back, gs);
    EXPECT_EQ(Json(back).dump(), j.dump());
    const Json circle = objective_consolidation_state(2.0f);
    EXPECT_FALSE(circle.at("mission").at("objectives")[0].contains("shape"));
    // The centre and the diameter are the polygon's.
    Json moved = j;
    moved["mission"]["objectives"][0]["centre"]["x"] = 1.0;
    EXPECT_THROW((void)moved.get<GameState>(), DataError);
    // A polygon, never a circle, under "shape".
    Json round = j;
    round["mission"]["objectives"][0]["shape"] = Json(circle_shape(at(10.0f, 10.0f), in(4.0f)));
    EXPECT_THROW((void)round.get<GameState>(), DataError);
}

TEST(D131_Load, ALayoutsPolygonObjectiveAndItsLinkedAreaLoad) {
    const GameState gs = layout_preview_state(polygon_layout(), files());
    ASSERT_TRUE(gs.mission.has_value());
    ASSERT_EQ(gs.mission->objectives.size(), 1u);
    const ObjectiveArea& a = gs.mission->objectives[0];
    ASSERT_TRUE(a.shape.has_value());
    EXPECT_EQ(a.kind, ObjectiveKind::Central);
    EXPECT_NEAR(a.centre.x, in(22.0f), 1e-3f);
    EXPECT_NEAR(a.centre.y, in(30.0f), 1e-3f);
    ASSERT_EQ(gs.terrain.size(), 1u);
    EXPECT_EQ(gs.terrain[0].shape, *a.shape);  // 14.01: the area is the objective
    EXPECT_EQ(gs.terrain[0].features.size(), 1u);
    EXPECT_TRUE(gs.units.empty());
    EXPECT_TRUE(gs.undeployed.empty());
}

TEST(D131_Load, ABadPolygonObjectiveIsRefused) {
    const auto refused = [](Json layout, const std::string& text) {
        try {
            (void)layout_preview_state(layout, files());
            ADD_FAILURE() << "accepted; expected: " << text;
        } catch (const DataError& e) {
            EXPECT_NE(std::string(e.what()).find(text), std::string::npos) << e.what();
        }
    };
    Json centre = polygon_layout();
    centre["objectives"][0]["x_in"] = 22;
    refused(centre, "D-131: an objective with 'polygon_in' takes no 'x_in'");
    Json marker = polygon_layout();
    marker["objectives"][0]["marker"] = true;
    refused(marker, "D-131: an objective with 'polygon_in' takes no 'marker'");
    Json concave = polygon_layout();
    concave["objectives"][0]["polygon_in"] = Json::parse("[[19, 28], [25, 28], [22, 29], [25, 32], [19, 32]]");
    refused(concave, "convex");
    Json off = polygon_layout();
    off["objectives"][0]["polygon_in"] = Json::parse("[[40, 28], [46, 28], [46, 32], [40, 32]]");
    refused(off, "is not wholly within the battlefield");
    Json own = polygon_layout();
    own["terrain"]["areas"][0]["polygon_in"] = Json::parse("[[19, 28], [25, 28], [25, 32], [19, 32]]");
    refused(own, "an area linked to an objective");
}

TEST(D131_Load, APolygonObjectiveAtTheEdgeIsOnTheBattlefieldWhereItsCircleIsNot) {
    // 38"-44" x 28"-32": wholly on the battlefield; the circle round its corners (radius 3.6") reaches 44.6". Only the
    // polygon is checked (as the mission pack's plates at the edges, D-132).
    Json edge = polygon_layout();
    edge["objectives"][0]["polygon_in"] = Json::parse("[[38, 28], [44, 28], [44, 32], [38, 32]]");
    edge["terrain"]["areas"][0]["features"][0]["polygon_in"] = Json::parse("[[38, 28], [44, 28], [44, 28.5], [38, 28.5]]");
    const GameState gs = layout_preview_state(edge, files());
    const ObjectiveArea& a = gs.mission->objectives[0];
    EXPECT_GT(a.centre.x + 0.5f * a.diameter_mm, gs.battlefield.width_mm);
}

TEST(D131_Load, AMissionFilesObjectiveCanBeAPolygon) {
    Json scenario = read_json("tests/data/scenarios/m86_objectives_44x60.json");
    Json& objectives = scenario["mission"]["objectives"];
    objectives[0].erase("x_in");
    objectives[0].erase("y_in");
    objectives[0].erase("diameter_in");
    objectives[0]["polygon_in"] = Json::parse("[[10, 10], [14, 10], [14, 14], [10, 14]]");
    const GameState gs = build_game_state(scenario, caching_datasheet_resolver(repo_root()), files());
    ASSERT_TRUE(gs.mission->objectives[0].shape.has_value());
    EXPECT_NEAR(gs.mission->objectives[0].centre.x, in(12.0f), 1e-3f);
}

TEST(D131_Preview, TheM126LayoutBuildsWithNoUnits) {
    const GameState gs = layout_preview_state(read_json(kLayout), files());
    EXPECT_TRUE(gs.deployment_map.has_value());
    EXPECT_EQ(attacker_side(gs), Side::A);
    EXPECT_EQ(gs.mission->objectives.size(), 3u);
    EXPECT_FALSE(gs.terrain.empty());
    EXPECT_TRUE(gs.units.empty());
    for (const ObjectiveArea& a : gs.mission->objectives) EXPECT_EQ(a.vp, (std::array<int, 2>{0, 0}));
}

TEST(D131_Preview, AProblemIsNamed) {
    Json bad = read_json(kLayout);
    bad["deployment_map"] = "data/deployments/nowhere.json";
    EXPECT_THROW((void)layout_preview_state(bad, files()), std::exception);
    Json wall = polygon_layout();
    wall["terrain"]["areas"][0]["features"][0]["polygon_in"] = Json::parse("[[18, 28], [25, 28], [25, 28.5], [18, 28.5]]");
    try {
        (void)layout_preview_state(wall, files());
        ADD_FAILURE() << "a feature off its area was accepted";
    } catch (const DataError& e) {
        EXPECT_NE(std::string(e.what()).find("layout"), std::string::npos) << e.what();
    }
}

// ==== D131_Replay: tests/replays/m129_polygon.json ====

namespace {

std::filesystem::path m129_path() { return repo_root() / "tests/replays/m129_polygon.json"; }

// From the scenario (seed 129, a mission-pack game on tests/data/layouts/m129_polygon.json, whose five objectives are
// rectangles): the roll-offs, the armies set up, the first turn's Command phase and the objectives' control at its end.
// Stops once the first Movement phase starts.
Match m129_match() {
    Match match(load_scenario(repo_root() / kPackFixture, repo_root()), RollMode::Paced);
    for (int guard = 0; guard < 400 && match.state().pending; ++guard) {
        const GameState& gs = match.state();
        if (gs.flow.stage == Stage::MoveUnits) break;
        const ValidationResult v = match.submit(decider(gs), neutral_action(gs));
        EXPECT_TRUE(v.ok()) << (v.ok() ? std::string() : v.reasons.front());
    }
    return match;
}

}  // namespace

TEST(D131_Replay, TheM129ReplayPlaysOnPolygonObjectives) {
    const Replay saved = load_replay(m129_path());
    EXPECT_EQ(saved.format, kReplayFormatMissionSequence);  // written before format 9 (D-199)
    const ReplayResult r = run_replay(saved, repo_root());
    ASSERT_TRUE(r.ok()) << *r.failed_step << ": " << r.reasons.front();
    EXPECT_EQ(replay_expectation(r.final_state), saved.expect);
    EXPECT_EQ(r.final_state.flow.stage, Stage::MoveUnits);
    for (const ObjectiveArea& a : r.final_state.mission->objectives) EXPECT_TRUE(a.shape.has_value()) << a.name;
    const Match match = m129_match();
    EXPECT_EQ(match.steps(), saved.steps);
    EXPECT_EQ(match.state(), r.final_state);
}

// Writes tests/replays/m129_polygon.json. Run on purpose only:
//   wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D131_Replay.DISABLED_RegenerateM129Replay
TEST(D131_Replay, DISABLED_RegenerateM129Replay) {
    const Match match = m129_match();
    Replay replay = match.to_replay(
        "M129 (D-131): a mission-pack game on tests/data/scenarios/m129_polygon_objectives.json (seed 129), its layout's "
        "five objectives rectangles (14.01: the terrain area is the objective): the roll-offs, the armies set up, the "
        "first turn's Command phase. Stops as the first Movement phase starts.");
    replay.initial = ReplayInitial{kPackFixture, 129, std::nullopt};
    const ReplayResult r = run_replay(replay, repo_root());
    ASSERT_TRUE(r.ok()) << *r.failed_step << ": " << r.reasons.front();
    replay.expect = replay_expectation(r.final_state);
    std::printf("steps %zu\n", replay.steps.size());
    save_replay(replay, m129_path());
}
