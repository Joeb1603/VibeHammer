// D-190 part 31 (Joe's playtest of 2026-12-26; 03.01-03.03, 24.20, D-081): the action panel while a side sets its units
// up by hand: which unit is next, then core's verdict on the unit being placed as a list of checks.

#include <gtest/gtest.h>

#include <algorithm>
#include <optional>
#include <string>
#include <vector>

#include "core/engine/engine.hpp"
#include "deploy_card.hpp"
#include "deploy_plan.hpp"
#include "support/army_fixtures.hpp"
#include "test_helpers.hpp"

using namespace wh40k::client;
namespace core = wh40k::core;
using core::GameState;
using core::Side;
using core::UnitId;

namespace {

GameState deploying() {
    GameState gs = wh40k::test::custom_battle(wh40k::test::stock_army(wh40k::test::csm()),
                                              wh40k::test::stock_army(wh40k::test::tyranids()), Side::B,
                                              core::DeploymentMode::Hand);
    (void)core::start_game(gs);
    return gs;
}

DeployCard card_of(const GameState& gs, const DeployPlan& plan) { return deploy_card(gs, plan, plan.problems(gs)); }

std::vector<std::string> crossed(const DeployCard& card) {
    std::vector<std::string> out;
    for (const MoveCheck& c : card.checks) {
        EXPECT_NE(c.state, CheckState::Open);
        EXPECT_EQ(c.detail.empty(), c.state == CheckState::Good) << c.text;
        if (c.state == CheckState::Bad) out.push_back(c.text);
    }
    return out;
}

std::string detail_of(const DeployCard& card, const std::string& check) {
    for (const MoveCheck& c : card.checks) {
        if (c.text == check) return c.detail;
    }
    return "no such check";
}

}  // namespace

TEST(D190_Deployment, ThePanelAsksWhichOfTheSidesUnitsIsNext_D081) {
    GameState gs = deploying();
    ASSERT_TRUE(gs.pending);
    const Side side = gs.pending->side;
    const std::optional<DeployChooser> c = deploy_chooser(gs);
    ASSERT_TRUE(c);
    EXPECT_EQ(c->side, side);
    std::vector<UnitId> waiting;
    for (const core::Unit& u : gs.undeployed) {
        if (u.side == side) waiting.push_back(u.id);
    }
    ASSERT_EQ(c->rows.size(), waiting.size());
    ASSERT_GT(waiting.size(), 1u);
    for (std::size_t i = 0; i < waiting.size(); ++i) {
        EXPECT_EQ(c->rows[i].unit, waiting[i]);
        EXPECT_FALSE(c->rows[i].name.empty());
        EXPECT_NE(c->rows[i].line.find("model"), std::string::npos);
        EXPECT_TRUE(DeployPlan::start(gs, waiting[i])) << "each can be picked";
    }
    EXPECT_NE(c->line.find("0 of " + std::to_string(waiting.size()) + " units set up"), std::string::npos) << c->line;
    EXPECT_FALSE(only_undeployed(gs, side)) << "there is a choice";

    // The last one needs no question.
    std::erase_if(gs.undeployed, [&](const core::Unit& u) { return u.side == side && u.id != waiting.back(); });
    EXPECT_EQ(only_undeployed(gs, side), waiting.back());
    std::erase_if(gs.undeployed, [&](const core::Unit& u) { return u.side == side; });
    EXPECT_FALSE(only_undeployed(gs, side));

    gs.pending.reset();
    EXPECT_FALSE(deploy_chooser(gs));
}

