// M166 (D-172): the bot in a window that offers a core stratagem it can afford only with a 15.01.01 cost change.

#include <gtest/gtest.h>

#include <algorithm>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include <nlohmann/json.hpp>

#include "bot.hpp"
#include "core/engine/engine.hpp"
#include "core/rules/record_stratagems.hpp"
#include "support/army_rules_helpers.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::test;
using Json = nlohmann::json;
namespace ai = wh40k::ai;

namespace {

// Only 15.01.01's key as given: the records' other optional uses (Focus of Hatred's re-roll here) are left to the
// policy's own answer (declined), so the window's answer is the core stratagem's.
ai::BotConfig discounts(double on) {
    ai::BotConfig c;
    c.move.rule_uses = 0.0;
    c.move.faction_stratagems = 0.0;
    c.move.stratagem_discounts = on;
    return c;
}

GameAction neutral(const GameState& gs) {
    const DecisionKind& k = gs.pending->kind;
    if (const auto* r = std::get_if<decision::RollDice>(&k)) return action::RollDice{r->roll, r->unit};
    if (std::holds_alternative<decision::UseStratagems>(k)) return action::DeclineStratagems{};
    if (std::holds_alternative<decision::MoveUnits>(k)) {
        for (const GameAction& a : legal_actions(gs, decider(gs))) {
            const auto* m = std::get_if<action::StartMove>(&a);
            if (m != nullptr && m->move_type == MoveType::RemainStationary) return a;
        }
    }
    return neutral_action(gs);
}

// Side A's Chaos Lord (the stock records: Lord of Chaos, 15.01.01's -1CP on a stratagem targeting its unit) has fired
// its plasma pistol at the Termagants 8" away and missed; side B's test-only Null (M161) makes side A's stratagems on a
// unit within 12" of its Termagants cost 1CP more. At 1CP, Command Re-roll (2CP) is offered only with Lord of Chaos.
// With `lord` false the shooter is Legionaries' Aspiring Champion (bolt pistol), whose unit has no cost change.
GameState reroll_window(bool lord_shoots = true) {
    Json shooter = lord_shoots ? unit_json("chaos_chaos_space_marines/chaos_lord.json",
                                           {{"Chaos Lord", 1, {"Plasma pistol", "Astartes chainblade"}}}, 30.0f)
                               : unit_json("chaos_chaos_space_marines/legionaries.json",
                                           {{"Aspiring Champion", 1, {"Close combat weapon", "Bolt pistol", "Boltgun"}},
                                            {"Legionary w/ boltgun", 4, {"Boltgun", "Bolt pistol", "Close combat weapon"}}},
                                           30.0f);
    Json scenario = with_stock_rules(small_battle(
        {shooter},
        {unit_json("tyranids/termagants.json", {{"Termagants", 10, {"Fleshborer", "Chitinous claws and teeth"}}},
                   20.0f)}));
    add_test_record(scenario, Side::B, "d167_null", {"Termagants"});
    GameState gs = build(scenario);
    Unit& gants = unit_with(gs, Side::B, "Termagants");
    row_at(gants, 20, 30, +1);
    const std::string first = lord_shoots ? "Chaos Lord" : "Aspiring Champion";
    row_below(unit_with(gs, Side::A, first), gants.models.front(), 8.0f);
    start_game_paced(gs);
    for (int guard = 0; guard < 200 && !std::holds_alternative<decision::Shoot>(gs.pending->kind); ++guard) {
        apply_action_paced(gs, decider(gs), neutral(gs));
    }
    gs.command_points = {1, 0};
    Unit& lord = unit_with(gs, Side::A, first);
    const Model& m = lord.models.front();
    const std::string pistol = lord_shoots ? "Plasma pistol" : "Bolt pistol";
    action::Shoot shoot{lord.id, ShootingType::Normal, {ShotDeclaration{m.id, weapon_index(m, pistol), 0, gants.id}}};
    ScriptedDice dice{{1}};
    apply_action_paced(gs, Side::A, shoot, dice);
    // The stock rules' windows when the Chaos Lord is selected to shoot (Dark Pacts) are declined first.
    for (int guard = 0; guard < 20 && !(roll_pending(gs) && roll_dice_info(gs)->roll == RollKind::Hit); ++guard) {
        apply_action_paced(gs, decider(gs), neutral(gs));
    }
    apply_action_paced(gs, Side::A, action::RollDice{RollKind::Hit, lord.id}, dice);
    return gs;
}

bool plain_reroll_listed(const GameState& gs) {
    for (const GameAction& a : legal_actions(gs, Side::A)) {
        const auto* u = std::get_if<action::UseStratagem>(&a);
        if (u != nullptr && u->stratagem == Stratagem::CommandReroll && !u->discount) return true;
    }
    return false;
}

}  // namespace

TEST(D172_Bot, AStratagemAffordableOnlyWithACostChangeIsDeclinedWithoutTheFallback) {
    GameState gs = reroll_window();
    ASSERT_TRUE(window_pending(gs));
    const UnitId lord = unit_with(gs, Side::A, "Chaos Lord").id;
    ASSERT_EQ(stratagem_increase(gs, Side::A, {lord}), 1);
    ASSERT_FALSE(plain_reroll_listed(gs));  // 2CP at 1CP: only Lord of Chaos's answer is listed
    // With the key off (the default) the use isn't the bot's: its policy's Command Re-roll is declined, not a fallback.
    ai::Bot off(discounts(0.0));
    const ai::BotChoice declined = off.decide(gs, Side::A);
    EXPECT_TRUE(std::holds_alternative<action::DeclineStratagems>(declined.action)) << declined.reason;
    EXPECT_NE(declined.reason.find("Command Re-roll"), std::string::npos) << declined.reason;
    EXPECT_EQ(off.fallbacks(), 0u) << declined.reason;
    // With it on the bot uses the same Command Re-roll with Lord of Chaos's cost change, still without the fallback.
    ai::Bot on(discounts(1.0));
    const ai::BotChoice used = on.decide(gs, Side::A);
    const auto* u = std::get_if<action::UseStratagem>(&used.action);
    ASSERT_NE(u, nullptr) << used.reason;
    EXPECT_EQ(u->stratagem, Stratagem::CommandReroll);
    EXPECT_TRUE(u->discount.has_value());
    EXPECT_TRUE(validate_action(gs, Side::A, used.action).ok()) << used.reason;
    EXPECT_EQ(on.fallbacks(), 0u) << used.reason;
}

// The window's offers (window_info, read by the client and the bot's policy) count the increase as legal_for does: at
// 1CP Command Re-roll costs 2CP on the Legionaries (no cost change for them), so it isn't offered; on the Chaos Lord
// it is (Lord of Chaos's change brings it back to 1CP).
TEST(D172_Window, ACommandRerollOfferCountsTheOpponentsIncrease) {
    const auto offers_reroll = [](const GameState& gs) {
        const std::optional<WindowInfo> w = window_info(gs);
        return w && std::any_of(w->options.begin(), w->options.end(),
                                [](const StratagemOption& o) { return o.stratagem == Stratagem::CommandReroll; });
    };
    GameState legion = reroll_window(false);
    ASSERT_TRUE(window_pending(legion));
    ASSERT_EQ(stratagem_increase(legion, Side::A, {unit_with(legion, Side::A, "Aspiring Champion").id}), 1);
    EXPECT_FALSE(offers_reroll(legion));
    legion.command_points = {2, 0};
    EXPECT_TRUE(offers_reroll(legion));
    EXPECT_TRUE(offers_reroll(reroll_window(true)));
}
