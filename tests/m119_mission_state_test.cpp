// M119 (D-121): the mission state: the cards' tags (an owner and a lifetime, on objectives, terrain areas and units),
// operation markers attached to an objective or a terrain area, and the turn history (units and models destroyed, by
// whom and where, units that left the battlefield, control and positions at the start of the turn, actions completed).
// The MC_ tests name the mission card (docs/gdmissions/missions/) whose phrase the query answers; M121 scores them.

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include "core/data/datasheet.hpp"
#include "core/data/load_error.hpp"
#include "core/data/scenario_loader.hpp"
#include "core/engine/attack_flow.hpp"
#include "core/engine/engine.hpp"
#include "core/engine/mission_state.hpp"
#include "core/engine/replay.hpp"
#include "core/geometry/distance.hpp"
#include "core/model/keywords.hpp"
#include "core/serialization/engine_json.hpp"
#include "core/serialization/json.hpp"
#include "core/state/mission_queries.hpp"
#include "core/rules/shooting.hpp"
#include "core/state/queries.hpp"
#include "core/state/unit_actions.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using wh40k::test::add_unit_copy;
using wh40k::test::at;
using wh40k::test::decider;
using wh40k::test::events_of;
using wh40k::test::in;
using wh40k::test::model_ids;
using wh40k::test::neutral_action;
using wh40k::test::repo_root;
using wh40k::test::with_mission_state;
using Json = nlohmann::json;

namespace {

constexpr std::size_t kMarines = 0;
constexpr std::size_t kGants = 1;
constexpr std::size_t kBoltRifle = 0;
constexpr std::size_t kSaturation = 1;
constexpr std::size_t kFleshborer = 0;
constexpr const char* kFixture = "tests/data/scenarios/m119_mission_state_44x60.json";
constexpr const char* kMissionFile = "tests/data/missions/m119_mission_state.json";

GameState fixture() { return load_scenario(repo_root() / kFixture, repo_root()); }

DatasheetResolver datasheets() {
    return [](const std::string& f) { return load_datasheet(repo_root() / f); };
}
JsonFileResolver files() {
    return [](const std::string& f) { return read_json_file(repo_root() / f); };
}

// Neutral answers (remain stationary, end every step) until `done`, collecting the events.
template <typename Done>
std::vector<GameEvent> play_until(GameState& gs, Done done, int guard = 800) {
    std::vector<GameEvent> all;
    for (int i = 0; i < guard && gs.pending && !done(gs); ++i) {
        const auto e = apply_action(gs, decider(gs), neutral_action(gs));
        all.insert(all.end(), e.begin(), e.end());
    }
    EXPECT_TRUE(done(gs)) << "not reached";
    return all;
}

auto at_battle_turn(int turn) {
    return [turn](const GameState& g) { return battle_turn(g) == turn && g.flow.stage != Stage::StartOfTurn; };
}

// The V1 scenario (the Termagants 1" closer) with mission state and two objectives: "Gants" (index 0) on the first
// Termagant and "Marines" (index 1) on the first Intercessor, 3" across; not started.
GameState v1_with_objectives() {
    GameState gs = wh40k::test::load_v1_scenario_closer();
    with_mission_state(gs);
    gs.mission->objectives.push_back(wh40k::test::objective_area("Gants", gs.units[kGants].models[0].position, 3.0f));
    gs.mission->objectives.push_back(
        wh40k::test::objective_area("Marines", gs.units[kMarines].models[0].position, 3.0f));
    gs.result_rule = ResultRule::Mission;  // D-084: a mission and its result go together
    for (Unit& u : gs.units) {             // D-076: a mission needs every unit's points
        u.points = u.side == Side::A ? 80 : 55;
        u.starting_wounds = 0;
        for (const Model& m : u.models) u.starting_wounds += m.characteristics.wounds;
    }
    return gs;
}

// v1_with_objectives, started and played to `side`'s Shoot step.
GameState v1_shoot_step(Side side = Side::A) {
    GameState gs = v1_with_objectives();
    start_game(gs);
    play_until(gs, [side](const GameState& g) { return g.flow.stage == Stage::Shoot && turn_side(g) == side; });
    return gs;
}

// A copy of the Termagants 25" east (off the board: never a target), so destroying the first unit doesn't end the game.
UnitId spare_gants(GameState& gs) {
    const UnitId copy = add_unit_copy(gs, kGants);
    for (Model& m : gs.find_unit(copy)->models) m.position.x += in(25.0f);
    return copy;
}

// One Intercessor's saturation volley (A 3) at a one-model Termagant unit: three hits, three wounds, the first save
// fails, the Termagant is destroyed. Side B orders the casualties; a retarget offer (04.03.03) is declined.
std::vector<GameEvent> marine_kills_a_gant(GameState& gs) {
    gs.units[kGants].models.resize(1);
    const std::vector<WeaponSelection> sel{
        wh40k::test::select(gs, kMarines, 0, kBoltRifle, kSaturation, gs.units[kGants].id)};
    ScriptedDice dice{3, 3, 3, 3, 3, 3, 1, 1, 1};
    std::vector<GameEvent> events =
        begin_attacks(gs, dice, gs.units[kMarines].id, AttackContext{AttackType::Shooting, true}, sel);
    const auto more = wh40k::test::answer_casualties(gs);
    events.insert(events.end(), more.begin(), more.end());
    while (gs.pending && std::holds_alternative<decision::RetargetAttacks>(gs.pending->kind)) {
        const auto e = apply_action(gs, decider(gs), action::RetargetAttacks{}, dice);
        events.insert(events.end(), e.begin(), e.end());
    }
    return events;
}

const MissionState& ms(const GameState& gs) { return *mission_state(gs); }

MissionTag tag(std::string name, MissionSubject subject, Side owner, TagLifetime lifetime = TagLifetime::Battle) {
    MissionTag t;
    t.name = std::move(name);
    t.subject = subject;
    t.owner = owner;
    t.lifetime = lifetime;
    return t;
}

std::vector<GameEvent> roll_paced(GameState& gs, std::vector<int> faces) {
    const auto& d = std::get<decision::RollDice>(gs.pending->kind);
    ScriptedDice dice(std::move(faces));
    auto events = apply_action_paced(gs, decider(gs), action::RollDice{d.roll, d.unit}, dice);
    EXPECT_EQ(dice.remaining(), 0u);
    while (window_pending(gs)) apply_action_paced(gs, decider(gs), action::DeclineStratagems{});
    return events;
}

std::vector<GameEvent> order_casualties_paced(GameState& gs) {
    const UnitId target = std::get<decision::OrderCasualties>(gs.pending->kind).target;
    return apply_action_paced(gs, decider(gs),
                              action::OrderCasualties{target, model_ids(*find_unit_anywhere(gs, target))});
}

template <typename E>
std::size_t index_of(const std::vector<GameEvent>& events) {
    for (std::size_t i = 0; i < events.size(); ++i) {
        if (std::holds_alternative<E>(events[i])) return i;
    }
    return events.size();
}

}  // namespace

