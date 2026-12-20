// M106 (D-108): 24.31 Scouts and 24.32 Scout Move (the Resolve Pre-battle Abilities step after deployment, the players
// alternating from the first-turn player, FAQ Q54) and 24.20 Infiltrators (set up more than 8" from the enemy's
// deployment zone and units). The Genestealers have Scouts 8"; no datasheet has Infiltrators, so most tests give the V1
// units stand-in abilities (as D-101 part 8, D-106 and D-107 did).

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <string>
#include <variant>
#include <vector>

#include "core/data/datasheet.hpp"
#include "core/data/load_error.hpp"
#include "core/data/scenario_loader.hpp"
#include "core/dice/dice.hpp"
#include "core/engine/engine.hpp"
#include "core/engine/movement.hpp"
#include "core/engine/replay.hpp"
#include "core/geometry/terrain_shape.hpp"
#include "core/rules/core_abilities.hpp"
#include "core/serialization/engine_json.hpp"
#include "core/serialization/json.hpp"
#include "core/state/deployment.hpp"
#include "core/state/pre_battle.hpp"
#include "core/state/queries.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using wh40k::test::at;
using wh40k::test::decider;
using wh40k::test::events_of;
using wh40k::test::in;
using wh40k::test::rejection;
using wh40k::test::repo_root;
using Json = nlohmann::json;

namespace {

constexpr UnitId kMarines{1};
constexpr UnitId kGants{2};

void give(Unit& u, const std::vector<std::string>& abilities) {
    for (const std::string& a : abilities) u.abilities.push_back(make_ability_text(a, "stand-in (M106)"));
}

Unit& unit(GameState& gs, UnitId id) { return *gs.find_unit(id); }

// The V1 scenario (fixed formations, Side A first) with these stand-in abilities, not started. The Intercessors stand
// along the south zone's front (y = 6"), the Termagants in two ranks behind the north zone's front (y = 18"): 12" apart.
GameState v1_with(const std::vector<std::string>& marines, const std::vector<std::string>& gants) {
    GameState gs = wh40k::test::load_v1_scenario();
    give(unit(gs, kMarines), marines);
    give(unit(gs, kGants), gants);
    return gs;
}

GameState started(GameState gs) {
    (void)start_game(gs);
    return gs;
}

std::vector<GameEvent> start(GameState& gs) { return start_game(gs); }

bool pre_battle_pending_for(const GameState& gs, Side side) {
    return gs.pending && gs.pending->side == side && std::holds_alternative<decision::PreBattleAbilities>(gs.pending->kind);
}

// Every model of the moving unit moved straight by (dx, dy) inches, the ones furthest along first (D-027).
void propose_all(GameState& gs, float dx_in, float dy_in) {
    const Unit& u = *gs.find_unit(gs.flow.move.value().unit);
    std::vector<const Model*> order;
    for (const Model& m : u.models) order.push_back(&m);
    std::stable_sort(order.begin(), order.end(), [&](const Model* a, const Model* b) {
        return a->position.x * dx_in + a->position.y * dy_in > b->position.x * dx_in + b->position.y * dy_in;
    });
    std::vector<action::ProposeModelMove> proposals;
    for (const Model* m : order) {
        proposals.push_back(action::ProposeModelMove{
            m->id, {Position{m->position.x + in(dx_in), m->position.y + in(dy_in), 0.0f}}, {}});
    }
    for (const action::ProposeModelMove& p : proposals) {
        const ValidationResult v = validate_action(gs, decider(gs), p);
        ASSERT_TRUE(v.ok()) << v.reasons.front();
        (void)apply_action(gs, decider(gs), p);
    }
}

// The unit's scout move by (dx, dy) inches, committed; the commit's events.
std::vector<GameEvent> scout(GameState& gs, UnitId id, float dx_in, float dy_in) {
    const Side side = decider(gs);
    const ValidationResult v = validate_action(gs, side, action::StartScoutMove{id});
    EXPECT_TRUE(v.ok()) << (v.ok() ? "" : v.reasons.front());
    (void)apply_action(gs, side, action::StartScoutMove{id});
    propose_all(gs, dx_in, dy_in);
    return apply_action(gs, side, action::CommitUnitMove{});
}

float min_y(const Unit& u) {
    float y = u.models.front().position.y;
    for (const Model& m : u.models) y = std::min(y, m.position.y);
    return y;
}

// A V1-sized battlefield (24" x 24", zones 6" deep) set up by hand (D-081), Side A first: Intercessors (A) and one
// or two Termagants units of 10 (B).
GameState v1_by_hand(bool split_gants) {
    // M172 (D-179): the frozen copy the V1 scenarios play, so the M106 replay stays as it was.
    const Json intercessors{
        {"unit_file", "data/frozen/0f9035541630/units/imperium_space_marines/intercessor_squad.json"},
        {"models",
         {{{"type", "Intercessor Sergeant"}, {"count", 1}, {"weapons", {"Bolt Rifle", "Bolt pistol", "Knives and Fists"}}},
          {{"type", "Intercessor"}, {"count", 4}, {"weapons", {"Bolt Rifle", "Bolt pistol", "Knives and Fists"}}}}}};
    const auto gants = [](int count) {
        return Json{{"unit_file", "data/units/tyranids/termagants.json"},
                    {"models", {{{"type", "Termagants"}, {"count", count}, {"weapons", {"Fleshborer", "Chitinous claws and teeth"}}}}}};
    };
    Json b_units = split_gants ? Json::array({gants(10), gants(10)}) : Json::array({gants(10)});
    const Json s{{"name", "M106 fixture"},
                 {"battlefield", {{"width_in", 24.0f}, {"depth_in", 24.0f}}},
                 {"battle_rounds", 5},
                 {"first_turn", "A"},
                 {"deployment", "alternating"},
                 {"sides",
                  {{"A", {{"name", "South"}, {"deployment_zone", {{"edge", "south"}, {"depth_in", 6.0f}}}, {"units", {intercessors}}}},
                   {"B", {{"name", "North"}, {"deployment_zone", {{"edge", "north"}, {"depth_in", 6.0f}}}, {"units", b_units}}}}}};
    return build_game_state(s, [](const std::string& f) { return load_datasheet(repo_root() / f); });
}

Unit& undeployed(GameState& gs, UnitId id) {
    for (Unit& u : gs.undeployed) {
        if (u.id == id) return u;
    }
    throw std::logic_error("no such unit waiting");
}

// The unit's models in rows of 5 1.5" apart, centred on x = 12": the first row along y = `y_in`, each next one 1.5"
// further from the battlefield's middle (y = 12").
action::DeployUnit line_at(const GameState& gs, UnitId id, float y_in) {
    const Unit* u = find_undeployed(gs, id);
    action::DeployUnit a{id, {}};
    const float back = y_in < 12.0f ? -1.5f : 1.5f;
    for (std::size_t i = 0; i < u->models.size(); ++i) {
        const float col = static_cast<float>(i % 5);
        const float row = static_cast<float>(i / 5);
        a.models.push_back(ModelPlacement{u->models[i].id, at(12.0f + 1.5f * (col - 2.0f), y_in + back * row), 0.0f});
    }
    return a;
}

Json v1_scenario() { return read_json_file(repo_root() / "data/scenarios/v1_skirmish.json"); }

// build_game_state of the V1 scenario with `ability` added to every datasheet: the DataError's text, or "" if built.
std::string load_problem(const std::string& ability) {
    const DatasheetResolver with = [&ability](const std::string& file) {
        Datasheet d = load_datasheet(repo_root() / file);
        d.abilities.push_back(make_ability_text(ability, "stand-in"));
        return d;
    };
    try {
        (void)build_game_state(v1_scenario(), with);
    } catch (const DataError& e) {
        return e.what();
    }
    return "";
}

}  // namespace

