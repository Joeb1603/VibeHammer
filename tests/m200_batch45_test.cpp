// M200 (D-230): batch 4.5's survey of Astra Militarum (docs/dev/coverage/batch45_survey.json) against the coverage
// report, and the Crucible's three records in the catalogue ("not_in_play": {"crucible": true}, D-178).

#include <gtest/gtest.h>

#include <algorithm>
#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/data/load_error.hpp"
#include "core/data/rules_inventory.hpp"
#include "core/serialization/json.hpp"
#include "core/state/rule_record.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using wh40k::test::repo_root;
using Json = nlohmann::json;

namespace {

const Json& survey() {
    static const Json j = read_json_file(repo_root() / "docs/dev/coverage/batch45_survey.json");
    return j;
}

const Json& report() {
    static const Json j = read_json_file(repo_root() / "docs/dev/coverage/army_rules.json");
    return j;
}

constexpr std::string_view kCatalogue = "data/catalogues/imperium_astra_militarum.json";
constexpr std::string_view kCrucibleReason = "D-178: out: Crucible content (D-163 section 4)";

bool has_case(const Json& row, std::string_view c) {
    return std::any_of(row.at("cases").begin(), row.at("cases").end(),
                       [&](const Json& x) { return x.get<std::string>() == c; });
}

// The Crucible's records M200 writes: (file, name).
const std::vector<std::pair<std::string, std::string>>& crucible_records() {
    static const std::vector<std::pair<std::string, std::string>> r{
        {"imperium_astra_militarum/get_back_in_the_fight_not_in_play.json", "Get Back in the Fight"},
        {"imperium_astra_militarum/mobile_firebase_not_in_play.json", "Mobile Firebase"},
        {"imperium_astra_militarum/you_eard_em_not_in_play.json", "You 'Eard 'Em"},
    };
    return r;
}

// The datasheets that don't load at M200 (case X7: hulls without a sourced footprint; M201 makes those it can load).
const std::vector<std::string>& unloaded_sheets() {
    static const std::vector<std::string> r{
        "aegis_defence_line",       "baneblade",
        "banehammer",               "banesword",
        "basilisk",                 "centaur_rsv",
        "chimera",                  "cyclops_demolition_vehicle",
        "deathstrike",              "doomhammer",
        "hellhammer",               "hellhound",
        "hippogriff_afv",           "hydra",
        "leman_russ_battle_tank",   "leman_russ_commander",
        "leman_russ_demolisher",    "leman_russ_eradicator",
        "leman_russ_executioner",   "leman_russ_exterminator",
        "leman_russ_punisher",      "leman_russ_vanquisher",
        "manticore",                "rogal_dorn_battle_tank",
        "rogal_dorn_commander",     "shadowsword",
        "stormlord",                "stormsword",
        "taurox",                   "taurox_prime",
        "wyvern",
    };
    return r;
}

}  // namespace

// ==== D-230 section 1: the survey ====

TEST(D230_Survey, EveryRuleNotAppliedInTheCatalogueHasARow) {
    std::map<std::string, const Json*> rows;  // by hash
    for (const Json& r : survey().at("rows")) rows.emplace(r.at("hash").get<std::string>(), &r);
    EXPECT_EQ(survey().at("catalogue").get<std::string>(), kCatalogue);
    int seen = 0;
    std::map<std::string, int> out_keys;  // by hash: the Crucible's keys, out by M200's and M209's records
    for (const Json& entry : report().at("catalogues")) {
        if (entry.at("catalogue").get<std::string>() != kCatalogue) continue;
        ++seen;
        for (const Json& r : entry.at("rules")) {
            const std::string status = r.at("status").get<std::string>();
            // M200 (D-230): the Crucible's three texts were not applied at M200; its records make them not in play. M209
            // (D-239): and the Orders lines of its two commanders, which M201 brought in.
            const bool out = status == "not_in_play" && r.at("reason").get<std::string>() == kCrucibleReason &&
                             rows.count(r.at("hash").get<std::string>()) != 0;
            if (status != "not_applied" && !out) continue;
            const auto it = rows.find(r.at("hash").get<std::string>());
            ASSERT_NE(it, rows.end()) << r.at("key").dump() << " has no row in the survey (D-230)";
            if (out) ++out_keys[it->first];
        }
    }
    EXPECT_EQ(seen, 1);
    for (const auto& [hash, row] : rows) {
        SCOPED_TRACE(row->at("name").get<std::string>());
        const int keys = out_keys.count(hash) != 0 ? out_keys.at(hash) : 0;
        const Json& cases = row->at("cases");
        // The Crucible's (X2); its wargear texts have no key (the fetch tool keeps none of theirs).
        const bool crucible = std::find(cases.begin(), cases.end(), Json("X2")) != cases.end() && row->at("source") != "wargear";
        EXPECT_EQ(keys, crucible ? row->at("keys").get<int>() : 0);
    }
    EXPECT_EQ(out_keys.size(), 5u);
}

