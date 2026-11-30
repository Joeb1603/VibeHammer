// M113 (D-115): the client's side of 21.03 taking to the skies (24.17 Hover) and 21.02 surge moves: the log lines of their
// events, the action and roll labels, the decisions' hints and the move notes, the charge's auto move made for a surge
// move, and the help (the FLY keyword, Hover, a rule that allows a surge move).

#include <gtest/gtest.h>

#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "action_text.hpp"
#include "auto_charge_move.hpp"
#include "core/engine/engine.hpp"
#include "core/engine/movement.hpp"
#include "core/engine/replay.hpp"
#include "event_text.hpp"
#include "rules_help.hpp"
#include "session.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::client;

namespace {

bool contains(const std::string& s, const std::string& part) { return s.find(part) != std::string::npos; }

Replay m113_replay() { return load_replay(wh40k::test::repo_root() / "tests/replays/m113_flying_surging.json"); }

// A session on the M113 replay's initial state with its steps submitted until `done` (before that step).
template <typename Done>
GameSession replayed_until(Done done) {
    const Replay r = m113_replay();
    GameSession s = GameSession::new_game(*r.initial.state, std::nullopt, {false, false}, {false, false});
    for (const ReplayStep& step : r.steps) {
        if (done(s.state())) break;
        EXPECT_TRUE(s.submit(step.action).ok());
    }
    return s;
}

template <typename D>
bool pending_kind(const GameState& gs) {
    return gs.pending && std::holds_alternative<D>(gs.pending->kind);
}

}  // namespace

TEST(M113_EventText, TheLogLines) {
    EXPECT_EQ(format_event(GameEvent{event::TakeToTheSkiesDeclared{UnitId{1}, MoveType::Normal, true, false}}),
              "[21.03] unit 1 takes to the skies for its Normal move (2\" less; through models and terrain)");
    EXPECT_TRUE(contains(format_event(GameEvent{event::TakeToTheSkiesDeclared{UnitId{1}, MoveType::Charge, true, true}}),
                         "Hover: no distance lost"));
    EXPECT_EQ(format_event(GameEvent{event::TakeToTheSkiesDeclared{UnitId{1}, MoveType::Advance, false, false}}),
              "[21.03] unit 1 stays on the ground for its Advance move");
    EXPECT_EQ(format_event(GameEvent{event::SurgeMoveTriggered{UnitId{3}, 0, "Test Surge", UnitId{2}}}),
              "[21.01] Test Surge: unit 3 can make a surge move (unit 2 has shot)");
    EXPECT_TRUE(contains(format_event(GameEvent{event::SurgeMoveNotAllowed{UnitId{3}, "21.02: unit 3 is battle-shocked"}}),
                         "can't make its surge move: 21.02"));
    EXPECT_EQ(format_event(GameEvent{event::SurgeMoveDeclined{UnitId{3}}}), "[21.01] unit 3 makes no surge move");
    EXPECT_EQ(format_event(GameEvent{event::SurgeMoveStarted{UnitId{3}, UnitId{2}}}),
              "[21.02] unit 3 makes a surge move; the surge target is unit 2");
    EXPECT_EQ(format_event(GameEvent{event::SurgeRolled{UnitId{3}, "D6+2", {4}, 6, false}}),
              "[21.02] Surge move distance (D6+2): 4 -> 6\"");
    EXPECT_TRUE(contains(format_event(GameEvent{event::SurgeRolled{UnitId{3}, "D6", {}, 4, true}}), "kept from earlier"));
    EXPECT_EQ(format_event(GameEvent{event::SurgeRolled{UnitId{3}, "3", {}, 3, false}}), "[21.02] Surge move distance: 3\"");
    // 21.03 / FAQ Q59: the charge roll's line names the reduced distance.
    event::ChargeRolled rolled{UnitId{1}, TwoD6{{4, 5}}, {}};
    rolled.skies_distance = 7;
    EXPECT_TRUE(contains(format_event(GameEvent{rolled}), "taking to the skies 7\""));
}

