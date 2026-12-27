// M184 (D-210): batch 4.4's survey (docs/dev/coverage/batch44_survey.json) against the coverage report, and the
// Crucible's record ("not_in_play": {"crucible": true}: Crucible content is out, D-178, D-210 section 4).

#include <gtest/gtest.h>

#include <algorithm>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <string>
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
    static const Json j = read_json_file(repo_root() / "docs/dev/coverage/batch44_survey.json");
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

constexpr std::string_view kCatalogue = "data/catalogues/necrons.json";
constexpr std::string_view kCrucibleReason = "D-178: out: Crucible content (D-163 section 4)";
constexpr std::string_view kCrucibleFile = "necrons/implacable_resistance_not_in_play.json";

bool has_case(const Json& row, const std::string& c) {
    return std::find(row.at("cases").begin(), row.at("cases").end(), c) != row.at("cases").end();
}

// The datasheets that don't load at M184 (case X7: M185 makes them load).
const std::vector<std::string>& unloaded_sheets() {
    static const std::vector<std::string> r{"necrons/convergence_of_dominion.json",
                                            "necrons/seraptek_heavy_construct.json", "necrons/triarch_stalker.json"};
    return r;
}

// The fields of a line of a Wahapedia export (docs/wahapedia/00_index.md: '|'-separated, no quoting).
std::vector<std::string> fields_of(const std::string& line) {
    std::vector<std::string> out;
    std::string field;
    std::istringstream in(line);
    while (std::getline(in, field, '|')) out.push_back(field);
    return out;
}

// Every profile of BSData's catalogue whose type is `type_name`: its name and first characteristic's text.
void profiles_of_type(const Json& node, const std::string& type_name, std::map<std::string, std::string>& out) {
    if (node.is_object()) {
        if (node.value("typeName", "") == type_name && node.contains("characteristics")) {
            out.emplace(node.at("name").get<std::string>(),
                        node.at("characteristics").at(0).at("$text").get<std::string>());
        }
        for (const auto& [key, value] : node.items()) profiles_of_type(value, type_name, out);
    } else if (node.is_array()) {
        for (const Json& value : node) profiles_of_type(value, type_name, out);
    }
}

}  // namespace

// ==== D-210 section 1: the survey ====

TEST(D210_Survey, EveryRuleNotAppliedInTheCatalogueHasARow) {
    std::map<std::string, const Json*> rows;  // by hash
    for (const Json& r : survey().at("rows")) rows.emplace(r.at("hash").get<std::string>(), &r);
    ASSERT_EQ(survey().at("catalogues"), Json::array({std::string(kCatalogue)}));
    int seen = 0;
    std::map<std::string, int> out_keys;  // by hash: the Crucible's keys, out by M184's record
    for (const Json& entry : report().at("catalogues")) {
        if (entry.at("catalogue").get<std::string>() != kCatalogue) continue;
        ++seen;
        for (const Json& r : entry.at("rules")) {
            const std::string status = r.at("status").get<std::string>();
            const bool out = status == "not_in_play" && r.at("reason").get<std::string>() == kCrucibleReason;
            if (status != "not_applied" && !out) continue;
            const auto it = rows.find(r.at("hash").get<std::string>());
            ASSERT_NE(it, rows.end()) << r.at("key").dump() << " has no row in the survey (D-210)";
            if (out) ++out_keys[it->first];
        }
    }
    EXPECT_EQ(seen, 1);
    // The Crucible's row is out in every key; no other row has a key out.
    for (const auto& [hash, row] : rows) {
        SCOPED_TRACE(row->at("name").get<std::string>());
        const int keys = out_keys.count(hash) != 0 ? out_keys.at(hash) : 0;
        EXPECT_EQ(keys, row->at("record") == "M184" ? row->at("keys").get<int>() : 0);
    }
    EXPECT_EQ(out_keys.size(), 1u);
}

