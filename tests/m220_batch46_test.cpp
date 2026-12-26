// M220 (D-250): batch 4.6's survey (docs/dev/coverage/batch46_survey.json) against the coverage report: every rule
// text not applied in the Imperial Knights and Chaos Knights catalogues has a row, and the rows with no inventory key
// yet are the texts their case names (X7: an Acastus datasheet that doesn't load; X8: Sir Hekhtur's Wahapedia text;
// X9: a BSData infoGroup the fetch tool skips).

#include <gtest/gtest.h>

#include <algorithm>
#include <fstream>
#include <map>
#include <set>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/data/datasheet.hpp"
#include "core/data/rules_inventory.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using wh40k::test::repo_root;
using Json = nlohmann::json;

namespace {

const Json& survey() {
    static const Json j = read_json_file(repo_root() / "docs/dev/coverage/batch46_survey.json");
    return j;
}

const Json& report() {
    static const Json j = read_json_file(repo_root() / "docs/dev/coverage/army_rules.json");
    return j;
}

bool has_case(const Json& row, const std::string& c) {
    return std::find(row.at("cases").begin(), row.at("cases").end(), c) != row.at("cases").end();
}

// The datasheets that don't load at M220 (case X7: a hull with no sourced footprint; M221 makes them load, D-251, and
// writes their texts' records: the rows stay as M220 read them, with no key).
const std::vector<std::string>& unloaded_sheets() {
    static const std::vector<std::string> r{
        "imperium_imperial_knights_library/acastus_knight_asterius.json",
        "imperium_imperial_knights_library/acastus_knight_porphyrion.json",
        "chaos_chaos_knights_library/chaos_acastus_knight_asterius.json",
        "chaos_chaos_knights_library/chaos_acastus_knight_porphyrion.json",
    };
    return r;
}

// Case X9: the texts BSData's Imperial Knights library keeps in infoGroups, which the fetch tool doesn't read yet: an
// "Abilities" profile's Description, and a shared rule an infoGroup links (the Bondsman rule).
std::set<std::string> info_group_texts() {
    const Json library = read_json_file(repo_root() / "data/bsdata/catalogues/Imperium - Imperial Knights - Library.json");
    std::map<std::string, std::string> rules;  // a shared rule's id to its description
    std::set<std::string> linked;              // the rule ids an infoGroup links
    std::set<std::string> texts;
    std::vector<const Json*> stack{&library};
    while (!stack.empty()) {
        const Json* n = stack.back();
        stack.pop_back();
        if (n->is_object()) {
            if (n->contains("id") && n->contains("description") && n->at("description").is_string()) {
                rules.emplace(n->at("id").get<std::string>(), n->at("description").get<std::string>());
            }
            if (n->contains("infoGroups")) {
                for (const Json& group : n->at("infoGroups")) {
                    for (const Json& p : group.value("profiles", Json::array())) {
                        if (p.value("typeName", "") != "Abilities") continue;
                        for (const Json& c : p.at("characteristics")) {
                            if (c.value("name", "") == "Description") texts.insert(fnv1a64(c.at("$text").get<std::string>()));
                        }
                    }
                    for (const Json& link : group.value("infoLinks", Json::array())) {
                        if (link.value("type", "") == "rule") linked.insert(link.at("targetId").get<std::string>());
                    }
                }
            }
        }
        if (n->is_object() || n->is_array()) {
            for (const Json& v : *n) stack.push_back(&v);
        }
    }
    for (const std::string& id : linked) {
        if (rules.count(id) != 0) texts.insert(fnv1a64(rules.at(id)));
    }
    return texts;
}

// Case X8: Sir Hekhtur's rule, as Wahapedia's export has it (Datasheets_abilities.csv, datasheet 000002770).
std::string hekhtur_text_hash() {
    std::ifstream in(repo_root() / "docs/wahapedia/Datasheets_abilities.csv");
    std::string line;
    while (std::getline(in, line)) {
        if (line.rfind("000002770|", 0) != 0) continue;
        std::vector<std::string> fields;
        std::size_t start = 0;
        for (std::size_t bar = line.find('|'); bar != std::string::npos; bar = line.find('|', start)) {
            fields.push_back(line.substr(start, bar - start));
            start = bar + 1;
        }
        fields.push_back(line.substr(start));
        if (fields.size() > 5 && fields[4] == "USING SIR HEKHTUR") return fnv1a64(fields[5]);
    }
    return {};
}

}  // namespace

