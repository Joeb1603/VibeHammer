// M171 (D-178): batch 4.3's survey (docs/dev/coverage/batch43_survey.json) against the coverage report, and the
// Crucible's records ("not_in_play": {"crucible": true}: Crucible content is out, D-163 section 4 and batch 4.3's
// ruling 4, its reason in the report).

#include <gtest/gtest.h>

#include <algorithm>
#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/data/catalogue.hpp"
#include "core/data/datasheet.hpp"
#include "core/data/load_error.hpp"
#include "core/data/rule_records.hpp"
#include "core/data/rules_inventory.hpp"
#include "core/state/army_rules.hpp"
#include "core/state/rule_record.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using wh40k::test::repo_root;
using Json = nlohmann::json;

namespace {

const Json& survey() {
    static const Json j = read_json_file(repo_root() / "docs/dev/coverage/batch43_survey.json");
    return j;
}

const Json& report() {
    static const Json j = read_json_file(repo_root() / "docs/dev/coverage/army_rules.json");
    return j;
}

const RuleRecords& records() {
    static const RuleRecords r = load_rule_records(repo_root());
    return r;
}

const DatasheetResolver& resolver() {
    static const DatasheetResolver r = caching_datasheet_resolver(repo_root());
    return r;
}

bool has(const std::string& s, const std::string& part) { return s.find(part) != std::string::npos; }

constexpr std::string_view kCrucibleReason = "D-178: out: Crucible content (D-163 section 4)";

// The Crucible's records M171 writes: (file, source kind, name).
struct CrucibleRecord {
    std::string file;
    std::string kind;
    std::string name;
};
const std::vector<CrucibleRecord>& crucible_records() {
    static const std::vector<CrucibleRecord> r{
        {"tyranids/crucible_not_in_play.json", "army_rule", "Crucible"},
        {"tyranids/alpha_warrior_not_in_play.json", "datasheet_ability", "Alpha Warrior"},
        {"imperium_space_marines/exemplar_warrior_not_in_play.json", "datasheet_ability", "Exemplar Warrior"},
        {"imperium_space_marines/veil_of_time_psychic_not_in_play.json", "datasheet_ability", "Veil of Time (Psychic)"},
        {"imperium_space_marines/wisdom_of_the_ancients_not_in_play.json", "datasheet_ability",
         "Wisdom of the Ancients [Aura]"},
        {"imperium_space_marines/high_handed_authority_not_in_play.json", "datasheet_ability", "High-handed Authority"},
        {"imperium_space_marines/your_vigil_is_not_yet_ended_not_in_play.json", "datasheet_ability",
         "Your Vigil is Not Yet Ended"},
        {"imperium_space_marines/moment_of_glory_not_in_play.json", "datasheet_ability", "Moment of Glory"},
    };
    return r;
}

Json record_json(const std::string& file) { return read_json_file(repo_root() / "data/rules" / file); }

std::string record_refusal(const Json& j) {
    try {
        (void)parse_rule_record(j, "test");
    } catch (const DataError& e) {
        return e.what();
    }
    return {};
}

// The datasheets that don't load at M171 (case X7: M172 makes them load).
const std::vector<std::string>& unloaded_sheets() {
    static const std::vector<std::string> r{
        "imperium_blood_angels/baal_predator.json",          "imperium_space_marines/astraeus.json",
        "imperium_space_marines/captain_on_bike.json",       "imperium_space_marines/drop_pod.json",
        "imperium_space_marines/invader_atvs.json",          "imperium_space_marines/land_raider.json",
        "imperium_space_marines/land_raider_crusader.json",  "imperium_space_marines/land_raider_redeemer.json",
        "imperium_space_marines/thunderhawk_gunship.json",   "imperium_space_wolves/wolf_guard_headtakers.json",
        "imperium_ultramarines/kaius_konorius.json",
    };
    return r;
}

}  // namespace

// ==== D-178 section 1: the survey ====

