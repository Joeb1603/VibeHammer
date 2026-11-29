// M108 (D-110): the bot performs no action (16.01): it never takes a StartAction answer, and a game with actions plays
// clean, exactly as the same game without them.

#include <gtest/gtest.h>

#include <cstdint>
#include <variant>

#include "arena.hpp"
#include "bot.hpp"
#include "core/data/scenario_loader.hpp"
#include "core/engine/engine.hpp"
#include "core/rules/unit_actions.hpp"
#include "session.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::ai;

namespace {

GameState fixture() {
    return load_scenario(wh40k::test::repo_root() / "tests/data/scenarios/m108_actions_24x24.json",
                         wh40k::test::repo_root());
}

GameRecord play(const GameState& scenario, std::uint64_t seed, wh40k::client::GameSession* out = nullptr) {
    const BotConfig bot{};
    wh40k::client::GameSession session = wh40k::client::GameSession::new_game(
        scenario, seed, {true, true}, {!bot.plays_stratagems(), !bot.plays_stratagems()});
    const GameRecord record = play_bot_session(session, bot, bot);
    if (out != nullptr) *out = session;
    return record;
}

}  // namespace

TEST(M108_Bots, TheBotNeverStartsAnAction) {
    GameState gs = wh40k::test::shoot_step_state(Side::A);
    gs.actions = fixture().actions;
    ASSERT_FALSE(startable_actions(gs, Side::A).empty());
    Bot bot;
    const BotChoice c = bot.decide(gs, Side::A);
    ASSERT_FALSE(c.stopped);
    EXPECT_FALSE(std::holds_alternative<action::StartAction>(c.action));
}

TEST(M108_Games, AGameWithActionsPlaysCleanAndAsWithout) {
    // The bot ignores the actions, so the fixture's games are the V1 scenario's (the same seed, the same steps).
    GameState without = fixture();
    without.actions.clear();
    for (std::uint64_t seed = 1; seed <= 2; ++seed) {
        wh40k::client::GameSession a = wh40k::client::GameSession::new_game(fixture(), seed);
        wh40k::client::GameSession b = wh40k::client::GameSession::new_game(without, seed);
        const GameRecord ra = play(fixture(), seed, &a);
        const GameRecord rb = play(without, seed, &b);
        EXPECT_TRUE(ra.finished) << "seed " << seed;
        EXPECT_EQ(ra.rejected, 0u) << "seed " << seed;
        EXPECT_EQ(ra.fallbacks, 0u) << "seed " << seed;
        EXPECT_EQ(ra.steps, rb.steps) << "seed " << seed;
        EXPECT_EQ(ra.winner, rb.winner) << "seed " << seed;
        EXPECT_EQ(a.history(), b.history()) << "seed " << seed;
    }
}
