// M146 (D-148): the stock lists' rules applied by their records (data/rules/), each through the engine's own readers:
// Synapse (an aura: +1 S to melee attacks, battle-shock tests on 3D6), Synaptic Linchpin, Onslaught, Guardian Organism
// (19.04: while leading), Stabilisation Talons (app 02.02.02), Conduit of Chaos and Touched by the Warp (enhancements);
// and 22.05 Plunging Fire's TOWERING clause (with 23.03), a core source of the modifier pipeline.

#include <gtest/gtest.h>

#include <algorithm>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/dice/dice.hpp"
#include "core/engine/engine.hpp"
#include "core/model/keywords.hpp"
#include "core/rules/attacks.hpp"
#include "core/rules/core_abilities.hpp"
#include "core/rules/leadership.hpp"
#include "core/rules/record_effects.hpp"
#include "core/rules/shooting.hpp"
#include "core/rules/weapon_abilities.hpp"
#include "core/serialization/engine_json.hpp"
#include "core/serialization/json.hpp"
#include "core/state/game_state.hpp"
#include "support/army_rules_helpers.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::test;
using Json = nlohmann::json;

namespace {

const AttackContext kShooting{AttackType::Shooting};
const AttackContext kFighting{AttackType::Fighting};

Json havocs(float x = 30.0f) {
    return unit_json("chaos_chaos_space_marines/havocs.json",
                     {{"Havoc Champion", 1, {"Plasma gun", "Astartes chainsword"}},
                      {"Havoc w/ lascannon", 4, {"Havoc lascannon", "Close combat weapon"}}},
                     x);
}

Json termagants(float x = 20.0f, const std::string& gun = "Fleshborer") {
    return unit_json("tyranids/termagants.json", {{"Termagants", 10, {gun, "Chitinous claws and teeth"}}}, x);
}

Json hive_tyrant(float x = 45.0f) {
    return unit_json("tyranids/hive_tyrant.json",
                     {{"Hive Tyrant", 1, {"Heavy venom cannon", "Monstrous bonesword and lash whip"}}}, x);
}

Json with_enhancement(Json unit, const std::string& name) {
    unit["enhancement"] = Json{{"name", name}};
    return unit;
}

Json attached(Json unit, int to) {
    unit["attached_to"] = to;
    unit.erase("formation");
    return unit;
}

// Passes every decision (legal_actions().front()) until `side`'s Command phase; the action that enters it uses `dice`
// (its battle-shock rolls), every other one the seeded dice. Returns that action's events.
std::vector<GameEvent> pass_to_command_phase_of(GameState& gs, Side side, DiceSource& dice) {
    for (int guard = 0; guard < 400; ++guard) {
        const Side who = decider(gs);
        const GameAction a = legal_actions(gs, who).front();
        if (std::holds_alternative<action::EndChargeStep>(a) && turn_side(gs) != side) {
            auto events = apply_action(gs, who, a, dice);
            EXPECT_EQ(turn_side(gs), side);
            return events;
        }
        apply_action(gs, who, a);
    }
    ADD_FAILURE() << "did not reach the Command phase";
    return {};
}

}  // namespace

// ==== Synapse (army rule; 22.01, 22.02) ====

TEST(AR_Synapse, MeleeAttacksWithinSynapseRangeHavePlusOneStrengthAndRangedOnesDont) {
    GameState gs = build(with_stock_rules(small_battle({havocs()}, {termagants(), hive_tyrant()})));
    Unit& gants = unit_with(gs, Side::B, "Termagants");
    Unit& tyrant = unit_with(gs, Side::B, "Hive Tyrant");
    row_at(tyrant, 30, 30);
    row_below(gants, tyrant.models.front(), 2.0f);
    const Unit& target = unit_with(gs, Side::A, "Havoc Champion");
    const Model& gant = gants.models.front();
    EXPECT_EQ(attack_profile(gs, gant, "Chitinous claws and teeth", target, kFighting).strength, 4);
    EXPECT_EQ(attack_profile(gs, gant, "Fleshborer", target, kShooting).strength, 5);
    // Without army rules: as before.
    GameState off = build(small_battle({havocs()}, {termagants(), hive_tyrant()}));
    Unit& off_gants = unit_with(off, Side::B, "Termagants");
    Unit& off_tyrant = unit_with(off, Side::B, "Hive Tyrant");
    row_at(off_tyrant, 30, 30);
    row_below(off_gants, off_tyrant.models.front(), 2.0f);
    EXPECT_EQ(attack_profile(off, off_gants.models.front(), "Chitinous claws and teeth",
                             unit_with(off, Side::A, "Havoc Champion"), kFighting)
                  .strength,
              3);
}

