// M120 (D-122): the mission pack's actions (docs/gdmissions/missions/) on top of 16.01 (M108, D-110): a subject selected
// as the unit starts the action (that objective, that terrain area, the selected enemy unit), the cards' UNITS (kind,
// home objective, operation markers, territory, deployment zone, tags), USE LIMIT's "a different objective each",
// COMPLETES' conditions (the unit controls that objective, 14.02; no enemy units within that terrain area),
// RESTRICTIONS, and the EFFECTs' tags and operation markers (D-121), with Sensor Sweep's marker removal as its player's
// decision in the End of Turn step. The twelve card actions are the fixture's "actions" block
// (tests/data/scenarios/m120_card_actions_44x60.json: Hammer and Anvil, Side B the Attacker in the north).

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include "core/data/datasheet.hpp"
#include "core/data/load_error.hpp"
#include "core/data/scenario_loader.hpp"
#include "core/engine/engine.hpp"
#include "core/engine/mission_state.hpp"
#include "core/engine/replay.hpp"
#include "core/model/keywords.hpp"
#include "core/rules/unit_actions.hpp"
#include "core/serialization/engine_json.hpp"
#include "core/serialization/json.hpp"
#include "core/state/battlefield_roles.hpp"
#include "core/state/mission_queries.hpp"
#include "core/state/objectives.hpp"
#include "core/state/queries.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using wh40k::test::decider;
using wh40k::test::events_of;
using wh40k::test::in;
using wh40k::test::neutral_action;
using wh40k::test::repo_root;
using wh40k::test::skip_scout_moves;
using Json = nlohmann::json;

namespace {

constexpr const char* kFixture = "tests/data/scenarios/m120_card_actions_44x60.json";

// The fixture's objectives and terrain areas (file order).
constexpr std::uint32_t kCentre = 0;   // central objective at (22", 30"), 12" across; terrain area 0
constexpr std::uint32_t kAHome = 1;    // Side A's home objective at (22", 6"); terrain area 1
constexpr std::uint32_t kNeRuin = 4;   // terrain area 4: 30"-40" x 36"-42", in Side B's territory
constexpr std::uint32_t kSwRuin = 3;   // terrain area 3: 4"-14" x 18"-24", in Side A's territory
constexpr std::uint32_t kECraters = 8; // terrain area 8: a 5" circle at (40.5", 30"), across the territory line

MissionSubject objective(std::uint32_t i) { return objective_subject(i); }
MissionSubject area(std::uint32_t i) { return area_subject(i); }

GameState fixture() { return load_scenario(repo_root() / kFixture, repo_root()); }

std::size_t action_index(const GameState& gs, const std::string& name) {
    for (std::size_t i = 0; i < gs.actions.size(); ++i) {
        if (gs.actions[i].name == name) return i;
    }
    ADD_FAILURE() << "no action " << name;
    return 0;
}

// The first unit of `side` with this datasheet name (the fixture's armies: Side A Chaos Space Marines, Side B Tyranids).
UnitId unit_named(const GameState& gs, Side side, const std::string& name, int nth = 0) {
    for (const Unit& u : gs.units) {
        if (u.side == side && u.name == name && nth-- == 0) return u.id;
    }
    ADD_FAILURE() << "no unit " << name;
    return UnitId{0};
}

// Starts the game and sets every unit up with the engine's proposal, skips the scout moves, then plays neutral answers
// (remain stationary, end each step) to `side`'s Shoot step in battle round 1.
GameState shoot_step(Side side = Side::A) {
    GameState gs = fixture();
    (void)start_game(gs);
    for (int guard = 0; guard < 64 && gs.pending && std::holds_alternative<decision::DeployUnits>(gs.pending->kind);
         ++guard) {
        (void)apply_action(gs, gs.pending->side, legal_actions(gs, gs.pending->side).front());
    }
    (void)skip_scout_moves(gs);
    wh40k::test::play_neutral_until(gs, [side](const GameState& g) {
        return g.flow.stage == Stage::Shoot && turn_side(g) == side;
    });
    EXPECT_EQ(gs.flow.stage, Stage::Shoot);
    return gs;
}

// Moves every model of the unit by hand into a block of rows of five centred on (x", y"), 0.25" apart.
void put(GameState& gs, UnitId id, float x_in, float y_in) {
    Unit* u = gs.find_unit(id);
    ASSERT_NE(u, nullptr);
    float size = 0.0f;
    for (const Model& m : u->models) size = std::max({size, m.base.diameter_mm, m.base.length_mm});
    const float step = size + in(0.25f);
    const std::size_t n = u->models.size();
    const std::size_t cols = std::min<std::size_t>(n, 5);
    const std::size_t rows = (n + 4) / 5;
    for (std::size_t i = 0; i < n; ++i) {
        const float dx = (static_cast<float>(i % 5) - static_cast<float>(cols - 1) / 2.0f) * step;
        const float dy = (static_cast<float>(i / 5) - static_cast<float>(rows - 1) / 2.0f) * step;
        u->models[i].position = Position{in(x_in) + dx, in(y_in) + dy, 0.0f};
    }
}

std::optional<std::string> problem(const GameState& gs, UnitId unit, const std::string& name,
                                   std::optional<MissionSubject> subject) {
    const ValidationResult v =
        validate_action(gs, decider(gs), action::StartAction{unit, action_index(gs, name), subject});
    if (v.ok()) return std::nullopt;
    return v.reasons.front();
}

bool offered(const GameState& gs, UnitId unit, const std::string& name, std::optional<MissionSubject> subject) {
    const std::vector<GameAction> legal = legal_actions(gs, decider(gs));
    return std::find(legal.begin(), legal.end(),
                     GameAction{action::StartAction{unit, action_index(gs, name), subject}}) != legal.end();
}

std::vector<GameEvent> start(GameState& gs, UnitId unit, const std::string& name, std::optional<MissionSubject> subject) {
    const GameAction a = action::StartAction{unit, action_index(gs, name), subject};
    const ValidationResult v = validate_action(gs, decider(gs), a);
    EXPECT_TRUE(v.ok()) << v.reasons.front();
    if (!v.ok()) return {};
    return apply_action(gs, decider(gs), a);
}

bool has(const std::optional<std::string>& reason, const std::string& part) {
    return reason && reason->find(part) != std::string::npos;
}

// Neutral answers to the end of the current turn (the next turn's first decision); RemoveOperationMarker answered with
// `marker`. The events on the way.
std::vector<GameEvent> to_next_turn(GameState& gs, std::size_t marker = 0) {
    std::vector<GameEvent> all;
    const int turn = battle_turn(gs);
    for (int guard = 0; guard < 400 && gs.pending && battle_turn(gs) == turn; ++guard) {
        GameAction a = neutral_action(gs);
        if (const auto* d = std::get_if<decision::RemoveOperationMarker>(&gs.pending->kind)) {
            a = action::RemoveOperationMarker{d->unit, marker};
        }
        auto e = apply_action(gs, decider(gs), a);
        all.insert(all.end(), e.begin(), e.end());
    }
    return all;
}

// Neutral answers until the End of Turn step's RemoveOperationMarker decision (or the next turn).
void to_marker_decision(GameState& gs) {
    const int turn = battle_turn(gs);
    for (int guard = 0; guard < 400 && gs.pending && battle_turn(gs) == turn &&
                        !std::holds_alternative<decision::RemoveOperationMarker>(gs.pending->kind);
         ++guard) {
        (void)apply_action(gs, decider(gs), neutral_action(gs));
    }
}

template <typename E, typename Pred>
std::size_t count_events(const std::vector<GameEvent>& events, Pred pred) {
    std::size_t n = 0;
    for (const E& e : events_of<E>(events)) n += pred(e) ? 1 : 0;
    return n;
}

}  // namespace

