// M153 (D-155): the client for army rules. Each modifier with its source on the dice cards and in the attack previews
// (core's selection_attack_values, the characteristic queries with the state), the auras on the board (22.01: core's
// auras_in_play), the rules in effect on a unit (the datasheet window), a side's stratagems with whether each is usable
// now (15.01), and the cards of what a decision is about: a window's stratagems (core and faction, WHEN / TARGET /
// EFFECT / CP) and rules, a rule's own decisions. Every word from structure (D-135). With army rules off nothing new.

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "action_text.hpp"
#include "army_rules_view.hpp"
#include "core/engine/engine.hpp"
#include "core/geometry/units.hpp"
#include "core/rules/attacks.hpp"
#include "core/rules/record_effects.hpp"
#include "core/rules/record_stratagems.hpp"
#include "dice_cards.hpp"
#include "saved_game.hpp"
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
Json chaos_lord(float x = 45.0f) {
    return unit_json("chaos_chaos_space_marines/chaos_lord.json",
                     {{"Chaos Lord", 1, {"Plasma pistol", "Astartes chainblade"}}}, x);
}
Json with_enhancement(Json unit, const std::string& name) {
    unit["enhancement"] = Json{{"name", name}};
    return unit;
}
Json hive_tyrant(float x = 45.0f) {
    return unit_json("tyranids/hive_tyrant.json",
                     {{"Hive Tyrant", 1, {"Heavy venom cannon", "Monstrous bonesword and lash whip"}}}, x);
}

bool has(const std::string& s, const std::string& part) { return s.find(part) != std::string::npos; }

bool any_line(const std::vector<EffectLine>& lines, const std::string& part) {
    return std::any_of(lines.begin(), lines.end(), [&part](const EffectLine& l) { return has(l.text, part); });
}
bool any_text(const std::vector<std::string>& lines, const std::string& part) {
    return std::any_of(lines.begin(), lines.end(), [&part](const std::string& l) { return has(l, part); });
}

// The Termagants engaged with the Legionaries 2" from the Hive Tyrant (in Synapse range); a second Termagants unit far
// from it. `rules` false: the same battle with army rules off.
Json synapse_scenario(bool rules) {
    const Json battle = small_battle({legionaries()}, {termagants(), hive_tyrant(), termagants(50.0f)});
    return rules ? without_records(with_stock_rules(battle), m151_rule_names()) : battle;
}
void place(GameState& gs) {
    row_at(gs.units[1], 20, 30, +1);
    row_at(unit_with(gs, Side::B, "Hive Tyrant"), 20.0f, 34.0f, +1);
    row_at(gs.units[3], 45, 40, +1);
    row_below(unit_with(gs, Side::A, "Aspiring Champion"), gs.units[1].models.front(), 0.5f);
}
GameState synapse_battle(bool rules) {
    GameState gs = build(synapse_scenario(rules));
    place(gs);
    return gs;
}

// A log in which the Termagants (unit 1) fight the Legionaries with their claws: declared, gathered, a wound roll made.
std::vector<LogEntry> claws_log(const GameState& gs) {
    const Unit& gants = gs.units[1];
    const Model& g = gants.models.front();
    const WeaponSelection sel =
        select_weapon_target(gs, g.id, weapon_index(g, "Chitinous claws and teeth"), 0, gs.units[0].id);
    const std::vector<WeaponSelection> sels{sel};
    const AttackContext context = fighting_context(gants);
    WoundRolls wounds;
    wounds.required = 4;
    wounds.rolls.push_back(WoundRoll{5, 5, WoundOutcome::Wound});
    HitRolls hits;
    hits.rolls.push_back(HitRoll{4, 4, HitOutcome::Hit});
    return {LogEntry{"fight",
                     {event::MeleeAttacksDeclared{gants.id, sels},
                      event::AttackBatchesGathered{gants.id, gather_attack_batches(gs, sels, context), context},
                      event::HitRollsMade{0, hits}, event::WoundRollsMade{0, wounds}}}};
}