// ==== 24.31 Scouts: the Resolve Pre-battle Abilities step ====

TEST(R24_31_Scouts, TheStepComesAfterTheFormationsAndBeforeBattleRound1) {
    GameState gs = v1_with({}, {"Scouts 6\""});
    const std::vector<GameEvent> events = start(gs);
    EXPECT_EQ(gs.flow.stage, Stage::PreBattle);
    EXPECT_EQ(gs.flow.battle_round, 0);
    ASSERT_TRUE(pre_battle_pending_for(gs, Side::B));  // Side A, first, has no unit to resolve
    const auto started_events = events_of<event::PreBattleStarted>(events);
    ASSERT_EQ(started_events.size(), 1u);
    EXPECT_EQ(started_events.front().first, Side::B);
    EXPECT_TRUE(events_of<event::BattleRoundStarted>(events).empty());
    ASSERT_TRUE(gs.flow.pre_battle.has_value());
    EXPECT_EQ(gs.flow.pre_battle->units, (std::vector<UnitId>{kGants}));
    EXPECT_EQ(describe(gs, *gs.pending), "Side B: resolve a pre-battle ability: make a unit's scout move, or not (24.31)");
}

TEST(R24_31_Scouts, WithoutAScoutsUnitBattleRound1StartsAsBefore) {
    GameState plain = wh40k::test::load_v1_scenario();
    GameState with_other = v1_with({"Infiltrators"}, {"Stealth"});
    const std::vector<GameEvent> e1 = start(plain);
    (void)start(with_other);
    EXPECT_EQ(plain.flow.battle_round, 1);
    EXPECT_FALSE(plain.flow.pre_battle.has_value());
    EXPECT_TRUE(events_of<event::PreBattleStarted>(e1).empty());
    EXPECT_EQ(with_other.flow.battle_round, 1);
    EXPECT_EQ(with_other.flow.stage, plain.flow.stage);
}

TEST(R24_31_Scouts, ThePlayersAlternateStartingWithTheFirstTurnPlayer) {
    GameState gs = started(v1_with({"Scouts 6\""}, {"Scouts 6\""}));
    ASSERT_TRUE(pre_battle_pending_for(gs, Side::A));  // FAQ Q54: the player who takes the first turn first
    EXPECT_EQ(active_side(gs), Side::A);
    (void)apply_action(gs, Side::A, action::SkipScoutMove{kMarines});
    ASSERT_TRUE(pre_battle_pending_for(gs, Side::B));
    EXPECT_EQ(active_side(gs), Side::A);  // 01.03: nobody's turn, so the first-turn player is the active player
    (void)apply_action(gs, Side::B, action::SkipScoutMove{kGants});
    EXPECT_EQ(gs.flow.battle_round, 1);
    EXPECT_FALSE(gs.flow.pre_battle.has_value());

    GameState b_first = v1_with({"Scouts 6\""}, {"Scouts 6\""});
    b_first.first_turn = Side::B;
    (void)start(b_first);
    EXPECT_TRUE(pre_battle_pending_for(b_first, Side::B));
}