TEST(D178_Survey, EveryRuleNotAppliedInTheTwelveCataloguesHasARow) {
    std::map<std::string, const Json*> rows;  // by hash
    for (const Json& r : survey().at("rows")) rows.emplace(r.at("hash").get<std::string>(), &r);
    std::set<std::string> catalogues;
    for (const Json& c : survey().at("catalogues")) catalogues.insert(c.get<std::string>());
    ASSERT_EQ(catalogues.size(), 12u);
    std::size_t seen = 0;
    std::map<std::string, std::set<std::string>> out_keys;  // by hash: the Crucible's keys, out by M171's records
    for (const Json& entry : report().at("catalogues")) {
        if (catalogues.count(entry.at("catalogue").get<std::string>()) == 0) continue;
        ++seen;
        for (const Json& r : entry.at("rules")) {
            const std::string status = r.at("status").get<std::string>();
            // M171 (D-178): the Crucible's rules were not applied at M171; its records make them not in play.
            const bool out = status == "not_in_play" && r.at("reason").get<std::string>() == kCrucibleReason;
            if (status != "not_applied" && !out) continue;
            const auto it = rows.find(r.at("hash").get<std::string>());
            ASSERT_NE(it, rows.end()) << entry.at("catalogue") << ": " << r.at("key").dump()
                                      << " has no row in the survey (D-178)";
            if (out) out_keys[it->first].insert(r.at("key").dump());
        }
    }
    EXPECT_EQ(seen, 12u);
    // A row of M171 is Crucible content in every key; another row has its "crucible_keys" out (the Zealot text, which
    // Martial Agent [Crucible]'s Moment of Glory shares) and none else.
    for (const auto& [hash, row] : rows) {
        SCOPED_TRACE(row->at("name").get<std::string>());
        const auto keys = static_cast<int>(out_keys.count(hash) != 0 ? out_keys.at(hash).size() : 0);
        if (row->at("record") == "M171") {
            EXPECT_EQ(keys, row->at("keys").get<int>());
        } else {
            EXPECT_EQ(keys, row->value("crucible_keys", 0));
        }
    }
    EXPECT_EQ(out_keys.size(), 7u);
}

TEST(D178_Survey, EveryRowNamesKnownCasesAndAMilestoneOfTheBatch) {
    const Json& cases = survey().at("cases");
    const std::set<std::string> engine{"M173", "M174", "M174b"};
    const std::set<std::string> records_milestones{"M171", "M172", "M175", "M176", "M177", "M178", "M179", "M180", "M181"};
    std::set<std::string> hashes;
    for (const Json& r : survey().at("rows")) {
        SCOPED_TRACE(r.at("name").get<std::string>());
        EXPECT_TRUE(hashes.insert(r.at("hash").get<std::string>()).second) << "a text is read once (D-157)";
        const std::string record = r.at("record").get<std::string>();
        EXPECT_EQ(records_milestones.count(record), 1u);
        EXPECT_GE(r.at("keys").get<int>(), 1);
        std::set<std::string> needs;
        std::set<std::string> others;
        for (const Json& c : r.at("cases")) {
            ASSERT_TRUE(cases.contains(c.get<std::string>())) << c;
            const std::string m = cases.at(c.get<std::string>()).at("milestone").get<std::string>();
            (engine.count(m) != 0 ? needs : others).insert(m);
        }
        std::set<std::string> listed;
        for (const Json& m : r.at("engine")) listed.insert(m.get<std::string>());
        EXPECT_EQ(listed, needs) << "the engine milestones are those of its cases";
        // A long-tail rule is the long tail's; the Crucible's records are M171's and a correction over BSData is
        // M172's: neither needs an engine case.
        EXPECT_EQ(others.count("M181") != 0, record == "M181");
        if (record == "M171" || record == "M172") EXPECT_TRUE(needs.empty());
        if (others.count("M171") != 0) EXPECT_EQ(record, "M171");
        // Case X7: a datasheet M172 makes load, read from its file; the reader was not run on it.
        const bool unloaded = std::any_of(r.at("cases").begin(), r.at("cases").end(),
                                          [](const Json& c) { return c == "X7"; });
        if (unloaded) EXPECT_EQ(r.at("reader"), "not_measured");
    }
    // Every case of the vocabulary is some row's.
    for (auto it = cases.begin(); it != cases.end(); ++it) {
        const bool used = std::any_of(survey().at("rows").begin(), survey().at("rows").end(), [&](const Json& r) {
            return std::find(r.at("cases").begin(), r.at("cases").end(), it.key()) != r.at("cases").end();
        });
        EXPECT_TRUE(used) << it.key();
    }
}

