// M110 (D-112): 20 Strategic Reserves (20.01 placing units with the army and the 50% limit, 20.03 arriving from battle
// round 2 and the end of battle round 3, 20.04 the ingress move), 24.09 Deep Strike, 15.07 Rapid Ingress, 24.31 Scouts'
// strategic reserves option, 24.16 [HEAVY]'s "set up on the battlefield this turn", and D-007 with reserves. The
// fixture (tests/data/scenarios/m110_reserves_44x30.json): 44"x30", 6" zones; Side A's Intercessors (unit 1) on the
// battlefield, Intercessors (2) and Chaos Terminators (3, Deep Strike) in reserves; Side B's Termagants (4) on the
// battlefield and Termagants (5) in reserves.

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
#include "core/engine/engine.hpp"
#include "core/engine/replay.hpp"
#include "core/model/keywords.hpp"
#include "core/rules/core_abilities.hpp"
#include "core/rules/shooting.hpp"
#include "core/serialization/engine_json.hpp"
#include "core/serialization/json.hpp"
#include "core/state/deployment.hpp"
#include "core/state/mission_queries.hpp"
#include "core/state/points_destroyed.hpp"
#include "core/state/pre_battle.hpp"
#include "core/state/queries.hpp"
#include "core/state/reserves.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using wh40k::test::at;
using wh40k::test::contains;
using wh40k::test::decider;
using wh40k::test::events_of;
using wh40k::test::expect_valid;
using wh40k::test::in;
using wh40k::test::neutral_action;
using wh40k::test::play_neutral_until;
using wh40k::test::rejection;
using wh40k::test::repo_root;
using wh40k::test::starts_with;
using Json = nlohmann::json;

namespace {

constexpr const char* kFixture = "tests/data/scenarios/m110_reserves_44x30.json";
constexpr UnitId kMarines{1};
constexpr UnitId kReserveMarines{2};
constexpr UnitId kTerminators{3};
constexpr UnitId kGants{4};
constexpr UnitId kReserveGants{5};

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

// The fixture with a Genestealers unit (Scouts 8") added to Side B, in reserves or not (unit 6).
Json with_genestealers(bool reserves) {
    Json j = fixture_json();
    Json g{{"unit_file", "data/units/tyranids/genestealers.json"},
           {"points", 75},
           {"models", {{{"type", "Genestealer"}, {"count", 5}, {"weapons", {"Genestealers claws and talons"}}}}}};
    if (reserves) {
        g["reserves"] = true;
    } else {
        g["formation"] = {{"ranks", 1}, {"gap_in", 0}, {"centre_x_in", 34}, {"anchor", "zone_front"}};
    }
    j["sides"]["B"]["units"].push_back(g);
    return j;
}
constexpr UnitId kGenestealers{6};

// Every model of `id` (in strategic reserves) at the given points (inches), in model order.
action::DeployUnit place_at(const GameState& gs, UnitId id, const std::vector<std::pair<float, float>>& points) {
    const Unit* u = find_in_reserves(gs, id);
    EXPECT_NE(u, nullptr);
    action::DeployUnit a{id, {}};
    if (u == nullptr) return a;
    for (std::size_t i = 0; i < u->models.size() && i < points.size(); ++i) {
        a.models.push_back(ModelPlacement{u->models[i].id, at(points[i].first, points[i].second), 0.0f});
    }
    return a;
}

// The models of `id` in a line from (x0, y0), each (dx, dy) inches after the last.
action::DeployUnit line(const GameState& gs, UnitId id, float x0, float y0, float dx, float dy) {
    std::vector<std::pair<float, float>> points;
    for (int i = 0; i < 10; ++i) points.emplace_back(x0 + dx * static_cast<float>(i), y0 + dy * static_cast<float>(i));
    return place_at(gs, id, points);
}

bool move_units_of(const GameState& gs, int round, Side side) {
    return gs.flow.battle_round == round && gs.flow.stage == Stage::MoveUnits && gs.pending && gs.pending->side == side &&
           std::holds_alternative<decision::MoveUnits>(gs.pending->kind);
}

// Neutral answers (neutral_action: units on the battlefield remain stationary, units in reserves stay there, rolls are
// made, every window is declined), paced (D-095, D-096: inline play declines the windows itself), until `done(gs)`.
template <typename Done>
void paced_neutral_until(GameState& gs, Done done, int guard = 4000) {
    for (int i = 0; i < guard && gs.pending && !done(gs); ++i) (void)apply_action_paced(gs, decider(gs), neutral_action(gs));
}

// The fixture, started and played with neutral answers to `side`'s Move Units decision in battle round `round`.
GameState at_move_units(int round, Side side, GameState gs = fixture()) {
    (void)start_game(gs);
    paced_neutral_until(gs, [&](const GameState& s) { return move_units_of(s, round, side); });
    EXPECT_TRUE(move_units_of(gs, round, side));
    return gs;
}

// Every battlefield unit of the deciding side remains stationary (09.04): only the units in reserves are left.
void battlefield_units_stay(GameState& gs) {
    const Side side = decider(gs);
    for (const Unit& u : std::vector<Unit>(gs.units)) {
        if (u.side == side && !is_destroyed(u) && !u.phase_flags.selected_to_move) {
            (void)apply_action(gs, side, action::StartMove{u.id, MoveType::RemainStationary, std::nullopt});
        }
    }
}

template <typename T>
bool offered(const std::vector<GameAction>& legal, const T& a) {
    return std::any_of(legal.begin(), legal.end(), [&](const GameAction& x) {
        const auto* t = std::get_if<T>(&x);
        return t != nullptr && *t == a;
    });
}

bool has_reason(const std::vector<std::string>& reasons, const std::string& prefix) {
    return std::any_of(reasons.begin(), reasons.end(), [&](const std::string& r) { return starts_with(r, prefix); });
}

bool in_units(const GameState& gs, UnitId id) { return gs.find_unit(id) != nullptr; }

// The end-of-Movement-phase window of Side B in battle round `round` (Side A's turn), neutral play up to it.
GameState at_rapid_ingress_window(int round, GameState gs = fixture()) {
    (void)start_game(gs);
    const auto window = [&](const GameState& s) {
        return s.flow.battle_round == round && s.flow.stage == Stage::EndOfMovementPhase && window_pending(s) &&
               s.pending->side == Side::B;
    };
    paced_neutral_until(gs, window);
    return gs;
}

}  // namespace

// ==== 20.01 Placing Units in Strategic Reserves ====

TEST(R20_01_PlacingUnitsInStrategicReserves, AUnitInReservesIsNotOnTheBattlefield) {
    const GameState gs = fixture();
    ASSERT_EQ(gs.reserves.size(), 3u);
    EXPECT_EQ(gs.reserves[0].id, kReserveMarines);
    EXPECT_EQ(gs.reserves[1].id, kTerminators);
    EXPECT_EQ(gs.reserves[2].id, kReserveGants);
    // App 01.02.04: not on the battlefield, so not in `units` and seen by no query.
    EXPECT_FALSE(in_units(gs, kReserveMarines));
    EXPECT_FALSE(in_units(gs, kTerminators));
    EXPECT_TRUE(in_units(gs, kMarines));
    EXPECT_TRUE(in_units(gs, kGants));
    EXPECT_NE(find_in_reserves(gs, kTerminators), nullptr);
    EXPECT_EQ(find_in_reserves(gs, kMarines), nullptr);
    EXPECT_EQ(reserves_points(gs, Side::A), 275);
    EXPECT_EQ(reserves_points(gs, Side::B), 55);
    // Their ids and model ids follow the scenario's order, as any unit's.
    EXPECT_EQ(gs.units[0].id, kMarines);
    EXPECT_EQ(gs.units[1].id, kGants);
}