const DiceCard* card_titled(const std::vector<DiceCard>& cards, const std::string& title) {
    const auto it = std::find_if(cards.begin(), cards.end(), [&title](const DiceCard& c) { return c.title == title; });
    return it == cards.end() ? nullptr : &*it;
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
void drive(GameState& gs, Stop stop, int limit = 800) {
    for (int i = 0; i < limit && gs.pending && !stop(gs); ++i) apply_action_paced(gs, decider(gs), neutral(gs));
}

// The stock lists' rules, the Legionaries 12" below the Termagants (M148's battle), played paced to Side A's Shoot step.
GameState shoot_step() {
    GameState gs = build(with_stock_rules(small_battle({legionaries()}, {termagants()})));
    Unit& gants = unit_with(gs, Side::B, "Termagants");
    row_at(gants, 20, 30, +1);
    row_below(unit_with(gs, Side::A, "Aspiring Champion"), gants.models.front(), 12.0f);
    start_game_paced(gs);
    drive(gs, [](const GameState& g) {
        return std::holds_alternative<decision::Shoot>(g.pending->kind) && g.pending->side == Side::A;
    });
    EXPECT_TRUE(std::holds_alternative<decision::Shoot>(gs.pending->kind));
    return gs;
}

action::Shoot boltguns(const GameState& gs) {
    GameState copy = gs;
    const Unit& legion = unit_with(copy, Side::A, "Aspiring Champion");
    action::Shoot shoot{legion.id, ShootingType::Normal, {}};
    for (const Model& m : legion.models) {
        shoot.shots.push_back(ShotDeclaration{m.id, weapon_index(m, "Boltgun"), 0, unit_with(copy, Side::B, "Termagants").id});
    }
    return shoot;
}

// Side A's Dark Pact window (the boltguns fired at the Termagants, no CP).
GameState dark_pact_window() {
    GameState gs = shoot_step();
    gs.command_points = {0, 0};
    ScriptedDice none{std::vector<int>{}};
    apply_action_paced(gs, Side::A, boltguns(gs), none);
    EXPECT_TRUE(window_pending(gs));
    return gs;
}

// Dark Pacts used, its Leadership test passed: the choice of Lethal Hits or Sustained Hits 1 (ChooseRuleOption).
GameState dark_pact_choice() {
    GameState gs = dark_pact_window();
    for (const GameAction& a : legal_actions(gs, Side::A)) {
        if (std::holds_alternative<action::UseRule>(a)) {
            ScriptedDice none{std::vector<int>{}};
            apply_action_paced(gs, Side::A, a, none);
            break;
        }
    }
    drive(gs, [](const GameState& g) { return std::holds_alternative<decision::ChooseRuleOption>(g.pending->kind); }, 20);
    EXPECT_TRUE(std::holds_alternative<decision::ChooseRuleOption>(gs.pending->kind));
    return gs;
}

// Side B's Command phase window (M149's): the Termagants with 6 models destroyed, the Hive Tyrant near, 1CP: ENDLESS
// SWARM can be used.
GameState swarm_window() {
    Json scenario = without_records(
        with_stock_rules(small_battle({legionaries()}, {termagants(), hive_tyrant()})), m151_rule_names());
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
    for (int i = 0; i < 800 && gs.pending; ++i) {
        if (window_pending(gs) && window_info(gs)->timing == WindowTiming::CommandAbilities && gs.pending->side == Side::B) {
            break;
        }
        if (phase_of(gs.flow.stage) == Phase::Command) gs.command_points = {0, 1};
        if (roll_pending(gs) && roll_dice_info(gs)->roll == RollKind::BattleShock) {
            const auto& r = std::get<decision::RollDice>(gs.pending->kind);
            ScriptedDice sixes{std::vector<int>(static_cast<std::size_t>(roll_dice_info(gs)->dice), 6)};
            apply_action_paced(gs, gs.pending->side, action::RollDice{r.roll, r.unit}, sixes);
            continue;
        }
        apply_action_paced(gs, decider(gs), neutral(gs));
    }
    EXPECT_TRUE(window_pending(gs));
    return gs;
}

// The Termagants' claws' wound roll waiting, in Synapse range (their hit rolls all 6s).
GameState termagants_wound_roll() {
    GameState fight = synapse_battle(true);
    const UnitId gants = fight.units[1].id;
    start_game_paced(fight);
    drive(fight, [gants](const GameState& g) {
        return roll_pending(g) && roll_dice_info(g)->roll == RollKind::Hit && g.flow.attack &&
               g.flow.attack->attacker == gants && g.flow.attack->context.type == AttackType::Fighting;
    }, 4000);
    EXPECT_TRUE(roll_pending(fight) && roll_dice_info(fight)->roll == RollKind::Hit);
    if (!roll_pending(fight)) return fight;
    const auto& r = std::get<decision::RollDice>(fight.pending->kind);
    ScriptedDice sixes{std::vector<int>(static_cast<std::size_t>(roll_dice_info(fight)->dice), 6)};
    apply_action_paced(fight, fight.pending->side, action::RollDice{r.roll, r.unit}, sixes);
    drive(fight, [](const GameState& g) { return roll_pending(g) && roll_dice_info(g)->roll == RollKind::Wound; }, 20);
    EXPECT_TRUE(roll_pending(fight) && roll_dice_info(fight)->roll == RollKind::Wound);
    return fight;
}

Stratagem stratagem_named(const GameState& gs, Side side, const std::string& name) {
    for (const Stratagem s : faction_stratagems(gs, side)) {
        if (stratagem_label(gs, s) == name) return s;
    }
    throw std::logic_error("no stratagem " + name);
}

std::uint32_t record_named(const GameState& gs, const std::string& name) {
    for (std::uint32_t i = 0; i < gs.army_rules->records.size(); ++i) {
        if (record_name(gs, i) == name) return i;
    }
    throw std::logic_error("no record " + name);
}

}  // namespace

