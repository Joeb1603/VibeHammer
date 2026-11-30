// M112 (D-114): the bot's side of 15.03 Epic Challenge and 15.10 Smokescreen: the keys and their defaults, the picks
// (the CHARACTER model with the most melee attacks; the first SMOKE unit), the session declining both windows for a bot
// whose keys are 0, clean games on the M112 fixture with the keys on, and the new phase flags in the state hash.

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <variant>
#include <vector>

#include "bot.hpp"
#include "core/data/scenario_loader.hpp"
#include "core/engine/engine.hpp"
#include "core/engine/replay.hpp"
#include "normal/stratagems.hpp"
#include "arena.hpp"
#include "session.hpp"
#include "state_hash.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::ai;

namespace {

GameState fixture() {
    return load_scenario(wh40k::test::repo_root() / "tests/data/scenarios/m112_stratagems_44x30.json",
                         wh40k::test::repo_root());
}

Replay m112_replay() { return load_replay(wh40k::test::repo_root() / "tests/replays/m112_epic_challenge_smokescreen.json"); }

// The M112 replay's state just before its step that uses `s` (the window open).
GameState before_use(Stratagem s) {
    const Replay r = m112_replay();
    GameState gs = *r.initial.state;
    (void)start_game_paced(gs);
    for (const ReplayStep& step : r.steps) {
        if (const auto* u = std::get_if<action::UseStratagem>(&step.action); u != nullptr && u->stratagem == s) break;
        (void)apply_action_paced(gs, step.side, step.action);
    }
    EXPECT_TRUE(window_pending(gs));
    return gs;
}

template <typename E>
std::size_t count_events(const wh40k::client::GameSession& s) {
    std::size_t n = 0;
    for (const wh40k::client::LogEntry& e : s.log()) {
        for (const GameEvent& ev : e.events) n += std::holds_alternative<E>(ev) ? 1 : 0;
    }
    return n;
}

}  // namespace

TEST(M112_Weights, TheKeysAndTheirDefaults) {
    EXPECT_EQ(normal::MoveWeights{}.epic_challenge, 0.0);  // D-114 part 9: not measured better
    EXPECT_EQ(normal::MoveWeights{}.smokescreen, 0.0);
    BotConfig bot;
    EXPECT_FALSE(bot.plays(Stratagem::EpicChallenge));
    EXPECT_FALSE(bot.plays(Stratagem::Smokescreen));
    const std::vector<Stratagem> declined = bot.declined_stratagems();
    EXPECT_NE(std::find(declined.begin(), declined.end(), Stratagem::EpicChallenge), declined.end());
    EXPECT_NE(std::find(declined.begin(), declined.end(), Stratagem::Smokescreen), declined.end());
    bot.move.epic_challenge = 1.0;
    bot.move.smokescreen = 1.0;
    EXPECT_TRUE(bot.plays(Stratagem::EpicChallenge));
    EXPECT_TRUE(bot.plays(Stratagem::Smokescreen));
}

TEST(M112_Picks, EpicChallengeOnTheCharacterModelAndSmokescreenOnTheSmokeUnit) {
    {
        const GameState gs = before_use(Stratagem::EpicChallenge);
        const auto pick = normal::best_epic_challenge(gs);
        ASSERT_TRUE(pick.has_value());
        EXPECT_TRUE(validate_action(gs, gs.pending->side, pick->action).ok());
        const auto& use = std::get<action::UseStratagem>(pick->action);
        EXPECT_EQ(use.stratagem, Stratagem::EpicChallenge);
        EXPECT_TRUE(use.model.has_value());
        EXPECT_FALSE(normal::best_smokescreen(gs).has_value());
    }
    {
        const GameState gs = before_use(Stratagem::Smokescreen);
        const auto pick = normal::best_smokescreen(gs);
        ASSERT_TRUE(pick.has_value());
        EXPECT_EQ(pick->action, (GameAction{action::UseStratagem{Stratagem::Smokescreen, UnitId{2}, std::nullopt}}));
        EXPECT_TRUE(validate_action(gs, gs.pending->side, pick->action).ok());
        EXPECT_FALSE(normal::best_epic_challenge(gs).has_value());
    }
}

TEST(M112_Games, TheFixturePlaysCleanWithTheKeysOnAndOff) {
    for (const double key : {0.0, 1.0}) {
        BotConfig bot;
        bot.move.epic_challenge = key;
        bot.move.smokescreen = key;
        for (std::uint64_t seed = 1; seed <= 2; ++seed) {
            wh40k::client::GameSession s = wh40k::client::GameSession::new_game(
                fixture(), seed, {true, true}, {!bot.plays_stratagems(), !bot.plays_stratagems()});
            const GameRecord r = play_bot_session(s, bot, bot);
            EXPECT_TRUE(r.finished) << "key " << key << " seed " << seed;
            EXPECT_EQ(r.rejected, 0u) << "key " << key << " seed " << seed;
            EXPECT_EQ(r.reverted, 0u) << "key " << key << " seed " << seed;
            EXPECT_EQ(r.fallbacks, 0u) << "key " << key << " seed " << seed;
            if (key == 0.0) {
                EXPECT_EQ(count_events<event::EpicChallengeAccepted>(s), 0u);
                EXPECT_EQ(count_events<event::SmokescreenDeployed>(s), 0u);
            }
        }
    }
}

TEST(M112_StateHash, TheNewPhaseFlagsAreHashedOnlyWhenSet) {
    const GameState gs = fixture();
    GameState epic = gs;
    epic.units[0].phase_flags.epic_challenge = epic.units[0].models.back().id;
    GameState smoke = gs;
    smoke.units[1].phase_flags.smokescreen = true;
    EXPECT_NE(state_hash(gs), state_hash(epic));
    EXPECT_NE(state_hash(gs), state_hash(smoke));
    EXPECT_NE(state_hash(epic), state_hash(smoke));
}
