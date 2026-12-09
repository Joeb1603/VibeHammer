// M114 (D-116): 23 Aircraft.
// - 23.01: every AIRCRAFT unit is placed in strategic reserves with the army (a scenario's "reserves", an army list's
//   flag); the loader and the list refuse one that isn't, or that starts embarked.
// - 23.02: an AIRCRAFT unit makes only an ingress move (in reserves it may also stay there); at the end of its
//   opponent's turn it is placed back in strategic reserves as a repositioned unit (20.02: not destroyed at the end of
//   battle round 3; app 20.01.02 destroys it at the end of the final turn if it is still there), never at the end of the
//   final turn; every move passes AIRCRAFT models; a pile-in, consolidation or surge move of a unit that can't FLY ignores
//   AIRCRAFT units when selecting enemy units and the closest; a unit engaged solely with AIRCRAFT units may make a
//   normal or advance move. App 01.02.04: battle-shock rolls in strategic reserves.
// - 23.04: no charge by an AIRCRAFT unit; only FLYING units select AIRCRAFT charge targets; melee between them only with
//   FLYING units and models.
// - 23.03 (Plunging Fire, 22.05): tested with 22.05's TOWERING clause in M146 (D-148); the height clause is not
//   modelled (the z axis, D-087).
// No datasheet in data/units/ has AIRCRAFT, so the fixture (tests/data/scenarios/m114_aircraft_44x30.json) uses a
// test-only stand-in fighter (tests/data/units/m114_stand_in_aircraft.json, VEHICLE AIRCRAFT FLY, one model, a 100 mm
// base) and M113's stand-in FLY jetbikes. Units: 1 Side A's fighter (in reserves), 2 Intercessors (Side A); 3 Termagants,
// 4 the jetbikes, 5 Side B's fighter (in reserves). Models: 1 (A's fighter), 2-6, 7-16, 17-19, 20 (B's fighter).

#include <gtest/gtest.h>

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "core/data/army_list.hpp"
#include "core/data/datasheet.hpp"
#include "core/data/load_error.hpp"
#include "core/data/scenario_loader.hpp"
#include "core/engine/engine.hpp"
#include "core/engine/movement.hpp"
#include "core/engine/replay.hpp"
#include "core/geometry/distance.hpp"
#include "core/model/keywords.hpp"
#include "core/rules/aircraft.hpp"
#include "core/rules/charge.hpp"
#include "core/rules/core_abilities.hpp"
#include "core/rules/fight.hpp"
#include "core/rules/surging.hpp"
#include "core/serialization/engine_json.hpp"
#include "core/serialization/json.hpp"
#include "core/state/pre_battle.hpp"
#include "core/state/mission_queries.hpp"
#include "core/state/queries.hpp"
#include "core/state/reserves.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using wh40k::test::at;
using wh40k::test::decider;
using wh40k::test::events_of;
using wh40k::test::in;
using wh40k::test::neutral_action;
using wh40k::test::play_neutral_until;
using wh40k::test::rejection;
using wh40k::test::repo_root;
using Json = nlohmann::json;

namespace {

constexpr const char* kFixture = "tests/data/scenarios/m114_aircraft_44x30.json";
constexpr UnitId kFighterA{1};  // Side A's stand-in fighter (AIRCRAFT, in reserves)
constexpr UnitId kMarines{2};   // Intercessors (Side A)
constexpr UnitId kGants{3};     // Termagants (Side B)
constexpr UnitId kJets{4};      // the stand-in FLY jetbikes (Side B)
constexpr UnitId kFighterB{5};  // Side B's stand-in fighter (AIRCRAFT, in reserves)
constexpr ModelId kFighterAModel{1};
constexpr ModelId kSergeant{2};
constexpr ModelId kFighterBModel{20};

DatasheetResolver resolver() {
    return [](const std::string& f) { return load_datasheet(repo_root() / f); };
}

Json fixture_json() { return read_json_file(repo_root() / kFixture); }

GameState build(const Json& j) { return build_game_state(j, resolver()); }
GameState fixture() { return build(fixture_json()); }

bool has(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }
bool any_has(const std::vector<std::string>& texts, const std::string& part) {
    return std::any_of(texts.begin(), texts.end(), [&](const std::string& t) { return has(t, part); });
}

bool in_units(const GameState& gs, UnitId id) { return gs.find_unit(id) != nullptr; }

// Moves a unit out of strategic reserves onto the battlefield (as a test's state, not by a rule), its models in a row
// from (x, y), 2" apart.
void bring_on(GameState& gs, UnitId id, float x, float y) {
    const auto it = std::find_if(gs.reserves.begin(), gs.reserves.end(), [id](const Unit& u) { return u.id == id; });
    ASSERT_NE(it, gs.reserves.end());
    Unit u = *it;
    gs.reserves.erase(it);
    for (std::size_t i = 0; i < u.models.size(); ++i) u.models[i].position = at(x + 2.0f * static_cast<float>(i), y);
    const auto pos = std::upper_bound(gs.units.begin(), gs.units.end(), id,
                                      [](UnitId v, const Unit& x2) { return v < x2.id; });
    gs.units.insert(pos, std::move(u));
}

// Places a unit's models in rows of `per_row` from (x0, y0), `dx` apart, each next row `dy` further (inches).
void line_up(GameState& gs, UnitId unit, float x0, float y0, float dx, std::size_t per_row, float dy) {
    Unit& u = *gs.find_unit(unit);
    for (std::size_t i = 0; i < u.models.size(); ++i) {
        u.models[i].position = at(x0 + dx * static_cast<float>(i % per_row), y0 + dy * static_cast<float>(i / per_row));
    }
}

bool at_move_units_of(const GameState& s, int round, Side side) {
    return s.pending && std::holds_alternative<decision::MoveUnits>(s.pending->kind) && s.flow.battle_round == round &&
           turn_side(s) == side;
}

// Started and played neutrally (everything stationary) to `side`'s Move Units step of battle round `round`.
GameState at_move_units(GameState gs, int round, Side side) {
    start_game(gs);
    play_neutral_until(gs, [&](const GameState& s) { return at_move_units_of(s, round, side); }, 4000);
    EXPECT_TRUE(at_move_units_of(gs, round, side));
    return gs;
}

// The engine's proposal for an ingress move of `unit` (a DeployUnit with its models placed), from the legal actions.
std::optional<action::DeployUnit> ingress_proposal(const GameState& gs, UnitId unit) {
    for (const GameAction& a : legal_actions(gs, decider(gs))) {
        if (const auto* d = std::get_if<action::DeployUnit>(&a); d != nullptr && d->unit == unit && !d->models.empty()) {
            return *d;
        }
    }
    return std::nullopt;
}

std::vector<GameEvent> act(GameState& gs, const GameAction& a, std::vector<int> faces = {}) {
    ScriptedDice dice{std::move(faces)};
    return apply_action(gs, decider(gs), a, dice);
}

// Neutral answers until `done`, collecting the events.
template <typename Done>
std::vector<GameEvent> play_collecting(GameState& gs, Done done, int guard = 4000) {
    std::vector<GameEvent> events;
    for (int i = 0; i < guard && gs.pending && !done(gs); ++i) {
        auto e = apply_action(gs, decider(gs), neutral_action(gs));
        events.insert(events.end(), e.begin(), e.end());
    }
    return events;
}

bool turn_ended(const std::vector<GameEvent>& events, int round, Side side) {
    return std::any_of(events.begin(), events.end(), [&](const GameEvent& e) {
        const auto* t = std::get_if<event::TurnEnded>(&e);
        return t != nullptr && t->round == round && t->side == side;
    });
}

// Side A's fighter arrives by its ingress move in battle round 2 (its Move Units step, the Intercessors stationary).
GameState fighter_a_arrived(GameState gs) {
    gs = at_move_units(std::move(gs), 2, Side::A);
    play_neutral_until(gs, [](const GameState& s) {
        return !s.find_unit(kMarines)->phase_flags.selected_to_move ? false : true;
    });
    const std::optional<action::DeployUnit> d = ingress_proposal(gs, kFighterA);
    EXPECT_TRUE(d.has_value());
    if (d) act(gs, *d);
    EXPECT_TRUE(in_units(gs, kFighterA));
    return gs;
}

// Side A's Move Units step of battle round 1 with Side B's fighter on the battlefield at (10", 12") and the Intercessors'
// sergeant in base contact south of it (the other Intercessors in a row behind): they are engaged solely with it.
GameState engaged_with_aircraft() {
    GameState gs = fixture();
    bring_on(gs, kFighterB, 10.0f, 12.0f);
    line_up(gs, kMarines, 10.0f, 12.0f - mm_to_inches(50.0f + 16.0f), 1.4f, 5, 0.0f);
    gs = at_move_units(std::move(gs), 1, Side::A);
    return gs;
}

}  // namespace

