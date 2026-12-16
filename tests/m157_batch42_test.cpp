// M157 (D-163): batch 4.2's survey (docs/dev/coverage/batch42_survey.json) against the coverage report, and the keyword
// corrections over BSData (tools/bsdata_corrections.json: datasheet_keywords, hidden_for_catalogues) on the data.

#include <gtest/gtest.h>

#include <algorithm>
#include <cctype>
#include <map>
#include <set>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/data/army_list.hpp"
#include "core/data/catalogue.hpp"
#include "core/data/datasheet.hpp"
#include "core/data/faction_index.hpp"
#include "core/data/load_error.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using wh40k::test::repo_root;
using Json = nlohmann::json;

namespace {

const Json& survey() {
    static const Json j = read_json_file(repo_root() / "docs/dev/coverage/batch42_survey.json");
    return j;
}

const Json& report() {
    static const Json j = read_json_file(repo_root() / "docs/dev/coverage/army_rules.json");
    return j;
}

std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

bool has_keyword(const std::vector<std::string>& keywords, const std::string& k) {
    return std::any_of(keywords.begin(), keywords.end(), [&](const std::string& x) { return lower(x) == lower(k); });
}

struct Factions {
    std::vector<Faction> all;
    DatasheetResolver resolve;
};

const Factions& factions() {
    static const Factions f = [] {
        Factions out;
        const auto root = repo_root();
        out.resolve = caching_datasheet_resolver(root);
        for (const FactionIndexEntry& e : faction_index(root, load_factions(root))) {
            out.all.push_back(catalogue_faction(root, e));
        }
        return out;
    }();
    return f;
}

const Catalogue& catalogue_of(const std::string& id) {
    const Faction* f = find_faction(factions().all, id);
    if (f == nullptr || f->loaded.data == nullptr) throw DataError("no faction catalogue " + id);
    return *f->loaded.data;
}

Datasheet sheet(const std::string& path) { return factions().resolve(path); }

}  // namespace

// ==== D-163 section 1: the survey ====

TEST(D163_Survey, EveryRuleNotAppliedInTheTwoCataloguesHasARow) {
    std::map<std::string, const Json*> rows;  // by hash
    for (const Json& r : survey().at("rows")) rows.emplace(r.at("hash").get<std::string>(), &r);
    std::set<std::string> catalogues;
    for (const Json& c : survey().at("catalogues")) catalogues.insert(c.get<std::string>());
    ASSERT_EQ(catalogues.size(), 2u);
    std::size_t seen = 0;
    for (const Json& entry : report().at("catalogues")) {
        if (catalogues.count(entry.at("catalogue").get<std::string>()) == 0) continue;
        ++seen;
        for (const Json& r : entry.at("rules")) {
            if (r.at("status") != "not_applied") continue;
            EXPECT_EQ(rows.count(r.at("hash").get<std::string>()), 1u)
                << entry.at("catalogue") << ": " << r.at("key").dump() << " has no row in the survey (D-163)";
        }
    }
    EXPECT_EQ(seen, 2u);
}

TEST(D163_Survey, EveryRowNamesKnownCasesAndAMilestoneOfTheBatch) {
    const Json& cases = survey().at("cases");
    const std::set<std::string> engine{"M158", "M159", "M160", "M161"};
    const std::set<std::string> records{"M162", "M163", "M164", "M165", "M166", "M167", "M168", "none"};
    std::set<std::string> hashes;
    for (const Json& r : survey().at("rows")) {
        SCOPED_TRACE(r.at("name").get<std::string>());
        EXPECT_TRUE(hashes.insert(r.at("hash").get<std::string>()).second) << "a text is read once (D-157)";
        EXPECT_EQ(records.count(r.at("record").get<std::string>()), 1u);
        EXPECT_GE(r.at("keys").get<int>(), 1);
        std::set<std::string> needs;
        for (const Json& c : r.at("cases")) {
            ASSERT_TRUE(cases.contains(c.get<std::string>())) << c;
            const std::string m = cases.at(c.get<std::string>()).at("milestone").get<std::string>();
            if (engine.count(m) != 0) needs.insert(m);
        }
        std::set<std::string> listed;
        for (const Json& m : r.at("engine")) listed.insert(m.get<std::string>());
        EXPECT_EQ(listed, needs) << "the engine milestones are those of its cases";
        // A long-tail rule needs a long-tail case; a rule that is no record needs no engine case.
        if (r.at("record") == "none") EXPECT_TRUE(needs.empty());
    }
}

