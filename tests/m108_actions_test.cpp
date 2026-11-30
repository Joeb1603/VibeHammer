// M108 (D-110): 16.01 Performing Actions: an action as data (STARTS, UNITS, USE LIMIT, COMPLETES, EFFECT), started as a
// decision of its player's at the Shoot step, completed at its timing, and not completed when the unit moves (excluding
// pile-in and consolidation moves), leaves the battlefield or is battle-shocked (01.07, FAQ Q16); 10.04-10.07 and 15.09
// After Shooting (not eligible to start an action until the end of the phase); 09.06 / 09.07 After Moving. No mission
// uses an action yet, so the tests use test-only actions (the fixture tests/data/scenarios/m108_actions_24x24.json).

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "core/data/load_error.hpp"
#include "core/data/scenario_loader.hpp"
#include "core/dice/dice.hpp"
#include "core/engine/engine.hpp"
#include "core/engine/movement.hpp"
#include "core/engine/replay.hpp"
#include "core/model/keywords.hpp"
#include "core/rules/charge.hpp"
#include "core/rules/shooting.hpp"
#include "core/rules/unit_actions.hpp"
#include "core/serialization/engine_json.hpp"
#include "core/serialization/json.hpp"
#include "core/state/queries.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using wh40k::test::add_unit_copy;
using wh40k::test::at;
using wh40k::test::decider;
using wh40k::test::events_of;
using wh40k::test::in;
using wh40k::test::is_rule_cited;
using wh40k::test::neutral_action;
using wh40k::test::rejection;
using wh40k::test::repo_root;
using wh40k::test::shoot_step_state;
using wh40k::test::starts_with;
using Json = nlohmann::json;

namespace {

constexpr std::size_t kMarines = 0;
constexpr std::size_t kGants = 1;
constexpr const char* kFixture = "tests/data/scenarios/m108_actions_24x24.json";

ActionDefinition beacon(ActionUseLimit limit = ActionUseLimit::OncePerTurn,
                        ActionCompletes completes = ActionCompletes::EndOfTurn) {
    ActionDefinition a;
    a.name = "Test Beacon";
    a.use_limit = limit;
    a.completes = completes;
    a.effect = "test only";
    return a;
}

// Side A's Shoot step in V1 (shoot_step_state) with these actions.
GameState shoot_step_with(std::vector<ActionDefinition> actions) {
    GameState gs = shoot_step_state(Side::A);
    gs.actions = std::move(actions);
    return gs;
}

UnitId marines(const GameState& gs) { return gs.units[kMarines].id; }
UnitId gants(const GameState& gs) { return gs.units[kGants].id; }

bool offered(const GameState& gs, UnitId unit, std::size_t action) {
    const std::vector<GameAction> legal = legal_actions(gs, decider(gs));
    return std::find(legal.begin(), legal.end(), GameAction{action::StartAction{unit, action}}) != legal.end();
}

std::vector<GameEvent> start(GameState& gs, UnitId unit, std::size_t action = 0) {
    return apply_action(gs, Side::A, action::StartAction{unit, action});
}

// Neutral answers until `done` (wh40k::test::play_neutral_until), collecting the events.
template <typename Done>
std::vector<GameEvent> play_until(GameState& gs, Done done, int guard = 400) {
    std::vector<GameEvent> events;
    for (int i = 0; i < guard && gs.pending && !done(gs); ++i) {
        auto e = apply_action(gs, decider(gs), neutral_action(gs));
        events.insert(events.end(), e.begin(), e.end());
    }
    EXPECT_TRUE(done(gs)) << (gs.pending ? describe(gs, *gs.pending) : std::string("no decision"));
    return events;
}

bool b_turn(const GameState& gs) { return gs.flow.turn_in_round == 1; }

// The Intercessors' Bolt Rifles (Focused Fire) at the Termagants, every model.
action::Shoot rifles(const GameState& gs, ShootingType type = ShootingType::Normal) {
    action::Shoot a{marines(gs), type, {}};
    for (const Model& m : gs.units[kMarines].models) a.shots.push_back(ShotDeclaration{m.id, 0, 0, gants(gs)});
    return a;
}

std::string problem(const GameState& gs, std::size_t unit, std::size_t action = 0) {
    return start_action_problem(gs, gs.units[unit], action).value_or("");
}

}  // namespace

// ==== 16.01 Starting an Action ====

