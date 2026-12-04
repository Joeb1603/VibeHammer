// M119 (D-121): the client and the mission state: the combat log's lines for the four new events, and a save of a game
// that keeps mission state round trips with it.

#include <gtest/gtest.h>

#include <string>

#include "core/data/scenario_loader.hpp"
#include "core/engine/engine.hpp"
#include "core/state/mission_queries.hpp"
#include "event_text.hpp"
#include "session.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::client;
using wh40k::test::repo_root;

namespace {

constexpr const char* kFixture = "tests/data/scenarios/m119_mission_state_44x60.json";

MissionTag tag(std::string name, MissionSubject subject, Side owner, TagLifetime lifetime) {
    MissionTag t;
    t.name = std::move(name);
    t.subject = subject;
    t.owner = owner;
    t.lifetime = lifetime;
    return t;
}

}  // namespace

TEST(M119_EventText, TagsAndOperationMarkersHaveLogLines) {
    EXPECT_EQ(format_event(event::TagAdded{tag("consecrated", objective_subject(1), Side::A, TagLifetime::Battle)}),
              "[D-121] Side A: objective 2 is consecrated");
    EXPECT_EQ(format_event(event::TagAdded{
                  tag("condemned", unit_subject(UnitId{4}), Side::B, TagLifetime::StartOfOwnersNextTurn)}),
              "[D-121] Side B: unit 4 is condemned until the start of Side B's next turn");
    EXPECT_EQ(format_event(event::TagAdded{tag("surveilled", unit_subject(UnitId{9}), Side::A, TagLifetime::EndOfTurn)}),
              "[D-121] Side A: unit 9 is surveilled until the end of the turn");
    EXPECT_EQ(format_event(event::TagRemoved{tag("trapped", area_subject(0), Side::B, TagLifetime::Battle), false}),
              "[D-121] Side B: terrain area 1 is no longer trapped");
    EXPECT_EQ(format_event(event::TagRemoved{tag("surveilled", unit_subject(UnitId{9}), Side::A, TagLifetime::EndOfTurn),
                                             true}),
              "[D-121] Side A: unit 9 is no longer surveilled (its time is up)");
    EXPECT_EQ(format_event(event::OperationMarkerPlaced{OperationMarker{Side::B, objective_subject(2), 3}}),
              "[D-121] Side B places an operation marker within range of objective 3");
    EXPECT_EQ(format_event(event::OperationMarkerRemoved{OperationMarker{Side::A, area_subject(4), 1}}),
              "[D-121] Side A's operation marker within terrain area 5 is removed from the battlefield");
}

TEST(M119_Session, ASaveOfAGameWithMissionStateRoundTrips) {
    GameSession session = GameSession::new_game(load_scenario(repo_root() / kFixture, repo_root()), 119);
    for (int i = 0; i < 40 && battle_turn(session.state()) < 1; ++i) {
        const GameState& s = session.state();
        ASSERT_TRUE(session.submit(legal_actions(s, session.deciding_side()).front()).ok());
    }
    ASSERT_NE(mission_state(session.state()), nullptr);
    EXPECT_EQ(mission_state(session.state())->history.turn, 1);
    EXPECT_FALSE(mission_state(session.state())->history.start.control.empty());
    const nlohmann::json save = session.to_save_json();
    ASSERT_TRUE(save.dump().find("\"history\"") != std::string::npos);
    const GameSession back = GameSession::from_save_json(save);
    EXPECT_EQ(back.state(), session.state());
    EXPECT_EQ(back.to_save_json(), save);
}
