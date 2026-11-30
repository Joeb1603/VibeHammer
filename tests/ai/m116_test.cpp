// M116 (D-118): the bot at Strike Force size (25.03): random armies of 2000 points and the stock Strike Force lists play
// clean through the arena's custom battles.

#include <gtest/gtest.h>

#include <cstdint>

#include "arena.hpp"
#include "bot.hpp"
#include "core/data/army_list.hpp"
#include "session.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::ai;

TEST(M116_Games, AStrikeForceRandomArmiesBattlePlaysClean) {
    const ArmySource source = load_army_source(wh40k::test::repo_root());
    BotConfig bot;
    const GameState gs = random_armies_battle(source, 2, Side::A, DeploymentMode::Auto, {false, false}, {false, false},
                                              BattleSize::StrikeForce);
    int points = 0;
    for (const Unit& u : gs.units) points += u.points;
    EXPECT_GT(points, 2000);  // both sides together: more than two Incursion armies' worth... at most 4000
    EXPECT_LE(points, 4000);
    wh40k::client::GameSession s =
        wh40k::client::GameSession::new_game(gs, 2, {true, true}, {!bot.plays_stratagems(), !bot.plays_stratagems()});
    const GameRecord r = play_bot_session(s, bot, bot);
    EXPECT_TRUE(r.finished);
    EXPECT_EQ(r.rejected, 0u);
    EXPECT_EQ(r.reverted, 0u);
    EXPECT_EQ(r.fallbacks, 0u);
}
