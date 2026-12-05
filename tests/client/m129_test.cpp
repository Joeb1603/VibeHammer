// M129 (D-131): the terrain editor's document (logic/layout_editor.hpp): rectangles at an angle, picking, moving and
// turning with the features carried, resizing by a corner, adding, removing, the 180-degree mirror copy, renaming,
// undo, saving, and core's problems; and the move reach of an Objective Consolidation onto a polygon objective
// (reach_area's inside_any_terrain, drop_fix's pieces and problems).

#include <gtest/gtest.h>

#include <cmath>
#include <fstream>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/engine/engine.hpp"
#include "core/engine/movement.hpp"
#include "core/state/objectives.hpp"
#include "core/state/queries.hpp"
#include "drop_fix.hpp"
#include "layout_editor.hpp"
#include "phase_track.hpp"
#include "reach_area.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::client;
using wh40k::core::GameState;
using wh40k::core::Position;
using wh40k::core::Side;
using wh40k::test::in;
using wh40k::test::repo_root;
namespace core = wh40k::core;
using OJson = nlohmann::ordered_json;

namespace {

core::JsonFileResolver files() {
    return [](const std::string& path) {
        std::ifstream f(repo_root() / path);
        return nlohmann::json::parse(f);
    };
}

LayoutEditor blank() { return LayoutEditor::blank("Test", "data/deployments/hammer_and_anvil.json", files()); }

bool near(PointIn a, PointIn b, float tol = 1e-3f) { return std::abs(a.x - b.x) <= tol && std::abs(a.y - b.y) <= tol; }

}  // namespace

// ==== Rectangles ====

TEST(M129_LayoutEditor, ARectangleAtAnAngleIsReadBackFromItsCorners) {
    const RectIn r{PointIn{10.0f, 20.0f}, 6.0f, 4.0f, 30.0f};
    const std::array<PointIn, 4> c = rect_corners(r);
    const std::optional<RectIn> back = as_rect(std::vector<PointIn>(c.begin(), c.end()));
    ASSERT_TRUE(back.has_value());
    EXPECT_TRUE(near(back->centre, r.centre));
    EXPECT_NEAR(back->width, 6.0f, 1e-3f);
    EXPECT_NEAR(back->depth, 4.0f, 1e-3f);
    EXPECT_NEAR(back->angle_deg, 30.0f, 1e-2f);
    // Not a rectangle: a trapezium, a triangle.
    EXPECT_FALSE(as_rect({PointIn{0, 0}, PointIn{4, 0}, PointIn{3, 2}, PointIn{1, 2}}).has_value());
    EXPECT_FALSE(as_rect({PointIn{0, 0}, PointIn{4, 0}, PointIn{2, 2}}).has_value());
}

TEST(M129_LayoutEditor, DraggingACornerKeepsTheOppositeOne) {
    const RectIn r{PointIn{10.0f, 10.0f}, 4.0f, 2.0f, 0.0f};
    // Corner 2 (north-east, at (12, 11)) dragged to (14, 12): the south-west corner (8, 9) stays.
    const RectIn out = drag_rect_corner(r, 2, PointIn{14.0f, 12.0f});
    EXPECT_NEAR(out.width, 6.0f, 1e-4f);
    EXPECT_NEAR(out.depth, 3.0f, 1e-4f);
    EXPECT_TRUE(near(rect_corners(out)[0], PointIn{8.0f, 9.0f}));
    // Past the opposite corner: the minimum size.
    const RectIn flat = drag_rect_corner(r, 2, PointIn{5.0f, 5.0f}, 0.1f);
    EXPECT_NEAR(flat.width, 0.1f, 1e-4f);
    EXPECT_NEAR(flat.depth, 0.1f, 1e-4f);
}

TEST(M129_LayoutEditor, MirroringAndSnapping) {
    EXPECT_EQ(mirrored(PointIn{4.0f, 10.0f}, 44.0f, 60.0f), (PointIn{40.0f, 50.0f}));
    EXPECT_FLOAT_EQ(snap_to(3.12f, 0.25f), 3.0f);
    EXPECT_FLOAT_EQ(snap_to(3.13f, 0.25f), 3.25f);
    EXPECT_FLOAT_EQ(snap_to(3.13f, 0.0f), 3.13f);
}

// ==== The document ====

