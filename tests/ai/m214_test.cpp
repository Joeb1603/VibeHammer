// M214 (D-245): the bot's waiting time, in the bot. What it no longer works out twice, or at all, changes no answer: the
// simulated turns' shot and answers are those of the full lists, contact spots are the same from its memory, a bot that
// remembers answers as one that doesn't, and the game's own state never carries the memory.

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "auto_charge_move.hpp"
#include "auto_fight_move.hpp"
#include "base_shape.hpp"
#include "bot.hpp"
#include "core/engine/engine.hpp"
#include "core/engine/replay.hpp"
#include "core/geometry/units.hpp"
#include "fallback.hpp"
#include "normal/rule_chooser.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using wh40k::test::in;
using wh40k::test::repo_root;
namespace ai = wh40k::ai;
namespace client = wh40k::client;
namespace normal = wh40k::ai::normal;

namespace {

template <typename Look>
void each_state(const std::string& file, Look look) {
    const Replay replay = with_roll_steps(load_replay(repo_root() / "tests" / "replays" / file), repo_root());
    GameState gs = replay_initial_state(replay, repo_root());
    if (gs.flow.stage == Stage::NotStarted) start_game_paced(gs);
    look(gs);
    for (const ReplayStep& s : replay.steps) {
        ASSERT_TRUE(validate_action(gs, s.side, s.action).ok()) << file;
        apply_action_paced(gs, s.side, s.action);
        look(gs);
    }
}

}  // namespace

TEST(D245_Playout, TheFirstShotIsTheOneOfTheFullList) {
    std::size_t steps = 0;
    std::size_t shots = 0;
    for (const char* file : {"m134_mission_pack_bot_game.json", "m210_long_tail.json", "m207_orders.json", "m167_searing_flames.json"}) {
        each_state(file, [&](const GameState& gs) {
            if (!gs.pending || !std::holds_alternative<decision::Shoot>(gs.pending->kind)) {
                EXPECT_FALSE(normal::playout_shot(gs).has_value());
                return;
            }
            const std::vector<GameAction> legal = legal_actions(gs, gs.pending->side);
            const std::optional<action::Shoot> shot = normal::playout_shot(gs);
            ASSERT_EQ(shot, normal::playout_shot(gs, legal)) << file << " step " << steps;
            shots += shot ? 1u : 0u;
            ++steps;
        });
    }
    EXPECT_GT(steps, 20u);
    EXPECT_GT(shots, 10u);
}

TEST(D245_Playout, ThePreferredAnswersNeedNoFullList) {
    std::size_t moves = 0;
    for (const char* file : {"m134_mission_pack_bot_game.json", "m208_hasty_extraction.json", "m113_flying_surging.json"}) {
        each_state(file, [&](const GameState& gs) {
            if (!gs.pending) return;
            const std::vector<GameAction> legal = legal_actions(gs, gs.pending->side);
            ai::LegalAnswers lazy(gs);
            const std::optional<GameAction> answer = ai::preferred_answer(gs, lazy);
            ASSERT_EQ(answer, ai::preferred_answer(gs, legal)) << file;
            EXPECT_EQ(lazy.list(), legal);
            if (!std::holds_alternative<decision::MoveUnits>(gs.pending->kind)) return;
            // 09.02: the first Remain Stationary of the list.
            ++moves;
            const auto first = std::find_if(legal.begin(), legal.end(), [](const GameAction& a) {
                const auto* m = std::get_if<action::StartMove>(&a);
                return m != nullptr && m->move_type == MoveType::RemainStationary;
            });
            ASSERT_EQ(answer.has_value(), first != legal.end());
            if (answer) EXPECT_EQ(*answer, *first);
        });
    }
    EXPECT_GT(moves, 20u);
}

TEST(D245_SpotMemo, ARingIsKeptUnderEverythingItDependsOn) {
    const Base tank{BaseShape::Oval, 110.0f, 190.0f};
    const Base monster{BaseShape::Oval, 92.0f, 120.0f};
    GameState gs;
    const BasePose target{Position{in(10), in(12), 0.0f}, tank, 30.0f};
    const auto plain = [](const BasePose& t, const Base& mover, float facing, int count, float gap) {
        return client::contact_ring(t, mover, facing, count, gap);
    };
    // Without a memo: worked out.
    EXPECT_EQ(client::contact_ring(gs, target, monster, 15.0f, 72, 0.02f), plain(target, monster, 15.0f, 72, 0.02f));
    gs.memos.spots = std::make_shared<SpotMemo>();
    const SpotMemo& memo = *gs.memos.spots;
    BasePose moved = target;
    moved.position.x += 0.001f;
    BasePose turned = target;
    turned.facing_deg = 31.0f;
    for (int again = 0; again < 2; ++again) {
        EXPECT_EQ(client::contact_ring(gs, target, monster, 15.0f, 72, 0.02f), plain(target, monster, 15.0f, 72, 0.02f));
        EXPECT_EQ(client::contact_ring(gs, moved, monster, 15.0f, 72, 0.02f), plain(moved, monster, 15.0f, 72, 0.02f));
        EXPECT_EQ(client::contact_ring(gs, turned, monster, 15.0f, 72, 0.02f), plain(turned, monster, 15.0f, 72, 0.02f));
        EXPECT_EQ(client::contact_ring(gs, target, tank, 15.0f, 72, 0.02f), plain(target, tank, 15.0f, 72, 0.02f));
        EXPECT_EQ(client::contact_ring(gs, target, monster, 16.0f, 72, 0.02f), plain(target, monster, 16.0f, 72, 0.02f));
        EXPECT_EQ(client::contact_ring(gs, target, monster, 15.0f, 36, 0.02f), plain(target, monster, 15.0f, 36, 0.02f));
        EXPECT_EQ(client::contact_ring(gs, target, monster, 15.0f, 72, 20.0f), plain(target, monster, 15.0f, 72, 20.0f));
    }
    EXPECT_EQ(memo.size(), 7u);
    EXPECT_EQ(memo.hits(), 7u);
}

// A bot that has thought through a whole game answers each decision as a bot that has just sat down, and never leaves its
// memory on the game's state.
TEST(D245_Bot, ItsMemoryChangesNoAnswer) {
    ai::Bot bots[2];
    std::size_t asked = 0;
    std::size_t step = 0;
    for (const char* file : {"m134_mission_pack_bot_game.json", "m210_long_tail.json", "m209_tremor_quake.json"}) {
        const std::size_t every = file == std::string("m134_mission_pack_bot_game.json") ? 41 : 5;
        each_state(file, [&](const GameState& gs) {
            if (!gs.pending || gs.result || roll_pending(gs) || ++step % every != 0) return;
            const Side side = gs.pending->side;
            // Positions of a recorded game, not this bot's own plans: each asked afresh, with the memory kept.
            ai::Bot& remembers = bots[side == Side::A ? 0 : 1];
            remembers.forget();
            ai::Bot fresh;
            const ai::BotChoice a = remembers.decide(gs, side);
            const ai::BotChoice b = fresh.decide(gs, side);
            ASSERT_EQ(a.action, b.action) << file << " step " << step;
            ASSERT_EQ(a.reason, b.reason) << file << " step " << step;
            EXPECT_EQ(gs.memos.sight, nullptr);
            EXPECT_EQ(gs.memos.spots, nullptr);
            ++asked;
        });
    }
    EXPECT_GT(asked, 25u);
}
