// M202 (D-232): the bot's Orders (section 5), behind MoveWeights::orders: it uses a rule that issues Orders, issues the
// Order whose blocks fit what the unit is about to do, stops when none gains anything, and with the key off answers as
// the policy did before (the chooser's weighing of an optional use). Test-only records: tests/data/rules/d232_*.json.

#include <gtest/gtest.h>

#include <optional>
#include <string>
#include <variant>
#include <vector>

#include <nlohmann/json.hpp>

#include "bot.hpp"
#include "bot_configs.hpp"
#include "core/engine/engine.hpp"
#include "core/rules/orders.hpp"
#include "core/rules/record_effects.hpp"
#include "core/state/game_state.hpp"
#include "core/state/queries.hpp"
#include "normal/orders.hpp"
#include "support/army_fixtures.hpp"
#include "support/army_rules_helpers.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::test;
using Json = nlohmann::json;

namespace {

// Side A: Legionaries 3" south of a Chaos Lord whose Voice of Command issues two Orders to BATTLELINE units within 6";
// side B: Termagants far north. Army rules on with only the test records.
GameState orders_battle(bool rod = false) {
    Json scenario = small_battle(
        {unit_json("chaos_chaos_space_marines/legionaries.json",
                   {{"Aspiring Champion", 1, {"Close combat weapon", "Bolt pistol", "Boltgun"}},
                    {"Legionary w/ boltgun", 4, {"Boltgun", "Bolt pistol", "Close combat weapon"}}},
                   30.0f),
         unit_json("chaos_chaos_space_marines/chaos_lord.json", {{"Chaos Lord", 1, {"Plasma pistol", "Astartes chainblade"}}},
                   45.0f)},
        {unit_json("tyranids/termagants.json", {{"Termagants", 10, {"Fleshborer", "Chitinous claws and teeth"}}}, 20.0f)});
    scenario["points_limit"] = 2000;
    scenario["first_turn"] = "A";
    add_army_rules(scenario, csm_strike_force(), tyranids_strike_force(), stock_factions(), stock_resolver());
    ArmyRulesState rules = scenario.at("army_rules").get<ArmyRulesState>();
    for (SideInventory& side : rules.sides) {
        for (InventoryRule& r : side.rules) {
            if (r.status != RuleStatus::Record && r.status != RuleStatus::HandWritten) continue;
            r.status = RuleStatus::NotApplied;
            r.reason = "D-147: no record yet";
        }
    }
    rules.records.clear();
    scenario["army_rules"] = rules;
    add_test_record(scenario, Side::A, "d232_voice", {"Chaos Lord"});
    add_test_record(scenario, Side::A, "d232_orders", {"Chaos Lord"});
    if (rod) add_test_record(scenario, Side::A, "d232_rod", {"Legionaries"});  // two Orders at once
    GameState gs = build(scenario);
    row_at(unit_with(gs, Side::B, "Termagants"), 20, 38, +1);
    row_at(unit_with(gs, Side::A, "Aspiring Champion"), 30, 7);
    row_at(unit_with(gs, Side::A, "Chaos Lord"), 30, 10);
    start_game_paced(gs);
    return gs;
}

GameAction neutral(const GameState& gs) {
    const DecisionKind& k = gs.pending->kind;
    if (const auto* r = std::get_if<decision::RollDice>(&k)) return action::RollDice{r->roll, r->unit};
    if (std::holds_alternative<decision::UseStratagems>(k)) return action::DeclineStratagems{};
    if (std::holds_alternative<decision::PreBattleAbilities>(k)) return unrecorded_pre_battle_answer(gs).value();
    return neutral_action(gs);
}

// Side A's Command phase window of battle round 1, where Voice of Command is offered.
GameState command_window(bool rod = false) {
    GameState gs = orders_battle(rod);
    for (int i = 0; i < 400 && gs.pending; ++i) {
        if (window_pending(gs) && window_info(gs)->timing == WindowTiming::CommandAbilities && gs.pending->side == Side::A) {
            return gs;
        }
        apply_action_paced(gs, decider(gs), neutral(gs));
    }
    ADD_FAILURE() << "no Command phase window";
    return gs;
}

// The option of the pending issue_order choice that issues `order` to `unit`.
std::optional<std::uint32_t> option_for(const GameState& gs, const std::string& order, UnitId unit) {
    const auto& c = std::get<decision::ChooseRuleOption>(gs.pending->kind);
    for (std::uint32_t i = 0; i + 1 < c.options; ++i) {
        const std::string l = rule_option_label(gs, c.record, c.effect, i);
        if (l.rfind(order + " to ", 0) == 0 && l.find("(unit " + std::to_string(unit.v) + ")") != std::string::npos) return i;
    }
    return std::nullopt;
}

// Side A's issue_order choice of battle round 1, Voice of Command used.
GameState issuing(bool rod) {
    GameState gs = command_window(rod);
    for (const GameAction& a : legal_actions(gs, Side::A)) {
        if (std::holds_alternative<action::UseRule>(a)) {
            apply_action_paced(gs, Side::A, a);
            break;
        }
    }
    for (int i = 0; i < 10 && gs.pending && std::holds_alternative<decision::RollDice>(gs.pending->kind); ++i) {
        apply_action_paced(gs, decider(gs), neutral(gs));
    }
    return gs;
}

bool choosing(const GameState& gs) { return gs.pending && std::holds_alternative<decision::ChooseRuleOption>(gs.pending->kind); }

}  // namespace

