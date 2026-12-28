// M213 (D-243): the transport capacities M111's block couldn't hold (18.01, D-113, D-139, D-211): one of several keyword
// sets, several named units, an exclusion with exceptions, a Wounds condition, one load or another, a second pool with
// costs, and datasheet names (app 02.01.01) wherever a capacity names a keyword. Each of the 21 datasheets that load, in
// play (capacity_problem and 18.02's embark) and in an army list (transport_problems), which must agree; the legal lists
// of the DEDICATED TRANSPORTs among them; and Rapid Deployment (D-231 section 5), played now that a unit can embark
// within the Inquisitorial Chimera.

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <variant>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/data/army_list.hpp"
#include "core/data/catalogue.hpp"
#include "core/data/datasheet.hpp"
#include "core/data/faction_index.hpp"
#include "core/data/load_error.hpp"
#include "core/data/rules_inventory.hpp"
#include "core/data/scenario_loader.hpp"
#include "core/engine/engine.hpp"
#include "core/model/transport.hpp"
#include "core/model/transport_rules.hpp"
#include "core/serialization/json.hpp"
#include "core/state/game_state.hpp"
#include "core/state/transports.hpp"
#include "support/army_rules_helpers.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using wh40k::test::decider;
using wh40k::test::in;
using wh40k::test::neutral_action;
using wh40k::test::repo_root;
using wh40k::test::small_battle;
using wh40k::test::tyranids_strike_force;
using wh40k::test::unit_json;
using Json = nlohmann::json;

