// M180 (D-197): the allied units a Space Marines army can take (D-178's rows "M180"): the Agents of the Imperium and
// the Imperial Knights library datasheets the twelve Space Marines catalogues offer (ruling 2): 81 records in
// data/rules/imperium_agents_of_the_imperium/ and data/rules/imperium_imperial_knights_library/, each tested as
// AR_<Rule>. Three texts wait for M181 (D-197 section 3: Power of the Rosette, Tox-cycler, Thundershock). The record
// forms they needed (D-197): Command Re-roll for 0CP regardless of its other uses this phase (F1, Cherub), a wargear
// copy of an army rule not in play (F2, Canis Rex's Code Chivalric), the inert hand-written "limit_listed" (F3,
// Inquisitorial Henchmen, Navy Bodyguards: BSData's conditional category limits count them) and army_problems' transport
// check reading Authority of the Inquisition (F4, D-189 section 2).

#include <gtest/gtest.h>

#include <algorithm>
#include <filesystem>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <tuple>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/data/army_list.hpp"
#include "core/data/catalogue.hpp"
#include "core/data/faction_index.hpp"
#include "core/data/load_error.hpp"
#include "core/data/muster.hpp"
#include "core/data/rule_records.hpp"
#include "core/data/rules_inventory.hpp"
#include "core/engine/engine.hpp"
#include "core/engine/internal.hpp"
#include "core/rules/attacks.hpp"
#include "core/rules/characteristics.hpp"
#include "core/rules/core_abilities.hpp"
#include "core/rules/record_effects.hpp"
#include "core/rules/record_stratagems.hpp"
#include "core/serialization/json.hpp"
#include "core/state/game_state.hpp"
#include "core/state/rule_record.hpp"
#include "core/state/rule_uses.hpp"
#include "core/state/triggered_rules.hpp"
#include "support/army_rules_helpers.hpp"
#include "support/engine_helpers.hpp"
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
        out.all = catalogue_factions(root, faction_index(root, load_factions(root)));
        return out;
    }();
    return f;
}

const std::string kSM = "imperium_space_marines";

const Faction& faction(const std::string& id) {
    const Faction* f = find_faction(factions().all, id);
    if (f == nullptr) throw DataError("no faction " + id);
    return *f;
}
const Catalogue& catalogue(const std::string& id) { return *faction(id).loaded.data; }

// The catalogue's default unit of the datasheet at `path`, as a scenario unit (a row at `x`).
// A datasheet with no list data (BSData's, D-138) takes each model type's minimum with its default weapons.
Json default_json(const std::string& path, float x) {
    const std::optional<ArmyUnit> u = default_unit(factions().resolve(path), path);
    Json models = Json::array();
    if (u && !u->models.empty()) {
        for (const ArmyModelGroup& g : u->models) models.push_back({{"type", g.type}, {"count", g.count}, {"weapons", g.weapons}});
    } else {
        const Json sheet = read_json_file(repo_root() / path);
        std::vector<int> counts;
        int total = 0;
        for (const Json& t : sheet.at("model_types")) {
            counts.push_back(t.at("min").get<int>());
            total += counts.back();
        }
        const int least = sheet.at("composition").at("min_models").get<int>();
        for (std::size_t i = 0; i < counts.size() && total < least; ++i) {
            const int room = std::min(sheet.at("model_types")[i].at("max").get<int>() - counts[i], least - total);
            counts[i] += room;
            total += room;
        }
        for (std::size_t i = 0; i < counts.size(); ++i) {
            const Json& t = sheet.at("model_types")[i];
            if (counts[i] > 0) {
                models.push_back({{"type", t.at("name")}, {"count", counts[i]}, {"weapons", t.at("default_weapons")}});
            }
        }
    }
    return {{"unit_file", path},
            {"models", models},
            {"formation", {{"ranks", 2}, {"gap_in", 0}, {"centre_x_in", x}, {"anchor", "zone_front"}}}};
}

// The Space Marines catalogue's default unit of the datasheet named `name` (an allied one too).
Json unit_of(const std::string& name, float x = 20.0f) {
    const CatalogueDatasheet* d = find_offered(catalogue(kSM), name);
    if (d == nullptr || !d->path) throw DataError("no datasheet " + name + " in " + kSM);
    return default_json(*d->path, x);
}
// The same unit, attached to the scenario's unit `bodyguard` (19.01).
Json leading(const std::string& name, std::size_t bodyguard) {
    Json u = unit_of(name, 30.0f);
    u["attached_to"] = bodyguard;
    u.erase("formation");
    return u;
}

Json termagants(float x = 20.0f) {
    return unit_json("tyranids/termagants.json", {{"Termagants", 10, {"Fleshborer", "Chitinous claws and teeth"}}}, x);
}
Json carnifex(float x = 40.0f) {
    return unit_json("tyranids/carnifexes.json",
                     {{"Carnifex", 1, {"Chitinous claws and teeth", "Carnifex scything talons", "Carnifex extra scything talons"}}},
                     x);
}

ArmyUnit army_unit(const Json& u) {
    ArmyUnit au;
    au.unit_file = u.at("unit_file").get<std::string>();
    for (const Json& m : u.at("models")) {
        au.models.push_back(ArmyModelGroup{m.at("type").get<std::string>(), m.at("count").get<int>(),
                                           m.at("weapons").get<std::vector<std::string>>()});
    }
    return au;
}

// A Strike Force roster of Gladius Task Force with a Chaplain (the Warlord; the Captain has no default loadout) and the scenario's own units, so the
// inventory holds their datasheets' rules (D-147).
ArmyList list_with(const std::vector<Json>& units) {
    const Catalogue& c = catalogue(kSM);
    const CatalogueDatasheet* d = find_offered(c, "Chaplain");
    if (d == nullptr || !d->path) throw DataError("no Chaplain in " + kSM);
    const std::optional<ArmyUnit> chaplain = default_unit(factions().resolve(*d->path), *d->path);
    if (!chaplain) throw DataError("no default Chaplain (" + *d->path + ")");
    ArmyList l{"M180", kSM, {*chaplain}, BattleSize::StrikeForce, std::nullopt};
    const std::vector<std::string> dets{"Gladius Task Force"};
    l.roster = ArmyRoster{army_faction_keywords(c).front(), dets,
                          available_dispositions(c, std::span<const std::string>(dets)).front(),
                          ArmyWarlord{0, l.units[0].models.front().type}};
    for (const Json& u : units) l.units.push_back(army_unit(u));
    return l;
}

