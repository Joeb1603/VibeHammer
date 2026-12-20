// M150 (D-152): the bot and the rules that move out of sequence: it declines Skulking Horrors' optional move and
// Millennia of Experience and Overrun (every optional use and faction stratagem until M154, D-147), never takes the
// Normal move instead of a consolidation, and stops redeploying at Alien Cunning's decision (the first listed answer,
// D-136's way), so bot games with army rules on never stall.

#include <gtest/gtest.h>

#include <string>
#include <variant>
#include <vector>

#include <nlohmann/json.hpp>

#include "bot.hpp"
#include "bot_configs.hpp"
#include "core/engine/engine.hpp"
#include "support/army_rules_helpers.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::test;
using Json = nlohmann::json;

namespace {

Json legionaries() {
    return unit_json("chaos_chaos_space_marines/legionaries.json",
                     {{"Aspiring Champion", 1, {"Close combat weapon", "Bolt pistol", "Boltgun"}},
                      {"Legionary w/ boltgun", 4, {"Boltgun", "Bolt pistol", "Close combat weapon"}}},
                     30.0f);
}
Json termagants() {
    return unit_json("tyranids/termagants.json", {{"Termagants", 10, {"Fleshborer", "Chitinous claws and teeth"}}}, 20.0f);
}
Json genestealers() {
    return unit_json("tyranids/genestealers.json", {{"Genestealer", 5, {"Genestealers claws and talons"}}}, 40.0f);
}
Json hive_tyrant() {
    return unit_json("tyranids/hive_tyrant.json",
                     {{"Hive Tyrant", 1, {"Heavy venom cannon", "Monstrous bonesword and lash whip"}}}, 45.0f);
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

template <typename Stop, typename Hook>
void drive(GameState& gs, Stop stop, Hook hook) {
    for (int i = 0; i < 800 && gs.pending && !stop(gs); ++i) {
        hook(gs);
        if (stop(gs)) return;
        apply_action_paced(gs, decider(gs), neutral(gs));
    }
    ASSERT_TRUE(stop(gs)) << (gs.pending ? describe(gs, *gs.pending) : std::string("no decision"));
}

std::vector<GameEvent> paced(GameState& gs, const GameAction& a) {
    ScriptedDice none{std::vector<int>{}};
    return apply_action_paced(gs, gs.pending->side, a, none);
}

}  // namespace

namespace {

// Side A's Legionaries end a Normal move 12" from the Termagants, and Skulking Horrors' window opens for side B.
GameState skulking_horrors_window() {
    GameState gs = build(with_stock_rules(small_battle({legionaries()}, {termagants()})));
    Unit& gants = unit_with(gs, Side::B, "Termagants");
    Unit& legion = unit_with(gs, Side::A, "Aspiring Champion");
    row_at(gants, 20, 30, +1);
    row_below(legion, gants.models.front(), 12.0f);
    const UnitId lid = legion.id;
    start_game_paced(gs);
    drive(gs, [](const GameState& g) { return std::holds_alternative<decision::MoveUnits>(g.pending->kind); },
          [](GameState&) {});
    paced(gs, action::StartMove{lid, MoveType::Normal});
    std::vector<std::pair<ModelId, Position>> to;
    for (const Model& m : gs.find_unit(lid)->models) to.emplace_back(m.id, Position{m.position.x, m.position.y + in(5.0f), 0});
    for (const auto& [id, p] : to) paced(gs, action::ProposeModelMove{id, {p}});
    paced(gs, action::CommitUnitMove{});
    return gs;
}

}  // namespace

TEST(M150_Bot, ItDeclinesSkulkingHorrorsMove) {
    // The M168b bot: its playouts end with the phase (D-156), before the Legionaries shoot, so the move only spends the
    // use. M169's turn horizon takes it (D176_TurnHorizon below).
    const GameState gs = skulking_horrors_window();
    ASSERT_TRUE(window_pending(gs)) << describe(gs, *gs.pending);
    ASSERT_EQ(gs.pending->side, Side::B);
    wh40k::ai::Bot bot(without_m169());
    const wh40k::ai::BotChoice c = bot.decide(gs, Side::B);
    ASSERT_FALSE(c.stopped) << c.reason;
    EXPECT_TRUE(std::holds_alternative<action::DeclineStratagems>(c.action)) << c.reason;
}

TEST(D176_TurnHorizon, TheBotMakesSkulkingHorrorsMoveBeforeTheLegionariesShoot) {
    // M169 (D-176 section 5): with the playouts to the end of the turn the Legionaries' shooting is in them, and the
    // Termagants' move before it shows its worth: the default bot uses the rule.
    const GameState gs = skulking_horrors_window();
    ASSERT_TRUE(window_pending(gs)) << describe(gs, *gs.pending);
    wh40k::ai::Bot bot;
    const wh40k::ai::BotChoice c = bot.decide(gs, Side::B);
    ASSERT_FALSE(c.stopped) << c.reason;
    const auto* use = std::get_if<action::UseRule>(&c.action);
    ASSERT_NE(use, nullptr) << c.reason;
    EXPECT_TRUE(validate_action(gs, Side::B, c.action).ok()) << c.reason;
    EXPECT_NE(c.reason.find("Chooser: Skulking Horrors"), std::string::npos) << c.reason;
    // Only the turn horizon changes the answer: with chooser_turn 0 alone the bot declines.
    wh40k::ai::BotConfig phase_only;
    phase_only.move.chooser_turn = 0.0;
    const wh40k::ai::BotChoice p = wh40k::ai::Bot(phase_only).decide(gs, Side::B);
    EXPECT_TRUE(std::holds_alternative<action::DeclineStratagems>(p.action)) << p.reason;
}

TEST(M150_Bot, ItStopsRedeployingAtAlienCunning) {
    const ArmyList tyr = taking(tyranids_strike_force(), 4, "Alien Cunning", "Hive Tyrant");
    Json bearer = hive_tyrant();
    bearer["enhancement"] = Json{{"name", "Alien Cunning"}};
    GameState gs = build(with_stock_rules(small_battle({legionaries()}, {bearer, termagants()}), csm_strike_force(), tyr));
    start_game_paced(gs);
    drive(gs, [](const GameState& g) { return std::holds_alternative<decision::Redeploy>(g.pending->kind); },
          [](GameState&) {});
    ASSERT_TRUE(gs.pending && std::holds_alternative<decision::Redeploy>(gs.pending->kind));
    wh40k::ai::Bot bot;
    const wh40k::ai::BotChoice c = bot.decide(gs, Side::B);
    ASSERT_FALSE(c.stopped) << c.reason;
    EXPECT_EQ(c.action, legal_actions(gs, Side::B).front()) << c.reason;
    EXPECT_EQ(c.action, GameAction(action::Redeploy{std::nullopt, false}));
}

TEST(M150_Bot, ItConsolidatesWithoutOverrunOrItsNormalMove) {
    GameState gs = build(with_stock_rules(small_battle({legionaries()}, {genestealers(), hive_tyrant()})));
    Unit& legion = unit_with(gs, Side::A, "Aspiring Champion");
    Unit& st = unit_with(gs, Side::B, "Genestealer");
    row_at(legion, 20, 30, +1);
    row_below(st, legion.models.front(), 1.0f);
    row_at(unit_with(gs, Side::B, "Hive Tyrant"), 20, 22, -1);
    start_game_paced(gs);
    drive(gs, [](const GameState& g) {
              return std::holds_alternative<decision::Consolidate>(g.pending->kind) && g.pending->side == Side::B;
          },
          [](GameState& g) {
              if (phase_of(g.flow.stage) == Phase::Fight) g.command_points = {2, 2};
          });
    bool overrun = false;
    for (const GameAction& a : legal_actions(gs, Side::B)) overrun = overrun || std::holds_alternative<action::UseStratagem>(a);
    ASSERT_TRUE(overrun);
    wh40k::ai::Bot bot;
    const wh40k::ai::BotChoice c = bot.decide(gs, Side::B);
    ASSERT_FALSE(c.stopped) << c.reason;
    EXPECT_FALSE(std::holds_alternative<action::UseStratagem>(c.action)) << c.reason;
    if (const auto* s = std::get_if<action::StartConsolidation>(&c.action)) EXPECT_FALSE(s->normal_move);
    EXPECT_TRUE(validate_action(gs, Side::B, c.action).ok());
}