namespace {

bool has(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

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

std::string path_of(const std::string& file) { return "data/units/" + file + ".json"; }
Datasheet sheet(const std::string& file) { return factions().resolve(path_of(file)); }

// The datasheet's default unit, or (no list building, D-138) its first model types filled to its minimum; with `models`,
// raised to that many within its model types' maximums.
ArmyUnit unit_of(const std::string& file, int models = 0) {
    const Datasheet ds = sheet(file);
    ArmyUnit u;
    if (const std::optional<ArmyUnit> d = default_unit(ds, path_of(file)); d && !d->models.empty()) {
        u = *d;
    } else {
        u.unit_file = path_of(file);
        int total = 0;
        for (const ModelTypeSheet& t : ds.model_types) {
            if (t.min > 0) u.models.push_back(ArmyModelGroup{t.name, t.min, t.default_weapons});
            total += t.min;
        }
        for (const ModelTypeSheet& t : ds.model_types) {
            const int add = std::min(t.max - t.min, ds.min_models - total);
            if (add <= 0) continue;
            const auto g = std::find_if(u.models.begin(), u.models.end(), [&](const ArmyModelGroup& x) { return x.type == t.name; });
            if (g != u.models.end()) {
                g->count += add;
            } else {
                u.models.push_back(ArmyModelGroup{t.name, add, t.default_weapons});
            }
            total += add;
        }
    }
    int add = models;
    for (const ArmyModelGroup& g : u.models) add -= g.count;
    for (ArmyModelGroup& g : u.models) {
        const auto t = std::find_if(ds.model_types.begin(), ds.model_types.end(), [&](const ModelTypeSheet& x) { return x.name == g.type; });
        const int room = std::clamp(t->max - g.count, 0, std::max(0, add));
        g.count += room;
        add -= room;
    }
    if (add > 0) throw DataError(file + ": no " + std::to_string(models) + " models");
    return u;
}

Json scenario_unit(const ArmyUnit& u, float x) {
    std::vector<wh40k::test::ModelsJson> models;
    for (const ArmyModelGroup& g : u.models) models.push_back({g.type, g.count, g.weapons});
    Json j = unit_json("", models, x);
    j["unit_file"] = u.unit_file;
    j["formation"]["ranks"] = 4;
    return j;
}

Json termagants() {
    return unit_json("tyranids/termagants.json", {{"Termagants", 10, {"Fleshborer", "Chitinous claws and teeth"}}}, 30.0f);
}

// A unit of the datasheet as the engine builds it (its id `id`), read from a scenario it is deployed in alone.
Unit built(const std::string& file, std::uint32_t id, int models = 0) {
    Json s = small_battle({scenario_unit(unit_of(file, models), 30.0f)}, {termagants()});
    s["sides"]["A"]["deployment_zone"]["depth_in"] = 20;
    // A DEDICATED TRANSPORT must carry a unit (18.01): the test reads the TRANSPORT itself.
    const DatasheetResolver resolve = [](const std::string& path) {
        Datasheet d = factions().resolve(path);
        std::erase(d.keywords, std::string("Dedicated Transport"));
        return d;
    };
    Unit u = build_game_state(s, resolve).units.front();
    u.id = UnitId{id};
    return u;
}

// Why `passenger` can't embark within `transport` with `aboard` embarked already: in play, "" when it can; and the same
// from an army list (with no faction: the datasheets alone), which must agree on whether it can.
struct Passenger {
    std::string file;
    int models = 0;
};
std::string problem(const std::string& transport, const Passenger& passenger, const std::vector<Passenger>& aboard = {}) {
    const Unit t = built(transport, 1);
    TransportLoad used;
    ArmyList l{"M213", "", {unit_of(transport)}, BattleSize::StrikeForce, std::nullopt};
    for (const Passenger& p : aboard) {
        used += unit_load(*t.transport, built(p.file, 3, p.models));
        l.units.push_back(unit_of(p.file, p.models));
        l.units.back().embarked_in = 0;
    }
    const std::string play = capacity_problem(t, built(passenger.file, 2, passenger.models), used).value_or("");
    l.units.push_back(unit_of(passenger.file, passenger.models));
    l.units.back().embarked_in = 0;
    std::string list;
    for (const ArmyProblem& p : transport_problems(l, factions().resolve)) {
        if (p.unit == l.units.size() - 1) list = p.reason;
    }
    EXPECT_EQ(play.empty(), list.empty()) << transport << " / " << passenger.file << "\n  play: " << play << "\n  list: " << list;
    return play;
}

}  // namespace

// ==== The data: every capacity but two is a block (D-243 section 1) ====

TEST(D243_Data, OnlyTheMantaAndTheTidewallShieldlineKeepTheirText) {
    std::vector<std::string> text;
    for (const auto& e : std::filesystem::recursive_directory_iterator(repo_root() / "data/units")) {
        if (e.path().extension() != ".json") continue;
        if (read_json_file(e.path()).contains("transport_text")) text.push_back(e.path().stem().string());
    }
    std::sort(text.begin(), text.end());
    EXPECT_EQ(text, (std::vector<std::string>{"manta", "tidewall_shieldline"}));
    // The Immolator and the Skorpius Dunerider don't load (no footprint), but their blocks are there.
    for (const char* file : {"imperium_adepta_sororitas/immolator", "imperium_adeptus_mechanicus/skorpius_dunerider"}) {
        const Json j = read_json_file(repo_root() / path_of(file));
        EXPECT_GT(j.at("transport").get<TransportCapacity>().capacity, 0) << file;
    }
}

TEST(D243_Data, TheNewFieldsRoundTripAndAreCheckedAtLoad) {
    for (const char* text : {
             R"({"capacity": 11, "keywords": [], "any_of": [["Skitarii", "Infantry"], ["Tech-Priest", "Infantry"]]})",
             R"({"capacity": 6, "keywords": ["Aeldari"], "excluded_unless": [{"keyword": "Ynnari", "unless": ["Asuryani"]}]})",
             R"({"capacity": 20, "keywords": ["Infantry"], "costs": [{"keyword": "", "models": 3, "wounds_over": 1}],
                 "or": {"capacity": 1, "keywords": ["Monster"], "wounds_at_most": 12}})",
             R"({"capacity": 12, "keywords": ["Infantry"], "or": {"capacity": 1, "keywords": ["Dreadnought"], "with": 6}})"}) {
        const Json j = Json::parse(text);
        const TransportCapacity cap = j.get<TransportCapacity>();
        EXPECT_EQ(Json(cap), j);
        EXPECT_EQ(Json(cap).get<TransportCapacity>(), cap);
    }
    // An older block writes none of them (older files stay byte for byte the same).
    const Json old = Json::parse(R"({"capacity": 10, "keywords": ["Infantry"], "costs": [{"keyword": "Terminator", "models": 2}]})");
    EXPECT_EQ(Json(old.get<TransportCapacity>()), old);
    for (const char* bad : {
             R"({"capacity": 11, "keywords": [], "any_of": [["Infantry"]]})",
             R"({"capacity": 11, "keywords": [], "any_of": [["Infantry"], []]})",
             R"({"capacity": 6, "keywords": [], "excluded_unless": [{"keyword": "Ynnari", "unless": []}]})",
             R"({"capacity": 6, "keywords": [], "costs": [{"keyword": "", "models": 3}]})",
             R"({"capacity": 6, "keywords": [], "costs": [{"keyword": "Infantry", "models": 3, "wounds_over": 0}]})",
             R"({"capacity": 6, "keywords": [], "or": {"capacity": 0, "keywords": ["Monster"]}})",
             R"({"capacity": 6, "keywords": [], "or": {"capacity": 1, "keywords": []}})",
             R"({"capacity": 6, "keywords": [], "or": {"capacity": 1, "keywords": ["Monster"], "wounds_at_most": 0}})",
             R"({"capacity": 6, "keywords": [], "or": {"capacity": 1, "keywords": ["Monster"], "with": 101}})",
             R"({"capacity": 1, "keywords": [], "units": true, "or": {"capacity": 1, "keywords": ["Monster"]}})"}) {
        EXPECT_THROW((void)Json::parse(bad).get<TransportCapacity>(), DataError) << bad;
    }
}

