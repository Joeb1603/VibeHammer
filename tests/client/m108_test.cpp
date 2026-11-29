// M108 (D-110): the client's side of 16.01 actions: the Start action button's label, the log lines of the three events,
// the action's help card, the performing unit's hover line, the shooting types' After Shooting help; a session that
// starts an action, saves and loads it (format 6) and undoes it.

#include <gtest/gtest.h>

#include <algorithm>
#include <string>
#include <variant>
#include <vector>

#include "action_text.hpp"
#include "core/data/scenario_loader.hpp"
#include "core/engine/engine.hpp"
#include "core/engine/replay.hpp"
#include "core/rules/unit_actions.hpp"
#include "event_text.hpp"
#include "rules_help.hpp"
#include "session.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::client;

namespace {

bool contains(const std::string& s, const std::string& part) { return s.find(part) != std::string::npos; }

GameState fixture() {
    return load_scenario(wh40k::test::repo_root() / "tests/data/scenarios/m108_actions_24x24.json",
                         wh40k::test::repo_root());
}

// The fixture's game in a session, every unit remaining stationary, to Side A's Shoot step.
GameSession at_shoot_step() {
    GameSession s = GameSession::new_game(fixture(), 108);
    for (int guard = 0; guard < 20 && s.state().flow.stage != Stage::Shoot; ++guard) {
        (void)s.submit(legal_actions(s.state(), s.state().pending->side).front());
    }
    EXPECT_EQ(s.state().flow.stage, Stage::Shoot);
    return s;
}

}  // namespace

TEST(M108_ActionText, TheStartButtonNamesTheActionAndTheUnit) {
    const GameState gs = fixture();
    EXPECT_EQ(action_label(gs, action::StartAction{UnitId{1}, 0}), "Start action Test Beacon: Intercessor Squad (1)");
    EXPECT_EQ(action_label(gs, action::StartAction{UnitId{1}, 1}), "Start action Test Flare: Intercessor Squad (1)");
}

TEST(M108_EventText, TheLogLines) {
    EXPECT_TRUE(contains(format_event(event::ActionStarted{UnitId{1}, 0, "Test Beacon"}),
                         "unit 1 starts the action Test Beacon: until the end of the turn it is not eligible to shoot or "
                         "declare a charge"));
    EXPECT_TRUE(contains(format_event(event::ActionCompleted{UnitId{1}, 0, "Test Beacon"}),
                         "unit 1 completes the action Test Beacon"));
    EXPECT_TRUE(contains(format_event(event::ActionNotCompleted{UnitId{1}, 0, "Test Beacon", "01.07: unit 1 is battle-shocked"}),
                         "unit 1 does not complete the action Test Beacon (01.07: unit 1 is battle-shocked)"));
}

TEST(M108_Help, TheActionCardAndTheShootingTypes) {
    const GameState gs = fixture();
    const HelpEntry beacon = action_help(gs.actions[0]);
    EXPECT_EQ(beacon.title, "Test Beacon (action)");
    EXPECT_EQ(beacon.rule, "16.01");
    EXPECT_TRUE(beacon.in_this_game);
    EXPECT_TRUE(contains(beacon.summary, "Starts: your Shooting phase. Units: any friendly unit. Use limit: once per "
                                         "turn. Completes: end of the turn."));
    const HelpEntry flare = action_help(gs.actions[1]);
    EXPECT_TRUE(contains(flare.summary, "Units: a friendly INFANTRY unit. Use limit: unlimited. Completes: immediately."));
    for (const ShootingType t : {ShootingType::Normal, ShootingType::Assault, ShootingType::CloseQuarters,
                                 ShootingType::Snap, ShootingType::Indirect}) {
        EXPECT_TRUE(contains(shooting_type_help(t).summary, "not eligible to start an action (16)")) << shooting_type_name(t);
    }
}

TEST(M108_Session, ASessionStartsAnActionSavesLoadsAndUndoesIt) {
    GameSession s = at_shoot_step();
    const std::vector<GameAction> offered = s.legal_offered();
    const GameAction start = action::StartAction{UnitId{1}, 0};
    ASSERT_NE(std::find(offered.begin(), offered.end(), start), offered.end());
    ASSERT_TRUE(s.submit(start).ok());
    const Unit& u = *s.state().find_unit(UnitId{1});
    ASSERT_TRUE(performing_text(s.state(), u).has_value());
    EXPECT_TRUE(contains(*performing_text(s.state(), u), "Performing the action Test Beacon"));
    EXPECT_FALSE(performing_text(s.state(), *s.state().find_unit(UnitId{2})).has_value());
    // Saved and loaded: the same state, format 6.
    const nlohmann::json saved = s.to_save_json();
    EXPECT_EQ(saved.at("format").get<int>(), kReplayFormatCurrent);
    const GameSession loaded = GameSession::from_save_json(saved);
    EXPECT_EQ(loaded.state(), s.state());
    // Undone: the unit performs nothing.
    ASSERT_TRUE(s.undo());
    EXPECT_FALSE(s.state().find_unit(UnitId{1})->performing);
}
