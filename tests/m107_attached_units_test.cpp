// M107 (D-109): Leader, Support and Attached Units (19, 24.22, 24.34). An attached unit is formed before the battle (the
// Muster Armies step) from a scenario's or an army list's "attached_to" and played as one unit: 19.02's toughness, the
// leader's own CHARACTER group (05.03) with [PRECISION] (24.28), keywords and core abilities per model (19.03, 19.04),
// points per part (D-076). The Chaos Lord leads Legionaries and the Hive Tyrant Tyrant Guard; no datasheet has Support,
// and the engine-level tests make the V1 Intercessors an attached unit with a stand-in leader (as D-101 part 8, D-106 to
// D-108 used stand-ins).

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <string>
#include <variant>
#include <vector>

#include "core/data/army_list.hpp"
#include "core/data/attachment.hpp"
#include "core/data/datasheet.hpp"
#include "core/data/load_error.hpp"
#include "core/data/scenario_loader.hpp"
#include "core/dice/dice.hpp"
#include "core/engine/engine.hpp"
#include "core/engine/replay.hpp"
#include "core/geometry/coherency.hpp"
#include "core/geometry/pose.hpp"
#include "core/model/attached.hpp"
#include "core/model/keywords.hpp"
#include "core/rules/attack_sequence.hpp"
#include "core/rules/attacks.hpp"
#include "core/rules/core_abilities.hpp"
#include "core/rules/mortal_wounds.hpp"
#include "core/rules/terrain.hpp"
#include "core/geometry/terrain_shape.hpp"
#include "core/serialization/engine_json.hpp"
#include "core/serialization/json.hpp"
#include "core/state/deployment.hpp"
#include "core/state/points_destroyed.hpp"
#include "core/state/queries.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using wh40k::test::decider;
using wh40k::test::events_of;
using wh40k::test::in;
using wh40k::test::rejection;
using wh40k::test::repo_root;
using wh40k::test::shoot_step_state;
using Json = nlohmann::json;

namespace {

constexpr const char* kFixture = "tests/data/scenarios/m107_attached_24x24.json";
constexpr std::size_t kMarines = 0;
constexpr std::size_t kGants = 1;
constexpr std::size_t kFleshborer = 0;

Json fixture_json() { return read_json_file(repo_root() / kFixture); }
Json rosters_json() { return read_json_file(repo_root() / "data/scenarios/rosters_44x60.json"); }

DatasheetResolver files() {
    return [](const std::string& unit_file) { return load_datasheet(repo_root() / unit_file); };
}

GameState build(const Json& scenario, const DatasheetResolver& resolve = files()) {
    return build_game_state(scenario, resolve);
}

// The DataError build_game_state throws, or "" when it builds.
std::string refusal(const Json& scenario, const DatasheetResolver& resolve = files()) {
    try {
        (void)build_game_state(scenario, resolve);
    } catch (const DataError& e) {
        return e.what();
    }
    return "";
}

// The rosters scenario with side `side`'s unit `unit` attached to its unit `to` (its formation dropped).
Json rosters_attaching(const char* side, std::size_t unit, std::size_t to) {
    Json j = rosters_json();
    Json& u = j["sides"][side]["units"][unit];
    u["attached_to"] = to;
    u.erase("formation");
    return j;
}

// A resolver whose Chaos Lord has these abilities instead of its own core Leader, and these bodyguards (stand-ins).
DatasheetResolver lord_as(std::vector<std::string> abilities, std::vector<std::string> bodyguards) {
    return [abilities, bodyguards](const std::string& unit_file) {
        Datasheet ds = load_datasheet(repo_root() / unit_file);
        if (ds.name != "Chaos Lord") return ds;
        std::erase_if(ds.abilities, [](const AbilityText& a) {
            return a.ability && (std::holds_alternative<unit_ability::Leader>(*a.ability) ||
                                 std::holds_alternative<unit_ability::Support>(*a.ability));
        });
        for (const std::string& a : abilities) ds.abilities.push_back(make_ability_text(a, "stand-in (M107)"));
        ds.bodyguards = bodyguards;
        return ds;
    };
}

Json chaos_lord_entry() { return rosters_json()["sides"]["A"]["units"][1]; }

void give(std::vector<AbilityText>& to, const std::vector<std::string>& abilities) {
    for (const std::string& a : abilities) to.push_back(make_ability_text(a, "stand-in (M107)"));
}

// The V1 Intercessors (unit 1) as an attached unit: models 1-4 the bodyguard, model 5 a stand-in CHARACTER leader.
void attach_stand_in_leader(Unit& u, const std::vector<std::string>& leader_abilities = {}) {
    AttachedUnit part;
    part.role = AttachedRole::Leader;
    part.name = "Stand-in Captain";
    part.faction_keywords = u.faction_keywords;
    part.keywords = {"Infantry", "Character"};
    give(part.abilities, leader_abilities);
    part.models = {u.models.back().id};
    u.attached.push_back(part);
}

// Side B's Shoot step on the V1 scenario (Termagants at the Intercessors), the Intercessors attached as above, every
// Fleshborer (S 5 against T 5: wounds on 4+) with these abilities and this D.
GameState gants_at_attached(std::vector<WeaponAbility> abilities, DiceExpr damage = DiceExpr::fixed(1),
                            const std::vector<std::string>& leader_abilities = {}) {
    GameState gs = shoot_step_state(Side::B);
    attach_stand_in_leader(gs.units[kMarines], leader_abilities);
    for (Model& m : gs.units[kGants].models) {
        WeaponProfile& p = m.weapons[kFleshborer].profiles[0];
        p.abilities.insert(p.abilities.end(), abilities.begin(), abilities.end());
        p.damage = damage;
    }
    return gs;
}

action::Shoot fleshborers(const GameState& gs, std::size_t n) {
    action::Shoot a{gs.units[kGants].id, ShootingType::Normal, {}};
    for (std::size_t i = 0; i < n; ++i) {
        a.shots.push_back(ShotDeclaration{gs.units[kGants].models[i].id, kFleshborer, 0, gs.units[kMarines].id});
    }
    return a;
}

GameState round_trip(const GameState& gs) { return Json(gs).get<GameState>(); }

bool mentions(const std::string& s, const std::string& part) { return s.find(part) != std::string::npos; }

std::vector<ModelId> ids(const Unit& u) {
    std::vector<ModelId> out;
    for (const Model& m : u.models) out.push_back(m.id);
    return out;
}

const Faction& csm_faction() {
    static const std::vector<Faction> factions = load_factions(repo_root());
    return *find_faction(factions, "chaos_space_marines");
}

ArmyList stock_csm() { return load_army(repo_root() / "data/armies/chaos_space_marines_incursion.json"); }

}  // namespace

// ==== The data (D-109 part 2) ====

