// M104 (D-106): the client's side of 24.12 Feel No Pain and 24.08 Deadly Demise: their help says they are applied, the
// new rolls' face-down and rolled dice cards and log lines, and 24.02's choice of a Deadly Demise instance as buttons.

#include <gtest/gtest.h>

#include <string>
#include <variant>
#include <vector>

#include "action_text.hpp"
#include "core/engine/engine.hpp"
#include "core/model/unit_ability.hpp"
#include "decision_view.hpp"
#include "dice_cards.hpp"
#include "event_text.hpp"
#include "rules_help.hpp"
#include "session.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::client;

namespace {

constexpr std::size_t kMarines = 0;
constexpr std::size_t kGants = 1;

bool contains(const std::string& s, const std::string& part) { return s.find(part) != std::string::npos; }

// Side B's Shoot step on V1 with D 2 Fleshborers, these abilities on the Intercessors, one Fleshborer fired: a hit, a
// wound and a failed save, waiting for the Intercessors' casualty order.
GameState one_failed_save(std::vector<std::string> abilities) {
    GameState gs = wh40k::test::shoot_step_state(Side::B);
    for (Model& m : gs.units[kGants].models) m.weapons[0].profiles[0].damage = DiceExpr::fixed(2);
    for (const std::string& a : abilities) gs.units[kMarines].abilities.push_back(make_ability_text(a, "stand-in"));
    ScriptedDice dice{4, 4, 1};
    apply_action(gs, Side::B,
                 action::Shoot{gs.units[kGants].id, ShootingType::Normal,
                               {ShotDeclaration{gs.units[kGants].models[0].id, 0, 0, gs.units[kMarines].id}}},
                 dice);
    return gs;
}

std::vector<GameEvent> order_and(GameState& gs) {
    const UnitId target = std::get<decision::OrderCasualties>(gs.pending->kind).target;
    return apply_action_paced(gs, gs.pending->side,
                              action::OrderCasualties{target, wh40k::test::model_ids(*gs.find_unit(target))});
}

std::vector<GameEvent> roll(GameState& gs, std::initializer_list<int> faces) {
    const auto& d = std::get<decision::RollDice>(gs.pending->kind);
    ScriptedDice dice(faces);
    return apply_action_paced(gs, gs.pending->side, action::RollDice{d.roll, d.unit}, dice);
}

}  // namespace

TEST(M104_UnitAbilityHelp, FeelNoPainAndDeadlyDemiseAreInTheGame) {
    for (const char* name : {"Feel No Pain 5+", "Deadly Demise D6", "Deadly Demise 1"}) {
        const HelpEntry h = unit_ability_help(*parse_unit_ability(name));
        EXPECT_TRUE(h.in_this_game) << name;
        EXPECT_FALSE(contains(h.summary, "Not applied")) << h.summary;
    }
    EXPECT_TRUE(contains(unit_ability_help(*parse_unit_ability("Deadly Demise D3")).summary, "friend and foe"));
    EXPECT_TRUE(contains(unit_ability_help(*parse_unit_ability("Feel No Pain 5+")).summary, "mortal wounds"));
    // An unreadable one is not applied.
    EXPECT_FALSE(unit_ability_help(*parse_unit_ability("Feel No Pain 5+*")).in_this_game);
}

TEST(M104_DiceCards, AFeelNoPainRollHasItsFaceDownAndRolledCards) {
    GameState gs = one_failed_save({"Feel No Pain 5+"});
    order_and(gs);
    const std::optional<DiceCard> prompt = roll_prompt(gs, {});
    ASSERT_TRUE(prompt.has_value());
    EXPECT_EQ(prompt->title, "Feel No Pain rolls");
    EXPECT_EQ(prompt->rule, "24.12");
    EXPECT_EQ(prompt->roller, Side::A);
    EXPECT_EQ(prompt->dice.size(), 2u);
    EXPECT_TRUE(contains(prompt->need, "5+")) << prompt->need;
    const std::vector<GameEvent> events = roll(gs, {5, 2});
    const std::vector<DiceCard> cards = dice_cards(gs, {LogEntry{"roll", events}}, 0);
    ASSERT_EQ(cards.size(), 1u);
    EXPECT_EQ(cards[0].rule, "24.12");
    EXPECT_EQ(cards[0].roll, RollKind::FeelNoPain);
    ASSERT_EQ(cards[0].dice.size(), 2u);
    EXPECT_TRUE(cards[0].dice[0].pass);
    EXPECT_FALSE(cards[0].dice[1].pass);
    EXPECT_TRUE(contains(cards[0].result, "1 wound not lost")) << cards[0].result;
    bool logged = false;
    for (const GameEvent& e : events) {
        const std::string line = format_event(e);
        if (std::holds_alternative<event::FeelNoPainRolled>(e)) {
            logged = true;
            EXPECT_EQ(line, "[24.12] Feel No Pain 5+ for model " +
                                std::to_string(gs.units[kMarines].models[0].id.v) + " of unit " +
                                std::to_string(gs.units[kMarines].id.v) + ": 5 2 -> 1 not lost");
        }
        if (std::holds_alternative<event::SavesResolved>(e)) {
            EXPECT_TRUE(contains(line, "Feel No Pain rolled for 2 wounds, 1 lost")) << line;
        }
    }
    EXPECT_TRUE(logged);
}

