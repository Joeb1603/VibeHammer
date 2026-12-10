// M148 (D-150): the bot and the records' triggered rules: it declines every optional use (UseRule) until M154 (D-147),
// answering each window that offers one legally, and answers a mandatory selection or choice with its first listed answer
// (D-136's way), so bot games with army rules on never stall.

#include <gtest/gtest.h>

#include <string>
#include <variant>
#include <vector>

#include <nlohmann/json.hpp>

#include "bot.hpp"
#include "core/engine/engine.hpp"
#include "support/army_rules_helpers.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::test;
using Json = nlohmann::json;

namespace {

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

// A game with the stock lists' rules (the Legionaries 12" below the Termagants and the Genestealers), played paced to
// `stop`.
template <typename Stop>
GameState played_to(Stop stop) {
    GameState gs = build(with_stock_rules(small_battle(
        {unit_json("chaos_chaos_space_marines/legionaries.json",
                   {{"Aspiring Champion", 1, {"Close combat weapon", "Bolt pistol", "Boltgun"}},
                    {"Legionary w/ boltgun", 4, {"Boltgun", "Bolt pistol", "Close combat weapon"}}},
                   30.0f)},
        {unit_json("tyranids/termagants.json", {{"Termagants", 10, {"Fleshborer", "Chitinous claws and teeth"}}}, 20.0f),
         unit_json("tyranids/genestealers.json", {{"Genestealer", 5, {"Genestealers claws and talons"}}}, 40.0f)})));
    Unit& gants = unit_with(gs, Side::B, "Termagants");
    row_at(gants, 20, 30, +1);
    row_below(unit_with(gs, Side::A, "Aspiring Champion"), gants.models.front(), 12.0f);
    start_game_paced(gs);
    for (int guard = 0; guard < 400 && gs.pending && !stop(gs); ++guard) {
        apply_action_paced(gs, decider(gs), neutral(gs));
    }
    EXPECT_TRUE(stop(gs));
    return gs;
}

}  // namespace

TEST(M148_Bot, ItSelectsTheFirstListedFocusOfHatred) {
    const GameState gs = played_to([](const GameState& g) {
        return std::holds_alternative<decision::SelectRuleTargets>(g.pending->kind) && g.pending->side == Side::A;
    });
    const std::vector<GameAction> legal = legal_actions(gs, Side::A);
    ASSERT_EQ(legal.size(), 2u);
    wh40k::ai::Bot bot;
    const wh40k::ai::BotChoice c = bot.decide(gs, Side::A);
    ASSERT_FALSE(c.stopped) << c.reason;
    EXPECT_EQ(c.action, legal.front()) << c.reason;
}

TEST(M148_Bot, ItDeclinesADarkPact) {
    GameState gs = played_to([](const GameState& g) {
        return std::holds_alternative<decision::Shoot>(g.pending->kind) && g.pending->side == Side::A;
    });
    gs.command_points = {0, 0};
    const Unit& legion = unit_with(gs, Side::A, "Aspiring Champion");
    action::Shoot shoot{legion.id, ShootingType::Normal, {}};
    for (const Model& m : legion.models) {
        shoot.shots.push_back(ShotDeclaration{m.id, weapon_index(m, "Boltgun"), 0, unit_with(gs, Side::B, "Termagants").id});
    }
    ScriptedDice none{std::vector<int>{}};
    apply_action_paced(gs, Side::A, shoot, none);
    ASSERT_TRUE(window_pending(gs));
    ASSERT_FALSE(window_info(gs)->rule_options.empty());
    wh40k::ai::Bot bot;
    const wh40k::ai::BotChoice c = bot.decide(gs, Side::A);
    ASSERT_FALSE(c.stopped) << c.reason;
    EXPECT_EQ(c.action, GameAction{action::DeclineStratagems{}}) << c.reason;
}
