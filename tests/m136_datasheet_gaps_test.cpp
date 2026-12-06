// M136 (D-138): the fetch tool's datasheet gaps, as far as the engine sees them: a Hunter profile (app 04.01.03, "Hunter
// profiles can only target units with the specified keywords"), read from the datasheet's "hunter" list, and an
// optional wargear slot's "None" option (02.07). The engine tests use the V1 scenario with a stand-in Hunter list on
// the Fleshborer and the Knives; the generated datasheets are checked at the end.

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <string>
#include <vector>

#include "core/data/datasheet.hpp"
#include "core/data/load_error.hpp"
#include "core/engine/engine.hpp"
#include "core/rules/attacks.hpp"
#include "core/rules/fight.hpp"
#include "core/rules/shooting.hpp"
#include "core/serialization/json.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using wh40k::test::after_successful_charge;
using wh40k::test::repo_root;
using wh40k::test::shoot_step_state;
using Json = nlohmann::json;

namespace {

constexpr std::size_t kMarines = 0;
constexpr std::size_t kGants = 1;
constexpr std::size_t kKnives = 2;
constexpr std::size_t kFleshborer = 0;

// Side B's Shoot step on the V1 scenario, every Fleshborer a Hunter profile against `keywords`.
GameState hunter_fleshborers(const std::vector<std::string>& keywords) {
    GameState gs = shoot_step_state(Side::B);
    for (Model& m : gs.units[kGants].models) m.weapons[kFleshborer].profiles[0].hunter = keywords;
    return gs;
}

action::Shoot one_fleshborer(const GameState& gs) {
    return action::Shoot{gs.units[kGants].id,
                         ShootingType::Normal,
                         {ShotDeclaration{gs.units[kGants].models[0].id, kFleshborer, 0, gs.units[kMarines].id}}};
}

bool cites(const std::vector<std::string>& reasons, const std::string& rule) {
    return std::any_of(reasons.begin(), reasons.end(),
                       [&](const std::string& r) { return r.find(rule) != std::string::npos; });
}

}  // namespace

TEST(R04_01_03_Hunter, AShootingHunterProfileCanOnlyTargetTheListedKeywords) {
    // The Intercessors are INFANTRY, not VEHICLE or MONSTER: no Fleshborer shot is offered, and one is refused.
    const GameState gs = hunter_fleshborers({"VEHICLE", "MONSTER"});
    for (const ShotDeclaration& d : shot_options(gs, gs.units[kGants], ShootingType::Normal)) {
        EXPECT_NE(d.weapon_index, kFleshborer);
    }
    const ValidationResult r = validate_action(gs, Side::B, one_fleshborer(gs));
    ASSERT_FALSE(r.ok());
    EXPECT_TRUE(cites(r.reasons, "04.01.03")) << r.reasons.front();
    EXPECT_NE(r.reasons.front().find("VEHICLE or MONSTER"), std::string::npos) << r.reasons.front();
}

TEST(R04_01_03_Hunter, AHunterProfileCanTargetAUnitWithAnyListedKeyword) {
    const GameState gs = hunter_fleshborers({"VEHICLE", "INFANTRY"});
    EXPECT_TRUE(validate_action(gs, Side::B, one_fleshborer(gs)).ok());
    const auto options = shot_options(gs, gs.units[kGants], ShootingType::Normal);
    EXPECT_TRUE(std::any_of(options.begin(), options.end(),
                            [](const ShotDeclaration& d) { return d.weapon_index == kFleshborer; }));
}

TEST(R04_01_03_Hunter, AProfileWithoutAHunterListTargetsAnyUnit) {
    const GameState gs = hunter_fleshborers({});
    EXPECT_TRUE(validate_action(gs, Side::B, one_fleshborer(gs)).ok());
    EXPECT_FALSE(hunter_problem(gs.units[kGants].models[0].weapons[kFleshborer].profiles[0], gs.units[kMarines]));
}

TEST(R04_01_03_Hunter, AMeleeHunterProfileCanOnlyTargetTheListedKeywords) {
    // The Termagants are not MONSTER: the Knives are not offered, and a declaration with them is refused.
    GameState gs = after_successful_charge();
    for (Model& m : gs.units[kMarines].models) m.weapons[kKnives].profiles[0].hunter = {"MONSTER"};
    for (const MeleeDeclaration& d : melee_options(gs, gs.units[kMarines])) EXPECT_NE(d.weapon_index, kKnives);
    const Model& first = gs.units[kMarines].models[0];
    const MeleeDeclaration knives{first.id, kKnives, 0, {MeleeTarget{gs.units[kGants].id, 1}}};
    const auto reasons = melee_problems(gs, gs.units[kMarines], std::vector<MeleeDeclaration>{knives});
    EXPECT_TRUE(cites(reasons, "04.01.03"));
    // Listing INFANTRY lets them fight the Termagants again.
    for (Model& m : gs.units[kMarines].models) m.weapons[kKnives].profiles[0].hunter = {"MONSTER", "INFANTRY"};
    const auto options = melee_options(gs, gs.units[kMarines]);
    EXPECT_TRUE(std::any_of(options.begin(), options.end(),
                            [](const MeleeDeclaration& d) { return d.weapon_index == kKnives; }));
}

