// M186 (D-212): batch 4.4's Necrons detachments, group c: Hand of the Dynasty (Hypermotility Protocols, DOMINANCE
// PROTOCOLS, WILL OF THE CONQUEROR, NANOSATURATION, Enlivened Sentinels), Skyshroud Spearhead (Transdimensional
// Deployment, EVASIVE PROTOCOLS, SWIFT AS DEATH, OMNILOCKED STRAFING, Deepening Madness) and The Phaeron's Armoury
// (Empowered Engines, PARTICLE PULSE, COSMIC STORM, SUBSURFACE QUANTUMWEAVE, Mortality Shroud (Aura)): 15 records in
// data/rules/necrons/, each tested as AR_<Rule>. Tools of Dominion, Recursive Reanimation and Prelocational Optimiser
// wait for their own milestones (M189, M188, M190), so these battles' lists don't take them.

#include <gtest/gtest.h>

#include <algorithm>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/engine/internal.hpp"
#include "core/model/unit.hpp"
#include "core/model/unit_ability.hpp"
#include "core/model/weapon.hpp"
#include "core/rules/attack_types.hpp"
#include "core/rules/attacks.hpp"
#include "core/rules/characteristics.hpp"
#include "core/rules/core_abilities.hpp"
#include "core/rules/modifier_pipeline.hpp"
#include "core/rules/move_types.hpp"
#include "core/rules/record_effects.hpp"
#include "core/rules/record_stratagems.hpp"
#include "core/rules/unit_actions.hpp"
#include "core/rules/weapon_abilities.hpp"
#include "core/state/army_rules.hpp"
#include "core/state/decision.hpp"
#include "core/state/flow.hpp"
#include "core/state/game_state.hpp"
#include "core/state/mission.hpp"
#include "core/state/rule_record.hpp"
#include "core/state/rule_uses.hpp"
#include "core/state/triggered_rules.hpp"
#include "support/necrons_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::test;
using namespace wh40k::test::necrons;
using Json = nlohmann::json;

namespace {

const AttackContext kShooting{AttackType::Shooting};
const AttackContext kFighting{AttackType::Fighting};

Json an_obelisk(float x = 30.0f) { return nec("obelisk", {{"Obelisk", 1, {"Armoured bulk", "Tesla sphere"}}}, x); }
Json a_tesseract_vault(float x = 45.0f) {
    return nec("tesseract_vault", {{"Tesseract Vault", 1, {"Armoured bulk", "Tesla sphere"}}}, x);
}
// A Carnifex with a ranged weapon (Deathspitters with slimer maggots: S7 AP-2) beside its melee ones (scything talons:
// S9 AP-2).
Json a_spitting_carnifex(float x = 40.0f) {
    return unit_json("tyranids/carnifexes.json",
                     {{"Carnifex", 1, {"Chitinous claws and teeth", "Carnifex scything talons", "Deathspitters with slimer maggots"}}},
                     x);
}

// Whether the model's `weapon` has [ASSAULT] (24.04), as the records in play give it.
bool has_assault(GameState& gs, const std::string& model, const std::string& weapon) {
    Unit& u = unit_with(gs, Side::A, model);
    const Model& bearer = model_of(u, model);
    return weapon_abilities(gs, u, bearer, weapon_of(bearer, weapon)).has<ability::Assault>();
}

// Every model of `u` has Deep Strike (24.09) granted by the record `record`.
bool deep_strike_from(const Unit& u, std::uint32_t record) {
    return !u.models.empty() && std::all_of(u.models.begin(), u.models.end(), [record](const Model& m) {
        return std::any_of(m.granted.begin(), m.granted.end(), [record](const GrantedRule& g) {
            return g.record == record && g.ability && g.ability->ability &&
                   std::holds_alternative<unit_ability::DeepStrike>(*g.ability->ability);
        });
    });
}

// One objective (14.01), 6" across, centred on `centre`, controlled by `controller` (as 14.02's check leaves it).
void objective_at(GameState& gs, const Model& centre, std::optional<Side> controller) {
    Mission mission;
    ObjectiveArea area;
    area.name = "Probe";
    area.centre = centre.position;
    area.diameter_mm = in(6.0f);
    area.controller = controller;
    mission.objectives.push_back(area);
    gs.mission = mission;
}

// `attacker`'s first model has selected `weapon` at `target` (its attacks waiting, as 10.02's Select Targets and 12.04's
// declaration leave them for a targets_selected WHEN).
void aim(GameState& gs, const Unit& attacker, const std::string& weapon, UnitId target, const AttackContext& context) {
    const Model& m = attacker.models.front();
    DeferredShooting d;
    d.unit = attacker.id;
    d.context = context;
    d.selections.push_back(select_weapon_target(gs, m.id, weapon_index(m, weapon), 0, target));
    gs.flow.deferred_shooting = d;
}

// 25.04: a battle of `detachment` whose list takes `enhancement`: the detachment's rule, its three stratagems and the
// enhancement are each applied by their record.
void expect_records(const std::string& detachment, const std::string& enhancement, const std::vector<std::string>& names) {
    const GameState gs = necrons_battle(detachment, {immortals()}, {termagants()}, enhancement);
    ASSERT_TRUE(records_in_play(gs));
    for (const std::string& name : names) {
        SCOPED_TRACE(name);
        EXPECT_EQ(statuses(gs, name), std::vector<RuleStatus>{RuleStatus::Record});
    }
    int listed = 0;
    int records = 0;
    for (const InventoryRule& r : gs.army_rules->sides[0].rules) {
        if (r.key.kind != RuleKind::DetachmentRule && r.key.kind != RuleKind::Stratagem &&
            r.key.kind != RuleKind::Enhancement) {
            continue;
        }
        ++listed;
        if (r.status == RuleStatus::Record) ++records;
    }
    EXPECT_EQ(listed, 5) << "its rule, its three stratagems and the enhancement";
    EXPECT_EQ(records, listed);
}

}  // namespace

