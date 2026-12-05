// M130-M132 (D-132): the mission pack's layouts (docs/gdmissions/layouts.md), measured from the site's images into
// data/layouts/. D132_Layouts: each loads as a layout preview (D-131: every data check a game makes), is on its image's
// deployment map (D-120), has two home, two expansion and one or two central objectives with each home objective in its
// player's zone, and is the same turned 180 degrees about the battlefield's centre (the images are). R14_01: each
// objective is a terrain area (its linked area's shape is the objective's polygon). D128_Matrix: the matrix lists each
// matchup's three layouts in the site's order, and a mission-pack game builds on each.

#include <algorithm>
#include <cmath>
#include <iterator>
#include <fstream>
#include <string>
#include <vector>

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include "core/data/army_list.hpp"
#include "core/data/load_error.hpp"
#include "core/data/scenario_loader.hpp"
#include "core/state/battlefield_roles.hpp"
#include "core/state/force_disposition.hpp"
#include "core/state/mission.hpp"
#include "core/state/terrain.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using wh40k::test::repo_root;
using Json = nlohmann::json;

namespace {

struct LayoutCase {
    const char* file;
    const char* map;      // the deployment map the image shows (its zones' colours)
    const char* matchup;  // the matrix's key
};

// In layouts.md's order: M130 the first five matchups, M131 the next five, M132 the last five.
constexpr LayoutCase kLayouts[] = {
    {"data/layouts/take_and_hold_mirror_1.json", "data/deployments/tipping_point.json", "take_and_hold+take_and_hold"},
    {"data/layouts/take_and_hold_mirror_2.json", "data/deployments/dawn_of_war.json", "take_and_hold+take_and_hold"},
    {"data/layouts/take_and_hold_mirror_3.json", "data/deployments/search_and_destroy.json", "take_and_hold+take_and_hold"},
    {"data/layouts/take_and_hold_vs_purge_the_foe_1.json", "data/deployments/sweeping_engagement.json", "take_and_hold+purge_the_foe"},
    {"data/layouts/take_and_hold_vs_purge_the_foe_2.json", "data/deployments/search_and_destroy.json", "take_and_hold+purge_the_foe"},
    {"data/layouts/take_and_hold_vs_purge_the_foe_3.json", "data/deployments/hammer_and_anvil.json", "take_and_hold+purge_the_foe"},
    {"data/layouts/take_and_hold_vs_reconnaissance_1.json", "data/deployments/tipping_point.json", "take_and_hold+reconnaissance"},
    {"data/layouts/take_and_hold_vs_reconnaissance_2.json", "data/deployments/dawn_of_war.json", "take_and_hold+reconnaissance"},
    {"data/layouts/take_and_hold_vs_reconnaissance_3.json", "data/deployments/search_and_destroy.json", "take_and_hold+reconnaissance"},
    {"data/layouts/take_and_hold_vs_priority_assets_1.json", "data/deployments/crucible_of_battle.json", "take_and_hold+priority_assets"},
    {"data/layouts/take_and_hold_vs_priority_assets_2.json", "data/deployments/hammer_and_anvil.json", "take_and_hold+priority_assets"},
    {"data/layouts/take_and_hold_vs_priority_assets_3.json", "data/deployments/dawn_of_war.json", "take_and_hold+priority_assets"},
    {"data/layouts/take_and_hold_vs_disruption_1.json", "data/deployments/sweeping_engagement.json", "take_and_hold+disruption"},
    {"data/layouts/take_and_hold_vs_disruption_2.json", "data/deployments/crucible_of_battle.json", "take_and_hold+disruption"},
    {"data/layouts/take_and_hold_vs_disruption_3.json", "data/deployments/hammer_and_anvil.json", "take_and_hold+disruption"},
    {"data/layouts/purge_the_foe_mirror_1.json", "data/deployments/search_and_destroy.json", "purge_the_foe+purge_the_foe"},
    {"data/layouts/purge_the_foe_mirror_2.json", "data/deployments/tipping_point.json", "purge_the_foe+purge_the_foe"},
    {"data/layouts/purge_the_foe_mirror_3.json", "data/deployments/sweeping_engagement.json", "purge_the_foe+purge_the_foe"},
    {"data/layouts/purge_the_foe_vs_reconnaissance_1.json", "data/deployments/hammer_and_anvil.json", "purge_the_foe+reconnaissance"},
    {"data/layouts/purge_the_foe_vs_reconnaissance_2.json", "data/deployments/dawn_of_war.json", "purge_the_foe+reconnaissance"},
    {"data/layouts/purge_the_foe_vs_reconnaissance_3.json", "data/deployments/crucible_of_battle.json", "purge_the_foe+reconnaissance"},
    {"data/layouts/purge_the_foe_vs_priority_assets_1.json", "data/deployments/dawn_of_war.json", "purge_the_foe+priority_assets"},
    {"data/layouts/purge_the_foe_vs_priority_assets_2.json", "data/deployments/search_and_destroy.json", "purge_the_foe+priority_assets"},
    {"data/layouts/purge_the_foe_vs_priority_assets_3.json", "data/deployments/hammer_and_anvil.json", "purge_the_foe+priority_assets"},
    {"data/layouts/disruption_vs_purge_the_foe_1.json", "data/deployments/search_and_destroy.json", "purge_the_foe+disruption"},
    {"data/layouts/disruption_vs_purge_the_foe_2.json", "data/deployments/tipping_point.json", "purge_the_foe+disruption"},
    {"data/layouts/disruption_vs_purge_the_foe_3.json", "data/deployments/sweeping_engagement.json", "purge_the_foe+disruption"},
    {"data/layouts/reconnaissance_mirror_1.json", "data/deployments/sweeping_engagement.json", "reconnaissance+reconnaissance"},
    {"data/layouts/reconnaissance_mirror_2.json", "data/deployments/crucible_of_battle.json", "reconnaissance+reconnaissance"},
    {"data/layouts/reconnaissance_mirror_3.json", "data/deployments/tipping_point.json", "reconnaissance+reconnaissance"},
    {"data/layouts/priority_assets_vs_reconnaissance_1.json", "data/deployments/crucible_of_battle.json", "reconnaissance+priority_assets"},
    {"data/layouts/priority_assets_vs_reconnaissance_2.json", "data/deployments/tipping_point.json", "reconnaissance+priority_assets"},
    {"data/layouts/priority_assets_vs_reconnaissance_3.json", "data/deployments/sweeping_engagement.json", "reconnaissance+priority_assets"},
    {"data/layouts/disruption_vs_reconnaissance_1.json", "data/deployments/tipping_point.json", "reconnaissance+disruption"},
    {"data/layouts/disruption_vs_reconnaissance_2.json", "data/deployments/dawn_of_war.json", "reconnaissance+disruption"},
    {"data/layouts/disruption_vs_reconnaissance_3.json", "data/deployments/search_and_destroy.json", "reconnaissance+disruption"},
    {"data/layouts/priority_assets_mirror_1.json", "data/deployments/sweeping_engagement.json", "priority_assets+priority_assets"},
    {"data/layouts/priority_assets_mirror_2.json", "data/deployments/crucible_of_battle.json", "priority_assets+priority_assets"},
    {"data/layouts/priority_assets_mirror_3.json", "data/deployments/tipping_point.json", "priority_assets+priority_assets"},
    {"data/layouts/disruption_vs_priority_assets_1.json", "data/deployments/sweeping_engagement.json", "priority_assets+disruption"},
    {"data/layouts/disruption_vs_priority_assets_2.json", "data/deployments/tipping_point.json", "priority_assets+disruption"},
    {"data/layouts/disruption_vs_priority_assets_3.json", "data/deployments/search_and_destroy.json", "priority_assets+disruption"},
    {"data/layouts/disruption_mirror_1.json", "data/deployments/crucible_of_battle.json", "disruption+disruption"},
    {"data/layouts/disruption_mirror_2.json", "data/deployments/tipping_point.json", "disruption+disruption"},
    {"data/layouts/disruption_mirror_3.json", "data/deployments/sweeping_engagement.json", "disruption+disruption"},
    // LAYOUT_CASES
};

Json read_json(const std::string& path) {
    std::ifstream f(repo_root() / path);
    return Json::parse(f);
}

JsonFileResolver files() {
    return [](const std::string& path) { return read_json(path); };
}

const TerrainArea* linked_area(const GameState& gs, const std::string& objective) {
    for (const TerrainArea& a : gs.terrain) {
        if (a.objective == objective) return &a;
    }
    return nullptr;
}

bool same_point(const Position& a, const Position& b) {
    return std::abs(a.x - b.x) <= 0.01f * MM_PER_INCH && std::abs(a.y - b.y) <= 0.01f * MM_PER_INCH;
}

// The polygon turned 180 degrees about the battlefield's centre is one of these (its vertices in any order).
bool has_turned_copy(const std::vector<TerrainShape>& shapes, const TerrainShape& s, float width_mm, float depth_mm) {
    for (const TerrainShape& t : shapes) {
        if (t.vertices.size() != s.vertices.size()) continue;
        bool all = true;
        for (const Position& v : s.vertices) {
            const Position turned{width_mm - v.x, depth_mm - v.y};
            bool found = false;
            for (const Position& w : t.vertices) found = found || same_point(turned, w);
            all = all && found;
        }
        if (all) return true;
    }
    return false;
}

}  // namespace

