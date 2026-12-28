// M146 (D-148): the record kernel: records read strictly (D-147 section 3), stale ones not applied (D-146), carried by
// a game with army rules on (Shared, saved with it), attached where 22.02, 22.04 and 19.04 say, and their passive blocks
// (characteristic and roll modifiers, ignoring modifiers, modifying damage, critical thresholds, cover) and auras
// (22.01), on the stock Strike Force lists' inventories and test-only records (tests/data/rules/).

#include <gtest/gtest.h>

#include <algorithm>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/data/load_error.hpp"
#include "core/data/record_attachments.hpp"
#include "core/data/rule_records.hpp"
#include "core/data/rules_inventory.hpp"
#include "core/dice/dice.hpp"
#include "core/model/keywords.hpp"
#include "core/rules/attack_sequence.hpp"
#include "core/rules/attacks.hpp"
#include "core/rules/characteristics.hpp"
#include "core/rules/leadership.hpp"
#include "core/rules/random_characteristics.hpp"
#include "core/rules/record_effects.hpp"
#include "core/rules/shooting.hpp"
#include "core/rules/weapon_abilities.hpp"
#include "core/serialization/json.hpp"
#include "core/state/force_disposition.hpp"
#include "core/state/game_state.hpp"
#include "core/state/mission_pack.hpp"
#include "core/state/shared.hpp"
#include "support/army_rules_helpers.hpp"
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

Json termagants(float x = 20.0f) {
    return unit_json("tyranids/termagants.json", {{"Termagants", 10, {"Fleshborer", "Chitinous claws and teeth"}}}, x);
}

Json hive_tyrant(float x = 45.0f) {
    return unit_json("tyranids/hive_tyrant.json",
                     {{"Hive Tyrant", 1, {"Heavy venom cannon", "Monstrous bonesword and lash whip"}}}, x);
}

// The battle: Havocs (side A) against Termagants and a Hive Tyrant (side B), with or without army rules.
Json base_battle() { return small_battle({havocs()}, {termagants(), hive_tyrant()}); }

const RuleRecord* carried(const GameState& gs, const std::string& name) {
    for (const RuleRecord& r : gs.army_rules->records) {
        if (r.key.name == name) return &r;
    }
    return nullptr;
}

std::uint32_t record_index(const GameState& gs, const std::string& name) {
    for (std::uint32_t i = 0; i < gs.army_rules->records.size(); ++i) {
        if (gs.army_rules->records[i].key.name == name) return i;
    }
    throw std::logic_error("no record " + name);
}

bool attached_to(const GameState& gs, const std::string& record, UnitId unit) {
    const std::uint32_t ri = record_index(gs, record);
    return std::any_of(gs.army_rules->attachments.begin(), gs.army_rules->attachments.end(),
                       [&](const RecordAttachment& a) { return a.record == ri && a.unit == unit; });
}

// The message of the DataError reading `j` throws ("" when none).
std::string refusal(const Json& j) {
    try {
        (void)parse_rule_record(j, "test record");
    } catch (const DataError& e) {
        return e.what();
    }
    return {};
}

Json synapse_json() { return read_json_file(repo_root() / "data/rules/tyranids/synapse.json"); }

const InventoryRule* rule_named(const SideInventory& inv, RuleKind kind, const std::string& name) {
    for (const InventoryRule& r : inv.rules) {
        if (r.key.kind == kind && r.name == name) return &r;
    }
    return nullptr;
}

SideInventory tyranids_inventory(const ArmyList& list, const RuleRecords* records) {
    const Faction* f = find_faction(stock_factions(), list.faction);
    EXPECT_NE(f, nullptr);
    return side_inventory(InventorySide{&list, f->loaded.data.get(), records}, stock_resolver());
}

}  // namespace

// ==== the reader (D-147 section 3) ====

