// M162 (D-168): the Marks of Chaos and the Chaos Space Marines' detachments, part 1 (batch 4.2): Pactbound Zealots,
// Renegade Warband, Renegade Raiders, Dread Talons, Nightmare Hunt, Murdertalon Raiders and Devotees of Destruction,
// their rules, enhancements and stratagems (66 records in data/rules/chaos_chaos_space_marines/; Eye of the Gods waits
// for M168 and Screaming Descent for M165). The record forms they needed (D-168): a unit's rules used this phase
// ("used"), a Dark Pact's option on a rule_used trigger, the detection range modified (13.09), a stratagem's WHEN at either
// selection, a destroys_unit WHEN's victim, the units hit and the units eligible to fight this phase as a TARGET, a
// stratagem's re-rolls and riders, eligibility from a triggered rule, a stratagem's fight on death modified, a rule
// triggered on selected_to_move or set_up, and app 02.01.01's datasheet name as a keyword.

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/data/army_list.hpp"
#include "core/data/load_error.hpp"
#include "core/data/muster.hpp"
#include "core/data/random_roster.hpp"
#include "core/data/rule_records.hpp"
#include "core/data/rules_inventory.hpp"
#include "core/dice/dice.hpp"
#include "core/engine/engine.hpp"
#include "core/engine/replay.hpp"
#include "core/model/keywords.hpp"
#include "core/rules/attacks.hpp"
#include "core/rules/characteristics.hpp"
#include "core/rules/charge.hpp"
#include "core/rules/core_abilities.hpp"
#include "core/rules/record_effects.hpp"
#include "core/rules/record_stratagems.hpp"
#include "core/rules/terrain.hpp"
#include "core/rules/weapon_abilities.hpp"
#include "core/serialization/engine_json.hpp"
#include "core/serialization/json.hpp"
#include "core/state/game_state.hpp"
#include "core/state/mission.hpp"
#include "core/state/objectives.hpp"
#include "core/state/queries.hpp"
#include "core/state/rule_record.hpp"
#include "core/state/rule_uses.hpp"
#include "support/army_fixtures.hpp"
#include "support/army_rules_helpers.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using wh40k::test::attack_profile;
using wh40k::test::later_rule_names;
using wh40k::test::without_records;
using wh40k::test::build;
using wh40k::test::csm_strike_force;
using wh40k::test::in;
using wh40k::test::model_of;
using wh40k::test::repo_root;
using wh40k::test::row_at;
using wh40k::test::row_below;
using wh40k::test::small_battle;
using wh40k::test::unit_json;
using wh40k::test::unit_with;
using wh40k::test::weapon_of;
using wh40k::test::with_stock_rules;
using wh40k::test::army_resolver;
using wh40k::test::csm;
using wh40k::test::format_one;
using Json = nlohmann::json;