TEST(D109_Data, TheLeadersBodyguardsComeFromBSData) {
    const Datasheet lord = load_datasheet(repo_root() / "data/units/chaos_chaos_space_marines/chaos_lord.json");
    EXPECT_EQ(lord.bodyguards, (std::vector<std::string>{"Chosen", "Legionaries", "Nemesis Claw", "Red Corsairs Raiders"}));
    EXPECT_EQ(leader_role(lord), AttachedRole::Leader);
    const Datasheet tyrant = load_datasheet(repo_root() / "data/units/tyranids/hive_tyrant.json");
    EXPECT_EQ(tyrant.bodyguards, std::vector<std::string>{"Tyrant Guard"});
    EXPECT_EQ(leader_role(tyrant), AttachedRole::Leader);
    for (const char* f : {"legionaries", "havocs", "chaos_terminator_squad", "termagants", "genestealers", "tyrant_guard",
                          "screamer_killer", "tyrannofex", "intercessor_squad"}) {
        const Datasheet ds = load_datasheet(repo_root() / wh40k::test::shipped_unit_file(f));
        EXPECT_TRUE(ds.bodyguards.empty()) << f;
        EXPECT_FALSE(leader_role(ds).has_value()) << f;
    }
}

TEST(D109_Data, BodyguardsWithoutLeaderOrSupportAreCorruptData) {
    Json j = read_json_file(repo_root() / "data/units/chaos_chaos_space_marines/havocs.json");
    j["bodyguards"] = {"Legionaries"};
    try {
        (void)parse_datasheet(j);
        ADD_FAILURE() << "refused";
    } catch (const DataError& e) {
        EXPECT_TRUE(mentions(e.what(), "19.01 (D-109)")) << e.what();
    }
}

TEST(D109_Data, CannotLeadNamesTheRuleAndTheBodyguards) {
    const Datasheet lord = load_datasheet(repo_root() / "data/units/chaos_chaos_space_marines/chaos_lord.json");
    const Datasheet legionaries = load_datasheet(repo_root() / "data/units/chaos_chaos_space_marines/legionaries.json");
    const Datasheet havocs = load_datasheet(repo_root() / "data/units/chaos_chaos_space_marines/havocs.json");
    EXPECT_FALSE(cannot_lead(lord, legionaries).has_value());
    EXPECT_EQ(cannot_lead(lord, havocs).value(),
              "19.01: Chaos Lord can't lead Havocs (it can lead Chosen, Legionaries, Nemesis Claw, Red Corsairs Raiders)");
    EXPECT_EQ(cannot_lead(havocs, legionaries).value(),
              "19.01: Havocs has neither Leader (24.22) nor Support (24.34), so it leads no unit");
}

// ==== 19.01 Forming Attached Units (the scenario) ====

TEST(R19_01_FormingAttachedUnits, EachAttachmentFormsOneUnitTheBodyguardsModelsFirst) {
    const GameState gs = build(fixture_json());
    ASSERT_EQ(gs.units.size(), 2u);  // four entries, two units (19.01: "a single unit for all rules purposes")
    const Unit& csm = gs.units[0];
    EXPECT_EQ(csm.id, UnitId{1});
    EXPECT_EQ(csm.name, "Legionaries");
    ASSERT_EQ(csm.models.size(), 11u);
    for (std::uint32_t i = 0; i < 11; ++i) EXPECT_EQ(csm.models[i].id, ModelId{i + 1});
    EXPECT_EQ(csm.models.back().type_name, "Chaos Lord");
    ASSERT_EQ(csm.attached.size(), 1u);
    EXPECT_EQ(csm.attached[0].role, AttachedRole::Leader);
    EXPECT_EQ(csm.attached[0].name, "Chaos Lord");
    EXPECT_EQ(csm.attached[0].models, std::vector<ModelId>{ModelId{11}});
    EXPECT_TRUE(std::find(csm.attached[0].keywords.begin(), csm.attached[0].keywords.end(), "Character") !=
                csm.attached[0].keywords.end());
    // Rules Appendix: the attached unit's starting strength is all of its models; D-076: points and wounds in all.
    EXPECT_EQ(csm.starting_strength, 11);
    EXPECT_EQ(csm.points, 180 + 95);
    EXPECT_EQ(csm.starting_wounds, 10 * 2 + 5);
    EXPECT_EQ(csm.attached[0].points, 95);
    EXPECT_EQ(csm.attached[0].starting_wounds, 5);
    EXPECT_EQ(bodyguard_points(csm), 180);
    EXPECT_EQ(bodyguard_starting_wounds(csm), 20);
    const Unit& nids = gs.units[1];
    EXPECT_EQ(nids.id, UnitId{2});
    EXPECT_EQ(attached_unit_name(nids), "Tyrant Guard + Hive Tyrant");
    EXPECT_EQ(ids(nids), (std::vector<ModelId>{ModelId{12}, ModelId{13}, ModelId{14}, ModelId{15}}));
    EXPECT_EQ(nids.attached.at(0).models, std::vector<ModelId>{ModelId{15}});
    EXPECT_EQ(attached_part_of(nids, ModelId{15}), &nids.attached[0]);
    EXPECT_EQ(attached_part_of(nids, ModelId{12}), nullptr);
    EXPECT_TRUE(is_bodyguard_model(nids, ModelId{14}));
    EXPECT_FALSE(is_bodyguard_model(nids, ModelId{15}));
}

TEST(R19_01_FormingAttachedUnits, TheBodyguardsFormationSetsUpTheWholeUnitCoherently) {
    const GameState gs = build(fixture_json());
    for (const Unit& u : gs.units) {
        EXPECT_TRUE(unit_coherency(u).ok()) << u.name;  // 03.03: the attached unit's coherency
        const Rect zone = zone_rect(gs.battlefield, gs.side(u.side).deployment_zone.value());
        for (const Model& m : u.models) EXPECT_TRUE(wholly_within(zone, pose_of(m))) << m.id.v;
    }
}

TEST(R19_01_FormingAttachedUnits, WithoutAnAttachmentTheUnitsAreNumberedAsBefore) {
    const GameState gs = load_scenario(repo_root() / "data/scenarios/rosters_44x60.json", repo_root());
    std::uint32_t next = 1;
    for (std::size_t i = 0; i < gs.units.size(); ++i) {
        EXPECT_EQ(gs.units[i].id, UnitId{static_cast<std::uint32_t>(i + 1)});
        EXPECT_TRUE(gs.units[i].attached.empty());
        for (const Model& m : gs.units[i].models) EXPECT_EQ(m.id, ModelId{next++});
    }
    EXPECT_EQ(Json(gs.units[0]).contains("attached"), false);  // omitted: older states read and write as before
}

