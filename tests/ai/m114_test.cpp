// M114 (D-116): the bot's side of 23 Aircraft: its Muster step places AIRCRAFT units in strategic reserves (rules
// knowledge, no key), it plays the M114 fixture clean (its fighters arrive by ingress moves and go back to strategic
// reserves at the end of the opponent's turn), its move geometry passes AIRCRAFT models, and `repositioned` is in the
// state hash.

#include <gtest/gtest.h>

#include <cstdint>
#include <variant>
#include <vector>

#include "arena.hpp"
#include "attach_plan.hpp"
#include "bot.hpp"
#include "core/data/datasheet.hpp"
#include "core/data/scenario_loader.hpp"
#include "core/engine/engine.hpp"
#include "session.hpp"
#include "state_hash.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::ai;

namespace {

GameState fixture() {
    return load_scenario(wh40k::test::repo_root() / "tests/data/scenarios/m114_aircraft_44x30.json",
                         wh40k::test::repo_root());
}

DatasheetResolver resolver() {
    return [](const std::string& f) { return load_datasheet(wh40k::test::repo_root() / f); };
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

TEST(M114_Muster, AircraftUnitsGoIntoStrategicReserves) {
    ArmyList list;
    list.name = "Aircraft";
    ArmyUnit fighter;
    fighter.unit_file = "tests/data/units/m114_stand_in_aircraft.json";
    fighter.models = {ArmyModelGroup{"Stand-in Fighter", 1, {}}};
    ArmyUnit marines;
    marines.unit_file = "data/units/imperium_space_marines/intercessor_squad.json";
    list.units = {marines, fighter};
    const ArmyList placed = place_aircraft(list, resolver());
    EXPECT_FALSE(placed.units[0].reserves);
    EXPECT_TRUE(placed.units[1].reserves);
    // A list with no AIRCRAFT unit is returned as it is.
    ArmyList none = list;
    none.units.pop_back();
    EXPECT_EQ(place_aircraft(none, resolver()), none);
}

TEST(M114_Games, TheFixturePlaysCleanAndTheFightersComeAndGo) {
    BotConfig bot;
    for (std::uint64_t seed = 1; seed <= 3; ++seed) {
        wh40k::client::GameSession s = wh40k::client::GameSession::new_game(
            fixture(), seed, {true, true}, {!bot.plays_stratagems(), !bot.plays_stratagems()});
        const GameRecord r = play_bot_session(s, bot, bot);
        EXPECT_TRUE(r.finished) << "seed " << seed;
        EXPECT_EQ(r.rejected, 0u) << "seed " << seed;
        EXPECT_EQ(r.reverted, 0u) << "seed " << seed;
        EXPECT_EQ(r.fallbacks, 0u) << "seed " << seed;
        // The bot never waits in reserves (D-112): its fighters arrive in battle round 2 and go back at the end of the
        // opponent's turn (23.02), unless destroyed first.
        EXPECT_GE(count_events<event::UnitArrived>(s), 2u) << "seed " << seed;
        EXPECT_GE(count_events<event::AircraftPlacedInReserves>(s), 1u) << "seed " << seed;
    }
}

TEST(M114_StateHash, RepositionedIsHashedOnlyWhenSet) {
    const GameState gs = fixture();
    GameState repositioned = gs;
    repositioned.reserves.front().repositioned = true;
    EXPECT_NE(state_hash(gs), state_hash(repositioned));
}
