// M156 (D-162, playtest item 6): the bot plays for the mission. The arena counts idle unit-turns (a unit on the
// battlefield at the end of its own turn more than 12" from every enemy unit and every objective that neither shot nor
// was selected to fight); `purpose` gives a unit the army plan leaves with nowhere to go a heading (the closer, in turns,
// of its closest enemy unit and the nearest objective with VP its side doesn't control), and `aggression` counts the
// unit's own losses on the move score's line, and its survival term, x (1 - aggression).

#include <gtest/gtest.h>

#include <algorithm>
#include <initializer_list>
#include <optional>
#include <stdexcept>
#include <string>
#include <variant>
#include <vector>

#include "arena.hpp"
#include "bot.hpp"
#include "core/engine/actions.hpp"
#include "core/engine/engine.hpp"
#include "core/engine/events.hpp"
#include "core/geometry/distance.hpp"
#include "core/state/queries.hpp"
#include "normal/army_plan.hpp"
#include "normal/move_score.hpp"
#include "normal/movement.hpp"
#include "normal/value.hpp"
#include "simulator.hpp"
#include "support/monster_fixtures.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::ai;
using namespace wh40k::ai::normal;
using wh40k::ai::analysis::OddsCache;
namespace mf = wh40k::test::monsters;

namespace {

// The roster scenario's units by id (D-076: Side A first), as M83's tests.
constexpr UnitId kLord{2};
constexpr UnitId kHavocs{4};
constexpr UnitId kBoltguns{5};
constexpr UnitId kTermagants{6};
constexpr UnitId kGuard{9};

GameState rosters_with(std::initializer_list<UnitId> ids) {
    const GameState all = wh40k::test::load_rosters_scenario();
    GameState gs = all;
    gs.units.clear();
    for (const Unit& u : all.units) {
        if (std::find(ids.begin(), ids.end(), u.id) != ids.end()) gs.units.push_back(u);
    }
    return gs;
}

Unit& unit(GameState& gs, UnitId id) {
    Unit* u = gs.find_unit(id);
    if (u == nullptr) throw std::logic_error("no such unit");
    return *u;
}

GameState at_move_units(GameState gs, Side first = Side::A) {
    gs.first_turn = first;
    start_game(gs);
    mf::play_until(gs, [](const GameState& g) {
        return g.pending && std::holds_alternative<decision::MoveUnits>(g.pending->kind);
    });
    return gs;
}

// An objective area of 6" across at (x, y) inches, worth 2 VP to each side.
ObjectiveArea area_at(const std::string& name, float x, float y) {
    ObjectiveArea a;
    a.name = name;
    a.centre = wh40k::test::at(x, y);
    a.diameter_mm = inches_to_mm(6.0f);
    a.vp = {2, 2};
    return a;
}

// The Havocs (lascannons 48") at the south edge, the Termagants 45" north of them: beyond the Termagants' reach, and
// outreached by the Havocs, so M83's lone approach skips them (M83_Normal.AnOutreachedUnitKeepsItsMove). Side B moves.
GameState outreached_termagants() {
    GameState gs = rosters_with({kLord, kHavocs, kTermagants, kGuard});
    mf::place_rank(unit(gs, kHavocs), 15.0f, 4.0f);
    mf::place_rank(unit(gs, kLord), 42.0f, 2.0f);
    mf::place_rank(unit(gs, kTermagants), 12.0f, 50.0f);
    mf::place_rank(unit(gs, kGuard), 38.0f, 58.0f);
    return gs;
}

// The M155 bot's weights (both M156 keys 0), and `purpose` alone on.
MoveWeights m155_weights() {
    MoveWeights w;
    w.purpose = 0.0;
    w.aggression = 0.0;
    return w;
}

MoveWeights purposeful() {
    MoveWeights w = m155_weights();
    w.purpose = 0.2;
    return w;
}

}  // namespace

// ---- the arena's idle unit-turns ----