TEST(D178_Survey, TheTotalsOfTheDecision) {
    std::map<std::string, int> by_record;
    std::map<std::string, int> by_faction;
    std::map<std::string, int> by_engine;
    int keys = 0;
    int no_case = 0;
    for (const Json& r : survey().at("rows")) {
        ++by_record[r.at("record").get<std::string>()];
        ++by_faction[r.at("faction").get<std::string>()];
        keys += r.at("keys").get<int>();
        no_case += r.at("cases").empty() ? 1 : 0;
        for (const Json& m : r.at("engine")) ++by_engine[m.get<std::string>()];
    }
    EXPECT_EQ(survey().at("rows").size(), 609u);
    EXPECT_EQ(keys, 665);
    EXPECT_EQ(no_case, 415);
    EXPECT_EQ(by_faction, (std::map<std::string, int>{{"allied", 87},
                                                      {"black_templars", 45},
                                                      {"blood_angels", 43},
                                                      {"chapters", 5},
                                                      {"dark_angels", 50},
                                                      {"deathwatch", 5},
                                                      {"imperial_fists", 14},
                                                      {"iron_hands", 15},
                                                      {"raven_guard", 15},
                                                      {"salamanders", 15},
                                                      {"space_marines", 216},
                                                      {"space_wolves", 59},
                                                      {"ultramarines", 25},
                                                      {"white_scars", 15}}));
    EXPECT_EQ(by_record, (std::map<std::string, int>{{"M171", 6},
                                                     {"M172", 3},
                                                     {"M175", 92},
                                                     {"M176", 91},
                                                     {"M177", 66},
                                                     {"M178", 118},
                                                     {"M179", 139},
                                                     {"M180", 80},
                                                     {"M181", 14}}));
    EXPECT_EQ(by_engine, (std::map<std::string, int>{{"M173", 61}, {"M174", 37}, {"M174b", 51}}));
}

TEST(D178_Survey, TheRowsOfTheDatasheetsThatDontLoadAreTheirFilesTexts) {
    std::set<std::string> texts;  // the hashes of the unloaded datasheets' ability texts
    for (const std::string& path : unloaded_sheets()) {
        const Json sheet = read_json_file(repo_root() / "data/units" / path);
        for (const char* list : {"abilities", "entry_abilities"}) {
            for (const Json& a : sheet.value(list, Json::array())) texts.insert(fnv1a64(a.at("text").get<std::string>()));
        }
    }
    int rows = 0;
    for (const Json& r : survey().at("rows")) {
        if (std::find(r.at("cases").begin(), r.at("cases").end(), "X7") == r.at("cases").end()) continue;
        ++rows;
        EXPECT_EQ(texts.count(r.at("hash").get<std::string>()), 1u) << r.at("name");
    }
    EXPECT_EQ(rows, 22);
}

// ==== D-178 section 4: the Crucible's records ====

TEST(D178_Crucible, TheRecordsReadAndAreWrittenBackExactly) {
    for (const CrucibleRecord& c : crucible_records()) {
        SCOPED_TRACE(c.file);
        const Json j = record_json(c.file);
        const RuleRecord r = parse_rule_record(j, c.file);
        EXPECT_EQ(Json(r), j);
        EXPECT_TRUE(r.crucible);
        EXPECT_TRUE(r.not_in_play.empty());
        EXPECT_TRUE(r.effects.empty());
        EXPECT_EQ(to_string(r.key.kind), c.kind);
        EXPECT_EQ(r.key.name, c.name);
        EXPECT_NE(records().find(r.key), nullptr);
    }
}

