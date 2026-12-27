// M205 (D-235): the Astra Militarum detachments' records: the 60 texts of the survey with no new case (D-230), in
// data/rules/imperium_astra_militarum/: Abhuman Auxiliaries, Armoured Infantry, Bridgehead Strike, Combined Arms,
// Designation Force, Grizzled Company, Hammer of the Emperor, Mechanised Assault, Recon Element, Siege Regiment and
// Steel Hammer (their detachment rules, enhancements and stratagems). The ten texts no form expresses whole moved to
// M208 before the survey merged (D-230 section 6). No new form: each record is today's blocks.

#include <gtest/gtest.h>

#include <algorithm>
#include <filesystem>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/data/army_list.hpp"
#include "core/data/catalogue.hpp"
#include "core/data/faction_index.hpp"
#include "core/data/load_error.hpp"
#include "core/data/muster.hpp"
#include "core/data/rule_records.hpp"
#include "core/data/rules_inventory.hpp"
#include "core/rules/attacks.hpp"
#include "core/rules/core_abilities.hpp"
#include "core/rules/record_effects.hpp"
#include "core/serialization/json.hpp"
#include "core/state/game_state.hpp"
#include "core/state/rule_record.hpp"
#include "core/state/rule_uses.hpp"
#include "support/army_rules_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using wh40k::test::attack_profile;
using wh40k::test::build;
using wh40k::test::repo_root;
using wh40k::test::row_below;
using wh40k::test::small_battle;
using wh40k::test::tyranids_strike_force;
using wh40k::test::unit_json;
using wh40k::test::unit_with;
using Json = nlohmann::json;

namespace {

// ---- the factions: every catalogue's ----

struct Factions {
    std::vector<Faction> all;
    DatasheetResolver resolve;
};

const Factions& factions() {
    static const Factions f = [] {
        Factions out;
        const auto root = repo_root();
        out.resolve = caching_datasheet_resolver(root);
        for (const FactionIndexEntry& e : faction_index(root, load_factions(root))) out.all.push_back(catalogue_faction(root, e));
        return out;
    }();
    return f;
}

const std::string kAM = "imperium_astra_militarum";

// A Strike Force roster of `detachment`: a Cadian Castellan (the Warlord), with `enhancement` when given, so the
// inventory lists the detachment's rules, its stratagems and that enhancement.
ArmyList am_list(const std::string& detachment, const std::string& enhancement = {}) {
    const Faction* f = find_faction(factions().all, kAM);
    if (f == nullptr) throw DataError("no faction " + kAM);
    const Catalogue& c = *f->loaded.data;
    const CatalogueDatasheet* d = find_offered(c, "Cadian Castellan");
    if (d == nullptr || !d->path) throw DataError("no Cadian Castellan");
    const std::optional<ArmyUnit> castellan = default_unit(factions().resolve(*d->path), *d->path);
    if (!castellan) throw DataError("no default Cadian Castellan (" + *d->path + ")");
    ArmyList l{"M205", kAM, {*castellan}, BattleSize::StrikeForce, std::nullopt};
    const std::vector<std::string> dets{detachment};
    l.roster = ArmyRoster{army_faction_keywords(c).front(), dets,
                          available_dispositions(c, std::span<const std::string>(dets)).front(),
                          ArmyWarlord{0, l.units[0].models.front().type}};
    if (!enhancement.empty()) l.units[0].enhancement = ArmyEnhancement{enhancement, detachment, std::string("Cadian Castellan")};
    return l;
}

// ---- the units ----

Json am(const std::string& file, const std::vector<wh40k::test::ModelsJson>& models, float x) {
    return unit_json("imperium_astra_militarum_library/" + file + ".json", models, x);
}
Json castellan(float x = 50.0f) { return am("cadian_castellan", {{"Cadian Castellan", 1, {"Laspistol", "Chainsword"}}}, x); }
Json kasrkin(float x = 10.0f) {
    return am("kasrkin", {{"Kasrkin Sergeant", 1, {"Hot-shot laspistol", "Chainsword"}},
                          {"Kasrkin Trooper", 9, {"Hot-shot lasgun", "Close combat weapon"}}},
              x);
}
Json sentinels(float x = 30.0f) { return am("scout_sentinels", {{"Scout Sentinel", 2, {"Close combat weapon", "Multi-laser"}}}, x); }
Json scions(float x = 20.0f) {
    return am("tempestus_scions", {{"Tempestor", 1, {"Hot-shot laspistol", "Chainsword"}},
                                   {"Tempestus Scion", 4, {"Hot-shot lasgun", "Close combat weapon"}}},
              x);
}
Json ogryns(float x = 40.0f) {
    return am("ogryn_squad", {{"Ogryn Bone 'ead", 1, {"Ripper gun"}}, {"Ogryn", 2, {"Ripper gun"}}}, x);
}
Json termagants(float x = 20.0f) {
    return unit_json("tyranids/termagants.json", {{"Termagants", 10, {"Fleshborer", "Chitinous claws and teeth"}}}, x);
}
Json carnifex(float x = 40.0f) {
    return unit_json("tyranids/carnifexes.json",
                     {{"Carnifex", 1, {"Chitinous claws and teeth", "Carnifex scything talons", "Carnifex extra scything talons"}}},
                     x);
}
Json bearing(Json unit, const std::string& name, const std::string& model) {
    unit["enhancement"] = Json{{"name", name}, {"model", model}};
    return unit;
}

// Side A the Astra Militarum army (the detachment's, and the enhancement's when given), side B the stock Tyranids.
GameState am_battle(const std::string& detachment, const std::vector<Json>& a, const std::vector<Json>& b = {termagants()},
                    const std::string& enhancement = {}) {
    Json scenario = small_battle(a, b);
    scenario["points_limit"] = 2000;
    add_army_rules(scenario, am_list(detachment, enhancement), tyranids_strike_force(), factions().all, factions().resolve);
    return build(scenario);
}

// ---- the records ----

std::uint32_t record_index(const GameState& gs, const std::string& name) {
    for (std::uint32_t i = 0; i < gs.army_rules->records.size(); ++i) {
        if (gs.army_rules->records[i].key.name == name || record_name(gs, i) == name) return i;
    }
    throw std::logic_error("no record " + name);
}

// A record of the milestone, by its file under data/rules/imperium_astra_militarum/.
Json record_json(const std::string& file) {
    return read_json_file(repo_root() / "data/rules/imperium_astra_militarum" / (file + ".json"));
}
RuleRecord parsed(const std::string& file) { return parse_rule_record(record_json(file), file); }

const Json& first_block(const Json& record, std::size_t effect = 0) { return record.at("effects").at(effect).at("do").at(0); }

void in_force(GameState& gs, const std::string& name, UnitId unit, std::uint32_t effect = 0, Side side = Side::A) {
    ActiveRuleEffect x;
    x.record = record_index(gs, name);
    x.effect = effect;
    x.side = side;
    x.unit = unit;
    gs.rule_effects.push_back(x);
}

template <class T>
bool has_kind(const AttackProfile& p) {
    return std::any_of(p.attack_time_abilities.begin(), p.attack_time_abilities.end(),
                       [](const WeaponAbility& a) { return std::holds_alternative<T>(a); });
}

const AttackContext kShooting{AttackType::Shooting};

// The 60 records of M205, by file.
const std::vector<std::string>& m205_files() {
    static const std::vector<std::string> files{
        "ablative_plating",
        "accuracy_under_pressure",
        "adamantine_behemoth",
        "additional_armour",
        "armoured_fist",
        "assault_hatches",
        "blazing_advance",
        "born_soldiers",
        "burst_of_speed",
        "clear_and_secure",
        "close_range_detection",
        "combined_fire",
        "crack_shots",
        "crash_through",
        "draw_them_out",
        "drill_commander",
        "eager_advance",
        "exemplar_of_duty",
        "final_hour",
        "firing_hot",
        "flare_burst",
        "flash_grenades",
        "furious_cannonade",
        "grand_strategist_armoured_infantry",
        "indomitable_steed",
        "iron_tread",
        "legacy_sidearm",
        "long_range_scout",
        "low_profile",
        "masters_of_camouflage",
        "mobile_firebase",
        "omnissian_unguents",
        "on_my_position",
        "opening_salvo",
        "order_the_advance",
        "priority_drop_beacon",
        "rapid_dispersal",
        "recon_star",
        "regimental_banner",
        "reinforcements",
        "sacred_unguents",
        "scare_gas_grenades",
        "scramble_field",
        "servo_designators",
        "sharp_eyes_light_fingers",
        "shattering_salvo",
        "stealth",
        "stirred_to_action",
        "supporting_ordnance",
        "survival_gear",
        "swift_interception",
        "tactical_withdrawal",
        "tanglefoot_grenades",
        "thick_skulled_obdurance",
        "titan_killer",
        "trench_fighters",
        "triggered_alerts",
        "veteran_crew",
        "veteran_sharpshooters",
        "withering_firepower",
    };
    return files;
}

}  // namespace

// ==== The survey: every M205 row is applied ====