// ==== The detachments ====

TEST(D212_Detachments, HandOfTheDynastysRulesAreAppliedByTheirRecords) {
    expect_records("Hand of the Dynasty", "Enlivened Sentinels",
                   {"Hypermotility Protocols", "DOMINANCE PROTOCOLS", "WILL OF THE CONQUEROR", "NANOSATURATION",
                    "Enlivened Sentinels"});
}

TEST(D212_Detachments, SkyshroudSpearheadsRulesAreAppliedByTheirRecords) {
    expect_records("Skyshroud Spearhead", "Deepening Madness",
                   {"Transdimensional Deployment", "EVASIVE PROTOCOLS", "SWIFT AS DEATH", "OMNILOCKED STRAFING",
                    "Deepening Madness"});
}

TEST(D212_Detachments, ThePhaeronsArmourysRulesAreAppliedByTheirRecords) {
    expect_records("The Phaeron's Armoury", "Mortality Shroud (Aura)",
                   {"Empowered Engines", "PARTICLE PULSE", "COSMIC STORM", "SUBSURFACE QUANTUMWEAVE",
                    "Mortality Shroud (Aura)"});
}

// ==== Hand of the Dynasty ====

TEST(AR_HypermotilityProtocols, ImmortalsAndNecronWarriorsRangedAttacksHaveAssault) {
    GameState gs = necrons_battle("Hand of the Dynasty", {immortals(), warriors(), lokhusts(35.0f)});
    EXPECT_TRUE(has_assault(gs, "Immortal", "Gauss blaster"));
    EXPECT_TRUE(has_assault(gs, "Warrior w/ gauss flayer", "Gauss flayer"));
    EXPECT_FALSE(has_assault(gs, "Immortal", "Close combat weapon"));      // ranged attacks only
    EXPECT_FALSE(has_assault(gs, "Lokhust Destroyer", "Gauss cannon"));  // not IMMORTALS/NECRON WARRIORS
    GameState other = necrons_battle("The Phaeron's Armoury", {immortals()});
    EXPECT_FALSE(has_assault(other, "Immortal", "Gauss blaster"));  // the detachment's rule
}

TEST(AR_HypermotilityProtocols, AnAdvanceMoveDoesNotPreventStartingAnAction) {
    GameState gs = necrons_battle("Hand of the Dynasty", {immortals(), warriors(), lokhusts(35.0f)});
    Unit& imm = unit_with(gs, Side::A, "Immortal");
    Unit& war = unit_with(gs, Side::A, "Warrior w/ gauss flayer");
    Unit& lok = unit_with(gs, Side::A, "Lokhust Destroyer");
    imm.turn_flags.advanced = true;
    war.turn_flags.advanced = true;
    lok.turn_flags.advanced = true;
    EXPECT_TRUE(record_eligibility(gs, imm).action_after_advance);
    EXPECT_FALSE(record_eligibility(gs, imm).action_after_fall_back);  // an advance move only
    EXPECT_FALSE(start_action_eligibility_problem(gs, imm).has_value())
        << start_action_eligibility_problem(gs, imm).value_or("");
    EXPECT_FALSE(start_action_eligibility_problem(gs, war).has_value())
        << start_action_eligibility_problem(gs, war).value_or("");
    EXPECT_EQ(start_action_eligibility_problem(gs, lok).value_or("").rfind("09.06", 0), 0u);  // not one of them
    GameState other = necrons_battle("The Phaeron's Armoury", {immortals()});
    Unit& plain = unit_with(other, Side::A, "Immortal");
    plain.turn_flags.advanced = true;
    EXPECT_EQ(start_action_eligibility_problem(other, plain).value_or("").rfind("09.06", 0), 0u);
}

