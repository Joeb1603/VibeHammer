// M91 (D-092): the bot plays terrain and objectives in every phase. Five features, each behind a MoveWeights key and at
// 0 exactly as M90: the army plan with terrain (plan_terrain), ShootingAim::reply with cover and sight (aim_terrain),
// holding fire to stay hidden (hold_fire, 13.09), the objective terms in charges (objective_charge) and in pile-ins and
// consolidations (objective_fight, in either player's turn). D-092: none measured better than the M90 bot, so all five
// default to 0 (the M91 bot at the defaults is the M90 bot); the tests switch them on (m91_weights).

#include <gtest/gtest.h>

#include <cstdint>
#include <filesystem>
#include <string>
#include <variant>
#include <vector>

#include "analysis/odds.hpp"
#include "analysis/terrain_sight.hpp"
#include "arena.hpp"
#include "bot.hpp"
#include "core/data/datasheet.hpp"
#include "core/data/scenario_loader.hpp"
#include "core/engine/engine.hpp"
#include "core/engine/replay.hpp"
#include "core/geometry/terrain_shape.hpp"
#include "core/rules/terrain.hpp"
#include "core/serialization/engine_json.hpp"
#include "core/serialization/json.hpp"
#include "core/state/objectives.hpp"
#include "normal/army_plan.hpp"
#include "normal/charge.hpp"
#include "normal/fight.hpp"
#include "normal/move_score.hpp"
#include "normal/objectives.hpp"
#include "normal/shooting.hpp"
#include "session.hpp"
#include "support/engine_helpers.hpp"
#include "support/monster_fixtures.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::ai;
namespace mf = wh40k::test::monsters;
using wh40k::test::at;
using wh40k::test::in;
using wh40k::test::repo_root;

namespace {

constexpr const char* kTerrainScenario = "data/scenarios/incursion_terrain_44x60.json";
constexpr const char* kObjectiveScenario = "data/scenarios/incursion_objectives_44x60.json";

TerrainShape rect_in(float x0, float x1, float y0, float y1) {
    return polygon_shape({at(x0, y0), at(x1, y0), at(x1, y1), at(x0, y1)});
}

// An area round a rectangle, with one feature of `category` in it (a Dense one 5" tall).
TerrainArea area_with(const std::string& name, const TerrainShape& area, const TerrainShape& feature,
                      TerrainCategory category) {
    TerrainFeature f;
    f.name = name + " feature";
    f.category = category;
    if (category == TerrainCategory::Dense) f.height_mm = in(5);
    f.shape = feature;
    TerrainArea a;
    a.name = name;
    a.shape = area;
    a.features.push_back(f);
    return a;
}

// The five M91 keys at 0: the M90 bot.
normal::MoveWeights m90_weights() {
    normal::MoveWeights w;
    w.plan_terrain = 0.0;
    w.aim_terrain = 0.0;
    w.hold_fire = 0.0;
    w.objective_charge = 0.0;
    w.objective_fight = 0.0;
    w.gone_to_ground = 0.0;  // M93 (D-094): off by default too
    w.command_reroll = 0.0;  // M95 (D-096): no stratagem, as the M90 bot played
    w.fire_overwatch = 0.0;  // M96 (D-097): on by default since M96, off for this older bot
    w.scout = 0.0;           // M106 (D-108): on by default since M106, off for this older bot
    w.purpose = 0.0;  // M156 (D-162): on by default since M156, off for this older bot
    w.aggression = 0.0;
    w.ranks = 0.0;  // D-194: on by default since D-194, off for this older bot
    return w;
}

// The five M91 keys at 1 (D-092: all five default to 0, so the features are switched on by hand here).
normal::MoveWeights m91_weights() {
    normal::MoveWeights w;
    w.plan_terrain = 1.0;
    w.aim_terrain = 1.0;
    w.hold_fire = 1.0;
    w.objective_charge = 1.0;
    w.objective_fight = 1.0;
    w.command_reroll = 0.0;  // M95 (D-096): m91_bot_game.json was played without stratagems
    w.fire_overwatch = 0.0;  // M96 (D-097): on by default since M96, off for this older bot
    w.scout = 0.0;           // M106 (D-108): on by default since M106, off for this older bot
    w.purpose = 0.0;  // M156 (D-162): on by default since M156, off for this older bot
    w.aggression = 0.0;
    w.ranks = 0.0;  // D-194: on by default since D-194, off for this older bot
    return w;
}

BotConfig config(const normal::MoveWeights& w) {
    BotConfig c;
    c.move = w;
    return c;
}

std::vector<Position> positions_of(const Unit& u) {
    std::vector<Position> out;
    for (const Model& m : u.models) out.push_back(m.position);
    return out;
}

std::string per_game_field(const std::string& line, const std::string& key) {
    const std::size_t at = line.find(key + " ");
    if (at == std::string::npos) return "";
    const std::size_t start = at + key.size() + 1;
    return line.substr(start, line.find_first_of(" \n", start) - start);
}

// A tall dense wall (13.10 / 13.11) across the board between y = 31" and 32", in its own area.
TerrainArea wall_across() {
    return area_with("Wall", rect_in(0.5f, 43.5f, 30.8f, 32.2f), rect_in(0.5f, 43.5f, 31.0f, 32.0f),
                     TerrainCategory::Dense);
}

}  // namespace

