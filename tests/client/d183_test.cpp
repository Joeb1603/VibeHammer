// D-183: the client's fixes of the whole-codebase review (2026-12-22): a save made at a mission card's selection or after
// a rule has added a unit loads, a save or a settings file that can't be written keeps the old one, leaving a game with
// unsaved play is noticed, and saving an army list says when it would replace another.

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include <nlohmann/json.hpp>

#include "army_builder.hpp"
#include "core/data/army_list.hpp"
#include "core/data/load_error.hpp"
#include "core/engine/engine.hpp"
#include "core/serialization/engine_json.hpp"
#include "core/serialization/json.hpp"
#include "core/state/force_disposition.hpp"
#include "saved_game.hpp"
#include "session.hpp"
#include "settings.hpp"
#include "support/engine_helpers.hpp"
#include "support/long_tail_fixtures.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::client;
using wh40k::test::repo_root;
namespace fs = std::filesystem;
namespace long_tail = wh40k::test::long_tail;

namespace {

std::string read_text(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

fs::path scratch(const std::string& name) {
    const fs::path dir = fs::path(::testing::TempDir()) / ("d183_client_" + name);
    fs::remove_all(dir);
    fs::create_directories(dir);
    return dir;
}

}  // namespace

TEST(D183_Saves, AGameAtAMissionCardsSelectionLoads) {
    // Locate and Deny (Disruption against Priority Assets) selects 5 terrain areas at the start of the battle.
    ArmyBuilder b(repo_root());
    ASSERT_EQ(b.use_mission_pack(), std::nullopt);
    ASSERT_EQ(b.set_disposition(Side::A, ForceDisposition::Disruption), std::nullopt);
    ASSERT_EQ(b.set_disposition(Side::B, ForceDisposition::PriorityAssets), std::nullopt);
    GameState gs = b.battle_state();
    start_game(gs);
    wh40k::test::play_neutral_until(gs, [](const GameState& g) {
        return std::holds_alternative<decision::SelectCardItems>(g.pending->kind);
    }, 2000);
    ASSERT_TRUE(gs.pending && std::holds_alternative<decision::SelectCardItems>(gs.pending->kind));
    EXPECT_EQ(Json(gs).get<GameState>(), gs);
    const GameSession session(gs);
    const LoadedGame loaded = load_game_json(save_json(session, SavePlayers{}));
    EXPECT_EQ(loaded.session.state(), session.state());
}

TEST(D183_Saves, AGameCountingPointsWithAUnitARuleAddedLoads) {
    GameState gs = long_tail::seed_spore_mines_window();
    for (auto* units : {&gs.units, &gs.reserves}) {
        for (Unit& u : *units) {
            u.points = 100;
            u.starting_wounds = 0;
            for (const Model& m : u.models) u.starting_wounds += m.characteristics.wounds;
        }
    }
    gs.result_rule = ResultRule::PointsDestroyed;
    GameSession session(gs, {true, true}, {false, false});  // its windows are answered here
    const std::optional<GameAction> use = long_tail::seed_spore_mines_use(session.state());
    ASSERT_TRUE(use.has_value());
    ASSERT_TRUE(session.submit(*use).ok());
    for (int i = 0; i < 6; ++i) {  // while its set-up is pending, and after
        const LoadedGame loaded = load_game_json(save_json(session, SavePlayers{}));
        EXPECT_EQ(loaded.session.state(), session.state());
        if (!session.state().pending) break;
        const Side side = session.state().pending->side;
        const std::vector<GameAction> legal = legal_actions(session.state(), side);
        ASSERT_FALSE(legal.empty());
        ASSERT_TRUE(session.submit(legal.front()).ok());
    }
}

TEST(D183_Saves, ASaveThatCantBeWrittenKeepsTheOldOne) {
    const fs::path dir = scratch("save");
    const fs::path file = dir / "game.json";
    GameSession session(wh40k::test::load_v1_scenario());
    save_game_file(file, session, SavePlayers{});
    const std::string before = read_text(file);
    ASSERT_FALSE(before.empty());
    fs::create_directories(dir / "game.json.tmp" / "x");  // the new file can't be written
    EXPECT_THROW(save_game_file(file, session, SavePlayers{BotSides{true, true}}), DataError);
    EXPECT_THROW(session.save(file), DataError);
    EXPECT_EQ(read_text(file), before);
    EXPECT_EQ(load_game_file(file).session.state(), session.state());
}

TEST(D183_Settings, SettingsThatCantBeWrittenKeepTheOldOnes) {
    const fs::path dir = scratch("settings");
    const fs::path file = dir / "settings.json";
    ASSERT_TRUE(save_settings(file, AppSettings{}));
    const std::string before = read_text(file);
    fs::create_directories(dir / "settings.json.tmp" / "x");
    AppSettings other;
    other.bot_speed = BotSpeed::Instant;
    EXPECT_FALSE(save_settings(file, other));
    EXPECT_EQ(read_text(file), before);
    fs::remove_all(dir / "settings.json.tmp");
    EXPECT_TRUE(save_settings(file, other));
    EXPECT_EQ(load_settings(file).bot_speed, BotSpeed::Instant);
}

TEST(D183_Leaving, PlaySinceTheLastSaveIsNoticed) {
    GameSession session(wh40k::test::load_v1_scenario());
    std::vector<ReplayStep> kept = session.history();
    EXPECT_FALSE(would_lose_play(session, kept));  // nothing played
    const auto play = [&session] {
        const Side side = session.state().pending->side;
        return session.submit(legal_actions(session.state(), side).front()).ok();
    };
    ASSERT_TRUE(play());
    EXPECT_TRUE(would_lose_play(session, kept));
    kept = session.history();  // saved
    EXPECT_FALSE(would_lose_play(session, kept));
    ASSERT_TRUE(play());
    EXPECT_TRUE(would_lose_play(session, kept));
    ASSERT_TRUE(session.undo());
    EXPECT_FALSE(would_lose_play(session, kept));  // back at the save
}

TEST(D183_ArmyLists, SavingSaysWhichOtherListItWouldReplace) {
    const fs::path root = scratch("lists");
    fs::copy(repo_root() / "data", root / "data", fs::copy_options::recursive);
    ArmyBuilder b(root);
    ASSERT_EQ(b.rename(Side::A, "D183 list"), std::nullopt);
    EXPECT_EQ(b.save_user_replaces(Side::A), std::nullopt);  // no file yet
    ASSERT_EQ(b.save_user(Side::A), std::nullopt);
    EXPECT_EQ(b.save_user_replaces(Side::A), std::nullopt);  // its own file
    // The other side's army by the same name would replace it.
    ASSERT_EQ(b.rename(Side::B, "D183 list"), std::nullopt);
    const std::optional<std::string> replaced = b.save_user_replaces(Side::B);
    ASSERT_TRUE(replaced.has_value());
    EXPECT_EQ(root / *replaced, b.user_army_path(Side::B));
    ASSERT_EQ(b.save_user(Side::B), std::nullopt);
    EXPECT_EQ(b.save_user_replaces(Side::B), std::nullopt);
}