TEST(R20_01_PlacingUnitsInStrategicReserves, TheCombinedPointsAreAtMostHalfThePointsLimit) {
    Json j = fixture_json();
    j["points_limit"] = 550;  // Side A's 275 points are exactly 50%
    EXPECT_EQ(load_problem(j), "");
    j["points_limit"] = 549;
    const std::string p = load_problem(j);
    EXPECT_NE(p.find("20.01 (D-112): its units in strategic reserves cost 275 points, more than 50% of the points limit "
                     "of 549"),
              std::string::npos)
        << p;
}

TEST(R20_01_PlacingUnitsInStrategicReserves, ReservesNeedAPointsLimitAndTheirPoints) {
    Json j = fixture_json();
    j.erase("points_limit");
    EXPECT_NE(load_problem(j).find("the scenario needs \"points_limit\""), std::string::npos) << load_problem(j);
    Json k = fixture_json();
    k["result"] = "d007_draw";
    k.erase("result");
    k["sides"]["A"]["units"][1].erase("points");
    for (Json& u : k["sides"]["A"]["units"]) u.erase("points");
    for (Json& u : k["sides"]["B"]["units"]) u.erase("points");
    EXPECT_NE(load_problem(k).find("20.01 (D-112): a unit in strategic reserves needs its points"), std::string::npos)
        << load_problem(k);
    Json bad = fixture_json();
    bad["points_limit"] = 0;
    EXPECT_NE(load_problem(bad).find("points_limit must be a positive integer"), std::string::npos);
}

TEST(R20_01_PlacingUnitsInStrategicReserves, AUnitInReservesTakesNoFormationAndAnAttachedEntryNoFlag) {
    Json j = fixture_json();
    j["sides"]["A"]["units"][1]["formation"] = {{"ranks", 1}, {"gap_in", 0}, {"centre_x_in", 10}, {"anchor", "zone_front"}};
    EXPECT_NE(load_problem(j).find("a unit in strategic reserves is not set up during deployment: give it no formation"),
              std::string::npos)
        << load_problem(j);
    Json k = fixture_json();
    k["sides"]["A"]["units"][1]["reserves"] = "yes";
    EXPECT_NE(load_problem(k).find("reserves must be true or false"), std::string::npos);
    // D-109: an attached unit goes with its bodyguard's flag.
    Json l = fixture_json();
    l["sides"]["A"]["units"] = Json::array(
        {Json{{"unit_file", "data/units/chaos_chaos_space_marines/legionaries.json"},
              {"points", 90},
              {"models", {{{"type", "Aspiring Champion"}, {"count", 1}, {"weapons", {"Bolt pistol", "Astartes chainsword", "Close combat weapon"}}},
                          {{"type", "Legionary w/ chainsword"}, {"count", 4}, {"weapons", {"Bolt pistol", "Astartes chainsword", "Close combat weapon"}}}}},
              {"formation", {{"ranks", 1}, {"gap_in", 0}, {"centre_x_in", 22}, {"anchor", "zone_front"}}}},
         Json{{"unit_file", "data/units/chaos_chaos_space_marines/chaos_lord.json"},
              {"points", 75},
              {"attached_to", 0},
              {"reserves", true},
              {"models", {{{"type", "Chaos Lord"}, {"count", 1}, {"weapons", {"Plasma pistol", "Astartes chainblade"}}}}}}});
    EXPECT_NE(load_problem(l).find("an attached unit goes into strategic reserves with its bodyguard unit"),
              std::string::npos)
        << load_problem(l);
    // The bodyguard's flag takes the whole attached unit.
    l["sides"]["A"]["units"][1].erase("reserves");
    l["sides"]["A"]["units"][0].erase("formation");
    l["sides"]["A"]["units"][0]["reserves"] = true;
    const GameState gs = build(l);
    ASSERT_EQ(gs.reserves.front().attached.size(), 1u);
    EXPECT_EQ(reserves_points(gs, Side::A), 165);
}

TEST(R20_01_PlacingUnitsInStrategicReserves, HandDeploymentSetsUpOnlyTheOtherUnits) {
    Json j = fixture_json();
    j["deployment"] = "alternating";
    for (const char* s : {"A", "B"}) {
        for (Json& u : j["sides"][s]["units"]) u.erase("formation");
    }
    GameState gs = build(j);
    EXPECT_EQ(gs.reserves.size(), 3u);
    ASSERT_EQ(gs.undeployed.size(), 2u);
    EXPECT_EQ(gs.undeployed[0].id, kMarines);
    EXPECT_EQ(gs.undeployed[1].id, kGants);
    (void)start_game(gs);
    while (gs.flow.stage == Stage::Deploy) {
        // D-081: only the units waiting to be set up are offered; never a unit in reserves.
        for (const GameAction& a : legal_actions(gs, decider(gs))) {
            if (const auto* d = std::get_if<action::DeployUnit>(&a)) EXPECT_EQ(find_in_reserves(gs, d->unit), nullptr);
        }
        EXPECT_TRUE(has_reason(rejection(gs, decider(gs), action::DeployUnit{kTerminators, {}}), "20.01:") ||
                    decider(gs) == Side::B);
        (void)apply_action(gs, decider(gs), legal_actions(gs, decider(gs)).front());
    }
    EXPECT_EQ(gs.flow.battle_round, 1);
    EXPECT_EQ(gs.reserves.size(), 3u);
    EXPECT_TRUE(in_units(gs, kMarines));
    EXPECT_TRUE(in_units(gs, kGants));
}

TEST(R20_01_PlacingUnitsInStrategicReserves, AnArmyListPlacesUnitsInReservesWithinTheLimit) {
    const std::vector<Faction> factions = load_factions(repo_root());
    const DatasheetResolver resolve = caching_datasheet_resolver(repo_root());
    ArmyList csm = load_army(repo_root() / "data/armies/chaos_space_marines_incursion.json");
    const ArmyList tyr = load_army(repo_root() / "data/armies/tyranids_incursion.json");
    const Faction& f = *find_faction(factions, csm.faction);
    // JSON: omitted when false, so the stock list's text is unchanged.
    EXPECT_EQ(army_file_text(csm).find("reserves"), std::string::npos);
    const Json before = custom_battle_scenario(csm, tyr, Side::A, factions, resolve);
    EXPECT_FALSE(before.contains("points_limit"));
    csm.units[2].reserves = true;  // the Chaos Terminator Squad
    EXPECT_NE(army_file_text(csm).find("\"reserves\": true"), std::string::npos);
    EXPECT_EQ(Json::parse(army_file_text(csm)).get<ArmyList>(), csm);
    EXPECT_TRUE(reserves_problems(csm, resolve).empty());
    EXPECT_TRUE(army_problems(csm, f, resolve).empty());
    EXPECT_GT(wh40k::core::reserves_points(csm, resolve), 0);
    const Json scenario = custom_battle_scenario(csm, tyr, Side::A, factions, resolve);
    EXPECT_EQ(scenario.at("points_limit").get<int>(), kIncursionPointsLimit);
    const Json& unit = scenario.at("sides").at("A").at("units").at(2);
    EXPECT_TRUE(unit.at("reserves").get<bool>());
    EXPECT_FALSE(unit.contains("formation"));
    const GameState gs = build(scenario);
    ASSERT_EQ(gs.reserves.size(), 1u);
    EXPECT_EQ(gs.reserves.front().name, "Chaos Terminator Squad");
    // Every unit over the limit: 20.01's 50% (and the leader's flag on its own is refused).
    ArmyList all = csm;
    for (ArmyUnit& u : all.units) u.reserves = true;
    const std::vector<ArmyProblem> problems = reserves_problems(all, resolve);
    ASSERT_FALSE(problems.empty());
    EXPECT_TRUE(starts_with(problems.back().reason, "20.01 (D-112): the units in strategic reserves cost"));
}