TEST(D235_Survey, EveryM205RowIsAppliedByItsRecord) {
    const Json survey = read_json_file(repo_root() / "docs/dev/coverage/batch45_survey.json");
    const Json report = read_json_file(repo_root() / "docs/dev/coverage/army_rules.json");
    std::map<std::pair<std::string, std::string>, std::vector<std::string>> status;
    for (const Json& entry : report.at("catalogues")) {
        if (entry.at("catalogue") != survey.at("catalogue")) continue;
        for (const Json& r : entry.at("rules")) {
            status[{r.at("hash").get<std::string>(), r.at("key").at("kind").get<std::string>()}].push_back(
                r.at("status").get<std::string>());
        }
    }
    int rows = 0;
    for (const Json& row : survey.at("rows")) {
        if (row.at("record").get<std::string>() != "M205") continue;
        ++rows;
        const std::string name = row.at("name").get<std::string>();
        SCOPED_TRACE(name);
        const auto it = status.find({row.at("hash").get<std::string>(), row.at("kind").get<std::string>()});
        ASSERT_NE(it, status.end());
        // Stealth restates 24.33: an inert hand-written record (D-230's X3).
        for (const std::string& s : it->second) EXPECT_EQ(s, name == "Stealth" ? "hand_written" : "record");
    }
    EXPECT_EQ(rows, 60);
}

TEST(D235_Survey, EveryRecordOfTheMilestoneLoadsAndIsWrittenBackExactly) {
    EXPECT_EQ(m205_files().size(), 60u);
    for (const std::string& file : m205_files()) {
        SCOPED_TRACE(file);
        const Json j = record_json(file);
        const RuleRecord r = parse_rule_record(j, file);
        EXPECT_EQ(Json(r), j);
        EXPECT_TRUE(r.not_in_play.empty());
    }
}

// ==== Behaviour: the records in play ====

// Born Soldiers: a REGIMENT unit's ranged attacks at a visible unit that is no MONSTER or VEHICLE have [LETHAL HITS];
// a SQUADRON unit's at a visible MONSTER or VEHICLE unit. Scout Sentinels are both.
TEST(AR_BornSoldiers, RegimentsAgainstInfantryAndSquadronsAgainstMonstersHaveLethalHits) {
    GameState gs = am_battle("Combined Arms", {kasrkin(), sentinels()}, {termagants(), carnifex()});
    Unit& k = unit_with(gs, Side::A, "Kasrkin Trooper");
    Unit& t = unit_with(gs, Side::B, "Termagants");
    Unit& c = unit_with(gs, Side::B, "Carnifex");
    row_below(t, k.models.front(), 8.0f);
    row_below(c, k.models.front(), 16.0f);
    const Model& trooper = unit_with(gs, Side::A, "Kasrkin Trooper").models.at(1);
    EXPECT_TRUE(has_kind<ability::LethalHits>(attack_profile(gs, trooper, "Hot-shot lasgun", t, kShooting)));
    EXPECT_FALSE(has_kind<ability::LethalHits>(attack_profile(gs, trooper, "Hot-shot lasgun", c, kShooting)));
    const Model& sentinel = unit_with(gs, Side::A, "Scout Sentinel").models.front();
    EXPECT_TRUE(has_kind<ability::LethalHits>(attack_profile(gs, sentinel, "Multi-laser", c, kShooting)));
    EXPECT_TRUE(has_kind<ability::LethalHits>(attack_profile(gs, sentinel, "Multi-laser", t, kShooting)));  // REGIMENT
}

TEST(AR_MastersOfCamouflage, AstraMilitarumUnitsHaveStealth) {
    GameState gs = am_battle("Recon Element", {kasrkin(), sentinels()});
    EXPECT_TRUE(has_stealth(gs, unit_with(gs, Side::A, "Kasrkin Trooper")));
    EXPECT_TRUE(has_stealth(gs, unit_with(gs, Side::A, "Scout Sentinel")));
    EXPECT_FALSE(has_stealth(gs, unit_with(gs, Side::B, "Termagants")));
    // In another detachment, none.
    GameState other = am_battle("Combined Arms", {kasrkin()});
    EXPECT_FALSE(has_stealth(other, unit_with(other, Side::A, "Kasrkin Trooper")));
}

TEST(AR_IronTread, InPlayASquadronAdvancesSixInchesWithoutARoll) {
    GameState gs = am_battle("Hammer of the Emperor", {kasrkin(), sentinels()});
    const std::optional<RecordAdvanceInstead> s = record_advance_instead(gs, unit_with(gs, Side::A, "Scout Sentinel"));
    ASSERT_TRUE(s.has_value());
    EXPECT_EQ(s->inches, 6);
    EXPECT_FALSE(record_advance_instead(gs, unit_with(gs, Side::A, "Kasrkin Trooper")).has_value());
}

TEST(AR_ArmouredFist, RangedAttacksInATurnTheUnitDisembarkedWoundOnPlusOne) {
    GameState gs = am_battle("Mechanised Assault", {kasrkin()});
    Unit& k = unit_with(gs, Side::A, "Kasrkin Trooper");
    Unit& t = unit_with(gs, Side::B, "Termagants");
    row_below(t, k.models.front(), 8.0f);
    const int before = attack_profile(gs, k.models.at(1), "Hot-shot lasgun", t, kShooting).wound_modifier;
    unit_with(gs, Side::A, "Kasrkin Trooper").turn_flags.disembarked = true;
    const Unit& after = unit_with(gs, Side::A, "Kasrkin Trooper");
    EXPECT_EQ(attack_profile(gs, after.models.at(1), "Hot-shot lasgun", unit_with(gs, Side::B, "Termagants"), kShooting)
                  .wound_modifier,
              before + 1);
}

// FIRING HOT: the named hot-shot weapons have +1 S and AP at an enemy unit within 12".
TEST(AR_FiringHot, HotShotWeaponsWithin12HavePlusOneStrengthAndAp) {
    GameState gs = am_battle("Bridgehead Strike", {kasrkin()});
    const UnitId k = unit_with(gs, Side::A, "Kasrkin Trooper").id;
    Unit& t = unit_with(gs, Side::B, "Termagants");
    row_below(t, gs.find_unit(k)->models.front(), 6.0f);
    const AttackProfile base = attack_profile(gs, gs.find_unit(k)->models.at(1), "Hot-shot lasgun", t, kShooting);
    in_force(gs, "FIRING HOT", k);
    const AttackProfile near =
        attack_profile(gs, gs.find_unit(k)->models.at(1), "Hot-shot lasgun", unit_with(gs, Side::B, "Termagants"), kShooting);
    EXPECT_EQ(near.strength, base.strength + 1);
    EXPECT_EQ(near.armour_penetration, base.armour_penetration - 1);  // improved: AP -1 becomes -2
    row_below(unit_with(gs, Side::B, "Termagants"), gs.find_unit(k)->models.front(), 18.0f);
    const AttackProfile far =
        attack_profile(gs, gs.find_unit(k)->models.at(1), "Hot-shot lasgun", unit_with(gs, Side::B, "Termagants"), kShooting);
    EXPECT_EQ(far.strength, base.strength);
}

// SERVO-DESIGNATORS: the enemy unit selected (effect 0, kept as "servo_designators") and the friendly MILITARUM
// TEMPESTUS units (effect 1's selection): their ranged attacks at that unit have [IGNORES COVER], at another none.
TEST(AR_ServoDesignators, OtherTempestusUnitsIgnoreCoverAgainstTheSelectedUnit) {
    GameState gs = am_battle("Bridgehead Strike", {scions(10.0f), scions(30.0f), kasrkin(50.0f)}, {termagants(), carnifex()});
    std::vector<UnitId> mt;
    for (const Unit& u : gs.units) {
        if (u.side == Side::A && u.models.front().type_name == "Tempestor") mt.push_back(u.id);
    }
    ASSERT_EQ(mt.size(), 2u);
    const UnitId c = unit_with(gs, Side::B, "Carnifex").id;
    ActiveRuleEffect sel;
    sel.record = record_index(gs, "SERVO‑DESIGNATORS");
    sel.side = Side::A;
    sel.unit = mt[0];
    sel.name = "servo_designators";
    sel.selected = {c};
    gs.rule_effects.push_back(sel);
    ActiveRuleEffect friends = sel;
    friends.effect = 1;
    friends.name.clear();
    friends.selected = mt;
    gs.rule_effects.push_back(friends);
    const Unit& other = *gs.find_unit(mt[1]);
    row_below(unit_with(gs, Side::B, "Carnifex"), other.models.front(), 8.0f);
    row_below(unit_with(gs, Side::B, "Termagants"), other.models.front(), 14.0f);
    // A record's [IGNORES COVER] is read where cover is decided (24.18, D-195: record_denies_cover).
    const auto ignores_cover = [&gs](UnitId attacker, std::size_t model, UnitId target) {
        const Unit& u = *gs.find_unit(attacker);
        const Model& m = u.models.at(model);
        return record_denies_cover(gs, u, m, wh40k::test::weapon_of(m, "Hot-shot lasgun"), *gs.find_unit(target));
    };
    EXPECT_TRUE(ignores_cover(mt[1], 1, c));
    EXPECT_TRUE(ignores_cover(mt[0], 1, c));
    EXPECT_FALSE(ignores_cover(mt[1], 1, unit_with(gs, Side::B, "Termagants").id));
    // Not selected (no MILITARUM TEMPESTUS): none.
    EXPECT_FALSE(ignores_cover(unit_with(gs, Side::A, "Kasrkin Trooper").id, 1, c));
}

// TRENCH FIGHTERS: a REGIMENT model fights on death on 2+ (4+, adding 2), any other on 4+.
TEST(AR_TrenchFighters, ARegimentModelFightsOnDeathOnTwoPlusAnyOtherOnFourPlus) {
    GameState gs = am_battle("Siege Regiment", {kasrkin(), ogryns()});
    const UnitId k = unit_with(gs, Side::A, "Kasrkin Trooper").id;
    const UnitId o = unit_with(gs, Side::A, "Ogryn").id;
    for (const UnitId u : {k, o}) {
        in_force(gs, "TRENCH FIGHTERS", u, 0);
        in_force(gs, "TRENCH FIGHTERS", u, 1);
    }
    const Unit& ku = *gs.find_unit(k);
    const std::optional<RecordFightOnDeathInForce> regiment = record_fight_on_death(gs, ku, true, &ku.models.at(1));
    ASSERT_TRUE(regiment.has_value());
    EXPECT_EQ(regiment->on, 2);
    const Unit& ou = *gs.find_unit(o);
    const std::optional<RecordFightOnDeathInForce> ogryn = record_fight_on_death(gs, ou, true, &ou.models.at(1));
    ASSERT_TRUE(ogryn.has_value());
    EXPECT_EQ(ogryn->on, 4);
}

