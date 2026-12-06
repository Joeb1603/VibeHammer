// M135 (D-137): every datasheet of every catalogue in data/bsdata/, converted by tools/fetch_bsdata.py --all into
// data/units/<catalogue>/, listed per catalogue in data/catalogues/, and the coverage report
// (docs/dev/coverage/datasheets.md and .json). D137_Datasheets checks every file against the report's verdicts and the
// alias table of the eleven datasheets of M134 (their old flat paths still load).
#include <gtest/gtest.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <map>
#include <random>
#include <set>
#include <string>

#include <nlohmann/json.hpp>

#include "core/data/army_list.hpp"
#include "core/data/datasheet.hpp"
#include "core/data/datasheet_check.hpp"
#include "core/data/load_error.hpp"
#include "core/data/scenario_loader.hpp"
#include "core/data/unit_files.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using wh40k::test::repo_root;
namespace fs = std::filesystem;
using Json = nlohmann::json;

namespace {

const Json& report() {
    static const Json r = read_json_file(repo_root() / "docs/dev/coverage/datasheets.json");
    return r;
}

std::string repo_path(const fs::path& p) { return fs::relative(p, repo_root()).generic_string(); }

std::set<std::string> unit_files_on_disk() {
    std::set<std::string> out;
    for (const auto& e : fs::recursive_directory_iterator(repo_root() / "data/units")) {
        if (e.is_regular_file() && e.path().extension() == ".json") out.insert(repo_path(e.path()));
    }
    return out;
}

// A scratch folder of its own per test process (ctest runs them side by side): test support, not game logic.
fs::path scratch_root() {
    std::random_device rd;
    const fs::path dir = fs::temp_directory_path() / ("vibehammer_d137_" + std::to_string(rd()) + std::to_string(rd()));
    fs::create_directories(dir / "data/units/x");
    return dir;
}

void write(const fs::path& path, const Json& j) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out << j.dump(2);
}

// Rewrites every "unit_file" (and a faction's "unit_files") of a JSON document to its old flat path.
void to_old_paths(Json& j) {
    if (j.is_object()) {
        for (auto& [key, value] : j.items()) {
            if (key == "unit_file" && value.is_string()) {
                for (const LegacyUnitFile& l : legacy_unit_files()) {
                    if (value.get<std::string>() == l.path) value = std::string(l.old_path);
                }
            } else {
                to_old_paths(value);
            }
        }
    } else if (j.is_array()) {
        for (Json& v : j) to_old_paths(v);
    }
}

}  // namespace

// ---- the report against the files ----

TEST(D137_Datasheets, EveryFileLoadsOrFailsExactlyAsTheReportSays) {
    std::size_t checked = 0;
    std::set<std::string> in_report;
    for (const Json& s : report().at("datasheets")) {
        if (s.contains("error")) {
            EXPECT_TRUE(s.at("path").is_null()) << s.at("name");  // not converted: no file
            continue;
        }
        const std::string path = s.at("path").get<std::string>();
        in_report.insert(path);
        EXPECT_EQ(datasheet_check_json(check_datasheet_file(repo_root(), path)), s.at("engine")) << path;
        ++checked;
    }
    // Every file under data/units/ is in the report, and nothing else is.
    EXPECT_EQ(unit_files_on_disk(), in_report);
    const Json& t = report().at("totals");
    EXPECT_EQ(checked, t.at("converted").get<std::size_t>());
    EXPECT_GT(checked, 1000u);  // every faction's datasheets (D-137: 1,087 at the pin)
}

TEST(D137_Datasheets, TheTotalsAddUp) {
    const Json& t = report().at("totals");
    std::size_t loads = 0, list_building = 0, failed = 0;
    for (const Json& s : report().at("datasheets")) {
        if (s.contains("error")) {
            ++failed;
            continue;
        }
        loads += s.at("engine").at("loads").get<bool>() ? 1 : 0;
        list_building += s.at("engine").value("list_building", false) ? 1 : 0;
    }
    EXPECT_EQ(t.at("datasheets").get<std::size_t>(), report().at("datasheets").size());
    EXPECT_EQ(t.at("loads").get<std::size_t>(), loads);
    EXPECT_EQ(t.at("list_building").get<std::size_t>(), list_building);
    EXPECT_EQ(t.at("not_converted").get<std::size_t>(), failed);
    for (const Json& row : report().at("catalogues")) {
        const auto n = [&row](const char* k) { return row.at(k).get<std::size_t>(); };
        EXPECT_EQ(n("offered"), n("own") + n("imported")) << row.at("catalogue");
        EXPECT_EQ(n("offered"), n("converted") + n("not_converted")) << row.at("catalogue");
        EXPECT_LE(n("loads"), n("converted")) << row.at("catalogue");
    }
}