// ==== D-250 section 1: the survey ====

TEST(D250_Survey, EveryRuleNotAppliedInTheTwoCataloguesHasARow) {
    std::set<std::string> hashes;
    for (const Json& r : survey().at("rows")) hashes.insert(r.at("hash").get<std::string>());
    std::set<std::string> catalogues;
    for (const Json& c : survey().at("catalogues")) catalogues.insert(c.get<std::string>());
    ASSERT_EQ(catalogues.size(), 2u);
    std::size_t seen = 0;
    for (const Json& entry : report().at("catalogues")) {
        if (catalogues.count(entry.at("catalogue").get<std::string>()) == 0) continue;
        ++seen;
        for (const Json& r : entry.at("rules")) {
            if (r.at("status") != "not_applied") continue;
            EXPECT_EQ(hashes.count(r.at("hash").get<std::string>()), 1u)
                << entry.at("catalogue") << ": " << r.at("key").dump() << " has no row in the survey (D-250)";
        }
    }
    EXPECT_EQ(seen, 2u);
}

TEST(D250_Survey, EveryRowNamesKnownCasesAndAMilestoneOfTheBatch) {
    const Json& cases = survey().at("cases");
    const std::set<std::string> engine{"M222", "M223", "M224"};
    const std::set<std::string> shared{"M188", "M189", "M190", "M191", "M201", "M203", "M204"};
    const std::set<std::string> records{"M225", "M226", "M227", "M228", "M229", "M230"};
    std::set<std::string> hashes;
    for (const Json& r : survey().at("rows")) {
        SCOPED_TRACE(r.at("name").get<std::string>());
        EXPECT_TRUE(hashes.insert(r.at("hash").get<std::string>()).second) << "a text is read once (D-157)";
        const std::string record = r.at("record").get<std::string>();
        EXPECT_EQ(records.count(record), 1u);
        std::set<std::string> ours;
        std::set<std::string> theirs;
        bool long_tail = false;
        for (const Json& c : r.at("cases")) {
            ASSERT_TRUE(cases.contains(c.get<std::string>())) << c;
            const Json& def = cases.at(c.get<std::string>());
            const std::string m = def.at("milestone").get<std::string>();
            if (engine.count(m) != 0) ours.insert(m);
            if (def.at("kind") == "shared") {
                EXPECT_EQ(shared.count(m), 1u) << c;
                theirs.insert(m);
            }
            long_tail = long_tail || def.at("kind") == "long tail";
        }
        std::set<std::string> listed;
        for (const Json& m : r.at("engine")) listed.insert(m.get<std::string>());
        EXPECT_EQ(listed, ours) << "the engine milestones are those of its cases";
        listed.clear();
        for (const Json& m : r.at("shared")) listed.insert(m.get<std::string>());
        EXPECT_EQ(listed, theirs) << "the sibling batches' milestones are those of its shared cases";
        // A long-tail rule is the long tail's; a row with no new case is a record milestone's of its faction (M225:
        // Chaos Knights, M226: Imperial Knights and the allied units) or waits for its datasheet (M229).
        EXPECT_EQ(long_tail, record == "M230");
        const std::string faction = r.at("faction").get<std::string>();
        if (record == "M225" || record == "M227") { EXPECT_EQ(faction, "chaos_knights"); }
        if (record == "M226") { EXPECT_NE(faction, "chaos_knights"); }
        if (record == "M228") { EXPECT_EQ(faction, "imperial_knights"); }
        if (record == "M225" || record == "M226" || record == "M229") {
            EXPECT_TRUE(ours.empty() && theirs.empty());
        }
        if (record == "M227" || record == "M228") { EXPECT_FALSE(ours.empty() && theirs.empty()); }
        // A row with no inventory key yet is a text of case X7, X8 or X9.
        const bool unkeyed = has_case(r, "X7") || has_case(r, "X8") || has_case(r, "X9");
        EXPECT_EQ(r.at("keys").get<int>() == 0, unkeyed);
        if (has_case(r, "X7")) { EXPECT_EQ(record, "M229"); }
    }
    // Every case of the vocabulary is some row's.
    for (auto it = cases.begin(); it != cases.end(); ++it) {
        const bool used = std::any_of(survey().at("rows").begin(), survey().at("rows").end(),
                                      [&](const Json& r) { return has_case(r, it.key()); });
        EXPECT_TRUE(used) << it.key();
    }
}

