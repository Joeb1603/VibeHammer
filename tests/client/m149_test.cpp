// M149 (D-151): the client with faction stratagems: a stratagem's card worded from its record's structure (D-135, no
// stored prose), a window offering one (its headline, hint and a button per use), a 15.01.01 cost change as its own
// button, the Shoot step's use, and words for every new decision, event and roll: a heal (app 02.02.04), returning
// models (app 01.02.03) and a D6 table (Fleshy Curse, 22.03).

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "action_text.hpp"
#include "core/engine/engine.hpp"
#include "core/rules/record_stratagems.hpp"
#include "decision_view.hpp"
#include "dice_cards.hpp"
#include "event_text.hpp"
#include "session.hpp"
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
Json termagants(float x = 20.0f) {
    return unit_json("tyranids/termagants.json", {{"Termagants", 10, {"Fleshborer", "Chitinous claws and teeth"}}}, x);
}
Json hive_tyrant(float x = 45.0f) {
    return unit_json("tyranids/hive_tyrant.json",
                     {{"Hive Tyrant", 1, {"Heavy venom cannon", "Monstrous bonesword and lash whip"}}}, x);
}
Json chaos_lord(float x = 30.0f) {
    return unit_json("chaos_chaos_space_marines/chaos_lord.json", {{"Chaos Lord", 1, {"Plasma pistol", "Astartes chainblade"}}},
                     x);
}
Json sorcerer(float x = 40.0f) {
    return unit_json("chaos_chaos_space_marines/sorcerer.json", {{"Sorcerer", 1, {"Bolt pistol", "Infernal Gaze", "Force weapon"}}},
                     x);
}

// The stock lists' rules, the CSM list with a Sorcerer (Cabal of Chaos's PSYKER stratagems then have a target).
Json battle(const std::vector<Json>& a, const std::vector<Json>& b, Side first = Side::A) {
    ArmyList list = csm_strike_force();
    ArmyUnit s;
    s.unit_file = "data/units/chaos_chaos_space_marines/sorcerer.json";
    list.units.push_back(s);
    // M151 (D-153): without M151's rules (Hyper Adaptations' choice, Predatory Imperative beside Endless Swarm, ...), so
    // these tests play as they did before M151.
    Json scenario = without_records(with_stock_rules(small_battle(a, b), list), m151_rule_names());
    scenario["first_turn"] = first == Side::A ? "A" : "B";
    return scenario;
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

// Played paced to `stop`; `hook` runs before each answer (it may set the CP, or pass a battle-shock roll).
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

template <typename E>
E the_one(const std::vector<GameEvent>& events) {
    const auto found = events_of<E>(events);
    EXPECT_EQ(found.size(), 1u);
    return found.empty() ? E{} : found.front();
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

// Side B's Command phase window (B first): the Termagants with 6 models destroyed, the Hive Tyrant near (Synapse).
GameState swarm_window() {
    GameState gs = build(battle({legionaries()}, {termagants(), hive_tyrant()}, Side::B));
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
              if (roll_pending(g) && roll_dice_info(g)->roll == RollKind::BattleShock) {  // passed (below half-strength)
                  const auto& r = std::get<decision::RollDice>(g.pending->kind);
                  ScriptedDice sixes{std::vector<int>(static_cast<std::size_t>(roll_dice_info(g)->dice), 6)};
                  apply_action_paced(g, g.pending->side, action::RollDice{r.roll, r.unit}, sixes);
              }
          });
    return gs;
}

}  // namespace

