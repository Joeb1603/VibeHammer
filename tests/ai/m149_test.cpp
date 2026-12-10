// M149 (D-151): the bot and the faction stratagems: it declines every faction stratagem and every 15.01.01 cost change
// until M154 (D-147), answering each window that offers one legally, and answers a heal's model and a returned model's
// set-up with the first listed answer (D-136's way), so bot games with army rules on never stall. Its use of the core
// ten is as before.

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
Json hive_tyrant() {
    return unit_json("tyranids/hive_tyrant.json",
                     {{"Hive Tyrant", 1, {"Heavy venom cannon", "Monstrous bonesword and lash whip"}}}, 45.0f);
}
Json chaos_lord() {
    return unit_json("chaos_chaos_space_marines/chaos_lord.json", {{"Chaos Lord", 1, {"Plasma pistol", "Astartes chainblade"}}},
                     30.0f);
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

bool window_at(const GameState& gs, WindowTiming timing, Side side) {
    return window_pending(gs) && window_info(gs)->timing == timing && gs.pending->side == side;
}

bool uses_a_stratagem(const std::vector<GameAction>& legal, bool discounted_only) {
    for (const GameAction& a : legal) {
        const auto* u = std::get_if<action::UseStratagem>(&a);
        if (u != nullptr && (!discounted_only || u->discount)) return true;
    }
    return false;
}

}  // namespace

TEST(M149_Bot, ItDeclinesAFactionStratagemsWindow) {
    // Side B's Command phase: Endless Swarm at the Termagants (6 models destroyed), with its cost change too.
    Json scenario = with_stock_rules(small_battle({legionaries()}, {termagants(), hive_tyrant()}));
    scenario["first_turn"] = "B";
    GameState gs = build(scenario);
    Unit& gants = unit_with(gs, Side::B, "Termagants");
    row_at(gants, 20, 30, -1);
    row_at(unit_with(gs, Side::B, "Hive Tyrant"), 20.0f, 36.0f, -1);
    for (int i = 0; i < 6; ++i) {
        gants.destroyed_models.push_back(gants.models.back());
        gants.models.pop_back();
    }
    start_game_paced(gs);
    drive(gs, [](const GameState& g) { return window_at(g, WindowTiming::CommandAbilities, Side::B); },
          [](GameState& g) {
              if (phase_of(g.flow.stage) == Phase::Command) g.command_points = {0, 1};
              if (roll_pending(g) && roll_dice_info(g)->roll == RollKind::BattleShock) {
                  const auto& r = std::get<decision::RollDice>(g.pending->kind);
                  ScriptedDice sixes{std::vector<int>(static_cast<std::size_t>(roll_dice_info(g)->dice), 6)};
                  apply_action_paced(g, g.pending->side, action::RollDice{r.roll, r.unit}, sixes);
              }
          });
    ASSERT_TRUE(uses_a_stratagem(legal_actions(gs, Side::B), false));
    ASSERT_TRUE(uses_a_stratagem(legal_actions(gs, Side::B), true));
    // M154 (D-156): the M149 bot (the army rules' keys off); with them on the chooser takes Endless Swarm
    // (M154_Chooser.ItReturnsTermagantsWithEndlessSwarmForLessCp).
    wh40k::ai::Bot bot(wh40k::test::without_army_rule_play());
    const wh40k::ai::BotChoice c = bot.decide(gs, Side::B);
    ASSERT_FALSE(c.stopped) << c.reason;
    EXPECT_FALSE(std::holds_alternative<action::UseStratagem>(c.action)) << c.reason;
    EXPECT_TRUE(validate_action(gs, Side::B, c.action).ok());
}

TEST(M149_Bot, ItTakesNoStratagemAtTheShootStepPaidOnlyWithACostChange) {
    // Side A's Shoot step at 0 CP: Let the Galaxy Burn only with Lord of Chaos's change. The bot shoots or ends.
    GameState gs = build(with_stock_rules(small_battle({chaos_lord()}, {termagants()})));
    Unit& g = unit_with(gs, Side::B, "Termagants");
    row_at(g, 20, 30, +1);
    row_below(unit_with(gs, Side::A, "Chaos Lord"), g.models.front(), 8.0f);
    start_game_paced(gs);
    drive(gs, [](const GameState& x) { return std::holds_alternative<decision::Shoot>(x.pending->kind) && x.pending->side == Side::A; },
          [](GameState&) {});
    gs.command_points = {0, 0};
    ASSERT_TRUE(uses_a_stratagem(legal_actions(gs, Side::A), true));
    wh40k::ai::Bot bot;
    const wh40k::ai::BotChoice c = bot.decide(gs, Side::A);
    ASSERT_FALSE(c.stopped) << c.reason;
    EXPECT_FALSE(std::holds_alternative<action::UseStratagem>(c.action)) << c.reason;
}

TEST(M149_Bot, ItAnswersAHealsModelAndARevivedModelsSetUpWithTheFirstListed) {
    Json scenario = with_stock_rules(small_battle({legionaries()}, {termagants()}));
    add_test_record(scenario, Side::A, "d151_mend", {});
    GameState gs = build(std::move(scenario));
    Unit& legion = unit_with(gs, Side::A, "Aspiring Champion");
    legion.models[1].wounds_remaining = 1;
    legion.models[2].wounds_remaining = 1;
    legion.destroyed_models.push_back(legion.models[4]);
    legion.models.erase(legion.models.begin() + 4);
    start_game_paced(gs);
    drive(gs, [](const GameState& g) { return window_at(g, WindowTiming::CommandAbilities, Side::A); },
          [](GameState& g) {
              if (phase_of(g.flow.stage) == Phase::Command) g.command_points = {1, 0};
          });
    GameAction use = action::DeclineStratagems{};
    for (const GameAction& a : legal_actions(gs, Side::A)) {
        if (std::holds_alternative<action::UseStratagem>(a)) use = a;
    }
    ASSERT_TRUE(std::holds_alternative<action::UseStratagem>(use));
    ScriptedDice none{std::vector<int>{}};
    apply_action_paced(gs, Side::A, use, none);
    wh40k::ai::Bot bot;
    for (int step = 0; step < 2; ++step) {
        SCOPED_TRACE(step);
        ASSERT_TRUE(std::holds_alternative<decision::HealWound>(gs.pending->kind) ||
                    std::holds_alternative<decision::ReturnModel>(gs.pending->kind))
            << describe(gs, *gs.pending);
        const std::vector<GameAction> legal = legal_actions(gs, Side::A);
        const wh40k::ai::BotChoice c = bot.decide(gs, Side::A);
        ASSERT_FALSE(c.stopped) << c.reason;
        EXPECT_EQ(c.action, legal.front()) << c.reason;
        apply_action_paced(gs, Side::A, c.action, none);
    }
    EXPECT_EQ(unit_with(gs, Side::A, "Aspiring Champion").models.size(), 5u);
}
