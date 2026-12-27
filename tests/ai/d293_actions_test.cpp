// D-293 (mission_actions): the bot performs the mission cards' actions (16.01, D-122). An action is worth the VP the cards
// score once it is completed, over the rest of the battle (normal/mission_actions.hpp), against the shooting and the
// charge its unit gives up; the move score counts the best action open from where the unit ends.

#include <gtest/gtest.h>

#include <algorithm>
#include <memory>
#include <string>
#include <variant>
#include <vector>

#include "analysis/terrain_sight.hpp"
#include "bot.hpp"
#include "bot_configs.hpp"
#include "core/data/primary_cards.hpp"
#include "core/data/scenario_loader.hpp"
#include "core/data/secondary_cards.hpp"
#include "core/engine/engine.hpp"
#include "core/rules/secondaries.hpp"
#include "core/rules/unit_actions.hpp"
#include "core/state/objectives.hpp"
#include "normal/action_picks.hpp"
#include "normal/mission_actions.hpp"
#include "normal/move_score.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::ai;
using namespace wh40k::ai::normal;
using wh40k::test::in;
using wh40k::test::repo_root;

namespace {

std::vector<UnitId> units_of(const GameState& gs, Side side) {
    std::vector<UnitId> out;
    for (const Unit& u : gs.units) {
        if (u.side == side) out.push_back(u.id);
    }
    return out;
}

// Every model of the unit in rows of five centred on `at` (mm), 0.25" apart.
void put(GameState& gs, UnitId id, const Position& at) {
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
        u->models[i].position = Position{at.x + dx, at.y + dy, 0.0f};
    }
}

// The card fixture at Side A's first Shoot step as a mission-pack game: Side A's units in its deployment zone, Side B's
// far away, no card, no action.
GameState fixture() {
    GameState gs = load_scenario(repo_root() / "tests/data/scenarios/m128_cards_44x60.json", repo_root());
    (void)start_game(gs);
    for (int guard = 0; guard < 64 && gs.pending && std::holds_alternative<decision::DeployUnits>(gs.pending->kind);
         ++guard) {
        (void)apply_action(gs, gs.pending->side, legal_actions(gs, gs.pending->side).front());
    }
    (void)wh40k::test::skip_scout_moves(gs);
    wh40k::test::play_neutral_until(gs, [](const GameState& g) {
        return g.flow.stage == Stage::Shoot && turn_side(g) == Side::A;
    });
    EXPECT_EQ(gs.flow.stage, Stage::Shoot);
    std::size_t i = 0;
    for (const UnitId id : units_of(gs, Side::A)) put(gs, id, Position{in(6.0f + 8.0f * static_cast<float>(i++)), in(5.0f), 0.0f});
    i = 0;
    for (const UnitId id : units_of(gs, Side::B)) {
        put(gs, id, Position{in(6.0f + 8.0f * static_cast<float>(i % 4)), in(i < 4 ? 55.0f : 50.0f), 0.0f});
        ++i;
    }
    for (ObjectiveArea& o : gs.mission->objectives) o.controller.reset();
    gs.mission->cards.clear();
    gs.actions.clear();
    if (!gs.mission->pack) gs.mission->pack.emplace();
    if (!gs.mission->secondaries) gs.mission->secondaries.emplace();
    for (Unit& u : gs.units) u.points = 100;
    return gs;
}

// Side A's Tactical card with its action.
void activate(GameState& gs, const std::string& file) {
    const SecondaryCardFile c = load_secondary_card(repo_root() / "data/missions/secondaries" / file);
    gs.mission->cards.push_back(secondary_scoring_card(gs, c.card, Side::A, SecondaryMode::Tactical));
    for (const ActionDefinition& a : c.actions) gs.actions.push_back(a);
}

// The objectives that are nobody's home, in index order.
std::vector<std::size_t> open_objectives(const GameState& gs) {
    std::vector<std::size_t> out;
    for (std::size_t i = 0; i < gs.mission->objectives.size(); ++i) {
        if (gs.mission->objectives[i].kind != ObjectiveKind::Home) out.push_back(i);
    }
    return out;
}

