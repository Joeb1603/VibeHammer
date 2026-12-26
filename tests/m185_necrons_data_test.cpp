// M185 (D-211): the Necrons datasheets' data (batch 4.4, D-210's rows "M185"): the Triarch Stalker's sourced footprint
// (the Seraptek Heavy Construct and the Convergence of Dominion have none: data absences), list building for the
// datasheets the fetch tool's fourth pass reads (Crusade-only upgrades skipped, points stepped by model count, models
// equipped identically, the Plasmacyte's group), the Ghost Ark's and Night Scythe's transport capacities (X12), the
// Transcendent C'tan's enhancement bar (X11), TRIARCH on the Triarch Praetorians, Pantheon of Woe's four Necrodermal
// Bindings, the Canoptek Tomb Crawlers' second model type (X13) and the six records: C'tan Shard, Weapon Sentinels,
// Ancient Cover, Terrifying Monstrosity, Damaged: 1-9 wounds remaining and Targeting Relay, each tested as AR_<Rule>.

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/data/army_list.hpp"
#include "core/data/catalogue.hpp"
#include "core/data/datasheet.hpp"
#include "core/data/faction_index.hpp"
#include "core/data/load_error.hpp"
#include "core/data/muster.hpp"
#include "core/data/random_unit.hpp"
#include "core/data/rules_inventory.hpp"
#include "core/data/scenario_loader.hpp"
#include "core/engine/internal.hpp"
#include "core/model/transport.hpp"
#include "core/rules/attacks.hpp"
#include "core/rules/characteristics.hpp"
#include "core/rules/record_effects.hpp"
#include "core/serialization/json.hpp"
#include "core/state/game_state.hpp"
#include "core/state/rule_record.hpp"
#include "core/state/transports.hpp"
#include "core/state/triggered_rules.hpp"
#include "support/army_rules_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using wh40k::test::attack_profile;
using wh40k::test::repo_root;
using wh40k::test::small_battle;
using wh40k::test::tyranids_strike_force;
using wh40k::test::unit_json;
using wh40k::test::unit_with;
using Json = nlohmann::json;