TEST(D210_Survey, EveryRowNamesKnownCasesAndAMilestoneOfTheBatch) {
    const Json& cases = survey().at("cases");
    // Ours, and Astra Militarum's that build the shared forms (the coordinator's note of 2026-12-26).
    const std::set<std::string> engine{"M188", "M189", "M190", "M191", "M192", "M194", "M201", "M203", "M204"};
    const std::set<std::string> siblings{"M201", "M203", "M204"};
    const std::set<std::string> records_milestones{"M184", "M185", "M186", "M187", "M188", "M189",
                                                   "M190", "M191", "M192", "M193", "M194"};
    const std::vector<std::string> order{"M188", "M189", "M190", "M191", "M192"};
    std::set<std::string> hashes;
    for (const Json& r : survey().at("rows")) {
        SCOPED_TRACE(r.at("name").get<std::string>());
        EXPECT_TRUE(hashes.insert(r.at("hash").get<std::string>()).second) << "a text is read once (D-157)";
        const std::string record = r.at("record").get<std::string>();
        EXPECT_EQ(records_milestones.count(record), 1u);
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
        // D-210 ruling 1: an engine milestone writes its own rows' records, the latest of a row's; the long tail's rows
        // are M193's, the rows on Astra Militarum's forms M194's; a row with no engine case is a record milestone's.
        const bool long_tail = others.count("M193") != 0;
        const bool sibling = std::any_of(needs.begin(), needs.end(), [&](const std::string& m) {
            return siblings.count(m) != 0 || m == "M194";
        });
        if (long_tail) {
            EXPECT_EQ(record, "M193");
        } else if (sibling) {
            EXPECT_EQ(record, "M194");
        } else if (!needs.empty()) {
            const auto latest = std::max_element(needs.begin(), needs.end(), [&](const std::string& a, const std::string& b) {
                return std::find(order.begin(), order.end(), a) < std::find(order.begin(), order.end(), b);
            });
            EXPECT_EQ(record, *latest);
        } else {
            EXPECT_TRUE(record == "M184" || record == "M185" || record == "M186" || record == "M187") << record;
        }
        if (others.count("M184") != 0) {
            EXPECT_EQ(record, "M184");
        }
        // A row without an inventory key yet (X7, the bindings, the Triarch Abilities): the reader was not run on it.
        if (has_case(r, "X7") || r.at("keys") == 0) {
            EXPECT_EQ(r.at("reader"), "not_measured");
        }
        EXPECT_GE(r.at("keys").get<int>(), has_case(r, "X7") || has_case(r, "X4") || has_case(r, "PF1") ? 0 : 1);
    }
    // Every case of the vocabulary is some row's.
    for (auto it = cases.begin(); it != cases.end(); ++it) {
        const bool used = std::any_of(survey().at("rows").begin(), survey().at("rows").end(),
                                      [&](const Json& r) { return has_case(r, it.key()); });
        EXPECT_TRUE(used) << it.key();
    }
}

TEST(D210_Survey, TheTotalsOfTheDecision) {
    std::map<std::string, int> by_record;
    std::map<std::string, int> by_kind;
    std::map<std::string, int> by_engine;
    int keys = 0;
    for (const Json& r : survey().at("rows")) {
        ++by_record[r.at("record").get<std::string>()];
        ++by_kind[r.at("kind").get<std::string>()];
        keys += r.at("keys").get<int>();
        for (const Json& m : r.at("engine")) ++by_engine[m.get<std::string>()];
    }
    // M181d (D-203) added row 202, Nanoscarab Projector (an ability on non-weapon wargear).
    EXPECT_EQ(survey().at("rows").size(), 215u);
    EXPECT_EQ(keys, 210);
    EXPECT_EQ(by_kind, (std::map<std::string, int>{{"army_rule", 5},
                                                   {"datasheet_ability", 90},
                                                   {"detachment_rule", 12},
                                                   {"enhancement", 42},
                                                   {"stratagem", 63},
                                                   {"wargear_ability", 3}}));
    EXPECT_EQ(by_record, (std::map<std::string, int>{{"M184", 1},
                                                     {"M185", 6},
                                                     {"M186", 69},
                                                     {"M187", 53},
                                                     {"M188", 11},
                                                     {"M189", 16},
                                                     {"M190", 16},
                                                     {"M191", 14},
                                                     {"M192", 12},
                                                     {"M193", 8},
                                                     {"M194", 9}}));
    EXPECT_EQ(by_engine, (std::map<std::string, int>{{"M188", 17},
                                                     {"M189", 17},
                                                     {"M190", 19},
                                                     {"M191", 15},
                                                     {"M192", 12},
                                                     {"M194", 3},
                                                     {"M201", 4},
                                                     {"M203", 2},
                                                     {"M204", 1}}));
}

TEST(D210_Survey, TheRowsOfTheDatasheetsThatDontLoadAreTheirFilesTexts) {
    std::set<std::string> texts;  // the hashes of the unloaded datasheets' ability texts
    for (const std::string& path : unloaded_sheets()) {
        const Json sheet = read_json_file(repo_root() / "data/units" / path);
        for (const char* list : {"abilities", "entry_abilities"}) {
            for (const Json& a : sheet.value(list, Json::array())) texts.insert(fnv1a64(a.at("text").get<std::string>()));
        }
    }
    int rows = 0;
    for (const Json& r : survey().at("rows")) {
        if (!has_case(r, "X7")) continue;
        ++rows;
        EXPECT_EQ(texts.count(r.at("hash").get<std::string>()), 1u) << r.at("name");
    }
    EXPECT_EQ(rows, 6);
}