// ---- Army rules off: nothing new ----

TEST(M153_Off, ArmyRulesOffShowNothingNew) {
    const GameState gs = synapse_battle(false);
    EXPECT_TRUE(aura_views(gs).empty());
    EXPECT_TRUE(stratagem_list(gs, Side::A).empty());
    EXPECT_TRUE(stratagem_list(gs, Side::B).empty());
    for (const Unit& u : gs.units) EXPECT_TRUE(army_rule_lines(gs, u).empty());
    EXPECT_TRUE(battle_shock_record_lines(gs, gs.units[1].id).empty());
    EXPECT_TRUE(charge_record_lines(gs, gs.units[0].id, {gs.units[1].id}).empty());
    // The dice cards as before: the wound card has no notes, the hit card only the abilities' (no record line).
    const std::vector<DiceCard> cards = dice_cards(gs, claws_log(gs), 0);
    const DiceCard* wound = card_titled(cards, "Wound rolls");
    ASSERT_NE(wound, nullptr);
    EXPECT_TRUE(wound->notes.empty());
    // A started game's decisions have no cards.
    GameState started = gs;
    start_game_paced(started);
    EXPECT_TRUE(decision_cards(started).empty());
}

// ---- Each modifier with its source (app 02.02.01) ----

TEST(M153_Modifiers, AModifierIsWordedWithItsSource) {
    const ModifierSource heavy{CoreSource::Heavy, std::nullopt};
    const GameState gs = synapse_battle(true);
    EXPECT_EQ(modifier_source_name(gs, heavy), "[HEAVY] (24.16)");
    EXPECT_EQ(modifier_source_name(gs, ModifierSource{std::nullopt, record_named(gs, "Synapse")}), "Synapse");
    EXPECT_EQ(modifier_words(ModifiedValue::HitRoll, improve(ModifiedValue::HitRoll, 1, heavy)), "+1 to hit");
    EXPECT_EQ(modifier_words(ModifiedValue::WoundRoll, worsen(ModifiedValue::WoundRoll, 1, heavy)), "-1 to wound");
    EXPECT_EQ(modifier_words(ModifiedValue::Strength, improve(ModifiedValue::Strength, 1, heavy)), "S +1");
    EXPECT_EQ(modifier_words(ModifiedValue::Skill, improve(ModifiedValue::Skill, 1, heavy)), "BS/WS improved by 1");
    EXPECT_EQ(modifier_words(ModifiedValue::ArmourPenetration, improve(ModifiedValue::ArmourPenetration, 1, heavy)),
              "AP improved by 1");
    Modifier zero = core_modifier(ModifierOp::Set, 0, CoreSource::TestOnly);
    EXPECT_EQ(modifier_words(ModifiedValue::Damage, zero), "D set to 0");
    // Only a record's modifiers get a line (the core's are named by the cards' own notes).
    const std::vector<Modifier> mods{improve(ModifiedValue::HitRoll, 1, heavy),
                                     improve(ModifiedValue::HitRoll, 1, ModifierSource{std::nullopt, record_named(gs, "Synapse")})};
    const std::vector<EffectLine> lines = record_modifier_lines(gs, ModifiedValue::HitRoll, mods);
    ASSERT_EQ(lines.size(), 1u);
    EXPECT_EQ(lines.front().text, "Synapse: +1 to hit");
}

