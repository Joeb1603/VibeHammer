// M102 (D-104): the client's side of the weapon leftovers: a random X's labels, help and effect lines; the new rolls'
// dice cards and log lines; the "Roll attacks" button at the melee declaration; 24.23's choice as a row of buttons.

#include <gtest/gtest.h>

#include <algorithm>
#include <string>
#include <variant>
#include <vector>

#include "action_text.hpp"
#include "board_interaction.hpp"
#include "core/engine/engine.hpp"
#include "core/rules/attacks.hpp"
#include "core/rules/fight.hpp"
#include "datasheet_view.hpp"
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
const DiceExpr kD3{1, 3, 0};

bool contains(const std::string& s, const std::string& part) { return s.find(part) != std::string::npos; }

// Side A's Fight step after the charge, the Intercessors selected to fight with D3-attack Knives and Fists.
GameState random_a_fight() {
    GameState gs = wh40k::test::after_successful_charge();
    for (Model& m : gs.units[kMarines].models) m.weapons[2].profiles[0].attacks = kD3;
    while (!(gs.pending && std::holds_alternative<decision::SelectUnitToFight>(gs.pending->kind))) {
        apply_action(gs, wh40k::test::decider(gs), legal_actions(gs, wh40k::test::decider(gs)).front());
    }
    apply_action(gs, Side::A, action::SelectToFight{gs.units[kMarines].id, FightType::Normal});
    return gs;
}

// Side B's Termagants with [LETHAL HITS] and [DEVASTATING WOUNDS] have rolled two critical hits.
GameState lethal_choice_pending() {
    GameState gs = wh40k::test::shoot_step_state(Side::B);
    for (Model& m : gs.units[kGants].models) {
        m.weapons[0].profiles[0].abilities.push_back(ability::LethalHits{});
        m.weapons[0].profiles[0].abilities.push_back(ability::DevastatingWounds{});
    }
    ScriptedDice dice{6, 6};
    apply_action(gs, Side::B,
                 action::Shoot{gs.units[kGants].id, ShootingType::Normal,
                               {ShotDeclaration{gs.units[kGants].models[0].id, 0, 0, gs.units[kMarines].id},
                                ShotDeclaration{gs.units[kGants].models[1].id, 0, 0, gs.units[kMarines].id}}},
                 dice);
    EXPECT_TRUE(gs.pending && std::holds_alternative<decision::ChooseAutomaticWounds>(gs.pending->kind));
    return gs;
}

}  // namespace

TEST(M102_Labels, ARandomXHasItsLabelAndHelp) {
    EXPECT_EQ(weapon_ability_label(ability::SustainedHits{0, {}, kD3}), "[SUSTAINED HITS D3]");
    EXPECT_EQ(weapon_ability_label(ability::RapidFire{0, DiceExpr{1, 6, 3}}), "[RAPID FIRE D6+3]");
    EXPECT_EQ(weapon_ability_label(ability::SustainedHits{1}), "[SUSTAINED HITS 1]");  // as before
    const HelpEntry sustained = weapon_ability_help(ability::SustainedHits{0, {}, kD3});
    EXPECT_TRUE(sustained.in_this_game);
    EXPECT_TRUE(contains(sustained.summary, "D3 extra hits")) << sustained.summary;
    const HelpEntry rapid = weapon_ability_help(ability::RapidFire{0, kD3});
    EXPECT_TRUE(contains(rapid.summary, "+D3 attacks")) << rapid.summary;
    EXPECT_TRUE(contains(weapon_ability_help(ability::LethalHits{}).summary, "[DEVASTATING WOUNDS]"));
    // A melee weapon's random A is in the game now.
    WeaponProfile knives;
    knives.name = "Knives";
    knives.kind = WeaponKind::Melee;
    knives.attacks = kD3;
    const auto help = random_attacks_help(knives);
    ASSERT_TRUE(help.has_value());
    EXPECT_TRUE(help->in_this_game);
    EXPECT_EQ(help->rule, "D-104");
}

TEST(M102_EffectLines, ARandomXAndTheChoiceOfLethalHitsSayWhatTheyDo) {
    WeaponProfile weapon;
    weapon.name = "Test cannon";
    weapon.kind = WeaponKind::Ranged;
    weapon.range_mm = inches_to_mm(24.0f);
    weapon.skill = 3;
    weapon.attacks = DiceExpr::fixed(2);
    weapon.abilities = {ability::RapidFire{0, kD3}, ability::SustainedHits{0, {}, kD3}};
    WeaponSelection sel;
    sel.target_within_half_range = true;
    const std::vector<WeaponSelection> sels{sel};
    const AttackContext shooting{AttackType::Shooting, false};
    const std::vector<EffectLine> lines = effect_lines(weapon, sels, shooting, ShootingType::Normal);
    ASSERT_EQ(lines.size(), 2u);
    EXPECT_TRUE(contains(lines[0].text, "Rapid Fire D3: +D3 attack dice per model")) << lines[0].text;
    EXPECT_EQ(lines[0].kind, EffectKind::Active);
    EXPECT_TRUE(contains(lines[1].text, "Sustained Hits D3")) << lines[1].text;
    EXPECT_TRUE(contains(lines[1].text, "rolled for each critical hit")) << lines[1].text;
    weapon.abilities = {ability::LethalHits{}, ability::DevastatingWounds{}};
    const std::vector<EffectLine> lethal = effect_lines(weapon, sels, shooting, ShootingType::Normal);
    EXPECT_TRUE(contains(lethal[0].text, "you choose")) << lethal[0].text;
}