// ==== 18.01, each form: in play and in a list ====

TEST(R18_01_TransportCapacity, ADatasheetsNameCountsAsAKeywordForAnExclusionAndACost) {
    // "excluding Terminator and Flawless Blade models" (the Flawless Blades datasheet).
    const std::string rhino = "chaos_emperors_children/chaos_rhino";
    EXPECT_EQ(problem(rhino, {"chaos_emperors_children/tormentors", 10}), "");
    EXPECT_TRUE(has(problem(rhino, {"chaos_emperors_children/flawless_blades"}), "it can't transport Flawless Blades models"));
    EXPECT_TRUE(has(problem(rhino, {"chaos_emperors_children/chaos_terminators"}), "it can't transport Terminator models"));
    // "Each Terminator and Flawless Blade model takes up the space of 2 models": 14 left after none, 6 of them 12.
    const std::string raider = "chaos_emperors_children/chaos_land_raider";
    EXPECT_EQ(unit_spaces(*built(raider, 1).transport, built("chaos_emperors_children/flawless_blades", 2, 6)), 12);
    EXPECT_EQ(problem(raider, {"chaos_emperors_children/flawless_blades", 6}), "");
    EXPECT_TRUE(has(problem(raider, {"chaos_emperors_children/flawless_blades", 3}, {{"chaos_emperors_children/flawless_blades", 6}}),
                    "takes up the space of 6 models, and unit 1 has 2 left of its transport capacity of 14"));
    // The Heretic Astartes' Land Raider: Possessed and Mutilators, datasheets without such a keyword, take 2 each.
    const std::string csm = "chaos_chaos_space_marines/chaos_land_raider";
    EXPECT_EQ(unit_spaces(*built(csm, 1).transport, built("chaos_chaos_space_marines/possessed", 2, 5)), 10);
    EXPECT_EQ(unit_spaces(*built(csm, 1).transport, built("chaos_chaos_space_marines/mutilators", 2)), 6);
    EXPECT_EQ(problem(csm, {"chaos_chaos_space_marines/possessed", 5}), "");
    EXPECT_NE(problem(csm, {"chaos_chaos_space_marines/possessed", 10}), "");
    EXPECT_TRUE(has(problem(csm, {"chaos_chaos_space_marines/obliterators"}), "it can't transport Obliterators models"));
    EXPECT_TRUE(has(problem(csm, {"chaos_chaos_space_marines/raptors"}), "it can't transport Jump Pack models"));
    // "or the TRIUMPH OF SAINT KATHERINE".
    const std::string sisters = "imperium_adepta_sororitas/sororitas_rhino";
    EXPECT_EQ(problem(sisters, {"imperium_adepta_sororitas/celestian_sacresants", 10}), "");
    EXPECT_TRUE(has(problem(sisters, {"imperium_adepta_sororitas/triumph_of_saint_katherine"}),
                    "it can't transport Triumph of Saint Katherine models"));
    // The Orks: Ghazghkull Thraka takes 4 spaces in a Battlewagon (his datasheet has no such keyword: 1 before M213; the
    // Battlewagon has no footprint, so its block alone) and can't embark within a Gorkanaut or a Morkanaut.
    const TransportCapacity wagon =
        read_json_file(repo_root() / path_of("orks/battlewagon")).at("transport").get<TransportCapacity>();
    EXPECT_EQ(unit_spaces(wagon, built("orks/ghazghkull_thraka", 2)), 4);
    for (const char* naut : {"orks/gorkanaut", "orks/morkanaut"}) {
        EXPECT_TRUE(has(problem(naut, {"orks/ghazghkull_thraka"}), "it can't transport Ghazghkull Thraka models"));
        EXPECT_EQ(problem(naut, {"orks/meganobz", 6}), "");  // MEGA ARMOUR: 12
        EXPECT_NE(problem(naut, {"orks/meganobz", 2}, {{"orks/meganobz", 6}}), "");
    }
    // "BEAST SNAGGAS INFANTRY": the keyword is BEAST SNAGGA; Squighog Boyz are MOUNTED, Boyz aren't BEAST SNAGGA.
    EXPECT_EQ(problem("orks/hunta_rig", {"orks/beast_snagga_boyz", 20}), "");
    EXPECT_NE(problem("orks/kill_rig", {"orks/beast_snagga_boyz", 20}), "");
    EXPECT_EQ(problem("orks/kill_rig", {"orks/beast_snagga_boyz", 10}), "");
    EXPECT_TRUE(has(problem("orks/kill_rig", {"orks/squighog_boyz"}), "it is not Infantry"));
    EXPECT_TRUE(has(problem("orks/kill_rig", {"orks/nobz"}), "it is not Beast Snagga"));
}