TEST(D138_Hunter, TheHunterListRoundTripsAndIsOmittedWhenEmpty) {
    WeaponProfile p;
    p.name = "Smash Hammer - Hunter";
    EXPECT_FALSE(Json(p).contains("hunter"));
    p.hunter = {"MONSTER", "VEHICLE"};
    const Json j = p;
    ASSERT_TRUE(j.contains("hunter"));
    EXPECT_EQ(j.get<WeaponProfile>(), p);
    GameState gs = hunter_fleshborers({"VEHICLE"});
    EXPECT_EQ(Json(gs).get<GameState>(), gs);
}

TEST(D138_Hunter, TheLoaderReadsTheGeneratedHunterList) {
    const Datasheet ds = load_datasheet(repo_root() / "data/units/orks/tankbustas.json");
    const Weapon* hammer = ds.find_weapon("Smash Hammer");
    ASSERT_NE(hammer, nullptr);
    const auto hunter = std::find_if(hammer->profiles.begin(), hammer->profiles.end(),
                                     [](const WeaponProfile& p) { return !p.hunter.empty(); });
    ASSERT_NE(hunter, hammer->profiles.end());
    EXPECT_EQ(hunter->hunter, (std::vector<std::string>{"MONSTER", "VEHICLE"}));
}

TEST(D138_Hunter, TheLoaderRefusesAnEmptyHunterList) {
    Json j = read_json_file(repo_root() / "data/units/orks/tankbustas.json");
    for (auto& [name, weapon] : j.at("weapons").items()) {
        for (Json& p : weapon.at("profiles")) {
            if (p.contains("hunter")) p["hunter"] = Json::array();
        }
    }
    EXPECT_THROW((void)parse_datasheet(j), DataError);
}

TEST(D138_OptionalSlots, ANoneOptionTakesNoWeapon) {
    // 02.07 (D-138): the Chaos Rhino's optional pintle weapon is a slot whose default "None" gives nothing.
    const Datasheet ds = load_datasheet(repo_root() / "data/units/chaos_chaos_space_marines/chaos_rhino.json");
    ASSERT_TRUE(ds.list_building.has_value());
    const ModelWargear* w = ds.list_building->find_wargear("Chaos Rhino");
    ASSERT_NE(w, nullptr);
    ASSERT_FALSE(w->slots.empty());
    const WargearOption* none = w->slots.front().find_option("None");
    ASSERT_NE(none, nullptr);
    EXPECT_TRUE(none->weapons.empty());
    EXPECT_EQ(none->points, 0);
    EXPECT_EQ(w->slots.front().default_option, std::optional<std::string>("None"));
}

TEST(D138_OptionalSlots, OnlyNoneMayGiveNoWeapon) {
    Json j = read_json_file(repo_root() / "data/units/chaos_chaos_space_marines/chaos_rhino.json");
    Json& slot = j.at("list_building").at("wargear").at(0).at("slots").at(0);
    slot.at("options").at(0)["name"] = "Nothing";
    slot["default"] = "Nothing";
    try {
        (void)parse_datasheet(j);
        FAIL() << "an option other than None gave no weapon";
    } catch (const DataError& e) {
        EXPECT_NE(std::string(e.what()).find("only \"None\" may"), std::string::npos) << e.what();
    }
}

// ---- The coverage report (D-138 section 7) ----

TEST(D138_Report, EveryDatasheetLoadsUnlessTheReportNamesADataAbsence) {
    const Json report = read_json_file(repo_root() / "docs/dev/coverage/datasheets.json");
    std::size_t absences = 0, reasons = 0, sourced = 0, unsourced = 0;
    for (const Json& s : report.at("datasheets")) {
        ASSERT_FALSE(s.contains("error")) << s.at("name");  // every datasheet converts (the Lieutenant too)
        const Json& engine = s.at("engine");
        if (!engine.at("loads").get<bool>()) {
            EXPECT_TRUE(s.contains("absence")) << s.at("path");
            ++absences;
        } else if (!engine.value("list_building", false)) {
            EXPECT_TRUE(s.contains("list_building_reason")) << s.at("path");
            ++reasons;
        }
        if (s.value("sizeless", "") == "sourced") ++sourced;
        if (s.value("sizeless", "") == "unsourced") ++unsourced;
    }
    const Json& t = report.at("totals");
    EXPECT_EQ(t.at("gaps"), 0);
    EXPECT_EQ(t.at("data_absences").get<std::size_t>(), absences);
    EXPECT_EQ(t.at("without_list_building_reported").get<std::size_t>(), reasons);
    EXPECT_EQ(t.at("sizeless").at("sourced").get<std::size_t>(), sourced);
    EXPECT_EQ(t.at("sizeless").at("unsourced").get<std::size_t>(), unsourced);
    EXPECT_GT(sourced, 0u);  // the Rhino kit (tools/hull_footprints.json)
}