TEST(R24_31_Scouts, SideToResolveAlternatesThenTheRestGoToTheSideWithUnitsLeft) {
    GameState gs = started(v1_with({"Scouts 6\""}, {"Scouts 6\""}));
    // Two more units per side, as copies: A has 1 and 3, B 2 and 4.
    Unit a2 = unit(gs, kMarines);
    a2.id = UnitId{3};
    Unit b2 = unit(gs, kGants);
    b2.id = UnitId{4};
    gs.units.push_back(a2);
    gs.units.push_back(b2);
    gs.flow.pre_battle = PreBattleStep{{UnitId{1}, UnitId{2}, UnitId{3}, UnitId{4}}, {0, 0}};
    EXPECT_EQ(side_to_resolve(gs), Side::A);
    gs.flow.pre_battle = PreBattleStep{{UnitId{2}, UnitId{3}, UnitId{4}}, {1, 0}};
    EXPECT_EQ(side_to_resolve(gs), Side::B);
    gs.flow.pre_battle = PreBattleStep{{UnitId{3}, UnitId{4}}, {1, 1}};
    EXPECT_EQ(side_to_resolve(gs), Side::A);
    gs.flow.pre_battle = PreBattleStep{{UnitId{2}, UnitId{4}}, {2, 0}};
    EXPECT_EQ(side_to_resolve(gs), Side::B);  // A has none left: B resolves the rest
    gs.flow.pre_battle = PreBattleStep{{UnitId{3}}, {1, 2}};
    EXPECT_EQ(side_to_resolve(gs), Side::A);
    gs.flow.pre_battle = PreBattleStep{{}, {2, 2}};
    EXPECT_EQ(side_to_resolve(gs), std::nullopt);
}

TEST(R24_31_Scouts, OnlyAUnitWhollyWithinItsDeploymentZoneCanMakeAScoutMove) {
    GameState gs = v1_with({}, {"Scouts 6\""});
    // One Termagant's base straddles the zone's front line (y = 18"): the unit is not wholly within its zone.
    Unit& g = unit(gs, kGants);
    const auto front = std::min_element(g.models.begin(), g.models.end(),
                                        [](const Model& a, const Model& b) { return a.position.y < b.position.y; });
    front->position.y = in(18.2f);
    EXPECT_FALSE(wholly_within_own_deployment_zone(gs, g));
    EXPECT_FALSE(can_make_scout_move(gs, g));
    (void)start(gs);
    EXPECT_EQ(gs.flow.battle_round, 1);  // no unit can make a scout move: no step
}

TEST(R24_31_Scouts, TheHighestInstanceIsTheMovesMaximumDistance) {
    GameState gs = started(v1_with({}, {"Scouts 6\"", "Scouts 8\""}));
    EXPECT_FLOAT_EQ(scout_move_mm(unit(gs, kGants)).value(), in(8.0f));
    (void)apply_action(gs, Side::B, action::StartScoutMove{kGants});
    for (const Model& m : unit(gs, kGants).models) EXPECT_FLOAT_EQ(max_move_distance_mm(gs, m.id).value(), in(8.0f));
}

TEST(R24_31_Scouts, SkippingResolvesTheUnitAndUsesItsTurn) {
    GameState gs = v1_by_hand(true);
    give(undeployed(gs, UnitId{2}), {"Scouts 6\""});
    give(undeployed(gs, UnitId{3}), {"Scouts 6\""});
    (void)start(gs);
    while (gs.flow.stage == Stage::Deploy) (void)apply_action(gs, decider(gs), legal_actions(gs, decider(gs)).front());
    ASSERT_TRUE(pre_battle_pending_for(gs, Side::B));
    // The skip is listed first, then the scout move, for each unit to resolve.
    EXPECT_EQ(legal_actions(gs, Side::B),
              (std::vector<GameAction>{action::SkipScoutMove{UnitId{2}}, action::StartScoutMove{UnitId{2}},
                                       action::SkipScoutMove{UnitId{3}}, action::StartScoutMove{UnitId{3}}}));
    const std::vector<GameEvent> events = apply_action(gs, Side::B, action::SkipScoutMove{UnitId{2}});
    ASSERT_EQ(events_of<event::ScoutMoveSkipped>(events).size(), 1u);
    EXPECT_EQ(events_of<event::ScoutMoveSkipped>(events).front().unit, UnitId{2});
    EXPECT_EQ(gs.flow.pre_battle->resolved, (std::array<int, 2>{0, 1}));
    ASSERT_TRUE(pre_battle_pending_for(gs, Side::B));
    // Unit 2 is resolved: neither its skip nor its scout move again.
    EXPECT_EQ(rejection(gs, Side::B, action::StartScoutMove{UnitId{2}}).front(),
              "24.32: unit 2 has no pre-battle ability left to resolve (24.31)");
    EXPECT_EQ(rejection(gs, Side::B, action::SkipScoutMove{UnitId{2}}).front(),
              "24.31: unit 2 has no pre-battle ability left to resolve (24.31)");
    EXPECT_EQ(rejection(gs, Side::B, action::SkipScoutMove{kMarines}).front(), "24.31: unit 1 is not a friendly unit");
    EXPECT_EQ(rejection(gs, Side::B, action::SkipScoutMove{UnitId{9}}).front(), "24.31: unit 9 does not exist");
    EXPECT_EQ(rejection(gs, Side::A, action::SkipScoutMove{UnitId{3}}).front(),
              "24.31: waiting for Side B: resolve a pre-battle ability: make a unit's scout move, or not (24.31); Side A "
              "cannot act now");
    (void)apply_action(gs, Side::B, action::SkipScoutMove{UnitId{3}});
    EXPECT_EQ(gs.flow.battle_round, 1);
}

TEST(R24_31_Scouts, TheStepFollowsHandDeploymentWithTheGenestealersScouts8) {
    // The stock armies set up by hand (D-081's fixture, B first): the Genestealers have Scouts 8" (D-105).
    GameState gs = load_scenario(repo_root() / "tests/data/scenarios/hand_deployment_44x60.json", repo_root());
    (void)start(gs);
    while (gs.flow.stage == Stage::Deploy) (void)apply_action(gs, decider(gs), legal_actions(gs, decider(gs)).front());
    ASSERT_EQ(gs.flow.stage, Stage::PreBattle);
    ASSERT_TRUE(gs.flow.pre_battle.has_value());
    ASSERT_FALSE(gs.flow.pre_battle->units.empty());
    for (const UnitId id : gs.flow.pre_battle->units) {
        const Unit& u = *gs.find_unit(id);
        EXPECT_EQ(u.name, "Genestealers");
        EXPECT_FLOAT_EQ(scout_move_mm(u).value(), in(8.0f));
    }
    EXPECT_TRUE(pre_battle_pending_for(gs, gs.find_unit(gs.flow.pre_battle->units.front())->side));
}

