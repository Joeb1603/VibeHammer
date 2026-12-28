// M167 (D-173): the allied units' rules in the Chaos Space Marines catalogue (batch 4.2): the Chaos Daemons, Chaos
// Knights, Titans and Unaligned Forces datasheets a Chaos Space Marines army can take (answer 2), 140 records in
// data/rules/chaos_chaos_space_marines/ (15 of them rules not in play: they act only in an army of another faction,
// D-163 section 4), and three gap records (Soul Grinders' and the Chaos Land Raider's Damaged, Skarbrand's Murderlust,
// the Blue Scribes' Sorcerous Barrages). Four texts wait for M168 by D-173's own decisions (Executioner, Exploding
// Horrors, Shadow Form, Unrestrained Terror), beside the seven the survey gave M168. The forms they needed (D-173): a
// rule not in play (`"not_in_play"`, the inventory's status not_in_play), a shared rule that is each datasheet's own
// (`"any_army_faction"`), a stated cost multiplied (Striding Colossus, `"cp": {"multiply": N}`), the units hit by attacks
// made with named weapons (`"select"`'s `"weapons"`), an enemy unit engaged with friendly units, the enemy unit selected
// to fight as a rule's subject (`"who": "trigger"`), and a core ability granted to the unit while it is led.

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
#include "core/model/attached.hpp"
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
#include "support/monster_fixtures.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using wh40k::test::build;
using wh40k::test::later_rule_names;
using wh40k::test::without_records;
using wh40k::test::csm_strike_force;
using wh40k::test::repo_root;
using wh40k::test::small_battle;
using wh40k::test::unit_json;
using wh40k::test::unit_with;
using wh40k::test::weapon_of;
using wh40k::test::with_stock_rules;
using Json = nlohmann::json;

namespace {

const std::filesystem::path kRules = "data/rules/chaos_chaos_space_marines";

// A unit of the datasheet at `path` (under data/units/): each model type its minimum count (the first one's if none
// has one) with its default wargear, a row at `x`.
Json sheet_unit(const std::string& path, float x) {
    const Json sheet = read_json_file(repo_root() / "data/units" / path);
    std::vector<wh40k::test::ModelsJson> models;
    for (const Json& t : sheet.at("model_types")) {
        const int min = t.value("min", 0);
        if (min <= 0) continue;
        models.push_back({t.at("name").get<std::string>(), min, t.at("default_weapons").get<std::vector<std::string>>()});
    }
    if (models.empty()) {
        const Json& t = sheet.at("model_types").front();
        models.push_back({t.at("name").get<std::string>(), 1, t.at("default_weapons").get<std::vector<std::string>>()});
    }
    return unit_json(path, models, x);
}

std::string sheet_name(const std::string& path) {
    return read_json_file(repo_root() / "data/units" / path).at("name").get<std::string>();
}

Json termagants(float x = 20.0f) {
    return unit_json("tyranids/termagants.json", {{"Termagants", 10, {"Fleshborer", "Chitinous claws and teeth"}}}, x);
}
Json brigand(float x = 30.0f) { return sheet_unit("chaos_chaos_knights_library/war_dog_brigand.json", x); }
Json acheron(float x = 30.0f) { return sheet_unit("chaos_chaos_knights_library/chaos_cerastus_knight_acheron.json", x); }
Json warhound(float x = 30.0f) { return sheet_unit("library_titans/warhound_titan.json", x); }
Json skarbrand(float x = 30.0f) { return sheet_unit("chaos_chaos_daemons_library/skarbrand.json", x); }
Json nurglings(float x = 30.0f) { return sheet_unit("chaos_chaos_daemons_library/nurglings.json", x); }

// The stock Chaos Space Marines list with `units` added, so its inventory lists their datasheets' rules.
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

// Side A the Chaos Space Marines (the stock list and `a`), side B the stock Tyranids.
Json battle_json(const std::vector<Json>& a, const std::vector<Json>& b = {termagants()}) {
    Json scenario = small_battle(a, b);
    scenario["points_limit"] = 2000;
    // Side A's zone 20" deep, so the Titans' hulls fit wholly within it.
    scenario["sides"]["A"]["deployment_zone"]["depth_in"] = 20;
    return with_stock_rules(std::move(scenario), list_with(a));
}

GameState battle(const std::vector<Json>& a, const std::vector<Json>& b = {termagants()}) { return build(battle_json(a, b)); }

Json record_json(const std::string& file) { return read_json_file(repo_root() / kRules / (file + ".json")); }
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

// The side A inventory's entry of the rule `name` with the source text's `hash`.
const InventoryRule* inventory_rule(const GameState& gs, const std::string& name, const std::string& hash) {
    for (const InventoryRule& r : gs.army_rules->sides[0].rules) {
        if (r.key.name == name && r.hash == hash) return &r;
    }
    return nullptr;
}

std::optional<std::uint32_t> record_with_hash(const GameState& gs, const std::string& name, const std::string& hash) {
    for (std::uint32_t i = 0; i < gs.army_rules->records.size(); ++i) {
        const RuleRecord& r = gs.army_rules->records[i];
        if (r.key.name == name && r.hash == hash) return i;
    }
    return std::nullopt;
}

// The record of `file` attached to a unit of side A of the datasheet at `path` (a rule of that datasheet).
std::uint32_t attached_to(const GameState& gs, const std::string& file, const std::string& path) {
    const Json j = record_json(file);
    const auto i = record_with_hash(gs, j.at("source").at("name").get<std::string>(),
                                    j.at("source").at("hash").get<std::string>());
    if (!i) throw std::logic_error("no record " + file);
    for (const RecordAttachment& a : gs.army_rules->attachments) {
        if (a.record != *i || !a.unit) continue;
        const Unit* u = gs.find_unit(*a.unit);
        if (u != nullptr && u->side == Side::A && u->name == sheet_name(path)) return *i;
    }
    throw std::logic_error(file + " is not attached to " + path);
}

// The check every record of the milestone gets (AR_<Rule>): with its datasheet's unit in a Chaos Space Marines army,
// the inventory lists the rule as applied by its record, and the record attaches to that unit.
void expect_attaches(const std::string& file, const std::string& path) {
    const Json j = record_json(file);
    EXPECT_EQ(Json(parse_rule_record(j, file)), j);
    const GameState gs = battle({sheet_unit(path, 30.0f)});
    const InventoryRule* r =
        inventory_rule(gs, j.at("source").at("name").get<std::string>(), j.at("source").at("hash").get<std::string>());
    ASSERT_NE(r, nullptr);
    EXPECT_TRUE(r->status == RuleStatus::Record || r->status == RuleStatus::HandWritten) << r->reason;
    EXPECT_NO_THROW((void)attached_to(gs, file, path));
}

// The check of a rule not in play: listed with status not_in_play and its reason, its record not copied into the game.
void expect_not_in_play(const std::string& file, const std::string& path, const std::string& faction) {
    const Json j = record_json(file);
    EXPECT_EQ(Json(parse_rule_record(j, file)), j);
    EXPECT_EQ(parse_rule_record(j, file).not_in_play, faction);
    const GameState gs = battle({sheet_unit(path, 30.0f)});
    const std::string name = j.at("source").at("name").get<std::string>();
    const std::string hash = j.at("source").at("hash").get<std::string>();
    const InventoryRule* r = inventory_rule(gs, name, hash);
    ASSERT_NE(r, nullptr);
    EXPECT_EQ(r->status, RuleStatus::NotInPlay);
    EXPECT_EQ(r->reason, "D-173: not in play: needs the army faction " + faction);
    EXPECT_FALSE(record_with_hash(gs, name, hash).has_value());
}

std::vector<TriggeredRule> fired(const GameState& gs, const detail::Trigger& t, std::uint32_t record) {
    std::vector<TriggeredRule> out;
    for (const TriggeredRule& r : detail::triggered_rules(gs, t)) {
        if (r.record == record) out.push_back(r);
    }
    return out;
}

GameState at(GameState gs, Stage stage, Side turn, int round = 1) {
    gs.flow.stage = stage;
    gs.flow.battle_round = round;
    gs.flow.turn_in_round = turn == gs.first_turn ? 0 : 1;
    gs.command_points = {3, 3};
    return gs;
}

int attack_shift(const RecordAttackEffects& fx, ModifiedValue v, std::uint32_t record) {
    int out = 0;
    for (const auto& [value, m] : fx.modifiers) {
        if (value != v || m.source.record != record) continue;
        if (m.op == ModifierOp::Add) out += m.amount.fixed_value();
        if (m.op == ModifierOp::Subtract) out -= m.amount.fixed_value();
    }
    return out;
}

// The rows of the survey this milestone covers: its own and the allied rules that are no record ("none").
std::vector<Json> m167_rows() {
    const Json survey = read_json_file(repo_root() / "docs/dev/coverage/batch42_survey.json");
    std::vector<Json> out;
    for (const Json& row : survey.at("rows")) {
        if (row.at("record") == "M167" || (row.at("record") == "none" && row.at("faction") == "allied")) out.push_back(row);
    }
    return out;
}

const std::vector<std::string>& gap_files() {
    static const std::vector<std::string> files{"damaged_1_5_wounds_remaining_daemon_engines", "murderlust",
                                                "xiratps_sorcerous_barrages"};
    return files;
}

}  // namespace