TEST(M153_DiceCards, TheWoundCardNamesSynapsesStrengthAndTheBattleShockCardItsThirdDie) {
    const GameState gs = synapse_battle(true);
    const std::vector<DiceCard> cards = dice_cards(gs, claws_log(gs), 0);
    const DiceCard* wound = card_titled(cards, "Wound rolls");
    ASSERT_NE(wound, nullptr);
    EXPECT_TRUE(any_line(wound->notes, "Synapse: S +1")) << (wound->notes.empty() ? "" : wound->notes.front().text);
    const DiceCard* hit = card_titled(cards, "Hit rolls");
    ASSERT_NE(hit, nullptr);
    EXPECT_FALSE(any_line(hit->notes, "Synapse"));  // Synapse changes S, not the hit roll
    // A card whose attack no longer has the record (the Hive Tyrant gone) names no source it can't prove.
    GameState gone = gs;
    gone.units.erase(gone.units.begin() + 2);
    const std::vector<DiceCard> later_cards = dice_cards(gone, claws_log(gs), 0);
    const DiceCard* later = card_titled(later_cards, "Wound rolls");
    ASSERT_NE(later, nullptr);
    EXPECT_FALSE(any_line(later->notes, "Synapse"));
    // 01.07 in Synapse range: 3D6, Synapse named.
    LeadershipRoll l;
    l.roll = TwoD6{{3, 4}};
    l.third_die = 2;
    l.target = 7;
    l.success = true;
    BattleShockRoll roll;
    roll.leadership = l;
    const std::vector<LogEntry> log{LogEntry{"shock", {event::BattleShockRolled{gs.units[1].id, roll}}}};
    const std::vector<DiceCard> shock_cards = dice_cards(gs, log, 0);
    const DiceCard* shock = card_titled(shock_cards, "Battle-shock roll");
    ASSERT_NE(shock, nullptr);
    EXPECT_TRUE(any_line(shock->notes, "Synapse: the test rolls 3D6"));
    EXPECT_TRUE(battle_shock_record_lines(gs, gs.units[3].id).empty());  // the far Termagants: no Synapse
}

TEST(M153_Previews, AnAttacksPreviewNamesTheRecordsModifiersAndReRolls) {
    // Eager for Vengeance's +1 to hit at the focus after falling back, Focus of Hatred's re-roll (D-149).
    const ArmyList csm = taking(csm_strike_force(), 1, "Eager for Vengeance", "Chaos Lord");
    GameState gs = build(without_records(
        with_stock_rules(small_battle({with_enhancement(chaos_lord(), "Eager for Vengeance")}, {termagants()}), csm),
        m151_rule_names()));
    Unit& chaos_lord = unit_with(gs, Side::A, "Chaos Lord");
    const Unit& gants = unit_with(gs, Side::B, "Termagants");
    chaos_lord.turn_flags.fell_back = true;
    ActiveRuleEffect focus;
    focus.record = record_named(gs, "Focus of Hatred");
    focus.side = Side::A;
    focus.name = "focus";
    focus.selected = {gants.id};
    focus.until = RuleLifetime::UntilYourNextCommandPhase;
    gs.rule_effects.push_back(focus);
    const Model& m = chaos_lord.models.front();
    const WeaponSelection sel = select_weapon_target(gs, m.id, weapon_index(m, "Plasma pistol"), 0, gants.id);
    const std::vector<EffectLine> lines =
        selection_record_lines(gs, sel, AttackContext{AttackType::Shooting}, AttackRoll::All);
    EXPECT_TRUE(any_line(lines, "Eager for Vengeance: +1 to hit"));
    EXPECT_TRUE(any_line(lines, "Focus of Hatred: can re-roll the hit roll (optional)"));
    // The hit roll's lines only; the wound roll's has neither.
    EXPECT_TRUE(any_line(selection_record_lines(gs, sel, AttackContext{AttackType::Shooting}, AttackRoll::Hit),
                         "Eager for Vengeance"));
    EXPECT_FALSE(any_line(selection_record_lines(gs, sel, AttackContext{AttackType::Shooting}, AttackRoll::Wound),
                          "Eager for Vengeance"));
    // 11.04: the charge roll's +1 at the focus, by name.
    EXPECT_TRUE(any_line(charge_record_lines(gs, chaos_lord.id, {gants.id}), "Eager for Vengeance: +1 to the Charge roll"));
    EXPECT_TRUE(charge_record_lines(gs, chaos_lord.id, {}).empty());
}