// Eager Advance: while the bearer leads a REGIMENT unit, that unit has Scouts 6".
TEST(AR_EagerAdvance, ALedRegimentUnitHasScoutsSix) {
    Json leader = bearing(castellan(10.0f), "Eager Advance", "Cadian Castellan");
    leader["attached_to"] = 0;
    leader.erase("formation");
    GameState gs = am_battle("Siege Regiment", {kasrkin(), leader}, {termagants()}, "Eager Advance");
    const Unit& k = unit_with(gs, Side::A, "Kasrkin Trooper");
    ASSERT_FALSE(k.attached.empty());
    const std::optional<float> scouts = scout_move_mm(k);
    ASSERT_TRUE(scouts.has_value());
    EXPECT_NEAR(*scouts, 6.0f * MM_PER_INCH, 0.01f);
}

// ==== Structure: each record against its text ====

TEST(AR_TriggeredAlerts, ItHearsEveryMoveTheEnemyUnitEnds) {
    // "when an enemy unit ends a move": no "moves" (Snare of Fire's form, D-168): every move of the phase.
    EXPECT_FALSE(record_json("triggered_alerts").at("when").contains("moves"));
}

TEST(AR_ServoDesignators, TwoEffectsShareTheSelectionByName) {
    const Json j = record_json("servo_designators");
    EXPECT_EQ(first_block(j).at("select").at("as").get<std::string>(), "servo_designators");
    EXPECT_EQ(j.at("effects").at(1).at("do").at(1).at("grant").at("attacks").at("target").at("selected").get<std::string>(),
              "servo_designators");
    const RuleRecord r = parsed("servo_designators");
    ASSERT_TRUE(r.stratagem);
    EXPECT_EQ(r.stratagem->cp, 1);
    EXPECT_TRUE(r.stratagem->target.trigger_unit);
}

// ==== Astra Militarum: Abhuman Auxiliaries ====

TEST(AR_ExemplarOfDuty, TheBearerHasFeelNoPain4) {
    const Json j = record_json("exemplar_of_duty");
    EXPECT_EQ(j.at("effects").at(0).at("who").get<std::string>(), "bearer");
    EXPECT_EQ(first_block(j).at("grant").at("core_ability").get<std::string>(), "Feel No Pain 4+");
    EXPECT_EQ(parsed("exemplar_of_duty").effects.at(0).who, RecordWho::Models);
}

TEST(AR_SharpEyesLightFingers, WhenSelectedToShootEnemyDetectionRangeIsPlusSixUntilItHasShot) {
    const Json j = record_json("sharp_eyes_light_fingers");
    const Json& e = j.at("effects").at(0);
    EXPECT_EQ(e.at("when").at("on").get<std::string>(), "selected_to_shoot");
    EXPECT_EQ(e.at("for").get<std::string>(), "until_has_shot");
    EXPECT_EQ(first_block(j).at("select").at("units").at("side").get<std::string>(), "enemy");
    EXPECT_EQ(first_block(j).at("select").at("count").get<std::string>(), "all");
    const Json& m = e.at("do").at(1).at("modify");
    EXPECT_EQ(m.at("value").get<std::string>(), "detection");
    EXPECT_EQ(m.at("add").get<int>(), 6);
    EXPECT_EQ(parsed("sharp_eyes_light_fingers").effects.at(0).who, RecordWho::Selected);
}

TEST(AR_LowProfile, ARatlingsUnitThatHasShotStaysHidden) {
    const RuleRecord r = parsed("low_profile");
    ASSERT_TRUE(r.stratagem);
    EXPECT_EQ(r.stratagem->cp, 1);
    EXPECT_TRUE(r.stratagem->target.trigger_unit);
    const Json j = record_json("low_profile");
    EXPECT_EQ(j.at("when").at("on").get<std::string>(), "has_shot");
    EXPECT_EQ(j.at("target").at("units").at("keywords"), Json::array({"RATLINGS"}));
    EXPECT_TRUE(first_block(j).at("keep_hidden").get<bool>());
}

TEST(AR_StirredToAction, AnUnengagedOgrynOrBullgrynTargetMakesAD6SurgeMove) {
    const RuleRecord r = parsed("stirred_to_action");
    ASSERT_TRUE(r.stratagem);
    EXPECT_EQ(r.stratagem->cp, 1);
    EXPECT_TRUE(r.stratagem->target.targeted);
    EXPECT_TRUE(r.stratagem->target.unengaged);
    const Json j = record_json("stirred_to_action");
    EXPECT_EQ(j.at("when").at("on").get<std::string>(), "has_shot");
    EXPECT_EQ(j.at("when").at("player").get<std::string>(), "opponent");
    EXPECT_EQ(j.at("target").at("units").at("any_keywords"), Json::array({"BULLGRYN SQUAD", "OGRYN SQUAD"}));
    EXPECT_EQ(first_block(j).at("surge_move").at("distance").get<std::string>(), "D6");
}

TEST(AR_ThickSkulledObdurance, AttacksAtAnOgrynOrBullgrynUnitOnAnObjectiveWorsenApByOne) {
    const RuleRecord r = parsed("thick_skulled_obdurance");
    ASSERT_TRUE(r.stratagem);
    EXPECT_EQ(r.stratagem->cp, 1);
    EXPECT_TRUE(r.stratagem->target.targeted);
    const Json j = record_json("thick_skulled_obdurance");
    EXPECT_EQ(j.at("when").at("on").get<std::string>(), "targets_selected");
    EXPECT_EQ(j.at("when").at("phase").at(0).at("player").get<std::string>(), "opponent");
    EXPECT_EQ(j.at("when").at("phase").at(1).get<std::string>(), "fight");
    EXPECT_EQ(j.at("target").at("units").at("objective").get<std::string>(), "any");
    EXPECT_EQ(j.at("effects").at(0).at("for").get<std::string>(), "attacks");
    const Json& m = first_block(j).at("modify");
    EXPECT_EQ(m.at("value").get<std::string>(), "AP");
    EXPECT_EQ(m.at("worsen").get<int>(), 1);
    EXPECT_TRUE(m.at("attacks").at("against").get<bool>());
}

// ==== Astra Militarum: Armoured Infantry ====

TEST(AR_GrandStrategistArmouredInfantry, AfterDeploymentUpToTwoRegimentOrSquadronUnitsRedeploy) {
    const Json j = record_json("grand_strategist_armoured_infantry");
    const Json& e = j.at("effects").at(0);
    EXPECT_EQ(e.at("when").at("on").get<std::string>(), "deployed");
    EXPECT_TRUE(e.at("when").at("if").at("on_battlefield").get<bool>());
    const Json& r = first_block(j).at("redeploy");
    EXPECT_EQ(r.at("units").at("any_keywords"), Json::array({"REGIMENT", "SQUADRON"}));
    EXPECT_EQ(r.at("up_to").get<int>(), 2);
    EXPECT_TRUE(r.at("reserves").get<bool>());
    EXPECT_EQ(parsed("grand_strategist_armoured_infantry").effects.at(0).who, RecordWho::Army);
}

TEST(AR_OmnissianUnguents, ArmouredSkirmisherUnitsWithin3HaveFeelNoPain5) {
    const Json j = record_json("omnissian_unguents");
    const Json& aura = j.at("effects").at(0).at("when").at("aura");
    EXPECT_EQ(aura.at("range").get<int>(), 3);
    EXPECT_EQ(aura.at("units").at("side").get<std::string>(), "friendly");
    EXPECT_EQ(aura.at("units").at("keywords"), Json::array({"ARMOURED SKIRMISHER"}));
    EXPECT_EQ(first_block(j).at("grant").at("core_ability").get<std::string>(), "Feel No Pain 5+");
    EXPECT_EQ(parsed("omnissian_unguents").effects.size(), 1u);
}

// D-235: no datasheet has ARMOURED SKIRMISHER; the Armoured Infantry's Keywords rule (CN4) grants it, since M208 (D-238) by
// its record: the Scout Sentinels have it, the Kasrkin (no SQUADRON) don't until it is written on them.
TEST(AR_OmnissianUnguents, InPlayOnlyAnArmouredSkirmisherUnitWithin3HasFeelNoPain5) {
    const Json enginseer =
        bearing(am("tech_priest_enginseer", {{"Tech-Priest Enginseer", 1, {"Enginseer Axe", "Mechanicus pistol", "Servo-arm"}}}, 40.0f),
                "Omnissian Unguents (Aura)", "Tech-Priest Enginseer");
    GameState gs = am_battle("Armoured Infantry", {sentinels(), enginseer, kasrkin()}, {termagants()}, "Omnissian Unguents (Aura)");
    Unit& s = unit_with(gs, Side::A, "Scout Sentinel");
    Unit& e = unit_with(gs, Side::A, "Tech-Priest Enginseer");
    Unit& k = unit_with(gs, Side::A, "Kasrkin Trooper");
    ASSERT_EQ(e.models.front().enhancement, std::optional<std::string>("Omnissian Unguents (Aura)"));
    e.models.front().position = s.models.front().position;
    e.models.front().position.y -= 3.0f * MM_PER_INCH;
    EXPECT_EQ(unit_feel_no_pain(gs, s), std::optional<int>(5));
    e.models.front().position.x += 12.0f * MM_PER_INCH;
    EXPECT_FALSE(unit_feel_no_pain(gs, s).has_value());
    e.models.front().position = k.models.front().position;
    e.models.front().position.y -= 2.0f * MM_PER_INCH;
    EXPECT_FALSE(unit_feel_no_pain(gs, k).has_value());
    k.keywords.push_back("Armoured Skirmisher");
    EXPECT_EQ(unit_feel_no_pain(gs, k), std::optional<int>(5));
}