TEST(M156_Arena, AUnitFarFromEverythingThatDidNotActIsIdleAtTheEndOfItsTurn) {
    // The Chaos Lord far from every enemy unit, the Legionaries within 12" of the Termagants: at the end of side A's
    // turn the Lord is idle, the Legionaries are not; side B's units are not counted (it isn't their turn).
    GameState gs = rosters_with({kLord, kBoltguns, kTermagants, kGuard});
    mf::place_rank(unit(gs, kBoltguns), 15.0f, 4.0f);
    mf::place_rank(unit(gs, kTermagants), 15.0f, 14.0f);
    mf::place_rank(unit(gs, kLord), 40.0f, 30.0f);
    mf::place_rank(unit(gs, kGuard), 5.0f, 58.0f);
    TeamworkCounter counter;
    counter.observe({GameEvent{event::TurnStarted{1, Side::A}}, GameEvent{event::TurnEnded{1, Side::A}}}, gs);
    const TeamworkStats t = counter.stats();
    EXPECT_EQ(t.unit_turns[0], 2);
    EXPECT_EQ(t.idle_unit_turns[0], 1);
    EXPECT_EQ(t.unit_turns[1], 0);
    EXPECT_EQ(t.idle_unit_turns[1], 0);
}

TEST(M156_Arena, AUnitThatShotOrFoughtOrIsNearAnObjectiveIsNotIdle) {
    GameState gs = rosters_with({kLord, kBoltguns, kTermagants, kGuard});
    mf::place_rank(unit(gs, kBoltguns), 15.0f, 4.0f);
    mf::place_rank(unit(gs, kTermagants), 15.0f, 14.0f);
    mf::place_rank(unit(gs, kLord), 40.0f, 30.0f);
    mf::place_rank(unit(gs, kGuard), 5.0f, 58.0f);
    {  // it shot this turn (10.02)
        TeamworkCounter counter;
        event::ShootingStarted shot;
        shot.unit = kLord;
        counter.observe({GameEvent{event::TurnStarted{1, Side::A}}, GameEvent{shot},
                         GameEvent{event::TurnEnded{1, Side::A}}},
                        gs);
        EXPECT_EQ(counter.stats().idle_unit_turns[0], 0);
    }
    {  // it was selected to fight this turn (12.04)
        TeamworkCounter counter;
        counter.observe({GameEvent{event::TurnStarted{1, Side::A}}, GameEvent{event::UnitSelectedToFight{kLord}},
                         GameEvent{event::TurnEnded{1, Side::A}}},
                        gs);
        EXPECT_EQ(counter.stats().idle_unit_turns[0], 0);
    }
    {  // it acted in an earlier turn only: idle again
        TeamworkCounter counter;
        event::ShootingStarted shot;
        shot.unit = kLord;
        counter.observe({GameEvent{event::TurnStarted{1, Side::A}}, GameEvent{shot},
                         GameEvent{event::TurnEnded{1, Side::A}}, GameEvent{event::TurnStarted{2, Side::A}},
                         GameEvent{event::TurnEnded{2, Side::A}}},
                        gs);
        EXPECT_EQ(counter.stats().idle_unit_turns[0], 1);
        EXPECT_EQ(counter.stats().unit_turns[0], 4);
    }
    {  // within 12" of an objective (14.01)
        GameState with_mission = gs;
        with_mission.mission = Mission{};
        with_mission.mission->objectives.push_back(area_at("Near the Lord", 40.0f, 40.0f));
        TeamworkCounter counter;
        counter.observe({GameEvent{event::TurnStarted{1, Side::A}}, GameEvent{event::TurnEnded{1, Side::A}}},
                        with_mission);
        EXPECT_EQ(counter.stats().idle_unit_turns[0], 0);
    }
}

TEST(M156_Arena, TheReportAndThePerGameLineCountIdleUnitTurns) {
    const GameState s = wh40k::test::load_rosters_scenario();
    const ArenaResult a = run_arena(s, 1, 1, BotConfig{}, BotConfig{});
    const std::string text = format_arena(a, s);
    EXPECT_NE(text.find("idle unit-turns (M156), per game: A "), std::string::npos) << text;
    EXPECT_GT(a.teamwork.unit_turns[0], 0);
    EXPECT_GT(a.teamwork.unit_turns[1], 0);
    const PerGameReport r = run_per_game(s, 1, 1, BotConfig{}, BotConfig{});
    const std::string line = r.text.substr(0, r.text.find('\n'));
    const std::string idle = " idle " + std::to_string(a.games.front().teamwork.idle_unit_turns[0]) + "/" +
                             std::to_string(a.games.front().teamwork.idle_unit_turns[1]);
    // D-182: the VP by the end follow it (" vp a/b").
    EXPECT_NE(line.find(idle + " vp "), std::string::npos) << line;
}