TEST(D132_Layouts, EachLoadsWithEveryDataCheck) {
    for (const LayoutCase& c : kLayouts) {
        SCOPED_TRACE(c.file);
        EXPECT_NO_THROW((void)layout_preview_state(read_json(c.file), files(), c.file));
    }
}

TEST(D132_Layouts, EachIsOnItsImagesDeploymentMap) {
    for (const LayoutCase& c : kLayouts) {
        SCOPED_TRACE(c.file);
        const Json j = read_json(c.file);
        EXPECT_EQ(j.at("kind"), "vibehammer-layout");
        EXPECT_EQ(j.at("deployment_map"), c.map);
        EXPECT_EQ(j.at("rule"), "D-132");
    }
}

TEST(R14_01_TerrainObjective, EachLayoutsObjectivesAreTerrainAreas) {
    for (const LayoutCase& c : kLayouts) {
        SCOPED_TRACE(c.file);
        const GameState gs = layout_preview_state(read_json(c.file), files(), c.file);
        for (const ObjectiveArea& o : gs.mission->objectives) {
            SCOPED_TRACE(o.name);
            ASSERT_TRUE(o.shape.has_value());
            EXPECT_FALSE(o.marker);
            const TerrainArea* area = linked_area(gs, o.name);
            ASSERT_NE(area, nullptr);
            EXPECT_EQ(area->shape, *o.shape);
            EXPECT_FALSE(area->features.empty());
        }
    }
}