TEST(M149_Card, EveryStockStratagemIsWordedFromItsRecordsStructure) {
    const GameState gs = build(battle({legionaries()}, {termagants()}));
    const std::vector<std::pair<Side, std::string>> names{
        {Side::A, "LET THE GALAXY BURN"}, {Side::A, "CONTEMPTUOUS DISREGARD"}, {Side::A, "ENDLESS IRE"},
        {Side::A, "INFERNAL VIGOUR"},     {Side::A, "FLESHY CURSE"},           {Side::A, "WREATHED IN WARPFLAME"},
        {Side::B, "ADRENAL SURGE"},       {Side::B, "RAPID REGENERATION"},     {Side::B, "ENDLESS SWARM"}};
    for (const auto& [side, name] : names) {
        SCOPED_TRACE(name);
        const std::optional<StratagemCard> card = stratagem_card(gs, stratagem_named(gs, side, name));
        ASSERT_TRUE(card.has_value());
        EXPECT_EQ(card->name, name);
        EXPECT_GE(card->cp, 1);
        for (const std::string* part : {&card->when, &card->target, &card->effect}) {
            EXPECT_FALSE(part->empty());
            EXPECT_FALSE(has(*part, "{")) << *part;  // every block in words, never its JSON
        }
        const std::string line = stratagem_card_line(gs, stratagem_named(gs, side, name));
        EXPECT_EQ(line.rfind(name + " (", 0), 0u);
        std::printf("M149: %s\n", line.c_str());  // the words a player reads (D-135)
    }
    const StratagemCard swarm = *stratagem_card(gs, stratagem_named(gs, Side::B, "ENDLESS SWARM"));
    EXPECT_EQ(swarm.cp, 1);
    EXPECT_TRUE(has(swarm.when, "Command phase")) << swarm.when;
    EXPECT_TRUE(has(swarm.target, "ENDLESS MULTITUDE")) << swarm.target;
    EXPECT_TRUE(has(swarm.target, "Synapse range, or one other")) << swarm.target;
    EXPECT_TRUE(has(swarm.effect, "Up to D3+3 destroyed models return to each unit")) << swarm.effect;
    const StratagemCard curse = *stratagem_card(gs, stratagem_named(gs, Side::A, "FLESHY CURSE"));
    EXPECT_TRUE(has(curse.effect, "1: 1 mortal wound")) << curse.effect;
    EXPECT_TRUE(has(curse.effect, "5-6: 2D3 mortal wounds")) << curse.effect;
    EXPECT_TRUE(has(curse.effect, "psychic, 22.03")) << curse.effect;
    const StratagemCard ire = *stratagem_card(gs, stratagem_named(gs, Side::A, "ENDLESS IRE"));
    EXPECT_EQ(ire.cp, 2);
    EXPECT_TRUE(has(ire.effect, "as your new focus")) << ire.effect;
    // A core stratagem's words are the client's own (D-096): no card.
    EXPECT_FALSE(stratagem_card(gs, Stratagem::CommandReroll).has_value());
    EXPECT_EQ(stratagem_card_line(gs, Stratagem::FireOverwatch), "");
}

TEST(M149_Picks, AFactionStratagemsWindowHasItsHeadlineHintAndAButtonPerUse) {
    const GameState gs = swarm_window();
    const StratagemPicks picks(gs);
    EXPECT_TRUE(picks.reaction_window());
    EXPECT_TRUE(picks.offers_faction());
    EXPECT_FALSE(picks.offers_core());
    EXPECT_EQ(picks.headline(), "Use ENDLESS SWARM, Shadow in the Warp? (15.01)");  // and the moment's triggered rule
    EXPECT_EQ(picks.hint().rfind("You have 1 CP. ENDLESS SWARM (1 CP). WHEN: ", 0), 0u) << picks.hint();
    // M169 (D-176 section 1, the user's answer 9): a window offering a stratagem and a rule's use declines with "Use none".
    EXPECT_EQ(picks.decline_label(), "Use none");
    const std::vector<ReactionChoice> reactions = picks.reactions(gs);
    ASSERT_FALSE(reactions.empty());
    const UnitId gants = unit_with(const_cast<GameState&>(gs), Side::B, "Termagants").id;
    for (const ReactionChoice& c : reactions) {
        EXPECT_TRUE(validate_action(gs, Side::B, c.action).ok()) << c.label;
        EXPECT_EQ(c.label.rfind("ENDLESS SWARM (", 0), 0u) << c.label;
    }
    // Each target set at its full cost, then with Will of the Hive Mind's change (15.01.01).
    EXPECT_EQ(reactions.front().label.rfind("ENDLESS SWARM (1 CP): ", 0), 0u) << reactions.front().label;
    EXPECT_TRUE(std::any_of(reactions.begin(), reactions.end(), [](const ReactionChoice& c) {
        return c.label.rfind("ENDLESS SWARM (0 CP, Will of the Hive Mind): ", 0) == 0;
    }));
    EXPECT_EQ(reactions.front().unit, gants);
    EXPECT_TRUE(picks.discounted().empty());  // a window that follows no roll: its cost changes are reactions
    // "Offer stratagems" off: the window is declined; a declined list of core stratagems doesn't decline it.
    GameSession session(gs, {false, false}, {false, false});
    session.set_declined_stratagems(Side::B, {Stratagem::CommandReroll});
    EXPECT_FALSE(session.declines_window());
    session.set_auto_decline(Side::B, true);
    EXPECT_TRUE(session.declines_window());
}