// ==== The survey: every M167 row is applied, not in play, or waits ====

TEST(D173_Survey, EveryM167RowIsAppliedOrNotInPlay) {
    const Json report = read_json_file(repo_root() / "docs/dev/coverage/army_rules.json");
    std::map<std::pair<std::string, std::string>, std::vector<std::string>> status;
    for (const Json& entry : report.at("catalogues")) {
        if (entry.at("catalogue").get<std::string>().find("/chaos_chaos_space_marines.json") == std::string::npos) continue;
        for (const Json& r : entry.at("rules")) {
            status[{r.at("hash").get<std::string>(), r.at("key").at("kind").get<std::string>()}].push_back(
                r.at("status").get<std::string>());
        }
    }
    // D-173's own decisions: five texts no block of ours fits yet (Horrible Fascination: Codex's round 2, section 8).
    // M168 (D-174) applied four of them; M168b (D-175) Shadow Form.
    const std::set<std::string> waiting{};
    // D-163 section 4's nine and the six Chaos Daemons detachment rules BSData links as shared rules (D-173).
    const std::set<std::string> not_in_play{"Disciples of Be'lakor", "Gloam Rot", "Murderer's Cowl", "Penumbral Puppetry",
                                            "Seductive Gambit", "Shadow's Caress", "Greater Daemon of Khorne (Aura)",
                                            "Greater Daemon of Nurgle (Aura)", "Greater Daemon of Slaanesh (Aura)",
                                            "Greater Daemon of Tzeentch (Aura)", "Harbingers of Dread",
                                            "The Shadow of Chaos", "Warp Rifts", "Seed the Garden of Nurgle",
                                            "The Dark Master (Aura)"};
    int rows = 0;
    int applied = 0;
    int out_of_play = 0;
    for (const Json& row : m167_rows()) {
        ++rows;
        const std::string name = row.at("name").get<std::string>();
        SCOPED_TRACE(name);
        const std::pair<std::string, std::string> key{row.at("hash").get<std::string>(), row.at("kind").get<std::string>()};
        ASSERT_EQ(status.count(key), 1u);
        const std::vector<std::string>& s = status.at(key);
        const auto all = [&](const std::string& want) {
            return std::all_of(s.begin(), s.end(), [&](const std::string& x) { return x == want; });
        };
        if (waiting.count(name) != 0) {
            EXPECT_TRUE(all("not_applied"));
        } else if (not_in_play.count(name) != 0) {
            ++out_of_play;
            EXPECT_TRUE(all("not_in_play"));
        } else {
            ++applied;
            EXPECT_TRUE(std::all_of(s.begin(), s.end(),
                                    [](const std::string& x) { return x == "record" || x == "hand_written"; }));
        }
    }
    EXPECT_EQ(rows, 143);
    EXPECT_EQ(out_of_play, 15);
    EXPECT_EQ(applied, 128);
}

TEST(D173_Survey, EveryRecordOfTheMilestoneLoadsAndIsWrittenBackExactly) {
    std::set<std::string> hashes;
    for (const Json& row : m167_rows()) hashes.insert(row.at("hash").get<std::string>());
    int records = 0;
    for (const auto& entry : std::filesystem::directory_iterator(repo_root() / kRules)) {
        const Json j = read_json_file(entry.path());
        if (hashes.count(j.at("source").at("hash").get<std::string>()) == 0) continue;
        ++records;
        SCOPED_TRACE(entry.path().filename().string());
        EXPECT_EQ(Json(parse_rule_record(j, entry.path().string())), j);
    }
    // 138 rows' records, and the second of No Prey Can Evade's two (the War Dog Karnivore's own Karnivore); M168
    // (D-174): four of the rows that waited (Executioner, Exploding Horrors, Horrible Fascination, Unrestrained Terror);
    // M168b (D-175): and the last, Shadow Form.
    EXPECT_EQ(records, 144);
    for (const std::string& file : gap_files()) {
        SCOPED_TRACE(file);
        const Json j = record_json(file);
        EXPECT_EQ(Json(parse_rule_record(j, file)), j);
    }
}

// ==== The record format (D-173) ====

TEST(D173_Reader, TheNewFormsRead) {
    EXPECT_EQ(parsed("gloam_rot_not_in_play").not_in_play, "Legiones Daemonica");
    EXPECT_TRUE(parsed("gloam_rot_not_in_play").effects.empty());
    EXPECT_TRUE(parsed("invulnerable_save_chaos_knights").any_army_faction);
    EXPECT_FALSE(parsed("brigand").any_army_faction);
    EXPECT_EQ(parsed("striding_colossus_warhound").effects.front().cost_multiply, 2);
    EXPECT_EQ(parsed("striding_colossus_reaver_warbringer").effects.front().cost_multiply, 3);
    EXPECT_EQ(parsed("striding_colossus_warlord").effects.front().cost_multiply, 4);
    const RuleRecord searing = parsed("searing_flames");
    EXPECT_EQ(std::get<RecordSelect>(searing.effects.front().steps.at(0)).weapons,
              std::vector<std::string>{"Acheron flame cannon"});
    const RuleRecord mischief = parsed("mischief_makers");
    EXPECT_EQ(mischief.effects.front().who, RecordWho::Trigger);
    EXPECT_TRUE(mischief.effects.front().trigger->units->near_engaged);
    const RuleRecord swallow = parsed("swallow_energy");
    EXPECT_EQ(swallow.effects.front().when, RecordWhen::Led);
    EXPECT_EQ(swallow.effects.front().who, RecordWho::Unit);
}

TEST(D173_Reader, MalformedFormsAreRefusedWithTheirReason) {
    const auto refused = [](const Json& j, const std::string& needle) {
        const std::string why = record_refusal(j);
        EXPECT_TRUE(has(why, needle)) << j.dump() << "\n" << why;
    };
    Json j = record_json("gloam_rot_not_in_play");
    j["not_in_play"] = Json::object();
    refused(j, "D-173: \"not_in_play\" names the army faction it needs");
    j = record_json("gloam_rot_not_in_play");
    j["effects"] = record_json("brigand").at("effects");
    refused(j, "D-173: a rule not in play has no effects");
    j = record_json("brigand");
    j["any_army_faction"] = true;
    refused(j, "D-173: \"any_army_faction\" is a shared rule's");
    j = record_json("invulnerable_save_chaos_knights");
    j["any_army_faction"] = false;
    refused(j, "D-173: \"any_army_faction\" is true or omitted");
    j = record_json("striding_colossus_warhound");
    j["effects"][0]["do"][0]["cp"]["multiply"] = 1;
    refused(j, "D-173: a stated cost is multiplied by 2 or more");
    j = record_json("striding_colossus_warhound");
    j["effects"][0]["decision"] = "optional";
    refused(j, "D-173 (own decision): a multiplied stated cost");
    j = record_json("searing_flames");
    j["effects"][0]["do"][0]["select"]["units"].erase("hit");
    refused(j, "D-173: \"weapons\" goes with \"hit\"");
    j = record_json("mischief_makers");
    j["effects"][0]["when"]["units"]["side"] = "friendly";
    refused(j, "D-164: Engagement Range is of enemy units (03.04)");
    j = record_json("devastating_charge");
    j["effects"][0]["do"][0]["test"]["units"].erase("engaged");
    refused(j, "D-173: \"from\": \"unit\" measures a filter's");
    j = record_json("devastating_charge");
    j["effects"][0]["do"][0]["test"]["from"] = "army";
    refused(j, "D-165: \"from\" is \"trigger\", \"unit\" or \"victim\"");  // M168 (D-174): or "victim"
}

// ==== Rules not in play (D-163 section 4, D-173) ====

TEST(D173_NotInPlay, TheInventoryCountsThemApartFromTheRulesNotApplied) {
    const GameState gs = battle({sheet_unit("chaos_chaos_daemons_library/belakor.json", 30.0f)});
    const SideInventory& inv = gs.army_rules->sides[0];
    EXPECT_GE(inv.not_in_play(), 1);
    EXPECT_EQ(inv.applied() + inv.not_applied() + inv.not_in_play(), static_cast<int>(inv.rules.size()));
    EXPECT_FALSE(is_applied(RuleStatus::NotInPlay));
    EXPECT_TRUE(is_applied(RuleStatus::Record));
    EXPECT_EQ(to_string(RuleStatus::NotInPlay), "not_in_play");
    EXPECT_EQ(rule_status_from_string("not_in_play"), RuleStatus::NotInPlay);
}

// ==== A shared rule that is each datasheet's own (D-173) ====

TEST(AR_InvulnerableSave, AChaosKnightHasA5PlusInvulnerableSaveAgainstRangedAttacksInAnyArmy) {
    const GameState gs = battle({brigand()});
    (void)attached_to(gs, "invulnerable_save_chaos_knights", "chaos_chaos_knights_library/war_dog_brigand.json");
    const Unit& dog = unit_with(const_cast<GameState&>(gs), Side::A, "War Dog Brigand");
    const Model& m = dog.models.front();
    EXPECT_EQ(model_invuln_save(gs, dog, m, WeaponKind::Ranged).value, 5);
    EXPECT_NE(model_invuln_save(gs, dog, m, WeaponKind::Melee).value, 5);
}

TEST(AR_ScuttlingWalker, TheSoulGrindersSharedRuleAttaches) {
    expect_attaches("scuttling_walker_soul_grinder", "chaos_chaos_daemons_library/khorne_soul_grinder.json");
}