// ---- purpose ----

TEST(M156_Normal, AnOutreachedUnitWithNowhereToGoHeadsForTheEnemy) {
    // M83 left the outreached Termagants with no approach term (its move as with no plan); with `purpose` they head
    // for their closest enemy unit, beyond their reach, and their move closes in.
    const GameState gs = at_move_units(outreached_termagants(), Side::B);
    OddsCache cache;
    const ArmyPlan plan = army_plan(cache, gs, Side::B);
    ASSERT_TRUE(plan.find(kTermagants)->partners.empty()) << describe(gs, plan);
    Simulator sim(gs, 0);
    wh40k::core::ScriptedDice dice{4};
    ASSERT_TRUE(sim.step(Side::B, action::StartMove{kTermagants, MoveType::Normal, std::nullopt}, dice).ok());
    EXPECT_EQ(MoveScoreContext(cache, sim.state(), kTermagants, m155_weights(), &plan).team(), nullptr);
    const MoveScoreContext ctx(cache, sim.state(), kTermagants, purposeful(), &plan);
    ASSERT_NE(ctx.team(), nullptr);
    EXPECT_TRUE(ctx.team()->purpose);
    EXPECT_TRUE(ctx.team()->alone);
    EXPECT_FALSE(ctx.team()->area.has_value());
    EXPECT_FALSE(ctx.team()->line);
    const UnitId closest = closest_enemy(sim.state(), *sim.state().find_unit(kTermagants))->id;
    EXPECT_EQ(ctx.team()->focus, closest);
    const std::optional<PlannedMove> now = plan_unit_move(cache, sim.state(), &plan, purposeful());
    ASSERT_TRUE(now);
    EXPECT_GT(now->score.approach, 0.0);
}

TEST(M156_Normal, ANearerObjectiveWithVpItDoesntControlComesFirst) {
    // The same Termagants with an objective 10" away: they head for it (an area approach weighed by `purpose`), and not
    // for one they control or one worth no VP.
    GameState gs = outreached_termagants();
    gs.mission = Mission{};
    gs.mission->objectives.push_back(area_at("Near", 12.0f, 38.0f));
    gs = at_move_units(gs, Side::B);
    OddsCache cache;
    const ArmyPlan plan = army_plan(cache, gs, Side::B);
    const auto team_of = [&](const GameState& state) {
        Simulator sim(state, 0);
        wh40k::core::ScriptedDice dice{4};
        EXPECT_TRUE(sim.step(Side::B, action::StartMove{kTermagants, MoveType::Normal, std::nullopt}, dice).ok());
        MoveWeights w = purposeful();
        w.objective_approach = 0.0;  // no area approach from the plan's area set: only `purpose` heads anywhere
        const MoveScoreContext ctx(cache, sim.state(), kTermagants, w, &plan);
        return ctx.team() != nullptr ? std::optional<MoveTeam>(*ctx.team()) : std::nullopt;
    };
    const std::optional<MoveTeam> to_area = team_of(gs);
    ASSERT_TRUE(to_area);
    EXPECT_TRUE(to_area->purpose);
    ASSERT_TRUE(to_area->area.has_value());
    EXPECT_EQ(*to_area->area, 0u);
    EXPECT_EQ(to_area->area_text, "Near (move up)");
    GameState held = gs;
    held.mission->objectives[0].controller = Side::B;
    const std::optional<MoveTeam> past_it = team_of(held);
    ASSERT_TRUE(past_it);
    EXPECT_FALSE(past_it->area.has_value());
    EXPECT_TRUE(past_it->alone);
    GameState worthless = gs;
    worthless.mission->objectives[0].vp = {0, 0};
    const std::optional<MoveTeam> none = team_of(worthless);
    ASSERT_TRUE(none);
    EXPECT_FALSE(none->area.has_value());
}