TEST(AR_Synapse, BattleShockTestsWithinSynapseRangeAreTakenOn3D6) {
    GameState gs = build(with_stock_rules(small_battle({havocs()}, {termagants(), hive_tyrant()})));
    Unit& gants = unit_with(gs, Side::B, "Termagants");
    Unit& tyrant = unit_with(gs, Side::B, "Hive Tyrant");
    row_at(tyrant, 30, 32);
    row_below(gants, tyrant.models.front(), 2.0f);
    gants.battle_shocked = true;  // it tests in its Command phase (08.03)
    EXPECT_EQ(battle_shock_dice(gs, gants), 3);
    start_game(gs);
    ScriptedDice dice{3, 2, 3};
    const auto rolled = events_of<event::BattleShockRolled>(pass_to_command_phase_of(gs, Side::B, dice));
    ASSERT_EQ(rolled.size(), 1u);
    EXPECT_EQ(rolled[0].roll.leadership.third_die, 3);
    EXPECT_EQ(rolled[0].roll.leadership.total(), 8);
    EXPECT_FALSE(rolled[0].roll.becomes_battle_shocked);  // 8 vs Ld 8+ (2D6 alone: 5)
    EXPECT_EQ(dice.remaining(), 0u);
    EXPECT_FALSE(unit_with(gs, Side::B, "Termagants").battle_shocked);
    // The event saves its third die (and only then).
    const Json j = GameEvent{rolled[0]};
    EXPECT_NE(j.dump().find("third_die"), std::string::npos);
    EXPECT_EQ(j.get<GameEvent>(), GameEvent{rolled[0]});
}

TEST(AR_Synapse, BeyondSynapseRangeTheTestIsOn2D6) {
    GameState gs = build(with_stock_rules(small_battle({havocs()}, {termagants(), hive_tyrant()})));
    Unit& gants = unit_with(gs, Side::B, "Termagants");
    Unit& tyrant = unit_with(gs, Side::B, "Hive Tyrant");
    row_at(tyrant, 50, 32);
    row_at(gants, 2, 34);
    gants.battle_shocked = true;
    EXPECT_EQ(battle_shock_dice(gs, gants), 2);
    start_game(gs);
    ScriptedDice dice{3, 2};
    const auto rolled = events_of<event::BattleShockRolled>(pass_to_command_phase_of(gs, Side::B, dice));
    ASSERT_EQ(rolled.size(), 1u);
    EXPECT_FALSE(rolled[0].roll.leadership.third_die.has_value());
    EXPECT_TRUE(rolled[0].roll.becomes_battle_shocked);  // 5 vs Ld 8+
    EXPECT_EQ(dice.remaining(), 0u);
    EXPECT_EQ(Json(GameEvent{rolled[0]}).dump().find("third_die"), std::string::npos);
}

TEST(AR_Synapse, TheRollShowsItsThreeDice) {
    GameState gs = build(with_stock_rules(small_battle({havocs()}, {termagants(), hive_tyrant()})));
    Unit& gants = unit_with(gs, Side::B, "Termagants");
    Unit& tyrant = unit_with(gs, Side::B, "Hive Tyrant");
    row_at(tyrant, 30, 32);
    row_below(gants, tyrant.models.front(), 2.0f);
    gs.flow.battle_shock_tests = {gants.id};
    gs.pending = PendingDecision{Side::B, decision::RollDice{RollKind::BattleShock, gants.id}};
    const std::optional<RollDiceInfo> info = roll_dice_info(gs);
    ASSERT_TRUE(info.has_value());
    EXPECT_EQ(info->dice, 3);
    EXPECT_EQ(info->expression, "3D6");
    EXPECT_EQ(info->need, 8);
}

