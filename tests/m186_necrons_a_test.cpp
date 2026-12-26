// M186 (D-212): the Necrons' army rules (My Will Be Done, Necrodermis, Enslaved Star God, Distortion Fields (Aura)) and
// the Awakened Dynasty and Annihilation Legion detachments' rules, stratagems and enhancements: 17 records in
// data/rules/necrons/, each tested as AR_<Rule>. Enslaved Star God is the inert hand-written "warlord_listed" (the
// catalogue's Warlord rule "cannot" holds it) and Distortion Fields (Aura) the inert "detachment_listed" (D-210, ruling
// 2: Cosmic Distortion, Pantheon of Woe's detachment rule, carries the aura). The other detachments' stratagems and
// enhancements are later milestones' (M188-M194). D212_Survey checks every M186 row is applied, D212_Loader the
// coordinator's ruling 5 (D-210): a record file is read whole.

#include <gtest/gtest.h>

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <map>
#include <optional>
#include <random>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/data/army_list.hpp"
#include "core/data/catalogue.hpp"
#include "core/data/datasheet.hpp"
#include "core/data/load_error.hpp"
#include "core/data/rule_records.hpp"
#include "core/data/rules_inventory.hpp"
#include "core/engine/internal.hpp"
#include "core/rules/attacks.hpp"
#include "core/rules/core_abilities.hpp"
#include "core/rules/modifier_pipeline.hpp"
#include "core/rules/move_types.hpp"
#include "core/rules/record_effects.hpp"
#include "core/rules/record_stratagems.hpp"
#include "core/rules/weapon_abilities.hpp"
#include "core/state/decision.hpp"
#include "core/state/game_state.hpp"
#include "core/state/rule_record.hpp"
#include "core/state/stratagems.hpp"
#include "core/state/triggered_rules.hpp"
#include "support/necrons_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::test;
using namespace wh40k::test::necrons;
using Json = nlohmann::json;

namespace {

const AttackContext kShooting{AttackType::Shooting};
const AttackContext kFighting{AttackType::Fighting};

const std::vector<std::string>& group_files() {
    static const std::vector<std::string> files{
        "my_will_be_done",     "necrodermis",          "enslaved_star_god",
        "distortion_fields",   "command_protocols",    "annihilation_protocol",
        "protocol_of_the_sudden_storm", "masks_of_death", "insanitys_ire",
        "pitiless_hunters",    "the_spoor_of_frailty", "enaegic_dermal_bond",
        "nether_realm_casket", "phasal_subjugator",    "eldritch_nightmare",
        "eternal_madness",     "ingrained_superiority"};
    return files;
}

// ---- the units the shared helpers don't make ----

Json overlord(float x = 40.0f) { return nec("overlord", {{"Overlord", 1, {"Overlord's blade", "Tachyon arrow"}}}, x); }
Json skorpekh_lord(float x = 40.0f) {
    return nec("skorpekh_lord", {{"Skorpekh Lord", 1, {"Enmitic annihilator", "Flensing claw", "Hyperphase harvester"}}}, x);
}
// `unit` attached to the scenario's unit at index `bodyguard` of its side (19.01).
Json leading(Json unit, std::size_t bodyguard) {
    unit["attached_to"] = bodyguard;
    unit.erase("formation");
    return unit;
}

// A scenario unit as a list's unit (its datasheet and models), so the inventory lists its datasheet's rules (D-147).
ArmyUnit army_unit(const Json& u) {
    ArmyUnit au;
    au.unit_file = u.at("unit_file").get<std::string>();
    for (const Json& m : u.at("models")) {
        au.models.push_back(ArmyModelGroup{m.at("type").get<std::string>(), m.at("count").get<int>(),
                                           m.at("weapons").get<std::vector<std::string>>()});
    }
    return au;
}

// A battle of `detachment` whose list holds the scenario's own Necrons units too (the army rules of their datasheets:
// My Will Be Done on the Overlord, the C'tan's).
GameState battle_listing(const std::string& detachment, const std::vector<Json>& a,
                         const std::vector<Json>& b = {termagants()}) {
    Json scenario = small_battle(a, b);
    scenario["points_limit"] = 2000;
    ArmyList list = necrons_list(detachment);
    for (const Json& u : a) list.units.push_back(army_unit(u));
    add_army_rules(scenario, list, tyranids_strike_force(), factions().all, factions().resolve);
    return build(scenario);
}

// The fixed shift record `name` makes to `v` of `m`'s attack with `weapon` at `target` (its adds less its subtracts:
// an AP improved is -1, 02.02.01).
int attack_shift(const GameState& gs, const Unit& attacker, const Model& m, const std::string& weapon, const Unit& target,
                 ModifiedValue v, const std::string& name) {
    const std::uint32_t idx = record_index(gs, name);
    int out = 0;
    for (const Modifier& x : record_attack_effects(gs, attacker, m, weapon_of(m, weapon), target).of(v)) {
        if (x.source.record != idx) continue;
        if (x.op == ModifierOp::Add) out += x.amount.fixed_value();
        if (x.op == ModifierOp::Subtract) out -= x.amount.fixed_value();
    }
    return out;
}

// The net of record `name`'s modifiers of `unit`'s charge roll for the charge targets `targets`.
int charge_shift(const GameState& gs, const Unit& unit, const std::vector<UnitId>& targets, const std::string& name) {
    const std::uint32_t idx = record_index(gs, name);
    int out = 0;
    for (const Modifier& x : record_charge_modifiers(gs, unit, targets)) {
        if (x.source.record != idx) continue;
        if (x.op == ModifierOp::Add) out += x.amount.fixed_value();
        if (x.op == ModifierOp::Subtract) out -= x.amount.fixed_value();
    }
    return out;
}

// Whether side A's stratagem `name`'s WHEN holds at `m` (its other problems aside).
bool when_ok(const GameState& gs, const std::string& name, const StratagemMoment& m) {
    return faction_when_problem(gs, Side::A, stratagem_named(gs, Side::A, name), m).value_or("").find("WHEN is not now") ==
           std::string::npos;
}

bool discounted_by(const GameState& gs, const std::vector<UnitId>& targets, const std::string& name) {
    for (const RuleBlockRef& d : stratagem_discounts(gs, Side::A, 1, targets)) {
        if (record_name(gs, d.record) == name) return true;
    }
    return false;
}

std::optional<RuleBlockRef> discount_of(const GameState& gs, const std::vector<UnitId>& targets, const std::string& name) {
    for (const RuleBlockRef& d : stratagem_discounts(gs, Side::A, 1, targets)) {
        if (record_name(gs, d.record) == name) return d;
    }
    return std::nullopt;
}

// Every rule named is listed in side A's inventory of `gs`, each with `status`.
void expect_status(const GameState& gs, const std::vector<std::string>& names, RuleStatus status) {
    for (const std::string& name : names) {
        const std::vector<RuleStatus> s = statuses(gs, name);
        EXPECT_FALSE(s.empty()) << name << " is listed";
        for (const RuleStatus st : s) EXPECT_EQ(st, status) << name;
    }
}

// `unit` with its first `n` models left (the others destroyed).
void keep(Unit& unit, std::size_t n) {
    while (unit.models.size() > n) unit.models.pop_back();
}

// The rules of record `name` a StartOfPhase trigger makes now (the phase is the stage's), by their unit.
std::vector<UnitId> start_of_phase_rules(const GameState& gs, const std::string& name) {
    detail::Trigger t;
    t.kind = RecordTrigger::StartOfPhase;
    const std::uint32_t idx = record_index(gs, name);
    std::vector<UnitId> out;
    for (const TriggeredRule& r : detail::triggered_rules(gs, t)) {
        if (r.record == idx && r.unit) out.push_back(*r.unit);
    }
    return out;
}

}  // namespace