TEST(M149_Text, EndlessSwarmsRollAndItsReturnedModelsHaveWords) {
    GameState gs = swarm_window();
    std::vector<LogEntry> log;
    const StratagemPicks picks(gs);
    const auto used = answer(gs, picks.reactions(gs).front().action);
    const std::string use_line = format_event(the_one<event::StratagemUsed>(used));
    EXPECT_TRUE(has(use_line, "Side B uses ENDLESS SWARM on ")) << use_line;
    EXPECT_TRUE(has(use_line, ": 1 CP (0 CP left)")) << use_line;
    log.push_back(LogEntry{"use", used});
    ASSERT_TRUE(roll_pending(gs));
    const std::optional<DiceCard> prompt = roll_prompt(gs, log);
    ASSERT_TRUE(prompt.has_value());
    EXPECT_TRUE(has(prompt->purpose, "ENDLESS SWARM")) << prompt->purpose;
    EXPECT_EQ(prompt->need, "D3+3: up to that many destroyed models return (app 01.02.03)");
    const auto rolled = roll(gs, {1});  // D3: 1, so up to 4
    const std::string roll_line = format_event(the_one<event::RuleDiceRolled>(rolled));
    EXPECT_TRUE(has(roll_line, "ENDLESS SWARM: rolled 1 -> up to 4 models return to ")) << roll_line;
    log.push_back(LogEntry{"roll", rolled});
    const std::vector<DiceCard> cards = dice_cards(gs, log, 1);
    const DiceCard* card = card_titled(cards, roll_label(RollKind::RuleRoll));
    ASSERT_NE(card, nullptr);
    EXPECT_EQ(card->rule, "01.02.03");
    EXPECT_EQ(card->result, "Up to 4 models");
    // The set-up decision: its hint and a button each, the first "return no more models" ("up to").
    ASSERT_TRUE(std::holds_alternative<decision::ReturnModel>(gs.pending->kind));
    const std::string hint = decision_hint(gs).value_or("");
    EXPECT_EQ(hint.rfind("ENDLESS SWARM: set up a destroyed model of ", 0), 0u) << hint;
    EXPECT_TRUE(has(hint, "(up to 4 more, never beyond its Starting Strength)")) << hint;
    const std::vector<GameAction> legal = legal_actions(gs, Side::B);
    ASSERT_GE(legal.size(), 2u);
    EXPECT_EQ(make_decision_view(legal).buttons, legal);
    EXPECT_EQ(action_label(gs, legal.front()), "ENDLESS SWARM: return no more models");
    const std::string place = action_label(gs, legal[1]);
    EXPECT_EQ(place.rfind("ENDLESS SWARM: set up model ", 0), 0u) << place;
    EXPECT_TRUE(has(place, "\")")) << place;
    const auto back = answer(gs, legal[1]);
    const std::string back_line = format_event(the_one<event::ModelReturned>(back));
    EXPECT_TRUE(has(back_line, "ENDLESS SWARM: model ")) << back_line;
    EXPECT_TRUE(has(back_line, " returns to ")) << back_line;
    EXPECT_TRUE(has(back_line, "(1 W)")) << back_line;
}