// ---- the fixture and our data ----

TEST(D116_Fixture, AircraftUnitsStartInStrategicReserves) {
    const GameState gs = fixture();
    ASSERT_NE(find_in_reserves(gs, kFighterA), nullptr);
    ASSERT_NE(find_in_reserves(gs, kFighterB), nullptr);
    EXPECT_TRUE(is_aircraft(*find_in_reserves(gs, kFighterA)));
    EXPECT_FALSE(is_aircraft(*gs.find_unit(kMarines)));
    EXPECT_FALSE(is_aircraft(*gs.find_unit(kJets)));
    const Unit& f = *find_in_reserves(gs, kFighterB);
    EXPECT_TRUE(model_is_aircraft(f, f.models.front()));
    EXPECT_EQ(f.models.front().id, kFighterBModel);
}

TEST(D116_Fixture, NoShippedDatasheetIsAircraft) {
    // D-116 part 1: the rules are tested on a stand-in because no datasheet of ours is AIRCRAFT.
    for (const auto& entry : wh40k::test::shipped_unit_files()) {
        if (entry.path().extension() != ".json") continue;
        const Json j = read_json_file(entry.path());
        for (const auto& k : j.at("keywords")) {
            std::string s = k.get<std::string>();
            std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            EXPECT_NE(s, "aircraft") << entry.path();
        }
    }
}

// ---- 23.01 Deployment ----

TEST(R23_01_AircraftDeployment, AnAircraftUnitNotPlacedInReservesIsRefused) {
    Json j = fixture_json();
    Json& fighter = j["sides"]["A"]["units"][0];
    fighter.erase("reserves");
    fighter["formation"] = Json{{"ranks", 1}, {"gap_in", 0}, {"centre_x_in", 8}, {"anchor", "zone_front"}};
    try {
        (void)build(j);
        FAIL() << "an AIRCRAFT unit set up on the battlefield was accepted";
    } catch (const DataError& e) {
        EXPECT_TRUE(has(e.what(), "23.01 (D-116): 'Stand-in Fighter' is an AIRCRAFT unit, which must be placed in "
                                  "strategic reserves"))
            << e.what();
    }
    fighter.erase("formation");
    fighter["reserves"] = false;
    EXPECT_THROW((void)build(j), DataError);
}

TEST(R23_01_AircraftDeployment, AnAircraftUnitCantStartEmbarked) {
    Json j = fixture_json();
    Json& fighter = j["sides"]["A"]["units"][0];
    fighter.erase("reserves");
    fighter["embarked_in"] = 1;
    try {
        (void)build(j);
        FAIL() << "an embarked AIRCRAFT unit was accepted";
    } catch (const DataError& e) {
        // Refused, by 23.01 or by 18.01 (the Intercessors are no TRANSPORT): either way not loaded.
        EXPECT_TRUE(has(e.what(), "23.01") || has(e.what(), "18.01")) << e.what();
    }
}