TEST(D148_Reader, EveryShippedRecordReadsAndWritesBackExactly) {
    const RuleRecords records = load_rule_records(repo_root());
    // M147 (D-149): four more; M148 (D-150): eleven more; M149 (D-151): eleven more (nine stratagems, two cost changes);
    // M150 (D-152): six more (three stratagems, two enhancements, Skulking Horrors); M151 (D-153): five more (three
    // stratagems, Hyper Adaptations, the Tyrannofex's Damaged); M162 (D-168): 66 more (the Marks of Chaos and six
    // Chaos Space Marines detachments); M163 (D-169): 76 more (eight more Chaos Space Marines detachments); M164 (D-170): 85
    // more (the Chaos Space Marines' datasheet abilities); M165 (D-171): 65 more (the Tyranids' detachments); M166 (D-172): 62 more (the Tyranids' datasheet
    // abilities and shared rules); M167 (D-173): 142 more (the allied units' rules, 15 of them not in play, and three gap
    // records); M168 (D-174): 40 more (the long tail, part 1: 19 Chaos Space Marines texts, 21 Tyranid ones); M168b
    // (D-175): 32 more (the long tail, part 2: 18 Chaos Space Marines, 14 Tyranids); M171 (D-178): 8 more (the
    // Crucible's, not in play); M175 (D-191): 108 more (the shared Space Marines detachments); M176 (D-192): 90 more
    // (the chapters' detachments, part 1); M177 (D-193): 66 more (the chapters' detachments, part 2); M178 (D-195): 115
    // more (the Space Marines' shared abilities); M179 (D-196): 145 more (the chapters' datasheet abilities); M180
    // (D-197): 81 more (the Space Marines' allied units); M181 (D-198): 12 more (the long tail, part 1); M181b (D-199): 13
    // more (the long tail, part 2, and four keys M178 left); M184 (D-210): 1 more (the Necrons' Crucible, not in play);
    // M200 (D-230): 3 more (Astra Militarum's Crucible texts, not in play); M225 (D-255): 40 more (the Chaos Knights'
    // detachments); M226 (D-256): 49 more (Imperial Knights with no new form); M181d (D-203): 36 more (the wargear
    // abilities its non-weapon wargear form brings into play, Thunderhawk Cluster Bombs among them); M201 (D-231): 35
    // more (the keys PF1 adds to finished catalogues, Rapid Deployment, Mow Down the Enemy); M187 (D-213): 53 more (the
    // Necrons' datasheet abilities); M186 (D-212): 69 more (the Necrons' detachments); M205 (D-235): 60 more (the Astra
    // Militarum detachments); M185 (D-211): 7 more (the Necrons rows of the datasheets' data, and Dispersion Shield, the
    // wargear ability its list building brings in); M221 (D-251): 6 more (the Acastus Knights' Sunderer of Fortresses,
    // Damaged and Bastion of Firepower, twice each); M188 (D-214): 11 more (Reanimation Protocols and heals); M181d part 2
    // (D-203): 7 more (the Drop Pod's three rules and the wargear abilities of the datasheets it gives list building);
    // M206 (D-236): 51 more (the Astra Militarum army rules' and datasheet abilities' records); M208 (D-238): 33 more (the records of
    // M203's and M204's cases)
    ASSERT_EQ(records.records.size(), 1806u);
    ASSERT_EQ(records.files.size(), 1806u);
    for (std::size_t i = 0; i < records.records.size(); ++i) {
        SCOPED_TRACE(records.files[i]);
        const Json file = read_json_file(repo_root() / records.files[i]);
        EXPECT_EQ(Json(records.records[i]), file);
        EXPECT_EQ(parse_rule_record(file, records.files[i]), records.records[i]);
        EXPECT_EQ(records.find(records.records[i].key), &records.records[i]);
    }
}

TEST(D148_Reader, ARecordIsReadStrictly) {
    const Json good = synapse_json();
    EXPECT_EQ(refusal(good), "");
    const auto refused = [](const Json& j, const std::string& needle) {
        const std::string what = refusal(j);
        EXPECT_NE(what.find(needle), std::string::npos) << "'" << what << "' lacks '" << needle << "'";
    };
    Json j = good;
    j["text"] = "no prose is stored";
    refused(j, "'text' is not a key here");
    j = good;
    j["kind"] = "vibehammer-layout";
    refused(j, "vibehammer-army-rule");
    j = good;
    j["source"]["hash"] = "fnv1a64:XYZ";
    refused(j, "16 lower-case hex digits");
    j = good;
    j["source"]["kind"] = "stratagem";  // M149 (D-151): a stratagem's source is its Wahapedia id, not a name
    refused(j, "'name' is not a key here");
    j = good;
    j["effects"][0]["do"][1]["modify"]["subtract"] = 1;
    refused(j, "exactly one of set, add");
    j = good;
    j["effects"][0]["do"][1]["modify"]["value"] = "W";
    j["effects"][0]["do"][1]["modify"].erase("add");
    j["effects"][0]["do"][1]["modify"]["set"] = 3;
    refused(j, "W is added to (a number)");  // M161 (D-167): W is added; a set is refused
    j = good;
    j["effects"][0]["do"][1]["modify"]["value"] = "A";  // M148 (D-150): A is read, added to (or set) by weapon type
    EXPECT_EQ(refusal(j), "");
    j["effects"][0]["do"][1]["modify"].erase("add");
    j["effects"][0]["do"][1]["modify"]["subtract"] = 1;  // M168 (D-174): or subtracted (Paroxysm)
    EXPECT_EQ(refusal(j), "");
    j["effects"][0]["do"][1]["modify"]["attacks"] = Json{{"against", true}};  // never of the attacks at a target
    refused(j, "A is added to (or set) for a type of weapon");
    j = good;
    // M161 (D-167) grants [PRECISION], M174b (D-189) [BLAST]: [TORRENT] still waits.
    j["effects"][0]["do"][1] = Json{{"grant", {{"weapon_ability", "Torrent"}}}};
    refused(j, "granting [Torrent] waits");
    j = good;
    j["effects"][0]["do"][1] = Json{{"grant", {{"keyword", "PSYKER"}}}};
    refused(j, "not by an aura");
    j = good;
    // M163 (D-169): to the rule's unit too (Cybinfernal Font), never to its Leaders alone.
    j["effects"][0] = Json{{"who", "leaders"}, {"do", Json::array({Json{{"grant", {{"keyword", "PSYKER"}}}}})}};
    refused(j, "a keyword is granted to the rule's own models");
    j = good;
    j["effects"][0] = Json{{"who", "unit"},
                           {"do", Json::array({Json{{"modify", {{"value", "D"}, {"subtract", 1}, {"bound", 1}}}}})}};
    refused(j, "a bound on D is an addition's maximum");  // M181 (D-198): a subtraction's bound is still refused
    j = good;
    j["effects"][0]["do"][1] = Json{{"grant", {{"core_ability", "Deep Strike"}}}};
    refused(j, "not by an aura");  // M161 (D-167): Lone Operative, Infiltrators, Scouts and Deep Strike granted too
    j = good;
    j["effects"][0]["when"]["aura"]["range"] = "no_such_value";
    refused(j, "not one of the record's values");
    j = good;
    j["effects"][0]["who"] = "unit";  // an aura's units are its filter's
    EXPECT_NE(refusal(j), "");
}