TEST(AR_DominanceProtocols, InEitherCommandPhaseAnImmortalsUnitHasPlusOneOcUntilTheEndOfTheTurn) {
    GameState gs = at(necrons_battle("Hand of the Dynasty", {immortals(), warriors()}), Stage::CommandAbilities, Side::B);
    const UnitId i = id_of(gs, Side::A, "Immortal");
    const UnitId w = id_of(gs, Side::A, "Warrior w/ gauss flayer");
    const StratagemMoment m = moment(WindowTiming::CommandAbilities);
    EXPECT_EQ(use_problem(gs, Side::A, "DOMINANCE PROTOCOLS", m, i), "");  // the opponent's Command phase too
    EXPECT_NE(use_problem(gs, Side::A, "DOMINANCE PROTOCOLS", m, w), "");  // not IMMORTALS
    EXPECT_NE(use_problem(gs, Side::A, "DOMINANCE PROTOCOLS", moment(WindowTiming::EndOfPhase), i), "");
    GameState own = at(gs, Stage::CommandAbilities, Side::A);
    EXPECT_EQ(use_problem(own, Side::A, "DOMINANCE PROTOCOLS", m, i), "");
    const int before = objective_control_characteristic(own, *own.find_unit(i), own.find_unit(i)->models.front()).value();
    EXPECT_EQ(before, 2);
    use(own, "DOMINANCE PROTOCOLS", {i});
    EXPECT_EQ(objective_control_characteristic(own, *own.find_unit(i), own.find_unit(i)->models.front()), before + 1);
    EXPECT_EQ(parsed("dominance_protocols").effects.front().lifetime, RuleLifetime::Turn);
}

TEST(AR_WillOfTheConqueror, AtTheEndOfYourMovementPhaseTheObjectiveYourUnitControlsIsSecured) {
    GameState gs = at(necrons_battle("Hand of the Dynasty", {immortals(), warriors(), lychguard(50.0f)}),
                      Stage::EndOfMovementPhase, Side::A);
    Unit& imm = unit_with(gs, Side::A, "Immortal");
    Unit& war = unit_with(gs, Side::A, "Warrior w/ gauss flayer");
    row_at(imm, 20, 8);
    row_at(war, 35, 8);
    objective_at(gs, imm.models.front(), Side::A);
    const UnitId i = imm.id;
    const UnitId w = war.id;
    const StratagemMoment m = moment(WindowTiming::EndOfPhase);
    EXPECT_EQ(use_problem(gs, Side::A, "WILL OF THE CONQUEROR", m, i), "");
    EXPECT_NE(use_problem(gs, Side::A, "WILL OF THE CONQUEROR", m, w), "");  // within range of no objective
    EXPECT_NE(use_problem(gs, Side::A, "WILL OF THE CONQUEROR", m, id_of(gs, Side::A, "Lychguard")), "");  // keywords
    EXPECT_NE(use_problem(at(gs, Stage::EndOfMovementPhase, Side::B), Side::A, "WILL OF THE CONQUEROR", m, i), "");
    GameState theirs = gs;
    theirs.mission->objectives.at(0).controller = Side::B;
    EXPECT_NE(use_problem(theirs, Side::A, "WILL OF THE CONQUEROR", m, i), "");  // an objective your unit is controlling
    ASSERT_TRUE(use(gs, "WILL OF THE CONQUEROR", {i}));
    settle(gs);
    EXPECT_EQ(gs.mission->objectives.at(0).secured_by, std::optional<Side>(Side::A));  // 14.03
}

TEST(AR_Nanosaturation, AUnitTheEnemyShotSnapShootsAtThatEnemyUnit) {
    GameState gs = at(necrons_battle("Hand of the Dynasty", {immortals(), warriors(), lychguard(50.0f)}), Stage::Shoot,
                      Side::B);
    const UnitId i = id_of(gs, Side::A, "Immortal");
    const UnitId w = id_of(gs, Side::A, "Warrior w/ gauss flayer");
    const UnitId l = id_of(gs, Side::A, "Lychguard");
    StratagemMoment m = moment(WindowTiming::AfterShooting, id_of(gs, Side::B, "Termagants"));
    m.targets = {i, l};
    EXPECT_EQ(use_problem(gs, Side::A, "NANOSATURATION", m, i), "");
    EXPECT_NE(use_problem(gs, Side::A, "NANOSATURATION", m, w), "");  // not targeted by that enemy unit
    EXPECT_NE(use_problem(gs, Side::A, "NANOSATURATION", m, l), "");  // not IMMORTALS/NECRON WARRIORS
    m.targets = {w};
    EXPECT_EQ(use_problem(gs, Side::A, "NANOSATURATION", m, w), "");
    EXPECT_NE(use_problem(at(gs, Stage::Shoot, Side::A), Side::A, "NANOSATURATION", m, w), "");  // the opponent's phase
    // Its shooting is a rule's (D-175's RuleShoot decision, played in M168b's tests): snap shooting only (15.09), at the
    // enemy unit its WHEN is about.
    const RuleRecord r = parsed("nanosaturation");
    EXPECT_EQ(std::get<RecordShootStep>(r.effects.front().steps.front()).as, RecordShootAs::Snap);
    EXPECT_EQ(first_block(record_json("nanosaturation")).at("shoot").at("at").get<std::string>(), "trigger");
}