TEST(R23_01_AircraftDeployment, TheFiftyPercentLimitCountsAircraft) {
    // 20.01 "unless otherwise stated": 23.01 states nothing, so the 150-point fighter counts (own reading).
    Json j = fixture_json();
    j["points_limit"] = 250;
    try {
        (void)build(j);
        FAIL() << "the reserves' 50% was exceeded";
    } catch (const DataError& e) {
        EXPECT_TRUE(has(e.what(), "20.01")) << e.what();
    }
    j["points_limit"] = 300;
    EXPECT_NO_THROW((void)build(j));
}

TEST(R23_01_AircraftDeployment, AnArmyListReportsAnAircraftUnitNotInReserves) {
    ArmyList list;
    list.name = "Aircraft list";
    ArmyUnit fighter;
    fighter.unit_file = "tests/data/units/m114_stand_in_aircraft.json";
    fighter.models = {ArmyModelGroup{"Stand-in Fighter", 1, {}}};
    list.units.push_back(fighter);
    const DatasheetResolver resolve = resolver();
    const std::vector<ArmyProblem> problems = reserves_problems(list, resolve, 1000);
    ASSERT_EQ(problems.size(), 1u);
    EXPECT_EQ(problems.front().unit, std::optional<std::size_t>{0});
    EXPECT_TRUE(has(problems.front().reason, "23.01 (D-116): 'Stand-in Fighter' is an AIRCRAFT unit, which must be "
                                             "placed in strategic reserves"))
        << problems.front().reason;
    list.units.front().reserves = true;
    EXPECT_TRUE(reserves_problems(list, resolve, 1000).empty());
}

// ---- 23.02 Movement ----

TEST(R23_02_AircraftMovement, InReservesItMakesAnIngressMoveOrStays) {
    GameState gs = at_move_units(fixture(), 2, Side::A);
    bool stays = false;
    bool proposal = false;
    bool other = false;
    for (const GameAction& a : legal_actions(gs, Side::A)) {
        if (const auto* m = std::get_if<action::StartMove>(&a); m != nullptr && m->unit == kFighterA) {
            if (m->move_type == MoveType::RemainStationary) stays = true;
            else other = true;
        }
        if (const auto* d = std::get_if<action::DeployUnit>(&a); d != nullptr && d->unit == kFighterA) {
            proposal = proposal || !d->models.empty();
        }
    }
    EXPECT_TRUE(stays);
    EXPECT_TRUE(proposal);
    EXPECT_FALSE(other);
    // The ingress move (20.04): set up wholly within 6" of an edge, more than 8" from the enemy.
    const auto events = act(gs, *ingress_proposal(gs, kFighterA));
    EXPECT_EQ(events_of<event::UnitArrived>(events).size(), 1u);
    EXPECT_TRUE(in_units(gs, kFighterA));
}

TEST(R23_02_AircraftMovement, OnTheBattlefieldItOnlyRemainsStationary) {
    GameState gs = fixture();
    bring_on(gs, kFighterA, 30.0f, 10.0f);
    gs = at_move_units(std::move(gs), 1, Side::A);
    std::vector<MoveType> types;
    for (const GameAction& a : legal_actions(gs, Side::A)) {
        if (const auto* m = std::get_if<action::StartMove>(&a); m != nullptr && m->unit == kFighterA) {
            types.push_back(m->move_type);
        }
    }
    EXPECT_EQ(types, std::vector<MoveType>{MoveType::RemainStationary});
    for (const MoveType t : {MoveType::Normal, MoveType::Advance}) {
        const auto r = rejection(gs, Side::A, action::StartMove{kFighterA, t, std::nullopt});
        EXPECT_TRUE(any_has(r, "23.02: unit 1 is an AIRCRAFT unit: it is only eligible to make an ingress move")) << r.front();
    }
    EXPECT_TRUE(validate_action(gs, Side::A, action::StartMove{kFighterA, MoveType::RemainStationary, std::nullopt}).ok());
}

// M119 (D-121): an AIRCRAFT unit placed back in strategic reserves (23.02) has left the battlefield, removed by a rule.
TEST(D121_TurnHistory, AnAircraftPlacedInReservesHasLeftTheBattlefield) {
    GameState gs = fighter_a_arrived(fixture());
    wh40k::test::with_mission_state(gs);
    play_collecting(gs, [](const GameState& s) { return s.flow.battle_round == 3; });
    // Read at the start of battle round 3: battle turn 4 (round 2, Side B's) is the previous turn.
    ASSERT_EQ(battle_turn(gs), 5);
    const auto left = units_left_battlefield(gs, Side::A, WhichTurn::Previous);
    ASSERT_EQ(left.size(), 1u);
    EXPECT_EQ(*left[0], (LeftBattlefield{kFighterA, Side::A, 4, LeftHow::Removed}));
    EXPECT_TRUE(mission_state(gs)->history.destroyed_units.empty());
}

TEST(R23_02_AircraftMovement, AtTheEndOfTheOpponentsTurnItIsPlacedInReserves) {
    GameState gs = fighter_a_arrived(fixture());
    // The end of its own turn: it stays on the battlefield.
    std::vector<GameEvent> events = play_collecting(gs, [](const GameState& s) {
        return s.flow.battle_round == 2 && turn_side(s) == Side::B;
    });
    EXPECT_TRUE(turn_ended(events, 2, Side::A));
    EXPECT_TRUE(in_units(gs, kFighterA));
    EXPECT_TRUE(events_of<event::AircraftPlacedInReserves>(events).empty());
    // The end of the opponent's turn: placed in strategic reserves, a repositioned unit (20.02).
    events = play_collecting(gs, [](const GameState& s) { return s.flow.battle_round == 3; });
    EXPECT_TRUE(turn_ended(events, 2, Side::B));
    const auto placed = events_of<event::AircraftPlacedInReserves>(events);
    ASSERT_EQ(placed.size(), 1u);
    EXPECT_EQ(placed.front(), (event::AircraftPlacedInReserves{kFighterA, Side::A}));
    EXPECT_FALSE(in_units(gs, kFighterA));
    const Unit* f = find_in_reserves(gs, kFighterA);
    ASSERT_NE(f, nullptr);
    EXPECT_TRUE(f->repositioned);
    EXPECT_EQ(f->turn_flags, UnitTurnFlags{});
    // The event comes just before the turn ends (the last rule of the End of Turn step).
    const auto at_placed = std::find_if(events.begin(), events.end(), [](const GameEvent& e) {
        return std::holds_alternative<event::AircraftPlacedInReserves>(e);
    });
    ASSERT_NE(at_placed + 1, events.end());
    EXPECT_TRUE(std::holds_alternative<event::TurnEnded>(*(at_placed + 1)));
    // It can arrive again in its next Movement phase (20.03: an ingress move).
    play_neutral_until(gs, [](const GameState& s) { return at_move_units_of(s, 3, Side::A); });
    play_neutral_until(gs, [](const GameState& s) { return s.find_unit(kMarines)->phase_flags.selected_to_move; });
    const std::optional<action::DeployUnit> again = ingress_proposal(gs, kFighterA);
    ASSERT_TRUE(again.has_value());
    act(gs, *again);
    EXPECT_TRUE(in_units(gs, kFighterA));
    EXPECT_TRUE(gs.find_unit(kFighterA)->repositioned);
}