// Side A the Space Marines' units (army rules on), side B the stock Tyranids.
Json battle_scenario(const std::vector<Json>& a, const std::vector<Json>& b) {
    Json scenario = small_battle(a, b);
    scenario["points_limit"] = 2000;
    scenario["sides"]["A"]["deployment_zone"]["depth_in"] = 20;
    add_army_rules(scenario, list_with(a), tyranids_strike_force(), factions().all, factions().resolve);
    return scenario;
}
GameState battle(const std::vector<Json>& a, const std::vector<Json>& b = {termagants()}) {
    return build(battle_scenario(a, b));
}

// ---- the records ----

std::optional<std::uint32_t> find_record(const GameState& gs, const std::string& name) {
    for (std::uint32_t i = 0; i < gs.army_rules->records.size(); ++i) {
        if (gs.army_rules->records[i].key.name == name || record_name(gs, i) == name) return i;
    }
    return std::nullopt;
}
std::uint32_t record_index(const GameState& gs, const std::string& name) {
    const auto i = find_record(gs, name);
    if (!i) throw std::logic_error("no record " + name);
    return *i;
}

const std::string kAG = "agents_of_the_imperium";
const std::string kIK = "imperial_knights_library";

// A record of the milestone: "<folder>/<file>" under data/rules/imperium_<folder>/.
Json record_json(const std::string& file) {
    const std::size_t slash = file.find('/');
    return read_json_file(repo_root() / "data/rules" / ("imperium_" + file.substr(0, slash)) /
                          (file.substr(slash + 1) + ".json"));
}
Json ag(const std::string& file) { return record_json(kAG + "/" + file); }
Json ik(const std::string& file) { return record_json(kIK + "/" + file); }
RuleRecord parsed(const Json& j) { return parse_rule_record(j, "test"); }

