// M141 (D-143): the bot meets the imported factions. A Gorkanaut's Deffstorm Mega-shoota has A 3D6, and Command
// Re-roll's price of a random A enumerated at most two dice; whole games with a 3D6 A on the V1 Bolt Rifles (no
// datasheet the arena drew from before M141 has one) now play clean, a random A re-rolled among them.

#include <gtest/gtest.h>

#include <cstdint>
#include <variant>

#include "arena.hpp"
#include "bot.hpp"
#include "core/data/scenario_loader.hpp"
#include "core/engine/engine.hpp"
#include "session.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::ai;

TEST(M141_Bot, ThreeDiceRandomAttacksArePricedForCommandReroll) {
    GameState gs = load_scenario(wh40k::test::repo_root() / "data/scenarios/bot_termagants_first.json",
                                 wh40k::test::repo_root());
    for (Model& m : gs.units.at(0).models) {
        for (Weapon& w : m.weapons) {
            if (w.kind == WeaponKind::Ranged) {
                for (WeaponProfile& p : w.profiles) p.attacks = DiceExpr{3, 6, 0};
            }
        }
    }
    int random_a_rerolls = 0;
    for (std::uint64_t seed = 1; seed <= 4; ++seed) {
        const BotConfig bot{};
        wh40k::client::GameSession session = wh40k::client::GameSession::new_game(
            gs, seed, {true, true}, {!bot.plays_stratagems(), !bot.plays_stratagems()});
        const GameRecord record = play_bot_session(session, bot, bot);
        EXPECT_TRUE(record.finished) << "seed " << seed;
        EXPECT_EQ(record.rejected, 0u) << "seed " << seed;
        EXPECT_EQ(record.reverted, 0u) << "seed " << seed;
        EXPECT_EQ(record.fallbacks, 0u) << "seed " << seed;
        for (const auto& step : session.log()) {
            for (const GameEvent& e : step.events) {
                const auto* r = std::get_if<event::DiceRerolled>(&e);
                random_a_rerolls += r != nullptr && std::holds_alternative<event::AttackDiceRolled>(r->result) ? 1 : 0;
            }
        }
    }
    EXPECT_GT(random_a_rerolls, 0);
}