// ==== Battle turns ====

TEST(D121_TurnHistory, BattleTurnsCountBothPlayersTurnsFromOne) {
    GameState gs = wh40k::test::load_v1_scenario();
    EXPECT_EQ(battle_turn(gs), 0);  // before the battle
    start_game(gs);
    EXPECT_EQ(battle_turn(gs), 1);
    play_until(gs, [](const GameState& g) { return turn_side(g) == Side::B; });
    EXPECT_EQ(battle_turn(gs), 2);
    play_until(gs, [](const GameState& g) { return g.flow.battle_round == 2; });
    EXPECT_EQ(battle_turn(gs), 3);
    EXPECT_EQ(turn_number(gs, WhichTurn::This), 3);
    EXPECT_EQ(turn_number(gs, WhichTurn::Previous), 2);
}

// ==== Tags ====

TEST(D121_Tags, AnAddedTagIsFoundByNameSubjectAndOwner) {
    GameState gs = v1_shoot_step();
    const MissionSubject gants = unit_subject(gs.units[kGants].id);
    const GameEvent e = add_tag(gs, tag("condemned", gants, Side::A));
    MissionTag expected = tag("condemned", gants, Side::A);
    expected.turn = 1;
    EXPECT_EQ(e, GameEvent{event::TagAdded{expected}});
    EXPECT_EQ(event_rule(e), "D-121");
    ASSERT_EQ(ms(gs).tags.size(), 1u);
    EXPECT_EQ(ms(gs).tags[0], expected);
    EXPECT_TRUE(has_tag(gs, "condemned", gants));
    EXPECT_TRUE(has_tag(gs, "condemned", gants, Side::A));
    EXPECT_FALSE(has_tag(gs, "condemned", gants, Side::B));
    EXPECT_FALSE(has_tag(gs, "surveilled", gants));
    EXPECT_FALSE(has_tag(gs, "condemned", unit_subject(gs.units[kMarines].id)));
    EXPECT_EQ(find_tag(gs, "condemned", gants), &ms(gs).tags[0]);
    // Another player's tag of the same name on the same subject is another tag.
    add_tag(gs, tag("condemned", gants, Side::B));
    EXPECT_EQ(ms(gs).tags.size(), 2u);
    EXPECT_EQ(tags_named(gs, "condemned").size(), 2u);
    EXPECT_EQ(tags_named(gs, "condemned", Side::B).size(), 1u);
    EXPECT_TRUE(tags_named(gs, "condemned", std::nullopt, SubjectKind::Objective).empty());
}

TEST(D121_Tags, AddingATagAgainReDatesIt) {
    GameState gs = v1_shoot_step();
    MissionTag t = tag("consecrated", objective_subject(0), Side::A);
    add_tag(gs, t);
    play_until(gs, at_battle_turn(3));
    EXPECT_TRUE(tags_named(gs, "consecrated", Side::A, SubjectKind::Objective, true).empty());
    t.about = unit_subject(gs.units[kMarines].id);
    add_tag(gs, t);
    ASSERT_EQ(ms(gs).tags.size(), 1u);  // one tag per (name, subject, owner)
    EXPECT_EQ(ms(gs).tags[0].turn, 3);
    EXPECT_EQ(ms(gs).tags[0].about, unit_subject(gs.units[kMarines].id));
    EXPECT_EQ(tags_named(gs, "consecrated", Side::A, SubjectKind::Objective, true).size(), 1u);
}

TEST(D121_Tags, RemovingATagReturnsItsEventAndAMissingOneNothing) {
    GameState gs = v1_shoot_step();
    add_tag(gs, tag("trapped", objective_subject(1), Side::B));
    EXPECT_FALSE(remove_tag(gs, "trapped", objective_subject(1), Side::A).has_value());  // not Side A's
    EXPECT_FALSE(remove_tag(gs, "plundered", objective_subject(1), Side::B).has_value());
    const std::optional<GameEvent> e = remove_tag(gs, "trapped", objective_subject(1), Side::B);
    ASSERT_TRUE(e.has_value());
    const auto* removed = std::get_if<event::TagRemoved>(&*e);
    ASSERT_NE(removed, nullptr);
    EXPECT_EQ(removed->tag.name, "trapped");
    EXPECT_FALSE(removed->expired);
    EXPECT_TRUE(ms(gs).tags.empty());
}

TEST(D121_Tags, TheMutatorsNeedMissionStateAndARealSubject) {
    GameState plain = wh40k::test::shoot_step_state();
    EXPECT_THROW(add_tag(plain, tag("condemned", unit_subject(plain.units[kGants].id), Side::A)), std::logic_error);
    EXPECT_THROW(place_operation_marker(plain, Side::A, objective_subject(0)), std::logic_error);
    GameState gs = v1_shoot_step();
    EXPECT_THROW(add_tag(gs, tag("", objective_subject(0), Side::A)), std::logic_error);
    EXPECT_THROW(add_tag(gs, tag("x", objective_subject(2), Side::A)), std::logic_error);  // two objectives
    EXPECT_THROW(add_tag(gs, tag("x", area_subject(0), Side::A)), std::logic_error);       // no terrain
    EXPECT_THROW(add_tag(gs, tag("x", unit_subject(UnitId{99}), Side::A)), std::logic_error);
    MissionTag bad_about = tag("x", objective_subject(0), Side::A);
    bad_about.about = objective_subject(7);
    EXPECT_THROW(add_tag(gs, bad_about), std::logic_error);
    EXPECT_THROW(remove_operation_marker(gs, 0), std::logic_error);
    EXPECT_TRUE(ms(gs).tags.empty());
}