// ==== The fixture ====

TEST(D122_Data, TheFixtureHoldsTheTwelveCardActions) {
    const GameState gs = fixture();
    ASSERT_EQ(gs.actions.size(), 12u);
    for (const char* name : {"Cleanse", "Plunder", "Extract Intelligence", "Triangulate", "Surveil the Foe",
                             "Sensor Sweep", "Sabotage", "Secure Asset", "Vanguard Operation", "Maintain Control",
                             "Booby Trap", "Decoy"}) {
        EXPECT_LT(action_index(gs, name), gs.actions.size()) << name;
    }
    ASSERT_TRUE(gs.mission && gs.mission->state);
    EXPECT_EQ(home_objective(gs, Side::A), std::optional<std::size_t>{kAHome});
    EXPECT_EQ(objectives_of_kind(gs, ObjectiveKind::Central), std::vector<std::size_t>{kCentre});
    EXPECT_EQ(attacker_side(gs), std::optional<Side>{Side::B});
}

// ==== Cleanse (secondary) ====

TEST(MC_Cleanse, AUnitWithinRangeOfAnObjectiveExcludingItsHomeObjective) {
    GameState gs = shoot_step();
    const UnitId lord = unit_named(gs, Side::A, "Chaos Lord");
    put(gs, lord, 22, 30);
    EXPECT_TRUE(offered(gs, lord, "Cleanse", objective(kCentre)));
    EXPECT_TRUE(has(problem(gs, lord, "Cleanse", std::nullopt), "needs its subject"));
    EXPECT_TRUE(has(problem(gs, lord, "Cleanse", objective(kAHome)), "is not within range"));
    put(gs, lord, 22, 6);
    EXPECT_TRUE(has(problem(gs, lord, "Cleanse", objective(kAHome)), "excludes your home objective"));
    EXPECT_FALSE(offered(gs, lord, "Cleanse", objective(kAHome)));
}

TEST(MC_Cleanse, EachUnitThatStartsItThisPhaseNeedsADifferentObjective) {
    GameState gs = shoot_step();
    const UnitId lord = unit_named(gs, Side::A, "Chaos Lord");
    const UnitId havocs = unit_named(gs, Side::A, "Havocs");
    put(gs, lord, 20, 30);
    put(gs, havocs, 24, 32);
    start(gs, lord, "Cleanse", objective(kCentre));
    ASSERT_EQ(gs.action_records[0].subjects_this_phase.size(), 1u);
    EXPECT_TRUE(has(problem(gs, havocs, "Cleanse", objective(kCentre)), "must have a different objective"));
    EXPECT_FALSE(offered(gs, havocs, "Cleanse", objective(kCentre)));
    // The phase ends: the record is cleared.
    (void)apply_action(gs, Side::A, action::EndShootStep{});
    EXPECT_TRUE(gs.action_records[0].subjects_this_phase.empty());
}

