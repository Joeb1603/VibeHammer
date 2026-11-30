// M111 (D-113): the bot's side of transports (18, 24.14). Whatever its keys, a bot answers every new decision: its
// embarked units disembark at their first chance (after its units on the battlefield have moved; never by a Combat
// Disembark), a disembark set-up takes the engine's proposal, an emergency disembark the engine's plan, a Tactical
// Disembark's move is a Normal move, and no unit embarks; `ride` keeps a unit aboard while its transport is far from the
// enemy and embarks one far from the enemy. Games with transports play clean, and the embarked units change the state hash.

#include <gtest/gtest.h>

#include <cstdint>
#include <variant>
#include <vector>

#include "arena.hpp"
#include "bot.hpp"
#include "core/data/scenario_loader.hpp"
#include "core/engine/engine.hpp"
#include "core/state/transports.hpp"
#include "normal/transports.hpp"
#include "session.hpp"
#include "state_hash.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::ai;

namespace {

GameState fixture(const char* file = "tests/data/scenarios/m111_transports_44x30.json") {
    return load_scenario(wh40k::test::repo_root() / file, wh40k::test::repo_root());
}

constexpr UnitId kTransport{1};
constexpr UnitId kPassengers{2};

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

bool move_units_of(const GameState& gs, Side side) {
    return gs.flow.battle_round == 1 && gs.flow.stage == Stage::MoveUnits && gs.pending && gs.pending->side == side &&
           std::holds_alternative<decision::MoveUnits>(gs.pending->kind);
}

}  // namespace

TEST(M111_Bots, TheEmbarkedUnitDisembarksAndTheGamesPlayClean) {
    for (const char* file : {"tests/data/scenarios/m111_transports_44x30.json", "tests/data/scenarios/m111_ride_44x60.json"}) {
        for (std::uint64_t seed = 1; seed <= 2; ++seed) {
            wh40k::client::GameSession s = wh40k::client::GameSession::new_game(fixture(file), seed);
            const GameRecord r = play(fixture(file), seed, BotConfig{}, &s);
            EXPECT_TRUE(r.finished) << file << " seed " << seed;
            EXPECT_EQ(r.rejected, 0u) << file << " seed " << seed;
            EXPECT_EQ(r.fallbacks, 0u) << file << " seed " << seed;
            EXPECT_EQ(count_events<event::UnitDisembarked>(s), 1u) << file << " seed " << seed;
            EXPECT_EQ(count_events<event::UnitEmbarked>(s), 0u) << file << " seed " << seed;
        }
    }
}

TEST(M111_Bots, TheBattlefieldUnitsMoveFirst_ThenTheEmbarkedUnitDisembarks) {
    GameState gs = fixture();
    (void)start_game(gs);
    wh40k::test::play_neutral_until(gs, [](const GameState& s) { return move_units_of(s, Side::A); });
    ASSERT_TRUE(move_units_of(gs, Side::A));
    Bot bot;
    // The units on the battlefield are answered first.
    for (int i = 0; i < 40 && gs.pending; ++i) {
        const BotChoice c = bot.decide(gs, Side::A);
        ASSERT_FALSE(c.stopped);
        if (const auto* d = std::get_if<action::StartDisembark>(&c.action)) {
            EXPECT_EQ(d->unit, kPassengers);
            EXPECT_NE(d->mode, DisembarkMode::Combat);
            for (const Unit& u : gs.units) {
                if (u.side == Side::A) EXPECT_TRUE(u.phase_flags.selected_to_move) << u.id.v;
            }
            break;
        }
        ASSERT_TRUE(validate_action(gs, Side::A, c.action).ok()) << c.reason;
        ScriptedDice dice(std::vector<int>(64, 3));
        (void)apply_action(gs, Side::A, c.action, dice);
    }
    ASSERT_TRUE(std::holds_alternative<decision::MoveUnits>(gs.pending->kind));
    const BotChoice c = bot.decide(gs, Side::A);
    ASSERT_TRUE(std::holds_alternative<action::StartDisembark>(c.action)) << c.reason;
    (void)apply_action(gs, Side::A, c.action);
    // The set-up: the engine's proposal.
    const BotChoice set_up = bot.decide(gs, Side::A);
    ASSERT_TRUE(std::holds_alternative<action::DeployUnit>(set_up.action)) << set_up.reason;
    EXPECT_FALSE(std::get<action::DeployUnit>(set_up.action).models.empty());
    EXPECT_TRUE(validate_action(gs, Side::A, set_up.action).ok());
}

