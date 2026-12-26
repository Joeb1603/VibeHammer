// M118 (D-120): the client on a deployment map: the board's zone fills and outlines, the dashed territory line, the
// Attacker's and the Defender's labels, the Game panel's deployment line, objective marks with their kinds and home
// sides, the placement editor's start on a map, the Infiltrators' and ingress drawings, and a save's round trip.

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <optional>
#include <string>
#include <vector>

#include "battlefield_view.hpp"
#include "core/data/datasheet.hpp"
#include "core/data/scenario_loader.hpp"
#include "core/engine/engine.hpp"
#include "core/geometry/units.hpp"
#include "core/state/battlefield_roles.hpp"
#include "core/state/deployment.hpp"
#include "deploy_plan.hpp"
#include "phase_track.hpp"
#include "session.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::client;
using wh40k::test::at;
using wh40k::test::in;
using wh40k::test::repo_root;
using Json = nlohmann::json;

namespace {

constexpr const char* kSnD = "tests/data/scenarios/m118_search_and_destroy_44x60.json";
constexpr const char* kDoW = "tests/data/scenarios/m118_dawn_of_war_44x60.json";
constexpr const char* kObjectives = "data/scenarios/incursion_objectives_44x60.json";

GameState load(const char* file) { return load_scenario(repo_root() / file, repo_root()); }

double fill_area(const ZoneView& z) {
    double total = 0.0;
    for (const std::vector<Position>& p : z.fill) {
        double a = 0.0;
        for (std::size_t i = 0; i < p.size(); ++i) {
            const Position& u = p[i];
            const Position& v = p[(i + 1) % p.size()];
            a += static_cast<double>(u.x) * v.y - static_cast<double>(v.x) * u.y;
        }
        total += 0.5 * a;
    }
    return total;
}

double outline_length(const ZoneView& z) {
    double total = 0.0;
    for (const auto& s : z.outline) total += std::hypot(s[1].x - s[0].x, s[1].y - s[0].y);
    return total;
}

}  // namespace

TEST(M118_Board, TheZonesFillsCoverTheZonesAndTheirOutlinesGoRoundThem) {
    const GameState gs = load(kSnD);
    const std::vector<ZoneView> zones = zone_views(gs);
    ASSERT_EQ(zones.size(), 2u);
    EXPECT_EQ(zones[0].side, Side::A);
    EXPECT_EQ(zones[0].role, BattleRole::Attacker);
    EXPECT_EQ(zones[1].role, BattleRole::Defender);
    for (const ZoneView& z : zones) {
        EXPECT_NEAR(fill_area(z), region_area(*zone_of(gs, z.side).geometry), 1.0);
        // The outline: the quarter's two battlefield edges (22" + 30"), its two inner edges less the circle's radius each
        // (13" + 21"), and a quarter of the circle (the polygon about it), with no seam between the pieces drawn.
        const double expect = in(22.0f + 30.0f + 13.0f + 21.0f) + 0.5 * 3.14159265358979323846 * in(9.0f);
        EXPECT_NEAR(outline_length(z), expect, 1.0);
    }
    // An L: its outline is six edges long, the seam between its two parts not drawn.
    Json j = read_json_file(repo_root() / kSnD);
    j["deployment_map"] = "data/deployments/tipping_point.json";
    j.erase("mission");
    j["result"] = "points_destroyed";
    const GameState tp = build_game_state(j, [](const std::string& f) { return load_datasheet(repo_root() / f); },
                                          [](const std::string& p) { return read_json_file(repo_root() / p); });
    const ZoneView l = zone_views(tp)[0];
    EXPECT_NEAR(outline_length(l), in(44.0f + 12.0f + 22.0f + 8.0f + 22.0f + 20.0f), 0.5);
    // Without a map there is nothing to draw here (the strips are drawn as before).
    EXPECT_TRUE(zone_views(load(kObjectives)).empty());
}

TEST(M118_Board, TheTerritoryLineAndTheRoleLabels) {
    const GameState gs = load(kSnD);
    const auto line = territory_line(gs);
    ASSERT_TRUE(line);
    EXPECT_EQ((*line)[0], at(0.0f, 0.0f));
    EXPECT_EQ((*line)[1], at(44.0f, 60.0f));
    const std::vector<RoleLabel> labels = role_labels(gs);
    ASSERT_EQ(labels.size(), 2u);
    EXPECT_EQ(labels[0].text, "Attacker: " + gs.side(Side::A).name);  // D-281: the army's name
    EXPECT_EQ(labels[0].edge, BattlefieldEdge::North);
    EXPECT_EQ(labels[0].at, at(22.0f, 60.0f));
    EXPECT_EQ(labels[1].text, "Defender: " + gs.side(Side::B).name);
    EXPECT_EQ(labels[1].at, at(22.0f, 0.0f));
    const std::vector<RoleLabel> dow = role_labels(load(kDoW));
    EXPECT_EQ(dow[0].edge, BattlefieldEdge::West);
    EXPECT_EQ(dow[0].at, at(0.0f, 54.0f));  // 6" from the edge's north end: clear of the home objective at (6", 30")
    EXPECT_EQ(dow[1].at, at(44.0f, 54.0f));
    EXPECT_FALSE(territory_line(load(kObjectives)));
    EXPECT_TRUE(role_labels(load(kObjectives)).empty());
}