TEST(R18_01_TransportCapacity, TheKapricusCarrierHoldsFiveYaegirsSoOnlyASplitUnit) {
    // "5 Hernkyn Yaegir models": the datasheet's ten don't fit; the half its second paragraph splits off does (the split
    // itself is not applied, D-243 section 4).
    const std::string carrier = "leagues_of_votann/kapricus_carrier";
    EXPECT_TRUE(has(problem(carrier, {"leagues_of_votann/hernkyn_yaegirs"}), "takes up the space of 10 models"));
    Unit half = built("leagues_of_votann/hernkyn_yaegirs", 2);
    half.models.resize(5);
    EXPECT_FALSE(capacity_problem(built(carrier, 1), half, TransportLoad{}).has_value());
    EXPECT_TRUE(has(problem(carrier, {"leagues_of_votann/kahl"}), "it is not Hernkyn Yaegirs"));
}

TEST(R18_01_TransportCapacity, OneOfSeveralKeywordSets) {
    // "13 INQUISITOR INFANTRY and INQUISITORIAL AGENT models": either, together up to 13.
    const std::string chimera = "imperium_agents_of_the_imperium/inquisitorial_chimera";
    EXPECT_EQ(problem(chimera, {"imperium_agents_of_the_imperium/inquisitorial_agents", 12}), "");
    EXPECT_EQ(problem(chimera, {"imperium_agents_of_the_imperium/inquisitor_coteaz"},
                      {{"imperium_agents_of_the_imperium/inquisitorial_agents", 12}}),
              "");
    EXPECT_NE(problem(chimera, {"imperium_agents_of_the_imperium/inquisitorial_agents", 6},
                      {{"imperium_agents_of_the_imperium/inquisitorial_agents", 12}}),
              "");
    // The plain Inquisitor: its datasheet's name is the keyword. Kroyle is an INQUISITOR but MOUNTED.
    EXPECT_EQ(problem(chimera, {"imperium_agents_of_the_imperium/inquisitor"}), "");
    EXPECT_TRUE(has(problem(chimera, {"imperium_agents_of_the_imperium/inquisitor_kroyle"}),
                    "it is none of: Inquisitor Infantry, Inquisitorial Agents"));
    EXPECT_NE(problem(chimera, {"imperium_agents_of_the_imperium/voidsmen_at_arms"}), "");
    // "12 Militarum Tempestus Infantry or Astra Militarum Infantry Character models".
    const std::string prime = "imperium_astra_militarum_library/taurox_prime";
    EXPECT_EQ(problem(prime, {"imperium_astra_militarum_library/tempestus_scions", 10}), "");
    EXPECT_EQ(problem(prime, {"imperium_astra_militarum_library/ursula_creed"},
                      {{"imperium_astra_militarum_library/tempestus_scions", 10}}),
              "");
    EXPECT_NE(problem(prime, {"imperium_astra_militarum_library/kasrkin"}), "");
    EXPECT_NE(problem(prime, {"imperium_astra_militarum_library/lord_solar_leontus"}), "");  // a MOUNTED CHARACTER
    // "11 Skitarii Infantry or Tech-priest Infantry models. It cannot transport Jump Pack, Kataphron or Sydonian Skatros".
    const std::string transvector = "imperium_adeptus_mechanicus/archaeopter_transvector";
    EXPECT_EQ(problem(transvector, {"imperium_adeptus_mechanicus/skitarii_rangers", 10}), "");
    EXPECT_EQ(problem(transvector, {"imperium_adeptus_mechanicus/tech_priest_dominus"},
                      {{"imperium_adeptus_mechanicus/skitarii_rangers", 10}}),
              "");
    EXPECT_NE(problem(transvector, {"imperium_adeptus_mechanicus/corpuscarii_electro_priests"}), "");
    EXPECT_TRUE(has(problem(transvector, {"imperium_adeptus_mechanicus/pteraxii_skystalkers"}), "Jump Pack"));
    EXPECT_TRUE(has(problem(transvector, {"imperium_adeptus_mechanicus/sydonian_skatros"}), "Sydonian Skatros"));
    // "30 ADEPTUS ASTARTES INFANTRY or ADEPTUS ASTARTES MOUNTED models", MOUNTED 4 each, JUMP PACK, GRAVIS, TERMINATOR 2.
    const std::string hawk = "imperium_space_marines/thunderhawk_gunship";
    const TransportCapacity cap = *built(hawk, 1).transport;
    EXPECT_EQ(unit_spaces(cap, built("imperium_space_marines/intercessor_squad", 2, 10)), 10);
    EXPECT_EQ(unit_spaces(cap, built("imperium_space_marines/outrider_squad", 2, 3)), 12);
    EXPECT_EQ(unit_spaces(cap, built("imperium_space_marines/inceptor_squad", 2, 3)), 6);
    EXPECT_EQ(problem(hawk, {"imperium_space_marines/outrider_squad", 3},
                      {{"imperium_space_marines/intercessor_squad", 10}, {"imperium_space_marines/inceptor_squad", 3}}),
              "");
    EXPECT_NE(problem(hawk, {"imperium_space_marines/redemptor_dreadnought"}), "");
}