TEST(MC_SurveilTheFoe, SurveilledLastsUntilTheEndOfTheTurn) {
    GameState gs = v1_shoot_step();
    add_tag(gs, tag("surveilled", unit_subject(gs.units[kGants].id), Side::A, TagLifetime::EndOfTurn));
    add_tag(gs, tag("consecrated", objective_subject(0), Side::A));
    const auto events = play_until(gs, [](const GameState& g) { return turn_side(g) == Side::B; });
    const auto removed = events_of<event::TagRemoved>(events);
    ASSERT_EQ(removed.size(), 1u);
    EXPECT_EQ(removed[0].tag.name, "surveilled");
    EXPECT_TRUE(removed[0].expired);
    // Just before the turn ends (M121 scores "surveilled this turn" before it).
    EXPECT_LT(index_of<event::TagRemoved>(events), index_of<event::TurnEnded>(events));
    ASSERT_EQ(ms(gs).tags.size(), 1u);  // a battle-long tag stays
    EXPECT_EQ(ms(gs).tags[0].name, "consecrated");
}

TEST(MC_Punishment, CondemnedLastsUntilTheStartOfItsOwnersNextTurn) {
    GameState gs = v1_shoot_step();
    const MissionSubject gants = unit_subject(gs.units[kGants].id);
    add_tag(gs, tag("condemned", gants, Side::A, TagLifetime::StartOfOwnersNextTurn));
    play_until(gs, at_battle_turn(2));
    EXPECT_TRUE(has_tag(gs, "condemned", gants, Side::A));  // through the opponent's turn
    const auto events = play_until(gs, at_battle_turn(3));
    const auto removed = events_of<event::TagRemoved>(events);
    ASSERT_EQ(removed.size(), 1u);
    EXPECT_TRUE(removed[0].expired);
    EXPECT_GT(index_of<event::TagRemoved>(events), index_of<event::TurnStarted>(events));
    EXPECT_FALSE(has_tag(gs, "condemned", gants));
}

TEST(MC_Punishment, ACondemnedUnitThatLeftTheBattlefieldKeepsItsTag) {
    GameState gs = v1_shoot_step();
    spare_gants(gs);
    const UnitId gants = gs.units[kGants].id;
    add_tag(gs, tag("condemned", unit_subject(gants), Side::A, TagLifetime::StartOfOwnersNextTurn));
    marine_kills_a_gant(gs);
    ASSERT_TRUE(is_destroyed(gs.units[kGants]));
    EXPECT_TRUE(has_tag(gs, "condemned", unit_subject(gants), Side::A));
    // "One or more condemned enemy units left the battlefield this turn."
    const auto left = units_left_battlefield(gs, Side::B, WhichTurn::This);
    ASSERT_EQ(left.size(), 1u);
    EXPECT_EQ(left[0]->unit, gants);
    EXPECT_TRUE(has_tag(gs, "condemned", unit_subject(left[0]->unit), Side::A));
    // "... that destroyed one or more friendly units in the previous turn": Side B's turn reads Side A's.
    play_until(gs, at_battle_turn(2));
    EXPECT_EQ(units_that_destroyed(gs, Side::A, WhichTurn::Previous), std::vector<UnitId>{gs.units[kMarines].id});
    EXPECT_TRUE(units_that_destroyed(gs, Side::A, WhichTurn::This).empty());
}

TEST(MC_Cleanse, CleansedThisTurnIsATagMadeThisTurn) {
    GameState gs = v1_shoot_step();
    add_tag(gs, tag("cleansed", objective_subject(0), Side::A));
    EXPECT_EQ(tags_named(gs, "cleansed", Side::A, SubjectKind::Objective, true).size(), 1u);
    play_until(gs, at_battle_turn(2));
    EXPECT_TRUE(tags_named(gs, "cleansed", Side::A, SubjectKind::Objective, true).empty());
    EXPECT_EQ(tags_named(gs, "cleansed", Side::A, SubjectKind::Objective).size(), 1u);
}

// ==== Operation markers ====

TEST(D121_Markers, AMarkerIsPlacedOnAnObjectiveOrATerrainAreaAndRemoved) {
    GameState gs = fixture();
    wh40k::test::start_game_skipping_scouts(gs);
    const GameEvent placed = place_operation_marker(gs, Side::A, area_subject(3));  // the south-west ruin
    EXPECT_EQ(placed, (GameEvent{event::OperationMarkerPlaced{OperationMarker{Side::A, area_subject(3), 1}}}));
    EXPECT_EQ(event_rule(placed), "D-121");
    place_operation_marker(gs, Side::B, objective_subject(0));
    place_operation_marker(gs, Side::B, objective_subject(2));
    EXPECT_EQ(markers_on_battlefield(gs), 3);
    EXPECT_EQ(markers_on_battlefield(gs, Side::A), 1);
    EXPECT_EQ(markers_on_battlefield(gs, Side::B), 2);
    const GameEvent removed = remove_operation_marker(gs, 1);
    EXPECT_EQ(removed, (GameEvent{event::OperationMarkerRemoved{OperationMarker{Side::B, objective_subject(0), 1}}}));
    EXPECT_EQ(markers_on_battlefield(gs, Side::B), 1);
    EXPECT_EQ(ms(gs).markers.size(), 2u);
    EXPECT_THROW(place_operation_marker(gs, Side::A, unit_subject(gs.units[0].id)), std::logic_error);
    EXPECT_THROW(place_operation_marker(gs, Side::A, objective_subject(3)), std::logic_error);
    EXPECT_THROW(place_operation_marker(gs, Side::A, area_subject(static_cast<std::size_t>(gs.terrain.size()))),
                 std::logic_error);
}