TEST(D250_Survey, TheTotalsOfTheDecision) {
    std::map<std::string, int> by_record;
    std::map<std::string, int> by_faction;
    std::map<std::string, int> by_engine;
    std::map<std::string, int> by_shared;
    int keys = 0;
    int no_case = 0;
    for (const Json& r : survey().at("rows")) {
        ++by_record[r.at("record").get<std::string>()];
        ++by_faction[r.at("faction").get<std::string>()];
        keys += r.at("keys").get<int>();
        no_case += r.at("engine").empty() && r.at("shared").empty() && r.at("record") != "M230" ? 1 : 0;
        for (const Json& m : r.at("engine")) ++by_engine[m.get<std::string>()];
        for (const Json& m : r.at("shared")) ++by_shared[m.get<std::string>()];
    }
    EXPECT_EQ(survey().at("rows").size(), 186u);
    EXPECT_EQ(keys, 168);
    EXPECT_EQ(no_case, 93);
    EXPECT_EQ(by_faction,
              (std::map<std::string, int>{{"allied", 10}, {"chaos_knights", 78}, {"imperial_knights", 98}}));
    EXPECT_EQ(by_record, (std::map<std::string, int>{
                             {"M225", 40}, {"M226", 49}, {"M227", 34}, {"M228", 56}, {"M229", 4}, {"M230", 3}}));
    EXPECT_EQ(by_engine, (std::map<std::string, int>{{"M222", 14}, {"M223", 43}, {"M224", 31}}));
    EXPECT_EQ(by_shared, (std::map<std::string, int>{
                             {"M188", 2}, {"M189", 3}, {"M190", 1}, {"M191", 5}, {"M203", 11}, {"M204", 3}}));
}

TEST(D250_Survey, TheRowsWithNoKeyAreTheTextsTheirCasesName) {
    std::set<std::string> sheet_texts;  // the unloaded datasheets' ability texts
    for (const std::string& path : unloaded_sheets()) {
        const Json sheet = read_json_file(repo_root() / "data/units" / path);
        for (const char* list : {"abilities", "entry_abilities"}) {
            for (const Json& a : sheet.value(list, Json::array())) {
                sheet_texts.insert(fnv1a64(a.at("text").get<std::string>()));
            }
        }
        // 17.02: no base in BSData; since M221 (D-251) the Acastus kit's sourced hull footprint.
        for (const Json& m : sheet.at("model_types")) EXPECT_TRUE(m.at("base").value("hull", false)) << path;
    }
    const std::set<std::string> groups = info_group_texts();
    const std::string hekhtur = hekhtur_text_hash();
    ASSERT_FALSE(hekhtur.empty());
    std::map<std::string, int> rows;
    for (const Json& r : survey().at("rows")) {
        SCOPED_TRACE(r.at("name").get<std::string>());
        const std::string hash = r.at("hash").get<std::string>();
        if (has_case(r, "X7")) {
            ++rows["X7"];
            EXPECT_EQ(sheet_texts.count(hash), 1u);
        }
        if (has_case(r, "X8")) {
            ++rows["X8"];
            EXPECT_EQ(hash, hekhtur);
        }
        if (has_case(r, "X9")) {
            ++rows["X9"];
            EXPECT_EQ(groups.count(hash), 1u);
        }
    }
    EXPECT_EQ(rows, (std::map<std::string, int>{{"X7", 3}, {"X8", 1}, {"X9", 15}}));
}