// ==== the records ====

TEST(D212_GroupA, EveryRecordLoadsAndIsWrittenBackExactly) {
    EXPECT_EQ(group_files().size(), 17u);
    for (const std::string& file : group_files()) {
        SCOPED_TRACE(file);
        const Json j = record_json(file);
        const RuleRecord r = parse_rule_record(j, file);
        EXPECT_EQ(Json(r), j);
        EXPECT_TRUE(r.not_in_play.empty());
    }
}

TEST(D212_GroupA, TheArmyRulesAreInPlayWithTheirDatasheets) {
    const GameState gs = battle_listing("Awakened Dynasty", {overlord(), nightbringer()});
    expect_status(gs, {"My Will Be Done", "Necrodermis"}, RuleStatus::Record);
    expect_status(gs, {"Enslaved Star God", "Distortion Fields (Aura)"}, RuleStatus::HandWritten);
}

TEST(D212_GroupA, AwakenedDynastysRulesAreInPlayInABattleOfIt) {
    const std::string d = "Awakened Dynasty";
    expect_status(necrons_battle(d, {geomancer()}), {"Command Protocols", "PROTOCOL OF THE SUDDEN STORM"},
                  RuleStatus::Record);
    for (const std::string e : {"Enaegic Dermal Bond", "Nether-realm Casket", "Phasal Subjugator"}) {
        SCOPED_TRACE(e);
        expect_status(necrons_battle(d, {bearing(geomancer(), e, "Geomancer")}, {termagants()}, e), {e}, RuleStatus::Record);
    }
}

TEST(D212_GroupA, AnnihilationLegionsRulesAreInPlayInABattleOfIt) {
    const std::string d = "Annihilation Legion";
    expect_status(necrons_battle(d, {geomancer()}),
                  {"Annihilation Protocol", "MASKS OF DEATH", "INSANITY’S IRE", "PITILESS HUNTERS", "THE SPOOR OF FRAILTY"},
                  RuleStatus::Record);
    for (const std::string e : {"Eldritch Nightmare", "Eternal Madness", "Ingrained Superiority"}) {
        SCOPED_TRACE(e);
        expect_status(necrons_battle(d, {bearing(geomancer(), e, "Geomancer")}, {termagants()}, e), {e}, RuleStatus::Record);
    }
}