// ==== 1. The army plan with terrain (plan_terrain) ====

TEST(M91_ArmyPlan, TheSightHelpersSeeAndCoverAsTheRulesSay) {
    GameState gs = mf::fixture(false, Side::A);
    // The Havocs (east of the Tyrant on its line) see it in the open, and it has no cover.
    {
        analysis::TerrainSight sight(gs);
        const analysis::UnitView v = analysis::unit_view(sight, gs.units[mf::kHavocs], gs.units[mf::kTyrant], true);
        EXPECT_TRUE(v.visible);
        EXPECT_FALSE(v.cover);
    }
    // 13.08: the Tyrant Guard (INFANTRY) within an area has area cover; the Tyrant (MONSTER) in one doesn't.
    gs.terrain = {area_with("Crater", rect_in(1.0f, 30.0f, 28.0f, 44.0f), rect_in(1.2f, 1.6f, 43.0f, 43.5f),
                            TerrainCategory::Exposed)};
    analysis::TerrainSight sight(gs);
    EXPECT_TRUE(analysis::area_cover_now(sight, gs.units[mf::kGuard]));
    EXPECT_FALSE(analysis::area_cover_now(sight, gs.units[mf::kTyrant]));
    // 13.10 / 13.11: a dense wall between the Legionaries and the Lord (north-west, y 36) blocks every line.
    gs.terrain = {wall_across()};
    analysis::TerrainSight walled(gs);
    EXPECT_FALSE(analysis::unit_view(walled, gs.units[mf::kLegionaries], gs.units[mf::kLord], true).visible);
}

TEST(M91_ArmyPlan, AStandingShooterThatCantSeeItsTargetRatesItsShotsAtNothing) {
    // The Havocs at (39.5, 30) and the Lord at (16, 36), within lascannon range; a wall between them.
    GameState gs = mf::fixture(false, Side::A);
    start_game(gs);
    analysis::OddsCache cache;
    const normal::LoneExchange open = normal::lone_exchange(cache, gs, gs.units[mf::kHavocs].id, gs.units[mf::kLord].id);
    gs.terrain = {area_with("Wall", rect_in(27.0f, 29.0f, 20.0f, 44.0f), rect_in(27.5f, 28.5f, 20.0f, 44.0f),
                            TerrainCategory::Dense)};
    analysis::TerrainSight sight(gs);
    const normal::PlanTerrain off{&sight, 0.0};
    const normal::PlanTerrain on{&sight, 1.0};
    const normal::LoneExchange zero = normal::lone_exchange(cache, gs, gs.units[mf::kHavocs].id, gs.units[mf::kLord].id, &off);
    const normal::LoneExchange walled = normal::lone_exchange(cache, gs, gs.units[mf::kHavocs].id, gs.units[mf::kLord].id, &on);
    EXPECT_DOUBLE_EQ(zero.value, open.value);  // at weight 0, as before M91
    ASSERT_EQ(open.mode, normal::AttackMode::Shoot);
    // The standing Havocs' lascannons see nothing past the wall: their shooting rates nothing, so the exchange is worth
    // less (and a charge, if anything, is its better mode).
    EXPECT_LT(walled.value, open.value);
}

