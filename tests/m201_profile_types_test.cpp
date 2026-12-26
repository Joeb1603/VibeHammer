// M201 (D-231): the BSData profile types the fetch tool skipped (PF1). A datasheet's own profile types (Orders, a
// psychic or aura section, a Bondsman ability) are abilities, profiles inside BSData's info groups are read (the Leman
// Russ Punisher's Mow Down the Enemy, the Jackal Alphus' and Morvenn Vahl's Leader), and a profile type shaped like a
// weapon is a weapon (the Tesseract Vault's C'tan Powers). The keys this adds to the catalogues batches 4.1-4.3
// finished each have a record: a section's abilities are the inert hand-written "section_listed" (applied by the
// ability that names the section), the Bondsman abilities are not in play outside an Imperial Knights army (D-173), and
// the Norn Emissary's Unnatural Resistance is a record.

#include <gtest/gtest.h>

#include <algorithm>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/data/datasheet.hpp"
#include "core/data/rules_inventory.hpp"
#include "core/rules/core_abilities.hpp"
#include "core/state/game_state.hpp"
#include "core/state/rule_record.hpp"
#include "support/army_fixtures.hpp"
#include "support/army_rules_helpers.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using wh40k::test::build;
using wh40k::test::csm_strike_force;
using wh40k::test::repo_root;
using wh40k::test::small_battle;
using wh40k::test::tyranids_strike_force;
using wh40k::test::unit_json;
using wh40k::test::with_stock_rules;
using Json = nlohmann::json;

namespace {

Datasheet sheet(const std::string& path) { return load_datasheet(repo_root() / "data/units" / path); }

bool has_ability(const Datasheet& d, const std::string& name) {
    return std::any_of(d.abilities.begin(), d.abilities.end(), [&](const AbilityText& a) { return a.name == name; });
}
const AbilityText& ability_named(const Datasheet& d, const std::string& name) {
    const auto it = std::find_if(d.abilities.begin(), d.abilities.end(), [&](const AbilityText& a) { return a.name == name; });
    if (it == d.abilities.end()) throw std::logic_error("no ability " + name);
    return *it;
}

// M201's records: every record file whose name the milestone added (its folder and stem), with the status the
// inventory gives its key.
struct M201Record {
    std::string file;
    std::string status;
};
std::vector<M201Record> m201_records() {
    std::vector<M201Record> out;
    for (const char* f :
         {"chaos_chaos_space_marines/lord_of_the_traitor_legions_aura_section",
          "chaos_chaos_space_marines/mark_of_chaos_ascendant_aura_section",
          "chaos_chaos_space_marines/pall_of_despair_aura_psychic_section",
          "chaos_chaos_space_marines/paragon_of_hatred_aura_section",
          "chaos_chaos_space_marines/shadow_lord_aura_psychic_section",
          "chaos_chaos_space_marines/wreathed_in_shadows_aura_psychic_section",
          "imperium_blood_angels/the_quickening_psychic_level_1_section",
          "imperium_blood_angels/transfixing_gaze_psychic_level_2_section",
          "imperium_dark_angels/engulfing_fear_psychic_level_1_section",
          "imperium_dark_angels/martial_exemplar_aura_section",
          "imperium_dark_angels/mist_wreathed_shadow_realms_section",
          "imperium_dark_angels/no_hiding_from_the_watchers_section",
          "imperium_dark_angels/whispers_of_the_shadow_forest_psychic_level_1_section",
          "imperium_space_wolves/murderous_hurricane_psychic_level_1_section",
          "imperium_space_wolves/storm_caller_psychic_level_1_section",
          "imperium_space_wolves/tempests_wrath_psychic_level_1_section",
          "imperium_ultramarines/prescience_psychic_level_2_section",
          "imperium_ultramarines/telepathic_assault_psychic_level_1_section"}) {
        out.push_back({f, "hand_written"});
    }
    for (const char* f : {"acherons_duty_bondsman", "atrapos_duty_bondsman", "castigators_duty_bondsman",
                          "crusaders_duty_bondsman", "errants_duty_bondsman", "gallants_duty_bondsman",
                          "lancers_duty_bondsman", "magaeras_duty_bondsman", "mentor_bondsman", "paladins_duty_bondsman",
                          "styrixs_duty_bondsman", "defenders_duty_bondsman",
                          "wardens_duty_bondsman_knight_warden", "bondsman"}) {
        out.push_back({std::string("imperium_imperial_knights_library/") + f, "not_in_play"});
    }
    out.push_back({"tyranids/unnatural_resistance", "record"});
    return out;
}

Json record_json(const std::string& file) { return read_json_file(repo_root() / "data/rules" / (file + ".json")); }

}  // namespace