// `unit` on the objective, its side controlling it.
void hold(GameState& gs, UnitId unit, std::size_t objective) {
    put(gs, unit, gs.mission->objectives[objective].centre);
    gs.mission->objectives[objective].controller = gs.find_unit(unit)->side;
}

const action::StartAction* start_of(const std::optional<PolicyResult>& r) {
    return r ? std::get_if<action::StartAction>(&r->action) : nullptr;
}

}  // namespace

TEST(D293_MissionActions, CleanseIsStartedOnAnObjectiveHeld) {
    GameState gs = fixture();
    activate(gs, "cleanse.json");
    const UnitId a = units_of(gs, Side::A)[0];
    const std::size_t o = open_objectives(gs).front();
    hold(gs, a, o);
    analysis::OddsCache cache;
    const std::vector<GameAction> legal = legal_actions(gs, Side::A);
    const std::optional<PolicyResult> r = decide_mission_action(cache, gs, Side::A, legal, 1, MoveWeights{});
    const action::StartAction* start = start_of(r);
    ASSERT_NE(start, nullptr);
    EXPECT_EQ(start->unit, a);
    EXPECT_EQ(start->subject, objective_subject(o));
    // The live bot takes it; with the key at 0 it never does (M108).
    Bot bot;
    EXPECT_TRUE(std::holds_alternative<action::StartAction>(bot.decide(gs, Side::A).action));
    Bot older(wh40k::test::without_d293());
    EXPECT_FALSE(std::holds_alternative<action::StartAction>(older.decide(gs, Side::A).action));
}

// 16.01: a unit that starts an action can't shoot until the end of the turn: the action has to be worth more than that.
TEST(D293_MissionActions, AnActionWorthLessThanTheShootingItGivesUpIsNotStarted) {
    GameState gs = fixture();
    activate(gs, "cleanse.json");
    const UnitId a = units_of(gs, Side::A)[0];
    hold(gs, a, open_objectives(gs).front());
    MoveWeights w;
    w.mission_actions = 0.02;  // the action's VP all but worthless
    analysis::OddsCache cache;
    // Nothing to shoot at: whatever the action is worth, it is more.
    EXPECT_NE(start_of(decide_mission_action(cache, gs, Side::A, legal_actions(gs, Side::A), 1, w)), nullptr);
    const Position at = gs.find_unit(a)->models.front().position;
    put(gs, units_of(gs, Side::B)[0], Position{at.x, at.y + in(8.0f), 0.0f});
    const std::vector<GameAction> legal = legal_actions(gs, Side::A);
    EXPECT_EQ(start_of(decide_mission_action(cache, gs, Side::A, legal, 1, w)), nullptr);
    // Worth more than the volley, it is started all the same.
    w.mission_actions = 20.0;
    EXPECT_NE(start_of(decide_mission_action(cache, gs, Side::A, legal, 1, w)), nullptr);
}

// Cleanse scores 2 VP for one objective and 5 for two: each of two units able to do it is worth half of the five.
TEST(D293_MissionActions, AnActionManyUnitsCanStartIsWorthItsShareOfTheSet) {
    GameState gs = fixture();
    activate(gs, "cleanse.json");
    const std::vector<UnitId> a = units_of(gs, Side::A);
    const std::vector<std::size_t> o = open_objectives(gs);
    ASSERT_GE(o.size(), 2u);
    hold(gs, a[0], o[0]);
    hold(gs, a[1], o[1]);
    const std::vector<action::StartAction> both{action::StartAction{a[0], 0, objective_subject(o[0])},
                                                action::StartAction{a[1], 0, objective_subject(o[1])}};
    ActionValues values(gs, Side::A);
    EXPECT_DOUBLE_EQ(values.vp(both[0]), 2.0);
    EXPECT_DOUBLE_EQ(values.vp(both[0], both), 2.5);
    // Not when the other unit gives up more than the 3 VP it would add.
    EXPECT_DOUBLE_EQ(values.vp(both[0], both, [](UnitId) { return 4.0; }), 2.0);
    values.take(both[0]);
    EXPECT_DOUBLE_EQ(values.vp(both[1]), 3.0);  // the second makes it five
}