TEST(AR_Huntmaster, TheMagaerasAuraAttaches) {
    expect_attaches("huntmaster", "chaos_chaos_knights_library/chaos_questoris_knight_magaera.json");
}

// ==== A stated cost multiplied (Striding Colossus, 15.01.01) ====

TEST(AR_StridingColossus, TheWarhoundDoublesTheStatedCostOfAStratagemThatTargetsIt) {
    GameState gs = battle({warhound()});
    (void)attached_to(gs, "striding_colossus_warhound", "library_titans/warhound_titan.json");
    const UnitId titan = unit_with(gs, Side::A, "Warhound Titan").id;
    const UnitId other = gs.units.front().id == titan ? gs.units.back().id : gs.units.front().id;
    EXPECT_EQ(stated_cost_multiplier(gs, Side::A, {titan}), 2);
    EXPECT_EQ(stated_cost(gs, Side::A, 1, {titan}), 2);
    EXPECT_EQ(stated_cost(gs, Side::A, 2, {titan}), 4);
    EXPECT_EQ(stated_cost(gs, Side::A, 1, {other}), 1);
    EXPECT_EQ(stated_cost(gs, Side::A, 0, {titan}), 0);
    EXPECT_EQ(stratagem_use_total(gs, Side::A, Stratagem::CommandReroll, std::nullopt, {titan}, std::nullopt), 2);
    EXPECT_EQ(stratagem_use_total(gs, Side::A, Stratagem::CommandReroll, std::nullopt, {other}, std::nullopt), 1);
    // Only its own side's stratagems target it.
    EXPECT_EQ(stated_cost_multiplier(gs, Side::B, {titan}), 1);
}

TEST(AR_StridingColossus, TheReaverAndWarbringerTripleItAndTheWarlordQuadruplesIt) {
    expect_attaches("striding_colossus_reaver_warbringer", "library_titans/reaver_titan.json");
    expect_attaches("striding_colossus_warlord", "library_titans/warlord_titan.json");
    GameState gs = battle({sheet_unit("library_titans/warlord_titan.json", 30.0f)});
    const UnitId titan = unit_with(gs, Side::A, "Warlord Titan").id;
    EXPECT_EQ(stated_cost(gs, Side::A, 1, {titan}), 4);
}

// ==== The units hit by attacks made with named weapons (Searing Flames) ====

TEST(AR_SearingFlames, OnlyAUnitHitByTheAcheronFlameCannonIsACandidate) {
    GameState gs = at(battle({acheron()}), Stage::Shoot, Side::A);
    const std::uint32_t rec =
        attached_to(gs, "searing_flames", "chaos_chaos_knights_library/chaos_cerastus_knight_acheron.json");
    const Unit& knight = unit_with(gs, Side::A, "Chaos Cerastus Knight Acheron");
    const UnitId gaunts = unit_with(gs, Side::B, "Termagants").id;
    detail::Trigger t;
    t.kind = RecordTrigger::HasShot;
    t.unit = knight.id;
    t.shooters = {knight.models.front().id};
    t.hits = {{knight.models.front().id, gaunts}};
    t.hit_profiles = {"Twin heavy bolter"};
    std::vector<TriggeredRule> rules = fired(gs, t, rec);
    EXPECT_TRUE(rules.empty() || rules.front().candidates.empty());
    t.hit_profiles = {"Acheron flame cannon"};
    rules = fired(gs, t, rec);
    ASSERT_EQ(rules.size(), 1u);
    EXPECT_EQ(rules.front().candidates, std::vector<UnitId>{gaunts});
}

// ==== Skarbrand's Murderlust and the Daemon Engines' Damaged (gap records, D-173) ====

TEST(AR_Murderlust, SkarbrandChargesAfterAdvancing) {
    expect_attaches("murderlust", "chaos_chaos_daemons_library/skarbrand.json");
    const GameState gs = battle({skarbrand()});
    const Unit& s = unit_with(const_cast<GameState&>(gs), Side::A, "Skarbrand");
    EXPECT_TRUE(record_eligible_after(gs, s, true, MoveType::Advance));
}

TEST(AR_Damaged, TheSoulGrindersHitMinusOneAtOneToFiveWoundsRemaining) {
    expect_attaches("damaged_1_5_wounds_remaining_daemon_engines", "chaos_chaos_daemons_library/khorne_soul_grinder.json");
}

TEST(AR_XiratpsSorcerousBarrages, TheBlueScribesRuleAttaches) {
    expect_attaches("xiratps_sorcerous_barrages", "chaos_chaos_daemons_library/the_blue_scribes.json");
}

// ==== Mischief Makers: the enemy unit selected to fight (D-173) ====

TEST(AR_MischiefMakers, AnEnemyUnitEngagedWithTheNurglingsHitsMinusOneInMelee) {
    GameState gs = at(battle({nurglings()}), Stage::Fight, Side::B);
    const std::uint32_t rec = attached_to(gs, "mischief_makers", "chaos_chaos_daemons_library/nurglings.json");
    Unit& swarm = unit_with(gs, Side::A, "Nurgling Swarm");
    Unit& gaunts = unit_with(gs, Side::B, "Termagants");
    // Engaged: the gaunts' rank 1.5" (centre to centre) north of the Nurglings'.
    wh40k::test::monsters::place_rank(swarm, 30.0f, 20.0f);
    wh40k::test::monsters::place_rank(gaunts, 30.0f, 21.5f);
    detail::Trigger t;
    t.kind = RecordTrigger::SelectedToFight;
    t.unit = gaunts.id;
    const std::vector<TriggeredRule> rules = fired(gs, t, rec);
    ASSERT_EQ(rules.size(), 1u);
    EXPECT_EQ(rules.front().side, Side::A);
}

// ==== Codex round 1 (D-173 section 8): psychic mortal wounds, one roll or test per enemy unit ====

// Every mortal wounds step of a record whose source is a Psychic ability, anywhere in its effects.
void psychic_mortal_wounds(const Json& j, int& found, std::vector<std::string>& not_psychic) {
    if (j.is_object()) {
        if (j.contains("mortal_wounds") && j.at("mortal_wounds").is_object()) {
            ++found;
            if (j.at("mortal_wounds").value("psychic", false) != true) not_psychic.push_back(j.at("mortal_wounds").dump());
        }
        for (const auto& [k, v] : j.items()) psychic_mortal_wounds(v, found, not_psychic);
    } else if (j.is_array()) {
        for (const Json& v : j) psychic_mortal_wounds(v, found, not_psychic);
    }
}

TEST(AR_XiratpsSorcerousBarrages, EveryPsychicAbilitysMortalWoundsArePsychicAttacks) {
    // 22.03: "If a psychic ability causes a model to lose one or more wounds, each of those wounds is said to be inflicted
    // by a psychic attack" (the PSYKER's own on a 1 too).
    for (const char* file : {"xiratps_sorcerous_barrages", "warp_storms", "death_hex"}) {
        int found = 0;
        std::vector<std::string> not_psychic;
        psychic_mortal_wounds(record_json(file).at("effects"), found, not_psychic);
        EXPECT_GT(found, 0) << file;
        EXPECT_TRUE(not_psychic.empty()) << file << ": " << not_psychic.size();
    }
    const RuleRecord r = parsed("xiratps_sorcerous_barrages");
    const auto& roll = std::get<RecordRollStep>(r.effects.front().steps.front());
    for (const RecordTableRow& row : roll.table) {
        if (row.mortal_wounds) EXPECT_TRUE(row.mortal_wounds->psychic);
    }
}

std::vector<Unit*> units_named(GameState& gs, Side side, const std::string& name) {
    std::vector<Unit*> out;
    for (Unit& u : gs.units) {
        if (u.side == side && u.name == name) out.push_back(&u);
    }
    return out;
}

TEST(AR_HorrifyingBeauty, OneTestForEachEnemyUnitHoweverManyDaemonetteUnitsAreEngagedWithIt) {
    const Json d = sheet_unit("chaos_chaos_daemons_library/daemonettes.json", 12.0f);
    GameState gs = at(battle({d, sheet_unit("chaos_chaos_daemons_library/daemonettes.json", 34.0f)}), Stage::Fight, Side::B);
    const std::uint32_t rec = attached_to(gs, "horrifying_beauty", "chaos_chaos_daemons_library/daemonettes.json");
    const std::vector<Unit*> daemonettes = units_named(gs, Side::A, "Daemonettes");
    ASSERT_EQ(daemonettes.size(), 2u);
    Unit& gaunts = unit_with(gs, Side::B, "Termagants");
    wh40k::test::monsters::place_rank(*daemonettes[0], 14.0f, 10.0f);
    wh40k::test::monsters::place_rank(*daemonettes[1], 34.0f, 10.0f);
    wh40k::test::monsters::place_rank(gaunts, 34.0f, 11.5f);  // engaged with the second unit only
    detail::Trigger t;
    t.kind = RecordTrigger::StartOfPhase;
    // "one or more units from your army with this ability": one rule for the army, not one per Daemonettes unit.
    EXPECT_EQ(fired(gs, t, rec).size(), 1u);
    const auto& test = std::get<RecordTest>(gs.army_rules->records[rec].effects.front().steps.front());
    ASSERT_EQ(test.units, RecordUnits::Filter);
    EXPECT_TRUE(record_unit_matches(gs, test.filter, Side::A, gaunts));  // engaged with either unit with the ability
    wh40k::test::monsters::place_rank(gaunts, 34.0f, 20.0f);
    EXPECT_FALSE(record_unit_matches(gs, test.filter, Side::A, gaunts));
}

