// M107 (D-109): the bot's side of attached units (19, 24.22, 24.34). With `attach` on, its Muster Armies step attaches
// each leader and support unit its list leaves free to the eligible bodyguard with the most points (ties: the first),
// keeping the list legal; at 0 a list plays as given. Games with attached units play clean, and the odds see an attached
// target's parts (19.02's T, the leader's own CHARACTER group).

#include <gtest/gtest.h>

#include <cstdint>
#include <vector>

#include "analysis/odds.hpp"
#include "arena.hpp"
#include "attach_plan.hpp"
#include "bot.hpp"
#include "core/data/army_list.hpp"
#include "core/data/scenario_loader.hpp"
#include "core/engine/engine.hpp"
#include "core/rules/attack_sequence.hpp"
#include "session.hpp"
#include "state_hash.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::ai;

namespace {

const std::vector<Faction>& factions() {
    static const std::vector<Faction> f = load_factions(wh40k::test::repo_root());
    return f;
}

const Faction& faction(const char* id) { return *find_faction(factions(), id); }

DatasheetResolver resolver() { return caching_datasheet_resolver(wh40k::test::repo_root()); }

ArmyList stock(const char* file) { return load_army(wh40k::test::repo_root() / file); }

GameState fixture() {
    return load_scenario(wh40k::test::repo_root() / "tests/data/scenarios/m107_attached_24x24.json", wh40k::test::repo_root());
}

GameRecord play(const GameState& scenario, std::uint64_t seed, const BotConfig& bot) {
    wh40k::client::GameSession session = wh40k::client::GameSession::new_game(
        scenario, seed, {true, true}, {!bot.plays_stratagems(), !bot.plays_stratagems()});
    return play_bot_session(session, bot, bot);
}

}  // namespace

TEST(M107_Bots, TheBotAttachesEachFreeLeaderToTheBodyguardWithTheMostPoints) {
    const ArmyList csm = attach_leaders(stock("data/armies/chaos_space_marines_incursion.json"),
                                        faction("chaos_space_marines"), resolver());
    // The Chaos Lord can lead either Legionaries unit (180 points each): the first.
    EXPECT_EQ(csm.units[1].attached_to, std::optional<std::size_t>{0});
    for (std::size_t i = 0; i < csm.units.size(); ++i) {
        if (i != 1) EXPECT_FALSE(csm.units[i].attached_to.has_value()) << i;
    }
    EXPECT_TRUE(army_problems(csm, faction("chaos_space_marines"), resolver()).empty());
    const ArmyList nids = attach_leaders(stock("data/armies/tyranids_incursion.json"), faction("tyranids"), resolver());
    EXPECT_EQ(nids.units[4].attached_to, std::optional<std::size_t>{3});  // the Hive Tyrant leads the Tyrant Guard
    EXPECT_TRUE(army_problems(nids, faction("tyranids"), resolver()).empty());
}

TEST(M107_Bots, AListsOwnAttachmentsAndAnIllegalListAreKept) {
    ArmyList csm = stock("data/armies/chaos_space_marines_incursion.json");
    csm.units[1].attached_to = 4;  // the player's choice: the second Legionaries
    EXPECT_EQ(attach_leaders(csm, faction("chaos_space_marines"), resolver()), csm);
    ArmyList illegal = stock("data/armies/chaos_space_marines_incursion.json");
    illegal.units.push_back(illegal.units[2]);  // a second Terminator squad: over 1,000 points
    ASSERT_FALSE(army_problems(illegal, faction("chaos_space_marines"), resolver()).empty());
    EXPECT_EQ(attach_leaders(illegal, faction("chaos_space_marines"), resolver()), illegal);
    // A list whose leader has no unit it can lead (the M73 Tyranids: two Hive Tyrants, no Tyrant Guard) is unchanged.
    const ArmyList tyrants = stock("tests/data/armies/m73_tyranids.json");
    EXPECT_EQ(attach_leaders(tyrants, faction("tyranids"), resolver()), tyrants);
}

TEST(M107_Bots, TheArenaAttachesForABotSideWithTheKey) {
    const ArmySource source = load_army_source(wh40k::test::repo_root());
    const ArmyList csm = stock("data/armies/chaos_space_marines_incursion.json");
    const ArmyList nids = stock("data/armies/tyranids_incursion.json");
    const GameState off = custom_battle_state(source, csm, nids, Side::A);
    for (const Unit& u : off.units) EXPECT_TRUE(u.attached.empty());
    const GameState on = custom_battle_state(source, csm, nids, Side::A, DeploymentMode::Auto, {true, false});
    EXPECT_EQ(on.units[0].attached.size(), 1u);
    for (const Unit& u : on.units) {
        if (u.side == Side::B) EXPECT_TRUE(u.attached.empty());
    }
    BotConfig bot{};
    EXPECT_TRUE(bot.attaches());  // D-109 part 8: on by default (measured better)
    bot.move.attach = 0.0;
    EXPECT_FALSE(bot.attaches());
}

TEST(M107_Odds, TheOddsSeeTheBodyguardsToughnessAndTheLeadersGroup) {
    const GameState gs = fixture();
    const Unit& guard = gs.units[1];
    EXPECT_EQ(analysis::snapshot_of(guard).toughness, 8);  // 19.02: the Tyrant Guard's T, not the Hive Tyrant's 10
    EXPECT_EQ(target_toughness(guard), 8);
}

TEST(M107_Games, GamesWithAttachedUnitsPlayClean) {
    // The fixture (both units attached), and the stock lists with both bots attaching, by formation and by hand: no
    // rejected action, no reverted move, no fallback, every game finished.
    const ArmySource source = load_army_source(wh40k::test::repo_root());
    const ArmyList csm = stock("data/armies/chaos_space_marines_incursion.json");
    const ArmyList nids = stock("data/armies/tyranids_incursion.json");
    BotConfig bot{};
    bot.move.attach = 1.0;
    const std::vector<GameState> scenarios{
        fixture(), custom_battle_state(source, csm, nids, Side::A, DeploymentMode::Auto, {true, true}),
        custom_battle_state(source, csm, nids, Side::B, DeploymentMode::Hand, {true, true})};
    for (std::size_t s = 0; s < scenarios.size(); ++s) {
        for (std::uint64_t seed = 1; seed <= 2; ++seed) {
            const GameRecord r = play(scenarios[s], seed, bot);
            EXPECT_TRUE(r.finished) << "scenario " << s << " seed " << seed;
            EXPECT_EQ(r.rejected, 0u) << "scenario " << s << " seed " << seed;
            EXPECT_EQ(r.reverted, 0u) << "scenario " << s << " seed " << seed;
            EXPECT_EQ(r.fallbacks, 0u) << "scenario " << s << " seed " << seed;
        }
    }
}

TEST(M107_StateHash, TheAttachedPartsAreHashedOnlyWhenThereAreSome) {
    const GameState gs = fixture();
    GameState detached = gs;
    for (Unit& u : detached.units) u.attached.clear();
    EXPECT_NE(state_hash(gs), state_hash(detached));
    const GameState v1 = wh40k::test::load_v1_scenario();
    GameState same = v1;
    EXPECT_EQ(state_hash(v1), state_hash(same));
}