TEST(MC_SurveilTheFoe, AnObjectiveHasTheMarkersOnItOrOnItsTerrainArea) {
    // "Within range of one objective that has any of your opponent's operation markers within range of it": the
    // fixture's objectives are the terrain areas 0-2 (Centre, A home, B home).
    GameState gs = fixture();
    wh40k::test::start_game_skipping_scouts(gs);
    EXPECT_EQ(area_of_objective(gs, 0), std::optional<std::size_t>{0});
    EXPECT_EQ(objective_of_area(gs, 2), std::optional<std::size_t>{2});
    EXPECT_FALSE(objective_of_area(gs, 3).has_value());
    place_operation_marker(gs, Side::B, area_subject(0));       // 0: on the Centre's terrain area
    place_operation_marker(gs, Side::B, objective_subject(0));  // 1: on the Centre
    place_operation_marker(gs, Side::A, objective_subject(0));  // 2
    place_operation_marker(gs, Side::B, area_subject(3));       // 3: a ruin, no objective
    EXPECT_EQ(markers_within_range_of(gs, 0, Side::B), (std::vector<std::size_t>{0, 1}));
    EXPECT_EQ(markers_within_range_of(gs, 0), (std::vector<std::size_t>{0, 1, 2}));
    EXPECT_TRUE(markers_within_range_of(gs, 1).empty());
    EXPECT_EQ(markers_within_area(gs, 0, Side::B), (std::vector<std::size_t>{0, 1}));
    EXPECT_EQ(markers_within_area(gs, 3), (std::vector<std::size_t>{3}));
}

TEST(MC_LocateAndDeny, AMarkerOnAnObjectiveWithoutATerrainAreaIsWithinNoArea) {
    // 14.01.01's 40 mm marker objective is no terrain area: a marker on it is within range of it and within no area.
    GameState gs = v1_shoot_step();
    place_operation_marker(gs, Side::A, objective_subject(0));
    EXPECT_FALSE(area_of_objective(gs, 0).has_value());
    EXPECT_EQ(markers_within_range_of(gs, 0), std::vector<std::size_t>{0});
    // "For each terrain area ... place one of your operation markers within it": one per area.
    GameState fx = fixture();
    wh40k::test::start_game_skipping_scouts(fx);
    for (std::size_t a = 3; a < fx.terrain.size(); ++a) place_operation_marker(fx, Side::A, area_subject(a));
    for (std::size_t a = 3; a < fx.terrain.size(); ++a) EXPECT_EQ(markers_within_area(fx, a, Side::A).size(), 1u);
    EXPECT_TRUE(markers_within_area(fx, 0).empty());
}

// ==== The turn history ====

TEST(D121_TurnHistory, TheStartOfEachTurnRecordsControlAndWhereTheUnitsAre) {
    GameState gs = fixture();
    wh40k::test::start_game_skipping_scouts(gs);
    const auto check_start = [](const GameState& g) -> std::size_t {
        const TurnHistory& h = mission_state(g)->history;
        EXPECT_EQ(h.turn, battle_turn(g));
        EXPECT_EQ(h.start.control.size(), g.mission->objectives.size());
        if (h.start.control.size() != g.mission->objectives.size()) return 0;
        for (std::size_t o = 0; o < g.mission->objectives.size(); ++o) {
            // Battle turn 1 starts before any phase has ended (14.02.01): no one controls anything yet. Later turns
            // start with the control determined at the end of the previous turn, which stationary play keeps.
            const std::optional<Side> expected =
                battle_turn(g) == 1 ? std::nullopt : g.mission->objectives[o].controller;
            EXPECT_EQ(h.start.control[o], expected) << "objective " << o;
            EXPECT_EQ(controlled_at_start_of_turn(g, o), expected);
        }
        std::size_t listed = 0;
        for (const Unit& u : g.units) {
            const std::vector<std::size_t> objectives = objectives_in_range(g, u);
            const std::vector<std::size_t> areas = terrain_areas_within(g, u);
            const UnitTurnStart* s = turn_start_of(g, u.id);
            if (objectives.empty() && areas.empty()) {
                EXPECT_EQ(s, nullptr) << "unit " << u.id.v;
                continue;
            }
            ++listed;
            EXPECT_NE(s, nullptr) << "unit " << u.id.v;
            if (s == nullptr) continue;
            EXPECT_EQ(s->objectives, objectives);
            EXPECT_EQ(s->terrain_areas, areas);
            EXPECT_EQ(started_turn_within_range(g, u.id), !objectives.empty());
        }
        EXPECT_EQ(h.start.units.size(), listed);
        return listed;
    };
    EXPECT_GT(check_start(gs), 0u);  // home objectives and the ruins hold units at the start
    play_until(gs, at_battle_turn(4));
    check_start(gs);
    // Control at the start of battle turn 4 is that determined at the end of turn 3 (14.02.01).
    EXPECT_TRUE(std::any_of(gs.mission->objectives.begin(), gs.mission->objectives.end(),
                            [](const ObjectiveArea& o) { return o.controller.has_value(); }));
}

TEST(D121_TurnHistory, AnAttackCreditsTheAttackingUnit) {
    GameState gs = v1_shoot_step();
    spare_gants(gs);
    const UnitId gants = gs.units[kGants].id;
    const UnitId marines = gs.units[kMarines].id;
    const ModelId gant = gs.units[kGants].models[0].id;
    const auto events = marine_kills_a_gant(gs);
    ASSERT_EQ(events_of<event::UnitDestroyed>(events).size(), 1u);  // the event is unchanged
    const TurnHistory& h = ms(gs).history;
    ASSERT_EQ(h.destroyed_units.size(), 1u);
    const DestroyedUnit& d = h.destroyed_units[0];
    EXPECT_EQ(d.unit, gants);
    EXPECT_EQ(d.side, Side::B);
    EXPECT_EQ(d.turn, 1);
    EXPECT_EQ(d.by, std::optional<UnitId>{marines});
    EXPECT_TRUE(d.on_battlefield);
    EXPECT_EQ(d.starting_strength, 10);  // Unit::starting_strength, not the one model left
    EXPECT_EQ(h.destroyed_models,
              (std::vector<DestroyedModel>{DestroyedModel{gants, gant, Side::B, 1, false, 1}}));
    EXPECT_EQ(h.left_battlefield, (std::vector<LeftBattlefield>{LeftBattlefield{gants, Side::B, 1, LeftHow::Destroyed}}));
    EXPECT_EQ(units_destroyed(gs, Side::B, WhichTurn::This).size(), 1u);
    EXPECT_TRUE(units_destroyed(gs, Side::A, WhichTurn::This).empty());
    EXPECT_TRUE(units_destroyed(gs, Side::B, WhichTurn::Previous).empty());
    EXPECT_EQ(models_destroyed(gs, Side::B, WhichTurn::This).size(), 1u);
    EXPECT_EQ(units_that_destroyed(gs, Side::A, WhichTurn::This), std::vector<UnitId>{marines});
    EXPECT_EQ(character_models_destroyed(gs, Side::B), 0);
}