TEST(AR_BurstOfSpeed, AUnitThatMovedMakesANormalMoveOfUpToD6) {
    const RuleRecord r = parsed("burst_of_speed");
    ASSERT_TRUE(r.stratagem);
    EXPECT_EQ(r.stratagem->cp, 1);
    const Json j = record_json("burst_of_speed");
    EXPECT_EQ(j.at("when").at("on").get<std::string>(), "end_of_phase");
    EXPECT_EQ(j.at("when").at("phase").get<std::string>(), "movement");
    EXPECT_EQ(j.at("when").at("player").get<std::string>(), "self");
    const Json& none_of = j.at("target").at("units").at("none_of");
    EXPECT_EQ(none_of.at(0).at("this_turn"), Json::array({"remained_stationary"}));
    EXPECT_EQ(none_of.at(1).at("this_turn"), Json::array({"arrived"}));
    const Json& m = first_block(j).at("move");
    EXPECT_EQ(m.at("type").get<std::string>(), "normal");
    EXPECT_EQ(m.at("up_to").get<std::string>(), "D6");
}

TEST(AR_CombinedFire, TheHitEnemyLosesCoverAndArmouredSkirmisherAttacksAtItHavePlusTwoS) {
    const RuleRecord r = parsed("combined_fire");
    ASSERT_TRUE(r.stratagem);
    EXPECT_EQ(r.stratagem->cp, 1);
    EXPECT_TRUE(r.stratagem->target.trigger_unit);
    EXPECT_EQ(r.effects.at(0).who, RecordWho::Selected);
    const Json j = record_json("combined_fire");
    EXPECT_EQ(j.at("when").at("on").get<std::string>(), "has_shot");
    const Json& s = first_block(j).at("select");
    EXPECT_TRUE(s.at("units").at("hit").get<bool>());
    EXPECT_EQ(s.at("count").get<int>(), 1);
    const Json& d = j.at("effects").at(0).at("do");
    EXPECT_TRUE(d.at(1).contains("no_cover"));
    const Json& m = d.at(2).at("modify");
    EXPECT_EQ(m.at("value").get<std::string>(), "S");
    EXPECT_EQ(m.at("add").get<int>(), 2);
    EXPECT_TRUE(m.at("attacks").at("against").get<bool>());
    EXPECT_EQ(m.at("attacks").at("attacker").at("keywords"), Json::array({"ARMOURED SKIRMISHER"}));
}

TEST(AR_MobileFirebase, AnArmouredSkirmisherThatAdvancedOrFellBackCanShoot) {
    const RuleRecord r = parsed("mobile_firebase");
    ASSERT_TRUE(r.stratagem);
    EXPECT_EQ(r.stratagem->cp, 1);
    EXPECT_TRUE(r.stratagem->target.trigger_unit);
    const Json j = record_json("mobile_firebase");
    EXPECT_EQ(j.at("when").at("on").get<std::string>(), "ends_move");
    EXPECT_EQ(j.at("when").at("moves"), Json::array({"advance", "fall_back"}));
    EXPECT_EQ(j.at("effects").at(0).at("for").get<std::string>(), "turn");
    EXPECT_EQ(first_block(j).at("eligible").at("shoot"), Json::array({"advanced", "fell_back"}));
}

TEST(AR_OpeningSalvo, AUnitThatDisembarkedThisTurnAddsOneToWoundRolls) {
    const RuleRecord r = parsed("opening_salvo");
    ASSERT_TRUE(r.stratagem);
    EXPECT_EQ(r.stratagem->cp, 1);
    EXPECT_TRUE(r.stratagem->target.not_selected_to_shoot);
    const Json j = record_json("opening_salvo");
    EXPECT_EQ(j.at("when").at("on").get<std::string>(), "shoot_step");
    EXPECT_EQ(j.at("target").at("units").at("this_turn"), Json::array({"disembarked"}));
    const Json& m = first_block(j).at("modify");
    EXPECT_EQ(m.at("value").get<std::string>(), "wound");
    EXPECT_EQ(m.at("add").get<int>(), 1);
}

TEST(AR_OrderTheAdvance, UnitsWithin6OfTheOfficerCanReRollOneAdvanceDie) {
    const RuleRecord r = parsed("order_the_advance");
    ASSERT_TRUE(r.stratagem);
    EXPECT_EQ(r.stratagem->cp, 1);
    EXPECT_EQ(r.effects.at(0).who, RecordWho::Selected);
    const Json j = record_json("order_the_advance");
    EXPECT_EQ(j.at("when").at("on").get<std::string>(), "start_of_phase");
    EXPECT_EQ(j.at("when").at("phase").get<std::string>(), "movement");
    EXPECT_EQ(j.at("target").at("units").at("keywords"), Json::array({"ASTRA MILITARUM"}));
    // M207 (D-237): an OFFICER unit: by the keyword, or a Command Squad's model types (D-236 section 4).
    EXPECT_EQ(j.at("target").at("units").at("any_of").at(0).at("keywords"), Json::array({"OFFICER"}));
    EXPECT_EQ(j.at("target").at("units").at("any_of").size(), 6u);
    const Json& s = first_block(j).at("select");
    EXPECT_EQ(s.at("units").at("within_in").get<int>(), 6);
    EXPECT_EQ(s.at("count").get<std::string>(), "all");
    const Json& rr = j.at("effects").at(0).at("do").at(1).at("reroll");
    EXPECT_EQ(rr.at("roll").get<std::string>(), "advance");
    EXPECT_EQ(rr.at("dice").get<std::string>(), "one");
    EXPECT_EQ(rr.at("decision").get<std::string>(), "optional");
}

TEST(AR_SupportingOrdnance, HitRollsAgainstVisibleMonstersOrVehiclesCanBeReRolled) {
    const RuleRecord r = parsed("supporting_ordnance");
    ASSERT_TRUE(r.stratagem);
    EXPECT_EQ(r.stratagem->cp, 1);
    EXPECT_TRUE(r.stratagem->target.not_selected_to_shoot);
    const Json j = record_json("supporting_ordnance");
    EXPECT_EQ(j.at("when").at("on").get<std::string>(), "shoot_step");
    EXPECT_EQ(j.at("target").at("units").at("keywords"), Json::array({"ARMOURED SKIRMISHER"}));
    const Json& rr = first_block(j).at("reroll");
    EXPECT_EQ(rr.at("roll").get<std::string>(), "hit");
    EXPECT_EQ(rr.at("dice").get<std::string>(), "any");
    EXPECT_TRUE(rr.at("attacks").at("target").at("visible").get<bool>());
    EXPECT_EQ(rr.at("attacks").at("target").at("any_keywords"), Json::array({"MONSTER", "VEHICLE"}));
}

// ==== Astra Militarum: Bridgehead Strike ====

TEST(AR_PriorityDropBeacon, TheUnitCanArriveFromTheFirstBattleRound) {
    const Json j = record_json("priority_drop_beacon");
    EXPECT_EQ(j.at("effects").at(0).at("who").get<std::string>(), "unit");
    EXPECT_EQ(first_block(j).at("set_up").at("from_round").get<int>(), 1);
}

TEST(AR_FiringHot, HotShotWeaponsAtTargetsWithin12HavePlusOneSAndAp) {
    const RuleRecord r = parsed("firing_hot");
    ASSERT_TRUE(r.stratagem);
    EXPECT_EQ(r.stratagem->cp, 2);
    EXPECT_TRUE(r.stratagem->target.trigger_unit);
    const Json j = record_json("firing_hot");
    EXPECT_EQ(j.at("when").at("on").get<std::string>(), "selected_to_shoot");
    EXPECT_EQ(j.at("target").at("units").at("any_keywords"), Json::array({"MILITARUM TEMPESTUS", "KASRKIN"}));
    const Json& s = first_block(j).at("modify");
    EXPECT_EQ(s.at("value").get<std::string>(), "S");
    EXPECT_EQ(s.at("add").get<int>(), 1);
    EXPECT_EQ(s.at("attacks").at("target").at("within_in").get<int>(), 12);
    EXPECT_EQ(s.at("attacks").at("weapons").size(), 6u);
    EXPECT_EQ(s.at("attacks").at("weapons").at(1).get<std::string>(), "Hot-shot lasgun");
    const Json& ap = j.at("effects").at(0).at("do").at(1).at("modify");
    EXPECT_EQ(ap.at("value").get<std::string>(), "AP");
    EXPECT_EQ(ap.at("improve").get<int>(), 1);
    EXPECT_EQ(ap.at("attacks"), s.at("attacks"));
}

