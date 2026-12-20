// M154 (D-156): the bot for army rules. The chooser (normal/rule_chooser.hpp) simulates each army-rules answer of a
// decision and takes the best when it beats the policy's own; the keys off reproduce M147-M153's answers; the odds read
// the records only with the army_rule_odds key on and records in play (analysis::OddsCache::set_records), so the off
// path reads the datasheets as before.

#include <gtest/gtest.h>

#include <string>
#include <variant>
#include <vector>

#include <nlohmann/json.hpp>

#include "analysis/odds.hpp"
#include "analysis/threat.hpp"
#include "bot.hpp"
#include "bot_configs.hpp"
#include "core/engine/engine.hpp"
#include "core/rules/record_effects.hpp"
#include "core/state/stratagems.hpp"
#include "normal/rule_chooser.hpp"
#include "support/army_rules_helpers.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::test;
using Json = nlohmann::json;
namespace ai = wh40k::ai;

namespace {

ai::BotConfig keys(double on) {
    ai::BotConfig c;
    c.move.army_rule_odds = on;
    c.move.rule_uses = on;
    c.move.faction_stratagems = on;
    c.move.stratagem_discounts = on;
    c.move.rule_choices = on;
    return c;
}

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

// M147's window: side A's Havocs (with the test-only Sure Shot: set a hit roll's die to 6, once per turn) have fired
// four lascannons at the Termagants 12" away and rolled `faces` to hit; the window just after the roll, at 0 CP.
GameState sure_shot_window(std::vector<int> faces) {
    Json scenario = with_m147_rules(small_battle(
        {unit_json("chaos_chaos_space_marines/havocs.json",
                   {{"Havoc Champion", 1, {"Plasma gun", "Astartes chainsword"}},
                    {"Havoc w/ lascannon", 4, {"Havoc lascannon", "Close combat weapon"}}},
                   30.0f)},
        {termagants()}));
    add_test_record(scenario, Side::A, "d149_sure_shot", {"Havocs"});
    GameState gs = build(scenario);
    Unit& gants = unit_with(gs, Side::B, "Termagants");
    row_at(gants, 20, 30, +1);
    row_below(unit_with(gs, Side::A, "Havoc Champion"), gants.models.front(), 12.0f);
    start_game_paced(gs);
    for (int guard = 0; guard < 200 && !std::holds_alternative<decision::Shoot>(gs.pending->kind); ++guard) {
        apply_action_paced(gs, decider(gs), neutral(gs));
    }
    gs.command_points = {0, 0};
    Unit& havoc = unit_with(gs, Side::A, "Havoc Champion");
    action::Shoot shoot{havoc.id, ShootingType::Normal, {}};
    for (const Model& m : havoc.models) {
        if (m.type_name == "Havoc w/ lascannon") {
            shoot.shots.push_back(ShotDeclaration{m.id, weapon_index(m, "Havoc lascannon"), 0, gants.id});
        }
    }
    ScriptedDice dice{std::move(faces)};
    apply_action_paced(gs, Side::A, shoot, dice);
    apply_action_paced(gs, Side::A, action::RollDice{RollKind::Hit, havoc.id}, dice);
    EXPECT_TRUE(window_pending(gs));
    return gs;
}

// M149's window: side B's Command phase, Endless Swarm offered at the Termagants (6 of 10 destroyed), with Will of the
// Hive Mind's cost change too, at `cp` CP.
GameState endless_swarm_window(int cp) {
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
          [cp](GameState& g) {
              if (phase_of(g.flow.stage) == Phase::Command) g.command_points = {0, cp};
              if (roll_pending(g) && roll_dice_info(g)->roll == RollKind::BattleShock) {
                  const auto& r = std::get<decision::RollDice>(g.pending->kind);
                  ScriptedDice sixes{std::vector<int>(static_cast<std::size_t>(roll_dice_info(g)->dice), 6)};
                  apply_action_paced(g, g.pending->side, action::RollDice{r.roll, r.unit}, sixes);
              }
          });
    return gs;
}

bool is_record_stratagem(const GameAction& a) {
    const auto* u = std::get_if<action::UseStratagem>(&a);
    return u != nullptr && stratagem_record(u->stratagem).has_value();
}

}  // namespace

// ---- the chooser takes a clearly good use and declines a clearly bad one ----

