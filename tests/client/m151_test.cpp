// M151 (D-153): the client with the long tail: the new stratagems' cards worded from their records' structure (D-135:
// Death Frenzy, Black Crusade, Predatory Imperative), Hyper Adaptations' options by name, Predatory Imperative's
// restriction in the hint, and Death Frenzy's fight on death roll (app 05.04.05): its prompt, its dice card and its
// events.

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "action_text.hpp"
#include "core/engine/engine.hpp"
#include "core/rules/record_stratagems.hpp"
#include "dice_cards.hpp"
#include "event_text.hpp"
#include "stratagem_picks.hpp"
#include "support/army_rules_helpers.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::client;
using namespace wh40k::test;
using Json = nlohmann::json;

namespace {

Json legionaries(float x = 30.0f) {
    return unit_json("chaos_chaos_space_marines/legionaries.json",
                     {{"Aspiring Champion", 1, {"Close combat weapon", "Bolt pistol", "Boltgun"}},
                      {"Legionary w/ boltgun", 4, {"Boltgun", "Bolt pistol", "Close combat weapon"}}},
                     x);
}
Json chaos_lord(float x = 45.0f) {
    return unit_json("chaos_chaos_space_marines/chaos_lord.json", {{"Chaos Lord", 1, {"Plasma pistol", "Astartes chainblade"}}},
                     x);
}
Json termagants(float x = 20.0f) {
    return unit_json("tyranids/termagants.json", {{"Termagants", 10, {"Fleshborer", "Chitinous claws and teeth"}}}, x);
}
Json genestealers(float x = 40.0f) {
    return unit_json("tyranids/genestealers.json", {{"Genestealer", 5, {"Genestealers claws and talons"}}}, x);
}
Json hive_tyrant(float x = 45.0f) {
    return unit_json("tyranids/hive_tyrant.json",
                     {{"Hive Tyrant", 1, {"Heavy venom cannon", "Monstrous bonesword and lash whip"}}}, x);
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
template <typename Stop>
void drive(GameState& gs, Stop stop) {
    drive(gs, stop, [](GameState&) {});
}

std::vector<GameEvent> answer(GameState& gs, const GameAction& a, std::vector<int> faces = {}) {
    ScriptedDice dice{std::move(faces)};
    auto events = apply_action_paced(gs, gs.pending->side, a, dice);
    EXPECT_EQ(dice.remaining(), 0u);
    return events;
}

std::vector<GameEvent> roll(GameState& gs, std::vector<int> faces) {
    const auto& d = std::get<decision::RollDice>(gs.pending->kind);
    return answer(gs, action::RollDice{d.roll, d.unit}, std::move(faces));
}

bool rolling(const GameState& gs, RollKind kind) {
    return roll_pending(gs) && std::get<decision::RollDice>(gs.pending->kind).roll == kind;
}

template <typename D>
bool deciding(const GameState& gs, Side side) {
    return gs.pending && std::holds_alternative<D>(gs.pending->kind) && gs.pending->side == side;
}

Stratagem stratagem_named(const GameState& gs, Side side, const std::string& name) {
    for (const Stratagem s : faction_stratagems(gs, side)) {
        if (stratagem_label(gs, s) == name) return s;
    }
    throw std::logic_error("no stratagem " + name);
}

const DiceCard* card_titled(const std::vector<DiceCard>& cards, const std::string& title) {
    const auto it = std::find_if(cards.begin(), cards.end(), [&title](const DiceCard& c) { return c.title == title; });
    return it == cards.end() ? nullptr : &*it;
}

bool has(const std::string& s, const std::string& part) { return s.find(part) != std::string::npos; }

}  // namespace

TEST(M151_Card, TheNewStratagemsAreWordedFromTheirRecordsStructure) {
    const GameState gs = build(with_stock_rules(small_battle({legionaries()}, {termagants()})));
    for (const auto& [side, name] : std::vector<std::pair<Side, std::string>>{
             {Side::A, "BLACK CRUSADE"}, {Side::B, "DEATH FRENZY"}, {Side::B, "PREDATORY IMPERATIVE"}}) {
        SCOPED_TRACE(name);
        const std::optional<StratagemCard> card = stratagem_card(gs, stratagem_named(gs, side, name));
        ASSERT_TRUE(card.has_value());
        EXPECT_EQ(card->cp, 1);
        for (const std::string* part : {&card->when, &card->target, &card->effect}) {
            EXPECT_FALSE(part->empty());
            EXPECT_FALSE(has(*part, "{")) << *part;
        }
        std::printf("M151: %s\n", stratagem_card_line(gs, stratagem_named(gs, side, name)).c_str());
    }
    const StratagemCard imperative = *stratagem_card(gs, stratagem_named(gs, Side::B, "PREDATORY IMPERATIVE"));
    EXPECT_TRUE(has(imperative.effect, "Swarming Instincts")) << imperative.effect;
    EXPECT_TRUE(has(imperative.effect, "Hive Predators")) << imperative.effect;
}

TEST(M151_Text, HyperAdaptationsOptionsAreNamedAndWorded) {
    GameState gs = build(with_stock_rules(small_battle({legionaries()}, {termagants()})));
    start_game_paced(gs);
    drive(gs, [](const GameState& g) { return deciding<decision::ChooseRuleOption>(g, Side::B); });
    const std::vector<GameAction> legal = legal_actions(gs, Side::B);
    ASSERT_EQ(legal.size(), 3u);
    const std::string si = action_label(gs, legal[0]);
    const std::string ha = action_label(gs, legal[1]);
    const std::string hp = action_label(gs, legal[2]);
    std::printf("M151: %s\nM151: %s\nM151: %s\n", si.c_str(), ha.c_str(), hp.c_str());
    EXPECT_EQ(si.rfind("Hyper Adaptions: Swarming Instincts (", 0), 0u) << si;
    EXPECT_TRUE(has(si, "[SUSTAINED HITS 1]")) << si;
    EXPECT_TRUE(has(si, "INFANTRY or SWARM")) << si;
    EXPECT_EQ(ha.rfind("Hyper Adaptions: Hyper-aggression (", 0), 0u) << ha;
    EXPECT_TRUE(has(ha, "[LETHAL HITS]")) << ha;
    EXPECT_TRUE(has(ha, "MONSTER or VEHICLE")) << ha;
    EXPECT_EQ(hp.rfind("Hyper Adaptions: Hive Predators (", 0), 0u) << hp;
    EXPECT_TRUE(has(hp, "[PRECISION]")) << hp;
    const std::string hint = decision_hint(gs).value_or("");
    EXPECT_TRUE(has(hint, "choose one of its 3 options")) << hint;
    EXPECT_FALSE(has(hint, "restriction")) << hint;
}

TEST(M151_Text, PredatoryImperativesRestrictionIsInTheHintAndTheExcludedOptionHasNoButton) {
    Json scenario = with_stock_rules(small_battle({legionaries()}, {termagants(10.0f), hive_tyrant()}));
    scenario["first_turn"] = "B";
    GameState gs = build(scenario);
    row_at(unit_with(gs, Side::B, "Termagants"), 10, 30, -1);
    row_at(unit_with(gs, Side::B, "Hive Tyrant"), 16, 34, -1);
    start_game_paced(gs);
    drive(gs,
          [](const GameState& g) {
              return window_pending(g) && window_info(g)->timing == WindowTiming::CommandAbilities &&
                     g.pending->side == Side::B;
          },
          [](GameState& g) {
              if (deciding<decision::ChooseRuleOption>(g, Side::B)) answer(g, action::ChooseRuleOption{0});
              if (phase_of(g.flow.stage) == Phase::Command) g.command_points = {0, 1};
          });
    const UnitId gants = unit_with(gs, Side::B, "Termagants").id;
    answer(gs, action::UseStratagem{stratagem_named(gs, Side::B, "PREDATORY IMPERATIVE"), gants, std::nullopt});
    ASSERT_TRUE(deciding<decision::ChooseRuleOption>(gs, Side::B)) << describe(gs, *gs.pending);
    const std::string hint = decision_hint(gs).value_or("");
    EXPECT_TRUE(has(hint, "its restriction excludes the one already selected (D-153)")) << hint;
    const std::vector<GameAction> legal = legal_actions(gs, Side::B);
    ASSERT_EQ(legal.size(), 2u);
    for (const GameAction& a : legal) EXPECT_FALSE(has(action_label(gs, a), "Swarming Instincts")) << action_label(gs, a);
}

TEST(M151_Text, DeathFrenzysFightOnDeathRollHasItsPromptDiceCardAndEvents) {
    GameState gs = build(with_stock_rules(small_battle({chaos_lord(20.0f)}, {genestealers()})));
    Unit& st = unit_with(gs, Side::B, "Genestealer");
    Unit& lord = unit_with(gs, Side::A, "Chaos Lord");
    row_at(st, 20, 30, +1);
    row_below(lord, st.models.front(), 1.0f);
    const UnitId lid = lord.id;
    const UnitId sid = st.id;
    start_game_paced(gs);
    drive(gs, [](const GameState& g) { return deciding<decision::DeclareMeleeAttacks>(g, Side::A); },
          [lid](GameState& g) {
              if (phase_of(g.flow.stage) == Phase::Charge) {
                  g.find_unit(lid)->turn_flags.made_charge_move = true;
                  g.command_points = {0, 1};
              }
          });
    answer(gs, neutral_action(gs));
    for (int i = 0; i < 12 && window_pending(gs) && window_info(gs)->timing != WindowTiming::AfterTargetsSelected; ++i) {
        answer(gs, action::DeclineStratagems{});
    }
    ASSERT_TRUE(window_pending(gs));
    const StratagemPicks picks(gs);
    EXPECT_TRUE(has(picks.hint(), "DEATH FRENZY")) << picks.hint();
    answer(gs, action::UseStratagem{stratagem_named(gs, Side::B, "DEATH FRENZY"), sid, std::nullopt});
    drive(gs, [](const GameState& g) { return rolling(g, RollKind::Hit); });
    roll(gs, {6, 6, 6, 6, 1, 1, 1});  // four hits
    drive(gs, [](const GameState& g) { return rolling(g, RollKind::Wound); });
    roll(gs, {6, 6, 6, 6});
    drive(gs, [](const GameState& g) { return rolling(g, RollKind::Save); });
    roll(gs, {1, 1, 1, 1});  // two Genestealers destroyed
    drive(gs, [](const GameState& g) { return rolling(g, RollKind::FightOnDeath); });
    std::vector<LogEntry> log;
    const std::optional<DiceCard> prompt = roll_prompt(gs, log);
    ASSERT_TRUE(prompt.has_value());
    EXPECT_EQ(prompt->title, "Fight on death roll");
    EXPECT_TRUE(has(prompt->purpose, "DEATH FRENZY: model ")) << prompt->purpose;
    EXPECT_TRUE(has(prompt->need, "on a 4+ it is not removed yet")) << prompt->need;
    const auto rolled = roll(gs, {5});
    const auto fod = events_of<event::FightOnDeathRolled>(rolled);
    ASSERT_EQ(fod.size(), 1u);
    const std::string line = format_event(fod.front());
    EXPECT_TRUE(has(line, "DEATH FRENZY: model ")) << line;
    EXPECT_TRUE(has(line, "is destroyed: D6 -> 5 (4+): it fights with its unit before it is removed")) << line;
    log.push_back(LogEntry{"roll", rolled});
    const std::vector<DiceCard> cards = dice_cards(gs, log, 0);
    const DiceCard* card = card_titled(cards, "Fight on death roll");
    ASSERT_NE(card, nullptr);
    EXPECT_EQ(card->rule, "05.04.05");
    EXPECT_EQ(card->result, "It fights before it is removed");
    const std::string removed = format_event(event::FightingDeadRemoved{sid, fod.front().model});
    EXPECT_TRUE(has(removed, "has fought and is removed from play (05.04.05)")) << removed;
    const std::string failed = format_event(event::FightOnDeathRolled{"DEATH FRENZY", sid, fod.front().model, 3, 4, false});
    EXPECT_TRUE(has(failed, "D6 -> 3 (4+): it is removed")) << failed;
    EXPECT_EQ(roll_label(RollKind::FightOnDeath), "Fight on death roll");
}