// ==== the army rules ====

TEST(AR_MyWillBeDone, TakesACPOffAStratagemTargetingTheOverlordsUnitOncePerBattleRound) {
    // Lord of Chaos' text and record (D-151) under the Necrons key.
    const RecordEffect e = parsed("my_will_be_done").effects.front();
    ASSERT_TRUE(e.trigger.has_value());
    EXPECT_EQ(e.trigger->on.front(), RecordTrigger::StratagemTargets);
    EXPECT_TRUE(e.optional);
    EXPECT_EQ(e.limit, RuleLimit::OncePerBattleRound);
    EXPECT_EQ(e.stratagem_cost, std::optional<int>(-1));
    GameState gs = at(battle_listing("Awakened Dynasty", {warriors(), leading(overlord(), 0), immortals()}), Stage::Shoot,
                      Side::A);
    const UnitId led = id_of(gs, Side::A, "Overlord");  // the Warriors' unit, led by the Overlord
    EXPECT_EQ(led, id_of(gs, Side::A, "Warrior w/ gauss flayer"));
    const std::optional<RuleBlockRef> d = discount_of(gs, {led}, "My Will Be Done");
    ASSERT_TRUE(d.has_value());
    EXPECT_EQ(discounted_cost(gs, 1, d), 0);
    EXPECT_EQ(discounted_cost(gs, 2, d), 1);
    // Not for a unit without the Overlord.
    EXPECT_FALSE(discounted_by(gs, {id_of(gs, Side::A, "Immortal")}, "My Will Be Done"));
}

TEST(AR_Necrodermis, AnAttackAllocatedToTheCtanHasMinusOneDamage) {
    GameState gs = battle_listing("Awakened Dynasty", {nightbringer(), warriors()});
    Unit& n = unit_with(gs, Side::A, "C'tan Shard of the Nightbringer");
    EXPECT_EQ(record_allocated_damage(gs, n, n.models.front().id, 3), 2);
    EXPECT_EQ(record_allocated_damage(gs, n, n.models.front().id, 1), 1);  // 02.02.01: never below 1
    Unit& w = unit_with(gs, Side::A, "Warrior w/ gauss flayer");
    EXPECT_EQ(record_allocated_damage(gs, w, w.models.front().id, 3), 3);
}

TEST(AR_EnslavedStarGod, TheCtanCantBeYourWarlordAsTheCatalogueSays) {
    // D-174's inert hand-written "warlord_listed": the catalogue's Warlord rule holds the sentence (25.04).
    const RecordEffect e = parsed("enslaved_star_god").effects.front();
    ASSERT_EQ(e.blocks.size(), 1u);
    EXPECT_EQ(std::get<RecordHandWritten>(e.blocks.front()).name, kWarlordListed);
    for (const std::string file : {"ctan_shard_of_the_deceiver", "ctan_shard_of_the_nightbringer",
                                   "ctan_shard_of_the_void_dragon", "transcendent_ctan"}) {
        EXPECT_EQ(warlord_rule(catalogue(), "data/units/necrons/" + file + ".json"), WarlordRule::Cannot) << file;
    }
    EXPECT_NE(warlord_rule(catalogue(), "data/units/necrons/overlord.json"), WarlordRule::Cannot);
}

TEST(AR_DistortionFields, CosmicDistortionCarriesTheAura) {
    // D-210 (ruling 2): Pantheon of Woe's detachment rule carries the aura (M190); the army rule's key is the inert
    // hand-written "detachment_listed" (D-174).
    const RecordEffect e = parsed("distortion_fields").effects.front();
    ASSERT_EQ(e.blocks.size(), 1u);
    EXPECT_EQ(std::get<RecordHandWritten>(e.blocks.front()).name, kDetachmentListed);
    EXPECT_FALSE(e.trigger.has_value());
}

// ==== Awakened Dynasty ====

TEST(AR_CommandProtocols, AUnitLedByACharacterHasPlusOneToHit) {
    GameState gs = necrons_battle("Awakened Dynasty", {warriors(), leading(geomancer(), 0), immortals()});
    Unit& w = unit_with(gs, Side::A, "Warrior w/ gauss flayer");
    ASSERT_FALSE(w.attached.empty());
    Unit& g = unit_with(gs, Side::B, "Termagants");
    EXPECT_EQ(attack_shift(gs, w, w.models.front(), "Gauss flayer", g, ModifiedValue::HitRoll, "Command Protocols"), 1);
    Unit& i = unit_with(gs, Side::A, "Immortal");
    EXPECT_EQ(attack_shift(gs, i, i.models.front(), "Gauss blaster", g, ModifiedValue::HitRoll, "Command Protocols"), 0);
}