// ==== The fetch tool's readings, in the generated datasheets ====

// A datasheet's own profile type is an ability: Commissar Yarrick's Orders and the abilities of its Hero of Hades Hive
// section.
TEST(D231_ProfileTypes, ADatasheetsOwnProfileTypeIsAnAbility) {
    const Datasheet d = sheet("imperium_astra_militarum_library/commissar_yarrick.json");
    EXPECT_NE(ability_named(d, "Orders").text.find("can issue up to 2 Orders"), std::string::npos);
    for (const char* name : {"Inspiring Hero (Aura)", "Counterstrategist", "Decisive Command"}) {
        SCOPED_TRACE(name);
        EXPECT_TRUE(has_ability(d, name));
        EXPECT_FALSE(ability_named(d, name).ability.has_value());  // the datasheet's own, not a core ability
    }
}

// A profile in one of BSData's info groups is read: the Leman Russ Punisher's Mow Down the Enemy. The file is read as
// written (a hull without its footprint doesn't load).
TEST(D231_ProfileTypes, AProfileInAnInfoGroupIsRead) {
    const Json d = read_json_file(repo_root() / "data/units/imperium_astra_militarum_library/leman_russ_punisher.json");
    EXPECT_TRUE(std::any_of(d.at("abilities").begin(), d.at("abilities").end(),
                            [](const Json& a) { return a.at("name") == "Mow Down the Enemy"; }));
}

// A Leader in an info group: the Jackal Alphus and Morvenn Vahl now lead their bodyguards (19.01).
TEST(D231_ProfileTypes, ALeaderInAnInfoGroupLeadsItsBodyguards) {
    for (const char* path : {"genestealer_cults/jackal_alphus.json", "imperium_adepta_sororitas/morvenn_vahl.json"}) {
        SCOPED_TRACE(path);
        const Datasheet d = sheet(path);
        EXPECT_TRUE(has_ability(d, "Leader"));
        EXPECT_FALSE(d.bodyguards.empty());
    }
    const Datasheet vahl = sheet("imperium_adepta_sororitas/morvenn_vahl.json");
    EXPECT_NE(std::find(vahl.bodyguards.begin(), vahl.bodyguards.end(), "Paragon Warsuits"), vahl.bodyguards.end());
}

// A profile type shaped like a ranged weapon is one: the Tesseract Vault's C'tan Powers, its three powers as
// profiles, in the model's default wargear (no longer abilities on a wargear entry).
TEST(D231_ProfileTypes, AWeaponShapedProfileTypeIsAWeapon) {
    const Datasheet d = sheet("necrons/tesseract_vault.json");
    const Weapon* w = d.find_weapon("C'tan Powers");
    ASSERT_NE(w, nullptr);
    EXPECT_EQ(w->kind, WeaponKind::Ranged);
    std::vector<std::string> names;
    for (const WeaponProfile& p : w->profiles) names.push_back(p.name);
    EXPECT_EQ(names, (std::vector<std::string>{"Cosmic fire", "Time's arrow", "Antimatter meteor"}));
    const ModelTypeSheet* m = d.find_model_type("Tesseract Vault");
    ASSERT_NE(m, nullptr);
    EXPECT_NE(std::find(m->default_weapons.begin(), m->default_weapons.end(), "C'tan Powers"), m->default_weapons.end());
    EXPECT_TRUE(d.entry_abilities.empty());
}

// ==== The new keys in finished catalogues ====

TEST(D231_Records, EveryRecordLoadsAndIsWrittenBackExactly) {
    for (const M201Record& r : m201_records()) {
        SCOPED_TRACE(r.file);
        const Json j = record_json(r.file);
        EXPECT_EQ(Json(parse_rule_record(j, r.file)), j);
    }
}

