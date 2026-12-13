// D-160 (the playtest feedback of 2026-12-12, item 7): the client's forecaster, forecast_attack: a Shoot's or a Fight's
// expected outcome at each target, the bot's exact odds (analysis::evaluate_shots / evaluate_melee) read-only.

#include <gtest/gtest.h>

#include <variant>
#include <vector>

#include "analysis/odds.hpp"
#include "attack_forecast_ai.hpp"
#include "core/engine/engine.hpp"
#include "core/rules/shooting.hpp"
#include "support/engine_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k;

namespace {

// Side A's Shoot step on the V1 scenario: every Intercessor with its first option at the Termagants.
action::Shoot first_volley(const GameState& gs) {
    const Unit& marines = gs.units[0];
    const std::vector<ShotDeclaration> options = shot_options(gs, marines, ShootingType::Normal);
    std::vector<ShotDeclaration> shots;
    for (const Model& m : marines.models) {
        for (const ShotDeclaration& d : options) {
            if (d.model == m.id) {
                shots.push_back(d);
                break;
            }
        }
    }
    return action::Shoot{marines.id, ShootingType::Normal, shots};
}

}  // namespace

TEST(D160_Forecast, AVolleyMatchesTheBotsOddsAndNamesTheTarget) {
    const GameState gs = test::shoot_step_state(Side::A, 3);
    const action::Shoot volley = first_volley(gs);
    ASSERT_FALSE(volley.shots.empty());
    ASSERT_TRUE(validate_action(gs, Side::A, volley).ok());
    const std::vector<client::AttackForecast> f = ai::forecast_attack(gs, volley);
    ASSERT_EQ(f.size(), 1u);
    EXPECT_EQ(f.front().target, gs.units[1].id);
    EXPECT_EQ(f.front().target_models, static_cast<int>(gs.units[1].models.size()));
    EXPECT_GT(f.front().hits, 0.0);
    EXPECT_LE(f.front().hits, f.front().attack_dice + 1e-9);
    EXPECT_LE(f.front().wounds, f.front().hits + 1e-9);
    EXPECT_LE(f.front().unsaved, f.front().wounds + 1e-9);
    EXPECT_GT(f.front().models_destroyed, 0.0);
    ai::analysis::OddsCache cache;
    const auto outcomes = ai::analysis::evaluate_shots(cache, gs, volley.unit, volley.type, volley.shots);
    ASSERT_EQ(outcomes.size(), 1u);
    EXPECT_DOUBLE_EQ(f.front().models_destroyed, outcomes.front().outcome.models_destroyed);
    EXPECT_DOUBLE_EQ(f.front().damage, outcomes.front().outcome.damage);
}

TEST(D160_Forecast, ItChangesNothingAndNamesNoTargetForOtherActions) {
    const GameState gs = test::shoot_step_state(Side::A, 3);
    const GameState before = gs;
    (void)ai::forecast_attack(gs, first_volley(gs));
    EXPECT_EQ(gs, before);
    EXPECT_TRUE(ai::forecast_attack(gs, action::Shoot{gs.units[0].id, ShootingType::Normal, {}}).empty());  // a template
    EXPECT_TRUE(ai::forecast_attack(gs, action::EndShootStep{}).empty());
}