TEST(AR_ProtocolOfTheSuddenStorm, RangedAssaultForTheTurnAndALedUnitReRollsOneAdvanceDie) {
    GameState gs = at(necrons_battle("Awakened Dynasty", {warriors(), leading(geomancer(), 0), immortals()}),
                      Stage::StartOfMovementPhase, Side::A);
    const std::string s = "PROTOCOL OF THE SUDDEN STORM";
    // "Your Movement phase" (D-169's reading: its start).
    EXPECT_TRUE(when_ok(gs, s, moment(WindowTiming::StartOfPhase)));
    EXPECT_FALSE(when_ok(at(gs, Stage::StartOfMovementPhase, Side::B), s, moment(WindowTiming::StartOfPhase)));
    const UnitId w = id_of(gs, Side::A, "Warrior w/ gauss flayer");
    const UnitId i = id_of(gs, Side::A, "Immortal");
    EXPECT_EQ(use_problem(gs, Side::A, s, moment(WindowTiming::StartOfPhase), w), "");
    EXPECT_NE(use_problem(gs, Side::A, s, moment(WindowTiming::StartOfPhase), id_of(gs, Side::B, "Termagants")), "");
    {
        Unit& u = unit_with(gs, Side::A, "Warrior w/ gauss flayer");
        Model& m = model_of(u, "Warrior w/ gauss flayer");
        EXPECT_FALSE(weapon_abilities(gs, u, m, weapon_of(m, "Gauss flayer")).has<ability::Assault>());
    }
    use(gs, s, {w});
    use(gs, s, {i});
    Unit& wu = unit_with(gs, Side::A, "Warrior w/ gauss flayer");
    Model& wm = model_of(wu, "Warrior w/ gauss flayer");
    EXPECT_TRUE(weapon_abilities(gs, wu, wm, weapon_of(wm, "Gauss flayer")).has<ability::Assault>());
    EXPECT_FALSE(weapon_abilities(gs, wu, wm, weapon_of(wm, "Close combat weapon")).has<ability::Assault>());
    const Unit& iu = *gs.find_unit(i);
    EXPECT_TRUE(weapon_abilities(gs, iu, iu.models.front(), weapon_of(iu.models.front(), "Gauss blaster")).has<ability::Assault>());
    // "If that unit is being led by a CHARACTER": the Warriors re-roll their Advance roll, the Immortals don't.
    EXPECT_TRUE(rerolls(gs, wu, RecordRoll::Advance));
    EXPECT_FALSE(rerolls(gs, iu, RecordRoll::Advance));
}

TEST(AR_EnaegicDermalBond, TheBearerHasFeelNoPain4Plus) {
    GameState gs =
        necrons_battle("Awakened Dynasty", {bearing(geomancer(), "Enaegic Dermal Bond", "Geomancer"), warriors()},
                       {termagants()}, "Enaegic Dermal Bond");
    Unit& b = unit_with(gs, Side::A, "Geomancer");
    EXPECT_EQ(model_feel_no_pain(gs, b, b.models.front()), std::optional<int>(4));
    Unit& w = unit_with(gs, Side::A, "Warrior w/ gauss flayer");
    EXPECT_FALSE(model_feel_no_pain(gs, w, w.models.front()).has_value());
}

TEST(AR_NetherRealmCasket, WhileTheBearerLeadsAUnitItHasStealth) {
    const std::string e = "Nether-realm Casket";
    GameState led = necrons_battle("Awakened Dynasty", {warriors(), leading(bearing(geomancer(), e, "Geomancer"), 0)},
                                   {termagants()}, e);
    EXPECT_TRUE(has_stealth(led, unit_with(led, Side::A, "Warrior w/ gauss flayer")));
    GameState alone =
        necrons_battle("Awakened Dynasty", {bearing(geomancer(), e, "Geomancer"), warriors()}, {termagants()}, e);
    EXPECT_FALSE(has_stealth(alone, unit_with(alone, Side::A, "Geomancer")));
    EXPECT_FALSE(has_stealth(alone, unit_with(alone, Side::A, "Warrior w/ gauss flayer")));
}

TEST(AR_PhasalSubjugator, FriendlyNecronsUnitsWithin6HavePlusOneToHitButNotCharacters) {
    const std::string e = "Phasal Subjugator";
    GameState gs = necrons_battle("Awakened Dynasty", {bearing(geomancer(), e, "Geomancer"), immortals(), overlord()},
                                  {termagants()}, e);
    row_at(unit_with(gs, Side::A, "Geomancer"), 30, 10);
    Unit& i = unit_with(gs, Side::A, "Immortal");
    Unit& o = unit_with(gs, Side::A, "Overlord");
    Unit& g = unit_with(gs, Side::B, "Termagants");
    row_at(o, 26, 12);
    row_at(i, 30, 7);
    EXPECT_EQ(attack_shift(gs, i, i.models.front(), "Gauss blaster", g, ModifiedValue::HitRoll, e), 1);
    EXPECT_EQ(attack_shift(gs, o, o.models.front(), "Overlord's blade", g, ModifiedValue::HitRoll, e), 0);  // CHARACTER
    row_at(i, 50, 2);
    EXPECT_EQ(attack_shift(gs, i, i.models.front(), "Gauss blaster", g, ModifiedValue::HitRoll, e), 0);  // beyond 6"
}

// ==== Annihilation Legion ====

