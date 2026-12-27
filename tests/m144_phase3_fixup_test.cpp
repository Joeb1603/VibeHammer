// M144 (D-146): the Phase 3 fix-up. The corrections over BSData (tools/bsdata_corrections.json, each with its sources)
// as they reach core; Towering Example (both Titanicus catalogues mustered: no detachment, a Titan Warlord without
// CHARACTER, Take and Hold) and the Titans playable; Devoted of Ynnead's Warlord by datasheet ids; "legality
// unverified" for BSData's unknown category limits (a note, never a problem); 25.04's faction-keyword half covered by
// the catalogue's offer.

#include <gtest/gtest.h>

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <set>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/data/army_list.hpp"
#include "core/data/catalogue.hpp"
#include "core/data/datasheet.hpp"
#include "core/data/faction_index.hpp"
#include "core/data/load_error.hpp"
#include "core/data/muster.hpp"
#include "core/data/random_roster.hpp"
#include "core/data/scenario_loader.hpp"
#include "core/engine/engine.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using wh40k::test::repo_root;
using Json = nlohmann::json;

namespace {

struct Factions {
    std::vector<Faction> all;
    DatasheetResolver resolve;
};

const Factions& factions() {
    static const Factions f = [] {
        Factions out;
        const auto root = repo_root();
        out.resolve = caching_datasheet_resolver(root);
        out.all = catalogue_factions(root, faction_index(root, load_factions(root)));
        return out;
    }();
    return f;
}

const Faction& faction(const std::string& id) {
    const Faction* f = find_faction(factions().all, id);
    if (f == nullptr) throw DataError("no faction " + id);
    return *f;
}

const Catalogue& catalogue_of(const std::string& id) { return *faction(id).loaded.data; }

Datasheet sheet(const std::string& path) { return factions().resolve(path); }

std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

bool has_keyword(const std::vector<std::string>& keywords, const std::string& k) {
    return std::any_of(keywords.begin(), keywords.end(), [&](const std::string& x) { return lower(x) == lower(k); });
}

std::string all(const std::vector<ArmyProblem>& problems) {
    std::string out;
    for (const ArmyProblem& p : problems) {
        out += (p.unit ? "[" + std::to_string(*p.unit) + "] " : std::string("[army] ")) + p.reason + "\n";
    }
    return out;
}

std::vector<ArmyProblem> with(const std::vector<ArmyProblem>& problems, const std::string& part) {
    std::vector<ArmyProblem> out;
    for (const ArmyProblem& p : problems) {
        if (p.reason.find(part) != std::string::npos) out.push_back(p);
    }
    return out;
}

ArmyUnit unit_of(const Catalogue& c, const std::string& name) {
    const CatalogueDatasheet* d = find_offered(c, name);
    if (d == nullptr || !d->path) throw DataError("no " + name + " in " + c.name);
    const std::optional<ArmyUnit> u = default_unit(sheet(*d->path), *d->path);
    if (!u) throw DataError("no default unit for " + name);
    return *u;
}

constexpr const char* kTitanicus = "imperium_adeptus_titanicus";
constexpr const char* kTraitoris = "chaos_titanicus_traitoris";
constexpr const char* kWarhound = "data/units/library_titans/warhound_titan.json";
constexpr const char* kReaver = "data/units/library_titans/reaver_titan.json";
constexpr const char* kWarlordTitan = "data/units/library_titans/warlord_titan.json";
constexpr const char* kWarbringer = "data/units/library_titans/warbringer_nemesis_titan.json";

// A Strike Force army of one Warhound, its Warlord, under Towering Example.
ArmyList titan_roster(const std::string& id) {
    const Catalogue& c = catalogue_of(id);
    ArmyList l{"Titans", id, {}, BattleSize::StrikeForce, std::nullopt};
    l.units.push_back(unit_of(c, "Warhound Titan"));
    l.roster = ArmyRoster{army_faction_keywords(c).front(), {}, ForceDisposition::TakeAndHold,
                          ArmyWarlord{0, l.units[0].models.front().type}};
    return l;
}

}  // namespace

// ==== D-146 section 1: the corrections table ====

