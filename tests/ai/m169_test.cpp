// M169 (D-176): the bot for batch 4.2: the new positional decisions of D-175 answered by its own policy with the
// `rule_positions` key on (a rule's unit set up at a scored spot, a marker placed away from the enemy, a rule's surge
// move made, a rule's charge by the charge planner), and as M168b answered them with it off; the chooser's playouts to
// the end of the turn (`chooser_turn`), which shoot (playout_shot); the keys' defaults are the measured ones; a replay
// of a bot game where the rule's surge move changes play (tests/replays/m169_rule_surge_bot.json).

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <limits>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "bot.hpp"
#include "bot_configs.hpp"
#include "core/engine/engine.hpp"
#include "core/engine/replay.hpp"
#include "core/geometry/units.hpp"
#include "normal/rule_chooser.hpp"
#include "session.hpp"
#include "support/army_rules_helpers.hpp"
#include "support/engine_helpers.hpp"
#include "support/long_tail_fixtures.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::test;

namespace {

bool has(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

// The gap from `at` to the closest enemy model of `side` (mm, centre to base edge).
float enemy_gap(const GameState& gs, Side side, const Position& at) {
    float best = std::numeric_limits<float>::max();
    for (const Unit& u : gs.units) {
        if (u.side == side) continue;
        for (const Model& m : u.models) {
            best = std::min(best, std::hypot(m.position.x - at.x, m.position.y - at.y) - 0.5f * m.base.diameter_mm);
        }
    }
    return best;
}

}  // namespace

TEST(M169_Bot, ItSetsUpARulesUnitAtAScoredSpotAndAtTheEnginesProposalWithTheKeyOff) {
    const GameState gs = long_tail::seed_spore_mines_set_up();
    ASSERT_TRUE(gs.pending && std::holds_alternative<decision::SetUpByRule>(gs.pending->kind));
    const Side side = gs.pending->side;
    const std::vector<GameAction> legal = legal_actions(gs, side);
    wh40k::ai::Bot bot;
    const wh40k::ai::BotChoice on = bot.decide(gs, side);
    ASSERT_FALSE(on.stopped) << on.reason;
    EXPECT_EQ(bot.fallbacks(), 0u) << on.reason;
    ASSERT_TRUE(std::holds_alternative<action::DeployUnit>(on.action)) << on.reason;
    EXPECT_FALSE(is_template(on.action));
    EXPECT_TRUE(validate_action(gs, side, on.action).ok());
    EXPECT_TRUE(has(on.reason, "D-176")) << on.reason;
    // Deterministic.
    wh40k::ai::Bot again;
    EXPECT_EQ(again.decide(gs, side).action, on.action);
    // The key off: M168b's answer, the engine's proposal.
    wh40k::ai::Bot off(without_m169());
    const wh40k::ai::BotChoice m168b = off.decide(gs, side);
    ASSERT_TRUE(std::holds_alternative<action::DeployUnit>(m168b.action));
    const auto proposal = std::find_if(legal.begin(), legal.end(), [](const GameAction& a) {
        return std::holds_alternative<action::DeployUnit>(a) && !is_template(a);
    });
    ASSERT_NE(proposal, legal.end());
    EXPECT_EQ(m168b.action, *proposal);
}

TEST(M169_Bot, ItPlacesAMarkerAtLeastAsFarFromTheEnemyAsTheEnginesSpot) {
    const GameState gs = long_tail::tunnel_marker_decision();
    ASSERT_TRUE(gs.pending && std::holds_alternative<decision::PlaceMarker>(gs.pending->kind));
    const Side side = gs.pending->side;
    const std::vector<GameAction> legal = legal_actions(gs, side);
    const auto spot = std::find_if(legal.begin(), legal.end(),
                                   [](const GameAction& a) { return std::holds_alternative<action::PlaceMarker>(a); });
    ASSERT_NE(spot, legal.end());
    wh40k::ai::Bot bot;
    const wh40k::ai::BotChoice on = bot.decide(gs, side);
    ASSERT_FALSE(on.stopped) << on.reason;
    const auto* placed = std::get_if<action::PlaceMarker>(&on.action);
    ASSERT_NE(placed, nullptr) << on.reason;
    EXPECT_TRUE(validate_action(gs, side, on.action).ok());
    EXPECT_GE(enemy_gap(gs, side, placed->position) + EPS_MM,
              enemy_gap(gs, side, std::get<action::PlaceMarker>(*spot).position));
    EXPECT_TRUE(has(on.reason, "D-176")) << on.reason;
    // The key off: the engine's spot, as M168b.
    wh40k::ai::Bot off(without_m169());
    EXPECT_EQ(off.decide(gs, side).action, *spot);
}

TEST(M169_Bot, ItMakesARulesSurgeMoveWithTheKeyOnAndDeclinesItOff) {
    const GameState gs = long_tail::rule_surge_decision();
    ASSERT_TRUE(gs.pending && std::holds_alternative<decision::SurgeMove>(gs.pending->kind));
    ASSERT_FALSE(gs.flow.surges.empty());
    ASSERT_TRUE(gs.flow.surges.front().record.has_value());
    const Side side = gs.pending->side;
    wh40k::ai::Bot bot;
    ASSERT_EQ(bot.config().move.surge, 0.0);  // 21.01's own surge key stays off
    const wh40k::ai::BotChoice on = bot.decide(gs, side);
    ASSERT_FALSE(on.stopped) << on.reason;
    EXPECT_TRUE(std::holds_alternative<action::StartSurgeMove>(on.action)) << on.reason;
    EXPECT_TRUE(validate_action(gs, side, on.action).ok());
    wh40k::ai::Bot off(without_m169());
    EXPECT_TRUE(std::holds_alternative<action::DeclineSurgeMove>(off.decide(gs, side).action));
    // The bot then makes the move (its roll, the models' moves, the commit) with no fallback.
    GameState played = gs;
    const Position before = played.find_unit(std::get<action::StartSurgeMove>(on.action).unit)->models.front().position;
    const UnitId surging = std::get<action::StartSurgeMove>(on.action).unit;
    for (int i = 0; i < 60 && played.pending && !played.flow.surges.empty(); ++i) {
        const wh40k::ai::BotChoice c = bot.decide(played, played.pending->side);
        ASSERT_FALSE(c.stopped) << c.reason;
        ASSERT_TRUE(validate_action(played, played.pending->side, c.action).ok()) << c.reason;
        (void)apply_action_paced(played, played.pending->side, c.action);
    }
    EXPECT_TRUE(played.flow.surges.empty());
    EXPECT_EQ(bot.fallbacks(), 0u);
    EXPECT_NE(played.find_unit(surging)->models.front().position, before);  // it moved
}

TEST(M169_Bot, ItMakesARulesChargeWithItsChargePlanner) {
    // Merciless Pursuit (D-175): the charge a rule declares at its one target is the Charge phase's sub-machine, so the
    // bot's charge planner makes the move (no fallback), ending engaged with the Termagants on a 12" roll.
    std::optional<GameAction> use;
    GameState gs = long_tail::merciless_pursuit_window(use);
    ASSERT_TRUE(use.has_value());
    const UnitId legion = std::get<action::UseStratagem>(*use).unit;
    (void)apply_action_paced(gs, Side::A, *use);
    wh40k::ai::Bot bot;
    long_tail::AlwaysRoll six(6);
    bool charged = false;
    for (int i = 0; i < 200 && gs.pending && gs.flow.battle_round == 1 && turn_side(gs) == Side::B; ++i) {
        const Side side = gs.pending->side;
        const wh40k::ai::BotChoice c = bot.decide(gs, side);
        ASSERT_FALSE(c.stopped) << c.reason;
        ASSERT_TRUE(validate_action(gs, side, c.action).ok()) << c.reason;
        (void)apply_action_paced(gs, side, c.action, six);
        charged = charged || gs.find_unit(legion)->turn_flags.made_charge_move;
        if (charged) break;
    }
    EXPECT_TRUE(charged);
    EXPECT_EQ(bot.fallbacks(), 0u);
}

TEST(M169_Chooser, ThePlayoutsShootAtTheEnemyUnitWithTheMostOptions) {
    // The turn horizon's quick shot (D-176): a Shoot decision is answered with every weapon at one target, legally.
    GameState gs = shoot_step_state();
    ASSERT_TRUE(gs.pending && std::holds_alternative<decision::Shoot>(gs.pending->kind));
    const std::vector<GameAction> legal = legal_actions(gs, gs.pending->side);
    const std::optional<action::Shoot> shot = wh40k::ai::normal::playout_shot(gs, legal);
    ASSERT_TRUE(shot.has_value());
    EXPECT_FALSE(shot->shots.empty());
    EXPECT_TRUE(validate_action(gs, gs.pending->side, GameAction{*shot}).ok());
    const UnitId target = shot->shots.front().target;
    EXPECT_TRUE(std::all_of(shot->shots.begin(), shot->shots.end(),
                            [target](const ShotDeclaration& s) { return s.target == target; }));
    // Not at a Shoot decision: none.
    gs.pending.reset();
    EXPECT_FALSE(wh40k::ai::normal::playout_shot(gs, legal).has_value());
}

TEST(M169_Chooser, ThePlayoutPolicyFollowsItsKeys) {
    wh40k::ai::normal::MoveWeights w;
    w.chooser_turn = 0.0;
    w.rule_positions = 0.0;
    EXPECT_FALSE(wh40k::ai::normal::playout_policy(w).turn);
    EXPECT_FALSE(wh40k::ai::normal::playout_policy(w).rule_surges);
    w.chooser_turn = 1.0;
    w.rule_positions = 1.0;
    EXPECT_TRUE(wh40k::ai::normal::playout_policy(w).turn);
    EXPECT_TRUE(wh40k::ai::normal::playout_policy(w).rule_surges);
}

TEST(D176_TurnPlayout, ItStopsOnceTheNextTurnReachesItsMovementPhase) {
    // From battle round 2's first turn: the turn, then the next turn's Command phase, are played out; its Movement phase
    // ends the playout, wherever each answer's next decision falls.
    using wh40k::ai::normal::turn_playout_over;
    GameState s;
    s.flow.battle_round = 2;
    s.flow.turn_in_round = 0;
    s.flow.stage = Stage::Shoot;
    EXPECT_FALSE(turn_playout_over(s, 2, 0));
    s.flow.stage = Stage::EndOfTurn;
    EXPECT_FALSE(turn_playout_over(s, 2, 0));
    s.flow.turn_in_round = 1;
    for (const Stage st : {Stage::StartOfTurn, Stage::StartOfCommandPhase, Stage::BattleShock, Stage::EndOfCommandPhase}) {
        s.flow.stage = st;
        EXPECT_FALSE(turn_playout_over(s, 2, 0)) << static_cast<int>(st);
    }
    for (const Stage st : {Stage::StartOfMovementPhase, Stage::MoveUnits, Stage::Shoot}) {
        s.flow.stage = st;
        EXPECT_TRUE(turn_playout_over(s, 2, 0)) << static_cast<int>(st);
    }
    // From its second turn: through the next battle round's start and its first Command phase.
    s.flow.battle_round = 3;
    s.flow.turn_in_round = 0;
    for (const Stage st : {Stage::StartOfBattleRound, Stage::StartOfTurn, Stage::CommandAbilities}) {
        s.flow.stage = st;
        EXPECT_FALSE(turn_playout_over(s, 2, 1)) << static_cast<int>(st);
    }
    s.flow.stage = Stage::MoveUnits;
    EXPECT_TRUE(turn_playout_over(s, 2, 1));
    // Any later turn has gone past it.
    s.flow.turn_in_round = 1;
    s.flow.stage = Stage::StartOfTurn;
    EXPECT_TRUE(turn_playout_over(s, 2, 1));
    EXPECT_TRUE(turn_playout_over(s, 2, 0));
}

TEST(D176_LoopGuard, RulesUsedOneAfterAnotherAreNoLoop) {
    // D-054's loop guard: the same state three times is a loop, and the third answer is the fallback's.
    const GameState gs = long_tail::seed_spore_mines_window();
    const Side side = gs.pending->side;
    wh40k::ai::Bot looping;
    (void)looping.decide(gs, side);
    (void)looping.decide(gs, side);
    const wh40k::ai::BotChoice third = looping.decide(gs, side);
    EXPECT_EQ(third.reason.rfind("Loop guard", 0), 0u) << third.reason;
    // M169 (D-176): a state that differs only by a rule used since (its use recorded, as two optional rules used one
    // after the other in one window) is not the same state.
    wh40k::ai::Bot bot;
    GameState s = gs;
    for (std::uint32_t i = 0; i < 3; ++i) {
        const wh40k::ai::BotChoice c = bot.decide(s, side);
        EXPECT_FALSE(has(c.reason, "Loop guard")) << i << ": " << c.reason;
        s.rule_uses.push_back(RuleUse{i, 0, side, std::nullopt, RuleLimit::OncePerBattle});
    }
    EXPECT_EQ(bot.fallbacks(), 0u);
}

TEST(D176_Keys, TheDefaultsAreTheMeasuredOnes) {
    // D-176 section 6: 400 games each with army rules on (the stock Incursion lists; rule_positions on random Chaos
    // Space Marines and Tyranids rosters); on by the user's priority (D-162) where the bot plays more of its rules and
    // doesn't measure clearly worse, else D-092's keep rule.
    const wh40k::ai::BotConfig c;
    EXPECT_EQ(c.move.chooser_turn, 1.0);
    EXPECT_EQ(c.move.rule_positions, 1.0);
    EXPECT_EQ(c.move.stratagem_discounts, 1.0);  // +6, and a fifth more stratagems used
    EXPECT_EQ(c.move.rule_choices, 0.0);         // +2
    EXPECT_EQ(without_m169().move.stratagem_discounts, 0.0);
    // The older bots' configs leave them off.
    EXPECT_EQ(without_m169().move.chooser_turn, 0.0);
    EXPECT_EQ(without_m169().move.rule_positions, 0.0);
    EXPECT_EQ(without_army_rule_play().move.chooser_turn, 0.0);
}

// ==== The M169 replay: tests/replays/m169_rule_surge_bot.json ====
// From a test-only Blood Surge's surge move (long_tail::rule_surge_decision, the state embedded), the bot at the default
// weights plays both sides to the end of battle round 1: the Termagants make the rule's surge move (rule_positions),
// which the M168b bot declined, and the rest of the round is the bot's own.

namespace {

constexpr const char* kM169File = "m169_rule_surge_bot.json";

std::filesystem::path m169_replay_path() { return std::filesystem::path(WH40K_REPLAY_DIR) / kM169File; }

Replay play_m169_replay(const wh40k::ai::BotConfig& config = {}) {
    GameState initial = long_tail::rule_surge_decision();
    initial.dice.seed = 169;
    initial.dice.position = 0;
    wh40k::client::GameSession session(initial, {true, true}, {false, false});
    wh40k::ai::Bot bots[2] = {wh40k::ai::Bot{config}, wh40k::ai::Bot{config}};
    for (int i = 0; i < 3000 && session.state().pending; ++i) {
        const GameState& gs = session.state();
        if (gs.flow.battle_round > 1) break;
        const Side side = gs.pending->side;
        const wh40k::ai::BotChoice c = bots[side_index(side)].decide(gs, side);
        if (c.stopped) {
            ADD_FAILURE() << c.reason;
            break;
        }
        const ValidationResult v = session.submit(c.action);
        if (!v.ok()) {
            ADD_FAILURE() << describe(gs, *gs.pending) << ": " << v.reasons.front();
            break;
        }
    }
    EXPECT_EQ(bots[0].fallbacks() + bots[1].fallbacks(), 0u);
    return session.to_replay(
        "M169 (D-176): a battle with army rules on, the stock lists' records off and a test-only Blood Surge "
        "(d166_blood_surge) on side B's Termagants, from its surge move offered once side A's Legionaries have shot "
        "them (the state embedded; dice seed 169): the bot at the default weights plays both sides to the end of battle "
        "round 1. The Termagants make the rule's surge move (rule_positions), which the M168b bot declined. Replaying "
        "it needs only the engine.");
}

}  // namespace

TEST(M169_Replay, TheBotGameReplaysWithCoreOnly) {
    const Replay saved = load_replay(m169_replay_path());
    EXPECT_EQ(saved.format, kReplayFormatMissionSequence);  // written before format 9 (D-199)
    ASSERT_TRUE(saved.initial.state.has_value());
    const ReplayResult r = run_replay(saved, repo_root());
    ASSERT_TRUE(r.ok()) << "step " << *r.failed_step << ": " << r.reasons.front();
    EXPECT_EQ(replay_expectation(r.final_state), saved.expect);
    // The first step is the surge move started by the rule.
    ASSERT_FALSE(saved.steps.empty());
    EXPECT_TRUE(std::holds_alternative<action::StartSurgeMove>(saved.steps.front().action));
    EXPECT_EQ(r.final_state.flow.battle_round, 2);
}

TEST(M169_Replay, TheM168bBotPlaysItDifferently) {
    const Replay now = load_replay(m169_replay_path());
    const Replay before = play_m169_replay(without_m169());
    ASSERT_FALSE(before.steps.empty());
    EXPECT_TRUE(std::holds_alternative<action::DeclineSurgeMove>(before.steps.front().action));
    EXPECT_NE(nlohmann::json(now.steps).dump(), nlohmann::json(before.steps).dump());
}

TEST(M169_Replay, TheSavedFileMatchesTheGame) {
    // The bot at the default weights plays exactly the saved game now (D-054); D-194: with `ranks` at 0, as it was
    // when the file was written.
    const Replay saved = load_replay(m169_replay_path());
    const Replay played = play_m169_replay(wh40k::test::without_d194());
    ASSERT_EQ(saved.steps.size(), played.steps.size());
    for (std::size_t i = 0; i < saved.steps.size(); ++i) {
        ASSERT_EQ(nlohmann::json(saved.steps[i]).dump(), nlohmann::json(played.steps[i]).dump()) << "step " << i;
    }
    // M181b (D-199): the file is format 8 and a game is recorded as format 9 since; the same steps (no window opened
    // again in it), so the file converts to exactly the game.
    EXPECT_EQ(with_roll_steps(saved, repo_root()), played);
    Replay as_written = played;
    as_written.format = saved.format;
    EXPECT_EQ(nlohmann::json(saved).dump(2), nlohmann::json(as_written).dump(2));
}

// Writes tests/replays/m169_rule_surge_bot.json. Run on purpose only:
//   wh40k_ai_tests --gtest_also_run_disabled_tests --gtest_filter=M169_Replay.DISABLED_RegenerateM169Replay
TEST(M169_Replay, DISABLED_RegenerateM169Replay) {
    const Replay replay = play_m169_replay();
    const ReplayResult r = run_replay(replay, repo_root());
    ASSERT_TRUE(r.ok()) << "step " << *r.failed_step << ": " << r.reasons.front();
    if (::testing::Test::HasFailure()) return;  // never overwrite the committed replay with a broken game
    std::printf("steps %zu\n", replay.steps.size());
    save_replay(replay, m169_replay_path());
}