TEST(R24_31_Scouts, AnUnreadableOneIsReportedInPlayAndRefusedAtLoad) {
    GameState gs = v1_with({}, {"Scouts"});  // an older file's "Scouts" without its X (D-105)
    const std::vector<GameEvent> events = start(gs);
    const auto reports = events_of<event::UnreadableAbility>(events);
    ASSERT_EQ(reports.size(), 1u);
    EXPECT_EQ(reports.front().unit, kGants);
    EXPECT_EQ(reports.front().text, "Scouts");
    EXPECT_EQ(reports.front().rule, "24.31");
    EXPECT_EQ(gs.flow.battle_round, 1);  // nothing of it applied: no scout move
    EXPECT_EQ(load_problem("Scouts 6"),
              "24.31: unit 'Intercessor Squad' has \"Scouts 6\", whose Scouts can't be read; the engine applies Scouts, "
              "so the unit is refused (D-108)");
    EXPECT_EQ(load_problem("Scouts 6\""), "");
}

// ==== 24.32 Scout Move ====

TEST(R24_32_ScoutMove, TheMoveIsUpToX) {
    GameState gs = started(v1_with({}, {"Scouts 6\""}));
    (void)apply_action(gs, Side::B, action::StartScoutMove{kGants});
    ASSERT_TRUE(std::holds_alternative<decision::MoveModels>(gs.pending->kind));
    const Model& m = unit(gs, kGants).models.front();
    const action::ProposeModelMove too_far{m.id, {Position{m.position.x + in(6.1f), m.position.y, 0.0f}}, {}};
    EXPECT_EQ(rejection(gs, Side::B, too_far).front(),
              "24.32: model " + std::to_string(m.id.v) + " would move 6.10\" but the maximum distance is 6.00\"");
    const action::ProposeModelMove ok{m.id, {Position{m.position.x + in(5.9f), m.position.y, 0.0f}}, {}};
    EXPECT_TRUE(validate_action(gs, Side::B, ok).ok());
}

TEST(R24_32_ScoutMove, ItMustEndMoreThan8InchesFromEveryEnemyUnit) {
    GameState gs = started(v1_with({}, {"Scouts 6\""}));
    // 4.5" south: 7.5" from the Intercessors. Reverted, and the unit is still to resolve (03.02.01).
    const std::vector<GameEvent> refused = scout(gs, kGants, 0.0f, -4.5f);
    const auto reverted = events_of<event::UnitMoveReverted>(refused);
    ASSERT_EQ(reverted.size(), 1u);
    ASSERT_FALSE(reverted.front().reasons.empty());
    EXPECT_NE(reverted.front().reasons.front().find("24.32: unit 2 must end its scout move more than 8\" horizontally "
                                                    "from every enemy unit"),
              std::string::npos)
        << reverted.front().reasons.front();
    EXPECT_TRUE(pre_battle_pending_for(gs, Side::B));
    EXPECT_NEAR(min_y(unit(gs, kGants)), in(18.0f) + 14.25f, 0.01f);  // back where it started
    // 3.5" south: 8.5" away. It stands, and battle round 1 starts.
    const std::vector<GameEvent> made = scout(gs, kGants, 0.0f, -3.5f);
    ASSERT_EQ(events_of<event::UnitMoveCommitted>(made).size(), 1u);
    EXPECT_EQ(events_of<event::UnitMoveCommitted>(made).front().move_type, MoveType::Scout);
    EXPECT_EQ(gs.flow.battle_round, 1);
    EXPECT_NEAR(min_y(unit(gs, kGants)), in(14.5f) + 14.25f, 0.01f);
}

TEST(R24_32_ScoutMove, TheMoveEndProblemsAndTheReachSeeThe8Inches) {
    GameState gs = started(v1_with({}, {"Scouts 6\""}));
    (void)apply_action(gs, Side::B, action::StartScoutMove{kGants});
    propose_all(gs, 0.0f, -4.5f);
    const std::vector<std::string> problems = move_end_problems(gs);
    ASSERT_FALSE(problems.empty());
    EXPECT_EQ(problems.front().substr(0, 6), "24.32:");
    // The reach forbids ends within 8" (and EPS) of each enemy model, not just its engagement range.
    const Model& m = unit(gs, kGants).models.front();
    const std::optional<MoveReach> reach = move_reach(gs, m.id);
    ASSERT_TRUE(reach.has_value());
    EXPECT_FALSE(reach->must_end_unengaged);
    const Model& marine = unit(gs, kMarines).models.front();
    const auto ring = std::find_if(reach->forbidden.begin(), reach->forbidden.end(),
                                   [&](const ReachCircle& c) { return c.model == marine.id; });
    ASSERT_NE(ring, reach->forbidden.end());
    EXPECT_NEAR(ring->radius_mm, base_radius(m.base) + base_radius(marine.base) + in(8.0f) + EPS_MM, 0.001f);
    EXPECT_FALSE(ring->engagement);
}