TEST(M91_ArmyPlan, ATargetInAnAreaIsHarderToShoot) {
    // The Havocs on the Tyrant Guard (INFANTRY): in a crater it has the benefit of cover (13.08: BS + 1).
    GameState gs = mf::fixture(false, Side::A);
    start_game(gs);
    analysis::OddsCache cache;
    gs.terrain = {area_with("Crater", rect_in(1.0f, 11.0f, 36.0f, 44.0f), rect_in(1.2f, 1.6f, 43.0f, 43.5f),
                            TerrainCategory::Exposed)};
    analysis::TerrainSight sight(gs);
    const normal::PlanTerrain off{&sight, 0.0};
    const normal::PlanTerrain on{&sight, 1.0};
    const normal::LoneExchange plain = normal::lone_exchange(cache, gs, gs.units[mf::kHavocs].id, gs.units[mf::kGuard].id, &off);
    const normal::LoneExchange cover = normal::lone_exchange(cache, gs, gs.units[mf::kHavocs].id, gs.units[mf::kGuard].id, &on);
    EXPECT_LT(cover.value, plain.value);
}

TEST(M91_ArmyPlan, AtWeightZeroTheArmyPlanIsM90s) {
    GameState gs = mf::fixture(false, Side::A);
    start_game(gs);
    gs.terrain = {wall_across()};
    analysis::OddsCache cache;
    analysis::TerrainSight sight(gs);
    const normal::PlanTerrain off{&sight, 0.0};
    EXPECT_EQ(normal::army_plan(cache, gs, Side::A, &off), normal::army_plan(cache, gs, Side::A));
    EXPECT_FALSE(normal::plan_terrain_on(gs, m90_weights()));
    EXPECT_FALSE(normal::plan_terrain_on(gs, normal::MoveWeights{}));  // D-092: off by default
    EXPECT_TRUE(normal::plan_terrain_on(gs, m91_weights()));
}

// ==== 2. and 3. ShootingAim::reply with terrain; holding fire to stay hidden (13.09) ====

namespace {

// The monsters fixture with Side A first and terrain at the start (the 13.09 record is kept only with terrain), the
// Havocs in a ruin with a Dense feature, every enemy unit more than 15" away, at Side A's Shoot decision.
GameState havocs_in_ruin(bool one_model) {
    GameState gs = mf::fixture(false, Side::A);
    mf::place_rank(gs.units[mf::kHavocs], 39.5f, 8.0f);
    // The Hive Tyrant with its datasheet's heavy venom cannon (36"): a reply from beyond the Havocs' 15" if they're seen.
    const Datasheet tyrant = load_datasheet(repo_root() / "data/units/tyranids/hive_tyrant.json");
    gs.units[mf::kTyrant].models[0].weapons.push_back(*tyrant.find_weapon("Heavy venom cannon"));
    if (one_model) {
        // One lascannon Havoc (the champion, first, carries a plasma gun).
        Unit& h = gs.units[mf::kHavocs];
        h.models.erase(h.models.begin(), h.models.end() - 1);
    }
    gs.terrain = {area_with("Ruin", rect_in(33.0f, 44.0f, 6.0f, 10.0f), rect_in(33.2f, 33.6f, 6.2f, 6.6f),
                            TerrainCategory::Dense)};
    start_game(gs);
    mf::play_until(gs, [](const GameState& g) {
        return g.pending && std::holds_alternative<decision::Shoot>(g.pending->kind);
    });
    return gs;
}

bool every_model_hidden(GameState& gs, std::size_t unit) {
    TerrainView view(gs);
    const Unit& u = gs.units[unit];
    for (const Model& m : u.models) {
        if (!view.hidden(u, m)) return false;
    }
    return true;
}

}  // namespace