TEST(D178_Crucible, MalformedFormsAreRefusedWithTheirReason) {
    const auto refused = [](const Json& j, const std::string& needle) {
        const std::string why = record_refusal(j);
        EXPECT_TRUE(has(why, needle)) << j.dump() << "\n" << why;
    };
    const Json crucible = record_json("tyranids/crucible_not_in_play.json");
    Json j = crucible;
    j["not_in_play"]["army_faction"] = "Tyranids";
    refused(j, "D-178: \"not_in_play\" is an army faction's or the Crucible's, not both");
    j = crucible;
    j["not_in_play"]["crucible"] = false;
    refused(j, "D-178: \"crucible\" is true or omitted");
    j = crucible;
    j["not_in_play"] = Json::object();
    refused(j, "D-173: \"not_in_play\" names the army faction it needs (D-178: or \"crucible\": true)");
    j = crucible;
    j["any_army_faction"] = true;
    refused(j, "D-173: a rule not in play has no effects");
    j = record_json("tyranids/alpha_warrior_not_in_play.json");
    j["not_in_play"]["colour"] = "red";
    refused(j, "colour");
}

TEST(D178_Crucible, TheCataloguesListCrucibleContentAsOutWithItsReason) {
    for (const std::string file : {"data/catalogues/tyranids.json", "data/catalogues/imperium_space_marines.json"}) {
        SCOPED_TRACE(file);
        const Catalogue catalogue = load_catalogue(repo_root(), file);
        const CatalogueInventory with = catalogue_inventory(catalogue, resolver(), &records());
        const CatalogueInventory without = catalogue_inventory(catalogue, resolver(), nullptr);
        std::set<std::string> out;
        for (const InventoryRule& r : with.rules) {
            // By its key (a datasheet's id with the name): another datasheet's ability of the same name, such as the
            // Winged Tyranid Prime's Alpha Warrior, is not Crucible content.
            const RuleRecord* record = records().find(r.key);
            if (record == nullptr || !record->crucible) continue;
            EXPECT_EQ(r.status, RuleStatus::NotInPlay) << r.name;
            EXPECT_EQ(r.reason, kCrucibleReason) << r.name;
            EXPECT_FALSE(is_applied(r.status));
            out.insert(r.name);
            // Without the records it was a rule not applied ("D-147: no record yet").
            const auto bare = std::find_if(without.rules.begin(), without.rules.end(),
                                           [&](const InventoryRule& b) { return b.key == r.key; });
            ASSERT_NE(bare, without.rules.end());
            EXPECT_EQ(bare->status, RuleStatus::NotApplied);
        }
        if (has(file, "tyranids")) {
            EXPECT_EQ(out, (std::set<std::string>{"Crucible", "Alpha Warrior"}));
        } else {
            EXPECT_EQ(out, (std::set<std::string>{"Crucible", "Exemplar Warrior", "Veil of Time (Psychic)",
                                                  "Wisdom of the Ancients [Aura]", "High-handed Authority",
                                                  "Your Vigil is Not Yet Ended", "Moment of Glory"}));
        }
    }
}

TEST(D178_Crucible, TheReportNamesTheReasonWhereverTheCrucibleIsOffered) {
    // The Crucible army rule is one text in every catalogue that offers a Crucible datasheet (20 at M171): out in each.
    int catalogues = 0;
    for (const Json& entry : report().at("catalogues")) {
        for (const Json& r : entry.at("rules")) {
            if (r.at("key") != Json{{"kind", "army_rule"}, {"name", "Crucible"}}) continue;
            ++catalogues;
            EXPECT_EQ(r.at("status"), "not_in_play") << entry.at("catalogue");
            EXPECT_EQ(r.at("reason").get<std::string>(), kCrucibleReason) << entry.at("catalogue");
        }
    }
    EXPECT_EQ(catalogues, 20);
}