TEST(M156_Normal, PurposeAddsNothingToAUnitThatHasAHeading) {
    // A unit M83's lone approach already heads (the boltgun Legionaries 50" from the Termagants) keeps it: `purpose`
    // only fills the gap.
    GameState gs = rosters_with({kLord, kBoltguns, kTermagants, kGuard});
    mf::place_rank(unit(gs, kBoltguns), 15.0f, 4.0f);
    mf::place_rank(unit(gs, kLord), 36.0f, 4.0f);
    mf::place_rank(unit(gs, kTermagants), 15.0f, 56.0f);
    mf::place_rank(unit(gs, kGuard), 38.0f, 58.0f);
    gs = at_move_units(gs);
    OddsCache cache;
    const ArmyPlan plan = army_plan(cache, gs, Side::A);
    ASSERT_TRUE(plan.find(kBoltguns)->partners.empty()) << describe(gs, plan);
    Simulator sim(gs, 0);
    wh40k::core::ScriptedDice dice{4};
    ASSERT_TRUE(sim.step(Side::A, action::StartMove{kBoltguns, MoveType::Normal, std::nullopt}, dice).ok());
    const MoveScoreContext ctx(cache, sim.state(), kBoltguns, purposeful(), &plan);
    ASSERT_NE(ctx.team(), nullptr);
    EXPECT_TRUE(ctx.team()->alone);
    EXPECT_FALSE(ctx.team()->purpose);
}

// ---- aggression ----

TEST(M156_Normal, AggressionCountsOurLossesLess) {
    ScoreLine plain(1.0, 1.0, 1.0, 1.0);
    ScoreLine bold(1.0, 1.0, 1.0, 1.0, 0.5);
    for (ScoreLine* l : {&plain, &bold}) {
        l->we_hit(0.3);
        l->they_hit(0.4);
    }
    // Our hits count in full both ways; our losses (their 0.4 scaled by what is left of them, M42's Exchange) at half.
    const double our_loss = 0.3 - plain.value();
    EXPECT_GT(our_loss, 0.0);
    EXPECT_NEAR(bold.value(), 0.3 - 0.5 * our_loss, 1e-12);
    EXPECT_DOUBLE_EQ(bold.us(), plain.us());  // what is left of us is the same: only its value changes
}

TEST(M156_Normal, AggressionScalesTheSurvivalTerm) {
    // V1's Intercessors against the Termagants in the last battle round: the side losing the exchange has a survival
    // weight (D-007), x (1 - aggression).
    GameState gs = wh40k::test::load_v1_scenario();
    gs = at_move_units(gs);
    gs.flow.battle_round = gs.battle_rounds;
    OddsCache cache;
    double weighed = 0.0;
    for (const Unit& u : gs.units) {
        const MoveScoreContext plain(cache, gs, u.id, m155_weights());
        weighed += plain.survival_weight();
        MoveWeights w = m155_weights();
        w.aggression = 0.25;
        const MoveScoreContext bold(cache, gs, u.id, w);
        EXPECT_NEAR(bold.survival_weight(), 0.75 * plain.survival_weight(), 1e-12) << u.id.v;
        w.aggression = 1.0;
        EXPECT_DOUBLE_EQ(MoveScoreContext(cache, gs, u.id, w).survival_weight(), 0.0);
    }
    EXPECT_GT(weighed, 0.0);  // one side loses the exchange
}

TEST(M156_Normal, AtZeroBothKeysPlayAsBefore) {
    // With both keys 0 the move is the one M155 made: the same ends and score.
    const GameState gs = at_move_units(outreached_termagants(), Side::B);
    OddsCache cache;
    const MoveWeights zero = m155_weights();
    Simulator sim(gs, 0);
    wh40k::core::ScriptedDice dice{4};
    ASSERT_TRUE(sim.step(Side::B, action::StartMove{kTermagants, MoveType::Normal, std::nullopt}, dice).ok());
    const ArmyPlan none = no_plan(sim.state(), Side::B);
    const std::optional<PlannedMove> now = plan_unit_move(cache, sim.state(), nullptr, zero);
    const std::optional<PlannedMove> before = plan_unit_move(cache, sim.state(), &none, zero);
    ASSERT_TRUE(now && before);
    EXPECT_EQ(now->candidate.ends, before->candidate.ends);
    EXPECT_DOUBLE_EQ(now->score.total, before->score.total);
}