TEST(M111_Bots, TheAnswersOfTheNewDecisions) {
    const std::vector<GameAction> embark{action::DeclineEmbark{UnitId{3}}, action::Embark{UnitId{3}, kTransport}};
    const GameState gs = fixture();
    const auto declined = normal::decide_embark(gs, embark, normal::MoveWeights{});
    ASSERT_TRUE(declined);
    EXPECT_TRUE(std::holds_alternative<action::DeclineEmbark>(declined->action));
    const std::vector<GameAction> none{action::DeployUnit{kPassengers, {}}, action::CancelDisembark{kPassengers}};
    const auto cancel = normal::decide_disembark_set_up(gs, none);
    ASSERT_TRUE(cancel);
    EXPECT_TRUE(std::holds_alternative<action::CancelDisembark>(cancel->action));
    const auto destroyed = normal::decide_disembark_set_up(gs, {action::CannotSetUp{kPassengers}});
    ASSERT_TRUE(destroyed);
    EXPECT_TRUE(std::holds_alternative<action::CannotSetUp>(destroyed->action));
    const auto move = normal::decide_disembarked_move({action::StartMove{kPassengers, MoveType::Normal, std::nullopt},
                                                       action::StartMove{kPassengers, MoveType::Advance, std::nullopt}});
    ASSERT_TRUE(move);
    EXPECT_EQ(std::get<action::StartMove>(move->action).move_type, MoveType::Normal);
}

TEST(M111_Weights, RideAndItsDefault) {
    EXPECT_EQ(normal::MoveWeights{}.ride, 0.0);  // D-113 part 12
    BotConfig ride;
    ride.move.ride = 1.0;
    // Far from every enemy unit (the fixture's 30"): it stays embarked.
    GameState gs = fixture();
    (void)start_game(gs);
    wh40k::test::play_neutral_until(gs, [](const GameState& s) { return move_units_of(s, Side::A); });
    std::vector<GameAction> aboard;
    for (const GameAction& a : legal_actions(gs, Side::A)) {
        if (const auto* m = std::get_if<action::StartMove>(&a); m != nullptr && m->unit == kPassengers) aboard.push_back(a);
        if (const auto* d = std::get_if<action::StartDisembark>(&a); d != nullptr && d->unit == kPassengers) aboard.push_back(a);
    }
    const auto stay = normal::decide_disembark(gs, aboard, ride.move);
    ASSERT_TRUE(stay);
    EXPECT_TRUE(std::holds_alternative<action::StartMove>(stay->action)) << stay->reason;
    const auto out = normal::decide_disembark(gs, aboard, normal::MoveWeights{});
    ASSERT_TRUE(out);
    EXPECT_TRUE(std::holds_alternative<action::StartDisembark>(out->action)) << out->reason;
    // Games with it on play clean.
    for (std::uint64_t seed = 1; seed <= 2; ++seed) {
        const GameRecord r = play(fixture("tests/data/scenarios/m111_ride_44x60.json"), seed, ride);
        EXPECT_TRUE(r.finished) << "seed " << seed;
        EXPECT_EQ(r.rejected, 0u) << "seed " << seed;
        EXPECT_EQ(r.fallbacks, 0u) << "seed " << seed;
    }
}

TEST(M111_StateHash, TheEmbarkedUnitsAreHashed) {
    const GameState gs = fixture();
    GameState none = gs;
    none.embarked.clear();
    EXPECT_NE(state_hash(gs), state_hash(none));
    GameState moved = gs;
    moved.embarked.front().unit.phase_flags.selected_to_move = true;
    EXPECT_NE(state_hash(gs), state_hash(moved));
    GameState flagged = gs;
    flagged.units.front().turn_flags.cannot_charge = true;
    EXPECT_NE(state_hash(gs), state_hash(flagged));
}
