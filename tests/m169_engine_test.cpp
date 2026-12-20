// M169 (D-176): the engine's side of the client and the bot for batch 4.2: a game waiting for a rule's set-up (D-175's
// SetUpByRule, its new unit waiting to be set up during the battle) round-trips through the state JSON, as a save or a
// replay from that decision needs; any other unit waiting to be set up during the battle is still refused (D-081); and
// core's scan towards a point (propose_set_up_near) sets up the unit a rule is placing, in the rule's area.

#include <gtest/gtest.h>

#include <optional>
#include <string>
#include <variant>

#include <nlohmann/json.hpp>

#include "core/data/load_error.hpp"
#include "core/engine/engine.hpp"
#include "core/serialization/json.hpp"
#include "core/state/deployment.hpp"
#include "core/state/reserves.hpp"
#include "support/long_tail_fixtures.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::test;
using Json = nlohmann::json;

TEST(D176_State, AGameWaitingForARulesSetUpRoundTrips) {
    const GameState gs = long_tail::seed_spore_mines_set_up();
    ASSERT_TRUE(gs.pending && std::holds_alternative<decision::SetUpByRule>(gs.pending->kind));
    ASSERT_FALSE(gs.undeployed.empty());
    ASSERT_GE(gs.flow.battle_round, 1);
    const Json j = gs;
    const GameState back = j.get<GameState>();
    EXPECT_EQ(back, gs);
    EXPECT_EQ(Json(back), j);
}

TEST(D176_State, AnyOtherUnitWaitingToBeSetUpDuringTheBattleIsStillRefused) {
    GameState gs = long_tail::seed_spore_mines_set_up();
    gs.flow.rule_running.reset();  // no rule is setting it up
    gs.pending.reset();
    const Json j = gs;
    try {
        (void)j.get<GameState>();
        FAIL() << "loaded";
    } catch (const DataError& e) {
        EXPECT_NE(std::string(e.what()).find("D-081"), std::string::npos) << e.what();
    }
}

TEST(D176_SetUp, TheScanTowardsAPointSetsUpTheUnitARuleIsPlacingInItsArea) {
    const GameState gs = long_tail::seed_spore_mines_set_up();
    const UnitId mines = std::get<decision::SetUpByRule>(gs.pending->kind).unit;
    const Side side = gs.pending->side;
    // Towards each enemy model and the far corner: each one the engine takes.
    int found = 0;
    for (const Unit& u : gs.units) {
        if (u.side == side) continue;
        for (const Model& m : u.models) {
            const std::optional<action::DeployUnit> p = propose_set_up_near(gs, mines, m.position);
            ASSERT_TRUE(p.has_value());
            const ValidationResult v = validate_action(gs, side, *p);
            EXPECT_TRUE(v.ok()) << v.reasons.front();
            ++found;
        }
    }
    EXPECT_GT(found, 0);
    // A unit on the battlefield: none.
    EXPECT_FALSE(propose_set_up_near(gs, gs.units.front().id, Position{}).has_value());
}