TEST(AR_WarpStorms, OneRollForEachEnemyUnitHoweverManyAbominantsAreWithin9Inches) {
    const Json k = sheet_unit("chaos_chaos_knights_library/knight_abominant.json", 12.0f);
    GameState gs = at(battle({k, sheet_unit("chaos_chaos_knights_library/knight_abominant.json", 36.0f)}), Stage::EndOfMovementPhase, Side::A);
    const std::uint32_t rec = attached_to(gs, "warp_storms", "chaos_chaos_knights_library/knight_abominant.json");
    const std::vector<Unit*> knights = units_named(gs, Side::A, "Knight Abominant");
    ASSERT_EQ(knights.size(), 2u);
    Unit& gaunts = unit_with(gs, Side::B, "Termagants");
    knights[0]->models.front().position = Position{wh40k::test::in(10.0f), wh40k::test::in(10.0f), 0.0f};
    knights[1]->models.front().position = Position{wh40k::test::in(34.0f), wh40k::test::in(10.0f), 0.0f};
    wh40k::test::monsters::place_rank(gaunts, 34.0f, 20.0f);  // within 9" of the second knight only
    detail::Trigger t;
    t.kind = RecordTrigger::EndOfPhase;
    EXPECT_EQ(fired(gs, t, rec).size(), 1u);
    const auto& roll = std::get<RecordRollStep>(gs.army_rules->records[rec].effects.front().steps.front());
    ASSERT_EQ(roll.units, RecordUnits::Filter);
    EXPECT_TRUE(record_unit_matches(gs, roll.filter, Side::A, gaunts));
    ASSERT_TRUE(roll.success.has_value());
    EXPECT_TRUE(roll.success->psychic);
    wh40k::test::monsters::place_rank(gaunts, 34.0f, 30.0f);
    EXPECT_FALSE(record_unit_matches(gs, roll.filter, Side::A, gaunts));
}

// ==== Each record attaches to its datasheet's unit in a Chaos Space Marines army (AR_<Rule>) ====

TEST(AR_DisciplesOfBelakor, IsNotInPlayInAChaosSpaceMarinesArmy) {
    expect_not_in_play("disciples_of_belakor_not_in_play", "chaos_chaos_daemons_library/belakor.json", "Legiones Daemonica");
}

TEST(AR_GloamRot, IsNotInPlayInAChaosSpaceMarinesArmy) {
    expect_not_in_play("gloam_rot_not_in_play", "chaos_chaos_daemons_library/beasts_of_nurgle.json", "Legiones Daemonica");
}

TEST(AR_GreaterDaemonOfKhorne, IsNotInPlayInAChaosSpaceMarinesArmy) {
    expect_not_in_play("greater_daemon_of_khorne_not_in_play", "chaos_chaos_daemons_library/bloodthirster.json", "Legiones Daemonica");
}

TEST(AR_GreaterDaemonOfNurgle, IsNotInPlayInAChaosSpaceMarinesArmy) {
    expect_not_in_play("greater_daemon_of_nurgle_not_in_play", "chaos_chaos_daemons_library/great_unclean_one.json", "Legiones Daemonica");
}

TEST(AR_GreaterDaemonOfSlaanesh, IsNotInPlayInAChaosSpaceMarinesArmy) {
    expect_not_in_play("greater_daemon_of_slaanesh_not_in_play", "chaos_chaos_daemons_library/keeper_of_secrets.json", "Legiones Daemonica");
}

TEST(AR_GreaterDaemonOfTzeentch, IsNotInPlayInAChaosSpaceMarinesArmy) {
    expect_not_in_play("greater_daemon_of_tzeentch_not_in_play", "chaos_chaos_daemons_library/kairos_fateweaver.json", "Legiones Daemonica");
}

TEST(AR_HarbingersOfDread, IsNotInPlayInAChaosSpaceMarinesArmy) {
    expect_not_in_play("harbingers_of_dread_not_in_play", "chaos_chaos_knights_library/chaos_cerastus_knight_acheron.json", "Chaos Knights");
}

TEST(AR_MurderersCowl, IsNotInPlayInAChaosSpaceMarinesArmy) {
    expect_not_in_play("murderers_cowl_not_in_play", "chaos_chaos_daemons_library/bloodcrushers.json", "Legiones Daemonica");
}

TEST(AR_PenumbralPuppetry, IsNotInPlayInAChaosSpaceMarinesArmy) {
    expect_not_in_play("penumbral_puppetry_not_in_play", "chaos_chaos_daemons_library/blue_horrors.json", "Legiones Daemonica");
}

TEST(AR_SeductiveGambit, IsNotInPlayInAChaosSpaceMarinesArmy) {
    expect_not_in_play("seductive_gambit_not_in_play", "chaos_chaos_daemons_library/contorted_epitome.json", "Legiones Daemonica");
}

TEST(AR_ShadowsCaress, IsNotInPlayInAChaosSpaceMarinesArmy) {
    expect_not_in_play("shadows_caress_not_in_play", "chaos_chaos_daemons_library/contorted_epitome.json", "Legiones Daemonica");
}

TEST(AR_TheShadowOfChaos, IsNotInPlayInAChaosSpaceMarinesArmy) {
    expect_not_in_play("the_shadow_of_chaos_not_in_play", "chaos_chaos_daemons_library/belakor.json", "Legiones Daemonica");
}

TEST(AR_WarpRifts, IsNotInPlayInAChaosSpaceMarinesArmy) {
    expect_not_in_play("warp_rifts_not_in_play", "chaos_chaos_daemons_library/belakor.json", "Legiones Daemonica");
}

TEST(AR_AGoryPath, AttachesToTheBloodmaster) {
    expect_attaches("a_gory_path", "chaos_chaos_daemons_library/bloodmaster.json");
}

TEST(AR_AlteredReality, AttachesToTheFluxmaster) {
    expect_attaches("altered_reality", "chaos_chaos_daemons_library/fluxmaster.json");
}

TEST(AR_BaneOfCowards, AttachesToTheBloodletters) {
    expect_attaches("bane_of_cowards", "chaos_chaos_daemons_library/bloodletters.json");
}

TEST(AR_BastionOfCorruption, AttachesToTheKnightTyrant) {
    expect_attaches("bastion_of_corruption", "chaos_chaos_knights_library/knight_tyrant.json");
}

TEST(AR_BeastHandler, AttachesToTheHorticulousSlimux) {
    expect_attaches("beast_handler", "chaos_chaos_daemons_library/horticulous_slimux.json");
}

TEST(AR_BlazingWarpfire, AttachesToTheExaltedFlamer) {
    expect_attaches("blazing_warpfire", "chaos_chaos_daemons_library/exalted_flamer.json");
}

TEST(AR_BlessedByThePlagueGod, AttachesToTheEpidemius) {
    expect_attaches("blessed_by_the_plague_god", "chaos_chaos_daemons_library/epidemius.json");
}

TEST(AR_BloodThrone, AttachesToTheRendmasterOnBloodThrone) {
    expect_attaches("blood_throne", "chaos_chaos_daemons_library/rendmaster_on_blood_throne.json");
}

TEST(AR_Bloodlust, AttachesToTheKnightRampager) {
    expect_attaches("bloodlust_knight_rampager", "chaos_chaos_knights_library/knight_rampager.json");
}

TEST(AR_Bloodmaster, AttachesToTheBloodmaster) {
    expect_attaches("bloodmaster", "chaos_chaos_daemons_library/bloodmaster.json");
}

TEST(AR_BoundingLeaps, AttachesToTheFlamers) {
    expect_attaches("bounding_leaps", "chaos_chaos_daemons_library/flamers.json");
}

TEST(AR_BrassStampede, AttachesToTheBloodcrushers) {
    expect_attaches("brass_stampede", "chaos_chaos_daemons_library/bloodcrushers.json");
}

TEST(AR_Brigand, AttachesToTheWarDogBrigand) {
    expect_attaches("brigand", "chaos_chaos_knights_library/war_dog_brigand.json");
}

TEST(AR_ChampionSlayer, AttachesToTheRendmasterOnBloodThrone) {
    expect_attaches("champion_slayer", "chaos_chaos_daemons_library/rendmaster_on_blood_throne.json");
}

TEST(AR_Changecaster, AttachesToTheChangecaster) {
    expect_attaches("changecaster", "chaos_chaos_daemons_library/changecaster.json");
}

TEST(AR_CloseRangeKillers, AttachesToTheKnightRuinator) {
    expect_attaches("close_range_killers", "chaos_chaos_knights_library/knight_ruinator.json");
}

TEST(AR_ConsumedWithHunger, AttachesToTheChaosCerastusKnightAtrapos) {
    expect_attaches("consumed_with_hunger", "chaos_chaos_knights_library/chaos_cerastus_knight_atrapos.json");
}

TEST(AR_CuttingDownTheFoe, AttachesToTheHellflayers) {
    expect_attaches("cutting_down_the_foe", "chaos_chaos_daemons_library/hellflayers.json");
}

