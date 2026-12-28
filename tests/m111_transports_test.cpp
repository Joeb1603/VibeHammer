// M111 (D-113): 18 Transports (18.01 transport capacity and starting embarked, 18.02 embarking, 18.03 / 18.04 the
// disembark move and its modes, 18.05 the emergency disembark move before 24.08 Deadly Demise), 24.14 Firing Deck,
// transports in strategic reserves (20.01, 20.03, 20.04) and 24.31 Scouts in a DEDICATED TRANSPORT. No datasheet in
// data/units/ is a TRANSPORT, so the fixture (tests/data/scenarios/m111_transports_44x30.json: 44"x30", 6" zones) uses a
// test-only stand-in (tests/data/units/m111_stand_in_transport.json: capacity 10 INFANTRY, a TERMINATOR takes 2 spaces,
// no JUMP PACK; Firing Deck 2, Deadly Demise D3): Side A's Stand-in Transport (unit 1) with an Intercessor Squad (2)
// embarked within it, a second Intercessor Squad (3) on the battlefield; Side B's Termagants (4, 5).

#include <gtest/gtest.h>

#include <algorithm>
#include <filesystem>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "core/data/army_list.hpp"
#include "core/data/datasheet.hpp"
#include "core/data/load_error.hpp"
#include "core/data/scenario_loader.hpp"
#include "core/engine/casualties.hpp"
#include "core/engine/engine.hpp"
#include "core/engine/replay.hpp"
#include "core/geometry/distance.hpp"
#include "core/geometry/pose.hpp"
#include "core/geometry/terrain_shape.hpp"
#include "core/model/keywords.hpp"
#include "core/rules/charge.hpp"
#include "core/rules/core_abilities.hpp"
#include "core/rules/shooting.hpp"
#include "core/serialization/engine_json.hpp"
#include "core/serialization/json.hpp"
#include "core/state/deployment.hpp"
#include "core/state/points_destroyed.hpp"
#include "core/state/pre_battle.hpp"
#include "core/state/queries.hpp"
#include "core/state/reserves.hpp"
#include "core/state/transports.hpp"
#include "core/state/mission_queries.hpp"
#include "support/army_rules_helpers.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using wh40k::test::at;
using wh40k::test::contains;
using wh40k::test::decider;
using wh40k::test::events_of;
using wh40k::test::expect_valid;
using wh40k::test::in;
using wh40k::test::model_ids;
using wh40k::test::neutral_action;
using wh40k::test::rejection;
using wh40k::test::repo_root;
using wh40k::test::starts_with;
using Json = nlohmann::json;