TEST(D132_Layouts, TwoHomeTwoExpansionAndOneOrTwoCentralObjectives) {
    for (const LayoutCase& c : kLayouts) {
        SCOPED_TRACE(c.file);
        const GameState gs = layout_preview_state(read_json(c.file), files(), c.file);
        const std::size_t central = objectives_of_kind(gs, ObjectiveKind::Central).size();
        EXPECT_TRUE(central == 1 || central == 2) << central;
        EXPECT_EQ(gs.mission->objectives.size(), 4 + central);
        EXPECT_EQ(objectives_of_kind(gs, ObjectiveKind::Home).size(), 2u);
        EXPECT_EQ(objectives_of_kind(gs, ObjectiveKind::Expansion).size(), 2u);
        // D-120: each player's home objective is the one within its deployment zone; Side A is the Attacker here.
        const auto home_a = home_objective(gs, Side::A);
        const auto home_b = home_objective(gs, Side::B);
        ASSERT_TRUE(home_a.has_value());
        ASSERT_TRUE(home_b.has_value());
        EXPECT_NE(*home_a, *home_b);
        EXPECT_EQ(gs.mission->objectives[*home_a].name, "Attacker home");
        EXPECT_EQ(gs.mission->objectives[*home_b].name, "Defender home");
        EXPECT_TRUE(objective_wholly_within(zone_of(gs, Side::A), gs.mission->objectives[*home_a]));
        EXPECT_TRUE(objective_wholly_within(zone_of(gs, Side::B), gs.mission->objectives[*home_b]));
    }
}

TEST(D132_Layouts, EachIsTheSameTurnedAboutTheCentre) {
    for (const LayoutCase& c : kLayouts) {
        SCOPED_TRACE(c.file);
        const GameState gs = layout_preview_state(read_json(c.file), files(), c.file);
        std::vector<TerrainShape> areas;
        std::vector<TerrainShape> features;
        for (const TerrainArea& a : gs.terrain) {
            areas.push_back(a.shape);
            for (const TerrainFeature& f : a.features) features.push_back(f.shape);
        }
        for (const TerrainArea& a : gs.terrain) {
            SCOPED_TRACE(a.name);
            EXPECT_TRUE(has_turned_copy(areas, a.shape, gs.battlefield.width_mm, gs.battlefield.depth_mm));
            for (const TerrainFeature& f : a.features) {
                SCOPED_TRACE(f.name);
                EXPECT_TRUE(has_turned_copy(features, f.shape, gs.battlefield.width_mm, gs.battlefield.depth_mm));
            }
        }
    }
}