TEST(R23_02_AircraftMovement, ItKeepsItsWoundsAndBattleShock) {
    GameState gs = fighter_a_arrived(fixture());
    Unit& f = *gs.find_unit(kFighterA);
    f.models.front().wounds_remaining = 4;
    f.battle_shocked = true;
    play_neutral_until(gs, [](const GameState& s) { return s.flow.battle_round == 3; });
    const Unit* r = find_in_reserves(gs, kFighterA);
    ASSERT_NE(r, nullptr);
    EXPECT_EQ(r->models.front().wounds_remaining, 4);
    EXPECT_TRUE(r->battle_shocked);  // 20.02's example
}

TEST(R23_02_AircraftMovement, NotPlacedInReservesAtTheEndOfTheFinalTurn) {
    Json j = fixture_json();
    j["battle_rounds"] = 2;
    GameState gs = fighter_a_arrived(build(j));
    const std::vector<GameEvent> events = play_collecting(gs, [](const GameState&) { return false; });
    EXPECT_FALSE(gs.pending.has_value());
    ASSERT_TRUE(gs.result.has_value());
    // Own decision: the battle ends with it on the battlefield, not destroyed by app 20.01.02.
    EXPECT_TRUE(events_of<event::AircraftPlacedInReserves>(events).empty());
    ASSERT_TRUE(in_units(gs, kFighterA));
    EXPECT_FALSE(is_destroyed(*gs.find_unit(kFighterA)));
    // Side B's fighter never arrived: destroyed at the end of the final turn (app 20.01.02).
    const auto destroyed = events_of<event::ReservesDestroyed>(events);
    ASSERT_EQ(destroyed.size(), 1u);
    EXPECT_EQ(destroyed.front(), (event::ReservesDestroyed{kFighterB, Side::B, true}));
}

TEST(R20_03_ArrivingFromStrategicReserves, ARepositionedUnitIsNotDestroyedAtTheEndOfBattleRound3) {
    // D-116 part 5: 20.03's exception; app 20.01.02 at the end of the final turn has none.
    GameState gs = fighter_a_arrived(fixture());
    std::vector<GameEvent> events = play_collecting(gs, [](const GameState& s) { return s.flow.battle_round == 4; });
    const auto destroyed = events_of<event::ReservesDestroyed>(events);
    ASSERT_EQ(destroyed.size(), 1u);  // Side B's fighter, which never arrived
    EXPECT_EQ(destroyed.front(), (event::ReservesDestroyed{kFighterB, Side::B, false}));
    ASSERT_NE(find_in_reserves(gs, kFighterA), nullptr);  // stayed in reserves (neutral play), still there
    events = play_collecting(gs, [](const GameState&) { return false; });
    const auto at_end = events_of<event::ReservesDestroyed>(events);
    ASSERT_EQ(at_end.size(), 1u);
    EXPECT_EQ(at_end.front(), (event::ReservesDestroyed{kFighterA, Side::A, true}));
    EXPECT_TRUE(is_destroyed(*gs.find_unit(kFighterA)));
    ASSERT_TRUE(gs.result && gs.result->points);
    EXPECT_EQ(gs.result->points->display[side_index(Side::B)], "150");  // D-076: its points to the opponent
}

TEST(R23_02_AircraftMovement, BattleShockRollsInStrategicReserves) {
    // App 01.02.04: a unit not on the battlefield at or below half-strength makes its battle-shock roll in its Command
    // phase (D-116 part 6). Side A's fighter has 6 of its 12 wounds; Side B's, at full wounds, makes none.
    GameState gs = fixture();
    Unit* f = nullptr;
    for (Unit& u : gs.reserves) {
        if (u.id == kFighterA) f = &u;
    }
    ASSERT_NE(f, nullptr);
    f->models.front().wounds_remaining = 6;
    f->repositioned = true;
    start_game_paced(gs);  // the rolls wait for their roller (D-095), so the battle-shock roll is a decision
    for (int i = 0; i < 20 && gs.pending; ++i) {
        const auto* d = std::get_if<decision::RollDice>(&gs.pending->kind);
        if (d != nullptr && d->roll == RollKind::BattleShock) break;
        apply_action_paced(gs, decider(gs), neutral_action(gs));
    }
    ASSERT_TRUE(gs.pending.has_value());
    const auto* roll = std::get_if<decision::RollDice>(&gs.pending->kind);
    ASSERT_NE(roll, nullptr);
    EXPECT_EQ(roll->unit, kFighterA);
    EXPECT_EQ(gs.pending->side, Side::A);
    ScriptedDice dice{1, 1};
    const auto events = apply_action_paced(gs, Side::A, legal_actions(gs, Side::A).front(), dice);
    const auto rolled = events_of<event::BattleShockRolled>(events);
    ASSERT_EQ(rolled.size(), 1u);
    EXPECT_EQ(rolled.front().unit, kFighterA);
    EXPECT_TRUE(find_in_reserves(gs, kFighterA)->battle_shocked);
    // Side B's fighter (full wounds, in reserves) owes none in Side B's Command phase.
    std::vector<GameEvent> more = play_collecting(gs, [](const GameState& s) { return turn_side(s) == Side::B &&
                                                                                       s.flow.stage == Stage::MoveUnits; });
    for (const auto& b : events_of<event::BattleShockRolled>(more)) EXPECT_NE(b.unit, kFighterB);
}

