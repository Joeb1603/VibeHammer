// D-190 part 32: the start screen's "New battle" page (logic/new_battle.hpp): the armies as cards, the mission's lines and
// map, and a saved game in a few words. The page itself is drawing code, checked by screenshots.

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <numeric>
#include <string>

#include <nlohmann/json.hpp>

#include "army_builder.hpp"
#include "core/data/datasheet.hpp"
#include "new_battle.hpp"
#include "test_helpers.hpp"

using namespace wh40k::client;
using wh40k::core::Side;
namespace core = wh40k::core;

namespace {

ArmyBuilder rosters() { return ArmyBuilder(wh40k::test::repo_root(), true); }

std::string line(const std::vector<std::pair<std::string, std::string>>& lines, const std::string& label) {
    for (const auto& [name, value] : lines) {
        if (name == label) return value;
    }
    return "(none)";
}

}  // namespace

TEST(D190_StartScreen, AnArmyCardHasTheRosterAndTheWarlordFirst) {
    ArmyBuilder b = rosters();
    b.set_play_mode(GameMode::VsBot);
    const ArmyCard card = army_card(b, Side::A, Side::A);
    EXPECT_EQ(card.owner, "YOU \u00b7 SIDE A");
    EXPECT_EQ(card.title, "Chaos Space Marines");
    EXPECT_EQ(card.subtitle, "Veterans of the Long War \u00b7 Take and Hold");
    EXPECT_EQ(card.limit, 1000);
    ASSERT_EQ(card.rows.size(), b.list(Side::A).units.size());
    EXPECT_EQ(card.rows.front().text, "Chaos Lord \u00b7 Warlord");
    EXPECT_EQ(card.rows[1].text, "Legionaries \u00d710");
    const int units = std::accumulate(card.rows.begin(), card.rows.end(), 0,
                                      [](int sum, const ArmyCardRow& r) { return sum + r.points; });
    EXPECT_EQ(units, card.points);  // no enhancement in the stock list
}

TEST(D190_StartScreen, TheCardsSayWhoPlaysEachSide) {
    ArmyBuilder b = rosters();
    b.set_play_mode(GameMode::VsBot);
    EXPECT_EQ(army_card(b, Side::A, Side::B).owner, "BOT \u00b7 SIDE A");
    EXPECT_EQ(army_card(b, Side::B, Side::B).owner, "YOU \u00b7 SIDE B");
    b.set_play_mode(GameMode::Hotseat);
    EXPECT_EQ(army_card(b, Side::B, Side::A).owner, "PLAYER 2 \u00b7 SIDE B");
    b.set_play_mode(GameMode::BotVsBot);
    EXPECT_EQ(army_card(b, Side::A, Side::A).owner, "BOT \u00b7 SIDE A");
}

TEST(D190_StartScreen, AListWithoutARosterShowsItsName) {
    const ArmyBuilder b(wh40k::test::repo_root());  // the stock lists without their rosters (format 1)
    const ArmyCard card = army_card(b, Side::B, Side::A);
    EXPECT_EQ(card.subtitle, b.list(Side::B).name);
    EXPECT_EQ(card.rows.size(), b.list(Side::B).units.size());
}

TEST(D190_StartScreen, TheObjectiveMissionsLinesAndMap) {
    ArmyBuilder b = rosters();
    b.set_first_turn(Side::B);
    b.set_deployment(core::DeploymentMode::Hand);
    const auto map = mission_map(b);
    ASSERT_TRUE(map.has_value());
    EXPECT_TRUE(map->units.empty());
    EXPECT_FALSE(map->terrain.empty());
    const auto lines = mission_lines(b, &*map);
    EXPECT_EQ(line(lines, "Set-up"), "By hand");
    EXPECT_EQ(line(lines, "First turn"), "Side B");
    EXPECT_EQ(line(lines, "Roles"), "(none)");
}

TEST(D190_StartScreen, TheMissionPacksLinesAndMap) {
    ArmyBuilder b = rosters();
    ASSERT_EQ(b.use_mission_pack(), std::nullopt);
    ASSERT_EQ(b.set_pack_layout(1), std::nullopt);
    const auto map = mission_map(b);
    ASSERT_TRUE(map.has_value());
    ASSERT_TRUE(map->deployment_map.has_value());
    ASSERT_TRUE(map->mission.has_value());
    EXPECT_FALSE(map->mission->objectives.empty());
    const auto lines = mission_lines(b, &*map);
    EXPECT_EQ(line(lines, "Pairing"), "Take and Hold vs Take and Hold");
    EXPECT_EQ(line(lines, "Deployment"), map->deployment_map->name);
    EXPECT_EQ(line(lines, "Layout"), "2 of 3");
    EXPECT_EQ(line(lines, "Roles"), "Decided by a roll-off");
}

TEST(D190_StartScreen, ASavedGameInAFewWords) {
    const auto legacy = wh40k::test::repo_root() / "tests/data/legacy";
    EXPECT_EQ(save_summary(legacy / "m95_save_at_shoot_step_format3.json"), "Round 1 \u00b7 hotseat");  // no players block
    nlohmann::json save = core::read_json_file(legacy / "m95_save_at_shoot_step_format3.json");
    const auto path = std::filesystem::temp_directory_path() / "vibehammer_d190_save_summary.json";
    const auto summary = [&] {
        std::ofstream(path) << save;
        return save_summary(path);
    };
    save["players"] = {{"A", "human"}, {"B", "bot"}};
    EXPECT_EQ(summary(), "Round 1 \u00b7 vs bot");
    save["state"]["flow"]["stage"] = "Deploy";
    EXPECT_EQ(summary(), "Deployment \u00b7 vs bot");
    save["players"]["A"] = "bot";
    save["state"]["flow"]["stage"] = "GameOver";
    EXPECT_EQ(summary(), "Finished \u00b7 bot vs bot");
    std::filesystem::remove(path);
    EXPECT_EQ(save_summary(legacy / "no_such_file.json"), "");
    EXPECT_EQ(save_summary(wh40k::test::repo_root() / "data/factions.json"), "");  // JSON, but no save
}