TEST(R18_01_TransportCapacity, ModelsFromTheNamedUnits) {
    const std::string raider = "aeldari_aeldari_library/ynnari_raider";
    const std::string venom = "aeldari_aeldari_library/ynnari_venom";
    EXPECT_EQ(problem(raider, {"aeldari_aeldari_library/ynnari_kabalite_warriors"}), "");
    EXPECT_EQ(problem(raider, {"aeldari_aeldari_library/yvraine"}, {{"aeldari_aeldari_library/ynnari_wyches", 0}}), "");
    EXPECT_NE(problem(raider, {"aeldari_aeldari_library/ynnari_incubi"}, {{"aeldari_aeldari_library/ynnari_wyches", 0}}), "");
    EXPECT_EQ(problem(venom, {"aeldari_aeldari_library/ynnari_incubi"}), "");
    EXPECT_NE(problem(venom, {"aeldari_aeldari_library/ynnari_kabalite_warriors"}), "");  // ten: 6 at most
    // The Drukhari's Kabalite Warriors are another datasheet; the Ynnari Reavers are YNNARI but not listed.
    EXPECT_TRUE(has(problem(raider, {"aeldari_aeldari_library/kabalite_warriors"}), "it is none of: The Visarch, Ynnari Archon"));
    EXPECT_NE(problem(raider, {"aeldari_aeldari_library/ynnari_reavers"}), "");
}

TEST(R18_01_TransportCapacity, AnExclusionWithExceptions) {
    // "It cannot transport JUMP PACK models or YNNARI models (excluding ASURYANI, YVRAINE and THE VISARCH models)."
    const std::string falcon = "aeldari_aeldari_library/falcon";
    const std::string serpent = "aeldari_aeldari_library/wave_serpent";
    for (const std::string& t : {falcon, serpent}) {
        EXPECT_EQ(problem(t, {"aeldari_aeldari_library/farseer"}), "") << t;  // ASURYANI with the YNNARI keyword
        EXPECT_TRUE(has(problem(t, {"aeldari_aeldari_library/warp_spiders"}), "it can't transport Jump Pack models")) << t;
    }
    EXPECT_EQ(problem(falcon, {"aeldari_aeldari_library/yvraine"}), "");
    EXPECT_EQ(problem(falcon, {"aeldari_aeldari_library/the_visarch"}), "");
    EXPECT_TRUE(has(problem(falcon, {"aeldari_aeldari_library/ynnari_incubi"}), "it can't transport Ynnari models"));
    // The Wave Serpent carries ASURYANI INFANTRY; five WRAITH CONSTRUCTs take 10 of its 12.
    EXPECT_EQ(problem(serpent, {"aeldari_aeldari_library/guardian_defenders"}), "");
    EXPECT_EQ(unit_spaces(*built(serpent, 1).transport, built("aeldari_aeldari_library/wraithguard", 2)), 10);
    EXPECT_TRUE(has(problem(serpent, {"aeldari_aeldari_library/ynnari_incubi"}), "it is not Asuryani"));
}

TEST(R18_01_TransportCapacity, AModelsWoundsCharacteristicSetsItsSpace) {
    // The Tyrannocyte: INFANTRY with a W of more than 1 takes 3; the Hierophant: every such model, and none that can FLY.
    for (const char* t : {"library_tyranids/tyrannocyte", "tyranids/hierophant"}) {
        SCOPED_TRACE(t);
        const TransportCapacity cap = *built(t, 1).transport;
        EXPECT_EQ(unit_spaces(cap, built("tyranids/termagants", 2, 20)), 20);
        EXPECT_EQ(unit_spaces(cap, built("tyranids/genestealers", 2, 5)), 15);
        EXPECT_EQ(problem(t, {"tyranids/termagants", 20}), "");
        EXPECT_EQ(problem(t, {"tyranids/genestealers", 5}), "");
        EXPECT_TRUE(has(problem(t, {"tyranids/genestealers", 10}), "takes up the space of 30 models"));
    }
    EXPECT_EQ(problem("library_tyranids/tyrannocyte", {"library_tyranids/gargoyles", 20}), "");
    EXPECT_TRUE(has(problem("tyranids/hierophant", {"library_tyranids/gargoyles"}), "it can't transport Fly models"));
    EXPECT_NE(problem("tyranids/hierophant", {"tyranids/hive_tyrant"}), "");
}

