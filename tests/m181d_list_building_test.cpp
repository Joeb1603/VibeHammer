// M181d (D-203): the fetch tool's fourth pass. The engine reads one new list-building field, a copy surcharge's
// `"keyword"`: the copies it counts are the units of every datasheet with that keyword (the four Soul Grinders), not
// the datasheet's own (CopyCounter, read by every points caller that counts earlier copies).

#include <gtest/gtest.h>

#include <algorithm>
#include <fstream>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/data/army_list.hpp"
#include "core/data/datasheet.hpp"
#include "core/data/load_error.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using wh40k::test::repo_root;
using Json = nlohmann::json;

namespace {

constexpr const char* kKhorne = "chaos_chaos_daemons_library/khorne_soul_grinder.json";
constexpr const char* kNurgle = "chaos_chaos_daemons_library/nurgle_soul_grinder.json";
constexpr const char* kSlaanesh = "chaos_chaos_daemons_library/slaanesh_soul_grinder.json";
constexpr const char* kRaiders = "chaos_chaos_space_marines/red_corsairs_raiders.json";

Datasheet sheet(const std::string& path) { return load_datasheet(repo_root() / "data/units" / path); }

ArmyUnit default_of(const std::string& path) {
    const auto u = default_unit(sheet(path), "data/units/" + path);
    EXPECT_TRUE(u.has_value()) << path;
    return u.value_or(ArmyUnit{});
}

std::string load_error(const Json& j) {
    try {
        (void)parse_datasheet(j);
    } catch (const DataError& e) {
        return e.what();
    }
    return "";
}

Json file_json(const std::string& path) {
    std::ifstream in(repo_root() / "data/units" / path);
    return Json::parse(in);
}

}  // namespace

TEST(D203_SharedSurcharge, TheSoulGrindersCountTheirSharedKeyword) {
    for (const char* path : {kKhorne, kNurgle, kSlaanesh}) {
        const Datasheet ds = sheet(path);
        ASSERT_TRUE(ds.list_building.has_value()) << path;
        ASSERT_TRUE(ds.list_building->surcharge.has_value()) << path;
        EXPECT_EQ(ds.list_building->surcharge->keyword, std::optional<std::string>("Soul Grinder")) << path;
        EXPECT_EQ(ds.list_building->surcharge->earlier_copies, 2) << path;
        EXPECT_EQ(ds.list_building->surcharge->points, 15) << path;
    }
}

TEST(D203_SharedSurcharge, TheThirdSoulGrinderOfAnyGodPaysFifteenMore) {
    // Wahapedia's Soul Grinder: 180 points, 195 from the third unit; BSData counts any of the four datasheets.
    ArmyList list;
    for (const char* path : {kKhorne, kNurgle, kSlaanesh, kKhorne}) list.units.push_back(default_of(path));
    const DatasheetResolver resolve = caching_datasheet_resolver(repo_root());
    EXPECT_EQ(army_points(list, resolve), 180 + 180 + 195 + 195);
    // Two of them: no surcharge, whichever gods.
    list.units.resize(2);
    EXPECT_EQ(army_points(list, resolve), 360);
}

TEST(D203_SharedSurcharge, CopyCounterCountsBySurchargeKeywordOrFile) {
    const Datasheet khorne = sheet(kKhorne);
    const Datasheet nurgle = sheet(kNurgle);
    const Datasheet raiders = sheet(kRaiders);
    CopyCounter c;
    c.add(&khorne, "k");
    c.add(&nurgle, "n");
    c.add(&raiders, "r");
    c.add(nullptr, "r");  // a datasheet that can't be resolved counts by its file
    EXPECT_EQ(c.earlier(&khorne, "k"), 2);   // the keyword's units
    EXPECT_EQ(c.earlier(&nurgle, "n"), 2);
    EXPECT_EQ(c.earlier(&raiders, "r"), 2);  // no keyword: its own file's units
    EXPECT_EQ(c.earlier(nullptr, "k"), 1);
    EXPECT_EQ(c.earlier(&raiders, "other"), 0);
}

TEST(D203_SharedSurcharge, ASurchargeKeywordMustBeOneOfTheDatasheetsKeywords) {
    Json j = file_json(kKhorne);
    EXPECT_EQ(load_error(j), "");
    j["list_building"]["copy_surcharge"]["keyword"] = "Not A Keyword";
    EXPECT_NE(load_error(j).find("'copy_surcharge' counts the keyword 'Not A Keyword'"), std::string::npos);
    j["list_building"]["copy_surcharge"]["keyword"] = 7;
    EXPECT_NE(load_error(j), "");
}

TEST(D203_WeightedGroupMaximum, TheRedCorsairsRaidersCountTheirMeltagunsAndPowerFists) {
    const Datasheet ds = sheet(kRaiders);
    ASSERT_TRUE(ds.list_building.has_value());
    const auto& limits = ds.list_building->unit_limits;
    const auto it = std::find_if(limits.begin(), limits.end(), [](const WargearLimit& l) {
        return l.counts == LimitCounts::Weapons && l.names == std::vector<std::string>{"Meltagun", "Power fist"};
    });
    ASSERT_NE(it, limits.end());
    EXPECT_EQ(it->max, 4);
    // BSData's "Raiders with alternate weapons", up to 4, less one per Raider with a power fist and meltagun: two of
    // those and one with a meltagun are five.
    const ArmyUnit base = default_of(kRaiders);
    const auto with = [&](int both, int melta) {
        ArmyUnit u;
        u.unit_file = base.unit_file;
        u.models = {{"Red Corsairs Raider Champion", 1, {"Boltgun", "Reaver's blade", "Bolt pistol"}},
                    {"Red Corsairs Raider", 9 - both - melta, {"Boltgun", "Bolt pistol", "Reaver's blade"}}};
        if (melta > 0) u.models.push_back({"Red Corsairs Raider w/ meltagun", melta, {"Meltagun", "Bolt pistol", "Reaver's blade"}});
        if (both > 0) {
            u.models.push_back({"Red Corsairs Raider w/ power fist and meltagun", both, {"Meltagun", "Bolt pistol", "Power fist"}});
        }
        return u;
    };
    EXPECT_TRUE(unit_problems(ds, with(2, 0)).empty());
    EXPECT_FALSE(unit_problems(ds, with(2, 1)).empty());
}
