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
// unit within 12" of its Termagants cost 1CP more. At 1CP, Command Re-roll (2CP) is listed only with Lord of Chaos's change.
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

bool reroll_listed(const GameState& gs, bool with_change) {
    for (const GameAction& a : legal_actions(gs, Side::A)) {
        const auto* u = std::get_if<action::UseStratagem>(&a);
        if (u != nullptr && u->stratagem == Stratagem::CommandReroll && u->discount.has_value() == with_change) return true;
    }
    return false;
}

std::optional<StratagemOption> offer(const GameState& gs, Stratagem s) {
    const std::optional<WindowInfo> w = window_info(gs);
    if (!w) return std::nullopt;
    for (const StratagemOption& o : w->options) {
        if (o.stratagem == s) return o;
    }
    return std::nullopt;
}

bool window_at(const GameState& gs, WindowTiming timing, Side side) {
    return window_pending(gs) && window_info(gs)->timing == timing && gs.pending->side == side;
}

// Side B's turn: its Termagants (with the test-only Null) stand 8" from side A's Legionaries led by a Chaos Lord (Lord of
// Chaos), side A at 1CP; the window at the end of side B's Movement phase, where Fire Overwatch (2CP on that unit with
// Null) is offered only with Lord of Chaos's change.
GameState overwatch_window() {
    Json lord = unit_json("chaos_chaos_space_marines/chaos_lord.json",
                          {{"Chaos Lord", 1, {"Plasma pistol", "Astartes chainblade"}}}, 30.0f);
    lord.erase("formation");
    lord["attached_to"] = 0;  // leading the Legionaries (19.01): their boltguns make the snap shot worth its CP
    Json scenario = with_stock_rules(small_battle(
        {unit_json("chaos_chaos_space_marines/legionaries.json",
                   {{"Aspiring Champion", 1, {"Close combat weapon", "Bolt pistol", "Boltgun"}},
                    {"Legionary w/ boltgun", 9, {"Boltgun", "Bolt pistol", "Close combat weapon"}}},
                   30.0f),
         lord},
        {unit_json("tyranids/termagants.json", {{"Termagants", 10, {"Fleshborer", "Chitinous claws and teeth"}}},
                   20.0f)}));
    scenario["first_turn"] = "B";
    add_test_record(scenario, Side::B, "d167_null", {"Termagants"});
    GameState gs = build(scenario);
    Unit& gants = unit_with(gs, Side::B, "Termagants");
    row_at(gants, 20, 30, +1);
    row_below(unit_with(gs, Side::A, "Aspiring Champion"), gants.models.front(), 8.0f);
    start_game_paced(gs);
    for (int guard = 0; guard < 400 && gs.pending && !window_at(gs, WindowTiming::EndOfPhase, Side::A); ++guard) {
        gs.command_points[0] = 1;
        apply_action_paced(gs, decider(gs), neutral(gs));
    }
    gs.command_points[0] = 1;
    return gs;
}

}  // namespace

// The window's offers (window_info, read by the client and the bot's policy) count the opponent's increase, as
// legal_for lists the use without a 15.01.01 change: at 1CP Command Re-roll costs 2CP on the Legionaries, so it isn't
// offered; at 2CP it is, at 2CP. On the Chaos Lord at 1CP it isn't offered either: only its answer with Lord of Chaos's
// change is listed (StratagemPicks::discounted, M149).
TEST(D172_Window, ACommandRerollOfferCountsTheOpponentsIncrease) {
    GameState legion = reroll_window(false);
    ASSERT_TRUE(window_pending(legion));
    ASSERT_EQ(stratagem_increase(legion, Side::A, {unit_with(legion, Side::A, "Aspiring Champion").id}), 1);
    EXPECT_FALSE(offer(legion, Stratagem::CommandReroll));
    EXPECT_FALSE(reroll_listed(legion, false));
    legion.command_points = {2, 0};
    ASSERT_TRUE(offer(legion, Stratagem::CommandReroll));
    EXPECT_EQ(offer(legion, Stratagem::CommandReroll)->cost, 2);
    EXPECT_TRUE(reroll_listed(legion, false));
    const GameState lord = reroll_window(true);
    EXPECT_FALSE(offer(lord, Stratagem::CommandReroll));
    EXPECT_FALSE(reroll_listed(lord, false));
    EXPECT_TRUE(reroll_listed(lord, true));
}

// Fire Overwatch is offered on the Legionaries (a target is listed when some cost can be paid, D-167), but its use
// without Lord of Chaos's change can't be paid: with `stratagem_discounts` off (the default until M169, D-176) the bot's
// policy's Fire Overwatch is declined, without the fallback; with it on the bot uses it with the change.
TEST(D172_Bot, AStratagemAffordableOnlyWithACostChangeIsDeclinedWithoutTheFallback) {
    GameState gs = overwatch_window();
    ASSERT_TRUE(window_at(gs, WindowTiming::EndOfPhase, Side::A)) << (gs.pending ? describe(gs, *gs.pending) : "");
    const UnitId legion = unit_with(gs, Side::A, "Aspiring Champion").id;
    ASSERT_EQ(stratagem_increase(gs, Side::A, {legion}), 1);
    ASSERT_TRUE(offer(gs, Stratagem::FireOverwatch));
    for (const GameAction& a : legal_actions(gs, Side::A)) {
        const auto* u = std::get_if<action::UseStratagem>(&a);
        ASSERT_FALSE(u != nullptr && u->stratagem == Stratagem::FireOverwatch && !u->discount);  // 2CP at 1CP
    }
    ai::Bot off(discounts(0.0));
    const ai::BotChoice declined = off.decide(gs, Side::A);
    EXPECT_TRUE(std::holds_alternative<action::DeclineStratagems>(declined.action)) << declined.reason;
    EXPECT_NE(declined.reason.find("Fire Overwatch"), std::string::npos) << declined.reason;
    EXPECT_EQ(off.fallbacks(), 0u) << declined.reason;
    ai::Bot on(discounts(1.0));
    const ai::BotChoice used = on.decide(gs, Side::A);
    const auto* u = std::get_if<action::UseStratagem>(&used.action);
    ASSERT_NE(u, nullptr) << used.reason;
    EXPECT_EQ(u->stratagem, Stratagem::FireOverwatch);
    EXPECT_TRUE(u->discount.has_value());
    EXPECT_TRUE(validate_action(gs, Side::A, used.action).ok()) << used.reason;
    EXPECT_EQ(on.fallbacks(), 0u) << used.reason;
}