TEST(M149_Text, InfernalVigoursHealHasWords) {
    GameState gs = build(battle({sorcerer(30.0f), legionaries(10.0f)}, {termagants()}));
    Unit& s = unit_with(gs, Side::A, "Sorcerer");
    s.models.front().wounds_remaining = 1;
    start_game_paced(gs);
    drive(gs, [](const GameState& g) { return window_at(g, WindowTiming::CommandAbilities, Side::A); },
          [](GameState& g) {
              if (phase_of(g.flow.stage) == Phase::Command) g.command_points = {1, 0};
          });
    const StratagemPicks picks(gs);
    EXPECT_EQ(picks.headline(), "Use INFERNAL VIGOUR? (15.01)");
    std::vector<LogEntry> log;
    const auto used = answer(gs, picks.reactions(gs).front().action);
    log.push_back(LogEntry{"use", used});
    const std::optional<DiceCard> prompt = roll_prompt(gs, log);
    ASSERT_TRUE(prompt.has_value());
    EXPECT_EQ(prompt->need, "D3+1: the wounds the unit heals (app 02.02.04)");
    const auto rolled = roll(gs, {6});  // D3: 3, so 4 wounds
    EXPECT_TRUE(has(format_event(the_one<event::RuleDiceRolled>(rolled)), "INFERNAL VIGOUR: rolled 6 -> 4 wounds healed on "));
    const std::vector<event::ModelHealed> healed = events_of<event::ModelHealed>(rolled);
    ASSERT_FALSE(healed.empty());
    const std::string line = format_event(healed.front());
    EXPECT_TRUE(has(line, "INFERNAL VIGOUR: model ")) << line;
    EXPECT_TRUE(has(line, " heals 1 wound (2 W left)")) << line;
    log.push_back(LogEntry{"roll", rolled});
    const std::vector<DiceCard> cards = dice_cards(gs, log, 1);  // kept: the card points into it
    const DiceCard* card = card_titled(cards, roll_label(RollKind::RuleRoll));
    ASSERT_NE(card, nullptr);
    EXPECT_EQ(card->rule, "02.02.04");
    EXPECT_EQ(card->result, "4 wounds");
}

TEST(M149_Text, AHealPicksTheModelAndRevivesADestroyedOne) {
    Json scenario = battle({legionaries()}, {termagants()});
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
    answer(gs, StratagemPicks(gs).reactions(gs).front().action);
    ASSERT_TRUE(std::holds_alternative<decision::HealWound>(gs.pending->kind)) << describe(gs, *gs.pending);
    const std::string hint = decision_hint(gs).value_or("");
    EXPECT_EQ(hint.rfind("d151_mend: pick the model of ", 0), 0u) << hint;
    EXPECT_TRUE(has(hint, "that heals 1 wound (")) << hint;
    const std::vector<GameAction> legal = legal_actions(gs, Side::A);
    ASSERT_EQ(legal.size(), 2u);
    EXPECT_EQ(make_decision_view(legal).buttons, legal);
    EXPECT_EQ(action_label(gs, legal.front()).rfind("d151_mend: heal 1 wound of model ", 0), 0u);
    answer(gs, legal.front());
    ASSERT_TRUE(std::holds_alternative<decision::ReturnModel>(gs.pending->kind)) << describe(gs, *gs.pending);
    const std::string revive = decision_hint(gs).value_or("");
    EXPECT_EQ(revive.rfind("d151_mend: set up a revived model of ", 0), 0u) << revive;
    const auto back = answer(gs, legal_actions(gs, Side::A).front());
    EXPECT_TRUE(has(format_event(the_one<event::ModelReturned>(back)), " is revived in ")) << describe(gs, *gs.pending);
}