TEST(R16_01_PerformingActions, AnActionIsOfferedAtTheShootStepAfterTheShootTemplates) {
    GameState plain = shoot_step_state(Side::A);
    const std::vector<GameAction> before = legal_actions(plain, Side::A);
    GameState gs = shoot_step_with({beacon()});
    const std::vector<GameAction> legal = legal_actions(gs, Side::A);
    // The same answers as without actions, then the start: every earlier index stays the same.
    ASSERT_EQ(legal.size(), before.size() + 1);
    EXPECT_TRUE(std::equal(before.begin(), before.end(), legal.begin()));
    EXPECT_EQ(legal.back(), GameAction{(action::StartAction{marines(gs), 0})});
    EXPECT_EQ(startable_actions(gs, Side::A), (std::vector<std::pair<UnitId, std::size_t>>{{marines(gs), 0}}));
    EXPECT_TRUE(startable_actions(gs, Side::B).empty());  // STARTS: its player's Shooting phase
    EXPECT_TRUE(startable_actions(plain, Side::A).empty());
}

TEST(R16_01_PerformingActions, StartingAnActionMakesTheUnitPerformIt) {
    GameState gs = shoot_step_with({beacon()});
    const auto events = start(gs, marines(gs));
    const auto started = events_of<event::ActionStarted>(events);
    ASSERT_EQ(started.size(), 1u);
    EXPECT_EQ(started.front(), (event::ActionStarted{marines(gs), 0, "Test Beacon"}));
    EXPECT_EQ(event_rule(GameEvent{started.front()}), "16.01");
    const Unit& u = gs.units[kMarines];
    EXPECT_EQ(u.performing, PerformingAction{0});
    EXPECT_TRUE(u.turn_flags.started_action);
    EXPECT_EQ(gs.action_records[0].started_this_turn, std::vector<int>{1});
    EXPECT_EQ(gs.action_records[0].completed, std::vector<int>{0});
    EXPECT_TRUE(events_of<event::ActionCompleted>(events).empty());  // COMPLETES: end of the turn
    // Still the Shoot step: its player can shoot with other units or end it.
    EXPECT_EQ(gs.pending, (PendingDecision{Side::A, decision::Shoot{}}));
}

TEST(R16_01_PerformingActions, AUnitThatStartedAnActionIsNotEligibleToShoot) {
    GameState gs = shoot_step_with({beacon()});
    const action::Shoot shot = rifles(gs);
    start(gs, marines(gs));
    const auto reasons = rejection(gs, Side::A, shot);
    ASSERT_FALSE(reasons.empty());
    EXPECT_EQ(reasons.front(), "16.01: unit 1 started an action this turn and is not eligible to shoot");
    EXPECT_TRUE(eligible_shooting_types(gs, gs.units[kMarines]).empty());
    const std::vector<GameAction> legal = legal_actions(gs, Side::A);
    EXPECT_EQ(legal, (std::vector<GameAction>{action::EndShootStep{}}));  // no Shoot template, no second start
}

TEST(R16_01_PerformingActions, ATitanicUnitThatStartedAnActionCanStillShoot) {
    GameState gs = shoot_step_with({beacon()});
    gs.units[kMarines].keywords.push_back("TITANIC");
    start(gs, marines(gs));
    EXPECT_FALSE(unit_shoot_problem(gs, gs.units[kMarines]));
    EXPECT_TRUE(validate_action(gs, Side::A, rifles(gs)).ok());
}

TEST(R16_01_PerformingActions, AUnitThatStartedAnActionIsNotEligibleToDeclareACharge) {
    GameState gs = shoot_step_with({beacon()});
    start(gs, marines(gs));
    const auto reason = declare_charge_problem(gs, gs.units[kMarines]);
    ASSERT_TRUE(reason);
    EXPECT_EQ(*reason, "16.01: unit 1 started an action this turn and is not eligible to declare a charge");
    // Played on to the Charge step: no DeclareCharge for it.
    play_until(gs, [](const GameState& g) { return g.flow.stage == Stage::Charge; });
    for (const GameAction& a : legal_actions(gs, Side::A)) {
        EXPECT_FALSE(std::holds_alternative<action::DeclareCharge>(a));
    }
}

