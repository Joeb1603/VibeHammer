// M150 (D-152): the client with the rules that move out of sequence: the new stratagems' cards worded from their
// records' structure (D-135: Millennia of Experience, Bringers of Despair, Overrun), Skulking Horrors' window and the
// D6 of its move (a dice card), the rule move's note, the Normal move instead of a consolidation as a panel button,
// and Alien Cunning's redeploy decision, buttons and events.

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "action_text.hpp"
#include "board_interaction.hpp"
#include "core/engine/engine.hpp"
#include "core/rules/record_stratagems.hpp"
#include "decision_view.hpp"
#include "dice_cards.hpp"
#include "event_text.hpp"
#include "stratagem_picks.hpp"
#include "support/army_rules_helpers.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"
#include "unit_style.hpp"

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

template <typename Stop>
void drive(GameState& gs, Stop stop) {
    for (int i = 0; i < 800 && gs.pending && !stop(gs); ++i) apply_action_paced(gs, decider(gs), neutral(gs));
    ASSERT_TRUE(stop(gs)) << (gs.pending ? describe(gs, *gs.pending) : std::string("no decision"));
}

std::vector<GameEvent> answer(GameState& gs, const GameAction& a, std::vector<int> faces = {}) {
    ScriptedDice dice{std::move(faces)};
    auto events = apply_action_paced(gs, gs.pending->side, a, dice);
    EXPECT_EQ(dice.remaining(), 0u);
    return events;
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

// Side B's window just after the Legionaries' Normal move ended 7" from the Termagants (Skulking Horrors).
GameState skulking_window() {
    GameState gs = build(with_stock_rules(small_battle({legionaries()}, {termagants()})));
    Unit& gants = unit_with(gs, Side::B, "Termagants");
    Unit& legion = unit_with(gs, Side::A, "Aspiring Champion");
    row_at(gants, 20, 30, +1);
    row_below(legion, gants.models.front(), 12.0f);
    const UnitId lid = legion.id;
    start_game_paced(gs);
    drive(gs, [](const GameState& g) {
        return std::holds_alternative<decision::MoveUnits>(g.pending->kind) && g.pending->side == Side::A;
    });
    answer(gs, action::StartMove{lid, MoveType::Normal});
    std::vector<std::pair<ModelId, Position>> to;
    for (const Model& m : gs.find_unit(lid)->models) to.emplace_back(m.id, Position{m.position.x, m.position.y + in(5.0f), 0});
    for (const auto& [id, p] : to) answer(gs, action::ProposeModelMove{id, {p}});
    answer(gs, action::CommitUnitMove{});
    return gs;
}

}  // namespace

TEST(M150_Card, TheNewStratagemsAreWordedFromTheirRecordsStructure) {
    const GameState gs = build(with_stock_rules(small_battle({legionaries()}, {termagants()})));
    for (const auto& [side, name] : std::vector<std::pair<Side, std::string>>{
             {Side::A, "MILLENNIA OF EXPERIENCE"}, {Side::A, "BRINGERS OF DESPAIR"}, {Side::B, "OVERRUN"}}) {
        SCOPED_TRACE(name);
        const std::optional<StratagemCard> card = stratagem_card(gs, stratagem_named(gs, side, name));
        ASSERT_TRUE(card.has_value());
        EXPECT_EQ(card->cp, 1);
        for (const std::string* part : {&card->when, &card->target, &card->effect}) {
            EXPECT_FALSE(part->empty());
            EXPECT_FALSE(has(*part, "{")) << *part;
        }
        std::printf("M150: %s\n", stratagem_card_line(gs, stratagem_named(gs, side, name)).c_str());
    }
    const StratagemCard millennia = *stratagem_card(gs, stratagem_named(gs, Side::A, "MILLENNIA OF EXPERIENCE"));
    EXPECT_TRUE(has(millennia.when, "Your opponent's Movement phase, just after an enemy unit ends a Normal, Advance or "
                                    "Fall Back move"))
        << millennia.when;
    EXPECT_TRUE(has(millennia.target, "INFANTRY or MOUNTED unit")) << millennia.target;
    EXPECT_TRUE(has(millennia.target, "that is within 8\" of that unit and is not within Engagement Range")) << millennia.target;
    EXPECT_EQ(millennia.effect, "It can make a Normal move of up to 6\".");
    const StratagemCard bringers = *stratagem_card(gs, stratagem_named(gs, Side::A, "BRINGERS OF DESPAIR"));
    EXPECT_TRUE(has(bringers.target, "within Engagement Range of your focus")) << bringers.target;
    EXPECT_TRUE(has(bringers.effect, "Fights First, until the end of the phase")) << bringers.effect;
    const StratagemCard overrun = *stratagem_card(gs, stratagem_named(gs, Side::B, "OVERRUN"));
    EXPECT_TRUE(has(overrun.when, "just before a unit from your army Consolidates")) << overrun.when;
    EXPECT_EQ(overrun.target.rfind("That TYRANIDS unit", 0), 0u) << overrun.target;
    EXPECT_TRUE(has(overrun.effect, "an additional 3\"")) << overrun.effect;
    EXPECT_TRUE(has(overrun.effect, "a Normal move of up to 6\"")) << overrun.effect;
}