TEST(R19_01_FormingAttachedUnits, ALeaderBeforeItsBodyguardInTheListIsNumberedWithIt) {
    // The Hive Tyrant first, attached to the Tyrant Guard after it: one unit at the Tyrant Guard's place.
    Json j = fixture_json();
    Json& units = j["sides"]["B"]["units"];
    Json tyrant = units[1];
    Json guard = units[0];
    tyrant["attached_to"] = 1;
    units = Json::array({tyrant, guard});
    const GameState gs = build(j);
    ASSERT_EQ(gs.units.size(), 2u);
    EXPECT_EQ(gs.units[1].name, "Tyrant Guard");
    EXPECT_EQ(gs.units[1].models.back().type_name, "Hive Tyrant");
    EXPECT_EQ(gs.units[1].attached.at(0).models, std::vector<ModelId>{ModelId{15}});
}

TEST(R19_01_FormingAttachedUnits, AUnitThatCantLeadIsRefused) {
    // Havocs (unit 4) have neither Leader nor Support; the Chaos Lord can't lead Havocs.
    EXPECT_TRUE(mentions(refusal(rosters_attaching("A", 3, 0)),
                            "19.01: Havocs has neither Leader (24.22) nor Support (24.34), so it leads no unit"));
    EXPECT_TRUE(mentions(refusal(rosters_attaching("A", 1, 3)),
                            "19.01: Chaos Lord can't lead Havocs (it can lead Chosen, Legionaries, Nemesis Claw, Red "
                            "Corsairs Raiders)"));
    // The Hive Tyrant leads Tyrant Guard, not Termagants.
    EXPECT_TRUE(mentions(refusal(rosters_attaching("B", 4, 0)), "19.01: Hive Tyrant can't lead Termagants"));
    // The Hive Tyrant can lead the Tyrant Guard: the rosters' formations, hand-placed for separate units, then put the
    // attached unit's extra model on the Tyrannofex (03.02), not a 19.01 refusal.
    EXPECT_TRUE(mentions(refusal(rosters_attaching("B", 4, 3)), "03.02 / D-064: model 56 of unit 9 'Tyrant Guard'"));
}

TEST(R19_01_FormingAttachedUnits, TheIndexMustBeAnotherUnitOfTheSideAndTheLeaderTakesNoFormation) {
    EXPECT_TRUE(mentions(refusal(rosters_attaching("A", 1, 9)), "19.01 (D-109): 'attached_to' must be the index"));
    EXPECT_TRUE(mentions(refusal(rosters_attaching("A", 1, 1)), "19.01: Chaos Lord is attached to itself"));
    Json j = rosters_attaching("A", 1, 0);
    j["sides"]["A"]["units"][1]["formation"] = rosters_json()["sides"]["A"]["units"][1]["formation"];
    EXPECT_TRUE(mentions(refusal(j), "19.01 (D-109): an attached unit is set up with its bodyguard unit"));
    Json negative = rosters_attaching("A", 1, 0);
    negative["sides"]["A"]["units"][1]["attached_to"] = -1;
    EXPECT_TRUE(mentions(refusal(negative), "19.01 (D-109): 'attached_to' must be the index"));
}

TEST(R24_22_Leader, EachBodyguardHasOneLeader) {
    Json j = rosters_attaching("A", 1, 0);
    Json second = chaos_lord_entry();
    second.erase("formation");
    second["attached_to"] = 0;
    j["sides"]["A"]["units"].push_back(second);
    EXPECT_TRUE(mentions(refusal(j), "24.22: Legionaries (unit 1) already has a leader unit attached (Chaos Lord, "
                                        "unit 2): each bodyguard unit can have one leader and one support unit"));
    // Each of the two Legionaries units can have its own.
    j["sides"]["A"]["units"][5]["attached_to"] = 4;
    const GameState gs = build(j);
    EXPECT_EQ(gs.units[0].attached.size(), 1u);
    EXPECT_EQ(gs.units[3].attached.size(), 1u);
    EXPECT_EQ(gs.units[3].name, "Legionaries");
}

TEST(R19_01_FormingAttachedUnits, AUnitAttachedToAnotherCantBeABodyguard) {
    // Own decision (D-109 part 3): stand-in Chaos Lords that may lead Chaos Lords: one attached to Legionaries, the
    // other attached to that one.
    Json j = rosters_attaching("A", 1, 0);
    Json second = chaos_lord_entry();
    second.erase("formation");
    second["attached_to"] = 1;
    j["sides"]["A"]["units"].push_back(second);
    EXPECT_TRUE(mentions(refusal(j, lord_as({"Leader"}, {"Legionaries", "Chaos Lord"})),
                            "19.01 (D-109): Chaos Lord (unit 2) is attached to another unit, so it can't be a "
                            "bodyguard unit"));
}

TEST(R24_34_Support, ASupportUnitIsThePartAfterTheLeaderAndOneIsAllowed) {
    // A stand-in support datasheet ("stand-in/support.json": the Chaos Lord's with Support instead of Leader, named
    // "Stand-in Support"), listed first and attached to the first Legionaries with the real Chaos Lord.
    const DatasheetResolver resolve = [](const std::string& unit_file) {
        if (unit_file != "stand-in/support.json") return load_datasheet(repo_root() / unit_file);
        Datasheet ds = load_datasheet(repo_root() / "data/units/chaos_chaos_space_marines/chaos_lord.json");
        ds.name = "Stand-in Support";
        std::erase_if(ds.abilities, [](const AbilityText& a) {
            return a.ability && std::holds_alternative<unit_ability::Leader>(*a.ability);
        });
        ds.abilities.push_back(make_ability_text("Support", "stand-in (M107)"));
        return ds;
    };
    Json j = rosters_json();
    Json& units = j["sides"]["A"]["units"];
    Json support = chaos_lord_entry();
    support["unit_file"] = "stand-in/support.json";
    support.erase("formation");
    support["attached_to"] = 1;  // the Legionaries, once this entry is first
    units[1]["attached_to"] = 1;
    units[1].erase("formation");
    units.insert(units.begin(), support);
    const GameState gs = build_game_state(j, resolve);
    const Unit& u = gs.units.at(0);
    EXPECT_EQ(u.name, "Legionaries");
    ASSERT_EQ(u.attached.size(), 2u);
    EXPECT_EQ(u.attached[0].role, AttachedRole::Leader);  // the leader part first, whatever the list order
    EXPECT_EQ(u.attached[0].name, "Chaos Lord");
    EXPECT_EQ(u.attached[1].role, AttachedRole::Support);
    EXPECT_EQ(u.attached[1].name, "Stand-in Support");
    EXPECT_EQ(attached_part(u, AttachedRole::Support), &u.attached[1]);
    EXPECT_EQ(u.models.size(), 12u);
    EXPECT_EQ(u.attached[1].models, std::vector<ModelId>{u.models.back().id});
    EXPECT_EQ(attached_unit_name(u), "Legionaries + Chaos Lord + Stand-in Support");
    EXPECT_EQ(round_trip(gs), gs);
    // A second support on the same bodyguard is refused (24.34).
    Json twice = j;
    twice["sides"]["A"]["units"].push_back(twice["sides"]["A"]["units"][0]);
    EXPECT_TRUE(mentions(refusal(twice, resolve), "24.34: Legionaries (unit 2) already has a support unit attached"));
}

