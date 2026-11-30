// M106 (D-108): the client's side of 24.31 Scouts / 24.32 Scout Move and 24.20 Infiltrators: their help says they are
// applied; the Resolve Pre-battle Abilities step's buttons, log lines and phase bar; the scout move's 8" rings; the
// Infiltrators area while a unit is placed by hand; a session plays, saves and loads the step (format 6).

#include <gtest/gtest.h>

#include <algorithm>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "action_text.hpp"
#include "core/data/datasheet.hpp"
#include "core/data/scenario_loader.hpp"
#include "core/engine/engine.hpp"
#include "core/engine/replay.hpp"
#include "core/model/unit_ability.hpp"
#include "core/state/pre_battle.hpp"
#include "decision_view.hpp"
#include "deploy_plan.hpp"
#include "event_text.hpp"
#include "overlay_plan.hpp"
#include "phase_track.hpp"
#include "rules_help.hpp"
#include "session.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::client;
using wh40k::test::at;
using wh40k::test::in;

namespace {

constexpr UnitId kMarines{1};
constexpr UnitId kGants{2};

bool contains(const std::string& s, const std::string& part) { return s.find(part) != std::string::npos; }

void give(Unit& u, const std::vector<std::string>& abilities) {
    for (const std::string& a : abilities) u.abilities.push_back(make_ability_text(a, "stand-in (M106)"));
}

// V1 with the Termagants given Scouts 6", not started.
GameState v1_gants_scout() {
    GameState gs = wh40k::test::load_v1_scenario();
    give(*gs.find_unit(kGants), {"Scouts 6\""});
    return gs;
}

// The V1 armies set up by hand on V1's battlefield (Side A first), the Intercessors with these abilities.
GameState v1_by_hand(const std::vector<std::string>& marine_abilities) {
    nlohmann::json s = read_json_file(wh40k::test::repo_root() / "data/scenarios/v1_skirmish.json");
    s["deployment"] = "alternating";
    for (auto& [name, side] : s["sides"].items()) {
        (void)name;
        for (auto& u : side["units"]) u.erase("formation");
    }
    GameState gs = build_game_state(s, [](const std::string& f) { return load_datasheet(wh40k::test::repo_root() / f); });
    for (Unit& u : gs.undeployed) {
        if (u.id == kMarines) give(u, marine_abilities);
    }
    return gs;
}

}  // namespace

TEST(M106_UnitAbilityHelp, InfiltratorsAndScoutsAreInTheGame) {
    for (const char* name : {"Infiltrators", "Scouts 8\""}) {
        const HelpEntry h = unit_ability_help(*parse_unit_ability(name));
        EXPECT_TRUE(h.in_this_game) << name;
        EXPECT_FALSE(contains(h.summary, "Not applied")) << h.summary;
        EXPECT_EQ(h.rule, rule_number(*parse_unit_ability(name))) << name;
    }
    EXPECT_TRUE(contains(unit_ability_help(*parse_unit_ability("Scouts 8\"")).summary, "up to 8\""));
    EXPECT_TRUE(contains(unit_ability_help(*parse_unit_ability("Infiltrators")).summary, "more than 8\""));
}