TEST(D146_Corrections, CanisRexIsOneModelAtItsPointsWithTheKnightsKeywords) {
    // drop_model: Sir Hekhtur is no longer a second starting model (Phase 4 brings him back with "Using Sir Hekhtur").
    const Datasheet ds = sheet("data/units/imperium_imperial_knights_library/canis_rex.json");
    ASSERT_EQ(ds.model_types.size(), 1u);
    EXPECT_EQ(ds.model_types[0].name, "Canis Rex");
    EXPECT_EQ(ds.model_types[0].min, 1);
    EXPECT_EQ(ds.model_types[0].max, 1);
    for (const char* k : {"Vehicle", "Walker", "Titanic", "Towering"}) EXPECT_TRUE(has_keyword(ds.keywords, k)) << k;
    ASSERT_TRUE(ds.list_building.has_value());
    const std::optional<ArmyUnit> u = default_unit(ds, "data/units/imperium_imperial_knights_library/canis_rex.json");
    ASSERT_TRUE(u.has_value());
    EXPECT_EQ(unit_points(ds, *u, 0), 415);
    int models = 0;
    for (const ArmyModelGroup& g : u->models) models += g.count;
    EXPECT_EQ(models, 1);
}

TEST(D146_Corrections, TheCaptainWithJumpPacksChainswordHasSustainedHits1) {
    const Datasheet ds = sheet("data/units/imperium_space_marines/captain_with_jump_pack.json");
    const auto w = std::find_if(ds.weapons.begin(), ds.weapons.end(),
                                [](const Weapon& x) { return lower(x.name) == "astartes chainsword"; });
    ASSERT_NE(w, ds.weapons.end());
    ASSERT_FALSE(w->profiles.empty());
    const ability::SustainedHits* sh = w->profiles[0].get<ability::SustainedHits>();
    ASSERT_NE(sh, nullptr);
    EXPECT_EQ(sh->x, 1);
    EXPECT_FALSE(w->profiles[0].has<ability::Unknown>());  // D-071: no longer refused when selected
}

TEST(D146_Corrections, TheMunitorumFieldManualsEnhancementValues) {
    const Enhancement* flash = find_enhancement(catalogue_of("imperium_blood_angels"), "Prescient Flash",
                                                "Angelic Inheritors");
    ASSERT_NE(flash, nullptr);
    EXPECT_EQ(flash->points, 25);
    const Enhancement* hagiomnifex =
        find_enhancement(catalogue_of("imperium_adepta_sororitas"), "Hagiomnifex", "Sanctified Orators");
    ASSERT_NE(hagiomnifex, nullptr);
    EXPECT_TRUE(hagiomnifex->upgrade);
    EXPECT_EQ(hagiomnifex->max, 3);
    // The two Moritoi enhancements are Upgrades on a Dreadnought (not a CHARACTER): before the correction no unit could
    // take them.
    const Catalogue& custodes = catalogue_of("imperium_adeptus_custodes");
    for (const char* name : {"Memento Moritoi", "Augury Uplink"}) {
        const Enhancement* e = find_enhancement(custodes, name, "Might of the Moritoi");
        ASSERT_NE(e, nullptr) << name;
        EXPECT_TRUE(e->upgrade) << name;
        EXPECT_EQ(e->max, 1) << name;  // "one per army"
    }
    const Datasheet dread = sheet("data/units/imperium_adeptus_custodes/contemptor_galatus_dreadnought.json");
    const Enhancement* memento = find_enhancement(custodes, "Memento Moritoi", "Might of the Moritoi");
    EXPECT_FALSE(enhancement_bearer_problem(*memento, dread, dread.model_types.front().name))
        << *enhancement_bearer_problem(*memento, dread, dread.model_types.front().name);
}

TEST(D146_Corrections, AMemento_MoritoiDreadnoughtInACustodesRoster) {
    const Catalogue& c = catalogue_of("imperium_adeptus_custodes");
    const Faction& f = faction("imperium_adeptus_custodes");
    // A legal random Custodes roster, then the detachment and a Dreadnought with the Upgrade added.
    ArmyList l = random_roster_army(f, factions().resolve, 1, BattleSize::StrikeForce);
    for (ArmyUnit& u : l.units) u.enhancement.reset();
    l.roster->detachments = {"Might of the Moritoi"};
    l.roster->disposition = roster_dispositions(c, l.roster->army_faction,
                                                std::span<const std::string>(l.roster->detachments))
                                .front();
    l.units.push_back(unit_of(c, "Contemptor-Galatus Dreadnought"));
    l.units.back().enhancement = ArmyEnhancement{"Memento Moritoi", "Might of the Moritoi", std::nullopt};
    const std::vector<ArmyProblem> p = army_problems(l, f, factions().resolve, 5000);
    EXPECT_TRUE(with(p, "Memento Moritoi").empty()) << all(p);
    EXPECT_TRUE(with(p, "enhancement").empty()) << all(p);
}