TEST(M149_Text, FleshyCursesTableHasWords) {
    GameState gs = build(battle({sorcerer(30.0f)}, {termagants()}));
    Unit& g = unit_with(gs, Side::B, "Termagants");
    row_at(g, 20, 30, +1);
    row_below(unit_with(gs, Side::A, "Sorcerer"), g.models.front(), 6.0f);
    const UnitId gants = g.id;
    start_game_paced(gs);
    drive(gs, [](const GameState& x) { return window_at(x, WindowTiming::StartOfPhase, Side::A); },
          [](GameState& x) {
              if (phase_of(x.flow.stage) == Phase::Movement) x.command_points = {1, 0};
          });
    const StratagemPicks picks(gs);
    EXPECT_EQ(picks.headline(), "Use FLESHY CURSE? (15.01)");
    std::vector<LogEntry> log;
    log.push_back(LogEntry{"use", answer(gs, picks.reactions(gs).front().action)});
    ASSERT_TRUE(std::holds_alternative<decision::SelectRuleTargets>(gs.pending->kind));
    log.push_back(LogEntry{"select", answer(gs, action::SelectRuleTargets{{gants}})});
    ASSERT_TRUE(roll_pending(gs));
    const std::optional<DiceCard> prompt = roll_prompt(gs, log);
    ASSERT_TRUE(prompt.has_value());
    EXPECT_EQ(prompt->need,
              "One D6 on its table: 1: 1 mortal wound; 2-4: D3 mortal wounds; 5-6: 2D3 mortal wounds (psychic, 22.03)");
    const auto rolled = roll(gs, {3});
    const std::string line = format_event(the_one<event::RuleDiceRolled>(rolled));
    EXPECT_TRUE(has(line, "FLESHY CURSE: rolled 3 (row 2 of its table)")) << line;
    log.push_back(LogEntry{"roll", rolled});
    const std::vector<DiceCard> cards = dice_cards(gs, log, 2);  // kept: the card points into it
    const DiceCard* card = card_titled(cards, roll_label(RollKind::RuleRoll));
    ASSERT_NE(card, nullptr);
    EXPECT_EQ(card->result, "Row 2");
    EXPECT_EQ(card->rule, "D-151");
}

TEST(M149_Picks, AStratagemAtTheShootStepAndACostChangeHaveTheirLabels) {
    // Side A's Shoot step at 0 CP: Let the Galaxy Burn only at the Chaos Lord's unit, with Lord of Chaos's change.
    GameState gs = build(battle({chaos_lord(30.0f)}, {termagants()}));
    Unit& g = unit_with(gs, Side::B, "Termagants");
    row_at(g, 20, 30, +1);
    row_below(unit_with(gs, Side::A, "Chaos Lord"), g.models.front(), 8.0f);
    start_game_paced(gs);
    drive(gs, [](const GameState& x) { return std::holds_alternative<decision::Shoot>(x.pending->kind) && x.pending->side == Side::A; },
          [](GameState&) {});
    gs.command_points = {0, 0};
    const Stratagem burn = stratagem_named(gs, Side::A, "LET THE GALAXY BURN");
    std::vector<GameAction> uses;
    for (const GameAction& a : legal_actions(gs, Side::A)) {
        const auto* u = std::get_if<action::UseStratagem>(&a);
        if (u != nullptr && u->stratagem == burn) uses.push_back(a);
    }
    ASSERT_EQ(uses.size(), 1u);
    const std::string label = action_label(gs, uses.front());
    EXPECT_EQ(label.rfind("LET THE GALAXY BURN (0 CP, Lord of Chaos): ", 0), 0u) << label;
    const auto used = answer(gs, uses.front());
    const std::string line = format_event(the_one<event::StratagemUsed>(used));
    EXPECT_TRUE(has(line, "uses LET THE GALAXY BURN on ")) << line;
    EXPECT_TRUE(has(line, ": 0 CP with Lord of Chaos (0 CP left)")) << line;
}