TEST(M91_HoldFire, OnlyAHideableEndIsScoredHoldingFire) {
    GameState gs = havocs_in_ruin(false);
    ASSERT_TRUE(every_model_hidden(gs, mf::kHavocs));
    analysis::OddsCache cache;
    const normal::MoveScoreContext on(cache, gs, gs.units[mf::kHavocs].id, m91_weights());
    EXPECT_TRUE(on.may_hold_fire(positions_of(gs.units[mf::kHavocs])));
    const normal::MoveScoreContext off(cache, gs, gs.units[mf::kHavocs].id, m90_weights());
    EXPECT_FALSE(off.may_hold_fire(positions_of(gs.units[mf::kHavocs])));
    // Outside the ruin there is nothing to hide in.
    std::vector<Position> out = positions_of(gs.units[mf::kHavocs]);
    for (Position& p : out) p.y += in(6.0f);
    EXPECT_FALSE(on.may_hold_fire(out));
}

TEST(M91_HoldFire, TheShootingPhaseAgreesWithTheMoveScore) {
    for (const bool one_model : {false, true}) {
        SCOPED_TRACE(one_model);
        GameState gs = havocs_in_ruin(one_model);
        ASSERT_TRUE(every_model_hidden(gs, mf::kHavocs));
        analysis::OddsCache cache;
        const normal::ShootTerrain terrain{std::make_shared<analysis::TerrainSight>(gs), m91_weights()};
        std::vector<UnitId> held;
        const std::optional<normal::ShootingChoice> c =
            normal::choose_shooting(cache, gs, legal_actions(gs, Side::A), 0.0, &terrain, &held);
        // The move score of the Havocs' stay, as the Shooting phase judged it.
        const normal::ArmyPlan plan = normal::army_plan(cache, gs, Side::A);
        normal::MoveScoreContext ctx(cache, gs, gs.units[mf::kHavocs].id, m91_weights(), &plan, terrain.sight);
        normal::PlannedEnd stay{MoveType::Normal, positions_of(gs.units[mf::kHavocs]), 0.0f};
        const normal::MoveScore s = normal::refine_move_score(ctx, stay, gs, 0, false);
        const bool havocs_held = std::find(held.begin(), held.end(), gs.units[mf::kHavocs].id) != held.end();
        EXPECT_EQ(havocs_held, s.holds_fire);
        if (havocs_held) EXPECT_TRUE(!c || c->unit != gs.units[mf::kHavocs].id);
        // At hold_fire 0 nothing is held.
        const normal::ShootTerrain zero{terrain.sight, m90_weights()};
        std::vector<UnitId> none;
        (void)normal::choose_shooting(cache, gs, legal_actions(gs, Side::A), 0.0, &zero, &none);
        EXPECT_TRUE(none.empty());
    }
}

TEST(M91_HoldFire, AWeakVolleyHoldsFireAndAStrongOneShoots) {
    // One lascannon Havoc hidden in the ruin: its volley is worth less than the reply it avoids, so it holds fire. The
    // whole unit's five heavy weapons are worth more.
    analysis::OddsCache cache;
    for (const bool one_model : {true, false}) {
        SCOPED_TRACE(one_model);
        GameState gs = havocs_in_ruin(one_model);
        const normal::ShootTerrain terrain{std::make_shared<analysis::TerrainSight>(gs), m91_weights()};
        std::vector<UnitId> held;
        (void)normal::choose_shooting(cache, gs, legal_actions(gs, Side::A), 0.0, &terrain, &held);
        const bool havocs_held = std::find(held.begin(), held.end(), gs.units[mf::kHavocs].id) != held.end();
        EXPECT_EQ(havocs_held, one_model);
    }
}

// ==== 4. Objectives in charges (objective_charge) ====