TEST(AR_OnMyPosition, EachEngagedEnemyUnitSuffersD6On2PlusAndTheTargetSuffers3D3) {
    const RuleRecord r = parsed("on_my_position");
    ASSERT_TRUE(r.stratagem);
    EXPECT_EQ(r.stratagem->cp, 1);
    const Json j = record_json("on_my_position");
    EXPECT_EQ(j.at("when").at("on").get<std::string>(), "end_of_phase");
    EXPECT_EQ(j.at("when").at("phase").get<std::string>(), "charge");
    EXPECT_EQ(j.at("when").at("player").get<std::string>(), "opponent");
    EXPECT_EQ(j.at("target").at("units").at("keywords"), Json::array({"REGIMENT"}));
    EXPECT_TRUE(j.at("target").at("units").at("near").at("engaged").get<bool>());
    const Json& roll = first_block(j).at("roll");
    EXPECT_TRUE(roll.at("units").at("engaged").get<bool>());
    EXPECT_EQ(roll.at("table").at(1).at("from").get<int>(), 2);
    EXPECT_EQ(roll.at("table").at(1).at("do").at(0).at("mortal_wounds").at("dice").get<std::string>(), "D6");
    EXPECT_TRUE(roll.at("table").at(0).at("do").empty());
    const Json& own = j.at("effects").at(0).at("do").at(1).at("mortal_wounds");
    EXPECT_EQ(own.at("dice").get<std::string>(), "3D3");
}
// ==== Astra Militarum: Combined Arms ====

TEST(AR_BornSoldiers, RegimentAttacksAtNonMonstersAndNonVehiclesHaveLethalHits) {
    const Json j = record_json("born_soldiers");
    EXPECT_EQ(j.at("effects").at(0).at("while").at("keywords").at(0).get<std::string>(), "REGIMENT");
    const Json& g = first_block(j).at("grant");
    EXPECT_EQ(g.at("weapon_ability").get<std::string>(), "Lethal Hits");
    EXPECT_EQ(g.at("attacks").at("type").get<std::string>(), "ranged");
    EXPECT_TRUE(g.at("attacks").at("target").at("visible").get<bool>());
    EXPECT_EQ(g.at("attacks").at("target").at("not_keywords"), Json::array({"MONSTER", "VEHICLE"}));
}

TEST(AR_BornSoldiers, SquadronAttacksAtMonstersOrVehiclesHaveLethalHits) {
    const Json j = record_json("born_soldiers");
    EXPECT_EQ(j.at("effects").at(1).at("while").at("keywords").at(0).get<std::string>(), "SQUADRON");
    const Json& g = first_block(j, 1).at("grant");
    EXPECT_EQ(g.at("weapon_ability").get<std::string>(), "Lethal Hits");
    EXPECT_TRUE(g.at("attacks").at("target").at("visible").get<bool>());
    EXPECT_EQ(g.at("attacks").at("target").at("any_keywords"), Json::array({"MONSTER", "VEHICLE"}));
    EXPECT_EQ(parsed("born_soldiers").effects.size(), 2u);
}

TEST(AR_DrillCommander, WhileLeadingAStationaryUnitRangedCriticalHitsOnFives) {
    const Json j = record_json("drill_commander");
    EXPECT_TRUE(j.at("effects").at(0).at("when").at("while").at("led").get<bool>());
    EXPECT_EQ(j.at("effects").at(0).at("while").at("this_turn").at(0).get<std::string>(), "remained_stationary");
    const Json& c = first_block(j).at("critical");
    EXPECT_EQ(c.at("roll").get<std::string>(), "hit");
    EXPECT_EQ(c.at("on").get<int>(), 5);
    EXPECT_EQ(c.at("attacks").at("type").get<std::string>(), "ranged");
    EXPECT_EQ(parsed("drill_commander").effects.at(0).who, RecordWho::Unit);
}

TEST(AR_Reinforcements, AJustDestroyedInfantryRegimentUnitReturnsInStrategicReservesOncePerBattle) {
    const RuleRecord r = parsed("reinforcements");
    ASSERT_TRUE(r.stratagem);
    EXPECT_EQ(r.stratagem->cp, 2);
    EXPECT_TRUE(r.stratagem->once_per_battle);
    EXPECT_TRUE(r.stratagem->target.trigger_unit);
    EXPECT_TRUE(r.stratagem->target.just_destroyed);
    const Json j = record_json("reinforcements");
    EXPECT_EQ(j.at("when").at("on").get<std::string>(), "destroyed");
    EXPECT_EQ(j.at("target").at("units").at("keywords"), Json::array({"INFANTRY", "REGIMENT"}));
    EXPECT_EQ(first_block(j).at("place_unit").at("copy").get<std::string>(), "trigger");
    EXPECT_TRUE(first_block(j).at("place_unit").at("reserves").get<bool>());
}

// ==== Astra Militarum: Designation Force ====

TEST(AR_LongRangeScout, TheUnitHasInfiltrators) {
    EXPECT_EQ(first_block(record_json("long_range_scout")).at("grant").at("core_ability").get<std::string>(),
              "Infiltrators");
    EXPECT_EQ(parsed("long_range_scout").effects.at(0).who, RecordWho::Unit);
}

TEST(AR_ReconStar, TheUnitCanMakeAnIngressMoveFromTheFirstBattleRound) {
    EXPECT_EQ(first_block(record_json("recon_star")).at("set_up").at("from_round").get<int>(), 1);
}

TEST(AR_CloseRangeDetection, VisibleEnemyUnitsWithin6HavePlusThreeDetectionRange) {
    const RuleRecord r = parsed("close_range_detection");
    ASSERT_TRUE(r.stratagem);
    EXPECT_EQ(r.stratagem->cp, 1);
    EXPECT_EQ(r.effects.at(0).who, RecordWho::Selected);
    EXPECT_EQ(r.effects.at(0).lifetime, RuleLifetime::Phase);
    const Json j = record_json("close_range_detection");
    EXPECT_EQ(j.at("when").at("on").get<std::string>(), "start_of_phase");
    EXPECT_EQ(j.at("target").at("units").at("any_of").at(0).at("keywords").at(0).get<std::string>(), "SCOUT SENTINELS");
    const Json& d = j.at("effects").at(0).at("do");
    EXPECT_EQ(d.at(0).at("select").at("units").at("side").get<std::string>(), "enemy");
    EXPECT_EQ(d.at(0).at("select").at("units").at("within_in").get<int>(), 6);
    EXPECT_TRUE(d.at(0).at("select").at("units").at("visible").get<bool>());
    EXPECT_EQ(d.at(0).at("select").at("count").get<std::string>(), "all");
    EXPECT_EQ(d.at(1).at("modify").at("value").get<std::string>(), "detection");
    EXPECT_EQ(d.at(1).at("modify").at("add").get<int>(), 3);
}

TEST(AR_TriggeredAlerts, AnUnengagedInfantryUnitWithin8MakesANormalMoveOfD3Plus3) {
    const RuleRecord r = parsed("triggered_alerts");
    ASSERT_TRUE(r.stratagem);
    EXPECT_EQ(r.stratagem->target.near_trigger_unit, 8);
    EXPECT_TRUE(r.stratagem->target.unengaged);
    const Json j = record_json("triggered_alerts");
    EXPECT_EQ(j.at("when").at("on").get<std::string>(), "ends_move");
    EXPECT_EQ(j.at("when").at("player").get<std::string>(), "opponent");
    EXPECT_EQ(j.at("target").at("units").at("keywords"), Json::array({"ASTRA MILITARUM", "INFANTRY"}));
    EXPECT_EQ(first_block(j).at("move").at("type").get<std::string>(), "normal");
    EXPECT_EQ(first_block(j).at("move").at("up_to").get<std::string>(), "D3+3");
}

// ==== Astra Militarum: Grizzled Company ====

TEST(AR_AdditionalArmour, AttacksAtTheTargetedUnitHaveTheirApWorsenedByOne) {
    const RuleRecord r = parsed("additional_armour");
    ASSERT_TRUE(r.stratagem);
    EXPECT_EQ(r.stratagem->cp, 1);
    EXPECT_TRUE(r.stratagem->target.targeted);
    EXPECT_EQ(r.effects.at(0).lifetime, RuleLifetime::Attacks);
    const Json j = record_json("additional_armour");
    EXPECT_EQ(j.at("when").at("on").get<std::string>(), "targets_selected");
    EXPECT_EQ(j.at("when").at("phase").get<std::string>(), "shooting");
    const Json& m = first_block(j).at("modify");
    EXPECT_EQ(m.at("value").get<std::string>(), "AP");
    EXPECT_EQ(m.at("worsen").get<int>(), 1);
    EXPECT_TRUE(m.at("attacks").at("against").get<bool>());
}

TEST(AR_VeteranSharpshooters, RangedWeaponsHaveIgnoresCoverUntilTheEndOfThePhase) {
    const RuleRecord r = parsed("veteran_sharpshooters");
    ASSERT_TRUE(r.stratagem);
    EXPECT_TRUE(r.stratagem->target.not_selected_to_shoot);
    EXPECT_EQ(r.effects.at(0).lifetime, RuleLifetime::Phase);
    const Json j = record_json("veteran_sharpshooters");
    const Json& g = first_block(j).at("grant");
    EXPECT_EQ(g.at("weapon_ability").get<std::string>(), "Ignores Cover");
    EXPECT_EQ(g.at("weapons").at("type").get<std::string>(), "ranged");
}

// ==== Astra Militarum: Hammer of the Emperor ====

TEST(AR_IronTread, ASquadronAdvancesSixInchesWithoutARoll) {
    const Json j = record_json("iron_tread");
    EXPECT_EQ(j.at("effects").at(0).at("while").at("keywords").at(0).get<std::string>(), "SQUADRON");
    EXPECT_EQ(first_block(j).at("advance").at("instead").get<int>(), 6);
}

TEST(AR_IndomitableSteed, TheBearerHasFeelNoPainSixPlus) {
    EXPECT_EQ(first_block(record_json("indomitable_steed")).at("grant").at("core_ability").get<std::string>(),
              "Feel No Pain 6+");
    EXPECT_EQ(parsed("indomitable_steed").effects.at(0).who, RecordWho::Models);
}