TEST(R18_01_TransportCapacity, OneLoadOrAnother) {
    // "20 TYRANIDS INFANTRY models, or 1 TYRANIDS MONSTER model with a Wounds characteristic of 12 or less".
    const std::string pod = "library_tyranids/tyrannocyte";
    EXPECT_EQ(problem(pod, {"tyranids/hive_tyrant"}), "");
    EXPECT_NE(problem(pod, {"tyranids/exocrine"}), "");  // W 14
    EXPECT_TRUE(has(problem(pod, {"tyranids/hive_tyrant"}, {{"tyranids/termagants", 10}}), "carries one load or the other"));
    EXPECT_TRUE(has(problem(pod, {"tyranids/termagants", 10}, {{"tyranids/hive_tyrant"}}), "carries one load or the other"));
    EXPECT_TRUE(has(problem(pod, {"tyranids/hive_tyrant"}, {{"tyranids/hive_tyrant"}}), "other load of 1 such model(s), with 0 left"));
    EXPECT_NE(problem(pod, {"tyranids/carnifexes", 2}), "");
    // "12 Adeptus Custodes Infantry models. Or 1 Dreadnought models. While transporting 1 Dreadnought unit, this unit also
    // has a transport capacity of 6 Adeptus Custodes Infantry models."
    const std::string orion = "imperium_adeptus_custodes/orion_assault_dropship";
    const std::string guard = "imperium_adeptus_custodes/custodian_guard_sodality";
    const std::string dread = "imperium_adeptus_custodes/contemptor_achillus_dreadnought";
    EXPECT_EQ(problem(orion, {guard}, {{guard}, {guard}, {guard}}), "");  // twelve
    EXPECT_NE(problem(orion, {guard}, {{guard}, {guard}, {guard}, {guard}}), "");
    EXPECT_EQ(problem(orion, {dread}), "");
    EXPECT_EQ(problem(orion, {guard}, {{dread}, {guard}}), "");  // six beside it
    EXPECT_EQ(problem(orion, {dread}, {{guard}, {guard}}), "");
    EXPECT_TRUE(has(problem(orion, {dread}, {{guard}, {guard}, {guard}}), "with 1 such model(s) aboard its transport capacity is 6, not 9"));
    EXPECT_TRUE(has(problem(orion, {guard}, {{dread}, {guard}, {guard}}), "carries one load or the other"));
    EXPECT_NE(problem(orion, {dread}, {{dread}}), "");
}

TEST(R18_01_TransportCapacity, ASecondPoolBesideACapacityWithCosts) {
    // "12 Grey Knights Infantry models and 1 Grey Knights Venerable Dreadnought model. Each Terminator model takes up the
    // space of 2 models."
    const std::string raven = "imperium_grey_knights/stormraven_gunship";
    const std::string dread = "imperium_grey_knights/venerable_dreadnought";
    EXPECT_EQ(problem(raven, {dread}, {{"imperium_grey_knights/strike_squad", 10}}), "");
    EXPECT_EQ(problem(raven, {"imperium_grey_knights/brother_captain"}, {{dread}, {"imperium_grey_knights/strike_squad", 10}}), "");
    EXPECT_TRUE(has(problem(raven, {"imperium_grey_knights/brother_captain"}, {{"imperium_grey_knights/strike_squad", 10},
                                                                              {"imperium_grey_knights/castellan_crowe"}}),
                    "takes up the space of 2 models, and unit 1 has 1 left"));
    EXPECT_TRUE(has(problem(raven, {dread}, {{dread}}), "capacity of 1 such model(s), with 0 left"));
    // Another Dreadnought is not the Grey Knights'.
    EXPECT_NE(problem(raven, {"imperium_space_wolves/venerable_dreadnought"}), "");
}

// ==== 18.02: a unit embarks in the new forms ====

