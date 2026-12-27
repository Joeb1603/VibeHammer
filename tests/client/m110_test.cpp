// M110 (D-112): the client's side of strategic reserves (20, 24.09, 15.07, 24.31): the log lines of UnitArrived,
// ScoutsSetUp, ReservesDestroyed and a unit staying in reserves; the decision's buttons (stay, ingress move, by hand);
// the placement editor and its drawn area for an ingress move; the Game panel's lines; the help; the builder's
// "Strategic reserves" flag and its limit; unit numbers counting the units in reserves; a session that saves and loads.

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <variant>
#include <vector>

#include "action_text.hpp"
#include "army_builder.hpp"
#include "board_interaction.hpp"
#include "core/data/scenario_loader.hpp"
#include "core/engine/engine.hpp"
#include "core/engine/replay.hpp"
#include "core/serialization/json.hpp"
#include "core/state/reserves.hpp"
#include "deploy_card.hpp"
#include "deploy_plan.hpp"
#include "event_text.hpp"
#include "rules_help.hpp"
#include "saved_game.hpp"
#include "session.hpp"
#include "stratagem_picks.hpp"
#include "test_helpers.hpp"
#include "unit_style.hpp"

using namespace wh40k::core;
using namespace wh40k::client;

namespace {

bool contains(const std::string& s, const std::string& part) { return s.find(part) != std::string::npos; }

GameState fixture() {
    return load_scenario(wh40k::test::repo_root() / "tests/data/scenarios/m110_reserves_44x30.json",
                         wh40k::test::repo_root());
}

constexpr UnitId kReserveMarines{2};
constexpr UnitId kTerminators{3};
constexpr UnitId kReserveGants{5};

// A session on the fixture, every decision answered with its first legal action, until `done`.
template <typename Done>
GameSession played_until(Done done) {
    // No automatic declines (a human's session offers the windows).
    GameSession s = GameSession::new_game(fixture(), 110, {true, true}, {false, false});
    for (int guard = 0; guard < 3000 && s.state().pending && !done(s.state()); ++guard) {
        std::vector<GameAction> legal = legal_actions(s.state(), s.state().pending->side);
        GameAction a = legal.front();
        if (auto* oc = std::get_if<action::OrderCasualties>(&a); oc != nullptr && oc->priority.empty()) {
            for (const Model& m : s.state().find_unit(oc->target)->models) oc->priority.push_back(m.id);
        }
        (void)s.submit(a);
    }
    return s;
}

bool at_round2_move_units(const GameState& gs) {
    return gs.flow.battle_round == 2 && gs.flow.stage == Stage::MoveUnits && gs.pending && gs.pending->side == Side::A;
}

}  // namespace

TEST(M110_EventText, TheLogLines) {
    EXPECT_TRUE(contains(format_event(event::UnitArrived{UnitId{3}, Side::A, true}),
                         "Side A's unit 3 arrives from strategic reserves (ingress move, by Deep Strike)"));
    EXPECT_TRUE(contains(format_event(event::UnitArrived{UnitId{2}, Side::A, false}),
                         "Side A's unit 2 arrives from strategic reserves (ingress move)"));
    EXPECT_TRUE(contains(format_event(event::ScoutsSetUp{UnitId{6}, Side::B}),
                         "Side B sets up unit 6 from strategic reserves wholly within its deployment zone (Scouts)"));
    EXPECT_TRUE(contains(format_event(event::ReservesDestroyed{UnitId{5}, Side::B}),
                         "has not arrived from strategic reserves by the end of battle round 3, so it is destroyed"));
    EXPECT_TRUE(contains(format_event(event::UnitRemainedStationary{UnitId{2}, true}),
                         "unit 2 remains stationary: it stays in strategic reserves"));
    EXPECT_FALSE(contains(format_event(event::UnitRemainedStationary{UnitId{1}}), "reserves"));
}