TEST(M129_LayoutEditor, ABlankLayoutLoadsAndAnObjectiveBringsItsLinkedArea) {
    LayoutEditor e = blank();
    // A blank layout is not one yet: core says why (D-084: a mission has an objective), and there is no preview.
    ASSERT_TRUE(e.problem().has_value());
    EXPECT_NE(e.problem()->find("1..32 objectives"), std::string::npos) << *e.problem();
    EXPECT_FALSE(e.preview().has_value());
    EXPECT_FLOAT_EQ(e.width_in(), 44.0f);
    EXPECT_FLOAT_EQ(e.depth_in(), 60.0f);
    const LayoutItemRef o = e.add_objective(core::ObjectiveKind::Central, RectIn{PointIn{22.0f, 30.0f}, 6.0f, 4.0f, 0.0f});
    EXPECT_EQ(e.name(o), "Objective 1");
    EXPECT_EQ(e.label(o), "Objective 'Objective 1' (central)");
    ASSERT_EQ(e.json()["terrain"]["areas"].size(), 1u);
    EXPECT_EQ(e.json()["terrain"]["areas"][0]["objective"], "Objective 1");
    // Its linked area has no feature yet (D-087: 1..16), then one.
    ASSERT_TRUE(e.problem().has_value());
    EXPECT_NE(e.problem()->find("0 terrain features"), std::string::npos) << *e.problem();
    const std::optional<LayoutItemRef> wall =
        e.add_feature(o, RectIn{PointIn{22.0f, 28.25f}, 6.0f, 0.5f, 0.0f}, core::TerrainCategory::Dense, 5.0f);
    ASSERT_TRUE(wall.has_value());
    EXPECT_FALSE(e.problem().has_value()) << *e.problem();
    ASSERT_TRUE(e.preview().has_value());
    ASSERT_TRUE(e.preview()->mission->objectives[0].shape.has_value());
    EXPECT_EQ(e.preview()->terrain[0].shape, *e.preview()->mission->objectives[0].shape);
    // The linked area is not an item of its own; its objective and the feature are.
    EXPECT_EQ(e.items(), (std::vector<LayoutItemRef>{o, *wall}));
}

TEST(M129_LayoutEditor, PickingFindsAFeatureBeforeItsObjectiveAndArea) {
    LayoutEditor e = blank();
    const LayoutItemRef area = e.add_area(RectIn{PointIn{10.0f, 20.0f}, 8.0f, 6.0f, 0.0f});
    const LayoutItemRef o = e.add_objective(core::ObjectiveKind::Central, RectIn{PointIn{22.0f, 30.0f}, 6.0f, 4.0f, 0.0f});
    const std::optional<LayoutItemRef> wall =
        e.add_feature(o, RectIn{PointIn{22.0f, 28.25f}, 6.0f, 0.5f, 0.0f}, core::TerrainCategory::Dense, 5.0f);
    ASSERT_TRUE(wall.has_value());
    EXPECT_EQ(e.pick(PointIn{22.0f, 28.2f}), wall);
    EXPECT_EQ(e.pick(PointIn{22.0f, 30.5f}), o);
    EXPECT_EQ(e.pick(PointIn{10.0f, 20.0f}), area);
    EXPECT_FALSE(e.pick(PointIn{40.0f, 50.0f}).has_value());
    // The area has no feature yet (D-087).
    ASSERT_TRUE(e.problem().has_value());
    ASSERT_TRUE(e.add_feature(area, RectIn{PointIn{10.0f, 18.0f}, 8.0f, 0.5f, 0.0f}, core::TerrainCategory::Light, 0.0f));
    EXPECT_FALSE(e.problem().has_value()) << *e.problem();
}

TEST(M129_LayoutEditor, MovingAndTurningAnObjectiveCarriesItsFeatures) {
    LayoutEditor e = blank();
    const LayoutItemRef o = e.add_objective(core::ObjectiveKind::Central, RectIn{PointIn{22.0f, 30.0f}, 6.0f, 4.0f, 0.0f});
    const LayoutItemRef wall =
        *e.add_feature(o, RectIn{PointIn{22.0f, 28.25f}, 6.0f, 0.5f, 0.0f}, core::TerrainCategory::Dense, 5.0f);
    e.move(o, PointIn{2.0f, -1.0f});
    EXPECT_TRUE(near(shape_centre(*e.shape(o)), PointIn{24.0f, 29.0f}));
    EXPECT_TRUE(near(shape_centre(*e.shape(wall)), PointIn{24.0f, 27.25f}));
    e.rotate(o, 90.0f);
    const std::optional<RectIn> r = as_rect(e.shape(o)->polygon);
    ASSERT_TRUE(r.has_value());
    EXPECT_NEAR(r->angle_deg, 90.0f, 0.05f);
    // The wall turned about the objective's centre: from 1.75" south of it to 1.75" east of it.
    EXPECT_TRUE(near(shape_centre(*e.shape(wall)), PointIn{25.75f, 29.0f}, 2e-3f));
    EXPECT_FALSE(e.problem().has_value()) << *e.problem();
    // set_rect moves and turns the features the same way.
    e.set_rect(o, RectIn{PointIn{20.0f, 30.0f}, 6.0f, 4.0f, 0.0f});
    EXPECT_TRUE(near(shape_centre(*e.shape(wall)), PointIn{20.0f, 28.25f}, 2e-3f));
}