TEST(AR_EnlivenedSentinels, TheUnitHasScouts5) {
    GameState gs = necrons_battle("Hand of the Dynasty",
                                  {bearing(warriors(), "Enlivened Sentinels", "Warrior w/ gauss flayer"), immortals()},
                                  {termagants()}, "Enlivened Sentinels");
    EXPECT_EQ(scout_move_mm(unit_with(gs, Side::A, "Warrior w/ gauss flayer")), std::optional<float>(in(5.0f)));
    EXPECT_FALSE(scout_move_mm(unit_with(gs, Side::A, "Immortal")).has_value());  // the bearer's unit only
    GameState without = necrons_battle("Hand of the Dynasty", {warriors()});
    EXPECT_FALSE(scout_move_mm(unit_with(without, Side::A, "Warrior w/ gauss flayer")).has_value());
}

// ==== Skyshroud Spearhead ====

TEST(AR_TransdimensionalDeployment, TombBladesHaveDeepStrike) {
    GameState gs = necrons_battle("Skyshroud Spearhead", {tomb_blades(), immortals()});
    const std::uint32_t r = record_index(gs, "Transdimensional Deployment");
    EXPECT_TRUE(deep_strike_from(unit_with(gs, Side::A, "Tomb Blade"), r));
    EXPECT_FALSE(deep_strike_from(unit_with(gs, Side::A, "Immortal"), r));  // not TOMB BLADES
}

TEST(AR_TransdimensionalDeployment, AfterAnIngressMoveTombBladesRangedAttacksHavePlusOneToHit) {
    GameState gs = necrons_battle("Skyshroud Spearhead", {tomb_blades(), immortals()});
    Unit& tb = unit_with(gs, Side::A, "Tomb Blade");
    Unit& imm = unit_with(gs, Side::A, "Immortal");
    Unit& t = unit_with(gs, Side::B, "Termagants");
    const Model& blade = tb.models.front();
    const Model& immortal = imm.models.front();
    const int ranged = attack_profile(gs, blade, "Twin gauss blaster", t, kShooting).hit_modifier;
    const int melee = attack_profile(gs, blade, "Close combat weapon", t, kFighting).hit_modifier;
    const int other = attack_profile(gs, immortal, "Gauss blaster", t, kShooting).hit_modifier;
    tb.turn_flags.set_up_this_turn = true;  // set up from Reserves this turn (20.02's ingress move)
    imm.turn_flags.set_up_this_turn = true;
    EXPECT_EQ(attack_profile(gs, blade, "Twin gauss blaster", t, kShooting).hit_modifier, ranged + 1);
    EXPECT_EQ(attack_profile(gs, blade, "Close combat weapon", t, kFighting).hit_modifier, melee);      // ranged only
    EXPECT_EQ(attack_profile(gs, immortal, "Gauss blaster", t, kShooting).hit_modifier, other);  // not TOMB BLADES
    tb.turn_flags.disembarked = true;  // a disembark set-up is no ingress move (own decision, D-152)
    EXPECT_EQ(attack_profile(gs, blade, "Twin gauss blaster", t, kShooting).hit_modifier, ranged);
}

TEST(AR_EvasiveProtocols, AMountedUnitTargetedInTheOpponentsShootingPhase) {
    GameState gs = at(necrons_battle("Skyshroud Spearhead", {tomb_blades(), immortals(), lokhusts(52.0f)},
                                     {termagants(), a_spitting_carnifex()}),
                      Stage::Shoot, Side::B);
    Unit& tb = unit_with(gs, Side::A, "Tomb Blade");
    Unit& c = unit_with(gs, Side::B, "Carnifex");
    aim(gs, c, "Deathspitters with slimer maggots", tb.id, kShooting);
    const StratagemMoment m = moment(WindowTiming::AfterTargetsSelected, c.id);
    EXPECT_EQ(use_problem(gs, Side::A, "EVASIVE PROTOCOLS", m, tb.id), "");
    EXPECT_NE(use_problem(gs, Side::A, "EVASIVE PROTOCOLS", m, id_of(gs, Side::A, "Immortal")), "");  // not MOUNTED
    EXPECT_NE(use_problem(gs, Side::A, "EVASIVE PROTOCOLS", m, id_of(gs, Side::A, "Lokhust Destroyer")), "");  // not targeted
    EXPECT_NE(use_problem(at(gs, Stage::Shoot, Side::A), Side::A, "EVASIVE PROTOCOLS", m, tb.id), "");  // your opponent's
    EXPECT_EQ(parsed("evasive_protocols").effects.front().lifetime, RuleLifetime::Attacks);
}