// COMPLETES "if your unit controls that objective": nothing for an objective the enemy controls.
TEST(D293_MissionActions, AnActionThatWouldNotCompleteIsWorthNothing) {
    GameState gs = fixture();
    activate(gs, "cleanse.json");
    const UnitId a = units_of(gs, Side::A)[0];
    const std::size_t o = open_objectives(gs).front();
    hold(gs, a, o);
    gs.mission->objectives[o].controller = Side::B;
    ActionValues values(gs, Side::A);
    EXPECT_DOUBLE_EQ(values.vp(action::StartAction{a, 0, objective_subject(o)}), 0.0);
}

// Vital Link's marker scores at the end of each of our turns while we control the objective, so it is worth more early.
TEST(D293_MissionActions, AMarkerThatKeepsScoringIsWorthMoreEarly) {
    GameState gs = fixture();
    const PrimaryCardFile card =
        load_primary_card(repo_root() / "data/missions/primaries/priority_assets/vital_link.json", Side::A);
    attach_primary_card(gs, card);
    const std::vector<std::size_t> open = open_objectives(gs);
    const auto central = std::find_if(open.begin(), open.end(), [&](std::size_t i) {
        return gs.mission->objectives[i].kind == ObjectiveKind::Central;
    });
    ASSERT_NE(central, open.end());
    const UnitId a = units_of(gs, Side::A)[0];
    hold(gs, a, *central);
    const action::StartAction start{a, 0, objective_subject(*central)};
    const double early = ActionValues(gs, Side::A).vp(start);
    gs.flow.battle_round = gs.battle_rounds;
    const double late = ActionValues(gs, Side::A).vp(start);
    EXPECT_GT(late, 0.0);
    EXPECT_GT(early, late);
}

TEST(D293_MissionActions, TheMoveScoreValuesAnEndTheActionCanStartFrom) {
    GameState gs = fixture();
    activate(gs, "cleanse.json");
    const UnitId a = units_of(gs, Side::A)[0];
    const std::size_t o = open_objectives(gs).front();
    const auto ends_at = [&](const Position& at) {
        GameState there = gs;
        put(there, a, at);
        std::vector<Position> out;
        for (const Model& m : there.find_unit(a)->models) out.push_back(m.position);
        return out;
    };
    ActionPositions positions(gs, *gs.find_unit(a));
    EXPECT_DOUBLE_EQ(positions.vp(ends_at(gs.find_unit(a)->models.front().position)), 0.0);
    // Standing there controls the objective, which nobody held.
    EXPECT_DOUBLE_EQ(positions.vp(ends_at(gs.mission->objectives[o].centre)), 2.0);
}

// The control the phase will end with counts for a unit that has already moved onto an objective: it takes the action
// there, so the next unit finds that objective taken (USE LIMIT: a different one each) and the second one worth more.
TEST(D293_MissionActions, AUnitThatHasMovedTakesItsActionFirst) {
    GameState gs = fixture();
    activate(gs, "cleanse.json");
    const std::vector<UnitId> a = units_of(gs, Side::A);
    const std::vector<std::size_t> o = open_objectives(gs);
    ASSERT_GE(o.size(), 2u);
    put(gs, a[0], gs.mission->objectives[o[0]].centre);  // nobody's yet: control is determined as the phase ends (14.02)
    gs.find_unit(a[0])->phase_flags.selected_to_move = true;
    const auto ends_at = [&](const Position& at) {
        GameState there = gs;
        put(there, a[1], at);
        std::vector<Position> out;
        for (const Model& m : there.find_unit(a[1])->models) out.push_back(m.position);
        return out;
    };
    ActionPositions positions(gs, *gs.find_unit(a[1]));
    EXPECT_DOUBLE_EQ(positions.vp(ends_at(gs.mission->objectives[o[0]].centre)), 0.0);
    EXPECT_DOUBLE_EQ(positions.vp(ends_at(gs.mission->objectives[o[1]].centre)), 3.0);
}