TEST(R23_02_AircraftMovement, ModelsAreMovedThroughAircraftModels) {
    GameState gs = engaged_with_aircraft();
    ASSERT_TRUE(validate_action(gs, Side::A, action::StartMove{kMarines, MoveType::FallBack, FallBackMode::OrderedRetreat}).ok());
    act(gs, action::StartMove{kMarines, MoveType::FallBack, FallBackMode::OrderedRetreat});
    // The sergeant passes straight through the fighter's 100 mm base, 5.25" north, ending just clear of it.
    const action::ProposeModelMove through{kSergeant, {at(10.0f, 12.0f + mm_to_inches(66.0f) + 0.05f)}};
    EXPECT_TRUE(validate_action(gs, Side::A, through).ok());
    // Not ending on it (03.01 Ending a Move).
    const auto on = rejection(gs, Side::A, action::ProposeModelMove{kSergeant, {at(10.0f, 12.5f)}});
    EXPECT_TRUE(any_has(on, "03.01: model 2 cannot end its move on model 20")) << on.front();
    // The reach area has no blocking circle round it.
    const std::optional<MoveReach> reach = move_reach(gs, kSergeant);
    ASSERT_TRUE(reach.has_value());
    EXPECT_TRUE(std::none_of(reach->blocking.begin(), reach->blocking.end(),
                             [](const ReachCircle& c) { return c.model == kFighterBModel; }));
    // Without the AIRCRAFT keyword the same line is refused (03.01).
    GameState ground = gs;
    for (Unit& u : ground.units) {
        if (u.id == kFighterB) std::erase_if(u.keywords, [](const std::string& k) { return k == "Aircraft"; });
    }
    const auto blocked = rejection(ground, Side::A, through);
    EXPECT_TRUE(any_has(blocked, "03.01: model 2's base cannot be moved through enemy model 20")) << blocked.front();
}

TEST(R23_02_AircraftMovement, EngagedSolelyWithAircraftAUnitCanMakeANormalOrAdvanceMove) {
    const GameState gs = engaged_with_aircraft();
    const Unit& marines = *gs.find_unit(kMarines);
    ASSERT_TRUE(is_engaged(gs, marines));
    EXPECT_TRUE(engaged_solely_with_aircraft(gs, marines));
    std::vector<MoveType> types;
    for (const GameAction& a : legal_actions(gs, Side::A)) {
        if (const auto* m = std::get_if<action::StartMove>(&a); m != nullptr && m->unit == kMarines) {
            types.push_back(m->move_type);
        }
    }
    for (const MoveType t : {MoveType::RemainStationary, MoveType::Normal, MoveType::Advance, MoveType::FallBack}) {
        EXPECT_NE(std::find(types.begin(), types.end(), t), types.end()) << move_type_name(t);
    }
    EXPECT_TRUE(validate_action(gs, Side::A, action::StartMove{kMarines, MoveType::Normal, std::nullopt}).ok());
    // After Moving is unchanged: it must end unengaged (own decision). A move that stays where it is can't end.
    GameState moving = gs;
    act(moving, action::StartMove{kMarines, MoveType::Normal, std::nullopt});
    EXPECT_TRUE(any_has(move_end_problems(moving), "09.05: unit 2 must be unengaged after a Normal move"));
    // Engaged with a non-AIRCRAFT unit too: no normal move (09.05).
    GameState mixed = gs;
    line_up(mixed, kGants, 6.0f, 9.4f - mm_to_inches(16.0f + 12.5f) - 0.5f, 1.2f, 5, -1.2f);
    // the Termagants' front rank 0.5" south of the sergeant's row: engaged with it.
    ASSERT_FALSE(engaged_solely_with_aircraft(mixed, *mixed.find_unit(kMarines)));
    const auto r = rejection(mixed, Side::A, action::StartMove{kMarines, MoveType::Normal, std::nullopt});
    EXPECT_TRUE(any_has(r, "09.05: a Normal move needs the unit to be unengaged")) << r.front();
    // Without the keyword it is an ordinary engagement.
    GameState ground = gs;
    for (Unit& u : ground.units) {
        if (u.id == kFighterB) std::erase_if(u.keywords, [](const std::string& k) { return k == "Aircraft"; });
    }
    EXPECT_FALSE(validate_action(ground, Side::A, action::StartMove{kMarines, MoveType::Normal, std::nullopt}).ok());
}