TEST(M150_Text, SkulkingHorrorsWindowItsRollAndItsMoveHaveWords) {
    GameState gs = skulking_window();
    ASSERT_TRUE(window_pending(gs));
    const StratagemPicks picks(gs);
    EXPECT_EQ(picks.headline(), "Use Skulking Horrors? (D-150)");
    EXPECT_TRUE(has(picks.hint(), "Skulking Horrors.")) << picks.hint();
    const std::vector<GameAction> legal = legal_actions(gs, Side::B);
    const auto use = std::find_if(legal.begin(), legal.end(),
                                  [](const GameAction& a) { return std::holds_alternative<action::UseRule>(a); });
    ASSERT_NE(use, legal.end());
    EXPECT_TRUE(has(action_label(gs, *use), "Skulking Horrors")) << action_label(gs, *use);
    std::vector<LogEntry> log;
    log.push_back(LogEntry{"use", answer(gs, *use)});
    ASSERT_TRUE(roll_pending(gs));
    const std::optional<DiceCard> prompt = roll_prompt(gs, log);
    ASSERT_TRUE(prompt.has_value());
    EXPECT_TRUE(has(prompt->purpose, "Skulking Horrors")) << prompt->purpose;
    EXPECT_TRUE(has(prompt->need, "the maximum distance of its Normal move (app 03.01.04)")) << prompt->need;
    const auto& r = std::get<decision::RollDice>(gs.pending->kind);
    const auto rolled = answer(gs, action::RollDice{r.roll, r.unit}, {4});
    const std::string line = format_event(the_one<event::RuleDiceRolled>(rolled));
    EXPECT_TRUE(has(line, "Skulking Horrors: rolled 4 -> a Normal move of up to 4\"")) << line;
    log.push_back(LogEntry{"roll", rolled});
    const std::vector<DiceCard> cards = dice_cards(gs, log, 1);
    const DiceCard* card = card_titled(cards, roll_label(RollKind::RuleRoll));
    ASSERT_NE(card, nullptr);
    EXPECT_EQ(card->rule, "03.01.04");
    EXPECT_EQ(card->result, "Up to 4\"");
    ASSERT_TRUE(std::holds_alternative<decision::MoveModels>(gs.pending->kind));
    const std::string note = move_note(gs).value_or("");
    EXPECT_EQ(note.rfind("A rule's Normal move of up to 4\" (app 03.01.04)", 0), 0u) << note;
    EXPECT_TRUE(has(note, "app 09.05.01")) << note;
}

TEST(M150_Text, TheNormalMoveInsteadOfAConsolidationIsAPanelButton) {
    GameState gs = build(with_stock_rules(small_battle({legionaries()}, {termagants()})));
    const UnitId gants = unit_with(gs, Side::B, "Termagants").id;
    action::StartConsolidation instead{gants, {}, std::nullopt};
    instead.normal_move = true;
    EXPECT_EQ(action_label(gs, instead),
              "Normal move instead of consolidating: " + unit_display_name(gs, gants) + " (" + std::to_string(gants.v) + ")");
    EXPECT_FALSE(board_unit(instead).has_value());
    EXPECT_EQ(board_unit(action::StartConsolidation{gants, {}}), std::optional<UnitId>(gants));
}

TEST(M150_Text, AlienCunningsRedeployHasItsHintButtonsAndEvents) {
    const ArmyList tyr = taking(tyranids_strike_force(), 4, "Alien Cunning", "Hive Tyrant");
    Json bearer = hive_tyrant();
    bearer["enhancement"] = Json{{"name", "Alien Cunning"}};
    GameState gs = build(with_stock_rules(small_battle({legionaries()}, {bearer, termagants()}), csm_strike_force(), tyr));
    start_game_paced(gs);
    drive(gs, [](const GameState& g) { return std::holds_alternative<decision::Redeploy>(g.pending->kind); });
    ASSERT_TRUE(gs.pending && std::holds_alternative<decision::Redeploy>(gs.pending->kind));
    const std::string hint = decision_hint(gs).value_or("");
    EXPECT_EQ(hint.rfind("Alien Cunning: redeploy up to 3 more unit(s)", 0), 0u) << hint;
    EXPECT_TRUE(has(hint, "app 03.02.03")) << hint;
    EXPECT_TRUE(has(hint, "strategic reserves")) << hint;
    const std::vector<GameAction> legal = legal_actions(gs, Side::B);
    EXPECT_EQ(make_decision_view(legal).buttons, legal);
    EXPECT_TRUE(has(action_label(gs, legal.front()), "redeploy no more units")) << action_label(gs, legal.front());
    const UnitId gants = unit_with(gs, Side::B, "Termagants").id;
    EXPECT_TRUE(has(action_label(gs, action::Redeploy{gants, true}), "into strategic reserves"));
    const auto removed = answer(gs, action::Redeploy{gants, false});
    const std::string line = format_event(the_one<event::UnitRedeployed>(removed));
    EXPECT_TRUE(has(line, "is removed from the battlefield to be redeployed")) << line;
    ASSERT_TRUE(std::holds_alternative<decision::DeployUnits>(gs.pending->kind));
    EXPECT_TRUE(has(decision_hint(gs).value_or(""), "deploy the unit again with every normal rule (app 03.02.03)"))
        << decision_hint(gs).value_or("");
    EXPECT_TRUE(has(format_event(GameEvent{event::UnitRedeployed{gants, Side::B, false, true}}), "returns where it was"));
}
