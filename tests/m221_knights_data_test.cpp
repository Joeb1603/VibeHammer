// M221 (D-251): batch 4.6's data. The four Acastus Knights load on the Acastus kit's sourced hull footprint, and their
// texts the finished batches' catalogues now list have records (Damaged, Sunderer of Fortresses and Bastion of
// Firepower); Sir Hekhtur has a datasheet of his own, written though no catalogue offers it (the
// correction kind add_datasheet); and the corrections of D-250 section 5: the Chaos Questoris Knight Magaera's faction
// keyword, Cruel Lashmaster's and Iconoclast Idol's bearers, Hunting Warpack's WAR DOGS tag and the Tech-Priest
// Manipulus' and Dominus' Feel No Pain 5+ (Lords of the Forge's, not theirs).

#include <gtest/gtest.h>

#include <algorithm>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/data/army_list.hpp"
#include "core/data/catalogue.hpp"
#include "core/data/datasheet.hpp"
#include "core/data/rule_records.hpp"
#include "core/rules/attacks.hpp"
#include "core/rules/characteristics.hpp"
#include "core/rules/weapon_abilities.hpp"
#include "core/serialization/json.hpp"
#include "core/state/game_state.hpp"
#include "core/state/rule_record.hpp"
#include "support/army_rules_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using wh40k::test::attack_profile;
using wh40k::test::build;
using wh40k::test::csm_strike_force;
using wh40k::test::repo_root;
using wh40k::test::small_battle;
using wh40k::test::unit_json;
using wh40k::test::unit_with;
using wh40k::test::weapon_of;
using wh40k::test::with_stock_rules;
using Json = nlohmann::json;

namespace {

Datasheet sheet(const std::string& path) { return load_datasheet(repo_root() / "data/units" / path); }

Json record(const std::string& path) { return read_json_file(repo_root() / "data/rules" / (path + ".json")); }

bool has_ability(const Datasheet& ds, const std::string& name) {
    return std::any_of(ds.abilities.begin(), ds.abilities.end(), [&](const AbilityText& a) { return a.name == name; });
}

const Json* report_sheet(const std::string& path) {
    static const Json report = read_json_file(repo_root() / "docs/dev/coverage/datasheets.json");
    for (const Json& s : report.at("datasheets")) {
        if (s.at("path") == "data/units/" + path) return &s;
    }
    return nullptr;
}

const std::vector<std::string>& acastus_sheets() {
    static const std::vector<std::string> r{
        "imperium_imperial_knights_library/acastus_knight_asterius.json",
        "imperium_imperial_knights_library/acastus_knight_porphyrion.json",
        "chaos_chaos_knights_library/chaos_acastus_knight_asterius.json",
        "chaos_chaos_knights_library/chaos_acastus_knight_porphyrion.json",
    };
    return r;
}

constexpr const char* kAsterius = "chaos_chaos_knights_library/chaos_acastus_knight_asterius.json";
constexpr const char* kPorphyrion = "chaos_chaos_knights_library/chaos_acastus_knight_porphyrion.json";

Json sheet_unit(const std::string& path, float x) {
    const Json s = read_json_file(repo_root() / "data/units" / path);
    const Json& t = s.at("model_types").front();
    return unit_json(path, {{t.at("name").get<std::string>(), 1, t.at("default_weapons").get<std::vector<std::string>>()}},
                     x);
}

Json termagants(float x = 10.0f) {
    return unit_json("tyranids/termagants.json", {{"Termagants", 10, {"Fleshborer", "Chitinous claws and teeth"}}}, x);
}

// Side A the stock Chaos Space Marines with a Chaos Acastus Knight (the catalogue offers the Chaos Knights library),
// side B the stock Tyranids with a Chaos Predator Destructor (VEHICLE) and a Noctilith Crown (FORTIFICATION) as targets.
GameState battle(const std::string& knight) {
    Json scenario = small_battle({sheet_unit(knight, 30)},
                                 {termagants(), sheet_unit("chaos_chaos_space_marines/chaos_predator_destructor.json", 30),
                                  sheet_unit("chaos_chaos_space_marines/noctilith_crown.json", 48)});
    scenario["points_limit"] = 2000;
    scenario["sides"]["A"]["deployment_zone"]["depth_in"] = 20;
    ArmyList a = csm_strike_force();
    ArmyUnit u;
    u.unit_file = "data/units/" + knight;
    const Json t = read_json_file(repo_root() / "data/units" / knight).at("model_types").front();
    u.models.push_back(
        ArmyModelGroup{t.at("name").get<std::string>(), 1, t.at("default_weapons").get<std::vector<std::string>>()});
    a.units.push_back(u);
    return build(with_stock_rules(std::move(scenario), a));
}

const AttackContext kShooting{AttackType::Shooting};

}  // namespace