// ==== 19.01 in army lists and custom battles ====

TEST(R19_01_FormingAttachedUnits, AnArmyListAttachesByIndexAndKeepsItsFile) {
    ArmyList list = stock_csm();
    EXPECT_TRUE(army_problems(list, csm_faction(), caching_datasheet_resolver(repo_root())).empty());
    EXPECT_EQ(army_file_text(list).find("attached_to"), std::string::npos);  // older lists read and write as before
    list.units[1].attached_to = 0;  // the Chaos Lord leads the first Legionaries
    EXPECT_TRUE(army_problems(list, csm_faction(), caching_datasheet_resolver(repo_root())).empty());
    const std::string text = army_file_text(list);
    const std::size_t file = text.find("chaos_lord.json");
    ASSERT_NE(file, std::string::npos);
    EXPECT_LT(text.find("\"attached_to\": 0", file), text.find("\"models\"", file));  // after unit_file
    EXPECT_EQ(Json::parse(text).get<ArmyList>(), list);
    EXPECT_EQ(formed_units(list), (std::vector<std::vector<std::size_t>>{{0, 1}, {2}, {3}, {4}}));
    // The Chaos Lord can't lead the Havocs.
    list.units[1].attached_to = 3;
    const std::vector<ArmyProblem> p = army_problems(list, csm_faction(), caching_datasheet_resolver(repo_root()));
    ASSERT_EQ(p.size(), 1u);
    EXPECT_EQ(p[0].unit, std::optional<std::size_t>{1});
    EXPECT_TRUE(mentions(p[0].reason, "19.01: Chaos Lord can't lead Havocs"));
}

TEST(R24_34_Support, ARostersSupportUnitMustBeAttached) {
    // 25.04: "Each support unit in your roster must be attached to a bodyguard unit" (stand-in: a Support Chaos Lord).
    const DatasheetResolver resolve = lord_as({"Support"}, {"Legionaries"});
    ArmyList list = stock_csm();
    std::vector<ArmyProblem> p = army_problems(list, csm_faction(), resolve);
    ASSERT_EQ(p.size(), 1u);
    EXPECT_EQ(p[0].unit, std::optional<std::size_t>{1});
    EXPECT_TRUE(mentions(p[0].reason, "25.04: Chaos Lord is a support unit (24.34)")) << p[0].reason;
    list.units[1].attached_to = 4;
    p = army_problems(list, csm_faction(), resolve);
    EXPECT_TRUE(std::none_of(p.begin(), p.end(), [](const ArmyProblem& x) { return mentions(x.reason, "25.04"); }));
}

TEST(R19_01_FormingAttachedUnits, ACustomBattleSetsTheAttachedUnitUpAsOne) {
    const std::vector<Faction> factions = load_factions(repo_root());
    const DatasheetResolver resolve = caching_datasheet_resolver(repo_root());
    ArmyList csm = stock_csm();
    csm.units[1].attached_to = 0;
    ArmyList nids = load_army(repo_root() / "data/armies/tyranids_incursion.json");
    nids.units[4].attached_to = 3;  // the Hive Tyrant leads the Tyrant Guard
    for (const DeploymentMode mode : {DeploymentMode::Auto, DeploymentMode::Hand}) {
        const Json scenario = custom_battle_scenario(csm, nids, Side::A, factions, resolve, mode);
        const Json& lord = scenario["sides"]["A"]["units"][1];
        EXPECT_EQ(lord["attached_to"], 0);
        EXPECT_FALSE(lord.contains("formation"));
        const GameState gs = build_game_state(scenario, resolve);
        const std::vector<Unit>& units = mode == DeploymentMode::Auto ? gs.units : gs.undeployed;
        ASSERT_EQ(units.size(), 4u + 8u);  // five and nine entries, one attachment each
        EXPECT_EQ(units[0].models.size(), 11u);
        EXPECT_EQ(units[0].attached.at(0).name, "Chaos Lord");
        EXPECT_EQ(units[0].points, 180 + 95);
        if (mode == DeploymentMode::Auto) {
            EXPECT_TRUE(unit_coherency(units[0]).ok());
        } else {
            // D-081: the attached unit is set up by hand with one set-up (its proposal places every model).
            GameState play = gs;
            (void)start_game(play);
            ASSERT_TRUE(play.pending && std::holds_alternative<decision::DeployUnits>(play.pending->kind));
            bool found = false;
            for (const SetUpProposal& p : deployment_proposals(play, Side::A)) {
                if (p.unit != units[0].id) continue;
                found = true;
                ASSERT_TRUE(p.action.has_value());
                EXPECT_EQ(p.action->models.size(), 11u);
            }
            EXPECT_TRUE(found);
        }
    }
}

// ==== 19.02 Attacking Attached Units, the app's 05.02.01 ====

TEST(R19_02_AttackingAttachedUnits, TheHighestToughnessOfTheBodyguardModelsIsUsed) {
    GameState gs = build(fixture_json());
    Unit& guard = gs.units[1];
    EXPECT_EQ(target_toughness(guard), 8);  // Tyrant Guard T 8, not the Hive Tyrant's T 10
    // Only the leader left: its T (05.02.01's second clause).
    std::erase_if(guard.models, [&](const Model& m) { return is_bodyguard_model(guard, m.id); });
    EXPECT_EQ(target_toughness(guard), 10);
}

TEST(R05_02_01_MultipleToughness, AUnitOfMixedToughnessUsesTheHighest) {
    Unit u = wh40k::test::load_v1_scenario().units[kMarines];
    u.models[2].characteristics.toughness = 7;
    EXPECT_EQ(target_toughness(u), 7);  // V1 threw here: no datasheet has mixed T
    u.models.clear();
    EXPECT_THROW((void)target_toughness(u), std::logic_error);
}

TEST(R05_03_SaveRolls, TheLeadersCharacterGroupComesAfterTheBodyguards) {
    const GameState gs = build(fixture_json());
    const Unit& csm = gs.units[0];
    const std::vector<AllocationGroup> groups = create_allocation_groups(csm);
    ASSERT_EQ(groups.size(), 2u);
    EXPECT_FALSE(groups[0].character);
    EXPECT_EQ(groups[0].models.size(), 10u);  // every Legionary: W 2, Sv 3+
    EXPECT_TRUE(groups[1].character);
    EXPECT_EQ(groups[1].models, std::vector<ModelId>{ModelId{11}});
    EXPECT_FALSE(check_allocation_order(csm, groups, std::vector<std::size_t>{0, 1}).has_value());
    const auto refused = check_allocation_order(csm, groups, std::vector<std::size_t>{1, 0});
    ASSERT_TRUE(refused.has_value());
    EXPECT_TRUE(mentions(*refused, "05.03: ")) << *refused;
}