// 14.02: a unit that moves from one objective to another no longer controls the first, so a card that scores both isn't
// counted on, and with 5 VP left the action is worth its own 2.
TEST(D293_MissionActions, TheObjectiveLeftIsNoLongerHeld) {
    GameState gs = fixture();
    activate(gs, "cleanse.json");
    activate(gs, "secure_no_mans_land.json");
    gs.mission->vp_caps.secondary = VpCap{};
    gs.mission->vp_caps.secondary.battle = 5;
    const UnitId a = units_of(gs, Side::A)[0];
    const std::vector<std::size_t> open = open_objectives(gs);
    ASSERT_GE(open.size(), 2u);
    bool two = false;
    for (const std::size_t from : open) {
        for (const std::size_t to : open) {
            if (to == from) continue;
            GameState there = gs;
            hold(there, a, from);
            GameState moved = there;
            put(moved, a, gs.mission->objectives[to].centre);
            std::vector<Position> ends;
            for (const Model& m : moved.find_unit(a)->models) ends.push_back(m.position);
            const double left = ActionPositions(there, *there.find_unit(a)).vp(ends);
            // As if it had never held the first.
            GameState never = gs;
            EXPECT_DOUBLE_EQ(left, ActionPositions(never, *never.find_unit(a)).vp(ends));
            two = two || left >= 2.0;
        }
    }
    EXPECT_TRUE(two);
}

// A unit that has moved but whose shooting is worth more than the action leaves it open to the next one.
TEST(D293_MissionActions, AUnitThatWillShootLeavesItsActionOpen) {
    GameState gs = fixture();
    activate(gs, "cleanse.json");
    const std::vector<UnitId> a = units_of(gs, Side::A);
    const std::size_t o = open_objectives(gs).front();
    put(gs, a[0], gs.mission->objectives[o].centre);
    gs.find_unit(a[0])->phase_flags.selected_to_move = true;
    std::vector<Position> ends;
    {
        GameState there = gs;
        put(there, a[1], gs.mission->objectives[o].centre);
        for (const Model& m : there.find_unit(a[1])->models) ends.push_back(m.position);
    }
    const auto worth = [&](double cost) {
        return ActionPositions(gs, *gs.find_unit(a[1]), nullptr, [cost](const GameState&, const Unit&) { return cost; })
            .vp(ends);
    };
    EXPECT_DOUBLE_EQ(worth(0.0), 0.0);  // it takes it
    EXPECT_DOUBLE_EQ(worth(50.0), 2.0);  // it shoots
}

// The same subject from two ends that score differently: the value is the end's own, in whichever order they are asked.
TEST(D293_MissionActions, AnActionsValueIsTheEndsOwn) {
    GameState gs = fixture();
    activate(gs, "cleanse.json");
    activate(gs, "centre_ground.json");
    gs.mission->vp_caps.secondary = VpCap{};
    const UnitId a = units_of(gs, Side::A)[0];
    std::vector<std::vector<Position>> ends;
    for (const std::size_t o : open_objectives(gs)) {
        for (const float dx : {-3.0f, 0.0f, 3.0f}) {
            GameState there = gs;
            const Position c = gs.mission->objectives[o].centre;
            put(there, a, Position{c.x + in(dx), c.y, 0.0f});
            std::vector<Position> e;
            for (const Model& m : there.find_unit(a)->models) e.push_back(m.position);
            ends.push_back(e);
        }
    }
    for (const int cap : {2, 3, 5, 45}) {
        gs.mission->vp_caps.secondary.battle = cap;
        ActionPositions forwards(gs, *gs.find_unit(a));
        for (const std::vector<Position>& e : ends) {
            EXPECT_DOUBLE_EQ(forwards.vp(e), ActionPositions(gs, *gs.find_unit(a)).vp(e)) << cap;
        }
    }
}