TEST(R16_01_PerformingActions, EachReasonAUnitIsNotEligibleToStartAnAction) {
    const GameState base = shoot_step_with({beacon()});
    ASSERT_EQ(problem(base, kMarines), "");
    const auto with = [&base](auto change) {
        GameState gs = base;
        change(gs.units[kMarines]);
        return gs;
    };
    EXPECT_EQ(problem(with([](Unit& u) { u.keywords.push_back("AIRCRAFT"); }), kMarines),
              "16.01: unit 1 is an AIRCRAFT/FORTIFICATION unit");
    EXPECT_EQ(problem(with([](Unit& u) { u.keywords.push_back("FORTIFICATION"); }), kMarines),
              "16.01: unit 1 is an AIRCRAFT/FORTIFICATION unit");
    EXPECT_EQ(problem(with([](Unit& u) { u.battle_shocked = true; }), kMarines),
              "01.07: unit 1 is battle-shocked and not eligible to start an action");
    EXPECT_EQ(problem(with([](Unit& u) {
                  for (Model& m : u.models) m.characteristics.objective_control = 0;
              }),
                      kMarines),
              "16.01: unit 1 has an OC characteristic of 0 or '-'");
    EXPECT_EQ(problem(with([](Unit& u) {
                  for (Model& m : u.models) m.characteristics.objective_control.reset();
              }),
                      kMarines),
              "16.01: unit 1 has an OC characteristic of 0 or '-'");
    EXPECT_EQ(problem(with([](Unit& u) { u.turn_flags.advanced = true; }), kMarines),
              "09.06: unit 1 made an advance move this turn and is not eligible to start an action");
    EXPECT_EQ(problem(with([](Unit& u) { u.turn_flags.fell_back = true; }), kMarines),
              "09.07: unit 1 made a fall-back move this turn and is not eligible to start an action");
    EXPECT_EQ(problem(with([](Unit& u) { u.turn_flags.started_action = true; }), kMarines),
              "16.01: unit 1 started another action this turn");
    EXPECT_EQ(problem(with([](Unit& u) { u.models.clear(); }), kMarines), "16.01: unit 1 is not on the battlefield");
    // Every reason is rule-cited, and validation gives it.
    const GameState shocked = with([](Unit& u) { u.battle_shocked = true; });
    const auto reasons = rejection(shocked, Side::A, action::StartAction{marines(shocked), 0});
    ASSERT_FALSE(reasons.empty());
    EXPECT_TRUE(is_rule_cited(reasons.front())) << reasons.front();
    EXPECT_FALSE(offered(shocked, marines(shocked), 0));
}

TEST(R16_01_PerformingActions, AUnitWithOneModelWithOcAboveZeroIsEligible) {
    // Own decision (D-110 part 2): "an OC characteristic of 0 or '-'" means no model of the unit has an OC above 0.
    GameState gs = shoot_step_with({beacon()});
    for (Model& m : gs.units[kMarines].models) m.characteristics.objective_control = 0;
    gs.units[kMarines].models.back().characteristics.objective_control = 1;
    EXPECT_EQ(problem(gs, kMarines), "");
}

TEST(R16_01_PerformingActions, AnEngagedUnitIsNotEligibleUnlessItIsTitanic) {
    GameState gs = shoot_step_with({beacon()});
    // One Termagant 1" from the first Intercessor (within 2": engaged, 03.04).
    const Model& first = gs.units[kMarines].models.front();
    gs.units[kGants].models.front().position = Position{first.position.x, first.position.y + in(1.0f) + 30.25f, 0.0f};
    ASSERT_TRUE(is_engaged(gs, gs.units[kMarines]));
    EXPECT_EQ(problem(gs, kMarines), "16.01: unit 1 is engaged");
    gs.units[kMarines].keywords.push_back("TITANIC");
    EXPECT_EQ(problem(gs, kMarines), "");
}

TEST(R16_01_PerformingActions, TheActionsStartsUnitsAndUseLimit) {
    // STARTS: its player's Shooting phase, from its first battle round.
    {
        GameState gs = shoot_step_with({beacon()});
        gs.actions[0].from_battle_round = 2;
        EXPECT_EQ(problem(gs, kMarines), "16.01: 'Test Beacon' starts from battle round 2");
        GameState moving = gs;
        moving.flow.stage = Stage::MoveUnits;
        moving.actions[0].from_battle_round = 1;
        EXPECT_EQ(problem(moving, kMarines), "16.01: 'Test Beacon' starts in its player's Shooting phase (the Shoot step, 10.02)");
    }
    // UNITS: its keywords (any one of them; app 02.05.01).
    {
        GameState gs = shoot_step_with({beacon()});
        gs.actions[0].keywords = {"VEHICLE", "MONSTER"};
        EXPECT_EQ(problem(gs, kMarines), "16.01: 'Test Beacon' can only be performed by a VEHICLE/MONSTER unit (unit 1 is not one)");
        gs.actions[0].keywords = {"VEHICLE", "INFANTRY"};
        EXPECT_EQ(problem(gs, kMarines), "");
    }
    // UNITS: within range of an objective (14.01).
    {
        GameState gs = shoot_step_with({beacon()});
        gs.actions[0].within_objective_range = true;
        EXPECT_EQ(problem(gs, kMarines), "16.01: 'Test Beacon' needs a unit within range of an objective (14.01); unit 1 is not");
        Mission mission;
        mission.objectives.push_back(wh40k::test::objective_area("Near", gs.units[kMarines].models.front().position, 4.0f));
        gs.mission = mission;
        gs.result_rule = ResultRule::Mission;
        EXPECT_EQ(problem(gs, kMarines), "");
        gs.mission->objectives.front().centre = at(2.0f, 20.0f);
        EXPECT_NE(problem(gs, kMarines), "");
    }
    // An action the game doesn't have.
    {
        const GameState gs = shoot_step_with({beacon()});
        EXPECT_EQ(problem(gs, kMarines, 3), "16.01: there is no action 3 (the game has 1)");
        EXPECT_FALSE(rejection(gs, Side::A, action::StartAction{marines(gs), 3}).empty());
        EXPECT_FALSE(rejection(gs, Side::A, action::StartAction{gants(gs), 0}).empty());  // not a friendly unit
    }
}