TEST(AR_DaemonLordOfKhorne, AttachesToTheBloodthirster) {
    expect_attaches("daemon_lord_of_khorne", "chaos_chaos_daemons_library/bloodthirster.json");
}

TEST(AR_DaemonLordOfNurgle, AttachesToTheGreatUncleanOne) {
    expect_attaches("daemon_lord_of_nurgle", "chaos_chaos_daemons_library/great_unclean_one.json");
}

TEST(AR_DaemonLordOfSlaanesh, AttachesToTheKeeperOfSecrets) {
    expect_attaches("daemon_lord_of_slaanesh", "chaos_chaos_daemons_library/keeper_of_secrets.json");
}

TEST(AR_DaemonLordOfTzeentch, AttachesToTheLordOfChange) {
    expect_attaches("daemon_lord_of_tzeentch", "chaos_chaos_daemons_library/lord_of_change.json");
}

TEST(AR_DaemonicLocus, AttachesToTheDaemonicHeraldCrucible) {
    expect_attaches("daemonic_locus", "chaos_chaos_daemons_library/daemonic_herald_crucible.json");
}

TEST(AR_DaemonicLord, AttachesToTheDaemonPrinceOfChaos) {
    expect_attaches("daemonic_lord", "chaos_chaos_daemons_library/daemon_prince_of_chaos.json");
}

TEST(AR_Damaged110WoundsRemaining, AttachesToTheChaosCerastusKnightAcheron) {
    expect_attaches("damaged_1_10_wounds_remaining_chaos_knights", "chaos_chaos_knights_library/chaos_cerastus_knight_acheron.json");
}

TEST(AR_Damaged113WoundsRemaining, AttachesToTheWarhoundTitan) {
    expect_attaches("damaged_1_13_wounds_remaining_warhound", "library_titans/warhound_titan.json");
}

TEST(AR_Damaged120WoundsRemaining, AttachesToTheReaverTitan) {
    expect_attaches("damaged_1_20_wounds_remaining_reaver", "library_titans/reaver_titan.json");
}

TEST(AR_Damaged126WoundsRemaining, AttachesToTheWarbringerNemesisTitan) {
    expect_attaches("damaged_1_26_wounds_remaining_warbringer", "library_titans/warbringer_nemesis_titan.json");
}

TEST(AR_Damaged133WoundsRemaining, AttachesToTheWarlordTitan) {
    expect_attaches("damaged_1_33_wounds_remaining_warlord", "library_titans/warlord_titan.json");
}

TEST(AR_Damaged15WoundsRemaining, AttachesToTheWarDogBrigand) {
    expect_attaches("damaged_1_5_wounds_remaining_war_dogs", "chaos_chaos_knights_library/war_dog_brigand.json");
}

TEST(AR_Damaged16WoundsRemaining, AttachesToTheBelakor) {
    expect_attaches("damaged_1_6_wounds_remaining_greater_daemons", "chaos_chaos_daemons_library/belakor.json");
}

TEST(AR_Damaged17WoundsRemaining, AttachesToTheGreatUncleanOne) {
    expect_attaches("damaged_1_7_wounds_remaining_greater_daemons", "chaos_chaos_daemons_library/great_unclean_one.json");
}

TEST(AR_Damaged17WoundsRemaining, AttachesToTheSkarbrand) {
    expect_attaches("damaged_1_7_wounds_remaining_skarbrand", "chaos_chaos_daemons_library/skarbrand.json");
}

TEST(AR_Damaged19WoundsRemaining, AttachesToTheChaosQuestorisKnightMagaera) {
    expect_attaches("damaged_1_9_wounds_remaining_chaos_knights", "chaos_chaos_knights_library/chaos_questoris_knight_magaera.json");
}

TEST(AR_DarkFervour, AttachesToTheChaosCerastusKnightLancer) {
    expect_attaches("dark_fervour", "chaos_chaos_knights_library/chaos_cerastus_knight_lancer.json");
}

TEST(AR_DazzlingAcrobatics, AttachesToTheTheMasqueOfSlaanesh) {
    expect_attaches("dazzling_acrobatics", "chaos_chaos_daemons_library/the_masque_of_slaanesh.json");
}

TEST(AR_DeathsHeads, AttachesToThePlagueDrones) {
    expect_attaches("deaths_heads", "chaos_chaos_daemons_library/plague_drones.json");
}

TEST(AR_DelugeOfNurgle, AttachesToTheRotigus) {
    expect_attaches("deluge_of_nurgle", "chaos_chaos_daemons_library/rotigus.json");
}

TEST(AR_DevastatingCharge, AttachesToTheSkullmaster) {
    expect_attaches("devastating_charge", "chaos_chaos_daemons_library/skullmaster.json");
}

TEST(AR_DiscordantDisruption, AttachesToTheInfernalEnrapturess) {
    expect_attaches("discordant_disruption", "chaos_chaos_daemons_library/infernal_enrapturess.json");
}

TEST(AR_DiseaseOfMirth, AttachesToTheSloppityBilepiper) {
    expect_attaches("disease_of_mirth", "chaos_chaos_daemons_library/sloppity_bilepiper.json");
}

TEST(AR_DreadDominion, AttachesToTheKnightDespoiler) {
    expect_attaches("dread_dominion", "chaos_chaos_knights_library/knight_despoiler.json");
}

TEST(AR_EldritchFlames, AttachesToTheBurningChariot) {
    expect_attaches("eldritch_flames", "chaos_chaos_daemons_library/burning_chariot.json");
}

TEST(AR_Fateskimmer, AttachesToTheFateskimmer) {
    expect_attaches("fateskimmer", "chaos_chaos_daemons_library/fateskimmer.json");
}

TEST(AR_FeculentDespair, AttachesToThePoxbringer) {
    expect_attaches("feculent_despair", "chaos_chaos_daemons_library/poxbringer.json");
}

TEST(AR_FlamesOfChange, AttachesToTheExaltedFlamer) {
    expect_attaches("flames_of_change", "chaos_chaos_daemons_library/exalted_flamer.json");
}

TEST(AR_FlankSpeed, AttachesToTheWarhoundTitan) {
    expect_attaches("flank_speed", "library_titans/warhound_titan.json");
}

TEST(AR_Fluxmaster, AttachesToTheFluxmaster) {
    expect_attaches("fluxmaster", "chaos_chaos_daemons_library/fluxmaster.json");
}

TEST(AR_FontOfUnreality, AttachesToTheImmortalChampionCrucible) {
    expect_attaches("font_of_unreality", "chaos_chaos_daemons_library/immortal_champion_crucible.json");
}

TEST(AR_FrenziedRampage, AttachesToTheKnightRampager) {
    expect_attaches("frenzied_rampage", "chaos_chaos_knights_library/knight_rampager.json");
}

TEST(AR_GodMachine, AttachesToTheReaverTitan) {
    expect_attaches("god_machine", "library_titans/reaver_titan.json");
}

TEST(AR_GravPinned, AttachesToTheChaosQuestorisKnightStyrix) {
    expect_attaches("grav_pinned", "chaos_chaos_knights_library/chaos_questoris_knight_styrix.json");
}

// The unit a Devastating Charge rule fired for `charger` would test first: the RuleTest owed once its queue has run as
// far as it can without a decision (none: no unit to test). The game keeps that record's attachments alone, so no
// other rule of the units (the Bloodcrushers' own on a charge) asks first.
std::optional<UnitId> first_tested(GameState gs, UnitId charger) {
    const Json j = record_json("devastating_charge");
    const std::optional<std::uint32_t> rec = record_with_hash(gs, j.at("source").at("name").get<std::string>(),
                                                              j.at("source").at("hash").get<std::string>());
    if (!rec) throw std::logic_error("no Devastating Charge record");
    ArmyRulesState rules = *gs.army_rules;
    std::erase_if(rules.attachments, [&](const RecordAttachment& a) { return a.record != *rec; });
    gs.army_rules = std::move(rules);
    detail::Trigger t;
    t.kind = RecordTrigger::EndsChargeMove;
    t.unit = charger;
    std::vector<GameEvent> events;
    if (!detail::fire_trigger(gs, t, events)) return std::nullopt;
    for (int guard = 0; guard < 50 && detail::triggered_rules_pending(gs); ++guard) {
        if (const auto d = detail::triggered_rule_decision(gs)) {
            const auto* roll = std::get_if<decision::RollDice>(&d->kind);
            if (roll != nullptr && roll->roll == RollKind::RuleTest) return roll->unit;
            return std::nullopt;
        }
        detail::triggered_rule_progress(gs, events);
    }
    return std::nullopt;
}