TEST(R23_02_AircraftMovement, PileInAndConsolidationIgnoreAircraftUnlessTheUnitCanFly) {
    // The Termagants engaged with Side A's fighter alone, the Intercessors 4" from them; the jetbikes engaged with it too.
    GameState gs = fixture();
    bring_on(gs, kFighterA, 22.0f, 15.0f);
    line_up(gs, kGants, 19.0f, 15.0f + mm_to_inches(50.0f + 12.5f) + 0.5f, 1.2f, 5, 1.2f);
    line_up(gs, kMarines, 19.0f, 15.0f + mm_to_inches(50.0f + 12.5f) + 0.5f + 1.2f + 4.0f + mm_to_inches(28.5f), 1.4f, 5, 0.0f);
    line_up(gs, kJets, 22.0f + mm_to_inches(50.0f + 20.0f) + 0.5f, 15.0f, 2.0f, 3, 0.0f);
    gs.flow.stage = Stage::PileIn;  // a Fight-phase step: 12.03's "It is the Fight phase"
    const Unit& gants = *gs.find_unit(kGants);
    const Unit& jets = *gs.find_unit(kJets);
    ASSERT_TRUE(is_engaged(gs, gants));
    ASSERT_TRUE(is_engaged(gs, jets));
    // Termagants (can't FLY): selected as if unengaged, among the non-AIRCRAFT units within 5".
    EXPECT_FALSE(engaged_for_selection(gs, gants));
    EXPECT_EQ(pile_in_target_options(gs, gants), std::vector<UnitId>{kMarines});
    const auto p = pile_in_targets_problem(gs, gants, std::vector<UnitId>{kFighterA});
    ASSERT_TRUE(p.has_value());
    EXPECT_TRUE(has(*p, "23.02: unit 3 can't FLY, so it ignores AIRCRAFT units (unit 1)")) << *p;
    // The jetbikes (FLY): engaged with the fighter, they select it.
    EXPECT_TRUE(engaged_for_selection(gs, jets));
    EXPECT_EQ(pile_in_target_options(gs, jets), std::vector<UnitId>{kFighterA});
    // 12.08: Engaging (the Intercessors within 3"? no: 4" away) ... the Termagants are not within 3" of a non-AIRCRAFT
    // unit and the fixture has no mission: no mode. The jetbikes: Ongoing at the fighter.
    EXPECT_FALSE(consolidation_mode(gs, gants).has_value());
    EXPECT_EQ(consolidation_mode(gs, jets), ConsolidationMode::Ongoing);
    EXPECT_EQ(consolidation_target_options(gs, jets), std::vector<UnitId>{kFighterA});
    // The fighter itself makes neither (23.02).
    EXPECT_FALSE(eligible_to_pile_in(gs, *gs.find_unit(kFighterA)));
    Unit& fighter = *gs.find_unit(kFighterA);
    fighter.phase_flags.eligible_to_fight_this_phase = true;
    EXPECT_FALSE(eligible_to_consolidate(gs, fighter));
}

TEST(R23_02_AircraftMovement, ASurgeTargetIgnoresAircraftUnlessTheUnitCanFly) {
    GameState gs = fixture();
    bring_on(gs, kFighterA, 22.0f, 18.0f);  // the closest enemy unit to the Termagants and the jetbikes
    line_up(gs, kGants, 19.0f, 24.0f, 1.2f, 5, 1.2f);
    line_up(gs, kMarines, 19.0f, 3.0f, 1.4f, 5, 0.0f);
    line_up(gs, kJets, 30.0f, 24.0f, 2.0f, 3, 0.0f);
    EXPECT_EQ(surge_targets(gs, *gs.find_unit(kGants)), std::vector<UnitId>{kMarines});
    EXPECT_EQ(surge_targets(gs, *gs.find_unit(kJets)), std::vector<UnitId>{kFighterA});
    // An AIRCRAFT unit makes no surge move.
    GameState b = fixture();
    bring_on(b, kFighterB, 22.0f, 18.0f);
    const auto problem = surge_move_problem(b, *b.find_unit(kFighterB));
    ASSERT_TRUE(problem.has_value());
    EXPECT_TRUE(has(*problem, "23.02: unit 5 is an AIRCRAFT unit: it is only eligible to make an ingress move, not a "
                              "surge move"))
        << *problem;
}

TEST(R23_02_AircraftMovement, NoScoutsForAnAircraftUnit) {
    // Own decision (D-116 part 4): an AIRCRAFT unit with Scouts sets up neither by a scout move nor from reserves.
    GameState gs = fixture();
    Unit* f = nullptr;
    for (Unit& u : gs.reserves) {
        if (u.id == kFighterA) f = &u;
    }
    ASSERT_NE(f, nullptr);
    f->abilities.push_back(make_ability_text("Scouts 6\"", ""));
    EXPECT_TRUE(scout_move_mm(*f).has_value());
    EXPECT_FALSE(can_set_up_from_reserves(gs, *f));
    std::erase_if(f->keywords, [](const std::string& k) { return k == "Aircraft"; });
    EXPECT_TRUE(can_set_up_from_reserves(gs, *f));
}

// ---- 23.04 Charging and Fighting ----

TEST(R23_04_AircraftChargingAndFighting, AnAircraftUnitCantDeclareACharge) {
    GameState gs = fixture();
    bring_on(gs, kFighterA, 22.0f, 18.0f);
    const auto p = declare_charge_problem(gs, *gs.find_unit(kFighterA));
    ASSERT_TRUE(p.has_value());
    EXPECT_EQ(*p, "23.04: unit 1 is an AIRCRAFT unit and is not eligible to declare a charge");
}

TEST(R23_04_AircraftChargingAndFighting, OnlyFlyingUnitsSelectAircraftAsChargeTargets) {
    GameState gs = fixture();
    bring_on(gs, kFighterA, 22.0f, 14.0f);
    line_up(gs, kGants, 19.0f, 20.0f, 1.2f, 5, 1.2f);
    line_up(gs, kJets, 30.0f, 20.0f, 2.0f, 3, 0.0f);
    line_up(gs, kMarines, 19.0f, 3.0f, 1.4f, 5, 0.0f);
    EXPECT_TRUE(eligible_charge_targets(gs, *gs.find_unit(kGants), 12).empty());
    EXPECT_EQ(eligible_charge_targets(gs, *gs.find_unit(kJets), 12), std::vector<UnitId>{kFighterA});
    // 11.02's eligibility still counts it (own decision, the literal reading): within 12" of an enemy unit.
    EXPECT_FALSE(declare_charge_problem(gs, *gs.find_unit(kGants)).has_value());
}