TEST(AR_AnnihilationProtocol, DestroyerCultAndFlayedOnesChargeBetterAndDestroyersPierceTheClosest) {
    GameState gs = necrons_battle("Annihilation Legion", {skorpekhs(), flayed_ones(), warriors(5.0f), lokhusts(45.0f)},
                                  {termagants(), carnifex()});
    const std::string r = "Annihilation Protocol";
    Unit& sk = unit_with(gs, Side::A, "Skorpekh Destroyer");
    Unit& fl = unit_with(gs, Side::A, "Flayed One");
    Unit& w = unit_with(gs, Side::A, "Warrior w/ gauss flayer");
    // A Charge roll re-rolled (FLAYED ONES: the datasheet's name, app 02.01.01).
    EXPECT_TRUE(rerolls(gs, sk, RecordRoll::Charge));
    EXPECT_TRUE(rerolls(gs, fl, RecordRoll::Charge));
    EXPECT_FALSE(rerolls(gs, w, RecordRoll::Charge));
    // +1 to the Charge roll if a charge target is Below Half-strength (5 of 10 is not).
    Unit& g = unit_with(gs, Side::B, "Termagants");
    const UnitId gid = g.id;
    EXPECT_EQ(charge_shift(gs, sk, {gid}, r), 0);
    keep(g, 5);
    EXPECT_EQ(charge_shift(gs, sk, {gid}, r), 0);
    keep(g, 4);
    EXPECT_EQ(charge_shift(gs, sk, {gid}, r), 1);
    EXPECT_EQ(charge_shift(gs, fl, {gid}, r), 1);
    EXPECT_EQ(charge_shift(gs, w, {gid}, r), 0);
    // A DESTROYER CULT unit's ranged attacks at the closest eligible target have their AP improved by 1 ("add 1 to the
    // Armour Penetration characteristic": improved, 02.02.01).
    Unit& l = unit_with(gs, Side::A, "Lokhust Destroyer");
    Unit& c = unit_with(gs, Side::B, "Carnifex");
    row_at(l, 20, 10);
    row_at(g, 20, 20, +1);
    row_at(c, 40, 34, +1);
    EXPECT_EQ(attack_shift(gs, l, l.models.front(), "Gauss cannon", g, ModifiedValue::ArmourPenetration, r), -1);
    EXPECT_EQ(attack_shift(gs, l, l.models.front(), "Gauss cannon", c, ModifiedValue::ArmourPenetration, r), 0);
}

TEST(AR_MasksOfDeath, AttacksAtTheUnitSubtract1FromTheHitRoll) {
    GameState gs = at(necrons_battle("Annihilation Legion", {skorpekhs(), warriors()}), Stage::Shoot, Side::B);
    const std::string s = "MASKS OF DEATH";
    Unit& g = unit_with(gs, Side::B, "Termagants");
    const UnitId sk = id_of(gs, Side::A, "Skorpekh Destroyer");
    const StratagemMoment m = moment(WindowTiming::AfterTargetsSelected, g.id);
    // "Your opponent's Shooting phase or the Fight phase".
    EXPECT_TRUE(when_ok(gs, s, m));
    EXPECT_FALSE(when_ok(at(gs, Stage::Shoot, Side::A), s, m));
    EXPECT_TRUE(when_ok(at(gs, Stage::Fight, Side::A), s, m));
    // The TARGET: a unit those attacks target.
    EXPECT_NE(use_problem(gs, Side::A, s, m, sk).find("a target of the attacking unit's attacks"), std::string::npos);
    DeferredShooting d;
    d.unit = g.id;
    d.context = kShooting;
    const Model& gm = g.models.front();
    d.selections.push_back(select_weapon_target(gs, gm.id, weapon_index(gm, "Fleshborer"), 0, sk));
    gs.flow.deferred_shooting = d;
    EXPECT_EQ(use_problem(gs, Side::A, s, m, sk), "");
    EXPECT_NE(use_problem(gs, Side::A, s, m, id_of(gs, Side::A, "Warrior w/ gauss flayer")).find("(its keywords)"),
              std::string::npos);
    const Unit& target = *gs.find_unit(sk);
    EXPECT_EQ(attack_shift(gs, g, g.models.front(), "Fleshborer", target, ModifiedValue::HitRoll, s), 0);
    in_force(gs, s, sk);
    EXPECT_EQ(attack_shift(gs, g, g.models.front(), "Fleshborer", *gs.find_unit(sk), ModifiedValue::HitRoll, s), -1);
}

