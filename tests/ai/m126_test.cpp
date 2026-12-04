// M126 (D-128): the bots in a mission-pack game. Until M134 values the choice, the roll-off's winner makes itself the
// Attacker by the default answer (the first listed button); every other decision of the sequence is a roll, a set-up
// or a scout move the bots already answer. A whole game plays out five battle rounds clean, with no fallback.

#include <gtest/gtest.h>

#include <cstdint>

#include "arena.hpp"
#include "bot.hpp"
#include "core/data/scenario_loader.hpp"
#include "core/engine/engine.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::ai;

TEST(M126_Bots, TheRollOffsWinnerMakesItselfTheAttacker) {
    GameState gs = load_scenario(wh40k::test::repo_root() / "tests/data/scenarios/m126_mission_pack.json",
                                 wh40k::test::repo_root());
    (void)start_game(gs);  // inline: both roll-off dice made
    ASSERT_TRUE(gs.pending.has_value());
    ASSERT_TRUE(std::holds_alternative<decision::ChooseAttacker>(gs.pending->kind));
    Bot bot(BotConfig{});
    const BotChoice c = bot.decide(gs, gs.pending->side);
    ASSERT_FALSE(c.stopped) << c.reason;
    EXPECT_EQ(c.action, GameAction{action::ChooseAttacker{gs.pending->side}});
    EXPECT_EQ(bot.fallbacks(), 0u);  // the default answer, not the fallback
}

TEST(M126_Bots, AMissionPackGamePlaysOutItsFiveBattleRoundsClean) {
    const GameState scenario = load_scenario(wh40k::test::repo_root() / "tests/data/scenarios/m126_mission_pack.json",
                                             wh40k::test::repo_root());
    const GameRecord r = play_bot_game(scenario, 1, BotConfig{}, BotConfig{}, 40000);
    EXPECT_TRUE(r.finished) << (r.problems.empty() ? std::string() : r.problems.front());
    EXPECT_EQ(r.end_round, 5);  // D-128: no wipe-out end
    EXPECT_EQ(r.rejected, 0u);
    EXPECT_EQ(r.reverted, 0u);
    EXPECT_EQ(r.fallbacks, 0u);
}