// ==== D-251 section 1: the Acastus Knights ====

TEST(D251_Acastus, TheFourLoadOnTheKitsSourcedFootprint) {
    for (const std::string& path : acastus_sheets()) {
        SCOPED_TRACE(path);
        const Datasheet ds = sheet(path);
        ASSERT_EQ(ds.model_types.size(), 1u);
        const Base& b = ds.model_types.front().base;
        EXPECT_EQ(b.shape, BaseShape::Oval);
        EXPECT_FLOAT_EQ(b.length_mm, 210.0f);
        EXPECT_FLOAT_EQ(b.diameter_mm, 115.0f);
        const Json* r = report_sheet(path);
        ASSERT_NE(r, nullptr);
        EXPECT_TRUE(r->at("engine").at("loads").get<bool>());
        EXPECT_TRUE(r->at("engine").at("list_building").get<bool>());
        EXPECT_EQ(r->value("sizeless", ""), "sourced");
    }
    // The footprint is the table's, sourced and marked for the user's spot-check (D-138).
    const Json table = read_json_file(repo_root() / "tools/hull_footprints.json");
    const auto kit = std::find_if(table.at("kits").begin(), table.at("kits").end(), [](const Json& k) {
        return k.at("kit").get<std::string>().rfind("Acastus Knight", 0) == 0;
    });
    ASSERT_NE(kit, table.at("kits").end());
    EXPECT_TRUE(kit->at("spot_check").get<bool>());
    EXPECT_EQ(kit->at("profiles").size(), 4u);
}

TEST(D251_Acastus, EveryTextTheyBringIsAppliedInTheFinishedCatalogues) {
    // Loading them put their texts in the Space Marines' and Chaos Space Marines' inventories (Freeblades, Dreadblades):
    // a finished batch's keys each have a record (D-231 section 4), so none is "not applied" there.
    const Json report = read_json_file(repo_root() / "docs/dev/coverage/army_rules.json");
    int seen = 0;
    for (const Json& c : report.at("catalogues")) {
        for (const Json& r : c.at("rules")) {
            const std::string name = r.value("name", "");
            if (name != "Sunderer of Fortresses" && name != "Bastion of Firepower") continue;
            ++seen;
            EXPECT_EQ(r.at("status"), "record") << c.at("catalogue") << ": " << name;
        }
    }
    EXPECT_EQ(seen, 44);   // 28 Sunderer keys (20 Imperium, 8 Chaos) and 16 Bastion keys (8 Imperium, 8 Chaos)
}

TEST(AR_SundererOfFortresses, PlusOneSAndDAgainstVehiclesPlusTwoAgainstFortifications) {
    GameState gs = battle(kAsterius);
    const Model m = unit_with(gs, Side::A, "Chaos Acastus Knight Asterius").models.front();
    // Its first weapon the engine fires (the twin conversion beam cannon waits for KW1's [CONVERSION], D-250).
    std::string weapon;
    for (const Weapon& w : m.weapons) {
        if (w.kind == WeaponKind::Ranged && w.name != "Twin conversion beam cannon") weapon = w.name;
    }
    ASSERT_FALSE(weapon.empty());
    const auto at = [&](const std::string& target) {
        return attack_profile(gs, m, weapon, unit_with(gs, Side::B, target), kShooting);
    };
    const AttackProfile gants = at("Termagants");
    const AttackProfile vehicle = at("Chaos Predator Destructor");
    const AttackProfile crown = at("Noctilith Crown");
    EXPECT_EQ(vehicle.strength - gants.strength, 1);
    EXPECT_EQ(vehicle.damage.modifier - gants.damage.modifier, 1);
    // A FORTIFICATION: +2 instead (own decision, D-251: whether or not it is a VEHICLE).
    EXPECT_EQ(crown.strength - gants.strength, 2);
    EXPECT_EQ(crown.damage.modifier - gants.damage.modifier, 2);
    // The Imperial Knights' text says the same in other words: the same record.
    const Json imperial = record("imperium_imperial_knights_library/sunderer_of_fortresses");
    const Json chaos = record("chaos_chaos_knights_library/sunderer_of_fortresses");
    EXPECT_EQ(imperial.at("effects"), chaos.at("effects"));
    EXPECT_NE(imperial.at("source").at("hash"), chaos.at("source").at("hash"));
}