TEST(AR_Synapse, AnEnemyUnitIsNotWithinSynapseRange) {
    GameState gs = build(with_stock_rules(small_battle({havocs()}, {termagants(), hive_tyrant()})));
    Unit& havoc = unit_with(gs, Side::A, "Havoc Champion");
    Unit& tyrant = unit_with(gs, Side::B, "Hive Tyrant");
    row_at(tyrant, 30, 30);
    row_below(havoc, tyrant.models.front(), 1.0f);
    EXPECT_EQ(battle_shock_dice(gs, havoc), 2);
    const Model& champion = model_of(havoc, "Havoc Champion");
    EXPECT_EQ(attack_profile(gs, champion, "Astartes chainsword", tyrant, kFighting).strength, 5);
}

// ==== Synaptic Linchpin (enhancement) ====

TEST(AR_SynapticLinchpin, UnitsWithin9InchesOfTheBearerAreWithinSynapseRange) {
    const auto strength_at = [](bool linchpin, float gap_in) {
        Json tyrant = hive_tyrant();
        if (linchpin) tyrant = with_enhancement(tyrant, "Synaptic Linchpin");
        // The list takes it (its Hive Tyrant, unit 4), so the inventory lists it.
        GameState gs = build(with_stock_rules(small_battle({havocs()}, {termagants(), tyrant}), csm_strike_force(),
                                              taking(tyranids_strike_force(), 4, "Synaptic Linchpin", "Hive Tyrant")));
        Unit& gants = unit_with(gs, Side::B, "Termagants");
        Unit& t = unit_with(gs, Side::B, "Hive Tyrant");
        row_at(t, 30, 32);
        row_below(gants, t.models.front(), gap_in);
        return attack_profile(gs, gants.models.front(), "Chitinous claws and teeth", unit_with(gs, Side::A, "Havoc Champion"),
                              kFighting)
            .strength;
    };
    EXPECT_EQ(strength_at(false, 8.0f), 3);
    EXPECT_EQ(strength_at(true, 8.0f), 4);
    EXPECT_EQ(strength_at(true, 9.0f), 4);
    EXPECT_EQ(strength_at(true, 9.1f), 3);
}

// ==== Onslaught (Aura, Psychic) (Hive Tyrant) ====

TEST(AR_Onslaught, RangedWeaponsWithin6InchesHaveAssaultAndLethalHits) {
    GameState gs = build(with_stock_rules(small_battle({havocs()}, {termagants(20, "Termagant devourer"), hive_tyrant()})));
    Unit& gants = unit_with(gs, Side::B, "Termagants");
    Unit& tyrant = unit_with(gs, Side::B, "Hive Tyrant");
    Unit& havoc = unit_with(gs, Side::A, "Havoc Champion");
    row_at(havoc, 20, 14);
    row_at(tyrant, 20, 30);
    row_below(gants, tyrant.models.front(), 1.0f);  // 14" from the Havocs: the devourer's 18" reaches
    const Model& gant = gants.models.front();
    const WeaponAbilities w = weapon_abilities(gs, gants, gant, weapon_of(gant, "Termagant devourer"));
    EXPECT_TRUE(w.has<ability::Assault>());
    EXPECT_TRUE(w.has<ability::LethalHits>());
    EXPECT_FALSE(weapon_abilities(gs, gants, gant, weapon_of(gant, "Chitinous claws and teeth")).has<ability::LethalHits>());
    // [ASSAULT]: the unit can shoot after advancing (10.05); [LETHAL HITS] travels with the attack (24.23).
    EXPECT_TRUE(has_shot_option(gs, gants, ShootingType::Assault));
    const AttackProfile p = attack_profile(gs, gant, "Termagant devourer", havoc, kShooting);
    EXPECT_NE(std::find(p.attack_time_abilities.begin(), p.attack_time_abilities.end(), WeaponAbility{ability::LethalHits{}}),
              p.attack_time_abilities.end());
    // Beyond 6": neither.
    row_at(tyrant, 50, 40);
    EXPECT_FALSE(has_shot_option(gs, gants, ShootingType::Assault));
    EXPECT_FALSE(weapon_abilities(gs, gants, gant, weapon_of(gant, "Termagant devourer")).has<ability::LethalHits>());
}