TEST(AR_RegimentalBanner, TheBearerHasPlusThreeOc) {
    const Json j = record_json("regimental_banner");
    const Json& m = first_block(j).at("modify");
    EXPECT_EQ(m.at("value").get<std::string>(), "OC");
    EXPECT_EQ(m.at("add").get<int>(), 3);
    EXPECT_EQ(parsed("regimental_banner").effects.at(0).who, RecordWho::Models);
}

TEST(AR_VeteranCrew, RangedHitRollsOfOneAreReRolledForTheBearersUnit) {
    const Json j = record_json("veteran_crew");
    const Json& r = first_block(j).at("reroll");
    EXPECT_EQ(r.at("roll").get<std::string>(), "hit");
    EXPECT_EQ(r.at("dice").get<std::string>(), "ones");
    EXPECT_EQ(r.at("attacks").at("type").get<std::string>(), "ranged");
    EXPECT_EQ(parsed("veteran_crew").effects.at(0).who, RecordWho::Unit);
}

TEST(AR_AblativePlating, AttacksAllocatedToTheTargetedVehicleHaveMinusOneDamageForThePhase) {
    const RuleRecord r = parsed("ablative_plating");
    ASSERT_TRUE(r.stratagem);
    EXPECT_EQ(r.stratagem->cp, 2);
    EXPECT_TRUE(r.stratagem->target.targeted);
    EXPECT_EQ(r.effects.at(0).lifetime, RuleLifetime::Phase);
    const Json j = record_json("ablative_plating");
    EXPECT_EQ(j.at("target").at("units").at("keywords"), Json::array({"ASTRA MILITARUM", "VEHICLE"}));
    const Json& m = first_block(j).at("modify");
    EXPECT_EQ(m.at("value").get<std::string>(), "D");
    EXPECT_EQ(m.at("subtract").get<int>(), 1);
    EXPECT_TRUE(m.at("attacks").at("against").get<bool>());
}

TEST(AR_BlazingAdvance, ASquadronThatAdvancedIsEligibleToShootThisTurn) {
    const RuleRecord r = parsed("blazing_advance");
    ASSERT_TRUE(r.stratagem);
    EXPECT_TRUE(r.stratagem->target.trigger_unit);
    EXPECT_EQ(r.effects.at(0).lifetime, RuleLifetime::Turn);
    const Json j = record_json("blazing_advance");
    EXPECT_EQ(j.at("when").at("moves").at(0).get<std::string>(), "advance");
    EXPECT_EQ(first_block(j).at("eligible").at("shoot").at(0).get<std::string>(), "advanced");
}

TEST(AR_TacticalWithdrawal, ASquadronThatFellBackIsEligibleToShootThisTurn) {
    const RuleRecord r = parsed("tactical_withdrawal");
    ASSERT_TRUE(r.stratagem);
    EXPECT_TRUE(r.stratagem->target.trigger_unit);
    EXPECT_EQ(r.effects.at(0).lifetime, RuleLifetime::Turn);
    const Json j = record_json("tactical_withdrawal");
    EXPECT_EQ(j.at("when").at("moves").at(0).get<std::string>(), "fall_back");
    EXPECT_EQ(first_block(j).at("eligible").at("shoot").at(0).get<std::string>(), "fell_back");
}

TEST(AR_CrashThrough, AVehicleMovesThroughTerrainOnNormalAdvanceAndChargeMoves) {
    const RuleRecord r = parsed("crash_through");
    ASSERT_TRUE(r.stratagem);
    EXPECT_EQ(r.effects.at(0).lifetime, RuleLifetime::Phase);
    const Json j = record_json("crash_through");
    EXPECT_EQ(j.at("when").at("phase"), Json::array({"movement", "charge"}));
    const Json& m = first_block(j).at("move_through");
    EXPECT_EQ(m.at("moves"), Json::array({"normal", "advance", "charge"}));
    EXPECT_EQ(m.at("terrain").get<std::string>(), "all");
}

TEST(AR_FinalHour, ABelowHalfStrengthSquadronGainsHazardousAndIgnoresHitModifiers) {
    const RuleRecord r = parsed("final_hour");
    ASSERT_TRUE(r.stratagem);
    EXPECT_EQ(r.effects.at(0).lifetime, RuleLifetime::BattleRound);
    const Json j = record_json("final_hour");
    EXPECT_EQ(j.at("when").at("on").get<std::string>(), "command_phase");
    EXPECT_EQ(j.at("target").at("units").at("strength").get<std::string>(), "below_half");
    EXPECT_EQ(j.at("target").at("units").at("not_keywords").at(0).get<std::string>(), "OFFICER");
    const Json& d = j.at("effects").at(0).at("do");
    EXPECT_EQ(d.at(0).at("grant").at("weapon_ability").get<std::string>(), "Hazardous");
    EXPECT_EQ(d.at(0).at("grant").at("attacks").at("without").at(0).get<std::string>(), "One Shot");
    EXPECT_EQ(d.at(1).at("ignore_modifiers").at("values"), Json::array({"BS", "hit"}));
    EXPECT_EQ(d.at(1).at("ignore_modifiers").at("attacks").at("type").get<std::string>(), "ranged");
}

TEST(AR_FuriousCannonade, AttacksAtUnitsWithin12HaveTheirApImprovedByOne) {
    const RuleRecord r = parsed("furious_cannonade");
    ASSERT_TRUE(r.stratagem);
    EXPECT_TRUE(r.stratagem->target.not_selected_to_shoot);
    EXPECT_EQ(r.effects.at(0).lifetime, RuleLifetime::Phase);
    const Json j = record_json("furious_cannonade");
    const Json& m = first_block(j).at("modify");
    EXPECT_EQ(m.at("value").get<std::string>(), "AP");
    EXPECT_EQ(m.at("improve").get<int>(), 1);
    EXPECT_EQ(m.at("attacks").at("target").at("within_in").get<int>(), 12);
}
// ==== Astra Militarum: Mechanised Assault ====

TEST(AR_ArmouredFist, RangedAttacksOfModelsThatDisembarkedThisTurnHavePlusOneToWound) {
    const Json m = first_block(record_json("armoured_fist")).at("modify");
    EXPECT_EQ(m.at("value").get<std::string>(), "wound");
    EXPECT_EQ(m.at("add").get<int>(), 1);
    EXPECT_EQ(m.at("attacks").at("type").get<std::string>(), "ranged");
    const Json a = m.at("attacks").at("attacker");
    EXPECT_EQ(a.at("keywords"), Json::array({"ASTRA MILITARUM"}));
    EXPECT_EQ(a.at("this_turn"), Json::array({"disembarked"}));
    const RuleRecord r = parsed("armoured_fist");
    EXPECT_FALSE(r.stratagem.has_value());
    ASSERT_EQ(r.effects.size(), 1u);
    EXPECT_EQ(r.effects.at(0).who, RecordWho::Unit);
}

TEST(AR_SacredUnguents, ATransportWithin3OfTheBearerCanReRollItsHitRollsThisPhase) {
    const Json j = record_json("sacred_unguents");
    const Json& e = j.at("effects").at(0);
    EXPECT_EQ(e.at("when").at("on").get<std::string>(), "start_of_phase");
    EXPECT_EQ(e.at("when").at("phase").get<std::string>(), "shooting");
    EXPECT_EQ(e.at("when").at("player").get<std::string>(), "self");
    EXPECT_EQ(e.at("who").get<std::string>(), "selected");
    EXPECT_EQ(e.at("for").get<std::string>(), "phase");
    const Json s = first_block(j).at("select");
    EXPECT_EQ(s.at("units").at("keywords"), Json::array({"TRANSPORT"}));
    EXPECT_EQ(s.at("units").at("not_keywords"), Json::array({"AIRCRAFT", "TITANIC"}));
    EXPECT_EQ(s.at("units").at("within_in").get<int>(), 3);
    EXPECT_EQ(s.at("count").get<int>(), 1);
    const Json rr = e.at("do").at(1).at("reroll");
    EXPECT_EQ(rr.at("roll").get<std::string>(), "hit");
    EXPECT_EQ(rr.at("dice").get<std::string>(), "any");
    EXPECT_EQ(rr.at("decision").get<std::string>(), "optional");
    EXPECT_EQ(parsed("sacred_unguents").effects.at(0).who, RecordWho::Selected);
}

TEST(AR_ClearAndSecure, ADisembarkedUnitReRollsHitsAndWoundsAgainstUnitsOnObjectives) {
    const Json j = record_json("clear_and_secure");
    EXPECT_EQ(j.at("cp").get<int>(), 1);
    EXPECT_EQ(j.at("when").at("on").get<std::string>(), "shoot_step");
    EXPECT_EQ(j.at("target").at("units").at("keywords"), Json::array({"ASTRA MILITARUM"}));
    EXPECT_EQ(j.at("target").at("units").at("this_turn"), Json::array({"disembarked"}));
    EXPECT_TRUE(j.at("target").at("not_selected_to_shoot").get<bool>());
    const Json d = j.at("effects").at(0).at("do");
    ASSERT_EQ(d.size(), 2u);
    EXPECT_EQ(d.at(0).at("reroll").at("roll").get<std::string>(), "hit");
    EXPECT_EQ(d.at(1).at("reroll").at("roll").get<std::string>(), "wound");
    for (const Json& b : d) {
        EXPECT_TRUE(b.at("reroll").at("attacks").at("target").at("within_objective_range").get<bool>());
        EXPECT_EQ(b.at("reroll").at("decision").get<std::string>(), "optional");
    }
    const RuleRecord r = parsed("clear_and_secure");
    ASSERT_TRUE(r.stratagem.has_value());
    EXPECT_EQ(r.stratagem->cp, 1);
    EXPECT_TRUE(r.stratagem->target.not_selected_to_shoot);
}

