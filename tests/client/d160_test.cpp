// D-160 (the playtest feedback of 2026-12-12, item 7): the weapon menus' expected outcome at the target. The numbers
// come from a forecaster the client is given (the exe's is the bot's odds, tested in wh40k_ai_tests); here a stand-in
// forecaster checks the menu's annotation, the best entry and the words.

#include <gtest/gtest.h>

#include <string>
#include <variant>
#include <vector>

#include "attack_forecast.hpp"
#include "board_interaction.hpp"
#include "session_fixtures.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::client;

namespace {

// A stand-in: models destroyed = the number of shots in the Shoot (so a choice with more shots is "better").
std::vector<AttackForecast> by_shots(const GameState& gs, const GameAction& a) {
    const auto* s = std::get_if<action::Shoot>(&a);
    if (s == nullptr || s->shots.empty()) return {};
    AttackForecast f;
    f.target = s->shots.front().target;
    f.models_destroyed = static_cast<double>(s->shots.size());
    f.damage = f.models_destroyed;
    f.target_models = static_cast<int>(gs.find_unit(f.target)->models.size());
    f.target_wounds = f.target_models;
    return {f};
}

// Click the shooter (its shooting type's menu answered with the first, Normal shooting, if it offers one).
void pick_shooter(BoardInteraction& board, const GameState& gs, UnitId unit) {
    const ClickResult r = board.click(gs, unit);
    ASSERT_FALSE(r.submit);
    if (!r.menu.empty()) board.choose(gs, r.menu.front());
}

}  // namespace

TEST(D160_Menu, WeaponEntriesCarryTheirTargetAndTheForecastAndOneIsBest) {
    const GameState gs = wh40k::test::shoot_step(3);
    BoardInteraction board(gs, legal_actions(gs, Side::A));
    const UnitId marines = gs.units[0].id;
    const UnitId gants = gs.units[1].id;
    pick_shooter(board, gs, marines);
    ClickResult r = board.click(gs, gants);
    ASSERT_FALSE(r.menu.empty());
    annotate_forecasts(r.menu, gs, by_shots);
    std::size_t weapons = 0;
    std::size_t best = 0;
    for (const MenuEntry& e : r.menu) {
        if (e.custom || e.cancel) {
            EXPECT_FALSE(e.forecast.has_value());
            continue;
        }
        ++weapons;
        EXPECT_EQ(e.target, gants);
        ASSERT_TRUE(e.forecast.has_value());
        EXPECT_EQ(e.forecast->target, gants);
        best += e.best ? 1 : 0;
    }
    ASSERT_GT(weapons, 0u);
    EXPECT_EQ(best, weapons > 1 ? 1u : 0u);  // a lone weapon isn't "best" over nothing
}

TEST(D160_Menu, WithoutAForecasterNothingIsAdded) {
    const GameState gs = wh40k::test::shoot_step(3);
    BoardInteraction board(gs, legal_actions(gs, Side::A));
    pick_shooter(board, gs, gs.units[0].id);
    ClickResult r = board.click(gs, gs.units[1].id);
    annotate_forecasts(r.menu, gs, AttackForecaster{});
    for (const MenuEntry& e : r.menu) EXPECT_FALSE(e.forecast.has_value());
}

TEST(D160_Menu, TheBestChoiceIsTheMostModelsThenTheMostDamage) {
    const GameState gs = wh40k::test::shoot_step(3);
    const UnitId gants = gs.units[1].id;
    std::vector<GameAction> choices{action::EndShootStep{}, action::EndShootStep{}, action::EndShootStep{}};
    int call = 0;
    const AttackForecaster f = [&](const GameState&, const GameAction&) {
        AttackForecast a;
        a.target = gants;
        const int i = call++;
        a.models_destroyed = i == 0 ? 1.0 : i == 1 ? 2.0 : 2.0;
        a.damage = i == 2 ? 5.0 : 3.0;
        return std::vector<AttackForecast>{a};
    };
    const std::optional<BestChoice> best = best_choice(choices, gants, gs, f);
    ASSERT_TRUE(best.has_value());
    EXPECT_EQ(best->index, 2u);
    EXPECT_FALSE(best_choice(choices, gs.units[0].id, gs, f).has_value());  // no forecast at that unit
}

TEST(D160_Words, TheLineSaysHitsUnsavedAndModelsAndWoundsOnlyForMultiWoundTargets) {
    AttackForecast f;
    f.hits = 6.67;
    f.unsaved = 2.22;
    f.models_destroyed = 1.1;
    f.damage = 2.2;
    f.target_models = 10;
    f.target_wounds = 10;
    EXPECT_EQ(forecast_text(f), "Expected: 6.7 hits, 2.2 unsaved, 1.1 of 10 models destroyed");
    EXPECT_EQ(forecast_short(f), "1.1 of 10 models");
    f.target_models = 5;
    f.target_wounds = 10;
    EXPECT_EQ(forecast_text(f), "Expected: 6.7 hits, 2.2 unsaved, 1.1 of 5 models destroyed (2.2 of 10 wounds)");
    EXPECT_EQ(forecast_short(f), "1.1 of 5 models (2.2 wounds)");
}