TEST(R06_02_MortalWounds, TheBodyguardModelsSufferThemFirst) {
    const GameState gs = build(fixture_json());
    const Unit& nids = gs.units[1];
    EXPECT_EQ(mortal_wound_candidates(nids), (std::vector<ModelId>{ModelId{12}, ModelId{13}, ModelId{14}}));
    Unit tyrant_alone = nids;
    std::erase_if(tyrant_alone.models, [&](const Model& m) { return is_bodyguard_model(nids, m.id); });
    EXPECT_EQ(mortal_wound_candidates(tyrant_alone), std::vector<ModelId>{ModelId{15}});
}

TEST(R24_28_Precision, TheAttackerCanSelectTheLeadersGroup) {
    GameState gs = gants_at_attached({ability::Precision{}});
    ScriptedDice dice{4, 4, 4, 4};  // two hits, two wounds
    (void)apply_action(gs, Side::B, fleshborers(gs, 2), dice);
    ASSERT_TRUE(gs.pending && std::holds_alternative<decision::SelectPrecisionGroup>(gs.pending->kind));
    const ModelId leader = gs.units[kMarines].models.back().id;
    // Only the leader is a CHARACTER model (19.03: the bodyguard models don't gain its keyword).
    EXPECT_EQ(legal_actions(gs, Side::B), (std::vector<GameAction>{action::SelectPrecisionGroup{leader},
                                                                    action::SelectPrecisionGroup{std::nullopt}}));
    EXPECT_FALSE(rejection(gs, Side::B, action::SelectPrecisionGroup{gs.units[kMarines].models[0].id}).empty());
    // 05.03 then has one legal order (the bodyguard's group first, the leader's last), so it is declared for the
    // defender (M23); both failed saves go to the selected leader.
    ScriptedDice saves{1, 1};
    const auto selected = apply_action(gs, Side::B, action::SelectPrecisionGroup{leader}, saves);
    EXPECT_EQ(events_of<event::AllocationOrderDeclared>(selected).size(), 1u);
    EXPECT_EQ(round_trip(gs), gs);
    const auto resolved = events_of<event::SavesResolved>(wh40k::test::answer_casualties(gs));
    ASSERT_EQ(resolved.size(), 1u);
    for (const SaveStep& s : resolved[0].result.steps) EXPECT_EQ(s.damage->model, leader);
}

TEST(R24_28_Precision, IsNotAskedAtAUnitThatIsntAttached) {
    GameState gs = shoot_step_state(Side::B);
    for (Model& m : gs.units[kGants].models) m.weapons[kFleshborer].profiles[0].abilities.push_back(ability::Precision{});
    ScriptedDice dice{4, 4, 4, 4, 6, 6};  // two hits, two wounds, two saves
    const auto events = apply_action(gs, Side::B, fleshborers(gs, 2), dice);
    EXPECT_TRUE(events_of<event::PrecisionGroupSelected>(events).empty());
    EXPECT_FALSE(gs.pending && std::holds_alternative<decision::SelectPrecisionGroup>(gs.pending->kind));
}

TEST(R19_02_AttackingAttachedUnits, ALeadersLastModelLogsItsPartAndTheUnitStands) {
    GameState gs = gants_at_attached({ability::Precision{}}, DiceExpr::fixed(2));
    ScriptedDice dice{4, 4, 4, 4};
    (void)apply_action(gs, Side::B, fleshborers(gs, 2), dice);
    const ModelId leader = gs.units[kMarines].models.back().id;
    ScriptedDice saves{1, 6};
    (void)apply_action(gs, Side::B, action::SelectPrecisionGroup{leader}, saves);  // the order is the only one (M23)
    const std::vector<GameEvent> events = wh40k::test::answer_casualties(gs);
    const auto parts = events_of<event::AttachedPartDestroyed>(events);
    ASSERT_EQ(parts.size(), 1u);
    EXPECT_EQ(parts[0], (event::AttachedPartDestroyed{gs.units[kMarines].id, "Stand-in Captain", false}));
    EXPECT_TRUE(events_of<event::UnitDestroyed>(events).empty());  // 19.02: the unit is destroyed with its last model
    EXPECT_EQ(gs.units[kMarines].models.size(), 4u);
    EXPECT_FALSE(has_keyword(gs.units[kMarines], "Character"));  // FAQ Q51: its keyword went with it
    EXPECT_EQ(event_rule(GameEvent{parts[0]}), "19.04");
}

// ==== 19.03 Keywords In Attached Units ====

TEST(R19_03_KeywordsInAttachedUnits, TheUnitHasEveryKeywordAndEachModelOnlyItsOwn) {
    const GameState gs = build(fixture_json());
    const Unit& nids = gs.units[1];
    const Model& guard = nids.models.front();
    const Model& tyrant = nids.models.back();
    for (const char* k : {"Monster", "Character", "Psyker", "Infantry", "Tyranids"}) EXPECT_TRUE(has_keyword(nids, k)) << k;
    EXPECT_TRUE(is_character(nids, tyrant));
    EXPECT_FALSE(is_character(nids, guard));
    EXPECT_TRUE(is_monster_or_vehicle(nids, tyrant));
    EXPECT_FALSE(is_monster_or_vehicle(nids, guard));
    EXPECT_FALSE(model_has_keyword(nids, guard, "Psyker"));
    EXPECT_TRUE(model_has_keyword(nids, guard, "Infantry"));
    EXPECT_FALSE(model_has_keyword(nids, tyrant, "Infantry"));
    // 19.03's example: an [ANTI-PSYKER 4+] weapon has its threshold against the whole unit.
    WeaponProfile anti = gs.units[0].models[1].weapons[0].profiles[0];
    anti.abilities.push_back(ability::Anti{{"Psyker"}, 4});
    EXPECT_EQ(anti_critical_wound_on(anti, nids), 4);
    // FAQ Q51: once the Hive Tyrant is destroyed the unit is no longer a PSYKER unit.
    Unit guard_left = nids;
    guard_left.models.pop_back();
    EXPECT_FALSE(has_keyword(guard_left, "Psyker"));
    EXPECT_EQ(anti_critical_wound_on(anti, guard_left), 6);  // an unmodified 6 only
    // A destroyed attached unit has every part's keywords (D-109 part 5).
    Unit gone = nids;
    gone.models.clear();
    EXPECT_TRUE(has_keyword(gone, "Psyker"));
    EXPECT_TRUE(has_keyword(gone, "Infantry"));
}