TEST(D132_Layouts, WallsAreDenseAndObstaclesLight) {
    for (const LayoutCase& c : kLayouts) {
        SCOPED_TRACE(c.file);
        const GameState gs = layout_preview_state(read_json(c.file), files(), c.file);
        for (const TerrainArea& a : gs.terrain) {
            for (const TerrainFeature& f : a.features) {
                SCOPED_TRACE(f.name);
                if (f.name.find(" wall ") != std::string::npos) {
                    EXPECT_EQ(f.category, TerrainCategory::Dense);
                    ASSERT_TRUE(f.height_mm.has_value());
                    EXPECT_NEAR(*f.height_mm, 5.0f * MM_PER_INCH, 0.01f);
                } else {
                    EXPECT_NE(f.name.find(" obstacle "), std::string::npos);
                    EXPECT_EQ(f.category, TerrainCategory::Light);
                }
            }
        }
    }
}

TEST(D128_Matrix, TheMatrixListsEachMatchupsLayoutsInTheSitesOrder) {
    const MissionMatrix matrix = parse_mission_matrix(read_json("data/missions/matrix.json"), "matrix");
    std::vector<std::string> keys;
    for (const LayoutCase& c : kLayouts) {
        if (keys.empty() || keys.back() != c.matchup) keys.push_back(c.matchup);
    }
    for (const std::string& key : keys) {
        SCOPED_TRACE(key);
        const auto plus = key.find('+');
        const auto a = force_disposition_from_name(key.substr(0, plus));
        const auto b = force_disposition_from_name(key.substr(plus + 1));
        ASSERT_TRUE(a.has_value() && b.has_value());
        const std::vector<std::string>* listed = matchup_layouts(matrix, *a, *b);
        ASSERT_NE(listed, nullptr);
        std::vector<std::string> expected;
        for (const LayoutCase& c : kLayouts) {
            if (c.matchup == key) expected.emplace_back(c.file);
        }
        EXPECT_EQ(*listed, expected);
        // A matchup and its reverse share them.
        EXPECT_EQ(matchup_layouts(matrix, *b, *a), listed);
    }
}

TEST(D128_Matrix, AMissionPackGameBuildsOnEachLayout) {
    for (const LayoutCase& c : kLayouts) {
        SCOPED_TRACE(c.file);
        const std::string key = c.matchup;
        const auto plus = key.find('+');
        Json scenario = read_json("tests/data/scenarios/m126_mission_pack.json");
        scenario["mission_pack"]["matrix"] = "data/missions/matrix.json";
        scenario["mission_pack"]["dispositions"]["A"] = key.substr(0, plus);
        scenario["mission_pack"]["dispositions"]["B"] = key.substr(plus + 1);
        scenario["mission_pack"]["layout"] = c.file;
        GameState gs;
        EXPECT_NO_THROW(gs = build_game_state(scenario, caching_datasheet_resolver(repo_root()), files()));
        EXPECT_EQ(gs.terrain.size(), read_json(c.file).at("terrain").at("areas").size());
    }
}

// M132 (D-134): with the last 15 in, every pairing of force dispositions (25 ordered pairs, 15 matchups) lists its three
// layouts, each a different file, and the table holds all 45.
TEST(D128_Matrix, EveryPairingOfDispositionsHasItsThreeLayouts) {
    const MissionMatrix matrix = parse_mission_matrix(read_json("data/missions/matrix.json"), "matrix");
    std::vector<std::string> all;
    for (const ForceDisposition a : kForceDispositions) {
        for (const ForceDisposition b : kForceDispositions) {
            const std::vector<std::string>* listed = matchup_layouts(matrix, a, b);
            ASSERT_NE(listed, nullptr);
            EXPECT_EQ(listed->size(), 3u);
            for (const std::string& f : *listed) {
                if (std::find(all.begin(), all.end(), f) == all.end()) all.push_back(f);
            }
        }
    }
    EXPECT_EQ(all.size(), 45u);
    EXPECT_EQ(std::size(kLayouts), 45u);
}