TEST(M129_LayoutEditor, AMirrorCopyIsTurnedAboutTheCentreWithItsFeatures) {
    LayoutEditor e = blank();
    const LayoutItemRef o = e.add_objective(core::ObjectiveKind::Expansion, RectIn{PointIn{8.0f, 30.0f}, 6.0f, 4.0f, 45.0f});
    const LayoutItemRef wall =
        *e.add_feature(o, RectIn{PointIn{8.0f, 30.0f}, 3.0f, 0.5f, 45.0f}, core::TerrainCategory::Dense, 5.0f);
    (void)wall;
    const std::optional<LayoutItemRef> m = e.mirror_copy(o);
    ASSERT_TRUE(m.has_value());
    EXPECT_EQ(e.name(*m), "Objective 1 (mirror)");
    EXPECT_TRUE(near(shape_centre(*e.shape(*m)), PointIn{36.0f, 30.0f}));
    EXPECT_NEAR(as_rect(e.shape(*m)->polygon)->angle_deg, 45.0f, 0.05f);
    const OJson& areas = e.json()["terrain"]["areas"];
    ASSERT_EQ(areas.size(), 2u);
    EXPECT_EQ(areas[1]["objective"], "Objective 1 (mirror)");
    ASSERT_EQ(areas[1]["features"].size(), 1u);
    EXPECT_EQ(areas[1]["features"][0]["name"], "Feature 1 (mirror)");
    EXPECT_FALSE(e.problem().has_value()) << *e.problem();
}

TEST(M129_LayoutEditor, RenamingAnObjectiveRenamesItsLinkedAreaAndRemovingItRemovesThem) {
    LayoutEditor e = blank();
    const LayoutItemRef o = e.add_objective(core::ObjectiveKind::Home, RectIn{PointIn{22.0f, 6.0f}, 6.0f, 4.0f, 0.0f});
    (void)e.add_feature(o, RectIn{PointIn{22.0f, 4.5f}, 6.0f, 0.5f, 0.0f}, core::TerrainCategory::Light, 2.0f);
    e.set_name(o, "South home");
    EXPECT_EQ(e.json()["terrain"]["areas"][0]["objective"], "South home");
    EXPECT_EQ(e.json()["terrain"]["areas"][0]["name"], "South home");
    // A light feature has no height (D-087).
    EXPECT_FALSE(e.json()["terrain"]["areas"][0]["features"][0].contains("height_in"));
    EXPECT_FALSE(e.problem().has_value()) << *e.problem();
    e.remove(o);
    EXPECT_TRUE(e.json()["objectives"].empty());
    EXPECT_TRUE(e.json()["terrain"]["areas"].empty());
    EXPECT_TRUE(e.undo());
    EXPECT_EQ(e.json()["objectives"].size(), 1u);
    EXPECT_EQ(e.json()["terrain"]["areas"].size(), 1u);
}

TEST(M129_LayoutEditor, CoresProblemIsShownAndTheLastGoodPreviewKept) {
    LayoutEditor e = blank();
    // An objective with a feature first, so that the layout builds (D-084, D-087).
    const LayoutItemRef o = e.add_objective(core::ObjectiveKind::Central, RectIn{PointIn{22.0f, 30.0f}, 6.0f, 4.0f, 0.0f});
    ASSERT_TRUE(e.add_feature(o, RectIn{PointIn{22.0f, 28.25f}, 6.0f, 0.5f, 0.0f}, core::TerrainCategory::Dense, 5.0f));
    const LayoutItemRef area = e.add_area(RectIn{PointIn{10.0f, 20.0f}, 6.0f, 4.0f, 0.0f});
    const LayoutItemRef wall =
        *e.add_feature(area, RectIn{PointIn{10.0f, 18.25f}, 6.0f, 0.5f, 0.0f}, core::TerrainCategory::Dense, 5.0f);
    ASSERT_FALSE(e.problem().has_value()) << *e.problem();
    e.move(wall, PointIn{0.0f, -1.0f});  // off its area
    ASSERT_TRUE(e.problem().has_value());
    EXPECT_NE(e.problem()->find("layout"), std::string::npos) << *e.problem();
    ASSERT_TRUE(e.preview().has_value());
    EXPECT_EQ(e.preview()->terrain.size(), 2u);
    e.undo();
    EXPECT_FALSE(e.problem().has_value());
}