namespace {

// After a successful charge in V1 (the Intercessors engaged with the Termagants), with a mission scoring from round 1
// and one area round both units' fight.
GameState charged_on_area() {
    GameState gs = wh40k::test::after_successful_charge();
    Mission mission;
    mission.first_scoring_round = 1;
    mission.objectives.push_back(wh40k::test::objective_area("Centre", gs.units[0].models[2].position, 6.0f));
    gs.mission = mission;
    gs.result_rule = ResultRule::Mission;
    for (Unit& u : gs.units) {
        u.points = u.side == Side::A ? 80 : 55;
        u.starting_wounds = 0;
        for (const Model& m : u.models) u.starting_wounds += m.characteristics.wounds;
    }
    return gs;
}

}  // namespace

TEST(M91_Charge, AChargeEndingOnAnAreaGainsTheObjectiveTerms) {
    const GameState gs = charged_on_area();
    analysis::OddsCache cache;
    const normal::ArmyPlan plan = normal::no_plan(gs, Side::A);
    const normal::ChargeObjectives objectives{&plan, 1.0};
    const std::vector<UnitId> targets{gs.units[1].id};
    const int turns = normal::turns_left(gs);
    const double plain = normal::charged_value(cache, gs, gs.units[0].id, targets, turns);
    const double with = normal::charged_value(cache, gs, gs.units[0].id, targets, turns, nullptr, &objectives);
    EXPECT_GT(with, plain);
    EXPECT_TRUE(normal::objective_charge_on(gs, m91_weights()));
    EXPECT_FALSE(normal::objective_charge_on(gs, m90_weights()));
}

TEST(M91_Charge, ChargingAUnitThatHoldsAnAreaCountsTheControlItCosts) {
    const GameState gs = charged_on_area();
    const normal::ArmyPlan plan = normal::no_plan(gs, Side::A);
    const normal::ChargeObjectives objectives{&plan, 1.0};
    const int turns = normal::turns_left(gs);
    // The same end positions, the Termagants untouched or cut down to a tenth by the fight.
    const std::vector<normal::UnitShare> untouched{{gs.units[1].id, 1.0}};
    const std::vector<normal::UnitShare> cut{{gs.units[1].id, 0.1}};
    const double full = normal::charge_objective_value(gs, gs.units[0].id, 1.0, untouched, turns, objectives);
    const double broken = normal::charge_objective_value(gs, gs.units[0].id, 1.0, cut, turns, objectives);
    EXPECT_GT(broken, full);
    // The outlook counts the target's OC at the share left (rounded): 10 Termagants with OC 2 each in range.
    const std::optional<normal::ObjectiveOutlook> o =
        normal::objective_outlook(gs, gs.units[0], plan, turns, 1.0, cut);
    ASSERT_TRUE(o.has_value());
    const std::optional<normal::ObjectiveOutlook> o_full = normal::objective_outlook(gs, gs.units[0], plan, turns, 1.0);
    ASSERT_TRUE(o_full.has_value());
    EXPECT_LT(o->areas[0].them_now, o_full->areas[0].them_now);
}

// ==== 5. Objectives in pile-ins and consolidations (objective_fight) ====

TEST(M91_FightMoves, TheFightOutlookCoversTheEnemysTurnToo) {
    GameState gs = wh40k::test::objective_consolidation_state(2.0f);
    gs.mission->first_scoring_round = 1;
    // Side A's turn: our own outlook (the enemy scores next at the end of this turn, we after its turn).
    const std::optional<normal::ObjectiveOutlook> ours = normal::fight_outlook(gs, gs.units[0], 1.0);
    ASSERT_TRUE(ours.has_value());
    EXPECT_TRUE(ours->next.theirs);
    EXPECT_TRUE(ours->next.ours);
    // Side B's units in Side A's turn: control at the end of this turn is what Side B scores next, for certain.
    const std::optional<normal::ObjectiveOutlook> theirs = normal::fight_outlook(gs, gs.units[1], 1.0);
    ASSERT_TRUE(theirs.has_value());
    EXPECT_TRUE(theirs->next.ours);
    EXPECT_FALSE(theirs->next.theirs);
    ASSERT_EQ(theirs->areas.size(), 1u);
    EXPECT_EQ(theirs->areas[0].them_now, 0);  // Side A has no model in the area yet
    EXPECT_DOUBLE_EQ(theirs->areas[0].reach.p_below(1.0), 1.0);  // its level then: what it has now
    // No mission, or weight 0: none.
    EXPECT_FALSE(normal::fight_outlook(gs, gs.units[0], 0.0).has_value());
}