TEST(R23_04_AircraftChargingAndFighting, AChargeAtAnAircraftUnitByAUnitThatCantFlyIsRefused) {
    // Side B's turn: the Termagants declare a charge at Side A's fighter, 5" away, and roll 10.
    GameState gs = fixture();
    bring_on(gs, kFighterA, 22.0f, 14.0f);
    line_up(gs, kGants, 19.0f, 14.0f + mm_to_inches(50.0f + 12.5f) + 5.0f, 1.2f, 5, 1.2f);
    line_up(gs, kJets, 34.0f, 26.0f, 2.0f, 3, 0.0f);
    line_up(gs, kMarines, 19.0f, 3.0f, 1.4f, 5, 0.0f);
    start_game(gs);
    play_neutral_until(gs, [](const GameState& s) {
        return s.pending && std::holds_alternative<decision::Charge>(s.pending->kind) && turn_side(s) == Side::B;
    });
    ASSERT_TRUE(gs.pending && std::holds_alternative<decision::Charge>(gs.pending->kind));
    if (!in_units(gs, kFighterA)) GTEST_SKIP() << "the fighter was placed in reserves";  // not before B's turn ends
    // Declared (11.02 counts the fighter within 12"); the charge roll, 10, is made inline: no target (the fighter can't
    // be one), so the charge fails at once and the step goes on.
    const auto events = act(gs, action::DeclareCharge{kGants}, {5, 5});
    const auto rolled = events_of<event::ChargeRolled>(events);
    ASSERT_EQ(rolled.size(), 1u);
    EXPECT_TRUE(rolled.front().eligible_targets.empty());
    EXPECT_TRUE(gs.pending && std::holds_alternative<decision::Charge>(gs.pending->kind));
    // A charge target selection naming it would be refused (23.04).
    EXPECT_FALSE(eligible_charge_targets(gs, *gs.find_unit(kGants), 10).size() > 0);
}

TEST(R23_04_AircraftChargingAndFighting, MeleeAttacksBetweenAircraftAndFlyingUnitsOnly) {
    // Side A's fighter engaged with the Termagants (south) and the jetbikes (east).
    GameState gs = fixture();
    bring_on(gs, kFighterA, 22.0f, 15.0f);
    line_up(gs, kGants, 19.0f, 15.0f + mm_to_inches(50.0f + 12.5f) + 0.5f, 1.2f, 5, 1.2f);
    line_up(gs, kJets, 22.0f + mm_to_inches(50.0f + 20.0f) + 0.5f, 15.0f, 2.0f, 3, 0.0f);
    line_up(gs, kMarines, 19.0f, 3.0f, 1.4f, 5, 0.0f);
    const Unit& fighter = *gs.find_unit(kFighterA);
    const Unit& gants = *gs.find_unit(kGants);
    const Unit& jets = *gs.find_unit(kJets);
    // The fighter attacks only the jetbikes (FLYING).
    for (const MeleeDeclaration& d : melee_options(gs, fighter)) {
        ASSERT_EQ(d.targets.size(), 1u);
        EXPECT_EQ(d.targets.front().unit, kJets);
    }
    EXPECT_FALSE(melee_options(gs, fighter).empty());
    // The Termagants can't attack it (no FLYING model); the jetbikes can.
    EXPECT_FALSE(can_make_melee_attacks(gs, gants));
    EXPECT_TRUE(melee_options(gs, gants).empty());
    EXPECT_TRUE(can_make_melee_attacks(gs, jets));
    // A declaration at it is refused, rule-cited.
    MeleeDeclaration gant{gants.models.front().id, 1, 0, {MeleeTarget{kFighterA, 1}}};
    const auto gp = melee_problems(gs, gants, std::vector<MeleeDeclaration>{gant});
    EXPECT_TRUE(any_has(gp, "23.04: only FLYING models can make melee attacks that target AIRCRAFT units")) << gp.front();
    MeleeDeclaration at_gants{kFighterAModel, 1, 0, {MeleeTarget{kGants, 3}}};
    const auto fp = melee_problems(gs, fighter, std::vector<MeleeDeclaration>{at_gants});
    EXPECT_TRUE(any_has(fp, "23.04: unit 1 is an AIRCRAFT unit, which can only make melee attacks that target FLYING "
                            "units"))
        << fp.front();
    // 12.04: still eligible to fight (engaged).
    EXPECT_TRUE(eligible_to_fight(gs, gants));
}

TEST(R23_04_AircraftChargingAndFighting, AUnitWithNoMeleeTargetFightsWithoutAttacks) {
    // Side A's turn, Fight phase: the Termagants engaged with Side A's fighter alone are selected to fight and make no
    // attacks; the game goes on.
    GameState gs = fixture();
    bring_on(gs, kFighterA, 22.0f, 15.0f);
    line_up(gs, kGants, 19.0f, 15.0f + mm_to_inches(50.0f + 12.5f) + 0.5f, 1.2f, 5, 1.2f);
    line_up(gs, kJets, 34.0f, 27.0f, 2.0f, 3, 0.0f);
    line_up(gs, kMarines, 19.0f, 3.0f, 1.4f, 5, 0.0f);
    start_game(gs);
    std::vector<GameEvent> events = play_collecting(gs, [](const GameState& s) {
        return s.flow.stage == Stage::EndOfFightPhase || (s.flow.battle_round == 1 && turn_side(s) == Side::B);
    });
    bool gants_fought = false;
    for (const auto& d : events_of<event::MeleeAttacksDeclared>(events)) {
        if (d.unit == kGants) {
            gants_fought = true;
            EXPECT_TRUE(d.selections.empty());
        }
    }
    EXPECT_TRUE(gants_fought);
}

// ---- serialization ----

TEST(D116_Serialization, RepositionedRoundTripsAndIsOmittedWhenFalse) {
    GameState gs = fixture();
    EXPECT_EQ(Json(gs).dump().find("repositioned"), std::string::npos);
    gs.reserves.front().repositioned = true;
    const Json j = gs;
    EXPECT_NE(j.dump().find("\"repositioned\":true"), std::string::npos);
    EXPECT_EQ(j.get<GameState>(), gs);
    Json bad = j;
    bad["reserves"][0]["repositioned"] = 1;
    EXPECT_THROW((void)bad.get<GameState>(), DataError);
}