TEST(MC_PurgeAndSecure, WhereTheDestroyedUnitStartedAndWhereItsDestroyerWas) {
    // "Destroyed this turn by a friendly unit that was within range of one or more objectives" / "enemy units that
    // started the turn within range of one or more objectives were destroyed this turn".
    GameState gs = v1_shoot_step();
    spare_gants(gs);
    marine_kills_a_gant(gs);
    const DestroyedUnit& d = ms(gs).history.destroyed_units.at(0);
    EXPECT_EQ(d.started_within_range_of, std::vector<std::size_t>{0});  // "Gants"
    EXPECT_EQ(d.by_within_range_of, std::vector<std::size_t>{1});       // "Marines"
    EXPECT_TRUE(d.started_within_areas.empty());                        // MC_SearchAndScour: no terrain here
}

TEST(MC_AGrievousBlow, TheDestroyedUnitsStartingStrengthIsKept) {
    GameState gs = v1_shoot_step();
    spare_gants(gs);
    gs.units[kGants].starting_strength = 13;
    marine_kills_a_gant(gs);
    EXPECT_EQ(units_destroyed(gs, Side::B, WhichTurn::This).at(0)->starting_strength, 13);
}

TEST(MC_Assassination, CharacterModelsAndTheirWoundsAreRecordedAsTheyAreDestroyed) {
    // "For each enemy CHARACTER model destroyed this turn" and MC_BringItDown's W 10+ models: read once the model is gone.
    GameState gs = v1_shoot_step();
    spare_gants(gs);
    gs.units[kGants].keywords.push_back("Character");
    gs.units[kGants].models[0].characteristics.wounds = 10;
    marine_kills_a_gant(gs);
    const auto models = models_destroyed(gs, Side::B, WhichTurn::This);
    ASSERT_EQ(models.size(), 1u);
    EXPECT_TRUE(models[0]->character);
    EXPECT_EQ(models[0]->wounds, 10);
    EXPECT_EQ(character_models_destroyed(gs, Side::B), 1);
    EXPECT_EQ(character_models_destroyed(gs, Side::A), 0);
    // The battle-long count outlives the turn records.
    play_until(gs, at_battle_turn(3));
    EXPECT_TRUE(models_destroyed(gs, Side::B, WhichTurn::Previous).empty());
    EXPECT_EQ(character_models_destroyed(gs, Side::B), 1);
}

TEST(D121_TurnHistory, RecordsOfThePreviousTurnSurviveOneTurn) {
    GameState gs = v1_shoot_step();
    spare_gants(gs);
    marine_kills_a_gant(gs);
    play_until(gs, at_battle_turn(2));
    EXPECT_TRUE(units_destroyed(gs, Side::B, WhichTurn::This).empty());
    EXPECT_EQ(units_destroyed(gs, Side::B, WhichTurn::Previous).size(), 1u);
    EXPECT_EQ(units_left_battlefield(gs, Side::B, WhichTurn::Previous).size(), 1u);
    play_until(gs, at_battle_turn(3));
    EXPECT_TRUE(units_destroyed(gs, Side::B, WhichTurn::Previous).empty());
    EXPECT_TRUE(ms(gs).history.destroyed_units.empty());  // dropped at the start of turn 3
    EXPECT_TRUE(ms(gs).history.destroyed_models.empty());
    EXPECT_TRUE(ms(gs).history.left_battlefield.empty());
}

TEST(MC_DestroyersWrath, MortalWoundsFromExplosivesCreditTheStratagemsUnit) {
    GameState gs = v1_shoot_step();
    spare_gants(gs);
    const float gap = mm_to_inches(*unit_distance(gs.units[kMarines], gs.units[kGants]));
    for (Model& m : gs.units[kGants].models) m.position.y -= in(gap - 6.0f);
    gs.units[kGants].models.resize(2);
    gs.command_points[0] = 1;
    gs.pending = compute_decision(gs);
    const UnitId marines = gs.units[kMarines].id;
    apply_action_paced(gs, Side::A, action::UseStratagem{Stratagem::Explosives, marines, std::nullopt});
    apply_action_paced(gs, Side::A,
                       action::SelectModelAndEnemy{gs.units[kMarines].models[0].id, gs.units[kGants].id});
    roll_paced(gs, {6, 6, 6, 6, 6, 6});
    const auto events = order_casualties_paced(gs);
    ASSERT_EQ(events_of<event::UnitDestroyed>(events).size(), 1u);
    // "One or more enemy units were destroyed this turn."
    const auto destroyed = units_destroyed(gs, Side::B, WhichTurn::This);
    ASSERT_EQ(destroyed.size(), 1u);
    EXPECT_EQ(destroyed[0]->by, std::optional<UnitId>{marines});
    EXPECT_EQ(ms(gs).history.destroyed_models.size(), 2u);
}