TEST(R24_32_ScoutMove, ResetLeavesTheUnitToResolve) {
    GameState gs = started(v1_with({}, {"Scouts 6\""}));
    (void)apply_action(gs, Side::B, action::StartScoutMove{kGants});
    propose_all(gs, 2.0f, 0.0f);
    const std::vector<GameEvent> events = apply_action(gs, Side::B, action::ResetUnitMove{});
    EXPECT_EQ(events_of<event::UnitMoveReverted>(events).size(), 1u);
    EXPECT_TRUE(pre_battle_pending_for(gs, Side::B));
    EXPECT_EQ(gs.flow.pre_battle->units, (std::vector<UnitId>{kGants}));
    EXPECT_FALSE(gs.flow.move.has_value());
}

TEST(R24_32_ScoutMove, AScoutMoveSetsNoTurnFlag) {
    // 24.16 [HEAVY]'s "moved more than 3" this turn" is about a battle turn: a 6" scout move is made before the battle.
    GameState gs = started(v1_with({}, {"Scouts 6\""}));
    (void)scout(gs, kGants, 6.0f, 0.0f);
    ASSERT_EQ(gs.flow.battle_round, 1);
    EXPECT_FALSE(unit(gs, kGants).turn_flags.moved_over_3in);
    EXPECT_EQ(unit(gs, kGants).turn_flags, UnitTurnFlags{});
}

TEST(R24_32_ScoutMove, ItsPathFollows0301) {
    GameState gs = started(v1_with({}, {"Scouts 6\""}));
    (void)apply_action(gs, Side::B, action::StartScoutMove{kGants});
    const Model& m = unit(gs, kGants).models.front();
    // Off the battlefield's north edge.
    const action::ProposeModelMove off{m.id, {Position{m.position.x, in(24.5f), 0.0f}}, {}};
    const std::vector<std::string> reasons = rejection(gs, Side::B, off);
    EXPECT_TRUE(std::any_of(reasons.begin(), reasons.end(), [](const std::string& r) { return r.rfind("03.01", 0) == 0; }));
}

TEST(R24_32_ScoutMove, StartScoutMoveIsRefusedOutsideTheStep) {
    GameState gs = started(wh40k::test::load_v1_scenario());
    EXPECT_EQ(rejection(gs, Side::A, action::StartScoutMove{kMarines}).front(),
              "24.32: StartScoutMove is not possible now; waiting for Side A: select a unit to move (09.02)");
}

// ==== 01.03: the active player before the battle ====

TEST(R01_03_ActivePlayer, TheFirstTurnPlayerIsActiveThroughTheStepAndItsScoutMoves) {
    GameState gs = started(v1_with({}, {"Scouts 6\""}));
    EXPECT_EQ(active_side(gs), Side::A);
    (void)apply_action(gs, Side::B, action::StartScoutMove{kGants});
    EXPECT_EQ(decider(gs), Side::B);
    EXPECT_EQ(active_side(gs), Side::A);  // the selected-to-move exception is for a player's turn (01.03)
}

// ==== 24.20 Infiltrators ====

TEST(R24_20_Infiltrators, OutsideItsZoneMoreThan8InchesFromTheEnemyZoneAndUnits) {
    GameState gs = v1_by_hand(false);
    give(undeployed(gs, kMarines), {"Infiltrators"});
    (void)start(gs);
    ASSERT_EQ(decider(gs), Side::B);  // the side taking the second turn sets up first (D-081)
    (void)apply_action(gs, Side::B, legal_actions(gs, Side::B).front());  // the Termagants at Auto-place's spot
    // y = 9": each base's edge is 8.37" from the north zone (y = 18") and further from every Termagant.
    const action::DeployUnit forward = line_at(gs, kMarines, 9.0f);
    EXPECT_TRUE(set_up_problems(gs, Side::A, forward).empty());
    // y = 10": 7.37" from the north zone.
    const action::DeployUnit too_far = line_at(gs, kMarines, 10.0f);
    const std::vector<std::string> reasons = set_up_problems(gs, Side::A, too_far);
    ASSERT_EQ(reasons.size(), 5u);
    for (const std::string& r : reasons) EXPECT_TRUE(wh40k::test::is_rule_cited(r)) << r;
    EXPECT_EQ(reasons.front().substr(0, 6), "24.20:");
    EXPECT_NE(reasons.front().find("would be within 8\" of Side B's deployment zone (Infiltrators: set it up wholly "
                                   "within Side A's deployment zone, or more than 8\" from Side B's deployment zone and "
                                   "every enemy unit)"),
              std::string::npos)
        << reasons.front();
    // In its zone as any unit.
    EXPECT_TRUE(set_up_problems(gs, Side::A, line_at(gs, kMarines, 3.0f)).empty());
    (void)apply_action(gs, Side::A, forward);
    EXPECT_EQ(gs.flow.battle_round, 1);
}

TEST(R24_20_Infiltrators, WithoutTheAbilityTheZoneAlone) {
    GameState gs = v1_by_hand(false);
    (void)start(gs);
    (void)apply_action(gs, Side::B, legal_actions(gs, Side::B).front());
    const std::vector<std::string> reasons = set_up_problems(gs, Side::A, line_at(gs, kMarines, 9.0f));
    ASSERT_EQ(reasons.size(), 5u);
    EXPECT_EQ(reasons.front().substr(0, 6), "D-009:");
}