// ==== 20.03 Arriving From Strategic Reserves ====

TEST(R20_03_ArrivingFromStrategicReserves, NotInTheFirstBattleRound) {
    GameState gs = at_move_units(1, Side::A);
    const std::vector<GameAction> legal = legal_actions(gs, Side::A);
    for (const GameAction& a : legal) {
        if (const auto* m = std::get_if<action::StartMove>(&a)) EXPECT_EQ(m->unit, kMarines);
        EXPECT_FALSE(std::holds_alternative<action::DeployUnit>(a));
    }
    const auto r = rejection(gs, Side::A, action::StartMove{kReserveMarines, MoveType::RemainStationary, std::nullopt});
    EXPECT_TRUE(has_reason(r, "20.03: unit 2 is in strategic reserves"));
    const auto p = propose_set_up(gs, kReserveMarines);
    ASSERT_TRUE(p);
    EXPECT_TRUE(has_reason(rejection(gs, Side::A, *p), "20.03: units can make an ingress move only from the second"));
    // The step doesn't wait for them in battle round 1: once unit 1 is selected, the phase moves on.
    battlefield_units_stay(gs);
    EXPECT_NE(gs.flow.stage, Stage::MoveUnits);
    EXPECT_EQ(gs.reserves.size(), 3u);
}

TEST(R20_03_ArrivingFromStrategicReserves, FromBattleRound2TheMoveUnitsStepWaitsForEachUnitInReserves) {
    GameState gs = at_move_units(2, Side::A);
    const std::vector<GameAction> legal = legal_actions(gs, Side::A);
    EXPECT_TRUE(offered(legal, action::StartMove{kReserveMarines, MoveType::RemainStationary, std::nullopt}));
    EXPECT_TRUE(offered(legal, action::DeployUnit{kReserveMarines, {}}));
    EXPECT_TRUE(offered(legal, action::DeployUnit{kTerminators, {}}));
    const auto p = propose_set_up(gs, kReserveMarines);
    ASSERT_TRUE(p);
    EXPECT_TRUE(offered(legal, *p));
    EXPECT_TRUE(set_up_problems(gs, Side::A, *p).empty());
    // Not Side B's unit, and not a move type other than Remain Stationary (20.04).
    EXPECT_FALSE(offered(legal, action::DeployUnit{kReserveGants, {}}));
    EXPECT_TRUE(has_reason(rejection(gs, Side::A, action::StartMove{kReserveMarines, MoveType::Normal, std::nullopt}),
                           "20.04: unit 2 is in strategic reserves: it can make an ingress move"));
    battlefield_units_stay(gs);
    ASSERT_TRUE(move_units_of(gs, 2, Side::A)) << "the step waits for the units in reserves (09.02.01)";
}

TEST(R20_03_ArrivingFromStrategicReserves, RemainingStationaryKeepsAUnitInReserves) {
    GameState gs = at_move_units(2, Side::A);
    battlefield_units_stay(gs);
    const auto events = apply_action(gs, Side::A, action::StartMove{kReserveMarines, MoveType::RemainStationary, std::nullopt});
    const auto stays = events_of<event::UnitRemainedStationary>(events);
    ASSERT_EQ(stays.size(), 1u);
    EXPECT_TRUE(stays.front().in_reserves);
    EXPECT_NE(find_in_reserves(gs, kReserveMarines), nullptr);
    EXPECT_TRUE(find_in_reserves(gs, kReserveMarines)->phase_flags.selected_to_move);
    EXPECT_TRUE(has_reason(rejection(gs, Side::A, action::StartMove{kReserveMarines, MoveType::RemainStationary, std::nullopt}),
                           "09.02: unit 2 has already been selected"));
    (void)apply_action(gs, Side::A, action::StartMove{kTerminators, MoveType::RemainStationary, std::nullopt});
    EXPECT_NE(gs.flow.stage, Stage::MoveUnits);  // every unit is selected: the step ends
    EXPECT_EQ(gs.reserves.size(), 3u);
}

TEST(R20_03_ArrivingFromStrategicReserves, UnitsNotArrivedAreDestroyedAtTheEndOfBattleRound3) {
    Json j = fixture_json();
    j["result"] = "points_destroyed";
    GameState gs = build(j);
    (void)start_game(gs);
    std::vector<GameEvent> events;
    for (int i = 0; i < 4000 && gs.pending && gs.flow.battle_round <= 3; ++i) {
        auto e = apply_action(gs, decider(gs), neutral_action(gs));
        events.insert(events.end(), e.begin(), e.end());
    }
    EXPECT_TRUE(gs.reserves.empty());
    const auto destroyed = events_of<event::ReservesDestroyed>(events);
    ASSERT_EQ(destroyed.size(), 3u);
    EXPECT_EQ(destroyed[0].unit, kReserveMarines);
    EXPECT_EQ(destroyed[2].unit, kReserveGants);
    // In `units` with no models: destroyed (Rules Appendix), its points scored by the opponent (D-076).
    ASSERT_TRUE(in_units(gs, kTerminators));
    EXPECT_TRUE(is_destroyed(*gs.find_unit(kTerminators)));
    const PointsTally t = points_destroyed(gs);
    EXPECT_EQ(t.display[side_index(Side::B)], "275");
    EXPECT_EQ(t.display[side_index(Side::A)], "55");
    // Not before the end of battle round 3: the round's other events come first.
    const auto ended = std::find_if(events.begin(), events.end(), [](const GameEvent& e) {
        const auto* r = std::get_if<event::BattleRoundEnded>(&e);
        return r != nullptr && r->round == 3;
    });
    const auto first = std::find_if(events.begin(), events.end(),
                                    [](const GameEvent& e) { return std::holds_alternative<event::ReservesDestroyed>(e); });
    EXPECT_LT(first - events.begin(), ended - events.begin());
    const auto round3 = std::find_if(events.begin(), events.end(), [](const GameEvent& e) {
        const auto* r = std::get_if<event::TurnEnded>(&e);
        return r != nullptr && r->round == 3 && r->side == Side::B;
    });
    EXPECT_GT(first - events.begin(), round3 - events.begin());
}