TEST(M113_Labels, TheActionsAndTheRoll) {
    const GameState gs = *m113_replay().initial.state;
    EXPECT_EQ(roll_label(RollKind::Surge), "Surge move distance");
    EXPECT_TRUE(contains(action_label(gs, action::TakeToTheSkies{UnitId{1}, true}), "Take to the skies: "));
    EXPECT_TRUE(contains(action_label(gs, action::TakeToTheSkies{UnitId{1}, true}), "2\" less"));
    EXPECT_TRUE(contains(action_label(gs, action::TakeToTheSkies{UnitId{1}, false}), "Stay on the ground: "));
    EXPECT_TRUE(contains(action_label(gs, action::StartSurgeMove{UnitId{3}, UnitId{2}}), "Surge move at "));
    EXPECT_TRUE(contains(action_label(gs, action::DeclineSurgeMove{UnitId{3}}), "No surge move: "));
    GameState hover = gs;
    hover.find_unit(UnitId{1})->abilities.push_back(make_ability_text("Hover", "Test-only"));
    EXPECT_TRUE(contains(action_label(hover, action::TakeToTheSkies{UnitId{1}, true}), "Hover: no distance lost"));
}

TEST(M113_Decision, TheDeclarationsHintAndTheFlyingMovesNote) {
    GameSession s = replayed_until([](const GameState& gs) { return pending_kind<decision::TakeToTheSkies>(gs); });
    ASSERT_TRUE(pending_kind<decision::TakeToTheSkies>(s.state()));
    const std::optional<std::string> hint = decision_hint(s.state());
    ASSERT_TRUE(hint.has_value());
    EXPECT_TRUE(contains(*hint, "Taking to the skies (21.03)"));
    EXPECT_TRUE(contains(*hint, "2\" less"));
    EXPECT_TRUE(contains(*hint, "FAQ Q57"));
    EXPECT_FALSE(move_note(s.state()).has_value());
    ASSERT_TRUE(s.submit(action::TakeToTheSkies{UnitId{1}, true}).ok());
    const std::optional<std::string> note = move_note(s.state());
    ASSERT_TRUE(note.has_value());
    EXPECT_TRUE(contains(*note, "FLY models move through models and terrain"));
}

TEST(M113_Decision, TheSurgeOffersHintAndTheSurgeMovesAutoMove) {
    GameSession s = replayed_until([](const GameState& gs) { return pending_kind<decision::SurgeMove>(gs); });
    ASSERT_TRUE(pending_kind<decision::SurgeMove>(s.state()));
    const std::optional<std::string> hint = decision_hint(s.state());
    ASSERT_TRUE(hint.has_value());
    EXPECT_TRUE(contains(*hint, "Test Surge: "));
    EXPECT_TRUE(contains(*hint, "surge target"));
    // Started and rolled: the move editor's note, and the charge's auto move (D-056) makes a surge move that stands.
    s = replayed_until([](const GameState& gs) {
        return pending_kind<decision::MoveModels>(gs) && gs.flow.move && gs.flow.move->type == MoveType::Surge;
    });
    ASSERT_TRUE(s.state().flow.move && s.state().flow.move->type == MoveType::Surge);
    const std::optional<std::string> note = move_note(s.state());
    ASSERT_TRUE(note.has_value());
    EXPECT_TRUE(contains(*note, "Surge move (21.02)"));
    ASSERT_TRUE(auto_charge_move_available(s.state()));
    const AutoChargeMove plan = auto_charge_move(s.state());
    ASSERT_TRUE(plan.ok()) << (plan.problems.empty() ? std::string("no moves") : plan.problems.front());
    for (const GameAction& a : plan.moves) ASSERT_TRUE(s.submit(a).ok());
    EXPECT_TRUE(move_end_problems(s.state()).empty());
}

TEST(M113_Help, TheFlyKeywordHoverAndTheSurgeRules) {
    const HelpEntry fly = keyword_help("Fly");
    EXPECT_EQ(fly.title, "FLY");
    EXPECT_EQ(fly.rule, "21.03");
    EXPECT_TRUE(fly.in_this_game);
    EXPECT_TRUE(contains(fly.summary, "takes to the skies"));
    const HelpEntry hover = unit_ability_help(unit_ability::Hover{});
    EXPECT_TRUE(hover.in_this_game);
    EXPECT_TRUE(contains(hover.summary, "doesn't subtract 2\""));
    const GameState gs = *m113_replay().initial.state;
    ASSERT_FALSE(gs.surge_rules.empty());
    const HelpEntry rule = surge_rule_help(gs.surge_rules.front());
    EXPECT_EQ(rule.title, "Test Surge (surge move)");
    EXPECT_EQ(rule.rule, "21.01");
    EXPECT_TRUE(contains(rule.summary, "if a model in this unit was destroyed"));
    EXPECT_TRUE(contains(rule.summary, "each ENDLESS MULTITUDE unit"));
    EXPECT_TRUE(contains(surge_move_help().summary, "closest enemy unit"));
    EXPECT_TRUE(taking_to_the_skies_help().in_this_game);
}