TEST(AR_DevastatingCharge, EveryEnemyUnitEngagedWithTheSkullmastersWholeUnitTakesTheTest) {
    // "each enemy unit within Engagement Range of that unit" (this model's unit: the attached unit whole, 19.01).
    Json skullmaster = sheet_unit("chaos_chaos_daemons_library/skullmaster.json", 30.0f);
    skullmaster["attached_to"] = 0;
    skullmaster.erase("formation");
    GameState gs = battle({sheet_unit("chaos_chaos_daemons_library/bloodcrushers.json", 30.0f), skullmaster});
    gs = at(gs, Stage::Charge, Side::A);
    Unit* unit = nullptr;
    for (Unit& u : gs.units) {
        if (u.side == Side::A && u.name == "Bloodcrushers") unit = &u;
    }
    ASSERT_NE(unit, nullptr);
    ASSERT_FALSE(unit->attached.empty());
    Unit& gaunts = unit_with(gs, Side::B, "Termagants");
    // The Bloodcrushers' rank engaged with the gaunts; the Skullmaster 8" behind it, engaged with nothing.
    float x = 26.0f;  // oval bases: placed by hand, 4" apart
    for (Model& m : unit->models) {
        const bool leader = attached_part_of(*unit, m.id) != nullptr;
        m.position = Position{wh40k::test::in(leader ? 30.0f : x), wh40k::test::in(leader ? 12.0f : 20.0f), 0.0f};
        if (!leader) x += 4.0f;
    }
    wh40k::test::monsters::place_rank(gaunts, 30.0f, 22.5f);
    EXPECT_EQ(first_tested(gs, unit->id), std::optional<UnitId>(gaunts.id));
    wh40k::test::monsters::place_rank(gaunts, 30.0f, 32.0f);  // engaged with no model of the unit
    EXPECT_EQ(first_tested(gs, unit->id), std::nullopt);
}

// The units a Brass Stampede rule fired for `charger` offers to select: the SelectRuleTargets owed once its queue has run
// as far as it can without a decision (none: no unit to select). The game keeps that record's attachments alone.
std::vector<UnitId> stampede_candidates(GameState gs, UnitId charger) {
    const Json j = record_json("brass_stampede");
    const std::optional<std::uint32_t> rec = record_with_hash(gs, j.at("source").at("name").get<std::string>(),
                                                              j.at("source").at("hash").get<std::string>());
    if (!rec) throw std::logic_error("no Brass Stampede record");
    ArmyRulesState rules = *gs.army_rules;
    std::erase_if(rules.attachments, [&](const RecordAttachment& a) { return a.record != *rec; });
    gs.army_rules = std::move(rules);
    detail::Trigger t;
    t.kind = RecordTrigger::EndsChargeMove;
    t.unit = charger;
    std::vector<GameEvent> events;
    if (!detail::fire_trigger(gs, t, events)) return {};
    for (int guard = 0; guard < 50 && detail::triggered_rules_pending(gs); ++guard) {
        if (const auto d = detail::triggered_rule_decision(gs)) {
            const auto* sel = std::get_if<decision::SelectRuleTargets>(&d->kind);
            return sel != nullptr && sel->record == *rec ? sel->candidates : std::vector<UnitId>{};
        }
        detail::triggered_rule_progress(gs, events);
    }
    return {};
}

TEST(AR_BrassStampede, AnEnemyUnitEngagedOnlyWithTheSkullmasterIsACandidate) {
    // "select one enemy unit within Engagement Range of this unit" (the attached unit whole, 19.01).
    Json skullmaster = sheet_unit("chaos_chaos_daemons_library/skullmaster.json", 30.0f);
    skullmaster["attached_to"] = 0;
    skullmaster.erase("formation");
    GameState gs = battle({sheet_unit("chaos_chaos_daemons_library/bloodcrushers.json", 30.0f), skullmaster});
    gs = at(gs, Stage::Charge, Side::A);
    Unit* unit = nullptr;
    for (Unit& u : gs.units) {
        if (u.side == Side::A && u.name == "Bloodcrushers") unit = &u;
    }
    ASSERT_NE(unit, nullptr);
    ASSERT_FALSE(unit->attached.empty());
    Unit& gaunts = unit_with(gs, Side::B, "Termagants");
    // The Skullmaster engaged with the gaunts; the Bloodcrushers' rank 8" behind it, engaged with nothing.
    float x = 26.0f;  // oval bases: placed by hand, 4" apart
    for (Model& m : unit->models) {
        const bool leader = attached_part_of(*unit, m.id) != nullptr;
        m.position = Position{wh40k::test::in(leader ? 30.0f : x), wh40k::test::in(leader ? 20.0f : 12.0f), 0.0f};
        if (!leader) x += 4.0f;
    }
    wh40k::test::monsters::place_rank(gaunts, 30.0f, 22.5f);
    EXPECT_EQ(stampede_candidates(gs, unit->id), std::vector<UnitId>{gaunts.id});
    wh40k::test::monsters::place_rank(gaunts, 30.0f, 32.0f);  // engaged with no model of the unit
    EXPECT_TRUE(stampede_candidates(gs, unit->id).empty());
}

TEST(AR_FlamesOfChange, OnlyAUnitTheExaltedFlamerItselfHitIsACandidateNotTheFlamersHits) {
    // "after this model has shot, select one enemy unit ... hit by one or more of those attacks" (19.04: this model).
    Json exalted = sheet_unit("chaos_chaos_daemons_library/exalted_flamer.json", 30.0f);
    exalted["attached_to"] = 0;
    exalted.erase("formation");
    const GameState gs = battle({sheet_unit("chaos_chaos_daemons_library/flamers.json", 30.0f), exalted});
    const Json j = record_json("flames_of_change");
    const std::optional<std::uint32_t> found = record_with_hash(gs, j.at("source").at("name").get<std::string>(),
                                                                j.at("source").at("hash").get<std::string>());
    ASSERT_TRUE(found.has_value());
    const std::uint32_t rec = *found;
    const Unit* unit = nullptr;
    for (const Unit& u : gs.units) {
        if (u.side == Side::A && u.name == "Flamers") unit = &u;
    }
    ASSERT_NE(unit, nullptr);
    ASSERT_FALSE(unit->attached.empty());
    std::optional<ModelId> exalted_model;
    std::optional<ModelId> flamer;
    for (const Model& m : unit->models) {
        (attached_part_of(*unit, m.id) != nullptr ? exalted_model : flamer) = m.id;
    }
    ASSERT_TRUE(exalted_model && flamer);
    const Unit& gaunts = unit_with(const_cast<GameState&>(gs), Side::B, "Termagants");
    detail::Trigger t;
    t.kind = RecordTrigger::HasShot;
    t.unit = unit->id;
    t.shooters = {*flamer, *exalted_model};
    t.hits = {{*flamer, gaunts.id}};  // only a Flamer hit the gaunts
    const GameState shooting = at(gs, Stage::Shoot, Side::A);
    for (const TriggeredRule& r : fired(shooting, t, rec)) EXPECT_TRUE(r.candidates.empty());  // nothing to select
    t.hits.push_back({*exalted_model, gaunts.id});
    const std::vector<TriggeredRule> rules = fired(shooting, t, rec);
    ASSERT_EQ(rules.size(), 1u);
    EXPECT_EQ(rules.front().candidates, std::vector<UnitId>{gaunts.id});
}

TEST(AR_GrotesqueRegeneration, OnlyTheBeastsOfNurgleModelsRegainTheirWoundsNotAnAttachedSlimux) {
    // "if a Beasts of Nurgle model in this unit has lost any wounds ..., that model regains all of its lost wounds".
    Json slimux = sheet_unit("chaos_chaos_daemons_library/horticulous_slimux.json", 30.0f);
    slimux["attached_to"] = 0;
    slimux.erase("formation");
    const GameState gs = battle({sheet_unit("chaos_chaos_daemons_library/beasts_of_nurgle.json", 30.0f), slimux});
    const std::uint32_t rec =
        attached_to(gs, "grotesque_regeneration", "chaos_chaos_daemons_library/beasts_of_nurgle.json");
    const auto& heal = std::get<RecordHeal>(gs.army_rules->records[rec].effects.front().steps.front());
    ASSERT_TRUE(heal.models.has_value());
    const Unit* unit = nullptr;
    for (const Unit& u : gs.units) {
        if (u.side == Side::A && u.name == "Beasts of Nurgle") unit = &u;
    }
    ASSERT_NE(unit, nullptr);
    ASSERT_FALSE(unit->attached.empty());
    int beasts = 0;
    int others = 0;
    for (const Model& m : unit->models) {
        (record_model_matches(*heal.models, *unit, m) ? beasts : others) += 1;
    }
    EXPECT_GE(beasts, 1);
    EXPECT_EQ(others, 1);  // Horticulous Slimux
}

TEST(AR_GrotesqueRegeneration, AttachesToTheBeastsOfNurgle) {
    expect_attaches("grotesque_regeneration", "chaos_chaos_daemons_library/beasts_of_nurgle.json");
}

TEST(AR_HarbingerOfDeath, AttachesToTheDaemonPrinceOfChaosWithWings) {
    expect_attaches("harbinger_of_death", "chaos_chaos_daemons_library/daemon_prince_of_chaos_with_wings.json");
}

TEST(AR_HarmonicAlignment, AttachesToTheInfernalEnrapturess) {
    expect_attaches("harmonic_alignment", "chaos_chaos_daemons_library/infernal_enrapturess.json");
}