TEST(D190_Deployment, EachOfCoresReasonsIsUnderItsCheck_0301_0303) {
    const GameState gs = deploying();
    const std::vector<DeployRow> rows = deploy_chooser(gs)->rows;
    const auto row = std::find_if(rows.begin(), rows.end(), [&](const DeployRow& r) {
        return core::find_undeployed(gs, r.unit)->models.size() >= 5;
    });
    ASSERT_NE(row, rows.end());
    const DeployPlan start = *DeployPlan::start(gs, row->unit);
    ASSERT_TRUE(start.problems(gs).empty());
    const DeployCard good = card_of(gs, start);
    EXPECT_EQ(good.unit, row->unit);
    EXPECT_EQ(good.heading, "PLACING");
    EXPECT_EQ(good.line, row->line);
    EXPECT_TRUE(crossed(good).empty());

    // Out of the zone (D-009), nothing else wrong.
    DeployPlan away = start;
    const core::Position middle{gs.battlefield.width_mm * 0.5f, gs.battlefield.depth_mm * 0.5f, 0.0f};
    away.translate(0.0f, middle.y - away.centre().y);
    const std::vector<std::string> outside = crossed(card_of(gs, away));
    EXPECT_NE(std::find(outside.begin(), outside.end(), "Wholly in your deployment zone"), outside.end());
    EXPECT_EQ(std::find(outside.begin(), outside.end(), "The unit stays together (2\")"), outside.end());

    // One model on another (03.01).
    DeployPlan stacked = start;
    ASSERT_TRUE(stacked.move_model(stacked.models()[0].model, stacked.models()[1].position));
    const std::vector<std::string> on = crossed(card_of(gs, stacked));
    EXPECT_NE(std::find(on.begin(), on.end(), "No model on another, or in a wall"), on.end());

    // One model far from the rest, along the zone (03.03).
    DeployPlan split = start;
    const core::Position first = split.models()[0].position;
    const float far_x = first.x < middle.x ? gs.battlefield.width_mm - 60.0f : 60.0f;
    ASSERT_TRUE(split.move_model(split.models()[0].model, {far_x, first.y, 0.0f}));
    const std::vector<std::string> apart = crossed(card_of(gs, split));
    EXPECT_NE(std::find(apart.begin(), apart.end(), "The unit stays together (2\")"), apart.end());
}

TEST(D190_Deployment, AnInfiltratorsUnitCanStandInItsOwnZoneOrFarFromTheEnemy_2420) {
    GameState gs = deploying();
    const UnitId id = deploy_chooser(gs)->rows.front().unit;
    for (core::Unit& u : gs.undeployed) {
        if (u.id == id) u.abilities.push_back(core::make_ability_text("Infiltrators", "stand-in (D-190)"));
    }
    ASSERT_TRUE(infiltrators_view(gs, id));
    const DeployCard card = card_of(gs, *DeployPlan::start(gs, id));
    ASSERT_FALSE(card.checks.empty());
    // Ticked wholly in its own zone, where 24.20's 8" isn't asked: the check says so.
    EXPECT_TRUE(crossed(card).empty());
    EXPECT_EQ(card.checks.front().text, "In your deployment zone, or more than 8\" from the enemy and theirs");
}

// The review thread's recheck of part 31: what is wrong in a few words, not core's reason for one model "(+13 more)".
TEST(D190_Deployment, ACrossedCheckCountsItsModelsInPlainWords_0301_0303) {
    const GameState gs = deploying();
    const std::vector<DeployRow> rows = deploy_chooser(gs)->rows;
    const auto row = std::find_if(rows.begin(), rows.end(), [&](const DeployRow& r) {
        return core::find_undeployed(gs, r.unit)->models.size() >= 5;
    });
    ASSERT_NE(row, rows.end());
    const DeployPlan plan = *DeployPlan::start(gs, row->unit);
    const auto reason = [&](const std::string& text, std::vector<std::size_t> of) {
        core::SetUpProblem p{text, {}};
        for (const std::size_t i : of) p.models.push_back(plan.models()[i].model);
        return p;
    };
    const DeployCard card = deploy_card(
        gs, plan,
        {reason("D-009: model 1 is not wholly within Side A's deployment zone", {0}),
         reason("D-009: model 2 is not wholly within Side A's deployment zone", {1}),
         reason("03.02: model 3 is not wholly on the battlefield", {2}),
         reason("D-087 / 03.01: model 1 would be set up on terrain feature 'Wall' (dense, 5.00\" tall)", {0}),
         reason("D-087 / 03.01: model 1 would be set up on terrain feature 'Other wall' (dense, 5.00\" tall)", {0}),
         reason("03.01: model 1 would be set up on model 2 of its own unit (D-064)", {0, 1}),
         reason("03.03: model 4 would be more than 2\" from every other model in unit 1", {3})});
    EXPECT_EQ(detail_of(card, "Wholly in your deployment zone"),
              "2 models are outside your deployment zone\n1 model is off the battlefield");
    EXPECT_EQ(detail_of(card, "No model on another, or in a wall"),
              "1 model is on a wall\n2 models are on top of each other") << "a model on two walls is one model";
    EXPECT_EQ(detail_of(card, "The unit stays together (2\")"), "1 model is more than 2\" from the rest of the unit");

    // A reason with no short form is told whole.
    const DeployCard other = deploy_card(gs, plan, {reason("D-199: unit 1 must be set up engaged with unit 9", {0})});
    EXPECT_NE(detail_of(other, "Wholly in your deployment zone").find("must be set up engaged with"), std::string::npos);

    const DeployCard close = deploy_card(
        gs, plan, {reason("03.02: unit 1 would be set up engaged with unit 9 (03.04: model 1 within 2\" of model 40)", {0})});
    EXPECT_TRUE(std::any_of(close.checks.begin(), close.checks.end(), [](const MoveCheck& c) {
        return c.detail.starts_with("1 model is within 2\" of ") && c.detail.find('(') == std::string::npos;
    }));

    // Core's own words for a real spot are the ones the short forms know.
    DeployPlan away = plan;
    away.translate(0.0f, gs.battlefield.depth_mm * 0.5f - away.centre().y);
    EXPECT_NE(detail_of(card_of(gs, away), "Wholly in your deployment zone").find("outside your deployment zone"),
              std::string::npos);
    DeployPlan stacked = plan;
    ASSERT_TRUE(stacked.move_model(stacked.models()[0].model, stacked.models()[1].position));
    EXPECT_EQ(detail_of(card_of(gs, stacked), "No model on another, or in a wall").find("2 models are on top of each other"), 0u);
}