TEST(D137_Datasheets, EveryCatalogueIsInTheReportAndListsItsDatasheetsByPath) {
    std::set<std::string> rows;
    for (const Json& row : report().at("catalogues")) rows.insert(row.at("catalogue").get<std::string>());
    std::size_t catalogues = 0;
    for (const auto& e : fs::directory_iterator(repo_root() / "data/catalogues")) {
        const Json c = read_json_file(e.path());
        ++catalogues;
        EXPECT_EQ(c.at("kind"), "vibehammer-catalogue");
        const std::string file = c.at("source").at("catalogue").get<std::string>();
        EXPECT_TRUE(fs::exists(repo_root() / "data/bsdata/catalogues" / file)) << file;
        EXPECT_EQ(rows.count(file.substr(0, file.size() - 5)), 1u) << file;
        for (const Json& d : c.at("datasheets")) {
            if (d.contains("path")) EXPECT_TRUE(fs::exists(repo_root() / d.at("path").get<std::string>())) << d;
            EXPECT_EQ(d.contains("path") + d.contains("excluded") + d.contains("error"), 1) << d;
        }
    }
    // D-137: 36 faction catalogues and 9 libraries (the game system offers no faction's datasheet).
    EXPECT_EQ(catalogues, 45u);
    EXPECT_EQ(rows.size(), 45u);
}

TEST(D137_Datasheets, EveryFileRecordsThePin) {
    const std::string pin = read_json_file(repo_root() / "data/bsdata/source.json").at("commit").get<std::string>();
    EXPECT_EQ(report().at("commit"), pin);
    for (const std::string& f : unit_files_on_disk()) {
        const Json j = read_json_file(repo_root() / f);
        EXPECT_EQ(j.at("source").at("commit"), pin) << f;
        // The folder is the catalogue that defines the datasheet.
        const std::string cat = j.at("source").at("catalogue").get<std::string>();
        EXPECT_TRUE(fs::exists(repo_root() / "data/bsdata/catalogues" / cat)) << f;
    }
}

// ---- the sweep tests' claims: on the eleven, and as the report's columns over every datasheet ----

TEST(D137_Datasheets, TheElevenMeetTheSweepClaimsInTheReport) {
    std::map<std::string, const Json*> by_path;
    for (const Json& s : report().at("datasheets")) {
        if (s.at("path").is_string()) by_path[s.at("path").get<std::string>()] = &s;
    }
    for (const LegacyUnitFile& l : legacy_unit_files()) {
        const auto it = by_path.find(std::string(l.path));
        ASSERT_NE(it, by_path.end()) << l.path;
        const Json& e = it->second->at("engine");
        EXPECT_TRUE(e.at("loads").get<bool>()) << l.path;
        // D-079: the ten roster datasheets have list data; Intercessor Squad (the V1 unit, in no faction) has none.
        const bool v1 = l.path.find("intercessor_squad") != std::string_view::npos;
        EXPECT_EQ(e.at("list_building").get<bool>(), !v1) << l.path;
        EXPECT_FALSE(e.contains("refused_profiles")) << l.path;     // D-071, D-102
        EXPECT_FALSE(e.contains("unreadable_abilities")) << l.path; // D-105
        EXPECT_FALSE(e.contains("flags")) << l.path;                // D-115, D-116, D-117
    }
    // Over every datasheet the claims don't hold, which is why they are columns (the report counts them).
    std::size_t flagged = 0;
    for (const auto& [path, s] : by_path) flagged += s->at("engine").contains("flags") ? 1 : 0;
    EXPECT_GT(flagged, 0u);
}

// ---- the check ----

TEST(D137_Datasheets, TheCheckReportsALoadFailureAndTheFlagsOfTheFile) {
    const fs::path root = scratch_root();
    Json j = read_json_file(repo_root() / wh40k::test::shipped_unit_file("havocs"));
    j["keywords"].push_back("Aircraft");
    j["abilities"].push_back(Json{{"name", "Hover"}, {"text", "t"}, {"core", true}});
    j["abilities"].push_back(Json{{"name", "Deadly Demise"}, {"text", "t"}, {"core", true}});  // no X: unreadable
    j["model_types"][0]["base"] = nullptr;
    write(root / "data/units/x/broken.json", j);
    const DatasheetCheck c = check_datasheet_file(root, "data/units/x/broken.json");
    EXPECT_FALSE(c.loads);
    EXPECT_NE(c.problem.find("D-070: base is null"), std::string::npos) << c.problem;
    EXPECT_EQ(c.flags, (std::vector<std::string>{"AIRCRAFT", "Hover"}));
    EXPECT_EQ(c.unreadable_abilities, std::vector<std::string>{"Deadly Demise"});
    const Json out = datasheet_check_json(c);
    EXPECT_FALSE(out.contains("list_building"));
    EXPECT_TRUE(out.contains("problem"));
    fs::remove_all(root);
}

