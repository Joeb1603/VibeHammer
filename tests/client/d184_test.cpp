// D-184: undo rewinds to the session's latest checkpoint and replays only the steps after it, instead of rebuilding the
// whole game from its initial state. Every undo must give exactly the game a rebuild from the initial state gives: the
// history, the state, the log (labels and events) and the save.

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/engine/replay.hpp"
#include "core/serialization/engine_json.hpp"
#include "core/serialization/json.hpp"
#include "session.hpp"
#include "undo_groups.hpp"

using namespace wh40k::core;
using namespace wh40k::client;

namespace {

const std::filesystem::path kRepo = std::filesystem::path(WH40K_REPO_ROOT);

// A paced replay's game as a session (no automatic roll: the replay's own rolls are its steps).
GameSession replay_session(const std::string& file) {
    const Replay r = load_replay(kRepo / "tests" / "replays" / file);
    return GameSession::from_steps(replay_initial_state(r, kRepo), r.steps);
}

nlohmann::json log_json(const GameSession& s) {
    nlohmann::json out = nlohmann::json::array();
    for (const LogEntry& e : s.log()) out.push_back(nlohmann::json{{"label", e.label}, {"events", e.events}});
    return out;
}

// The session `s` against a rebuild of its own history from its initial state (the pre-D-184 undo).
void expect_rebuilt(const GameSession& s, const std::string& where) {
    const GameSession rebuilt = GameSession::from_steps(s.initial(), s.history());
    EXPECT_TRUE(s.state() == rebuilt.state()) << where;
    EXPECT_EQ(log_json(s), log_json(rebuilt)) << where;
    EXPECT_EQ(s.to_save_json(), rebuilt.to_save_json()) << where;
    // The checkpoints: step 0 first, ascending, every kCheckpointSteps, none past the history.
    const std::vector<std::size_t> cps = s.checkpoint_steps();
    ASSERT_FALSE(cps.empty()) << where;
    EXPECT_EQ(cps.front(), 0u) << where;
    for (std::size_t i = 0; i < cps.size(); ++i) {
        EXPECT_EQ(cps[i] % GameSession::kCheckpointSteps, 0u) << where;
        EXPECT_LE(cps[i], s.history().size()) << where;
        if (i > 0) EXPECT_LT(cps[i - 1], cps[i]) << where;
    }
}

}  // namespace

// Truncating a long bot game (the mission pack, 893 steps) to many points, each against a rebuild from the start.
TEST(D184_Undo, TruncateMatchesARebuildFromTheStart) {
    const GameSession game = replay_session("m134_mission_pack_bot_game.json");
    ASSERT_GT(game.history().size(), 800u);
    EXPECT_EQ(game.checkpoint_steps().size(), game.history().size() / GameSession::kCheckpointSteps + 1);
    for (std::size_t n : {std::size_t{0}, std::size_t{1}, std::size_t{31}, std::size_t{32}, std::size_t{33},
                          std::size_t{100}, std::size_t{511}, std::size_t{512}, game.history().size() - 40,
                          game.history().size() - 2}) {
        GameSession s = game;
        s.truncate(n);
        EXPECT_LE(s.history().size(), std::max<std::size_t>(n, 1) + 64) << n;  // rolls made after it, at most a few
        expect_rebuilt(s, "truncate(" + std::to_string(n) + ")");
    }
}

// Undo step after step, then playing on after an undo (the checkpoints taken again as the game goes on).
TEST(D184_Undo, RepeatedUndoAndPlayingOnMatchARebuild) {
    const Replay r = load_replay(kRepo / "tests" / "replays" / "m169_rule_surge_bot.json");  // army rules on
    GameSession s = GameSession::from_steps(replay_initial_state(r, kRepo), r.steps);
    // The replay's windows are answered by its own steps (the bot used rules in some): none declined by the session.
    s.set_auto_decline(Side::A, false);
    s.set_auto_decline(Side::B, false);
    const std::size_t full = s.history().size();
    int undos = 0;
    while (s.can_undo() && undos < 12) {
        ASSERT_TRUE(s.undo());
        ++undos;
        expect_rebuilt(s, "undo " + std::to_string(undos));
    }
    // Play the replay's own steps on from wherever the undos left the game: the same game again.
    while (s.history().size() < full) {
        const std::size_t i = s.history().size();
        ASSERT_TRUE(s.submit(r.steps[i].action).ok()) << i;  // its automatic rolls are the replay's next steps
    }
    EXPECT_EQ(s.history(), r.steps);
    expect_rebuilt(s, "played on");
}

// The bot's Undo through UndoGroups goes back many steps at once: still a rebuild's game.
TEST(D184_Undo, UndoGroupsGoBackToARebuild) {
    GameSession s = replay_session("m134_mission_pack_bot_game.json");
    UndoGroups groups;
    groups.begin(300, InputOwner::Human);
    groups.end(301);
    groups.begin(301, InputOwner::Bot);
    groups.end(s.history().size());
    ASSERT_TRUE(groups.undo_human(s));
    EXPECT_LE(s.history().size(), 300u + 64u);
    expect_rebuilt(s, "undo_human");
}