TEST(MC_Cleanse, CompletesAtTheEndOfTheTurnIfTheUnitIsControllingThatObjective) {
    GameState gs = shoot_step();
    const UnitId lord = unit_named(gs, Side::A, "Chaos Lord");
    put(gs, lord, 22, 30);
    start(gs, lord, "Cleanse", objective(kCentre));
    ASSERT_TRUE(gs.find_unit(lord)->performing);
    EXPECT_EQ(gs.find_unit(lord)->performing->subject, std::optional<MissionSubject>{objective(kCentre)});
    const auto events = to_next_turn(gs);
    ASSERT_EQ(events_of<event::ActionCompleted>(events).size(), 1u);
    EXPECT_TRUE(has_tag(gs, "cleansed", objective(kCentre), Side::A));
    EXPECT_EQ(tags_named(gs, "cleansed", Side::A, SubjectKind::Objective).size(), 1u);
    EXPECT_EQ(units_completed_action(gs, Side::A, action_index(gs, "Cleanse"), WhichTurn::Previous),
              std::vector<UnitId>{lord});
}

TEST(MC_Cleanse, DoesNotCompleteIfTheEnemyControlsThatObjective) {
    GameState gs = shoot_step();
    const UnitId lord = unit_named(gs, Side::A, "Chaos Lord");
    const UnitId gants = unit_named(gs, Side::B, "Termagants");
    put(gs, lord, 18.5f, 26);
    put(gs, gants, 22, 35.5f);  // within range of the Centre too, more than 2" away: OC 2 models
    start(gs, lord, "Cleanse", objective(kCentre));
    const auto events = to_next_turn(gs);
    EXPECT_TRUE(events_of<event::ActionCompleted>(events).empty());
    const auto not_done = events_of<event::ActionNotCompleted>(events);
    ASSERT_EQ(not_done.size(), 1u);
    EXPECT_NE(not_done[0].reason.find("14.02"), std::string::npos) << not_done[0].reason;
    EXPECT_FALSE(has_tag(gs, "cleansed", objective(kCentre)));
}

// ==== Plunder (secondary) ====

TEST(MC_Plunder, ATerrainAreaNotWithinYourTerritoryIsPlunderedImmediately) {
    GameState gs = shoot_step();
    const UnitId lord = unit_named(gs, Side::A, "Chaos Lord");
    const UnitId havocs = unit_named(gs, Side::A, "Havocs");
    put(gs, lord, 9, 21);  // the south-west ruin, in Side A's territory
    EXPECT_TRUE(has(problem(gs, lord, "Plunder", area(kSwRuin)), "is within your territory"));
    put(gs, lord, 35, 39);  // the north-east ruin, in Side B's territory
    const auto events = start(gs, lord, "Plunder", area(kNeRuin));
    EXPECT_EQ(events_of<event::ActionCompleted>(events).size(), 1u);
    const auto tags = events_of<event::TagAdded>(events);
    ASSERT_EQ(tags.size(), 1u);
    EXPECT_EQ(tags[0].tag.name, "plundered");
    EXPECT_EQ(tags[0].tag.subject, area(kNeRuin));
    EXPECT_FALSE(gs.find_unit(lord)->performing);
    // Once per turn.
    put(gs, havocs, 33, 39);
    EXPECT_TRUE(has(problem(gs, havocs, "Plunder", area(kNeRuin)), "once per turn"));
}

// ==== Extract Intelligence (Gather Intel) ====

TEST(MC_GatherIntel, ExtractIntelligenceFromTheSecondRoundAtAnObjectiveWithoutYourMarkers) {
    GameState gs = shoot_step();
    const UnitId lord = unit_named(gs, Side::A, "Chaos Lord");
    put(gs, lord, 22, 30);
    EXPECT_TRUE(has(problem(gs, lord, "Extract Intelligence", objective(kCentre)), "from battle round 2"));
    gs.flow.battle_round = 2;
    EXPECT_TRUE(offered(gs, lord, "Extract Intelligence", objective(kCentre)));
    (void)place_operation_marker(gs, Side::A, objective(kCentre));
    EXPECT_TRUE(has(problem(gs, lord, "Extract Intelligence", objective(kCentre)), "has one of your operation markers"));
    // The opponent's marker doesn't stop it.
    (void)remove_operation_marker(gs, 0);
    (void)place_operation_marker(gs, Side::B, objective(kCentre));
    start(gs, lord, "Extract Intelligence", objective(kCentre));
    const auto events = to_next_turn(gs);
    ASSERT_EQ(events_of<event::ActionCompleted>(events).size(), 1u);
    const auto placed = events_of<event::OperationMarkerPlaced>(events);
    ASSERT_EQ(placed.size(), 1u);
    EXPECT_EQ(placed[0].marker.owner, Side::A);
    EXPECT_EQ(placed[0].marker.place, objective(kCentre));
    EXPECT_EQ(markers_within_range_of(gs, kCentre, Side::A).size(), 1u);
}

// ==== Triangulate (Triangulation) ====