// ==== D-146 section 3, 25.02 / 25.04: Towering Example ====

TEST(R25_04_ToweringExample, TheArmyFactionIsTheMusterRules) {
    for (const auto& [id, keyword] : {std::pair<std::string, std::string>{kTitanicus, "Adeptus Titanicus"},
                                      {kTraitoris, "Titanicus Traitoris"}}) {
        const Catalogue& c = catalogue_of(id);
        // M152 (D-154): and one allies rule (Freeblades, Dreadblades) after it, which muster_rule never returns.
        ASSERT_EQ(c.muster_rules.size(), 2u) << id;
        EXPECT_EQ(ally_rules(c).size(), 1u) << id;
        EXPECT_EQ(c.muster_rules[0].rule, "Towering Example");
        EXPECT_EQ(c.muster_rules[0].army_faction, keyword);
        EXPECT_TRUE(c.muster_rules[0].no_detachments);
        EXPECT_TRUE(c.muster_rules[0].warlord_without_character);
        EXPECT_EQ(c.muster_rules[0].disposition, ForceDisposition::TakeAndHold);
        EXPECT_EQ(army_faction_keywords(c).front(), keyword) << id;
        EXPECT_NE(muster_rule(c, lower(keyword)), nullptr);  // case-insensitive
        EXPECT_EQ(muster_rule(c, "Imperial Knights"), nullptr);
        EXPECT_TRUE(c.detachments.empty());
        // The Titans take the faction keyword from the catalogue's link (their shared file has none).
        const Datasheet warhound = sheet(kWarhound);
        EXPECT_TRUE(warhound.faction_keywords.empty());
        EXPECT_TRUE(has_keyword(offered_faction_keywords(c, kWarhound, warhound), keyword));
        EXPECT_EQ(roster_dispositions(c, keyword, {}), std::vector<ForceDisposition>{ForceDisposition::TakeAndHold});
    }
}

TEST(R25_04_ToweringExample, ATitanWarlordWithoutCharacterNoDetachmentTakeAndHold) {
    for (const std::string id : {kTitanicus, kTraitoris}) {
        SCOPED_TRACE(id);
        const Faction& f = faction(id);
        const ArmyList l = titan_roster(id);
        EXPECT_FALSE(has_keyword(sheet(kWarhound).keywords, "Character"));
        const std::vector<ArmyProblem> p = army_problems(l, f, factions().resolve);
        EXPECT_TRUE(p.empty()) << all(p);
        EXPECT_TRUE(unverified_limits(l, f, factions().resolve).empty());
    }
}

TEST(R25_04_ToweringExample, WhatTheRuleRefuses) {
    const Faction& f = faction(kTitanicus);
    const Catalogue& c = *f.loaded.data;
    const auto problems = [&](const ArmyList& l) { return army_problems(l, f, factions().resolve); };
    // A listed detachment: the Select Detachment Rules step is ignored.
    ArmyList l = titan_roster(kTitanicus);
    l.roster->detachments = {"Gladius Task Force"};
    EXPECT_EQ(with(problems(l), "25.04 (D-146): Towering Example").size(), 1u) << all(problems(l));
    // Another force disposition.
    l = titan_roster(kTitanicus);
    l.roster->disposition = ForceDisposition::PurgeTheFoe;
    EXPECT_EQ(with(problems(l), "D-146: Towering Example").size(), 1u) << all(problems(l));
    // A Warlord without the army faction keyword (a Knight ally).
    l = titan_roster(kTitanicus);
    l.units.push_back(unit_of(c, "Knight Paladin"));
    l.roster->warlord = ArmyWarlord{1, l.units[1].models.front().type};
    EXPECT_FALSE(with(problems(l), "25.04").empty()) << all(problems(l));
    EXPECT_TRUE(with(problems(l), "must be a CHARACTER").empty()) << all(problems(l));  // waived by the rule
    // An enhancement: there is no detachment to give one.
    l = titan_roster(kTitanicus);
    l.units[0].enhancement = ArmyEnhancement{"Artificer Armour", std::nullopt, std::nullopt};
    EXPECT_FALSE(problems(l).empty());
    // A Reaver over Strike Force's 2,000 points.
    l = titan_roster(kTitanicus);
    l.units[0] = unit_of(c, "Reaver Titan");
    l.roster->warlord = ArmyWarlord{0, l.units[0].models.front().type};
    EXPECT_EQ(with(problems(l), "25.03").size(), 1u) << all(problems(l));
    // Without the rule's army faction (no muster rule applies), a Titan is no CHARACTER and the army has no detachment.
    l = titan_roster(kTitanicus);
    l.roster->army_faction = "Imperium";
    EXPECT_FALSE(with(problems(l), "CHARACTER").empty()) << all(problems(l));
}