TEST(R16_01_PerformingActions, OncePerTurnLimitsTheSideAndUnlimitedDoesNot) {
    GameState gs = shoot_step_with({beacon()});
    const UnitId copy = add_unit_copy(gs, kMarines);
    EXPECT_TRUE(offered(gs, copy, 0));
    start(gs, marines(gs));
    EXPECT_FALSE(offered(gs, copy, 0));
    EXPECT_EQ(start_action_problem(gs, *gs.find_unit(copy), 0).value_or(""),
              "16.01: 'Test Beacon' can be started once per turn, and a friendly unit has started it this turn");

    GameState unlimited = shoot_step_with({beacon(ActionUseLimit::Unlimited)});
    const UnitId other = add_unit_copy(unlimited, kMarines);
    start(unlimited, marines(unlimited));
    EXPECT_TRUE(offered(unlimited, other, 0));
    start(unlimited, other);
    EXPECT_EQ(unlimited.action_records[0].started_this_turn, std::vector<int>{2});
}

TEST(R16_01_PerformingActions, AUnitStartsOneActionATurn) {
    ActionDefinition second = beacon(ActionUseLimit::Unlimited, ActionCompletes::Immediately);
    second.name = "Test Flare";
    GameState gs = shoot_step_with({beacon(), second});
    start(gs, marines(gs), 1);  // completes at once, and still "it started another action this turn"
    EXPECT_FALSE(gs.units[kMarines].performing);
    EXPECT_EQ(problem(gs, kMarines, 0), "16.01: unit 1 started another action this turn");
}

// ==== 16.01 Completing an Action ====

TEST(R16_01_CompletingAnAction, AnActionThatCompletesImmediatelyTriggersAtOnce) {
    GameState gs = shoot_step_with({beacon(ActionUseLimit::OncePerTurn, ActionCompletes::Immediately)});
    const auto events = start(gs, marines(gs));
    ASSERT_EQ(events_of<event::ActionCompleted>(events).size(), 1u);
    EXPECT_EQ(events_of<event::ActionCompleted>(events).front(), (event::ActionCompleted{marines(gs), 0, "Test Beacon"}));
    EXPECT_FALSE(gs.units[kMarines].performing);
    EXPECT_EQ(gs.action_records[0].completed, std::vector<int>{1});
    EXPECT_TRUE(gs.units[kMarines].turn_flags.started_action);  // still not eligible to shoot or charge this turn
}

TEST(R16_01_CompletingAnAction, AnActionThatCompletesAtTheEndOfTheTurnTriggersInTheEndOfTurnStep) {
    GameState gs = shoot_step_with({beacon()});
    start(gs, marines(gs));
    const auto events = play_until(gs, b_turn);
    const auto completed = events_of<event::ActionCompleted>(events);
    ASSERT_EQ(completed.size(), 1u);
    EXPECT_EQ(completed.front(), (event::ActionCompleted{marines(gs), 0, "Test Beacon"}));
    // In the End of Turn step: after it is entered (14.02.01's control) and before the turn ends.
    const auto at_index = [&events](auto pred) {
        return std::find_if(events.begin(), events.end(), pred) - events.begin();
    };
    const auto done = at_index([](const GameEvent& e) { return std::holds_alternative<event::ActionCompleted>(e); });
    const auto ended = at_index([](const GameEvent& e) { return std::holds_alternative<event::TurnEnded>(e); });
    const auto fight_ended = at_index([](const GameEvent& e) {
        const auto* p = std::get_if<event::PhaseEnded>(&e);
        return p != nullptr && p->phase == Phase::Fight;
    });
    EXPECT_LT(fight_ended, done);
    EXPECT_LT(done, ended);
    const Unit& u = gs.units[kMarines];
    EXPECT_FALSE(u.performing);
    EXPECT_FALSE(u.turn_flags.started_action);  // the turn's restrictions end
    EXPECT_EQ(gs.action_records[0].completed, std::vector<int>{1});
    EXPECT_EQ(gs.action_records[0].started_this_turn, std::vector<int>{0});  // the use limit's turn ends
}