TEST(MC_Triangulation, TriangulateTagsTheObjectiveAndPlacesAMarkerOncePerTurn) {
    GameState gs = shoot_step();
    gs.flow.battle_round = 2;
    const UnitId lord = unit_named(gs, Side::A, "Chaos Lord");
    const UnitId havocs = unit_named(gs, Side::A, "Havocs");
    put(gs, lord, 20, 30);
    put(gs, havocs, 24, 32);
    start(gs, lord, "Triangulate", objective(kCentre));
    EXPECT_TRUE(has(problem(gs, havocs, "Triangulate", objective(kCentre)), "once per turn"));
    const auto events = to_next_turn(gs);
    ASSERT_EQ(events_of<event::ActionCompleted>(events).size(), 1u);
    EXPECT_TRUE(has_tag(gs, "triangulated", objective(kCentre), Side::A));
    EXPECT_EQ(markers_on_battlefield(gs, Side::A), 1);
}

// ==== Surveil the Foe ====

TEST(MC_SurveilTheFoe, AnEnemyUnitWithin18AndVisibleIsSurveilledUntilTheEndOfTheTurn) {
    GameState gs = shoot_step();
    const UnitId lord = unit_named(gs, Side::A, "Chaos Lord");
    const UnitId havocs = unit_named(gs, Side::A, "Havocs");
    const UnitId tyrant = unit_named(gs, Side::B, "Hive Tyrant");
    // In front of Side A's army (06.01: the models of other units block visibility).
    put(gs, lord, 22, 19);
    put(gs, havocs, 16, 19.5f);
    put(gs, tyrant, 22, 40);  // ~19" away
    EXPECT_TRUE(has(problem(gs, lord, "Surveil the Foe", unit_subject(tyrant)), "is not within 18"));
    put(gs, tyrant, 30, 26);  // ~9" away, in the open
    EXPECT_TRUE(offered(gs, lord, "Surveil the Foe", unit_subject(tyrant)));
    EXPECT_TRUE(has(problem(gs, lord, "Surveil the Foe", unit_subject(havocs)), "needs an enemy unit"));
    const auto events = start(gs, lord, "Surveil the Foe", unit_subject(tyrant));
    EXPECT_EQ(events_of<event::ActionCompleted>(events).size(), 1u);
    const MissionTag* tag = find_tag(gs, "surveilled", unit_subject(tyrant), Side::A);
    ASSERT_NE(tag, nullptr);
    EXPECT_EQ(tag->lifetime, TagLifetime::EndOfTurn);
    EXPECT_TRUE(has(problem(gs, havocs, "Surveil the Foe", unit_subject(tyrant)), "has already been surveilled"));
    const auto later = to_next_turn(gs);
    EXPECT_EQ(count_events<event::TagRemoved>(later, [](const event::TagRemoved& r) { return r.expired; }), 1u);
    EXPECT_FALSE(has_tag(gs, "surveilled", unit_subject(tyrant)));
}

// ==== Sensor Sweep (Extract Relic, Locate and Deny) ====

TEST(MC_ExtractRelic, SensorSweepNeedsACentralObjectiveAndNotOnlyOneMarker) {
    GameState gs = shoot_step();
    const UnitId lord = unit_named(gs, Side::A, "Chaos Lord");
    put(gs, lord, 22, 6);
    EXPECT_TRUE(has(problem(gs, lord, "Sensor Sweep", objective(kAHome)), "needs a central objective"));
    put(gs, lord, 22, 30);
    EXPECT_TRUE(offered(gs, lord, "Sensor Sweep", objective(kCentre)));  // no marker on the battlefield
    (void)place_operation_marker(gs, Side::B, area(kNeRuin));
    EXPECT_TRUE(has(problem(gs, lord, "Sensor Sweep", objective(kCentre)), "only one operation marker"));
    (void)place_operation_marker(gs, Side::A, objective(kCentre));
    EXPECT_TRUE(offered(gs, lord, "Sensor Sweep", objective(kCentre)));
}

TEST(MC_ExtractRelic, SensorSweepRemovesTheMarkerItsPlayerSelectsAtTheEndOfTheTurn) {
    GameState gs = shoot_step();
    const UnitId lord = unit_named(gs, Side::A, "Chaos Lord");
    put(gs, lord, 22, 30);
    (void)place_operation_marker(gs, Side::B, area(kNeRuin));
    (void)place_operation_marker(gs, Side::B, objective(kCentre));
    start(gs, lord, "Sensor Sweep", objective(kCentre));
    to_marker_decision(gs);
    ASSERT_TRUE(gs.pending);
    const auto* d = std::get_if<decision::RemoveOperationMarker>(&gs.pending->kind);
    ASSERT_NE(d, nullptr);
    EXPECT_EQ(gs.pending->side, Side::A);
    EXPECT_EQ(d->unit, lord);
    const std::vector<GameAction> legal = legal_actions(gs, Side::A);
    ASSERT_EQ(legal.size(), 2u);
    EXPECT_FALSE(validate_action(gs, Side::A, action::RemoveOperationMarker{lord, 2}).ok());
    const auto events = apply_action(gs, Side::A, action::RemoveOperationMarker{lord, 1});
    ASSERT_EQ(events_of<event::ActionCompleted>(events).size(), 1u);
    const auto removed = events_of<event::OperationMarkerRemoved>(events);
    ASSERT_EQ(removed.size(), 1u);
    EXPECT_EQ(removed[0].marker.place, objective(kCentre));
    EXPECT_EQ(markers_on_battlefield(gs), 1);
    EXPECT_FALSE(gs.pending && std::holds_alternative<decision::RemoveOperationMarker>(gs.pending->kind));
}