// The coverage report lists each record's key with its status, in every catalogue that has the key: none is left
// not applied, but for the Bondsman abilities in an Imperial Knights army.
TEST(D231_Records, TheReportListsEveryKeyAsApplied) {
    const Json report = read_json_file(repo_root() / "docs/dev/coverage/army_rules.json");
    for (const M201Record& r : m201_records()) {
        SCOPED_TRACE(r.file);
        const Json j = record_json(r.file);
        const std::string name = j.at("source").at("name").get<std::string>();
        const std::string hash = j.at("source").at("hash").get<std::string>();
        int rows = 0;
        for (const Json& c : report.at("catalogues")) {
            for (const Json& row : c.at("rules")) {
                if (row.at("hash") != hash || row.at("name") != name) continue;
                ++rows;
                // A Bondsman ability is not in play outside an Imperial Knights army; in one it waits for that army's
                // batch, not applied.
                const bool knights = c.at("catalogue") == "data/catalogues/imperium_imperial_knights.json";
                EXPECT_EQ(row.at("status"), r.status == "not_in_play" && knights ? "not_applied" : r.status)
                    << c.at("catalogue");
            }
        }
        EXPECT_GE(rows, 1);
    }
}

TEST(D231_Records, ASectionsAbilityIsTheInertSectionListed) {
    const RuleRecord r = parse_rule_record(record_json("imperium_ultramarines/prescience_psychic_level_2_section"), "t");
    ASSERT_EQ(r.effects.size(), 1u);
    ASSERT_EQ(r.effects[0].blocks.size(), 1u);
    const auto* h = std::get_if<RecordHandWritten>(&r.effects[0].blocks[0]);
    ASSERT_NE(h, nullptr);
    EXPECT_EQ(h->name, kSectionListed);
    EXPECT_TRUE(inert_hand_written(h->name));
}

// Freeblades (25.04, D-154): an army of another faction takes "either one Titanic Imperial Knights model or up to
// three Armiger models", so a Bondsman ability (its TARGET an Armiger in range of its Titanic model) has no target
// there: not in play but in an Imperial Knights army (D-173).
TEST(AR_BondsmanAbilities, NotInPlayOutsideAnImperialKnightsArmy) {
    for (const M201Record& r : m201_records()) {
        if (r.status != "not_in_play") continue;
        SCOPED_TRACE(r.file);
        EXPECT_EQ(parse_rule_record(record_json(r.file), r.file).not_in_play, "Imperial Knights");
    }
}

// The shared Bondsman rule, which BSData links only from inside each Bondsman ability's info group, is read with it
// (a catalogue's shared rule; the game system's rules beside it in a group are not).
TEST(D231_InfoGroups, AKnightWithABondsmanAbilityHasTheBondsmanRule) {
    const Json sheet = read_json_file(repo_root() / "data/units/imperium_imperial_knights_library/knight_paladin.json");
    int bondsman = 0;
    for (const Json& a : sheet.at("abilities")) {
        if (a.at("name") == "Bondsman") ++bondsman;
        EXPECT_NE(a.at("name"), "Lethal Hits");
    }
    EXPECT_EQ(bondsman, 1);
}

// "This model has the Feel No Pain 4+ ability against mortal wounds." (the Norn Emissary)
TEST(AR_UnnaturalResistance, FeelNoPain4PlusAgainstMortalWoundsOnly) {
    const Json emissary =
        unit_json("tyranids/norn_emissary.json",
                  {{"Norn Emissary", 1, {"Monstrous rending claws", "Monstrous scything talons", "Psychic tendril"}}}, 30.0f);
    ArmyList list = tyranids_strike_force();
    ArmyUnit au;
    au.unit_file = "data/units/tyranids/norn_emissary.json";
    au.models.push_back(ArmyModelGroup{"Norn Emissary", 1, {"Monstrous rending claws", "Monstrous scything talons", "Psychic tendril"}});
    list.units.push_back(au);
    const Json legionaries = unit_json("chaos_chaos_space_marines/legionaries.json",
                                       {{"Aspiring Champion", 1, {"Close combat weapon", "Bolt pistol", "Boltgun"}},
                                        {"Legionary w/ boltgun", 4, {"Boltgun", "Bolt pistol", "Close combat weapon"}}},
                                       30.0f);
    Json scenario = small_battle({emissary}, {legionaries});
    scenario["points_limit"] = 2000;
    const GameState gs = build(with_stock_rules(std::move(scenario), list, csm_strike_force()));
    const Unit* u = nullptr;
    for (const Unit& x : gs.units) {
        if (x.side == Side::A && x.name == "Norn Emissary") u = &x;
    }
    ASSERT_NE(u, nullptr);
    EXPECT_EQ(model_feel_no_pain(gs, *u, u->models.front(), WoundOrigin{.mortal_wound = true}), std::optional<int>(4));
    EXPECT_EQ(model_feel_no_pain(gs, *u, u->models.front(), WoundOrigin{}), std::nullopt);
}