TEST(AR_BastionOfFirepower, LethalHitsOnItsRangedWeaponsAfterItRemainsStationary) {
    GameState gs = battle(kPorphyrion);
    Unit& knight = unit_with(gs, Side::A, "Chaos Acastus Knight Porphyrion");
    const Model m = knight.models.front();
    std::string ranged;
    std::string melee;
    for (const Weapon& w : m.weapons) (w.kind == WeaponKind::Ranged ? ranged : melee) = w.name;
    ASSERT_FALSE(ranged.empty());
    ASSERT_FALSE(melee.empty());
    EXPECT_FALSE(weapon_abilities(gs, knight, m, weapon_of(m, ranged)).has<ability::LethalHits>());
    knight.turn_flags.remained_stationary = true;
    EXPECT_TRUE(weapon_abilities(gs, knight, m, weapon_of(m, ranged)).has<ability::LethalHits>());
    EXPECT_FALSE(weapon_abilities(gs, knight, m, weapon_of(m, melee)).has<ability::LethalHits>());
    // The Imperial Porphyrion's text (read from its info group since M201's PF1, D-231) differs only by a space: the
    // same record.
    const Json imperial = record("imperium_imperial_knights_library/bastion_of_firepower");
    const Json chaos = record("chaos_chaos_knights_library/bastion_of_firepower");
    EXPECT_EQ(imperial.at("effects"), chaos.at("effects"));
    EXPECT_NE(imperial.at("source").at("hash"), chaos.at("source").at("hash"));
}

TEST(AR_DamagedKnights, TheAcastusKnightsLoseFiveOCAtOneToTenWoundsRemaining) {
    GameState gs = battle(kPorphyrion);
    Unit& knight = unit_with(gs, Side::A, "Chaos Acastus Knight Porphyrion");
    const int full = model_objective_control(gs, knight, knight.models.front()).value;
    knight.models.front().wounds_remaining = 10;
    EXPECT_EQ(full - model_objective_control(gs, knight, knight.models.front()).value, 5);
    // Records of their own, so the Knights' earlier records (and the games and replays built from them) stay as they were.
    for (const char* f : {"imperium_imperial_knights_library/damaged_1_10_wounds_remaining_acastus_knights",
                          "chaos_chaos_knights_library/damaged_1_10_wounds_remaining_acastus_knights"}) {
        SCOPED_TRACE(f);
        EXPECT_EQ(record(f).at("source").at("datasheets").size(), 2u);
    }
    EXPECT_EQ(record("imperium_imperial_knights_library/damaged_1_10_wounds_remaining_acastus_knights").at("effects"),
              record("imperium_imperial_knights_library/damaged_1_10_wounds_remaining_imperial_knights").at("effects"));
    EXPECT_EQ(record("chaos_chaos_knights_library/damaged_1_10_wounds_remaining_acastus_knights").at("effects"),
              record("chaos_chaos_space_marines/damaged_1_10_wounds_remaining_chaos_knights").at("effects"));
}

// ==== D-251 section 2: Sir Hekhtur ====