TEST(R24_20_Infiltrators, NotWithin8InchesOfAnEnemyUnitButInItsZoneAsAnyUnit) {
    GameState gs = v1_by_hand(false);
    give(undeployed(gs, kMarines), {"Infiltrators"});
    give(undeployed(gs, kGants), {"Infiltrators"});
    (void)start(gs);
    // The Termagants infiltrate first, in a line at y = 14.8" (more than 8" from the south zone, y = 6").
    const action::DeployUnit gants = line_at(gs, kGants, 14.8f);
    ASSERT_TRUE(set_up_problems(gs, Side::B, gants).empty());
    (void)apply_action(gs, Side::B, gants);
    // y = 9" is now within 8" of them: refused.
    const std::vector<std::string> reasons = set_up_problems(gs, Side::A, line_at(gs, kMarines, 9.0f));
    ASSERT_FALSE(reasons.empty());
    EXPECT_NE(reasons.front().find("would be within 8\" of model"), std::string::npos) << reasons.front();
    EXPECT_NE(reasons.front().find("of unit 2"), std::string::npos) << reasons.front();
    // Wholly within its own zone the 8" doesn't apply (y = 5.3": 8.9" away, but also the zone option).
    EXPECT_TRUE(set_up_problems(gs, Side::A, line_at(gs, kMarines, 5.3f)).empty());
}

TEST(R24_20_Infiltrators, TheScanGoesPastTheZoneWhenTheZoneHasNoSpot) {
    GameState gs = v1_by_hand(false);
    // A Light feature over the whole south zone: no model can be set up there (03.01, D-087).
    TerrainArea area;
    area.name = "Ruins";
    area.shape = polygon_shape({at(0, 0), at(24, 0), at(24, 6), at(0, 6)});
    TerrainFeature f;
    f.name = "Rubble";
    f.category = TerrainCategory::Light;
    f.shape = area.shape;
    area.features.push_back(f);
    gs.terrain.push_back(area);
    EXPECT_FALSE(propose_set_up(gs, kMarines).has_value());  // without the ability: no legal spot
    give(undeployed(gs, kMarines), {"Infiltrators"});
    const std::optional<action::DeployUnit> p = propose_set_up(gs, kMarines);
    ASSERT_TRUE(p.has_value());
    EXPECT_TRUE(set_up_problems(gs, Side::A, *p).empty());
    for (const ModelPlacement& m : p->models) {
        EXPECT_GT(m.position.y, in(6.0f));  // past the zone's front line
        EXPECT_LT(m.position.y, in(10.0f));  // more than 8" from the north zone
    }
}

TEST(R24_20_Infiltrators, TheAreaIsCoresForTheClientAndTheBots) {
    GameState gs = v1_by_hand(false);
    EXPECT_FALSE(infiltrators_area(gs, kMarines).has_value());
    give(undeployed(gs, kMarines), {"Infiltrators"});
    (void)start(gs);
    (void)apply_action(gs, Side::B, legal_actions(gs, Side::B).front());
    const std::optional<InfiltratorsArea> a = infiltrators_area(gs, kMarines);
    ASSERT_TRUE(a.has_value());
    EXPECT_EQ(a->side, Side::A);
    EXPECT_FLOAT_EQ(a->keep_away_mm, in(8.0f));
    EXPECT_FLOAT_EQ(a->enemy_zone.min_y, in(18.0f));
    EXPECT_FLOAT_EQ(a->own_zone.max_y, in(6.0f));
    EXPECT_EQ(a->enemy_models.size(), 10u);
}

TEST(R24_20_Infiltrators, AnUnreadableOneIsReportedInPlayAndRefusedAtLoad) {
    GameState gs = v1_by_hand(false);
    give(undeployed(gs, kGants), {"Infiltrators (Aura)"});
    (void)start(gs);
    // Set up as a unit without it (its zone), and reported as it is set up.
    EXPECT_FALSE(set_up_problems(gs, Side::B, line_at(gs, kGants, 9.0f)).empty());
    const std::vector<GameEvent> events = apply_action(gs, Side::B, legal_actions(gs, Side::B).front());
    const auto reports = events_of<event::UnreadableAbility>(events);
    ASSERT_EQ(reports.size(), 1u);
    EXPECT_EQ(reports.front().rule, "24.20");
    EXPECT_EQ(reports.front().text, "Infiltrators (Aura)");
    EXPECT_EQ(load_problem("Infiltrators (Aura)"),
              "24.20: unit 'Intercessor Squad' has \"Infiltrators (Aura)\", whose Infiltrators can't be read; the engine "
              "applies Infiltrators, so the unit is refused (D-108)");
    EXPECT_EQ(load_problem("Infiltrators"), "");
}

// ==== D108_Serialization ====

TEST(D108_Serialization, TheStepRoundTripsMidwayAndInAScoutMove) {
    GameState gs = started(v1_with({"Scouts 6\""}, {"Scouts 6\""}));
    (void)apply_action(gs, Side::A, action::SkipScoutMove{kMarines});
    const Json j = gs;
    EXPECT_EQ(j.at("flow").at("stage"), "PreBattle");
    EXPECT_EQ(j.at("flow").at("pre_battle"), Json::parse(R"({"units":[2],"resolved":[1,0]})"));
    EXPECT_EQ(j.at("pending"), Json::parse(R"({"side":"B","kind":"PreBattleAbilities"})"));
    EXPECT_EQ(j.get<GameState>(), gs);
    (void)apply_action(gs, Side::B, action::StartScoutMove{kGants});
    const Json moving = gs;
    EXPECT_EQ(moving.at("flow").at("move").at("type"), "Scout");
    EXPECT_EQ(moving.get<GameState>(), gs);
    // After the step, nothing of it is written.
    (void)apply_action(gs, Side::B, action::ResetUnitMove{});
    (void)apply_action(gs, Side::B, action::SkipScoutMove{kGants});
    EXPECT_FALSE(Json(gs).at("flow").contains("pre_battle"));
}

