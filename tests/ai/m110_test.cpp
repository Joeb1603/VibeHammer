// M110 (D-112): the bot's side of strategic reserves (20, 24.09, 15.07). Whatever its keys, a bot brings its units in
// reserves in (its Move Units step from battle round 2, after its units on the battlefield, at the best of its candidate
// set-ups); `reserves` places its Deep Strike units in reserves before a custom battle, `rapid_ingress` plays 15.07.
// Games with reserves play clean, and the units in reserves change the state hash.

#include <gtest/gtest.h>

#include <cstdint>
#include <variant>
#include <vector>

#include "analysis/odds.hpp"
#include "arena.hpp"
#include "attach_plan.hpp"
#include "bot.hpp"
#include "core/data/army_list.hpp"
#include "core/data/scenario_loader.hpp"
#include "core/engine/engine.hpp"
#include "core/state/reserves.hpp"
#include "normal/reserves.hpp"
#include "session.hpp"
#include "state_hash.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::ai;

namespace {

const std::vector<Faction>& factions() {
    static const std::vector<Faction> f = load_factions(wh40k::test::repo_root());
    return f;
}

const Faction& faction(const char* id) { return *find_faction(factions(), id); }

DatasheetResolver resolver() { return caching_datasheet_resolver(wh40k::test::repo_root()); }

ArmyList stock(const char* file) { return load_army(wh40k::test::repo_root() / file); }

GameState fixture() {
    return load_scenario(wh40k::test::repo_root() / "tests/data/scenarios/m110_reserves_44x30.json",
                         wh40k::test::repo_root());
}

GameRecord play(const GameState& scenario, std::uint64_t seed, const BotConfig& bot,
                wh40k::client::GameSession* out = nullptr) {
    wh40k::client::GameSession session = wh40k::client::GameSession::new_game(
        scenario, seed, {true, true}, {!bot.plays_stratagems(), !bot.plays_stratagems()});
    const GameRecord record = play_bot_session(session, bot, bot);
    if (out != nullptr) *out = session;
    return record;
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

TEST(M110_Bots, EveryUnitInReservesArrivesAndTheGamesPlayClean) {
    for (std::uint64_t seed = 1; seed <= 2; ++seed) {
        wh40k::client::GameSession s = wh40k::client::GameSession::new_game(fixture(), seed);
        const GameRecord r = play(fixture(), seed, BotConfig{}, &s);
        EXPECT_TRUE(r.finished) << "seed " << seed;
        EXPECT_EQ(r.rejected, 0u) << "seed " << seed;
        EXPECT_EQ(r.fallbacks, 0u) << "seed " << seed;
        EXPECT_EQ(count_events<event::ReservesDestroyed>(s), 0u) << "seed " << seed;
        EXPECT_EQ(count_events<event::UnitArrived>(s), 3u) << "seed " << seed;
    }
}

TEST(M110_Bots, TheArrivalIsALegalSetUpAfterTheUnitsOnTheBattlefield) {
    GameState gs = fixture();
    (void)start_game(gs);
    wh40k::test::play_neutral_until(gs, [](const GameState& s) {
        return s.flow.battle_round == 2 && s.flow.stage == Stage::MoveUnits && s.pending && s.pending->side == Side::A;
    });
    ASSERT_EQ(gs.flow.battle_round, 2);
    Bot bot;
    // The Intercessors on the battlefield move first.
    BotChoice first = bot.decide(gs, Side::A);
    ASSERT_FALSE(first.stopped);
    const auto* m = std::get_if<action::StartMove>(&first.action);
    ASSERT_NE(m, nullptr) << first.reason;
    EXPECT_EQ(m->unit, UnitId{1});
    (void)apply_action(gs, Side::A, action::StartMove{UnitId{1}, MoveType::RemainStationary, std::nullopt});
    // Then the lowest-id unit in reserves arrives, at a legal spot.
    const BotChoice next = bot.decide(gs, Side::A);
    ASSERT_FALSE(next.stopped);
    const auto* d = std::get_if<action::DeployUnit>(&next.action);
    ASSERT_NE(d, nullptr) << next.reason;
    EXPECT_EQ(d->unit, UnitId{2});
    EXPECT_TRUE(validate_action(gs, Side::A, next.action).ok());
    analysis::OddsCache cache;
    const auto pick = normal::best_arrival(cache, gs, UnitId{3}, 1, normal::MoveWeights{});
    ASSERT_TRUE(pick);
    EXPECT_TRUE(validate_action(gs, Side::A, pick->action).ok());
}

TEST(M110_Muster, TheReservesKeyPlacesTheDeepStrikeUnitsWithinTheLimit) {
    const ArmyList csm = stock("data/armies/chaos_space_marines_incursion.json");
    const ArmyList placed = place_reserves(csm, faction("chaos_space_marines"), resolver());
    for (std::size_t i = 0; i < placed.units.size(); ++i) {
        EXPECT_EQ(placed.units[i].reserves, i == 2) << i;  // the Chaos Terminator Squad only
    }
    EXPECT_TRUE(army_problems(placed, faction("chaos_space_marines"), resolver()).empty());
    // After the Muster step's attachments (the Chaos Lord leads Legionaries): the same.
    const ArmyList both = place_reserves(attach_leaders(csm, faction("chaos_space_marines"), resolver()),
                                         faction("chaos_space_marines"), resolver());
    EXPECT_TRUE(both.units[2].reserves);
    EXPECT_FALSE(both.units[0].reserves);
    // No Deep Strike unit: nothing changes.
    const ArmyList nids = stock("data/armies/tyranids_incursion.json");
    EXPECT_EQ(place_reserves(nids, faction("tyranids"), resolver()), nids);
    // The arena's custom battle with the key on for Side A.
    const ArmySource source = load_army_source(wh40k::test::repo_root());
    const GameState off = custom_battle_state(source, csm, nids, Side::A);
    EXPECT_TRUE(off.reserves.empty());
    const GameState on = custom_battle_state(source, csm, nids, Side::A, DeploymentMode::Auto, {false, false}, {true, false});
    ASSERT_EQ(on.reserves.size(), 1u);
    EXPECT_EQ(on.reserves.front().name, "Chaos Terminator Squad");
}

TEST(M110_Weights, TheKeysAndTheirDefaults) {
    EXPECT_EQ(normal::MoveWeights{}.reserves, 0.0);       // D-112 part 10: not measured better
    EXPECT_EQ(normal::MoveWeights{}.rapid_ingress, 0.0);  // D-112 part 10
    BotConfig bot;
    EXPECT_FALSE(bot.places_reserves());
    EXPECT_FALSE(bot.plays(Stratagem::RapidIngress));
    bot.move.rapid_ingress = 1.0;
    bot.move.reserves = 1.0;
    EXPECT_TRUE(bot.places_reserves());
    EXPECT_TRUE(bot.plays(Stratagem::RapidIngress));
}

TEST(M110_Games, RapidIngressAndTheReservesKeyPlayClean) {
    BotConfig on;
    on.move.rapid_ingress = 1.0;
    for (std::uint64_t seed = 1; seed <= 2; ++seed) {
        wh40k::client::GameSession s = wh40k::client::GameSession::new_game(fixture(), seed);
        const GameRecord r = play(fixture(), seed, on, &s);
        EXPECT_TRUE(r.finished) << "seed " << seed;
        EXPECT_EQ(r.rejected, 0u) << "seed " << seed;
        EXPECT_EQ(r.fallbacks, 0u) << "seed " << seed;
        EXPECT_EQ(count_events<event::ReservesDestroyed>(s), 0u) << "seed " << seed;
    }
    // A custom battle with the Terminators in reserves, both bots at the defaults.
    const ArmySource source = load_army_source(wh40k::test::repo_root());
    const GameState battle = custom_battle_state(source, stock("data/armies/chaos_space_marines_incursion.json"),
                                                 stock("data/armies/tyranids_incursion.json"), Side::A,
                                                 DeploymentMode::Auto, {true, true}, {true, false});
    const GameRecord r = play(battle, 3, BotConfig{});
    EXPECT_TRUE(r.finished);
    EXPECT_EQ(r.rejected, 0u);
    EXPECT_EQ(r.fallbacks, 0u);
}

TEST(M110_StateHash, TheUnitsInReservesAreHashed) {
    const GameState gs = fixture();
    GameState none = gs;
    none.reserves.clear();
    EXPECT_NE(state_hash(gs), state_hash(none));
    GameState moved = gs;
    moved.reserves.front().phase_flags.selected_to_move = true;
    EXPECT_NE(state_hash(gs), state_hash(moved));
}