TEST(AR_InsanitysIre, AnUnengagedUnitShotAtMakesAD6SurgeMove) {
    GameState gs = at(necrons_battle("Annihilation Legion", {skorpekhs(), warriors()}), Stage::Shoot, Side::B);
    const std::string s = "INSANITY’S IRE";
    const RuleRecord r = parsed("insanitys_ire");
    ASSERT_EQ(r.effects.size(), 1u);
    ASSERT_EQ(r.effects.front().steps.size(), 1u);  // a surge move is a step (D-174), not a block
    EXPECT_EQ(first_block(record_json("insanitys_ire")).at("surge_move").at("distance"), Json("D6"));
    const UnitId g = id_of(gs, Side::B, "Termagants");
    const UnitId sk = id_of(gs, Side::A, "Skorpekh Destroyer");
    const UnitId w = id_of(gs, Side::A, "Warrior w/ gauss flayer");
    StratagemMoment m = moment(WindowTiming::AfterShooting, g);
    m.targets = {sk, w};
    EXPECT_EQ(use_problem(gs, Side::A, s, m, sk), "");
    EXPECT_NE(use_problem(gs, Side::A, s, m, w).find("(its keywords)"), std::string::npos);
    StratagemMoment other = moment(WindowTiming::AfterShooting, g);
    other.targets = {w};
    EXPECT_NE(use_problem(gs, Side::A, s, other, sk).find("a target of the attacking unit's attacks"), std::string::npos);
    // "Your opponent's Shooting phase".
    EXPECT_FALSE(when_ok(at(gs, Stage::Shoot, Side::A), s, m));
    // Not within Engagement Range of an enemy unit.
    Unit& sku = unit_with(gs, Side::A, "Skorpekh Destroyer");
    row_at(sku, 30, 20);
    row_below(unit_with(gs, Side::B, "Termagants"), sku.models.front(), 0.5f);
    EXPECT_NE(use_problem(gs, Side::A, s, m, sk).find("Engagement Range"), std::string::npos);
}

TEST(AR_PitilessHuntersStratagem, PileInAndConsolidateUpTo6) {
    GameState gs = at(necrons_battle("Annihilation Legion", {skorpekhs(), warriors()}), Stage::StartOfFightPhase, Side::A);
    const std::string s = "PITILESS HUNTERS";
    const UnitId sk = id_of(gs, Side::A, "Skorpekh Destroyer");
    const UnitId w = id_of(gs, Side::A, "Warrior w/ gauss flayer");
    // "Fight phase": either player's (Adrenal Surge's reading), before the unit is selected to fight.
    EXPECT_EQ(use_problem(gs, Side::A, s, moment(WindowTiming::StartOfPhase), sk), "");
    EXPECT_EQ(use_problem(at(gs, Stage::StartOfFightPhase, Side::B), Side::A, s, moment(WindowTiming::StartOfPhase), sk), "");
    EXPECT_NE(use_problem(gs, Side::A, s, moment(WindowTiming::StartOfPhase), w), "");
    {
        GameState fought = gs;
        fought.find_unit(sk)->phase_flags.selected_to_fight = true;
        EXPECT_NE(use_problem(fought, Side::A, s, moment(WindowTiming::StartOfPhase), sk).find("selected to fight"),
                  std::string::npos);
    }
    EXPECT_EQ(record_fight_move_distance(gs, *gs.find_unit(sk), MoveType::PileIn).base_in, 3);
    use(gs, s, {sk});
    EXPECT_EQ(record_fight_move_distance(gs, *gs.find_unit(sk), MoveType::PileIn).base_in, 6);
    EXPECT_EQ(record_fight_move_distance(gs, *gs.find_unit(sk), MoveType::Consolidation).base_in, 6);
    EXPECT_EQ(record_fight_move_distance(gs, *gs.find_unit(w), MoveType::PileIn).base_in, 3);
}

TEST(AR_TheSpoorOfFrailty, PlusOneToHitAgainstABelowStrengthTargetAndToWoundBelowHalf) {
    GameState gs = at(necrons_battle("Annihilation Legion", {lokhusts(), skorpekhs(10.0f)}), Stage::Shoot, Side::A);
    const std::string s = "THE SPOOR OF FRAILTY";
    const UnitId l = id_of(gs, Side::A, "Lokhust Destroyer");
    const UnitId sk = id_of(gs, Side::A, "Skorpekh Destroyer");
    const StratagemMoment m = moment(WindowTiming::AfterSelectedToShoot, l);
    // "Your Shooting phase or the Fight phase", as the unit is selected to shoot or fight.
    EXPECT_TRUE(when_ok(gs, s, m));
    EXPECT_FALSE(when_ok(at(gs, Stage::Shoot, Side::B), s, m));
    EXPECT_TRUE(when_ok(at(gs, Stage::Fight, Side::B), s, moment(WindowTiming::AfterSelectedToFight, sk)));
    EXPECT_EQ(use_problem(gs, Side::A, s, m, l), "");
    EXPECT_NE(use_problem(gs, Side::A, s, m, sk).find("(the unit its WHEN is about)"), std::string::npos);
    in_force(gs, s, l);
    Unit& lu = unit_with(gs, Side::A, "Lokhust Destroyer");
    Unit& g = unit_with(gs, Side::B, "Termagants");
    const Model& lm = lu.models.front();
    EXPECT_EQ(attack_shift(gs, lu, lm, "Gauss cannon", g, ModifiedValue::HitRoll, s), 0);  // at Starting Strength
    EXPECT_EQ(attack_shift(gs, lu, lm, "Gauss cannon", g, ModifiedValue::WoundRoll, s), 0);
    keep(g, 9);
    EXPECT_EQ(attack_shift(gs, lu, lm, "Gauss cannon", g, ModifiedValue::HitRoll, s), 1);
    EXPECT_EQ(attack_shift(gs, lu, lm, "Gauss cannon", g, ModifiedValue::WoundRoll, s), 0);
    keep(g, 4);
    EXPECT_EQ(attack_shift(gs, lu, lm, "Gauss cannon", g, ModifiedValue::HitRoll, s), 1);
    EXPECT_EQ(attack_shift(gs, lu, lm, "Gauss cannon", g, ModifiedValue::WoundRoll, s), 1);
}