TEST(AR_RapidDispersal, AnInfantryUnitThatDisembarkedMakesANormalMoveOfUpToD6) {
    const Json j = record_json("rapid_dispersal");
    EXPECT_EQ(j.at("cp").get<int>(), 1);
    EXPECT_EQ(j.at("when").at("on").get<std::string>(), "end_of_phase");
    EXPECT_EQ(j.at("when").at("phase").get<std::string>(), "movement");
    EXPECT_EQ(j.at("when").at("player").get<std::string>(), "self");
    EXPECT_EQ(j.at("target").at("units").at("keywords"), Json::array({"ASTRA MILITARUM", "INFANTRY"}));
    EXPECT_EQ(j.at("target").at("units").at("this_turn"), Json::array({"disembarked"}));
    const Json m = first_block(j).at("move");
    EXPECT_EQ(m.at("type").get<std::string>(), "normal");
    EXPECT_EQ(m.at("up_to").get<std::string>(), "D6");
    EXPECT_TRUE(parsed("rapid_dispersal").stratagem.has_value());
}

TEST(AR_SwiftInterception, AnUnengagedTransportWithin8OfTheMovedEnemyMovesUpTo6) {
    const Json j = record_json("swift_interception");
    EXPECT_EQ(j.at("cp").get<int>(), 1);
    EXPECT_EQ(j.at("when").at("on").get<std::string>(), "ends_move");
    EXPECT_EQ(j.at("when").at("player").get<std::string>(), "opponent");
    EXPECT_EQ(j.at("when").at("moves"), Json::array({"normal", "advance", "fall_back"}));
    EXPECT_EQ(j.at("target").at("units").at("keywords"), Json::array({"TRANSPORT"}));
    EXPECT_EQ(j.at("target").at("units").at("not_keywords"), Json::array({"AIRCRAFT", "TITANIC"}));
    EXPECT_EQ(first_block(j).at("move").at("up_to").get<int>(), 6);
    const RuleRecord r = parsed("swift_interception");
    ASSERT_TRUE(r.stratagem.has_value());
    EXPECT_EQ(r.stratagem->target.near_trigger_unit, 8);
    EXPECT_TRUE(r.stratagem->target.unengaged);
}

// ==== Astra Militarum: Recon Element ====

TEST(AR_MastersOfCamouflage, AstraMilitarumUnitsButTitanicOnesHaveStealth) {
    const Json j = record_json("masters_of_camouflage");
    const Json& e = j.at("effects").at(0);
    EXPECT_EQ(e.at("who").get<std::string>(), "unit");
    EXPECT_EQ(e.at("while").at("keywords"), Json::array({"ASTRA MILITARUM"}));
    EXPECT_EQ(e.at("while").at("not_keywords"), Json::array({"TITANIC"}));
    EXPECT_EQ(first_block(j).at("grant").at("core_ability").get<std::string>(), "Stealth");
    EXPECT_FALSE(parsed("masters_of_camouflage").stratagem.has_value());
}

TEST(AR_ScareGasGrenades, OncePerBattleAnEnemyUnitWithin8OfTheBearersUnitTakesABattleShockTest) {
    const Json j = record_json("scare_gas_grenades");
    const Json& e = j.at("effects").at(0);
    EXPECT_EQ(e.at("when").at("on").get<std::string>(), "start_of_phase");
    EXPECT_EQ(e.at("when").at("phase").size(), 5u);
    EXPECT_EQ(e.at("when").at("player").get<std::string>(), "any");
    EXPECT_EQ(e.at("decision").get<std::string>(), "optional");
    const Json s = first_block(j).at("select");
    EXPECT_EQ(s.at("units").at("side").get<std::string>(), "enemy");
    EXPECT_EQ(s.at("units").at("not_keywords"), Json::array({"MONSTER", "VEHICLE"}));
    EXPECT_EQ(s.at("units").at("within_in").get<int>(), 8);
    EXPECT_EQ(s.at("from").get<std::string>(), "unit");
    const Json t = e.at("do").at(1).at("test");
    EXPECT_EQ(t.at("kind").get<std::string>(), "battle_shock");
    EXPECT_EQ(t.at("units").get<std::string>(), "selected");
    const RuleRecord r = parsed("scare_gas_grenades");
    EXPECT_EQ(r.effects.at(0).limit, RuleLimit::OncePerBattle);
    EXPECT_TRUE(r.effects.at(0).optional);
}

TEST(AR_SurvivalGear, TheBearerHasScouts6) {
    const Json j = record_json("survival_gear");
    EXPECT_EQ(j.at("effects").at(0).at("who").get<std::string>(), "bearer");
    EXPECT_EQ(first_block(j).at("grant").at("core_ability").get<std::string>(), "Scouts 6\"");
    EXPECT_EQ(parsed("survival_gear").effects.at(0).who, RecordWho::Models);
}

TEST(AR_CrackShots, APlatoonUnitsRangedWeaponsHavePrecisionThisPhase) {
    const Json j = record_json("crack_shots");
    EXPECT_EQ(j.at("cp").get<int>(), 1);
    EXPECT_EQ(j.at("when").at("on").get<std::string>(), "shoot_step");
    EXPECT_EQ(j.at("target").at("units").at("keywords"), Json::array({"PLATOON"}));
    EXPECT_TRUE(j.at("target").at("not_selected_to_shoot").get<bool>());
    EXPECT_EQ(j.at("effects").at(0).at("for").get<std::string>(), "phase");
    const Json g = first_block(j).at("grant");
    EXPECT_EQ(g.at("weapon_ability").get<std::string>(), "Precision");
    EXPECT_EQ(g.at("weapons").at("type").get<std::string>(), "ranged");
    EXPECT_TRUE(parsed("crack_shots").stratagem->target.not_selected_to_shoot);
}

TEST(AR_DrawThemOut, AnUnengagedPlatoonUnitWithin8OfTheMovedEnemyMovesUpTo6) {
    const Json j = record_json("draw_them_out");
    EXPECT_EQ(j.at("cp").get<int>(), 1);
    EXPECT_EQ(j.at("when").at("on").get<std::string>(), "ends_move");
    EXPECT_EQ(j.at("when").at("player").get<std::string>(), "opponent");
    EXPECT_EQ(j.at("when").at("moves"), Json::array({"normal", "advance", "fall_back"}));
    EXPECT_EQ(j.at("target").at("units").at("keywords"), Json::array({"PLATOON"}));
    EXPECT_EQ(first_block(j).at("move").at("type").get<std::string>(), "normal");
    EXPECT_EQ(first_block(j).at("move").at("up_to").get<int>(), 6);
    const RuleRecord r = parsed("draw_them_out");
    ASSERT_TRUE(r.stratagem.has_value());
    EXPECT_EQ(r.stratagem->target.near_trigger_unit, 8);
    EXPECT_TRUE(r.stratagem->target.unengaged);
}

TEST(AR_ScrambleField, ReinforcementsCannotBeSetUpWithin12OfTheInfantryUnit) {
    const Json j = record_json("scramble_field");
    EXPECT_EQ(j.at("cp").get<int>(), 1);
    EXPECT_EQ(j.at("when").at("on").get<std::string>(), "reinforcements_step");
    EXPECT_EQ(j.at("when").at("player").get<std::string>(), "opponent");
    EXPECT_EQ(j.at("target").at("units").at("keywords"), Json::array({"ASTRA MILITARUM", "INFANTRY"}));
    EXPECT_EQ(j.at("effects").at(0).at("for").get<std::string>(), "phase");
    EXPECT_EQ(first_block(j).at("deny_set_up").at("within_in").get<int>(), 12);
    EXPECT_TRUE(parsed("scramble_field").stratagem.has_value());
}

TEST(AR_TanglefootGrenades, AVisibleEnemyWithin12HasMinusOneToChargeRolls) {
    const Json j = record_json("tanglefoot_grenades");
    EXPECT_EQ(j.at("cp").get<int>(), 1);
    EXPECT_EQ(j.at("when").at("on").get<std::string>(), "start_of_phase");
    EXPECT_EQ(j.at("when").at("phase").get<std::string>(), "charge");
    EXPECT_EQ(j.at("when").at("player").get<std::string>(), "opponent");
    EXPECT_EQ(j.at("target").at("units").at("keywords"), Json::array({"ASTRA MILITARUM", "GRENADES"}));
    const Json d = j.at("effects").at(0).at("do");
    EXPECT_EQ(d.at(0).at("select").at("units").at("within_in").get<int>(), 12);
    EXPECT_TRUE(d.at(0).at("select").at("units").at("visible").get<bool>());
    EXPECT_EQ(d.at(1).at("modify").at("value").get<std::string>(), "charge");
    EXPECT_EQ(d.at(1).at("modify").at("subtract").get<int>(), 1);
    EXPECT_EQ(parsed("tanglefoot_grenades").effects.at(0).who, RecordWho::Selected);
}
// ==== Astra Militarum: Siege Regiment and Steel Hammer (group g4) ====

TEST(AR_Stealth, TheSiegeRegimentsRestatementIsTheCoreDefinition) {
    const Json j = record_json("stealth");
    EXPECT_EQ(j.at("source").at("kind").get<std::string>(), "detachment_rule");
    EXPECT_EQ(j.at("source").at("id").get<std::string>(), "bec5-4288-34a6-ccfa");
    EXPECT_EQ(first_block(j).at("hand_written").get<std::string>(), "core_definition");
    EXPECT_EQ(parsed("stealth").hash, "fnv1a64:248b1d31a3e5cc13");
}