// ==== D-146 section 3: the Titans playable ====

TEST(D146_Titans, EveryTitanWithASourcedFootprintLoadsWithItsListData) {
    // M144 follow-up (D-146): all four footprints are Warhammer Warband's ovals (tools/hull_footprints.json).
    for (const char* path : {kWarhound, kReaver, kWarbringer, kWarlordTitan}) {
        SCOPED_TRACE(path);
        const Datasheet ds = sheet(path);
        ASSERT_TRUE(ds.list_building.has_value());
        ASSERT_EQ(ds.model_types.size(), 1u);
        EXPECT_TRUE(ds.model_types[0].base.hull);  // a hull's footprint (17.02), from tools/hull_footprints.json
        const std::optional<ArmyUnit> u = default_unit(ds, path);
        ASSERT_TRUE(u.has_value());
    }
    EXPECT_EQ(unit_points(sheet(kWarhound), *default_unit(sheet(kWarhound), kWarhound), 0), 1100);
    const Datasheet warbringer = sheet(kWarbringer);
    EXPECT_EQ(unit_points(warbringer, *default_unit(warbringer, kWarbringer), 0), 2600);  // over every battle size
    const Base hound = sheet(kWarhound).model_types[0].base;  // a copy: a reference into the temporary would dangle
    EXPECT_EQ(hound.shape, BaseShape::Oval);
    EXPECT_FLOAT_EQ(hound.length_mm, 216.0f);  // 8.5 x 7 in
    EXPECT_FLOAT_EQ(hound.diameter_mm, 178.0f);
    // The Warhound's two arm weapons (BSData's "min 2, max 2" group, read as two slots).
    const Datasheet warhound = sheet(kWarhound);
    const ModelWargear& w = warhound.list_building->wargear.front();
    ASSERT_EQ(w.slots.size(), 2u);
    EXPECT_EQ(w.slots[0].name, "Weapons 1");
    EXPECT_EQ(w.slots[1].name, "Weapons 2");
    EXPECT_EQ(w.slots[0].options.size(), w.slots[1].options.size());
    // Their defaults are the model's own two (BSData's default weapons), not the group's one default twice.
    EXPECT_EQ(w.slots[0].default_option, std::optional<std::string>("Warhound vulcan mega-bolter"));
    EXPECT_EQ(w.slots[1].default_option, std::optional<std::string>("Warhound plasma blastgun"));
}

TEST(D146_Titans, AWarhoundArmyStartsAGame) {
    const ArmyList titans = titan_roster(kTitanicus);
    const Faction& tyranids = faction("tyranids");
    const ArmyList bugs = random_roster_army(tyranids, factions().resolve, 3, BattleSize::StrikeForce);
    const std::vector<Faction> two{faction(kTitanicus), tyranids};
    const Json scenario = custom_battle_scenario(titans, bugs, Side::A, two, factions().resolve);
    GameState gs = build_game_state(scenario, factions().resolve);
    const auto warhound = std::find_if(gs.units.begin(), gs.units.end(),
                                       [](const Unit& u) { return u.name == "Warhound Titan"; });
    ASSERT_NE(warhound, gs.units.end());
    EXPECT_EQ(warhound->models.size(), 1u);
    EXPECT_NO_THROW((void)start_game(gs));
}

