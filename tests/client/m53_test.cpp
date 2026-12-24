// M53: the 60"x44" Strike scenario (D-064) shows up in the start screen's scenario list (D-055).

#include <gtest/gtest.h>

#include <algorithm>
#include <iterator>
#include <string>
#include <vector>

#include "settings.hpp"
#include "test_helpers.hpp"

using namespace wh40k::client;
using wh40k::test::repo_root;

TEST(M53_Scenarios, TheListIncludesTheStrikeScenario) {
    const std::vector<std::string> scenarios = list_scenarios(repo_root());
    EXPECT_NE(std::find(scenarios.begin(), scenarios.end(), "data/scenarios/strike_44x60.json"), scenarios.end());
    EXPECT_NE(std::find(scenarios.begin(), scenarios.end(), "data/scenarios/v1_skirmish.json"), scenarios.end());
    EXPECT_TRUE(std::is_sorted(scenarios.begin(), scenarios.end()));
}

TEST(M53_Scenarios, ScenarioInfoGivesTheStrikeNameAndSides) {
    const ScenarioInfo info = scenario_info(repo_root() / "data/scenarios/strike_44x60.json");
    EXPECT_EQ(info.name, "Strike - 3 Intercessor Squads vs 4 Termagant units (44x60)");
    EXPECT_EQ(info.sides[0], "Space Marines");
    EXPECT_EQ(info.sides[1], "Tyranids");
}

// The user's ask of 2026-12-24: the old test boards stay in data/scenarios (the tests, the arena and the replays start
// from them) but leave the start screen's list.
TEST(M53_Scenarios, TheStartScreenListLeavesOutTheOldTestBoards) {
    const std::vector<std::string> all = list_scenarios(repo_root());
    const std::vector<std::string> shown = list_start_scenarios(repo_root());
    const char* kHidden[] = {"data/scenarios/v1_skirmish.json", "data/scenarios/strike_44x60.json",
                             "data/scenarios/rosters_44x60.json", "data/scenarios/bot_termagants_first.json",
                             "data/scenarios/bot_20_termagants.json"};
    for (const char* hidden : kHidden) {
        EXPECT_NE(std::find(all.begin(), all.end(), hidden), all.end()) << hidden;
        EXPECT_EQ(std::find(shown.begin(), shown.end(), hidden), shown.end()) << hidden;
        EXPECT_TRUE(hidden_scenario(hidden)) << hidden;
    }
    EXPECT_NE(std::find(shown.begin(), shown.end(), kTerrainScenario), shown.end());
    EXPECT_NE(std::find(shown.begin(), shown.end(), kObjectiveScenario), shown.end());
    EXPECT_FALSE(hidden_scenario(kTerrainScenario));
    EXPECT_EQ(shown.size() + std::size(kHidden), all.size());
    EXPECT_TRUE(std::is_sorted(shown.begin(), shown.end()));
}
