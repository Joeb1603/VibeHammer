// M151 (D-153): the bot and the long tail: it selects Hyper Adaptations' first listed option at the start of the first
// battle round (D-136's way), declines Death Frenzy and Black Crusade (every faction stratagem until M154, D-147) and
// makes the fight on death roll (app 05.04.05) when it comes, so bot games with army rules on never stall.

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

Json legionaries() {
    return unit_json("chaos_chaos_space_marines/legionaries.json",
                     {{"Aspiring Champion", 1, {"Close combat weapon", "Bolt pistol", "Boltgun"}},
                      {"Legionary w/ boltgun", 4, {"Boltgun", "Bolt pistol", "Close combat weapon"}}},
                     30.0f);
}
Json chaos_lord() {
    return unit_json("chaos_chaos_space_marines/chaos_lord.json", {{"Chaos Lord", 1, {"Plasma pistol", "Astartes chainblade"}}},
                     20.0f);
}
Json termagants() {
    return unit_json("tyranids/termagants.json", {{"Termagants", 10, {"Fleshborer", "Chitinous claws and teeth"}}}, 20.0f);
}
Json genestealers() {
    return unit_json("tyranids/genestealers.json", {{"Genestealer", 5, {"Genestealers claws and talons"}}}, 40.0f);
}

GameAction neutral(const GameState& gs) {
    const DecisionKind& k = gs.pending->kind;
    if (const auto* r = std::get_if<decision::RollDice>(&k)) return action::RollDice{r->roll, r->unit};
    if (std::holds_alternative<decision::UseStratagems>(k)) return action::DeclineStratagems{};
    if (std::holds_alternative<decision::PreBattleAbilities>(k)) return unrecorded_pre_battle_answer(gs).value();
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

std::vector<GameEvent> paced(GameState& gs, const GameAction& a, std::vector<int> faces = {}) {
    ScriptedDice dice{std::move(faces)};
    return apply_action_paced(gs, gs.pending->side, a, dice);
}

bool rolling(const GameState& gs, RollKind kind) {
    return roll_pending(gs) && std::get<decision::RollDice>(gs.pending->kind).roll == kind;
}

}  // namespace

TEST(M151_Bot, ItSelectsTheFirstListedHyperAdaptation) {
    GameState gs = build(with_stock_rules(small_battle({legionaries()}, {termagants()})));
    start_game_paced(gs);
    drive(gs, [](const GameState& g) { return std::holds_alternative<decision::ChooseRuleOption>(g.pending->kind); },
          [](GameState&) {});
    ASSERT_EQ(gs.pending->side, Side::B);
    wh40k::ai::Bot bot;
    const wh40k::ai::BotChoice c = bot.decide(gs, Side::B);
    ASSERT_FALSE(c.stopped) << c.reason;
    EXPECT_EQ(c.action, GameAction(action::ChooseRuleOption{0})) << c.reason;
}

TEST(M151_Bot, ItDeclinesDeathFrenzyAndMakesTheFightOnDeathRoll) {
    GameState gs = build(with_stock_rules(small_battle({chaos_lord()}, {genestealers()})));
    Unit& st = unit_with(gs, Side::B, "Genestealer");
    Unit& lord = unit_with(gs, Side::A, "Chaos Lord");
    row_at(st, 20, 30, +1);
    row_below(lord, st.models.front(), 1.0f);
    const UnitId lid = lord.id;
    const UnitId sid = st.id;
    start_game_paced(gs);
    drive(gs, [](const GameState& g) { return std::holds_alternative<decision::DeclareMeleeAttacks>(g.pending->kind); },
          [lid](GameState& g) {
              if (phase_of(g.flow.stage) == Phase::Charge) {
                  g.find_unit(lid)->turn_flags.made_charge_move = true;
                  g.command_points = {0, 1};
              }
          });
    paced(gs, neutral_action(gs));
    for (int i = 0; i < 12 && window_pending(gs) && window_info(gs)->timing != WindowTiming::AfterTargetsSelected; ++i) {
        paced(gs, action::DeclineStratagems{});
    }
    ASSERT_TRUE(window_pending(gs)) << describe(gs, *gs.pending);
    ASSERT_EQ(gs.pending->side, Side::B);
    wh40k::ai::Bot bot;
    const wh40k::ai::BotChoice declined = bot.decide(gs, Side::B);
    ASSERT_FALSE(declined.stopped) << declined.reason;
    EXPECT_TRUE(std::holds_alternative<action::DeclineStratagems>(declined.action)) << declined.reason;
    // Used all the same: the bot makes the D6 that follows.
    action::UseStratagem use{};
    for (const GameAction& a : legal_actions(gs, Side::B)) {
        if (const auto* u = std::get_if<action::UseStratagem>(&a); u != nullptr && u->unit == sid) use = *u;
    }
    ASSERT_EQ(use.unit, sid);
    paced(gs, use);
    drive(gs, [](const GameState& g) { return rolling(g, RollKind::Hit); }, [](GameState&) {});
    paced(gs, neutral(gs), {6, 6, 6, 6, 1, 1, 1});
    drive(gs, [](const GameState& g) { return rolling(g, RollKind::Wound); }, [](GameState&) {});
    paced(gs, neutral(gs), {6, 6, 6, 6});
    drive(gs, [](const GameState& g) { return rolling(g, RollKind::Save); }, [](GameState&) {});
    paced(gs, neutral(gs), {1, 1, 1, 1});
    drive(gs, [](const GameState& g) { return rolling(g, RollKind::FightOnDeath); }, [](GameState&) {});
    const wh40k::ai::BotChoice c = bot.decide(gs, Side::B);
    ASSERT_FALSE(c.stopped) << c.reason;
    EXPECT_TRUE(std::holds_alternative<action::RollDice>(c.action)) << c.reason;
    EXPECT_TRUE(validate_action(gs, Side::B, c.action).ok());
}
