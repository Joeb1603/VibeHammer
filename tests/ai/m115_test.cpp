// M115 (D-117): the bot's side of 24.35 Super-Heavy Walker: it never gains MOBILE (decide_gain_mobile, and its move
// planner's answer), it plays the M115 fixture clean with its walker moving, and the new fields are in the state hash.

#include <gtest/gtest.h>

#include <cstdint>
#include <variant>
#include <vector>

#include "arena.hpp"
#include "bot.hpp"
#include "core/data/scenario_loader.hpp"
#include "core/engine/engine.hpp"
#include "normal/flying.hpp"
#include "session.hpp"
#include "state_hash.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::ai;

namespace {

GameState fixture() {
    return load_scenario(wh40k::test::repo_root() / "tests/data/scenarios/m115_walker_44x30.json",
                         wh40k::test::repo_root());
}

}  // namespace

TEST(M115_Answers, TheBotNeverGainsMobile) {
    GameState gs = fixture();
    start_game(gs);
    ASSERT_TRUE(gs.pending && std::holds_alternative<decision::MoveUnits>(gs.pending->kind));
    (void)apply_action(gs, Side::A, action::StartMove{UnitId{1}, MoveType::Normal, std::nullopt});
    ASSERT_TRUE(gs.pending && std::holds_alternative<decision::GainMobile>(gs.pending->kind));
    const auto pick = normal::decide_gain_mobile(gs, legal_actions(gs, Side::A));
    ASSERT_TRUE(pick.has_value());
    EXPECT_EQ(pick->action, (GameAction{action::GainMobile{UnitId{1}, false}}));
}

TEST(M115_Games, TheFixturePlaysCleanAndTheWalkerMoves) {
    BotConfig bot;
    for (std::uint64_t seed = 1; seed <= 3; ++seed) {
        wh40k::client::GameSession s = wh40k::client::GameSession::new_game(
            fixture(), seed, {true, true}, {!bot.plays_stratagems(), !bot.plays_stratagems()});
        const GameRecord r = play_bot_session(s, bot, bot);
        EXPECT_TRUE(r.finished) << "seed " << seed;
        EXPECT_EQ(r.rejected, 0u) << "seed " << seed;
        EXPECT_EQ(r.reverted, 0u) << "seed " << seed;
        EXPECT_EQ(r.fallbacks, 0u) << "seed " << seed;
        std::size_t declared = 0;
        for (const wh40k::client::LogEntry& e : s.log()) {
            for (const GameEvent& ev : e.events) {
                if (const auto* d = std::get_if<event::MobileDeclared>(&ev)) {
                    EXPECT_FALSE(d->gain);
                    ++declared;
                }
            }
        }
        EXPECT_GE(declared, 1u) << "seed " << seed;  // the walker made a normal, advance or fall-back move
    }
}

TEST(M115_StateHash, TheNewFieldsAreHashedOnlyWhenSet) {
    GameState gs = fixture();
    start_game(gs);
    (void)apply_action(gs, Side::A, action::StartMove{UnitId{1}, MoveType::Normal, std::nullopt});
    GameState declared = gs;
    declared.flow.move->mobile = true;
    EXPECT_NE(state_hash(gs), state_hash(declared));
    GameState rolled = gs;
    rolled.flow.mobile_roll = UnitId{1};
    EXPECT_NE(state_hash(gs), state_hash(rolled));
}
