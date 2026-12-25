// M164 (D-170): the Chaos Space Marines' datasheet abilities (batch 4.2): 85 records in
// data/rules/chaos_chaos_space_marines/ (the datasheets' and their wargear's abilities, the Crucible's champions, Karanak's
// Pack Leader, the leaders' bodyguard lists); five texts wait for M168 (Brutal Example, Malign Sacrifice, Raider's Due,
// Mutated Bodyguard, Crown of Worms). The record forms they needed (D-170): "led" and "chosen" in a filter, a unit
// that destroyed a unit this phase, a trigger's "if": {"unit": ...}, "who": "trigger", "units": "self" on ends_move, a
// selection's "once_each", a Leadership re-roll, a step's "if_option", a D modifier as an attack is allocated, an
// optional rule_used rule in a window just after the rule, "armed" models, and the hand-written "bodyguard_lists".

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/data/army_list.hpp"
#include "core/data/load_error.hpp"
#include "core/data/rule_records.hpp"
#include "core/data/rules_inventory.hpp"
#include "core/engine/engine.hpp"
#include "core/engine/internal.hpp"
#include "core/engine/replay.hpp"
#include "core/model/keywords.hpp"
#include "core/rules/attacks.hpp"
#include "core/rules/characteristics.hpp"
#include "core/rules/core_abilities.hpp"
#include "core/rules/record_effects.hpp"
#include "core/rules/record_stratagems.hpp"
#include "core/rules/weapon_abilities.hpp"
#include "core/serialization/engine_json.hpp"
#include "core/serialization/json.hpp"
#include "core/state/decision.hpp"
#include "core/state/game_state.hpp"
#include "core/state/rule_record.hpp"
#include "core/state/rule_uses.hpp"
#include "core/state/triggered_rules.hpp"
#include "support/army_fixtures.hpp"
#include "support/army_rules_helpers.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using wh40k::test::attack_profile;
using wh40k::test::build;
using wh40k::test::csm_strike_force;
using wh40k::test::model_of;
using wh40k::test::repo_root;
using wh40k::test::small_battle;
using wh40k::test::unit_json;
using wh40k::test::unit_with;
using wh40k::test::weapon_of;
using wh40k::test::with_stock_rules;
using Json = nlohmann::json;