namespace {

const std::string kNecrons = "necrons";
const std::string kSeraptek = "data/units/necrons/seraptek_heavy_construct.json";
const std::string kConvergence = "data/units/necrons/convergence_of_dominion.json";

// ---- the factions: every catalogue's ----

struct Factions {
    std::vector<Faction> all;
    DatasheetResolver resolve;
};

const Factions& factions() {
    static const Factions f = [] {
        Factions out;
        const auto root = repo_root();
        out.resolve = caching_datasheet_resolver(root);
        for (const FactionIndexEntry& e : faction_index(root, load_factions(root))) out.all.push_back(catalogue_faction(root, e));
        return out;
    }();
    return f;
}

const Faction& necrons() {
    const Faction* f = find_faction(factions().all, kNecrons);
    if (f == nullptr) throw DataError("no faction necrons");
    return *f;
}
const Catalogue& catalogue() { return *necrons().loaded.data; }

std::string path_of(const std::string& name) {
    const CatalogueDatasheet* d = find_offered(catalogue(), name);
    if (d == nullptr || !d->path) throw DataError("no datasheet " + name);
    return *d->path;
}
Datasheet sheet(const std::string& name) { return factions().resolve(path_of(name)); }

// The two datasheets without a sourced footprint (D-211 section 1) read with a stand-in base, for the tests of their
// records only (the real files stay refused: data absences).
const DatasheetResolver& resolver() {
    static const DatasheetResolver r = [](const std::string& path) {
        if (path != kSeraptek && path != kConvergence) return factions().resolve(path);
        Json j = read_json_file(repo_root() / path);
        for (Json& t : j.at("model_types")) {
            if (t.at("base").is_null()) {
                t["base"] = path == kSeraptek ? Json{{"shape", "oval"}, {"diameter_mm", 150.0}, {"length_mm", 200.0}}
                                              : Json{{"shape", "round"}, {"diameter_mm", 60.0}};
            }
        }
        return parse_datasheet(j);
    };
    return r;
}

// The datasheet's default unit (default_unit), or each model type's minimum with its default weapons.
ArmyUnit unit_of(const std::string& name) {
    const std::string path = path_of(name);
    const Datasheet ds = resolver()(path);
    if (std::optional<ArmyUnit> u = default_unit(ds, path)) return *u;
    ArmyUnit u;
    u.unit_file = path;
    for (const ModelTypeSheet& t : ds.model_types) {
        if (t.min > 0) u.models.push_back(ArmyModelGroup{t.name, t.min, t.default_weapons});
    }
    if (u.models.empty()) u.models.push_back(ArmyModelGroup{ds.model_types.front().name, 1, ds.model_types.front().default_weapons});
    return u;
}

Json scenario_unit(const ArmyUnit& u, float x) {
    std::vector<wh40k::test::ModelsJson> models;
    for (const ArmyModelGroup& g : u.models) models.push_back({g.type, g.count, g.weapons});
    Json j = unit_json("", models, x);
    j["unit_file"] = u.unit_file;
    return j;
}

// A Strike Force roster of Awakened Dynasty, an Overlord its Warlord, and `units`.
ArmyList roster_with(const std::vector<ArmyUnit>& units) {
    const Catalogue& c = catalogue();
    ArmyList l{"M185", kNecrons, {unit_of("Overlord")}, BattleSize::StrikeForce, std::nullopt};
    const std::vector<std::string> dets{"Awakened Dynasty"};
    l.roster = ArmyRoster{army_faction_keywords(c).front(), dets,
                          available_dispositions(c, std::span<const std::string>(dets)).front(),
                          ArmyWarlord{0, l.units[0].models.front().type}};
    for (const ArmyUnit& u : units) l.units.push_back(u);
    return l;
}

// Side A the Necrons units (army rules on), side B the stock Tyranids' Termagants.
GameState battle_of(const std::vector<ArmyUnit>& units, float spacing = 14.0f) {
    std::vector<Json> a;
    float x = 10.0f;
    for (const ArmyUnit& u : units) {
        a.push_back(scenario_unit(u, x));
        x += spacing;
    }
    const Json gants =
        unit_json("tyranids/termagants.json", {{"Termagants", 10, {"Fleshborer", "Chitinous claws and teeth"}}}, 30.0f);
    Json scenario = small_battle(a, {gants});
    scenario["points_limit"] = 2000;
    scenario["sides"]["A"]["deployment_zone"]["depth_in"] = 20;
    add_army_rules(scenario, roster_with(units), tyranids_strike_force(), factions().all, resolver());
    return build_game_state(scenario, resolver());
}

GameState battle(const std::vector<std::string>& names, float spacing = 14.0f) {
    std::vector<ArmyUnit> units;
    for (const std::string& n : names) units.push_back(unit_of(n));
    return battle_of(units, spacing);
}

// ---- the records ----

Json record_json(const std::string& file) { return read_json_file(repo_root() / "data/rules/necrons" / (file + ".json")); }
RuleRecord parsed(const std::string& file) { return parse_rule_record(record_json(file), file); }

std::optional<std::uint32_t> record_with_hash(const GameState& gs, const std::string& name, const std::string& hash) {
    for (std::uint32_t i = 0; i < gs.army_rules->records.size(); ++i) {
        const RuleRecord& r = gs.army_rules->records[i];
        if (r.key.name == name && r.hash == hash) return i;
    }
    return std::nullopt;
}

// The record of `file`, attached to side A's unit `unit_name`.
std::uint32_t attached_to(const GameState& gs, const std::string& file, const std::string& unit_name) {
    const Json j = record_json(file);
    const auto i = record_with_hash(gs, j.at("source").at("name").get<std::string>(),
                                    j.at("source").at("hash").get<std::string>());
    if (!i) throw std::logic_error("no record " + file);
    for (const RecordAttachment& a : gs.army_rules->attachments) {
        if (a.record != *i || !a.unit) continue;
        const Unit* u = gs.find_unit(*a.unit);
        if (u != nullptr && u->side == Side::A && u->name == unit_name) return *i;
    }
    throw std::logic_error(file + " is not attached to " + unit_name);
}

// The check every record of the milestone gets: with its datasheet's unit in a Necrons army, the inventory lists the
// rule as applied by its record, and the record attaches to that unit.
void expect_attaches(const std::string& file, const std::string& datasheet) {
    const Json j = record_json(file);
    EXPECT_EQ(Json(parse_rule_record(j, file)), j);
    const GameState gs = battle({datasheet});
    const std::string name = j.at("source").at("name").get<std::string>();
    const std::string hash = j.at("source").at("hash").get<std::string>();
    const auto r = std::find_if(gs.army_rules->sides[0].rules.begin(), gs.army_rules->sides[0].rules.end(),
                                [&](const InventoryRule& x) { return x.key.name == name && x.hash == hash; });
    ASSERT_NE(r, gs.army_rules->sides[0].rules.end());
    EXPECT_TRUE(r->status == RuleStatus::Record || r->status == RuleStatus::HandWritten) << r->reason;
    EXPECT_NO_THROW((void)attached_to(gs, file, datasheet));
}

const AttackContext kShooting{AttackType::Shooting};
const AttackContext kFighting{AttackType::Fighting};

Position pos(float x_in, float y_in) { return Position{wh40k::test::in(x_in), wh40k::test::in(y_in), 0.0f}; }
void line_at(Unit& u, float x_in, float y_in) {
    for (std::size_t i = 0; i < u.models.size(); ++i) u.models[i].position = pos(x_in + 2.5f * static_cast<float>(i), y_in);
}

bool has(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }
bool any_problem(const std::vector<ArmyProblem>& ps, const std::string& part) {
    return std::any_of(ps.begin(), ps.end(), [&](const ArmyProblem& p) { return has(p.reason, part); });
}

}  // namespace