TEST(D163_Survey, TheTotalsOfTheDecision) {
    std::map<std::string, int> by_record;
    int keys = 0;
    int no_case = 0;
    std::map<std::string, int> by_faction;
    for (const Json& r : survey().at("rows")) {
        ++by_record[r.at("record").get<std::string>()];
        ++by_faction[r.at("faction").get<std::string>()];
        keys += r.at("keys").get<int>();
        no_case += r.at("cases").empty() ? 1 : 0;
    }
    // M164 (D-170) added 7 rows (550-556): the hull datasheets' abilities, read once their footprints were sourced; four
    // records in M164, three for M168. The M157 totals were 549 rows, 594 keys, 133 without a case, 244 Chaos Space
    // Marines rows, M164 84 and M168 22. M166 (D-172) added 7 more (557-563): the Tyranid hull datasheets' abilities;
    // six records in M166, Seed Mucolids for M168.
    EXPECT_EQ(survey().at("rows").size(), 563u);
    EXPECT_EQ(keys, 608);
    EXPECT_EQ(no_case, 143);
    EXPECT_EQ(by_faction, (std::map<std::string, int>{{"allied", 150}, {"chaos_space_marines", 251}, {"tyranids", 162}}));
    EXPECT_EQ(by_record, (std::map<std::string, int>{{"M162", 68},
                                                     {"M163", 85},
                                                     {"M164", 88},
                                                     {"M165", 82},
                                                     {"M166", 70},
                                                     {"M167", 134},
                                                     {"M168", 26},
                                                     {"none", 10}}));
}

// ==== D-163 section 6: the keyword corrections ====

TEST(D163_Corrections, TheFourDatasheetsHaveTheirAllianceKeyword) {
    struct Want {
        const char* file;
        std::vector<const char*> keywords;
    };
    const std::vector<Want> wants{
        {"data/units/imperium_blood_angels/chief_librarian_mephiston.json", {"Imperium"}},
        {"data/units/imperium_ultramarines/kaius_konorius.json", {"Imperium"}},
        {"data/units/chaos_chaos_space_marines/traitor_enforcer.json", {"Chaos", "Infantry", "Grenades"}},
        {"data/units/chaos_chaos_knights_library/chaos_cerastus_knight_acheron.json", {"Chaos"}}};
    // Read from the files: Kaius Konorius doesn't load (no base size in BSData, D-138), but his file has his keywords.
    const auto keywords_of = [](const char* file, const char* field) {
        return read_json_file(repo_root() / file).at(field).get<std::vector<std::string>>();
    };
    for (const Want& w : wants) {
        const std::vector<std::string> kw = keywords_of(w.file, "keywords");
        for (const char* k : w.keywords) EXPECT_TRUE(has_keyword(kw, k)) << w.file << ": " << k;
    }
    // BSData's own keywords are kept (the corrections add, they replace nothing here).
    EXPECT_TRUE(has_keyword(keywords_of("data/units/chaos_chaos_space_marines/traitor_enforcer.json", "keywords"), "Damned"));
    EXPECT_TRUE(has_keyword(keywords_of("data/units/imperium_ultramarines/kaius_konorius.json", "faction_keywords"),
                            "Ultramarines"));
    // The loadable ones load with them.
    EXPECT_TRUE(has_keyword(sheet("data/units/chaos_chaos_space_marines/traitor_enforcer.json").keywords, "Chaos"));
    EXPECT_TRUE(has_keyword(sheet("data/units/imperium_blood_angels/chief_librarian_mephiston.json").keywords, "Imperium"));
}

TEST(D163_Corrections, EmperorsChildrenOffersTheTitansAsTitanicusTraitoris) {
    const Catalogue& ec = catalogue_of("chaos_emperors_children");
    for (const char* file : {"data/units/library_titans/reaver_titan.json",
                             "data/units/library_titans/warbringer_nemesis_titan.json",
                             "data/units/library_titans/warhound_titan.json",
                             "data/units/library_titans/warlord_titan.json"}) {
        SCOPED_TRACE(file);
        const Datasheet titan = sheet(file);
        ASSERT_NE(offered_at(ec, file), nullptr);
        const std::vector<std::string> faction = offered_faction_keywords(ec, file, titan);
        EXPECT_TRUE(has_keyword(faction, "Titanicus Traitoris"));
        EXPECT_FALSE(has_keyword(faction, "Adeptus Titanicus"));
        const std::vector<std::string> all = offered_keywords(ec, file, titan);
        EXPECT_TRUE(has_keyword(all, "Chaos"));
        EXPECT_FALSE(has_keyword(all, "Imperium"));
        // As every other Chaos catalogue offers them.
        const std::vector<std::string> csm =
            offered_faction_keywords(catalogue_of("chaos_space_marines"), file, titan);
        EXPECT_EQ(faction, csm);
    }
}