TEST(R19_03_KeywordsInAttachedUnits, ExplosivesNeedsOnlyOneSuchModel) {
    // 15.05's EXPLOSIVES/GRENADES model: the Chaos Lord has GRENADES; the Legionaries too (each model its own).
    const GameState gs = build(fixture_json());
    const Unit& csm = gs.units[0];
    EXPECT_TRUE(is_explosives_or_grenades(csm, csm.models.back()));
    EXPECT_TRUE(is_explosives_or_grenades(csm, csm.models.front()));
    const Unit& nids = gs.units[1];
    EXPECT_FALSE(is_explosives_or_grenades(nids, nids.models.back()));
}

TEST(R19_03_KeywordsInAttachedUnits, TerrainReadsEachModelsOwnKeywords) {
    // 13.06 "INFANTRY/BEASTS/SWARM/MOBILE models can move horizontally through dense terrain features"; 13.08 / 13.09
    // "That model has the INFANTRY/BEASTS/SWARM keyword": the Tyrant Guard (INFANTRY) and the Hive Tyrant (MONSTER).
    GameState gs = build(fixture_json());
    const TerrainFeature wall{"wall", TerrainCategory::Dense, in(4), polygon_shape({wh40k::test::at(0, 12),
                                                                                    wh40k::test::at(24, 12),
                                                                                    wh40k::test::at(24, 12.5f),
                                                                                    wh40k::test::at(0, 12.5f)})};
    const Unit& nids = gs.units[1];
    const Model& guard = nids.models.front();
    const Model& tyrant = nids.models.back();
    EXPECT_TRUE(moves_through_dense(nids, guard));
    EXPECT_FALSE(moves_through_dense(nids, tyrant));
    EXPECT_FALSE(blocks_move(wall, nids, guard));
    EXPECT_TRUE(blocks_move(wall, nids, tyrant));
    EXPECT_TRUE(takes_cover_and_hides(nids, guard));
    EXPECT_FALSE(takes_cover_and_hides(nids, tyrant));
    // The unit as a whole (the bots' estimates): judged by its weakest model.
    EXPECT_FALSE(takes_cover_and_hides(nids));
    EXPECT_TRUE(blocks_move(wall, nids));
    // A unit that isn't attached reads its keywords as before.
    const Unit marines = wh40k::test::load_v1_scenario().units[kMarines];
    EXPECT_TRUE(takes_cover_and_hides(marines));
    EXPECT_FALSE(blocks_move(wall, marines));
    // 13.09: only the Tyrant Guard models in an area with a dense feature are hidden.
    TerrainArea ruin;
    ruin.name = "ruin";
    ruin.shape = polygon_shape({wh40k::test::at(0, 14), wh40k::test::at(24, 14), wh40k::test::at(24, 24),
                                wh40k::test::at(0, 24)});
    ruin.features.push_back(TerrainFeature{"rubble", TerrainCategory::Dense, in(1),
                                           polygon_shape({wh40k::test::at(1, 22), wh40k::test::at(2, 22),
                                                          wh40k::test::at(2, 23), wh40k::test::at(1, 23)})});
    gs.terrain.push_back(ruin);
    EXPECT_TRUE(is_hidden(gs, nids, guard));
    EXPECT_FALSE(is_hidden(gs, nids, tyrant));
}

// ==== 19.04 Abilities In Attached Units ====

TEST(R19_04_AbilitiesInAttachedUnits, EveryModelAbilitiesNeedEveryModel) {
    Unit u = wh40k::test::load_v1_scenario().units[kMarines];
    attach_stand_in_leader(u, {"Stealth", "Fights First", "Infiltrators"});
    EXPECT_FALSE(has_stealth(u));  // 24.33: the leader's alone gives its unit none
    EXPECT_FALSE(has_fights_first(u));
    EXPECT_FALSE(has_infiltrators(u));
    give(u.abilities, {"Stealth", "Fights First", "Infiltrators"});
    EXPECT_TRUE(has_stealth(u));
    EXPECT_TRUE(has_fights_first(u));
    EXPECT_TRUE(has_infiltrators(u));
    // The bodyguard's alone: not either.
    Unit bodyguard_only = wh40k::test::load_v1_scenario().units[kMarines];
    give(bodyguard_only.abilities, {"Stealth"});
    attach_stand_in_leader(bodyguard_only);
    EXPECT_FALSE(has_stealth(bodyguard_only));
    // Once only the leader is left, its own applies again.
    Unit leader_left = wh40k::test::load_v1_scenario().units[kMarines];
    attach_stand_in_leader(leader_left, {"Stealth"});
    leader_left.models.erase(leader_left.models.begin(), leader_left.models.end() - 1);
    EXPECT_TRUE(has_stealth(leader_left));
}

TEST(R24_24_LoneOperative, AnAttachedUnitHasItOnlyWhileEveryModelHasIt) {
    // App 24.24.01's two examples: a CHARACTER with Lone Operative leading a bodyguard with Lone Operative 15" (15" for
    // the whole unit), and leading one without (none, until only the CHARACTER is left).
    Unit both = wh40k::test::load_v1_scenario().units[kMarines];
    give(both.abilities, {"Lone Operative 15\""});
    attach_stand_in_leader(both, {"Lone Operative"});
    EXPECT_EQ(lone_operative_mm(both), in(15));
    Unit leader_only = wh40k::test::load_v1_scenario().units[kMarines];
    attach_stand_in_leader(leader_only, {"Lone Operative"});
    EXPECT_FALSE(lone_operative_mm(leader_only).has_value());
    leader_only.models.erase(leader_only.models.begin(), leader_only.models.end() - 1);
    EXPECT_EQ(lone_operative_mm(leader_only), in(12));
}

TEST(R24_31_Scouts, AnAttachedUnitTakesThePerModelRule) {
    // 24.02: each model's highest X, then the lowest of those (D-105); a model without Scouts gives the unit none.
    Unit u = wh40k::test::load_v1_scenario().units[kMarines];
    give(u.abilities, {"Scouts 8\""});
    attach_stand_in_leader(u, {"Scouts 6\""});
    EXPECT_EQ(scout_move_mm(u), in(6));
    Unit none = wh40k::test::load_v1_scenario().units[kMarines];
    give(none.abilities, {"Scouts 8\""});
    attach_stand_in_leader(none);
    EXPECT_FALSE(scout_move_mm(none).has_value());
}