// ==== 17.02: the footprints (D-211 section 1) ====

TEST(D211_Footprints, TheTriarchStalkerLoadsWithItsSourcedHull) {
    const Datasheet ds = sheet("Triarch Stalker");
    ASSERT_EQ(ds.model_types.size(), 1u);
    EXPECT_EQ(ds.model_types.front().base.shape, BaseShape::Round);  // a footprint of equal sides is round
    EXPECT_FLOAT_EQ(ds.model_types.front().base.diameter_mm, 130.0f);
}

TEST(D211_Footprints, TheSeraptekAndTheConvergenceStillHaveNone) {
    // Data absences (D-211 section 1): no size found; their files stay refused at load.
    for (const std::string& path : {kSeraptek, kConvergence}) {
        SCOPED_TRACE(path);
        EXPECT_THROW((void)load_datasheet(repo_root() / path), DataError);
    }
}

// ==== D-079: list building (D-211 section 2) ====

TEST(D211_ListBuilding, EveryNecronsDatasheetThatLoadsHasListBuildingButTheCrucibles) {
    // The Crucible's (D-178: out) keep BSData's Crucible-only points; the Triarchal Overseer doesn't load.
    std::vector<std::string> without;
    for (const CatalogueDatasheet& d : catalogue().datasheets) {
        if (!d.path) continue;
        try {
            const Datasheet ds = factions().resolve(*d.path);
            if (!ds.list_building) without.push_back(*d.path);
        } catch (const DataError&) {
            // the two datasheets without a footprint (D211_Footprints)
        }
    }
    std::sort(without.begin(), without.end());
    EXPECT_EQ(without, (std::vector<std::string>{"data/units/necrons/dynastic_conqueror_crucible.json",
                                                 "data/units/necrons/hyperscientist_crucible.json"}));
}

TEST(D211_ListBuilding, ImmortalsAreEquippedIdentically) {
    const Datasheet ds = sheet("Immortals");
    ASSERT_TRUE(ds.list_building);
    const ModelWargear* w = ds.list_building->find_wargear("Immortal");
    ASSERT_NE(w, nullptr);
    ASSERT_EQ(w->slots.size(), 1u);
    EXPECT_TRUE(w->slots.front().identical);
    ArmyUnit u;
    u.unit_file = path_of("Immortals");
    u.models = {{"Immortal", 5, {"Close combat weapon", "Gauss blaster"}}};
    EXPECT_TRUE(unit_problems(ds, u).empty());
    u.models = {{"Immortal", 3, {"Close combat weapon", "Gauss blaster"}},
                {"Immortal", 2, {"Close combat weapon", "Tesla carbine"}}};
    const std::vector<std::string> p = unit_problems(ds, u);
    ASSERT_EQ(p.size(), 1u);
    EXPECT_TRUE(has(p.front(), "D-211: every model takes the same option of slot 'Weapons'")) << p.front();
    // Random units keep the first model's option.
    detail::SplitMix64 rng(185);
    for (int i = 0; i < 40; ++i) {
        const std::optional<ArmyUnit> r = detail::random_unit(ds, path_of("Immortals"), rng);
        ASSERT_TRUE(r);
        EXPECT_EQ(r->models.size(), 1u);
        EXPECT_TRUE(unit_problems(ds, *r).empty());
    }
}