// ==== Part 2 (D-231 section 6): the hulls with a source and the X5 links ====

// Each sourced kit gives its hulls an oval footprint of its length and width (17.02, D-117), so the datasheet loads.
TEST(D231_Hulls, EachSourcedKitGivesItsHullsAFootprint) {
    struct Kit {
        const char* path;
        float length_mm;
        float width_mm;
    };
    for (const Kit& k : {Kit{"imperium_astra_militarum_library/leman_russ_battle_tank.json", 120.0f, 108.0f},
                         Kit{"imperium_astra_militarum_library/leman_russ_punisher.json", 120.0f, 108.0f},
                         Kit{"imperium_astra_militarum_library/baneblade.json", 240.0f, 180.0f},
                         Kit{"imperium_astra_militarum_library/shadowsword.json", 240.0f, 180.0f},
                         Kit{"imperium_astra_militarum_library/chimera.json", 121.0f, 89.0f},
                         Kit{"imperium_astra_militarum_library/hydra.json", 121.0f, 89.0f},
                         Kit{"imperium_agents_of_the_imperium/inquisitorial_chimera.json", 121.0f, 89.0f},
                         Kit{"imperium_astra_militarum_library/taurox.json", 114.0f, 70.0f},
                         Kit{"imperium_astra_militarum_library/taurox_prime.json", 114.0f, 70.0f}}) {
        SCOPED_TRACE(k.path);
        const Datasheet d = sheet(k.path);
        ASSERT_FALSE(d.model_types.empty());
        const Base& b = d.model_types.front().base;
        EXPECT_TRUE(b.hull);
        EXPECT_EQ(b.shape, BaseShape::Oval);
        EXPECT_FLOAT_EQ(b.length_mm, k.length_mm);
        EXPECT_FLOAT_EQ(b.diameter_mm, k.width_mm);
        EXPECT_TRUE(d.list_building.has_value());
    }
}

// X5: the COMMAND SQUADs' Feel No Pain 4+ is hidden until an Ogryn Bodyguard joins as the Loyal Protector (M210), and
// the Primaris Psyker's stale Feel No Pain link is dropped (the corrections table, Wahapedia's datasheet).
TEST(D231_X5, LinksShownOnlyWithAnAttachedUnitOrStaleAreNotAbilities) {
    for (const char* path : {"imperium_astra_militarum_library/cadian_command_squad.json",
                             "imperium_astra_militarum_library/catachan_command_squad.json",
                             "imperium_astra_militarum_library/krieg_command_squad.json",
                             "imperium_astra_militarum_library/militarum_tempestus_command_squad.json"}) {
        SCOPED_TRACE(path);
        const Datasheet d = sheet(path);
        // The model's own link (a wargear's, an enhancement's such as Exemplar of Duty or the Alchemyk Counteragents,
        // stays).
        EXPECT_TRUE(std::none_of(d.entry_abilities.begin(), d.entry_abilities.end(), [](const EntryAbility& e) {
            return e.name.rfind("Feel No Pain", 0) == 0 && e.wargear.empty();
        }));
    }
    const Datasheet psyker = sheet("imperium_astra_militarum_library/primaris_psyker.json");
    EXPECT_TRUE(std::none_of(psyker.abilities.begin(), psyker.abilities.end(),
                             [](const AbilityText& a) { return a.name.rfind("Feel No Pain", 0) == 0; }));
    // Part 3: the Enginseer's bare Lone Operative link is its Enginseer ability's definition (24.24 only near a
    // VEHICLE), not its own.
    const Datasheet enginseer = sheet("imperium_astra_militarum_library/tech_priest_enginseer.json");
    EXPECT_TRUE(std::none_of(enginseer.abilities.begin(), enginseer.abilities.end(),
                             [](const AbilityText& a) { return a.name == "Lone Operative"; }));
    EXPECT_TRUE(std::any_of(enginseer.abilities.begin(), enginseer.abilities.end(),
                            [](const AbilityText& a) { return a.name == "Enginseer"; }));
}

