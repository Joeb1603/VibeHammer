// M118 (D-120): the bot on a deployment map. It sets each unit up at the engine's proposal (the scan in the zone's own
// frame: no nudges on a zone of any shape, as on an east or west strip before), plays whole games on the Search and
// Destroy and Dawn of War fixtures cleanly, and its state hash ignores the map, the Attacker and the objectives' kinds
// (fixed for the game), so every bot game before M118 plays as before.

#include <gtest/gtest.h>

#include <string>
#include <variant>

#include "arena.hpp"
#include "bot.hpp"
#include "core/data/scenario_loader.hpp"
#include "core/engine/engine.hpp"
#include "core/state/battlefield_roles.hpp"
#include "core/state/deployment.hpp"
#include "state_hash.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::ai;
using wh40k::test::decider;
using wh40k::test::repo_root;

namespace {

constexpr const char* kSnD = "tests/data/scenarios/m118_search_and_destroy_44x60.json";
constexpr const char* kDoW = "tests/data/scenarios/m118_dawn_of_war_44x60.json";

GameState load(const char* file) { return load_scenario(repo_root() / file, repo_root()); }

}  // namespace

TEST(M118_Bots, EachSetUpOnAMapIsTheEnginesProposal) {
    for (const char* file : {kSnD, kDoW}) {
        GameState gs = load(file);
        (void)start_game(gs);
        Bot ba(BotConfig{});
        Bot bb(BotConfig{});
        int set_ups = 0;
        while (gs.flow.stage == Stage::Deploy && gs.pending) {
            const Side side = decider(gs);
            const BotChoice c = (side == Side::A ? ba : bb).decide(gs, side);
            ASSERT_FALSE(c.stopped);
            const auto* a = std::get_if<action::DeployUnit>(&c.action);
            ASSERT_NE(a, nullptr) << c.reason;
            EXPECT_EQ(std::optional<action::DeployUnit>(*a), propose_set_up(gs, a->unit)) << file << " " << c.reason;
            ASSERT_TRUE(validate_action(gs, side, c.action).ok());
            (void)apply_action(gs, side, c.action);
            ++set_ups;
        }
        EXPECT_EQ(set_ups, 14) << file;
        EXPECT_EQ(ba.fallbacks() + bb.fallbacks(), 0u);
        for (const Unit& u : gs.units) EXPECT_TRUE(unit_wholly_within(zone_of(gs, u.side), u)) << file << " " << u.id.v;
    }
}

TEST(M118_Bots, WholeGamesOnAMapFinishClean) {
    for (const char* file : {kSnD, kDoW}) {
        const ArenaResult r = run_arena(load(file), 1, 118, BotConfig{}, BotConfig{});
        EXPECT_TRUE(r.clean()) << file;
        EXPECT_EQ(r.fallbacks, 0u) << file;
        for (const GameRecord& g : r.games) EXPECT_TRUE(g.finished) << file << " seed " << g.seed;
    }
}

TEST(M118_Bots, TheStateHashIgnoresTheMapTheAttackerAndTheKinds) {
    const GameState gs = load(kSnD);
    const std::uint64_t h = state_hash(gs);
    GameState other = gs;
    for (ObjectiveArea& o : other.mission->objectives) o.kind = ObjectiveKind::Unspecified;
    other.mission->name = "Named";
    EXPECT_EQ(state_hash(other), h);
    other.deployment_map->name = "Renamed";
    other.attacker = Side::B;
    EXPECT_EQ(state_hash(other), h);
    // Without the map (the strips of before): the same hash too.
    GameState strips = gs;
    strips.deployment_map.reset();
    strips.attacker.reset();
    EXPECT_EQ(state_hash(strips), h);
}