TEST(D116_Serialization, TheNewEventsRoundTrip) {
    const std::vector<GameEvent> events{event::AircraftPlacedInReserves{kFighterA, Side::A},
                                        event::ReservesDestroyed{kFighterB, Side::B, true},
                                        event::ReservesDestroyed{kFighterB, Side::B, false}};
    for (const GameEvent& e : events) {
        const Json j = e;
        EXPECT_EQ(j.get<GameEvent>(), e) << j.dump();
    }
    EXPECT_EQ(Json(GameEvent{event::ReservesDestroyed{kFighterB, Side::B}}).dump().find("final_turn"), std::string::npos);
    EXPECT_EQ(event_rule(GameEvent{event::AircraftPlacedInReserves{}}), "23.02");
    EXPECT_EQ(event_name(GameEvent{event::AircraftPlacedInReserves{}}), "AircraftPlacedInReserves");
}

// ---- the replay ----

namespace {

GameState m114_initial() {
    GameState gs = fixture();
    gs.dice.seed = 114;
    return gs;
}

// Battle round 1 neutral (everything stationary; no unit arrives in battle round 1, 20.03). Battle round 2: Side A's
// fighter makes its ingress move (the engine's proposal) and shoots its autocannon at the first target it can see; Side
// B's fighter
// makes its ingress move; at the end of Side B's turn Side A's fighter is placed back in strategic reserves (23.02).
// Every other answer neutral; it stops at Side A's Move Units step of battle round 3.
Match m114_match(GameState initial) {
    Match match(std::move(initial), RollMode::Paced);
    for (int guard = 0; guard < 6000; ++guard) {
        const GameState& gs = match.state();
        if (!gs.pending || at_move_units_of(gs, 3, Side::A)) break;
        GameAction a = neutral_action(gs);
        if (window_pending(gs)) {
            a = action::DeclineStratagems{};
        } else if (const auto* d = std::get_if<decision::RollDice>(&gs.pending->kind)) {
            a = action::RollDice{d->roll, d->unit};
        } else if (std::holds_alternative<decision::MoveUnits>(gs.pending->kind) && gs.flow.battle_round == 2) {
            const UnitId fighter = turn_side(gs) == Side::A ? kFighterA : kFighterB;
            const UnitId other = turn_side(gs) == Side::A ? kMarines : kGants;
            const Unit* o = gs.find_unit(other);
            if (o != nullptr && o->phase_flags.selected_to_move && find_in_reserves(gs, fighter) != nullptr) {
                if (const std::optional<action::DeployUnit> d = ingress_proposal(gs, fighter)) a = *d;
            }
        } else if (std::holds_alternative<decision::Shoot>(gs.pending->kind) && turn_side(gs) == Side::A &&
                   gs.find_unit(kFighterA) != nullptr && !gs.find_unit(kFighterA)->phase_flags.selected_to_shoot) {
            // Its autocannon at the first target it can see (the Intercessors in front of it hide the Termagants).
            action::Shoot shoot{kFighterA, ShootingType::Normal, {}};
            for (const ShotDeclaration& s : shot_options(gs, *gs.find_unit(kFighterA), ShootingType::Normal)) {
                if (shoot.shots.empty()) shoot.shots.push_back(s);
            }
            if (!shoot.shots.empty()) a = shoot;
        }
        const ValidationResult v = match.submit(gs.pending->side, a);
        if (!v.ok()) {
            ADD_FAILURE() << v.reasons.front();
            break;
        }
    }
    return match;
}

std::filesystem::path m114_path() { return repo_root() / "tests/replays/m114_aircraft.json"; }

}  // namespace

TEST(D116_Replay, TheM114ReplayArrivesShootsAndReturnsToReserves) {
    const Replay saved = load_replay(m114_path());
    EXPECT_EQ(saved.format, kReplayFormatLastCoreStratagems);  // no format bump (D-116 part 9)
    const ReplayResult r = run_replay(saved, repo_root());
    ASSERT_TRUE(r.ok()) << *r.failed_step << ": " << r.reasons.front();
    EXPECT_EQ(replay_expectation(r.final_state), saved.expect);
    EXPECT_EQ(events_of<event::UnitArrived>(r.events).size(), 2u);
    const auto placed = events_of<event::AircraftPlacedInReserves>(r.events);
    ASSERT_EQ(placed.size(), 1u);
    EXPECT_EQ(placed.front().unit, kFighterA);
    bool shot = false;
    for (const auto& s : events_of<event::ShootingStarted>(r.events)) shot = shot || s.unit == kFighterA;
    EXPECT_TRUE(shot);
    ASSERT_NE(find_in_reserves(r.final_state, kFighterA), nullptr);
    EXPECT_TRUE(find_in_reserves(r.final_state, kFighterA)->repositioned);
    EXPECT_TRUE(in_units(r.final_state, kFighterB));  // Side B's, on the battlefield until the end of Side A's turn
    // It is what the answers above play now.
    const Match match = m114_match(m114_initial());
    EXPECT_EQ(match.steps(), saved.steps);
}

// Writes tests/replays/m114_aircraft.json. Run on purpose only:
//   wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D116_Replay.DISABLED_RegenerateM114Replay
TEST(D116_Replay, DISABLED_RegenerateM114Replay) {
    const Match match = m114_match(m114_initial());
    const Replay replay = match.to_replay(
        "M114 (D-116): the fixture m114_aircraft_44x30.json, seed 114. Both stand-in fighters start in strategic reserves "
        "(23.01). In battle round 2 Side A's fighter makes its ingress move and shoots its autocannon at the stand-in "
        "jetbikes (its Intercessors hide the Termagants), Side B's fighter makes its ingress move, and at the end of Side "
        "B's turn Side A's fighter is placed "
        "back in strategic reserves (23.02). Every other answer neutral; it stops at Side A's Move Units step of battle "
        "round 3.");
    const ReplayResult r = run_replay(replay, repo_root());
    ASSERT_TRUE(r.ok()) << *r.failed_step << ": " << r.reasons.front();
    ASSERT_EQ(events_of<event::AircraftPlacedInReserves>(r.events).size(), 1u);
    save_replay(replay, m114_path());
}