// "Units can disembark from this TRANSPORT after it has Advanced" (the Inquisitorial Chimera, now loading in the Space
// Marines catalogues): a shock disembark after an advance move (the app's 18.07 and its universal update), as Rapid
// Disembarkation's record (D-189 TP1).
TEST(AR_RapidDeployment, AShockDisembarkAfterAnAdvanceMove) {
    const RuleRecord r = parse_rule_record(record_json("imperium_agents_of_the_imperium/rapid_deployment"), "t");
    ASSERT_EQ(r.effects.size(), 1u);
    ASSERT_EQ(r.effects[0].blocks.size(), 1u);
    const auto* d = std::get_if<RecordDisembark>(&r.effects[0].blocks[0]);
    ASSERT_NE(d, nullptr);
    EXPECT_EQ(d->mode, std::optional<DisembarkMode>(DisembarkMode::Shock));
    EXPECT_EQ(d->after, MoveType::Advance);
    const Json report = read_json_file(repo_root() / "docs/dev/coverage/army_rules.json");
    int rows = 0;
    for (const Json& c : report.at("catalogues")) {
        for (const Json& row : c.at("rules")) {
            if (row.at("name") != "Rapid Deployment" || row.at("hash") != "fnv1a64:23b74bbdaa050b1a") continue;
            ++rows;
            EXPECT_EQ(row.at("status"), "record") << c.at("catalogue");
        }
    }
    EXPECT_GE(rows, 12);  // every Space Marines catalogue
}

// "Each time this model makes an attack with its punisher gatling cannon that targets an enemy unit (excluding MONSTERS
// and VEHICLES), that attack has the [DEVASTATING WOUNDS] ability." (the Leman Russ Punisher's, read from an info group
// by PF1 and in play once the hull loads: the batch's survey had no row for it, so part 2 writes its record.)
TEST(AR_MowDownTheEnemy, DevastatingWoundsForTheGatlingCannonAgainstInfantry) {
    const RuleRecord r =
        parse_rule_record(record_json("imperium_astra_militarum_library/mow_down_the_enemy"), "t");
    ASSERT_EQ(r.effects.size(), 1u);
    ASSERT_EQ(r.effects[0].blocks.size(), 1u);
    const auto* g = std::get_if<RecordGrant>(&r.effects[0].blocks[0]);
    ASSERT_NE(g, nullptr);
    ASSERT_TRUE(g->weapon_ability.has_value());
    EXPECT_TRUE(std::holds_alternative<ability::DevastatingWounds>(*g->weapon_ability));
    EXPECT_EQ(g->attacks.weapons, std::vector<std::string>{"Punisher gatling cannon"});
    EXPECT_EQ(g->attacks.target.not_keywords, (std::vector<std::string>{"MONSTER", "VEHICLE"}));
    const Json sheet = read_json_file(repo_root() / "data/units/imperium_astra_militarum_library/leman_russ_punisher.json");
    EXPECT_TRUE(sheet.at("weapons").contains("Punisher gatling cannon"));
    const Json report = read_json_file(repo_root() / "docs/dev/coverage/army_rules.json");
    int rows = 0;
    for (const Json& c : report.at("catalogues")) {
        for (const Json& row : c.at("rules")) {
            if (row.at("name") != "Mow Down the Enemy" || row.at("hash") != "fnv1a64:83d8ce19670d1f38") continue;
            ++rows;
            EXPECT_EQ(row.at("status"), "record") << c.at("catalogue");
        }
    }
    EXPECT_EQ(rows, 2);  // Astra Militarum and Genestealer Cults (its Brood Brothers)
}

// Part 3 (D-231 section 7): the fifth list-building pass gives twelve Astra Militarum infantry datasheets list building.
TEST(D231_ListBuilding, TheInfantryDatasheetsHaveListBuilding) {
    for (const char* f : {"attilan_rough_riders", "cadian_command_squad", "cadian_recon_squad", "cadian_shock_troops",
                          "catachan_command_squad", "catachan_jungle_fighters", "commissar", "death_korps_of_krieg",
                          "kasrkin", "krieg_command_squad", "ratlings", "tempestus_scions"}) {
        SCOPED_TRACE(f);
        const Json sheet =
            read_json_file(repo_root() / "data/units/imperium_astra_militarum_library" / (std::string(f) + ".json"));
        EXPECT_TRUE(sheet.contains("list_building"));
    }
}
