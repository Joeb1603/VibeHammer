// Look A (D-190): the client's head-to-head forecaster, head_to_head: what one unit does to another shooting from where
// they stand and in a charge either way, from the bot's exact odds, read-only.

#include <gtest/gtest.h>

#include <optional>

#include "analysis/odds.hpp"
#include "core/engine/engine.hpp"
#include "core/state/queries.hpp"
#include "head_to_head_ai.hpp"
#include "support/engine_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k;
namespace analysis = wh40k::ai::analysis;

namespace {

// V1's units with the Termagants moved so the gap between the units is `gap_in` inches.
GameState v1_with_gap(float gap_in) {
    GameState gs = test::shoot_step_state(Side::A, 3);
    Unit& a = gs.units[0];
    Unit& b = gs.units[1];
    const float shift = unit_distance(a, b).value() - gap_in * MM_PER_INCH;
    const bool b_north = b.models.front().position.y < a.models.front().position.y;
    for (Model& m : b.models) m.position.y += b_north ? shift : -shift;
    return gs;
}

}  // namespace

TEST(D190_HeadToHead, ShootingInRangeMatchesTheBotsOddsBothWays) {
    const GameState gs = v1_with_gap(8.0f);
    const std::optional<client::HeadToHead> h = ai::head_to_head(gs, gs.units[0].id, gs.units[1].id);
    ASSERT_TRUE(h.has_value());
    EXPECT_NEAR(h->distance_mm / MM_PER_INCH, 8.0f, 0.01f);
    // The bot's own estimate of the same volley.
    analysis::OddsCache cache;
    analysis::ShotContext shot;
    shot.heavy = true;
    shot.gap_mm = h->distance_mm;
    const analysis::Volley v = analysis::unit_ranged_volley(cache, gs.units[0], gs.units[1], shot);
    const analysis::AttackOutcome o = analysis::expected_outcome(cache, v, analysis::snapshot_of(gs.units[1]));
    ASSERT_TRUE(h->you_shoot.possible);
    EXPECT_DOUBLE_EQ(h->you_shoot.models_destroyed, o.models_destroyed);
    EXPECT_DOUBLE_EQ(h->you_shoot.damage, o.damage);
    EXPECT_EQ(h->you_shoot.target_models, static_cast<int>(gs.units[1].models.size()));
    EXPECT_TRUE(h->they_shoot.possible);  // fleshborers reach 8"
    EXPECT_GT(h->you_shoot.value, 0.0);
}

TEST(D190_HeadToHead, OutOfRangeIsNotPossible) {
    const GameState gs = v1_with_gap(20.0f);  // past the Termagants' fleshborers, within the bolt rifles
    const std::optional<client::HeadToHead> h = ai::head_to_head(gs, gs.units[0].id, gs.units[1].id);
    ASSERT_TRUE(h.has_value());
    EXPECT_TRUE(h->you_shoot.possible);
    EXPECT_FALSE(h->they_shoot.possible);
    EXPECT_EQ(h->they_shoot.models_destroyed, 0.0);
}

TEST(D190_HeadToHead, AChargesSurvivorsFightBackWithLess) {
    const GameState gs = v1_with_gap(8.0f);
    const std::optional<client::HeadToHead> h = ai::head_to_head(gs, gs.units[0].id, gs.units[1].id);
    ASSERT_TRUE(h.has_value());
    ASSERT_TRUE(h->you_charge.possible);
    ASSERT_TRUE(h->they_charge.possible);
    // Hitting back after the charge's losses does less than striking first.
    EXPECT_LE(h->they_hit_back.models_destroyed, h->they_charge.models_destroyed);
    EXPECT_LE(h->you_hit_back.models_destroyed, h->you_charge.models_destroyed);
    EXPECT_GT(h->they_hit_back.models_destroyed, 0.0);
}

TEST(D190_HeadToHead, NoneForOneSideOrAMissingUnitAndTheStateUnchanged) {
    const GameState gs = v1_with_gap(8.0f);
    const GameState before = gs;
    EXPECT_FALSE(ai::head_to_head(gs, gs.units[0].id, gs.units[0].id).has_value());
    EXPECT_FALSE(ai::head_to_head(gs, gs.units[0].id, UnitId{999}).has_value());
    (void)ai::head_to_head(gs, gs.units[0].id, gs.units[1].id);
    EXPECT_EQ(gs, before);
}

// Codex's review of PR 143: engaged with each other, each side's shooting is Close-quarters Shooting only (10.06), as
// the bot's own reading; a unit with no such weapon has none.
TEST(D190_HeadToHead, EngagedUnitsShootOnlyAtCloseQuarters_1006) {
    const GameState gs = v1_with_gap(1.0f);
    ASSERT_FALSE(engaged_enemy_units(gs, gs.units[0]).empty());
    const std::optional<client::HeadToHead> h = ai::head_to_head(gs, gs.units[0].id, gs.units[1].id);
    ASSERT_TRUE(h.has_value());
    analysis::OddsCache cache;
    analysis::ShotContext cq;
    cq.type = ShootingType::CloseQuarters;
    const analysis::Volley mine = analysis::unit_ranged_volley(cache, gs.units[0], gs.units[1], cq);
    const analysis::Volley theirs = analysis::unit_ranged_volley(cache, gs.units[1], gs.units[0], cq);
    EXPECT_EQ(h->you_shoot.possible, !mine.empty());
    EXPECT_EQ(h->they_shoot.possible, !theirs.empty());
    if (theirs.empty()) EXPECT_EQ(h->they_shoot.models_destroyed, 0.0);
}
