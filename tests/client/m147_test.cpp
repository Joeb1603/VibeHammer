// M147 (D-149): the client with the records' re-rolls and roll changes: a mandatory re-roll's RollDice{Reroll} has its
// face-down card and its button's words, the re-roll its card and log line, and a window offering a record's optional
// re-roll or roll change has a button per answer (UseRule), never declined by the stratagems a side doesn't play.

#include <gtest/gtest.h>

#include <algorithm>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "action_text.hpp"
#include "core/engine/engine.hpp"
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

Json havocs() {
    return unit_json("chaos_chaos_space_marines/havocs.json",
                     {{"Havoc Champion", 1, {"Plasma gun", "Astartes chainsword"}},
                      {"Havoc w/ lascannon", 4, {"Havoc lascannon", "Close combat weapon"}}},
                     30.0f);
}

Json termagants() {
    return unit_json("tyranids/termagants.json", {{"Termagants", 10, {"Fleshborer", "Chitinous claws and teeth"}}}, 20.0f);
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

// Side A's Shoot step: the Havocs (with the test-only record `record`) 12" from the Termagants, their four lascannons
// fired (no CP): the hit roll pending. `save_as_hit`: the record's re-rolls of save rolls are of hit rolls instead.
GameState volley(const std::string& record, bool save_as_hit = false) {
    Json scenario = with_m147_rules(small_battle({havocs()}, {termagants()}));
    add_test_record(scenario, Side::A, record, {"Havocs"});
    if (save_as_hit) {
        for (Json& effect : scenario["army_rules"]["records"].back()["effects"]) {
            for (Json& block : effect["do"]) {
                if (block["reroll"]["roll"] == "save") block["reroll"]["roll"] = "hit";
            }
        }
    }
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
    ScriptedDice none{std::vector<int>{}};
    apply_action_paced(gs, Side::A, shoot, none);
    EXPECT_TRUE(roll_pending(gs));
    return gs;
}

std::vector<GameEvent> roll(GameState& gs, std::vector<int> faces) {
    const auto& d = std::get<decision::RollDice>(gs.pending->kind);
    ScriptedDice dice{std::move(faces)};
    return apply_action_paced(gs, gs.pending->side, action::RollDice{d.roll, d.unit}, dice);
}

}  // namespace

TEST(M147_DiceCards, AMandatoryRerollHasItsPromptButtonCardAndLogLine) {
    GameState gs = volley("d149_relentless");
    std::vector<LogEntry> log{LogEntry{"hits", roll(gs, {1, 4, 4, 4})}};
    ASSERT_TRUE(roll_pending(gs));
    const auto& d = std::get<decision::RollDice>(gs.pending->kind);
    ASSERT_EQ(d.roll, RollKind::Reroll);
    EXPECT_EQ(roll_label(RollKind::Reroll), "Re-rolls");
    // The button and the face-down card say what is re-rolled, and by which rule.
    const std::string label = action_label(gs, action::RollDice{d.roll, d.unit});
    EXPECT_EQ(label.rfind("Roll: re-roll the Hit rolls of 1 for ", 0), 0u) << label;
    EXPECT_NE(label.find("(d149_relentless)"), std::string::npos) << label;
    const std::optional<DiceCard> prompt = roll_prompt(gs, log);
    ASSERT_TRUE(prompt.has_value());
    EXPECT_NE(prompt->purpose.find("Hit rolls of "), std::string::npos) << prompt->purpose;
    // D-181 (item 13): the rule names the card, and the need says which die in words, without indices.
    EXPECT_NE(prompt->title.find("d149_relentless"), std::string::npos) << prompt->title;
    EXPECT_EQ(prompt->need, "This die rolled a 1 and is re-rolled. A die is never re-rolled more than once.");
    ASSERT_EQ(prompt->rerolled_from.size(), 1u);
    EXPECT_EQ(prompt->rerolled_from[0].value, 1);
    // The re-roll: its log line and its card (the hit rolls' card again, the re-rolled die marked).
    const std::vector<GameEvent> rerolled = roll(gs, {5});
    const auto changed = events_of<event::RollChangedByRule>(rerolled);
    ASSERT_EQ(changed.size(), 1u);
    const std::string line = format_event(changed.front());
    EXPECT_NE(line.find("d149_relentless re-rolls (Hit): 1 -> 5"), std::string::npos) << line;
    EXPECT_TRUE(is_roll_event(changed.front()));
    log.push_back(LogEntry{"re-roll", rerolled});
    const std::vector<DiceCard> cards = dice_cards(gs, log, 0);
    const auto card = std::find_if(cards.begin(), cards.end(),
                                   [](const DiceCard& c) { return c.title.rfind("d149_relentless: ", 0) == 0; });
    ASSERT_NE(card, cards.end());
    EXPECT_EQ(card->rule, "01.05.02");
    ASSERT_FALSE(card->dice.empty());
    EXPECT_TRUE(card->dice[0].rerolled);
    EXPECT_EQ(card->dice[0].value, 5);
    // D-181 (item 13): the re-rolled dice on their own, in words without die indices.
    EXPECT_NE(card->result.find("Re-rolled 1 die: a 1 became a 5"), std::string::npos) << card->result;
    ASSERT_EQ(card->rerolled_from.size(), 1u);
    EXPECT_EQ(card->rerolled_from[0].value, 1);
    ASSERT_EQ(card->rerolled_to.size(), 1u);
    EXPECT_EQ(card->rerolled_to[0].value, 5);
}

