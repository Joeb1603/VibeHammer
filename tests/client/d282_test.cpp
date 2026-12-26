// D-282 (the playtest of 2026-12-26, part 3): "Not again this phase" on a reaction window that follows no roll, and the
// step's name in the rules' case.

#include <gtest/gtest.h>

#include <variant>

#include "army_builder.hpp"
#include "auto_actions.hpp"
#include "move_plan.hpp"
#include "core/engine/engine.hpp"
#include "phase_track.hpp"
#include "session.hpp"
#include "session_fixtures.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::client;

namespace {

// Side B's Fire Overwatch window at the end of Side A's Movement phase (as M96's fixture): a moment that comes once.
GameSession at_fire_overwatch_window() {
    GameSession s(wh40k::test::load_v1_scenario(), {true, true}, {false, false});
    EXPECT_TRUE(s.submit(action::StartMove{s.state().units[0].id, MoveType::RemainStationary, std::nullopt}).ok());
    EXPECT_TRUE(window_pending(s.state()));
    return s;
}

// Side B's Counteroffensive window just after the Intercessors have fought (as M96's fixture): a moment that can come
// again in the phase.
GameSession at_counteroffensive_window() {
    GameState gs = wh40k::test::after_successful_charge();
    gs.command_points[1] = 2;
    gs.pending = compute_decision(gs);
    GameSession s(gs, {true, true}, {false, false});
    EXPECT_TRUE(s.submit(action::EndChargeStep{}).ok());
    while (s.state().flow.stage == Stage::PileIn) EXPECT_TRUE(s.submit(action::EndPileIns{}).ok());
    const UnitId marines = s.state().units[0].id;
    EXPECT_TRUE(s.submit(action::SelectToFight{marines, FightType::Normal}).ok());
    EXPECT_TRUE(s.submit(wh40k::test::first_melee_options(s.state(), marines)).ok());
    for (int guard = 0; guard < 40 && s.pending(); ++guard) {
        if (window_pending(s.state()) && s.state().pending->side == Side::B &&
            std::get<decision::UseStratagems>(s.state().pending->kind).timing == WindowTiming::AfterAttacks) {
            break;
        }
        EXPECT_TRUE(s.submit(wh40k::test::neutral_action(s.state())).ok());
    }
    EXPECT_TRUE(window_pending(s.state()));
    return s;
}

}  // namespace

TEST(D282_QuietWindows, TheSameOfferIsDeclinedForTheRestOfThePhase) {
    const GameSession s = at_counteroffensive_window();
    const std::vector<GameAction> legal = s.legal_offered();
    const std::optional<QuietWindows> quiet = quiet_windows_for(s.state(), legal);
    ASSERT_TRUE(quiet.has_value());
    EXPECT_EQ(quiet->side, Side::B);
    EXPECT_FALSE(quiet->offers.empty());
    const std::optional<GameAction> decline = quiet_window_decline(s.state(), legal, *quiet);
    ASSERT_TRUE(decline.has_value());
    EXPECT_TRUE(std::holds_alternative<action::DeclineStratagems>(*decline));

    AutoSettings settings;
    settings.quiet = {QuietWindows{}, *quiet};  // another moment's first: a second "Not again" keeps the first
    EXPECT_TRUE(next_auto_action(s.state(), legal, settings).has_value());
    settings.bot_controlled[1] = true;  // a bot answers its own windows
    EXPECT_FALSE(next_auto_action(s.state(), legal, settings).has_value());
}

TEST(D282_QuietWindows, AnotherMomentOrANewOfferStillAsks) {
    const GameSession s = at_counteroffensive_window();
    const std::vector<GameAction> legal = s.legal_offered();
    const QuietWindows quiet = quiet_windows_for(s.state(), legal).value();

    QuietWindows later = quiet;
    later.round += 1;  // the next battle round's phase
    EXPECT_FALSE(quiet_window_decline(s.state(), legal, later).has_value());
    QuietWindows other_phase = quiet;
    other_phase.phase = Phase::Shooting;
    EXPECT_FALSE(quiet_window_decline(s.state(), legal, other_phase).has_value());
    QuietWindows fewer = quiet;
    fewer.offers.clear();  // this window offers something the quieted one didn't
    EXPECT_FALSE(quiet_window_decline(s.state(), legal, fewer).has_value());
    QuietWindows other_side = quiet;
    other_side.side = Side::A;
    EXPECT_FALSE(quiet_window_decline(s.state(), legal, other_side).has_value());
}

TEST(D282_QuietWindows, AMomentThatComesOnceStillAsks) {
    const GameSession s = at_fire_overwatch_window();  // the end of the opponent's Movement phase
    EXPECT_FALSE(quiet_windows_for(s.state(), s.legal_offered()).has_value());
    GameSession none(wh40k::test::load_v1_scenario(), {false, false}, {false, false});
    EXPECT_FALSE(quiet_windows_for(none.state(), none.legal_offered()).has_value());  // no window at all
}

TEST(D282_StepNames, OfIsLowerCase) {
    GameState gs = wh40k::test::load_v1_scenario();
    gs.flow.stage = Stage::StartOfBattleRound;
    EXPECT_EQ(phase_track(gs).step.rfind("Start of Battle Round", 0), 0u) << phase_track(gs).step;
}

TEST(D282_Builder, LoadingAStrikeForceRosterSetsTheBattleSize) {
    // 25.03: a roster is built for one battle size. Loading the Strike Force stock roster into a builder at Incursion
    // moves the builder (both lists) to Strike Force, so the list isn't over a 1000-point limit; the other side's stock
    // roster follows to its Strike Force list.
    ArmyBuilder b(wh40k::test::repo_root(), true);
    ASSERT_EQ(b.battle_size(), BattleSize::Incursion);
    const Side csm = b.list(Side::A).faction == "chaos_space_marines" ? Side::A : Side::B;
    EXPECT_FALSE(b.load(csm, "data/armies/chaos_space_marines_strike_force.json").has_value());
    EXPECT_EQ(b.battle_size(), BattleSize::StrikeForce);
    for (const Side side : {Side::A, Side::B}) {
        EXPECT_EQ(b.list(side).battle_size, BattleSize::StrikeForce);
        EXPECT_TRUE(b.problems(side).empty()) << b.list(side).name;
    }
    EXPECT_FALSE(b.start_problem().has_value()) << b.start_problem().value_or("");
}

TEST(D282_MoveLimit, TheActionPanelSaysHowFarAMoveCanGo) {
    // The V1 Intercessors (M 6") make a Normal move: each model can move up to 6".
    GameSession session(wh40k::test::load_v1_scenario());
    EXPECT_EQ(move_limit_text(session.state()), "");  // no move in progress
    ASSERT_TRUE(session.submit(action::StartMove{session.state().units[0].id, MoveType::Normal, std::nullopt}).ok());
    EXPECT_EQ(move_limit_text(session.state()), "Each model can move up to 6\".");
}