TEST(R24_12_FeelNoPain, OnlyTheModelsWithItRollForItsWounds) {
    // FAQ Q64: "a rule that grants a model Feel No Pain ... only appl[ies] to that model".
    Unit u = wh40k::test::load_v1_scenario().units[kMarines];
    attach_stand_in_leader(u, {"Feel No Pain 5+"});
    const ModelId leader = u.models.back().id;
    EXPECT_EQ(model_feel_no_pain(u, u.models.back()), 5);
    EXPECT_FALSE(model_feel_no_pain(u, u.models.front()).has_value());
    EXPECT_EQ(unit_feel_no_pain(u), 5);
    // A bodyguard model loses its wound with no roll; the leader rolls one D6 per wound.
    const DamageResult bodyguard = resolve_damage(u, u.models.front().id, 1);
    EXPECT_TRUE(bodyguard.feel_no_pain.empty());
    EXPECT_EQ(bodyguard.wounds_lost, 1);
    EXPECT_THROW((void)resolve_damage(u, leader, 1), std::logic_error);  // a roll is needed
    const DamageResult saved = resolve_damage(u, leader, 2, [](const Unit&, ModelId, int) { return std::vector<int>{5, 1}; });
    EXPECT_EQ(saved.wounds_lost, 1);
}

TEST(R24_12_FeelNoPain, AnAttachedUnitsMortalWoundsReadEachDieAgainstItsModel) {
    // Both the bodyguard (6+) and the leader (4+) have it: the D6s are rolled together, one per mortal wound, each read
    // against the X of the model that would lose that wound (D-109 part 5).
    Unit u = wh40k::test::load_v1_scenario().units[kMarines];
    give(u.abilities, {"Feel No Pain 6+"});
    attach_stand_in_leader(u, {"Feel No Pain 4+"});
    EXPECT_EQ(unit_feel_no_pain(u), 4);
    std::vector<int> dice{5, 5};
    std::size_t next = 0;
    const FeelNoPainRoller roller = [&](const Unit&, ModelId, int wounds) {
        std::vector<int> out(dice.begin() + static_cast<std::ptrdiff_t>(next),
                             dice.begin() + static_cast<std::ptrdiff_t>(next) + wounds);
        next += static_cast<std::size_t>(wounds);
        return out;
    };
    const ModelId leader = u.models.back().id;
    const DamageResult bodyguard = resolve_damage(u, u.models.front().id, 1, roller);
    EXPECT_EQ(bodyguard.wounds_lost, 1);  // a 5 against 6+
    const DamageResult lord = resolve_damage(u, leader, 1, roller);
    EXPECT_EQ(lord.wounds_lost, 0);  // a 5 against 4+
}

TEST(R24_08_DeadlyDemise, OnlyAModelWithItRollsWhenDestroyed) {
    // The leader has Deadly Demise 1, the bodyguard not: a bodyguard model destroyed rolls nothing, the leader does.
    for (const bool at_leader : {false, true}) {
        GameState gs = gants_at_attached({ability::Precision{}}, DiceExpr::fixed(2), {"Deadly Demise 1"});
        ScriptedDice dice{4, 4, 4, 4};  // two hits, two wounds
        (void)apply_action(gs, Side::B, fleshborers(gs, 2), dice);
        const ModelId leader = gs.units[kMarines].models.back().id;
        ScriptedDice saves{1, 6};  // one failed save, D 2: one W 2 model destroyed
        (void)apply_action(gs, Side::B,
                           action::SelectPrecisionGroup{at_leader ? std::optional<ModelId>{leader} : std::nullopt}, saves);
        ASSERT_TRUE(gs.pending && std::holds_alternative<decision::OrderCasualties>(gs.pending->kind));
        (void)apply_action_paced(gs, Side::A, action::OrderCasualties{gs.units[kMarines].id, ids(gs.units[kMarines])});
        EXPECT_EQ(gs.units[kMarines].models.size(), 4u);
        EXPECT_EQ(find_model(gs.units[kMarines], leader) == nullptr, at_leader);
        if (!at_leader) {
            EXPECT_TRUE(gs.flow.deadly_demises.empty());  // a bodyguard model was destroyed
            continue;
        }
        ASSERT_EQ(gs.flow.deadly_demises.size(), 1u);  // 24.08: "Each time a model with this ability is destroyed"
        EXPECT_EQ(gs.flow.deadly_demises[0].model.id, leader);
        EXPECT_EQ(deadly_demise_choices(gs), std::vector<DiceExpr>{DiceExpr::fixed(1)});
        EXPECT_EQ(round_trip(gs), gs);
    }
}

// ==== D-076: points per part ====

TEST(D109_Points, EachPartCountsAsItsOwnUnit) {
    GameState gs = build(fixture_json());
    Unit& csm = gs.units[0];
    // The Chaos Lord destroyed and one Legionary down a wound: 95 + 180 x 1 / 20 = 104 points for side B.
    csm.models.pop_back();
    csm.models[0].wounds_remaining = 1;
    PointsTally t = points_destroyed(gs);
    EXPECT_EQ(t.destroyed[side_index(Side::B)], 104 * t.denominator);
    EXPECT_EQ(t.display[side_index(Side::B)], "104");
    // The whole unit destroyed: its full points.
    csm.models.clear();
    t = points_destroyed(gs);
    EXPECT_EQ(t.destroyed[side_index(Side::B)], 275 * t.denominator);
    // The denominator is the lcm of the parts' starting wounds (20, 5, 12, 10).
    EXPECT_EQ(points_denominator(gs), 60);
    EXPECT_NO_THROW(check_points_data(gs, "test"));
}

TEST(D109_Points, APartWithPointsButNoStartingWoundsIsCorrupt) {
    GameState gs = build(fixture_json());
    gs.units[0].attached[0].starting_wounds = 0;
    gs.units[0].starting_wounds -= 5;
    try {
        check_points_data(gs, "test");
        ADD_FAILURE() << "refused";
    } catch (const DataError& e) {
        EXPECT_TRUE(mentions(e.what(), "D-076: unit 1 'Chaos Lord' has points 95 and starting wounds 0")) << e.what();
    }
}

// ==== Serialization ====

TEST(D109_Serialization, AnAttachedUnitRoundTrips) {
    const GameState gs = build(fixture_json());
    EXPECT_EQ(round_trip(gs), gs);
    const Json j = Json(gs.units[0]);
    ASSERT_TRUE(j.contains("attached"));
    EXPECT_EQ(j["attached"][0]["role"], "leader");
    EXPECT_EQ(j["attached"][0]["name"], "Chaos Lord");
    EXPECT_EQ(j["attached"][0]["models"], Json::array({11}));
    EXPECT_EQ(j["attached"][0]["points"], 95);
    AttachedUnit support = gs.units[0].attached[0];
    support.role = AttachedRole::Support;
    EXPECT_EQ(Json(support).get<AttachedUnit>(), support);
    EXPECT_EQ(Json(support)["role"], "support");
}