TEST(D148_Reader, TheBlocksOfLaterMilestonesAreRefusedNamingThem) {
    const auto refused = [](const Json& block, const std::string& milestone) {
        Json j = synapse_json();
        j["effects"][0]["do"].push_back(block);
        const std::string what = refusal(j);
        EXPECT_NE(what.find(milestone), std::string::npos) << what;
    };
    refused(Json{{"reroll", Json::object()}}, "missing 'roll'");  // M147 (D-149) reads it
    refused(Json{{"test", Json::object()}}, "M148");
    refused(Json{{"mortal_wounds", Json::object()}}, "M148");
    refused(Json{{"heal", Json::object()}}, "a step of a triggered effect");  // M149 (D-151) reads it, as a step
    refused(Json{{"move", Json::object()}}, "a step of a triggered effect");  // M150 (D-152) reads it, as a step
    // M151 (D-153) reads fighting on death, as a stratagem's block only.
    refused(Json{{"fight_on_death", Json::object()}}, "D-153");
    Json j = synapse_json();
    j["effects"][0]["for"] = "phase";
    EXPECT_NE(refusal(j).find("M148"), std::string::npos) << refusal(j);
    j = synapse_json();
    j["effects"][0]["when"] = Json{{"while", {{"engaged", true}}}};  // M151 (D-153): "led" and wounds remaining are read
    EXPECT_NE(refusal(j).find("D-153: the conditions read are"), std::string::npos) << refusal(j);
}

// ==== staleness (D-146) ====

TEST(D148_Stale, AStaleRecordIsNotAppliedAndTheInventorySaysWhy) {
    RuleRecords stale;
    stale.records.push_back(test_record("d148_stale_synapse"));
    stale.files.emplace_back("tests/data/rules/d148_stale_synapse.json");
    const SideInventory with_stale = tyranids_inventory(tyranids_strike_force(), &stale);
    const InventoryRule* synapse = rule_named(with_stale, RuleKind::ArmyRule, "Synapse");
    ASSERT_NE(synapse, nullptr);
    EXPECT_EQ(synapse->status, RuleStatus::NotApplied);
    EXPECT_EQ(synapse->reason, "D-146/D-147: stale record (its source text changed)");

    const RuleRecords shipped = load_rule_records(repo_root());
    const SideInventory fresh = tyranids_inventory(tyranids_strike_force(), &shipped);
    synapse = rule_named(fresh, RuleKind::ArmyRule, "Synapse");
    ASSERT_NE(synapse, nullptr);
    EXPECT_EQ(synapse->status, RuleStatus::Record);
    EXPECT_EQ(synapse->reason, "D-148: by its record");
}

TEST(D148_Stale, AGameRefusesARecordItCarriesStaleOrMissingAndAttachmentsItIsGiven) {
    const Json scenario = with_stock_rules(base_battle());
    EXPECT_NO_THROW((void)build(scenario));

    Json stale = scenario;
    for (Json& r : stale["army_rules"]["records"]) {
        if (r["source"].value("name", "") == "Synapse") r["source"]["hash"] = "fnv1a64:0000000000000000";
    }
    try {
        (void)build(stale);
        ADD_FAILURE() << "a stale record was applied";
    } catch (const DataError& e) {
        EXPECT_NE(std::string(e.what()).find("the record of 'Synapse' is stale"), std::string::npos) << e.what();
    }

    Json missing = scenario;
    missing["army_rules"].erase("records");
    try {
        (void)build(missing);
        ADD_FAILURE() << "a rule was applied without its record";
    } catch (const DataError& e) {
        EXPECT_NE(std::string(e.what()).find("a record the game doesn't carry"), std::string::npos) << e.what();
    }

    Json given = scenario;
    given["army_rules"]["attachments"] = Json::array({Json{{"record", 0}, {"side", "B"}}});
    EXPECT_THROW((void)build(given), DataError);
}

// ==== Shared: one copy of the records for every state ====

TEST(D148_Shared, CopiesShareTheRecordsAndCompareByValue) {
    const GameState a = build(with_stock_rules(base_battle()));
    ASSERT_TRUE(a.army_rules);
    GameState b = a;
    EXPECT_EQ(&*a.army_rules, &*b.army_rules);  // a copy of the state shares them
    EXPECT_EQ(a, b);
    const GameState c = build(with_stock_rules(base_battle()));
    EXPECT_NE(&*a.army_rules, &*c.army_rules);  // built apart: equal by value
    EXPECT_EQ(a, c);
    b.army_rules = ArmyRulesState{};  // replacing a copy's leaves the original's
    EXPECT_NE(a, b);
    EXPECT_FALSE(a.army_rules->records.empty());
    b.army_rules = std::nullopt;
    EXPECT_FALSE(b.army_rules);
    EXPECT_THROW((void)b.army_rules.value(), std::logic_error);

    const Shared<int> x(3);
    const Shared<int> y(3);
    EXPECT_EQ(x, y);
    EXPECT_NE(x, Shared<int>(4));
    EXPECT_NE(x, Shared<int>());
    EXPECT_EQ(Shared<int>(), Shared<int>(std::nullopt));
}

// ==== saves: a game with army rules on is self-contained ====