TEST(R18_02_Embarking, AUnitEmbarksOnlyWhereItIsEligibleAndFits) {
    // A Tyrannocyte beside a Hive Tyrant, Termagants and an Exocrine (W 14), played from the data (Orks across the board).
    const Json pod = scenario_unit(unit_of("library_tyranids/tyrannocyte"), 10.0f);
    Json carried = scenario_unit(unit_of("tyranids/neurogaunts"), 10.0f);
    carried["embarked_in"] = 0;
    carried.erase("formation");
    Json s = small_battle({pod, scenario_unit(unit_of("tyranids/hive_tyrant"), 25.0f), scenario_unit(unit_of("tyranids/termagants", 10), 35.0f),
                           scenario_unit(unit_of("tyranids/exocrine"), 50.0f), carried},
                          {scenario_unit(unit_of("orks/nobz"), 30.0f)});
    s["sides"]["A"]["deployment_zone"]["depth_in"] = 20;
    GameState gs = build_game_state(s, factions().resolve);
    ASSERT_EQ(gs.embarked.size(), 1u);
    gs.flow.stage = Stage::MoveUnits;
    gs.flow.battle_round = 1;
    const UnitId t = gs.units[0].id;
    const auto beside = [&](GameState g, std::size_t k) {
        const Model& tm = g.units[0].models.front();
        for (std::size_t i = 0; i < g.units[k].models.size(); ++i) {
            Model& m = g.units[k].models[i];
            const float r = std::max(tm.base.diameter_mm, tm.base.length_mm) / 2.0f +
                            std::max(m.base.diameter_mm, m.base.length_mm) / 2.0f + in(0.5f);
            m.position = Position{tm.position.x + r, tm.position.y + static_cast<float>(i), 0.0f};
        }
        return embark_problem(g, g.units[k].id, t).value_or("");
    };
    // Neurogaunts aboard: more INFANTRY fits, the MONSTER doesn't (one load or the other).
    ASSERT_LE(load_used(gs, t).main, 10 + 1);
    EXPECT_TRUE(has(beside(gs, 1), "carries one load or the other"));
    GameState empty = gs;
    empty.embarked.clear();
    EXPECT_EQ(beside(empty, 1), "");
    EXPECT_EQ(beside(empty, 2), "");
    EXPECT_TRUE(has(beside(empty, 3), "is not eligible to embark"));
    // The capacity, with its new fields, in a saved game.
    EXPECT_EQ(Json(gs).get<GameState>(), gs);
}

// ==== A legal list with each DEDICATED TRANSPORT that loads (25.04, app 18.01) ====

TEST(D243_LegalLists, EachDedicatedTransportCanBeMusteredWithAUnitInIt) {
    struct Row {
        std::string faction;
        std::string warlord;
        std::string transport;
        std::string passenger;
    };
    for (const Row& row : {
             Row{"chaos_emperors_children", "chaos_emperors_children/lord_exultant", "chaos_emperors_children/chaos_rhino",
                 "chaos_emperors_children/infractors"},
             Row{"imperium_adepta_sororitas", "imperium_adepta_sororitas/palatine", "imperium_adepta_sororitas/sororitas_rhino",
                 "imperium_adepta_sororitas/celestian_sacresants"},
             Row{"imperium_agents_of_the_imperium", "imperium_agents_of_the_imperium/inquisitor_coteaz",
                 "imperium_agents_of_the_imperium/inquisitorial_chimera", "imperium_agents_of_the_imperium/inquisitorial_agents"},
             Row{"imperium_astra_militarum", "imperium_astra_militarum_library/ursula_creed",
                 "imperium_astra_militarum_library/taurox_prime", "imperium_astra_militarum_library/tempestus_scions"},
             Row{"aeldari_craftworlds", "aeldari_aeldari_library/farseer", "aeldari_aeldari_library/wave_serpent",
                 "aeldari_aeldari_library/guardian_defenders"},
             Row{"aeldari_craftworlds", "aeldari_aeldari_library/yvraine", "aeldari_aeldari_library/ynnari_raider",
                 "aeldari_aeldari_library/ynnari_kabalite_warriors"},
             Row{"aeldari_craftworlds", "aeldari_aeldari_library/yvraine", "aeldari_aeldari_library/ynnari_venom",
                 "aeldari_aeldari_library/ynnari_incubi"},
             Row{"tyranids", "tyranids/hive_tyrant", "library_tyranids/tyrannocyte", "tyranids/termagants"},
         }) {
        SCOPED_TRACE(row.transport);
        const Faction& f = faction(row.faction);
        const Catalogue& c = *f.loaded.data;
        ArmyList l{"M213", f.id, {unit_of(row.warlord), unit_of(row.transport), unit_of(row.passenger)}, BattleSize::StrikeForce,
                   std::nullopt};
        l.units[2].embarked_in = 1;
        std::string why = "no detachment";
        for (const Detachment& d : c.detachments) {
            for (const std::string& keyword : army_faction_keywords(c)) {
                const std::vector<std::string> dets{d.name};
                const auto dispositions = available_dispositions(c, std::span<const std::string>(dets));
                if (dispositions.empty()) continue;
                l.roster = ArmyRoster{keyword, dets, dispositions.front(), ArmyWarlord{0, l.units[0].models.front().type}};
                const std::vector<ArmyProblem> p = army_problems(l, f, factions().resolve);
                if (!p.empty() && why == "no detachment") why = p.front().reason;
                if (p.empty()) why.clear();
                if (why.empty()) break;
            }
            if (why.empty()) break;
        }
        EXPECT_EQ(why, "");
        // Without the unit aboard the list is refused (18.01).
        l.units[2].embarked_in.reset();
        const std::vector<ArmyProblem> empty = army_problems(l, f, factions().resolve);
        EXPECT_TRUE(std::any_of(empty.begin(), empty.end(), [](const ArmyProblem& p) {
            return has(p.reason, "a unit must be embarked within each DEDICATED TRANSPORT");
        }));
    }
}