// A unit from reserves, a TRANSPORT or Infiltrators: every reason is on the panel, not only the first (20.04, 18.04, 24.20).
TEST(D190_Deployment, AnArrivalsReasonsAreCountedToo_2004_1804_2420) {
    const GameState gs = deploying();
    const std::vector<DeployRow> rows = deploy_chooser(gs)->rows;
    const auto row = std::find_if(rows.begin(), rows.end(), [&](const DeployRow& r) {
        return core::find_undeployed(gs, r.unit)->models.size() >= 5;
    });
    ASSERT_NE(row, rows.end());
    const DeployPlan plan = *DeployPlan::start(gs, row->unit);
    const auto reason = [&](const std::string& text, std::size_t of) {
        return core::SetUpProblem{text, {plan.models()[of].model}};
    };
    const DeployCard card = deploy_card(
        gs, plan,
        {reason("20.04: model 1 is not wholly within 6\" of a battlefield edge", 0),
         reason("20.04: model 2 is not wholly within 6\" of a battlefield edge", 1),
         reason("20.04: model 3 would be within Side B's deployment zone (no model is set up there before battle round 3)", 2),
         reason("20.04: model 4 would be within 8\" of model 30 of unit 9", 3),
         reason("24.20: model 5 would be within 8\" of Side B's deployment zone (Infiltrators: set it up wholly within "
                "Side A's deployment zone, or more than 8\" from Side B's deployment zone and every enemy unit)", 4),
         reason("18.04: model 5 is not wholly within 3\" of model 20 of unit 7 (its TRANSPORT)", 4)});
    EXPECT_EQ(card.checks.front().detail,
              "2 models are not wholly within 6\" of a battlefield edge\n1 model is in the enemy's deployment zone\n"
              "1 model is within 8\" of an enemy unit\n1 model is within 8\" of the enemy's deployment zone\n"
              "1 model is too far from its transport");

    // An enemy rule that denies the arrival (D-166) is named.
    const DeployCard denied = deploy_card(
        gs, plan,
        {reason("20.04 (D-166): model 1 would be within 8\" of model 30 of unit 9 (Stand-in Rule: enemy units set up from "
                "Reserves cannot be set up within 8\")", 0)});
    EXPECT_NE(denied.checks.front().detail.find("Stand-in Rule"), std::string::npos) << denied.checks.front().detail;
}

// Two different reasons with no short form are both told; the same one said of another model is counted (Codex, PR 228).
TEST(D190_Deployment, EveryKindOfReasonWithoutAShortFormIsTold_D175) {
    const GameState gs = deploying();
    const std::optional<DeployPlan> plan = DeployPlan::start(gs, deploy_chooser(gs)->rows.front().unit);
    ASSERT_TRUE(plan);
    const core::ModelId m = plan->models().front().model;
    const DeployCard card = deploy_card(gs, *plan,
                                        {{"D-175: model 1 is not wholly within 6\" of the rule's unit", {m}},
                                         {"D-175: model 2 is not wholly within 6\" of the rule's unit", {m}},
                                         {"D-175: model 3 is within 9\" of an enemy model", {m}}});
    const std::string& detail = card.checks.front().detail;
    EXPECT_NE(detail.find("within 6\" of the rule's unit (+1 more)\n"), std::string::npos) << detail;
    EXPECT_NE(detail.find("within 9\" of an enemy model"), std::string::npos) << detail;
    EXPECT_EQ(std::count(detail.begin(), detail.end(), '\n'), 1) << detail;
}