TEST(M154_Chooser, ItSetsAMissedHitToSix) {
    const GameState gs = sure_shot_window({2, 2, 3, 4});
    ASSERT_FALSE(window_info(gs)->rule_options.empty());
    ai::Bot bot(keys(1.0));
    const ai::BotChoice c = bot.decide(gs, Side::A);
    ASSERT_FALSE(c.stopped) << c.reason;
    const auto* use = std::get_if<action::UseRule>(&c.action);
    ASSERT_NE(use, nullptr) << c.reason;
    ASSERT_EQ(use->dice.size(), 1u);
    EXPECT_LE(window_info(gs)->faces.at(use->dice.front()), 2) << "a missed hit, not a hit";
    EXPECT_TRUE(validate_action(gs, Side::A, c.action).ok()) << c.reason;
    EXPECT_NE(c.reason.find("Chooser"), std::string::npos) << c.reason;
}

TEST(M154_Chooser, ItDeclinesAChangeThatGainsNothing) {
    // Every lascannon hit: a 6 instead of a 5 changes nothing for it (no critical-hit ability), and spends the use.
    const GameState gs = sure_shot_window({5, 5, 5, 5});
    ASSERT_FALSE(window_info(gs)->rule_options.empty());
    ai::Bot bot(keys(1.0));
    const ai::BotChoice c = bot.decide(gs, Side::A);
    ASSERT_FALSE(c.stopped) << c.reason;
    EXPECT_TRUE(std::holds_alternative<action::DeclineStratagems>(c.action)) << c.reason;
}

TEST(M154_Chooser, ItReturnsTermagantsWithEndlessSwarmForLessCp) {
    const GameState gs = endless_swarm_window(1);
    ai::Bot bot(keys(1.0));
    const ai::BotChoice c = bot.decide(gs, Side::B);
    ASSERT_FALSE(c.stopped) << c.reason;
    ASSERT_TRUE(is_record_stratagem(c.action)) << c.reason;
    EXPECT_TRUE(std::get<action::UseStratagem>(c.action).discount.has_value()) << "15.01.01: Will of the Hive Mind";
    EXPECT_TRUE(validate_action(gs, Side::B, c.action).ok());
    // Without the cost-change key it pays the CP.
    ai::BotConfig no_discount = keys(1.0);
    no_discount.move.stratagem_discounts = 0.0;
    ai::Bot plain(no_discount);
    const ai::BotChoice p = plain.decide(gs, Side::B);
    ASSERT_TRUE(is_record_stratagem(p.action)) << p.reason;
    EXPECT_FALSE(std::get<action::UseStratagem>(p.action).discount.has_value());
}

TEST(M154_Chooser, ItSetsUpTheModelsItsStratagemReturns) {
    // After Endless Swarm the bot returns the Termagants where first listed, as the playouts that valued the use did
    // (app 01.02.03); the M149 bot (the keys off) answers the first listed: StopReturningModels.
    GameState gs = endless_swarm_window(1);
    ai::Bot bot(keys(1.0));
    const ai::BotChoice c = bot.decide(gs, Side::B);
    ASSERT_TRUE(is_record_stratagem(c.action)) << c.reason;
    ScriptedDice threes{std::vector<int>(12, 3)};
    apply_action_paced(gs, Side::B, c.action, threes);
    for (int i = 0; i < 12 && gs.pending && roll_pending(gs); ++i) {
        const auto& r = std::get<decision::RollDice>(gs.pending->kind);
        apply_action_paced(gs, gs.pending->side, action::RollDice{r.roll, r.unit}, threes);
    }
    ASSERT_TRUE(gs.pending && std::holds_alternative<decision::ReturnModel>(gs.pending->kind))
        << (gs.pending ? describe(gs, *gs.pending) : std::string("no decision"));
    ASSERT_EQ(gs.pending->side, Side::B);
    const std::vector<GameAction> legal = legal_actions(gs, Side::B);
    const ai::BotChoice on = bot.decide(gs, Side::B);
    ASSERT_FALSE(on.stopped) << on.reason;
    EXPECT_TRUE(std::holds_alternative<action::ReturnModel>(on.action)) << on.reason;
    EXPECT_TRUE(validate_action(gs, Side::B, on.action).ok()) << on.reason;
    const ai::BotChoice off = ai::Bot(keys(0.0)).decide(gs, Side::B);
    EXPECT_EQ(off.action, legal.front()) << off.reason;
}