TEST(M129_LayoutEditor, SavingWritesALayoutThatLoadsAsItWasAndKeepsOtherKeys) {
    std::ifstream f(repo_root() / "tests/data/layouts/m126_hammer_and_anvil.json");
    LayoutEditor e(OJson::parse(f), files());
    ASSERT_FALSE(e.problem().has_value()) << *e.problem();
    EXPECT_EQ(e.json()["source"], OJson::parse(std::ifstream(repo_root() / "tests/data/layouts/m126_hammer_and_anvil.json"))["source"]);
    // The circle objectives are items; moving one writes x_in and y_in.
    const std::vector<LayoutItemRef> items = e.items();
    ASSERT_FALSE(items.empty());
    const LayoutItemRef centre{LayoutItemKind::Objective, 0, 0};
    e.move(centre, PointIn{1.0f, 0.0f});
    EXPECT_EQ(e.json()["objectives"][0]["x_in"], 23.0);
    const std::string text = e.save_text();
    EXPECT_EQ(text.back(), '\n');
    const GameState back = core::layout_preview_state(nlohmann::json::parse(text), files());
    EXPECT_NEAR(back.mission->objectives[0].centre.x, in(23.0f), 1e-3f);
    // The keys stay in the file's order.
    EXPECT_EQ(OJson::parse(text).begin().key(), "kind");
}

TEST(M129_LayoutEditor, TheObjectiveMarksCarryThePolygon) {
    GameState gs = wh40k::test::objective_consolidation_state(2.0f);
    gs.mission->objectives[0] = core::objective_from_polygon("Plate", {Position{in(8.0f), in(8.0f), 0.0f},
                                                                       Position{in(14.0f), in(8.0f), 0.0f},
                                                                       Position{in(14.0f), in(12.0f), 0.0f},
                                                                       Position{in(8.0f), in(12.0f), 0.0f}});
    const std::vector<ObjectiveMark> marks = objective_marks(gs);
    ASSERT_EQ(marks.size(), 1u);
    ASSERT_TRUE(marks[0].shape.has_value());
    EXPECT_EQ(*marks[0].shape, *gs.mission->objectives[0].shape);
    // The hover text: on the plate, and not just off its corner (inside the circle round it).
    EXPECT_EQ(objective_tooltip(gs, Position{in(10.0f), in(10.0f), 0.0f}).size(), 1u);
    EXPECT_TRUE(objective_tooltip(gs, Position{in(7.6f), in(7.6f), 0.0f}).empty());
}

// ==== The reach onto a polygon objective ====

TEST(M129_Reach, AnObjectiveConsolidationOntoAPolygonShadesThePolygonOrCloser) {
    GameState gs = wh40k::test::objective_consolidation_state(2.0f);
    const float s = in(wh40k::test::kObjectiveRowYIn) + 16.0f + in(2.0f);  // the plate's south edge, 2" north of the bases
    core::ObjectiveArea plate = core::objective_from_polygon(
        "Plate", {Position{in(8.0f), s, 0.0f}, Position{in(14.0f), s, 0.0f}, Position{in(14.0f), s + in(4.0f), 0.0f},
                  Position{in(8.0f), s + in(4.0f), 0.0f}});
    plate.vp = {1, 1};
    gs.mission->objectives[0] = plate;
    core::apply_action(gs, Side::A, core::action::StartConsolidation{gs.units[0].id, {}, 0});
    const core::Model& m = gs.units[0].models[2];  // at (10", 4"), 2" south of the plate
    const auto reach = core::move_reach(gs, m.id);
    ASSERT_TRUE(reach.has_value());
    const ReachRegion region = model_region(*reach);
    ASSERT_EQ(region.inside_any_terrain.size(), 1u);
    EXPECT_TRUE(region.has_shapes());
    const Position closer{m.position.x, m.position.y + in(1.0f), 0.0f};
    const Position onto{m.position.x, m.position.y + in(2.5f), 0.0f};
    const Position away{m.position.x, m.position.y - in(1.0f), 0.0f};
    EXPECT_TRUE(in_region(region, closer));
    EXPECT_TRUE(in_region(region, onto));
    EXPECT_FALSE(in_region(region, away));
    EXPECT_EQ(drop_problem(region, away), DropProblem::NotCloser);
    // The shading's rows cover the closer spot and not the one away.
    const std::vector<ReachSpan> spans = reach_spans(trimmed_region(region), 1.0f);
    const auto covered = [&](const Position& p) {
        for (const ReachSpan& sp : spans) {
            if (std::abs(sp.y - p.y) <= 0.5f && sp.x0 <= p.x && p.x <= sp.x1) return true;
        }
        return false;
    };
    EXPECT_TRUE(covered(closer));
    EXPECT_FALSE(covered(away));
    // A drop away from the plate is fixed onto a legal spot.
    const std::optional<FixedDrop> fixed = fix_drop(fix_region(region), m.position, away);
    if (fixed) EXPECT_TRUE(in_region(region, fixed->to));
}