TEST(D211_ListBuilding, TheAggressorSergeantIsEquippedAsTheAggressors) {
    // "All models in this unit must be equipped identically" binds every model type with a slot of that name: the
    // Sergeant's "Weapon Option" (not itself marked) takes the Aggressors' option, by name (its flamestorm gauntlets
    // are a profile of its own). Codex's review of PR 190.
    const std::string file = "data/units/imperium_space_marines/aggressor_squad.json";
    const Datasheet ds = resolver()(file);
    ASSERT_TRUE(ds.list_building);
    const std::vector<std::string> flame{"Twin power fist", "Flamestorm Gauntlets"};
    const std::vector<std::string> sgt_flame{"Twin power fist", "Flamestorm Gauntlets (Aggressor Sergeant)"};
    const std::vector<std::string> bolt{"Twin power fist", "Fragstorm grenade launcher", "Auto Boltstorm Gauntlets"};
    ArmyUnit u;
    u.unit_file = file;
    u.models = {{"Aggressor Sergeant", 1, sgt_flame}, {"Aggressors", 2, flame}};
    EXPECT_TRUE(unit_problems(ds, u).empty());
    u.models = {{"Aggressor Sergeant", 1, bolt}, {"Aggressors", 2, bolt}};
    EXPECT_TRUE(unit_problems(ds, u).empty());
    u.models = {{"Aggressor Sergeant", 1, bolt}, {"Aggressors", 2, flame}};
    const std::vector<std::string> p = unit_problems(ds, u);
    ASSERT_EQ(p.size(), 1u);
    EXPECT_TRUE(has(p.front(), "D-211: every model takes the same option of slot 'Weapon Option'")) << p.front();
    detail::SplitMix64 rng(190);
    for (int i = 0; i < 40; ++i) {
        const std::optional<ArmyUnit> r = detail::random_unit(ds, file, rng);
        ASSERT_TRUE(r);
        EXPECT_TRUE(unit_problems(ds, *r).empty()) << i;
    }
}

TEST(D211_ListBuilding, LychguardAreEquippedIdentically) {
    const Datasheet ds = sheet("Lychguard");
    ASSERT_TRUE(ds.list_building);
    const ModelWargear* w = ds.list_building->find_wargear("Lychguard");
    ASSERT_NE(w, nullptr);
    EXPECT_TRUE(std::any_of(w->slots.begin(), w->slots.end(), [](const WargearSlot& s) { return s.identical; }));
}

TEST(D211_ListBuilding, LokhustHeavyDestroyersPointsStepByModels) {
    const Datasheet ds = sheet("Lokhust Heavy Destroyers");
    ASSERT_TRUE(ds.list_building);
    std::map<int, int> points;
    for (const PointsBracket& b : ds.list_building->points) points[b.min_models] = b.points;
    EXPECT_EQ(points, (std::map<int, int>{{1, 50}, {2, 100}, {3, 165}}));
}

TEST(D211_ListBuilding, TheCharactersWithACrusadeUpgradeAreBuilt) {
    for (const char* name : {"Overlord", "Technomancer", "Catacomb Command Barge"}) {
        SCOPED_TRACE(name);
        const Datasheet ds = sheet(name);
        ASSERT_TRUE(ds.list_building);
        const std::optional<ArmyUnit> u = default_unit(ds, path_of(name));
        ASSERT_TRUE(u);
        EXPECT_TRUE(unit_problems(ds, *u).empty());
    }
}