TEST(M106_PreBattle, TheButtonsLogAndPhaseBar) {
    GameState gs = v1_gants_scout();
    const std::vector<GameEvent> events = start_game(gs);
    ASSERT_EQ(gs.flow.stage, Stage::PreBattle);
    const DecisionView view = make_decision_view(legal_actions(gs, Side::B));
    EXPECT_TRUE(view.templates.empty());
    ASSERT_EQ(view.buttons.size(), 2u);
    EXPECT_EQ(action_label(gs, view.buttons[0]), "No scout move: Termagants (2)");
    EXPECT_EQ(action_label(gs, view.buttons[1]), "Scout move: Termagants (2) (up to 6.00\")");
    bool logged = false;
    for (const GameEvent& e : events) {
        if (std::holds_alternative<event::PreBattleStarted>(e)) {
            EXPECT_EQ(format_event(e), "[24.31] Resolve Pre-battle Abilities: Side B resolves first, then the sides alternate "
                                       "(scout moves)");
            logged = true;
        }
    }
    EXPECT_TRUE(logged);
    const PhaseTrack t = phase_track(gs);
    EXPECT_TRUE(t.pre_battle);
    EXPECT_FALSE(t.deploying);
    EXPECT_FALSE(t.turn.has_value());
    EXPECT_EQ(round_text(t), "Resolve Pre-battle Abilities (before battle round 1 of 5)");
    EXPECT_EQ(t.waiting_for, Side::B);
    const std::vector<GameEvent> skipped = apply_action(gs, Side::B, action::SkipScoutMove{kGants});
    for (const GameEvent& e : skipped) {
        if (std::holds_alternative<event::ScoutMoveSkipped>(e)) {
            EXPECT_EQ(format_event(e), "[24.31] Side B makes no scout move with unit 2");
        }
    }
    EXPECT_EQ(round_text(phase_track(gs)), "Battle round 1 of 5");
}

TEST(M106_ScoutMove, ItsRingsAreThe8InchesRoundEachEnemyModel) {
    GameState gs = v1_gants_scout();
    (void)start_game(gs);
    (void)apply_action(gs, Side::B, action::StartScoutMove{kGants});
    const std::vector<Ring> rings = plan_overlays(gs, std::nullopt, OverlayToggles{});
    const auto count = [&](RingKind k) {
        return std::count_if(rings.begin(), rings.end(), [k](const Ring& r) { return r.kind == k; });
    };
    EXPECT_EQ(count(RingKind::KeepAway), 5);    // one per Intercessor
    EXPECT_EQ(count(RingKind::Engagement), 0);  // not the 2" ones
    for (const Ring& r : rings) {
        if (r.kind == RingKind::KeepAway) EXPECT_FLOAT_EQ(r.distance_mm, in(8.0f));
    }
    EXPECT_EQ(ring_name(RingKind::KeepAway), "8\" keep-away");
    EXPECT_TRUE(contains(std::string(ring_meaning(RingKind::KeepAway)), "24.32"));
}

TEST(M106_ScoutMove, ASessionPlaysItSavesItAndUndoesIt) {
    GameSession s(v1_gants_scout());
    ASSERT_TRUE(s.pending().has_value());
    ASSERT_TRUE(std::holds_alternative<decision::PreBattleAbilities>(s.pending()->kind));
    ASSERT_TRUE(s.submit(action::StartScoutMove{kGants}).ok());
    // 3" east for every model, the eastmost first (D-027).
    std::vector<const Model*> order;
    for (const Model& m : s.state().find_unit(kGants)->models) order.push_back(&m);
    std::stable_sort(order.begin(), order.end(), [](const Model* a, const Model* b) { return a->position.x > b->position.x; });
    std::vector<action::ProposeModelMove> moves;
    for (const Model* m : order) moves.push_back({m->id, {Position{m->position.x + in(3.0f), m->position.y, 0.0f}}, {}});
    for (const action::ProposeModelMove& p : moves) ASSERT_TRUE(s.submit(p).ok());
    ASSERT_TRUE(s.submit(action::CommitUnitMove{}).ok());
    EXPECT_EQ(s.state().flow.battle_round, 1);
    // The save is the current format (6 in M106, 7 since M112, D-114) and loads to the same game.
    const nlohmann::json save = s.to_save_json();
    EXPECT_EQ(save.at("format"), kReplayFormatCurrent);
    const GameSession loaded = GameSession::from_save_json(save);
    EXPECT_EQ(loaded.state(), s.state());
    // A format-5 save of the same game without the step (its skip taken out) loads with the skip put back.
    GameSession skipping(v1_gants_scout());
    ASSERT_TRUE(skipping.submit(action::SkipScoutMove{kGants}).ok());
    nlohmann::json old = skipping.to_save_json();
    old["format"] = kReplayFormatOwnTurnStratagems;
    nlohmann::json steps = nlohmann::json::array();
    for (const auto& step : old.at("steps")) {
        if (step.at("action").at("kind") != "SkipScoutMove") steps.push_back(step);
    }
    ASSERT_LT(steps.size(), old.at("steps").size());
    old["steps"] = steps;
    const GameSession converted = GameSession::from_save_json(old);
    EXPECT_EQ(converted.state(), skipping.state());
    EXPECT_EQ(converted.history(), skipping.history());
    // Undo takes the commit back (the step is open again for the unit).
    ASSERT_TRUE(s.undo());
    EXPECT_TRUE(std::holds_alternative<decision::MoveModels>(s.pending()->kind));
}