TEST(D148_Save, AGameWithArmyRulesOnCarriesItsRecordsAndRoundTrips) {
    const Json scenario = with_stock_rules(small_battle(
        {havocs()}, {unit_json("tyranids/tyrant_guard.json", {{"Tyrant Guard", 3, {"Scything talons and rending claws"}}}, 20),
                     [] {
                         Json t = hive_tyrant();
                         t["attached_to"] = 0;
                         t.erase("formation");
                         return t;
                     }(),
                     termagants(40)}));
    const GameState gs = build(scenario);
    const Json j = gs;
    ASSERT_TRUE(j.contains("army_rules"));
    EXPECT_FALSE(j["army_rules"]["records"].empty());
    EXPECT_FALSE(j["army_rules"]["attachments"].empty());
    EXPECT_NE(j.dump().find("\"granted\""), std::string::npos);  // Guardian Organism's Feel No Pain, on the Hive Tyrant
    EXPECT_EQ(j.get<GameState>(), gs);
    const GameState reloaded = Json::parse(j.dump()).get<GameState>();
    EXPECT_EQ(reloaded, gs);
    EXPECT_EQ(Json(reloaded), j);
    // The records travel whole: the carried Synapse record is the data file, byte for byte.
    ASSERT_NE(carried(gs, "Synapse"), nullptr);
    EXPECT_EQ(Json(*carried(gs, "Synapse")), synapse_json());
}

TEST(D148_Save, WithArmyRulesOffNothingIsAddedAndTheQueriesAreTheUnitOnlyOnes) {
    GameState off = build(base_battle());
    EXPECT_FALSE(off.army_rules);
    EXPECT_FALSE(records_in_play(off));
    EXPECT_EQ(Json(off).dump().find("\"granted\""), std::string::npos);
    for (const Unit& u : off.units) {
        for (const Model& m : u.models) {
            EXPECT_EQ(toughness(off, u, m), toughness(u, m));
            EXPECT_EQ(save_characteristic(off, u, m), save_characteristic(u, m));
            EXPECT_EQ(leadership_characteristic(off, u, m), leadership_characteristic(u, m));
            EXPECT_EQ(objective_control_characteristic(off, u, m), objective_control_characteristic(u, m));
            EXPECT_EQ(move_mm(off, u, m), move_mm(u, m));
        }
        EXPECT_EQ(battle_shock_dice(off, u), 2);
        EXPECT_FALSE(record_cover(off, u));
    }
    // Army rules on but no record applied (the rules inventory alone, as M145's): no record is in play.
    Json inventory_only = with_stock_rules(base_battle());
    inventory_only["army_rules"].erase("records");
    for (const char* side : {"A", "B"}) {
        for (Json& r : inventory_only["army_rules"][side]["rules"]) {
            if (r["status"] == "record" || r["status"] == "hand_written") {  // M151 (D-153): or with a hand-written rule
                r["status"] = "not_applied";
                r["reason"] = "D-147: no record yet";
            }
        }
    }
    const GameState m145 = build(inventory_only);
    ASSERT_TRUE(m145.army_rules);
    EXPECT_FALSE(records_in_play(m145));
}

// ==== 22.02 Faction abilities ====

TEST(R22_02_FactionAbilities, AnArmyRuleAppliesWhenTheArmyFactionIsOnTheDatasheet) {
    GameState gs = build(with_stock_rules(base_battle()));
    const Unit& gants = unit_with(gs, Side::B, "Termagants");
    EXPECT_TRUE(attached_to(gs, "Synapse", gants.id));
    EXPECT_EQ(gs.army_rules->sides[1].army_faction, "Tyranids");
}

// D-148 (the batch's end): a mission-pack game (M126, D-128) is built from its expanded scenario; its records attach to
// its units as a custom battle's do, while they wait to be set up by hand (they attached to none before the fix).
TEST(R22_02_FactionAbilities, AnArmyRuleAttachesInAMissionPackGame) {
    MissionPackChoice pack;
    pack.dispositions = {ForceDisposition::TakeAndHold, ForceDisposition::TakeAndHold};
    pack.layout = "data/layouts/take_and_hold_mirror_1.json";
    const Json scenario = with_stock_rules(mission_pack_battle_scenario(csm_strike_force(), tyranids_strike_force(),
                                                                        stock_factions(), stock_resolver(), pack));
    const GameState gs = build_game_state(scenario, stock_resolver(),
                                          [](const std::string& file) { return read_json_file(repo_root() / file); });
    ASSERT_TRUE(is_mission_pack(gs));
    ASSERT_TRUE(gs.army_rules);
    EXPECT_TRUE(gs.units.empty());  // every unit is set up by hand (D-128)
    EXPECT_FALSE(gs.army_rules->attachments.empty());
    int checked = 0;
    for (const Side side : {Side::A, Side::B}) {
        const char* name = side == Side::A ? "Dark Pacts" : "Synapse";
        const InventoryRule* rule = rule_named(gs.army_rules->sides[side_index(side)], RuleKind::ArmyRule, name);
        ASSERT_NE(rule, nullptr) << name;
        ASSERT_EQ(rule->status, RuleStatus::Record) << name;
        for (const Unit& u : gs.undeployed) {
            if (u.side != side || std::find(rule->units.begin(), rule->units.end(), u.name) == rule->units.end()) continue;
            EXPECT_TRUE(attached_to(gs, name, u.id)) << name << " on " << u.name;
            ++checked;
        }
    }
    EXPECT_GT(checked, 2);
}