TEST(D230_Survey, EveryRowNamesKnownCasesAndAMilestoneOfTheBatch) {
    const Json& cases = survey().at("cases");
    const std::set<std::string> engine{"M202", "M203", "M204"};
    const std::set<std::string> record_milestones{"M200", "M201", "M205", "M206", "M207", "M208", "M209", "M210"};
    const std::set<std::string> sources{"inventory", "unloaded", "orders_profile", "hades_profile", "wargear"};
    std::set<std::string> hashes;
    for (const Json& r : survey().at("rows")) {
        SCOPED_TRACE(r.at("name").get<std::string>());
        EXPECT_TRUE(hashes.insert(r.at("hash").get<std::string>()).second) << "a text is read once (D-157)";
        const std::string record = r.at("record").get<std::string>();
        EXPECT_EQ(record_milestones.count(record), 1u);
        EXPECT_EQ(sources.count(r.at("source").get<std::string>()), 1u);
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
        // A long-tail rule is the long tail's; the Crucible's records (X2) are M200's or, for a text M201 keys,
        // M201's, and neither needs an engine case.
        EXPECT_EQ(others.count("M210") != 0, record == "M210");
        if (record == "M200" || record == "M201") {
            EXPECT_TRUE(needs.empty());
        }
        if (has_case(r, "X2")) {
            EXPECT_TRUE(record == "M200" || record == "M201");
        }
        // M205 writes the detachments' texts and M206 the datasheets' and army rules': none needs a new case.
        if (record == "M205" || record == "M206") {
            EXPECT_TRUE(r.at("cases").empty() || has_case(r, "X3"));
        }
        if (record == "M205") {
            EXPECT_FALSE(r.at("detachment").is_null());
        }
        if (record == "M206") {
            EXPECT_TRUE(r.at("detachment").is_null() || r.at("kind").get<std::string>() == "enhancement");
        }
        // A row without an inventory key (X7, X9, X10) was read from its file or BSData; the reader was not run on it.
        if (r.at("source").get<std::string>() != "inventory") {
            EXPECT_EQ(r.at("reader").get<std::string>(), "not_measured");
        }
        // X7 marks every text of a datasheet that doesn't load: its own abilities (source "unloaded") and an Orders
        // line BSData gives it (an X9 row: the Leman Russ and Rogal Dorn Commanders').
        if (r.at("source").get<std::string>() == "unloaded") {
            EXPECT_TRUE(has_case(r, "X7"));
        }
        if (has_case(r, "X7")) {
            EXPECT_TRUE(r.at("source").get<std::string>() == "unloaded" || has_case(r, "X9"));
        }
        const std::string source = r.at("source").get<std::string>();
        if (source == "orders_profile" || source == "hades_profile") {
            EXPECT_TRUE(has_case(r, "X9"));
        }
        EXPECT_EQ(r.at("source").get<std::string>() == "wargear", has_case(r, "X10"));
    }
    // Every case of the vocabulary is some row's.
    for (auto it = cases.begin(); it != cases.end(); ++it) {
        const bool used = std::any_of(survey().at("rows").begin(), survey().at("rows").end(),
                                      [&](const Json& r) { return has_case(r, it.key()); });
        EXPECT_TRUE(used) << it.key();
    }
}