TEST(M154_Chooser, ItDeclinesAStratagemWhoseEffectItCantSee) {
    // Side A's Movement phase starts with Black Crusade offered (1CP): its effects come after the phase (shooting after
    // an advance, [DEVASTATING WOUNDS]), so in the Movement phase's playout it only costs its CP.
    GameState gs = build(with_stock_rules(small_battle({legionaries()}, {termagants()})));
    Unit& legion = unit_with(gs, Side::A, "Aspiring Champion");
    row_at(unit_with(gs, Side::B, "Termagants"), 20, 30, +1);
    row_below(legion, unit_with(gs, Side::B, "Termagants").models.front(), 20.0f);
    start_game_paced(gs);
    drive(gs,
          [](const GameState& g) {
              return window_at(g, WindowTiming::StartOfPhase, Side::A) && phase_of(g.flow.stage) == Phase::Movement;
          },
          [](GameState& g) {
              if (phase_of(g.flow.stage) == Phase::Command) g.command_points = {2, 0};
          });
    bool offered = false;
    for (const GameAction& a : legal_actions(gs, Side::A)) offered = offered || is_record_stratagem(a);
    ASSERT_TRUE(offered);
    ai::Bot bot(keys(1.0));
    const ai::BotChoice c = bot.decide(gs, Side::A);
    ASSERT_FALSE(c.stopped) << c.reason;
    EXPECT_TRUE(std::holds_alternative<action::DeclineStratagems>(c.action)) << c.reason;
}

// ---- each kind of decision answered legally; the keys off reproduce M147-M153's answers ----

TEST(M154_Keys, OffTheBotDeclinesAsBefore) {
    const GameState shot = sure_shot_window({2, 2, 3, 4});
    const ai::BotChoice a = ai::Bot(keys(0.0)).decide(shot, Side::A);
    EXPECT_TRUE(std::holds_alternative<action::DeclineStratagems>(a.action)) << a.reason;  // M147
    const GameState swarm = endless_swarm_window(1);
    const ai::BotChoice b = ai::Bot(keys(0.0)).decide(swarm, Side::B);
    EXPECT_FALSE(std::holds_alternative<action::UseStratagem>(b.action)) << b.reason;  // M149
    EXPECT_TRUE(validate_action(swarm, Side::B, b.action).ok());
}

TEST(M154_Keys, AChoiceIsTheFirstListedOffAndLegalOn) {
    // M151's Hyper Adaptations at the start of the first battle round (ChooseRuleOption).
    GameState gs = build(with_stock_rules(small_battle({legionaries()}, {termagants()})));
    start_game_paced(gs);
    drive(gs, [](const GameState& g) { return std::holds_alternative<decision::ChooseRuleOption>(g.pending->kind); },
          [](GameState&) {});
    ASSERT_EQ(gs.pending->side, Side::B);
    const ai::BotChoice off = ai::Bot(keys(0.0)).decide(gs, Side::B);
    EXPECT_EQ(off.action, GameAction(action::ChooseRuleOption{0})) << off.reason;
    const ai::BotChoice on = ai::Bot(keys(1.0)).decide(gs, Side::B);
    ASSERT_FALSE(on.stopped) << on.reason;
    EXPECT_TRUE(std::holds_alternative<action::ChooseRuleOption>(on.action)) << on.reason;
    EXPECT_TRUE(validate_action(gs, Side::B, on.action).ok()) << on.reason;
}

TEST(M154_Keys, ASelectionIsTheFirstListedOffAndLegalOn) {
    // M148's Focus of Hatred at the start of side A's Command phase (SelectRuleTargets).
    GameState gs = build(with_stock_rules(small_battle(
        {legionaries()},
        {termagants(), unit_json("tyranids/genestealers.json", {{"Genestealer", 5, {"Genestealers claws and talons"}}}, 40.0f)})));
    Unit& gants = unit_with(gs, Side::B, "Termagants");
    row_at(gants, 20, 30, +1);
    row_below(unit_with(gs, Side::A, "Aspiring Champion"), gants.models.front(), 12.0f);
    start_game_paced(gs);
    drive(gs,
          [](const GameState& g) {
              return std::holds_alternative<decision::SelectRuleTargets>(g.pending->kind) && g.pending->side == Side::A;
          },
          [](GameState&) {});
    const std::vector<GameAction> legal = legal_actions(gs, Side::A);
    const ai::BotChoice off = ai::Bot(keys(0.0)).decide(gs, Side::A);
    EXPECT_EQ(off.action, legal.front()) << off.reason;
    const ai::BotChoice on = ai::Bot(keys(1.0)).decide(gs, Side::A);
    ASSERT_FALSE(on.stopped) << on.reason;
    EXPECT_TRUE(validate_action(gs, Side::A, on.action).ok()) << on.reason;
}