TEST(MC_ExtractRelic, SensorSweepWithNoMarkerLeftCompletesAndRemovesNone) {
    GameState gs = shoot_step();
    const UnitId lord = unit_named(gs, Side::A, "Chaos Lord");
    put(gs, lord, 22, 30);
    start(gs, lord, "Sensor Sweep", objective(kCentre));
    const auto events = to_next_turn(gs);
    EXPECT_EQ(events_of<event::ActionCompleted>(events).size(), 1u);
    EXPECT_TRUE(events_of<event::OperationMarkerRemoved>(events).empty());
}

TEST(MC_LocateAndDeny, SensorSweepIsNotCompletedWithoutControl) {
    GameState gs = shoot_step();
    const UnitId lord = unit_named(gs, Side::A, "Chaos Lord");
    const UnitId gants = unit_named(gs, Side::B, "Termagants");
    put(gs, lord, 18.5f, 26);
    put(gs, gants, 22, 35.5f);
    (void)place_operation_marker(gs, Side::B, area(kNeRuin));
    (void)place_operation_marker(gs, Side::B, objective(kCentre));
    start(gs, lord, "Sensor Sweep", objective(kCentre));
    const auto events = to_next_turn(gs);  // no RemoveOperationMarker decision: the action doesn't complete
    EXPECT_EQ(events_of<event::ActionNotCompleted>(events).size(), 1u);
    EXPECT_EQ(markers_on_battlefield(gs), 2);
}

// ==== Sabotage, Secure Asset ====

TEST(MC_Sabotage, EachUnitAtADifferentObjectiveCommitsSabotageIfItControlsIt) {
    GameState gs = shoot_step();
    const UnitId lord = unit_named(gs, Side::A, "Chaos Lord");
    const UnitId havocs = unit_named(gs, Side::A, "Havocs");
    put(gs, lord, 20, 30);
    put(gs, havocs, 24, 32);
    start(gs, lord, "Sabotage", objective(kCentre));
    EXPECT_TRUE(has(problem(gs, havocs, "Sabotage", objective(kCentre)), "different objective"));
    (void)to_next_turn(gs);
    EXPECT_EQ(units_completed_action(gs, Side::A, action_index(gs, "Sabotage"), WhichTurn::Previous),
              std::vector<UnitId>{lord});
}

TEST(MC_SecureAsset, OncePerTurnAtAnObjectiveThatIsNotYourHome) {
    GameState gs = shoot_step();
    const UnitId lord = unit_named(gs, Side::A, "Chaos Lord");
    put(gs, lord, 22, 6);
    EXPECT_TRUE(has(problem(gs, lord, "Secure Asset", objective(kAHome)), "excludes your home objective"));
    put(gs, lord, 22, 30);
    start(gs, lord, "Secure Asset", objective(kCentre));
    const auto events = to_next_turn(gs);
    EXPECT_EQ(events_of<event::ActionCompleted>(events).size(), 1u);
}

// ==== Vanguard Operation ====

TEST(MC_VanguardOperation, ATerrainAreaInTheOpponentsTerritoryWithNoEnemyUnitsWithinIt) {
    GameState gs = shoot_step();
    const UnitId lord = unit_named(gs, Side::A, "Chaos Lord");
    put(gs, lord, 9, 21);
    EXPECT_TRUE(has(problem(gs, lord, "Vanguard Operation", area(kSwRuin)), "not within your opponent's territory"));
    put(gs, lord, 40.5f, 31);  // the east craters: partly in Side B's territory (D-120's within)
    start(gs, lord, "Vanguard Operation", area(kECraters));
    const auto events = to_next_turn(gs);
    EXPECT_EQ(events_of<event::ActionCompleted>(events).size(), 1u);
}

TEST(MC_VanguardOperation, AnEnemyUnitWithinThatTerrainAreaStopsIt) {
    GameState gs = shoot_step();
    const UnitId lord = unit_named(gs, Side::A, "Chaos Lord");
    const UnitId tyrant = unit_named(gs, Side::B, "Hive Tyrant");
    put(gs, lord, 31, 39);
    put(gs, tyrant, 37, 40);  // within the same ruin, more than 2" away
    start(gs, lord, "Vanguard Operation", area(kNeRuin));
    const auto events = to_next_turn(gs);
    const auto not_done = events_of<event::ActionNotCompleted>(events);
    ASSERT_EQ(not_done.size(), 1u);
    EXPECT_NE(not_done[0].reason.find("no enemy units are within"), std::string::npos) << not_done[0].reason;
}

// ==== Maintain Control (Vital Link) ====

TEST(MC_VitalLink, MaintainControlPlacesAMarkerOnTheCentralObjective) {
    GameState gs = shoot_step();
    const UnitId lord = unit_named(gs, Side::A, "Chaos Lord");
    put(gs, lord, 22, 6);
    EXPECT_TRUE(has(problem(gs, lord, "Maintain Control", objective(kAHome)), "needs a central objective"));
    put(gs, lord, 22, 30);
    start(gs, lord, "Maintain Control", objective(kCentre));
    (void)to_next_turn(gs);
    EXPECT_EQ(markers_within_range_of(gs, kCentre, Side::A).size(), 1u);
}

// ==== Booby Trap (Death Trap) ====