// 14.02: an objective both sides have the same level of control over is neither's, so an action that completes only on
// one its unit controls is worth nothing there, whoever controlled it before.
TEST(D293_MissionActions, AContestedObjectiveIsNobodys) {
    GameState gs = fixture();
    activate(gs, "cleanse.json");
    const UnitId a = units_of(gs, Side::A)[0];
    const UnitId b = units_of(gs, Side::B)[0];
    const std::size_t o = open_objectives(gs).front();
    const Position centre = gs.mission->objectives[o].centre;
    // One model each there, of the same OC.
    for (const UnitId id : {a, b}) {
        Unit& u = *gs.find_unit(id);
        u.models.resize(1);
        u.models[0].characteristics.objective_control = 1;
    }
    gs.mission->objectives[o].controller = Side::A;
    gs.find_unit(b)->models[0].position = Position{centre.x + in(1.5f), centre.y, 0.0f};
    ASSERT_EQ(level_of_control(gs, gs.mission->objectives[o])[1], 1);
    const std::vector<Position> ends{Position{centre.x - in(2.0f), centre.y, 0.0f}};
    EXPECT_DOUBLE_EQ(ActionPositions(gs, *gs.find_unit(a)).vp(ends), 0.0);
    gs.find_unit(b)->models[0].characteristics.objective_control = 0;  // it controls nothing: ours
    EXPECT_DOUBLE_EQ(ActionPositions(gs, *gs.find_unit(a)).vp(ends), 2.0);
}

// Surveil the Foe selects an enemy unit in range and visible: an end that can start it is worth its VP, with the engine's
// own check (no sight given) and with the decision's sight alike.
TEST(D293_MissionActions, AnEnemySubjectNeedsAnEndInRangeOfIt) {
    GameState gs = fixture();
    const PrimaryCardFile card =
        load_primary_card(repo_root() / "data/missions/primaries/reconnaissance/surveil_the_foe.json", Side::A);
    attach_primary_card(gs, card);
    gs.flow.battle_round = 2;
    const UnitId a = units_of(gs, Side::A)[0];
    const UnitId b = units_of(gs, Side::B)[0];
    put(gs, b, Position{in(22.0f), in(40.0f), 0.0f});
    const auto ends_at = [&](float y_in) {
        GameState there = gs;
        put(there, a, Position{in(22.0f), in(y_in), 0.0f});
        std::vector<Position> out;
        for (const Model& m : there.find_unit(a)->models) out.push_back(m.position);
        return out;
    };
    ActionPositions engine(gs, *gs.find_unit(a));
    ActionPositions sight(gs, *gs.find_unit(a), std::make_shared<analysis::TerrainSight>(gs));
    EXPECT_DOUBLE_EQ(engine.vp(ends_at(8.0f)), 0.0);
    EXPECT_DOUBLE_EQ(sight.vp(ends_at(8.0f)), 0.0);
    EXPECT_GT(engine.vp(ends_at(34.0f)), 0.0);
    EXPECT_DOUBLE_EQ(sight.vp(ends_at(34.0f)), engine.vp(ends_at(34.0f)));
}

// Nothing without actions, or outside a mission-pack game read from its cards.
TEST(D293_MissionActions, TheGate) {
    GameState gs = fixture();
    MoveWeights w;
    EXPECT_GT(w.mission_actions, 0.0);
    EXPECT_FALSE(mission_actions_on(gs, w));  // no action
    activate(gs, "plunder.json");
    EXPECT_TRUE(mission_actions_on(gs, w));
    EXPECT_FALSE(mission_actions_on(gs, wh40k::test::without_d293(w)));
    gs.mission->pack.reset();
    EXPECT_FALSE(mission_actions_on(gs, w));
}