TEST(M104_DiceCards, ADeadlyDemiseHasItsCardsAndLogLines) {
    GameState gs = one_failed_save({"Deadly Demise D3"});
    order_and(gs);
    const std::optional<DiceCard> prompt = roll_prompt(gs, {});
    ASSERT_TRUE(prompt.has_value());
    EXPECT_EQ(prompt->title, "Deadly Demise roll");
    EXPECT_EQ(prompt->dice.size(), 1u);
    std::vector<GameEvent> events = roll(gs, {6});
    std::vector<DiceCard> cards = dice_cards(gs, {LogEntry{"roll", events}}, 0);
    ASSERT_EQ(cards.size(), 1u);
    EXPECT_EQ(cards[0].rule, "24.08");
    EXPECT_TRUE(cards[0].dice.at(0).pass);
    EXPECT_TRUE(contains(cards[0].result, "A deadly demise: ")) << cards[0].result;
    for (const GameEvent& e : events) {
        if (std::holds_alternative<event::DeadlyDemiseRolled>(e)) EXPECT_TRUE(contains(format_event(e), "within 6\""));
    }
    const std::optional<DiceCard> wounds = roll_prompt(gs, {});
    ASSERT_TRUE(wounds.has_value());
    EXPECT_EQ(wounds->title, "Deadly demise mortal wounds");
    EXPECT_TRUE(contains(wounds->purpose, "D3")) << wounds->purpose;
    events = roll(gs, {3});
    cards = dice_cards(gs, {LogEntry{"roll", events}}, 0);
    ASSERT_EQ(cards.size(), 1u);
    EXPECT_TRUE(contains(cards[0].result, "2 mortal wounds")) << cards[0].result;
    for (const GameEvent& e : events) {
        if (std::holds_alternative<event::DeadlyDemiseWoundsRolled>(e)) {
            EXPECT_TRUE(contains(format_event(e), "D3 -> 2[3] = 2")) << format_event(e);
        }
    }
}

TEST(M104_Buttons, TheDeadlyDemiseInstancesAreButtons) {
    GameState gs = one_failed_save({"Deadly Demise 1", "Deadly Demise D6"});
    order_and(gs);
    roll(gs, {6});
    ASSERT_TRUE(gs.pending && std::holds_alternative<decision::SelectDeadlyDemise>(gs.pending->kind));
    const DecisionView view = make_decision_view(legal_actions(gs, Side::A));
    ASSERT_EQ(view.buttons.size(), 2u);
    EXPECT_TRUE(view.templates.empty());
    EXPECT_EQ(action_label(gs, view.buttons[0]), "Deadly Demise 1 applies");
    EXPECT_EQ(action_label(gs, view.buttons[1]), "Deadly Demise D6 applies");
}

TEST(M104_Log, NotResolvedAndUnreadableLines) {
    EXPECT_EQ(format_event(event::UnreadableAbility{UnitId{3}, "Deadly Demise", "24.08"}),
              "[24.08] unit 3's \"Deadly Demise\" can't be read, so it is not applied");
    EXPECT_TRUE(contains(format_event(event::DeadlyDemiseNotResolved{UnitId{3}, ModelId{9}, {}}), "D-007"));
    EXPECT_TRUE(is_roll_event(event::DeadlyDemiseRolled{UnitId{3}, ModelId{9}, 2, {}}));
    EXPECT_TRUE(is_roll_event(event::FeelNoPainRolled{UnitId{3}, std::nullopt, 5, {1}}));
}

// M204 (D-234): a rule's "on a 4+ instead of a 6", and a model kept in play to shoot, in the log.
TEST(D234_Text, ARollsOwnSuccessAndAShootOnDeath) {
    const std::string made = format_event(event::DeadlyDemiseRolled{UnitId{3}, ModelId{9}, 4, {}, 4});
    EXPECT_NE(made.find("a deadly demise, but no unit"), std::string::npos) << made;
    const std::string missed = format_event(event::DeadlyDemiseRolled{UnitId{3}, ModelId{9}, 3, {}, 4});
    EXPECT_NE(missed.find("needs a 4+"), std::string::npos) << missed;
    const std::string shoots =
        format_event(event::FightOnDeathRolled{"Final Duty", UnitId{3}, ModelId{9}, 5, 3, true, true});
    EXPECT_NE(shoots.find("it shoots before it is removed"), std::string::npos) << shoots;
}