TEST(AR_EvasiveProtocols, RangedAttacksWithSGreaterThanTAtTheUnitHaveMinusOneToWound) {
    GameState gs = necrons_battle("Skyshroud Spearhead", {tomb_blades()}, {termagants(), a_spitting_carnifex()});
    Unit& tb = unit_with(gs, Side::A, "Tomb Blade");
    const Model& fex = unit_with(gs, Side::B, "Carnifex").models.front();
    const Model& gant = unit_with(gs, Side::B, "Termagants").models.front();
    const int strong = attack_profile(gs, fex, "Deathspitters with slimer maggots", tb, kShooting).wound_modifier;
    const int even = attack_profile(gs, gant, "Fleshborer", tb, kShooting).wound_modifier;
    const int melee = attack_profile(gs, fex, "Carnifex scything talons", tb, kFighting).wound_modifier;
    in_force(gs, "EVASIVE PROTOCOLS", tb.id);
    EXPECT_EQ(attack_profile(gs, fex, "Deathspitters with slimer maggots", tb, kShooting).wound_modifier, strong - 1);  // S7, T5
    EXPECT_EQ(attack_profile(gs, gant, "Fleshborer", tb, kShooting).wound_modifier, even);  // S5 is not greater than T5
    EXPECT_EQ(attack_profile(gs, fex, "Carnifex scything talons", tb, kFighting).wound_modifier, melee);  // ranged only
}

TEST(AR_SwiftAsDeath, AnEnemyUnitEndingAMoveWithin8InchesLetsAnUnengagedMountedUnitMoveD3Plus3) {
    GameState gs = at(necrons_battle("Skyshroud Spearhead", {tomb_blades(), immortals(10.0f)}), Stage::MoveUnits, Side::B);
    Unit& tb = unit_with(gs, Side::A, "Tomb Blade");
    Unit& t = unit_with(gs, Side::B, "Termagants");
    row_at(tb, 30, 10);
    row_at(t, 30, 16, +1);  // about 4.8" away
    StratagemMoment m = moment(WindowTiming::AfterMoveEnded, t.id);
    m.move = MoveType::Normal;
    EXPECT_EQ(use_problem(gs, Side::A, "SWIFT AS DEATH", m, tb.id), "");
    m.move = MoveType::FallBack;
    EXPECT_EQ(use_problem(gs, Side::A, "SWIFT AS DEATH", m, tb.id), "");
    EXPECT_NE(use_problem(gs, Side::A, "SWIFT AS DEATH", m, id_of(gs, Side::A, "Immortal")), "");  // not MOUNTED
    // "Ends a move": any move of the phase, a disembark's or an ingress set-up too (D-152), unlike Reactive Subroutines'
    // "a Normal, Advance or Fall Back move".
    StratagemMoment set_up = m;
    set_up.move.reset();
    EXPECT_EQ(use_problem(gs, Side::A, "SWIFT AS DEATH", set_up, tb.id), "");
    EXPECT_NE(use_problem(at(gs, Stage::MoveUnits, Side::A), Side::A, "SWIFT AS DEATH", m, tb.id), "");  // the opponent's
    row_at(t, 30, 11.5f, +1);  // engaged (11.01)
    EXPECT_NE(use_problem(gs, Side::A, "SWIFT AS DEATH", m, tb.id), "");
    row_at(t, 30, 25, +1);  // more than 8" away
    EXPECT_NE(use_problem(gs, Side::A, "SWIFT AS DEATH", m, tb.id), "");
    EXPECT_EQ(first_block(record_json("swift_as_death")).at("move").at("up_to").get<std::string>(), "D3+3");
    EXPECT_EQ(first_block(record_json("swift_as_death")).at("move").at("type").get<std::string>(), "normal");
}