std::string record_refusal(const Json& record) {
    try {
        (void)parse_rule_record(record, "test");
    } catch (const DataError& e) {
        return e.what();
    }
    return "accepted";
}
bool has(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

// A survey row's name as the report's key spells it: one space where BSData has two, and the typographic apostrophe
// (U+2019) as the survey's ASCII one.
std::string spaced(const std::string& name) {
    std::string out;
    for (std::size_t i = 0; i < name.size(); ++i) {
        if (name.compare(i, 3, "\xE2\x80\x99") == 0) {
            out += '\'';
            i += 2;
            continue;
        }
        const char c = name[i];
        if (c != ' ' || out.empty() || out.back() != ' ') out += c;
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

const AttackContext kShooting{AttackType::Shooting};
const AttackContext kFighting{AttackType::Fighting};

// The model's first ranged (or melee) weapon.
std::string weapon_named(const Model& m, WeaponKind kind) {
    for (const Weapon& w : m.weapons) {
        if (w.kind == kind) return w.name;
    }
    throw std::logic_error("no weapon of that kind");
}

Json first_block(const Json& record, std::size_t effect = 0) { return record.at("effects").at(effect).at("do").at(0); }

// The 81 records of M180.
const std::vector<std::string>& m180_files() {
    static const std::vector<std::string> files = [] {
        std::vector<std::string> out;
        for (const std::string& folder : {kAG, kIK}) {
            std::vector<std::string> names;
            for (const auto& e : std::filesystem::directory_iterator(repo_root() / "data/rules" / ("imperium_" + folder))) {
                // M181's records in these folders (D-198) are tested there, M181b's (D-199) in its own file.
                static const std::set<std::string> m181{"dead_shot",          "power_of_the_rosette", "spy_network",
                                                        "tox_cycler",         "selfless_protector",   "thundershock",
                                                        "acrobatic_escape"};
                if (m181.count(e.path().stem().string()) != 0) continue;
                // M221's records in the Imperial Knights library (D-251) are tested in its own file.
                if (e.path().stem() == "sunderer_of_fortresses" || e.path().stem() == "bastion_of_firepower" ||
                    e.path().stem() == "damaged_1_10_wounds_remaining_acastus_knights") {
                    continue;
                }
                // M181d's (D-203): the wargear abilities its form keys, tested in m181d_wargear_records_test.cpp.
                static const std::set<std::string> m181d{
                    "ancients_banner_grey_knights_terminators", "arbites_medi_kit", "blessed_wardings", "endurant_shield",
                    "feel_no_pain_arbites_medi_kit", "glovodan_psyber_eagle", "healing_serum",
                    "narthecium_grey_knights_terminators", "salvationist_medikit", "simulacrum_imperialis_sanctifiers",
                    "soulguilt_scanner", "storm_shield_deathwatch_kill_team", "storm_shield_aquila_kill_team"};
                if (m181d.count(e.path().stem().string()) != 0) continue;
                // M201's Bondsman abilities and rule (D-231), read from BSData's info groups, are tested in its own file.
                if (e.path().stem().string().find("bondsman") != std::string::npos) continue;
                if (e.path().stem().string() == "rapid_deployment") continue;  // M201 part 2's (D-231)
                names.push_back(folder + "/" + e.path().stem().string());
            }
            std::sort(names.begin(), names.end());
            out.insert(out.end(), names.begin(), names.end());
        }
        return out;
    }();
    return files;
}

// The rows whose rule is BSData's or the muster checks' alone. The three that waited for M181 (D-197 section 3: Power
// of the Rosette, Tox-cycler, Thundershock) are M181's records (D-198), read as such here.
const std::set<std::string> kWaiting{};
const std::set<std::string> kHandWritten{"Shadow Assignment", "Inquisitorial Henchmen", "Navy Bodyguards", "Blast",
                                         "Deadly Demise", "Super-Heavy Walker", "Sustained Hits", "Devastating Wounds"};

}  // namespace

// ==== The survey: every M180 row with a catalogue key is applied ====

TEST(D197_Survey, EveryM180RowWithAKeyIsAppliedByItsRecord) {
    const Json survey = read_json_file(repo_root() / "docs/dev/coverage/batch43_survey.json");
    const Json report = read_json_file(repo_root() / "docs/dev/coverage/army_rules.json");
    std::set<std::string> catalogues;
    for (const Json& c : survey.at("catalogues")) catalogues.insert(c.get<std::string>());
    std::map<std::string, std::vector<std::pair<std::string, std::string>>> status;
    for (const Json& entry : report.at("catalogues")) {
        if (catalogues.count(entry.at("catalogue").get<std::string>()) == 0) continue;
        for (const Json& r : entry.at("rules")) {
            status[r.at("hash").get<std::string>() + "|" + spaced(r.at("key").value("name", std::string()))].emplace_back(
                r.at("key").value("name", std::string()), r.at("status").get<std::string>());
        }
    }
    int rows = 0;
    int applied = 0;
    std::set<std::string> waiting;
    std::set<std::string> keyless;
    for (const Json& row : survey.at("rows")) {
        if (row.at("record") != "M180") continue;
        ++rows;
        const std::string name = row.at("name").get<std::string>();
        SCOPED_TRACE(name);
        const auto it = status.find(row.at("hash").get<std::string>() + "|" + spaced(name));
        if (it == status.end()) {
            keyless.insert(name);
            continue;
        }
        for (const auto& [key, s] : it->second) {
            SCOPED_TRACE(key);
            if (kWaiting.count(name) != 0) {
                EXPECT_EQ(s, "not_applied");
            } else if (name == "Code Chivalric") {
                EXPECT_EQ(s, "not_in_play");  // the Imperial Knights' army rule (D-173)
            } else if (kHandWritten.count(name) != 0) {
                // A datasheet's copy of a core ability is hand_written; the same text as the core ability is the engine's.
                EXPECT_TRUE(s == "hand_written" || s == "engine") << s;
            } else {
                EXPECT_EQ(s, "record");
            }
        }
        if (kWaiting.count(name) != 0) {
            waiting.insert(name);
        } else {
            ++applied;
        }
    }
    EXPECT_EQ(rows, 80);
    EXPECT_EQ(applied, 80);
    EXPECT_EQ(waiting, kWaiting);
    EXPECT_TRUE(keyless.empty());
}

TEST(D197_Survey, EveryRecordOfTheMilestoneLoadsAndIsWrittenBackExactly) {
    EXPECT_EQ(m180_files().size(), 81u);
    for (const std::string& file : m180_files()) {
        SCOPED_TRACE(file);
        const Json j = record_json(file);
        const RuleRecord r = parse_rule_record(j, file);
        EXPECT_EQ(Json(r), j);
    }
}

TEST(D197_Survey, EveryKeyHasOneRecord) {
    std::set<std::tuple<std::string, std::string, std::string>> keys;
    for (const std::string& file : m180_files()) {
        const Json j = record_json(file);
        const Json& s = j.at("source");
        std::vector<std::string> ids;
        if (s.contains("datasheets")) ids = s.at("datasheets").get<std::vector<std::string>>();
        if (s.contains("datasheet")) ids.push_back(s.at("datasheet").get<std::string>());
        if (ids.empty()) ids.push_back("");  // an army rule: by its name
        for (const std::string& id : ids) {
            EXPECT_TRUE(keys.insert({s.at("kind").get<std::string>(), id, s.at("name").get<std::string>()}).second)
                << file << ": a key has one record";
        }
    }
}

// Each datasheet ability attaches to its datasheet's unit in a Space Marines battle.
TEST(D197_Survey, EveryRecordIsInPlayOnAUnitOfItsDatasheet) {
    int checked = 0;
    for (const std::string& file : m180_files()) {
        SCOPED_TRACE(file);
        const Json j = record_json(file);
        const Json& s = j.at("source");
        if (s.at("kind") != "datasheet_ability" || !j.contains("effects")) continue;
        std::vector<std::string> ids;
        if (s.contains("datasheets")) ids = s.at("datasheets").get<std::vector<std::string>>();
        if (s.contains("datasheet")) ids.push_back(s.at("datasheet").get<std::string>());
        for (const std::string& id : ids) {
            SCOPED_TRACE(id);
            const Catalogue& c = catalogue(kSM);
            const auto d = std::find_if(c.datasheets.begin(), c.datasheets.end(),
                                        [&id](const CatalogueDatasheet& x) { return x.id == id; });
            ASSERT_NE(d, c.datasheets.end());
            ASSERT_TRUE(d->path && !d->error);
            const Json sheet = read_json_file(repo_root() / *d->path);
            if (sheet.at("model_types").empty()) continue;  // BSData's Aquila Kill Team has no models (no unit to build)
            const auto kws = sheet.at("keywords").get<std::vector<std::string>>();
            std::vector<Json> units{default_json(*d->path, 30.0f)};
            if (std::find(kws.begin(), kws.end(), "Dedicated Transport") != kws.end()) {  // 18.01: one unit embarked
                Json passengers = unit_of("Inquisitorial Agents", 50.0f);
                passengers["embarked_in"] = 0;
                passengers.erase("formation");
                units.push_back(std::move(passengers));
            }
            const GameState gs = battle(units);
            std::optional<std::uint32_t> record;
            for (std::uint32_t i = 0; i < gs.army_rules->records.size(); ++i) {
                const RuleRecord& rr = gs.army_rules->records[i];
                const bool for_id = rr.key.id == id || std::find(rr.also_ids.begin(), rr.also_ids.end(), id) != rr.also_ids.end();
                if (for_id && rr.key.name == s.at("name").get<std::string>()) record = i;
            }
            ASSERT_TRUE(record.has_value());
            EXPECT_TRUE(std::any_of(gs.army_rules->attachments.begin(), gs.army_rules->attachments.end(),
                                    [&](const RecordAttachment& a) { return a.record == *record && a.unit; }));
            ++checked;
        }
    }
    EXPECT_GE(checked, 55);
}

// ==== D-197's forms ====

// F1: "Once per battle, you can target this unit with the Command Re-roll Stratagem for 0CP, and can do so even if you
// have already targeted a different unit with that Stratagem this phase" (Cherub).
TEST(AR_Cherub, CommandRerollFor0CPEvenIfUsedOnAnotherUnitThisPhase) {
    GameState gs = battle({unit_of("Sanctifiers", 20), unit_of("Inquisitorial Agents", 40)});
    const UnitId sanctifiers = unit_with(gs, Side::A, "Miraculist").id;
    const UnitId agents_unit = unit_with(gs, Side::A, "Agent").id;
    gs = at(gs, Stage::MoveUnits, Side::A);
    const auto window_for = [&](GameState g, UnitId unit) {
        StratagemWindow w;
        w.timing = WindowTiming::AfterRoll;
        w.roll = RollKind::Advance;
        w.unit = unit;
        w.sides = {Side::A};
        w.faces = {2};
        g.flow.window = w;
        g.pending = PendingDecision{Side::A, decision::UseStratagems{WindowTiming::AfterRoll, unit}};
        g.stratagems[0].used_this_phase.push_back(Stratagem::CommandReroll);  // used on another unit this phase
        return g;
    };
    const GameState s = window_for(gs, sanctifiers);
    const std::vector<RuleBlockRef> d = stratagem_discounts(s, Side::A, 1, {sanctifiers}, Stratagem::CommandReroll);
    ASSERT_EQ(d.size(), 1u);
    EXPECT_TRUE(discount_regardless(s, d[0]));
    EXPECT_EQ(discounted_cost(s, 1, d[0]), 0);
    action::UseStratagem plain{Stratagem::CommandReroll, sanctifiers, std::size_t{0}};
    EXPECT_FALSE(validate_action(s, Side::A, plain).ok());  // 15.01: once per phase
    action::UseStratagem cherub = plain;
    cherub.discount = d[0];
    EXPECT_TRUE(validate_action(s, Side::A, cherub).ok()) << validate_action(s, Side::A, cherub).reasons.front();
    const std::vector<GameAction> legal = legal_actions(s, Side::A);
    EXPECT_TRUE(std::any_of(legal.begin(), legal.end(), [&](const GameAction& g) {
        const auto* u = std::get_if<action::UseStratagem>(&g);
        return u != nullptr && u->discount == d[0];
    }));
    const std::optional<WindowInfo> info = window_info(s);
    ASSERT_TRUE(info.has_value());
    EXPECT_TRUE(std::any_of(info->options.begin(), info->options.end(),
                            [](const StratagemOption& o) { return o.stratagem == Stratagem::CommandReroll; }));
    // With no CP the 0CP use is still there.
    GameState broke = s;
    broke.command_points = {0, 0};
    EXPECT_TRUE(validate_action(broke, Side::A, cherub).ok());
    // Another unit has no such rule: once per phase holds.
    const GameState other = window_for(gs, agents_unit);
    EXPECT_TRUE(stratagem_discounts(other, Side::A, 1, {agents_unit}, Stratagem::CommandReroll).empty());
    EXPECT_FALSE(
        validate_action(other, Side::A, action::UseStratagem{Stratagem::CommandReroll, agents_unit, std::size_t{0}}).ok());
    // Once per battle: a spent use ends it (the army's use, D-151).
    GameState spent = s;
    spent.rule_uses.push_back(RuleUse{d[0].record, d[0].effect, Side::A, std::nullopt, RuleLimit::OncePerBattle});
    EXPECT_FALSE(validate_action(spent, Side::A, cherub).ok());
    // D-190 part 28: so in the turn's last phase, Command Re-roll used in it can come again, until the Cherub is spent.
    GameState last = s;
    last.flow.stage = Stage::Fight;
    EXPECT_TRUE(stratagem_still_to_come(last, Side::A, Stratagem::CommandReroll));
    GameState targeted = last;  // its own unit already targeted, or gone: nothing left to use it on
    targeted.stratagems[0].targeted_this_phase.push_back(sanctifiers);
    EXPECT_FALSE(stratagem_still_to_come(targeted, Side::A, Stratagem::CommandReroll));
    GameState gone = last;
    std::erase_if(gone.units, [&](const Unit& u) { return u.id == sanctifiers; });
    EXPECT_FALSE(stratagem_still_to_come(gone, Side::A, Stratagem::CommandReroll));
    last.rule_uses = spent.rule_uses;
    EXPECT_FALSE(stratagem_still_to_come(last, Side::A, Stratagem::CommandReroll));
    // The Sisters of Battle Squad's Incensor Cherub is the same rule.
    const RuleRecord incensor = parsed(ag("incensor_cherub"));
    EXPECT_TRUE(incensor.effects.front().cost_regardless);
    EXPECT_TRUE(incensor.effects.front().cost_free);
}

// The review's finding: the Imperial Knights' shared "Invulnerable Save (4+*)" and "(5+*)" records are keyed by name;
// the Aeldari's and Drukhari's rules of those names have their own texts, so they are rules still to be written, not
// stale records of the Knights' (`any_army_faction` army rules are matched by their text too).
TEST(D197_Forms, AnotherFactionsRuleOfASharedRecordsNameIsNotStale) {
    const RuleRecords recs = load_rule_records(repo_root());
    const DatasheetResolver resolve = caching_datasheet_resolver(repo_root());
    int seen = 0;
    for (const std::string file : {"data/catalogues/aeldari_craftworlds.json", "data/catalogues/aeldari_drukhari.json"}) {
        SCOPED_TRACE(file);
        const CatalogueInventory inv = catalogue_inventory(load_catalogue(repo_root(), file), resolve, &recs);
        for (const InventoryRule& r : inv.rules) {
            if (r.key.kind != RuleKind::ArmyRule || r.name.rfind("Invulnerable Save (", 0) != 0) continue;
            SCOPED_TRACE(r.name);
            ++seen;
            EXPECT_EQ(r.status, RuleStatus::NotApplied);
            EXPECT_EQ(r.reason, "D-147: no record yet");
        }
    }
    EXPECT_EQ(seen, 3);
    // The Knights' own text is still applied by the record.
    const CatalogueInventory knights =
        catalogue_inventory(load_catalogue(repo_root(), "data/catalogues/imperium_imperial_knights.json"), resolve, &recs);
    EXPECT_TRUE(std::any_of(knights.rules.begin(), knights.rules.end(), [](const InventoryRule& r) {
        return r.key.kind == RuleKind::ArmyRule && r.name == "Invulnerable Save (4+*)" && r.status == RuleStatus::Record;
    }));
}

TEST(D197_Forms, RegardlessIsRefusedForInsaneBraveryAndExplosivesStill) {
    Json r = ag("cherub");
    EXPECT_EQ(record_refusal(r), "accepted");
    for (const char* s : {"InsaneBravery", "Explosives"}) {
        Json bad = r;
        bad["effects"][0]["do"][0]["cp"]["stratagems"] = Json::array({s});
        EXPECT_TRUE(has(record_refusal(bad), "waits for a rule that needs it")) << record_refusal(bad);
    }
}

// F2: Canis Rex's wargear copy of Code Chivalric, the Imperial Knights' army rule (D-173: not in play in a Space
// Marines army).
TEST(AR_CodeChivalric, NotInPlayAsAnArmyRuleOrAsCanisRexsWargear) {
    const RuleRecord army = parsed(ik("code_chivalric"));
    EXPECT_EQ(army.not_in_play, "Imperial Knights");
    const RuleRecord rex = parsed(ik("code_chivalric_canis_rex"));
    EXPECT_EQ(rex.key.kind, RuleKind::WargearAbility);
    EXPECT_EQ(rex.not_in_play, "Imperial Knights");
    EXPECT_TRUE(rex.effects.empty());
    Json bad = ik("code_chivalric_canis_rex");
    bad["source"] = {{"kind", "enhancement"}, {"id", "b75f-9c58-3606-bde2"}, {"hash", bad["source"]["hash"]}};
    EXPECT_TRUE(has(record_refusal(bad), "D-173")) << record_refusal(bad);
}

// F3: "for each INQUISITOR unit ... one INQUISITORIAL AGENTS unit ... that does not count towards the number of RETINUE
// units": BSData's conditional limit of "Assigned Agents - Retinue" already raises it per pair (D-154).
TEST(AR_InquisitorialHenchmenAndNavyBodyguards, TheRetinueLimitAlreadyCountsThem) {
    for (const char* f : {"inquisitorial_henchmen", "navy_bodyguards"}) {
        SCOPED_TRACE(f);
        const RuleRecord r = parsed(ag(f));
        ASSERT_EQ(r.effects.size(), 1u);
        const auto h = std::get<RecordHandWritten>(r.effects.front().blocks.at(0));
        EXPECT_EQ(h.name, kLimitListed);
        EXPECT_TRUE(inert_hand_written(h.name));
    }
    const Catalogue& c = catalogue(kSM);
    const auto retinue = std::find_if(c.category_limits.begin(), c.category_limits.end(),
                                      [](const CategoryLimit& l) { return l.category == "Assigned Agents - Retinue"; });
    ASSERT_NE(retinue, c.category_limits.end());
    ASSERT_TRUE(retinue->conditional.has_value());
    const std::vector<std::string>& in = retinue->datasheets;
    EXPECT_NE(std::find(in.begin(), in.end(), "Inquisitorial Agents"), in.end());
    EXPECT_NE(std::find(in.begin(), in.end(), "Voidsmen-at-Arms"), in.end());
    Json bad = ag("navy_bodyguards");
    bad["effects"][0]["do"][0]["hand_written"] = "limit_listing";
    EXPECT_TRUE(has(record_refusal(bad), "limit_listed")) << record_refusal(bad);
}

// F4: "While this model is leading a unit, it can embark within any TRANSPORT that its Bodyguard unit can embark
// within": army_problems' transport check reads it (D-189 section 2).
TEST(AR_AuthorityOfTheInquisition, ALeaderEmbarksWhereItsBodyguardCanInTheMusterCheck) {
    const RuleRecord r = parsed(ag("authority_of_the_inquisition"));
    EXPECT_TRUE(r.any_army_faction);
    EXPECT_TRUE(std::holds_alternative<RecordEmbarkAsBodyguard>(r.effects.front().blocks.at(0)));
    ArmyList l = list_with({unit_of("Rhino", 20), unit_of("Intercessor Squad", 30), unit_of("Inquisitor", 40)});
    l.units[2].embarked_in = 1;
    l.units[3].attached_to = 2;
    const auto problem = [&](const Faction* f) {
        for (const ArmyProblem& p : transport_problems(l, factions().resolve, f)) {
            if (p.unit == std::optional<std::size_t>(2)) return p.reason;
        }
        return std::string("fits");
    };
    EXPECT_EQ(problem(&faction(kSM)), "fits");
    // The datasheets alone (a format-1 list's check, and the loader's with army rules off): not ADEPTUS ASTARTES.
    EXPECT_TRUE(has(problem(nullptr), "'Inquisitor' is not eligible")) << problem(nullptr);
    const Catalogue& c = catalogue(kSM);
    const ArmyUnit inquisitor = l.units[3];
    EXPECT_TRUE(roster_embarks_as_bodyguard(c, faction(kSM).loaded.records.get(), inquisitor,
                                            factions().resolve(inquisitor.unit_file)));
    EXPECT_FALSE(roster_embarks_as_bodyguard(c, faction(kSM).loaded.records.get(), l.units[2],
                                             factions().resolve(l.units[2].unit_file)));
    // Not where the bodyguard itself can't embark (a TERMINATOR squad in a Rhino).
    ArmyList t = list_with({unit_of("Rhino", 20), unit_of("Terminator Squad", 30), unit_of("Inquisitor", 40)});
    t.units[2].embarked_in = 1;
    t.units[3].attached_to = 2;
    int refusals = 0;
    for (const ArmyProblem& p : transport_problems(t, factions().resolve, &faction(kSM))) {
        if (p.unit == std::optional<std::size_t>(2) && has(p.reason, "'Inquisitor'")) ++refusals;
    }
    EXPECT_EQ(refusals, 1);
}

// ==== Agents of the Imperium ====

TEST(AR_LoyalHenchmen, MinusOneToWoundTheAgentsWhileAnInquisitorLeadsThem) {
    const auto wound = [](bool led) {
        std::vector<Json> units{unit_of("Inquisitorial Agents", 20)};
        if (led) units.push_back(leading("Inquisitor", 0));
        GameState gs = battle(units);
        Unit& squad = unit_with(gs, Side::A, "Agent");
        const Unit& gants = unit_with(gs, Side::B, "Termagants");
        return attack_profile(gs, gants.models.front(), "Fleshborer", squad, kShooting).wound_modifier;
    };
    EXPECT_EQ(wound(false), 0);
    EXPECT_EQ(wound(true), -1);
}

TEST(AR_NoMercy, PlusOneToHitABelowHalfStrengthTargetWhileGreyfaxLeads) {
    GameState gs = battle({unit_of("Inquisitorial Agents", 20), leading("Inquisitor Greyfax", 0)});
    const Model agent = unit_with(gs, Side::A, "Agent").models.front();
    Unit& gants = unit_with(gs, Side::B, "Termagants");
    // Against a unit Below Half-strength only.
    EXPECT_EQ(attack_profile(gs, agent, weapon_named(agent, WeaponKind::Ranged), gants, kShooting).hit_modifier, 0);
    gants.models.resize(4);
    EXPECT_EQ(attack_profile(gs, agent, weapon_named(agent, WeaponKind::Ranged), gants, kShooting).hit_modifier, 1);
}

TEST(AR_XenosHunter, PlusOneToHitAgainstNonImperiumNonChaosUnitsWhileLeading) {
    const Json r = ag("xenos_hunter");
    EXPECT_EQ(r.at("effects")[0].at("when").at("while").at("led"), true);
    EXPECT_EQ(first_block(r).at("modify").at("attacks").at("target").at("not_keywords"), Json::array({"IMPERIUM", "CHAOS"}));
    GameState gs = battle({unit_of("Inquisitorial Agents", 20), leading("Inquisitor Draxus", 0)});
    const Model agent = unit_with(gs, Side::A, "Agent").models.front();
    Unit& gants = unit_with(gs, Side::B, "Termagants");
    EXPECT_EQ(attack_profile(gs, agent, weapon_named(agent, WeaponKind::Ranged), gants, kShooting).hit_modifier, 1);
}

TEST(AR_MaleficWardings, ASixPlusInvulnerableSaveAndFourPlusAgainstPsychicAttacksAndDaemons) {
    GameState gs = battle({unit_of("Inquisitorial Agents", 20), leading("Inquisitor Coteaz", 0)});
    Unit& u = unit_with(gs, Side::A, "Agent");
    const Model& m = u.models.front();
    EXPECT_EQ(model_invuln_save(gs, u, m, SaveAgainst{}).number(), std::optional<int>(6));
    SaveAgainst psychic;
    psychic.psychic = true;
    EXPECT_EQ(model_invuln_save(gs, u, m, psychic).number(), std::optional<int>(4));
    GameState alone = battle({unit_of("Inquisitorial Agents", 20)});
    Unit& a = unit_with(alone, Side::A, "Agent");
    EXPECT_FALSE(model_invuln_save(alone, a, a.models.front(), SaveAgainst{}).number().has_value());
}

TEST(AR_MercilessJudgement, PlusOneToWoundABelowHalfStrengthTargetWithRangedAttacks) {
    GameState gs = battle({unit_of("Vigilant Squad", 20)});
    Unit& gants = unit_with(gs, Side::B, "Termagants");
    const Unit* squad = nullptr;
    for (const Unit& u : gs.units) {
        if (u.side == Side::A && u.name == "Vigilant Squad") squad = &u;
    }
    ASSERT_NE(squad, nullptr);
    const Model m = squad->models.front();
    EXPECT_EQ(attack_profile(gs, m, weapon_named(m, WeaponKind::Ranged), gants, kShooting).wound_modifier, 0);
    gants.models.resize(4);
    EXPECT_EQ(attack_profile(gs, m, weapon_named(m, WeaponKind::Ranged), gants, kShooting).wound_modifier, 1);
}

TEST(AR_HenchmenAndBodyguards, AttachedUnitRitesOfTeleportationAndBackroomDeals) {
    const Json sanct = ag("attached_unit_sanctifiers");
    EXPECT_EQ(sanct.at("effects")[0].at("who"), "leaders");
    EXPECT_EQ(first_block(sanct).at("grant").at("core_ability"), "Scouts 6\"");
    EXPECT_TRUE(sanct.contains("muster"));
    const RuleRecord rites = parsed(ag("rites_of_teleportation"));
    EXPECT_EQ(rites.effects.front().who, RecordWho::Leaders);
    const RuleRecord deals = parsed(ag("backroom_deals"));
    ASSERT_TRUE(deals.muster.has_value());
    EXPECT_TRUE(deals.effects.empty());
}

TEST(AR_RerollsOfTheAgents, BreachingTeamAndDeathToTheAlien) {
    const Json breach = ag("breaching_team");
    EXPECT_EQ(first_block(breach).at("reroll").at("dice"), "ones");
    EXPECT_EQ(first_block(breach, 1).at("reroll").at("dice"), "any");
    for (const char* f : {"death_to_the_alien_deathwatch_kill_team", "death_to_the_alien_aquila_kill_team"}) {
        SCOPED_TRACE(f);
        const Json r = ag(f);
        EXPECT_EQ(first_block(r).at("reroll").at("roll"), "hit");
        EXPECT_EQ(first_block(r, 1).at("reroll").at("attacks").at("target").at("not_keywords"),
                  Json::array({"IMPERIUM", "CHAOS"}));
    }
    // One text, two datasheets: two keys, two records.
    EXPECT_NE(ag("death_to_the_alien_deathwatch_kill_team").at("source").at("datasheet"),
              ag("death_to_the_alien_aquila_kill_team").at("source").at("datasheet"));
}

TEST(AR_OncePerBattleWeapons, CatUnitShieldbreakerZealotAndOverkill) {
    for (const char* f : {"cat_unit", "shieldbreaker", "zealot", "overkill"}) {
        SCOPED_TRACE(f);
        const RuleRecord r = parsed(ag(f));
        EXPECT_TRUE(r.effects.front().optional);
        EXPECT_EQ(r.effects.front().limit, RuleLimit::OncePerBattle);
    }
    EXPECT_EQ(ag("cat_unit").at("effects")[0].at("when").at("on"), "selected_to_shoot");
    EXPECT_EQ(first_block(ag("shieldbreaker")).at("modify").at("attacks").at("weapons"), Json::array({"Exitus rifle"}));
    EXPECT_EQ(ag("zealot").at("effects")[0].at("when").at("phase"), "fight");
    EXPECT_EQ(ag("overkill").at("effects")[0].at("when").at("moves"), Json::array({"normal"}));
}

TEST(AR_AgentsGrants, HammerhandHolyHatredPsyoculumImperialLawAndMastersOfCloseConfines) {
    EXPECT_EQ(first_block(ag("hammerhand")).at("grant").at("weapon_ability"), "Lethal Hits");
    EXPECT_EQ(ag("hammerhand").at("effects")[0].at("when").at("on"), "ends_charge_move");
    EXPECT_EQ(first_block(ag("holy_hatred")).at("grant").at("weapon_ability"), "Sustained Hits 1");
    EXPECT_EQ(first_block(ag("psyoculum")).at("grant").at("weapon_ability"), "Anti-Psyker 4+");
    EXPECT_EQ(ag("imperial_law").at("effects")[0].at("when").at("on"), "start_of_battle_round");
    EXPECT_EQ(first_block(ag("masters_of_close_confines")).at("grant").at("attacks").at("closest"), true);
}

TEST(AR_AgentsDefences, AbominationDedicationToDutyAndMinistorumSermon) {
    EXPECT_EQ(first_block(ag("abomination")).at("grant").at("core_ability"), "Feel No Pain 2+ against psychic attacks");
    EXPECT_EQ(first_block(ag("dedication_to_duty")).at("fight_on_death").at("on"), 4);
    EXPECT_EQ(ag("ministorum_sermon").at("effects")[0].at("while").at("models").at("contains"),
              Json::array({"Ministorum Priest"}));
}

TEST(AR_AgentsMovesAndSetUp, EthericEmergenceFrenzonGazeIntoTheEmpyreanAndWarrantOfTrade) {
    EXPECT_EQ(first_block(ag("etheric_emergence")).at("set_up").at("more_than_in"), 6);
    EXPECT_EQ(first_block(ag("frenzon")).at("eligible").at("charge"), Json::array({"advanced"}));
    EXPECT_EQ(first_block(ag("gaze_into_the_empyrean")).at("deny_set_up").at("within_in"), 12);
    const Json trade = ag("warrant_of_trade");
    EXPECT_EQ(trade.at("effects")[0].at("when").at("on"), "deployed");
    EXPECT_EQ(first_block(trade).at("redeploy").at("up_to"), "D3");
    EXPECT_EQ(first_block(trade).at("redeploy").at("reserves"), true);
}

TEST(AR_AgentsTriggers, DefendersOfTheFaithGheistskullOnMySignalAndReignOfConfusion) {
    EXPECT_TRUE(first_block(ag("defenders_of_the_faith")).contains("secure"));
    EXPECT_EQ(first_block(ag("gheistskull")).at("explosives").at("range_in"), 18);
    const RuleRecord signal = parsed(ag("on_my_signal_fire"));
    ASSERT_EQ(signal.effects.size(), 2u);
    EXPECT_EQ(signal.effects[0].trigger->on, std::vector<RecordTrigger>{RecordTrigger::HasShot});
    const RuleRecord reign = parsed(ag("reign_of_confusion"));
    EXPECT_TRUE(reign.effects.front().cost_opponent);
    EXPECT_EQ(reign.effects.front().stratagem_cost, std::optional<int>(1));
}

TEST(AR_AgentsPsychic, PsychicVeilSoullessHorrorAndThirdEye) {
    const Json veil = ag("psychic_veil");
    EXPECT_EQ(veil.at("effects")[0].at("for"), "until_your_next_command_phase");
    EXPECT_EQ(first_block(veil).at("roll").at("table").size(), 2u);
    const Json horror = ag("soulless_horror");
    EXPECT_EQ(first_block(horror).at("test").at("kind"), "battle_shock");
    const RuleRecord eye = parsed(ag("third_eye"));
    EXPECT_EQ(eye.effects.front().steps.size(), 3u);
    EXPECT_TRUE(eye.effects.front().step_gate.size() >= 1u);
}

TEST(AR_AgentsKeywordsAndHealing, PsychicGiftsSimulacrumImperialisSelfRepairAndShadowAssignment) {
    const RuleRecord gifts = parsed(ag("psychic_gifts"));
    EXPECT_EQ(gifts.key.kind, RuleKind::WargearAbility);
    EXPECT_EQ(first_block(ag("psychic_gifts")).at("grant").at("keyword"), "PSYKER");
    EXPECT_EQ(first_block(ag("simulacrum_imperialis")).at("modify").at("improve"), 1);
    EXPECT_EQ(first_block(ag("self_repair_imperial_rhino")).at("heal").at("dice"), 1);
    EXPECT_EQ(first_block(ag("shadow_assignment")).at("hand_written"), "warlord_listed");
}

// ==== The Imperial Knights library ====

TEST(AR_DamagedKnights, MinusOCAndMinusOneToHitAtOneToNineWoundsRemaining) {
    GameState gs = battle({unit_of("Knight Errant", 20)});
    Unit& knight = unit_with(gs, Side::A, "Knight Errant");
    Unit& gants = unit_with(gs, Side::B, "Termagants");
    const auto values = [&](int wounds) {
        GameState g = gs;
        Unit& k = *g.find_unit(knight.id);
        k.models.front().wounds_remaining = wounds;
        const Model& m = k.models.front();
        return std::pair{model_objective_control(g, k, m).value,
                         attack_profile(g, m, weapon_named(m, WeaponKind::Ranged), *g.find_unit(gants.id), kShooting)
                             .hit_modifier};
    };
    const auto [oc_full, hit_full] = values(knight.models.front().wounds_remaining);
    const auto [oc_hurt, hit_hurt] = values(9);
    EXPECT_EQ(oc_full - oc_hurt, 5);
    EXPECT_EQ(hit_full - hit_hurt, 1);
    for (const char* f : {"damaged_1_10_wounds_remaining_imperial_knights", "damaged_1_5_wounds_remaining_armigers",
                          "damaged_1_6_wounds_remaining_destrier", "damaged_1_9_wounds_remaining_canis_rex"}) {
        SCOPED_TRACE(f);
        EXPECT_EQ(ik(f).at("effects")[0].at("when").at("while").at("wounds_remaining").at("from"), 1);
    }
}

TEST(AR_InvulnerableSaves, AgainstRangedAttacksOnly) {
    GameState gs = battle({unit_of("Knight Errant", 20)});
    Unit& knight = unit_with(gs, Side::A, "Knight Errant");
    const Model& m = knight.models.front();
    EXPECT_EQ(model_invuln_save(gs, knight, m, WeaponKind::Ranged).number(), std::optional<int>(5));
    EXPECT_NE(model_invuln_save(gs, knight, m, WeaponKind::Melee).number(), std::optional<int>(5));
    for (const char* f : {"invulnerable_save_4", "invulnerable_save_5_canis_rex", "invulnerable_save_astraeus"}) {
        SCOPED_TRACE(f);
        EXPECT_EQ(first_block(ik(f)).at("modify").at("attacks").at("type"), "ranged");
    }
}

TEST(AR_IonAegis, FriendlyArmigerModelsWithin6HaveTheBenefitOfCover) {
    GameState gs = battle({unit_of("Knight Castellan", 20), unit_of("Armiger Warglaive", 40)});
    Unit& castellan = unit_with(gs, Side::A, "Knight Castellan");
    Unit& armiger = unit_with(gs, Side::A, "Armiger Warglaive");
    row_below(armiger, castellan.models.front(), 3.0f);
    EXPECT_TRUE(record_cover(gs, *gs.find_unit(armiger.id)));
    row_below(*gs.find_unit(armiger.id), gs.find_unit(castellan.id)->models.front(), 10.0f);
    EXPECT_FALSE(record_cover(gs, *gs.find_unit(armiger.id)));
}

TEST(AR_TitanHunter, OneDamageRollReRolledAgainstMonstersAndVehicles) {
    GameState gs = battle({unit_of("Knight Castellan", 20)}, {termagants(), carnifex()});
    const Model m = unit_with(gs, Side::A, "Knight Castellan").models.front();
    const std::string weapon = weapon_named(m, WeaponKind::Ranged);
    EXPECT_FALSE(attack_profile(gs, m, weapon, unit_with(gs, Side::B, "Carnifex"), kShooting).roll_rules.empty());
    EXPECT_TRUE(attack_profile(gs, m, weapon, unit_with(gs, Side::B, "Termagants"), kShooting).roll_rules.empty());
}

TEST(AR_KnightsCoreDefinitions, CanisRexsCoreAbilitiesAndTheDevastatingWoundsRule) {
    for (const char* f : {"blast_canis_rex", "deadly_demise_canis_rex", "super_heavy_walker_canis_rex",
                          "sustained_hits_canis_rex", "devastating_wounds"}) {
        SCOPED_TRACE(f);
        EXPECT_EQ(first_block(ik(f)).at("hand_written"), "core_definition");
    }
}

TEST(AR_KnightsShooting, AggressiveAssaultSeasonedNobleSaturationFireThinTheirRanksAndPunishingSalvoes) {
    EXPECT_EQ(first_block(ik("aggressive_assault")).at("modify").at("attacks").at("closest"), true);
    EXPECT_EQ(first_block(ik("seasoned_noble")).at("modify").at("value"), "AP");
    EXPECT_EQ(first_block(ik("saturation_fire")).at("grant").at("weapon_ability"), "Ignores Cover");
    EXPECT_EQ(first_block(ik("thin_their_ranks")).at("grant").at("weapon_ability"), "Devastating Wounds");
    EXPECT_EQ(ik("punishing_salvoes").at("effects")[0].at("while").at("this_turn"), Json::array({"remained_stationary"}));
    EXPECT_EQ(ik("macro_extinction_protocols").at("effects")[0].at("do").size(), 2u);
}

TEST(AR_KnightsSelections, ExemplarGravPinnedSearingFlamesStormOfBoltsSuppressionProtocolsAndChainbreaker) {
    for (const char* f : {"grav_pinned", "searing_flames_imperial_knights", "storm_of_bolts_imperial_knights",
                          "suppression_protocols"}) {
        SCOPED_TRACE(f);
        const RuleRecord r = parsed(ik(f));
        EXPECT_EQ(r.effects.front().trigger->on, std::vector<RecordTrigger>{RecordTrigger::HasShot});
        EXPECT_EQ(r.effects.front().who, RecordWho::Selected);
    }
    EXPECT_EQ(ik("exemplar_of_the_code").at("effects")[0].at("when").at("round"), 1);
    const RuleRecord chain = parsed(ik("chainbreaker"));
    EXPECT_EQ(chain.key.kind, RuleKind::WargearAbility);
    EXPECT_EQ(chain.effects.front().limit, RuleLimit::OncePerBattle);
}

TEST(AR_KnightsMelee, ImpetuousGloryMartialPrideThunderchargeAndRamJets) {
    EXPECT_EQ(ik("impetuous_glory").at("effects")[0].at("when").at("on"), "ends_charge_move");
    EXPECT_EQ(first_block(ik("martial_pride")).at("consolidation").at("add"), 3);
    EXPECT_EQ(ik("thundercharge").at("effects")[0].at("models").at("armed").at("at_least"), 2);
    EXPECT_EQ(first_block(ik("ram_jets")).at("roll").at("table").size(), 3u);
}

TEST(AR_KnightsStratagems, ProtectionProtocolsShockChargeAndLegendaryFreeblade) {
    const RuleRecord protection = parsed(ik("protection_protocols"));
    EXPECT_EQ(protection.effects.front().stratagem_cost, std::optional<int>(-1));
    EXPECT_TRUE(protection.effects.front().cost_regardless);
    EXPECT_TRUE(protection.effects.front().cost_uncounted);  // D-192 F10: "does not prevent any uses ... this phase"
    const RuleRecord shock = parsed(ik("shock_charge_imperial_knights"));
    EXPECT_TRUE(shock.effects.front().cost_free);
    EXPECT_EQ(shock.effects.front().cost_stratagems, std::vector<Stratagem>{Stratagem::CrushingImpact});
    const RuleRecord freeblade = parsed(ik("legendary_freeblade"));
    EXPECT_EQ(freeblade.effects.front().limit, RuleLimit::OncePerTurn);
    EXPECT_EQ(first_block(ik("repair_auto_simulacra_imperial_knights")).at("heal").at("dice"), "D3");
}