TEST(D109_Serialization, CorruptPartsAreRefused) {
    const GameState gs = build(fixture_json());
    Json j = Json(gs.units[0]);
    j["attached"][0]["role"] = "captain";
    EXPECT_THROW((void)j.get<Unit>(), DataError);
    j = Json(gs.units[0]);
    j["attached"].push_back(j["attached"][0]);  // two leaders, and model 11 in both
    EXPECT_THROW((void)j.get<Unit>(), DataError);
    j = Json(gs.units[0]);
    j["attached"][0]["models"] = Json::array();
    EXPECT_THROW((void)j.get<Unit>(), DataError);
}

TEST(D109_Serialization, TheNewEventRoundTrips) {
    const GameEvent e = event::AttachedPartDestroyed{UnitId{2}, "Tyrant Guard", true};
    EXPECT_EQ(Json(e).get<GameEvent>(), e);
    EXPECT_EQ(event_name(e), "AttachedPartDestroyed");
}

// ==== D109_Replay: tests/replays/m107_attached_units.json ====

namespace {

const std::filesystem::path kM107Replay = std::filesystem::path(WH40K_REPLAY_DIR) / "m107_attached_units.json";
constexpr std::uint64_t kM107Seed = 107;

// The M107 replay: the fixture scenario (both attached units formed from "attached_to"), Side A first. Side A's nine
// boltgun Legionaries shoot the Tyrant Guard led by the Hive Tyrant (T 8, 19.02: the bodyguard's, not the Hive Tyrant's
// 10); the defender's only legal order puts the Hive Tyrant's CHARACTER group last (05.03). Every other decision takes
// the first legal answer. Built inline (format 1) and saved through with_roll_steps (format 6). Stops at Side B's first
// Move Units decision.
Replay m107_replay(std::string& problem) {
    Replay r;
    r.description =
        "M107 (D-109): attached units (19.01) formed from the scenario's \"attached_to\" "
        "(tests/data/scenarios/m107_attached_24x24.json): unit 1 is the Legionaries led by a Chaos Lord (models 1-11), "
        "unit 2 the Tyrant Guard led by a Hive Tyrant (models 12-15). Side A's nine boltguns shoot unit 2: the wound "
        "rolls use the Tyrant Guard's T 8 (19.02), and the only legal allocation order puts the Hive Tyrant's CHARACTER "
        "group last (05.03). Stops at Side B's first Move Units decision.";
    r.initial.scenario = kFixture;
    r.initial.seed = kM107Seed;
    GameState g = replay_initial_state(r, repo_root());
    (void)start_game(g);
    bool failed = false;
    const auto act = [&](const GameAction& a) {
        if (failed || !g.pending) {
            failed = true;
            return;
        }
        const Side side = decider(g);
        const ValidationResult v = validate_action(g, side, a);
        if (!v.ok()) {
            if (problem.empty()) problem = v.reasons.front();
            failed = true;
            return;
        }
        r.steps.push_back(ReplayStep{side, a});
        (void)apply_action(g, side, a);
    };
    // The first legal answer; a casualty order (a template) lists the models in unit order (D-013).
    const auto first_answer = [&g]() -> GameAction {
        if (const auto* c = std::get_if<decision::OrderCasualties>(&g.pending->kind)) {
            return action::OrderCasualties{c->target, ids(*g.find_unit(c->target))};
        }
        return legal_actions(g, decider(g)).front();
    };
    while (!failed && g.pending && !std::holds_alternative<decision::Shoot>(g.pending->kind)) {
        act(first_answer());
    }
    if (!failed) {
        action::Shoot shoot{UnitId{1}, ShootingType::Normal, {}};
        for (const Model& m : g.find_unit(UnitId{1})->models) {
            for (std::size_t w = 0; w < m.weapons.size(); ++w) {
                if (m.weapons[w].name == "Boltgun") shoot.shots.push_back(ShotDeclaration{m.id, w, 0, UnitId{2}});
            }
        }
        act(shoot);
    }
    while (!failed && g.pending && !(*g.pending == PendingDecision{Side::B, decision::MoveUnits{}})) {
        act(first_answer());
    }
    r.expect = replay_expectation(g);
    return r;
}

}  // namespace

TEST(D109_Replay, TheAttachedUnitsFormAndAreAttackedWithCoreOnly) {
    const Replay saved = load_replay(kM107Replay);
    EXPECT_EQ(saved.format, kReplayFormatPreBattle);  // D-109: no format bump
    const ReplayResult run = run_replay(saved, repo_root());
    ASSERT_TRUE(run.ok()) << "step " << *run.failed_step << ": " << run.reasons.front();
    EXPECT_EQ(replay_expectation(run.final_state), saved.expect);
    EXPECT_EQ(run.final_state.pending, (PendingDecision{Side::B, decision::MoveUnits{}}));
    EXPECT_EQ(run.final_state.units.at(0).attached.at(0).name, "Chaos Lord");
    EXPECT_EQ(run.final_state.units.at(1).attached.at(0).name, "Hive Tyrant");
    // The volley's wound rolls needed 5+ (the boltgun's S 5 against the Tyrant Guard's T 8; 6+ against the Hive
    // Tyrant's T 10), and the order put the Hive Tyrant last.
    const auto wounds = events_of<event::WoundRollsMade>(run.events);
    ASSERT_FALSE(wounds.empty());
    EXPECT_EQ(wounds.front().rolls.required, 5);
    const auto orders = events_of<event::AllocationOrderDeclared>(run.events);
    if (!orders.empty()) {  // the volley wounded (seed 107): the groups in order, the CHARACTER's last
        EXPECT_FALSE(orders.front().groups.front().character);
        EXPECT_TRUE(orders.front().groups.back().character);
    }
    // The file is what the builder plays now (both as the current format: the file is format 6, converted).
    std::string problem;
    const Replay again = m107_replay(problem);
    EXPECT_TRUE(problem.empty()) << problem;
    // M112 (D-114): both as format 7 (the file stays format 6, converted at load).
    EXPECT_EQ(Json(with_roll_steps(again, repo_root())).dump(2), Json(with_roll_steps(saved, repo_root())).dump(2));
}

// Writes tests/replays/m107_attached_units.json. Run on purpose only:
//   wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D109_Replay.DISABLED_RegenerateM107Replay
TEST(D109_Replay, DISABLED_RegenerateM107Replay) {
    std::string problem;
    const Replay r = m107_replay(problem);
    ASSERT_TRUE(problem.empty()) << problem << " (after " << r.steps.size() << " steps)";
    const Replay paced = with_roll_steps(r, repo_root());
    const ReplayResult run = run_replay(paced, repo_root());
    ASSERT_TRUE(run.ok()) << "step " << *run.failed_step << ": " << run.reasons.front();
    save_replay(paced, kM107Replay);
}