// M119 (D-121): the turn history records them as destroyed by no unit and not on the battlefield (they never left it).
TEST(D121_TurnHistory, UnitsDestroyedInReservesAreCreditedToNoUnitAndNeverLeftTheBattlefield) {
    Json j = fixture_json();
    j["result"] = "points_destroyed";
    GameState gs = build(j);
    wh40k::test::with_mission_state(gs);
    (void)start_game(gs);
    for (int i = 0; i < 4000 && gs.pending && gs.flow.battle_round <= 3; ++i) {
        (void)apply_action(gs, decider(gs), neutral_action(gs));
    }
    const TurnHistory& h = mission_state(gs)->history;
    ASSERT_EQ(h.destroyed_units.size(), 3u);
    for (const DestroyedUnit& d : h.destroyed_units) {
        EXPECT_FALSE(d.by.has_value()) << d.unit.v;
        EXPECT_FALSE(d.on_battlefield) << d.unit.v;
        EXPECT_EQ(d.turn, 6);  // battle round 3, Side B's turn
        EXPECT_TRUE(d.started_within_range_of.empty());
    }
    EXPECT_EQ(h.destroyed_units[0].unit, kReserveMarines);
    EXPECT_EQ(h.destroyed_units[0].starting_strength, find_unit_anywhere(gs, kReserveMarines)->starting_strength);
    EXPECT_TRUE(h.left_battlefield.empty());
    EXPECT_TRUE(h.destroyed_models.empty());  // their models never were on the battlefield to be destroyed
    // Read in battle round 4 when it has started: then battle turn 6 is the previous turn.
    const WhichTurn turn6 = battle_turn(gs) == 6 ? WhichTurn::This : WhichTurn::Previous;
    EXPECT_EQ(units_destroyed(gs, Side::A, turn6).size(), 2u);
    EXPECT_TRUE(units_left_battlefield(gs, Side::A, turn6).empty());
}

TEST(R20_03_ArrivingFromStrategicReserves, AShorterBattleDestroysThemAtItsEnd) {
    Json j = fixture_json();
    j["result"] = "points_destroyed";
    j["battle_rounds"] = 2;  // app 20.01.02: at the end of the final turn
    GameState gs = build(j);
    (void)start_game(gs);
    std::vector<GameEvent> events;
    for (int i = 0; i < 4000 && gs.pending; ++i) {
        auto e = apply_action(gs, decider(gs), neutral_action(gs));
        events.insert(events.end(), e.begin(), e.end());
    }
    EXPECT_EQ(events_of<event::ReservesDestroyed>(events).size(), 3u);
    ASSERT_TRUE(gs.result);
    ASSERT_TRUE(gs.result->points);
    EXPECT_EQ(gs.result->points->display[side_index(Side::B)], "275");
}

TEST(R20_03_ArrivingFromStrategicReserves, ArrivedUnitsAreNotDestroyed) {
    GameState gs = at_move_units(2, Side::A);
    battlefield_units_stay(gs);
    (void)apply_action(gs, Side::A, *propose_set_up(gs, kReserveMarines));
    (void)apply_action(gs, Side::A, *propose_set_up(gs, kTerminators));
    play_neutral_until(gs, [](const GameState& s) { return s.flow.battle_round == 4; }, 4000);
    ASSERT_TRUE(in_units(gs, kReserveMarines));
    EXPECT_FALSE(is_destroyed(*gs.find_unit(kReserveMarines)));
    EXPECT_FALSE(is_destroyed(*gs.find_unit(kTerminators)));
    EXPECT_TRUE(is_destroyed(*gs.find_unit(kReserveGants)));  // Side B's stayed
}

// ==== 20.04 Ingress Move ====

TEST(R20_04_IngressMove, TheUnitIsSetUpAndSelectedToMove) {
    GameState gs = at_move_units(2, Side::A);
    const action::DeployUnit a = line(gs, kReserveMarines, 40.0f, 8.0f, 0.0f, 1.5f);  // the east edge's 6"
    expect_valid(gs, Side::A, a);
    const auto events = apply_action(gs, Side::A, a);
    const auto arrived = events_of<event::UnitArrived>(events);
    ASSERT_EQ(arrived.size(), 1u);
    EXPECT_EQ(arrived.front().unit, kReserveMarines);
    EXPECT_EQ(arrived.front().side, Side::A);
    EXPECT_FALSE(arrived.front().deep_strike);
    ASSERT_TRUE(in_units(gs, kReserveMarines));
    EXPECT_EQ(find_in_reserves(gs, kReserveMarines), nullptr);
    const Unit& u = *gs.find_unit(kReserveMarines);
    EXPECT_TRUE(u.phase_flags.selected_to_move);
    EXPECT_TRUE(u.turn_flags.set_up_this_turn);
    EXPECT_FLOAT_EQ(u.models.front().position.x, in(40.0f));
    // `units` stays in id order.
    for (std::size_t i = 1; i < gs.units.size(); ++i) EXPECT_LT(gs.units[i - 1].id, gs.units[i].id);
    // 24.16 [HEAVY]: "That unit was not set up on the battlefield this turn".
    EXPECT_FALSE(shooting_context(gs, u, ShootingType::Normal).heavy_conditions_met);
}

TEST(R20_04_IngressMove, WhollyWithin6InchesOfOneOrMoreBattlefieldEdges) {
    GameState gs = at_move_units(2, Side::A);
    // In the middle of the battlefield: every model more than 6" from every edge.
    const auto r = rejection(gs, Side::A, line(gs, kReserveMarines, 15.0f, 12.0f, 1.5f, 0.0f));
    EXPECT_EQ(std::count_if(r.begin(), r.end(), [](const std::string& s) { return starts_with(s, "20.04:"); }), 5);
    EXPECT_TRUE(contains(r, "20.04: model 6 is not wholly within 6\" of a battlefield edge"));
    // A base across the 6" line (its centre at 5.5" from the west edge, its radius 0.63").
    EXPECT_TRUE(has_reason(rejection(gs, Side::A, line(gs, kReserveMarines, 5.5f, 10.0f, 0.0f, 1.5f)), "20.04:"));
    // Touching the 6" line from inside is wholly within.
    const float r32 = 16.0f / 25.4f;
    expect_valid(gs, Side::A, line(gs, kReserveMarines, 6.0f - r32, 10.0f, 0.0f, 1.5f));
    // A corner: along the south edge, then up the east edge ("one or more battlefield edges").
    expect_valid(gs, Side::A,
                 place_at(gs, kReserveMarines, {{36.0f, 2.0f}, {37.5f, 2.0f}, {39.0f, 3.0f}, {40.5f, 5.0f}, {41.5f, 6.5f}}));
}

TEST(R20_04_IngressMove, MoreThan8InchesFromEveryEnemyUnit) {
    GameState gs = at_move_units(2, Side::A);
    // The Termagants moved 12" west and 9" south (to x 7"-13", y 15"-17"): the west edge's strip is within 8" of them.
    for (Unit& u : gs.units) {
        if (u.id != kGants) continue;
        for (Model& m : u.models) {
            m.position.x -= in(12.0f);
            m.position.y -= in(9.5f);
        }
    }
    const auto r = rejection(gs, Side::A, line(gs, kReserveMarines, 2.0f, 12.0f, 0.0f, 1.5f));
    EXPECT_TRUE(has_reason(r, "20.04: model 6 would be within 8\" of model")) << (r.empty() ? "" : r.front());
    // More than 8" from every enemy model (the south-west corner, along the south edge): accepted.
    expect_valid(gs, Side::A, line(gs, kReserveMarines, 30.0f, 2.0f, 1.5f, 0.0f));
}