TEST(M110_Decision, TheButtonsOfAUnitInReserves) {
    const GameSession s = played_until(at_round2_move_units);
    ASSERT_TRUE(at_round2_move_units(s.state()));
    const GameState& gs = s.state();
    EXPECT_EQ(action_label(gs, action::StartMove{kReserveMarines, MoveType::RemainStationary, std::nullopt}),
              "Stay in strategic reserves: Intercessor Squad 2");
    const auto proposal = propose_set_up(gs, kReserveMarines);
    ASSERT_TRUE(proposal);
    EXPECT_EQ(action_label(gs, *proposal), "Ingress move: Intercessor Squad 2 (auto-place)");
    EXPECT_EQ(action_label(gs, action::DeployUnit{kTerminators, {}}), "Ingress move: Chaos Terminator Squad 3 (by hand)");
    // The board mode's step buttons hold the proposal and the "by hand" template (the editor opens on it).
    const BoardInteraction board(gs, legal_actions(gs, Side::A));
    const std::vector<GameAction> steps = board.step_buttons();
    EXPECT_NE(std::find(steps.begin(), steps.end(), GameAction{*proposal}), steps.end());
    EXPECT_NE(std::find(steps.begin(), steps.end(), GameAction{action::DeployUnit{kTerminators, {}}}), steps.end());
    // Staying in reserves goes with the end-phase button (the rest remain stationary).
    const auto end = board.end_phase();
    ASSERT_TRUE(end);
    EXPECT_NE(std::find(end->actions.begin(), end->actions.end(),
                        GameAction{action::StartMove{kReserveMarines, MoveType::RemainStationary, std::nullopt}}),
              end->actions.end());
}

TEST(M110_Editor, AnIngressMoveByHand) {
    const GameSession s = played_until(at_round2_move_units);
    const GameState& gs = s.state();
    std::optional<DeployPlan> plan = DeployPlan::start(gs, kReserveMarines);
    ASSERT_TRUE(plan);
    EXPECT_TRUE(plan->from_proposal());
    EXPECT_TRUE(plan->problems(gs).empty());
    // Moved into the middle of the battlefield: core's reason, with the models at fault.
    plan->translate(wh40k::test::in(10.0f), wh40k::test::in(8.0f));
    const std::vector<SetUpProblem> problems = plan->problems(gs);
    ASSERT_FALSE(problems.empty());
    EXPECT_TRUE(contains(problems.front().reason, "20.04:")) << problems.front().reason;
    EXPECT_FALSE(models_at_fault(problems).empty());
    // D-190 part 34: core's own words for an arrival are the ones the panel's short forms know.
    const DeployCard card = deploy_card(gs, *plan, problems);
    EXPECT_TRUE(contains(card.checks.front().detail, "not wholly within 6\" of a battlefield edge"))
        << card.checks.front().detail;
    EXPECT_FALSE(contains(card.checks.front().detail, " more)")) << card.checks.front().detail;
    // The area drawn: the 6" strips cut at Side B's zone (before battle round 3), and 8" round each enemy model.
    const std::optional<IngressView> view = ingress_view(gs, kReserveMarines);
    ASSERT_TRUE(view);
    EXPECT_FALSE(view->deep_strike);
    EXPECT_EQ(view->open.size(), 3u);  // south, west and east (the north strip is in Side B's zone)
    for (const Rect& r : view->open) EXPECT_LE(r.max_y, wh40k::test::in(24.0f) + EPS_MM);
    EXPECT_EQ(view->rings.size(), 10u);
    const std::optional<IngressView> deep = ingress_view(gs, kTerminators);
    ASSERT_TRUE(deep);
    EXPECT_TRUE(deep->deep_strike);
    ASSERT_EQ(deep->open.size(), 1u);
    EXPECT_FALSE(ingress_view(gs, UnitId{1}));  // not in reserves
}