TEST(M149_Picks, ACoreStratagemPaidOnlyWithACostChangeIsThatChangesButton) {
    // Without records nothing changes: no faction stratagem, no cost change.
    const GameState off = build(small_battle({legionaries()}, {termagants()}));
    EXPECT_TRUE(faction_stratagems(off, Side::A).empty());
    // The Chaos Lord's hit roll at 0 CP: Command Re-roll only with Lord of Chaos (a stratagem targeting its unit).
    GameState gs = build(battle({chaos_lord(30.0f)}, {termagants()}));
    Unit& g = unit_with(gs, Side::B, "Termagants");
    row_at(g, 20, 30, +1);
    row_below(unit_with(gs, Side::A, "Chaos Lord"), g.models.front(), 8.0f);
    const UnitId gants = g.id;
    start_game_paced(gs);
    drive(gs, [](const GameState& x) { return std::holds_alternative<decision::Shoot>(x.pending->kind) && x.pending->side == Side::A; },
          [](GameState&) {});
    gs.command_points = {0, 0};
    const Unit& lord = unit_with(gs, Side::A, "Chaos Lord");
    const Model& m = lord.models.front();
    answer(gs, action::Shoot{lord.id, ShootingType::Normal, {ShotDeclaration{m.id, weapon_index(m, "Plasma pistol"), 0, gants}}});
    drive(gs, [](const GameState& x) { return roll_pending(x) && roll_dice_info(x)->roll == RollKind::Hit; },
          [](GameState&) {});
    roll(gs, {1});
    ASSERT_TRUE(window_pending(gs)) << describe(gs, *gs.pending);
    ASSERT_EQ(gs.pending->side, Side::A);
    StratagemPicks picks(gs);
    EXPECT_FALSE(picks.offers(Stratagem::CommandReroll));  // its full 1CP can't be paid
    EXPECT_FALSE(picks.reroll_ready());
    const std::vector<ReactionChoice> cheaper = picks.discounted();  // the only die is picked already
    ASSERT_EQ(cheaper.size(), 1u);
    EXPECT_EQ(cheaper.front().label.rfind("Command Re-roll (0 CP, Lord of Chaos): ", 0), 0u) << cheaper.front().label;
    EXPECT_TRUE(validate_action(gs, Side::A, cheaper.front().action).ok());
    EXPECT_TRUE(picks.reactions(gs).empty());  // a roll's window: no reaction buttons
    // D-190 part 23: a click on the die picked already takes it by hand (Space may then use its offer), a second drops it.
    EXPECT_FALSE(picks.picked_by_hand());
    EXPECT_FALSE(picks.space_uses());
    picks.click(0);
    EXPECT_TRUE(picks.picked_by_hand());
    EXPECT_TRUE(picks.space_uses());  // the die picked by hand
    ASSERT_FALSE(picks.roll_offers().empty());
    EXPECT_EQ(picks.roll_offers().front().name, "Command Re-roll");
    EXPECT_EQ(picks.roll_offers().front().price, "0 CP, Lord of Chaos");
    EXPECT_TRUE(picks.roll_offers().front().on_picked);
    picks.click(0);
    EXPECT_FALSE(picks.picked().has_value());
    picks.pick(0);
    picks.pick(0);  // unpicked: no die, no button
    EXPECT_TRUE(picks.discounted().empty());
}

// Look A (D-190, part 3): with the cards under the buttons, the panel's hint gives the CP without repeating them.
TEST(D190_CardsInPanel, AFactionStratagemsShortHintGivesTheCpAndPointsAtTheCards) {
    const GameState gs = swarm_window();
    const StratagemPicks picks(gs);
    EXPECT_EQ(picks.short_hint(), "You have 1 CP. Each stratagem's card is under the buttons.");
    EXPECT_EQ(picks.short_hint().find("WHEN:"), std::string::npos);
}