TEST(MC_DeathTrap, BoobyTrapAnObjectiveOrAnAreaOutsideYourZoneNotYetTrapped) {
    GameState gs = shoot_step();
    const UnitId lord = unit_named(gs, Side::A, "Chaos Lord");
    const UnitId havocs = unit_named(gs, Side::A, "Havocs");
    put(gs, lord, 22, 6);  // Side A's home objective, within its deployment zone
    EXPECT_TRUE(has(problem(gs, lord, "Booby Trap", area(kAHome)), "within your deployment zone"));
    put(gs, lord, 22, 30);  // the Centre: an objective (and a terrain area)
    const auto events = start(gs, lord, "Booby Trap", area(kCentre));
    EXPECT_EQ(events_of<event::ActionCompleted>(events).size(), 1u);
    EXPECT_TRUE(has_tag(gs, "trapped", area(kCentre), Side::A));
    EXPECT_EQ(markers_within_area(gs, kCentre, Side::A).size(), 1u);
    // A different terrain area each this phase; and not one you have trapped.
    put(gs, havocs, 24, 32);
    EXPECT_TRUE(has(problem(gs, havocs, "Booby Trap", area(kCentre)), "already trapped"));
    put(gs, havocs, 34, 38.6f);
    start(gs, havocs, "Booby Trap", area(kNeRuin));
    EXPECT_EQ(tags_named(gs, "trapped", Side::A, SubjectKind::TerrainArea, true).size(), 2u);
}

// ==== Decoy (Smoke and Mirrors) ====

TEST(MC_SmokeAndMirrors, DecoyAnObjectiveThatIsNotDecoyed) {
    GameState gs = shoot_step();
    const UnitId lord = unit_named(gs, Side::A, "Chaos Lord");
    put(gs, lord, 22, 30);
    start(gs, lord, "Decoy", objective(kCentre));
    (void)to_next_turn(gs);
    EXPECT_TRUE(has_tag(gs, "decoyed", objective(kCentre), Side::A));
    EXPECT_EQ(markers_within_range_of(gs, kCentre, Side::A).size(), 1u);
    // Side A's next Shoot step: the Centre is decoyed.
    wh40k::test::play_neutral_until(gs, [](const GameState& g) {
        return g.flow.stage == Stage::Shoot && turn_side(g) == Side::A;
    });
    put(gs, lord, 22, 30);
    EXPECT_TRUE(has(problem(gs, lord, "Decoy", objective(kCentre)), "already decoyed"));
}

// ==== The card's player ====

TEST(R16_01_PerformingActions, ACardsActionIsOnlyItsPlayers) {
    GameState gs = shoot_step();
    const UnitId lord = unit_named(gs, Side::A, "Chaos Lord");
    put(gs, lord, 22, 30);
    gs.actions[action_index(gs, "Cleanse")].side = Side::B;
    EXPECT_TRUE(has(problem(gs, lord, "Cleanse", objective(kCentre)), "other player's card"));
    gs.actions[action_index(gs, "Cleanse")].side = Side::A;
    EXPECT_TRUE(offered(gs, lord, "Cleanse", objective(kCentre)));
}

TEST(R16_01_PerformingActions, AnActionWithoutASubjectTakesNone) {
    GameState gs = shoot_step();
    const UnitId lord = unit_named(gs, Side::A, "Chaos Lord");
    ActionDefinition plain;
    plain.name = "Test Beacon";
    gs.actions.push_back(plain);
    EXPECT_TRUE(offered(gs, lord, "Test Beacon", std::nullopt));
    EXPECT_TRUE(has(problem(gs, lord, "Test Beacon", objective(kCentre)), "has no subject"));
}

TEST(R16_01_PerformingActions, TheStartingRulesStillComeFirst) {
    GameState gs = shoot_step();
    const UnitId lord = unit_named(gs, Side::A, "Chaos Lord");
    put(gs, lord, 22, 30);
    gs.find_unit(lord)->battle_shocked = true;
    EXPECT_TRUE(has(problem(gs, lord, "Cleanse", objective(kCentre)), "01.07"));
}

// ==== Data ====

TEST(D122_Data, BadCardActionsAreRefused) {
    const Json base = read_json_file(repo_root() / kFixture);
    const auto refused = [&base](const std::function<void(Json&)>& edit) -> std::string {
        Json j = base;
        edit(j);
        try {
            const DatasheetResolver sheets = [](const std::string& f) { return load_datasheet(repo_root() / f); };
            const JsonFileResolver files = [](const std::string& f) { return read_json_file(repo_root() / f); };
            (void)build_game_state(j, sheets, files);
        } catch (const DataError& e) {
            return e.what();
        }
        return "";
    };
    const auto with = [](Json& j, std::size_t i, const char* key, Json value) { j["actions"][i][key] = std::move(value); };
    EXPECT_NE(refused([&](Json& j) { with(j, 0, "subject", "Somewhere"); }).find("D-122"), std::string::npos);
    EXPECT_NE(refused([&](Json& j) { with(j, 4, "enemy_within_in", 0); }).find("enemy_within_in"), std::string::npos);
    EXPECT_NE(refused([&](Json& j) { with(j, 5, "completes", "Immediately"); }).find("D-122"), std::string::npos);
    EXPECT_NE(refused([&](Json& j) { with(j, 1, "objective_kind", "central"); }).find("objective subject"),
              std::string::npos);
    EXPECT_NE(refused([&](Json& j) { j["mission"].erase("mission_state"); }).find("mission state"), std::string::npos);
    const std::string no_map = refused([&](Json& j) {
        j.erase("deployment_map");
        j.erase("attacker");
        for (const char* s : {"A", "B"}) j["sides"][s]["deployment_zone"] = {{"edge", s[0] == 'A' ? "south" : "north"}, {"depth_in", 12}};
    });
    EXPECT_NE(no_map.find("territory condition needs a deployment map"), std::string::npos) << no_map;
    EXPECT_NE(refused([&](Json& j) { with(j, 0, "side", "C"); }).find("D-122"), std::string::npos);
    EXPECT_NE(refused([&](Json& j) { j["actions"].push_back(j["actions"][0]); }).find("repeats the name"),
              std::string::npos);
    // The same name on each player's card is fine.
    EXPECT_EQ(refused([&](Json& j) {
                  Json second = j["actions"][5];
                  j["actions"][5]["side"] = "A";
                  second["side"] = "B";
                  j["actions"].push_back(second);
              }),
              "");
}