TEST(M106_Infiltrators, TheAreaWhileAUnitIsPlacedByHand) {
    GameState none = v1_by_hand({});
    (void)start_game(none);
    EXPECT_FALSE(infiltrators_view(none, kMarines).has_value());

    GameState gs = v1_by_hand({"Infiltrators"});
    (void)start_game(gs);
    ASSERT_EQ(gs.pending->side, Side::B);  // the second-turn side sets up first (D-081)
    (void)apply_action(gs, Side::B, legal_actions(gs, Side::B).front());
    const std::optional<InfiltratorsView> v = infiltrators_view(gs, kMarines);
    ASSERT_TRUE(v.has_value());
    ASSERT_TRUE(v->open.has_value());
    // The north zone starts at y = 18": the open part is south of y = 10".
    EXPECT_FLOAT_EQ(v->open->min_y, 0.0f);
    EXPECT_NEAR(v->open->max_y, in(10.0f), 0.01f);
    EXPECT_FLOAT_EQ(v->open->max_x, in(24.0f));
    EXPECT_EQ(v->rings.size(), 10u);  // 8" round every Termagant
    for (const Ring& r : v->rings) {
        EXPECT_EQ(r.kind, RingKind::KeepAway);
        EXPECT_FLOAT_EQ(r.distance_mm, in(8.0f));
    }
    // A placement there is the engine's to accept (D-024): the plan's problems are set_up_problems'.
    std::optional<DeployPlan> plan = DeployPlan::start(gs, kMarines);
    ASSERT_TRUE(plan.has_value());
    plan->translate(0.0f, in(3.0f));  // out of the zone by 3": more than 8" from the north zone
    EXPECT_TRUE(plan->problems(gs).empty());
    plan->translate(0.0f, in(2.0f));  // 5" out: within 8"
    ASSERT_FALSE(plan->problems(gs).empty());
    EXPECT_TRUE(contains(plan->problems(gs).front().reason, "24.20"));
}

TEST(M106_Session, ABotWithoutTheScoutKeyHasItsScoutMovesSkippedByTheSession) {
    // D-108: as windows are declined for a bot that plays no stratagem, its session skips each scout move (the lowest
    // unit id first, as an older file's conversion does), a step of its own; a human's are never skipped.
    GameSession human(v1_gants_scout());
    EXPECT_FALSE(human.auto_skip_scouts(Side::B));
    EXPECT_FALSE(human.skips_scout_move());
    EXPECT_TRUE(std::holds_alternative<decision::PreBattleAbilities>(human.pending()->kind));

    GameSession bot(v1_gants_scout());
    bot.set_auto_skip_scouts(Side::B, true);
    EXPECT_TRUE(bot.skips_scout_move());
    const std::vector<GameAction> made = bot.roll_automatically();
    ASSERT_EQ(made.size(), 1u);
    EXPECT_EQ(made.front(), GameAction{action::SkipScoutMove{kGants}});
    EXPECT_EQ(bot.state().flow.battle_round, 1);
    ASSERT_EQ(bot.history().size(), 1u);
    EXPECT_EQ(bot.history().front(), (ReplayStep{Side::B, action::SkipScoutMove{kGants}}));
    // Undo can't take an automatic skip back on its own: it is made again at once.
    const GameState after = bot.state();
    (void)bot.undo();
    EXPECT_EQ(bot.state(), after);
    EXPECT_TRUE(bot.auto_skip_scouts(Side::B));
}