TEST(AR_EldritchNightmare, AtTheStartOfTheFightPhaseEachEngagedEnemyUnitTakesABattleShockTest) {
    const RecordEffect e = parsed("eldritch_nightmare").effects.front();
    ASSERT_TRUE(e.trigger.has_value());
    EXPECT_EQ(e.trigger->on.front(), RecordTrigger::StartOfPhase);
    EXPECT_EQ(e.trigger->phase, RecordPhase::Fight);
    EXPECT_EQ(e.trigger->player, RecordPlayer::Any);
    ASSERT_EQ(e.steps.size(), 1u);
    const RecordTest& t = std::get<RecordTest>(e.steps.front());
    EXPECT_TRUE(t.battle_shock);
    EXPECT_EQ(t.units, RecordUnits::Filter);
    EXPECT_TRUE(t.filter.engaged);
    const std::string n = "Eldritch Nightmare";
    GameState gs = necrons_battle("Annihilation Legion", {bearing(skorpekh_lord(), n, "Skorpekh Lord")}, {termagants()}, n);
    const UnitId lord = id_of(gs, Side::A, "Skorpekh Lord");
    const UnitId gants = id_of(gs, Side::B, "Termagants");
    // Either player's Fight phase; not another phase.
    for (const Side turn : {Side::A, Side::B}) {
        EXPECT_EQ(start_of_phase_rules(at(gs, Stage::StartOfFightPhase, turn), n), std::vector<UnitId>{lord});
    }
    EXPECT_TRUE(start_of_phase_rules(at(gs, Stage::StartOfShootingPhase, Side::A), n).empty());
    // An engaged enemy unit takes the test (its player's roll, D-095); none apart.
    Unit& l = unit_with(gs, Side::A, "Skorpekh Lord");
    row_at(l, 30, 20);
    const auto first_decision = [](GameState g) {
        g = at(g, Stage::StartOfFightPhase, Side::A);
        detail::Trigger trig;
        trig.kind = RecordTrigger::StartOfPhase;
        detail::Events events;
        detail::fire_trigger(g, trig, events);
        settle(g);
        return detail::triggered_rule_decision(g);
    };
    GameState apart = gs;
    row_at(unit_with(apart, Side::B, "Termagants"), 30, 35, +1);
    EXPECT_FALSE(first_decision(apart).has_value());
    GameState engaged = gs;
    row_below(unit_with(engaged, Side::B, "Termagants"), unit_with(engaged, Side::A, "Skorpekh Lord").models.front(), 0.5f);
    const std::optional<PendingDecision> d = first_decision(engaged);
    ASSERT_TRUE(d.has_value());
    EXPECT_EQ(*d, (PendingDecision{Side::B, decision::RollDice{RollKind::RuleTest, gants}}));
}

TEST(AR_EternalMadness, AModelOfTheBearersUnitFightsOnDeathOnA4Plus) {
    const std::string n = "Eternal Madness";
    GameState gs = necrons_battle("Annihilation Legion",
                                  {skorpekhs(), leading(bearing(skorpekh_lord(), n, "Skorpekh Lord"), 0), warriors()},
                                  {termagants()}, n);
    Unit& sk = unit_with(gs, Side::A, "Skorpekh Destroyer");
    ASSERT_FALSE(sk.attached.empty());
    const std::optional<RecordFightOnDeathInForce> f =
        record_fight_on_death(gs, sk, true, &model_of(sk, "Skorpekh Destroyer"));
    ASSERT_TRUE(f.has_value());
    EXPECT_EQ(f->on, 4);
    EXPECT_FALSE(f->with_unit);
    Unit& w = unit_with(gs, Side::A, "Warrior w/ gauss flayer");
    EXPECT_FALSE(record_fight_on_death(gs, w, true, &w.models.front()).has_value());
}

