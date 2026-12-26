// M172 (D-179): batch 4.3's datasheets. The Space Marines datasheets that didn't load (hull footprints, the Captain on
// Bike's and Kaius Konorius' bases, the Hunting Wolves' profile on its link), the list-building forms the engine reads
// (an option that gives non-weapon wargear, a unit limit over several model types), D-178's data rows (the stale Templar
// Vows and Attached Unit links dropped, Lemartes' Feel No Pain 6+) and case X8: a datasheet's own ability whose name only
// begins with a core ability's ("Leader of Astartes") is the datasheet's own.

#include <gtest/gtest.h>

#include <algorithm>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/data/army_list.hpp"
#include "core/data/datasheet.hpp"
#include "core/data/load_error.hpp"
#include "core/data/scenario_loader.hpp"
#include "core/model/unit_ability.hpp"
#include "core/serialization/json.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using wh40k::test::repo_root;
using Json = nlohmann::json;
namespace ua = unit_ability;

namespace {

Datasheet sheet(const std::string& path) { return load_datasheet(repo_root() / "data/units" / path); }

const AbilityText* find_ability(const Datasheet& ds, const std::string& name) {
    const auto it = std::find_if(ds.abilities.begin(), ds.abilities.end(),
                                 [&](const AbilityText& a) { return a.name == name; });
    return it == ds.abilities.end() ? nullptr : &*it;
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

constexpr const char* kTalonstrike = "imperium_space_marines/talonstrike_kill_team.json";

ArmyUnit talonstrike(int assault, int plasma_ex, int bolt_pistol, int plasma_pistol) {
    const std::string file = std::string("data/units/") + kTalonstrike;
    ArmyUnit u = *default_unit(sheet(kTalonstrike), file);
    u.models.erase(std::remove_if(u.models.begin(), u.models.end(),
                                  [](const ArmyModelGroup& g) { return g.type != "Kill Team Sergeant w/ Jump Pack"; }),
                   u.models.end());
    const auto add = [&](const char* type, std::vector<std::string> weapons, int n) {
        if (n > 0) u.models.push_back(ArmyModelGroup{type, n, std::move(weapons)});
    };
    add("Heavy Intercessor w/ assault bolter", {"Assault bolters", "Ceramite Fists"}, assault);
    add("Heavy Intercessor w/ plasma exterminators", {"Plasma exterminators", "Ceramite Fists"}, plasma_ex);
    add("Intercessor w/ heavy bolt pistol and Jump Pack", {"Chainsword", "Heavy Bolt Pistol"}, bolt_pistol);
    add("Intercessor w/ plasma pistol and Jump Pack", {"Chainsword", "Plasma pistol"}, plasma_pistol);
    return u;
}

}  // namespace

// ==== X8: Leader of Astartes and the other abilities whose names begin with a core ability's ====

TEST(D179_OwnAbilities, ANameThatOnlyBeginsWithACoreAbilitysIsTheDatasheetsOwn) {
    for (const char* own : {"Leader of Astartes", "Support Artillery", "Support Weapon", "Support Shokka",
                            "Support System", "Stealth Drones", "Deep Strike Assault", "Lone Operative Protocols"}) {
        EXPECT_EQ(parse_unit_ability(own), std::nullopt) << own;
    }
    // A core ability's X, extra words after an ability that takes an X, or a bracket stay unreadable (D-105).
    EXPECT_TRUE(std::holds_alternative<ua::Unknown>(*parse_unit_ability("Stealth (Aura)")));
    EXPECT_TRUE(std::holds_alternative<ua::Unknown>(*parse_unit_ability("Leader 2")));
    EXPECT_TRUE(std::holds_alternative<ua::Unknown>(*parse_unit_ability("Deadly Demise Grenade")));
    EXPECT_TRUE(std::holds_alternative<ua::Unknown>(*parse_unit_ability("Scouts Forward")));
    EXPECT_EQ(parse_unit_ability("Leader"), std::optional<UnitAbility>(ua::Leader{}));
}

TEST(D179_OwnAbilities, RobouteGuillimanIsNoLongerRefused) {
    const Datasheet ds = sheet("imperium_ultramarines/roboute_guilliman.json");
    const AbilityText* a = find_ability(ds, "Leader of Astartes");
    ASSERT_NE(a, nullptr);
    EXPECT_EQ(a->ability, std::nullopt);
    EXPECT_EQ(refused_ability_problem(ds.abilities, ds.name), std::nullopt);
}

// ==== X7: the datasheets that didn't load ====

TEST(D179_Datasheets, TheHullsAndBasesLoad) {
    struct Case {
        const char* path;
        const char* model;
        BaseShape shape;
        float width_mm;
        float length_mm;
    };
    for (const Case& c : {Case{"imperium_space_marines/land_raider.json", "Land Raider", BaseShape::Oval, 152, 165},
                          Case{"imperium_space_marines/land_raider_crusader.json", "Land Raider Crusader",
                               BaseShape::Oval, 152, 165},
                          Case{"imperium_space_marines/land_raider_redeemer.json", "Land Raider Redeemer",
                               BaseShape::Oval, 152, 165},
                          Case{"imperium_blood_angels/baal_predator.json", "Baal Predator", BaseShape::Oval, 97, 116},
                          Case{"imperium_space_marines/astraeus.json", "Astraeus", BaseShape::Oval, 203, 292},
                          Case{"imperium_space_marines/thunderhawk_gunship.json", "Thunderhawk Gunship",
                               BaseShape::Oval, 440, 480},
                          Case{"imperium_space_marines/captain_on_bike.json", "Captain on Bike", BaseShape::Oval, 52,
                               90},
                          Case{"imperium_ultramarines/kaius_konorius.json", "Kaius Konorius", BaseShape::Round, 40, 0}}) {
        SCOPED_TRACE(c.path);
        const Datasheet ds = sheet(c.path);
        const ModelTypeSheet* mt = ds.find_model_type(c.model);
        ASSERT_NE(mt, nullptr);
        EXPECT_EQ(mt->base.shape, c.shape);
        EXPECT_FLOAT_EQ(mt->base.diameter_mm, c.width_mm);
        if (c.shape == BaseShape::Oval) EXPECT_FLOAT_EQ(mt->base.length_mm, c.length_mm);
    }
}

TEST(D179_Datasheets, TheHuntingWolvesTakeTheProfileOnTheirLink) {
    const Datasheet ds = sheet("imperium_space_wolves/wolf_guard_headtakers.json");
    const ModelTypeSheet* wolves = ds.find_model_type("Hunting Wolves");
    ASSERT_NE(wolves, nullptr);
    EXPECT_EQ(wolves->characteristics.toughness, 4);
    EXPECT_EQ(wolves->characteristics.wounds, 1);
    EXPECT_EQ(wolves->base.shape, BaseShape::Oval);
}

TEST(D179_Datasheets, TheInvaderAtvsWaitForAFootprintAndTheDropPodHasOne) {
    // M181d (D-203 section 6): the Drop Pod's footprint is sourced; the Invader ATVs' is still a data absence.
    const Json report = read_json_file(repo_root() / "docs/dev/coverage/datasheets.json");
    for (const char* path : {"data/units/imperium_space_marines/drop_pod.json",
                             "data/units/imperium_space_marines/invader_atvs.json"}) {
        const auto it = std::find_if(report.at("datasheets").begin(), report.at("datasheets").end(),
                                     [&](const Json& s) { return s.at("path") == path; });
        ASSERT_NE(it, report.at("datasheets").end()) << path;
        const bool pod = std::string(path).find("drop_pod") != std::string::npos;
        EXPECT_EQ(it->at("engine").at("loads").get<bool>(), pod) << path;
        EXPECT_EQ(it->contains("absence"), !pod) << path;
    }
}

// ==== X5 and X6: the corrections over BSData ====

TEST(D179_Corrections, NoDatasheetHasTheStaleTemplarVowsArmyRule) {
    for (const char* path : {"imperium_space_marines/intercessor_squad.json", "imperium_space_marines/captain.json",
                             "imperium_space_marines/land_raider.json", "imperium_black_templars/crusader_squad.json"}) {
        EXPECT_EQ(find_ability(sheet(path), "Templar Vows"), nullptr) << path;
    }
    EXPECT_EQ(find_ability(sheet("imperium_black_templars/crusader_squad.json"), "Attached Unit"), nullptr);
}

TEST(D179_Corrections, LemartesHasFeelNoPainSixPlus) {
    const Datasheet lemartes = sheet("imperium_blood_angels/lemartes.json");
    const AbilityText* fnp = find_ability(lemartes, "Feel No Pain 6+");
    ASSERT_NE(fnp, nullptr);
    EXPECT_EQ(fnp->ability, std::optional<UnitAbility>(ua::FeelNoPain{6}));
}

// ==== The list-building forms ====

TEST(D179_ListBuilding, AnOptionGivesNonWeaponWargear) {
    const Datasheet ds = sheet("imperium_space_wolves/wolf_guard_battle_leader.json");
    ASSERT_TRUE(ds.list_building.has_value());
    const ModelWargear* w = ds.list_building->find_wargear("Wolf Guard Battle Leader");
    ASSERT_NE(w, nullptr);
    const auto slot = std::find_if(w->slots.begin(), w->slots.end(),
                                   [](const WargearSlot& s) { return s.find_option("Storm Shield") != nullptr; });
    ASSERT_NE(slot, w->slots.end());
    const WargearOption* shield = slot->find_option("Storm Shield");
    EXPECT_TRUE(shield->weapons.empty());
    EXPECT_EQ(shield->wargear, std::vector<std::string>{"Storm Shield"});
    EXPECT_EQ(slot->default_option, std::optional<std::string>("Storm Shield"));
    // Its default unit carries the shield: no weapon of that slot, and no problem.
    const auto u = default_unit(ds, "data/units/imperium_space_wolves/wolf_guard_battle_leader.json");
    ASSERT_TRUE(u.has_value());
    EXPECT_EQ(unit_problems(ds, *u), std::vector<std::string>{});
}

TEST(D179_ListBuilding, TheLoaderRefusesMalformedWargear) {
    Json j = read_json_file(repo_root() / "data/units/imperium_space_wolves/wolf_guard_battle_leader.json");
    Json& slots = j.at("list_building").at("wargear").at(0).at("slots");
    const auto shield_slot = std::find_if(slots.begin(), slots.end(), [](const Json& s) {
        return std::any_of(s.at("options").begin(), s.at("options").end(),
                           [](const Json& o) { return o.at("name") == "Storm Shield"; });
    });
    ASSERT_NE(shield_slot, slots.end());
    Json empty = j;
    for (Json& s : empty.at("list_building").at("wargear").at(0).at("slots")) {
        for (Json& o : s.at("options")) {
            if (o.at("name") == "Storm Shield") o["wargear"] = Json::array();
        }
    }
    EXPECT_TRUE(has(load_error(empty), "has an empty 'wargear' list")) << load_error(empty);
    // Two options of a slot with the same weapons, one giving wargear: a loadout couldn't tell them apart.
    Json twin = j;
    for (Json& s : twin.at("list_building").at("wargear").at(0).at("slots")) {
        if (std::none_of(s.at("options").begin(), s.at("options").end(),
                         [](const Json& o) { return o.at("name") == "Storm Shield"; })) {
            continue;
        }
        s.at("options").push_back(Json{{"name", "Banner"}, {"weapons", Json::array()}, {"wargear", {"Banner"}}});
    }
    EXPECT_TRUE(has(load_error(twin), "give the same weapons")) << load_error(twin);
    // Across the slots too: another slot's option that gives no weapon would fit the same loadout as the shield.
    Json across = j;
    Json& across_slots = across.at("list_building").at("wargear").at(0).at("slots");
    const auto other_slot = std::find_if(across_slots.begin(), across_slots.end(), [](const Json& s) {
        return std::none_of(s.at("options").begin(), s.at("options").end(),
                            [](const Json& o) { return o.at("name") == "Storm Shield"; });
    });
    ASSERT_NE(other_slot, across_slots.end());
    other_slot->at("options").push_back(Json{{"name", "None"}, {"weapons", Json::array()}});
    EXPECT_TRUE(has(load_error(across), "give the same weapons")) << load_error(across);
}

TEST(D179_ListBuilding, AUnitLimitCountsTheModelsOfSeveralModelTypes) {
    const Datasheet ds = sheet(kTalonstrike);
    ASSERT_TRUE(ds.list_building.has_value());
    const auto limit = std::find_if(ds.list_building->unit_limits.begin(), ds.list_building->unit_limits.end(),
                                    [](const WargearLimit& l) { return l.names.size() == 2 && l.max == 4; });
    ASSERT_NE(limit, ds.list_building->unit_limits.end());
    EXPECT_EQ(limit->counts, LimitCounts::ModelType);
    // 4 Heavy Intercessors of the two types together and 5 Intercessors: legal.
    EXPECT_EQ(unit_problems(ds, talonstrike(2, 2, 3, 2)), std::vector<std::string>{});
    // 5 Heavy Intercessors together (each type within its own 0-4): refused by the unit limit.
    const std::vector<std::string> p = unit_problems(ds, talonstrike(3, 2, 3, 1));
    ASSERT_FALSE(p.empty());
    EXPECT_TRUE(std::any_of(p.begin(), p.end(), [](const std::string& s) {
        return has(s, "at most 4 'Heavy Intercessor w/ assault bolter' and 'Heavy Intercessor w/ plasma exterminators'"
                      " models in all");
    })) << p.front();
}

TEST(D179_ListBuilding, TheLoaderRefusesAModelTypesLimitOfOneName) {
    Json j = read_json_file(repo_root() / "data/units" / kTalonstrike);
    j.at("list_building").at("unit_limits").at(0).at("model_types") = Json::array({"Kill Team Sergeant w/ Jump Pack"});
    EXPECT_TRUE(has(load_error(j), "two or more model types")) << load_error(j);
    Json both = read_json_file(repo_root() / "data/units" / kTalonstrike);
    both.at("list_building").at("unit_limits").at(0)["model_type"] = "Kill Team Sergeant w/ Jump Pack";
    EXPECT_TRUE(has(load_error(both), "exactly one of")) << load_error(both);
}