TEST(M153_DiceCards, TheRollsWaitingNameTheirRecordsSources) {
    // The Termagants' wound roll: Synapse's S +1 (a loaded save has no log: the flow's selections are read).
    const GameState wound = termagants_wound_roll();
    ASSERT_TRUE(roll_pending(wound));
    const std::optional<DiceCard> wound_card = roll_prompt(wound, {});
    ASSERT_TRUE(wound_card.has_value());
    EXPECT_TRUE(any_line(wound_card->notes, "Synapse: S +1"));
    // The Legionaries' hit roll at their focus: Focus of Hatred's re-roll.
    GameState hit = dark_pact_window();
    apply_action_paced(hit, Side::A, action::DeclineStratagems{});
    ASSERT_TRUE(roll_pending(hit) && roll_dice_info(hit)->roll == RollKind::Hit);
    const std::optional<DiceCard> hit_card = roll_prompt(hit, {});
    ASSERT_TRUE(hit_card.has_value());
    EXPECT_TRUE(any_line(hit_card->notes, "Focus of Hatred: can re-roll the hit roll (optional)"));
}

TEST(M153_Headline, ARulesDecisionIsHeadedWithItsName) {
    const GameState choice = dark_pact_choice();
    EXPECT_EQ(decision_headline(choice, *choice.pending), "Side A: choose one of Dark Pacts' 2 options (D-150)");
    const GameState window = dark_pact_window();
    EXPECT_EQ(decision_headline(window, *window.pending), describe(window, *window.pending));
}

// ---- Auras (22.01) ----

TEST(M153_Auras, SynapseIsDrawnRoundItsSourceWithItsNameAndTheUnitsInIt) {
    const GameState gs = synapse_battle(true);
    const std::vector<AuraView> auras = aura_views(gs);
    const auto synapse = std::find_if(auras.begin(), auras.end(), [](const AuraView& a) { return a.name == "Synapse"; });
    ASSERT_NE(synapse, auras.end());
    EXPECT_EQ(synapse->side, Side::B);
    EXPECT_TRUE(has(synapse->effect, "3D6")) << synapse->effect;
    EXPECT_TRUE(has(synapse->effect, "S of its melee weapons")) << synapse->effect;
    EXPECT_TRUE(in_an_aura(auras, gs.units[1].id));
    EXPECT_FALSE(in_an_aura(auras, gs.units[3].id));
    // The ring: 6" out from the Hive Tyrant's base edge (01.04).
    const Model& tyrant = gs.units[2].models.front();
    const std::vector<Circle> circles = aura_circles(gs, auras);
    ASSERT_FALSE(circles.empty());
    const auto ring = std::find_if(circles.begin(), circles.end(),
                                   [&tyrant](const Circle& c) { return c.centre.x == tyrant.position.x && c.centre.y == tyrant.position.y; });
    ASSERT_NE(ring, circles.end());
    EXPECT_EQ(ring->kind, RingKind::Aura);
    EXPECT_NEAR(ring->radius_mm, circumscribed_radius(tyrant.base) + inches_to_mm(6.0f), 0.01f);
    // The tooltip inside the ring names it and the units in it; far from it, nothing.
    const std::vector<std::string> tip = aura_tooltip(gs, auras, tyrant.position);
    EXPECT_TRUE(any_text(tip, "Synapse (Side B aura, 22.01)"));
    EXPECT_TRUE(any_text(tip, "In it now: Termagants"));
    EXPECT_TRUE(aura_tooltip(gs, auras, at(58.0f, 2.0f)).empty());
}