TEST(R22_02_FactionAbilities, AnotherArmyFactionLeavesTheArmyRuleOut) {
    Json scenario = with_stock_rules(base_battle());
    scenario["army_rules"]["B"]["army_faction"] = "Heretic Astartes";
    GameState gs = build(scenario);
    Unit& gants = unit_with(gs, Side::B, "Termagants");
    EXPECT_FALSE(attached_to(gs, "Synapse", gants.id));
    // So the Termagants' melee attacks next to the Hive Tyrant have no +1 S.
    Unit& tyrant = unit_with(gs, Side::B, "Hive Tyrant");
    row_below(gants, tyrant.models.front(), 1.0f);
    const Unit& target = unit_with(gs, Side::A, "Havoc Champion");
    EXPECT_EQ(attack_profile(gs, gants.models.front(), "Chitinous claws and teeth", target, kFighting).strength, 3);
}

TEST(R22_02_FactionAbilities, ARecordForAnotherArmyFactionIsNotApplied) {
    Json j = synapse_json();
    j["army_faction"] = "GENESTEALER CULTS";
    RuleRecords records;
    records.records.push_back(parse_rule_record(j, "test"));
    records.files.emplace_back("test");
    const SideInventory inv = tyranids_inventory(tyranids_strike_force(), &records);
    const InventoryRule* synapse = rule_named(inv, RuleKind::ArmyRule, "Synapse");
    ASSERT_NE(synapse, nullptr);
    EXPECT_EQ(synapse->status, RuleStatus::NotApplied);
    EXPECT_EQ(synapse->reason, "22.02 (D-148): the rule needs the army faction GENESTEALER CULTS");
}

TEST(R22_02_FactionAbilities, WithoutAnArmyFactionNoArmyRuleApplies) {
    ArmyList format_one = tyranids_strike_force();
    format_one.roster.reset();
    const RuleRecords records = load_rule_records(repo_root());
    const SideInventory inv = side_inventory(InventorySide{&format_one, nullptr, &records}, stock_resolver());
    const InventoryRule* synapse = rule_named(inv, RuleKind::ArmyRule, "Synapse");
    ASSERT_NE(synapse, nullptr);
    EXPECT_EQ(synapse->status, RuleStatus::NotApplied);
    EXPECT_EQ(synapse->reason, "22.02: no army faction");
    EXPECT_TRUE(inv.army_faction.empty());
}

// D-148 (own decision): in an attached unit each part is judged by its own datasheet's faction keywords, so a leader
// whose datasheet lacks the army faction doesn't carry the bodyguard's army rule (attach_records, on made-up parts).
TEST(R22_02_FactionAbilities, EachPartOfAnAttachedUnitIsJudgedByItsOwnDatasheet) {
    Json scenario = with_stock_rules(small_battle(
        {havocs()}, {unit_json("tyranids/tyrant_guard.json", {{"Tyrant Guard", 3, {"Scything talons and rending claws"}}}, 20),
                     [] {
                         Json t = hive_tyrant();
                         t["attached_to"] = 0;
                         t.erase("formation");
                         return t;
                     }()}));
    GameState gs = build(scenario);
    const Unit& unit = unit_with(gs, Side::B, "Tyrant Guard");
    ASSERT_FALSE(unit.attached.empty());
    BuiltPart guard{unit.id, Side::B, "Tyrant Guard", {"Tyranids"}, {}, {}};
    BuiltPart leader{unit.id, Side::B, "Hive Tyrant", {"Heretic Astartes"}, {}, {}};  // a made-up datasheet's keywords
    for (const Model& m : unit.models) (m.type_name == "Hive Tyrant" ? leader : guard).models.push_back(m.id);
    ArmyRulesState rules = *gs.army_rules;
    rules.attachments.clear();
    attach_records(gs, rules, {guard, leader});
    std::uint32_t synapse = 0;
    while (rules.records[synapse].key.name != "Synapse") ++synapse;
    std::vector<ModelId> sources;
    for (const RecordAttachment& a : rules.attachments) {
        if (a.record == synapse && a.unit == unit.id) sources.insert(sources.end(), a.models.begin(), a.models.end());
    }
    EXPECT_EQ(sources, guard.models);
}

// ==== a detachment rule: the army's ====

TEST(D148_Attach, ADetachmentRuleAppliesToEveryUnitOfItsArmy) {
    Json scenario = with_stock_rules(base_battle());
    add_test_record(scenario, Side::B, "d148_doctrine", {});
    const GameState gs = build(scenario);
    const auto army = std::find_if(gs.army_rules->attachments.begin(), gs.army_rules->attachments.end(),
                                   [&gs](const RecordAttachment& a) {  // M148 (D-150): the CSM's have records too
                                       const RuleKey& k = gs.army_rules->records[a.record].key;
                                       return k.kind == RuleKind::DetachmentRule && k.id == "d148-test-0009";
                                   });
    ASSERT_NE(army, gs.army_rules->attachments.end());
    EXPECT_EQ(army->side, Side::B);
    EXPECT_FALSE(army->unit.has_value());
    EXPECT_TRUE(army->models.empty());
    for (const Unit& u : gs.units) {
        const Model& m = u.models.front();
        const int base = *m.characteristics.objective_control;
        EXPECT_EQ(objective_control_characteristic(gs, u, m), u.side == Side::B ? base + 1 : base) << u.name;
    }
}

// ==== 22.04 Wargear abilities ====