TEST(M154_Keys, TheShootStepAndTheConsolidateStepAreAnsweredLegally) {
    // M149's Shoot step (Let the Galaxy Burn, paid with Lord of Chaos's change at 0 CP).
    {
        GameState gs = build(with_stock_rules(small_battle(
            {unit_json("chaos_chaos_space_marines/chaos_lord.json", {{"Chaos Lord", 1, {"Plasma pistol", "Astartes chainblade"}}},
                       30.0f)},
            {termagants()})));
        Unit& g = unit_with(gs, Side::B, "Termagants");
        row_at(g, 20, 30, +1);
        row_below(unit_with(gs, Side::A, "Chaos Lord"), g.models.front(), 8.0f);
        start_game_paced(gs);
        drive(gs,
              [](const GameState& x) {
                  return std::holds_alternative<decision::Shoot>(x.pending->kind) && x.pending->side == Side::A;
              },
              [](GameState&) {});
        gs.command_points = {0, 0};
        const ai::BotChoice c = ai::Bot(keys(1.0)).decide(gs, Side::A);
        ASSERT_FALSE(c.stopped) << c.reason;
        EXPECT_TRUE(validate_action(gs, Side::A, c.action).ok()) << c.reason;
    }
    // M150's Consolidate step (Overrun offered).
    {
        GameState gs = build(with_stock_rules(small_battle(
            {legionaries()},
            {unit_json("tyranids/genestealers.json", {{"Genestealer", 5, {"Genestealers claws and talons"}}}, 40.0f),
             hive_tyrant()})));
        Unit& legion = unit_with(gs, Side::A, "Aspiring Champion");
        Unit& st = unit_with(gs, Side::B, "Genestealer");
        row_at(legion, 20, 30, +1);
        row_below(st, legion.models.front(), 1.0f);
        row_at(unit_with(gs, Side::B, "Hive Tyrant"), 20, 22, -1);
        start_game_paced(gs);
        drive(gs,
              [](const GameState& g) {
                  return std::holds_alternative<decision::Consolidate>(g.pending->kind) && g.pending->side == Side::B;
              },
              [](GameState& g) {
                  if (phase_of(g.flow.stage) == Phase::Fight) g.command_points = {2, 2};
              });
        const ai::BotChoice c = ai::Bot(keys(1.0)).decide(gs, Side::B);
        ASSERT_FALSE(c.stopped) << c.reason;
        EXPECT_TRUE(validate_action(gs, Side::B, c.action).ok()) << c.reason;
        // Overrun's +3" or Normal move instead is positional: the material playouts can't see it (D-156).
        EXPECT_FALSE(std::holds_alternative<action::UseStratagem>(c.action)) << c.reason;
    }
}

// ---- the chooser's mechanism (D-156) ----

TEST(D156_Chooser, ItWeighsOneAnswerPerRollChangeAndIsDeterministic) {
    const GameState gs = sure_shot_window({2, 2, 3, 4});
    const std::vector<GameAction> legal = legal_actions(gs, Side::A);
    std::size_t listed = 0;
    for (const GameAction& a : legal) listed += std::holds_alternative<action::UseRule>(a) ? 1 : 0;
    ASSERT_GT(listed, 1u);  // one answer per die
    const std::vector<GameAction> answers =
        ai::normal::chooser_answers(gs, legal, action::DeclineStratagems{}, keys(1.0).move);
    ASSERT_EQ(answers.size(), 1u);
    const auto& use = std::get<action::UseRule>(answers.front());
    EXPECT_EQ(window_info(gs)->faces.at(use.dice.front()), 2);  // the lowest face
    const auto v1 = ai::normal::simulated_value(gs, Side::A, answers.front(), std::nullopt, 7, 4);
    const auto v2 = ai::normal::simulated_value(gs, Side::A, answers.front(), std::nullopt, 7, 4);
    ASSERT_TRUE(v1.has_value());
    EXPECT_EQ(*v1, *v2);
    EXPECT_FALSE(ai::normal::simulated_value(gs, Side::B, answers.front(), std::nullopt, 7, 4).has_value())
        << "not side B's decision";
}

TEST(D156_Chooser, ItNeverRunsWithoutArmyRules) {
    GameState gs = build(small_battle({legionaries()}, {termagants()}));
    start_game_paced(gs);
    for (int i = 0; i < 300 && gs.pending; ++i) {
        const std::vector<GameAction> legal = legal_actions(gs, gs.pending->side);
        EXPECT_FALSE(ai::normal::chooser_applies(gs, legal, keys(1.0).move)) << describe(gs, *gs.pending);
        apply_action_paced(gs, decider(gs), neutral(gs));
    }
}