TEST(R20_04_IngressMove, NotWithinTheOpponentsZoneBeforeBattleRound3) {
    GameState gs = at_move_units(2, Side::A);
    // The north-east corner: within 6" of the edges and more than 8" from the Termagants, but in Side B's zone.
    const action::DeployUnit corner = line(gs, kReserveMarines, 42.0f, 28.0f, -1.5f, 0.0f);
    const auto r = rejection(gs, Side::A, corner);
    EXPECT_TRUE(contains(r, "20.04: model 6 would be within Side B's deployment zone (no model is set up there before "
                            "battle round 3)"));
    // From battle round 3 it is open.
    GameState later = at_move_units(3, Side::A);
    expect_valid(later, Side::A, line(later, kReserveMarines, 42.0f, 28.0f, -1.5f, 0.0f));
    EXPECT_FALSE(ingress_bars_enemy_zone(later));
    EXPECT_TRUE(ingress_bars_enemy_zone(gs));
}

TEST(R20_04_IngressMove, TheSetUpRulesOf0302Hold) {
    GameState gs = at_move_units(2, Side::A);
    // Coherency (03.03): one model 4" from the rest.
    EXPECT_TRUE(has_reason(rejection(gs, Side::A, place_at(gs, kReserveMarines,
                                                            {{2.0f, 8.0f}, {2.0f, 9.5f}, {2.0f, 11.0f}, {2.0f, 12.5f}, {2.0f, 17.0f}})),
                           "03.03:"));
    // On another model (03.01, D-064), on the battlefield (03.02), every model placed once.
    EXPECT_TRUE(has_reason(rejection(gs, Side::A, place_at(gs, kReserveMarines,
                                                            {{2.0f, 8.0f}, {2.0f, 8.5f}, {2.0f, 11.0f}, {2.0f, 12.5f}, {2.0f, 14.0f}})),
                           "03.01:"));
    EXPECT_TRUE(has_reason(rejection(gs, Side::A, line(gs, kReserveMarines, 0.2f, 8.0f, 0.0f, 1.5f)),
                           "03.02: model 6 is not wholly on the battlefield"));
    action::DeployUnit missing = line(gs, kReserveMarines, 2.0f, 8.0f, 0.0f, 1.5f);
    missing.models.pop_back();
    EXPECT_TRUE(has_reason(rejection(gs, Side::A, missing), "03.02:"));
    // Not a unit of the other side, and not in a Move Units step of the other side.
    EXPECT_TRUE(has_reason(rejection(gs, Side::A, line(gs, kReserveGants, 2.0f, 8.0f, 0.0f, 1.2f)), "09.02:"));
}

TEST(R20_04_IngressMove, SetUpThisTurnLastsUntilTheEndOfTheTurn) {
    GameState gs = at_move_units(2, Side::A);
    (void)apply_action(gs, Side::A, line(gs, kReserveMarines, 2.0f, 8.0f, 0.0f, 1.5f));
    EXPECT_TRUE(gs.find_unit(kReserveMarines)->turn_flags.set_up_this_turn);
    play_neutral_until(gs, [](const GameState& s) { return s.flow.turn_in_round == 1; });
    EXPECT_FALSE(gs.find_unit(kReserveMarines)->turn_flags.set_up_this_turn);
}

TEST(R20_04_IngressMove, TheAreaForTheClient) {
    const GameState gs = at_move_units(2, Side::A);
    const auto area = ingress_area(gs, kReserveMarines);
    ASSERT_TRUE(area);
    EXPECT_EQ(area->side, Side::A);
    EXPECT_FLOAT_EQ(area->edge_mm, in(6.0f));
    EXPECT_FLOAT_EQ(area->keep_away_mm, in(8.0f));
    EXPECT_FALSE(area->deep_strike);
    EXPECT_TRUE(area->enemy_zone_barred);
    EXPECT_EQ(area->enemy_models.size(), 10u);
    EXPECT_TRUE(ingress_area(gs, kTerminators)->deep_strike);
    EXPECT_FALSE(ingress_area(gs, kMarines));
}

// ==== 24.16 [HEAVY]: "That unit was not set up on the battlefield this turn" ====

TEST(R24_16_Heavy, AUnitSetUpOnTheBattlefieldThisTurnGetsNoBonus) {
    GameState gs = at_move_units(2, Side::A);
    battlefield_units_stay(gs);
    (void)apply_action(gs, Side::A, line(gs, kReserveMarines, 2.0f, 8.0f, 0.0f, 1.5f));
    // The Intercessors that stayed on the battlefield meet 24.16; the ones set up this turn don't.
    EXPECT_TRUE(shooting_context(gs, *gs.find_unit(kMarines), ShootingType::Normal).heavy_conditions_met);
    EXPECT_FALSE(shooting_context(gs, *gs.find_unit(kReserveMarines), ShootingType::Normal).heavy_conditions_met);
    // In the next turn the clause holds again (the flag ends with the turn).
    paced_neutral_until(gs, [](const GameState& s) { return s.flow.turn_in_round == 1; });
    EXPECT_TRUE(shooting_context(gs, *gs.find_unit(kReserveMarines), ShootingType::Normal).heavy_conditions_met);
}

// ==== 24.09 Deep Strike ====

TEST(R24_09_DeepStrike, AnywhereMoreThan8InchesFromEveryEnemyUnit) {
    GameState gs = at_move_units(2, Side::A);
    ASSERT_TRUE(has_deep_strike(*find_in_reserves(gs, kTerminators)));
    EXPECT_FALSE(has_deep_strike(*find_in_reserves(gs, kReserveMarines)));
    // The battlefield's middle: no 6" of an edge needed.
    const action::DeployUnit middle = line(gs, kTerminators, 17.0f, 12.0f, 2.0f, 0.0f);
    expect_valid(gs, Side::A, middle);
    EXPECT_TRUE(ingress_needs_deep_strike(gs, middle));
    const auto events = apply_action(gs, Side::A, middle);
    ASSERT_EQ(events_of<event::UnitArrived>(events).size(), 1u);
    EXPECT_TRUE(events_of<event::UnitArrived>(events).front().deep_strike);
}

TEST(R24_09_DeepStrike, EvenWithinTheOpponentsZoneButNotWithin8Inches) {
    GameState gs = at_move_units(2, Side::A);
    expect_valid(gs, Side::A, line(gs, kTerminators, 42.0f, 28.0f, -2.0f, 0.0f));
    const auto r = rejection(gs, Side::A, line(gs, kTerminators, 22.0f, 19.0f, 2.0f, 0.0f));
    EXPECT_TRUE(has_reason(r, "20.04: model "));
    EXPECT_NE(r.front().find("(24.09: anywhere more than 8\" from every enemy unit)"), std::string::npos) << r.front();
    // A set-up legal without Deep Strike is a plain ingress move.
    const action::DeployUnit edge = line(gs, kTerminators, 2.0f, 8.0f, 0.0f, 2.0f);
    expect_valid(gs, Side::A, edge);
    EXPECT_FALSE(ingress_needs_deep_strike(gs, edge));
}