// ==== Rapid Deployment, played (D-231 section 5) ====

namespace {

// Inquisitorial Agents embarked within an Inquisitorial Chimera (side A), Termagants (side B); with army rules or without.
GameState chimera_battle(bool army_rules) {
    ArmyList l{"M213", "imperium_agents_of_the_imperium",
               {unit_of("imperium_agents_of_the_imperium/inquisitor_coteaz"),
                unit_of("imperium_agents_of_the_imperium/inquisitorial_chimera"),
                unit_of("imperium_agents_of_the_imperium/inquisitorial_agents")},
               BattleSize::StrikeForce, std::nullopt};
    const Catalogue& c = *faction("imperium_agents_of_the_imperium").loaded.data;
    const std::vector<std::string> dets{c.detachments.front().name};
    l.roster = ArmyRoster{army_faction_keywords(c).front(), dets,
                          available_dispositions(c, std::span<const std::string>(dets)).front(),
                          ArmyWarlord{0, l.units[0].models.front().type}};
    Json agents = scenario_unit(l.units[2], 30.0f);
    agents["embarked_in"] = 1;
    agents.erase("formation");
    Json s = small_battle({scenario_unit(l.units[0], 10.0f), scenario_unit(l.units[1], 30.0f), agents}, {termagants()});
    s["points_limit"] = 2000;
    if (army_rules) add_army_rules(s, l, tyranids_strike_force(), factions().all, factions().resolve);
    return build_game_state(s, factions().resolve);
}

GameAction neutral(const GameState& gs) {
    if (const auto* r = std::get_if<decision::RollDice>(&gs.pending->kind)) return action::RollDice{r->roll, r->unit};
    if (std::holds_alternative<decision::UseStratagems>(gs.pending->kind)) return action::DeclineStratagems{};
    return neutral_action(gs);
}

}  // namespace

TEST(AR_RapidDeployment, UnitsDisembarkFromTheChimeraAfterItAdvanced) {
    for (const bool army_rules : {true, false}) {
        SCOPED_TRACE(army_rules);
        GameState gs = chimera_battle(army_rules);
        const UnitId chimera = gs.units[1].id;
        ASSERT_EQ(gs.embarked.size(), 1u);
        const UnitId agents = gs.embarked.front().unit.id;
        EXPECT_EQ(spaces_used(gs, chimera), static_cast<int>(gs.embarked.front().unit.models.size()));
        (void)start_game_paced(gs);
        const auto move_units = [](const GameState& g) {
            return g.flow.stage == Stage::MoveUnits && std::holds_alternative<decision::MoveUnits>(g.pending->kind) &&
                   g.pending->side == Side::A;
        };
        for (int i = 0; i < 400 && gs.pending && !move_units(gs); ++i) (void)apply_action_paced(gs, decider(gs), neutral(gs));
        ASSERT_TRUE(move_units(gs));
        const action::StartDisembark shock{agents, DisembarkMode::Shock};
        EXPECT_FALSE(validate_action(gs, Side::A, shock).ok());  // it hasn't Advanced yet
        // The Chimera's Advance move: its roll, then a move of 1" toward the enemy.
        ASSERT_TRUE(validate_action(gs, Side::A, action::StartMove{chimera, MoveType::Advance, std::nullopt}).ok());
        (void)apply_action_paced(gs, Side::A, action::StartMove{chimera, MoveType::Advance, std::nullopt});
        for (int i = 0; i < 10 && gs.pending && !move_units(gs); ++i) (void)apply_action_paced(gs, decider(gs), neutral(gs));
        ASSERT_TRUE(move_units(gs));
        ASSERT_TRUE(gs.find_unit(chimera)->turn_flags.advanced);
        const ValidationResult v = validate_action(gs, Side::A, shock);
        EXPECT_EQ(v.ok(), army_rules);
        // No other mode is open after an Advance (18.04).
        for (const DisembarkMode m : {DisembarkMode::Rapid, DisembarkMode::Tactical, DisembarkMode::Combat, DisembarkMode::Assault}) {
            EXPECT_FALSE(validate_action(gs, Side::A, action::StartDisembark{agents, m}).ok());
        }
        if (!army_rules) continue;
        (void)apply_action_paced(gs, Side::A, shock);
        const std::optional<action::DeployUnit> spot = propose_disembark(gs, agents, DisembarkMode::Shock);
        ASSERT_TRUE(spot.has_value());
        ASSERT_TRUE(validate_action(gs, Side::A, *spot).ok());
        (void)apply_action_paced(gs, Side::A, *spot);
        const Unit* out = gs.find_unit(agents);
        ASSERT_NE(out, nullptr);
        EXPECT_TRUE(gs.embarked.empty());
        EXPECT_TRUE(out->turn_flags.cannot_charge);  // app 18.07
        EXPECT_FALSE(out->battle_shocked);
    }
}