TEST(M91_FightMoves, AnObjectiveConsolidationIsWeighedWithTheObjectiveTerms) {
    GameState gs = wh40k::test::objective_consolidation_state(2.0f);
    analysis::OddsCache cache;
    const std::vector<GameAction> legal = legal_actions(gs, Side::A);
    const std::optional<PolicyResult> r = normal::decide_consolidation(cache, gs, Side::A, legal, 1, m91_weights());
    ASSERT_TRUE(r.has_value());
    ASSERT_TRUE(std::holds_alternative<action::StartConsolidation>(r->action)) << r->reason;
    EXPECT_NE(r->reason.find("for objectives"), std::string::npos) << r->reason;
    // At objective_fight 0: M90's rule, unweighed.
    const std::optional<PolicyResult> m90 = normal::decide_consolidation(cache, gs, Side::A, legal, 1, m90_weights());
    ASSERT_TRUE(m90.has_value());
    EXPECT_NE(m90->reason.find("more model"), std::string::npos) << m90->reason;
    EXPECT_EQ(m90->reason.find("for objectives"), std::string::npos) << m90->reason;
}

// ==== Regression, arena ====

TEST(M91_Regression, TheNewKeysAtZeroPlayTheTerrainAndObjectiveScenariosAsM90) {
    // The M90 Release arena, seed 1 (`--per-game 1`, default weights then).
    const struct {
        const char* scenario;
        const char* actions;
        const char* state;
        const char* trace;
    } pins[] = {{kTerrainScenario, "9c6b9bcb488645f6", "8579428bf9b38de7", "1d36bca544e99b70"},
                // M93 (D-094): the objective scenario's objectives are markers (14.01.01), so its game is pinned under
                // M93's rules (M90's pins: 0f541058be8987ce, 7d146f09e35eecf6, a4954478d7e5ca05).
                {kObjectiveScenario,
#ifdef _MSC_VER
                 // MSVC: the same game (the state and the trace match) but a different action list hash, most likely from
                 // maths-library rounding in a bot move's intermediate path points (the state keeps only end positions).
                 "8d691b9a84524233",
#else
                 "81801bcdeb01f533",
#endif
                 "7d9134cb99f716bb", "74ddad59a65e01fe"}};
    // M94 (D-095): each roll is a step of its own, so the actions hashes changed (dd02111be5230c80 and
    // ab644a7bf2f340a3 before); the states and the traces did not. M95 (D-096): each declined window is a step too, and
    // a random D is rolled per attack, so they changed again (bb8f3dbb43e36153 and d8f001f46a0e9dd8 at M94); the states
    // and the traces did not. M96 (D-097): the windows that follow no roll are declined steps too, so they changed
    // again (7af6666cb29a26c5 and eb8b53f897ee6117 at M95); the states and the traces did not. M97 (D-099): Crushing
    // Impact's windows after a MONSTER's charge are declined steps too, so the objective scenario's changed again
    // (8507c4b7457ea109 at M96; the terrain scenario's game has no such window); the states and the traces did not.
    // M103 (D-105): the final states' JSON holds the regenerated datasheets' ability names ("Deadly Demise D3"; no
    // Stealth for the Genestealers), so the state hashes changed (e3f0d22c61823516 and a72929b923c9055d before); the
    // actions and the traces did not. M104 (D-106): 24.08 Deadly Demise is resolved, so each game rolls one once a Tyranid
    // MONSTER is destroyed and goes on differently from there (the terrain scenario's 14b0b35639105408, 6f3cc2199906f1c1
    // and 54c0dfee123ead1b before; the objective scenario's cf67a8a2342b8257, 9a7423f1b283366e and 1991fde7d6fe9d5c).
    // M106 (D-108): the Genestealers' scout moves are skipped by the bots' sessions (the `scout` key is 0), each a step of
    // its own, so the actions hashes changed (e3ccfce3ea3284f1 and d64ba47e6a118648 before); the states and the traces
    // did not.
    for (const auto& pin : pins) {
        SCOPED_TRACE(pin.scenario);
        const GameState scenario = load_scenario(repo_root() / pin.scenario, repo_root());
        const PerGameReport r = run_per_game(scenario, 1, 1, config(m90_weights()), config(m90_weights()));
        EXPECT_TRUE(r.clean);
        EXPECT_EQ(per_game_field(r.text, "actions"), pin.actions);
        EXPECT_EQ(per_game_field(r.text, "state"), pin.state);
        EXPECT_EQ(per_game_field(r.text, "trace"), pin.trace);
    }
}