TEST(D146_Titans, ATitanicusArmyPlaysTheMissionPackAsTakeAndHold) {
    // The soak found it: the mission-pack battle's disposition check (D-141) read the detachments' dispositions only.
    const Faction& f = faction(kTitanicus);
    const ArmyList titans = titan_roster(kTitanicus);
    EXPECT_FALSE(disposition_problem(titans, f, ForceDisposition::TakeAndHold));
    ArmyList other = titans;
    other.roster->disposition.reset();
    EXPECT_FALSE(disposition_problem(other, f, ForceDisposition::TakeAndHold));
    const std::optional<std::string> refused = disposition_problem(other, f, ForceDisposition::PurgeTheFoe);
    ASSERT_TRUE(refused.has_value());
    EXPECT_EQ(*refused, "D-146: Towering Example: the army's force disposition is Take and Hold, not Purge the Foe (the "
                        "Companion's step 1)");
    // A mission-pack battle against a random Tyranids roster builds.
    const Faction& tyranids = faction("tyranids");
    const ArmyList bugs = random_roster_army(tyranids, factions().resolve, 3, BattleSize::StrikeForce);
    const MissionMatrix matrix =
        parse_mission_matrix(read_json_file(repo_root() / "data/missions/matrix.json"), "data/missions/matrix.json");
    MissionPackChoice pack;
    pack.dispositions = {ForceDisposition::TakeAndHold, *bugs.roster->disposition};
    const std::vector<std::string>* layouts = matchup_layouts(matrix, pack.dispositions[0], pack.dispositions[1]);
    ASSERT_NE(layouts, nullptr);
    pack.layout = layouts->front();
    const std::vector<Faction> two{f, tyranids};
    GameState gs = build_game_state(mission_pack_battle_scenario(titans, bugs, two, factions().resolve, pack),
                                    factions().resolve,
                                    [](const std::string& file) { return read_json_file(repo_root() / file); });
    EXPECT_NO_THROW((void)start_game(gs));
}

TEST(D146_Titans, ATitanicusRosterIsDrawnAtStrikeForceOnly) {
    for (const std::string id : {kTitanicus, kTraitoris}) {
        SCOPED_TRACE(id);
        const Faction& f = faction(id);
        EXPECT_FALSE(unmusterable_reason(f).has_value());
        EXPECT_FALSE(undrawable_reason(f, factions().resolve, BattleSize::StrikeForce).has_value());
        const std::optional<std::string> incursion = undrawable_reason(f, factions().resolve, BattleSize::Incursion);
        ASSERT_TRUE(incursion.has_value());
        EXPECT_NE(incursion->find("25.03 (D-146): no datasheet that may be the Warlord"), std::string::npos) << *incursion;
        EXPECT_NE(incursion->find("Warhound Titan, 1100"), std::string::npos) << *incursion;
        for (std::uint64_t seed = 1; seed <= 3; ++seed) {
            const ArmyList l = random_roster_army(f, factions().resolve, seed, BattleSize::StrikeForce);
            EXPECT_TRUE(l.roster->detachments.empty());
            EXPECT_EQ(l.roster->disposition, ForceDisposition::TakeAndHold);
            ASSERT_TRUE(l.roster->warlord.has_value());
            EXPECT_EQ(sheet(l.units[l.roster->warlord->unit].unit_file).name, "Warhound Titan");
            const std::vector<ArmyProblem> p = army_problems(l, f, factions().resolve);
            EXPECT_TRUE(p.empty()) << all(p);
        }
    }
}

TEST(D146_Titans, EveryCatalogueCanBeMustered) {
    // Replaces D144_RandomRoster's "only the two Titanicus catalogues can't be mustered": Towering Example musters them.
    for (const Faction& f : factions().all) {
        EXPECT_FALSE(unmusterable_reason(f).has_value()) << f.id << ": " << *unmusterable_reason(f);
    }
}

// ==== D-146 section 4: Devoted of Ynnead's Warlord by datasheet ids ====

TEST(D146_YnneadWarlord, TheErrorNamesTheDatasheetsByTheirIds) {
    const Catalogue& c = catalogue_of("aeldari_craftworlds");
    const Detachment* ynnead = find_detachment(c, "Devoted of Ynnead");
    ASSERT_NE(ynnead, nullptr);
    const auto e = std::find_if(ynnead->errors.begin(), ynnead->errors.end(),
                                [&](const DetachmentError& x) { return x.on == ynnead->name; });
    ASSERT_NE(e, ynnead->errors.end());
    std::vector<std::string> ids = e->warlord_in;
    std::sort(ids.begin(), ids.end());
    EXPECT_EQ(ids, (std::vector<std::string>{"68fb-4b6f-2bf8-7105", "ada5-25ce-d5d5-4ccb"}));
    std::set<std::string> names;
    for (const std::string& id : ids) {
        for (const CatalogueDatasheet& d : c.datasheets) {
            if (d.id == id) names.insert(d.name);
        }
    }
    EXPECT_EQ(names, (std::set<std::string>{"Yvraine", "The Yncarne"}));
}