// ---- The datasheet window ----

TEST(M153_Datasheet, TheRulesInEffectOnAUnitAreListedWithTheirSources) {
    const GameState gs = synapse_battle(true);
    const std::vector<std::string> near = army_rule_lines(gs, gs.units[1]);
    EXPECT_TRUE(any_text(near, "Synapse: ")) << (near.empty() ? "" : near.front());
    EXPECT_FALSE(any_text(army_rule_lines(gs, gs.units[3]), "Synapse: "));
}

// ---- Stratagems (15.01) ----

TEST(M153_Stratagems, ASidesListHasItsFactionStratagemsThenTheCoreTenEachUsableOrWhyNot) {
    GameState gs = swarm_window();
    ASSERT_TRUE(window_pending(gs));
    const std::vector<StratagemRow> rows = stratagem_list(gs, Side::B);
    ASSERT_EQ(rows.size(), faction_stratagems(gs, Side::B).size() + kAllStratagems.size());
    EXPECT_TRUE(rows.front().faction);
    EXPECT_FALSE(rows.back().faction);
    const auto swarm = std::find_if(rows.begin(), rows.end(), [](const StratagemRow& r) { return r.card.name == "ENDLESS SWARM"; });
    ASSERT_NE(swarm, rows.end());
    EXPECT_TRUE(swarm->usable);
    EXPECT_EQ(swarm->why, "Usable now");
    EXPECT_EQ(swarm->card.cp, 1);
    // A core stratagem not offered in this window says why; one it can't pay for names the CP (15.01).
    for (const StratagemRow& r : rows) {
        EXPECT_FALSE(r.card.when.empty()) << r.card.name;
        EXPECT_FALSE(r.why.empty()) << r.card.name;
        if (r.card.name == "Counteroffensive") EXPECT_EQ(r.why, "15.01: it costs 2 CP; you have 1 CP");
    }
    // Side A, waiting: nothing is usable now; each says why.
    for (const StratagemRow& r : stratagem_list(gs, Side::A)) EXPECT_FALSE(r.usable) << r.card.name;
}

// ---- Cards ----

TEST(M153_Cards, TheCoreStratagemsHaveCardsAndAFactionStratagemsWindowShowsItsCard) {
    for (const Stratagem s : kAllStratagems) {
        const std::optional<StratagemCard> card = core_stratagem_card(s);
        ASSERT_TRUE(card.has_value());
        EXPECT_FALSE(card->when.empty() || card->target.empty() || card->effect.empty()) << card->name;
    }
    EXPECT_EQ(core_stratagem_card(Stratagem::Counteroffensive)->cp, 2);
    const GameState gs = swarm_window();
    EXPECT_FALSE(stratagem_card(gs, Stratagem::CommandReroll).has_value());  // M149's contract kept
    const std::vector<DecisionCard> cards = decision_cards(gs);
    const auto swarm = std::find_if(cards.begin(), cards.end(), [](const DecisionCard& c) {
        return c.stratagem && c.stratagem->name == "ENDLESS SWARM";
    });
    ASSERT_NE(swarm, cards.end());
    EXPECT_EQ(*swarm->stratagem, *stratagem_card(gs, stratagem_named(gs, Side::B, "ENDLESS SWARM")));
}