TEST(M102_Log, TheNewRollsAndTheChoiceHaveLogLines) {
    const GameEvent sustained = event::SustainedHitsRolled{0, kD3, {CharacteristicRoll{{2}, 1}, CharacteristicRoll{{6}, 3}}, 4};
    const std::string s = format_event(sustained);
    EXPECT_TRUE(contains(s, "[24.36]")) << s;
    EXPECT_TRUE(contains(s, "4 additional hits")) << s;
    EXPECT_TRUE(is_roll_event(sustained));
    const GameEvent chosen = event::AutomaticWoundsChosen{UnitId{2}, 0, 1, 2};
    EXPECT_TRUE(contains(format_event(chosen), "1 of 2 critical hits")) << format_event(chosen);
    EXPECT_FALSE(is_roll_event(chosen));
    const GameEvent melee = event::MeleeAttacksRolled{
        UnitId{1}, {MeleeRandomAttacks{MeleeWeaponChoice{ModelId{3}, 2, 0}, DiceExpr{1, 6, 2}, CharacteristicRoll{{4}, 6}}}};
    const std::string m = format_event(melee);
    EXPECT_TRUE(contains(m, "[04.02]")) << m;
    EXPECT_TRUE(contains(m, "D6+2 -> 4+2 = 6")) << m;
    EXPECT_TRUE(is_roll_event(melee));
    // A random [RAPID FIRE] X in the attack-dice line, and in the count of the dice still to roll.
    const GameEvent rf = event::AttackDiceRolled{
        0, {AttackDiceRoll{0, ModelId{3}, DiceExpr::fixed(2), CharacteristicRoll{{}, 2}, 0, CharacteristicRoll{{5}, 3}}}, 5};
    EXPECT_TRUE(contains(format_event(rf), "[RAPID FIRE] rolled 5 -> +3 = 5")) << format_event(rf);
    EXPECT_EQ(attack_count_text(0, {RandomAttackDice{0, ModelId{3}, DiceExpr::fixed(2), 0, kD3}}), "2 + D3");
    EXPECT_EQ(roll_label(RollKind::SustainedHits), "Sustained hits");
    EXPECT_EQ(roll_label(RollKind::MeleeAttacks), "Attack dice");
}

TEST(M102_Melee, TheBarOffersRollAttacksAndTheRollHasItsCard) {
    GameSession session(random_a_fight(), {false, false});  // the rolls wait for the players (dice pop-ups on)
    const GameState& gs = session.state();
    ASSERT_TRUE(gs.pending && std::holds_alternative<decision::DeclareMeleeAttacks>(gs.pending->kind));
    const BoardInteraction board(gs, session.legal());
    const std::vector<GameAction> steps = board.step_buttons();
    const auto roll = std::find_if(steps.begin(), steps.end(), [](const GameAction& a) {
        return std::holds_alternative<action::SelectRandomAttackWeapons>(a);
    });
    ASSERT_NE(roll, steps.end());
    const std::string label = action_label(gs, *roll);
    EXPECT_EQ(label.rfind("Roll attacks: Knives and Fists (D3)", 0), 0u) << label;
    ASSERT_TRUE(session.submit(*roll).ok());
    // The roll waits for the player: its face-down card.
    ASSERT_TRUE(roll_pending(session.state()));
    const std::optional<DiceCard> prompt = roll_prompt(session.state(), session.log());
    ASSERT_TRUE(prompt.has_value());
    EXPECT_EQ(prompt->title, "Attack dice");
    EXPECT_EQ(prompt->rule, "04.02");
    EXPECT_FALSE(prompt->dice.empty());
    const std::size_t before = session.log().size();
    const auto& d = std::get<decision::RollDice>(session.state().pending->kind);
    ASSERT_TRUE(session.submit(GameAction{action::RollDice{d.roll, d.unit}}).ok());
    const std::vector<DiceCard> cards = dice_cards(session.state(), session.log(), before);
    ASSERT_FALSE(cards.empty());
    EXPECT_EQ(cards.front().title, "Attack dice");
    EXPECT_TRUE(contains(cards.front().result, "attacks in all")) << cards.front().result;
}

TEST(M102_LethalHits, TheChoiceIsARowOfButtons) {
    GameSession session(lethal_choice_pending(), {false, false});
    const GameState& gs = session.state();
    const DecisionView view = make_decision_view(session.legal());
    EXPECT_TRUE(view.templates.empty());
    ASSERT_EQ(view.buttons.size(), 3u);
    EXPECT_EQ(action_label(gs, view.buttons[0]), "Lethal hits: 2 wound automatically");
    EXPECT_EQ(action_label(gs, view.buttons[1]), "Lethal hits: 1 wounds automatically");
    EXPECT_EQ(action_label(gs, view.buttons[2]), "Lethal hits: roll to wound for all");
    EXPECT_TRUE(contains(describe(gs, *gs.pending), "[LETHAL HITS]"));
    ASSERT_TRUE(session.submit(view.buttons[2]).ok());
    EXPECT_TRUE(roll_pending(session.state()));
}