TEST(AR_OmnilockedStrafing, AMountedUnitFallingBackStaysEligibleToShoot) {
    GameState gs = at(necrons_battle("Skyshroud Spearhead", {tomb_blades(), lokhusts(25.0f), immortals(10.0f)}),
                      Stage::MoveUnits, Side::A);
    const UnitId tb = id_of(gs, Side::A, "Tomb Blade");
    const UnitId lok = id_of(gs, Side::A, "Lokhust Destroyer");
    const UnitId imm = id_of(gs, Side::A, "Immortal");
    StratagemMoment fall_back = moment(WindowTiming::AfterSelectedToMove, tb);
    fall_back.move = MoveType::FallBack;
    EXPECT_EQ(use_problem(gs, Side::A, "OMNILOCKED STRAFING", fall_back, tb), "");
    EXPECT_NE(use_problem(gs, Side::A, "OMNILOCKED STRAFING", fall_back, lok), "");  // not the unit selected to move
    StratagemMoment advance = fall_back;
    advance.move = MoveType::Advance;
    EXPECT_NE(use_problem(gs, Side::A, "OMNILOCKED STRAFING", advance, tb), "");  // a fall-back move only
    StratagemMoment infantry = moment(WindowTiming::AfterSelectedToMove, imm);
    infantry.move = MoveType::FallBack;
    EXPECT_NE(use_problem(gs, Side::A, "OMNILOCKED STRAFING", infantry, imm), "");  // not NECRONS MOUNTED
    EXPECT_NE(use_problem(at(gs, Stage::MoveUnits, Side::B), Side::A, "OMNILOCKED STRAFING", fall_back, tb), "");
    EXPECT_FALSE(record_eligible_after(gs, *gs.find_unit(tb), false, MoveType::FallBack));
    use(gs, "OMNILOCKED STRAFING", {tb});
    EXPECT_TRUE(record_eligible_after(gs, *gs.find_unit(tb), false, MoveType::FallBack));  // 10.02
    EXPECT_FALSE(record_eligible_after(gs, *gs.find_unit(tb), true, MoveType::FallBack));   // to shoot, not to charge
    EXPECT_FALSE(record_eligible_after(gs, *gs.find_unit(lok), false, MoveType::FallBack));
}

TEST(AR_DeepeningMadness, TheUnitsRangedAttacksHaveAssault) {
    GameState gs = necrons_battle("Skyshroud Spearhead", {bearing(lokhusts(), "Deepening Madness", "Lokhust Destroyer")},
                                  {termagants()}, "Deepening Madness");
    Unit& lok = unit_with(gs, Side::A, "Lokhust Destroyer");
    for (const Model& each : lok.models) {
        EXPECT_TRUE(weapon_abilities(gs, lok, each, weapon_of(each, "Gauss cannon")).has<ability::Assault>());
        EXPECT_FALSE(weapon_abilities(gs, lok, each, weapon_of(each, "Close combat weapon")).has<ability::Assault>());
    }
    GameState without = necrons_battle("Skyshroud Spearhead", {lokhusts()});
    EXPECT_FALSE(has_assault(without, "Lokhust Destroyer", "Gauss cannon"));
}

// ==== The Phaeron's Armoury ====

TEST(AR_EmpoweredEngines, NecronsTitanicFlyUnitsHavePlus6InchesM) {
    GameState gs = necrons_battle("The Phaeron's Armoury", {an_obelisk(30.0f), tomb_blades(50.0f)});
    Unit& o = unit_with(gs, Side::A, "Obelisk");
    Unit& tb = unit_with(gs, Side::A, "Tomb Blade");
    EXPECT_NEAR(move_mm(gs, o, o.models.front()).value(), in(14.0f), 0.01f);  // M8
    EXPECT_NEAR(move_mm(gs, tb, tb.models.front()).value(), in(12.0f), 0.01f);  // not TITANIC
    GameState other = necrons_battle("Hand of the Dynasty", {an_obelisk(30.0f)});
    Unit& plain = unit_with(other, Side::A, "Obelisk");
    EXPECT_NEAR(move_mm(other, plain, plain.models.front()).value(), in(8.0f), 0.01f);
}