TEST(D211_ListBuilding, TheCanoptekTombCrawlersLoadWithTwoModelTypes) {
    // X13: BSData's second "Tomb Crawler w/ twin gauss reaper" renamed by the corrections table (its isolator option).
    const Datasheet ds = sheet("Canoptek Tomb Crawlers");
    ASSERT_EQ(ds.model_types.size(), 2u);
    EXPECT_NE(ds.model_types[0].name, ds.model_types[1].name);
    ASSERT_TRUE(ds.list_building);
    const std::optional<ArmyUnit> u = default_unit(ds, path_of("Canoptek Tomb Crawlers"));
    ASSERT_TRUE(u);
    EXPECT_TRUE(unit_problems(ds, *u).empty());
}

// ==== Keywords and enhancements (D-211 section 3) ====

TEST(D211_Keywords, TheTriarchPraetoriansAreTriarch) {
    const Datasheet ds = sheet("Triarch Praetorians");
    EXPECT_TRUE(std::any_of(ds.keywords.begin(), ds.keywords.end(), [](const std::string& k) { return k == "Triarch"; }));
}

TEST(D211_Enhancements, PantheonOfWoeHasTheFourNecrodermalBindings) {
    std::map<std::string, int> got;
    for (const Enhancement* e : enhancements_of(catalogue(), "Pantheon of Woe")) got[e->name] = e->points;
    EXPECT_EQ(got.at("Singularity Matrix"), 45);
    EXPECT_EQ(got.at("Quantum Goad"), 45);
    EXPECT_EQ(got.at("Animus Damper"), 35);
    EXPECT_EQ(got.at("Reletavistic Tether"), 40);
    // Their inventory keys carry the survey's hashes (D-210 ruling 3: Wahapedia's description).
    const Json survey = read_json_file(repo_root() / "docs/dev/coverage/batch44_survey.json");
    std::map<std::string, std::string> hashes;
    for (const Enhancement* e : enhancements_of(catalogue(), "Pantheon of Woe")) hashes[e->name] = fnv1a64(e->text);
    int rows = 0;
    for (const Json& r : survey.at("rows")) {
        if (!r.contains("wahapedia")) continue;
        ++rows;
        EXPECT_EQ(hashes.at(r.at("name").get<std::string>()), r.at("hash").get<std::string>()) << r.at("name");
    }
    EXPECT_EQ(rows, 4);
}

// ==== 18.01: the transports (X12, D-211 section 4) ====

TEST(D211_Transports, TheNightScytheCarriesOneNecronsInfantryUnit) {
    const Datasheet ds = sheet("Night Scythe");
    ASSERT_TRUE(ds.transport);
    EXPECT_TRUE(ds.transport->units);
    EXPECT_EQ(ds.transport->capacity, 1);
    EXPECT_EQ(ds.transport->keywords, (std::vector<std::string>{"Necrons", "Infantry"}));
    const std::size_t scythe = 1;
    ArmyUnit warriors = unit_of("Necron Warriors");
    warriors.embarked_in = scythe;
    ArmyList l = roster_with({unit_of("Night Scythe"), warriors});
    EXPECT_FALSE(any_problem(army_problems(l, necrons(), factions().resolve), "18.01")) << l.units.size();
    l.units.push_back(warriors);  // a second unit
    EXPECT_TRUE(any_problem(army_problems(l, necrons(), factions().resolve), "has a transport capacity of 1 unit(s)"));
}

TEST(D211_Transports, TheGhostArkCarriesTenNecronWarriorsAndOneCharacter) {
    const Datasheet ds = sheet("Ghost Ark");
    ASSERT_TRUE(ds.transport);
    EXPECT_EQ(ds.transport->capacity, 10);
    EXPECT_EQ(ds.transport->keywords, std::vector<std::string>{"Necron Warriors"});
    ASSERT_TRUE(ds.transport->also);
    EXPECT_EQ(ds.transport->also->capacity, 1);
    EXPECT_EQ(ds.transport->also->keywords, (std::vector<std::string>{"Necrons", "Infantry", "Character"}));
    // Ten Necron Warriors with the Warlord's Overlord leading them: the Overlord in the second pool.
    ArmyUnit warriors = unit_of("Necron Warriors");
    warriors.models.front().count = 10;
    ArmyList l = roster_with({unit_of("Ghost Ark"), warriors});
    l.units[2].embarked_in = 1;
    l.units[0].attached_to = 2;
    const std::vector<ArmyProblem> fit = army_problems(l, necrons(), factions().resolve);
    EXPECT_FALSE(any_problem(fit, "18.01")) << (fit.empty() ? "" : fit.front().reason);
    // Immortals are no NECRON WARRIORS.
    ArmyUnit immortals = unit_of("Immortals");
    immortals.embarked_in = 1;
    ArmyList other = roster_with({unit_of("Ghost Ark"), immortals});
    EXPECT_TRUE(any_problem(army_problems(other, necrons(), factions().resolve), "is not eligible to embark"));
}

