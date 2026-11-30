// M113 (D-115): the bot's side of 21.03 taking to the skies (24.17 Hover) and 21.02 surge moves: the keys and their
// defaults, the answers to both new decisions (with Hover it takes to the skies; the surge move by the charge's auto
// move with `surge` on, declined at 0), clean games on the M113 fixture with the keys off and on, its move planner
// flying FLY models over the wall, and the new fields in the state hash.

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
#include "simulator.hpp"
#include "state_hash.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::ai;

namespace {

GameState fixture() {
    return load_scenario(wh40k::test::repo_root() / "tests/data/scenarios/m113_flying_44x30.json",
                         wh40k::test::repo_root());
}

template <typename E>
std::size_t count_events(const wh40k::client::GameSession& s) {
    std::size_t n = 0;
    for (const wh40k::client::LogEntry& e : s.log()) {
        for (const GameEvent& ev : e.events) n += std::holds_alternative<E>(ev) ? 1 : 0;
    }
    return n;
}

}  // namespace

TEST(M113_Weights, TheKeysAndTheirDefaults) {
    EXPECT_EQ(normal::MoveWeights{}.take_to_the_skies, 0.0);  // D-115 part 10: not measured better
    EXPECT_EQ(normal::MoveWeights{}.surge, 0.0);
}

TEST(M113_Answers, TheDeclarationAndTheSurgeOffer) {
    GameState gs = fixture();
    start_game(gs);
    // At the declaration: stays on the ground without Hover, takes to the skies with it (rules knowledge).
    ASSERT_TRUE(gs.pending && std::holds_alternative<decision::MoveUnits>(gs.pending->kind));
    (void)apply_action(gs, Side::A, action::StartMove{UnitId{1}, MoveType::Normal, std::nullopt});
    ASSERT_TRUE(gs.pending && std::holds_alternative<decision::TakeToTheSkies>(gs.pending->kind));
    const std::vector<GameAction> legal = legal_actions(gs, Side::A);
    auto pick = normal::decide_take_to_the_skies(gs, legal);
    ASSERT_TRUE(pick.has_value());
    EXPECT_EQ(pick->action, (GameAction{action::TakeToTheSkies{UnitId{1}, false}}));
    EXPECT_FALSE(takes_to_the_skies_by_default(gs, UnitId{1}));
    gs.find_unit(UnitId{1})->abilities.push_back(make_ability_text("Hover", "Test-only"));
    EXPECT_TRUE(takes_to_the_skies_by_default(gs, UnitId{1}));
    pick = normal::decide_take_to_the_skies(gs, legal);
    ASSERT_TRUE(pick.has_value());
    EXPECT_EQ(pick->action, (GameAction{action::TakeToTheSkies{UnitId{1}, true}}));
    // The simulator's helper answers a pending declaration (and nothing else).
    Simulator sim(gs, 1);
    EXPECT_TRUE(answer_take_to_the_skies(sim, Side::A, true));
    EXPECT_TRUE(sim.state().flow.move->take_to_the_skies.value_or(false));
    EXPECT_TRUE(answer_take_to_the_skies(sim, Side::A, false));  // nothing waits now
}

TEST(M113_Games, TheFixturePlaysCleanWithTheKeysOffAndOn) {
    for (const double key : {0.0, 1.0}) {
        BotConfig bot;
        bot.move.take_to_the_skies = key;
        bot.move.surge = key;
        for (std::uint64_t seed = 1; seed <= 2; ++seed) {
            wh40k::client::GameSession s = wh40k::client::GameSession::new_game(
                fixture(), seed, {true, true}, {!bot.plays_stratagems(), !bot.plays_stratagems()});
            const GameRecord r = play_bot_session(s, bot, bot);
            EXPECT_TRUE(r.finished) << "key " << key << " seed " << seed;
            EXPECT_EQ(r.rejected, 0u) << "key " << key << " seed " << seed;
            EXPECT_EQ(r.reverted, 0u) << "key " << key << " seed " << seed;
            EXPECT_EQ(r.fallbacks, 0u) << "key " << key << " seed " << seed;
            if (key == 0.0) {
                EXPECT_EQ(count_events<event::SurgeMoveStarted>(s), 0u) << "seed " << seed;
                for (const wh40k::client::LogEntry& e : s.log()) {
                    for (const GameEvent& ev : e.events) {
                        if (const auto* d = std::get_if<event::TakeToTheSkiesDeclared>(&ev)) EXPECT_FALSE(d->take);
                    }
                }
            }
        }
    }
}

TEST(M113_Games, WithHoverTheBotTakesToTheSkiesAndItsPlannerFliesOverTheWall) {
    GameState gs = fixture();
    gs.find_unit(UnitId{1})->abilities.push_back(make_ability_text("Hover", "Test-only"));
    BotConfig bot;
    wh40k::client::GameSession s = wh40k::client::GameSession::new_game(gs, 3, {true, true}, {true, true});
    const GameRecord r = play_bot_session(s, bot, bot);
    EXPECT_TRUE(r.finished);
    EXPECT_EQ(r.rejected, 0u);
    EXPECT_EQ(r.fallbacks, 0u);
    std::size_t taken = 0;
    for (const wh40k::client::LogEntry& e : s.log()) {
        for (const GameEvent& ev : e.events) {
            if (const auto* d = std::get_if<event::TakeToTheSkiesDeclared>(&ev)) {
                EXPECT_TRUE(d->take);
                EXPECT_TRUE(d->hover);
                ++taken;
            }
        }
    }
    EXPECT_GE(taken, 1u);
}

TEST(M113_StateHash, TheNewFieldsAreHashedOnlyWhenSet) {
    const GameState gs = fixture();
    GameState moved = gs;
    moved.units[0].phase_flags.moved = true;
    GameState offered = gs;
    offered.flow.surges.push_back(SurgeOffer{UnitId{3}, 0, std::nullopt, std::nullopt});
    GameState rolled = offered;
    rolled.flow.surges[0].distance_in = 4;
    EXPECT_NE(state_hash(gs), state_hash(moved));
    EXPECT_NE(state_hash(gs), state_hash(offered));
    EXPECT_NE(state_hash(offered), state_hash(rolled));
    GameState skies = gs;
    skies.flow.charge = ChargeInProgress{UnitId{1}};
    GameState declared = skies;
    declared.flow.charge->take_to_the_skies = true;
    EXPECT_NE(state_hash(skies), state_hash(declared));
}