// M212 (D-242): "the first time this model is destroyed": Syll'esske's own model, never the Daemonettes it leads, whose
// losses don't spend its once per battle either (19.04).
TEST(AR_DelightfulAgonies, SyllEsskeAloneIsSetBackUpNotTheUnitItLeads) {
    Json leader = sheet_unit("chaos_chaos_daemons_library/syllesske.json", 12.0f);
    leader["attached_to"] = 1;
    leader.erase("formation");
    GameState gs = battle({leader, sheet_unit("chaos_chaos_daemons_library/daemonettes.json", 24.0f)});
    const std::vector<Unit*> units = units_named(gs, Side::A, "Daemonettes");
    ASSERT_EQ(units.size(), 1u);
    const Unit before = *units.front();
    ASSERT_FALSE(before.attached.empty());  // one Attached unit (19.01)
    const auto syll = std::find_if(before.models.begin(), before.models.end(),
                                   [](const Model& m) { return m.type_name == "Syll'esske"; });
    const auto daemonette = std::find_if(before.models.begin(), before.models.end(),
                                         [](const Model& m) { return m.type_name == "Daemonette"; });
    ASSERT_NE(syll, before.models.end());
    ASSERT_NE(daemonette, before.models.end());
    detail::queue_set_back_up(gs, before, *daemonette);
    EXPECT_TRUE(gs.flow.set_back_ups.empty());
    detail::queue_set_back_up(gs, before, *syll);
    ASSERT_EQ(gs.flow.set_back_ups.size(), 1u);
    EXPECT_EQ(gs.flow.set_back_ups.front().model.id, syll->id);
    detail::queue_set_back_up(gs, before, *syll);  // "the first time": once
    EXPECT_EQ(gs.flow.set_back_ups.size(), 1u);
}

TEST(AR_HorrifyingBeauty, AttachesToTheDaemonettes) {
    expect_attaches("horrifying_beauty", "chaos_chaos_daemons_library/daemonettes.json");
}

TEST(AR_HuntersFromTheWarp, AttachesToTheFleshHounds) {
    expect_attaches("hunters_from_the_warp", "chaos_chaos_daemons_library/flesh_hounds.json");
}

TEST(AR_Huntsman, AttachesToTheWarDogHuntsman) {
    expect_attaches("huntsman", "chaos_chaos_knights_library/war_dog_huntsman.json");
}

TEST(AR_HystericalFrenzy, AttachesToTheTormentbringer) {
    expect_attaches("hysterical_frenzy", "chaos_chaos_daemons_library/tormentbringer.json");
}

TEST(AR_InfectedOutbreak, AttachesToThePlaguebearers) {
    expect_attaches("infected_outbreak", "chaos_chaos_daemons_library/plaguebearers.json");
}

TEST(AR_InfernalAegis, AttachesToTheKnightTyrant) {
    expect_attaches("infernal_aegis", "chaos_chaos_knights_library/knight_tyrant.json");
}

TEST(AR_InfernalAttendants, AttachesToTheImmortalChampionCrucible) {
    expect_attaches("infernal_attendants", "chaos_chaos_daemons_library/immortal_champion_crucible.json");
}

TEST(AR_JollyGutpipes, AttachesToTheSloppityBilepiper) {
    expect_attaches("jolly_gutpipes", "chaos_chaos_daemons_library/sloppity_bilepiper.json");
}

TEST(AR_Karnivore, AttachesToTheWarDogKarnivore) {
    expect_attaches("karnivore", "chaos_chaos_knights_library/war_dog_karnivore.json");
}

TEST(AR_NoPreyCanEvade, AttachesToTheShalaxiHelbane) {
    expect_attaches("no_prey_can_evade", "chaos_chaos_daemons_library/shalaxi_helbane.json");
}

TEST(AR_KeepCounting, AttachesToTheSpoilpoxScrivener) {
    expect_attaches("keep_counting", "chaos_chaos_daemons_library/spoilpox_scrivener.json");
}

TEST(AR_LordOfDecapitations, AttachesToTheSkulltaker) {
    expect_attaches("lord_of_decapitations", "chaos_chaos_daemons_library/skulltaker.json");
}

TEST(AR_MacroExtinctionProtocols, AttachesToTheChaosCerastusKnightAtrapos) {
    expect_attaches("macro_extinction_protocols", "chaos_chaos_knights_library/chaos_cerastus_knight_atrapos.json");
}

TEST(AR_MaleficDestruction, AttachesToTheDaemonPrinceOfChaosWithWings) {
    expect_attaches("malefic_destruction", "chaos_chaos_daemons_library/daemon_prince_of_chaos_with_wings.json");
}

TEST(AR_MaleficImpact, AttachesToTheDaemonicCharioteerCrucible) {
    expect_attaches("malefic_impact", "chaos_chaos_daemons_library/daemonic_charioteer_crucible.json");
}

TEST(AR_ManifestationOfDestruction, AttachesToTheExaltedFlamer) {
    expect_attaches("manifestation_of_destruction", "chaos_chaos_daemons_library/exalted_flamer.json");
}

TEST(AR_MasterOfMagicks, AttachesToTheLordOfChange) {
    expect_attaches("master_of_magicks", "chaos_chaos_daemons_library/lord_of_change.json");
}

TEST(AR_MeetYourQuota, AttachesToTheSpoilpoxScrivener) {
    expect_attaches("meet_your_quota", "chaos_chaos_daemons_library/spoilpox_scrivener.json");
}

TEST(AR_MesmerisingForm, AttachesToTheKeeperOfSecrets) {
    expect_attaches("mesmerising_form", "chaos_chaos_daemons_library/keeper_of_secrets.json");
}

TEST(AR_MethodicalDestruction, AttachesToTheKnightRuinator) {
    expect_attaches("methodical_destruction", "chaos_chaos_knights_library/knight_ruinator.json");
}

TEST(AR_MischiefAndConfusion, AttachesToTheTheChangeling) {
    expect_attaches("mischief_and_confusion", "chaos_chaos_daemons_library/the_changeling.json");
}

TEST(AR_MonarchOfTheHunt, AttachesToTheShalaxiHelbane) {
    expect_attaches("monarch_of_the_hunt", "chaos_chaos_daemons_library/shalaxi_helbane.json");
}

TEST(AR_NurglesRot, AttachesToTheGreatUncleanOne) {
    expect_attaches("nurgles_rot", "chaos_chaos_daemons_library/great_unclean_one.json");
}

TEST(AR_ObsessiveRuthlessness, AttachesToTheKnightDesecrator) {
    expect_attaches("obsessive_ruthlessness", "chaos_chaos_knights_library/knight_desecrator.json");
}

TEST(AR_OfferingsForTheDarkGods, AttachesToTheChaosCerastusKnightCastigator) {
    expect_attaches("offerings_for_the_dark_gods", "chaos_chaos_knights_library/chaos_cerastus_knight_castigator.json");
}

TEST(AR_OneHeadLooksBack, AttachesToTheKairosFateweaver) {
    expect_attaches("one_head_looks_back", "chaos_chaos_daemons_library/kairos_fateweaver.json");
}

TEST(AR_OneHeadLooksForward, AttachesToTheKairosFateweaver) {
    expect_attaches("one_head_looks_forward", "chaos_chaos_daemons_library/kairos_fateweaver.json");
}

TEST(AR_Poxbringer, AttachesToThePoxbringer) {
    expect_attaches("poxbringer", "chaos_chaos_daemons_library/poxbringer.json");
}

TEST(AR_PreyOfTheBloodGod, AttachesToTheKaranak) {
    expect_attaches("prey_of_the_blood_god", "chaos_chaos_daemons_library/karanak.json");
}

TEST(AR_Preysight, AttachesToTheChaosQuestorisKnightStyrix) {
    expect_attaches("preysight", "chaos_chaos_knights_library/chaos_questoris_knight_styrix.json");
}

TEST(AR_PrinceOfDarkness, AttachesToTheDaemonPrinceOfChaos) {
    expect_attaches("prince_of_darkness", "chaos_chaos_daemons_library/daemon_prince_of_chaos.json");
}

TEST(AR_PrinceOfSlaanesh, AttachesToTheSyllesske) {
    expect_attaches("prince_of_slaanesh", "chaos_chaos_daemons_library/syllesske.json");
}

TEST(AR_ProtectionProtocols, AttachesToTheWarDogMoirax) {
    expect_attaches("protection_protocols", "chaos_chaos_knights_library/war_dog_moirax.json");
    // D-270: "even if you have already targeted a different unit" says nothing of later uses (D-198 section 5).
    const RecordEffect e = parsed("protection_protocols").effects.front();
    EXPECT_TRUE(e.cost_regardless);
    EXPECT_FALSE(e.cost_uncounted);
}

TEST(AR_PtarixsSorcerousSyphon, AttachesToTheTheBlueScribes) {
    expect_attaches("ptarixs_sorcerous_syphon", "chaos_chaos_daemons_library/the_blue_scribes.json");
}

TEST(AR_RageEmbodied, AttachesToTheSkarbrand) {
    expect_attaches("rage_embodied", "chaos_chaos_daemons_library/skarbrand.json");
}

TEST(AR_RelentlessCarnage, AttachesToTheBloodthirster) {
    expect_attaches("relentless_carnage", "chaos_chaos_daemons_library/bloodthirster.json");
}

TEST(AR_RepairAutoSimulacra, AttachesToTheChaosQuestorisKnightMagaera) {
    expect_attaches("repair_auto_simulacra", "chaos_chaos_knights_library/chaos_questoris_knight_magaera.json");
}

TEST(AR_RiderOfTheImmaterialWinds, AttachesToTheFateskimmer) {
    expect_attaches("rider_of_the_immaterial_winds", "chaos_chaos_daemons_library/fateskimmer.json");
}