TEST(M153_Cards, AnOptionalUseAndAChoiceShowTheRulesCard) {
    const GameState window = dark_pact_window();
    const std::vector<DecisionCard> cards = decision_cards(window);
    const auto pact = std::find_if(cards.begin(), cards.end(), [](const DecisionCard& c) { return c.rule && c.rule->name == "Dark Pacts"; });
    ASSERT_NE(pact, cards.end());
    const RuleCard& card = *pact->rule;
    EXPECT_TRUE(card.optional);
    EXPECT_TRUE(has(card.when, "selected to shoot")) << card.when;
    EXPECT_TRUE(has(card.when, "selected to fight")) << card.when;
    EXPECT_EQ(card.who, "this unit");
    EXPECT_TRUE(has(card.effect, "Leadership test")) << card.effect;
    EXPECT_TRUE(has(card.effect, "D3 mortal wounds")) << card.effect;
    EXPECT_TRUE(has(card.effect, "[LETHAL HITS]")) << card.effect;
    EXPECT_TRUE(has(card.effect, "[SUSTAINED HITS 1]")) << card.effect;
    EXPECT_TRUE(has(card.effect, "until the end of the phase")) << card.effect;
    std::printf("M153: %s\n", rule_card_line(card).c_str());
    // Its choice (ChooseRuleOption) shows the same card.
    const GameState choice = dark_pact_choice();
    const std::vector<DecisionCard> choice_cards = decision_cards(choice);
    ASSERT_EQ(choice_cards.size(), 1u);
    EXPECT_EQ(choice_cards.front().rule, card);
    // A limit (app 01.03.01): Mark of Legend, once per turn (M147's battle).
    const GameState lord = build(with_stock_rules(
        small_battle({with_enhancement(chaos_lord(), "Mark of Legend")}, {termagants()}),
        taking(csm_strike_force(), 1, "Mark of Legend", "Chaos Lord")));
    const RuleCard legend = rule_card(lord, record_named(lord, "Mark of Legend"), 0);
    EXPECT_EQ(legend.limit, "once per turn");
    EXPECT_TRUE(legend.optional);
    std::printf("M153: %s\n", rule_card_line(legend).c_str());
}

TEST(M153_Cards, EveryStockRecordsEffectIsWordedWithoutRawJson) {
    const GameState gs = build(with_stock_rules(small_battle({legionaries()}, {termagants()})));
    for (std::uint32_t r = 0; r < gs.army_rules->records.size(); ++r) {
        const RuleRecord& record = gs.army_rules->records[r];
        if (record.stratagem) {
            const std::optional<StratagemCard> card = stratagem_card(gs, record_stratagem(r));
            ASSERT_TRUE(card.has_value());
            EXPECT_FALSE(has(card->effect, "{")) << card->name << ": " << card->effect;
            continue;
        }
        for (std::uint32_t e = 0; e < record.effects.size(); ++e) {
            const RuleCard card = rule_card(gs, r, e);
            EXPECT_FALSE(card.name.empty());
            EXPECT_FALSE(has(card.effect, "{")) << card.name << ": " << card.effect;
            EXPECT_FALSE(has(card.when, "{")) << card.name << ": " << card.when;
            EXPECT_FALSE(card.when.empty()) << card.name;
        }
    }
}

// The saves of M153's screenshots (docs/dev/client_flags.md):
//   WH40K_SCREEN_DIR=<dir> wh40k_client_tests --gtest_also_run_disabled_tests --gtest_filter=M153_Screens.*
TEST(M153_Screens, DISABLED_WriteSavesWithArmyRules) {
    const char* dir = std::getenv("WH40K_SCREEN_DIR");
    if (dir == nullptr) GTEST_SKIP() << "set WH40K_SCREEN_DIR";
    const std::filesystem::path out(dir);
    const auto save = [&out](const std::string& name, const GameState& gs) {
        save_game_file(out / name, GameSession(gs, {false, false}, {false, false}), SavePlayers{});
    };
    // The start: the notice and the Synapse aura.
    GameState start = build(with_stock_rules(
        small_battle({legionaries()}, {termagants(), hive_tyrant(), termagants(50.0f)})));
    place(start);
    start_game_paced(start);
    save("m153_start.json", start);
    save("m153_shoot_step.json", shoot_step());
    save("m153_dark_pact_window.json", dark_pact_window());
    save("m153_dark_pact_choice.json", dark_pact_choice());
    save("m153_swarm_window.json", swarm_window());
    // The Legionaries' hit roll waiting, the Dark Pact declined: its card names Focus of Hatred's re-roll (the
    // Termagants are the focus, selected in the Command phase).
    GameState hit = dark_pact_window();
    apply_action_paced(hit, Side::A, action::DeclineStratagems{});
    ASSERT_TRUE(roll_pending(hit) && roll_dice_info(hit)->roll == RollKind::Hit);
    save("m153_hit_roll.json", hit);
    save("m153_wound_roll.json", termagants_wound_roll());
}