// ==== Guardian Organism (Tyrant Guard; 19.04) ====

namespace {

GameState guarded_tyrant() {
    return build(with_stock_rules(small_battle(
        {havocs()}, {unit_json("tyranids/tyrant_guard.json", {{"Tyrant Guard", 3, {"Scything talons and rending claws"}}}, 20),
                     attached(hive_tyrant(), 0)})));
}

}  // namespace

TEST(AR_GuardianOrganism, TheLeadingCharacterHasFeelNoPain5) {
    GameState gs = guarded_tyrant();
    Unit& unit = unit_with(gs, Side::B, "Tyrant Guard");
    const Model& tyrant = model_of(unit, "Hive Tyrant");
    const Model& guard = model_of(unit, "Tyrant Guard");
    EXPECT_EQ(model_feel_no_pain(unit, tyrant), 5);
    EXPECT_FALSE(model_feel_no_pain(unit, guard).has_value());
}

TEST(R19_04_AttachedUnits, ARuleWhileLeadingEndsWithTheBodyguard) {
    GameState gs = guarded_tyrant();
    Unit& unit = unit_with(gs, Side::B, "Tyrant Guard");
    unit.models.erase(std::remove_if(unit.models.begin(), unit.models.end(),
                                     [](const Model& m) { return m.type_name == "Tyrant Guard"; }),
                      unit.models.end());
    ASSERT_EQ(unit.models.size(), 1u);
    EXPECT_FALSE(model_feel_no_pain(unit, unit.models.front()).has_value());
}

TEST(AR_GuardianOrganism, AHiveTyrantLeadingNoUnitHasNoFeelNoPain) {
    GameState gs = build(with_stock_rules(small_battle({havocs()}, {termagants(), hive_tyrant()})));
    const Unit& tyrant = unit_with(gs, Side::B, "Hive Tyrant");
    EXPECT_FALSE(model_feel_no_pain(tyrant, tyrant.models.front()).has_value());
}

// ==== Stabilisation Talons (Havocs; app 02.02.02) ====

TEST(AR_StabilisationTalons, ModifiersThatWorsenTheirRangedAttacksBSAndHitRollsAreIgnored) {
    const auto profile = [](bool rules) {
        const Json s = small_battle({havocs()}, {termagants(), hive_tyrant()});
        GameState gs = build(rules ? with_stock_rules(s) : s);
        Unit& havoc = unit_with(gs, Side::A, "Havoc Champion");
        return attack_profile(gs, model_of(havoc, "Havoc w/ lascannon"), "Havoc lascannon",
                              unit_with(gs, Side::B, "Hive Tyrant"), kShooting, [](WeaponSelection& sel) {
                                  sel.benefit_of_cover = true;  // 13.08: BS worsened by 1
                                  sel.hit_modifier = -1;         // 17.03: -1 to hit at an engaged MONSTER
                                  sel.hit_modifier_rules = {HitModifierRule::EngagedMonsterTarget};
                              });
    };
    const AttackProfile off = profile(false);
    EXPECT_EQ(off.skill, 4);
    EXPECT_EQ(off.hit_modifier, -1);
    const AttackProfile on = profile(true);
    EXPECT_EQ(on.skill, 3);
    EXPECT_EQ(on.hit_modifier, 0);
}

TEST(AR_StabilisationTalons, BeneficialModifiersAreKept) {
    Json s = with_stock_rules(small_battle({havocs()}, {termagants(), hive_tyrant()}));
    GameState gs = build(s);
    Unit& havoc = unit_with(gs, Side::A, "Havoc Champion");
    havoc.keywords.push_back("Towering");  // 22.05: +1 BS, a beneficial modifier
    Unit& gants = unit_with(gs, Side::B, "Termagants");
    row_at(havoc, 20, 14);
    row_at(gants, 20, 20);
    const Model& gunner = model_of(havoc, "Havoc w/ lascannon");
    const std::vector<ShotDeclaration> shot{ShotDeclaration{gunner.id, weapon_index(gunner, "Havoc lascannon"), 0, gants.id}};
    const std::vector<WeaponSelection> sel = make_weapon_selections(gs, havoc, ShootingType::Normal, shot);
    ASSERT_TRUE(sel.front().plunging_fire);
    EXPECT_EQ(gather_attack_batches(gs, sel, kShooting).front().profile.skill, 2);
}