TEST(AR_SeedTheGardenOfNurgle, IsNotInPlayInAChaosSpaceMarinesArmy) {
    expect_not_in_play("seed_the_garden_of_nurgle_not_in_play", "chaos_chaos_daemons_library/horticulous_slimux.json", "Legiones Daemonica");
}

TEST(AR_SeethingHatred, AttachesToTheKnightDespoiler) {
    expect_attaches("seething_hatred", "chaos_chaos_knights_library/knight_despoiler.json");
}

TEST(AR_ShockCharge, AttachesToTheChaosCerastusKnightLancer) {
    expect_attaches("shock_charge", "chaos_chaos_knights_library/chaos_cerastus_knight_lancer.json");
}

TEST(AR_SkullmastersFury, AttachesToTheSkullmaster) {
    expect_attaches("skullmasters_fury", "chaos_chaos_daemons_library/skullmaster.json");
}

TEST(AR_SkullsForKhorne, AttachesToTheSkulltaker) {
    expect_attaches("skulls_for_khorne", "chaos_chaos_daemons_library/skulltaker.json");
}

TEST(AR_SkullsOfTheFallen, AttachesToTheSkullCannon) {
    expect_attaches("skulls_of_the_fallen", "chaos_chaos_daemons_library/skull_cannon.json");
}

TEST(AR_SoporificMusk, AttachesToTheFiends) {
    expect_attaches("soporific_musk", "chaos_chaos_daemons_library/fiends.json");
}

TEST(AR_Stalker, AttachesToTheWarDogStalker) {
    expect_attaches("stalker", "chaos_chaos_knights_library/war_dog_stalker.json");
}

TEST(AR_StormOfBolts, AttachesToTheChaosCerastusKnightCastigator) {
    expect_attaches("storm_of_bolts", "chaos_chaos_knights_library/chaos_cerastus_knight_castigator.json");
}

TEST(AR_StormOfMutatingSorcery, AttachesToTheChangecaster) {
    expect_attaches("storm_of_mutating_sorcery", "chaos_chaos_daemons_library/changecaster.json");
}

TEST(AR_SullenMalevolence, AttachesToTheBlueHorrors) {
    expect_attaches("sullen_malevolence", "chaos_chaos_daemons_library/blue_horrors.json");
}

TEST(AR_SwallowEnergy, AttachesToTheContortedEpitome) {
    expect_attaches("swallow_energy", "chaos_chaos_daemons_library/contorted_epitome.json");
}

TEST(AR_SymphonyOfPain, AttachesToTheTranceweaver) {
    expect_attaches("symphony_of_pain", "chaos_chaos_daemons_library/tranceweaver.json");
}

TEST(AR_Taskmaster, AttachesToTheKnightDesecrator) {
    expect_attaches("taskmaster", "chaos_chaos_knights_library/knight_desecrator.json");
}

TEST(AR_TheDarkMaster, IsNotInPlayInAChaosSpaceMarinesArmy) {
    expect_not_in_play("the_dark_master_not_in_play", "chaos_chaos_daemons_library/belakor.json", "Legiones Daemonica");
}

TEST(AR_TheEternalDance, AttachesToTheTheMasqueOfSlaanesh) {
    expect_attaches("the_eternal_dance", "chaos_chaos_daemons_library/the_masque_of_slaanesh.json");
}

TEST(AR_TitanicFireSupport, AttachesToTheWarbringerNemesisTitan) {
    expect_attaches("titanic_fire_support", "library_titans/warbringer_nemesis_titan.json");
}

TEST(AR_Tormentbringer, AttachesToTheTormentbringer) {
    expect_attaches("tormentbringer", "chaos_chaos_daemons_library/tormentbringer.json");
}

TEST(AR_Tranceweaver, AttachesToTheTranceweaver) {
    expect_attaches("tranceweaver", "chaos_chaos_daemons_library/tranceweaver.json");
}

TEST(AR_UnholySpeed, AttachesToTheSeekers) {
    expect_attaches("unholy_speed", "chaos_chaos_daemons_library/seekers.json");
}

TEST(AR_UnholyVigour, AttachesToTheDaemonPrinceOfChaos) {
    expect_attaches("unholy_vigour", "chaos_chaos_daemons_library/daemon_prince_of_chaos.json");
}

TEST(AR_VirulentBlessing, AttachesToTheRotigus) {
    expect_attaches("virulent_blessing", "chaos_chaos_daemons_library/rotigus.json");
}

TEST(AR_VortexTerrors, AttachesToTheKnightAbominant) {
    expect_attaches("vortex_terrors", "chaos_chaos_knights_library/knight_abominant.json");
}

TEST(AR_WarpStorms, AttachesToTheKnightAbominant) {
    expect_attaches("warp_storms", "chaos_chaos_knights_library/knight_abominant.json");
}

TEST(AR_WrathOfTheOmnissiah, AttachesToTheWarlordTitan) {
    expect_attaches("wrath_of_the_omnissiah", "library_titans/warlord_titan.json");
}

// ==== D173_Replay: tests/replays/m167_searing_flames.json (army rules on, a unit hit by a named weapon) ====

namespace {

std::filesystem::path m167_path() { return repo_root() / "tests/replays/m167_searing_flames.json"; }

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

// The Acheron's flame cannon at `target`.
action::Shoot flame_cannon_at(const GameState& gs, UnitId shooter, UnitId target) {
    const Unit& u = *gs.find_unit(shooter);
    const Model& m = u.models.front();
    const std::size_t w = wh40k::test::weapon_index(m, "Acheron flame cannon");
    return action::Shoot{shooter, ShootingType::Normal, {ShotDeclaration{m.id, w, 0, target}}};
}

// A Chaos Cerastus Knight Acheron 6" from ten Termagants, seed 167.
GameState m167_initial() {
    // M168 (D-174, Codex on PR 125): without M168's records, as the file recorded the game.
    GameState gs = build(without_records(battle_json({acheron()}, {termagants()}), later_rule_names()));
    wh40k::test::row_at(unit_with(gs, Side::A, "Chaos Cerastus Knight Acheron"), 30, 18);
    wh40k::test::row_at(unit_with(gs, Side::B, "Termagants"), 30, 30);
    gs.dice.seed = 167;
    return gs;
}

// The Acheron shoots its flame cannon at the Termagants, then Searing Flames selects them (the unit its flame cannon
// hit); every other answer neutral (every roll made, every window declined, every unit stationary). It stops once the
// Searing Flames effect is in force.
Match m167_match(GameState initial) {
    Match match(std::move(initial), RollMode::Paced);
    GameState copy = match.state();
    const UnitId knight = unit_with(copy, Side::A, "Chaos Cerastus Knight Acheron").id;
    const UnitId gaunts = unit_with(copy, Side::B, "Termagants").id;
    bool shot = false;
    bool selected = false;
    for (int guard = 0; guard < 800 && match.state().pending; ++guard) {
        const GameState& gs = match.state();
        if (selected) break;
        GameAction a = neutral(gs);
        if (!shot && std::holds_alternative<decision::Shoot>(gs.pending->kind) && gs.pending->side == Side::A) {
            a = flame_cannon_at(gs, knight, gaunts);
            shot = true;
        } else if (shot && std::holds_alternative<decision::SelectRuleTargets>(gs.pending->kind)) {
            a = action::SelectRuleTargets{{gaunts}};
            selected = true;
        }
        const ValidationResult v = match.submit(wh40k::test::decider(match.state()), a);
        if (!v.ok()) {
            ADD_FAILURE() << describe(match.state(), *match.state().pending) << ": " << v.reasons.front();
            break;
        }
    }
    EXPECT_TRUE(shot);
    EXPECT_TRUE(selected);
    return match;
}

}  // namespace

TEST(D173_Replay, TheM167ReplayPlaysSearingFlames) {
    const Replay saved = load_replay(m167_path());
    EXPECT_EQ(saved.format, kReplayFormatMissionSequence);  // written before format 9 (D-199)
    const ReplayResult r = run_replay(saved, repo_root());
    ASSERT_TRUE(r.ok()) << *r.failed_step << ": " << r.reasons.front();
    EXPECT_EQ(replay_expectation(r.final_state), saved.expect);
    ASSERT_TRUE(r.final_state.army_rules);
    const Match match = m167_match(m167_initial());
    EXPECT_EQ(match.steps(), saved.steps);
    EXPECT_EQ(match.state(), r.final_state);
}

// Writes tests/replays/m167_searing_flames.json. Run on purpose only:
//   wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D173_Replay.DISABLED_RegenerateM167Replay
TEST(D173_Replay, DISABLED_RegenerateM167Replay) {
    const Match match = m167_match(m167_initial());
    Replay replay = match.to_replay(
        "M167 (D-173): a battle with army rules on: a Chaos Cerastus Knight Acheron in a Chaos Space Marines army 12\" "
        "from ten Termagants, seed 167. The Acheron shoots its flame cannon at the Termagants, then Searing Flames "
        "selects them (a unit hit by attacks made with that weapon: no benefit of cover this phase); every other answer "
        "neutral; it stops once they are selected.");
    const ReplayResult r = run_replay(replay, repo_root());
    ASSERT_TRUE(r.ok()) << *r.failed_step << ": " << r.reasons.front();
    replay.expect = replay_expectation(r.final_state);
    std::printf("steps %zu\n", replay.steps.size());
    save_replay(replay, m167_path());
}
