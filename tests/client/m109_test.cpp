// M109 (D-111): the client's side of 14.03 Secured Objectives: the log lines of ObjectiveSecured and
// SecuredObjectiveLost, a secured objective's label and hover text on the board, the Game panel's line, the help for a
// rule that secures objectives and for 14.03, the hover line of a unit with such a rule; a session whose objective is
// secured saves and loads it (format 6).

#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "core/data/scenario_loader.hpp"
#include "core/engine/engine.hpp"
#include "core/engine/replay.hpp"
#include "event_text.hpp"
#include "phase_track.hpp"
#include "rules_help.hpp"
#include "session.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::client;
using wh40k::test::at;

namespace {

bool contains(const std::string& s, const std::string& part) { return s.find(part) != std::string::npos; }

GameState fixture() {
    return load_scenario(wh40k::test::repo_root() / "tests/data/scenarios/m109_secure_24x24.json",
                         wh40k::test::repo_root());
}

}  // namespace

TEST(M109_EventText, TheLogLines) {
    EXPECT_TRUE(contains(format_event(event::ObjectiveSecured{0, "South", Side::A, UnitId{1}, 0, "Test Hold"}),
                         "Side A secures South (Test Hold: unit 1 is controlling it); it stays under Side A's control "
                         "until the opponent's level of control is greater at the end of a phase"));
    EXPECT_TRUE(contains(format_event(event::SecuredObjectiveLost{0, "South", Side::A, {1, 3}}),
                         "South is no longer secured by Side A (Side B's level of control is greater, OC 3 to 1)"));
}

TEST(M109_Board, ASecuredObjectiveIsMarkedAndExplainedOnHover) {
    GameState gs = fixture();
    std::vector<ObjectiveMark> marks = objective_marks(gs);
    ASSERT_EQ(marks.size(), 2u);
    EXPECT_EQ(marks[0].label, "South 2/4");
    EXPECT_FALSE(marks[0].secured);
    EXPECT_EQ(objective_tooltip(gs, at(12.0f, 4.0f)), (std::vector<std::string>{"South: not controlled"}));
    EXPECT_TRUE(objective_tooltip(gs, at(1.0f, 20.0f)).empty());
    gs.mission->objectives[0].controller = Side::A;
    gs.mission->objectives[0].secured_by = Side::A;
    marks = objective_marks(gs);
    EXPECT_EQ(marks[0].label, "South 2/4 secured");
    EXPECT_TRUE(marks[0].secured);
    const std::vector<std::string> hover = objective_tooltip(gs, at(12.0f, 4.0f));
    ASSERT_EQ(hover.size(), 1u);
    EXPECT_EQ(hover[0], "South: Side A controls it, secured by Side A (14.03: until Side B's level of control is "
                        "greater at the end of a phase)");
}

TEST(M109_Panel, TheSecuredObjectivesLine) {
    GameState gs = fixture();
    EXPECT_FALSE(secured_objectives_text(gs).has_value());
    gs.mission->objectives[0].secured_by = Side::A;
    gs.mission->objectives[1].secured_by = Side::B;
    EXPECT_EQ(secured_objectives_text(gs), "Secured: South (Side A), Centre (Side B)");
}

TEST(M109_Help, TheRulesAndTheirUnits) {
    const GameState gs = fixture();
    const HelpEntry hold = secure_rule_help(gs.secure_rules[0]);
    EXPECT_EQ(hold.title, "Test Hold (secures objectives)");
    EXPECT_EQ(hold.rule, "14.03");
    EXPECT_TRUE(hold.in_this_game);
    EXPECT_TRUE(contains(hold.summary, "At the end of your Movement phase, if this unit is controlling an objective"));
    EXPECT_TRUE(contains(hold.summary, "Has it: each BATTLELINE unit."));
    EXPECT_TRUE(contains(secure_rule_help(gs.secure_rules[1]).summary, "Has it: every unit of Side B."));
    EXPECT_EQ(secured_objective_help().rule, "14.03");
    EXPECT_TRUE(contains(secured_objective_help().summary, "until their opponent's level of control over it is greater"));
    // The units' hover lines: both are BATTLELINE; only Side B's has Test Muster.
    EXPECT_EQ(secure_rules_text(gs, *gs.find_unit(UnitId{1})),
              "Secures objectives: Test Hold (at the end of your Movement phase) (14.03)");
    EXPECT_EQ(secure_rules_text(gs, *gs.find_unit(UnitId{2})),
              "Secures objectives: Test Hold (at the end of your Movement phase); Test Muster (at the end of your "
              "Command phase) (14.03)");
    GameState none = gs;
    none.secure_rules.clear();
    EXPECT_FALSE(secure_rules_text(none, *none.find_unit(UnitId{1})).has_value());
}

TEST(M109_Session, ASecuredObjectiveSavesAndLoads) {
    GameSession s = GameSession::new_game(fixture(), 109);
    for (int guard = 0; guard < 40 && s.state().flow.stage != Stage::Shoot; ++guard) {
        (void)s.submit(legal_actions(s.state(), s.state().pending->side).front());
    }
    ASSERT_EQ(s.state().flow.stage, Stage::Shoot);
    ASSERT_EQ(s.state().mission->objectives[0].secured_by, Side::A);  // South, at the end of the Movement phase
    const nlohmann::json saved = s.to_save_json();
    EXPECT_EQ(saved.at("format").get<int>(), kReplayFormatCurrent);
    const GameSession loaded = GameSession::from_save_json(saved);
    EXPECT_EQ(loaded.state(), s.state());
}