TEST(R16_01_CompletingAnAction, AMoveEndsTheActionButRemainingStationaryDoesNot) {
    // A unit performing an action in a later Movement phase (state set directly: no action of ours lasts that long).
    GameState gs = wh40k::test::load_v1_scenario();
    gs.actions = {beacon()};
    start_game(gs);
    ASSERT_EQ(gs.pending, (PendingDecision{Side::A, decision::MoveUnits{}}));
    GameState stationary = gs;
    stationary.units[kMarines].performing = PerformingAction{0};
    const auto e1 =
        apply_action(stationary, Side::A, action::StartMove{marines(gs), MoveType::RemainStationary, std::nullopt});
    EXPECT_TRUE(events_of<event::ActionNotCompleted>(e1).empty());  // 09.04: no model is moved
    EXPECT_EQ(stationary.units[kMarines].performing, PerformingAction{0});

    gs.units[kMarines].performing = PerformingAction{0};
    apply_action(gs, Side::A, action::StartMove{marines(gs), MoveType::Normal, std::nullopt});
    for (const Model& m : gs.units[kMarines].models) {
        apply_action(gs, Side::A, action::ProposeModelMove{m.id, {Position{m.position.x, m.position.y + in(1.0f), 0.0f}}});
    }
    const auto e2 = apply_action(gs, Side::A, action::CommitUnitMove{});
    const auto ended = events_of<event::ActionNotCompleted>(e2);
    ASSERT_EQ(ended.size(), 1u);
    EXPECT_EQ(ended.front(), (event::ActionNotCompleted{marines(gs), 0, "Test Beacon", "16.01: unit 1 made a move (Normal)"}));
    EXPECT_FALSE(gs.units[kMarines].performing);
    EXPECT_EQ(gs.action_records[0].completed, std::vector<int>{});  // nothing recorded
}

TEST(R16_01_CompletingAnAction, OnlyPileInAndConsolidationMovesAreExcluded) {
    EXPECT_FALSE(move_ends_action(MoveType::PileIn));
    EXPECT_FALSE(move_ends_action(MoveType::Consolidation));
    EXPECT_FALSE(move_ends_action(MoveType::RemainStationary));  // 09.04: not a move (no model is moved)
    for (const MoveType t : {MoveType::Normal, MoveType::Advance, MoveType::FallBack, MoveType::Charge, MoveType::Scout}) {
        EXPECT_TRUE(move_ends_action(t)) << move_type_name(t);
    }
}

TEST(R16_01_CompletingAnAction, AUnitThatLeavesTheBattlefieldDoesNotCompleteIt) {
    GameState gs = shoot_step_with({beacon(ActionUseLimit::Unlimited)});
    const UnitId copy = add_unit_copy(gs, kMarines);
    start(gs, copy);
    gs.find_unit(copy)->models.clear();  // destroyed (Rules Appendix): no longer on the battlefield
    const auto events = play_until(gs, b_turn);
    const auto ended = events_of<event::ActionNotCompleted>(events);
    ASSERT_EQ(ended.size(), 1u);
    EXPECT_EQ(ended.front().reason, "16.01: unit 3 left the battlefield");
    EXPECT_TRUE(events_of<event::ActionCompleted>(events).empty());
}

TEST(R16_01_CompletingAnAction, ABattleShockedUnitStopsPerformingIt) {
    // FAQ Q16 / 01.07: the Intercessors below half-strength, performing an action (set directly), fail their
    // battle-shock roll in the Battle-shock step (08.03): a 1 and a 1.
    GameState gs = wh40k::test::load_v1_scenario();
    gs.actions = {beacon()};
    gs.units[kMarines].models.resize(2);
    gs.units[kMarines].performing = PerformingAction{0};
    ScriptedDice dice{1, 1};
    const auto events = start_game(gs, dice);
    ASSERT_TRUE(gs.units[kMarines].battle_shocked);
    const auto ended = events_of<event::ActionNotCompleted>(events);
    ASSERT_EQ(ended.size(), 1u);
    EXPECT_EQ(ended.front().reason, "01.07: unit 1 is battle-shocked");
    EXPECT_FALSE(gs.units[kMarines].performing);
    // At the end of a turn, a battle-shocked unit doesn't complete one either.
    GameState late = shoot_step_with({beacon()});
    start(late, marines(late));
    late.units[kMarines].battle_shocked = true;
    const auto e2 = play_until(late, b_turn);
    ASSERT_EQ(events_of<event::ActionNotCompleted>(e2).size(), 1u);
    EXPECT_EQ(events_of<event::ActionNotCompleted>(e2).front().reason, "01.07: unit 1 is battle-shocked");
}

// ==== 10.04-10.07 / 15.09 After Shooting ====