TEST(AR_IngrainedSuperiority, ACriticalWoundOfTheBearersUnitHasItsAPImproved) {
    const std::string n = "Ingrained Superiority";
    GameState gs = necrons_battle("Annihilation Legion",
                                  {skorpekhs(), leading(bearing(skorpekh_lord(), n, "Skorpekh Lord"), 0)}, {termagants()}, n);
    Unit& sk = unit_with(gs, Side::A, "Skorpekh Destroyer");
    Unit& g = unit_with(gs, Side::B, "Termagants");
    const AttackProfile p =
        attack_profile(gs, model_of(sk, "Skorpekh Destroyer"), "Skorpekh hyperphase weapons", g, kFighting);
    ASSERT_TRUE(p.critical_wound_ap.has_value());
    EXPECT_NE(*p.critical_wound_ap, p.armour_penetration);
    GameState plain = necrons_battle("Annihilation Legion", {skorpekhs(), leading(skorpekh_lord(), 0)});
    Unit& psk = unit_with(plain, Side::A, "Skorpekh Destroyer");
    const AttackProfile q = attack_profile(plain, model_of(psk, "Skorpekh Destroyer"), "Skorpekh hyperphase weapons",
                                           unit_with(plain, Side::B, "Termagants"), kFighting);
    EXPECT_FALSE(q.critical_wound_ap.has_value());
    EXPECT_EQ(p.armour_penetration, q.armour_penetration);
}

// ==== The survey: every M186 row is applied (D-210) ====

TEST(D212_Survey, EveryM186RowIsAppliedByItsRecord) {
    const Json survey = read_json_file(repo_root() / "docs/dev/coverage/batch44_survey.json");
    const Json report = read_json_file(repo_root() / "docs/dev/coverage/army_rules.json");
    // Each key's status in the Necrons catalogue, by (hash, kind).
    std::map<std::pair<std::string, std::string>, std::vector<std::pair<std::string, std::string>>> status;
    for (const Json& entry : report.at("catalogues")) {
        if (entry.at("catalogue") != "data/catalogues/necrons.json") continue;
        for (const Json& r : entry.at("rules")) {
            status[{r.at("hash").get<std::string>(), r.at("key").at("kind").get<std::string>()}].emplace_back(
                r.at("key").value("name", std::string()), r.at("status").get<std::string>());
        }
    }
    int rows = 0;
    for (const Json& row : survey.at("rows")) {
        if (row.at("record") != "M186") continue;
        ++rows;
        const std::string name = row.at("name").get<std::string>();
        SCOPED_TRACE(name);
        const auto it = status.find({row.at("hash").get<std::string>(), row.at("kind").get<std::string>()});
        ASSERT_NE(it, status.end());
        EXPECT_EQ(static_cast<int>(it->second.size()), row.at("keys").get<int>());
        for (const auto& [key, s] : it->second) {
            SCOPED_TRACE(key);
            // The two inert hand-written records (D-210 ruling 2; the catalogue's Warlord rule): listed elsewhere.
            const bool inert = name == "Enslaved Star God" || name == "Distortion Fields (Aura)";
            EXPECT_EQ(s, inert ? "hand_written" : "record");
        }
    }
    EXPECT_EQ(rows, 69);
}

// ==== The coordinator's ruling 5 (D-210): a record file is read whole ====

namespace {

// A repository root of its own with one record file: test support, not game logic.
struct OneRecordRoot {
    std::filesystem::path dir;
    explicit OneRecordRoot(const std::string& text) {
        namespace fs = std::filesystem;
        std::random_device rd;
        dir = fs::temp_directory_path() / ("vibehammer_d212_" + std::to_string(rd()) + "_" + std::to_string(rd()));
        fs::remove_all(dir);
        fs::create_directories(dir / "data" / "rules" / "necrons");
        std::ofstream out(dir / "data" / "rules" / "necrons" / "necrodermis.json", std::ios::binary);
        out << text;
    }
    ~OneRecordRoot() {
        std::error_code ec;
        std::filesystem::remove_all(dir, ec);
    }
    OneRecordRoot(const OneRecordRoot&) = delete;
    OneRecordRoot& operator=(const OneRecordRoot&) = delete;
};

std::string load_refusal(const std::string& text) {
    const OneRecordRoot root(text);
    try {
        const RuleRecords r = load_rule_records(root.dir);
        return r.records.size() == 1 ? "" : "no record";
    } catch (const DataError& e) {
        return e.what();
    }
}

}  // namespace

TEST(D212_Loader, ARecordFileWithContentAfterItsJsonIsRefused) {
    const std::string record = record_json("necrodermis").dump(2) + "\n";
    EXPECT_EQ(load_refusal(record), "");
    // Before M186, `in >> j` read the first JSON value and ignored the rest: a second value, a stray brace or text.
    for (const std::string& trailing : {std::string("}\n"), std::string("{}\n"), std::string("x\n"),
                                        record_json("necrodermis").dump(2)}) {
        SCOPED_TRACE(trailing.substr(0, 10));
        const std::string what = load_refusal(record + trailing);
        EXPECT_NE(what.find("data/rules/necrons/necrodermis.json"), std::string::npos) << what;
        EXPECT_NE(what.find("end of input"), std::string::npos) << what;
    }
    // White space after the JSON is no content.
    EXPECT_EQ(load_refusal(record + "\n\n  \t\n"), "");
}

TEST(D212_Loader, EveryShippedRecordFileIsReadWhole) {
    // The strict read loads every file it loaded before (D148_Reader counts them).
    const RuleRecords records = load_rule_records(repo_root());
    EXPECT_EQ(records.records.size(), records.files.size());
    EXPECT_GT(records.records.size(), 1300u);
}