TEST(R22_04_WargearAbilities, AWargearAbilityAppliesToItsBearersUntilTheyAreDestroyed) {
    Json scenario = with_stock_rules(base_battle());
    add_test_record(scenario, Side::A, "d148_targeter", {"Havocs"});
    GameState gs = build(scenario);
    Unit& havoc = unit_with(gs, Side::A, "Havoc Champion");
    const Model& champion = model_of(havoc, "Havoc Champion");
    const Model& gunner = model_of(havoc, "Havoc w/ lascannon");
    // "who": "unit": the unit has it while a bearer is in it (Ld 6+ improved to 5+).
    EXPECT_EQ(leadership_characteristic(havoc, champion), 6);
    EXPECT_EQ(leadership_characteristic(gs, havoc, champion), 5);
    EXPECT_EQ(leadership_target(gs, havoc), 5);
    // "who": "bearer": the keyword is the bearers' (02.05.01: the unit has it through them).
    EXPECT_TRUE(model_has_keyword(havoc, gunner, "Spotter"));
    EXPECT_FALSE(model_has_keyword(havoc, champion, "Spotter"));
    EXPECT_TRUE(has_keyword(havoc, "SPOTTER"));
    // 22.04: "until that model is destroyed": the bearers gone, so is the ability.
    havoc.models.erase(std::remove_if(havoc.models.begin(), havoc.models.end(),
                                      [](const Model& m) { return m.type_name == "Havoc w/ lascannon"; }),
                       havoc.models.end());
    EXPECT_EQ(leadership_characteristic(gs, havoc, havoc.models.front()), 6);
    EXPECT_FALSE(has_keyword(havoc, "SPOTTER"));
}

TEST(R22_04_WargearAbilities, AModelWithoutTheWargearIsNoBearer) {
    Json scenario = with_stock_rules(small_battle(
        {unit_json("chaos_chaos_space_marines/havocs.json",
                   {{"Havoc Champion", 1, {"Plasma gun", "Astartes chainsword"}},
                    {"Havoc w/ autocannon", 4, {"Havoc autocannon", "Close combat weapon"}}},
                   30)},
        {termagants()}));
    add_test_record(scenario, Side::A, "d148_targeter", {"Havocs"});
    GameState gs = build(scenario);
    Unit& havoc = unit_with(gs, Side::A, "Havoc Champion");
    EXPECT_FALSE(attached_to(gs, "Targeter", havoc.id));
    EXPECT_EQ(leadership_characteristic(gs, havoc, havoc.models.front()), 6);
}

// ==== 22.01 Aura abilities ====

TEST(R22_01_AuraAbilities, AModelIsWithinRangeOfItsOwnAura) {
    GameState gs = build(with_stock_rules(base_battle()));
    Unit& tyrant = unit_with(gs, Side::B, "Hive Tyrant");
    const Model& ht = tyrant.models.front();
    const Unit& target = unit_with(gs, Side::A, "Havoc Champion");
    // Onslaught: its own ranged weapons have [LETHAL HITS]; Synapse: its own melee attacks +1 S (a SYNAPSE model).
    EXPECT_TRUE(weapon_abilities(gs, tyrant, ht, weapon_of(ht, "Heavy venom cannon")).has<ability::LethalHits>());
    EXPECT_FALSE(weapon_abilities(tyrant, ht, weapon_of(ht, "Heavy venom cannon")).has<ability::LethalHits>());
    EXPECT_EQ(attack_profile(gs, ht, "Monstrous bonesword and lash whip", target, kFighting).strength, 10);
}

TEST(R22_01_AuraAbilities, TheSameAuraAppliesToAUnitOnce) {
    GameState gs = build(with_stock_rules(small_battle({havocs()}, {termagants(), hive_tyrant(40), hive_tyrant(52)})));
    Unit& gants = unit_with(gs, Side::B, "Termagants");
    std::vector<Unit*> tyrants;
    for (Unit& u : gs.units) {
        if (u.side == Side::B && u.models.front().type_name == "Hive Tyrant") tyrants.push_back(&u);
    }
    ASSERT_EQ(tyrants.size(), 2u);
    row_at(*tyrants[0], 10, 30);
    row_at(*tyrants[1], 16, 30);
    row_below(gants, tyrants[0]->models.front(), 1.0f);  // within 6" of both
    const Unit& target = unit_with(gs, Side::A, "Havoc Champion");
    const Model& gant = gants.models.front();
    const RecordAttackEffects fx =
        record_attack_effects(gs, gants, gant, weapon_of(gant, "Chitinous claws and teeth"), target);
    EXPECT_EQ(fx.of(ModifiedValue::Strength).size(), 1u);
    EXPECT_EQ(attack_profile(gs, gant, "Chitinous claws and teeth", target, kFighting).strength, 4);
}

TEST(R22_01_AuraAbilities, AUnitWithinRangeIsAffectedAndOneBeyondIsNot) {
    GameState gs = build(with_stock_rules(base_battle()));
    Unit& gants = unit_with(gs, Side::B, "Termagants");
    Unit& tyrant = unit_with(gs, Side::B, "Hive Tyrant");
    row_at(tyrant, 30, 30);
    const Unit& target = unit_with(gs, Side::A, "Havoc Champion");
    const Model& gant = gants.models.front();
    row_below(gants, tyrant.models.front(), 6.0f);
    EXPECT_EQ(attack_profile(gs, gant, "Chitinous claws and teeth", target, kFighting).strength, 4);  // within 6"
    EXPECT_TRUE(weapon_abilities(gs, gants, gant, weapon_of(gant, "Fleshborer")).has<ability::LethalHits>());
    row_below(gants, tyrant.models.front(), 6.1f);
    EXPECT_EQ(attack_profile(gs, gant, "Chitinous claws and teeth", target, kFighting).strength, 3);  // beyond
    EXPECT_FALSE(weapon_abilities(gs, gants, gant, weapon_of(gant, "Fleshborer")).has<ability::LethalHits>());
}