TEST(R10_04_NormalShooting, AfterShootingTheUnitIsNotEligibleToStartAnActionUntilTheEndOfThePhase) {
    GameState gs = shoot_step_with({beacon()});
    apply_action(gs, Side::A, rifles(gs));
    play_until(gs, [](const GameState& g) { return g.pending && std::holds_alternative<decision::Shoot>(g.pending->kind); });
    EXPECT_TRUE(gs.units[kMarines].phase_flags.cannot_start_action);
    EXPECT_EQ(start_action_eligibility_problem(gs, gs.units[kMarines]).value_or(""),
              "10.04: unit 1 has shot this phase and is not eligible to start an action until the end of the phase");
    EXPECT_FALSE(offered(gs, marines(gs), 0));
    // The phase ends: the restriction with it.
    play_until(gs, [](const GameState& g) { return g.flow.stage == Stage::Charge; });
    EXPECT_FALSE(gs.units[kMarines].phase_flags.cannot_start_action);
}

TEST(R10_04_NormalShooting, WithoutActionsShootingRecordsNothingNew) {
    // Every game without an action plays and serializes as before M108.
    GameState gs = shoot_step_state(Side::A);
    apply_action(gs, Side::A, rifles(gs));
    EXPECT_FALSE(gs.units[kMarines].phase_flags.cannot_start_action);
    EXPECT_FALSE(Json(gs).dump().find("cannot_start_action") != std::string::npos);
}

TEST(R10_07_IndirectShooting, AfterShootingTheUnitIsNotEligibleToStartAnAction) {
    GameState gs = wh40k::test::load_v1_scenario_closer();
    for (Model& m : gs.units[kMarines].models) m.weapons[0].profiles[0].abilities.push_back(ability::IndirectFire{});
    gs.actions = {beacon()};
    start_game(gs);
    play_until(gs, [](const GameState& g) { return g.flow.stage == Stage::Shoot && turn_side(g) == Side::A; });
    ASSERT_FALSE(shooting_type_problem(gs, gs.units[kMarines], ShootingType::Indirect));
    apply_action(gs, Side::A, rifles(gs, ShootingType::Indirect));
    EXPECT_TRUE(gs.units[kMarines].phase_flags.cannot_start_action);
}

TEST(R15_09_SnapShooting, AfterSnapShootingTheUnitIsNotEligibleToStartAnActionUntilTheEndOfThePhase) {
    // 15.08 Fire Overwatch at the end of Side A's first Movement phase: the Termagants snap shoot (paced).
    GameState gs = wh40k::test::load_v1_scenario();
    gs.actions = {beacon()};
    start_game_paced(gs);
    gs.command_points[1] = 1;
    ScriptedDice none{std::vector<int>{}};
    apply_action_paced(gs, Side::A, action::StartMove{marines(gs), MoveType::RemainStationary, std::nullopt}, none);
    ASSERT_TRUE(window_pending(gs));
    apply_action_paced(gs, Side::B, action::UseStratagem{Stratagem::FireOverwatch, gants(gs), std::nullopt, std::nullopt},
                       none);
    action::Shoot snap{gants(gs), ShootingType::Snap, {}};
    for (const Model& m : gs.units[kGants].models) snap.shots.push_back(ShotDeclaration{m.id, 0, 0, marines(gs)});
    apply_action_paced(gs, Side::B, snap, none);
    EXPECT_TRUE(gs.units[kGants].phase_flags.cannot_start_action);
    EXPECT_EQ(gs.flow.stage, Stage::EndOfMovementPhase);
}

// ==== D-109: an attached unit performs an action as one unit ====

TEST(R16_01_PerformingActions, AnAttachedUnitStartsAnActionAsOneUnit) {
    GameState gs = load_scenario(repo_root() / "tests/data/scenarios/m107_attached_24x24.json", repo_root());
    ActionDefinition leaders = beacon();
    leaders.keywords = {"CHARACTER"};  // app 02.05.01: the unit has it while its leader model has it
    gs.actions = {leaders};
    wh40k::test::start_game_skipping_scouts(gs);
    play_until(gs, [](const GameState& g) { return g.flow.stage == Stage::Shoot && turn_side(g) == Side::A; });
    const Unit& legion = gs.units.front();
    ASSERT_FALSE(legion.attached.empty());
    ASSERT_TRUE(offered(gs, legion.id, 0));
    start(gs, legion.id);
    EXPECT_EQ(gs.units.front().performing, PerformingAction{0});
    EXPECT_TRUE(unit_shoot_problem(gs, gs.units.front()));
}

// ==== D-110: data and serialization ====