TEST(R24_09_DeepStrike, OnlyWhenEveryModelHasIt) {
    // Legionaries with a stand-in Deep Strike, led by a Chaos Lord without it (D-109: abilities per model).
    Json j = fixture_json();
    j["sides"]["A"]["units"][2] =
        Json{{"unit_file", "data/units/chaos_chaos_space_marines/legionaries.json"},
             {"points", 90},
             {"reserves", true},
             {"models", {{{"type", "Aspiring Champion"}, {"count", 1}, {"weapons", {"Bolt pistol", "Astartes chainsword", "Close combat weapon"}}},
                         {{"type", "Legionary w/ chainsword"}, {"count", 4}, {"weapons", {"Bolt pistol", "Astartes chainsword", "Close combat weapon"}}}}}};
    Json lord{{"unit_file", "data/units/chaos_chaos_space_marines/chaos_lord.json"},
              {"points", 75},
              {"attached_to", 2},
              {"models", {{{"type", "Chaos Lord"}, {"count", 1}, {"weapons", {"Plasma pistol", "Astartes chainblade"}}}}}};
    const DatasheetResolver stand_in = [](const std::string& f) {
        Datasheet d = load_datasheet(repo_root() / f);
        if (f == "data/units/chaos_chaos_space_marines/legionaries.json")
            d.abilities.push_back(make_ability_text("Deep Strike", "stand-in (M110)"));
        return d;
    };
    const GameState alone = build_game_state(j, stand_in);
    EXPECT_TRUE(has_deep_strike(*find_in_reserves(alone, UnitId{3})));
    j["sides"]["A"]["units"].push_back(lord);
    const GameState led = build_game_state(j, stand_in);
    ASSERT_EQ(find_in_reserves(led, UnitId{3})->attached.size(), 1u);
    EXPECT_FALSE(has_deep_strike(*find_in_reserves(led, UnitId{3})));
}

// ==== 15.07 Rapid Ingress ====

TEST(R15_07_RapidIngress, AtTheEndOfTheOpponentsMovementPhaseItsUnitMakesAnIngressMove) {
    GameState gs = at_rapid_ingress_window(2);
    ASSERT_TRUE(window_pending(gs));
    const auto info = window_info(gs);
    ASSERT_TRUE(info);
    const auto option = std::find_if(info->options.begin(), info->options.end(),
                                     [](const StratagemOption& o) { return o.stratagem == Stratagem::RapidIngress; });
    ASSERT_NE(option, info->options.end());
    EXPECT_EQ(option->targets, std::vector<UnitId>{kReserveGants});
    EXPECT_EQ(option->cost, 1);
    const int cp = gs.command_points[side_index(Side::B)];
    const action::UseStratagem use{Stratagem::RapidIngress, kReserveGants, std::nullopt};
    EXPECT_TRUE(offered(legal_actions(gs, Side::B), use));
    auto events = apply_action(gs, Side::B, use);
    EXPECT_EQ(gs.command_points[side_index(Side::B)], cp - 1);
    EXPECT_EQ(events_of<event::StratagemUsed>(events).size(), 1u);
    ASSERT_TRUE(gs.pending);
    const auto* d = std::get_if<decision::IngressMove>(&gs.pending->kind);
    ASSERT_NE(d, nullptr);
    EXPECT_EQ(d->unit, kReserveGants);
    EXPECT_EQ(gs.pending->side, Side::B);
    EXPECT_FALSE(window_pending(gs));  // the window closed (as Fire Overwatch's)
    const std::vector<GameAction> legal = legal_actions(gs, Side::B);
    ASSERT_EQ(legal.size(), 2u);
    EXPECT_TRUE(offered(legal, action::DeployUnit{kReserveGants, {}}));
    // Only its unit, and by 20.04's rules: not within Side A's zone before battle round 3, here in Side A's turn.
    EXPECT_TRUE(has_reason(rejection(gs, Side::B, line(gs, kReserveGants, 42.0f, 2.0f, -1.2f, 0.0f)),
                           "20.04: model"));
    EXPECT_TRUE(has_reason(rejection(gs, Side::B, action::DeployUnit{kMarines, {}}), "15.07: Rapid Ingress's unit is unit 5"));
    events = apply_action(gs, Side::B, legal.front());
    ASSERT_EQ(events_of<event::UnitArrived>(events).size(), 1u);
    ASSERT_TRUE(in_units(gs, kReserveGants));
    const Unit& u = *gs.find_unit(kReserveGants);
    EXPECT_TRUE(u.turn_flags.set_up_this_turn);
    EXPECT_FALSE(u.phase_flags.selected_to_move);
    EXPECT_FALSE(gs.flow.ingress);
    EXPECT_NE(phase_of(gs.flow.stage), Phase::Movement);  // the Movement phase is over
}

TEST(R15_07_RapidIngress, NotInTheFirstBattleRound) {
    GameState gs = fixture();
    (void)start_game(gs);
    bool seen = false;
    for (int i = 0; i < 4000 && gs.pending && gs.flow.battle_round == 1; ++i) {
        if (const auto info = window_info(gs)) {
            for (const StratagemOption& o : info->options) seen = seen || o.stratagem == Stratagem::RapidIngress;
        }
        (void)apply_action_paced(gs, decider(gs), neutral_action(gs));
    }
    EXPECT_FALSE(seen);
    const auto p = forecast_stratagem_problem(fixture(), Side::B, Stratagem::RapidIngress, WindowTiming::EndOfPhase,
                                              std::nullopt, kReserveGants);
    ASSERT_TRUE(p);
}

TEST(R15_07_RapidIngress, ItsRefusals) {
    GameState gs = at_rapid_ingress_window(2);
    ASSERT_TRUE(window_pending(gs));
    // TARGET: a friendly unit in strategic reserves (not one on the battlefield, not the opponent's).
    EXPECT_TRUE(has_reason(rejection(gs, Side::B, action::UseStratagem{Stratagem::RapidIngress, kGants, std::nullopt}),
                           "15.07: Rapid Ingress targets one of Side B's units in strategic reserves"));
    EXPECT_TRUE(has_reason(rejection(gs, Side::B, action::UseStratagem{Stratagem::RapidIngress, kTerminators, std::nullopt}),
                           "15.07: Rapid Ingress targets one of Side B's units"));
    // 15.01: its CP.
    GameState poor = gs;
    poor.command_points[side_index(Side::B)] = 0;
    EXPECT_TRUE(has_reason(rejection(poor, Side::B, action::UseStratagem{Stratagem::RapidIngress, kReserveGants, std::nullopt}),
                           "15.01: Side B has 0 CP"));
    // Excluding AIRCRAFT.
    GameState air = gs;
    for (Unit& u : air.reserves) {
        if (u.id == kReserveGants) u.keywords.push_back("Aircraft");
    }
    EXPECT_TRUE(has_reason(rejection(air, Side::B, action::UseStratagem{Stratagem::RapidIngress, kReserveGants, std::nullopt}),
                           "15.07: Rapid Ingress can't target an AIRCRAFT unit"));
    // No legal set-up: not offered (D-112, D-097's ruling).
    GameState full = gs;
    for (Unit& u : full.units) {
        if (u.id != kMarines) continue;
        // Side A's Intercessors spread so that every spot of the 6" strips outside Side A's zone (barred to Side B before
        // battle round 3) is within 8" of one of them.
        const std::vector<std::pair<float, float>> spots{{6.0f, 12.0f}, {6.0f, 24.0f}, {38.0f, 12.0f}, {38.0f, 24.0f}, {22.0f, 27.0f}};
        for (std::size_t i = 0; i < u.models.size(); ++i) u.models[i].position = at(spots[i].first, spots[i].second);
    }
    EXPECT_TRUE(has_reason(rejection(full, Side::B, action::UseStratagem{Stratagem::RapidIngress, kReserveGants, std::nullopt}),
                           "15.07: the engine finds no legal set-up"));
}

