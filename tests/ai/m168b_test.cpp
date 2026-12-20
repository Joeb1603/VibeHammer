// M168b (D-175): the bot answers a rule's shooting out of phase (Guns Blazing's RuleShoot) with its own policy, never
// through the fallback: every weapon of the rule's unit that can at the rule's one target.

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <variant>
#include <vector>

#include <nlohmann/json.hpp>

#include "bot.hpp"
#include "core/engine/engine.hpp"
#include "support/army_rules_helpers.hpp"
#include "support/long_tail_fixtures.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::test;
using Json = nlohmann::json;

using wh40k::test::long_tail::guns_blazing_decision;

TEST(M168b_Bot, ItAnswersGunsBlazingsShootingWithEveryWeaponAtTheRulesTargetWithoutTheFallback) {
    const GameState gs = guns_blazing_decision();
    ASSERT_TRUE(gs.pending && std::holds_alternative<decision::RuleShoot>(gs.pending->kind));
    const auto& d = std::get<decision::RuleShoot>(gs.pending->kind);
    wh40k::ai::Bot bot;
    const wh40k::ai::BotChoice c = bot.decide(gs, gs.pending->side);
    ASSERT_FALSE(c.stopped) << c.reason;
    EXPECT_EQ(bot.fallbacks(), 0u) << c.reason;
    const auto* shoot = std::get_if<action::Shoot>(&c.action);
    ASSERT_NE(shoot, nullptr) << c.reason;
    EXPECT_TRUE(validate_action(gs, gs.pending->side, c.action).ok());
    EXPECT_EQ(shoot->unit, d.unit);
    EXPECT_FALSE(shoot->shots.empty());
    EXPECT_TRUE(std::all_of(shoot->shots.begin(), shoot->shots.end(),
                            [&d](const ShotDeclaration& s) { return s.target == d.target; }));
}