TEST(D110_Data, TheFixtureScenarioLoadsItsActions) {
    const GameState gs = load_scenario(repo_root() / kFixture, repo_root());
    ASSERT_EQ(gs.actions.size(), 2u);
    EXPECT_EQ(gs.actions[0].name, "Test Beacon");
    EXPECT_EQ(gs.actions[0].starts, ActionStarts::YourShootingPhase);
    EXPECT_EQ(gs.actions[0].use_limit, ActionUseLimit::OncePerTurn);
    EXPECT_EQ(gs.actions[0].completes, ActionCompletes::EndOfTurn);
    EXPECT_EQ(gs.actions[1].name, "Test Flare");
    EXPECT_EQ(gs.actions[1].use_limit, ActionUseLimit::Unlimited);
    EXPECT_EQ(gs.actions[1].completes, ActionCompletes::Immediately);
    EXPECT_EQ(gs.actions[1].keywords, std::vector<std::string>{"INFANTRY"});
    EXPECT_EQ(gs.actions[1].from_battle_round, 1);
    EXPECT_FALSE(gs.actions[1].within_objective_range);
}

TEST(D110_Data, BadActionsAreRefusedAtLoad) {
    const auto refused = [](Json action) {
        GameState gs = load_scenario(repo_root() / kFixture, repo_root());
        gs.actions.clear();
        Json state = gs;
        state["actions"] = Json::array({std::move(action)});
        try {
            (void)state.get<GameState>();
        } catch (const DataError& e) {
            return std::string(e.what());
        }
        return std::string();
    };
    EXPECT_NE(refused(Json::parse(R"({"use_limit":"OncePerTurn"})")), "");                    // no name
    EXPECT_NE(refused(Json::parse(R"({"name":"A","completes":"EndOfPhase"})")).find("D-110"), std::string::npos);
    EXPECT_NE(refused(Json::parse(R"({"name":"A","starts":"YourMovementPhase"})")).find("D-110"), std::string::npos);
    EXPECT_NE(refused(Json::parse(R"({"name":"A","use_limit":"Twice"})")).find("D-110"), std::string::npos);
    EXPECT_NE(refused(Json::parse(R"({"name":"A","from_battle_round":0})")).find("D-110"), std::string::npos);
    EXPECT_NE(refused(Json::parse(R"({"name":"A","within_objective_range":true})")).find("D-110"), std::string::npos);
    EXPECT_NE(refused(Json::parse(R"({"name":"A","extra":1})")).find("D-110"), std::string::npos);
    EXPECT_NE(refused(Json::parse(R"({"name":""})")).find("D-110"), std::string::npos);
    EXPECT_EQ(refused(Json::parse(R"({"name":"A"})")), "");
}

TEST(D110_Serialization, EveryNewFieldRoundTrips) {
    GameState gs = shoot_step_with({beacon(), beacon(ActionUseLimit::Unlimited, ActionCompletes::Immediately)});
    gs.actions[1].name = "Test Flare";
    gs.actions[1].keywords = {"INFANTRY"};
    gs.actions[1].from_battle_round = 2;
    start(gs, marines(gs));
    gs.units[kGants].phase_flags.cannot_start_action = true;
    const Json j = gs;
    EXPECT_TRUE(j.contains("actions"));
    EXPECT_TRUE(j.contains("action_records"));
    EXPECT_EQ(j.at("units").at(0).at("performing"), Json::parse(R"({"action":0})"));
    EXPECT_TRUE(j.at("units").at(0).at("turn_flags").at("started_action").get<bool>());
    EXPECT_TRUE(j.at("units").at(1).at("phase_flags").at("cannot_start_action").get<bool>());
    EXPECT_EQ(j.get<GameState>(), gs);
    // A state without actions has none of the new keys: every older file reads and writes as before.
    const Json plain = shoot_step_state(Side::A);
    for (const char* key : {"actions", "action_records", "performing", "started_action", "cannot_start_action"}) {
        EXPECT_EQ(plain.dump().find(key), std::string::npos) << key;
    }
}

TEST(D110_Serialization, TheActionAndItsEventsRoundTrip) {
    const std::vector<GameAction> actions{action::StartAction{UnitId{4}, 1}};
    for (const GameAction& a : actions) {
        EXPECT_EQ(Json(a).get<GameAction>(), a);
        EXPECT_EQ(action_name(a), "StartAction");
        EXPECT_EQ(action_rule(a), "16.01");
        EXPECT_FALSE(is_template(a));
    }
    const std::vector<GameEvent> events{event::ActionStarted{UnitId{1}, 0, "Test Beacon"},
                                        event::ActionCompleted{UnitId{1}, 0, "Test Beacon"},
                                        event::ActionNotCompleted{UnitId{1}, 0, "Test Beacon", "01.07: unit 1 is battle-shocked"}};
    for (const GameEvent& e : events) {
        EXPECT_EQ(Json(e).get<GameEvent>(), e);
        EXPECT_EQ(event_rule(e), "16.01");
    }
}

// ==== D110_Replay: tests/replays/m108_actions.json ====