TEST(D211_Transports, InPlayEachPoolIsCountedOnItsOwn) {
    TransportCapacity cap;
    cap.capacity = 10;
    cap.keywords = {"Necron Warriors"};
    cap.also = TransportPool{1, {"Character"}};
    Unit ark;
    ark.id = UnitId{1};
    ark.keywords = {"Transport"};
    ark.transport = cap;
    ark.models.emplace_back();
    Unit warriors;
    warriors.id = UnitId{2};
    warriors.name = "Necron Warriors";
    warriors.models.resize(10);
    for (std::uint32_t i = 0; i < 10; ++i) warriors.models[i].id = ModelId{i + 1};
    EXPECT_EQ(unit_load(cap, warriors).main, 10);
    EXPECT_FALSE(capacity_problem(ark, warriors, TransportLoad{}).has_value());
    EXPECT_TRUE(capacity_problem(ark, warriors, TransportLoad{1, 0}).has_value());
    Unit lord;
    lord.id = UnitId{3};
    lord.name = "Overlord";
    lord.keywords = {"Character"};
    lord.models.resize(1);
    lord.models[0].id = ModelId{20};
    EXPECT_EQ(unit_load(cap, lord).also, 1);
    EXPECT_FALSE(capacity_problem(ark, lord, TransportLoad{10, 0}).has_value());
    EXPECT_TRUE(capacity_problem(ark, lord, TransportLoad{10, 1}).has_value());
}

TEST(D211_Transports, TheNewFieldsRoundTrip) {
    for (const char* text : {R"({"capacity": 1, "keywords": ["Necrons", "Infantry"], "units": true})",
                             R"({"capacity": 10, "keywords": ["Necron Warriors"],
                                 "also": {"capacity": 1, "keywords": ["Character"]}})"}) {
        const Json j = Json::parse(text);
        const TransportCapacity cap = j.get<TransportCapacity>();
        EXPECT_EQ(Json(cap), j);
        EXPECT_EQ(Json(cap).get<TransportCapacity>(), cap);
    }
    EXPECT_THROW((void)Json::parse(R"({"capacity": 1, "keywords": [], "units": true,
                                       "costs": [{"keyword": "Terminator", "models": 2}]})")
                     .get<TransportCapacity>(),
                 DataError);
}

// ==== The records (D-210's rows "M185") ====

TEST(AR_CtanShard, TheTranscendentCtanCannotBeGivenEnhancements) {
    const RuleRecord r = parsed("c_tan_shard");
    ASSERT_TRUE(r.muster);
    EXPECT_TRUE(r.muster->no_enhancements);
    const std::string path = path_of("Transcendent C'tan");
    EXPECT_TRUE(unit_no_enhancements(catalogue(), necrons().loaded.records.get(), path, sheet("Transcendent C'tan")));
    EXPECT_FALSE(unit_no_enhancements(catalogue(), necrons().loaded.records.get(), path_of("Overlord"), sheet("Overlord")));
    // An enhancement every NECRONS model can take, given to the C'tan: refused; to the Overlord: not.
    ArmyList l = roster_with({unit_of("Transcendent C'tan")});
    const Enhancement* e = enhancements_of(catalogue(), "Awakened Dynasty").front();
    l.units[1].enhancement = ArmyEnhancement{e->name, std::string("Awakened Dynasty"), l.units[1].models.front().type};
    EXPECT_TRUE(any_problem(army_problems(l, necrons(), factions().resolve),
                            "25.04 (D-211): Transcendent C'tan cannot be given Enhancements"));
    std::swap(l.units[0].enhancement, l.units[1].enhancement);
    l.units[0].enhancement->model = l.units[0].models.front().type;
    EXPECT_FALSE(any_problem(army_problems(l, necrons(), factions().resolve), "D-211"));
}