TEST(AR_ParticlePulse, AtTheStartOfYourShootingPhaseAVisibleEnemyWithin12HasPlus3DetectionRange) {
    GameState gs = at(necrons_battle("The Phaeron's Armoury", {an_obelisk(30.0f), tomb_blades(50.0f)},
                                     {termagants(), carnifex(45.0f)}),
                      Stage::StartOfShootingPhase, Side::A);
    Unit& o = unit_with(gs, Side::A, "Obelisk");
    Unit& t = unit_with(gs, Side::B, "Termagants");
    row_at(o, 30, 10);
    row_at(t, 28, 18, +1);  // within 12" of the Obelisk; the Carnifex stays at the front of its zone, far beyond
    const UnitId o_id = o.id;
    const UnitId t_id = t.id;
    const StratagemMoment m = moment(WindowTiming::StartOfPhase);
    EXPECT_EQ(use_problem(gs, Side::A, "PARTICLE PULSE", m, o_id), "");
    EXPECT_NE(use_problem(gs, Side::A, "PARTICLE PULSE", m, id_of(gs, Side::A, "Tomb Blade")), "");  // not TITANIC
    EXPECT_NE(use_problem(at(gs, Stage::StartOfShootingPhase, Side::B), Side::A, "PARTICLE PULSE", m, o_id), "");
    const GameState before_use = gs;
    ASSERT_TRUE(use(gs, "PARTICLE PULSE", {o_id}));
    settle(gs);
    const std::optional<PendingDecision> d = wh40k::core::detail::triggered_rule_decision(gs);
    ASSERT_TRUE(d.has_value());
    EXPECT_EQ(d->side, Side::A);
    const auto* choice = std::get_if<decision::SelectRuleTargets>(&d->kind);
    ASSERT_NE(choice, nullptr);
    EXPECT_EQ(choice->candidates, std::vector<UnitId>{t_id});
    EXPECT_EQ(choice->count, 1);
    // The selection's effect for the phase (13.09's detection range), as answering the selection leaves it.
    GameState selected = before_use;
    ActiveRuleEffect x;
    x.record = record_index(selected, "PARTICLE PULSE");
    x.side = Side::A;
    x.unit = o_id;
    x.selected = {t_id};
    selected.rule_effects.push_back(x);
    const Unit& gants = *selected.find_unit(t_id);
    Unit& fex = unit_with(selected, Side::B, "Carnifex");
    EXPECT_EQ(record_shift(selected, gants, gants.models.front(), ModifiedValue::DetectionRange, "PARTICLE PULSE"), 3);
    EXPECT_EQ(record_shift(selected, fex, fex.models.front(), ModifiedValue::DetectionRange, "PARTICLE PULSE"), 0);
    EXPECT_EQ(parsed("particle_pulse").effects.front().lifetime, RuleLifetime::Phase);
}

TEST(AR_CosmicStorm, AnObeliskOrTesseractVaultSelectedToShootHasPlusOneApWithItsTeslaSphere) {
    GameState gs = at(necrons_battle("The Phaeron's Armoury", {an_obelisk(20.0f), a_tesseract_vault(35.0f), tomb_blades(50.0f)}),
                      Stage::Shoot, Side::A);
    const UnitId o = id_of(gs, Side::A, "Obelisk");
    const UnitId v = id_of(gs, Side::A, "Tesseract Vault");
    const UnitId tb = id_of(gs, Side::A, "Tomb Blade");
    EXPECT_EQ(use_problem(gs, Side::A, "COSMIC STORM", moment(WindowTiming::AfterSelectedToShoot, o), o), "");
    EXPECT_EQ(use_problem(gs, Side::A, "COSMIC STORM", moment(WindowTiming::AfterSelectedToShoot, v), v), "");
    EXPECT_NE(use_problem(gs, Side::A, "COSMIC STORM", moment(WindowTiming::AfterSelectedToShoot, tb), tb), "");
    EXPECT_NE(use_problem(gs, Side::A, "COSMIC STORM", moment(WindowTiming::AfterSelectedToShoot, o), v), "");  // that unit
    EXPECT_NE(use_problem(at(gs, Stage::Shoot, Side::B), Side::A, "COSMIC STORM",
                          moment(WindowTiming::AfterSelectedToShoot, o), o),
              "");  // your Shooting phase
    Unit& t = unit_with(gs, Side::B, "Termagants");
    const int sphere = attack_profile(gs, gs.find_unit(o)->models.front(), "Tesla sphere", t, kShooting).armour_penetration;
    const int bulk = attack_profile(gs, gs.find_unit(o)->models.front(), "Armoured bulk", t, kFighting).armour_penetration;
    use(gs, "COSMIC STORM", {o});
    EXPECT_EQ(attack_profile(gs, gs.find_unit(o)->models.front(), "Tesla sphere", t, kShooting).armour_penetration,
              sphere - 1);  // AP 0 improved to -1
    EXPECT_EQ(attack_profile(gs, gs.find_unit(o)->models.front(), "Armoured bulk", t, kFighting).armour_penetration, bulk);
    EXPECT_EQ(attack_profile(gs, gs.find_unit(v)->models.front(), "Tesla sphere", t, kShooting).armour_penetration,
              sphere);  // the TARGET's only
    EXPECT_EQ(parsed("cosmic_storm").effects.front().lifetime, RuleLifetime::Phase);
}