// ==== Conduit of Chaos and Touched by the Warp (Cabal of Chaos enhancements) ====

TEST(AR_ConduitOfChaos, TheBearersMeleeWeaponsHaveLance) {
    // The list takes it (Cabal of Chaos's; on its Chaos Lord, unit 1, for the inventory); the scenario's Daemon Prince has it.
    GameState gs = build(with_stock_rules(
        small_battle({with_enhancement(unit_json("chaos_chaos_space_marines/heretic_astartes_daemon_prince.json",
                                                 {{"Heretic Astartes Daemon Prince", 1, {"Hellforged weapons", "Infernal cannon"}}},
                                                 30),
                                       "Conduit of Chaos")},
                     {termagants()}),
        taking(csm_strike_force(), 1, "Conduit of Chaos", "Chaos Lord")));
    Unit& prince = unit_with(gs, Side::A, "Heretic Astartes Daemon Prince");
    const Model& dp = prince.models.front();
    EXPECT_TRUE(weapon_abilities(gs, prince, dp, weapon_of(dp, "Hellforged weapons")).has<ability::Lance>());
    EXPECT_FALSE(weapon_abilities(gs, prince, dp, weapon_of(dp, "Infernal cannon")).has<ability::Lance>());
    const Unit& gants = unit_with(gs, Side::B, "Termagants");
    AttackContext charged = kFighting;
    charged.charged = true;
    EXPECT_EQ(attack_profile(gs, dp, "Hellforged weapons", gants, charged).wound_modifier, 1);  // 24.21
    EXPECT_EQ(attack_profile(gs, dp, "Hellforged weapons", gants, kFighting).wound_modifier, 0);
}

TEST(AR_TouchedByTheWarp, TheBearerIsAPsykerWithPsychicWeapons) {
    GameState gs = build(with_stock_rules(small_battle(
        {unit_json("chaos_chaos_space_marines/legionaries.json",
                   {{"Aspiring Champion", 1, {"Bolt pistol", "Astartes chainsword", "Close combat weapon"}},
                    {"Legionary w/ boltgun", 4, {"Boltgun", "Bolt pistol", "Close combat weapon"}}},
                   30),
         attached(with_enhancement(unit_json("chaos_chaos_space_marines/chaos_lord.json",
                                             {{"Chaos Lord", 1, {"Plasma pistol", "Astartes chainblade"}}}, 30),
                                   "Touched by the Warp"),
                  0)},
        {termagants()}),
        taking(csm_strike_force(), 1, "Touched by the Warp", "Chaos Lord")));
    Unit& unit = unit_with(gs, Side::A, "Chaos Lord");
    const Model& lord = model_of(unit, "Chaos Lord");
    const Model& legionary = model_of(unit, "Legionary w/ boltgun");
    EXPECT_TRUE(model_has_keyword(unit, lord, "PSYKER"));
    EXPECT_FALSE(model_has_keyword(unit, legionary, "PSYKER"));
    EXPECT_TRUE(has_keyword(unit, "Psyker"));  // 02.05.01: the unit has its models' keywords
    EXPECT_TRUE(weapon_abilities(gs, unit, lord, weapon_of(lord, "Plasma pistol")).has<ability::Psychic>());
    EXPECT_TRUE(weapon_abilities(gs, unit, lord, weapon_of(lord, "Astartes chainblade")).has<ability::Psychic>());
    EXPECT_FALSE(weapon_abilities(gs, unit, legionary, weapon_of(legionary, "Boltgun")).has<ability::Psychic>());
    // 24.29: its attacks ignore the worsened BS of the benefit of cover.
    const Unit& gants = unit_with(gs, Side::B, "Termagants");
    EXPECT_EQ(attack_profile(gs, lord, "Plasma pistol", gants, kShooting,
                             [](WeaponSelection& sel) { sel.benefit_of_cover = true; })
                  .skill,
              2);
}

// ==== 22.05 Plunging Fire (the TOWERING clause) and 23.03 ====