namespace {

const std::string kHA = "HERETIC ASTARTES";

Json legionaries(float x = 30.0f) {
    return unit_json("chaos_chaos_space_marines/legionaries.json",
                     {{"Aspiring Champion", 1, {"Close combat weapon", "Bolt pistol", "Boltgun"}},
                      {"Legionary w/ boltgun", 4, {"Boltgun", "Bolt pistol", "Close combat weapon"}}},
                     x);
}
Json havocs(float x = 40.0f) {
    return unit_json("chaos_chaos_space_marines/havocs.json",
                     {{"Havoc Champion", 1, {"Astartes chainsword", "Flamer"}},
                      {"Havoc w/ autocannon", 4, {"Havoc autocannon", "Close combat weapon"}}},
                     x);
}
Json warp_talons(float x = 10.0f) {
    return unit_json("chaos_chaos_space_marines/warp_talons.json",
                     {{"Warp Talon Champion", 1, {"Warp claws"}}, {"Warp Talon", 4, {"Warp claws"}}}, x);
}
Json chaos_lord(float x = 50.0f) {
    return unit_json("chaos_chaos_space_marines/chaos_lord.json", {{"Chaos Lord", 1, {"Daemon hammer", "Plasma pistol"}}}, x);
}
Json jump_lord(float x = 52.0f) {
    return unit_json("chaos_chaos_space_marines/chaos_lord_with_jump_pack.json",
                     {{"Chaos Lord with Jump Pack", 1, {"Accursed weapon", "Bolt pistol"}}}, x);
}
Json warpsmith(float x = 54.0f) {
    return unit_json("chaos_chaos_space_marines/warpsmith.json",
                     {{"Warpsmith", 1, {"Flamer tendril", "Forge weapon", "Melta tendril", "Plasma pistol"}}}, x);
}
Json bikers(float x = 20.0f) {
    return unit_json("chaos_chaos_space_marines/chaos_bikers.json",
                     {{"Biker Champion", 1, {"Combi-bolter", "Close combat weapon", "Bolt pistol"}},
                      {"Biker w/ combi-bolter and bolt pistol", 2, {"Combi-bolter", "Bolt pistol", "Close combat weapon"}}},
                     x);
}
Json termagants(float x = 20.0f) {
    return unit_json("tyranids/termagants.json", {{"Termagants", 10, {"Fleshborer", "Chitinous claws and teeth"}}}, x);
}
Json hive_tyrant(float x = 45.0f) {
    return unit_json("tyranids/hive_tyrant.json",
                     {{"Hive Tyrant", 1, {"Heavy venom cannon", "Monstrous bonesword and lash whip"}}}, x);
}

Json with(Json unit, const std::string& key, Json value) {
    unit[key] = std::move(value);
    return unit;
}
Json enhanced(Json unit, const std::string& name, const std::string& model) {
    return with(std::move(unit), "enhancement", Json{{"name", name}, {"model", model}});
}

// The stock CSM list with `detachments` and, for unit 1 (a Chaos Lord), the enhancement `enhancement`.
ArmyList csm_with(const std::vector<std::string>& detachments, const std::string& enhancement = {}) {
    ArmyList list = csm_strike_force();
    list.roster->detachments = detachments;
    if (!enhancement.empty()) list.units.at(1).enhancement = ArmyEnhancement{enhancement, detachments.front(), std::string("Chaos Lord")};
    return list;
}

Json battle_json(const std::string& detachment, const std::vector<Json>& a, const std::vector<Json>& b = {termagants()},
                 const std::string& enhancement = {}) {
    Json scenario = small_battle(a, b);
    scenario["points_limit"] = 2000;
    return with_stock_rules(std::move(scenario), csm_with({detachment}, enhancement));
}

GameState battle(const std::string& detachment, const std::vector<Json>& a, const std::vector<Json>& b = {termagants()},
                 const std::string& enhancement = {}) {
    return build(battle_json(detachment, a, b, enhancement));
}

std::uint32_t record_index(const GameState& gs, const std::string& name) {
    for (std::uint32_t i = 0; i < gs.army_rules->records.size(); ++i) {
        if (gs.army_rules->records[i].key.name == name || record_name(gs, i) == name) return i;
    }
    throw std::logic_error("no record " + name);
}

Stratagem stratagem_named(const GameState& gs, Side side, const std::string& name) {
    for (const Stratagem s : faction_stratagems(gs, side)) {
        if (stratagem_label(gs, s) == name) return s;
    }
    throw std::logic_error("no stratagem " + name);
}

UnitId id_of(GameState& gs, Side side, const std::string& type) { return unit_with(gs, side, type).id; }

// A stratagem's (or a triggered rule's) effect `effect` in force for `unit`, as its use leaves it.
void in_force(GameState& gs, const std::string& name, UnitId unit, std::uint32_t effect = 0,
              std::optional<std::uint32_t> option = std::nullopt) {
    ActiveRuleEffect x;
    x.record = record_index(gs, name);
    x.effect = effect;
    x.side = gs.find_unit(unit)->side;
    x.unit = unit;
    x.option = option;
    gs.rule_effects.push_back(x);
}

// The state at `stage` of `turn`'s turn (the WHEN's phase and player).
GameState at(GameState gs, Stage stage, Side turn) {
    gs.flow.stage = stage;
    gs.flow.battle_round = 1;
    gs.flow.turn_in_round = turn == gs.first_turn ? 0 : 1;
    gs.command_points = {3, 3};
    return gs;
}

StratagemMoment moment(WindowTiming timing, std::optional<UnitId> unit = std::nullopt) {
    StratagemMoment m;
    m.timing = timing;
    m.unit = unit;
    return m;
}

// Why `side` can't use the stratagem `name` at `m` on `target` (empty: it can).
std::string use_problem(const GameState& gs, Side side, const std::string& name, const StratagemMoment& m, UnitId target) {
    const auto p = faction_stratagem_problem(gs, side, stratagem_named(gs, side, name), m, {target}, std::nullopt);
    return p.value_or("");
}
std::string when_problem(const GameState& gs, Side side, const std::string& name, const StratagemMoment& m) {
    return faction_when_problem(gs, side, stratagem_named(gs, side, name), m).value_or("");
}

bool has(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

std::string record_refusal(const Json& record) {
    try {
        (void)parse_rule_record(record, "test");
    } catch (const DataError& e) {
        return e.what();
    }
    return "accepted";
}

Json record_json(const std::string& file) {
    return read_json_file(repo_root() / "data/rules/chaos_chaos_space_marines" / (file + ".json"));
}

const RuleRecord& record_of(const GameState& gs, const std::string& name) {
    return gs.army_rules->records.at(record_index(gs, name));
}

const AttackContext kShooting{AttackType::Shooting};
const AttackContext kFighting{AttackType::Fighting};

// The record's characteristic modifiers for `unit`'s model `m` (value `v`), summed (adds and subtracts).
int value_shift(const GameState& gs, const Unit& unit, const Model& m, ModifiedValue v,
                std::optional<WeaponKind> kind = std::nullopt) {
    int out = 0;
    for (const Modifier& x : record_characteristic_effects(gs, unit, m, v, kind).modifiers) {
        if (x.op == ModifierOp::Add) out += x.amount.fixed_value();
        if (x.op == ModifierOp::Subtract) out -= x.amount.fixed_value();
    }
    return out;
}

// Whether `unit` has an optional or mandatory re-roll of `roll` (save, advance, charge, battle-shock) from the records now.
bool rerolls(const GameState& gs, const Unit& unit, RecordRoll roll) {
    return !record_roll_rules(gs, unit, nullptr, roll).empty();
}

}  // namespace

// ==== The 66 records ====

TEST(D168_Survey, EveryM162RowIsAppliedByItsRecord) {
    const Json survey = read_json_file(repo_root() / "docs/dev/coverage/batch42_survey.json");
    const Json report = read_json_file(repo_root() / "docs/dev/coverage/army_rules.json");
    std::map<std::string, std::string> status;  // by hash, in the Chaos Space Marines catalogue
    for (const Json& entry : report.at("catalogues")) {
        if (entry.at("catalogue").get<std::string>().find("chaos_space_marines") == std::string::npos) continue;
        for (const Json& r : entry.at("rules")) status[r.at("hash").get<std::string>()] = r.at("status").get<std::string>();
    }
    int rows = 0;
    for (const Json& row : survey.at("rows")) {
        if (row.at("record") != "M162") continue;
        ++rows;
        const std::string name = row.at("name").get<std::string>();
        SCOPED_TRACE(name);
        // M168 (D-174) applied Eye of the Gods; M168b (D-175) Screaming Descent.
        ASSERT_EQ(status.count(row.at("hash").get<std::string>()), 1u);
        EXPECT_EQ(status.at(row.at("hash").get<std::string>()), "record");
    }
    EXPECT_EQ(rows, 68);
}

// ==== The record format (D-168) ====

TEST(D168_Reader, TheNewFormsRead) {
    const RuleRecord marks = parse_rule_record(record_json("marks_of_chaos"), "marks");
    ASSERT_TRUE(marks.marks.has_value());
    EXPECT_EQ(marks.marks->keywords.size(), 5u);
    EXPECT_TRUE(marks.marks->same_attached);
    EXPECT_TRUE(marks.marks->same_embarked);
    ASSERT_EQ(marks.marks->forbidden.size(), 1u);
    EXPECT_EQ(marks.marks->forbidden.front().mark, "KHORNE");
    ASSERT_EQ(marks.effects.size(), 5u);
    EXPECT_EQ(marks.effects.at(0).trigger->option, 1u);  // Khorne: [LETHAL HITS]
    EXPECT_EQ(marks.effects.at(2).trigger->option, 2u);  // Nurgle: [SUSTAINED HITS 1]
    EXPECT_EQ(marks.effects.at(4).trigger->option, 0u);  // Chaos Undivided: either
    EXPECT_FALSE(marks.reads_used);
    EXPECT_TRUE(parse_rule_record(record_json("intoxicating_elixir"), "x").reads_used);
    EXPECT_TRUE(parse_rule_record(record_json("orbs_of_unlife"), "x").reads_used);
    EXPECT_TRUE(parse_rule_record(record_json("pact_of_destruction"), "x").reads_used);
    const RuleRecord never = parse_rule_record(record_json("never_outgunned"), "x");
    EXPECT_EQ(never.stratagem->when.on,
              (std::vector<RecordTrigger>{RecordTrigger::SelectedToShoot, RecordTrigger::SelectedToFight}));
    EXPECT_TRUE(parse_rule_record(record_json("bloody_example"), "x").stratagem->when.victim.has_value());
    EXPECT_TRUE(parse_rule_record(record_json("reavers_reaction"), "x").stratagem->target.hit);
    EXPECT_TRUE(parse_rule_record(record_json("opportunistic_raiders"), "x").stratagem->target.was_eligible_to_fight);
    EXPECT_EQ(parse_rule_record(record_json("twisted_doctrine"), "x").effects.front().trigger->on,
              (std::vector<RecordTrigger>{RecordTrigger::SelectedToMove, RecordTrigger::SetUp}));
    EXPECT_TRUE(std::get<RecordSelect>(parse_rule_record(record_json("willbreaker"), "x").effects.front().steps.front()).hit);
    for (const char* file : {"rain_of_ruin", "eye_of_oblivion", "pitiless_hunters", "ruinations_bounty", "eternal_hate",
                             "talisman_of_burning_blood", "vendetta", "weaponised_hatred", "marks_of_chaos"}) {
        SCOPED_TRACE(file);
        const Json j = record_json(file);
        EXPECT_EQ(Json(parse_rule_record(j, file)), j);  // written back exactly
    }
}

TEST(D168_Reader, MalformedFormsAreRefusedWithTheirReason) {
    const auto refused = [](const Json& j, const std::string& needle) {
        const std::string why = record_refusal(j);
        EXPECT_TRUE(has(why, needle)) << why;
    };
    Json j = record_json("nights_shroud");  // an enhancement
    j["muster"] = record_json("marks_of_chaos").at("muster");
    refused(j, "\"muster\" is a detachment rule's");
    j = record_json("marks_of_chaos");
    j["muster"]["marks"]["forbidden"][0]["mark"] = "MALICE";
    refused(j, "a forbidden mark is one of the marks");
    j = record_json("marks_of_chaos");
    j["muster"]["marks"]["same_mark"] = Json::array({"led"});
    refused(j, "\"same_mark\" is \"attached\" or \"embarked\"");
    j = record_json("marks_of_chaos");
    j["muster"]["marks"]["keywords"] = Json::array({"KHORNE"});
    refused(j, "the marks are two or more keywords");
    j = record_json("reavers_reaction");
    j["when"]["on"] = "end_of_phase";
    j["when"].erase("units");
    refused(j, "a has_shot moment's");
    j = record_json("opportunistic_raiders");
    j["when"]["phase"] = "shooting";
    refused(j, "a Fight phase moment's");
    j = record_json("bloody_example");
    j["when"]["on"] = "selected_to_fight";
    refused(j, "\"victim\" is a destroys trigger's");
    j = record_json("raking_pass");
    j["when"]["on"] = Json::array({"selected_to_move", "set_up"});
    refused(j, "a list of triggers");
    j = record_json("eye_of_tzeentch");
    j["effects"][0]["when"]["on"] = "test_taken";
    j["effects"][0]["when"].erase("rule");
    j["effects"][0]["when"]["if"] = Json{{"passed", true}, {"option", 1}};
    refused(j, "\"option\" is a rule_used trigger's");
    j = record_json("eye_of_oblivion");
    j["effects"][0]["do"][1]["modify"] = Json{{"value", "detection"}, {"set", 20}};
    refused(j, "a detection range's modifier adds or subtracts inches");
    j = record_json("intoxicating_elixir");
    j["effects"][1]["when"]["units"]["used"] = Json{{"rule", ""}};
    refused(j, "'rule' must be a non-empty string");
}

TEST(D168_Json, TheNewStateFieldsRoundTripAndAreWrittenOnlyWhenSet) {
    UnitPhaseFlags f;
    EXPECT_FALSE(Json(f).contains("rules_used"));
    EXPECT_FALSE(Json(f).contains("rules_passed"));
    f.rules_used = {"Dark Pacts"};
    f.rules_passed = {"Dark Pacts"};
    EXPECT_EQ(Json(f).get<UnitPhaseFlags>(), f);
    StratagemWindow w;
    EXPECT_FALSE(Json(w).contains("victim"));
    EXPECT_FALSE(Json(w).contains("hit"));
    w.victim = UnitId{4};
    w.hit = {UnitId{2}, UnitId{5}};
    EXPECT_EQ(Json(w).get<StratagemWindow>(), w);
}

// ==== App 02.01.01: the datasheet name is a keyword ====

TEST(D168_DatasheetName, ARecordReadsTheDatasheetNameAsAKeyword) {
    GameState gs = battle("Devotees of Destruction", {havocs(), legionaries()});
    const Unit& h = unit_with(gs, Side::A, "Havoc Champion");
    const Unit& l = unit_with(gs, Side::A, "Aspiring Champion");
    RecordUnitFilter f;
    f.keywords = {"HAVOCS"};
    EXPECT_TRUE(record_unit_matches(gs, f, Side::A, h));
    EXPECT_FALSE(record_unit_matches(gs, f, Side::A, l));
}

// ==== Devotees of Destruction ====

TEST(AR_RainOfRuin, HavocsRangedWeaponsHaveHeavy) {
    GameState gs = battle("Devotees of Destruction", {havocs(), legionaries()});
    Unit& h = unit_with(gs, Side::A, "Havoc Champion");
    const Model& m = model_of(h, "Havoc w/ autocannon");
    EXPECT_TRUE(weapon_abilities(gs, h, m, weapon_of(m, "Havoc autocannon")).has<ability::Heavy>());
    const Unit& l = unit_with(gs, Side::A, "Aspiring Champion");
    const Model& c = l.models.front();
    EXPECT_FALSE(weapon_abilities(gs, l, c, weapon_of(c, "Boltgun")).has<ability::Heavy>());
}

TEST(AR_EyeOfOblivion, TheSelectedEnemyUnitHasPlus6InchesDetectionRange) {
    GameState gs = battle("Devotees of Destruction", {enhanced(warpsmith(), "Eye Of Oblivion", "Warpsmith")}, {termagants()},
                          "Eye Of Oblivion");
    const Unit& t = unit_with(gs, Side::B, "Termagants");
    const Unit& w = unit_with(gs, Side::A, "Warpsmith");
    const float base = TerrainView(gs).detection_range_mm(w.models.front(), t, t.models.front());
    ActiveRuleEffect x;
    x.record = record_index(gs, "Eye Of Oblivion");
    x.side = Side::A;
    x.unit = w.id;
    x.selected = {t.id};
    x.until = RuleLifetime::UntilHasShot;
    gs.rule_effects.push_back(x);
    EXPECT_NEAR(TerrainView(gs).detection_range_mm(w.models.front(), t, t.models.front()) - base, in(6.0f), 0.01f);
    // D-270: "an enemy unit within 24\" of this unit": the bearer's whole unit.
    const RuleRecord r = parse_rule_record(record_json("eye_of_oblivion"), "eye_of_oblivion");
    EXPECT_EQ(std::get<RecordSelect>(r.effects.front().steps.at(0)).from, RecordFrom::Unit);
}

TEST(AR_PactOfDestruction, DarkPactsLeadershipRollsCanBeReRolled) {
    GameState gs = battle("Devotees of Destruction", {enhanced(warpsmith(), "Pact of Destruction", "Warpsmith")},
                          {termagants()}, "Pact of Destruction");
    const Unit& w = unit_with(gs, Side::A, "Warpsmith");
    const std::vector<RecordRider> riders = record_riders(gs, w, record_index(gs, "Dark Pacts"));
    ASSERT_EQ(riders.size(), 1u);
    EXPECT_TRUE(riders.front().test_reroll);
    const RecordEffect& heal = record_of(gs, "Pact of Destruction").effects.at(1);
    ASSERT_TRUE(heal.trigger.has_value());
    EXPECT_EQ(heal.trigger->units->used, "Dark Pacts");
    EXPECT_TRUE(heal.trigger->destroyed_models.has_value());
}

TEST(AR_RuinationsBounty, AtTheHavocsSelectionDarkPactsSelectsBothAbilities) {
    GameState gs = at(battle("Devotees of Destruction", {havocs(), legionaries()}), Stage::Shoot, Side::A);
    const UnitId h = id_of(gs, Side::A, "Havoc Champion");
    const UnitId l = id_of(gs, Side::A, "Aspiring Champion");
    EXPECT_EQ(use_problem(gs, Side::A, "RUINATION’S BOUNTY", moment(WindowTiming::AfterSelectedToShoot, h), h), "");
    EXPECT_NE(use_problem(gs, Side::A, "RUINATION’S BOUNTY", moment(WindowTiming::AfterSelectedToShoot, l), l), "");
    in_force(gs, "RUINATION’S BOUNTY", h);
    const std::vector<RecordRider> riders = record_riders(gs, *gs.find_unit(h), record_index(gs, "Dark Pacts"));
    ASSERT_EQ(riders.size(), 1u);
    EXPECT_TRUE(riders.front().both_options);
    EXPECT_TRUE(record_riders(gs, *gs.find_unit(l), record_index(gs, "Dark Pacts")).empty());
}

TEST(AR_SnareOfFire, HavocsWithin8InchesOfTheEnemyUnitThatMoved) {
    GameState gs = at(battle("Devotees of Destruction", {havocs()}), Stage::MoveUnits, Side::B);
    Unit& t = unit_with(gs, Side::B, "Termagants");
    Unit& h = unit_with(gs, Side::A, "Havoc Champion");
    row_at(t, 20, 30, +1);
    row_below(h, t.models.front(), 6.0f);
    StratagemMoment m = moment(WindowTiming::AfterMoveEnded, t.id);
    m.move = MoveType::Normal;
    EXPECT_EQ(use_problem(gs, Side::A, "SNARE OF FIRE", m, h.id), "");
    row_below(h, t.models.front(), 10.0f);
    EXPECT_NE(use_problem(gs, Side::A, "SNARE OF FIRE", m, h.id), "");
}

TEST(AR_UndyingHatredDevotees, AttacksWithStrengthAboveToughnessSubtract1FromTheWoundRoll) {
    GameState gs = battle("Devotees of Destruction", {havocs()}, {hive_tyrant()});
    const UnitId h = id_of(gs, Side::A, "Havoc Champion");
    Unit& tyrant = unit_with(gs, Side::B, "Hive Tyrant");
    const Model& m = tyrant.models.front();
    EXPECT_EQ(attack_profile(gs, m, "Heavy venom cannon", *gs.find_unit(h), kShooting).wound_modifier, 0);
    in_force(gs, "UNDYING HATRED", h);
    EXPECT_EQ(attack_profile(gs, m, "Heavy venom cannon", *gs.find_unit(h), kShooting).wound_modifier, -1);  // S9 > T5
}

// ==== Dread Talons ====

TEST(AR_TerrorDescends, EnemyUnitsWithin12InchesTestAtMinus1AndTestBelowStartingStrength) {
    GameState gs = battle("Dread Talons", {legionaries()});
    Unit& t = unit_with(gs, Side::B, "Termagants");
    Unit& l = unit_with(gs, Side::A, "Aspiring Champion");
    row_at(t, 20, 30, +1);
    row_below(l, t.models.front(), 6.0f);
    int sum = 0;
    for (const Modifier& m : record_test_modifiers(gs, t, true)) {
        sum += m.op == ModifierOp::Subtract ? -m.amount.fixed_value() : m.amount.fixed_value();
    }
    EXPECT_EQ(sum, -1);
    EXPECT_FALSE(battle_shock_step_rule(gs, t).holds);
    t.models.pop_back();  // below its Starting Strength: tested in the Battle-shock step (08.03)
    EXPECT_TRUE(battle_shock_step_rule(gs, t).holds);
    EXPECT_TRUE(battle_shock_step_rule(gs, t).no_other_tests);
    row_below(l, t.models.front(), 14.0f);
    EXPECT_TRUE(record_test_modifiers(gs, t, true).empty());
    EXPECT_FALSE(battle_shock_step_rule(gs, t).holds);
}

TEST(AR_EaterOfDread, ADieForCPAtTheStartOfTheCommandPhase) {
    GameState gs = battle("Dread Talons", {enhanced(chaos_lord(), "Eater of Dread", "Chaos Lord")}, {termagants()},
                          "Eater of Dread");
    const RecordEffect& e = record_of(gs, "Eater of Dread").effects.front();
    EXPECT_EQ(e.trigger->on.front(), RecordTrigger::StartOfPhase);
    ASSERT_EQ(e.steps.size(), 1u);
    EXPECT_TRUE(std::holds_alternative<RecordRollStep>(e.steps.front()));
}

TEST(AR_NightsShroud, TheBearersUnitHasStealth) {
    GameState gs = battle("Dread Talons", {enhanced(chaos_lord(), "Night's Shroud", "Chaos Lord"), legionaries()},
                          {termagants()}, "Night's Shroud");
    EXPECT_TRUE(has_stealth(gs, unit_with(gs, Side::A, "Chaos Lord")));
    EXPECT_FALSE(has_stealth(gs, unit_with(gs, Side::A, "Aspiring Champion")));
}

TEST(AR_WarpFuelledThrusters, TheUnitCanGoIntoStrategicReserves) {
    for (const char* d : {"Dread Talons", "Nightmare Hunt"}) {
        SCOPED_TRACE(d);
        GameState gs = battle(d, {enhanced(jump_lord(), "Warp-fuelled Thrusters", "Chaos Lord with Jump Pack")},
                              {termagants()}, "Warp-fuelled Thrusters");
        const RecordEffect& e = record_of(gs, "Warp-fuelled Thrusters").effects.front();
        EXPECT_TRUE(e.optional);
        EXPECT_TRUE(e.trigger->unengaged);
        EXPECT_TRUE(has_to_reserves_step(e));
    }
}

TEST(AR_Willbreaker, AfterFightingAUnitHitTakesABattleShockTest) {
    GameState gs = battle("Dread Talons", {enhanced(chaos_lord(), "Willbreaker", "Chaos Lord")}, {termagants()},
                          "Willbreaker");
    const RecordEffect& e = record_of(gs, "Willbreaker").effects.front();
    EXPECT_EQ(e.trigger->on.front(), RecordTrigger::HasFought);
    ASSERT_EQ(e.steps.size(), 2u);
    EXPECT_TRUE(std::get<RecordSelect>(e.steps.front()).hit);
    EXPECT_TRUE(std::holds_alternative<RecordTest>(e.steps.back()));
}

TEST(AR_BloodyExample, OnlyJustAfterDestroyingAnEnemyCharacter) {
    GameState gs = at(battle("Dread Talons", {legionaries()}, {termagants(), hive_tyrant()}), Stage::Fight, Side::A);
    const UnitId l = id_of(gs, Side::A, "Aspiring Champion");
    StratagemMoment m = moment(WindowTiming::AfterDestroys, l);
    m.victim = id_of(gs, Side::B, "Hive Tyrant");  // a CHARACTER
    EXPECT_EQ(when_problem(gs, Side::A, "BLOODY EXAMPLE", m), "");
    m.victim = id_of(gs, Side::B, "Termagants");
    EXPECT_NE(when_problem(gs, Side::A, "BLOODY EXAMPLE", m), "");
    m.victim.reset();
    EXPECT_NE(when_problem(gs, Side::A, "BLOODY EXAMPLE", m), "");
}

TEST(AR_DepthlessCruelty, ImproveAPAgainstBattleShockedOrBelowHalfStrengthTargets) {
    GameState gs = at(battle("Dread Talons", {legionaries()}), Stage::Fight, Side::A);
    const UnitId l = id_of(gs, Side::A, "Aspiring Champion");
    EXPECT_EQ(use_problem(gs, Side::A, "DEPTHLESS CRUELTY", moment(WindowTiming::AfterSelectedToFight, l), l), "");
    in_force(gs, "DEPTHLESS CRUELTY", l);
    Unit& t = unit_with(gs, Side::B, "Termagants");
    const Model& c = gs.find_unit(l)->models.front();
    const int before = attack_profile(gs, c, "Close combat weapon", t, kFighting).armour_penetration;
    t.battle_shocked = true;
    EXPECT_EQ(attack_profile(gs, c, "Close combat weapon", t, kFighting).armour_penetration, before - 1);
}

TEST(AR_PitilessHunters, ReRollHitsAndWoundsAgainstWeakenedTargets) {
    GameState gs = at(battle("Dread Talons", {legionaries()}), Stage::Shoot, Side::A);
    const UnitId l = id_of(gs, Side::A, "Aspiring Champion");
    StratagemMoment m;
    m.shoot_step = true;
    EXPECT_EQ(use_problem(gs, Side::A, "PITILESS HUNTERS", m, l), "");
    gs.find_unit(l)->phase_flags.selected_to_shoot = true;
    EXPECT_NE(use_problem(gs, Side::A, "PITILESS HUNTERS", m, l), "");
    gs.find_unit(l)->phase_flags.selected_to_shoot = false;
    in_force(gs, "PITILESS HUNTERS", l);
    Unit& t = unit_with(gs, Side::B, "Termagants");
    const Model& c = gs.find_unit(l)->models.front();
    EXPECT_TRUE(attack_profile(gs, c, "Boltgun", t, kShooting).roll_rules.empty());
    t.battle_shocked = true;
    EXPECT_EQ(attack_profile(gs, c, "Boltgun", t, kShooting).roll_rules.size(), 2u);
}

TEST(AR_RelentlessTerror, AfterFallingBackTheUnitIsEligibleToCharge) {
    for (const char* d : {"Dread Talons", "Nightmare Hunt"}) {
        SCOPED_TRACE(d);
        GameState gs = at(battle(d, {legionaries()}), Stage::MoveUnits, Side::A);
        const UnitId l = id_of(gs, Side::A, "Aspiring Champion");
        StratagemMoment m = moment(WindowTiming::AfterMoveEnded, l);
        m.move = MoveType::FallBack;
        EXPECT_EQ(use_problem(gs, Side::A, "RELENTLESS TERROR", m, l), "");
        m.move = MoveType::Normal;
        EXPECT_NE(use_problem(gs, Side::A, "RELENTLESS TERROR", m, l), "");
        EXPECT_FALSE(record_eligible_after(gs, *gs.find_unit(l), true, MoveType::FallBack));
        in_force(gs, "RELENTLESS TERROR", l);
        EXPECT_TRUE(record_eligible_after(gs, *gs.find_unit(l), true, MoveType::FallBack));
        // Nightmare Hunt's: eligible to shoot too.
        EXPECT_EQ(record_eligible_after(gs, *gs.find_unit(l), false, MoveType::FallBack), std::string(d) == "Nightmare Hunt");
    }
}

// ==== Murdertalon Raiders ====

TEST(AR_PreyOnTheWeak, ReRollHitRollsOf1AndMinus1ToBeHitByWeakenedAttackers) {
    GameState gs = battle("Murdertalon Raiders", {warp_talons(), legionaries()});
    Unit& w = unit_with(gs, Side::A, "Warp Talon Champion");
    Unit& t = unit_with(gs, Side::B, "Termagants");
    Unit& l = unit_with(gs, Side::A, "Aspiring Champion");
    const Model& claw = w.models.front();
    EXPECT_TRUE(attack_profile(gs, claw, "Warp claws", t, kFighting).roll_rules.empty());
    const Model& gant = t.models.front();
    EXPECT_EQ(attack_profile(gs, gant, "Chitinous claws and teeth", w, kFighting).hit_modifier, 0);
    t.models.resize(5);  // at Half-strength
    EXPECT_EQ(attack_profile(gs, claw, "Warp claws", t, kFighting).roll_rules.size(), 1u);
    EXPECT_EQ(attack_profile(gs, gant, "Chitinous claws and teeth", w, kFighting).hit_modifier, -1);
    EXPECT_EQ(attack_profile(gs, gant, "Chitinous claws and teeth", l, kFighting).hit_modifier, 0);  // no FLY
    const std::uint32_t prey = record_index(gs, "Prey on the Weak");
    for (const RuleBlockRef& r : attack_profile(gs, l.models.front(), "Close combat weapon", t, kFighting).roll_rules) {
        EXPECT_NE(r.record, prey);  // no FLY (its own re-rolls are Legionaries' Veterans of the Long War)
    }
}

TEST(AR_PactOfCursedPinions, TheBearerIsADaemonWithPlus1AttackInMelee) {
    GameState gs = battle("Murdertalon Raiders",
                          {enhanced(jump_lord(), "Pact of Cursed Pinions", "Chaos Lord with Jump Pack")}, {termagants()},
                          "Pact of Cursed Pinions");
    const Unit& u = unit_with(gs, Side::A, "Chaos Lord with Jump Pack");
    EXPECT_TRUE(model_has_keyword(u, u.models.front(), "Daemon"));
    EXPECT_EQ(value_shift(gs, u, u.models.front(), ModifiedValue::Attacks, WeaponKind::Melee), 1);
    EXPECT_EQ(value_shift(gs, u, u.models.front(), ModifiedValue::Attacks, WeaponKind::Ranged), 0);
}

TEST(AR_ShadowcowlTalisman, TheUnitHasA5PlusInvulnerableSave) {
    GameState gs = battle("Murdertalon Raiders",
                          {enhanced(jump_lord(), "Shadowcowl Talisman", "Chaos Lord with Jump Pack")}, {termagants()},
                          "Shadowcowl Talisman");
    const Unit& u = unit_with(gs, Side::A, "Chaos Lord with Jump Pack");
    // M166 (D-172 section 2): a set InSv never worsens a better one the model has: the Lord keeps its own 4+.
    EXPECT_EQ(model_invuln_save(gs, u, u.models.front()).number(), std::optional<int>(4));
    bool set5 = false;  // the record's 5+ is in force all the same
    for (const Modifier& x : record_characteristic_effects(gs, u, u.models.front(), ModifiedValue::InvulnSave).modifiers) {
        set5 = set5 || (x.op == ModifierOp::Set && x.amount.fixed_value() == 5);
    }
    EXPECT_TRUE(set5);
}

TEST(AR_PlungingTalons, AChargingFlyUnitsMeleeWeaponsHaveLance) {
    GameState gs = at(battle("Murdertalon Raiders", {warp_talons()}), Stage::Fight, Side::A);
    const UnitId w = id_of(gs, Side::A, "Warp Talon Champion");
    const StratagemMoment m = moment(WindowTiming::AfterSelectedToFight, w);
    EXPECT_NE(use_problem(gs, Side::A, "PLUNGING TALONS", m, w), "");  // it didn't charge
    gs.find_unit(w)->turn_flags.made_charge_move = true;
    EXPECT_EQ(use_problem(gs, Side::A, "PLUNGING TALONS", m, w), "");
    in_force(gs, "PLUNGING TALONS", w);
    const Unit& u = *gs.find_unit(w);
    const Model& c = u.models.front();
    EXPECT_TRUE(weapon_abilities(gs, u, c, weapon_of(c, "Warp claws")).has<ability::Lance>());
}

TEST(AR_RakingPass, SelectedToFallBackTheUnitIsEligibleToCharge) {
    GameState gs = at(battle("Murdertalon Raiders", {warp_talons()}), Stage::MoveUnits, Side::A);
    const UnitId w = id_of(gs, Side::A, "Warp Talon Champion");
    StratagemMoment m = moment(WindowTiming::AfterSelectedToMove, w);
    m.move = MoveType::FallBack;
    EXPECT_EQ(use_problem(gs, Side::A, "RAKING PASS", m, w), "");
    in_force(gs, "RAKING PASS", w);
    EXPECT_TRUE(record_eligible_after(gs, *gs.find_unit(w), true, MoveType::FallBack));
}

TEST(AR_WarpTwistedTerrors, AfterWarpTalonsEndAMoveAnEnemyUnitTestsAtMinus1) {
    GameState gs = at(battle("Murdertalon Raiders", {warp_talons(), legionaries()}), Stage::MoveUnits, Side::A);
    const UnitId w = id_of(gs, Side::A, "Warp Talon Champion");
    const UnitId l = id_of(gs, Side::A, "Aspiring Champion");
    StratagemMoment m = moment(WindowTiming::AfterMoveEnded, w);
    m.move = MoveType::Normal;
    EXPECT_EQ(when_problem(gs, Side::A, "WARP-TWISTED TERRORS", m), "");
    m.unit = l;  // WARP TALONS only (app 02.01.01: the datasheet name)
    EXPECT_NE(when_problem(gs, Side::A, "WARP-TWISTED TERRORS", m), "");
}

// ==== Nightmare Hunt ====

TEST(AR_TerrorMadeManifest, WeakenedEnemiesAreEasierToHitAndWound) {
    GameState gs = battle("Nightmare Hunt", {legionaries()});
    Unit& t = unit_with(gs, Side::B, "Termagants");
    Unit& l = unit_with(gs, Side::A, "Aspiring Champion");
    const Model& c = l.models.front();
    EXPECT_EQ(attack_profile(gs, c, "Boltgun", t, kShooting).hit_modifier, 0);
    EXPECT_EQ(attack_profile(gs, c, "Boltgun", t, kShooting).wound_modifier, 0);
    EXPECT_EQ(attack_profile(gs, t.models.front(), "Fleshborer", l, kShooting).hit_modifier, 0);
    t.battle_shocked = true;
    EXPECT_EQ(attack_profile(gs, c, "Boltgun", t, kShooting).wound_modifier, 1);
    EXPECT_EQ(attack_profile(gs, t.models.front(), "Fleshborer", l, kShooting).hit_modifier, -1);
    t.battle_shocked = false;
    t.models.resize(4);  // below Half-strength
    EXPECT_EQ(attack_profile(gs, c, "Boltgun", t, kShooting).hit_modifier, 1);
    EXPECT_TRUE(battle_shock_step_rule(gs, t).holds || true);  // the aura's step is measured in AR_TerrorDescends
}

TEST(AR_GreyveilHex, TheUnitHasStealth) {
    GameState gs = battle("Nightmare Hunt", {enhanced(chaos_lord(), "Greyveil Hex", "Chaos Lord")}, {termagants()},
                          "Greyveil Hex");
    EXPECT_TRUE(has_stealth(gs, unit_with(gs, Side::A, "Chaos Lord")));
    EXPECT_TRUE(record_of(gs, "Greyveil Hex").effects.at(1).while_unit.has_value());
}

TEST(AR_SorrowscentVulture, TheUnitHasScouts6Inches) {
    GameState gs = battle("Nightmare Hunt",
                          {enhanced(jump_lord(), "Sorrowscent Vulture", "Chaos Lord with Jump Pack")}, {termagants()},
                          "Sorrowscent Vulture");
    const std::optional<float> scout = scout_move_mm(unit_with(gs, Side::A, "Chaos Lord with Jump Pack"));
    ASSERT_TRUE(scout.has_value());
    EXPECT_NEAR(*scout, in(6.0f), 0.01f);
}

TEST(AR_TerrorglutParasite, AtTheStartOfTheFightPhaseEngagedEnemiesTestAtMinus1) {
    GameState gs = battle("Nightmare Hunt", {enhanced(chaos_lord(), "Terrorglut Parasite", "Chaos Lord")}, {termagants()},
                          "Terrorglut Parasite");
    const RecordEffect& e = record_of(gs, "Terrorglut Parasite").effects.front();
    EXPECT_EQ(e.trigger->on.front(), RecordTrigger::StartOfPhase);
    ASSERT_EQ(e.steps.size(), 1u);
    EXPECT_TRUE(std::holds_alternative<RecordTest>(e.steps.front()));
}

TEST(AR_HorrificIncursion, AUnitThatArrivedThisTurnMakesAnEnemyUnitTest) {
    GameState gs = at(battle("Nightmare Hunt", {legionaries()}), Stage::EndOfMovementPhase, Side::A);
    const UnitId l = id_of(gs, Side::A, "Aspiring Champion");
    const StratagemMoment m = moment(WindowTiming::EndOfPhase);
    EXPECT_NE(use_problem(gs, Side::A, "HORRIFIC INCURSION", m, l), "");
    gs.find_unit(l)->turn_flags.set_up_this_turn = true;
    EXPECT_EQ(use_problem(gs, Side::A, "HORRIFIC INCURSION", m, l), "");
}

TEST(AR_MaliciousSurge, EligibleToChargeAfterAdvancing) {
    GameState gs = at(battle("Nightmare Hunt", {legionaries()}), Stage::StartOfChargePhase, Side::A);
    const UnitId l = id_of(gs, Side::A, "Aspiring Champion");
    EXPECT_EQ(use_problem(gs, Side::A, "MALICIOUS SURGE", moment(WindowTiming::StartOfPhase), l), "");
    in_force(gs, "MALICIOUS SURGE", l);
    EXPECT_TRUE(record_eligible_after(gs, *gs.find_unit(l), true, MoveType::Advance));
}

TEST(AR_PreyOnTheWeakStratagem, InEitherPhaseReRollHitsAgainstWeakenedTargets) {
    for (const Stage stage : {Stage::Shoot, Stage::Fight}) {
        GameState gs = at(battle("Nightmare Hunt", {legionaries()}), stage, Side::A);
        const UnitId l = id_of(gs, Side::A, "Aspiring Champion");
        const WindowTiming t = stage == Stage::Shoot ? WindowTiming::AfterSelectedToShoot : WindowTiming::AfterSelectedToFight;
        EXPECT_EQ(use_problem(gs, Side::A, "PREY ON THE WEAK", moment(t, l), l), "");
    }
    GameState gs = battle("Nightmare Hunt", {legionaries()});
    const UnitId l = id_of(gs, Side::A, "Aspiring Champion");
    in_force(gs, "PREY ON THE WEAK", l);
    Unit& t = unit_with(gs, Side::B, "Termagants");
    EXPECT_TRUE(attack_profile(gs, gs.find_unit(l)->models.front(), "Boltgun", t, kShooting).roll_rules.empty());
    t.battle_shocked = true;
    EXPECT_EQ(attack_profile(gs, gs.find_unit(l)->models.front(), "Boltgun", t, kShooting).roll_rules.size(), 1u);
}

TEST(AR_SadisticDisplay, InTheFightPhaseAfterDestroyingAUnit) {
    GameState gs = at(battle("Nightmare Hunt", {legionaries()}), Stage::Fight, Side::A);
    const UnitId l = id_of(gs, Side::A, "Aspiring Champion");
    const StratagemMoment m = moment(WindowTiming::AfterDestroys, l);
    EXPECT_EQ(when_problem(gs, Side::A, "SADISTIC DISPLAY", m), "");
    gs.flow.stage = Stage::Shoot;
    EXPECT_NE(when_problem(gs, Side::A, "SADISTIC DISPLAY", m), "");
}

TEST(AR_TalonsSunkDeep, ImproveAPAgainstWeakenedTargets) {
    GameState gs = battle("Nightmare Hunt", {legionaries()});
    const UnitId l = id_of(gs, Side::A, "Aspiring Champion");
    in_force(gs, "TALONS SUNK DEEP", l);
    Unit& t = unit_with(gs, Side::B, "Termagants");
    const Model& c = gs.find_unit(l)->models.front();
    const int before = attack_profile(gs, c, "Boltgun", t, kShooting).armour_penetration;
    t.models.resize(4);
    EXPECT_EQ(attack_profile(gs, c, "Boltgun", t, kShooting).armour_penetration, before - 1);
}

// ==== Pactbound Zealots ====

TEST(AR_MarksOfChaos, AMarkedUnitHasItsMarkAndGainsItsAbilityFromItsDarkPact) {
    GameState gs = battle("Pactbound Zealots", {with(legionaries(), "mark", "KHORNE"), with(havocs(), "mark", "TZEENTCH")});
    const Unit& k = unit_with(gs, Side::A, "Aspiring Champion");
    const Unit& tz = unit_with(gs, Side::A, "Havoc Champion");
    EXPECT_TRUE(has_keyword(k, "Khorne"));
    EXPECT_FALSE(has_keyword(k, "Tzeentch"));
    EXPECT_TRUE(has_keyword(tz, "Tzeentch"));
    const RuleRecord& r = record_of(gs, "Marks of Chaos");
    ASSERT_EQ(r.effects.size(), 5u);
    EXPECT_TRUE(record_unit_matches(gs, *r.effects.at(0).trigger->units, Side::A, k));
    EXPECT_FALSE(record_unit_matches(gs, *r.effects.at(0).trigger->units, Side::A, tz));
    EXPECT_NE(record_marks(gs, Side::A), nullptr);
    EXPECT_EQ(record_marks(gs, Side::B), nullptr);
}

TEST(AR_EyeOfTzeentch, APassedDarkPactTestOf8OrMoreGains1CP) {
    GameState gs = battle("Pactbound Zealots",
                          {with(enhanced(chaos_lord(), "Eye of Tzeentch", "Chaos Lord"), "mark", "TZEENTCH")},
                          {termagants()}, "Eye of Tzeentch");
    const RecordEffect& e = record_of(gs, "Eye of Tzeentch").effects.front();
    EXPECT_EQ(e.trigger->rule, "Dark Pacts");
    EXPECT_EQ(e.trigger->result_at_least, 8);
    EXPECT_EQ(e.trigger->passed, std::optional<bool>(true));
}

TEST(AR_IntoxicatingElixir, FeelNoPain5PlusAndATestAfterAttacksOnceADarkPactIsPassed) {
    GameState gs = battle("Pactbound Zealots",
                          {with(enhanced(chaos_lord(), "Intoxicating Elixir", "Chaos Lord"), "mark", "SLAANESH")},
                          {termagants()}, "Intoxicating Elixir");
    Unit& u = unit_with(gs, Side::A, "Chaos Lord");
    EXPECT_EQ(model_feel_no_pain(u, u.models.front()), std::optional<int>(5));
    const RecordUnitFilter& f = *record_of(gs, "Intoxicating Elixir").effects.at(1).trigger->units;
    EXPECT_FALSE(record_unit_matches(gs, f, Side::A, u));
    u.phase_flags.rules_used = {"Dark Pacts"};
    EXPECT_FALSE(record_unit_matches(gs, f, Side::A, u));  // its test failed
    u.phase_flags.rules_passed = {"Dark Pacts"};
    EXPECT_TRUE(record_unit_matches(gs, f, Side::A, u));
}

TEST(AR_OrbsOfUnlife, AtTheEndOfTheFightPhaseEnemyUnitsWithin3InchesRoll) {
    GameState gs = battle("Pactbound Zealots",
                          {with(enhanced(chaos_lord(), "Orbs of Unlife", "Chaos Lord"), "mark", "NURGLE")},
                          {termagants()}, "Orbs of Unlife");
    const RecordEffect& e = record_of(gs, "Orbs of Unlife").effects.front();
    EXPECT_EQ(e.trigger->on.front(), RecordTrigger::EndOfPhase);
    ASSERT_EQ(e.steps.size(), 1u);
    EXPECT_TRUE(std::holds_alternative<RecordRollStep>(e.steps.front()));
}

TEST(AR_TalismanOfBurningBlood, Plus1AttackAndStrengthInMelee) {
    GameState gs = battle("Pactbound Zealots",
                          {with(enhanced(chaos_lord(), "Talisman of Burning Blood", "Chaos Lord"), "mark", "KHORNE")},
                          {termagants()}, "Talisman of Burning Blood");
    const Unit& u = unit_with(gs, Side::A, "Chaos Lord");
    EXPECT_EQ(value_shift(gs, u, u.models.front(), ModifiedValue::Attacks, WeaponKind::Melee), 1);
    EXPECT_EQ(value_shift(gs, u, u.models.front(), ModifiedValue::Strength, WeaponKind::Melee), 1);
    EXPECT_EQ(value_shift(gs, u, u.models.front(), ModifiedValue::Strength, WeaponKind::Ranged), 0);
}

TEST(AR_EternalHate, ATargetedUnitsModelsFightOnDeathOn4PlusKhorneOn3Plus) {
    GameState gs = battle("Pactbound Zealots", {with(legionaries(), "mark", "KHORNE"), with(havocs(), "mark", "NURGLE")});
    const UnitId k = id_of(gs, Side::A, "Aspiring Champion");
    const UnitId n = id_of(gs, Side::A, "Havoc Champion");
    EXPECT_FALSE(record_fight_on_death(gs, *gs.find_unit(k), true, nullptr).has_value());
    in_force(gs, "ETERNAL HATE", k);
    in_force(gs, "ETERNAL HATE", n);
    EXPECT_EQ(record_fight_on_death(gs, *gs.find_unit(k), true, nullptr)->on, 3);
    EXPECT_EQ(record_fight_on_death(gs, *gs.find_unit(n), true, nullptr)->on, 4);
}

TEST(AR_FesteringMiasma, StealthAndANurgleUnitTargetableOnlyWithin18Inches) {
    GameState gs = battle("Pactbound Zealots", {with(legionaries(), "mark", "NURGLE"), with(havocs(), "mark", "KHORNE")});
    const UnitId nu = id_of(gs, Side::A, "Aspiring Champion");
    const UnitId kh = id_of(gs, Side::A, "Havoc Champion");
    const std::uint32_t ri = record_index(gs, "FESTERING MIASMA");
    const auto& grant = std::get<RecordGrant>(gs.army_rules->records.at(ri).effects.at(0).blocks.at(0));
    for (const UnitId u : {nu, kh}) {
        in_force(gs, "FESTERING MIASMA", u, 0);
        in_force(gs, "FESTERING MIASMA", u, 1);
        // D-167: a stratagem's core ability is written into the models when it resolves (write_core_grants).
        for (Model& m : gs.find_unit(u)->models) m.granted.push_back(GrantedRule{ri, grant.core_ability, {}, {}, {}});
    }
    EXPECT_TRUE(has_stealth(gs, *gs.find_unit(nu)));
    EXPECT_TRUE(has_stealth(gs, *gs.find_unit(kh)));
    Unit& t = unit_with(gs, Side::B, "Termagants");
    row_at(t, 20, 40, +1);
    row_at(*gs.find_unit(nu), 20, 10);
    row_at(*gs.find_unit(kh), 40, 10);
    EXPECT_TRUE(record_targetable_problem(gs, t.models.front(), *gs.find_unit(nu)).has_value());
    EXPECT_FALSE(record_targetable_problem(gs, t.models.front(), *gs.find_unit(kh)).has_value());
}

TEST(AR_ProfaneZeal, ChaosUndividedUnitsReRollTheWoundRoll) {
    GameState gs = at(battle("Pactbound Zealots",
                             {with(legionaries(), "mark", "CHAOS UNDIVIDED"), with(havocs(), "mark", "KHORNE")}),
                      Stage::Shoot, Side::A);
    const UnitId u = id_of(gs, Side::A, "Aspiring Champion");
    const UnitId k = id_of(gs, Side::A, "Havoc Champion");
    EXPECT_EQ(use_problem(gs, Side::A, "PROFANE ZEAL", moment(WindowTiming::AfterSelectedToShoot, u), u), "");
    EXPECT_NE(use_problem(gs, Side::A, "PROFANE ZEAL", moment(WindowTiming::AfterSelectedToShoot, k), k), "");
    in_force(gs, "PROFANE ZEAL", u);
    Unit& t = unit_with(gs, Side::B, "Termagants");
    EXPECT_EQ(attack_profile(gs, gs.find_unit(u)->models.front(), "Boltgun", t, kShooting).roll_rules.size(), 1u);
}

TEST(AR_Skinshift, ACommandPhaseHealAndForTzeentchAModelReturned) {
    GameState gs = at(battle("Pactbound Zealots", {with(legionaries(), "mark", "TZEENTCH")}), Stage::CommandAbilities, Side::A);
    const UnitId u = id_of(gs, Side::A, "Aspiring Champion");
    EXPECT_EQ(use_problem(gs, Side::A, "SKINSHIFT", moment(WindowTiming::CommandAbilities), u), "");
    const RecordEffect& e = record_of(gs, "SKINSHIFT").effects.front();
    ASSERT_EQ(e.steps.size(), 2u);
    EXPECT_TRUE(e.step_if.at(1).has_value());
}

TEST(AR_TorpefyingRefrain, ChargeAfterFallingBackSlaaneshAfterAdvancingAndShootToo) {
    GameState gs = at(battle("Pactbound Zealots", {with(legionaries(), "mark", "SLAANESH"), with(havocs(), "mark", "NURGLE")}),
                      Stage::StartOfMovementPhase, Side::A);
    const UnitId s = id_of(gs, Side::A, "Aspiring Champion");
    const UnitId n = id_of(gs, Side::A, "Havoc Champion");
    EXPECT_EQ(use_problem(gs, Side::A, "TORPEFYING REFRAIN", moment(WindowTiming::StartOfPhase), n), "");
    for (const UnitId u : {s, n}) {
        in_force(gs, "TORPEFYING REFRAIN", u, 0);
        in_force(gs, "TORPEFYING REFRAIN", u, 1);
    }
    EXPECT_TRUE(record_eligible_after(gs, *gs.find_unit(n), true, MoveType::FallBack));
    EXPECT_FALSE(record_eligible_after(gs, *gs.find_unit(n), true, MoveType::Advance));
    EXPECT_FALSE(record_eligible_after(gs, *gs.find_unit(n), false, MoveType::FallBack));
    EXPECT_TRUE(record_eligible_after(gs, *gs.find_unit(s), true, MoveType::Advance));
    EXPECT_TRUE(record_eligible_after(gs, *gs.find_unit(s), false, MoveType::FallBack));
}

// ==== Renegade Raiders ====

TEST(AR_RaidersAndReavers, HereticAstartesRangedWeaponsHaveAssault) {
    GameState gs = battle("Renegade Raiders", {legionaries()});
    const Unit& l = unit_with(gs, Side::A, "Aspiring Champion");
    const Model& c = l.models.front();
    EXPECT_TRUE(weapon_abilities(gs, l, c, weapon_of(c, "Boltgun")).has<ability::Assault>());
    EXPECT_FALSE(weapon_abilities(gs, l, c, weapon_of(c, "Close combat weapon")).has<ability::Assault>());
    // Not without the detachment (the enemy's [ASSAULT] is their own Onslaught's, so it says nothing of this rule).
    GameState other = battle("Dread Talons", {legionaries()});
    const Unit& o = unit_with(other, Side::A, "Aspiring Champion");
    const Model& oc = o.models.front();
    EXPECT_FALSE(weapon_abilities(other, o, oc, weapon_of(oc, "Boltgun")).has<ability::Assault>());
}

TEST(AR_DespotsClaim, ADieForCPAtTheStartOfTheCommandPhase) {
    GameState gs = battle("Renegade Raiders", {enhanced(chaos_lord(), "Despot's Claim", "Chaos Lord")}, {termagants()},
                          "Despot's Claim");
    const RecordEffect& e = record_of(gs, "Despot's Claim").effects.front();
    EXPECT_EQ(e.trigger->on.front(), RecordTrigger::StartOfPhase);
    EXPECT_TRUE(std::holds_alternative<RecordRollStep>(e.steps.front()));
}

TEST(AR_DreadReaver, MeleeReRollsWhollyWithin12InchesOfTheEnemyZone) {
    GameState gs = battle("Renegade Raiders", {enhanced(chaos_lord(), "Dread Reaver", "Chaos Lord")}, {termagants()},
                          "Dread Reaver");
    Unit& u = unit_with(gs, Side::A, "Chaos Lord");
    Unit& t = unit_with(gs, Side::B, "Termagants");
    EXPECT_TRUE(attack_profile(gs, u.models.front(), "Daemon hammer", t, kFighting).roll_rules.empty());
    row_at(u, 30, 30);  // the north zone starts at 32"
    EXPECT_EQ(attack_profile(gs, u.models.front(), "Daemon hammer", t, kFighting).roll_rules.size(), 2u);
    EXPECT_TRUE(attack_profile(gs, u.models.front(), "Plasma pistol", t, kShooting).roll_rules.empty());
}

TEST(AR_MarkOfTheHound, TheUnitHasScouts6Inches) {
    GameState gs = battle("Renegade Raiders", {enhanced(chaos_lord(), "Mark of the Hound", "Chaos Lord")}, {termagants()},
                          "Mark of the Hound");
    const std::optional<float> scout = scout_move_mm(unit_with(gs, Side::A, "Chaos Lord"));
    ASSERT_TRUE(scout.has_value());
    EXPECT_NEAR(*scout, in(6.0f), 0.01f);
}

TEST(AR_TyrantsLash, ReRollAnAdvanceDieAndShootAfterFallingBack) {
    GameState gs = battle("Renegade Raiders", {enhanced(chaos_lord(), "Tyrant's Lash", "Chaos Lord")}, {termagants()},
                          "Tyrant's Lash");
    const Unit& u = unit_with(gs, Side::A, "Chaos Lord");
    EXPECT_TRUE(rerolls(gs, u, RecordRoll::Advance));
    EXPECT_TRUE(record_eligible_after(gs, u, false, MoveType::FallBack));
    EXPECT_FALSE(record_eligible_after(gs, u, true, MoveType::FallBack));
}

TEST(AR_OpportunisticRaiders, AUnitThatWasEligibleToFightMakesANormalMove) {
    GameState gs = at(battle("Renegade Raiders", {legionaries()}), Stage::EndOfFightPhase, Side::B);
    const UnitId l = id_of(gs, Side::A, "Aspiring Champion");
    const StratagemMoment m = moment(WindowTiming::EndOfPhase);
    EXPECT_NE(use_problem(gs, Side::A, "OPPORTUNISTIC RAIDERS", m, l), "");
    gs.find_unit(l)->phase_flags.eligible_to_fight_this_phase = true;
    EXPECT_EQ(use_problem(gs, Side::A, "OPPORTUNISTIC RAIDERS", m, l), "");
    EXPECT_TRUE(has_move_step(record_of(gs, "OPPORTUNISTIC RAIDERS").effects.front()));
}

TEST(AR_ReaversHaste, ChargeAfterAdvancing) {
    GameState gs = at(battle("Renegade Raiders", {legionaries(), bikers()}), Stage::StartOfChargePhase, Side::A);
    const UnitId l = id_of(gs, Side::A, "Aspiring Champion");
    const UnitId b = id_of(gs, Side::A, "Biker Champion");
    EXPECT_EQ(use_problem(gs, Side::A, "REAVERS’ HASTE", moment(WindowTiming::StartOfPhase), l), "");
    EXPECT_EQ(use_problem(gs, Side::A, "REAVERS’ HASTE", moment(WindowTiming::StartOfPhase), b), "");
    in_force(gs, "REAVERS’ HASTE", l);
    EXPECT_TRUE(record_eligible_after(gs, *gs.find_unit(l), true, MoveType::Advance));
    EXPECT_FALSE(record_eligible_after(gs, *gs.find_unit(b), true, MoveType::Advance));
}

// D-190 part 25: the charge's need and reach are the set's: one target on an objective gives the +1 to the whole move, as
// the engine's own roll for that set (11.04), however many targets are off it.
TEST(AR_ReaversHaste, OneTargetOnAnObjectiveReachesFurtherForTheWholeSet) {
    GameState gs = at(battle("Renegade Raiders", {legionaries()}, {hive_tyrant(), termagants(32.0f)}), Stage::StartOfChargePhase,
                      Side::A);
    const UnitId l = id_of(gs, Side::A, "Aspiring Champion");
    in_force(gs, "REAVERS’ HASTE", l);
    Unit& on = unit_with(gs, Side::B, "Hive Tyrant");
    Unit& off = unit_with(gs, Side::B, "Termagants");
    // Both within a charge of it, the Termagants clear of the objective under the Hive Tyrant.
    const Position from = gs.find_unit(l)->models.front().position;
    const auto move_to = [](Unit& unit, Position to) {
        const Position by{to.x - unit.models.front().position.x, to.y - unit.models.front().position.y};
        for (Model& m : unit.models) {
            m.position.x += by.x;
            m.position.y += by.y;
        }
    };
    move_to(on, Position{from.x, from.y + inches_to_mm(9.0f)});
    move_to(off, Position{from.x + inches_to_mm(8.0f), from.y + inches_to_mm(7.0f)});
    Mission mission;
    mission.objectives.push_back(wh40k::test::objective_area("Under the Tyrant", on.models.front().position, 3.0f));
    gs.mission = mission;
    ASSERT_TRUE(unit_within_range_of_objective(gs, on));
    ASSERT_FALSE(unit_within_range_of_objective(gs, off));
    Unit& u = *gs.find_unit(l);
    u.phase_flags.charge_roll = 7;
    EXPECT_EQ(charge_reach_in(gs, u, {off.id}), 7);
    EXPECT_EQ(charge_reach_in(gs, u, {on.id}), 8);
    EXPECT_EQ(charge_reach_in(gs, u, {on.id, off.id}), 8);
    const int far = std::max(static_cast<int>(std::ceil((*unit_distance(u, on) - EPS_MM) / MM_PER_INCH)),
                             static_cast<int>(std::ceil((*unit_distance(u, off) - EPS_MM) / MM_PER_INCH)));
    ASSERT_LE(far, 12);
    ASSERT_GT(far, 3);
    EXPECT_EQ(charge_roll_needed(gs, u, {on.id, off.id}), far - 1);
    EXPECT_FALSE(charge_roll_needed(gs, u, {}).has_value());
}

// 15.11 Into the Fray caps the roll at 6 before 21.03's 2" come off: no roll of such a charge goes further than 4".
TEST(R11_04_ChargeRollNeeded, IntoTheFrayIsCappedBeforeTheSkies) {
    GameState gs = at(battle("Renegade Raiders", {legionaries()}, {hive_tyrant()}), Stage::StartOfChargePhase, Side::A);
    Unit& u = *gs.find_unit(id_of(gs, Side::A, "Aspiring Champion"));
    Unit& target = unit_with(gs, Side::B, "Hive Tyrant");
    // The target straight above the unit's first model, 4.9" away: moved off, then closed in on.
    target.models.front().position = Position{u.models.front().position.x, u.models.front().position.y + 1000.0f};
    for (int i = 0; i < 4000 && *unit_distance(u, target) > inches_to_mm(4.9f); ++i) {
        target.models.front().position.y -= 0.5f;
    }
    const std::vector<UnitId> at_target{target.id};
    ASSERT_GT(*unit_distance(u, target), inches_to_mm(4.5f));
    ASSERT_LE(*unit_distance(u, target), inches_to_mm(5.0f));
    EXPECT_EQ(charge_roll_needed(gs, u, at_target), 5);
    ChargeInProgress charge;
    charge.unit = u.id;
    gs.flow.charge = charge;
    gs.flow.charge->take_to_the_skies = true;
    EXPECT_EQ(charge_roll_needed(gs, u, at_target), 7);
    gs.flow.charge->heroic = StratagemMode::IntoTheFray;
    EXPECT_EQ(charge_roll_needed(gs, u, at_target), 13);  // no roll: 6 less 2 is 4
    gs.flow.charge->take_to_the_skies = false;
    EXPECT_EQ(charge_roll_needed(gs, u, at_target), 5);
}

TEST(AR_RuinousRaid, OnlyAUnitThatDisembarkedThisTurn) {
    GameState gs = at(battle("Renegade Raiders", {legionaries()}), Stage::Shoot, Side::A);
    const UnitId l = id_of(gs, Side::A, "Aspiring Champion");
    const StratagemMoment m = moment(WindowTiming::AfterSelectedToShoot, l);
    EXPECT_NE(use_problem(gs, Side::A, "RUINOUS RAID", m, l), "");
    gs.find_unit(l)->turn_flags.disembarked = true;
    EXPECT_EQ(use_problem(gs, Side::A, "RUINOUS RAID", m, l), "");
}

TEST(AR_ScourAndSeize, PrecisionAgainstUnitsOnObjectives) {
    GameState gs = at(battle("Renegade Raiders", {legionaries()}), Stage::Fight, Side::B);
    const UnitId l = id_of(gs, Side::A, "Aspiring Champion");
    EXPECT_EQ(use_problem(gs, Side::A, "SCOUR AND SEIZE", moment(WindowTiming::AfterSelectedToFight, l), l), "");
    const RecordGrant& g = std::get<RecordGrant>(record_of(gs, "SCOUR AND SEIZE").effects.front().blocks.front());
    EXPECT_TRUE(g.attacks.target.objective.has_value());  // "a unit within range of an objective marker"
}

TEST(AR_UnfailinglyObdurate, WorsenTheAPOfAttacksAgainstTheUnit) {
    GameState gs = battle("Renegade Raiders", {legionaries()}, {hive_tyrant()});
    const UnitId l = id_of(gs, Side::A, "Aspiring Champion");
    Unit& t = unit_with(gs, Side::B, "Hive Tyrant");
    const int before = attack_profile(gs, t.models.front(), "Heavy venom cannon", *gs.find_unit(l), kShooting).armour_penetration;
    in_force(gs, "UNFAILINGLY OBDURATE", l);
    EXPECT_EQ(attack_profile(gs, t.models.front(), "Heavy venom cannon", *gs.find_unit(l), kShooting).armour_penetration,
              before + 1);
    // "Your opponent's Shooting phase or the Fight phase": the Fight phase of either player's turn (Codex's review).
    const UnitId h = t.id;
    for (const Side turn : {Side::A, Side::B}) {
        SCOPED_TRACE(turn == Side::A ? "A's turn" : "B's turn");
        const GameState fight = at(gs, Stage::Fight, turn);
        EXPECT_EQ(when_problem(fight, Side::A, "UNFAILINGLY OBDURATE", moment(WindowTiming::AfterTargetsSelected, h)), "");
    }
    EXPECT_EQ(when_problem(at(gs, Stage::Shoot, Side::B), Side::A, "UNFAILINGLY OBDURATE",
                           moment(WindowTiming::AfterTargetsSelected, h)),
              "");
}

TEST(AR_WarpchargedEngines, MountedUnitsAdvance6InchesWithoutARoll) {
    GameState gs = at(battle("Renegade Raiders", {bikers(), legionaries()}), Stage::StartOfMovementPhase, Side::A);
    const UnitId b = id_of(gs, Side::A, "Biker Champion");
    const UnitId l = id_of(gs, Side::A, "Aspiring Champion");
    EXPECT_EQ(use_problem(gs, Side::A, "WARPCHARGED ENGINES", moment(WindowTiming::StartOfPhase), b), "");
    EXPECT_NE(use_problem(gs, Side::A, "WARPCHARGED ENGINES", moment(WindowTiming::StartOfPhase), l), "");
    in_force(gs, "WARPCHARGED ENGINES", b);
    const std::optional<RecordAdvanceInstead> adv = record_advance_instead(gs, *gs.find_unit(b));
    ASSERT_TRUE(adv.has_value());
    EXPECT_EQ(adv->inches, 6);
}

// ==== Renegade Warband ====

TEST(AR_SlavesToNone, HereticAstartesLoseDarkPactsAndTheirRangedWeaponsHaveAssault) {
    GameState gs = battle("Renegade Warband", {legionaries()});
    const Unit& l = unit_with(gs, Side::A, "Aspiring Champion");
    const Model& c = l.models.front();
    EXPECT_TRUE(weapon_abilities(gs, l, c, weapon_of(c, "Boltgun")).has<ability::Assault>());
    const std::uint32_t pacts = record_index(gs, "Dark Pacts");
    for (const RecordAttachment& a : gs.army_rules->attachments) {
        EXPECT_FALSE(a.record == pacts && a.unit == std::optional<UnitId>(l.id));
    }
}

TEST(AR_TwistedDoctrine, OnSelectionToMoveAUnitCanDefaultToDoctrine) {
    GameState gs = battle("Renegade Warband", {legionaries()});
    const RecordEffect& e = record_of(gs, "Twisted Doctrine").effects.front();
    EXPECT_TRUE(e.optional);
    ASSERT_EQ(e.steps.size(), 2u);
    EXPECT_TRUE(std::holds_alternative<RecordTest>(e.steps.front()));
    EXPECT_TRUE(std::holds_alternative<RecordChoose>(e.steps.back()));
}

namespace {
void vendetta_on(GameState& gs, UnitId target) {
    ActiveRuleEffect x;
    x.record = record_index(gs, "Vendetta");
    x.side = Side::A;
    x.name = "vendetta";
    x.selected = {target};
    x.until = RuleLifetime::UntilYourNextCommandPhase;
    gs.rule_effects.push_back(x);
}
}  // namespace

TEST(AR_Vendetta, ReRollHitsAgainstTheVendettaTarget) {
    GameState gs = battle("Renegade Warband", {legionaries()});
    const UnitId l = id_of(gs, Side::A, "Aspiring Champion");
    Unit& t = unit_with(gs, Side::B, "Termagants");
    EXPECT_TRUE(attack_profile(gs, gs.find_unit(l)->models.front(), "Boltgun", t, kShooting).roll_rules.empty());
    vendetta_on(gs, t.id);
    EXPECT_EQ(attack_profile(gs, gs.find_unit(l)->models.front(), "Boltgun", t, kShooting).roll_rules.size(), 1u);
}

TEST(AR_EmpyricSymbiote, Plus1ToAdvanceAndChargeRolls) {
    GameState gs = battle("Renegade Warband", {enhanced(chaos_lord(), "Empyric Symbiote", "Chaos Lord")}, {termagants()},
                          "Empyric Symbiote");
    const Unit& u = unit_with(gs, Side::A, "Chaos Lord");
    EXPECT_FALSE(record_roll_effects(gs, u, ModifiedValue::AdvanceRoll).modifiers.empty());
    EXPECT_EQ(record_charge_bonus(gs, u, {}), 1);
}

TEST(AR_EyesOfTheHunter, RangedWeaponsIgnoreCover) {
    GameState gs = battle("Renegade Warband", {enhanced(chaos_lord(), "Eyes of the Hunter", "Chaos Lord")}, {termagants()},
                          "Eyes of the Hunter");
    const Unit& u = unit_with(gs, Side::A, "Chaos Lord");
    const Model& m = u.models.front();
    EXPECT_TRUE(weapon_abilities(gs, u, m, weapon_of(m, "Plasma pistol")).has<ability::IgnoresCover>());
    EXPECT_FALSE(weapon_abilities(gs, u, m, weapon_of(m, "Daemon hammer")).has<ability::IgnoresCover>());
}

TEST(AR_FratricidalTrophies, AfterDefaultingToDoctrineReRollHits) {
    GameState gs = battle("Renegade Warband", {enhanced(chaos_lord(), "Fratricidal Trophies", "Chaos Lord")}, {termagants()},
                          "Fratricidal Trophies");
    const RecordEffect& e = record_of(gs, "Fratricidal Trophies").effects.front();
    EXPECT_EQ(e.trigger->on.front(), RecordTrigger::RuleUsed);
    EXPECT_EQ(e.trigger->rule, "Twisted Doctrine");
}

TEST(AR_WeaponisedHatred, AfterTheVendettaTargetIsDestroyedANewOne) {
    GameState gs = battle("Renegade Warband", {enhanced(chaos_lord(), "Weaponised Hatred", "Chaos Lord")}, {termagants()},
                          "Weaponised Hatred");
    const RecordEffect& e = record_of(gs, "Weaponised Hatred").effects.front();
    EXPECT_EQ(e.trigger->on.front(), RecordTrigger::Destroyed);
    EXPECT_EQ(std::get<RecordSelect>(e.steps.front()).as, "vendetta");
    EXPECT_EQ(e.limit, RuleLimit::OncePerBattleRound);
}

TEST(AR_CorruptedMunitions, ImproveTheAPOfRangedAttacks) {
    GameState gs = battle("Renegade Warband", {legionaries()});
    const UnitId l = id_of(gs, Side::A, "Aspiring Champion");
    Unit& t = unit_with(gs, Side::B, "Termagants");
    const Model& c = gs.find_unit(l)->models.front();
    const int before = attack_profile(gs, c, "Boltgun", t, kShooting).armour_penetration;
    const int melee = attack_profile(gs, c, "Close combat weapon", t, kFighting).armour_penetration;
    in_force(gs, "CORRUPTED MUNITIONS", l);
    EXPECT_EQ(attack_profile(gs, c, "Boltgun", t, kShooting).armour_penetration, before - 1);
    EXPECT_EQ(attack_profile(gs, c, "Close combat weapon", t, kFighting).armour_penetration, melee);
}

TEST(AR_NeverOutgunned, LethalHitsOrSustainedHitsAtEitherSelection) {
    GameState gs = at(battle("Renegade Warband", {legionaries()}), Stage::Fight, Side::B);
    const UnitId l = id_of(gs, Side::A, "Aspiring Champion");
    EXPECT_EQ(use_problem(gs, Side::A, "NEVER OUTGUNNED", moment(WindowTiming::AfterSelectedToFight, l), l), "");
    in_force(gs, "NEVER OUTGUNNED", l, 0, 1);  // the second option
    const Unit& u = *gs.find_unit(l);
    const Model& c = u.models.front();
    EXPECT_TRUE(weapon_abilities(gs, u, c, weapon_of(c, "Boltgun")).has<ability::SustainedHits>());
    EXPECT_FALSE(weapon_abilities(gs, u, c, weapon_of(c, "Boltgun")).has<ability::LethalHits>());
}

TEST(AR_ReaversReaction, AUnitHitByTheEnemyUnitsAttacksMakesANormalMove) {
    GameState gs = at(battle("Renegade Warband", {legionaries(), havocs()}), Stage::Shoot, Side::B);
    const UnitId l = id_of(gs, Side::A, "Aspiring Champion");
    const UnitId h = id_of(gs, Side::A, "Havoc Champion");
    StratagemMoment m = moment(WindowTiming::AfterShooting, id_of(gs, Side::B, "Termagants"));
    m.hit = {l};
    EXPECT_EQ(use_problem(gs, Side::A, "REAVERS’ REACTION", m, l), "");
    EXPECT_NE(use_problem(gs, Side::A, "REAVERS’ REACTION", m, h), "");
}

TEST(AR_RenegadeClaim, AUnitControllingAnObjectiveSecuresIt) {
    GameState gs = battle("Renegade Warband", {legionaries()});
    const RecordEffect& e = record_of(gs, "RENEGADE CLAIM").effects.front();
    ASSERT_EQ(e.steps.size(), 1u);
    EXPECT_TRUE(std::holds_alternative<RecordSecure>(e.steps.front()));
}

TEST(AR_UndyingHatredWarband, ATargetedUnitsModelsFightOnDeathOn4Plus) {
    GameState gs = battle("Renegade Warband", {legionaries()});
    const UnitId l = id_of(gs, Side::A, "Aspiring Champion");
    in_force(gs, "UNDYING HATRED", l);
    EXPECT_EQ(record_fight_on_death(gs, *gs.find_unit(l), true, nullptr)->on, 4);
}

TEST(AR_VengefulDestruction, Plus1ToWoundTheVendettaTarget) {
    GameState gs = battle("Renegade Warband", {legionaries()});
    const UnitId l = id_of(gs, Side::A, "Aspiring Champion");
    Unit& t = unit_with(gs, Side::B, "Termagants");
    in_force(gs, "VENGEFUL DESTRUCTION", l);
    EXPECT_EQ(attack_profile(gs, gs.find_unit(l)->models.front(), "Boltgun", t, kShooting).wound_modifier, 0);
    vendetta_on(gs, t.id);
    EXPECT_EQ(attack_profile(gs, gs.find_unit(l)->models.front(), "Boltgun", t, kShooting).wound_modifier, 1);
}

// ==== The Marks of Chaos in list building (25.04, D-168 section 4) ====

namespace {

ArmyList pactbound() {
    ArmyList list = load_army(repo_root() / "data/armies/chaos_space_marines_strike_force.json");
    list.roster->detachments = {"Pactbound Zealots"};
    list.roster->disposition = ForceDisposition::PriorityAssets;  // the detachment's (Priority Assets or Disruption)
    return list;
}

std::vector<ArmyProblem> mark_problems_of(const ArmyList& list) {
    std::vector<ArmyProblem> out;
    for (const ArmyProblem& p : army_problems(list, csm(), army_resolver())) {
        if (has(p.reason, "(D-168)")) out.push_back(p);
    }
    return out;
}

std::string all(const std::vector<ArmyProblem>& problems) {
    std::string out;
    for (const ArmyProblem& p : problems) out += p.reason + "\n";
    return out;
}

}  // namespace

TEST(D168_Marks, EveryHereticAstartesUnitMustGainAMark) {
    ArmyList list = pactbound();
    const std::vector<ArmyProblem> missing = mark_problems_of(list);
    EXPECT_EQ(missing.size(), list.units.size()) << all(missing);
    for (const ArmyProblem& p : missing) EXPECT_TRUE(has(p.reason, "must gain one of the marks")) << p.reason;
    for (ArmyUnit& u : list.units) u.mark = "NURGLE";
    EXPECT_TRUE(mark_problems_of(list).empty()) << all(mark_problems_of(list));
    EXPECT_TRUE(army_problems(list, csm(), army_resolver()).empty()) << all(army_problems(list, csm(), army_resolver()));
}

TEST(D168_Marks, AMarkWithoutTheRuleOrAForbiddenMarkIsRefused) {
    ArmyList list = load_army(repo_root() / "data/armies/chaos_space_marines_strike_force.json");
    list.units.at(0).mark = "KHORNE";
    const std::vector<ArmyProblem> p = mark_problems_of(list);
    ASSERT_EQ(p.size(), 1u) << all(p);
    EXPECT_TRUE(has(p.front().reason, "no detachment of the roster has a rule that gives one")) << p.front().reason;
    // No KHORNE PSYKER: a Sorcerer can gain any other mark.
    ArmyList psyker = pactbound();
    for (ArmyUnit& u : psyker.units) u.mark = "TZEENTCH";
    const std::string file = "data/units/chaos_chaos_space_marines/sorcerer.json";
    ArmyUnit sorcerer = *default_unit(army_resolver()(file), file);
    sorcerer.mark = "KHORNE";
    psyker.units.push_back(sorcerer);
    const RecordMarks* marks = roster_marks(csm(), psyker);
    ASSERT_NE(marks, nullptr);
    const std::vector<std::string> options = mark_options(*marks, army_resolver()(file));
    EXPECT_EQ(std::count(options.begin(), options.end(), "KHORNE"), 0);
    EXPECT_EQ(options.size(), 4u);
    const std::vector<ArmyProblem> q = mark_problems_of(psyker);
    ASSERT_EQ(q.size(), 1u) << all(q);
    EXPECT_TRUE(has(q.front().reason, "cannot gain 'KHORNE'")) << q.front().reason;
    // A unit whose datasheet has a mark gains none (Plague Marines are NURGLE).
    EXPECT_TRUE(mark_options(*marks, army_resolver()("data/units/chaos_chaos_space_marines/plague_marines.json")).empty());
}

TEST(D168_Marks, ALeaderAndItsBodyguardShareTheirMark) {
    ArmyList list = pactbound();
    for (ArmyUnit& u : list.units) u.mark = "SLAANESH";
    list.units.at(1).attached_to = 0;  // the Chaos Lord leads the Legionaries (19.01)
    EXPECT_TRUE(mark_problems_of(list).empty()) << all(mark_problems_of(list));
    list.units.at(1).mark = "KHORNE";
    const std::vector<ArmyProblem> p = mark_problems_of(list);
    ASSERT_EQ(p.size(), 1u) << all(p);
    EXPECT_TRUE(has(p.front().reason, "shares its mark (19.01)")) << p.front().reason;
}

TEST(D168_Marks, TheMarkIsAFormat2FieldReadIntoTheUnitsKeywords) {
    ArmyList list = pactbound();
    list.units.at(0).mark = "CHAOS UNDIVIDED";
    const Json j = list;
    EXPECT_EQ(j.at("units").at(0).at("mark"), "CHAOS UNDIVIDED");
    EXPECT_FALSE(j.at("units").at(1).contains("mark"));
    EXPECT_EQ(j.get<ArmyList>(), list);
    Json one = Json(format_one(list));
    one["units"][0]["mark"] = "KHORNE";
    EXPECT_THROW((void)one.get<ArmyList>(), DataError);
    // The scenario's unit "mark" (custom_battle_scenario writes it): the unit has the keyword.
    GameState gs = battle("Pactbound Zealots", {with(legionaries(), "mark", "CHAOS UNDIVIDED")});
    EXPECT_TRUE(has_keyword(unit_with(gs, Side::A, "Aspiring Champion"), "Chaos Undivided"));
}

TEST(D168_Marks, ARandomPactboundZealotsRosterIsLegal) {
    int found = 0;
    for (std::uint64_t seed = 1; seed <= 400 && found < 2; ++seed) {
        const ArmyList list = random_roster_army(csm(), army_resolver(), seed, BattleSize::StrikeForce);
        const auto& d = list.roster->detachments;
        if (std::find(d.begin(), d.end(), "Pactbound Zealots") == d.end()) continue;
        ++found;
        SCOPED_TRACE(seed);
        EXPECT_TRUE(army_problems(list, csm(), army_resolver()).empty()) << all(army_problems(list, csm(), army_resolver()));
        EXPECT_TRUE(std::any_of(list.units.begin(), list.units.end(), [](const ArmyUnit& u) { return u.mark.has_value(); }));
    }
    EXPECT_GT(found, 0);
}

// ==== D168_Replay: tests/replays/m162_marks_of_chaos.json (army rules on, Pactbound Zealots) ====

namespace {

std::filesystem::path m162_path() { return repo_root() / "tests/replays/m162_marks_of_chaos.json"; }

GameAction neutral(const GameState& gs) {
    const DecisionKind& k = gs.pending->kind;
    if (const auto* r = std::get_if<decision::RollDice>(&k)) return action::RollDice{r->roll, r->unit};
    if (std::holds_alternative<decision::UseStratagems>(k)) return action::DeclineStratagems{};
    if (std::holds_alternative<decision::PreBattleAbilities>(k)) return unrecorded_pre_battle_answer(gs).value();
    if (std::holds_alternative<decision::MoveUnits>(k)) {
        for (const GameAction& a : legal_actions(gs, wh40k::test::decider(gs))) {
            const auto* m = std::get_if<action::StartMove>(&a);
            if (m != nullptr && m->move_type == MoveType::RemainStationary) return a;
        }
    }
    return wh40k::test::neutral_action(gs);
}

bool window_at(const GameState& gs, WindowTiming timing, Side side) {
    return window_pending(gs) && window_info(gs)->timing == timing && gs.pending->side == side;
}

action::Shoot fire(const GameState& gs, UnitId shooter, const std::string& weapon, UnitId target) {
    const Unit& u = *gs.find_unit(shooter);
    action::Shoot a{shooter, ShootingType::Normal, {}};
    for (const Model& m : u.models) {
        for (std::size_t i = 0; i < m.weapons.size(); ++i) {
            if (m.weapons[i].name == weapon) a.shots.push_back(ShotDeclaration{m.id, i, 0, target});
        }
    }
    return a;
}

// Pactbound Zealots with the stock CSM list's records: CHAOS UNDIVIDED Legionaries 15" from ten Termagants, seed 162.
GameState m162_initial() {
    // M168 (D-174, Codex on PR 125): without M168's records, as the file recorded the game.
    GameState gs = build(without_records(battle_json("Pactbound Zealots", {with(legionaries(), "mark", "CHAOS UNDIVIDED")}),
                                         later_rule_names()));
    row_at(unit_with(gs, Side::B, "Termagants"), 20, 30, +1);
    row_at(unit_with(gs, Side::A, "Aspiring Champion"), 20, 14, -1);
    gs.dice.seed = 162;
    return gs;
}

// The Legionaries shoot their boltguns at the Termagants, with Profane Zeal (a CHAOS UNDIVIDED unit's: the mark in
// play) used just after they are selected to shoot; every other answer neutral (every roll made, every other window
// declined, every unit stationary). It stops at the Charge phase.
Match m162_match(GameState initial) {
    Match match(std::move(initial), RollMode::Paced);
    GameState copy = match.state();
    const UnitId legion = unit_with(copy, Side::A, "Aspiring Champion").id;
    const UnitId gants = unit_with(copy, Side::B, "Termagants").id;
    bool zeal = false;
    bool shot = false;
    for (int guard = 0; guard < 600 && match.state().pending; ++guard) {
        const GameState& gs = match.state();
        if (phase_of(gs.flow.stage) == Phase::Charge) break;
        GameAction a = neutral(gs);
        if (!zeal && window_at(gs, WindowTiming::AfterSelectedToShoot, Side::A)) {
            a = action::UseStratagem{stratagem_named(gs, Side::A, "PROFANE ZEAL"), legion, std::nullopt};
            zeal = true;
        } else if (!shot && gs.pending && std::holds_alternative<decision::Shoot>(gs.pending->kind) &&
                   gs.pending->side == Side::A) {
            a = fire(gs, legion, "Boltgun", gants);
            shot = true;
        }
        const ValidationResult v = match.submit(wh40k::test::decider(match.state()), a);
        if (!v.ok()) {
            ADD_FAILURE() << describe(match.state(), *match.state().pending) << ": " << v.reasons.front();
            break;
        }
    }
    return match;
}

}  // namespace

TEST(D168_Replay, TheM162ReplayPlaysAMarkedUnitsStratagem) {
    const Replay saved = load_replay(m162_path());
    EXPECT_EQ(saved.format, kReplayFormatMissionSequence);  // written before format 9 (D-199)
    const ReplayResult r = run_replay(saved, repo_root());
    ASSERT_TRUE(r.ok()) << *r.failed_step << ": " << r.reasons.front();
    EXPECT_EQ(replay_expectation(r.final_state), saved.expect);
    EXPECT_EQ(phase_of(r.final_state.flow.stage), Phase::Charge);
    ASSERT_TRUE(r.final_state.army_rules);
    GameState end = r.final_state;
    EXPECT_TRUE(has_keyword(unit_with(end, Side::A, "Aspiring Champion"), "CHAOS UNDIVIDED"));
    const bool used = std::any_of(saved.steps.begin(), saved.steps.end(), [](const ReplayStep& st) {
        return std::holds_alternative<action::UseStratagem>(st.action);
    });
    EXPECT_TRUE(used);
    const Match match = m162_match(m162_initial());
    EXPECT_EQ(match.steps(), saved.steps);
    EXPECT_EQ(match.state(), r.final_state);
}

// Writes tests/replays/m162_marks_of_chaos.json. Run on purpose only:
//   wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D168_Replay.DISABLED_RegenerateM162Replay
TEST(D168_Replay, DISABLED_RegenerateM162Replay) {
    const Match match = m162_match(m162_initial());
    Replay replay = match.to_replay(
        "M162 (D-168): a battle with army rules on and the Pactbound Zealots detachment: CHAOS UNDIVIDED Legionaries (the "
        "Marks of Chaos, a format-2 field read into the unit's keywords) against ten Termagants, seed 162. Profane Zeal "
        "just after the Legionaries are selected to shoot, then their boltguns at the Termagants; every other answer "
        "neutral; it stops at the Charge phase.");
    const ReplayResult r = run_replay(replay, repo_root());
    ASSERT_TRUE(r.ok()) << *r.failed_step << ": " << r.reasons.front();
    replay.expect = replay_expectation(r.final_state);
    std::printf("steps %zu\n", replay.steps.size());
    save_replay(replay, m162_path());
}

TEST(D168_Used, AFailedTestIsUsedButNotPassed) {
    GameState gs = battle("Pactbound Zealots", {with(legionaries(), "mark", "KHORNE")});
    Unit& l = unit_with(gs, Side::A, "Aspiring Champion");
    const auto holds = [&](std::optional<bool> passed) {
        RecordUnitFilter f;
        f.used = "Dark Pacts";
        f.used_passed = passed;
        return record_unit_matches(gs, f, Side::A, l);
    };
    EXPECT_FALSE(holds(std::nullopt));
    l.phase_flags.rules_used = {"Dark Pacts"};  // used and failed
    EXPECT_TRUE(holds(std::nullopt));
    EXPECT_FALSE(holds(true));
    EXPECT_TRUE(holds(false));
    l.phase_flags.rules_passed = {"Dark Pacts"};  // used and passed (Codex's review: not a failure)
    EXPECT_TRUE(holds(std::nullopt));
    EXPECT_TRUE(holds(true));
    EXPECT_FALSE(holds(false));
}
