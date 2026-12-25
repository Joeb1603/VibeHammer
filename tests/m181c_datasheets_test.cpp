// M181c (D-200): batch 4.3's last datasheets. The forms the fetch tool reads in its third pass give list building to
// Space Marine datasheets (and their allies' and the Chaos Space Marines' ten of D-178's ruling 3) that had none; the
// engine reads one new list-building field, an allied unit's points in another catalogue's army (`"allied_points"`).

#include <gtest/gtest.h>

#include <algorithm>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/data/army_list.hpp"
#include "core/data/datasheet.hpp"
#include "core/data/load_error.hpp"
#include "core/serialization/json.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using wh40k::test::repo_root;
using Json = nlohmann::json;

namespace {

constexpr const char* kInquisitor = "imperium_agents_of_the_imperium/inquisitor.json";
constexpr const char* kAgents = "Imperium - Agents of the Imperium";

Datasheet sheet(const std::string& path) { return load_datasheet(repo_root() / "data/units" / path); }

ArmyUnit default_of(const std::string& path) {
    const auto u = default_unit(sheet(path), "data/units/" + path);
    EXPECT_TRUE(u.has_value()) << path;
    return u.value_or(ArmyUnit{});
}

bool has(const std::string& s, const std::string& part) { return s.find(part) != std::string::npos; }

std::string load_error(const Json& j) {
    try {
        (void)parse_datasheet(j);
    } catch (const DataError& e) {
        return e.what();
    }
    return "";
}

}  // namespace

TEST(D200_AlliedPoints, TheInquisitorCostsItsAlliedPointsInAnotherCataloguesArmy) {
    const Datasheet ds = sheet(kInquisitor);
    ASSERT_TRUE(ds.list_building.has_value());
    ASSERT_TRUE(ds.list_building->allied.has_value());
    EXPECT_EQ(ds.list_building->allied->catalogue, kAgents);
    const ArmyUnit u = default_of(kInquisitor);
    // Wahapedia's Inquisitor: 55 points, 65 as an Assigned Agent in another army.
    EXPECT_EQ(unit_points(ds, u, 0, kAgents), 55);
    EXPECT_EQ(unit_points(ds, u, 0, "Imperium - Space Marines"), 65);
    // The army's catalogue unknown: the more of the two.
    EXPECT_EQ(unit_points(ds, u, 0), 65);
}

TEST(D200_AlliedPoints, ADatasheetWithoutThemCostsTheSameInEveryArmy) {
    const std::string path = "imperium_space_marines/scout_squad.json";
    const Datasheet ds = sheet(path);
    ASSERT_TRUE(ds.list_building.has_value());
    EXPECT_FALSE(ds.list_building->allied.has_value());
    const ArmyUnit u = default_of(path);
    EXPECT_EQ(unit_points(ds, u, 0, kAgents), unit_points(ds, u, 0));
    EXPECT_EQ(unit_points(ds, u, 0, "Imperium - Space Marines"), unit_points(ds, u, 0));
}

TEST(D200_AlliedPoints, TheLoaderRefusesMalformedAlliedPoints) {
    const Json j = read_json_file(repo_root() / "data/units" / kInquisitor);
    ASSERT_EQ(load_error(j), "");
    Json no_catalogue = j;
    no_catalogue["list_building"]["allied_points"]["catalogue"] = "";
    EXPECT_TRUE(has(load_error(no_catalogue), "'allied_points' must name a catalogue")) << load_error(no_catalogue);
    Json extra = j;
    extra["list_building"]["allied_points"]["points"].push_back(Json{{"min_models", 2}, {"points", 70}});
    EXPECT_TRUE(has(load_error(extra), "one bracket per size bracket")) << load_error(extra);
    Json shifted = j;
    shifted["list_building"]["allied_points"]["points"][0]["min_models"] = 2;
    EXPECT_TRUE(has(load_error(shifted), "the size brackets' min_models")) << load_error(shifted);
    Json free = j;
    free["list_building"]["allied_points"]["points"][0]["points"] = 0;
    EXPECT_TRUE(has(load_error(free), "points 1..")) << load_error(free);
}

TEST(D200_ListBuilding, TheScoutSquadsBoltgunScoutsHaveNoMinimumOfTheirOwn) {
    const std::string path = "imperium_space_marines/scout_squad.json";
    const Datasheet ds = sheet(path);
    ASSERT_TRUE(ds.list_building.has_value());
    const auto it = std::find_if(ds.model_types.begin(), ds.model_types.end(),
                                 [](const ModelTypeSheet& mt) { return mt.name == "Scouts w/ Boltgun"; });
    ASSERT_NE(it, ds.model_types.end());
    EXPECT_EQ(it->min, 0);
    EXPECT_EQ(ds.min_models, 5);
    EXPECT_EQ(unit_problems(ds, default_of(path)), std::vector<std::string>{});
}

TEST(D200_ListBuilding, AStormShieldAtFivePointsIsASlotOfOneOption) {
    const std::string path = "imperium_space_wolves/thunderwolf_cavalry.json";
    const Datasheet ds = sheet(path);
    ASSERT_TRUE(ds.list_building.has_value());
    const ModelWargear* w = ds.list_building->find_wargear("Thunderwolf w/ boltgun and storm shield");
    ASSERT_NE(w, nullptr);
    const auto slot = std::find_if(w->slots.begin(), w->slots.end(),
                                   [](const WargearSlot& s) { return s.find_option("Storm shield") != nullptr; });
    ASSERT_NE(slot, w->slots.end());
    ASSERT_EQ(slot->options.size(), 1u);
    EXPECT_EQ(slot->options[0].points, 5);
    EXPECT_EQ(slot->options[0].wargear, std::vector<std::string>{"Storm shield"});
    // Every model of that type pays its shield: the default unit costs the bracket plus 5 a shield.
    ArmyUnit u = default_of(path);
    int shields = 0;
    for (const ArmyModelGroup& g : u.models) {
        if (g.type == "Thunderwolf w/ boltgun and storm shield") shields += g.count;
    }
    EXPECT_EQ(unit_points(ds, u, 0), 115 + 5 * shields);
    EXPECT_EQ(unit_problems(ds, u), std::vector<std::string>{});
}

TEST(D200_ListBuilding, EveryNewlyReadDatasheetsDefaultUnitIsLegal) {
    for (const char* path : {"imperium_space_marines/scout_squad.json", "imperium_space_wolves/venerable_dreadnought.json",
                             "imperium_agents_of_the_imperium/eversor_assassin.json", kInquisitor,
                             "imperium_agents_of_the_imperium/voidsmen_at_arms.json"}) {
        const Datasheet ds = sheet(path);
        ASSERT_TRUE(ds.list_building.has_value()) << path;
        EXPECT_EQ(unit_problems(ds, default_of(path)), std::vector<std::string>{}) << path;
    }
}