TEST(AR_CtanShard, OnlyADatasheetAbilitysMusterHoldsIt) {
    Json j = record_json("c_tan_shard");
    j["muster"]["no_enhancements"] = false;
    EXPECT_THROW((void)parse_rule_record(j, "test"), DataError);
}

TEST(AR_WeaponSentinels, ModifiersToBSHitAndWoundIgnoredForRangedAttacksAtAUnitWithin12) {
    expect_attaches("weapon_sentinels", "Canoptek Tomb Crawlers");
    GameState gs = battle({"Canoptek Tomb Crawlers"});
    Unit& c = unit_with(gs, Side::A, "Tomb Crawler w/ twin gauss reaper");
    const UnitId crawlers = c.id;
    const UnitId gants = unit_with(gs, Side::B, "Termagants").id;
    line_at(c, 20, 20);
    const auto skill = [&](const GameState& g) {
        const Unit& u = *g.find_unit(crawlers);
        const auto cover = [](WeaponSelection& s) { s.benefit_of_cover = true; };  // 13.08: BS worsened by 1
        return attack_profile(g, u.models.front(), "Twin gauss reaper", *g.find_unit(gants), kShooting, cover).skill;
    };
    line_at(*gs.find_unit(gants), 20, 28);  // 8" away
    EXPECT_EQ(skill(gs), std::optional<int>(4));
    line_at(*gs.find_unit(gants), 20, 35);  // 15" away: the modifier stands
    EXPECT_EQ(skill(gs), std::optional<int>(5));
    const RecordIgnoreModifiers x = std::get<RecordIgnoreModifiers>(parsed("weapon_sentinels").effects.front().blocks.at(0));
    EXPECT_EQ(x.values, (std::vector<ModifiedValue>{ModifiedValue::Skill, ModifiedValue::HitRoll, ModifiedValue::WoundRoll}));
    EXPECT_EQ(x.attacks.target_within_in, 12);
}

TEST(AR_TargetingRelay, AnEnemyUnitHitIsSelectedAndLosesCoverForThePhase) {
    expect_attaches("targeting_relay", "Triarch Stalker");
    const RecordEffect e = parsed("targeting_relay").effects.front();
    ASSERT_TRUE(e.trigger);
    EXPECT_NE(std::find(e.trigger->on.begin(), e.trigger->on.end(), RecordTrigger::HasShot), e.trigger->on.end());
    const RecordSelect& s = std::get<RecordSelect>(e.steps.at(0));
    EXPECT_TRUE(s.hit);
    EXPECT_TRUE(std::holds_alternative<RecordNoCover>(e.blocks.at(0)));
}

TEST(AR_AncientCover, TheConvergencesMalignCover) {
    expect_attaches("ancient_cover", "Convergence of Dominion");
    const RecordEffect e = parsed("ancient_cover").effects.front();
    EXPECT_EQ(std::get<RecordHandWritten>(e.blocks.at(0)).name, "malign_cover");
}

TEST(AR_TerrifyingMonstrosity, OneTestForEachEnemyUnitEngagedWithTheSeraptek) {
    expect_attaches("terrifying_monstrosity", "Seraptek Heavy Construct");
    GameState gs = battle({"Seraptek Heavy Construct"});
    gs.flow.stage = Stage::Fight;
    gs.flow.battle_round = 1;
    const std::uint32_t rec = attached_to(gs, "terrifying_monstrosity", "Seraptek Heavy Construct");
    Unit& s = unit_with(gs, Side::A, "Seraptek Heavy Construct");
    Unit& gaunts = unit_with(gs, Side::B, "Termagants");
    s.models.front().position = pos(30, 20);
    line_at(gaunts, 22, 25.5f);  // within 2" of the Seraptek's 200x150 mm stand-in
    detail::Trigger t;
    t.kind = RecordTrigger::StartOfPhase;
    std::size_t n = 0;
    for (const TriggeredRule& r : detail::triggered_rules(gs, t)) n += r.record == rec ? 1 : 0;
    EXPECT_EQ(n, 1u);
    const auto& test = std::get<RecordTest>(gs.army_rules->records[rec].effects.front().steps.front());
    ASSERT_EQ(test.units, RecordUnits::Filter);
    EXPECT_TRUE(record_unit_matches(gs, test.filter, Side::A, gaunts));
    line_at(gaunts, 22, 40);
    EXPECT_FALSE(record_unit_matches(gs, test.filter, Side::A, gaunts));
}