TEST(D108_Serialization, TheActionsAndEventsRoundTrip) {
    for (const GameAction& a : {GameAction{action::StartScoutMove{UnitId{7}}}, GameAction{action::SkipScoutMove{UnitId{7}}}}) {
        Json j;
        action::to_json(j, a);
        EXPECT_EQ(j.at("unit"), 7);
        GameAction back;
        action::from_json(j, back);
        EXPECT_EQ(back, a);
    }
    EXPECT_EQ(action_rule(action::StartScoutMove{}), "24.32");
    EXPECT_EQ(action_rule(action::SkipScoutMove{}), "24.31");
    for (const GameEvent& e : {GameEvent{event::PreBattleStarted{Side::B}}, GameEvent{event::ScoutMoveSkipped{UnitId{3}, Side::A}}}) {
        Json j;
        event::to_json(j, e);
        EXPECT_EQ(j.at("rule"), "24.31");
        GameEvent back;
        event::from_json(j, back);
        EXPECT_EQ(back, e);
    }
    EXPECT_EQ(move_type_from_name("Scout"), MoveType::Scout);
    EXPECT_EQ(move_type_rule(MoveType::Scout), "24.32");
    EXPECT_EQ(stage_from_name("PreBattle"), Stage::PreBattle);
    EXPECT_EQ(stage_rule(Stage::PreBattle), "24.31");
}

TEST(D108_Serialization, ThePreBattleStateIsOnlyGivenInItsStage) {
    GameState gs = started(v1_with({}, {"Scouts 6\""}));
    Json j = gs;
    j["flow"]["stage"] = "MoveUnits";
    EXPECT_THROW((void)j.get<GameState>(), DataError);
    Json k = gs;
    k["flow"].erase("pre_battle");
    EXPECT_THROW((void)k.get<GameState>(), DataError);
    Json unordered = gs;
    unordered["flow"]["pre_battle"]["units"] = Json::array({2, 1});
    EXPECT_THROW((void)unordered.get<GameState>(), DataError);
}

// ==== D108_Replays: format 6, older files converted ====

TEST(D108_Replays, AFormat5FileWithAScoutsUnitGainsOnlyItsSkips) {
    // m67 (the rosters, seed 1): the Genestealers' two units meet the step; the file never answered it.
    const Replay old = load_replay(std::filesystem::path(WH40K_REPLAY_DIR) / "m67_rosters_round1.json");
    ASSERT_EQ(old.format, kReplayFormatOwnTurnStratagems);
    const Replay now = with_roll_steps(old, repo_root());
    EXPECT_EQ(now.format, kReplayFormatCurrent);  // 6 in M106; 7 since M112 (D-114)
    std::vector<ReplayStep> without;
    std::size_t skips = 0;
    for (const ReplayStep& s : now.steps) {
        if (std::holds_alternative<action::SkipScoutMove>(s.action)) {
            ++skips;
        } else {
            without.push_back(s);
        }
    }
    EXPECT_EQ(skips, 2u);
    EXPECT_EQ(without, old.steps);
    const ReplayResult a = run_replay(old, repo_root());
    const ReplayResult b = run_replay(now, repo_root());
    ASSERT_TRUE(a.ok()) << a.reasons.front();
    ASSERT_TRUE(b.ok()) << b.reasons.front();
    EXPECT_EQ(a.final_state, b.final_state);
    EXPECT_EQ(replay_expectation(a.final_state), old.expect);
}

TEST(D108_Replays, AFileThatNeverMeetsTheStepConvertsToItself) {
    const Replay old = load_replay(std::filesystem::path(WH40K_REPLAY_DIR) / "m8_shooting.json");
    const Replay now = with_roll_steps(old, repo_root());
    EXPECT_EQ(now.steps, old.steps);
    EXPECT_EQ(now.format, kReplayFormatCurrent);  // 6 in M106; 7 since M112 (D-114)
    // Format 1 (inline) too: the legacy copy still plays.
    const Replay legacy = load_replay(repo_root() / "tests/data/legacy/m8_shooting_format1.json");
    EXPECT_TRUE(run_replay(legacy, repo_root()).ok());
}

TEST(D108_Replays, AnInlineFormat1GameWithAScoutsUnitSkipsTheStep) {
    // The rosters played inline for a few steps (format 1): the skips are made inside the run, as format 1's rolls.
    Match m(wh40k::test::load_rosters_scenario(), RollMode::Inline);
    ASSERT_TRUE(pre_battle_pending_for(m.state(), Side::B));
    Replay r = m.to_replay("inline");
    EXPECT_EQ(r.format, kReplayFormatRollsInline);
    const ReplayResult result = run_replay(r, repo_root());
    ASSERT_TRUE(result.ok());
    EXPECT_EQ(result.final_state.flow.battle_round, 1);  // both Genestealers units' scout moves skipped
    EXPECT_EQ(events_of<event::ScoutMoveSkipped>(result.events).size(), 2u);
}

// ==== D108_Replay: tests/replays/m106_scouts_infiltrators.json ====