TEST(M118_Panel, TheDeploymentLine) {
    EXPECT_EQ(deployment_text(load(kSnD)),
              "Deployment: Search and Destroy (Attacker: Side A, north edge; Defender: Side B, south edge)");
    EXPECT_EQ(deployment_text(load(kDoW)),
              "Deployment: Dawn of War (Attacker: Side A, west edge; Defender: Side B, east edge)");
    EXPECT_FALSE(deployment_text(load(kObjectives)));
}

TEST(M118_Board, ObjectiveMarksCarryTheirKindsAndHomeSides) {
    const std::vector<ObjectiveMark> marks = objective_marks(load(kSnD));
    ASSERT_EQ(marks.size(), 5u);
    EXPECT_EQ(marks[0].kind, ObjectiveKind::Central);
    EXPECT_FALSE(marks[0].home_of);
    EXPECT_EQ(marks[1].kind, ObjectiveKind::Home);
    EXPECT_EQ(marks[1].home_of, Side::A);
    EXPECT_EQ(marks[2].home_of, Side::B);
    EXPECT_EQ(marks[3].kind, ObjectiveKind::Expansion);
    EXPECT_EQ(marks[1].label, "A home 4/8");  // the label as before
    for (const ObjectiveMark& m : objective_marks(load(kObjectives))) {
        EXPECT_EQ(m.kind, ObjectiveKind::Unspecified);
        EXPECT_FALSE(m.home_of);
    }
}

TEST(M118_Deploy, ThePlacementEditorStartsAtTheProposalOnAMap) {
    GameState gs = load(kSnD);
    (void)start_game(gs);
    ASSERT_EQ(gs.pending->side, Side::B);
    const std::optional<DeployPlan> plan = DeployPlan::start(gs, UnitId{8});
    ASSERT_TRUE(plan);
    EXPECT_TRUE(plan->from_proposal());
    EXPECT_EQ(plan->action(), propose_set_up(gs, UnitId{8}).value());
    // The zone's inner point: inside the zone (the largest piece's middle).
    const Position p = zone_inner_point(gs, Side::B);
    EXPECT_TRUE(pose_wholly_within(zone_of(gs, Side::B), BasePose{p, Base{BaseShape::Round, 1.0f, 0.0f}, 0.0f}));
}

TEST(M118_Deploy, TheInfiltratorsAndIngressDrawingsOnAMap) {
    GameState gs = load(kSnD);
    for (Unit& u : gs.undeployed) {
        if (u.id == UnitId{7}) u.abilities.push_back(make_ability_text("Infiltrators", "stand-in (M118)"));
    }
    (void)start_game(gs);
    const std::optional<InfiltratorsView> v = infiltrators_view(gs, UnitId{7});
    ASSERT_TRUE(v);
    EXPECT_FALSE(v->open);  // no open area drawn on a map; core's check is the rule
    // Ingress: the 6" strips less the enemy zone's box.
    Json j = read_json_file(repo_root() / kSnD);
    j["points_limit"] = 1000;
    j["sides"]["B"]["units"][1]["reserves"] = true;
    GameState r = build_game_state(j, [](const std::string& f) { return load_datasheet(repo_root() / f); },
                                   [](const std::string& p) { return read_json_file(repo_root() / p); });
    (void)start_game(r);
    for (int i = 0; i < 4000 && r.pending && r.flow.battle_round < 2; ++i) {
        const Side side = r.pending->side;
        (void)apply_action(r, side, legal_actions(r, side).front());
    }
    ASSERT_EQ(r.flow.battle_round, 2);
    const std::optional<IngressView> iv = ingress_view(r, UnitId{7});
    ASSERT_TRUE(iv);
    const Rect enemy = zone_of(r, Side::A).rect;
    for (const Rect& o : iv->open) {
        const bool overlaps = o.min_x < enemy.max_x - 0.01f && enemy.min_x < o.max_x - 0.01f &&
                              o.min_y < enemy.max_y - 0.01f && enemy.min_y < o.max_y - 0.01f;
        EXPECT_FALSE(overlaps);
    }
    // The south strip whole, the north strip's east half (beside the Attacker's quarter), and more.
    EXPECT_GE(iv->open.size(), 4u);
}

TEST(M118_Session, ASaveOnAMapRoundTrips) {
    GameSession session = GameSession::new_game(load(kSnD), 118);
    for (int i = 0; i < 3; ++i) {
        const GameState& s = session.state();
        ASSERT_TRUE(session.submit(legal_actions(s, session.deciding_side()).front()).ok());
    }
    const nlohmann::json save = session.to_save_json();
    const GameSession back = GameSession::from_save_json(save);
    EXPECT_EQ(back.state(), session.state());
    EXPECT_TRUE(back.state().deployment_map.has_value());
    EXPECT_EQ(back.state().attacker, Side::A);
    EXPECT_EQ(back.to_save_json(), save);
}