namespace {

const std::string kCsm = "chaos_chaos_space_marines/";

Json csm(const std::string& file, const std::vector<wh40k::test::ModelsJson>& models, float x) {
    return unit_json(kCsm + file + ".json", models, x);
}

Json legionaries(float x = 30.0f) {
    return csm("legionaries", {{"Aspiring Champion", 1, {"Close combat weapon", "Bolt pistol", "Boltgun"}},
                               {"Legionary w/ boltgun", 4, {"Boltgun", "Bolt pistol", "Close combat weapon"}}},
               x);
}
Json cultists(float x = 20.0f) {
    return csm("cultist_mob", {{"Cultist Champion", 1, {"Brutal assault weapon", "Autopistol"}},
                               {"Cultist w/ autopistol and brutal assault weapon", 9, {"Autopistol", "Brutal assault weapon"}}},
               x);
}
Json termagants(float x = 20.0f) {
    return unit_json("tyranids/termagants.json", {{"Termagants", 10, {"Fleshborer", "Chitinous claws and teeth"}}}, x);
}
Json carnifex(float x = 40.0f) {
    return unit_json("tyranids/carnifexes.json",
                     {{"Carnifex", 1, {"Chitinous claws and teeth", "Carnifex scything talons", "Carnifex extra scything talons"}}}, x);
}
Json leading(Json unit, std::size_t bodyguard) {
    unit["attached_to"] = bodyguard;
    unit.erase("formation");
    return unit;
}

// The stock CSM list with the scenario's own units added, so the inventory holds their datasheets' rules (D-147).
ArmyList list_with(const std::vector<Json>& units) {
    ArmyList list = csm_strike_force();
    for (const Json& u : units) {
        ArmyUnit au;
        au.unit_file = u.at("unit_file").get<std::string>();
        for (const Json& m : u.at("models")) {
            au.models.push_back(ArmyModelGroup{m.at("type").get<std::string>(), m.at("count").get<int>(),
                                               m.at("weapons").get<std::vector<std::string>>()});
        }
        list.units.push_back(au);
    }
    return list;
}

GameState battle(const std::vector<Json>& a, const std::vector<Json>& b = {termagants()}) {
    Json scenario = small_battle(a, b);
    scenario["points_limit"] = 2000;
    return build(with_stock_rules(std::move(scenario), list_with(a)));
}

std::optional<std::uint32_t> find_record(const GameState& gs, const std::string& name) {
    for (std::uint32_t i = 0; i < gs.army_rules->records.size(); ++i) {
        if (gs.army_rules->records[i].key.name == name) return i;
    }
    return std::nullopt;
}

std::uint32_t record_index(const GameState& gs, const std::string& name) {
    const auto i = find_record(gs, name);
    if (!i) throw std::logic_error("no record " + name);
    return *i;
}

const RuleRecord& record_of(const GameState& gs, const std::string& name) {
    return gs.army_rules->records.at(record_index(gs, name));
}

void in_force(GameState& gs, const std::string& name, std::optional<UnitId> unit, std::uint32_t effect = 0,
              std::optional<std::uint32_t> option = std::nullopt, Side side = Side::A) {
    ActiveRuleEffect x;
    x.record = record_index(gs, name);
    x.effect = effect;
    x.side = side;
    x.unit = unit;
    x.option = option;
    gs.rule_effects.push_back(x);
}

Json record_json(const std::string& file) {
    return read_json_file(repo_root() / "data/rules/chaos_chaos_space_marines" / (file + ".json"));
}
RuleRecord parsed(const std::string& file) { return parse_rule_record(record_json(file), file); }

std::string record_refusal(const Json& record) {
    try {
        (void)parse_rule_record(record, "test");
    } catch (const DataError& e) {
        return e.what();
    }
    return "accepted";
}

bool has(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

const AttackContext kShooting{AttackType::Shooting};
const AttackContext kFighting{AttackType::Fighting};

int value_shift(const GameState& gs, const Unit& unit, const Model& m, ModifiedValue v,
                std::optional<WeaponKind> kind = std::nullopt) {
    int out = 0;
    for (const Modifier& x : record_characteristic_effects(gs, unit, m, v, kind).modifiers) {
        if (x.op == ModifierOp::Add) out += x.amount.fixed_value();
        if (x.op == ModifierOp::Subtract) out -= x.amount.fixed_value();
    }
    return out;
}

bool rerolls(const GameState& gs, const Unit& unit, RecordRoll roll) {
    return !record_roll_rules(gs, unit, nullptr, roll).empty();
}

bool granted_ability(const Model& m, const std::string& name) {
    return std::any_of(m.granted.begin(), m.granted.end(),
                       [&](const GrantedRule& g) { return g.ability && g.ability->name == name; });
}

RecordTrigger trigger_of(const RecordEffect& e) { return e.trigger->on.front(); }

template <class T>
const T& step(const RecordEffect& e, std::size_t i) {
    return std::get<T>(e.steps.at(i));
}
template <class T>
const T& block(const RecordEffect& e, std::size_t i = 0) {
    return std::get<T>(e.blocks.at(i));
}

}  // namespace

// ==== The survey: every M164 row is applied but the five that wait ====

TEST(D170_Survey, EveryM164RowIsAppliedByItsRecord) {
    const Json survey = read_json_file(repo_root() / "docs/dev/coverage/batch42_survey.json");
    const Json report = read_json_file(repo_root() / "docs/dev/coverage/army_rules.json");
    std::map<std::string, std::string> status;
    for (const Json& entry : report.at("catalogues")) {
        if (entry.at("catalogue").get<std::string>().find("chaos_space_marines") == std::string::npos) continue;
        for (const Json& r : entry.at("rules")) status[r.at("hash").get<std::string>()] = r.at("status").get<std::string>();
    }
    // M168 (D-174) applied the five that waited (Brutal Example, Malign Sacrifice, Raider's Due, Mutated Bodyguard and
    // Crown of Worms, M163's row).
    const std::set<std::string> waiting{};
    int rows = 0;
    int applied = 0;
    for (const Json& row : survey.at("rows")) {
        if (row.at("record") != "M164") continue;
        ++rows;
        const std::string name = row.at("name").get<std::string>();
        SCOPED_TRACE(name);
        const std::string hash = row.at("hash").get<std::string>();
        ASSERT_EQ(status.count(hash), 1u);
        const bool waits = waiting.count(name) != 0;
        EXPECT_EQ(status.at(hash), waits ? "not_applied" : (status.at(hash) == "hand_written" ? "hand_written" : "record"));
        if (!waits) ++applied;
    }
    EXPECT_GT(rows, 0);
    EXPECT_EQ(rows - applied, 0);
}

TEST(D170_Survey, EveryRecordOfTheMilestoneLoadsAndIsWrittenBackExactly) {
    const std::vector<std::string> files{
        "agent_of_discord", "airborne_predator", "architect_of_ruin", "ascended_daemon", "attached_unit_nemesis_claw",
        "attached_unit_red_corsairs_raiders", "bestial_raiders", "blood_surge", "bringers_of_change", "brutal_raider",
        "choice_samples", "chosen_marauders", "corrupt_machine_spirits", "cruel_hunter", "crushing_charge",
        "cursed_flames", "daemonforge", "daemonic_destruction", "daemonic_ordnance", "daemonkin",
        "damaged_1_4_wounds_remaining", "damaged_1_6_wounds_remaining", "dark_ascension", "dark_blessing", "dark_destiny",
        "dark_ritual", "dark_zealotry", "death_hex", "demagogue", "devoted_to_destruction", "enhanced_warriors",
        "enrage_machine_spirits", "faithful_flock", "fearsome", "fiery_faith", "fleet_command", "for_the_dark_gods",
        "formidably_resilient", "gift_of_chaos", "gift_of_chaos_crucible", "hamadryas_knowledge", "head_taker",
        "headlong_destruction", "herald_of_the_apocalypse", "howling_horde", "indentured_daemon_engines",
        "infused_with_the_blessings_of_nurgle", "leader_fabius_bile", "lord_of_badab", "lord_of_chaos_daemon_prince",
        "marked_by_the_dark_gods", "master_of_mechanisms", "mind_breaking_mutations", "murderous_charge", "pack_leader",
        "plunder", "prescience", "rapid_assault", "reorder_reality", "sacrificial_dagger", "scuttling_walker",
        "self_repair", "siege_crawler", "skulking_nightmare", "soul_eater", "spirit_thief", "surgeon_acolyte",
        "terrifying_assault", "terrifying_crescendo", "the_warmaster", "trophy_taker", "trophy_takers",
        "twisted_defence_force", "unholy_bloodshed", "unholy_mechanisms", "visions_of_suffering", "warp_rift_firepower",
        "warp_sighted_butcher", "warp_strike", "warpsmith", "warptime",
        // the hull datasheets' (D-170 section 4)
        "assault_ramp", "annihilator", "destructor", "malevolent_locus"};
    EXPECT_EQ(files.size(), 85u);
    for (const std::string& file : files) {
        SCOPED_TRACE(file);
        const Json j = record_json(file);
        EXPECT_EQ(Json(parse_rule_record(j, file)), j);
    }
}

// ==== The record format (D-170) ====

TEST(D170_Reader, TheNewFormsRead) {
    EXPECT_TRUE(parsed("cruel_hunter").effects.front().when == RecordWhen::Led);
    const RuleRecord warmaster = parsed("the_warmaster");
    ASSERT_TRUE(warmaster.effects.at(1).while_unit.has_value());
    EXPECT_EQ(warmaster.effects.at(1).while_unit->chosen_as, "warmaster");
    EXPECT_EQ(warmaster.effects.at(1).while_unit->chosen_option, 1u);
    const RuleRecord soul = parsed("soul_eater");
    ASSERT_TRUE(soul.effects.front().trigger->unit_if.has_value());
    EXPECT_EQ(soul.effects.front().trigger->unit_if->this_phase, std::vector<RecordEvent>{RecordEvent::DestroyedUnit});
    EXPECT_TRUE(soul.reads_destroyed_unit);
    EXPECT_EQ(parsed("reorder_reality").effects.front().who, RecordWho::Trigger);
    EXPECT_TRUE(parsed("plunder").effects.front().trigger->self);
    EXPECT_TRUE(step<RecordSelect>(parsed("master_of_mechanisms").effects.front(), 0).once_each);
    EXPECT_EQ(block<RecordReroll>(parsed("fiery_faith").effects.front()).roll, RecordRoll::Leadership);
    EXPECT_EQ(parsed("choice_samples").effects.front().step_option, (std::vector<std::uint32_t>{0, 1, 2}));
    const RuleRecord halved_record = parsed("formidably_resilient");
    const RecordModify& halved = block<RecordModify>(halved_record.effects.front());
    EXPECT_EQ(halved.modifier.op, ModifierOp::Divide);
    EXPECT_EQ(parsed("devoted_to_destruction").effects.front().models->armed_at_least, 2);
    EXPECT_EQ(block<RecordHandWritten>(parsed("leader_fabius_bile").effects.front()).name, kBodyguardLists);
    EXPECT_TRUE(parsed("unholy_bloodshed").effects.front().optional);
}

TEST(D170_Reader, MalformedFormsAreRefusedWithTheirReason) {
    const auto refused = [](const Json& j) { EXPECT_NE(record_refusal(j), "accepted") << j.dump(); };
    Json j = record_json("reorder_reality");
    j["effects"][0]["decision"] = "optional";
    refused(j);  // "who": "trigger" is a targeted rule's passive effect
    j = record_json("reorder_reality");
    j["effects"][0]["when"]["on"] = "has_shot";
    refused(j);
    j = record_json("plunder");
    j["effects"][0]["when"]["phase"] = "shooting";
    j["effects"][0]["when"]["on"] = "has_shot";
    refused(j);  // "units": "self" is an ends_move trigger's
    j = record_json("choice_samples");
    j["effects"][0]["do"][1].erase("if_option");
    j["effects"][0]["do"][0] = Json{{"cp", 1}};
    j["effects"][0]["do"][2]["if_option"] = 1;
    refused(j);  // "if_option" needs a choice first
    j = record_json("formidably_resilient");
    j["effects"][0]["do"][0]["modify"]["value"] = "A";
    refused(j);  // a divided characteristic as an attack is allocated is its D
    j = record_json("leader_fabius_bile");
    j["effects"][0]["decision"] = "optional";
    refused(j);  // bodyguard lists are a passive effect's only block
    j = record_json("fiery_faith");
    j["effects"][0]["do"][0]["reroll"]["dice"] = "ones";
    refused(j);  // a Leadership test is re-rolled whole
}

// ==== The filter parts and triggers (D-170) ====

// 19.01: a support unit leads its bodyguard unit too (Master of Executions is a support unit).
TEST(D170_Filters, LedReadsAnAttachedLeaderOrSupportUnit) {
    GameState gs = battle({legionaries(), leading(csm("master_of_executions",
                                                         {{"Master of Executions", 1, {"Axe of dismemberment", "Bolt pistol"}}},
                                                         30.0f),
                                                     0)});
    RecordUnitFilter led;
    led.led = true;
    EXPECT_TRUE(record_unit_matches(gs, led, Side::A, unit_with(gs, Side::A, "Aspiring Champion")));
    GameState alone = battle({legionaries()});
    EXPECT_FALSE(record_unit_matches(alone, led, Side::A, unit_with(alone, Side::A, "Aspiring Champion")));
}

TEST(D170_Filters, DestroyedUnitThisPhaseIsAFlagOfThePhase) {
    GameState gs = battle({legionaries()});
    Unit& l = unit_with(gs, Side::A, "Aspiring Champion");
    RecordUnitFilter f;
    f.this_phase = {RecordEvent::DestroyedUnit};
    EXPECT_FALSE(record_unit_matches(gs, f, Side::A, l));
    l.phase_flags.destroyed_unit = true;
    EXPECT_TRUE(record_unit_matches(gs, f, Side::A, l));
    EXPECT_EQ(Json(l.phase_flags).get<UnitPhaseFlags>(), l.phase_flags);
}

TEST(D170_Filters, ArmedCountsTheModelsListedWeapons) {
    Json two = csm("helbrute", {{"Helbrute", 1, {"Helbrute fist", "Helbrute hammer"}}}, 30.0f);
    Json one = csm("helbrute", {{"Helbrute", 1, {"Helbrute fist", "Multi-melta"}}}, 40.0f);
    GameState gs = battle({two, one});
    const RuleRecord& r = record_of(gs, "Devoted to Destruction");
    std::vector<const Unit*> brutes;
    for (const Unit& u : gs.units) {
        if (u.side == Side::A && u.name == "Helbrute") brutes.push_back(&u);
    }
    ASSERT_EQ(brutes.size(), 2u);
    EXPECT_TRUE(record_model_matches(*r.effects.front().models, *brutes[0], brutes[0]->models.front()));
    EXPECT_FALSE(record_model_matches(*r.effects.front().models, *brutes[1], brutes[1]->models.front()));
}

TEST(D170_Json, TheNewStateFieldsRoundTripAndAreWrittenOnlyWhenSet) {
    RuleResolution res;
    EXPECT_FALSE(Json(res).contains("chosen"));
    res.chosen = 2;
    EXPECT_EQ(Json(res).at("chosen"), 2);
    EXPECT_EQ(Json(res).get<RuleResolution>(), res);
    EXPECT_EQ(window_timing_from_name("AfterRuleUsed"), WindowTiming::AfterRuleUsed);
}

// ==== Bodyguard lists (D-170): the leaders' Leader lists already name the units these sentences add ====

TEST(D170_BodyguardLists, EveryLeaderOfLegionariesAlsoListsRedCorsairsAndTheNonEpicOnesNemesisClaw) {
    const Json offer = read_json_file(repo_root() / "data/catalogues/chaos_chaos_space_marines.json");
    int leaders = 0;
    for (const Json& d : offer.at("datasheets")) {
        if (!d.contains("path")) continue;
        const Json sheet = read_json_file(repo_root() / d.at("path").get<std::string>());
        if (!sheet.contains("bodyguards")) continue;
        const auto names = sheet.at("bodyguards").get<std::vector<std::string>>();
        const auto lists = [&](const std::string& n) { return std::find(names.begin(), names.end(), n) != names.end(); };
        if (!lists("Legionaries")) continue;
        ++leaders;
        SCOPED_TRACE(sheet.at("name").get<std::string>());
        EXPECT_TRUE(lists("Red Corsairs Raiders"));
        const auto kw = sheet.at("keywords").get<std::vector<std::string>>();
        const bool epic = std::find(kw.begin(), kw.end(), "Epic Hero") != kw.end();  // the data's own case
        if (!epic) EXPECT_TRUE(lists("Nemesis Claw"));
    }
    EXPECT_GT(leaders, 5);
}

TEST(AR_AttachedUnit, NemesisClawsAndRedCorsairsListsAreTheLeadersOwn) {
    GameState gs = battle({csm("red_corsairs_raiders",
                               {{"Red Corsairs Raider Champion", 1, {"Boltgun", "Reaver's blade", "Bolt pistol"}},
                                {"Red Corsairs Raider", 4, {"Boltgun", "Bolt pistol", "Reaver's blade"}}},
                               30.0f)});
    const RuleRecord& r = record_of(gs, "Attached Unit");
    EXPECT_EQ(block<RecordHandWritten>(r.effects.front()).name, kBodyguardLists);
    EXPECT_EQ(parsed("attached_unit_nemesis_claw").effects.front().blocks.size(), 1u);
}

TEST(AR_LeaderFabiusBile, TheBodyguardListIsTheDatasheets) {
    const RuleRecord r = parsed("leader_fabius_bile");
    EXPECT_EQ(block<RecordHandWritten>(r.effects.front()).name, kBodyguardLists);
    const Json fabius = read_json_file(repo_root() / "data/units/chaos_chaos_space_marines/fabius_bile.json");
    const auto names = fabius.at("bodyguards").get<std::vector<std::string>>();
    EXPECT_NE(std::find(names.begin(), names.end(), "Legionaries"), names.end());
    EXPECT_EQ(std::find(names.begin(), names.end(), "Nemesis Claw"), names.end());
}

// ==== Characters ====

TEST(AR_TheWarmaster, OneOfThreeAurasChosenEachCommandPhase) {
    const RuleRecord r = parsed("the_warmaster");
    ASSERT_EQ(r.effects.size(), 4u);
    EXPECT_EQ(trigger_of(r.effects.at(0)), RecordTrigger::CommandPhase);
    EXPECT_EQ(step<RecordChoose>(r.effects.at(0), 0).options, 3u);
    for (std::uint32_t i = 1; i <= 3; ++i) {
        EXPECT_EQ(r.effects.at(i).when, RecordWhen::Aura);
        EXPECT_EQ(r.effects.at(i).while_unit->chosen_option, i);
    }
    GameState gs = battle({csm("abaddon_the_despoiler", {{"Abaddon the Despoiler", 1, {"Talon of Horus", "Drach'nyen"}}}, 30.0f),
                           legionaries(34.0f)});
    const Unit& l = unit_with(gs, Side::A, "Aspiring Champion");
    const std::uint32_t warmaster = record_index(gs, "The Warmaster");
    const auto paragon = [&] {  // the stock list's Focus of Hatred re-rolls hits too: only The Warmaster's are read
        const auto refs = record_roll_rules(gs, l, nullptr, RecordRoll::Hit);
        return std::any_of(refs.begin(), refs.end(), [&](const RuleBlockRef& r) { return r.record == warmaster; });
    };
    EXPECT_FALSE(paragon());
    ActiveRuleEffect chosen;
    chosen.record = warmaster;
    chosen.effect = 0;
    chosen.side = Side::A;
    chosen.unit = unit_with(gs, Side::A, "Abaddon the Despoiler").id;
    chosen.option = 0;
    chosen.name = "warmaster";
    gs.rule_effects.push_back(chosen);
    EXPECT_TRUE(paragon());  // Paragon of Hatred
    gs.rule_effects.back().option = 1;
    EXPECT_FALSE(paragon());
    // Lord of the Traitor Legions: a rule's Leadership and Battle-shock tests re-rolled (Codex on PR 121: a Battle-shock
    // test that Shadow in the Warp causes too, not only the Battle-shock step's).
    EXPECT_FALSE(record_leadership_reroll(gs, l, true));
    gs.rule_effects.back().option = 2;
    EXPECT_TRUE(record_leadership_reroll(gs, l, true));
    EXPECT_TRUE(record_leadership_reroll(gs, l, false));
}

TEST(AR_DarkDestiny, AnUnmodifiedPactTestOf7PlusGains1CP) {
    const RuleRecord r = parsed("dark_destiny");
    EXPECT_EQ(trigger_of(r.effects.front()), RecordTrigger::RuleUsed);
    EXPECT_EQ(r.effects.front().trigger->result_at_least, 7);
    EXPECT_EQ(step<RecordCp>(r.effects.front(), 0).amount, 1);
}

TEST(AR_AgentOfDiscord, EnemyStratagemsWithin12CostOneMoreOncePerTurn) {
    const RecordEffect e = parsed("agent_of_discord").effects.front();
    EXPECT_EQ(trigger_of(e), RecordTrigger::StratagemTargets);
    EXPECT_TRUE(e.cost_opponent);
    EXPECT_EQ(e.stratagem_cost, 1);
    EXPECT_EQ(e.limit, RuleLimit::OncePerTurn);
}

TEST(AR_ArchitectOfRuin, AHatedFoeSelectedAndWoundRerollsAgainstIt) {
    const RuleRecord r = parsed("architect_of_ruin");
    EXPECT_EQ(step<RecordSelect>(r.effects.at(0), 0).as, "hated_foe");
    EXPECT_EQ(trigger_of(r.effects.at(1)), RecordTrigger::Destroyed);
    EXPECT_EQ(block<RecordReroll>(r.effects.at(2)).roll, RecordRoll::Wound);
    EXPECT_EQ(block<RecordReroll>(r.effects.at(2)).dice, RecordDice::Any);
}

TEST(AR_HeadlongDestruction, APImprovedAgainstTheClosestTarget) {
    const RuleRecord m_record = parsed("headlong_destruction");
    const RecordModify& m = block<RecordModify>(m_record.effects.front());
    EXPECT_TRUE(m.attacks.closest);
    EXPECT_EQ(m.value, ModifiedValue::ArmourPenetration);
}

TEST(AR_AscendedDaemon, OneHitAndOneWoundRollReRolledEachPhase) {
    const RuleRecord r = parsed("ascended_daemon");
    ASSERT_EQ(r.effects.size(), 2u);
    EXPECT_EQ(block<RecordReroll>(r.effects.at(0)).dice, RecordDice::One);
    EXPECT_EQ(block<RecordReroll>(r.effects.at(1)).roll, RecordRoll::Wound);
    EXPECT_EQ(r.effects.at(0).limit, RuleLimit::OncePerPhase);
}

TEST(AR_DarkBlessing, HereticAstartesInfantryWithin6HaveCover) {
    GameState gs = battle({csm("heretic_astartes_daemon_prince",
                               {{"Heretic Astartes Daemon Prince", 1, {"Hellforged weapons", "Infernal cannon"}}}, 30.0f),
                           legionaries(36.0f)});
    const Unit& l = unit_with(gs, Side::A, "Aspiring Champion");
    EXPECT_TRUE(record_cover(gs, l));
}

TEST(AR_LordOfChaos, TheDaemonPrinceIsALoneOperativeNearInfantry) {
    const RecordEffect e = parsed("lord_of_chaos_daemon_prince").effects.front();
    EXPECT_EQ(block<RecordGrant>(e).core_ability->name, "Lone Operative");
    ASSERT_TRUE(e.while_unit.has_value());
    EXPECT_EQ(e.while_unit->near.front().keywords, (std::vector<std::string>{"HERETIC ASTARTES", "INFANTRY"}));
}

TEST(AR_DaemonicDestruction, A4PlusPerWoundRemainingUpTo6MortalWounds) {
    const RecordEffect e = parsed("daemonic_destruction").effects.front();
    EXPECT_EQ(trigger_of(e), RecordTrigger::EndsChargeMove);
    EXPECT_EQ(step<RecordPool>(e, 1).max_mortal_wounds, 6);
}

TEST(AR_HamadryasKnowledge, ANormalMoveOfD3Plus3AfterAnEnemyEndsAMoveWithin8) {
    const RecordEffect e = parsed("hamadryas_knowledge").effects.front();
    EXPECT_EQ(trigger_of(e), RecordTrigger::EndsMove);
    EXPECT_EQ(e.limit, RuleLimit::OncePerBattleRound);
    EXPECT_EQ(step<RecordMoveStep>(e, 0).up_to, parse_dice_expr("D3+3"));
}

TEST(AR_LordOfBadab, InfantryWithin6NotBattleShockedGainOC) {
    GameState gs = battle({csm("huron_blackheart",
                               {{"Huron Blackheart", 1, {"Tyrant's Claw heavy flamer", "Tyrant's Claw and exalted power weapon"}}},
                               30.0f),
                           legionaries(36.0f)});
    Unit& l = unit_with(gs, Side::A, "Aspiring Champion");
    EXPECT_EQ(value_shift(gs, l, l.models.front(), ModifiedValue::ObjectiveControl), 1);
    l.battle_shocked = true;
    EXPECT_EQ(value_shift(gs, l, l.models.front(), ModifiedValue::ObjectiveControl), 0);
}

TEST(AR_HeadTaker, LeadingAUnitItsChargeIsA4PlusMortalWoundPerModel) {
    const RecordEffect e = parsed("head_taker").effects.front();
    EXPECT_EQ(trigger_of(e), RecordTrigger::EndsChargeMove);
    EXPECT_TRUE(e.trigger->unit_if->led);
    EXPECT_EQ(step<RecordPool>(e, 1).on, 4);
}

TEST(AR_HeraldOfTheApocalypse, BelowStrengthEnemyUnitsWithin6TakeBattleShockTests) {
    const RecordEffect e = parsed("herald_of_the_apocalypse").effects.front();
    EXPECT_EQ(e.when, RecordWhen::Aura);
    EXPECT_TRUE(std::holds_alternative<RecordBattleShockStep>(e.blocks.front()));
}

TEST(AR_IndenturedDaemonEngines, VashtorrIsALoneOperativeNearDaemonVehicles) {
    const RecordEffect e = parsed("indentured_daemon_engines").effects.front();
    EXPECT_EQ(block<RecordGrant>(e).core_ability->name, "Lone Operative");
}

TEST(AR_UnholyMechanisms, DaemonVehiclesWithin6GainStrength) {
    const RecordEffect e = parsed("unholy_mechanisms").effects.front();
    EXPECT_EQ(e.when, RecordWhen::Aura);
    EXPECT_EQ(block<RecordModify>(e).value, ModifiedValue::Strength);
}

TEST(AR_ReorderReality, AnEnemyUnitWithin18TargetingVashtorrSubtracts1AndIsHazardous) {
    const RecordEffect e = parsed("reorder_reality").effects.front();
    EXPECT_EQ(trigger_of(e), RecordTrigger::Targeted);
    EXPECT_EQ(e.who, RecordWho::Trigger);
    EXPECT_EQ(e.lifetime, RuleLifetime::Phase);
    EXPECT_TRUE(std::holds_alternative<ability::Hazardous>(*block<RecordGrant>(e, 1).weapon_ability));
}

TEST(AR_Damaged, 1To4And1To6WoundsRemainingSubtract1FromHits) {
    GameState gs = battle({csm("defiler",
                               {{"Defiler", 1,
                                 {"Shearing claws", "Heavy missile launcher", "Hades battle cannon", "Heavy baleflamer",
                                  "Excruciator cannon"}}},
                               30.0f)});
    Unit& d = unit_with(gs, Side::A, "Defiler");
    Unit& t = unit_with(gs, Side::B, "Termagants");
    EXPECT_EQ(attack_profile(gs, d.models.front(), "Shearing claws", t, kFighting).hit_modifier, 0);
    d.models.front().wounds_remaining = 6;
    EXPECT_EQ(attack_profile(gs, d.models.front(), "Shearing claws", t, kFighting).hit_modifier, -1);
    EXPECT_EQ(parsed("damaged_1_4_wounds_remaining").effects.front().wounds_to, 4);
}

TEST(AR_DarkZealotry, LedByTheDarkApostleMeleeWoundsPlus1) {
    GameState gs = battle({legionaries(), leading(csm("dark_apostle",
                                                         {{"Dark Apostle", 1, {"Accursed crozius", "Bolt pistol"}},
                                                          {"Dark Disciple", 2, {"Close combat weapon"}}},
                                                         30.0f),
                                                     0)});
    Unit& l = unit_with(gs, Side::A, "Aspiring Champion");
    Unit& t = unit_with(gs, Side::B, "Termagants");
    EXPECT_EQ(attack_profile(gs, l.models.front(), "Close combat weapon", t, kFighting).wound_modifier, 1);
    EXPECT_EQ(attack_profile(gs, l.models.front(), "Boltgun", t, kShooting).wound_modifier, 0);
}

TEST(AR_Demagogue, OncePerBattleABattleShockedUnitWithin12IsNotBattleShocked) {
    const RecordEffect e = parsed("demagogue").effects.front();
    EXPECT_EQ(e.limit, RuleLimit::OncePerBattle);
    EXPECT_EQ(e.trigger->phases.size(), 5u);
    EXPECT_TRUE(std::holds_alternative<RecordEndBattleShock>(e.steps.at(1)));
}

TEST(AR_EnhancedWarriors, TheBodyguardGainsSAndTForTheBattle) {
    const RecordEffect e = parsed("enhanced_warriors").effects.front();
    EXPECT_EQ(e.lifetime, RuleLifetime::Battle);
    EXPECT_TRUE(e.models->bodyguard);
    EXPECT_EQ(e.blocks.size(), 2u);
}

TEST(AR_SurgeonAcolyte, OncePerTurnAnAllocatedAttacksDamageIs0) {
    const RecordEffect e = parsed("surgeon_acolyte").effects.front();
    EXPECT_EQ(trigger_of(e), RecordTrigger::AttackAllocated);
    EXPECT_EQ(e.limit, RuleLimit::OncePerTurn);
    EXPECT_TRUE(e.trigger->unit_if.has_value());
}

TEST(AR_Warpsmith, ALoneOperativeNearVehicles) {
    GameState gs = battle({csm("warpsmith", {{"Warpsmith", 1, {"Flamer tendril", "Forge weapon", "Melta tendril", "Plasma pistol"}}},
                               30.0f)});
    EXPECT_EQ(block<RecordGrant>(record_of(gs, "Warpsmith").effects.front()).core_ability->name, "Lone Operative");
}

TEST(AR_EnrageMachineSpirits, AnEnemyVehicleWithin12TakesABattleShockTest) {
    const RecordEffect e = parsed("enrage_machine_spirits").effects.front();
    EXPECT_EQ(trigger_of(e), RecordTrigger::EndOfPhase);
    EXPECT_TRUE(step<RecordTest>(e, 1).battle_shock);
}

TEST(AR_MasterOfMechanisms, OneVehicleEachRepairedAndHitsPlus1) {
    const RecordEffect e = parsed("master_of_mechanisms").effects.front();
    EXPECT_EQ(e.who, RecordWho::Selected);
    EXPECT_EQ(e.lifetime, RuleLifetime::UntilYourNextCommandPhase);
    EXPECT_TRUE(std::holds_alternative<RecordHeal>(e.steps.at(1)));
}

TEST(AR_CruelHunter, LeadingPileInAndConsolidationOf6) {
    const RecordEffect e = parsed("cruel_hunter").effects.front();
    EXPECT_EQ(e.when, RecordWhen::Led);
    EXPECT_EQ(block<RecordPileIn>(e, 0).set, 6);
}

TEST(AR_FormidablyResilient, AnAllocatedAttacksDamageIsHalved) {
    GameState gs = battle({csm("chaos_lord_in_terminator_armour",
                               {{"Chaos Lord in Terminator Armour", 1, {"Combi-bolter", "Exalted weapon"}}}, 30.0f)});
    const Unit& l = unit_with(gs, Side::A, "Chaos Lord in Terminator Armour");
    EXPECT_EQ(record_allocated_damage(gs, l, l.models.front().id, 3), 2);  // halved, rounded up (02.02.01)
    EXPECT_EQ(record_allocated_damage(gs, l, l.models.front().id, 1), 1);
    EXPECT_TRUE(static_cast<bool>(record_damage_adjust(gs)));
    GameState none = battle({legionaries()});
    EXPECT_FALSE(static_cast<bool>(record_damage_adjust(none)));
}

TEST(AR_BrutalRaider, AfterAChargeMoveMeleeSAndAP) {
    const RecordEffect e = parsed("brutal_raider").effects.front();
    EXPECT_EQ(trigger_of(e), RecordTrigger::EndsChargeMove);
    EXPECT_EQ(e.lifetime, RuleLifetime::Turn);
    EXPECT_EQ(e.blocks.size(), 2u);
}

TEST(AR_CorruptMachineSpirits, AVehicleWithin12RollsOnTheTable) {
    const RecordEffect e = parsed("corrupt_machine_spirits").effects.front();
    EXPECT_EQ(step<RecordRollStep>(e, 1).table.size(), 4u);
}

TEST(AR_SpiritThief, ArmyWoundRollsOf1ReRolledAgainstTheSelectedVehicle) {
    const RuleRecord r = parsed("spirit_thief");
    ASSERT_EQ(r.effects.size(), 2u);
    EXPECT_EQ(step<RecordSelect>(r.effects.at(0), 0).as, "spirit_thief");
    EXPECT_EQ(r.effects.at(1).who, RecordWho::Army);
    EXPECT_EQ(block<RecordReroll>(r.effects.at(1)).dice, RecordDice::Ones);
}

TEST(AR_CursedFlames, AfterShootingAnInfantryUnitHitTakesABattleShockTest) {
    const RecordEffect e = parsed("cursed_flames").effects.front();
    EXPECT_TRUE(e.trigger->bearer);
    EXPECT_TRUE(step<RecordTest>(e, 1).battle_shock);
}

TEST(AR_FieryFaith, LeadingALeadershipTestIsReRolled) {
    GameState gs = battle({cultists(), leading(csm("cultist_firebrand",
                                                      {{"Cultist Firebrand", 1, {"Balefire pike", "Close combat weapon"}}},
                                                      20.0f),
                                                  0)});
    EXPECT_TRUE(record_leadership_reroll(gs, unit_with(gs, Side::A, "Cultist Champion")));
    GameState alone = battle({cultists()});
    EXPECT_FALSE(record_leadership_reroll(alone, unit_with(alone, Side::A, "Cultist Champion")));
}

TEST(AR_Daemonkin, LedAdvanceAndChargeRollsPlus1) {
    const RecordEffect e = parsed("daemonkin").effects.front();
    EXPECT_EQ(e.when, RecordWhen::Led);
    EXPECT_EQ(block<RecordModify>(e, 1).value, ModifiedValue::ChargeRoll);
}

TEST(AR_SacrificialDagger, OneMortalWoundThenPsychicHitsAndWoundsPlus1) {
    const RecordEffect e = parsed("sacrificial_dagger").effects.front();
    EXPECT_TRUE(e.optional);
    EXPECT_TRUE(std::holds_alternative<RecordMortalWounds>(e.steps.front()));
    EXPECT_TRUE(block<RecordModify>(e, 0).attacks.psychic);
}

TEST(AR_TrophyTaker, DestroyingACharacterModelGains1CP) {
    const RecordEffect e = parsed("trophy_taker").effects.front();
    EXPECT_EQ(trigger_of(e), RecordTrigger::DestroysModel);
    EXPECT_EQ(step<RecordCp>(e, 0).amount, 1);
}

TEST(AR_WarpSightedButcher, LedMeleeRerollsAgainstUnitsBelowStrength) {
    GameState gs = battle({legionaries(), leading(csm("master_of_executions",
                                                         {{"Master of Executions", 1, {"Axe of dismemberment", "Bolt pistol"}}},
                                                         30.0f),
                                                     0)});
    const RecordEffect& e = record_of(gs, "Warp-sighted Butcher").effects.front();
    EXPECT_EQ(e.when, RecordWhen::Led);
    EXPECT_TRUE(e.optional);
    EXPECT_EQ(block<RecordReroll>(e, 0).attacks.target.strength, RecordStrength::BelowStarting);
}

TEST(AR_GiftOfChaos, AUnitHitTakesALeadershipTestOrD3PsychicMortalWounds) {
    for (const char* f : {"gift_of_chaos", "gift_of_chaos_crucible"}) {
        SCOPED_TRACE(f);
        const RecordEffect e = parsed(f).effects.front();
        EXPECT_EQ(e.trigger->on.size(), 2u);
        EXPECT_FALSE(step<RecordTest>(e, 1).battle_shock);
    }
}

TEST(AR_Prescience, LedAttacksAtTheUnitSubtract1FromHits) {
    GameState gs = battle({legionaries(), leading(csm("sorcerer", {{"Sorcerer", 1, {"Bolt pistol", "Infernal Gaze", "Force weapon"}}},
                                                     30.0f),
                                                 0)});
    Unit& t = unit_with(gs, Side::B, "Termagants");
    EXPECT_EQ(attack_profile(gs, t.models.front(), "Fleshborer", unit_with(gs, Side::A, "Aspiring Champion"), kShooting)
                  .hit_modifier,
              -1);
}

TEST(AR_DeathHexAndWarptime, ASorcerersHexAndItsLedRerolls) {
    const RecordEffect hex = parsed("death_hex").effects.front();
    EXPECT_EQ(hex.lifetime, RuleLifetime::UntilYourNextMovementPhase);
    EXPECT_EQ(step<RecordRollStep>(hex, 1).table.size(), 2u);
    const RecordEffect warp = parsed("warptime").effects.front();
    EXPECT_EQ(warp.when, RecordWhen::Led);
    EXPECT_EQ(block<RecordReroll>(warp, 0).roll, RecordRoll::Advance);
}

// Codex on PR 121: "one PSYKER with this ability can use it": one use a phase for the army, not one per Sorcerer.
TEST(AR_DeathHexAndWarptime, OneUseAPhaseForTheArmy) {
    const RecordEffect hex = parsed("death_hex").effects.front();
    EXPECT_EQ(hex.limit, RuleLimit::OncePerPhase);
    EXPECT_TRUE(hex.limit_army);
    const auto sorcerer = [](float x) {
        return csm("sorcerer_in_terminator_armour",
                   {{"Sorcerer in Terminator Armour", 1, {"Infernal Gaze", "Force weapon", "Combi-bolter"}}}, x);
    };
    GameState gs = battle({sorcerer(30.0f), sorcerer(40.0f)});
    gs.flow.stage = Stage::StartOfShootingPhase;
    gs.flow.battle_round = 1;
    gs.flow.turn_in_round = gs.first_turn == Side::A ? 0 : 1;
    const std::uint32_t record = record_index(gs, "Death Hex (Psychic)");
    const auto offered = [&] {
        detail::Trigger t;
        t.kind = RecordTrigger::StartOfPhase;
        std::set<std::uint32_t> units;
        for (const TriggeredRule& r : detail::triggered_rules(gs, t)) {
            if (r.record == record && r.unit) units.insert(r.unit->v);
        }
        return units.size();
    };
    EXPECT_EQ(offered(), 2u);  // either Sorcerer can use it
    gs.rule_uses.push_back(RuleUse{record, 0, Side::A, std::nullopt, RuleLimit::OncePerPhase});
    EXPECT_EQ(offered(), 0u);  // one has: the other can't this phase
}

TEST(AR_PackLeader, KaranakLeadingRerollsAdvanceAndCharge) {
    const RecordEffect e = parsed("pack_leader").effects.front();
    EXPECT_EQ(e.when, RecordWhen::Led);
    EXPECT_EQ(block<RecordReroll>(e, 1).roll, RecordRoll::Charge);
}

TEST(AR_ChoiceSamples, GarreonReturnsAModelOrGains1CPNearABelowStrengthUnit) {
    const RecordEffect e = parsed("choice_samples").effects.front();
    EXPECT_EQ(step<RecordChoose>(e, 0).options, 2u);
    EXPECT_TRUE(step<RecordHeal>(e, 1).return_models);
    EXPECT_EQ(step<RecordCp>(e, 2).amount, 1);
    EXPECT_TRUE(e.step_if.at(2).has_value());
}

TEST(AR_FleetCommand, UpToThreeUnitsRedeployed) {
    const RecordEffect e = parsed("fleet_command").effects.front();
    EXPECT_EQ(trigger_of(e), RecordTrigger::Deployed);
    EXPECT_EQ(step<RecordRedeploy>(e, 0).up_to, 3);
}

// Codex on PR 121: "if this unit is on the battlefield (or any TRANSPORT it is embarked within is on the battlefield)".
TEST(AR_FleetCommand, OnlyWhileTheUnitIsOnTheBattlefield) {
    EXPECT_TRUE(parsed("fleet_command").effects.front().trigger->on_battlefield);
    GameState gs = battle({csm("masters_of_the_maelstrom", {{"Garreon the Corpsemaster", 1, {"Absolver bolt pistol", "Reductor array"}},
                                                            {"Garlon Souleater", 1, {"Mind Wrench", "Force stave"}},
                                                            {"Katar Garrix", 1, {"Axe of Ending", "Bolt pistol"}},
                                                            {"Captain Sargotta", 1, {"Power sabre", "Laspistol"}},
                                                            {"The Enforcer", 1, {"Londaxi maimer", "Bionic gauntlet"}}},
                               30.0f),
                           legionaries(40.0f)});
    const std::uint32_t record = record_index(gs, "Fleet Command");
    const auto offered = [&](const GameState& s) {
        detail::Trigger t;
        t.kind = RecordTrigger::Deployed;
        const std::vector<TriggeredRule> found = detail::triggered_rules(s, t);
        return std::any_of(found.begin(), found.end(), [record](const TriggeredRule& r) { return r.record == record; });
    };
    EXPECT_TRUE(offered(gs));
    // In Strategic Reserves: no redeploy.
    GameState reserved = gs;
    const UnitId masters = unit_with(reserved, Side::A, "Garreon the Corpsemaster").id;
    const auto it = std::find_if(reserved.units.begin(), reserved.units.end(), [masters](const Unit& u) { return u.id == masters; });
    reserved.reserves.push_back(*it);
    reserved.units.erase(it);
    EXPECT_FALSE(offered(reserved));
    // Embarked within a TRANSPORT on the battlefield: a redeploy (the Legionaries stand in for one: the rule reads only
    // where its unit is).
    GameState embarked = gs;
    const auto em = std::find_if(embarked.units.begin(), embarked.units.end(), [masters](const Unit& u) { return u.id == masters; });
    embarked.embarked.push_back(EmbarkedUnit{unit_with(embarked, Side::A, "Aspiring Champion").id, *em});
    embarked.units.erase(em);
    EXPECT_TRUE(offered(embarked));
    // Its TRANSPORT in Strategic Reserves: none.
    GameState both = embarked;
    const UnitId carrier = both.embarked.front().transport;
    const auto tr = std::find_if(both.units.begin(), both.units.end(), [carrier](const Unit& u) { return u.id == carrier; });
    both.reserves.push_back(*tr);
    both.units.erase(tr);
    EXPECT_FALSE(offered(both));
}

TEST(AR_Plunder, OncePerBattleAfterItsOwnNormalMoveD3Plus1MortalWoundsOn2) {
    const RecordEffect e = parsed("plunder").effects.front();
    EXPECT_TRUE(e.trigger->self);
    EXPECT_EQ(e.limit, RuleLimit::OncePerBattle);
}

TEST(AR_SelfRepair, OneWoundRegainedInTheCommandPhase) {
    const RecordEffect e = parsed("self_repair").effects.front();
    EXPECT_EQ(trigger_of(e), RecordTrigger::StartOfPhase);
    EXPECT_TRUE(std::holds_alternative<RecordHeal>(e.steps.front()));
}

TEST(AR_ExaltedAndSoulForgeChampions, CriticalHitsOn5AndALoneOperativeNearInfantry) {
    EXPECT_EQ(block<RecordCritical>(parsed("marked_by_the_dark_gods").effects.front()).on, 5);
    EXPECT_EQ(block<RecordGrant>(parsed("skulking_nightmare").effects.front()).core_ability->name, "Lone Operative");
}

// ==== Squads and vehicles ====

TEST(AR_ChosenMarauders, ShootAndChargeAfterAdvancingOrFallingBack) {
    const RuleRecord e_record = parsed("chosen_marauders");
    const RecordEligible& e = block<RecordEligible>(e_record.effects.front());
    EXPECT_TRUE(e.shoot_after_advance && e.shoot_after_fall_back);
    EXPECT_TRUE(e.charge_after_advance && e.charge_after_fall_back);
}

TEST(AR_BloodSurgeAndHowlingHorde, ASurgeMoveWhenAModelIsDestroyed) {
    EXPECT_EQ(block<RecordSurge>(parsed("blood_surge").effects.front()).distance, parse_dice_expr("D6+2"));
    EXPECT_EQ(block<RecordSurge>(parsed("howling_horde").effects.front()).distance, parse_dice_expr("D6"));
}

TEST(AR_MurderousChargeAndRapidAssault, MeleeSPlus1AfterCharging) {
    Json berzerkers = csm("khorne_berzerkers", {{"Khorne Berzerker Champion", 1, {"Chainblade", "Bolt pistol"}},
                                                {"Khorne Berzerker", 9, {"Chainblade", "Bolt pistol"}}},
                          30.0f);
    GameState gs = battle({berzerkers});
    Unit& b = unit_with(gs, Side::A, "Khorne Berzerker Champion");
    EXPECT_EQ(value_shift(gs, b, b.models.front(), ModifiedValue::Strength, WeaponKind::Melee), 0);
    b.turn_flags.made_charge_move = true;
    EXPECT_EQ(value_shift(gs, b, b.models.front(), ModifiedValue::Strength, WeaponKind::Melee), 1);
    EXPECT_EQ(parsed("rapid_assault").effects.front().while_unit->this_turn, std::vector<RecordEvent>{RecordEvent::Charged});
}

TEST(AR_BringersOfChange, RangedWoundOnesRerolledAndAnyAgainstUncontrolledObjectives) {
    const RuleRecord r = parsed("bringers_of_change");
    EXPECT_EQ(block<RecordReroll>(r.effects.at(0)).dice, RecordDice::Ones);
    EXPECT_TRUE(r.effects.at(1).optional);
}

TEST(AR_InfusedWithTheBlessingsOfNurgle, AUnitHitLosesOneT) {
    const RecordEffect e = parsed("infused_with_the_blessings_of_nurgle").effects.front();
    EXPECT_EQ(e.who, RecordWho::Selected);
    EXPECT_EQ(e.lifetime, RuleLifetime::UntilYourNextTurn);
    EXPECT_EQ(block<RecordModify>(e).value, ModifiedValue::Toughness);
}

TEST(AR_TerrifyingCrescendo, AUnitHitSubtracts1FromItsTests) {
    const RecordEffect e = parsed("terrifying_crescendo").effects.front();
    EXPECT_EQ(e.lifetime, RuleLifetime::UntilYourNextShootingPhase);
}

TEST(AR_FearsomeAndTerrifyingAssault, RaptorsAuraAndBattleShockTestsAtTheStartOfTheFight) {
    EXPECT_EQ(parsed("fearsome").effects.front().when, RecordWhen::Aura);
    const RecordEffect e = parsed("terrifying_assault").effects.front();
    EXPECT_EQ(trigger_of(e), RecordTrigger::StartOfPhase);
    EXPECT_TRUE(step<RecordTest>(e, 0).battle_shock);
}

TEST(AR_WarpStrike, AfterDestroyingAUnitIntoStrategicReserves) {
    const RecordEffect e = parsed("warp_strike").effects.front();
    EXPECT_EQ(e.trigger->unit_if->this_phase, std::vector<RecordEvent>{RecordEvent::DestroyedUnit});
    EXPECT_TRUE(std::holds_alternative<RecordToReserves>(e.steps.front()));
}

TEST(AR_UnholyBloodshed, OncePerBattleAfterADarkPactDevastatingWounds) {
    const RecordEffect e = parsed("unholy_bloodshed").effects.front();
    EXPECT_EQ(trigger_of(e), RecordTrigger::RuleUsed);
    EXPECT_TRUE(e.optional);
    EXPECT_EQ(e.limit, RuleLimit::OncePerBattle);
}

TEST(AR_CrushingCharge, ChargeRerollAndMortalWoundsPerModelEngaged) {
    const RuleRecord r = parsed("crushing_charge");
    EXPECT_EQ(block<RecordReroll>(r.effects.at(0)).roll, RecordRoll::Charge);
    EXPECT_EQ(step<RecordPool>(r.effects.at(1), 1).on, 4);
}

TEST(AR_WarpRiftFirepower, OncePerBattleIndirectFire) {
    const RecordEffect e = parsed("warp_rift_firepower").effects.front();
    EXPECT_TRUE(std::holds_alternative<ability::IndirectFire>(*block<RecordGrant>(e).weapon_ability));
    EXPECT_EQ(e.limit, RuleLimit::OncePerBattle);
}

TEST(AR_TrophyTakers, OCPlus1AfterDestroyingAUnitWhileNotBattleShocked) {
    const RecordEffect e = parsed("trophy_takers").effects.front();
    EXPECT_EQ(trigger_of(e), RecordTrigger::DestroysUnit);
    EXPECT_EQ(e.lifetime, RuleLifetime::Battle);
}

TEST(AR_VisionsOfSuffering, HitsAndWoundsAgainstUnitsBelowStrength) {
    const RecordEffect e = parsed("visions_of_suffering").effects.front();
    EXPECT_EQ(block<RecordModify>(e, 1).attacks.target.strength, RecordStrength::BelowHalf);
}

TEST(AR_TwistedDefenceForce, RangedSavesImprovedOnAnObjective) {
    const RecordEffect e = parsed("twisted_defence_force").effects.front();
    EXPECT_EQ(e.while_unit->objective, RecordObjectiveRange::Any);
}

TEST(AR_ForTheDarkGods, AnObjectiveControlledAtTheEndOfTheCommandPhaseIsSecured) {
    const RecordEffect e = parsed("for_the_dark_gods").effects.front();
    EXPECT_TRUE(std::holds_alternative<RecordSecure>(e.steps.front()));
}

TEST(AR_BestialRaiders, DeepStrikeFromTheFirstBattleRoundOneRoundLater) {
    EXPECT_TRUE(std::holds_alternative<RecordSetUpPermission>(parsed("bestial_raiders").effects.front().blocks.front()));
}

TEST(AR_MindBreakingMutations, EnemyUnitsWithin3LoseOC) {
    GameState gs = battle({csm("chaos_spawn", {{"Chaos Spawn", 2, {"Hideous Mutations"}}}, 20.0f)});
    const RecordEffect& e = record_of(gs, "Mind-breaking Mutations (Aura)").effects.front();
    EXPECT_EQ(e.aura.range_in, 3);
}

TEST(AR_DaemonEngines, DefilerHelbruteAndForgefiendRules) {
    EXPECT_EQ(trigger_of(parsed("daemonforge").effects.front()), RecordTrigger::RuleUsed);
    EXPECT_EQ(parsed("dark_ascension").effects.front().when, RecordWhen::Aura);
    EXPECT_TRUE(std::holds_alternative<RecordMoveThrough>(parsed("scuttling_walker").effects.front().blocks.front()));
    EXPECT_EQ(parsed("daemonic_ordnance").effects.front().blocks.size(), 2u);
    EXPECT_TRUE(std::holds_alternative<RecordIgnoreModifiers>(parsed("siege_crawler").effects.front().blocks.front()));
    const RecordEffect soul = parsed("soul_eater").effects.front();
    EXPECT_EQ(soul.lifetime, RuleLifetime::Battle);
}

// Codex on PR 121: "until the end of the battle, add 1 to the Attacks characteristic" each Fight phase it destroys a unit
// in: a second such phase adds 2 (D-170 section 3), where another battle-long effect is not made again.
TEST(AR_SoulEater, EachQualifyingFightPhaseAddsOneMoreAttack) {
    EXPECT_TRUE(parsed("soul_eater").effects.front().cumulative);
    GameState gs = battle({csm("venomcrawler", {{"Venomcrawler", 1, {"Excruciator cannon", "Soulflayer tendrils and claws"}}}, 30.0f)});
    gs.flow.stage = Stage::EndOfFightPhase;
    gs.flow.battle_round = 1;
    gs.flow.turn_in_round = gs.first_turn == Side::A ? 0 : 1;
    Unit& v = unit_with(gs, Side::A, "Venomcrawler");
    v.phase_flags.destroyed_unit = true;
    const std::uint32_t record = record_index(gs, "Soul Eater");
    const auto offered = [&] {
        detail::Trigger t;
        t.kind = RecordTrigger::EndOfPhase;
        const std::vector<TriggeredRule> found = detail::triggered_rules(gs, t);
        return std::any_of(found.begin(), found.end(), [record](const TriggeredRule& r) { return r.record == record; });
    };
    const Model& m = v.models.front();
    const WeaponProfile& claws = weapon_of(m, "Soulflayer tendrils and claws");
    EXPECT_TRUE(offered());
    in_force(gs, "Soul Eater", v.id);
    EXPECT_EQ(record_weapon_attacks(gs, v, m, claws)->fixed_value(), claws.attacks.fixed_value() + 1);
    EXPECT_TRUE(offered());  // in force, and made again
    in_force(gs, "Soul Eater", v.id);
    EXPECT_EQ(record_weapon_attacks(gs, v, m, claws)->fixed_value(), claws.attacks.fixed_value() + 2);
}

// ==== The hull datasheets' abilities (D-170 section 4: they load once their footprints are sourced) ====

TEST(AR_Destructor, RangedAttacksAtInfantryImproveAPBy1) {
    GameState gs = battle({csm("chaos_predator_destructor", {{"Chaos Predator Destructor", 1, {"Predator autocannon", "Armoured tracks"}}},
                               30.0f)},
                          {termagants(), carnifex()});
    const Unit& p = unit_with(gs, Side::A, "Chaos Predator Destructor");
    const int infantry =
        attack_profile(gs, p.models.front(), "Predator autocannon", unit_with(gs, Side::B, "Termagants"), kShooting)
            .armour_penetration;
    const int monster =
        attack_profile(gs, p.models.front(), "Predator autocannon", unit_with(gs, Side::B, "Carnifex"), kShooting)
            .armour_penetration;
    EXPECT_EQ(infantry, monster - 1);
}

TEST(AR_Annihilator, RangedAttacksAtMonstersAndVehiclesCanRerollDamage) {
    GameState gs = battle({csm("chaos_predator_annihilator",
                               {{"Chaos Predator Annihilator", 1, {"Predator twin lascannon", "Armoured tracks"}}}, 30.0f)});
    const Unit& p = unit_with(gs, Side::A, "Chaos Predator Annihilator");
    EXPECT_TRUE(rerolls(gs, p, RecordRoll::Damage));
    const RuleRecord r = parsed("annihilator");
    EXPECT_TRUE(r.effects.front().optional);
    const RecordReroll& rr = block<RecordReroll>(r.effects.front());
    EXPECT_EQ(rr.attacks.type, WeaponKind::Ranged);
    EXPECT_EQ(rr.attacks.target.any_keywords, (std::vector<std::string>{"MONSTER", "VEHICLE"}));
}

TEST(AR_MalevolentLocus, HereticAstartesWithin9ImproveLeadershipBy1) {
    GameState near = battle({csm("noctilith_crown", {{"Noctilith Crown", 1, {"Lashing warp energies"}}}, 30.0f),
                             legionaries(36.0f)});
    const Unit& l = unit_with(near, Side::A, "Aspiring Champion");
    EXPECT_EQ(value_shift(near, l, l.models.front(), ModifiedValue::Leadership), -1);  // Ld 6+ to 5+: improved
    GameState far = battle({csm("noctilith_crown", {{"Noctilith Crown", 1, {"Lashing warp energies"}}}, 10.0f),
                            legionaries(40.0f)});
    const Unit& f = unit_with(far, Side::A, "Aspiring Champion");
    EXPECT_EQ(value_shift(far, f, f.models.front(), ModifiedValue::Leadership), 0);
}

TEST(AR_AssaultRamp, UnitsRapidlyDisembarkingFromTheLandRaiderCanCharge) {
    GameState gs = battle({csm("chaos_land_raider", {{"Chaos Land Raider", 1, {"Armoured tracks", "Soulshatter lascannon"}}},
                               30.0f)});
    // The transport's own record (engine/transports.cpp reads it for each unit disembarking from it, 18.03).
    const Unit& raider = unit_with(gs, Side::A, "Chaos Land Raider");
    EXPECT_TRUE(record_charges_after_rapid_disembark(gs, raider, raider));
    EXPECT_TRUE(block<RecordEligible>(parsed("assault_ramp").effects.front()).charge_after_rapid_disembark);
}

TEST(AR_DevotedToDestruction, TwoHelbruteMeleeWeaponsGainTwoAttacks) {
    Json two = csm("helbrute", {{"Helbrute", 1, {"Helbrute fist", "Helbrute hammer"}}}, 30.0f);
    Json one = csm("helbrute", {{"Helbrute", 1, {"Helbrute fist", "Multi-melta"}}}, 40.0f);
    GameState gs = battle({two, one});
    std::vector<const Unit*> brutes;
    for (const Unit& u : gs.units) {
        if (u.side == Side::A && u.name == "Helbrute") brutes.push_back(&u);
    }
    ASSERT_EQ(brutes.size(), 2u);
    // A is a weapon's characteristic: read per profile (record_weapon_attacks), only for the 2 listed weapons.
    const Model& armed = brutes[0]->models.front();
    const WeaponProfile& fist = weapon_of(armed, "Helbrute fist");
    const auto a = record_weapon_attacks(gs, *brutes[0], armed, fist);
    ASSERT_TRUE(a.has_value());
    EXPECT_EQ(a->fixed_value(), fist.attacks.fixed_value() + 2);
    const Model& single = brutes[1]->models.front();
    EXPECT_FALSE(record_weapon_attacks(gs, *brutes[1], single, weapon_of(single, "Helbrute fist")).has_value());
    EXPECT_EQ(block<RecordModify>(record_of(gs, "Devoted to Destruction").effects.front()).attacks.weapons.size(), 3u);
}

TEST(AR_DarkRitualAndFaithfulFlock, TheDarkCommunesRules) {
    const RecordEffect ritual = parsed("dark_ritual").effects.front();
    EXPECT_EQ(ritual.limit, RuleLimit::OncePerBattle);
    EXPECT_EQ(ritual.lifetime, RuleLifetime::Turn);
    const RecordEffect flock = parsed("faithful_flock").effects.front();
    EXPECT_EQ(flock.when, RecordWhen::Led);
    EXPECT_EQ(block<RecordModify>(flock).value, ModifiedValue::InvulnSave);
}

TEST(AR_AirbornePredator, HitsPlus1AgainstFly) {
    const RuleRecord m_record = parsed("airborne_predator");
    const RecordModify& m = block<RecordModify>(m_record.effects.front());
    EXPECT_EQ(m.value, ModifiedValue::HitRoll);
    EXPECT_EQ(m.attacks.target.keywords, std::vector<std::string>{"FLY"});
}

// ==== D170_Replay: tests/replays/m164_unholy_bloodshed.json (army rules on: a Dark Pact, then Unholy Bloodshed) ====

namespace {

std::filesystem::path m164_path() { return repo_root() / "tests/replays/m164_unholy_bloodshed.json"; }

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

// Five Possessed engaged with ten Termagants from the start, with the stock CSM list's records and the Possessed's own,
// seed 164.
GameState m164_initial() {
    Json possessed = csm("possessed", {{"Possessed", 5, {"Hideous mutations"}}}, 20.0f);
    GameState gs = battle({possessed});
    wh40k::test::row_at(unit_with(gs, Side::B, "Termagants"), 20, 26, +1);
    wh40k::test::row_at(unit_with(gs, Side::A, "Possessed"), 20, 24.5f, -1);
    gs.dice.seed = 164;
    return gs;
}

// The Possessed make a Dark Pact just after they are selected to fight, then use Unholy Bloodshed in the window just
// after the pact (D-170); every other answer neutral. It stops as side A's Fight phase ends.
Match m164_match(GameState initial) {
    Match match(std::move(initial), RollMode::Paced);
    const GameState& start = match.state();
    const std::uint32_t pacts = record_index(start, "Dark Pacts");
    const std::uint32_t bloodshed = record_index(start, "Unholy Bloodshed");
    bool pact = false;
    bool used = false;
    for (int guard = 0; guard < 600 && match.state().pending; ++guard) {
        const GameState& gs = match.state();
        if (used && phase_of(gs.flow.stage) != Phase::Fight) break;
        GameAction a = neutral(gs);
        if (window_pending(gs) && gs.pending->side == Side::A) {
            for (const GameAction& x : legal_actions(gs, Side::A)) {
                const auto* u = std::get_if<action::UseRule>(&x);
                if (u == nullptr) continue;
                if ((!pact && u->record == pacts) || (pact && !used && u->record == bloodshed)) {
                    a = x;
                    (u->record == pacts ? pact : used) = true;
                    break;
                }
            }
        }
        const ValidationResult v = match.submit(wh40k::test::decider(match.state()), a);
        if (!v.ok()) {
            ADD_FAILURE() << describe(match.state(), *match.state().pending) << ": " << v.reasons.front();
            break;
        }
    }
    EXPECT_TRUE(used);
    return match;
}

}  // namespace

TEST(D170_Replay, TheM164ReplayPlaysUnholyBloodshedAfterADarkPact) {
    const Replay saved = load_replay(m164_path());
    EXPECT_EQ(saved.format, kReplayFormatMissionSequence);  // written before format 9 (D-199)
    const ReplayResult r = run_replay(saved, repo_root());
    ASSERT_TRUE(r.ok()) << *r.failed_step << ": " << r.reasons.front();
    EXPECT_EQ(replay_expectation(r.final_state), saved.expect);
    ASSERT_TRUE(r.final_state.army_rules);
    const std::uint32_t bloodshed = record_index(r.final_state, "Unholy Bloodshed");
    const bool used = std::any_of(saved.steps.begin(), saved.steps.end(), [&](const ReplayStep& st) {
        const auto* u = std::get_if<action::UseRule>(&st.action);
        return u != nullptr && u->record == bloodshed;
    });
    EXPECT_TRUE(used);
    const Match match = m164_match(m164_initial());
    EXPECT_EQ(match.steps(), saved.steps);
    EXPECT_EQ(match.state(), r.final_state);
}

// Writes tests/replays/m164_unholy_bloodshed.json. Run on purpose only:
//   wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D170_Replay.DISABLED_RegenerateM164Replay
TEST(D170_Replay, DISABLED_RegenerateM164Replay) {
    const Match match = m164_match(m164_initial());
    Replay replay = match.to_replay(
        "M164 (D-170): a battle with army rules on: five Possessed engaged with ten Termagants from the start, seed 164. "
        "The Possessed make a Dark Pact just after they are selected to fight, then use Unholy Bloodshed (once per "
        "battle, [DEVASTATING WOUNDS] until the end of the phase) in the window just after the pact; every other answer "
        "neutral; it stops as side A's Fight phase ends.");
    const ReplayResult r = run_replay(replay, repo_root());
    ASSERT_TRUE(r.ok()) << *r.failed_step << ": " << r.reasons.front();
    replay.expect = replay_expectation(r.final_state);
    std::printf("steps %zu\n", replay.steps.size());
    save_replay(replay, m164_path());
}