namespace {

const std::filesystem::path kM106Replay = std::filesystem::path(WH40K_REPLAY_DIR) / "m106_scouts_infiltrators.json";
constexpr std::uint64_t kM106Seed = 106;

// The M106 replay: V1's armies set up by hand on V1's battlefield (an embedded initial state), the Intercessors and one
// Termagants unit with Scouts 6", the other Termagants unit with Infiltrators (stand-ins), Side A first. Built inline
// (format 1) and saved through with_roll_steps (format 6). `problem`: the first refused step.
Replay m106_replay(std::string& problem) {
    Replay r;
    r.description =
        "M106 (D-108): 24.20 Infiltrators and 24.31 / 24.32 Scouts on V1's armies set up by hand (24\" x 24\", zones 6\" "
        "deep; an embedded initial state with stand-in abilities): the Intercessors (unit 1, Side A) and the second "
        "Termagants unit (unit 3) have Scouts 6\", the first Termagants unit (unit 2) Infiltrators. Side A takes the "
        "first turn, so Side B sets up first: unit 2 infiltrates in two rows at y = 14.8\" and 16.3\" (more than 8\" "
        "from Side A's zone), then the Intercessors and unit 3 at the engine's proposals. The Resolve Pre-battle "
        "Abilities step, Side A first (FAQ Q54): the Intercessors' scout move 3\" north ends within 8\" of unit 2 and "
        "is undone (24.32); 4\" east stands. Then unit 3's scout move 2\" towards the battlefield's middle. Battle round 1 "
        "starts. Stops at Side A's first Move Units decision.";
    GameState init = v1_by_hand(true);
    give(undeployed(init, kMarines), {"Scouts 6\""});
    give(undeployed(init, UnitId{2}), {"Infiltrators"});
    give(undeployed(init, UnitId{3}), {"Scouts 6\""});
    init.dice.seed = kM106Seed;
    r.initial.state = init;
    GameState g = init;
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
    const auto move_unit = [&](UnitId id, float dx_in, float dy_in) {
        act(action::StartScoutMove{id});
        if (failed) return;
        std::vector<const Model*> order;
        for (const Model& m : g.find_unit(id)->models) order.push_back(&m);
        std::stable_sort(order.begin(), order.end(), [&](const Model* a, const Model* b) {
            return a->position.x * dx_in + a->position.y * dy_in > b->position.x * dx_in + b->position.y * dy_in;
        });
        std::vector<action::ProposeModelMove> moves;
        for (const Model* m : order) {
            moves.push_back({m->id, {Position{m->position.x + in(dx_in), m->position.y + in(dy_in), 0.0f}}, {}});
        }
        for (const action::ProposeModelMove& p : moves) act(p);
        act(action::CommitUnitMove{});
    };
    act(line_at(g, UnitId{2}, 14.8f));                          // B: unit 2 infiltrates
    if (!failed) act(legal_actions(g, decider(g)).front());     // A: the Intercessors at their proposal
    if (!failed) act(legal_actions(g, decider(g)).front());     // B: unit 3 at its proposal
    move_unit(kMarines, 0.0f, 3.0f);                            // within 8" of unit 2: undone
    move_unit(kMarines, 4.0f, 0.0f);
    if (!failed) {
        float x = 0.0f;
        for (const Model& m : g.find_unit(UnitId{3})->models) x += m.position.x;
        x /= static_cast<float>(g.find_unit(UnitId{3})->models.size());
        move_unit(UnitId{3}, x < in(12.0f) ? 2.0f : -2.0f, 0.0f);
    }
    while (!failed && g.pending && !(*g.pending == PendingDecision{Side::A, decision::MoveUnits{}})) {
        act(legal_actions(g, decider(g)).front());
    }
    r.expect = replay_expectation(g);
    return r;
}

}  // namespace

TEST(D108_Replay, TheInfiltratorsSetUpAndTheScoutMovesReplayWithCoreOnly) {
    const Replay saved = load_replay(kM106Replay);
    EXPECT_EQ(saved.format, kReplayFormatPreBattle);
    ASSERT_TRUE(saved.initial.state.has_value());
    const ReplayResult run = run_replay(saved, repo_root());
    ASSERT_TRUE(run.ok()) << "step " << *run.failed_step << ": " << run.reasons.front();
    EXPECT_EQ(replay_expectation(run.final_state), saved.expect);
    EXPECT_EQ(run.final_state.flow.battle_round, 1);
    EXPECT_EQ(run.final_state.pending, (PendingDecision{Side::A, decision::MoveUnits{}}));
    // Unit 2 set up outside its zone (Infiltrators); a scout move undone for 24.32, then two that stand.
    const Unit& gants = *run.final_state.find_unit(UnitId{2});
    EXPECT_FALSE(wholly_within_own_deployment_zone(run.final_state, gants));
    const auto reverted = events_of<event::UnitMoveReverted>(run.events);
    ASSERT_EQ(reverted.size(), 1u);
    EXPECT_EQ(reverted.front().unit, kMarines);
    ASSERT_FALSE(reverted.front().reasons.empty());
    EXPECT_EQ(reverted.front().reasons.front().substr(0, 6), "24.32:");
    std::vector<UnitId> scouted;
    for (const event::UnitMoveCommitted& c : events_of<event::UnitMoveCommitted>(run.events)) {
        if (c.move_type == MoveType::Scout) scouted.push_back(c.unit);
    }
    EXPECT_EQ(scouted, (std::vector<UnitId>{kMarines, UnitId{3}}));  // Side A first, then Side B (FAQ Q54)
    ASSERT_EQ(events_of<event::PreBattleStarted>(run.events).size(), 1u);
    EXPECT_EQ(events_of<event::PreBattleStarted>(run.events).front().first, Side::A);
    // The file is what the builder plays now (M112, D-114: both as format 7; the file stays format 6, converted).
    std::string problem;
    const Replay again = m106_replay(problem);
    EXPECT_TRUE(problem.empty()) << problem;
    EXPECT_EQ(Json(with_roll_steps(again, repo_root())).dump(2), Json(with_roll_steps(saved, repo_root())).dump(2));
}

// Writes tests/replays/m106_scouts_infiltrators.json. Run on purpose only:
//   wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D108_Replay.DISABLED_RegenerateM106Replay
TEST(D108_Replay, DISABLED_RegenerateM106Replay) {
    std::string problem;
    const Replay r = m106_replay(problem);
    ASSERT_TRUE(problem.empty()) << problem << " (after " << r.steps.size() << " steps)";
    const Replay paced = with_roll_steps(r, repo_root());
    const ReplayResult run = run_replay(paced, repo_root());
    ASSERT_TRUE(run.ok()) << "step " << *run.failed_step << ": " << run.reasons.front();
    save_replay(paced, kM106Replay);
}