TEST(D156_Odds, TheRecordsReachTheHypotheticalVolleysOnlyWithTheKey) {
    // Synapse (22.01's aura): +1 S to the Termagants' melee attacks within the Hive Tyrant's 6".
    const auto placed = [](GameState gs) {
        row_at(unit_with(gs, Side::B, "Termagants"), 20, 30, -1);
        row_at(unit_with(gs, Side::B, "Hive Tyrant"), 20.0f, 33.0f, -1);
        return gs;
    };
    GameState gs = placed(build(with_stock_rules(small_battle({legionaries()}, {termagants(), hive_tyrant()}))));
    GameState plain_state = placed(build(small_battle({legionaries()}, {termagants(), hive_tyrant()})));
    ASSERT_TRUE(records_in_play(gs));
    EXPECT_EQ(ai::analysis::records_view(gs, 0.0), nullptr);
    EXPECT_EQ(ai::analysis::records_view(gs, 1.0), &gs);
    EXPECT_EQ(ai::analysis::records_view(plain_state, 1.0), nullptr) << "no records in play";

    const Unit& gants = unit_with(gs, Side::B, "Termagants");
    const Unit& legion = unit_with(gs, Side::A, "Aspiring Champion");
    ai::analysis::OddsCache off;
    ai::analysis::OddsCache on;
    on.set_records(ai::analysis::records_view(gs, 1.0));
    const ai::analysis::Volley before = ai::analysis::unit_melee_volley(off, gants, legion);
    const ai::analysis::Volley after = ai::analysis::unit_melee_volley(on, gants, legion);
    ASSERT_FALSE(before.empty());
    ASSERT_FALSE(after.empty());
    EXPECT_EQ(after.front().profile.strength, before.front().profile.strength + 1);
    // The off path is the datasheets': the same volley as in a game without army rules.
    ai::analysis::OddsCache plain;
    const ai::analysis::Volley bare = ai::analysis::unit_melee_volley(
        plain, unit_with(plain_state, Side::B, "Termagants"), unit_with(plain_state, Side::A, "Aspiring Champion"));
    EXPECT_EQ(bare, before);
}

TEST(D156_Odds, AMandatoryRerollOfOnesIsPricedOnlyWithTheRecords) {
    // M147's test-only Relentless: re-roll hit and wound rolls of 1 (mandatory) for the Legionaries.
    Json scenario = with_m147_rules(small_battle({legionaries()}, {termagants()}));
    add_test_record(scenario, Side::A, "d149_relentless", {"Legionaries"});
    GameState gs = build(scenario);
    Unit& gants = unit_with(gs, Side::B, "Termagants");
    row_at(gants, 20, 30, +1);
    Unit& legion = unit_with(gs, Side::A, "Aspiring Champion");
    row_below(legion, gants.models.front(), 12.0f);
    const AttackProfile p = attack_profile(gs, model_of(legion, "Legionary w/ boltgun"), "Boltgun", gants,
                                           AttackContext{AttackType::Shooting, false});
    ASSERT_FALSE(p.roll_rules.empty());
    AttackProfile bare = p;
    bare.roll_rules.clear();
    ai::analysis::OddsCache off;
    ai::analysis::OddsCache on;
    on.set_records(&gs);
    const ai::analysis::HitWoundOdds a = off.hit_wound(p, 3);
    const ai::analysis::HitWoundOdds b = on.hit_wound(p, 3);
    const ai::analysis::HitWoundOdds c = off.hit_wound(bare, 3);  // without the records: M153's odds
    EXPECT_EQ(a.hit, c.hit);
    EXPECT_EQ(a.wound, c.wound);
    EXPECT_NEAR(b.hit, a.hit + a.hit / 6.0, 1e-12);  // a 1 (1 in 6) rolled again
    EXPECT_NEAR(b.wound, a.wound + a.wound / 6.0, 1e-12);
}

TEST(D156_Keys, TheDefaultsAreTheMeasuredOnes) {
    // D-092's keep rule on the stock Incursion lists with army rules on, 400 games each (D-156 section 4).
    const ai::BotConfig c;
    EXPECT_EQ(c.move.army_rule_odds, 1.0);       // +36
    EXPECT_EQ(c.move.rule_uses, 1.0);            // +30
    EXPECT_EQ(c.move.faction_stratagems, 1.0);   // +32
    EXPECT_EQ(c.move.stratagem_discounts, 1.0);  // +0; M169 (D-176 section 6): +6 with the turn horizon, on
    EXPECT_EQ(c.move.rule_choices, 0.0);         // +0
    EXPECT_EQ(c.move.rule_samples, 8.0);
    // The older bots' configs leave them alone; a bot that plays no core stratagem still has its windows declined.
    EXPECT_FALSE(wh40k::test::without_stratagems().plays_stratagems());
}