TEST(D230_Survey, TheTotalsOfTheDecision) {
    std::map<std::string, int> by_record;
    std::map<std::string, int> by_source;
    std::map<std::string, int> by_engine;
    std::map<std::string, int> by_kind;
    int keys = 0;
    int no_case = 0;
    for (const Json& r : survey().at("rows")) {
        ++by_record[r.at("record").get<std::string>()];
        ++by_source[r.at("source").get<std::string>()];
        if (r.at("source").get<std::string>() == "inventory") ++by_kind[r.at("kind").get<std::string>()];
        keys += r.at("keys").get<int>();
        no_case += r.at("cases").empty() ? 1 : 0;
        for (const Json& m : r.at("engine")) ++by_engine[m.get<std::string>()];
    }
    // M201 part 3 (D-231 section 7) added row 261: the Death Korps of Krieg Medi-pack, selectable once the datasheet
    // has list building.
    EXPECT_EQ(survey().at("rows").size(), 261u);
    EXPECT_EQ(keys, 314);
    EXPECT_EQ(no_case, 107);
    EXPECT_EQ(by_source, (std::map<std::string, int>{{"hades_profile", 3},
                                                     {"inventory", 182},
                                                     {"orders_profile", 13},
                                                     {"unloaded", 40},
                                                     {"wargear", 23}}));
    EXPECT_EQ(by_kind, (std::map<std::string, int>{{"army_rule", 6},
                                                   {"datasheet_ability", 66},
                                                   {"detachment_rule", 14},
                                                   {"enhancement", 38},
                                                   {"stratagem", 57},
                                                   {"wargear_ability", 1}}));
    EXPECT_EQ(by_record, (std::map<std::string, int>{{"M200", 3},
                                                     {"M201", 10},
                                                     {"M205", 60},
                                                     {"M206", 50},
                                                     {"M207", 48},
                                                     {"M208", 33},
                                                     {"M209", 50},
                                                     {"M210", 7}}));
    EXPECT_EQ(by_engine, (std::map<std::string, int>{{"M202", 48}, {"M203", 30}, {"M204", 20}}));
}

TEST(D230_Survey, TheRowsOfTheDatasheetsThatDontLoadAreTheirFilesTexts) {
    std::set<std::string> texts;  // the hashes of the unloaded datasheets' ability texts
    for (const std::string& name : unloaded_sheets()) {
        const Json sheet =
            read_json_file(repo_root() / "data/units/imperium_astra_militarum_library" / (name + ".json"));
        for (const char* list : {"abilities", "entry_abilities"}) {
            for (const Json& a : sheet.value(list, Json::array())) {
                if (a.contains("text")) texts.insert(fnv1a64(a.at("text").get<std::string>()));
            }
        }
    }
    int rows = 0;
    for (const Json& r : survey().at("rows")) {
        // An X7 Orders line is BSData's text (X9), not the file's.
        if (r.at("source").get<std::string>() != "unloaded") continue;
        ++rows;
        EXPECT_EQ(texts.count(r.at("hash").get<std::string>()), 1u) << r.at("name");
    }
    EXPECT_EQ(rows, 40);
}

// ==== D-230 section 6: the Crucible's records ====

TEST(D230_Crucible, TheRecordsReadAndAreWrittenBackExactly) {
    for (const auto& [file, name] : crucible_records()) {
        SCOPED_TRACE(file);
        const Json j = read_json_file(repo_root() / "data/rules" / file);
        const RuleRecord r = parse_rule_record(j, file);
        EXPECT_EQ(Json(r), j);
        EXPECT_TRUE(r.crucible);
        EXPECT_EQ(r.key.name, name);
        EXPECT_EQ(r.key.kind, RuleKind::DatasheetAbility);
    }
}

TEST(D230_Crucible, TheCatalogueListsTheCruciblesTextsAsOutWithTheReason) {
    std::set<std::string> names;
    for (const auto& [file, name] : crucible_records()) names.insert(name);
    int out = 0;
    for (const Json& entry : report().at("catalogues")) {
        if (entry.at("catalogue").get<std::string>() != kCatalogue) continue;
        for (const Json& r : entry.at("rules")) {
            bool crucible = false;
            for (const Json& u : r.value("units", Json::array())) {
                crucible = crucible || u.get<std::string>().find("[Crucible]") != std::string::npos;
            }
            if (!crucible || names.count(r.at("name").get<std::string>()) == 0) continue;
            SCOPED_TRACE(r.at("name").get<std::string>());
            EXPECT_EQ(r.at("status").get<std::string>(), "not_in_play");
            EXPECT_EQ(r.at("reason").get<std::string>(), kCrucibleReason);
            ++out;
        }
    }
    EXPECT_EQ(out, 3);
}