namespace {

constexpr const char* kFixture = "tests/data/scenarios/m111_transports_44x30.json";
constexpr const char* kTransportFile = "tests/data/units/m111_stand_in_transport.json";
constexpr const char* kDedicatedFile = "tests/data/units/m111_stand_in_dedicated_transport.json";
constexpr UnitId kTransport{1};
constexpr UnitId kPassengers{2};
constexpr UnitId kMarines{3};
constexpr UnitId kGants{4};
constexpr UnitId kMoreGants{5};

DatasheetResolver resolver() {
    return [](const std::string& f) { return load_datasheet(repo_root() / f); };
}

Json fixture_json() { return read_json_file(repo_root() / kFixture); }
GameState build(const Json& j) { return build_game_state(j, resolver()); }
GameState fixture() { return build(fixture_json()); }

std::string load_problem(const Json& j) {
    try {
        (void)build(j);
    } catch (const DataError& e) {
        return e.what();
    }
    return "";
}

bool has(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

bool any_has(const std::vector<std::string>& reasons, const std::string& part) {
    return std::any_of(reasons.begin(), reasons.end(), [&](const std::string& r) { return has(r, part); });
}

Json marines_entry() {
    return Json{{"unit_file", "data/units/imperium_space_marines/intercessor_squad.json"},
                {"points", 90},
                {"models",
                 {{{"type", "Intercessor Sergeant"}, {"count", 1}, {"weapons", {"Bolt Rifle", "Bolt pistol", "Knives and Fists"}}},
                  {{"type", "Intercessor"}, {"count", 4}, {"weapons", {"Bolt Rifle", "Bolt pistol", "Knives and Fists"}}}}}};
}

bool move_units_of(const GameState& gs, int round, Side side) {
    return gs.flow.battle_round == round && gs.flow.stage == Stage::MoveUnits && gs.pending && gs.pending->side == side &&
           std::holds_alternative<decision::MoveUnits>(gs.pending->kind);
}

template <typename Done>
void paced_neutral_until(GameState& gs, Done done, int guard = 4000) {
    for (int i = 0; i < guard && gs.pending && !done(gs); ++i) (void)apply_action_paced(gs, decider(gs), neutral_action(gs));
}

GameState at_move_units(int round, Side side, GameState gs = fixture()) {
    (void)start_game(gs);
    paced_neutral_until(gs, [&](const GameState& s) { return move_units_of(s, round, side); });
    EXPECT_TRUE(move_units_of(gs, round, side));
    return gs;
}

const Unit& transport_of(const GameState& gs) { return *find_unit_anywhere(gs, kTransport); }
const Model& transport_model(const GameState& gs) { return transport_of(gs).models.front(); }

// The models of the embarked `unit` in a row east of the transport model, touching it and one another (inches from its
// centre: the first at its edge + 0.7").
action::DeployUnit row_east_of_transport(const GameState& gs, UnitId unit, float gap_in = 0.1f) {
    const Unit* u = find_unit_anywhere(gs, unit);
    const Model& t = transport_model(gs);
    const float r_t = t.base.diameter_mm * 0.5f;
    action::DeployUnit a{unit, {}};
    for (std::size_t i = 0; i < u->models.size(); ++i) {
        const float r = u->models[i].base.diameter_mm * 0.5f;
        const float x = t.position.x + r_t + in(gap_in) + r;
        const float y = t.position.y + (static_cast<float>(i) - 2.0f) * (2.0f * r + 1.0f);
        a.models.push_back(ModelPlacement{u->models[i].id, Position{x, y, 0.0f}, 0.0f});
    }
    return a;
}

// The deciding side's units on the battlefield that have not been selected to move remain stationary.
void battlefield_units_stay(GameState& gs, std::vector<UnitId> except = {}) {
    const Side side = decider(gs);
    for (const Unit& u : std::vector<Unit>(gs.units)) {
        if (u.side != side || is_destroyed(u) || u.phase_flags.selected_to_move) continue;
        if (std::find(except.begin(), except.end(), u.id) != except.end()) continue;
        (void)apply_action(gs, side, action::StartMove{u.id, MoveType::RemainStationary, std::nullopt});
    }
}

// Moves every model of `unit` (on the battlefield) by (dx, dy) inches, in place (a test set-up, not a move).
void shift(GameState& gs, UnitId unit, float dx, float dy) {
    for (Model& m : gs.find_unit(unit)->models) {
        m.position.x += in(dx);
        m.position.y += in(dy);
    }
}

// The models of `unit` placed in a row from (x, y) inches, `step` inches apart along x (a test set-up).
void row_at(GameState& gs, UnitId unit, float x, float y, float step) {
    Unit& u = *gs.find_unit(unit);
    for (std::size_t i = 0; i < u.models.size(); ++i) u.models[i].position = at(x + step * static_cast<float>(i), y);
}

action::OrderCasualties in_order(const GameState& gs) {
    const UnitId target = std::get<decision::OrderCasualties>(gs.pending->kind).target;
    return action::OrderCasualties{target, model_ids(*find_unit_anywhere(gs, target))};
}

// Answers the pending RollDice paced with these dice; a window after it is declined.
std::vector<GameEvent> roll(GameState& gs, std::initializer_list<int> faces) {
    const auto& d = std::get<decision::RollDice>(gs.pending->kind);
    ScriptedDice dice(faces);
    auto events = apply_action_paced(gs, decider(gs), action::RollDice{d.roll, d.unit}, dice);
    EXPECT_EQ(dice.remaining(), 0u);
    while (window_pending(gs)) (void)apply_action_paced(gs, decider(gs), action::DeclineStratagems{});
    return events;
}

bool roll_pending_of(const GameState& gs, RollKind kind) {
    const auto* r = gs.pending ? std::get_if<decision::RollDice>(&gs.pending->kind) : nullptr;
    return r != nullptr && r->roll == kind;
}

GameState round_trip(const GameState& gs) { return Json(gs).get<GameState>(); }

template <typename A>
bool legal_has(const GameState& gs, const A& a) {
    const std::vector<GameAction> legal = legal_actions(gs, decider(gs));
    return std::find(legal.begin(), legal.end(), GameAction{a}) != legal.end();
}

}  // namespace

// ==== 18.01 Transport capacity, and starting embarked ====

TEST(R18_01_TransportCapacity, TheFixtureStartsWithAUnitEmbarkedWithinTheTransportNotOnTheBattlefield) {
    const GameState gs = fixture();
    const Unit* t = gs.find_unit(kTransport);
    ASSERT_NE(t, nullptr);
    ASSERT_TRUE(t->transport.has_value());
    EXPECT_EQ(t->transport->capacity, 10);
    EXPECT_EQ(t->transport->keywords, std::vector<std::string>{"Infantry"});
    EXPECT_EQ(firing_deck_x(*t), 2);
    // App 01.02.04: embarked, so not in `units` (no query sees it).
    EXPECT_EQ(gs.find_unit(kPassengers), nullptr);
    ASSERT_NE(find_embarked(gs, kPassengers), nullptr);
    EXPECT_EQ(find_embarked(gs, kPassengers)->transport, kTransport);
    EXPECT_EQ(find_unit_anywhere(gs, kPassengers)->name, "Intercessor Squad");
    ASSERT_EQ(embarked_units(gs, kTransport).size(), 1u);
    EXPECT_EQ(spaces_used(gs, kTransport), 5);
    EXPECT_TRUE(std::none_of(gs.units.begin(), gs.units.end(), [](const Unit& u) { return u.id == kPassengers; }));
    // The ids are as the file gives them, the embarked unit's included.
    EXPECT_EQ(gs.units.size(), 4u);
    EXPECT_EQ(find_embarked(gs, kPassengers)->unit.models.front().id, ModelId{2});
    // Points are tallied for every unit, the embarked one too (D-076).
    EXPECT_EQ(find_embarked(gs, kPassengers)->unit.points, 90);
}

TEST(R18_01_TransportCapacity, ModelsTakeTheirSpacesAndOnlyEligibleModelsEmbark) {
    const GameState gs = fixture();
    const Unit& t = *gs.find_unit(kTransport);
    const Unit& marines = *gs.find_unit(kMarines);
    EXPECT_EQ(unit_spaces(*t.transport, marines), 5);
    // A Chaos Terminator Squad (TERMINATOR: 2 spaces each) takes 10: it fits an empty transport, not beside 5 more.
    Json j = fixture_json();
    j["sides"]["A"]["units"][1] =
        Json{{"unit_file", "data/units/chaos_chaos_space_marines/chaos_terminator_squad.json"},
             {"points", 185},
             {"embarked_in", 0},
             {"models",
              {{{"type", "Terminator Champion"}, {"count", 1}, {"weapons", {"Combi-bolter", "Accursed weapon"}}},
               {{"type", "Accursed weapon and combi-bolter"},
                {"count", 4},
                {"weapons", {"Combi-bolter", "Accursed weapon"}}}}}};
    const GameState terminators = build(j);
    EXPECT_EQ(spaces_used(terminators, kTransport), 10);
    Json too_many = j;
    Json more = marines_entry();
    more["embarked_in"] = 0;
    too_many["sides"]["A"]["units"].push_back(more);
    const std::string over = load_problem(too_many);
    EXPECT_TRUE(has(over, "18.01: unit 4 takes up the space of 5 models, and unit 1 has 0 left of its transport capacity of 10"))
        << over;
    // A MONSTER isn't INFANTRY: not eligible.
    Json tyrant = fixture_json();
    tyrant["sides"]["A"]["units"][1] = Json{{"unit_file", "data/units/tyranids/hive_tyrant.json"},
                                            {"points", 195},
                                            {"embarked_in", 0},
                                            {"models", {{{"type", "Hive Tyrant"}, {"count", 1}, {"weapons", {"Monstrous scything talons", "Heavy venom cannon"}}}}}};
    const std::string ineligible = load_problem(tyrant);
    EXPECT_TRUE(has(ineligible, "is not eligible to embark within unit 1 (it is not Infantry)")) << ineligible;
    // capacity_problem's own refusals: a TRANSPORT can't embark, a unit that isn't a TRANSPORT takes no one.
    EXPECT_TRUE(has(capacity_problem(marines, *find_unit_anywhere(gs, kPassengers), 0).value_or(""),
                    "18.01: unit 3 is not a TRANSPORT"));
    EXPECT_TRUE(has(capacity_problem(t, t, 0).value_or(""), "is a TRANSPORT and can't embark within another"));
    Unit no_block = t;
    no_block.transport.reset();
    EXPECT_TRUE(has(capacity_problem(no_block, marines, 0).value_or(""), "transport capacity is not in its datasheet"));
    EXPECT_FALSE(capacity_problem(t, marines, 5).has_value());
    EXPECT_TRUE(capacity_problem(t, marines, 6).has_value());
}

TEST(R18_01_TransportCapacity, TheScenarioRefusesEveryBadEmbarkedIn) {
    const auto with_unit = [](Json entry) {
        Json j = fixture_json();
        j["sides"]["A"]["units"].push_back(std::move(entry));
        return j;
    };
    Json self = fixture_json();
    self["sides"]["A"]["units"][1]["embarked_in"] = 1;
    EXPECT_TRUE(has(load_problem(self), "'embarked_in' must be the index of another unit"));
    Json out_of_range = fixture_json();
    out_of_range["sides"]["A"]["units"][1]["embarked_in"] = 7;
    EXPECT_TRUE(has(load_problem(out_of_range), "'embarked_in' must be the index of another unit"));
    Json not_transport = marines_entry();
    not_transport["embarked_in"] = 2;  // the Intercessors on the battlefield
    EXPECT_TRUE(has(load_problem(with_unit(not_transport)), "18.01: unit 3 is not a TRANSPORT"));
    Json formation = fixture_json();
    formation["sides"]["A"]["units"][1]["formation"] = {{"ranks", 1}, {"gap_in", 0}, {"centre_x_in", 30}, {"anchor", "zone_front"}};
    EXPECT_TRUE(has(load_problem(formation), "a unit that starts embarked within a TRANSPORT is not set up"));
    Json reserves = fixture_json();
    reserves["sides"]["A"]["units"][1]["reserves"] = true;
    EXPECT_TRUE(has(load_problem(reserves), "an embarked unit goes into strategic reserves with its TRANSPORT"));
    Json chain = marines_entry();
    chain["embarked_in"] = 1;  // within the embarked Intercessors
    EXPECT_TRUE(has(load_problem(with_unit(chain)), "its 'embarked_in' unit is itself embarked"));
    // A datasheet with a capacity needs the TRANSPORT keyword and one model.
    Json sheet = read_json_file(repo_root() / kTransportFile);
    sheet["keywords"] = Json::array({"Vehicle"});
    EXPECT_THROW((void)parse_datasheet(sheet), DataError);
    sheet = read_json_file(repo_root() / kTransportFile);
    sheet["composition"]["max_models"] = 2;
    EXPECT_THROW((void)parse_datasheet(sheet), DataError);
    sheet = read_json_file(repo_root() / kTransportFile);
    sheet["transport"]["capacity"] = 0;
    EXPECT_THROW((void)parse_datasheet(sheet), DataError);
    sheet = read_json_file(repo_root() / kTransportFile);
    sheet["transport"]["costs"][0]["models"] = 1;
    EXPECT_THROW((void)parse_datasheet(sheet), DataError);
}

TEST(R18_01_TransportCapacity, ADedicatedTransportMustCarryAUnit) {
    Json j = fixture_json();
    j["sides"]["A"]["units"].push_back(Json{{"unit_file", kDedicatedFile},
                                            {"points", 70},
                                            {"models", {{{"type", "Stand-in Dedicated Transport"}, {"count", 1},
                                                         {"weapons", {"Stand-in hull bolter", "Armoured hull"}}}}},
                                            {"formation", {{"ranks", 1}, {"gap_in", 0}, {"centre_x_in", 36}, {"anchor", "zone_front"}}}});
    EXPECT_TRUE(has(load_problem(j), "18.01 (D-113): a friendly unit must be embarked within each DEDICATED TRANSPORT"));
    Json carried = marines_entry();
    carried["embarked_in"] = 3;
    j["sides"]["A"]["units"].push_back(carried);
    const GameState gs = build(j);
    EXPECT_EQ(embarked_units(gs, UnitId{4}).size(), 1u);
}

TEST(R18_01_TransportCapacity, HandDeploymentSetsTheTransportUpWithItsUnitStillEmbarked) {
    Json j = fixture_json();
    j["deployment"] = "alternating";
    for (const char* side : {"A", "B"}) {
        for (Json& u : j["sides"][side]["units"]) u.erase("formation");
    }
    GameState gs = build(j);
    EXPECT_NE(find_undeployed(gs, kTransport), nullptr);
    EXPECT_NE(find_embarked(gs, kPassengers), nullptr);
    // The embarked unit takes no set-up turn of its own: each side has two units to set up.
    (void)start_game(gs);
    for (int i = 0; i < 20 && gs.flow.stage == Stage::Deploy; ++i) {
        const auto* d = std::get_if<decision::DeployUnits>(&gs.pending->kind);
        ASSERT_NE(d, nullptr);
        (void)apply_action(gs, decider(gs), legal_actions(gs, decider(gs)).front());
    }
    EXPECT_NE(gs.find_unit(kTransport), nullptr);
    EXPECT_NE(find_embarked(gs, kPassengers), nullptr);
    EXPECT_EQ(gs.find_unit(kPassengers), nullptr);
}

TEST(R18_01_TransportCapacity, AnArmyListCarriesEmbarkedInIntoTheCustomBattle) {
    ArmyList list;
    list.name = "Riders";
    list.faction = "test";
    list.units.push_back(ArmyUnit{"data/units/chaos_chaos_space_marines/chaos_lord.json",
                                  {{"Chaos Lord", 1, {"Daemon hammer", "Plasma pistol"}}}, std::nullopt, false, std::nullopt});
    list.units.push_back(ArmyUnit{kTransportFile, {{"Stand-in Transport", 1, {"Stand-in hull bolter", "Armoured hull"}}},
                                  std::nullopt, false, std::nullopt});
    ArmyUnit legionaries{"data/units/chaos_chaos_space_marines/legionaries.json", {}, std::nullopt, false, 1};
    const Datasheet lsheet = load_datasheet(repo_root() / "data/units/chaos_chaos_space_marines/legionaries.json");
    legionaries.models = default_unit(lsheet, "data/units/chaos_chaos_space_marines/legionaries.json").value().models;
    list.units.push_back(legionaries);
    // JSON: "embarked_in" after "reserves", omitted when absent.
    const Json uj = list.units[2];
    EXPECT_EQ(uj.at("embarked_in"), 1);
    EXPECT_FALSE(Json(list.units[0]).contains("embarked_in"));
    EXPECT_EQ(Json(list).get<ArmyList>(), list);
    EXPECT_TRUE(has(army_file_text(list), "\"embarked_in\": 1"));
    EXPECT_TRUE(starts_embarked(list, 2));
    EXPECT_FALSE(starts_embarked(list, 1));
    EXPECT_TRUE(transport_problems(list, resolver()).empty());
    // Refusals: not a TRANSPORT, in reserves itself, an attached unit's own.
    ArmyList bad = list;
    bad.units[2].embarked_in = 0;
    EXPECT_TRUE(any_has([&] {
        std::vector<std::string> r;
        for (const ArmyProblem& p : transport_problems(bad, resolver())) r.push_back(p.reason);
        return r;
    }(), "is not a TRANSPORT"));
    bad = list;
    bad.units[2].reserves = true;
    EXPECT_FALSE(transport_problems(bad, resolver()).empty());
    // The custom battle's scenario writes it, and the game starts with the unit embarked.
    Faction faction{"test",
                    "Test",
                    "Heretic Astartes",
                    {"data/units/chaos_chaos_space_marines/chaos_lord.json", kTransportFile,
                     "data/units/chaos_chaos_space_marines/legionaries.json"},
                    ""};
    const std::vector<ArmyProblem> problems = army_problems(list, faction, resolver());
    EXPECT_TRUE(problems.empty()) << (problems.empty() ? "" : problems.front().reason);
}

// ==== 18.02 Embarking ====

namespace {

// Battle round 1, Side A's Move Units: the Intercessors (3) stand in a row 1" south of the transport's base (within 3").
GameState marines_beside_transport() {
    GameState gs = at_move_units(1, Side::A);
    const Model& t = transport_model(gs);
    const float x0 = t.position.x / MM_PER_INCH - 3.0f;
    const float y = (t.position.y - t.base.diameter_mm * 0.5f) / MM_PER_INCH - 1.0f;
    row_at(gs, kMarines, x0, y, 1.5f);
    return gs;
}

// A normal (or advance) move of `unit` that leaves its models where they are, committed.
void move_in_place(GameState& gs, UnitId unit, MoveType type = MoveType::Normal, std::initializer_list<int> roll = {3}) {
    (void)apply_action(gs, Side::A, action::StartMove{unit, type, std::nullopt});
    if (roll_pending_of(gs, RollKind::Advance)) {
        ScriptedDice dice(roll);
        (void)apply_action(gs, Side::A, action::RollDice{RollKind::Advance, unit}, dice);
    }
    (void)apply_action(gs, Side::A, action::CommitUnitMove{});
}

}  // namespace

TEST(R18_02_Embarking, AfterANormalMoveWithin3InchesTheUnitCanEmbark) {
    GameState gs = marines_beside_transport();
    move_in_place(gs, kMarines);
    ASSERT_EQ(gs.pending, (PendingDecision{Side::A, decision::Embark{kMarines}}));
    const std::vector<GameAction> legal = legal_actions(gs, Side::A);
    ASSERT_EQ(legal.size(), 2u);
    EXPECT_EQ(legal[0], GameAction{action::DeclineEmbark{kMarines}});  // listed first
    EXPECT_EQ(legal[1], (GameAction{action::Embark{kMarines, kTransport}}));
    const auto events = apply_action(gs, Side::A, action::Embark{kMarines, kTransport});
    ASSERT_EQ(events_of<event::UnitEmbarked>(events).size(), 1u);
    EXPECT_EQ(events_of<event::UnitEmbarked>(events)[0], (event::UnitEmbarked{kMarines, kTransport, Side::A}));
    EXPECT_EQ(gs.find_unit(kMarines), nullptr);  // removed from the battlefield
    ASSERT_NE(find_embarked(gs, kMarines), nullptr);
    EXPECT_EQ(spaces_used(gs, kTransport), 10);
    EXPECT_EQ(gs.embarked.size(), 2u);
    EXPECT_TRUE(gs.embarked[0].unit.id < gs.embarked[1].unit.id);  // id order
    // It moved this phase, so it can't disembark now (18.04: it embarked this phase; 09.02: selected to move).
    EXPECT_TRUE(has(disembark_problem(gs, kMarines).value_or(""), "has already been selected to move this phase"));
    EXPECT_EQ(round_trip(gs), gs);
}

// M119 (D-121): an embarked unit has left the battlefield (the Tournament Companion's "Leaves the Battlefield").
TEST(D121_TurnHistory, AUnitThatEmbarksHasLeftTheBattlefield) {
    GameState gs = marines_beside_transport();
    wh40k::test::with_mission_state(gs);
    move_in_place(gs, kMarines);
    (void)apply_action(gs, Side::A, action::Embark{kMarines, kTransport});
    const auto left = units_left_battlefield(gs, Side::A, WhichTurn::This);
    ASSERT_EQ(left.size(), 1u);
    EXPECT_EQ(*left[0], (LeftBattlefield{kMarines, Side::A, 1, LeftHow::Embarked}));
    EXPECT_TRUE(mission_state(gs)->history.destroyed_units.empty());
}

TEST(R18_02_Embarking, AnAdvanceMoveToo_AndDecliningLeavesItOnTheBattlefield) {
    GameState gs = marines_beside_transport();
    move_in_place(gs, kMarines, MoveType::Advance);
    ASSERT_EQ(gs.pending, (PendingDecision{Side::A, decision::Embark{kMarines}}));
    (void)apply_action(gs, Side::A, action::DeclineEmbark{kMarines});
    EXPECT_NE(gs.find_unit(kMarines), nullptr);
    EXPECT_TRUE(gs.pending && std::holds_alternative<decision::MoveUnits>(gs.pending->kind));
}

TEST(R18_02_Embarking, NotAfterRemainingStationaryNorBeyond3InchesNorWhenFullNorWhenSetUpThisTurn) {
    {
        GameState gs = marines_beside_transport();
        (void)apply_action(gs, Side::A, action::StartMove{kMarines, MoveType::RemainStationary, std::nullopt});
        EXPECT_TRUE(std::holds_alternative<decision::MoveUnits>(gs.pending->kind));  // no Embark decision
        EXPECT_FALSE(gs.flow.embark.has_value());
    }
    {
        GameState gs = at_move_units(1, Side::A);  // the Intercessors stand far from the transport
        EXPECT_TRUE(has(embark_problem(gs, kMarines, kTransport).value_or(""), "is not within 3\" of unit 1"));
        move_in_place(gs, kMarines);
        EXPECT_TRUE(std::holds_alternative<decision::MoveUnits>(gs.pending->kind));
    }
    {
        GameState gs = marines_beside_transport();
        // A second, ten-man unit aboard leaves no space.
        Unit big = find_embarked(gs, kPassengers)->unit;
        gs.embarked[0].unit.models.insert(gs.embarked[0].unit.models.end(), big.models.begin(), big.models.end());
        for (std::size_t i = 5; i < gs.embarked[0].unit.models.size(); ++i) {
            gs.embarked[0].unit.models[i].id = ModelId{900 + static_cast<std::uint32_t>(i)};
        }
        EXPECT_TRUE(has(embark_problem(gs, kMarines, kTransport).value_or(""), "has 0 left of its transport capacity"));
        EXPECT_TRUE(transports_to_embark(gs, kMarines).empty());
    }
    {
        GameState gs = marines_beside_transport();
        gs.find_unit(kMarines)->turn_flags.set_up_this_turn = true;
        EXPECT_TRUE(has(embark_problem(gs, kMarines, kTransport).value_or(""), "was set up on the battlefield this turn"));
    }
    {
        // Before the battle no unit embarks.
        const GameState gs = fixture();
        EXPECT_TRUE(has(embark_problem(gs, kMarines, kTransport).value_or(""), "once the first battle round has started"));
    }
    {
        GameState gs = marines_beside_transport();
        move_in_place(gs, kMarines);
        ASSERT_TRUE(std::holds_alternative<decision::Embark>(gs.pending->kind));
        EXPECT_FALSE(rejection(gs, Side::A, action::Embark{kMarines, kGants}).empty());
        EXPECT_FALSE(rejection(gs, Side::A, action::DeclineEmbark{kTransport}).empty());
    }
}

// ==== 18.03 / 18.04 The disembark move ====

TEST(R18_03_Disembarking, TheMoveUnitsStepWaitsForTheEmbarkedUnit) {
    GameState gs = at_move_units(1, Side::A);
    EXPECT_TRUE(legal_has(gs, action::StartMove{kPassengers, MoveType::RemainStationary, std::nullopt}));
    EXPECT_TRUE(legal_has(gs, action::StartDisembark{kPassengers, DisembarkMode::Tactical}));
    EXPECT_FALSE(legal_has(gs, action::StartDisembark{kPassengers, DisembarkMode::Rapid}));
    EXPECT_FALSE(legal_has(gs, action::StartDisembark{kPassengers, DisembarkMode::Combat}));  // a Tactical spot exists
    battlefield_units_stay(gs);
    ASSERT_TRUE(move_units_of(gs, 1, Side::A));  // still waiting for the embarked unit
    const auto events = apply_action(gs, Side::A, action::StartMove{kPassengers, MoveType::RemainStationary, std::nullopt});
    ASSERT_EQ(events_of<event::UnitRemainedStationary>(events).size(), 1u);
    EXPECT_TRUE(events_of<event::UnitRemainedStationary>(events)[0].embarked);
    EXPECT_NE(find_embarked(gs, kPassengers), nullptr);
    EXPECT_NE(gs.flow.stage, Stage::MoveUnits);  // the step has ended: every unit was selected
    // A wrong move type, and a second selection, are refused.
    GameState again = at_move_units(1, Side::A);
    EXPECT_TRUE(any_has(rejection(again, Side::A, action::StartMove{kPassengers, MoveType::Normal, std::nullopt}),
                        "it can stay embarked (remain stationary) or make a disembark move"));
    EXPECT_TRUE(any_has(rejection(again, Side::A, action::DeployUnit{kPassengers, {}}),
                        "select it to make a disembark move first"));
}

TEST(R18_04_DisembarkMove, TacticalWhenTheTransportHasNotMoved_ThenANormalOrAdvanceMove) {
    GameState gs = at_move_units(1, Side::A);
    const auto started = apply_action(gs, Side::A, action::StartDisembark{kPassengers, DisembarkMode::Tactical});
    ASSERT_EQ(events_of<event::DisembarkStarted>(started).size(), 1u);
    ASSERT_EQ(gs.pending, (PendingDecision{Side::A, decision::DisembarkSetUp{kPassengers}}));
    const std::vector<GameAction> legal = legal_actions(gs, Side::A);
    ASSERT_EQ(legal.size(), 3u);
    const auto* proposal = std::get_if<action::DeployUnit>(&legal[0]);
    ASSERT_NE(proposal, nullptr);
    EXPECT_EQ(proposal->models.size(), 5u);
    EXPECT_EQ(legal[1], (GameAction{action::DeployUnit{kPassengers, {}}}));
    EXPECT_EQ(legal[2], GameAction{action::CancelDisembark{kPassengers}});
    EXPECT_TRUE(set_up_problems(gs, Side::A, *proposal).empty());
    const action::DeployUnit chosen = *proposal;
    const auto events = apply_action(gs, Side::A, chosen);
    ASSERT_EQ(events_of<event::UnitDisembarked>(events).size(), 1u);
    EXPECT_EQ(events_of<event::UnitDisembarked>(events)[0].mode, DisembarkMode::Tactical);
    const Unit* u = gs.find_unit(kPassengers);
    ASSERT_NE(u, nullptr);
    EXPECT_EQ(find_embarked(gs, kPassengers), nullptr);
    EXPECT_TRUE(u->turn_flags.set_up_this_turn);
    EXPECT_TRUE(u->turn_flags.disembarked);
    EXPECT_FALSE(u->turn_flags.cannot_charge);
    EXPECT_FALSE(u->battle_shocked);
    for (const Model& m : u->models) EXPECT_TRUE(wholly_within_of(pose_of(m), pose_of(transport_model(gs)), in(3.0f)));
    // "Select your unit to make a normal or advance move."
    ASSERT_EQ(gs.pending, (PendingDecision{Side::A, decision::DisembarkedMove{kPassengers}}));
    EXPECT_EQ(legal_actions(gs, Side::A).size(), 2u);
    EXPECT_TRUE(any_has(rejection(gs, Side::A, action::StartMove{kPassengers, MoveType::RemainStationary, std::nullopt}),
                        "18.04: after a Tactical Disembark the unit makes a normal or advance move"));
    (void)apply_action(gs, Side::A, action::StartMove{kPassengers, MoveType::Normal, std::nullopt});
    ASSERT_TRUE(std::holds_alternative<decision::MoveModels>(gs.pending->kind));
    (void)apply_action(gs, Side::A, action::CommitUnitMove{});
    // It was set up this turn, so it can't embark again (18.02).
    EXPECT_FALSE(gs.flow.embark.has_value());
    EXPECT_TRUE(std::holds_alternative<decision::MoveUnits>(gs.pending->kind));
}

TEST(R18_04_DisembarkMove, RapidAfterTheTransportsNormalMove_AndNoChargeThisTurn) {
    GameState gs = at_move_units(1, Side::A);
    move_in_place(gs, kTransport);
    ASSERT_TRUE(gs.find_unit(kTransport)->phase_flags.made_normal_move);
    EXPECT_EQ(required_disembark_mode(gs, kPassengers), DisembarkMode::Rapid);
    EXPECT_TRUE(legal_has(gs, action::StartDisembark{kPassengers, DisembarkMode::Rapid}));
    EXPECT_TRUE(any_has(rejection(gs, Side::A, action::StartDisembark{kPassengers, DisembarkMode::Tactical}),
                        "must select the Rapid Disembark mode"));
    (void)apply_action(gs, Side::A, action::StartDisembark{kPassengers, DisembarkMode::Rapid});
    (void)apply_action(gs, Side::A, *propose_current_disembark(gs));
    const Unit* u = gs.find_unit(kPassengers);
    ASSERT_NE(u, nullptr);
    EXPECT_TRUE(u->turn_flags.cannot_charge);
    EXPECT_FALSE(gs.flow.disembarked_move.has_value());
    EXPECT_TRUE(has(declare_charge_problem(gs, *u).value_or(""), "18.04: unit 2 disembarked this turn"));
    // A unit that never made a normal move records none (made_normal_move is a TRANSPORT's only).
    EXPECT_FALSE(gs.find_unit(kMarines)->phase_flags.made_normal_move);
}

TEST(R18_04_DisembarkMove, NotAfterTheTransportAdvancedOrFellBack) {
    GameState gs = at_move_units(1, Side::A);
    move_in_place(gs, kTransport, MoveType::Advance);
    EXPECT_TRUE(has(disembark_problem(gs, kPassengers).value_or(""), "has made an advance move this phase"));
    EXPECT_TRUE(legal_has(gs, action::StartMove{kPassengers, MoveType::RemainStationary, std::nullopt}));
    for (const DisembarkMode m : {DisembarkMode::Rapid, DisembarkMode::Tactical, DisembarkMode::Combat}) {
        EXPECT_FALSE(legal_has(gs, action::StartDisembark{kPassengers, m}));
        EXPECT_FALSE(rejection(gs, Side::A, action::StartDisembark{kPassengers, m}).empty());
    }
    gs.find_unit(kTransport)->turn_flags.advanced = false;
    gs.find_unit(kTransport)->turn_flags.fell_back = true;
    EXPECT_TRUE(has(disembark_problem(gs, kPassengers).value_or(""), "has made a fall-back move this phase"));
    // Not in the opponent's Movement phase, nor an emergency disembark by choice.
    GameState theirs = at_move_units(1, Side::B);
    EXPECT_TRUE(has(disembark_problem(theirs, kPassengers).value_or(""), "in its player's Movement phase"));
    GameState ours = at_move_units(1, Side::A);
    EXPECT_TRUE(any_has(rejection(ours, Side::A, action::StartDisembark{kPassengers, DisembarkMode::Emergency}),
                        "18.05: an emergency disembark move is made only when the TRANSPORT is destroyed"));
}

TEST(R18_04_DisembarkMove, TheSetUpsRefusalsAndCancelling) {
    GameState gs = at_move_units(1, Side::A);
    (void)apply_action(gs, Side::A, action::StartDisembark{kPassengers, DisembarkMode::Tactical});
    // Wholly within 3": a model 4" from the transport's base is refused.
    action::DeployUnit far = row_east_of_transport(gs, kPassengers, 4.0f);
    EXPECT_TRUE(any_has(rejection(gs, Side::A, far), "18.04: model 2 is not wholly within 3\" of model 1 of unit 1"));
    // Touching the transport, in a row: legal.
    const action::DeployUnit near = row_east_of_transport(gs, kPassengers, 0.05f);
    expect_valid(gs, Side::A, near);
    // On the transport's base: refused (03.01, D-064).
    action::DeployUnit on = near;
    on.models[0].position = transport_model(gs).position;
    EXPECT_TRUE(any_has(rejection(gs, Side::A, on), "would be set up on model 1 of unit 1"));
    // Engaged with an enemy unit (Tactical: never).
    GameState engaged = gs;
    const Position p = near.models[2].position;
    Unit& gants = *engaged.find_unit(kGants);
    for (std::size_t i = 0; i < gants.models.size(); ++i) {
        gants.models[i].position = Position{p.x + in(1.6f), p.y + in(1.2f) * (static_cast<float>(i) - 4.5f), 0.0f};
    }
    EXPECT_TRUE(any_has(rejection(engaged, Side::A, near), "would be set up engaged with unit 4"));
    // Cancelling: back in the transport, not selected to move (app 03.02.01); it can be selected again.
    const auto events = apply_action(gs, Side::A, action::CancelDisembark{kPassengers});
    EXPECT_EQ(events_of<event::DisembarkCancelled>(events).size(), 1u);
    EXPECT_NE(find_embarked(gs, kPassengers), nullptr);
    EXPECT_FALSE(find_embarked(gs, kPassengers)->unit.phase_flags.selected_to_move);
    EXPECT_TRUE(legal_has(gs, action::StartDisembark{kPassengers, DisembarkMode::Tactical}));
}

namespace {

// The 20 Termagants in a ring 1" from the transport's base (engaged with it: 13 within 2"), so every spot within 3" of the
// transport is within 2" of a Termagant: no Tactical set-up can be found.
void ring_of_gants(GameState& gs) {
    const Model& t = transport_model(gs);
    const float ring = t.base.diameter_mm * 0.5f + in(1.0f) + 12.5f;
    std::vector<Model*> gants;
    for (const UnitId id : {kGants, kMoreGants}) {
        for (Model& m : gs.find_unit(id)->models) gants.push_back(&m);
    }
    for (std::size_t i = 0; i < gants.size(); ++i) {
        const float a = 6.2831853f * static_cast<float>(i) / static_cast<float>(gants.size());
        gants[i]->position = Position{t.position.x + ring * std::cos(a), t.position.y + ring * std::sin(a), 0.0f};
    }
}

}  // namespace

TEST(R18_04_DisembarkMove, CombatWhenNoTacticalSetUpCanBeFound_HazardsEngagementAndBattleShock) {
    GameState gs = at_move_units(1, Side::A);
    // Lift the transport into the open so the ring fits on the battlefield.
    for (Model& m : gs.find_unit(kTransport)->models) m.position = at(22.0f, 14.0f);
    ring_of_gants(gs);
    ASSERT_FALSE(propose_disembark(gs, kPassengers, DisembarkMode::Tactical).has_value());
    EXPECT_TRUE(legal_has(gs, action::StartDisembark{kPassengers, DisembarkMode::Tactical}));  // by hand, if-possible
    EXPECT_TRUE(legal_has(gs, action::StartDisembark{kPassengers, DisembarkMode::Combat}));
    (void)apply_action_paced(gs, Side::A, action::StartDisembark{kPassengers, DisembarkMode::Combat});
    ASSERT_TRUE(roll_pending_of(gs, RollKind::Hazard));
    EXPECT_EQ(roll_dice_info(gs)->dice, 5);
    EXPECT_EQ(decision_rule(gs, *gs.pending), "18.04");
    const auto rolled = roll(gs, {1, 6, 2, 5, 4});  // two fail: 2 mortal wounds
    ASSERT_EQ(events_of<event::HazardRollsMade>(rolled).size(), 1u);
    EXPECT_TRUE(find_embarked(gs, kPassengers)->unit.phase_flags.disembark_hazards_made);
    ASSERT_EQ(gs.pending, (PendingDecision{Side::A, decision::OrderCasualties{kPassengers}}));
    EXPECT_EQ(decision_rule(gs, *gs.pending), "06.02");
    ASSERT_TRUE(preview_casualties(gs, {}).has_value());
    (void)apply_action_paced(gs, Side::A, in_order(gs));
    EXPECT_EQ(find_embarked(gs, kPassengers)->unit.models.size(), 4u);  // the first model lost both wounds
    ASSERT_EQ(gs.pending, (PendingDecision{Side::A, decision::DisembarkSetUp{kPassengers}}));
    // Within 6", and a model may be engaged with the Termagants (the transport is engaged with them).
    const DisembarkArea area = disembark_area(gs, kPassengers).value();
    EXPECT_EQ(area.mode, DisembarkMode::Combat);
    EXPECT_FLOAT_EQ(area.distance_mm, in(6.0f));
    EXPECT_FALSE(area.may_engage.empty());
    const std::optional<action::DeployUnit> p = propose_current_disembark(gs);
    ASSERT_TRUE(p.has_value());
    (void)apply_action_paced(gs, Side::A, *p);
    const Unit& u = *gs.find_unit(kPassengers);
    EXPECT_TRUE(u.battle_shocked);
    EXPECT_TRUE(u.turn_flags.cannot_charge);
    // A Combat Disembark is refused while a Tactical set-up exists.
    GameState open = at_move_units(1, Side::A);
    EXPECT_TRUE(any_has(rejection(open, Side::A, action::StartDisembark{kPassengers, DisembarkMode::Combat}),
                        "it must select that mode"));
}

// ==== 18.05 Emergency disembark move, before 24.08 Deadly Demise ====

namespace {

// Paced: each RollDice answered with the next of `rolls`, every window declined, every other decision its neutral answer,
// until `done(gs)`. Returns the events.
template <typename Done>
std::vector<GameEvent> drive(GameState& gs, std::vector<std::vector<int>> rolls, Done done, int guard = 400) {
    std::vector<GameEvent> all;
    std::size_t next = 0;
    for (int i = 0; i < guard && gs.pending && !done(gs); ++i) {
        std::vector<GameEvent> e;
        if (window_pending(gs)) {
            e = apply_action_paced(gs, decider(gs), action::DeclineStratagems{});
        } else if (roll_pending(gs)) {
            const auto& d = std::get<decision::RollDice>(gs.pending->kind);
            EXPECT_LT(next, rolls.size()) << "no dice left for " << roll_kind_name(d.roll);
            if (next >= rolls.size()) break;
            ScriptedDice dice(rolls[next++]);
            e = apply_action_paced(gs, decider(gs), action::RollDice{d.roll, d.unit}, dice);
        } else {
            e = apply_action_paced(gs, decider(gs), neutral_action(gs));
        }
        all.insert(all.end(), e.begin(), e.end());
    }
    return all;
}

bool shoot_of(const GameState& gs, Side side) {
    return gs.pending && gs.pending->side == side && std::holds_alternative<decision::Shoot>(gs.pending->kind);
}

// Battle round 1, Side B's Shoot step: the transport (1 wound left) in the open, the first Termagant 10" south of it.
GameState gants_to_shoot_the_transport() {
    GameState gs = fixture();
    (void)start_game(gs);
    paced_neutral_until(gs, [](const GameState& s) { return shoot_of(s, Side::B); });
    EXPECT_TRUE(shoot_of(gs, Side::B));
    Model& t = gs.find_unit(kTransport)->models.front();
    t.wounds_remaining = 1;
    row_at(gs, kGants, 16.0f, 16.0f, 1.2f);
    return gs;
}

action::Shoot one_fleshborer(const GameState& gs) {
    return action::Shoot{kGants, ShootingType::Normal,
                         {ShotDeclaration{gs.find_unit(kGants)->models.front().id, 0, 0, kTransport}}};
}

template <typename E>
std::size_t index_of_first(const std::vector<GameEvent>& events) {
    for (std::size_t i = 0; i < events.size(); ++i) {
        if (std::holds_alternative<E>(events[i])) return i;
    }
    return events.size();
}

bool is_emergency(const GameState& gs) {
    return gs.pending && std::holds_alternative<decision::EmergencyDisembark>(gs.pending->kind);
}

}  // namespace

TEST(R18_05_EmergencyDisembark, AfterTheAttacksHazardRollsThenASetUpWithin6InchesBeforeTheDeadlyDemise) {
    GameState gs = gants_to_shoot_the_transport();
    const Position where_it_was = transport_model(gs).position;
    (void)apply_action_paced(gs, Side::B, one_fleshborer(gs));
    // Hit 4 (BS 4+), wound 6 (S 5 against T 10), save 1: the transport loses its last wound.
    std::vector<GameEvent> events = drive(gs, {{4}, {6}, {1}}, [](const GameState& s) { return roll_pending_of(s, RollKind::Hazard); });
    ASSERT_TRUE(roll_pending_of(gs, RollKind::Hazard)) << describe(gs, *gs.pending);
    EXPECT_EQ(gs.pending->side, Side::A);  // the embarked unit's player (D-113)
    EXPECT_EQ(std::get<decision::RollDice>(gs.pending->kind).unit, kPassengers);
    EXPECT_EQ(decision_rule(gs, *gs.pending), "18.05");
    EXPECT_FALSE(gs.flow.attack.has_value());  // the attacking unit's attacks are resolved first
    EXPECT_TRUE(gs.find_unit(kTransport)->models.empty());
    const auto started = events_of<event::DisembarkStarted>(events);
    ASSERT_EQ(started.size(), 1u);
    EXPECT_EQ(started[0], (event::DisembarkStarted{kPassengers, kTransport, DisembarkMode::Emergency}));
    ASSERT_EQ(gs.flow.emergency_disembarks.size(), 1u);
    EXPECT_EQ(gs.flow.emergency_disembarks[0].transport_model->position, where_it_was);
    EXPECT_EQ(gs.flow.deadly_demises.size(), 1u);  // the transport's Deadly Demise D3 waits
    EXPECT_EQ(round_trip(gs), gs);
    // Hazard rolls: all pass.
    events = drive(gs, {{6, 6, 6, 6, 6}}, is_emergency);
    ASSERT_TRUE(is_emergency(gs));
    const std::vector<GameAction> legal = legal_actions(gs, Side::A);
    ASSERT_EQ(legal.size(), 2u);
    const action::DeployUnit proposal = std::get<action::DeployUnit>(legal[0]);
    EXPECT_EQ(proposal.models.size(), 5u);
    EXPECT_EQ(legal[1], (GameAction{action::DeployUnit{kPassengers, {}}}));
    const EmergencyPlan plan = emergency_disembark_plan(gs).value();
    EXPECT_FALSE(plan.engage_any);
    EXPECT_EQ(plan.max_omitted, 0u);
    // The destroyed transport's base still blocks (18.03: "before removing it from the battlefield").
    action::DeployUnit on = proposal;
    on.models[0].position = where_it_was;
    EXPECT_TRUE(any_has(rejection(gs, Side::A, on), "would be set up on model 1 of unit 1"));
    // A model left out while the engine can set up all of them is refused.
    action::DeployUnit fewer = proposal;
    fewer.models.pop_back();
    EXPECT_TRUE(any_has(rejection(gs, Side::A, fewer), "18.05: model 6 of unit 2 is not placed"));
    EXPECT_TRUE(any_has(rejection(gs, Side::A, action::CannotSetUp{kPassengers}), "the engine can set up 5"));
    // Beyond 6": refused.
    action::DeployUnit far = proposal;
    far.models[0].position = Position{where_it_was.x + in(9.0f), where_it_was.y, 0.0f};
    EXPECT_TRUE(any_has(rejection(gs, Side::A, far), "18.05: model 2 is not wholly within 6\" of model 1 of unit 1"));
    events = apply_action_paced(gs, Side::A, proposal);
    const auto out = events_of<event::UnitDisembarked>(events);
    ASSERT_EQ(out.size(), 1u);
    EXPECT_EQ(out[0].mode, DisembarkMode::Emergency);
    EXPECT_TRUE(out[0].battle_shocked);
    EXPECT_TRUE(out[0].destroyed.empty());
    const Unit& u = *gs.find_unit(kPassengers);
    EXPECT_TRUE(u.battle_shocked);
    EXPECT_TRUE(u.turn_flags.cannot_charge);
    EXPECT_TRUE(u.turn_flags.set_up_this_turn);
    // Then the transport's deadly demise is rolled, and the unit that just disembarked is within 6" of it.
    ASSERT_TRUE(roll_pending_of(gs, RollKind::DeadlyDemise)) << describe(gs, *gs.pending);
    events = drive(gs, {{6}}, [](const GameState& s) { return !roll_pending_of(s, RollKind::DeadlyDemise); });
    const auto dd = events_of<event::DeadlyDemiseRolled>(events);
    ASSERT_EQ(dd.size(), 1u);
    EXPECT_TRUE(std::find(dd[0].units.begin(), dd[0].units.end(), kPassengers) != dd[0].units.end());
}

// D-271 (the bug hunt's review): in a mission-pack game the battle goes on once a side has nothing left (D-128), so an
// emergency disembark owed is still made: it doesn't lapse as it does when the game ends (D-007).
TEST(R18_05_EmergencyDisembark, InAMissionPackGameItIsStillMadeOnceTheOtherSideHasNothingLeft) {
    GameState gs = gants_to_shoot_the_transport();
    (void)apply_action_paced(gs, Side::B, one_fleshborer(gs));
    (void)drive(gs, {{4}, {6}, {1}}, [](const GameState& s) { return roll_pending_of(s, RollKind::Hazard); });
    ASSERT_TRUE(roll_pending_of(gs, RollKind::Hazard)) << describe(gs, *gs.pending);
    // Side B has nothing left in the game.
    for (Unit& u : gs.units) {
        if (u.side == Side::B) u.models.clear();
    }
    gs.reserves.erase(std::remove_if(gs.reserves.begin(), gs.reserves.end(), [](const Unit& u) { return u.side == Side::B; }),
                      gs.reserves.end());
    if (!gs.mission) gs.mission.emplace();
    gs.mission->pack.emplace();
    (void)drive(gs, {{6, 6, 6, 6, 6}}, is_emergency);
    ASSERT_TRUE(is_emergency(gs));
    EXPECT_EQ(gs.pending->side, Side::A);
    EXPECT_EQ(gs.flow.emergency_disembarks.size(), 1u);
}

TEST(R24_08_DeadlyDemise, TheEmergencyDisembarkComesBeforeTheTransportsDeadlyDemiseRoll) {
    GameState gs = gants_to_shoot_the_transport();
    (void)apply_action_paced(gs, Side::B, one_fleshborer(gs));
    const std::vector<GameEvent> events =
        drive(gs, {{4}, {6}, {1}, {6, 6, 6, 6, 6}, {1}},
              [](const GameState& s) { return s.flow.deadly_demises.empty() && !is_emergency(s) && s.flow.emergency_disembarks.empty() &&
                                              shoot_of(s, Side::B); });
    const std::size_t destroyed = index_of_first<event::UnitDestroyed>(events);
    const std::size_t hazards = index_of_first<event::HazardRollsMade>(events);
    const std::size_t out = index_of_first<event::UnitDisembarked>(events);
    const std::size_t demise = index_of_first<event::DeadlyDemiseRolled>(events);
    ASSERT_LT(demise, events.size());
    EXPECT_LT(destroyed, hazards);
    EXPECT_LT(hazards, out);
    EXPECT_LT(out, demise);  // 24.08's example: emergency disembark, then the roll for Deadly Demise
}

TEST(R18_05_EmergencyDisembark, AModelThatCantBeSetUpIsDestroyed_DuringTheTransportsOwnDesperateEscape) {
    GameState gs = at_move_units(1, Side::A);
    Model& t = gs.find_unit(kTransport)->models.front();
    t.wounds_remaining = 1;
    const float tx = t.position.x / MM_PER_INCH;
    const float ty = t.position.y / MM_PER_INCH;
    const float r = t.base.diameter_mm * 0.5f / MM_PER_INCH;
    // A Termagant 1" west of the transport: it is engaged, so it falls back.
    gs.find_unit(kGants)->models.front().position = at(tx - r - 1.0f - 0.5f, ty);
    // Light terrain everywhere round it but a 2" pocket east of it: room for one Intercessor.
    const float px0 = tx + r + 0.2f;
    const float px1 = px0 + 2.0f;
    const float py0 = ty - 1.0f;
    const float py1 = ty + 1.0f;
    const auto rect = [](float x0, float y0, float x1, float y1) {
        return polygon_shape({at(x0, y0), at(x1, y0), at(x1, y1), at(x0, y1)});
    };
    TerrainArea area{"Walls", std::nullopt, rect(tx - 9.0f, 0.0f, tx + 9.0f, ty + 9.0f), {}};
    for (const TerrainShape& s : {rect(tx - 9.0f, 0.0f, px0, ty + 9.0f), rect(px1, 0.0f, tx + 9.0f, ty + 9.0f),
                                  rect(px0, 0.0f, px1, py0), rect(px0, py1, px1, ty + 9.0f)}) {
        area.features.push_back(TerrainFeature{"Wall", TerrainCategory::Light, std::nullopt, s});
    }
    gs.terrain.push_back(area);
    (void)apply_action_paced(gs, Side::A, action::StartMove{kTransport, MoveType::FallBack, FallBackMode::DesperateEscape});
    // Its hazard roll fails: 3 mortal wounds (a VEHICLE), and it is destroyed before it moves.
    std::vector<GameEvent> events = drive(gs, {{1}, {6, 6, 6, 6, 6}}, is_emergency);
    ASSERT_TRUE(is_emergency(gs)) << describe(gs, *gs.pending);
    const EmergencyPlan plan = emergency_disembark_plan(gs).value();
    EXPECT_TRUE(plan.engage_any);
    EXPECT_EQ(plan.proposal.models.size(), 1u);
    EXPECT_EQ(plan.max_omitted, 4u);
    expect_valid(gs, Side::A, plan.proposal);
    events = apply_action_paced(gs, Side::A, plan.proposal);
    const auto out = events_of<event::UnitDisembarked>(events);
    ASSERT_EQ(out.size(), 1u);
    EXPECT_EQ(out[0].destroyed.size(), 4u);
    EXPECT_EQ(gs.find_unit(kPassengers)->models.size(), 1u);
    EXPECT_EQ(events_of<event::ModelDestroyed>(events).size(), 4u);
}

// ==== 24.14 Firing Deck ====

namespace {

GameState transport_shoots() {
    GameState gs = fixture();
    (void)start_game(gs);
    paced_neutral_until(gs, [](const GameState& s) { return shoot_of(s, Side::A); });
    EXPECT_TRUE(shoot_of(gs, Side::A));
    return gs;
}

ModelId sergeant(const GameState& gs) { return find_embarked(gs, kPassengers)->unit.models.front().id; }

action::Shoot with_bolt_rifle(const GameState& gs) {
    action::Shoot a{kTransport, ShootingType::Normal, {}, {FiringDeckWeapon{sergeant(gs), 0}}};
    const ModelId t = transport_model(gs).id;
    a.shots.push_back(ShotDeclaration{t, 0, 0, kGants});  // its own hull bolter
    a.shots.push_back(ShotDeclaration{t, 2, 0, kGants});  // the Bolt Rifle, appended after its two weapons
    return a;
}

}  // namespace

TEST(R24_14_FiringDeck, TheTransportFiresAnEmbarkedModelsWeaponThenLosesIt) {
    GameState gs = transport_shoots();
    const std::vector<FiringDeckWeapon> options = firing_deck_options(gs, kTransport);
    EXPECT_EQ(options.size(), 10u);  // five models, each a Bolt Rifle and a Bolt pistol (no melee weapon)
    const action::Shoot a = with_bolt_rifle(gs);
    expect_valid(gs, Side::A, a);
    const GameState with = with_firing_deck(gs, a);
    EXPECT_EQ(with.find_unit(kTransport)->models.front().weapons.size(), 3u);
    EXPECT_EQ(with.find_unit(kTransport)->models.front().weapons[2].name, "Bolt Rifle");
    ScriptedDice misses(std::vector<int>(40, 1));
    auto events = apply_action(gs, Side::A, a, misses);
    // Two batches (the hull bolter and the Bolt Rifle): the attacker picks the next one until both are resolved.
    for (int i = 0; i < 10 && gs.flow.attack; ++i) {
        ASSERT_TRUE(std::holds_alternative<decision::SelectAttackBatch>(gs.pending->kind)) << describe(gs, *gs.pending);
        EXPECT_EQ(transport_model(gs).weapons.size(), 3u);  // it still has the Bolt Rifle meanwhile
        auto more = apply_action(gs, Side::A, legal_actions(gs, Side::A).front(), misses);
        events.insert(events.end(), more.begin(), more.end());
    }
    const auto fd = events_of<event::FiringDeckWeapons>(events);
    ASSERT_EQ(fd.size(), 1u);
    EXPECT_EQ(fd[0].models, std::vector<ModelId>{sergeant(gs)});
    EXPECT_EQ(fd[0].weapons, std::vector<std::string>{"Bolt Rifle"});
    EXPECT_EQ(fd[0].first_index, 2u);
    EXPECT_EQ(fd[0].units, std::vector<UnitId>{kPassengers});
    // Step 3: only until its attacks are resolved.
    EXPECT_EQ(transport_model(gs).weapons.size(), 2u);
    EXPECT_FALSE(gs.flow.firing_deck.has_value());
    // Step 4: the embarked units are not eligible to shoot until the end of the turn.
    const Unit& aboard = find_embarked(gs, kPassengers)->unit;
    EXPECT_TRUE(aboard.turn_flags.cannot_shoot);
    EXPECT_TRUE(has(unit_shoot_problem(gs, aboard).value_or(""), "24.14: unit 2 was embarked within a TRANSPORT"));
    EXPECT_EQ(round_trip(gs), gs);
}

TEST(R24_14_FiringDeck, ItsRefusals) {
    const GameState gs = transport_shoots();
    action::Shoot three = with_bolt_rifle(gs);
    const Unit& aboard = find_embarked(gs, kPassengers)->unit;
    three.firing_deck = {FiringDeckWeapon{aboard.models[0].id, 0}, FiringDeckWeapon{aboard.models[1].id, 0},
                         FiringDeckWeapon{aboard.models[2].id, 0}};
    EXPECT_TRUE(any_has(rejection(gs, Side::A, three), "Firing Deck 2 selects up to 2 models"));
    action::Shoot twice = with_bolt_rifle(gs);
    twice.firing_deck = {FiringDeckWeapon{sergeant(gs), 0}, FiringDeckWeapon{sergeant(gs), 1}};
    EXPECT_TRUE(any_has(rejection(gs, Side::A, twice), "is selected more than once"));
    action::Shoot melee = with_bolt_rifle(gs);
    melee.firing_deck = {FiringDeckWeapon{sergeant(gs), 2}};  // Knives and Fists
    EXPECT_TRUE(any_has(rejection(gs, Side::A, melee), "can't be selected"));
    action::Shoot stranger = with_bolt_rifle(gs);
    stranger.firing_deck = {FiringDeckWeapon{gs.find_unit(kMarines)->models.front().id, 0}};
    EXPECT_TRUE(any_has(rejection(gs, Side::A, stranger), "can't be selected"));
    action::Shoot not_transport{kMarines, ShootingType::Normal,
                                {ShotDeclaration{gs.find_unit(kMarines)->models.front().id, 0, 0, kGants}},
                                {FiringDeckWeapon{sergeant(gs), 0}}};
    EXPECT_TRUE(any_has(rejection(gs, Side::A, not_transport), "24.14: unit 3 has no Firing Deck"));
    // The appended index without the declaration is just a weapon the model doesn't have.
    action::Shoot undeclared = with_bolt_rifle(gs);
    undeclared.firing_deck.clear();
    EXPECT_FALSE(rejection(gs, Side::A, undeclared).empty());
}

TEST(R24_14_FiringDeck, Step4AppliesWheneverTheTransportShootsWithUnitsEmbarked) {
    GameState gs = transport_shoots();
    action::Shoot own{kTransport, ShootingType::Normal, {ShotDeclaration{transport_model(gs).id, 0, 0, kGants}}};
    ScriptedDice misses(std::vector<int>(20, 1));
    const auto events = apply_action(gs, Side::A, own, misses);
    const auto fd = events_of<event::FiringDeckWeapons>(events);
    ASSERT_EQ(fd.size(), 1u);
    EXPECT_TRUE(fd[0].weapons.empty());
    EXPECT_TRUE(find_embarked(gs, kPassengers)->unit.turn_flags.cannot_shoot);
    // The flag ends with the turn.
    paced_neutral_until(gs, [](const GameState& s) { return s.flow.turn_in_round == 1; });
    EXPECT_FALSE(find_embarked(gs, kPassengers)->unit.turn_flags.cannot_shoot);
}

// ==== Transports in strategic reserves (20.01, 20.03, 20.04) ====

namespace {

Json transport_in_reserves() {
    Json j = fixture_json();
    j["sides"]["A"]["units"][0].erase("formation");
    j["sides"]["A"]["units"][0]["reserves"] = true;
    return j;
}

}  // namespace

TEST(R20_01_PlacingUnitsInStrategicReserves, ATransportsEmbarkedUnitsCountInTheFiftyPercent) {
    const GameState gs = build(transport_in_reserves());
    EXPECT_NE(find_in_reserves(gs, kTransport), nullptr);
    EXPECT_NE(find_embarked(gs, kPassengers), nullptr);
    EXPECT_EQ(reserves_points(gs, Side::A), 170);
    Json tight = transport_in_reserves();
    tight["points_limit"] = 300;
    EXPECT_TRUE(has(load_problem(tight), "its units in strategic reserves cost 170 points, more than 50% of the points "
                                         "limit of 300"));
    // The embarked unit can't make an ingress move of its own (it isn't in reserves itself).
    EXPECT_EQ(find_in_reserves(gs, kPassengers), nullptr);
}

TEST(R20_03_ArrivingFromStrategicReserves, ATransportLeftInReservesIsDestroyedWithItsEmbarkedUnits) {
    GameState gs = build(transport_in_reserves());
    (void)start_game(gs);
    std::vector<GameEvent> events;
    for (int i = 0; i < 6000 && gs.pending && gs.flow.battle_round < 4; ++i) {
        auto e = apply_action_paced(gs, decider(gs), neutral_action(gs));
        events.insert(events.end(), e.begin(), e.end());
    }
    const auto destroyed = events_of<event::ReservesDestroyed>(events);
    ASSERT_EQ(destroyed.size(), 2u);
    EXPECT_EQ(destroyed[0].unit, kTransport);
    EXPECT_EQ(destroyed[1].unit, kPassengers);
    EXPECT_TRUE(gs.embarked.empty());
    ASSERT_NE(gs.find_unit(kPassengers), nullptr);
    EXPECT_TRUE(gs.find_unit(kPassengers)->models.empty());
}

TEST(R20_04_IngressMove, AfterItsTransportsIngressMoveTheUnitMakesARapidDisembarkByTheSameRules) {
    GameState gs = at_move_units(2, Side::A, build(transport_in_reserves()));
    battlefield_units_stay(gs);
    const std::optional<action::DeployUnit> arrival = propose_set_up(gs, kTransport);
    ASSERT_TRUE(arrival.has_value());
    (void)apply_action(gs, Side::A, *arrival);
    ASSERT_NE(gs.find_unit(kTransport), nullptr);
    EXPECT_NE(find_embarked(gs, kPassengers), nullptr);  // 20.03: it arrives with its transport, still embarked
    EXPECT_TRUE(made_ingress_move_this_phase(gs, *gs.find_unit(kTransport)));
    EXPECT_EQ(required_disembark_mode(gs, kPassengers), DisembarkMode::Rapid);
    (void)apply_action(gs, Side::A, action::StartDisembark{kPassengers, DisembarkMode::Rapid});
    const DisembarkArea area = disembark_area(gs, kPassengers).value();
    EXPECT_TRUE(area.ingress_rules);
    EXPECT_TRUE(area.enemy_zone_barred);  // before battle round 3
    // A row north of the transport (which stands at the south edge) leaves the 6" of the battlefield edges.
    const Model& t = transport_model(gs);
    const Unit& u = find_embarked(gs, kPassengers)->unit;
    action::DeployUnit north{kPassengers, {}};
    for (std::size_t i = 0; i < u.models.size(); ++i) {
        north.models.push_back(ModelPlacement{u.models[i].id,
                                              Position{t.position.x + in(1.3f) * (static_cast<float>(i) - 2.0f),
                                                       t.position.y + t.base.diameter_mm * 0.5f + in(2.3f), 0.0f},
                                              0.0f});
    }
    EXPECT_TRUE(any_has(rejection(gs, Side::A, north), "is not wholly within 6\" of a battlefield edge (20.04, as its "
                                                       "TRANSPORT's ingress move)"));
    const std::optional<action::DeployUnit> p = propose_current_disembark(gs);
    ASSERT_TRUE(p.has_value());
    (void)apply_action(gs, Side::A, *p);
    EXPECT_TRUE(gs.find_unit(kPassengers)->turn_flags.cannot_charge);
}

// ==== 24.31 Scouts: a DEDICATED TRANSPORT's scout move ====

namespace {

Json with_dedicated_transport(const std::string& passenger_file, Json passenger_models, int points) {
    Json j = fixture_json();
    j["sides"]["B"]["units"].push_back(Json{{"unit_file", kDedicatedFile},
                                            {"points", 70},
                                            {"models", {{{"type", "Stand-in Dedicated Transport"}, {"count", 1},
                                                         {"weapons", {"Stand-in hull bolter", "Armoured hull"}}}}},
                                            {"formation", {{"ranks", 1}, {"gap_in", 0}, {"centre_x_in", 8}, {"anchor", "zone_front"}}}});
    j["sides"]["B"]["units"].push_back(
        Json{{"unit_file", passenger_file}, {"points", points}, {"embarked_in", 2}, {"models", std::move(passenger_models)}});
    return j;
}

constexpr UnitId kDedicated{6};

}  // namespace

TEST(R24_31_Scouts, ADedicatedTransportWhoseEmbarkedModelsAllHaveScoutsMakesAScoutMove) {
    GameState gs = build(with_dedicated_transport(
        "data/units/tyranids/genestealers.json",
        Json{{{"type", "Genestealer"}, {"count", 5}, {"weapons", {"Genestealers claws and talons"}}}}, 75));
    const Unit& t = *gs.find_unit(kDedicated);
    EXPECT_EQ(scout_move_mm(t), std::nullopt);  // the transport has no Scouts of its own
    EXPECT_FLOAT_EQ(dedicated_transport_scouts_mm(gs, t).value(), in(8.0f));
    EXPECT_TRUE(can_make_scout_move(gs, t));
    EXPECT_EQ(scout_move_units(gs), std::vector<UnitId>{kDedicated});  // the transport, not its embarked unit
    (void)start_game(gs);
    ASSERT_EQ(gs.flow.stage, Stage::PreBattle);
    ASSERT_TRUE(legal_has(gs, action::StartScoutMove{kDedicated}));
    (void)apply_action(gs, Side::B, action::StartScoutMove{kDedicated});
    EXPECT_FLOAT_EQ(max_move_distance_mm(gs, gs.find_unit(kDedicated)->models.front().id).value(), in(8.0f));
    // Without Scouts aboard, no scout move.
    const GameState plain = build(with_dedicated_transport("data/units/imperium_space_marines/intercessor_squad.json",
                                                           marines_entry()["models"], 90));
    EXPECT_FALSE(can_make_scout_move(plain, *plain.find_unit(kDedicated)));
}

// ==== D-007 with transports, serialization ====

TEST(D113_GameEnd, ASideWithAUnitEmbarkedIsNotWipedOut) {
    GameState gs = at_move_units(1, Side::A);
    for (Unit& u : gs.units) {
        if (u.side == Side::A && u.id != kTransport) u.models.clear();
    }
    // The transport and its embarked unit are left: the game goes on.
    gs.find_unit(kTransport)->models.front().wounds_remaining = 10;
    gs.pending = compute_decision(gs);
    EXPECT_TRUE(gs.pending.has_value());
}

TEST(D113_Serialization, EveryNewFieldRoundTrips_AndAStateWithoutTransportsIsUnchanged) {
    GameState gs = fixture();
    EXPECT_EQ(round_trip(gs), gs);
    Json j = gs;
    EXPECT_TRUE(j.contains("embarked"));
    EXPECT_TRUE(j.at("units").at(0).contains("transport"));
    // Every new flag and flow record.
    gs.units[0].turn_flags.cannot_charge = true;
    gs.units[0].turn_flags.cannot_shoot = true;
    gs.units[0].turn_flags.disembarked = true;
    gs.units[0].phase_flags.made_normal_move = true;
    gs.units[0].phase_flags.disembark_hazards_made = true;
    gs.flow.embark = kMarines;
    gs.flow.disembarked_move = kMarines;
    gs.flow.disembark = DisembarkInProgress{kPassengers, kTransport, DisembarkMode::Combat, std::nullopt, true, 2};
    gs.flow.emergency_disembarks.push_back(
        DisembarkInProgress{kPassengers, kTransport, DisembarkMode::Emergency, gs.units[0].models.front(), false, 0});
    gs.flow.firing_deck = FiringDeckInProgress{kTransport, ModelId{1}, 2};
    EXPECT_EQ(round_trip(gs), gs);
    // A malformed record is refused.
    Json bad = gs;
    bad["flow"]["emergency_disembarks"][0].erase("transport_model");
    EXPECT_THROW((void)bad.get<GameState>(), DataError);
    Json unknown = Json(fixture());
    unknown["embarked"][0]["transport"] = 3;  // the Intercessors on the battlefield: no transport capacity
    EXPECT_THROW((void)unknown.get<GameState>(), DataError);
    // The V1 scenario writes nothing new.
    const Json v1 = wh40k::test::load_v1_scenario();
    EXPECT_FALSE(v1.contains("embarked"));
    EXPECT_FALSE(v1.at("units").at(0).contains("transport"));
    EXPECT_FALSE(v1.at("flow").contains("embark"));
}

TEST(D113_Serialization, TheNewDecisionsActionsAndEventsRoundTrip) {
    for (const DecisionKind& k : std::vector<DecisionKind>{decision::Embark{kMarines}, decision::DisembarkSetUp{kPassengers},
                                                           decision::DisembarkedMove{kPassengers},
                                                           decision::EmergencyDisembark{kPassengers}}) {
        const PendingDecision d{Side::A, k};
        EXPECT_EQ(Json(d).get<PendingDecision>(), d) << decision_name(k);
    }
    for (const GameAction& a : std::vector<GameAction>{
             action::Embark{kMarines, kTransport}, action::DeclineEmbark{kMarines},
             action::StartDisembark{kPassengers, DisembarkMode::Rapid}, action::CancelDisembark{kPassengers},
             action::Shoot{kTransport, ShootingType::Normal, {ShotDeclaration{ModelId{1}, 2, 0, kGants}},
                           {FiringDeckWeapon{ModelId{2}, 0}}}}) {
        EXPECT_EQ(Json(a).get<GameAction>(), a) << action_name(a);
    }
    for (const GameEvent& e : std::vector<GameEvent>{
             event::UnitEmbarked{kMarines, kTransport, Side::A},
             event::DisembarkStarted{kPassengers, kTransport, DisembarkMode::Emergency},
             event::UnitDisembarked{kPassengers, kTransport, DisembarkMode::Emergency, Side::A, {ModelId{3}}, true},
             event::DisembarkCancelled{kPassengers, kTransport},
             event::FiringDeckWeapons{kTransport, {ModelId{2}}, {"Bolt Rifle"}, 2, {kPassengers}},
             event::UnitRemainedStationary{kPassengers, false, true}}) {
        EXPECT_EQ(Json(e).get<GameEvent>(), e) << event_name(e);
    }
    EXPECT_EQ(event_rule(GameEvent{event::DisembarkStarted{kPassengers, kTransport, DisembarkMode::Emergency}}), "18.05");
    EXPECT_EQ(event_rule(GameEvent{event::UnitDisembarked{kPassengers, kTransport, DisembarkMode::Rapid, Side::A}}), "18.04");
    // A Shoot without Firing Deck writes no "firing_deck" (every older file reads and writes as before).
    EXPECT_FALSE(Json(GameAction{action::Shoot{kTransport, ShootingType::Normal, {}}}).contains("firing_deck"));
}

// ==== D113_Replay: tests/replays/m111_transports.json ====

namespace {

const std::filesystem::path kM111Replay = std::filesystem::path(WH40K_REPLAY_DIR) / "m111_transports.json";

// The M111 replay on the fixture: battle round 1, Side A: every unit stays (the Intercessors (2) stay embarked); in the
// Shoot step the transport fires its hull bolter and, by Firing Deck (24.14), the Sergeant's Bolt Rifle at the
// Termagants (4). Battle round 2, Side A: the transport makes a normal move 3" north, then the Intercessors make a Rapid
// Disembark (18.04) at the engine's proposal. Stops at Side A's Shoot step. Built with a paced Match (format 6: every
// roll and window a step). `problem`: the first refused step.
Replay m111_replay(std::string& problem) {
    GameState init = fixture();
    init.dice = DiceState{111, 0};
    Match match(init, RollMode::Paced);
    bool failed = false;
    const auto act = [&](const GameAction& a) {
        if (failed || !match.state().pending) {
            failed = true;
            return;
        }
        const ValidationResult v = match.submit(decider(match.state()), a);
        if (!v.ok()) {
            if (problem.empty()) problem = v.reasons.front();
            failed = true;
        }
    };
    const auto neutral_until = [&](auto done) {
        for (int i = 0; i < 2000 && !failed && match.state().pending && !done(match.state()); ++i) {
            act(neutral_action(match.state()));
        }
    };
    neutral_until([](const GameState& s) { return shoot_of(s, Side::A); });
    if (!failed) act(with_bolt_rifle(match.state()));
    neutral_until([](const GameState& s) { return move_units_of(s, 2, Side::A); });
    if (!failed) {
        act(action::StartMove{kTransport, MoveType::Normal, std::nullopt});
        const Model& t = transport_model(match.state());
        act(action::ProposeModelMove{t.id, {Position{t.position.x, t.position.y + in(3.0f), 0.0f}}, {}});
        act(action::CommitUnitMove{});
    }
    if (!failed) act(action::StartDisembark{kPassengers, DisembarkMode::Rapid});
    if (!failed) {
        const std::optional<action::DeployUnit> p = propose_current_disembark(match.state());
        if (p) {
            act(*p);
        } else {
            problem = "no Rapid Disembark proposal";
            failed = true;
        }
    }
    neutral_until([](const GameState& s) { return shoot_of(s, Side::A) && s.flow.battle_round == 2; });
    return match.to_replay(
        "M111 (D-113): transports (18) on the fixture tests/data/scenarios/m111_transports_44x30.json, seed 111. Battle "
        "round 1, Side A: every unit stays (the Intercessors (unit 2) stay embarked within the stand-in transport, unit "
        "1); in the Shoot step the transport fires its hull bolter and, by Firing Deck (24.14), the Intercessor "
        "Sergeant's Bolt Rifle at the Termagants (unit 4). Battle round 2, Side A: the transport makes a normal move 3\" "
        "north, then the Intercessors make a Rapid Disembark (18.04) at the engine's proposal. Every other answer "
        "neutral, every window declined. Stops at Side A's Shoot step.");
}

}  // namespace

TEST(D113_Replay, FiringDeckAndARapidDisembarkReplayWithCoreOnly) {
    const Replay saved = load_replay(kM111Replay);
    EXPECT_EQ(saved.format, kReplayFormatPreBattle);  // no format bump (D-113 part 11)
    const ReplayResult run = run_replay(saved, repo_root());
    ASSERT_TRUE(run.ok()) << "step " << *run.failed_step << ": " << run.reasons.front();
    EXPECT_EQ(replay_expectation(run.final_state), saved.expect);
    ASSERT_EQ(events_of<event::FiringDeckWeapons>(run.events).size(), 1u);
    const auto out = events_of<event::UnitDisembarked>(run.events);
    ASSERT_EQ(out.size(), 1u);
    EXPECT_EQ(out[0].mode, DisembarkMode::Rapid);
    const GameState& end = run.final_state;
    EXPECT_TRUE(end.embarked.empty());
    EXPECT_EQ(end.flow.battle_round, 2);
    EXPECT_EQ(end.pending, (PendingDecision{Side::A, decision::Shoot{}}));
    std::string problem;
    const Replay again = m111_replay(problem);
    EXPECT_TRUE(problem.empty()) << problem;
    // M112 (D-114): both as format 7 (the file stays format 6, converted at load).
    EXPECT_EQ(Json(with_roll_steps(again, repo_root())).dump(2), Json(with_roll_steps(saved, repo_root())).dump(2));
}

// Writes tests/replays/m111_transports.json. Run on purpose only:
//   wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D113_Replay.DISABLED_RegenerateM111Replay
TEST(D113_Replay, DISABLED_RegenerateM111Replay) {
    std::string problem;
    const Replay r = m111_replay(problem);
    ASSERT_TRUE(problem.empty()) << problem << " (after " << r.steps.size() << " steps)";
    const ReplayResult run = run_replay(r, repo_root());
    ASSERT_TRUE(run.ok()) << "step " << *run.failed_step << ": " << run.reasons.front();
    save_replay(r, kM111Replay);
}

// ==== M168b (D-175): Aerial Seeding: the passengers disembark at once, after a Rapid Ingress in the opponent's turn ====

TEST(AR_AerialSeeding, ItsPassengersDisembarkAtOnceAfterARapidIngressInTheOpponentsTurn) {
    // Codex review (D-175 section 10): the stand-in TRANSPORT with the test copy of Aerial Seeding's arrival_disembark
    // block is in strategic reserves with its Intercessors; at the end of Side B's Movement phase in battle round 2 it
    // arrives by 15.07 Rapid Ingress, and its passengers make a Rapid Disembark there and then, by the ingress move's
    // rules (they can't stay embarked while they can be set up).
    Json j = transport_in_reserves();
    j["army_rules"] = {{"A", {{"rules", Json::array()}}}, {"B", {{"rules", Json::array()}}}};
    wh40k::test::add_test_record(j, Side::A, "d175_aerial_seeding", {"Stand-in Transport"});
    GameState gs = build(j);
    (void)start_game(gs);
    const auto rapid_ingress_window = [](const GameState& s) {
        if (s.flow.battle_round != 2 || !window_pending(s) || s.pending->side != Side::A) return false;
        const auto info = window_info(s);
        return std::any_of(info->options.begin(), info->options.end(),
                           [](const StratagemOption& o) { return o.stratagem == Stratagem::RapidIngress; });
    };
    paced_neutral_until(gs, rapid_ingress_window);
    ASSERT_TRUE(rapid_ingress_window(gs));
    ASSERT_EQ(turn_side(gs), Side::B);
    gs.command_points[side_index(Side::A)] = 2;
    (void)apply_action(gs, Side::A, action::UseStratagem{Stratagem::RapidIngress, kTransport, std::nullopt});
    ASSERT_TRUE(gs.pending && std::holds_alternative<decision::IngressMove>(gs.pending->kind));
    const std::vector<GameAction> arrive = legal_actions(gs, Side::A);
    ASSERT_FALSE(arrive.empty());
    const std::vector<GameEvent> events = apply_action(gs, Side::A, arrive.front());
    ASSERT_EQ(events_of<event::UnitArrived>(events).size(), 1u);
    // The Rapid Disembark is owed at once: its set-up, by the ingress move's rules, and no staying embarked.
    ASSERT_TRUE(gs.pending && std::holds_alternative<decision::DisembarkSetUp>(gs.pending->kind));
    EXPECT_EQ(gs.pending->side, Side::A);
    EXPECT_EQ(std::get<decision::DisembarkSetUp>(gs.pending->kind).unit, kPassengers);
    const std::vector<GameAction> legal = legal_actions(gs, Side::A);
    EXPECT_EQ(std::find(legal.begin(), legal.end(), GameAction{action::CancelDisembark{kPassengers}}), legal.end());
    EXPECT_TRUE(any_has(rejection(gs, Side::A, action::CancelDisembark{kPassengers}), "must disembark"));
    EXPECT_TRUE(disembark_area(gs, kPassengers).value().ingress_rules);
    const std::optional<action::DeployUnit> p = propose_current_disembark(gs);
    ASSERT_TRUE(p.has_value());
    (void)apply_action(gs, Side::A, *p);
    ASSERT_NE(gs.find_unit(kPassengers), nullptr);
    EXPECT_EQ(find_embarked(gs, kPassengers), nullptr);
    EXPECT_TRUE(gs.find_unit(kPassengers)->turn_flags.cannot_charge);  // 18.04 Rapid Disembark
    EXPECT_FALSE(gs.find_unit(kPassengers)->battle_shocked);
    // 20.04's ingress rules: more than 8" from every enemy model.
    for (const Model& m : gs.find_unit(kPassengers)->models) {
        for (const Unit& e : gs.units) {
            if (e.side == Side::A) continue;
            for (const Model& x : e.models) {
                EXPECT_GT(base_distance(pose_of(m), pose_of(x)), in(8.0f));
            }
        }
    }
}

TEST(AR_AerialSeeding, APassengerWithNoLegalSetUpStaysEmbarkedAndTheStepGoesOn) {
    // M212 (D-242): the TRANSPORT arrives in its own player's Move Units step and every spot by it is within 8" of the
    // enemy: the passengers must disembark, can't be set up, and stay embarked. The step doesn't wait for them again (a
    // bot game went round for ever between StartDisembark and CancelDisembark).
    Json j = transport_in_reserves();
    j["army_rules"] = {{"A", {{"rules", Json::array()}}}, {"B", {{"rules", Json::array()}}}};
    wh40k::test::add_test_record(j, Side::A, "d175_aerial_seeding", {"Stand-in Transport"});
    GameState gs = build(j);
    (void)start_game(gs);
    const auto arrival_step = [](const GameState& s) {
        return s.flow.battle_round == 2 && s.flow.stage == Stage::MoveUnits && turn_side(s) == Side::A &&
               s.pending && std::holds_alternative<decision::MoveUnits>(s.pending->kind);
    };
    paced_neutral_until(gs, arrival_step);
    ASSERT_TRUE(arrival_step(gs));
    std::optional<GameAction> arrive;
    for (const GameAction& a : legal_actions(gs, Side::A)) {
        const auto* d = std::get_if<action::DeployUnit>(&a);
        if (d != nullptr && d->unit == kTransport && !d->models.empty()) arrive = a;
    }
    ASSERT_TRUE(arrive.has_value());
    (void)apply_action(gs, Side::A, *arrive);
    ring_of_gants(gs);
    const GameAction stay = action::StartMove{kPassengers, MoveType::RemainStationary, std::nullopt};
    EXPECT_TRUE(any_has(rejection(gs, Side::A, stay), "must disembark"));
    const GameAction out = action::StartDisembark{kPassengers, DisembarkMode::Rapid};
    (void)apply_action(gs, Side::A, out);
    ASSERT_TRUE(gs.pending && std::holds_alternative<decision::DisembarkSetUp>(gs.pending->kind));
    ASSERT_FALSE(propose_current_disembark(gs).has_value());
    (void)apply_action(gs, Side::A, action::CancelDisembark{kPassengers});
    EXPECT_NE(find_embarked(gs, kPassengers), nullptr);
    const std::vector<GameAction> legal = legal_actions(gs, Side::A);
    EXPECT_EQ(std::find(legal.begin(), legal.end(), out), legal.end());
    EXPECT_TRUE(any_has(rejection(gs, Side::A, out), "already been selected to move"));
}

TEST(AR_AerialSeeding, StartsInStrategicReservesInAScenarioThatSetsUpItsUnitsToo) {
    // Codex review (D-175 section 12): with automatic deployment the stand-in TRANSPORT is set up by its formation; the
    // test copy of Aerial Seeding's start_in_reserves block still places it in Strategic Reserves (with its passengers)
    // before the battle.
    Json j = fixture_json();
    j["army_rules"] = {{"A", {{"rules", Json::array()}}}, {"B", {{"rules", Json::array()}}}};
    wh40k::test::add_test_record(j, Side::A, "d175_start_in_reserves", {"Stand-in Transport"});
    const GameState gs = build(j);
    EXPECT_EQ(gs.find_unit(kTransport), nullptr);
    EXPECT_NE(find_in_reserves(gs, kTransport), nullptr);
    EXPECT_NE(find_embarked(gs, kPassengers), nullptr);
    const GameState plain = build(fixture_json());
    EXPECT_NE(plain.find_unit(kTransport), nullptr);  // without the record it is set up as before
}

TEST(AR_AerialSeeding, UncountedTowardTheReservesLimitWhenListedInReserves) {
    // Codex review (D-175 section 15): the stand-in TRANSPORT listed in strategic reserves with its Intercessors (170
    // points) and the test copy of Aerial Seeding's start_in_reserves block: they count toward no limit, so a points
    // limit of 300 (50%: 150) refuses nothing with the record, as it does without it.
    Json tight = transport_in_reserves();
    tight["points_limit"] = 300;
    EXPECT_TRUE(has(load_problem(tight), "more than 50% of the points limit of 300"));
    tight["army_rules"] = {{"A", {{"rules", Json::array()}}}, {"B", {{"rules", Json::array()}}}};
    EXPECT_TRUE(has(load_problem(tight), "more than 50% of the points limit of 300"));  // army rules, no record
    wh40k::test::add_test_record(tight, Side::A, "d175_start_in_reserves", {"Stand-in Transport"});
    const GameState gs = build(tight);
    EXPECT_NE(find_in_reserves(gs, kTransport), nullptr);
    EXPECT_NE(find_embarked(gs, kPassengers), nullptr);
}