TEST(D121_TurnHistory, ADeadlyDemiseCreditsTheExplodingModelsUnit) {
    // Side B's one Termagant shoots an Intercessor (D 2) from 3" away; the Intercessor's Deadly Demise 1 rolls a 6 and
    // its mortal wound destroys the Termagant: the Intercessors destroyed it (own decision, D-121).
    GameState gs = v1_shoot_step(Side::B);
    spare_gants(gs);
    gs.units[kMarines].abilities.push_back(make_ability_text("Deadly Demise 1", "stand-in"));
    gs.units[kGants].models.resize(1);
    Model& gant = gs.units[kGants].models[0];
    gant.weapons[kFleshborer].profiles[0].damage = DiceExpr::fixed(2);
    const Position target = gs.units[kMarines].models[0].position;
    gant.position = Position{target.x, target.y + in(4.0f), 0.0f};
    gs.pending = compute_decision(gs);
    const UnitId gants = gs.units[kGants].id;
    const UnitId marines = gs.units[kMarines].id;
    ScriptedDice dice{4, 4, 1};  // hit, wound, failed save: the Intercessor is destroyed
    apply_action(gs, Side::B,
                 action::Shoot{gants, ShootingType::Normal, {ShotDeclaration{gant.id, kFleshborer, 0, marines}}}, dice);
    order_casualties_paced(gs);
    ASSERT_TRUE(gs.pending && std::holds_alternative<decision::RollDice>(gs.pending->kind));
    roll_paced(gs, {6});
    for (int guard = 0; guard < 10 && gs.pending && !std::holds_alternative<decision::Shoot>(gs.pending->kind);
         ++guard) {
        if (std::holds_alternative<decision::OrderCasualties>(gs.pending->kind)) {
            order_casualties_paced(gs);
        } else if (roll_pending(gs)) {
            roll_paced(gs, {1});
        } else {
            FAIL() << describe(gs, *gs.pending);
        }
    }
    ASSERT_TRUE(is_destroyed(*gs.find_unit(gants)));
    const auto destroyed = units_destroyed(gs, Side::B, WhichTurn::This);
    ASSERT_EQ(destroyed.size(), 1u);
    EXPECT_EQ(destroyed[0]->by, std::optional<UnitId>{marines});
    // The Intercessor's own loss is a model of Side A's.
    EXPECT_EQ(models_destroyed(gs, Side::A, WhichTurn::This).size(), 1u);
    EXPECT_TRUE(units_destroyed(gs, Side::A, WhichTurn::This).empty());
}

TEST(Appendix_Destroyed, ModelsRemovedToRestoreCoherencyAreDestroyedModels) {
    // 03.03: "removed models are destroyed"; no unit destroyed, no one credited.
    GameState gs = wh40k::test::load_v1_scenario();
    with_mission_state(gs);
    start_game(gs);
    play_until(gs, [](const GameState& g) { return g.flow.stage == Stage::Charge; });
    for (std::size_t i = 0; i < 2; ++i) {
        gs.units[kMarines].models[i].position.x -= in(5);
        gs.units[kMarines].models[i].position.y += in(6);
    }
    apply_action(gs, Side::A, action::EndChargeStep{});
    const UnitId marines = gs.units[kMarines].id;
    apply_action(gs, Side::A, action::RemoveModelForCoherency{marines, ModelId{1}});
    apply_action(gs, Side::A, action::RemoveModelForCoherency{marines, ModelId{2}});
    const TurnHistory& h = ms(gs).history;
    ASSERT_EQ(h.destroyed_models.size(), 2u);
    EXPECT_EQ(h.destroyed_models[0], (DestroyedModel{marines, ModelId{1}, Side::A, 1, false, 2}));
    EXPECT_EQ(h.destroyed_models[1].model, ModelId{2});
    EXPECT_TRUE(h.destroyed_units.empty());
    EXPECT_TRUE(h.left_battlefield.empty());
}

TEST(D121_TurnHistory, NothingIsRecordedWithoutMissionState) {
    GameState gs = wh40k::test::shoot_step_state();
    gs.units[kGants].models.resize(1);
    const std::vector<WeaponSelection> sel{
        wh40k::test::select(gs, kMarines, 0, kBoltRifle, kSaturation, gs.units[kGants].id)};
    ScriptedDice dice{3, 3, 3, 3, 3, 3, 1, 1, 1};
    begin_attacks(gs, dice, gs.units[kMarines].id, AttackContext{AttackType::Shooting, true}, sel);
    wh40k::test::answer_casualties(gs);
    EXPECT_EQ(mission_state(gs), nullptr);
    EXPECT_FALSE(gs.mission.has_value());
    EXPECT_TRUE(units_destroyed(gs, Side::B, WhichTurn::This).empty());
    EXPECT_FALSE(controlled_at_start_of_turn(gs, 0).has_value());
    EXPECT_EQ(markers_on_battlefield(gs), 0);
}

TEST(D121_TurnHistory, ActionsCompletedAreRecordedPerUnitAndTurn) {
    GameState gs = v1_shoot_step();
    ActionDefinition now;
    now.name = "Test Flare";
    now.completes = ActionCompletes::Immediately;
    now.effect = "test only";
    ActionDefinition later = now;
    later.name = "Test Beacon";
    later.completes = ActionCompletes::EndOfTurn;
    gs.actions = {now, later};
    gs.pending = compute_decision(gs);
    const UnitId marines = gs.units[kMarines].id;
    apply_action(gs, Side::A, action::StartAction{marines, 0});
    EXPECT_EQ(units_completed_action(gs, Side::A, 0, WhichTurn::This), std::vector<UnitId>{marines});
    EXPECT_TRUE(units_completed_action(gs, Side::A, 1, WhichTurn::This).empty());
    EXPECT_TRUE(units_completed_action(gs, Side::B, 0, WhichTurn::This).empty());
    play_until(gs, at_battle_turn(2));
    EXPECT_EQ(units_completed_action(gs, Side::A, 0, WhichTurn::Previous), std::vector<UnitId>{marines});
    EXPECT_TRUE(units_completed_action(gs, Side::A, 0, WhichTurn::This).empty());
    ASSERT_EQ(ms(gs).history.actions_completed.size(), 1u);  // the beacon was never started
    EXPECT_EQ(ms(gs).history.actions_completed[0], (CompletedAction{marines, Side::A, 0, 1}));
}

// ==== Data and JSON ====

