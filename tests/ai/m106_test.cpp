// M106 (D-108): the bot's side of 24.31 Scouts / 24.32 Scout Move and 24.20 Infiltrators. With `scout` 0 it skips every
// scout move, the lowest unit id first; with it on (the default, measured) it plans each scout move with its Normal-move
// planner and makes one that stands, when its side takes the first turn. With `infiltrate` on an Infiltrators unit that isn't a long-range shooter
// is placed past its zone. Games with them play clean.

#include <gtest/gtest.h>

#include <cstdint>
#include <variant>
#include <vector>

#include "arena.hpp"
#include "bot.hpp"
#include "core/data/datasheet.hpp"
#include "core/data/scenario_loader.hpp"
#include "core/engine/engine.hpp"
#include "core/state/deployment.hpp"
#include "core/state/pre_battle.hpp"
#include "deploy_policy.hpp"
#include "session.hpp"
#include "state_hash.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::ai;
using wh40k::test::in;

namespace {

BotConfig scouting(double scout, double infiltrate = 0.0) {
    BotConfig c{};
    c.move.scout = scout;
    c.move.infiltrate = infiltrate;
    return c;
}

GameRecord play(const GameState& scenario, std::uint64_t seed, const BotConfig& bot,
                wh40k::client::GameSession* out = nullptr) {
    wh40k::client::GameSession session = wh40k::client::GameSession::new_game(
        scenario, seed, {true, true}, {!bot.plays_stratagems(), !bot.plays_stratagems()});
    const GameRecord record = play_bot_session(session, bot, bot);
    if (out != nullptr) *out = session;
    return record;
}

// The V1 armies set up by hand on V1's battlefield (Side A first), the Termagants with these abilities.
GameState v1_by_hand(const std::vector<std::string>& gant_abilities) {
    nlohmann::json s = read_json_file(wh40k::test::repo_root() / "data/scenarios/v1_skirmish.json");
    s["deployment"] = "alternating";
    for (auto& [name, side] : s["sides"].items()) {
        (void)name;
        for (auto& u : side["units"]) u.erase("formation");
    }
    GameState gs = build_game_state(s, [](const std::string& f) { return load_datasheet(wh40k::test::repo_root() / f); });
    for (Unit& u : gs.undeployed) {
        if (u.side == Side::B) {
            for (const std::string& a : gant_abilities) u.abilities.push_back(make_ability_text(a, "stand-in (M106)"));
        }
    }
    return gs;
}

}  // namespace

TEST(M106_Bots, AtZeroTheBotSkipsEveryScoutMoveTheLowestIdFirst) {
    GameState gs = wh40k::test::load_rosters_scenario();
    (void)start_game_paced(gs);
    ASSERT_EQ(gs.flow.stage, Stage::PreBattle);  // the Genestealers' Scouts 8"
    ASSERT_GE(gs.flow.pre_battle->units.size(), 2u);
    Bot bot(scouting(0.0));
    const BotChoice c = bot.decide(gs, gs.pending->side);
    ASSERT_FALSE(c.stopped);
    EXPECT_EQ(c.action, GameAction{action::SkipScoutMove{gs.flow.pre_battle->units.front()}});
    EXPECT_NE(c.reason.find("no scout move"), std::string::npos) << c.reason;
    EXPECT_EQ(bot.fallbacks(), 0u);
}

TEST(M106_Bots, WithTheKeyOnTheBotMakesScoutMovesThatStand) {
    GameState gs = wh40k::test::load_rosters_scenario();
    gs.first_turn = Side::B;  // the Tyranids take the first turn (going second, the bot makes none: below)
    wh40k::client::GameSession session(gs);
    Bot bot(scouting(1.0));
    std::size_t moved = 0;
    while (session.state().flow.stage == Stage::PreBattle) {
        const Side side = session.pending()->side;
        const BotChoice c = bot.decide(session.state(), side);
        ASSERT_FALSE(c.stopped) << c.reason;
        const std::size_t before = session.log().size();
        ASSERT_TRUE(session.submit(c.action).ok()) << c.reason;
        for (std::size_t i = before; i < session.log().size(); ++i) {
            for (const GameEvent& e : session.log()[i].events) {
                EXPECT_FALSE(std::holds_alternative<event::UnitMoveReverted>(e)) << c.reason;
                if (const auto* m = std::get_if<event::UnitMoveCommitted>(&e)) moved += m->move_type == MoveType::Scout;
            }
        }
    }
    EXPECT_EQ(bot.fallbacks(), 0u);
    EXPECT_GE(moved, 1u);  // the Genestealers, 36" from the enemy, go forward
    EXPECT_EQ(session.state().flow.battle_round, 1);
    for (const Unit& u : session.state().units) {
        if (u.name != "Genestealers") continue;
        EXPECT_TRUE(scout_move_end_problems(session.state(), u).empty());
    }
}

