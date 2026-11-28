// M105 (D-107): the bot's side of 24.33 Stealth, 24.24 Lone Operative and 24.13 Fights First. Its hypothetical volleys
// see Stealth's cover and Lone Operative's distance through core's queries, its fight exchanges 12.04's order for a
// datasheet Fights First unit, and games with all three (stand-ins on the bot scenario's units) play clean.

#include <gtest/gtest.h>

#include <cstdint>
#include <cstdio>
#include <variant>
#include <vector>

#include "analysis/fight_order.hpp"
#include "analysis/odds.hpp"
#include "arena.hpp"
#include "bot.hpp"
#include "core/data/scenario_loader.hpp"
#include "core/engine/engine.hpp"
#include "session.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::ai;
using namespace wh40k::ai::analysis;
using wh40k::test::in;

namespace {

constexpr std::size_t kMarines = 0;
constexpr std::size_t kGants = 1;

void give(Unit& u, std::initializer_list<const char*> abilities) {
    for (const char* a : abilities) u.abilities.push_back(make_ability_text(a, "stand-in (M105)"));
}

GameRecord play(const GameState& scenario, std::uint64_t seed, wh40k::client::GameSession* out = nullptr) {
    const BotConfig bot{};
    wh40k::client::GameSession session = wh40k::client::GameSession::new_game(
        scenario, seed, {true, true}, {!bot.plays_stratagems(), !bot.plays_stratagems()});
    const GameRecord record = play_bot_session(session, bot, bot);
    if (out != nullptr) *out = session;
    return record;
}

}  // namespace

TEST(M105_Odds, StealthWorsensTheBsOfTheHypotheticalVolley) {
    const GameState gs = wh40k::test::load_v1_scenario();
    Unit target = gs.units[kGants];
    OddsCache cache;
    ShotContext context;
    context.gap_mm = in(10.0f);
    const Volley open = unit_ranged_volley(cache, gs.units[kMarines], target, context);
    give(target, {"Stealth"});
    const Volley stealthy = unit_ranged_volley(cache, gs.units[kMarines], target, context);
    ASSERT_FALSE(open.empty());
    ASSERT_EQ(stealthy.size(), open.size());
    EXPECT_EQ(*stealthy[0].profile.skill, *open[0].profile.skill + 1);
    // Cover from terrain too: still one point (the benefit is had or not).
    context.target_cover = true;
    EXPECT_EQ(unit_ranged_volley(cache, gs.units[kMarines], target, context), stealthy);
}

TEST(M105_Odds, ALoneOperativeBeyondItsDistanceGivesNoVolley) {
    const GameState gs = wh40k::test::load_v1_scenario();
    Unit target = gs.units[kGants];
    give(target, {"Lone Operative"});
    OddsCache cache;
    ShotContext context;
    context.gap_mm = in(12.0f);  // within 12"
    EXPECT_FALSE(unit_ranged_volley(cache, gs.units[kMarines], target, context).empty());
    context.gap_mm = in(12.5f);
    EXPECT_TRUE(unit_ranged_volley(cache, gs.units[kMarines], target, context).empty());
    Unit far_sighted = gs.units[kGants];
    give(far_sighted, {"Lone Operative 18\""});
    EXPECT_FALSE(unit_ranged_volley(cache, gs.units[kMarines], far_sighted, context).empty());
}

TEST(M105_FightOrder, OnlyADatasheetFightsFirstUnitOfTheOtherSideStrikesFirst) {
    const GameState gs = wh40k::test::load_v1_scenario();
    Unit turn = gs.units[kMarines];
    Unit other = gs.units[kGants];
    EXPECT_FALSE(other_fights_first(turn, other));
    give(other, {"Fights First"});
    EXPECT_TRUE(other_fights_first(turn, other));
    give(turn, {"Fights First"});
    EXPECT_FALSE(other_fights_first(turn, other));  // both: the turn player selects first (12.04)
}

TEST(M105_Games, GamesWithStealthLoneOperativeAndFightsFirstPlayClean) {
    // The Termagants-first bot scenario with Stealth and Lone Operative on the Termagants and Fights First on the
    // Intercessors: no rejected action, no reverted move, no fallback, every game finished.
    GameState gs = load_scenario(wh40k::test::repo_root() / "data/scenarios/bot_termagants_first.json",
                                 wh40k::test::repo_root());
    ASSERT_EQ(gs.units.at(kMarines).side, Side::A);
    ASSERT_EQ(gs.units.at(kGants).side, Side::B);
    give(gs.units[kGants], {"Stealth", "Lone Operative"});
    give(gs.units[kMarines], {"Fights First"});
    int covered = 0;
    for (std::uint64_t seed = 1; seed <= 4; ++seed) {
        wh40k::client::GameSession session(gs);
        const GameRecord record = play(gs, seed, &session);
        EXPECT_TRUE(record.finished) << "seed " << seed;
        EXPECT_EQ(record.rejected, 0u) << "seed " << seed;
        EXPECT_EQ(record.reverted, 0u) << "seed " << seed;
        EXPECT_EQ(record.fallbacks, 0u) << "seed " << seed;
        for (const auto& step : session.log()) {
            for (const GameEvent& e : step.events) {
                if (const auto* s = std::get_if<event::ShootingStarted>(&e)) {
                    for (const WeaponSelection& sel : s->selections) covered += sel.benefit_of_cover ? 1 : 0;
                }
            }
        }
    }
    std::printf("%d selections with the benefit of cover\n", covered);
    EXPECT_GT(covered, 0);
}