TEST(D251_SirHekhtur, HasADatasheetOfHisOwnFromCanisRexsUnit) {
    const Datasheet ds = sheet("imperium_imperial_knights_library/sir_hekhtur.json");
    EXPECT_EQ(ds.name, "Sir Hekhtur");
    ASSERT_EQ(ds.model_types.size(), 1u);
    const ModelTypeSheet& m = ds.model_types.front();
    // docs/wahapedia/ datasheet 000002770: M 6", T 3, Sv 4+, W 3, Ld 5+, OC 1, a 25mm base.
    EXPECT_EQ(m.characteristics.toughness, 3);
    EXPECT_EQ(m.characteristics.wounds, 3);
    EXPECT_EQ(m.base.shape, BaseShape::Round);
    EXPECT_FLOAT_EQ(m.base.diameter_mm, 25.0f);
    EXPECT_EQ(ds.faction_keywords, std::vector<std::string>{"Imperial Knights"});
    for (const char* k : {"Infantry", "Character", "Epic Hero", "Imperium"}) {
        EXPECT_NE(std::find(ds.keywords.begin(), ds.keywords.end(), k), ds.keywords.end()) << k;
    }
    EXPECT_TRUE(has_ability(ds, "Using Sir Hekhtur"));   // M230 writes its record
    EXPECT_TRUE(has_ability(ds, "Lone Operative"));
    EXPECT_FALSE(ds.list_building.has_value());   // no cost of his own: he comes with Canis Rex
    // Canis Rex stays one model (D-146's drop_model).
    EXPECT_EQ(sheet("imperium_imperial_knights_library/canis_rex.json").model_types.size(), 1u);
}

TEST(D251_SirHekhtur, NoCatalogueOffersHim) {
    const Json* r = report_sheet("imperium_imperial_knights_library/sir_hekhtur.json");
    ASSERT_NE(r, nullptr);
    EXPECT_TRUE(r->at("engine").at("loads").get<bool>());
    for (const char* c : {"imperium_imperial_knights.json", "imperium_imperial_knights_library.json",
                          "imperium_space_marines.json"}) {
        const Json cat = read_json_file(repo_root() / "data/catalogues" / c);
        for (const Json& d : cat.at("datasheets")) EXPECT_NE(d.at("name"), "Sir Hekhtur") << c;
    }
}

// ==== D-251 section 3: the corrections ====

TEST(D251_Corrections, TheChaosQuestorisKnightMagaeraIsChaosKnights) {
    EXPECT_EQ(sheet("chaos_chaos_knights_library/chaos_questoris_knight_magaera.json").faction_keywords,
              std::vector<std::string>{"Chaos Knights"});
}

TEST(D251_Corrections, CruelLashmasterAndIconoclastIdolAreForChaosKnightsModels) {
    const Json cat = read_json_file(repo_root() / "data/catalogues/chaos_chaos_knights.json");
    int seen = 0;
    for (const Json& e : cat.at("enhancements")) {
        if (e.at("name") != "Cruel Lashmaster" && e.at("name") != "Iconoclast Idol") continue;
        ++seen;
        EXPECT_EQ(e.at("bearer"), Json({{"keyword", "Chaos Knights"}})) << e.at("name");
    }
    EXPECT_EQ(seen, 2);
}

TEST(D251_Corrections, HuntingWarpackHasTheWarDogsTag) {
    const Json cat = read_json_file(repo_root() / "data/catalogues/chaos_chaos_knights.json");
    const auto it = std::find_if(cat.at("detachments").begin(), cat.at("detachments").end(),
                                 [](const Json& d) { return d.at("name") == "Hunting Warpack"; });
    ASSERT_NE(it, cat.at("detachments").end());
    EXPECT_EQ(it->at("tags"), Json::parse(R"([{"name": "War Dogs", "max": 1}])"));
}

TEST(D251_Corrections, TheTechPriestsFeelNoPainIsLordsOfTheForgesNotTheirs) {
    for (const char* path : {"imperium_adeptus_mechanicus/tech_priest_manipulus.json",
                             "imperium_adeptus_mechanicus/tech_priest_dominus.json"}) {
        SCOPED_TRACE(path);
        const Datasheet ds = sheet(path);
        EXPECT_FALSE(std::any_of(ds.abilities.begin(), ds.abilities.end(), [](const AbilityText& a) {
            return a.name.rfind("Feel No Pain", 0) == 0;
        }));
    }
    // The other Tech-Priests keep BSData's reading for the Adeptus Mechanicus batch (D-251 section 3).
    EXPECT_TRUE(has_ability(sheet("imperium_adeptus_mechanicus/tech_priest_enginseer.json"), "Feel No Pain 5+"));
}