TEST(AR_SubsurfaceQuantumweave, ATitanicFlyUnitTargetedInTheOpponentsShootingPhaseOrTheFightPhase) {
    GameState gs = at(necrons_battle("The Phaeron's Armoury", {an_obelisk(30.0f), tomb_blades(50.0f)},
                                     {termagants(), a_spitting_carnifex()}),
                      Stage::Shoot, Side::B);
    const UnitId o = id_of(gs, Side::A, "Obelisk");
    const UnitId tb = id_of(gs, Side::A, "Tomb Blade");
    const UnitId c = id_of(gs, Side::B, "Carnifex");
    aim(gs, *gs.find_unit(c), "Deathspitters with slimer maggots", o, kShooting);
    const StratagemMoment m = moment(WindowTiming::AfterTargetsSelected, c);
    EXPECT_EQ(use_problem(gs, Side::A, "SUBSURFACE QUANTUMWEAVE", m, o), "");
    EXPECT_NE(use_problem(gs, Side::A, "SUBSURFACE QUANTUMWEAVE", m, tb), "");  // not TITANIC
    EXPECT_NE(use_problem(at(gs, Stage::Shoot, Side::A), Side::A, "SUBSURFACE QUANTUMWEAVE", m, o), "");  // the opponent's
    GameState in_fight = at(gs, Stage::Fight, Side::A);  // the Fight phase: either player's turn
    aim(in_fight, *in_fight.find_unit(c), "Carnifex scything talons", o, kFighting);
    EXPECT_EQ(use_problem(in_fight, Side::A, "SUBSURFACE QUANTUMWEAVE", m, o), "");
    GameState missed = gs;
    aim(missed, *missed.find_unit(c), "Deathspitters with slimer maggots", tb, kShooting);
    EXPECT_NE(use_problem(missed, Side::A, "SUBSURFACE QUANTUMWEAVE", m, o), "");  // not a target of the enemy unit
    EXPECT_EQ(parsed("subsurface_quantumweave").effects.front().lifetime, RuleLifetime::Attacks);
}

TEST(AR_SubsurfaceQuantumweave, AttacksThatTargetTheUnitHaveMinusOneAp) {
    GameState gs = necrons_battle("The Phaeron's Armoury", {an_obelisk(30.0f), tomb_blades(50.0f)},
                                  {termagants(), a_spitting_carnifex()});
    Unit& o = unit_with(gs, Side::A, "Obelisk");
    Unit& tb = unit_with(gs, Side::A, "Tomb Blade");
    const Model& fex = unit_with(gs, Side::B, "Carnifex").models.front();
    const int talons = attack_profile(gs, fex, "Carnifex scything talons", o, kFighting).armour_penetration;
    const int spit = attack_profile(gs, fex, "Deathspitters with slimer maggots", o, kShooting).armour_penetration;
    const int elsewhere = attack_profile(gs, fex, "Carnifex scything talons", tb, kFighting).armour_penetration;
    in_force(gs, "SUBSURFACE QUANTUMWEAVE", o.id);
    EXPECT_EQ(attack_profile(gs, fex, "Carnifex scything talons", o, kFighting).armour_penetration, talons + 1);  // -2 to -1
    EXPECT_EQ(attack_profile(gs, fex, "Deathspitters with slimer maggots", o, kShooting).armour_penetration, spit + 1);
    EXPECT_EQ(attack_profile(gs, fex, "Carnifex scything talons", tb, kFighting).armour_penetration, elsewhere);
}

TEST(AR_MortalityShroud, AnEnemyUnitWithin8BelowStartingStrengthIsTestedInTheBattleShockStep) {
    GameState gs = necrons_battle("The Phaeron's Armoury", {bearing(an_obelisk(30.0f), "Mortality Shroud (Aura)", "Obelisk")},
                                  {termagants()}, "Mortality Shroud (Aura)");
    Unit& o = unit_with(gs, Side::A, "Obelisk");
    Unit& t = unit_with(gs, Side::B, "Termagants");
    row_at(o, 30, 10);
    row_at(t, 28, 18, +1);  // about 5" from the Obelisk's base
    EXPECT_FALSE(battle_shock_step_rule(gs, t).holds);  // at its Starting Strength
    t.models.pop_back();                                // below its Starting Strength
    EXPECT_TRUE(battle_shock_step_rule(gs, t).holds);   // 08.03: it makes a battle-shock roll
    row_at(t, 28, 25, +1);                              // about 12" away
    EXPECT_FALSE(battle_shock_step_rule(gs, t).holds);
    GameState without = necrons_battle("The Phaeron's Armoury", {an_obelisk(30.0f)});
    Unit& plain = unit_with(without, Side::A, "Obelisk");
    Unit& gants = unit_with(without, Side::B, "Termagants");
    row_at(plain, 30, 10);
    row_at(gants, 28, 18, +1);
    gants.models.pop_back();
    EXPECT_FALSE(battle_shock_step_rule(without, gants).holds);  // the enhancement's
}