// ==== Serialization ====

TEST(D122_Json, CardFieldsRoundTripAndAnM108ActionWritesOnlyItsKeys) {
    const GameState gs = fixture();
    for (const ActionDefinition& a : gs.actions) {
        const Json j = a;
        EXPECT_EQ(j.get<ActionDefinition>(), a) << a.name;
    }
    ActionDefinition plain;
    plain.name = "Test Beacon";
    const Json j = plain;
    EXPECT_EQ(j.size(), 8u) << j.dump();  // M108's eight keys
    ActionRecord rec;
    rec.started_this_turn = {1};
    rec.completed = {0};
    EXPECT_FALSE(Json(rec).contains("subjects_this_phase"));
    rec.subjects_this_phase.push_back({0, objective(kCentre)});
    EXPECT_EQ(Json(rec).get<ActionRecord>(), rec);
    PerformingAction p{3, std::nullopt};
    EXPECT_FALSE(Json(p).contains("subject"));
    p.subject = area(kNeRuin);
    EXPECT_EQ(Json(p).get<PerformingAction>(), p);
}

TEST(D122_Json, TheNewActionsAndDecisionRoundTrip) {
    const std::vector<GameAction> actions{GameAction{action::StartAction{UnitId{2}, 0, std::nullopt}},
                                          GameAction{action::StartAction{UnitId{2}, 4, unit_subject(UnitId{10})}},
                                          GameAction{action::RemoveOperationMarker{UnitId{2}, 1}}};
    for (const GameAction& a : actions) {
        const Json j = a;
        EXPECT_EQ(j.get<GameAction>(), a) << j.dump();
    }
    EXPECT_FALSE(Json(GameAction{action::StartAction{UnitId{2}, 0, std::nullopt}}).contains("subject"));
    const PendingDecision d{Side::A, decision::RemoveOperationMarker{UnitId{2}, 5}};
    EXPECT_EQ(Json(d).get<PendingDecision>(), d);
}

TEST(D122_Json, AGameMidActionRoundTrips) {
    GameState gs = shoot_step();
    const UnitId lord = unit_named(gs, Side::A, "Chaos Lord");
    const UnitId havocs = unit_named(gs, Side::A, "Havocs");
    put(gs, lord, 22, 30);
    put(gs, havocs, 34, 38.6f);
    start(gs, lord, "Cleanse", objective(kCentre));
    start(gs, havocs, "Booby Trap", area(kNeRuin));
    const Json j = gs;
    EXPECT_EQ(j.get<GameState>(), gs);
    to_marker_decision(gs);
    EXPECT_EQ(Json(gs).get<GameState>(), gs);
}

// ==== D122_Replay: tests/replays/m120_mission_actions.json ====