TEST(M91_Arena, TheSummaryHasTheNewLines) {
    const GameState scenario = load_scenario(repo_root() / kTerrainScenario, repo_root());
    const ArenaResult r = run_arena(scenario, 1, 1, BotConfig{}, BotConfig{});
    EXPECT_TRUE(r.clean());
    const std::string text = format_arena(r, scenario);
    EXPECT_NE(text.find("holds of fire a game (M91)"), std::string::npos) << text;
    EXPECT_NE(text.find("charges onto an objective a game (M91)"), std::string::npos) << text;
}


TEST(M91_Regression, TheDefaultsAreTheM90Bot) {
    // D-092: all five keys default to 0.
    const normal::MoveWeights w;
    EXPECT_EQ(w.plan_terrain, 0.0);
    EXPECT_EQ(w.aim_terrain, 0.0);
    EXPECT_EQ(w.hold_fire, 0.0);
    EXPECT_EQ(w.objective_charge, 0.0);
    EXPECT_EQ(w.objective_fight, 0.0);
}

// ==== The M91 replay: tests/replays/m91_bot_game.json ====

namespace {

constexpr std::uint64_t kM91Seed = 6;  // chosen by M91_Replay.DISABLED_SearchM91Seed (the first of 1-40 with both)
constexpr const char* kM91File = "m91_bot_game.json";

std::filesystem::path m91_replay_path() { return std::filesystem::path(WH40K_REPLAY_DIR) / kM91File; }

struct M91Game {
    Replay replay;
    GameRecord record;
};

// A whole game on the terrain scenario, the bot on both sides with the five M91 features on (they default to 0,
// D-092), through GameSession as M87's and M89's; replaying it needs only core.
M91Game play_m91_bot_game(std::uint64_t seed = kM91Seed) {
    M91Game g;
    g.replay.description =
        "M91: a whole game played by the bot on both sides of the terrain scenario "
        "(data/scenarios/incursion_terrain_44x60.json) with dice seed " +
        std::to_string(seed) +
        ", with the five M91 features switched on (D-092; off by default): terrain in the army plan and the shooting "
        "aim, holding fire to stay hidden, the objective terms in charges and in pile-ins and consolidations. It has a "
        "charge onto an objective and an Objective Consolidation (12.08). Replaying it needs only the engine.";
    g.replay.initial.scenario = kTerrainScenario;
    g.replay.initial.seed = seed;
    wh40k::client::GameSession session(replay_initial_state(g.replay, repo_root()));
    g.record = play_bot_session(session, config(m91_weights()), config(m91_weights()), 5000);
    g.replay.steps = session.history();
    g.replay.format = kReplayFormatCurrent;  // M94 (D-095) to M106 (D-108): each roll, window and pre-battle answer a step
    g.replay.expect = replay_expectation(session.state());
    return g;
}

int objective_consolidations(const std::vector<GameEvent>& events) {
    int n = 0;
    for (const GameEvent& e : events) {
        if (const auto* c = std::get_if<event::ConsolidationStarted>(&e); c != nullptr && c->objective) ++n;
    }
    return n;
}

}  // namespace