TEST(AR_Damaged, 1To9WoundsRemainingSubtract5FromOCAnd1FromHits) {
    expect_attaches("damaged_1_9_wounds_remaining", "Seraptek Heavy Construct");
    GameState gs = battle({"Seraptek Heavy Construct"});
    Unit& s = unit_with(gs, Side::A, "Seraptek Heavy Construct");
    const Unit& t = unit_with(gs, Side::B, "Termagants");
    const int oc = model_objective_control(gs, s, s.models.front()).value;
    EXPECT_EQ(attack_profile(gs, s.models.front(), "Titanic forelimbs", t, kFighting).hit_modifier, 0);
    s.models.front().wounds_remaining = 9;
    EXPECT_EQ(model_objective_control(gs, s, s.models.front()).value, std::max(0, oc - 5));
    EXPECT_EQ(attack_profile(gs, s.models.front(), "Titanic forelimbs", t, kFighting).hit_modifier, -1);
}

// ==== D-210's checklist: every row of M185 ====

TEST(AR_DispersionShield, TheBearerHasAFourPlusInvulnerableSave) {
    // M185's list building gives the Lychguard their option of a hyperphase sword and dispersion shield, which brings
    // the shield's wargear ability (D-203's form) into the inventory: "The bearer has a 4+ invulnerable save."
    const RuleRecord r = parsed("dispersion_shield");
    ASSERT_EQ(r.effects.size(), 1u);
    EXPECT_EQ(r.effects.front().who, RecordWho::Models);
    const auto invuln_of = [](const std::string& weapon) {
        ArmyUnit u = unit_of("Lychguard");
        for (ArmyModelGroup& g : u.models) g.weapons = {weapon};
        const GameState gs = battle_of({u});
        for (const Unit& unit : gs.units) {
            if (unit.side == Side::A && unit.name == "Lychguard") {
                return model_invuln_save(gs, unit, unit.models.front()).number();
            }
        }
        return std::optional<int>(-1);
    };
    EXPECT_EQ(invuln_of("Hyperphase sword"), std::optional<int>(4));
    EXPECT_EQ(invuln_of("Warscythe"), std::nullopt);
}

TEST(D211_Survey, EveryM185RowIsAppliedByItsRecord) {
    const Json survey = read_json_file(repo_root() / "docs/dev/coverage/batch44_survey.json");
    const Json report = read_json_file(repo_root() / "docs/dev/coverage/army_rules.json");
    std::map<std::pair<std::string, std::string>, std::vector<std::string>> status;
    for (const Json& entry : report.at("catalogues")) {
        if (entry.at("catalogue") != "data/catalogues/necrons.json") continue;
        for (const Json& r : entry.at("rules")) {
            status[{r.at("hash").get<std::string>(), r.at("key").at("kind").get<std::string>()}].push_back(
                r.at("status").get<std::string>());
        }
    }
    std::set<std::string> hashes;  // the M185 records' own
    for (const char* f : {"c_tan_shard", "weapon_sentinels", "ancient_cover", "terrifying_monstrosity",
                          "damaged_1_9_wounds_remaining", "targeting_relay"}) {
        hashes.insert(record_json(f).at("source").at("hash").get<std::string>());
    }
    int rows = 0;
    for (const Json& row : survey.at("rows")) {
        if (row.at("record") != "M185") continue;
        ++rows;
        const std::string hash = row.at("hash").get<std::string>();
        SCOPED_TRACE(row.at("name").get<std::string>());
        EXPECT_EQ(hashes.count(hash), 1u);
        // A datasheet that loads has its rule in the report, applied by the record (the Seraptek's and the
        // Convergence's are not listed: their datasheets don't load, D-211 section 1).
        const auto it = status.find({hash, row.at("kind").get<std::string>()});
        if (it == status.end()) continue;
        for (const std::string& s : it->second) EXPECT_TRUE(s == "record" || s == "hand_written") << s;
    }
    EXPECT_EQ(rows, 6);
}