namespace {

std::filesystem::path m120_path() { return repo_root() / "tests/replays/m120_mission_actions.json"; }

// Side A's Shoot step on the fixture with units moved by hand (state form), seed 120: the Chaos Lord and the Hive
// Tyrant on the Centre (more than 2" apart), the Havocs in the north-east ruin, the first Legionaries in the east craters,
// the second Legionaries 6" from the Screamer-killer in the open.
GameState m120_initial() {
    GameState gs = shoot_step();
    gs.dice = DiceState{120, 0};
    put(gs, unit_named(gs, Side::A, "Chaos Lord"), 19.5f, 30);
    put(gs, unit_named(gs, Side::A, "Havocs"), 34, 38.6f);
    put(gs, unit_named(gs, Side::A, "Legionaries", 0), 40.5f, 31);
    put(gs, unit_named(gs, Side::A, "Legionaries", 1), 17, 12);
    put(gs, unit_named(gs, Side::B, "Hive Tyrant"), 24.7f, 30);
    put(gs, unit_named(gs, Side::B, "Screamer-killer"), 17, 19.5f);
    return gs;
}

// Side A: the Chaos Lord booby-traps the Centre and the Havocs the north-east ruin (a tag and an operation marker each,
// at once), the first Legionaries start a Vanguard Operation in the east craters (completed at the end of the turn), the
// second surveil the Screamer-killer (until the end of the turn). Side B: the Hive Tyrant starts a Sensor Sweep on the
// Centre; controlling it at the end of the turn, its player removes the first operation marker. Every other answer is
// neutral, to the first decision of battle turn 3.
Match m120_match() {
    Match match(m120_initial(), RollMode::Paced);
    const auto submit = [&match](const GameAction& a) {
        const ValidationResult v = match.submit(match.state().pending->side, a);
        if (!v.ok()) ADD_FAILURE() << v.reasons.front();
    };
    const GameState& gs0 = match.state();
    const UnitId lord = unit_named(gs0, Side::A, "Chaos Lord");
    const UnitId havocs = unit_named(gs0, Side::A, "Havocs");
    const UnitId first = unit_named(gs0, Side::A, "Legionaries", 0);
    const UnitId second = unit_named(gs0, Side::A, "Legionaries", 1);
    const UnitId tyrant = unit_named(gs0, Side::B, "Hive Tyrant");
    const UnitId screamer = unit_named(gs0, Side::B, "Screamer-killer");
    submit(action::StartAction{lord, action_index(gs0, "Booby Trap"), area(kCentre)});
    submit(action::StartAction{havocs, action_index(gs0, "Booby Trap"), area(kNeRuin)});
    submit(action::StartAction{first, action_index(gs0, "Vanguard Operation"), area(kECraters)});
    submit(action::StartAction{second, action_index(gs0, "Surveil the Foe"), unit_subject(screamer)});
    for (int guard = 0; guard < 6000; ++guard) {
        const GameState& gs = match.state();
        if (!gs.pending || (battle_turn(gs) >= 3 && !roll_pending(gs) && !window_pending(gs))) break;
        GameAction a = neutral_action(gs);
        if (window_pending(gs)) {
            a = action::DeclineStratagems{};
        } else if (const auto* d = std::get_if<decision::RollDice>(&gs.pending->kind)) {
            a = action::RollDice{d->roll, d->unit};
        } else if (const auto* r = std::get_if<decision::RemoveOperationMarker>(&gs.pending->kind)) {
            a = action::RemoveOperationMarker{r->unit, 0};
        } else if (std::holds_alternative<decision::Shoot>(gs.pending->kind) && battle_turn(gs) == 2) {
            const GameAction sweep = action::StartAction{tyrant, action_index(gs, "Sensor Sweep"), objective(kCentre)};
            if (validate_action(gs, Side::B, sweep).ok()) a = sweep;
        }
        const ValidationResult v = match.submit(gs.pending->side, a);
        if (!v.ok()) {
            ADD_FAILURE() << v.reasons.front();
            break;
        }
    }
    return match;
}

Replay m120_replay(const Match& match) {
    return match.to_replay(
        "M120 (D-122): the mission pack's actions on Hammer and Anvil (tests/data/scenarios/m120_card_actions_44x60.json, "
        "seed 120, state form from Side A's first Shoot step with six units moved by hand): the Chaos Lord booby-traps "
        "the Centre and the Havocs the north-east ruin (a tag and an operation marker each, at once), the first "
        "Legionaries start a Vanguard Operation in the east craters (completed at the end of the turn), the second "
        "surveil the Screamer-killer (until the end of the turn). In Side B's turn the Hive Tyrant, on the Centre, starts "
        "a Sensor Sweep; controlling the Centre at the end of the turn, its player removes the first operation marker. "
        "Every other answer is neutral, to the first decision of battle turn 3.");
}

}  // namespace

TEST(D122_Replay, TheM120ReplayPerformsTheCardActions) {
    const Replay saved = load_replay(m120_path());
    EXPECT_EQ(saved.format, kReplayFormatLastCoreStratagems);  // format 7 (8 since M126, D-128)
    const ReplayResult r = run_replay(saved, repo_root());
    ASSERT_TRUE(r.ok()) << *r.failed_step << ": " << r.reasons.front();
    EXPECT_EQ(replay_expectation(r.final_state), saved.expect);
    const GameState& gs = r.final_state;
    EXPECT_TRUE(has_tag(gs, "trapped", area(kCentre), Side::A));
    EXPECT_TRUE(has_tag(gs, "trapped", area(kNeRuin), Side::A));
    EXPECT_FALSE(has_tag(gs, "surveilled", unit_subject(unit_named(gs, Side::B, "Screamer-killer"))));  // expired
    // The Sensor Sweep removed the Centre's marker: the north-east ruin's is left.
    ASSERT_EQ(markers_on_battlefield(gs), 1);
    EXPECT_EQ(mission_state(gs)->markers[0].place, area(kNeRuin));
    EXPECT_EQ(units_completed_action(gs, Side::B, action_index(gs, "Sensor Sweep"), WhichTurn::Previous).size(), 1u);
    const Match match = m120_match();
    EXPECT_EQ(match.steps(), saved.steps);
    EXPECT_EQ(match.state(), r.final_state);
}

// Writes tests/replays/m120_mission_actions.json. Run on purpose only:
//   wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D122_Replay.DISABLED_RegenerateM120Replay
TEST(D122_Replay, DISABLED_RegenerateM120Replay) {
    const Match match = m120_match();
    const Replay replay = m120_replay(match);
    const ReplayResult r = run_replay(replay, repo_root());
    ASSERT_TRUE(r.ok()) << *r.failed_step << ": " << r.reasons.front();
    const MissionState* ms = mission_state(r.final_state);
    std::printf("tags %zu, markers %zu, steps %zu\n", ms->tags.size(), ms->markers.size(), replay.steps.size());
    for (const MissionTag& t : ms->tags) std::printf("  tag %s on %u (side %d)\n", t.name.c_str(), t.subject.index, int(t.owner));
    save_replay(replay, m120_path());
}