TEST(D137_Datasheets, TheCheckListsRefusedProfiles) {
    const fs::path root = scratch_root();
    Json j = read_json_file(repo_root() / wh40k::test::shipped_unit_file("havocs"));
    j["weapons"]["Flamer"]["profiles"][0]["abilities"].push_back("Conversion");  // D-071: unknown to the engine
    write(root / "data/units/x/havocs.json", j);
    const DatasheetCheck c = check_datasheet_file(root, "data/units/x/havocs.json");
    ASSERT_TRUE(c.loads) << c.problem;
    ASSERT_EQ(c.refused_profiles.size(), 1u);
    EXPECT_EQ(c.refused_profiles[0].weapon, "Flamer");
    EXPECT_EQ(c.refused_profiles[0].reason.rfind("D-071: ", 0), 0u) << c.refused_profiles[0].reason;
    EXPECT_TRUE(datasheet_check_json(c).at("list_building").get<bool>());
    fs::remove_all(root);
}

TEST(D137_Datasheets, AMissingFileNamesItsRepoPathOnly) {
    const DatasheetCheck c = check_datasheet_file(repo_root(), "data/units/x/none.json");
    EXPECT_FALSE(c.loads);
    EXPECT_NE(c.problem.find("'data/units/x/none.json'"), std::string::npos) << c.problem;
    EXPECT_EQ(c.problem.find(repo_root().string()), std::string::npos) << c.problem;
}

// ---- the eleven moved, and their old paths ----

TEST(D137_Datasheets, TheElevenLiveInTheirCataloguesFolders) {
    ASSERT_EQ(legacy_unit_files().size(), 11u);
    for (const LegacyUnitFile& l : legacy_unit_files()) {
        EXPECT_TRUE(fs::exists(repo_root() / l.path)) << l.path;
        EXPECT_FALSE(fs::exists(repo_root() / l.old_path)) << l.old_path;
        EXPECT_EQ(canonical_unit_file(l.old_path), l.path);
        EXPECT_EQ(canonical_unit_file(l.path), l.path);
    }
    EXPECT_EQ(canonical_unit_file("data/units/necrons/warriors.json"), "data/units/necrons/warriors.json");
    EXPECT_EQ(canonical_unit_file("tests/data/units/m111_stand_in_transport.json"),
              "tests/data/units/m111_stand_in_transport.json");
}

TEST(D137_Datasheets, ASavedListWithAnOldFlatPathStillLoads) {
    const std::vector<Faction> factions = load_factions(repo_root());
    const Faction* csm = find_faction(factions, "chaos_space_marines");
    ASSERT_NE(csm, nullptr);
    const ArmyList stock = load_army(repo_root() / csm->default_army);
    Json old = Json(stock);
    to_old_paths(old);
    ASSERT_NE(old.dump().find("\"data/units/legionaries.json\""), std::string::npos);
    const ArmyList read = old.get<ArmyList>();
    EXPECT_EQ(read, stock);  // each old path reads as its folder's
    EXPECT_TRUE(army_problems(read, *csm, caching_datasheet_resolver(repo_root())).empty());
}

TEST(D137_Datasheets, AScenarioWithOldFlatPathsBuildsTheSameGame) {
    Json scenario = read_json_file(repo_root() / "data/scenarios/v1_skirmish.json");
    const GameState now = load_scenario(repo_root() / "data/scenarios/v1_skirmish.json", repo_root());
    to_old_paths(scenario);
    ASSERT_NE(scenario.dump().find("\"data/units/termagants.json\""), std::string::npos);
    const GameState old = build_game_state(
        scenario, [](const std::string& f) { return load_datasheet(repo_root() / canonical_unit_file(f)); },
        [](const std::string& f) { return read_json_file(repo_root() / f); });
    EXPECT_EQ(old, now);
    // The plain resolver of a caller that never heard of the move reads it too (the loader canonicalises first).
    const GameState plain = build_game_state(
        scenario, [](const std::string& f) { return load_datasheet(repo_root() / f); },
        [](const std::string& f) { return read_json_file(repo_root() / f); });
    EXPECT_EQ(plain, now);
}

TEST(D137_Datasheets, AFactionListWithOldFlatPathsReadsTheNewOnes) {
    Json j = read_json_file(repo_root() / "data/factions.json");
    Json& first = j.at("factions").at(0);
    Json files = first.at("unit_files");
    for (Json& f : files) {
        for (const LegacyUnitFile& l : legacy_unit_files()) {
            if (f.get<std::string>() == l.path) f = std::string(l.old_path);
        }
    }
    first["unit_files"] = files;
    const Faction read = first.get<Faction>();
    for (const std::string& f : read.unit_files) EXPECT_TRUE(fs::exists(repo_root() / f)) << f;
}