// D-190 part 38: the part of the battlefield lit up for an arrival: a point in it is one core's area allows.
TEST(M110_Editor, TheAreaAnArrivalMayStandIn) {
    const GameSession s = played_until(at_round2_move_units);
    const GameState& gs = s.state();
    const auto holds = [](const std::vector<Rect>& area, float x, float y) {
        return std::any_of(area.begin(), area.end(), [&](const Rect& r) {
            return x > r.min_x && x < r.max_x && y > r.min_y && y < r.max_y;
        });
    };
    const float width = gs.battlefield.width_mm;
    const float depth = gs.battlefield.depth_mm;
    const float in3 = wh40k::test::in(3.1f);
    const std::vector<Rect> edges = arrival_area(gs, kReserveMarines);
    const std::vector<Rect> deep = arrival_area(gs, kTerminators);
    EXPECT_FALSE(holds(edges, width * 0.5f, wh40k::test::in(10.1f)));  // more than 6" in from every edge
    EXPECT_FALSE(holds(edges, in3, depth - in3));                      // Side B's zone, before battle round 3
    const std::optional<IngressArea> area = ingress_area(gs, kTerminators);
    ASSERT_TRUE(area);
    ASSERT_FALSE(area->enemy_models.empty());
    const auto from_enemies = [&](const Position& p) {
        float least = width + depth;
        for (const PosedModel& m : area->enemy_models) {
            least = std::min(least, base_distance(m.pose(), BasePose{p, Base{}, 0.0f}));
        }
        return least;
    };
    // Every inch: Deep Strike may stand wherever no enemy model is within 8"; the others also need an edge.
    int lit = 0;
    for (float x = 0.6f; wh40k::test::in(x) < width; x += 1.0f) {
        for (float y = 0.6f; wh40k::test::in(y) < depth; y += 1.0f) {
            const Position p = wh40k::test::at(x, y);
            const float gap = from_enemies(p) - area->keep_away_mm;
            if (std::abs(gap) < wh40k::test::in(0.3f)) continue;  // the drawing's quarter inch
            EXPECT_EQ(holds(deep, p.x, p.y), gap > 0.0f) << x << ", " << y;
            if (holds(edges, p.x, p.y)) {
                ++lit;
                EXPECT_TRUE(holds(deep, p.x, p.y)) << x << ", " << y;
            }
        }
    }
    EXPECT_GT(lit, 0);
    EXPECT_TRUE(arrival_area(gs, UnitId{1}).empty());  // not in reserves
}

// D-190 part 38: the units that can arrive as rows, one each, whose click opens the placement editor.
TEST(M110_Panel, TheArrivalsAsRows) {
    const GameSession s = played_until(at_round2_move_units);
    const GameState& gs = s.state();
    const BoardInteraction board(gs, legal_actions(gs, Side::A));
    const ArrivalChooser rows = arrival_chooser(gs, board.step_buttons());
    EXPECT_EQ(rows.heading, "ARRIVING FROM RESERVES");
    ASSERT_EQ(rows.rows.size(), 2u);
    EXPECT_EQ(rows.rows[0], (DeployRow{kReserveMarines, "Intercessor Squad 2", "5 models, 90 pts"}));
    EXPECT_EQ(rows.rows[1], (DeployRow{kTerminators, "Chaos Terminator Squad 3", "5 models, 185 pts, Deep Strike"}));
    ASSERT_EQ(rows.actions.size(), 2u);
    EXPECT_EQ(rows.actions[1], (GameAction{action::DeployUnit{kTerminators, {}}}));
    // Without a "by hand" template the row stands for core's proposal.
    const std::optional<action::DeployUnit> proposal = propose_set_up(gs, kTerminators);
    ASSERT_TRUE(proposal);
    EXPECT_EQ(arrival_chooser(gs, {*proposal}).actions, (std::vector<GameAction>{*proposal}));
    EXPECT_TRUE(arrival_chooser(gs, {action::EndShootStep{}}).rows.empty());
}

// D-190 part 37: an arrival's ranks stand along the battlefield edge it comes from (20.04: wholly within 6"), not its
// side's own; before the battle they turn their back on the side's own edge wherever the unit is.
TEST(M110_Editor, AnArrivalsRanksStandAlongTheClosestEdge) {
    const GameSession s = played_until(at_round2_move_units);
    const GameState& gs = s.state();
    std::optional<DeployPlan> plan = DeployPlan::start(gs, kReserveMarines);
    ASSERT_TRUE(plan);
    const float width = gs.battlefield.width_mm;
    const float depth = gs.battlefield.depth_mm;
    const auto home_at = [&](const GameState& state, float x, float y) {
        const Position c = plan->centre();
        plan->translate(x - c.x, y - c.y);
        return plan->ranks_home(state);
    };
    const float in3 = wh40k::test::in(3.0f);
    EXPECT_EQ(home_at(gs, width * 0.5f, in3), BattlefieldEdge::South);
    EXPECT_EQ(home_at(gs, width * 0.5f, depth - in3), BattlefieldEdge::North);
    EXPECT_EQ(home_at(gs, in3, depth * 0.5f), BattlefieldEdge::West);
    EXPECT_EQ(home_at(gs, width - in3, depth * 0.5f), BattlefieldEdge::East);
    // At the east edge the five models stand in a column within 6" of it.
    plan->arrange_in_ranks(1, wh40k::test::in(0.25f), plan->ranks_home(gs));
    for (const DeployPlan::Placed& m : plan->models()) EXPECT_NEAR(m.position.x, width - in3, 0.1f);
    GameState before = gs;
    before.flow.battle_round = 0;
    EXPECT_EQ(home_at(before, width - in3, depth * 0.5f), BattlefieldEdge::South);
}