TEST(M91_Replay, TheBotGameReplaysToItsResultWithCoreOnly) {
    const Replay saved = load_replay(m91_replay_path());
    ASSERT_TRUE(saved.initial.scenario.has_value());
    EXPECT_EQ(*saved.initial.scenario, kTerrainScenario);
    EXPECT_EQ(saved.initial.seed, kM91Seed);
    const ReplayResult first = run_replay(saved, repo_root());
    ASSERT_TRUE(first.ok()) << "step " << *first.failed_step << ": " << first.reasons.front();
    EXPECT_EQ(replay_expectation(first.final_state), saved.expect);
    const ReplayResult second = run_replay(saved, repo_root());
    ASSERT_TRUE(second.ok());
    EXPECT_EQ(first.final_state, second.final_state);  // deterministic
    ASSERT_TRUE(first.final_state.result.has_value());
    EXPECT_GT(objective_consolidations(first.events), 0);
}

TEST(M91_Replay, TheSavedFileMatchesTheGame) {
    // The bot with the features on and the replay's seed plays exactly the saved game now (D-054), clean, with a charge
    // onto an objective.
    // M94 (D-095): compared as format 2 (each roll a step), however the file was written.
    const Replay saved = with_roll_steps(load_replay(m91_replay_path()), repo_root());
    const M91Game g = play_m91_bot_game();
    EXPECT_TRUE(g.record.finished);
    EXPECT_EQ(g.record.rejected, 0u);
    EXPECT_EQ(g.record.reverted, 0u);
    EXPECT_EQ(g.record.fallbacks, 0u);
    EXPECT_GT(g.record.charges_onto_areas[0] + g.record.charges_onto_areas[1], 0);
    ASSERT_EQ(saved.steps.size(), g.replay.steps.size());
    for (std::size_t i = 0; i < saved.steps.size(); ++i) {
        ASSERT_EQ(Json(saved.steps[i]).dump(), Json(g.replay.steps[i]).dump()) << "step " << i;
    }
    EXPECT_EQ(Json(saved).dump(2), Json(g.replay).dump(2));
}

// Writes tests/replays/m91_bot_game.json. Run on purpose only:
//   wh40k_ai_tests --gtest_also_run_disabled_tests --gtest_filter=M91_Replay.DISABLED_RegenerateM91BotGameReplay
TEST(M91_Replay, DISABLED_RegenerateM91BotGameReplay) {
    const M91Game g = play_m91_bot_game();
    ASSERT_TRUE(g.record.finished);
    ASSERT_EQ(g.record.rejected, 0u);
    ASSERT_EQ(g.record.reverted, 0u);
    ASSERT_EQ(g.record.fallbacks, 0u);
    ASSERT_GT(g.record.charges_onto_areas[0] + g.record.charges_onto_areas[1], 0);
    ASSERT_GT(g.record.objective_consolidations[0] + g.record.objective_consolidations[1], 0);
    const ReplayResult r = run_replay(g.replay, repo_root());
    ASSERT_TRUE(r.ok()) << "step " << *r.failed_step << ": " << r.reasons.front();
    if (::testing::Test::HasFailure()) return;  // never overwrite the committed replay with a broken game
    save_replay(g.replay, m91_replay_path());
}

// Prints, per seed, what the game shows (run on purpose, in Release if possible):
//   wh40k_ai_tests --gtest_also_run_disabled_tests --gtest_filter=M91_Replay.DISABLED_SearchM91Seed
TEST(M91_Replay, DISABLED_SearchM91Seed) {
    for (std::uint64_t seed = 1; seed <= 40; ++seed) {
        const M91Game g = play_m91_bot_game(seed);
        const int charges = g.record.charges_onto_areas[0] + g.record.charges_onto_areas[1];
        const int consolidations = g.record.objective_consolidations[0] + g.record.objective_consolidations[1];
        const int holds = g.record.holds_of_fire[0] + g.record.holds_of_fire[1];
        std::printf("seed %llu: steps %zu, charges onto areas %d, objective consolidations %d, holds of fire %d%s\n",
                    static_cast<unsigned long long>(seed), g.replay.steps.size(), charges, consolidations, holds,
                    charges > 0 && consolidations > 0 && g.record.finished ? "  <- shows both" : "");
        std::fflush(stdout);
        if (charges > 0 && consolidations > 0 && g.record.finished) return;
    }
}