TEST(D121_Data, AMissionFileOrAnInlineBlockTurnsMissionStateOn) {
    GameState gs = fixture();
    ASSERT_NE(mission_state(gs), nullptr);
    EXPECT_EQ(*mission_state(gs), MissionState{});
    // The objective scenario (40 mm markers, no terrain) with the M119 mission file (house_d084.json with mission state).
    Json j = read_json_file(repo_root() / "data/scenarios/incursion_objectives_44x60.json");
    j["mission"] = kMissionFile;
    const GameState from_file =
        build_game_state(j, datasheets(), files());
    ASSERT_NE(mission_state(from_file), nullptr);
    EXPECT_EQ(from_file.mission->name, "M119 test mission");
    // Every shipped scenario keeps none.
    EXPECT_EQ(mission_state(wh40k::test::load_v1_scenario()), nullptr);
    EXPECT_EQ(mission_state(load_scenario(repo_root() / "data/scenarios/incursion_terrain_44x60.json", repo_root())),
              nullptr);
}

TEST(D121_Data, ABadValueIsRefusedCitingD121) {
    Json j = read_json_file(repo_root() / kFixture);
    j["mission"]["mission_state"] = "yes";
    try {
        (void)build_game_state(j, datasheets(), files());
        FAIL() << "accepted";
    } catch (const DataError& e) {
        EXPECT_NE(std::string(e.what()).find("D-121: 'mission_state' must be true or false"), std::string::npos)
            << e.what();
    }
    j["mission"]["mission_state"] = false;
    EXPECT_EQ(mission_state(build_game_state(j, datasheets(), files())),
              nullptr);
}

namespace {

// The fixture at battle turn 1 with every field of the mission state set.
GameState full_mission_state() {
    GameState gs = fixture();
    wh40k::test::start_game_skipping_scouts(gs);
    MissionTag guarding = tag("guarding", unit_subject(gs.units[0].id), Side::A, TagLifetime::StartOfOwnersNextTurn);
    guarding.about = objective_subject(1);
    add_tag(gs, guarding);
    add_tag(gs, tag("trapped", area_subject(4), Side::B, TagLifetime::EndOfTurn));
    place_operation_marker(gs, Side::B, objective_subject(2));
    place_operation_marker(gs, Side::A, area_subject(3));
    gs.actions.push_back(ActionDefinition{});
    gs.actions.back().name = "Test Beacon";
    gs.actions.back().effect = "test only";
    TurnHistory& h = mission_state_mut(gs)->history;
    h.destroyed_units.push_back(DestroyedUnit{gs.units[5].id, Side::B, 1, gs.units[0].id, {1}, {0, 2}, {3}, 20, true});
    h.destroyed_units.push_back(DestroyedUnit{gs.units[6].id, Side::B, 0, std::nullopt, {}, {}, {}, 5, false});
    h.destroyed_models.push_back(DestroyedModel{gs.units[9].id, ModelId{77}, Side::B, 1, true, 10});
    h.left_battlefield.push_back(LeftBattlefield{gs.units[5].id, Side::B, 1, LeftHow::Destroyed});
    h.left_battlefield.push_back(LeftBattlefield{gs.units[1].id, Side::A, 1, LeftHow::Embarked});
    h.left_battlefield.push_back(LeftBattlefield{gs.units[2].id, Side::A, 1, LeftHow::Removed});
    h.actions_completed.push_back(CompletedAction{gs.units[0].id, Side::A, 0, 1});
    h.character_models_destroyed = {2, 1};
    h.start.control = {Side::A, std::nullopt, Side::B};
    return gs;
}

}  // namespace

TEST(D121_Json, EveryFieldRoundTrips) {
    const GameState gs = full_mission_state();
    const Json j = gs;
    ASSERT_TRUE(j.at("mission").contains("state"));
    const Json& s = j["mission"]["state"];
    EXPECT_EQ(s["tags"][0]["lifetime"], "start_of_owners_next_turn");
    EXPECT_EQ(s["tags"][0]["about"]["kind"], "objective");
    EXPECT_EQ(s["tags"][1]["subject"]["kind"], "terrain_area");
    EXPECT_EQ(s["history"]["left_battlefield"][1]["how"], "embarked");
    const GameState back = j.get<GameState>();
    EXPECT_EQ(back, gs);
    EXPECT_EQ(Json(back).dump(), j.dump());
}

TEST(D121_Json, AGameWithoutMissionStateWritesNoKey) {
    const GameState gs = load_scenario(repo_root() / "data/scenarios/incursion_terrain_44x60.json", repo_root());
    const Json j = gs;
    ASSERT_TRUE(j.contains("mission"));
    EXPECT_FALSE(j["mission"].contains("state"));
    EXPECT_EQ(j.dump().find("\"state\""), std::string::npos);
    // An empty mission state is still written: the game keeps one.
    GameState on = gs;
    with_mission_state(on);
    EXPECT_TRUE(Json(on)["mission"].contains("state"));
    EXPECT_EQ(Json(on).get<GameState>(), on);
}