TEST(M106_Bots, GoingSecondTheBotMakesNoScoutMove) {
    // D-108: measured, scouting while the enemy takes the first turn lost games; the bot skips, the lowest id first.
    GameState gs = wh40k::test::load_rosters_scenario();
    ASSERT_EQ(gs.first_turn, Side::A);
    (void)start_game_paced(gs);
    ASSERT_EQ(gs.pending->side, Side::B);
    Bot bot(scouting(1.0));
    const BotChoice c = bot.decide(gs, Side::B);
    ASSERT_FALSE(c.stopped);
    EXPECT_EQ(c.action, GameAction{action::SkipScoutMove{gs.flow.pre_battle->units.front()}});
    EXPECT_NE(c.reason.find("the enemy takes the first turn"), std::string::npos) << c.reason;
}

TEST(M106_Bots, TheInfiltrateKeyPlacesAnInfiltratorsUnitPastItsZone) {
    for (const double infiltrate : {0.0, 1.0}) {
        GameState gs = v1_by_hand({"Infiltrators"});
        (void)start_game(gs);
        ASSERT_EQ(gs.pending->side, Side::B);  // the Termagants set up first (D-081)
        Bot bot(scouting(0.0, infiltrate));
        const BotChoice c = bot.decide(gs, Side::B);
        ASSERT_FALSE(c.stopped);
        const auto* d = std::get_if<action::DeployUnit>(&c.action);
        ASSERT_NE(d, nullptr) << c.reason;
        EXPECT_TRUE(set_up_problems(gs, Side::B, *d).empty());
        float lowest = in(24.0f);
        for (const ModelPlacement& p : d->models) lowest = std::min(lowest, p.position.y);
        if (infiltrate > 0.0) {
            EXPECT_LT(lowest, in(18.0f)) << c.reason;  // past the north zone's front line
            EXPECT_NE(c.reason.find("Infiltrators"), std::string::npos) << c.reason;
        } else {
            EXPECT_GE(lowest, in(18.0f)) << c.reason;  // M77's heuristic: in its zone
        }
    }
}

TEST(M106_Games, GamesWithScoutsAndInfiltratorsPlayClean) {
    // The rosters (the Genestealers' Scouts 8") with the scout key on and off, and the V1 armies by hand with the
    // Termagants given Infiltrators and Scouts 6" with both keys on: no rejected action, no reverted move, no fallback,
    // every game finished.
    const GameState rosters = wh40k::test::load_rosters_scenario();
    const GameState v1 = v1_by_hand({"Infiltrators", "Scouts 6\""});
    for (std::uint64_t seed = 1; seed <= 2; ++seed) {
        for (const BotConfig& bot : {scouting(0.0), scouting(1.0)}) {
            const GameRecord r = play(rosters, seed, bot);
            EXPECT_TRUE(r.finished) << "seed " << seed;
            EXPECT_EQ(r.rejected, 0u) << "seed " << seed;
            EXPECT_EQ(r.reverted, 0u) << "seed " << seed;
            EXPECT_EQ(r.fallbacks, 0u) << "seed " << seed;
        }
        const GameRecord r = play(v1, seed, scouting(1.0, 1.0));
        EXPECT_TRUE(r.finished) << "seed " << seed;
        EXPECT_EQ(r.rejected, 0u) << "seed " << seed;
        EXPECT_EQ(r.reverted, 0u) << "seed " << seed;
        EXPECT_EQ(r.fallbacks, 0u) << "seed " << seed;
    }
}

TEST(M106_StateHash, TheStepIsHashedOnlyWhileItRuns) {
    // D-108: the step's state (the units still to resolve, each side's count) is hashed behind a tag while it runs, so
    // the bots' seeds and plan memo tell its decisions apart; every other state hashes as before (M74_StateHash).
    GameState gs = wh40k::test::load_rosters_scenario();
    (void)start_game(gs);
    ASSERT_TRUE(gs.flow.pre_battle.has_value());
    GameState other = gs;
    other.flow.pre_battle->resolved[1] = 1;
    EXPECT_NE(state_hash(gs), state_hash(other));
    GameState fewer = gs;
    fewer.flow.pre_battle->units.pop_back();
    EXPECT_NE(state_hash(gs), state_hash(fewer));
}