TEST(M110_Panel, TheUnitsInReserves) {
    const GameState gs = fixture();
    const std::vector<ReserveLine> a = reserves_lines(gs, Side::A);
    ASSERT_EQ(a.size(), 2u);
    // D-190 part 38: without the ids the board never shows (D-185).
    EXPECT_EQ(a[0], (ReserveLine{kReserveMarines, "Intercessor Squad 2: 5 models, 90 pts"}));
    EXPECT_EQ(a[1], (ReserveLine{kTerminators, "Chaos Terminator Squad 3: 5 models, 185 pts, Deep Strike"}));
    EXPECT_EQ(reserves_lines(gs, Side::B).size(), 1u);
    // The heading over them: they can't arrive before battle round 2 (20.03).
    EXPECT_EQ(reserves_heading(gs, Side::A), "IN RESERVES UNTIL ROUND 2");
    GameState later = gs;
    later.flow.battle_round = 2;
    EXPECT_EQ(reserves_heading(later, Side::A), "IN RESERVES");
    EXPECT_TRUE(contains(reserves_note(gs), "from battle round 2"));
    // D-065: the units in reserves have their numbers and shades (Side A's Intercessors 1 and 2).
    EXPECT_EQ(unit_display_name(gs, UnitId{1}), "Intercessor Squad 1");
    EXPECT_EQ(unit_display_name(gs, kReserveMarines), "Intercessor Squad 2");
    EXPECT_TRUE(unit_style(gs, kTerminators).has_value());
}

TEST(M110_Help, ReservesDeepStrikeAndRapidIngress) {
    EXPECT_EQ(strategic_reserves_help().rule, "20.01-20.04");
    EXPECT_TRUE(strategic_reserves_help().in_this_game);
    EXPECT_TRUE(contains(strategic_reserves_help().summary, "50% of the points limit"));
    EXPECT_EQ(rapid_ingress_help().rule, "15.07");
    const HelpEntry deep = unit_ability_help(*parse_unit_ability("Deep Strike"));
    EXPECT_TRUE(deep.in_this_game);
    EXPECT_TRUE(contains(deep.summary, "more than 8\""));
    EXPECT_TRUE(contains(unit_ability_help(*parse_unit_ability("Scouts 8\"")).summary, "Strategic Reserves"));
}

TEST(M110_Window, RapidIngressIsOfferedWithItsText) {
    const GameSession s = played_until([](const GameState& gs) {
        return gs.flow.battle_round == 2 && gs.flow.stage == Stage::EndOfMovementPhase && window_pending(gs);
    });
    ASSERT_TRUE(window_pending(s.state()));
    const StratagemPicks picks(s.state());
    EXPECT_TRUE(contains(picks.headline(), "Rapid Ingress"));
    EXPECT_TRUE(contains(picks.hint(), "Rapid Ingress: one of your units in strategic reserves arrives now"));
    EXPECT_EQ(action_label(s.state(), action::UseStratagem{Stratagem::RapidIngress, kReserveGants, std::nullopt}),
              "Rapid Ingress (1 CP): Termagants 2 arrive");
}

TEST(M110_ArmyBuilder, TheStrategicReservesFlag) {
    ArmyBuilder b(wh40k::test::repo_root());
    // The stock Chaos Space Marines: Legionaries 1, Chaos Lord 2, Terminators 3, Havocs 4, Legionaries 5.
    EXPECT_FALSE(b.in_reserves(Side::A, 2));
    EXPECT_EQ(b.set_reserves(Side::A, 2, true), std::nullopt);
    EXPECT_TRUE(b.in_reserves(Side::A, 2));
    EXPECT_TRUE(b.list(Side::A).units[2].reserves);
    EXPECT_TRUE(b.problems(Side::A).empty());
    EXPECT_EQ(b.battle_scenario().at("points_limit").get<int>(), kIncursionPointsLimit);
    const GameState gs = b.battle_state();
    ASSERT_EQ(gs.reserves.size(), 1u);
    // An attached unit goes with its bodyguard's flag.
    ASSERT_EQ(b.set_attachment(Side::A, 1, 0), std::nullopt);
    const std::optional<std::string> refused = b.set_reserves(Side::A, 1, true);
    ASSERT_TRUE(refused);
    EXPECT_TRUE(contains(*refused, "20.01 (D-112)"));
    EXPECT_EQ(b.set_reserves(Side::A, 0, true), std::nullopt);
    EXPECT_TRUE(b.in_reserves(Side::A, 1));
    // Over 50%: the limit's problem keeps the battle from starting.
    for (std::size_t i = 0; i < b.list(Side::A).units.size(); ++i) (void)b.set_reserves(Side::A, i, true);
    bool limit = false;
    for (const BuilderProblem& p : b.problems(Side::A)) limit = limit || contains(p.text, "50% of the points limit");
    EXPECT_TRUE(limit);
    EXPECT_FALSE(b.can_start());
}