TEST(R22_01_AuraAbilities, NeitherAnEnemyUnitNorOneOffTheBattlefieldIsAffected) {
    GameState gs = build(with_stock_rules(base_battle()));
    Unit& tyrant = unit_with(gs, Side::B, "Hive Tyrant");
    Unit& havoc = unit_with(gs, Side::A, "Havoc Champion");
    row_at(tyrant, 30, 30);
    row_below(havoc, tyrant.models.front(), 1.0f);
    const Model& champion = model_of(havoc, "Havoc Champion");
    EXPECT_FALSE(weapon_abilities(gs, havoc, champion, weapon_of(champion, "Plasma gun")).has<ability::LethalHits>());
    // The Hive Tyrant in strategic reserves: no aura from it (22.01: "while ... on the battlefield").
    Unit& gants = unit_with(gs, Side::B, "Termagants");
    row_below(gants, tyrant.models.front(), 1.0f);
    const Model& gant = gants.models.front();
    ASSERT_TRUE(weapon_abilities(gs, gants, gant, weapon_of(gant, "Fleshborer")).has<ability::LethalHits>());
    const auto it = std::find_if(gs.units.begin(), gs.units.end(), [&](const Unit& u) { return u.id == tyrant.id; });
    gs.reserves.push_back(*it);
    gs.units.erase(it);
    Unit& gants_now = unit_with(gs, Side::B, "Termagants");
    const Model& gant_now = gants_now.models.front();
    EXPECT_FALSE(weapon_abilities(gs, gants_now, gant_now, weapon_of(gant_now, "Fleshborer")).has<ability::LethalHits>());
}

// ==== the passive blocks ====

TEST(D148_Blocks, CharacteristicModifiersReachEveryReader) {
    Json scenario = with_stock_rules(base_battle());
    add_test_record(scenario, Side::B, "d148_hardened", {"Termagants"});
    GameState gs = build(scenario);
    const Unit& gants = unit_with(gs, Side::B, "Termagants");
    const Model& gant = gants.models.front();
    EXPECT_FLOAT_EQ(*move_mm(gs, gants, gant), *move_mm(gants, gant) + in(2.0f));
    EXPECT_EQ(toughness(gs, gants, gant), 4);
    EXPECT_EQ(save_characteristic(gs, gants, gant), 4);
    EXPECT_EQ(leadership_characteristic(gs, gants, gant), 7);
    EXPECT_EQ(objective_control_characteristic(gs, gants, gant), 3);
    EXPECT_EQ(model_toughness(gs, gants, gant).applied.size(), 1u);
    EXPECT_EQ(model_toughness(gs, gants, gant).applied.front().source.record, record_index(gs, "Hardened"));
    // The engine's readers: the target's T (05.02), the allocation groups' Sv (05.03), the Ld of its tests (01.06),
    // its OC (14.02).
    EXPECT_EQ(target_toughness(gs, gants), 4);
    for (const AllocationGroup& g : create_allocation_groups(gs, gants)) EXPECT_EQ(g.save, 4);
    EXPECT_EQ(leadership_target(gs, gants), 7);
    EXPECT_EQ(objective_control(gs, gants, gant), 3);
    // Another unit is untouched.
    const Unit& tyrant = unit_with(gs, Side::B, "Hive Tyrant");
    EXPECT_EQ(toughness(gs, tyrant, tyrant.models.front()), 10);
}

TEST(R02_02_02_IgnoreModifiers, DetrimentalModifiersAreIgnoredAndBeneficialOnesKept) {
    Json hobbled = with_stock_rules(base_battle());
    add_test_record(hobbled, Side::B, "d148_hobbled", {"Termagants"});
    Json steady = hobbled;
    add_test_record(steady, Side::B, "d148_steady", {"Termagants"});
    {
        GameState gs = build(hobbled);
        const Unit& gants = unit_with(gs, Side::B, "Termagants");
        EXPECT_FLOAT_EQ(*move_mm(gs, gants, gants.models.front()), in(5.0f));  // 6" -2" +1"
    }
    {
        GameState gs = build(steady);
        const Unit& gants = unit_with(gs, Side::B, "Termagants");
        const ModifiedDistance m = model_move(gs, gants, gants.models.front());
        EXPECT_FLOAT_EQ(m.value_mm, in(7.0f));  // the -2" ignored, the +1" kept (the app's example)
        EXPECT_EQ(m.ignored.size(), 1u);
    }
}