TEST(D146_YnneadWarlord, MetByTheWarlordsDatasheetNotItsName) {
    const Catalogue& c = catalogue_of("aeldari_craftworlds");
    ArmyList l{"CW", "aeldari_craftworlds", {}, BattleSize::StrikeForce, std::nullopt};
    for (const char* name : {"Yvraine", "The Yncarne", "Farseer"}) l.units.push_back(unit_of(c, name));
    l.roster = ArmyRoster{"Aeldari", {"Devoted of Ynnead"}, std::nullopt, ArmyWarlord{2, "Farseer"}};
    Datasheet yvraine = sheet(l.units[0].unit_file);
    const Datasheet yncarne = sheet(l.units[1].unit_file);
    const Datasheet farseer = sheet(l.units[2].unit_file);
    std::vector<const Datasheet*> sheets{&yvraine, &yncarne, &farseer};
    const std::string error = "the Devoted of Ynnead detachment: You must select Yvraine or the Yncarne as Warlord";
    EXPECT_EQ(with(muster_problems(l, c, sheets), error).size(), 1u) << all(muster_problems(l, c, sheets));
    l.roster->warlord = ArmyWarlord{0, yvraine.model_types.front().name};
    EXPECT_TRUE(with(muster_problems(l, c, sheets), error).empty()) << all(muster_problems(l, c, sheets));
    l.roster->warlord = ArmyWarlord{1, yncarne.model_types.front().name};
    EXPECT_TRUE(with(muster_problems(l, c, sheets), error).empty()) << all(muster_problems(l, c, sheets));
    // By id: a datasheet renamed still meets it (D-141's substring match read the name).
    yvraine.name = "Daughter of Shadows";
    l.roster->warlord = ArmyWarlord{0, yvraine.model_types.front().name};
    EXPECT_TRUE(with(muster_problems(l, c, sheets), error).empty()) << all(muster_problems(l, c, sheets));
}

TEST(D146_YnneadWarlord, ARandomRosterWithTheDetachmentPicksItsWarlordById) {
    // D-144's copy of the substring match is gone: a random roster with Devoted of Ynnead leads with Yvraine or the
    // Yncarne, found by the error's datasheet ids.
    const Faction& f = faction("aeldari_craftworlds");
    const Catalogue& c = *f.loaded.data;
    const std::vector<std::string> ids{"68fb-4b6f-2bf8-7105", "ada5-25ce-d5d5-4ccb"};
    // Seeds 144 and 482 are the first two of seeds 1-3000 that draw the detachment: it needs the army faction Ynnari too
    // (Yvraine's and the Yncarne's only faction keyword), drawn one time in four among the others.
    for (const std::uint64_t seed : {144u, 482u}) {
        SCOPED_TRACE(seed);
        const ArmyList l = random_roster_army(f, factions().resolve, seed, BattleSize::StrikeForce);
        ASSERT_NE(std::find(l.roster->detachments.begin(), l.roster->detachments.end(), "Devoted of Ynnead"),
                  l.roster->detachments.end());
        EXPECT_EQ(l.roster->army_faction, "Ynnari");
        ASSERT_TRUE(l.roster->warlord.has_value());
        const CatalogueDatasheet* w = offered_at(c, l.units[l.roster->warlord->unit].unit_file);
        ASSERT_NE(w, nullptr);
        EXPECT_NE(std::find(ids.begin(), ids.end(), w->id), ids.end()) << w->name;
        EXPECT_TRUE(army_problems(l, f, factions().resolve).empty()) << all(army_problems(l, f, factions().resolve));
    }
}

// ==== D-146 section 5: legality unverified ====

