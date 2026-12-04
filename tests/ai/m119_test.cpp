// M119 (D-121): the bot and the mission state. The bot reads none of it and its state hash leaves it out, so a bot game
// on the M119 fixture plays exactly as the same game without mission state, while the engine fills the history.

#include <gtest/gtest.h>

#include <algorithm>

#include "arena.hpp"
#include "bot.hpp"
#include "core/data/scenario_loader.hpp"
#include "core/engine/engine.hpp"
#include "core/state/mission_queries.hpp"
#include "state_hash.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::ai;
using wh40k::test::decider;
using wh40k::test::repo_root;

namespace {

constexpr const char* kFixture = "tests/data/scenarios/m119_mission_state_44x60.json";

GameState load() { return load_scenario(repo_root() / kFixture, repo_root()); }

}  // namespace

TEST(M119_Bots, AWholeGameKeepsTheHistoryAndPlaysAsWithoutMissionState) {
    GameState with = load();
    with.dice.seed = 119;
    GameState without = with;
    without.mission->state.reset();
    (void)start_game(with);
    (void)start_game(without);
    Bot a1(BotConfig{}), b1(BotConfig{}), a2(BotConfig{}), b2(BotConfig{});
    std::size_t destroyed = 0;
    std::size_t models = 0;
    int guard = 0;
    for (; guard < 20000 && with.pending; ++guard) {
        ASSERT_TRUE(without.pending.has_value());
        const Side side = decider(with);
        ASSERT_EQ(decider(without), side);
        EXPECT_EQ(state_hash(with), state_hash(without));
        const BotChoice c1 = (side == Side::A ? a1 : b1).decide(with, side);
        const BotChoice c2 = (side == Side::A ? a2 : b2).decide(without, side);
        ASSERT_FALSE(c1.stopped) << c1.reason;
        ASSERT_EQ(c1.action, c2.action) << "decision " << guard;
        ASSERT_TRUE(validate_action(with, side, c1.action).ok());
        (void)apply_action(with, side, c1.action);
        (void)apply_action(without, side, c2.action);
        const TurnHistory& h = mission_state(with)->history;
        destroyed = std::max(destroyed, h.destroyed_units.size());
        models = std::max(models, h.destroyed_models.size());
    }
    EXPECT_FALSE(with.pending.has_value());
    EXPECT_EQ(with.flow.stage, Stage::GameOver);
    EXPECT_EQ(with.units, without.units);
    EXPECT_EQ(mission_state(without), nullptr);
    EXPECT_GT(models, 0u);  // the bots fight: the history saw models destroyed
    EXPECT_GE(mission_state(with)->history.turn, 1);
    (void)destroyed;
}

TEST(M119_Bots, ArenaGamesOnTheFixtureFinishClean) {
    const ArenaResult r = run_arena(load(), 2, 119, BotConfig{}, BotConfig{});
    EXPECT_TRUE(r.clean());
    EXPECT_EQ(r.fallbacks, 0u);
    for (const GameRecord& g : r.games) EXPECT_TRUE(g.finished) << "seed " << g.seed;
}