TEST(R05_04_02_ModifyingDamage, AttacksAgainstTheUnitHaveTheirDamageModified) {
    Json scenario = with_stock_rules(base_battle());
    add_test_record(scenario, Side::A, "d148_thick_hide", {"Havocs"});
    GameState gs = build(scenario);
    Unit& havoc = unit_with(gs, Side::A, "Havoc Champion");
    const Unit& tyrant = unit_with(gs, Side::B, "Hive Tyrant");
    const Unit& gants = unit_with(gs, Side::B, "Termagants");
    // At the Havocs: the bonesword's D3 is 2; the claws' D1 stays 1 (02.02.01: D is at least 1).
    EXPECT_EQ(attack_profile(gs, tyrant.models.front(), "Monstrous bonesword and lash whip", havoc, kFighting).damage,
              DiceExpr::fixed(2));
    EXPECT_EQ(attack_profile(gs, gants.models.front(), "Chitinous claws and teeth", havoc, kFighting).damage,
              DiceExpr::fixed(1));
    // The Havocs' own attacks are untouched.
    const Model& champion = model_of(havoc, "Havoc Champion");
    EXPECT_EQ(attack_profile(gs, champion, "Astartes chainsword", gants, kFighting).damage, DiceExpr::fixed(1));
    // A random D: the lascannon's D6+1 at a unit with the -1 is D6; a D6 at -1 rolls at least 1 (02.02.01).
    EXPECT_EQ(characteristic_from_faces(DiceExpr{1, 6, -1}, std::vector<int>{1}).value, 1);
    EXPECT_EQ(characteristic_from_faces(DiceExpr{1, 6, -1}, std::vector<int>{4}).value, 3);
    // And the bonesword at the Termagants keeps its D3.
    EXPECT_EQ(attack_profile(gs, tyrant.models.front(), "Monstrous bonesword and lash whip", gants, kFighting).damage,
              DiceExpr::fixed(3));
}

TEST(D148_Blocks, CriticalThresholdsAreTheAttackersAndFollowTheirFilters) {
    Json scenario = with_stock_rules(base_battle());
    add_test_record(scenario, Side::B, "d148_keen", {"Termagants"});
    GameState gs = build(scenario);
    Unit& gants = unit_with(gs, Side::B, "Termagants");
    row_at(gants, 5, 40);  // no aura of the Hive Tyrant's
    const Unit& havoc = unit_with(gs, Side::A, "Havoc Champion");
    const Unit& tyrant = unit_with(gs, Side::B, "Hive Tyrant");
    const Model& gant = gants.models.front();
    const AttackProfile at_havocs = attack_profile(gs, gant, "Fleshborer", havoc, kShooting);
    EXPECT_EQ(at_havocs.critical_hit_on, 5);
    EXPECT_EQ(at_havocs.critical_wound_on, 4);  // the Havocs are INFANTRY
    const AttackProfile melee = attack_profile(gs, gant, "Chitinous claws and teeth", havoc, kFighting);
    EXPECT_EQ(melee.critical_hit_on, 6);  // ranged attacks only
    EXPECT_EQ(melee.critical_wound_on, 4);
    // A friendly unit as target (to read the filter): the Hive Tyrant is no INFANTRY.
    EXPECT_EQ(attack_profile(gs, gant, "Fleshborer", tyrant, kShooting).critical_wound_on, 6);
    // 05.01: an unmodified 5 is then a critical hit.
    ScriptedDice dice{5};
    EXPECT_EQ(make_hit_rolls(dice, at_havocs, 1).critical_hits(), 1);
    // The profile keeps the threshold through a save (omitted at 6).
    EXPECT_EQ(Json(at_havocs).at("critical_hit_on"), 5);
    EXPECT_FALSE(Json(melee).contains("critical_hit_on"));
    EXPECT_EQ(Json(at_havocs).get<AttackProfile>(), at_havocs);
}

TEST(D148_Blocks, ARecordsCoverIsTheBenefitOfCoverAgainstRangedAttacks) {
    Json scenario = with_stock_rules(base_battle());
    add_test_record(scenario, Side::B, "d148_shrouded", {"Termagants"});
    GameState gs = build(scenario);
    Unit& havoc = unit_with(gs, Side::A, "Havoc Champion");
    const Unit& gants = unit_with(gs, Side::B, "Termagants");
    const Unit& tyrant = unit_with(gs, Side::B, "Hive Tyrant");
    EXPECT_TRUE(record_cover(gs, gants));
    EXPECT_FALSE(record_cover(gs, tyrant));
    const Model& gunner = model_of(havoc, "Havoc w/ lascannon");
    const std::size_t w = weapon_index(gunner, "Havoc lascannon");
    const std::vector<ShotDeclaration> at_gants{ShotDeclaration{gunner.id, w, 0, gants.id}};
    const std::vector<ShotDeclaration> at_tyrant{ShotDeclaration{gunner.id, w, 0, tyrant.id}};
    EXPECT_TRUE(make_weapon_selections(gs, havoc, ShootingType::Normal, at_gants).front().benefit_of_cover);
    EXPECT_FALSE(make_weapon_selections(gs, havoc, ShootingType::Normal, at_tyrant).front().benefit_of_cover);
    // (The Havocs ignore their BS's modifiers: Stabilisation Talons.) The Chaos Lord's plasma pistol: BS 2+ worsened.
    Json with_lord = with_stock_rules(small_battle(
        {unit_json("chaos_chaos_space_marines/chaos_lord.json", {{"Chaos Lord", 1, {"Plasma pistol", "Astartes chainblade"}}}, 30)},
        {termagants()}));
    add_test_record(with_lord, Side::B, "d148_shrouded", {"Termagants"});
    GameState lord_gs = build(with_lord);
    Unit& lord = unit_with(lord_gs, Side::A, "Chaos Lord");
    const Unit& lord_target = unit_with(lord_gs, Side::B, "Termagants");
    const std::vector<ShotDeclaration> pistol{
        ShotDeclaration{lord.models.front().id, weapon_index(lord.models.front(), "Plasma pistol"), 0, lord_target.id}};
    const std::vector<WeaponSelection> sel = make_weapon_selections(lord_gs, lord, ShootingType::Normal, pistol);
    ASSERT_TRUE(sel.front().benefit_of_cover);
    EXPECT_EQ(gather_attack_batches(lord_gs, sel, kShooting).front().profile.skill, 3);  // 13.08
}