TEST(D146_Unverified, AnAssignedAgentInASpaceMarineArmyIsANoteNotAProblem) {
    const Faction& f = faction("imperium_space_marines");
    const Catalogue& c = *f.loaded.data;
    // The note's form, for a limit still unknown: a copy of the catalogue with this one unread again.
    Catalogue unread = c;
    for (CategoryLimit& limit : unread.category_limits) {
        if (limit.category != "Assigned Agents - Character") continue;
        limit.conditional.reset();
        limit.unknown = "a modifier's conditions depend on the army's other units (D-139)";
    }
    const auto agent_notes = [&unread](const ArmyList& list) {
        std::vector<Datasheet> held;
        for (const ArmyUnit& u : list.units) held.push_back(sheet(u.unit_file));
        std::vector<const Datasheet*> ptrs;
        for (const Datasheet& d : held) ptrs.push_back(&d);
        return with(unverified_limits(list, unread, ptrs), "'Assigned Agents - Character'");
    };
    // A random list with no Assigned Agents CHARACTER of its own (seed 2 had none until M201's loading datasheets).
    ArmyList l;
    for (std::uint64_t seed = 2;; ++seed) {
        ASSERT_LT(seed, 64u);
        l = random_roster_army(f, factions().resolve, seed, BattleSize::StrikeForce);
        if (agent_notes(l).empty()) break;
    }
    for (const ArmyUnit& u : l.units) {
        ASSERT_NE(sheet(u.unit_file).name, "Inquisitor Greyfax");
    }
    const std::vector<ArmyProblem> before = army_problems(l, f, factions().resolve, 5000);
    ASSERT_TRUE(before.empty()) << all(before);
    const std::vector<ArmyProblem> none = unverified_limits(l, f, factions().resolve);
    for (const ArmyProblem& n : none) EXPECT_EQ(n.reason.find("Assigned Agents"), std::string::npos) << n.reason;
    l.units.push_back(unit_of(c, "Inquisitor Greyfax"));  // an Assigned Agents CHARACTER with list data
    // M152 (D-154): BSData's conditions are read, so the limit is checked and there is no note; the note's form is kept
    // for a limit still unknown (the copy above).
    EXPECT_TRUE(with(unverified_limits(l, f, factions().resolve), "Assigned Agents").empty());
    const std::vector<ArmyProblem> agents = agent_notes(l);
    ASSERT_EQ(agents.size(), 1u) << all(agents);
    EXPECT_EQ(agents[0].unit, l.units.size() - 1);
    EXPECT_EQ(agents[0].reason,
              "25.04 (D-146): legality unverified: BSData's 'Assigned Agents - Character' limit depends on the army's "
              "other units (D-139); its 1 unit here isn't checked");
    // Not a problem: the list is still legal.
    EXPECT_TRUE(with(army_problems(l, f, factions().resolve, 5000), "Assigned Agents").empty());
    // A format-1 list has none.
    ArmyList format1 = l;
    format1.roster.reset();
    EXPECT_TRUE(unverified_limits(format1, f, factions().resolve).empty());
}

TEST(D146_Unverified, EveryUnknownLimitIsAnAllyCap) {
    // D-146 section 5 (correcting D-139's "the Knights' War Dog share"): the 101 unknown limits are all ally caps.
    // M152 (D-154): each is now read from BSData's conditions (`conditional`), none is unknown.
    std::size_t unknown = 0;
    std::size_t conditional = 0;
    for (const Faction& f : factions().all) {
        for (const CategoryLimit& limit : f.loaded.data->category_limits) {
            if (limit.unknown) ++unknown;
            if (!limit.conditional) continue;
            ++conditional;
            const std::string& k = limit.category;
            const bool ally = k.rfind("Assigned Agents", 0) == 0 || k == "Faction: Imperial Knights" ||
                              k.find("War Dog") != std::string::npos || k.find("Abhorrent") != std::string::npos ||
                              k.find("Acastus") != std::string::npos || k.find("Cerastus") != std::string::npos ||
                              k.find("Daemon") != std::string::npos || k.find("Khorne") != std::string::npos ||
                              k.find("Nurgle") != std::string::npos || k.find("Tzeentch") != std::string::npos ||
                              k.find("Slaanesh") != std::string::npos;
            EXPECT_TRUE(ally) << f.id << ": " << k;
        }
    }
    EXPECT_EQ(unknown, 0u);
    EXPECT_EQ(conditional, 101u);
}

// ==== D-146 section 6: 25.04's two halves ====