TEST(AR_EagerAdvance, WhileLeadingARegimentUnitThatUnitHasScouts6) {
    const Json j = record_json("eager_advance");
    const Json& e = j.at("effects").at(0);
    EXPECT_TRUE(e.at("when").at("while").at("led").get<bool>());
    EXPECT_EQ(e.at("who").get<std::string>(), "unit");
    EXPECT_EQ(e.at("while").at("keywords").at(0).get<std::string>(), "REGIMENT");
    EXPECT_EQ(first_block(j).at("grant").at("core_ability").get<std::string>(), "Scouts 6\"");
    const RuleRecord r = parsed("eager_advance");
    ASSERT_EQ(r.effects.size(), 1u);
    EXPECT_EQ(r.effects[0].when, RecordWhen::Led);
    EXPECT_TRUE(r.effects[0].while_unit.has_value());
}

TEST(AR_FlashGrenades, EnemyUnitsCannotFireOverwatchAtTheBearersUnit) {
    const Json j = record_json("flash_grenades");
    EXPECT_EQ(j.at("effects").at(0).at("who").get<std::string>(), "unit");
    EXPECT_TRUE(first_block(j).at("overwatch").at("forbidden").get<bool>());
    EXPECT_EQ(parsed("flash_grenades").key.id, "5533-55b8-e634-b527");
}

TEST(AR_LegacySidearm, TheBearersPistolsHavePlusTwoA) {
    const Json j = record_json("legacy_sidearm");
    EXPECT_EQ(j.at("effects").at(0).at("who").get<std::string>(), "bearer");
    const Json& m = first_block(j).at("modify");
    EXPECT_EQ(m.at("value").get<std::string>(), "A");
    EXPECT_EQ(m.at("add").get<int>(), 2);
    EXPECT_EQ(m.at("attacks").at("ability").get<std::string>(), "Pistol");
    EXPECT_EQ(parsed("legacy_sidearm").effects.size(), 1u);
}

TEST(AR_AssaultHatches, AUnitDisembarkingAfterANormalMoveCanStillCharge) {
    const Json j = record_json("assault_hatches");
    EXPECT_EQ(j.at("effects").at(0).at("who").get<std::string>(), "unit");
    EXPECT_EQ(first_block(j).at("eligible").at("charge").at(0).get<std::string>(), "rapid_disembark");
    EXPECT_EQ(parsed("assault_hatches").key.id, "e714-c3e9-5f0e-7d37");
}

TEST(AR_TitanKiller, TheBearersRangedAttacksCanReRollTheDamageRoll) {
    const Json j = record_json("titan_killer");
    const Json& e = j.at("effects").at(0);
    EXPECT_EQ(e.at("who").get<std::string>(), "bearer");
    EXPECT_EQ(e.at("decision").get<std::string>(), "optional");
    const Json& r = first_block(j).at("reroll");
    EXPECT_EQ(r.at("roll").get<std::string>(), "damage");
    EXPECT_EQ(r.at("dice").get<std::string>(), "one");
    EXPECT_EQ(r.at("attacks").at("type").get<std::string>(), "ranged");
}

TEST(AR_FlareBurst, ACharacterUnitReRollsHitsAtVisibleEnemiesWithin12) {
    const Json j = record_json("flare_burst");
    EXPECT_EQ(j.at("when").at("on").get<std::string>(), "shoot_step");
    EXPECT_EQ(j.at("target").at("units").at("keywords").at(1).get<std::string>(), "CHARACTER");
    const Json& r = first_block(j).at("reroll");
    EXPECT_EQ(r.at("roll").get<std::string>(), "hit");
    EXPECT_EQ(r.at("dice").get<std::string>(), "any");
    EXPECT_TRUE(r.at("attacks").at("target").at("visible").get<bool>());
    EXPECT_EQ(r.at("attacks").at("target").at("within_in").get<int>(), 12);
    const RuleRecord p = parsed("flare_burst");
    ASSERT_TRUE(p.stratagem);
    EXPECT_EQ(p.stratagem->cp, 1);
    EXPECT_TRUE(p.stratagem->target.not_selected_to_shoot);
}

TEST(AR_TrenchFighters, ATargetedInfantryUnitsModelsFightOnDeathRegimentModelsAddingTwo) {
    const Json j = record_json("trench_fighters");
    EXPECT_EQ(j.at("when").at("on").get<std::string>(), "targets_selected");
    EXPECT_EQ(j.at("when").at("phase").get<std::string>(), "fight");
    EXPECT_TRUE(j.at("target").at("targeted").get<bool>());
    EXPECT_EQ(j.at("target").at("units").at("keywords").at(1).get<std::string>(), "INFANTRY");
    // A REGIMENT model's D6 adds 2; any other model's (a leader's in an attached unit) does not.
    const Json& effects = j.at("effects");
    ASSERT_EQ(effects.size(), 2u);
    EXPECT_EQ(effects.at(0).at("models").at("keywords").at(0).get<std::string>(), "REGIMENT");
    const Json& regiment = first_block(j, 0).at("fight_on_death");
    EXPECT_EQ(regiment.at("on").get<int>(), 4);
    EXPECT_EQ(regiment.at("modifiers").at(0).at("add").get<int>(), 2);
    EXPECT_EQ(effects.at(1).at("models").at("not_keywords").at(0).get<std::string>(), "REGIMENT");
    const Json& other = first_block(j, 1).at("fight_on_death");
    EXPECT_EQ(other.at("on").get<int>(), 4);
    EXPECT_FALSE(other.contains("modifiers"));
    const RuleRecord p = parsed("trench_fighters");
    ASSERT_TRUE(p.stratagem);
    EXPECT_EQ(p.stratagem->cp, 1);
    EXPECT_TRUE(p.stratagem->target.targeted);
}

TEST(AR_AccuracyUnderPressure, AUnitNotYetShotReRollsItsHitRollsFor2Cp) {
    const Json j = record_json("accuracy_under_pressure");
    EXPECT_EQ(j.at("when").at("on").get<std::string>(), "shoot_step");
    EXPECT_EQ(j.at("effects").at(0).at("for").get<std::string>(), "phase");
    const Json& r = first_block(j).at("reroll");
    EXPECT_EQ(r.at("roll").get<std::string>(), "hit");
    EXPECT_EQ(r.at("dice").get<std::string>(), "any");
    EXPECT_FALSE(r.contains("attacks"));
    const RuleRecord p = parsed("accuracy_under_pressure");
    ASSERT_TRUE(p.stratagem);
    EXPECT_EQ(p.stratagem->cp, 2);
    EXPECT_TRUE(p.stratagem->target.not_selected_to_shoot);
}

TEST(AR_AdamantineBehemoth, AVehicleMovesThroughTerrainInItsNormalAdvanceAndChargeMoves) {
    const Json j = record_json("adamantine_behemoth");
    EXPECT_EQ(j.at("when").at("on").get<std::string>(), "start_of_phase");
    EXPECT_EQ(j.at("when").at("phase").at(1).get<std::string>(), "charge");
    EXPECT_EQ(j.at("target").at("units").at("keywords").at(1).get<std::string>(), "VEHICLE");
    const Json& m = first_block(j).at("move_through");
    EXPECT_EQ(m.at("terrain").get<std::string>(), "all");
    ASSERT_EQ(m.at("moves").size(), 3u);
    EXPECT_EQ(m.at("moves").at(2).get<std::string>(), "charge");
    EXPECT_FALSE(m.contains("models"));
    EXPECT_EQ(parsed("adamantine_behemoth").stratagem->cp, 1);
}

TEST(AR_ShatteringSalvo, AnEnemyUnitHitByATitanicUnitLosesCoverForThePhase) {
    const Json j = record_json("shattering_salvo");
    EXPECT_EQ(j.at("when").at("on").get<std::string>(), "has_shot");
    EXPECT_EQ(j.at("when").at("units").at("keywords").at(1).get<std::string>(), "TITANIC");
    const Json& e = j.at("effects").at(0);
    EXPECT_EQ(e.at("who").get<std::string>(), "selected");
    EXPECT_EQ(e.at("for").get<std::string>(), "phase");
    EXPECT_TRUE(first_block(j).at("select").at("units").at("hit").get<bool>());
    EXPECT_TRUE(e.at("do").at(1).contains("no_cover"));
    const RuleRecord p = parsed("shattering_salvo");
    ASSERT_TRUE(p.stratagem);
    EXPECT_TRUE(p.stratagem->target.trigger_unit);
}

TEST(AR_WitheringFirepower, AnEnemyUnitHitByAVehicleTakesABattleShockTestAtMinusOne) {
    const Json j = record_json("withering_firepower");
    EXPECT_EQ(j.at("when").at("on").get<std::string>(), "has_shot");
    EXPECT_EQ(j.at("when").at("units").at("keywords").at(1).get<std::string>(), "VEHICLE");
    EXPECT_TRUE(first_block(j).at("select").at("units").at("hit").get<bool>());
    const Json& t = j.at("effects").at(0).at("do").at(1).at("test");
    EXPECT_EQ(t.at("kind").get<std::string>(), "battle_shock");
    EXPECT_EQ(t.at("units").get<std::string>(), "selected");
    EXPECT_EQ(t.at("modifiers").at(0).at("subtract").get<int>(), 1);
    const RuleRecord p = parsed("withering_firepower");
    ASSERT_TRUE(p.stratagem);
    EXPECT_EQ(p.stratagem->cp, 1);
    EXPECT_TRUE(p.stratagem->target.trigger_unit);
}