TEST(D210_Survey, TheBindingsAreWahapediasEnhancementsOfPantheonOfWoe) {
    // D-210 ruling 3: the four Necrodermal Bindings come from Wahapedia's export, by its id and description's hash.
    std::ifstream in(repo_root() / "docs/wahapedia/Enhancements.csv", std::ios::binary);
    ASSERT_TRUE(in);
    std::map<std::string, std::vector<std::string>> bindings;  // by Wahapedia's id
    std::string line;
    while (std::getline(in, line)) {
        const std::vector<std::string> f = fields_of(line);
        if (f.size() > 8 && f[0] == "NEC" && f[4] == "Pantheon of Woe") bindings.emplace(f[2], f);
    }
    ASSERT_EQ(bindings.size(), 4u);
    int rows = 0;
    for (const Json& r : survey().at("rows")) {
        if (!r.contains("wahapedia")) continue;
        ++rows;
        SCOPED_TRACE(r.at("name").get<std::string>());
        const auto it = bindings.find(r.at("wahapedia").get<std::string>());
        ASSERT_NE(it, bindings.end());
        EXPECT_EQ(r.at("name"), it->second[1]);
        EXPECT_EQ(r.at("points"), std::stoi(it->second[3]));
        EXPECT_EQ(r.at("hash"), fnv1a64(it->second[8]));
        EXPECT_EQ(r.at("kind"), "enhancement");
        EXPECT_EQ(r.at("detachment"), "Pantheon of Woe");
        EXPECT_TRUE(has_case(r, "X4"));
        EXPECT_TRUE(has_case(r, "LT17"));
    }
    EXPECT_EQ(rows, 4);
}

TEST(D210_Survey, TheTriarchAbilitiesAreBSDatasSkippedProfiles) {
    // D-210 section 4: The Silent King's "Triarch Abilities" profiles, which the fetch tool skips until Astra Militarum's
    // M201 reads them (PF1): a row each by the hash of BSData's text.
    std::map<std::string, std::string> profiles;
    profiles_of_type(read_json_file(repo_root() / "data/bsdata/catalogues/Necrons.json"), "Triarch Abilities", profiles);
    ASSERT_EQ(profiles.size(), 3u);
    int rows = 0;
    for (const Json& r : survey().at("rows")) {
        if (r.value("datasheet", "") != "The Silent King") continue;
        ++rows;
        SCOPED_TRACE(r.at("name").get<std::string>());
        ASSERT_EQ(profiles.count(r.at("name").get<std::string>()), 1u);
        EXPECT_EQ(r.at("hash"), fnv1a64(profiles.at(r.at("name").get<std::string>())));
        EXPECT_EQ(r.at("cases"), Json::array({"PF1"}));
        EXPECT_EQ(r.at("record"), "M194");
    }
    EXPECT_EQ(rows, 3);
}

// ==== D-210 section 4.5: the Crucible's record ====

TEST(D210_Crucible, TheRecordReadsAndIsWrittenBackExactly) {
    const Json j = read_json_file(repo_root() / "data/rules" / std::string(kCrucibleFile));
    const RuleRecord r = parse_rule_record(j, std::string(kCrucibleFile));
    EXPECT_EQ(Json(r), j);
    EXPECT_TRUE(r.crucible);
    EXPECT_TRUE(r.not_in_play.empty());
    EXPECT_TRUE(r.effects.empty());
    EXPECT_EQ(to_string(r.key.kind), "datasheet_ability");
    EXPECT_EQ(r.key.name, "Implacable Resistance");
    EXPECT_NE(records().find(r.key), nullptr);
}

TEST(D210_Crucible, TheCatalogueListsImplacableResistanceAsOutWithItsReason) {
    const Catalogue catalogue = load_catalogue(repo_root(), std::string(kCatalogue));
    const CatalogueInventory with = catalogue_inventory(catalogue, resolver(), &records());
    const CatalogueInventory without = catalogue_inventory(catalogue, resolver(), nullptr);
    std::set<std::string> out;
    for (const InventoryRule& r : with.rules) {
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
    // The Crucible army rule is no Necrons rule (no Necrons Crucible datasheet links it): Implacable Resistance alone.
    EXPECT_EQ(out, (std::set<std::string>{"Implacable Resistance"}));
}