TEST(R15_07_RapidIngress, NotOfferedWithoutAUnitInReserves) {
    // The V1 scenario: no window at the end of the opponent's Movement phase offers Rapid Ingress.
    GameState gs = wh40k::test::load_v1_scenario();
    (void)start_game(gs);
    bool seen = false;
    bool windows = false;
    for (int i = 0; i < 3000 && gs.pending && gs.flow.battle_round <= 3; ++i) {
        if (const auto info = window_info(gs)) {
            windows = true;
            for (const StratagemOption& o : info->options) seen = seen || o.stratagem == Stratagem::RapidIngress;
        }
        (void)apply_action_paced(gs, decider(gs), neutral_action(gs));
    }
    EXPECT_TRUE(windows);  // windows do open (Fire Overwatch's), without Rapid Ingress
    EXPECT_FALSE(seen);
}

// ==== 24.31 Scouts: the strategic reserves option ====

TEST(R24_31_Scouts, AScoutsUnitInReservesCanBeSetUpWhollyWithinItsZone) {
    GameState gs = build(with_genestealers(true));
    (void)start_game(gs);
    ASSERT_EQ(gs.flow.stage, Stage::PreBattle);
    ASSERT_EQ(decider(gs), Side::B);
    EXPECT_TRUE(can_set_up_from_reserves(gs, *find_in_reserves(gs, kGenestealers)));
    const std::vector<GameAction> legal = legal_actions(gs, Side::B);
    ASSERT_EQ(legal.size(), 3u);
    EXPECT_EQ(std::get<action::SkipScoutMove>(legal[0]).unit, kGenestealers);
    const auto& proposal = std::get<action::DeployUnit>(legal[1]);
    EXPECT_TRUE(set_up_problems(gs, Side::B, proposal).empty());
    EXPECT_TRUE(std::get<action::DeployUnit>(legal[2]).models.empty());
    // Not a scout move from reserves (24.31: one of the options).
    EXPECT_TRUE(has_reason(rejection(gs, Side::B, action::StartScoutMove{kGenestealers}), "24.31: unit 6 is in strategic reserves"));
    // Outside its zone: D-009.
    EXPECT_TRUE(has_reason(rejection(gs, Side::B, line(gs, kGenestealers, 30.0f, 20.0f, 1.5f, 0.0f)),
                           "D-009: model"));
    const auto events = apply_action(gs, Side::B, line(gs, kGenestealers, 30.0f, 27.0f, 1.5f, 0.0f));
    ASSERT_EQ(events_of<event::ScoutsSetUp>(events).size(), 1u);
    EXPECT_TRUE(in_units(gs, kGenestealers));
    EXPECT_FALSE(gs.find_unit(kGenestealers)->turn_flags.set_up_this_turn);
    EXPECT_EQ(gs.flow.battle_round, 1);  // the step is done: battle round 1
}

TEST(R24_31_Scouts, SkippingKeepsItInReserves) {
    GameState gs = build(with_genestealers(true));
    (void)start_game(gs);
    ASSERT_EQ(gs.flow.stage, Stage::PreBattle);
    const auto events = wh40k::test::skip_scout_moves(gs);
    EXPECT_EQ(events_of<event::ScoutMoveSkipped>(events).size(), 1u);
    EXPECT_NE(find_in_reserves(gs, kGenestealers), nullptr);
    EXPECT_EQ(gs.flow.battle_round, 1);
}

TEST(R24_31_Scouts, OnTheBattlefieldItStillMakesAScoutMove) {
    GameState gs = build(with_genestealers(false));
    (void)start_game(gs);
    ASSERT_EQ(gs.flow.stage, Stage::PreBattle);
    const std::vector<GameAction> legal = legal_actions(gs, Side::B);
    EXPECT_TRUE(offered(legal, action::StartScoutMove{kGenestealers}));
    EXPECT_FALSE(offered(legal, action::DeployUnit{kGenestealers, {}}));
}

// ==== D-007 with reserves ====

TEST(D112_GameEnd, ASideWithUnitsInReservesIsNotWipedOut) {
    GameState gs = at_move_units(1, Side::A);
    for (Unit& u : gs.units) {
        if (u.id == kGants) u.models.clear();  // Side B's only unit on the battlefield is gone
    }
    (void)apply_action(gs, Side::A, action::StartMove{kMarines, MoveType::RemainStationary, std::nullopt});
    EXPECT_FALSE(gs.result) << "Side B still has a unit in strategic reserves";
    play_neutral_until(gs, [](const GameState& s) { return s.result.has_value(); }, 4000);
    ASSERT_TRUE(gs.result);
    EXPECT_EQ(gs.result->winner, Side::A);
    EXPECT_EQ(gs.flow.battle_round, 3);
    EXPECT_TRUE(starts_with(gs.result->reason, "D-007: Side B has no models on the battlefield"));
}

TEST(D112_GameEnd, BothSidesLosingTheirLastUnitsInReservesEndsTheGameByItsResult) {
    Json j = fixture_json();
    j["result"] = "points_destroyed";
    GameState gs = at_move_units(1, Side::A, build(j));
    for (Unit& u : gs.units) {
        if (u.id == kGants) u.models.clear();
    }
    (void)apply_action(gs, Side::A, action::StartMove{kMarines, MoveType::RemainStationary, std::nullopt});
    for (Unit& u : gs.units) u.models.clear();  // now both sides' units are all in reserves
    ASSERT_TRUE(gs.pending);
    play_neutral_until(gs, [](const GameState& s) { return s.result.has_value(); }, 4000);
    ASSERT_TRUE(gs.result);
    EXPECT_EQ(gs.flow.battle_round, 3);
    EXPECT_EQ(gs.result->winner, Side::B);  // points destroyed: B 365, A 110
    EXPECT_TRUE(starts_with(gs.result->reason, "D-076: battle round 3 has ended with neither side on the battlefield"))
        << gs.result->reason;
}

// ==== Serialization ====

TEST(D112_Serialization, AStateWithReservesRoundTrips) {
    GameState gs = at_move_units(2, Side::A);
    (void)apply_action(gs, Side::A, line(gs, kReserveMarines, 2.0f, 8.0f, 0.0f, 1.5f));
    const Json j = gs;
    EXPECT_TRUE(j.contains("reserves"));
    EXPECT_EQ(j.at("reserves").size(), 2u);
    EXPECT_EQ(j.get<GameState>(), gs);
    const std::string text = j.dump();
    EXPECT_NE(text.find("\"set_up_this_turn\":true"), std::string::npos);
    // Rapid Ingress's unit and its decision.
    GameState w = at_rapid_ingress_window(2);
    (void)apply_action(w, Side::B, action::UseStratagem{Stratagem::RapidIngress, kReserveGants, std::nullopt});
    const Json k = w;
    EXPECT_EQ(k.at("flow").at("ingress").get<UnitId>(), kReserveGants);
    EXPECT_EQ(k.at("pending").at("kind").get<std::string>(), "IngressMove");
    EXPECT_EQ(k.get<GameState>(), w);
}

