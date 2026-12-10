// M148 (D-150): the client with the records' triggered rules: a window offering a triggered rule has its headline, hint
// and a button per use (declining first, never declined by the stratagems a side doesn't play), and every new decision,
// event and roll has its words: the use, a Leadership or Battle-shock test (its face-down and face-up cards), a rule's
// mortal wounds and its D6, a choice and a selection.

#include <gtest/gtest.h>

#include <algorithm>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "action_text.hpp"
#include "core/engine/engine.hpp"
#include "core/rules/record_effects.hpp"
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

Json legionaries() {
    return unit_json("chaos_chaos_space_marines/legionaries.json",
                     {{"Aspiring Champion", 1, {"Close combat weapon", "Bolt pistol", "Boltgun"}},
                      {"Legionary w/ boltgun", 4, {"Boltgun", "Bolt pistol", "Close combat weapon"}}},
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

// A game with the stock lists' rules, the Legionaries 12" below the Termagants, played paced to `stop`.
template <typename Stop>
GameState played_to(Stop stop) {
    GameState gs = build(with_stock_rules(small_battle({legionaries()}, {termagants()})));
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

// Side A's Shoot step, the Legionaries' boltguns fired at the Termagants (no CP): the Dark Pact's window.
GameState dark_pact_window() {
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
    EXPECT_TRUE(window_pending(gs));
    return gs;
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

const DiceCard* card_titled(const std::vector<DiceCard>& cards, const std::string& title) {
    const auto it = std::find_if(cards.begin(), cards.end(), [&title](const DiceCard& c) { return c.title == title; });
    return it == cards.end() ? nullptr : &*it;
}

}  // namespace

TEST(M148_Picks, ATriggeredRuleIsAButtonPerUseAndNeverDeclinedByTheStratagemList) {
    const GameState gs = dark_pact_window();
    const StratagemPicks picks(gs);
    EXPECT_TRUE(picks.offers_rules());
    EXPECT_EQ(picks.headline(), "Use Dark Pacts? (D-150)");
    EXPECT_EQ(picks.hint(), "You can use: Dark Pacts. Or decline.");
    const std::vector<RuleChoice>& choices = picks.rule_choices();
    ASSERT_EQ(choices.size(), 1u);
    EXPECT_EQ(choices[0].label.rfind("Use Dark Pacts (", 0), 0u) << choices[0].label;
    EXPECT_TRUE(validate_action(gs, Side::A, choices[0].action).ok());
    // A session that declines Command Re-roll (a bot's keys) still stops here: the rule is no stratagem.
    GameSession session(gs, {false, false}, {false, false});
    session.set_declined_stratagems(Side::A, {Stratagem::CommandReroll});
    EXPECT_FALSE(session.declines_window());
    session.set_auto_decline(Side::A, true);  // "Offer stratagems" off, or a bot: every window declined
    EXPECT_TRUE(session.declines_window());
}

TEST(M148_Text, ALeadershipTestItsMortalWoundsAndTheChoiceHaveWords) {
    GameState gs = dark_pact_window();
    const UnitId legion = unit_with(gs, Side::A, "Aspiring Champion").id;
    std::vector<LogEntry> log;
    const StratagemPicks picks(gs);
    const auto used = answer(gs, picks.rule_choices().front().action);
    const std::string use_line = format_event(the_one<event::RuleUsed>(used));
    EXPECT_EQ(use_line.rfind("[D-150] Side A uses Dark Pacts (", 0), 0u) << use_line;
    log.push_back(LogEntry{"use", used});
    // The Leadership test: the button's and the face-down card's words.
    ASSERT_TRUE(roll_pending(gs));
    EXPECT_EQ(std::get<decision::RollDice>(gs.pending->kind).roll, RollKind::RuleTest);
    EXPECT_EQ(roll_label(RollKind::RuleTest), "Rule's test");
    const std::optional<DiceCard> prompt = roll_prompt(gs, log);
    ASSERT_TRUE(prompt.has_value());
    EXPECT_EQ(prompt->title, "Leadership test");
    EXPECT_NE(prompt->purpose.find("Dark Pacts"), std::string::npos) << prompt->purpose;
    EXPECT_NE(prompt->need.find("failed: the rule's mortal wounds"), std::string::npos) << prompt->need;
    // Failed: its log line and its face-up card.
    const auto tested = roll(gs, {1, 2});
    const std::string test_line = format_event(the_one<event::RuleTestTaken>(tested));
    EXPECT_NE(test_line.find("Dark Pacts: "), std::string::npos) << test_line;
    EXPECT_NE(test_line.find("'s Leadership test: 1+2 = 3 vs 6+, failed"), std::string::npos) << test_line;
    EXPECT_TRUE(is_roll_event(GameEvent{the_one<event::RuleTestTaken>(tested)}));
    log.push_back(LogEntry{"test", tested});
    std::vector<DiceCard> cards = dice_cards(gs, log, 1);
    const DiceCard* test_card = card_titled(cards, "Leadership test");
    ASSERT_NE(test_card, nullptr);
    EXPECT_EQ(test_card->rule, "01.06");
    EXPECT_EQ(test_card->need, "2D6: need 6+ to pass");
    EXPECT_EQ(test_card->result, "3: failed");
    EXPECT_EQ(test_card->roll, RollKind::RuleTest);
    EXPECT_EQ(test_card->unit, legion);
    ASSERT_EQ(test_card->dice.size(), 2u);
    EXPECT_FALSE(test_card->dice[0].pass);
    // The D3 mortal wounds (06.02): the face-down card, the line and the face-up card.
    ASSERT_TRUE(roll_pending(gs));
    const std::optional<DiceCard> mw_prompt = roll_prompt(gs, log);
    ASSERT_TRUE(mw_prompt.has_value());
    EXPECT_NE(mw_prompt->purpose.find("Dark Pacts: mortal wounds on "), std::string::npos) << mw_prompt->purpose;
    EXPECT_EQ(mw_prompt->need, "D3: the number of mortal wounds");
    const auto rolled = roll(gs, {5});
    const std::string mw_line = format_event(the_one<event::RuleDiceRolled>(rolled));
    EXPECT_NE(mw_line.find("Dark Pacts: 5 -> 3 mortal wound(s) on "), std::string::npos) << mw_line;
    log.push_back(LogEntry{"mortal wounds", rolled});
    cards = dice_cards(gs, log, 2);
    const DiceCard* mw_card = card_titled(cards, "Rule's mortal wounds");
    ASSERT_NE(mw_card, nullptr);
    EXPECT_EQ(mw_card->rule, "06.02");
    EXPECT_EQ(mw_card->result, "3 mortal wounds");
    EXPECT_EQ(mw_card->roller, Side::A);
    // The casualties, then the choice: a button per ability, its line once chosen.
    ASSERT_TRUE(std::holds_alternative<decision::OrderCasualties>(gs.pending->kind));
    const UnitId target = std::get<decision::OrderCasualties>(gs.pending->kind).target;
    answer(gs, action::OrderCasualties{target, model_ids(*find_unit_anywhere(gs, target))});
    ASSERT_TRUE(std::holds_alternative<decision::ChooseRuleOption>(gs.pending->kind));
    const std::string hint = decision_hint(gs).value_or("");
    EXPECT_EQ(hint.rfind("Dark Pacts (", 0), 0u) << hint;
    EXPECT_NE(hint.find("): choose one of its 2 options; it holds until the end of the phase (app 01.02.02)."),
              std::string::npos)
        << hint;
    const std::vector<GameAction> options = legal_actions(gs, Side::A);
    EXPECT_EQ(make_decision_view(options).buttons, options);  // a button each, worded by action_label
    EXPECT_EQ(action_label(gs, action::ChooseRuleOption{0}), "Dark Pacts: [LETHAL HITS]");
    EXPECT_EQ(action_label(gs, action::ChooseRuleOption{1}), "Dark Pacts: [SUSTAINED HITS 1]");
    const auto chosen = answer(gs, action::ChooseRuleOption{1});
    const std::string chosen_line = format_event(the_one<event::RuleOptionChosen>(chosen));
    EXPECT_EQ(chosen_line.rfind("[D-150] Dark Pacts (", 0), 0u) << chosen_line;
    EXPECT_NE(chosen_line.find("): [SUSTAINED HITS 1]"), std::string::npos) << chosen_line;
}

TEST(M148_Text, ASelectionHasAButtonPerUnitAndItsLine) {
    // Focus of Hatred: at the start of Side A's Command phase, its player selects an enemy unit.
    GameState gs = played_to([](const GameState& g) {
        return std::holds_alternative<decision::SelectRuleTargets>(g.pending->kind) && g.pending->side == Side::A;
    });
    const UnitId gants = unit_with(gs, Side::B, "Termagants").id;
    const std::vector<GameAction> legal = legal_actions(gs, Side::A);
    ASSERT_EQ(legal.size(), 1u);
    EXPECT_EQ(make_decision_view(legal).buttons, legal);
    EXPECT_EQ(decision_hint(gs), "Focus of Hatred: select 1 of the 1 units listed; the selection holds until the start "
                                 "of your next Command phase (app 01.02.02).");
    const std::string headline = describe(gs, *gs.pending);
    EXPECT_EQ(headline.find("(D-150) (D-150)"), std::string::npos) << headline;
    const std::string label = action_label(gs, legal.front());
    EXPECT_EQ(label.rfind("Focus of Hatred: select Termagants", 0), 0u) << label;
    const auto selected = answer(gs, legal.front());
    const event::RuleUnitsSelected e = the_one<event::RuleUnitsSelected>(selected);
    EXPECT_EQ(e.units, (std::vector<UnitId>{gants}));
    const std::string line = format_event(e);
    EXPECT_EQ(line.rfind("[D-150] Side A selects ", 0), 0u) << line;
    EXPECT_NE(line.find("(Focus of Hatred: focus)"), std::string::npos) << line;
}

TEST(M148_DiceCards, ABattleShockTestAndARulesD6HaveTheirCards) {
    GameState gs = played_to([](const GameState& g) {
        return std::holds_alternative<decision::SelectRuleTargets>(g.pending->kind) && g.pending->side == Side::A;
    });
    const UnitId gants = unit_with(gs, Side::B, "Termagants").id;
    // Shadow in the Warp: a Battle-shock test on 3D6 (Synapse's) with its -1.
    LeadershipRoll l;
    l.roll.dice = {3, 2};
    l.third_die = 1;
    l.modifier = -1;
    l.target = 7;
    l.success = false;
    const event::RuleTestTaken shadow{"Shadow in the Warp", gants, true, l, true};
    const std::string line = format_event(shadow);
    EXPECT_NE(line.find("Shadow in the Warp: "), std::string::npos) << line;
    EXPECT_NE(line.find("'s Battle-shock test: 3+2+1-1 = 5 vs 7+, failed (battle-shocked)"), std::string::npos) << line;
    // Eye of Abaddon: a D6, 1CP on a 4+.
    const event::RuleDiceRolled eye{"Eye of Abaddon", Side::A, std::nullopt, {5}, 0, 4, true};
    EXPECT_EQ(format_event(eye), "[D-150] Eye of Abaddon: rolled 5 (4+ succeeds)");
    EXPECT_TRUE(is_roll_event(GameEvent{eye}));
    const std::vector<LogEntry> log{LogEntry{"rules", {shadow, eye}}};
    const std::vector<DiceCard> cards = dice_cards(gs, log, 0);
    const DiceCard* test_card = card_titled(cards, "Battle-shock test");
    ASSERT_NE(test_card, nullptr);
    EXPECT_EQ(test_card->rule, "01.07");
    EXPECT_EQ(test_card->need, "3D6 -1: need 7+ to pass");
    EXPECT_EQ(test_card->result, "5: battle-shocked");
    EXPECT_EQ(test_card->roller, Side::B);
    EXPECT_EQ(test_card->dice.size(), 3u);
    const DiceCard* d6 = card_titled(cards, "Rule's roll");
    ASSERT_NE(d6, nullptr);
    EXPECT_EQ(d6->purpose, "Eye of Abaddon");
    EXPECT_EQ(d6->need, "On a 4+ the rule takes effect");
    EXPECT_EQ(d6->result, "Succeeds");
    ASSERT_EQ(d6->dice.size(), 1u);
    EXPECT_TRUE(d6->dice[0].pass);
}