namespace {

// Havocs (made TOWERING when `towering`) and Termagants `gap_in` apart; the lascannon's selection at them.
WeaponSelection lascannon_at_gants(float gap_in, bool towering, bool gants_aircraft = false, bool havocs_aircraft = false) {
    GameState gs = build(small_battle({havocs()}, {termagants()}));
    Unit& havoc = unit_with(gs, Side::A, "Havoc Champion");
    Unit& gants = unit_with(gs, Side::B, "Termagants");
    if (towering) havoc.keywords.push_back("Towering");
    if (gants_aircraft) gants.keywords.push_back("Aircraft");
    if (havocs_aircraft) havoc.keywords.push_back("Aircraft");
    row_at(gants, 20, 30, +1);  // its second rank away from the Havocs
    row_below(havoc, gants.models.front(), gap_in);
    const Model& gunner = model_of(havoc, "Havoc w/ lascannon");
    const std::vector<ShotDeclaration> shot{ShotDeclaration{gunner.id, weapon_index(gunner, "Havoc lascannon"), 0, gants.id}};
    return make_weapon_selections(gs, havoc, ShootingType::Normal, shot).front();
}

}  // namespace

TEST(R22_05_PlungingFire, AToweringModelsRangedAttacksAtAUnitWithin12InchesHaveBSImprovedBy1) {
    // The lascannon is not the row's first model: its own distance counts. Place it close enough either way.
    GameState gs = build(small_battle({havocs()}, {termagants()}));
    Unit& havoc = unit_with(gs, Side::A, "Havoc Champion");
    Unit& gants = unit_with(gs, Side::B, "Termagants");
    havoc.keywords.push_back("Towering");
    row_at(gants, 20, 30);
    row_at(havoc, 20, 22);
    const Model& gunner = model_of(havoc, "Havoc w/ lascannon");
    const std::vector<ShotDeclaration> shot{ShotDeclaration{gunner.id, weapon_index(gunner, "Havoc lascannon"), 0, gants.id}};
    const std::vector<WeaponSelection> sel = make_weapon_selections(gs, havoc, ShootingType::Normal, shot);
    ASSERT_TRUE(sel.front().plunging_fire);
    const AttackProfile p = gather_attack_batches(gs, sel, kShooting).front().profile;
    EXPECT_EQ(p.skill, 2);  // BS 3+ improved by 1
    const AttackValues v = attack_values(weapon_of(gunner, "Havoc lascannon"), sel.front(), kShooting, &gants);
    ASSERT_TRUE(v.skill.has_value());
    ASSERT_EQ(v.skill->applied.size(), 1u);
    EXPECT_EQ(v.skill->applied.front().source.core, CoreSource::PlungingFire);
    EXPECT_EQ(rule_number(CoreSource::PlungingFire), "22.05");
    // With the benefit of cover too: worsened by 1 and improved by 1 (02.02.01).
    WeaponSelection covered = sel.front();
    covered.benefit_of_cover = true;
    const std::vector<WeaponSelection> both{covered};
    EXPECT_EQ(gather_attack_batches(gs, both, kShooting).front().profile.skill, 3);
    // The selection saves the fact (omitted when false).
    EXPECT_EQ(Json(sel.front()).at("plunging_fire"), true);
    EXPECT_EQ(Json(sel.front()).get<WeaponSelection>(), sel.front());
}

TEST(R22_05_PlungingFire, NotBeyond12InchesNorWithoutTowering) {
    EXPECT_TRUE(lascannon_at_gants(1.0f, true).plunging_fire);
    EXPECT_FALSE(lascannon_at_gants(13.0f, true).plunging_fire);
    EXPECT_FALSE(lascannon_at_gants(1.0f, false).plunging_fire);
    EXPECT_FALSE(Json(lascannon_at_gants(1.0f, false)).contains("plunging_fire"));
}

TEST(R23_03_Shooting, PlungingFireHasNoEffectOnAttacksByOrTargetingAircraft) {
    EXPECT_FALSE(lascannon_at_gants(1.0f, true, true, false).plunging_fire);
    EXPECT_FALSE(lascannon_at_gants(1.0f, true, false, true).plunging_fire);
}