namespace {

const std::filesystem::path kM108Replay = std::filesystem::path(WH40K_REPLAY_DIR) / "m108_actions.json";

// The M108 replay: the fixture (V1 with two test-only actions). Side A: the Intercessors remain stationary, start Test
// Beacon at the Shoot step (so they can't shoot or charge), every other step ends with nothing done, and the action
// completes in the End of Turn step. Side B: the Termagants remain stationary, shoot the Intercessors (Normal), and
// so can't start Test Flare (10.04); the replay stops at Side B's Shoot step after their attacks. Built inline
// (format 1) and saved through with_roll_steps (format 6). `problem`: the first refused step.
Replay m108_replay(std::string& problem) {
    Replay r;
    r.description =
        "M108 (D-110): 16.01 Performing Actions on the fixture tests/data/scenarios/m108_actions_24x24.json (V1's "
        "armies with two test-only actions: Test Beacon, once per turn, completes at the end of the turn; Test Flare, "
        "unlimited, INFANTRY, completes immediately). Side A: the Intercessors (unit 1) remain stationary and start "
        "Test Beacon at the Shoot step (not eligible to shoot or declare a charge this turn); it completes in the End "
        "of Turn step. Side B: the Termagants (unit 2) remain stationary and shoot the Intercessors (10.04: then not "
        "eligible to start an action this phase). Stops at Side B's Shoot step after the Termagants' attacks.";
    r.initial.scenario = kFixture;
    r.initial.seed = 108;
    GameState g = load_scenario(repo_root() / kFixture, repo_root());
    g.dice.seed = 108;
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
    const auto neutral_until = [&](auto done) {
        for (int i = 0; i < 400 && !failed && g.pending && !done(g); ++i) act(neutral_action(g));
    };
    act(action::StartMove{UnitId{1}, MoveType::RemainStationary, std::nullopt});
    act(action::StartAction{UnitId{1}, 0});
    neutral_until([](const GameState& s) { return s.flow.turn_in_round == 1 && s.flow.stage == Stage::MoveUnits; });
    act(action::StartMove{UnitId{2}, MoveType::RemainStationary, std::nullopt});
    if (!failed) {
        action::Shoot shot{UnitId{2}, ShootingType::Normal, {}};
        for (const Model& m : g.find_unit(UnitId{2})->models) shot.shots.push_back(ShotDeclaration{m.id, 0, 0, UnitId{1}});
        act(shot);
    }
    neutral_until([](const GameState& s) { return s.pending && std::holds_alternative<decision::Shoot>(s.pending->kind); });
    r.expect = replay_expectation(g);
    return r;
}

}  // namespace

TEST(D110_Replay, TheActionStartsAndCompletesInTheReplay) {
    const Replay saved = load_replay(kM108Replay);
    EXPECT_EQ(saved.format, kReplayFormatPreBattle);  // no format bump (D-110 part 6)
    const ReplayResult run = run_replay(saved, repo_root());
    ASSERT_TRUE(run.ok()) << "step " << *run.failed_step << ": " << run.reasons.front();
    EXPECT_EQ(replay_expectation(run.final_state), saved.expect);
    const auto started = events_of<event::ActionStarted>(run.events);
    const auto completed = events_of<event::ActionCompleted>(run.events);
    ASSERT_EQ(started.size(), 1u);
    ASSERT_EQ(completed.size(), 1u);
    EXPECT_EQ(completed.front(), (event::ActionCompleted{UnitId{1}, 0, "Test Beacon"}));
    EXPECT_EQ(run.final_state.action_records[0].completed, (std::vector<int>{1, 0}));
    EXPECT_EQ(run.final_state.pending, (PendingDecision{Side::B, decision::Shoot{}}));
    const Unit& gants_unit = *run.final_state.find_unit(UnitId{2});
    EXPECT_TRUE(gants_unit.phase_flags.selected_to_shoot);
    EXPECT_TRUE(gants_unit.phase_flags.cannot_start_action);
    EXPECT_TRUE(startable_actions(run.final_state, Side::B).empty());
    std::string problem;
    const Replay again = m108_replay(problem);
    EXPECT_TRUE(problem.empty()) << problem;
    // M112 (D-114): both as format 7 (the file stays format 6, converted at load).
    EXPECT_EQ(Json(with_roll_steps(again, repo_root())).dump(2), Json(with_roll_steps(saved, repo_root())).dump(2));
}

// Writes tests/replays/m108_actions.json. Run on purpose only:
//   wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D110_Replay.DISABLED_RegenerateM108Replay
TEST(D110_Replay, DISABLED_RegenerateM108Replay) {
    std::string problem;
    const Replay r = m108_replay(problem);
    ASSERT_TRUE(problem.empty()) << problem << " (after " << r.steps.size() << " steps)";
    const Replay paced = with_roll_steps(r, repo_root());
    const ReplayResult run = run_replay(paced, repo_root());
    ASSERT_TRUE(run.ok()) << "step " << *run.failed_step << ": " << run.reasons.front();
    save_replay(paced, kM108Replay);
}