TEST(D121_Json, BadMissionStateIsRefusedCitingD121) {
    const Json good = full_mission_state();
    const auto problem = [&good](auto&& edit) {
        Json j = good;
        edit(j["mission"]["state"]);
        try {
            (void)j.get<GameState>();
        } catch (const DataError& e) {
            return std::string(e.what());
        }
        return std::string("accepted");
    };
    const auto cites = [](const std::string& p) { return p.find("D-121") != std::string::npos; };
    EXPECT_PRED1(cites, problem([](Json& s) { s["tags"][0]["subject"]["index"] = 999; }));
    EXPECT_PRED1(cites, problem([](Json& s) { s["tags"][0]["name"] = ""; }));
    EXPECT_PRED1(cites, problem([](Json& s) { s["tags"].push_back(s["tags"][0]); }));
    EXPECT_PRED1(cites, problem([](Json& s) { s["tags"][0]["lifetime"] = "forever"; }));
    EXPECT_PRED1(cites, problem([](Json& s) { s["markers"][0]["place"]["kind"] = "unit"; }));
    EXPECT_PRED1(cites, problem([](Json& s) { s["markers"][1]["place"]["index"] = 999; }));
    EXPECT_PRED1(cites, problem([](Json& s) { s["history"]["destroyed_units"][0]["turn"] = 5; }));  // after now
    EXPECT_PRED1(cites, problem([](Json& s) { s["history"]["destroyed_units"][0]["unit"] = 999; }));
    EXPECT_PRED1(cites, problem([](Json& s) { s["history"]["destroyed_units"][0]["by_within_range_of"] = {7}; }));
    EXPECT_PRED1(cites, problem([](Json& s) { s["history"]["start"]["control"] = Json::array(); }));
    EXPECT_PRED1(cites, problem([](Json& s) { s["history"]["actions_completed"][0]["action"] = 3; }));
    EXPECT_PRED1(cites, problem([](Json& s) { s["history"]["left_battlefield"][0]["how"] = "teleported"; }));
    EXPECT_PRED1(cites, problem([](Json& s) { s["history"]["character_models_destroyed"][0] = -1; }));
    EXPECT_EQ(problem([](Json&) {}), "accepted");
}

// ==== D121_Replay: tests/replays/m119_mission_state.json ====

namespace {

std::filesystem::path m119_path() { return repo_root() / "tests/replays/m119_mission_state.json"; }

// The deciding side's first unit that can shoot, each of its models with its first shot option (validated; none when no
// such declaration is valid).
std::optional<GameAction> first_shots(const GameState& gs) {
    const Side side = gs.pending->side;
    for (const Unit& u : gs.units) {
        if (u.side != side || is_destroyed(u)) continue;
        action::Shoot a{u.id, ShootingType::Normal, {}};
        for (const ShotDeclaration& o : shot_options(gs, u, ShootingType::Normal)) {
            const bool seen = std::any_of(a.shots.begin(), a.shots.end(),
                                          [&o](const ShotDeclaration& s) { return s.model == o.model; });
            if (!seen) a.shots.push_back(o);
        }
        if (a.shots.empty()) continue;
        const GameAction g = a;
        if (validate_action(gs, side, g).ok()) return g;
    }
    return std::nullopt;
}

// The V1 battle with mission state and two objectives (v1_with_objectives), seed 119: every unit remains stationary
// (neutral answers) and shoots with each model's first option; to the first decision of Side B's turn of battle round 2
// (battle turn 4).
Match m119_match() {
    GameState initial = v1_with_objectives();
    initial.dice = DiceState{119, 0};
    Match match(std::move(initial), RollMode::Paced);
    for (int guard = 0; guard < 6000; ++guard) {
        const GameState& gs = match.state();
        // A player's decision, not a roll or a window (inline play makes those within the step before).
        if (!gs.pending || (battle_turn(gs) >= 4 && !roll_pending(gs) && !window_pending(gs))) break;
        GameAction a = neutral_action(gs);
        if (window_pending(gs)) {
            a = action::DeclineStratagems{};
        } else if (const auto* d = std::get_if<decision::RollDice>(&gs.pending->kind)) {
            a = action::RollDice{d->roll, d->unit};
        } else if (std::holds_alternative<decision::Shoot>(gs.pending->kind)) {
            if (const std::optional<GameAction> shots = first_shots(gs)) a = *shots;
        }
        const ValidationResult v = match.submit(gs.pending->side, a);
        if (!v.ok()) {
            ADD_FAILURE() << v.reasons.front();
            break;
        }
    }
    return match;
}

Replay m119_replay(const Match& match) {
    return match.to_replay(
        "M119 (D-121): the V1 battle (the Termagants 1\" closer) with mission state and two 3\" objectives, one on the "
        "first Termagant and one on the first Intercessor (seed 119): every unit remains stationary and shoots with each "
        "model's first option, to the first decision of Side B's turn in battle round 2. The mission state holds the turn "
        "history: control and the units' places at the start of battle turn 4, and the Termagants Side A destroyed in "
        "battle turn 3 (the previous turn); battle turn 1's were dropped.");
}

}  // namespace

TEST(D121_Replay, TheM119ReplayKeepsTheTurnHistory) {
    const Replay saved = load_replay(m119_path());
    EXPECT_EQ(saved.format, kReplayFormatLastCoreStratagems);  // format 7 (8 since M126, D-128)
    const ReplayResult r = run_replay(saved, repo_root());
    ASSERT_TRUE(r.ok()) << *r.failed_step << ": " << r.reasons.front();
    EXPECT_EQ(replay_expectation(r.final_state), saved.expect);
    const MissionState* state = mission_state(r.final_state);
    ASSERT_NE(state, nullptr);
    const TurnHistory& h = state->history;
    EXPECT_EQ(h.turn, 4);
    EXPECT_EQ(h.start.control.size(), 2u);
    EXPECT_EQ(h.start.control[1], std::optional<Side>{Side::A});  // the Intercessors hold their objective
    const auto previous = models_destroyed(r.final_state, Side::B, WhichTurn::Previous);
    EXPECT_FALSE(previous.empty());
    EXPECT_EQ(previous.size(), h.destroyed_models.size());  // battle turn 1's were dropped; none yet in turn 4
    const Match match = m119_match();
    EXPECT_EQ(match.steps(), saved.steps);
    EXPECT_EQ(match.state(), r.final_state);
}

// Writes tests/replays/m119_mission_state.json. Run on purpose only:
//   wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D121_Replay.DISABLED_RegenerateM119Replay
TEST(D121_Replay, DISABLED_RegenerateM119Replay) {
    const Match match = m119_match();
    const Replay replay = m119_replay(match);
    const ReplayResult r = run_replay(replay, repo_root());
    ASSERT_TRUE(r.ok()) << *r.failed_step << ": " << r.reasons.front();
    const TurnHistory& h = mission_state(r.final_state)->history;
    std::printf("history: turn %d, %zu units and %zu models destroyed, %zu left; start: %zu units listed\n", h.turn,
                h.destroyed_units.size(), h.destroyed_models.size(), h.left_battlefield.size(), h.start.units.size());
    save_replay(replay, m119_path());
}