TEST(M110_Session, ReservesSaveAndLoad) {
    GameSession s = played_until(at_round2_move_units);
    ASSERT_TRUE(at_round2_move_units(s.state()));
    const auto p = propose_set_up(s.state(), kTerminators);
    ASSERT_TRUE(p);
    ASSERT_TRUE(s.submit(*p).ok());
    EXPECT_NE(s.state().find_unit(kTerminators), nullptr);
    const nlohmann::json saved = s.to_save_json();
    EXPECT_EQ(saved.at("format").get<int>(), kReplayFormatCurrent);
    const GameSession loaded = GameSession::from_save_json(saved);
    EXPECT_EQ(loaded.state(), s.state());
    EXPECT_EQ(loaded.state().reserves.size(), 2u);
}

// M181b (D-199): a format-8 save (written before format 9) has no step for the window opened again after Rapid Ingress:
// it is declined as the save loads, the game it recorded.
TEST(M181b_Session, AFormatEightSaveLoadsWithTheReopenedWindowDeclined) {
    const Replay nine = with_roll_steps(load_replay(wh40k::test::repo_root() / "tests/replays/m110_reserves.json"),
                                        wh40k::test::repo_root());
    ASSERT_FALSE(nine.steps.empty());
    ASSERT_TRUE(std::holds_alternative<action::DeclineStratagems>(nine.steps.back().action));
    const GameState initial = replay_initial_state(nine, wh40k::test::repo_root());
    const ReplayResult run = run_replay(nine, wh40k::test::repo_root());
    ASSERT_TRUE(run.ok());
    std::vector<ReplayStep> old_steps = nine.steps;
    old_steps.pop_back();  // the reopened window's decline, which format 8 never recorded
    const nlohmann::json save{{"format", kReplayFormatMissionSequence},
                              {"kind", "vibehammer-save"},
                              {"initial", initial},
                              {"steps", old_steps},
                              {"state", run.final_state}};
    const GameSession loaded = GameSession::from_save_json(save);
    EXPECT_EQ(loaded.state(), run.final_state);
    EXPECT_EQ(loaded.history(), nine.steps);
    EXPECT_EQ(loaded.to_save_json().at("format").get<int>(), kReplayFormatReopenedWindows);
}

// Saves for the screenshots (docs/dev/client_flags.md): `--load <save> --screenshot <png>`. Run on purpose only, with
// WH40K_SCREEN_DIR set:
//   wh40k_client_tests --gtest_also_run_disabled_tests --gtest_filter=M110_Screens.DISABLED_WriteSaves
TEST(M110_Screens, DISABLED_WriteSaves) {
    const char* dir = std::getenv("WH40K_SCREEN_DIR");
    if (dir == nullptr) GTEST_SKIP() << "set WH40K_SCREEN_DIR";
    const std::filesystem::path out(dir);
    // Side A's Move Units in battle round 2, its units in reserves still to arrive (the Intercessors on the battlefield
    // selected first).
    GameSession move = played_until(at_round2_move_units);
    ASSERT_TRUE(move.submit(action::StartMove{UnitId{1}, MoveType::RemainStationary, std::nullopt}).ok());
    save_game_file(out / "m110_move_units.json", move, SavePlayers{});
    // Side B's window at the end of Side A's Movement phase: Fire Overwatch and Rapid Ingress.
    const GameSession window = played_until([](const GameState& gs) {
        return gs.flow.battle_round == 2 && gs.flow.stage == Stage::EndOfMovementPhase && window_pending(gs);
    });
    save_game_file(out / "m110_rapid_ingress.json", window, SavePlayers{});
}