TEST(D112_Serialization, TheNewEventsRoundTrip) {
    const std::vector<GameEvent> events{event::UnitArrived{kTerminators, Side::A, true},
                                        event::UnitArrived{kReserveMarines, Side::A, false},
                                        event::ScoutsSetUp{UnitId{6}, Side::B},
                                        event::ReservesDestroyed{kReserveGants, Side::B},
                                        event::UnitRemainedStationary{kReserveMarines, true}};
    for (const GameEvent& e : events) {
        const Json j = e;
        EXPECT_EQ(j.get<GameEvent>(), e) << j.dump();
    }
    EXPECT_EQ(Json(GameEvent{event::UnitRemainedStationary{kMarines}}).dump().find("in_reserves"), std::string::npos);
    EXPECT_EQ(event_rule(GameEvent{event::UnitArrived{}}), "20.04");
    EXPECT_EQ(event_rule(GameEvent{event::ScoutsSetUp{}}), "24.31");
    EXPECT_EQ(event_rule(GameEvent{event::ReservesDestroyed{}}), "20.03");
}

TEST(D112_Serialization, BadReservesAreRefused) {
    const GameState gs = fixture();
    Json dup = gs;
    dup["reserves"][0]["id"] = 1;  // unit 1 is on the battlefield
    EXPECT_THROW((void)dup.get<GameState>(), DataError);
    Json order = gs;
    std::swap(order["reserves"][0], order["reserves"][1]);
    EXPECT_THROW((void)order.get<GameState>(), DataError);
    Json empty = gs;
    empty["reserves"][0]["models"] = Json::array();
    EXPECT_THROW((void)empty.get<GameState>(), DataError);
}

TEST(D112_Serialization, AStateWithoutReservesIsUnchanged) {
    const GameState v1 = wh40k::test::load_v1_scenario();
    const Json j = v1;
    EXPECT_FALSE(j.contains("reserves"));
    EXPECT_EQ(j.dump().find("set_up_this_turn"), std::string::npos);
    EXPECT_EQ(j.dump().find("ingress"), std::string::npos);
}

// ==== D112_Replay: tests/replays/m110_reserves.json ====

namespace {

const std::filesystem::path kM110Replay = std::filesystem::path(WH40K_REPLAY_DIR) / "m110_reserves.json";

// The M110 replay on the fixture: battle round 1 with every unit on the battlefield remaining stationary (the units in
// reserves aren't asked, 20.03); battle round 2, Side A: the Intercessors (1) remain stationary, the Intercessors in
// reserves (2) make an ingress move along the east edge, the Chaos Terminators (3) arrive by Deep Strike in the middle of
// the battlefield; at the end of the Movement phase Side B uses Rapid Ingress (15.07): its Termagants in reserves (5) are
// set up at the engine's proposal. Stops at Side A's Shoot step. Built with a paced Match (format 6: every roll and
// window a step). `problem`: the first refused step.
Replay m110_replay(std::string& problem) {
    GameState init = fixture();
    init.dice = DiceState{110, 0};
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
        for (int i = 0; i < 1000 && !failed && match.state().pending && !done(match.state()); ++i) {
            act(neutral_action(match.state()));
        }
    };
    neutral_until([](const GameState& s) { return move_units_of(s, 2, Side::A); });
    act(action::StartMove{kMarines, MoveType::RemainStationary, std::nullopt});
    if (!failed) act(line(match.state(), kReserveMarines, 40.0f, 8.0f, 0.0f, 1.5f));
    if (!failed) act(line(match.state(), kTerminators, 17.0f, 12.0f, 2.0f, 0.0f));
    neutral_until([](const GameState& s) { return window_pending(s) && s.flow.stage == Stage::EndOfMovementPhase; });
    act(action::UseStratagem{Stratagem::RapidIngress, kReserveGants, std::nullopt});
    if (!failed) act(*propose_set_up(match.state(), kReserveGants));
    neutral_until([](const GameState& s) { return s.pending && std::holds_alternative<decision::Shoot>(s.pending->kind); });
    return match.to_replay(
        "M110 (D-112): strategic reserves (20) on the fixture tests/data/scenarios/m110_reserves_44x30.json, seed 110. "
        "Battle round 1: every unit on the battlefield remains stationary; the units in strategic reserves can't arrive "
        "yet (20.03). Battle round 2, Side A: the Intercessors in reserves (unit 2) make an ingress move along the east "
        "edge (20.04), the Chaos Terminators (unit 3) arrive by Deep Strike in the middle of the battlefield (24.09); at "
        "the end of Side A's Movement phase Side B uses Rapid Ingress (15.07) and its Termagants in reserves (unit 5) are "
        "set up at the engine's proposal. Every other window declined. Stops at Side A's Shoot step.");
}

}  // namespace

TEST(D112_Replay, TwoIngressMovesADeepStrikeAndRapidIngressReplayWithCoreOnly) {
    const Replay saved = load_replay(kM110Replay);
    EXPECT_EQ(saved.format, kReplayFormatPreBattle);  // no format bump (D-112 part 8)
    const ReplayResult run = run_replay(saved, repo_root());
    ASSERT_TRUE(run.ok()) << "step " << *run.failed_step << ": " << run.reasons.front();
    EXPECT_EQ(replay_expectation(run.final_state), saved.expect);
    const auto arrived = events_of<event::UnitArrived>(run.events);
    ASSERT_EQ(arrived.size(), 3u);
    EXPECT_EQ(arrived[0], (event::UnitArrived{kReserveMarines, Side::A, false}));
    EXPECT_EQ(arrived[1], (event::UnitArrived{kTerminators, Side::A, true}));
    EXPECT_EQ(arrived[2], (event::UnitArrived{kReserveGants, Side::B, false}));
    const GameState& end = run.final_state;
    EXPECT_TRUE(end.reserves.empty());
    EXPECT_EQ(end.flow.battle_round, 2);
    EXPECT_EQ(end.pending, (PendingDecision{Side::A, decision::Shoot{}}));
    std::string problem;
    const Replay again = m110_replay(problem);
    EXPECT_TRUE(problem.empty()) << problem;
    // M112 (D-114): both as format 7 (the file stays format 6, converted at load).
    EXPECT_EQ(Json(with_roll_steps(again, repo_root())).dump(2), Json(with_roll_steps(saved, repo_root())).dump(2));
}

// Writes tests/replays/m110_reserves.json. Run on purpose only:
//   wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D112_Replay.DISABLED_RegenerateM110Replay
TEST(D112_Replay, DISABLED_RegenerateM110Replay) {
    std::string problem;
    const Replay r = m110_replay(problem);
    ASSERT_TRUE(problem.empty()) << problem << " (after " << r.steps.size() << " steps)";
    const ReplayResult run = run_replay(r, repo_root());
    ASSERT_TRUE(run.ok()) << "step " << *run.failed_step << ": " << run.reasons.front();
    save_replay(r, kM110Replay);
}