TEST(R25_04_FactionKeywordHalf, EveryUnofferedDatasheetWithAnArmyFactionKeywordIsRuledOut) {
    // "You can only select units with your faction keyword and units available to your army faction." The catalogue's
    // offer is both halves less the restrictions BSData encodes: every datasheet file with one of a catalogue's army
    // faction keywords that it doesn't offer either carries another army faction keyword of its own catalogue (another
    // chapter's, a Legion's: 25.04's "all restrictions") or matches only a secondary army faction keyword D-140 derives
    // (Drukhari's Asuryani, the Chaos Daemons' and Chaos Knights' Heretic Astartes), which isn't the army's.
    struct File {
        std::string path;
        std::vector<std::string> factions;
        bool added = false;
    };
    std::set<std::string> added;  // the names of the datasheets an add_datasheet correction writes (D-251)
    const Json table = Json::parse(std::ifstream(repo_root() / "tools/bsdata_corrections.json"));
    for (const Json& c : table.at("corrections")) {
        if (c.at("kind") == "add_datasheet") added.insert(c.at("expect").get<std::string>());
    }
    std::vector<File> files;
    for (const auto& dir : std::filesystem::directory_iterator(repo_root() / "data/units")) {
        if (!dir.is_directory()) continue;
        for (const auto& f : std::filesystem::directory_iterator(dir.path())) {
            if (f.path().extension() != ".json") continue;
            std::ifstream in(f.path());
            const Json j = Json::parse(in);
            File x{std::filesystem::relative(f.path(), repo_root()).generic_string(), {}, added.count(j.value("name", "")) != 0};
            for (const Json& k : j.value("faction_keywords", Json::array())) x.factions.push_back(lower(k.get<std::string>()));
            files.push_back(std::move(x));
        }
    }
    std::set<std::string> every_army_faction;  // every catalogue's army faction keywords
    for (const Faction& f : factions().all) {
        for (const std::string& k : army_faction_keywords(*f.loaded.data)) every_army_faction.insert(lower(k));
    }
    std::size_t ruled_out = 0;
    for (const Faction& f : factions().all) {
        const Catalogue& c = *f.loaded.data;
        std::vector<std::string> own;
        for (const std::string& k : army_faction_keywords(c)) own.push_back(lower(k));
        if (own.empty()) continue;
        for (const File& x : files) {
            const bool matches = std::any_of(x.factions.begin(), x.factions.end(), [&](const std::string& k) {
                return std::find(own.begin(), own.end(), k) != own.end();
            });
            if (!matches || offered_at(c, x.path) != nullptr) continue;
            // M221 (D-251): a datasheet the corrections table adds (Sir Hekhtur) is offered by no catalogue on purpose.
            if (x.added) continue;
            ++ruled_out;
            const bool other_faction = std::any_of(x.factions.begin(), x.factions.end(), [&](const std::string& k) {
                return every_army_faction.count(k) != 0 && std::find(own.begin(), own.end(), k) == own.end();
            });
            const bool secondary_only = std::find(x.factions.begin(), x.factions.end(), own.front()) == x.factions.end();
            EXPECT_TRUE(other_faction || secondary_only) << c.name << ": " << x.path;
        }
    }
    EXPECT_GT(ruled_out, 0u);
}

// D-081 / M144 (D-146): a Warhound Titan (a 280 x 200 mm oval) has a spot in its deployment zone on every layout a Take
// and Hold army can meet, as either side: on Sweeping Engagement's take_and_hold_vs_disruption_1 only turned along the
// edge (the deployment scan's second pass), since its 11" length doesn't fit across the 8" strip and the walls.
TEST(D146_Titans, AWarhoundCanBeSetUpOnEveryTakeAndHoldLayout) {
    const Faction& f = faction(kTitanicus);
    const ArmyList titans = titan_roster(kTitanicus);
    const Faction& tyranids = faction("tyranids");
    const MissionMatrix matrix =
        parse_mission_matrix(read_json_file(repo_root() / "data/missions/matrix.json"), "data/missions/matrix.json");
    int layouts_built = 0;
    for (const ForceDisposition d : kForceDispositions) {
        ArmyList bugs = random_roster_army(tyranids, factions().resolve, 3, BattleSize::StrikeForce);
        bugs.roster.reset();  // a format-1 list takes any disposition
        for (int side = 0; side < 2; ++side) {
            MissionPackChoice pack;
            pack.dispositions = side == 0 ? std::array{ForceDisposition::TakeAndHold, d}
                                          : std::array{d, ForceDisposition::TakeAndHold};
            const std::vector<std::string>* layouts = matchup_layouts(matrix, pack.dispositions[0], pack.dispositions[1]);
            ASSERT_NE(layouts, nullptr);
            for (const std::string& l : *layouts) {
                SCOPED_TRACE(l + " side " + std::to_string(side));
                pack.layout = l;
                const std::vector<Faction> two{f, tyranids};
                const Json sc = side == 0 ? mission_pack_battle_scenario(titans, bugs, two, factions().resolve, pack)
                                          : mission_pack_battle_scenario(bugs, titans, two, factions().resolve, pack);
                EXPECT_NO_THROW((void)build_game_state(
                    sc, factions().resolve, [](const std::string& file) { return read_json_file(repo_root() / file); }));
                ++layouts_built;
            }
        }
    }
    EXPECT_EQ(layouts_built, 30);  // the five dispositions' three layouts against Take and Hold, as either side
}
