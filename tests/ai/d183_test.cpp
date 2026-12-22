// D-183: the bot's fixes of the whole-codebase review (2026-12-22): its odds of a random characteristic a rule subtracts
// from are the engine's, and an error while it decides stops the bot instead of the program.

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "analysis/odds.hpp"
#include "bot.hpp"
#include "bot_driver.hpp"
#include "core/engine/engine.hpp"
#include "core/model/dice_expr.hpp"
#include "core/rules/random_characteristics.hpp"
#include "session.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::ai;

namespace {

// Every total of the engine's rolls of `expr` on one or two dice, counted.
std::vector<double> enumerated(const DiceExpr& expr) {
    std::vector<double> pmf;
    const int second = expr.num_dice > 1 ? 6 : 1;
    for (int a = 1; a <= 6; ++a) {
        for (int b = 1; b <= second; ++b) {
            ScriptedDice dice(expr.num_dice > 1 ? std::vector<int>{a, b} : std::vector<int>{a});
            const auto value = static_cast<std::size_t>(roll_characteristic(dice, expr).value);
            if (pmf.size() <= value) pmf.resize(value + 1, 0.0);
            pmf[value] += 1.0 / (6.0 * second);
        }
    }
    return pmf;
}

}  // namespace

TEST(D183_Odds, ASubtractedRandomValueHasTheEnginesOdds) {
    analysis::OddsCache cache;
    for (const DiceExpr e : {DiceExpr{1, 6, -1}, DiceExpr{1, 3, -1}, DiceExpr{2, 6, -1}, DiceExpr{1, 6, -2},
                             DiceExpr{1, 6, -1, 2}, DiceExpr{1, 6, 1}, DiceExpr{1, 6, 0, 2}}) {
        const std::vector<double> want = enumerated(e);
        const std::vector<double>& got = cache.value_pmf(e);
        for (std::size_t v = 0; v < std::max(want.size(), got.size()); ++v) {
            EXPECT_NEAR(v < got.size() ? got[v] : 0.0, v < want.size() ? want[v] : 0.0, 1e-12) << to_string(e) << " = " << v;
        }
    }
}

TEST(D183_BotDriver, AnErrorWhileDecidingStopsTheBotNotTheProgram) {
    // Command Re-roll's window after a melee weapon's random A with no unit fighting: a state the engine never makes, which
    // it throws on.
    GameState gs = wh40k::client::GameSession(wh40k::test::load_v1_scenario()).state();
    ASSERT_TRUE(gs.pending.has_value());
    const Side side = gs.pending->side;
    gs.command_points = {5, 5};
    StratagemWindow w;
    w.roll = RollKind::MeleeAttacks;
    w.unit = std::find_if(gs.units.begin(), gs.units.end(), [side](const Unit& u) { return u.side == side; })->id;
    w.sides = {side};
    w.faces = {3};
    gs.flow.window = w;
    gs.pending->kind = decision::UseStratagems{w.timing, w.unit};
    Bot bot{BotConfig{}};
    ASSERT_ANY_THROW((void)bot.decide(gs, side));

    DriverInputs in;
    in.state = &gs;
    in.bot_sides = {true, true};
    for (const BotDriver::Threading threading : {BotDriver::Threading::Synchronous, BotDriver::Threading::Worker}) {
        BotDriver driver(BotConfig{}, BotSpeed::Instant, threading);
        std::optional<BotChoice> choice;
        for (int i = 0; i < 2000 && !choice; ++i) {
            choice = driver.tick(static_cast<double>(i), in);
            if (!choice) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        ASSERT_TRUE(choice.has_value());
        EXPECT_TRUE(choice->stopped);
        ASSERT_FALSE(choice->problems.empty());
        EXPECT_NE(choice->problems.front().find("the bot failed"), std::string::npos) << choice->problems.front();
    }
    BotDriver driver(BotConfig{}, BotSpeed::Instant, BotDriver::Threading::Synchronous);
    EXPECT_TRUE(driver.decide_now(gs, side).stopped);
}