TEST(D232_Bot, ItUsesVoiceOfCommandAndIssuesItsOrdersToTheUnitsThatGainFromThem) {
    GameState gs = command_window();
    ASSERT_TRUE(window_pending(gs));
    wh40k::ai::Bot bot;
    const wh40k::ai::BotChoice use = bot.decide(gs, Side::A);
    ASSERT_FALSE(use.stopped) << use.reason;
    ASSERT_TRUE(std::holds_alternative<action::UseRule>(use.action)) << use.reason;
    EXPECT_NE(use.reason.find("D-232"), std::string::npos) << use.reason;
    apply_action_paced(gs, Side::A, use.action);
    for (int i = 0; i < 10 && gs.pending && std::holds_alternative<decision::RollDice>(gs.pending->kind); ++i) {
        apply_action_paced(gs, decider(gs), neutral(gs));
    }
    ASSERT_TRUE(choosing(gs));
    // The last option, "issue no more Orders", is worth nothing; the bot's Order is worth the most of them.
    const auto& c = std::get<decision::ChooseRuleOption>(gs.pending->kind);
    ASSERT_GE(c.options, 2u);
    EXPECT_EQ(wh40k::ai::normal::order_option_value(gs, c.options - 1), 0.0);
    const wh40k::ai::BotChoice first = bot.decide(gs, Side::A);
    ASSERT_TRUE(std::holds_alternative<action::ChooseRuleOption>(first.action)) << first.reason;
    const std::uint32_t pick = std::get<action::ChooseRuleOption>(first.action).option;
    EXPECT_LT(pick, c.options - 1) << first.reason;
    for (std::uint32_t i = 0; i + 1 < c.options; ++i) {
        EXPECT_LE(wh40k::ai::normal::order_option_value(gs, i), wh40k::ai::normal::order_option_value(gs, pick)) << i;
    }
    EXPECT_TRUE(validate_action(gs, Side::A, first.action).ok());
    // Deterministic.
    wh40k::ai::Bot again;
    EXPECT_EQ(again.decide(gs, Side::A).action, first.action);
    apply_action_paced(gs, Side::A, first.action);
    const Unit& legion = unit_with(gs, Side::A, "Aspiring Champion");
    EXPECT_EQ(unit_orders(gs, legion).size(), 1u);
    // The second Order: renewing the same Order gains nothing, so it is another one or none.
    ASSERT_TRUE(choosing(gs));
    const wh40k::ai::BotChoice second = bot.decide(gs, Side::A);
    ASSERT_TRUE(std::holds_alternative<action::ChooseRuleOption>(second.action)) << second.reason;
    EXPECT_TRUE(validate_action(gs, Side::A, second.action).ok());
    EXPECT_EQ(bot.fallbacks(), 0u);
}

TEST(D232_Bot, WithTheKeyOffTheOrdersAnswerIsNotTaken) {
    const GameState gs = command_window();
    wh40k::ai::BotConfig off;
    off.move.orders = 0.0;
    wh40k::ai::Bot bot(off);
    const wh40k::ai::BotChoice choice = bot.decide(gs, Side::A);
    ASSERT_FALSE(choice.stopped) << choice.reason;
    EXPECT_EQ(choice.reason.find("D-232"), std::string::npos) << choice.reason;
    EXPECT_TRUE(validate_action(gs, Side::A, choice.action).ok());
}

TEST(D232_Bot, AnOrderThatReplacesNoneLosesNothing) {
    // After Move! Move! Move! to the Legionaries, Take Aim! to them: with two Orders at once (d232_rod) it ends no
    // Order, so it is worth more than with one at once, where it ends Move! Move! Move!.
    double value[2] = {0.0, 0.0};
    for (const bool rod : {true, false}) {
        SCOPED_TRACE(rod);
        GameState gs = issuing(rod);
        ASSERT_TRUE(choosing(gs));
        const UnitId legion = unit_with(gs, Side::A, "Aspiring Champion").id;
        const std::optional<std::uint32_t> move = option_for(gs, "Move! Move! Move!", legion);
        ASSERT_TRUE(move);
        ASSERT_GT(wh40k::ai::normal::order_option_value(gs, *move), 0.0);
        apply_action_paced(gs, Side::A, action::ChooseRuleOption{*move});
        ASSERT_TRUE(choosing(gs));
        const std::optional<std::uint32_t> aim = option_for(gs, "Take Aim!", legion);
        ASSERT_TRUE(aim);
        value[rod ? 0 : 1] = wh40k::ai::normal::order_option_value(gs, *aim);
    }
    EXPECT_GT(value[0], value[1]);
}