// D-190 part 23: Space uses the first offer once a die is picked by hand, so the picked die's own comes first, before the
// rule's re-roll of every failed die.
TEST(D190_RollOffers, ThePickedDiesOwnOfferComesFirst) {
    GameState gs = volley("d149_relentless", true);
    roll(gs, {2, 2, 5, 4});
    ASSERT_TRUE(window_pending(gs));
    StratagemPicks picks(gs);
    ASSERT_EQ(picks.roll_offers().size(), 1u);  // every failed die: it needs no pick
    EXPECT_FALSE(picks.roll_offers().front().on_picked);
    picks.click(2);
    const std::vector<RollOffer> offers = picks.roll_offers();
    ASSERT_EQ(offers.size(), 2u);
    EXPECT_TRUE(offers[0].on_picked);
    EXPECT_EQ(offers[0].what, "Re-roll the 5");
    EXPECT_EQ(std::get<action::UseRule>(offers[0].action).dice, std::vector<std::size_t>{2});
    EXPECT_FALSE(offers[1].on_picked);
    EXPECT_EQ(offers[1].what, "Re-roll the 2 and the 2");
}

TEST(M147_Picks, ARecordsRollChangeIsAButtonPerAnswerAndNeverDeclinedByTheStratagemList) {
    GameState gs = volley("d149_sure_shot");
    std::vector<LogEntry> log{LogEntry{"hits", roll(gs, {2, 2, 3, 4})}};
    ASSERT_TRUE(window_pending(gs));
    const StratagemPicks picks(gs);
    EXPECT_TRUE(picks.offers_rules());
    EXPECT_EQ(picks.headline(), "Change the roll? (01.05.08)");
    EXPECT_NE(picks.hint().find("d149_sure_shot (once per turn): set one die to 6."), std::string::npos) << picks.hint();
    const std::vector<RuleChoice>& choices = picks.rule_choices();
    ASSERT_EQ(choices.size(), 4u);
    EXPECT_EQ(choices[0].label, "d149_sure_shot: set die 1 (a 2) to 6");
    EXPECT_EQ(choices[3].label, "d149_sure_shot: set die 4 (a 4) to 6");
    EXPECT_TRUE(validate_action(gs, Side::A, choices[0].action).ok());
    // A session that declines Command Re-roll (a bot's keys) still stops here: the rule is no stratagem.
    GameSession session(gs, {false, false}, {false, false});
    session.set_declined_stratagems(Side::A, {Stratagem::CommandReroll});
    EXPECT_FALSE(session.declines_window());
    session.set_auto_decline(Side::A, true);  // "Offer stratagems" off, or a bot: every window declined
    EXPECT_TRUE(session.declines_window());
    // Used: the log line says the die was set.
    ScriptedDice none{std::vector<int>{}};
    const auto used = apply_action_paced(gs, Side::A, choices[1].action, none);
    const auto changed = events_of<event::RollChangedByRule>(used);
    ASSERT_EQ(changed.size(), 1u);
    const std::string line = format_event(changed.front());
    EXPECT_NE(line.find("d149_sure_shot sets (Hit): 2 -> 6"), std::string::npos) << line;
    log.push_back(LogEntry{"set", used});
    const std::vector<DiceCard> cards = dice_cards(gs, log, 0);
    const auto card = std::find_if(cards.begin(), cards.end(),
                                   [](const DiceCard& c) { return c.title.rfind("d149_sure_shot: ", 0) == 0; });
    ASSERT_NE(card, cards.end());
    EXPECT_EQ(card->rule, "01.05.08");
    EXPECT_TRUE(card->dice.at(1).rerolled);
    EXPECT_EQ(card->dice.at(1).value, 6);
}
