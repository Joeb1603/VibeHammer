// M109 (D-111): the bot and secured objectives (14.03). The move score's objective terms read secured objectives only
// with the `secured` key (MoveWeights::secured): an enemy-secured objective stays theirs on equal levels, ours stays
// ours, and an objective the moving unit will control at the end of this Movement phase counts as secured when it has
// a rule timed then. Off, the terms are as at M108; without a rule that secures objectives nothing is ever secured, so
// every shipped game plays as before either way. The games on the test-only fixtures play clean.

#include <gtest/gtest.h>

#include <cstdint>
#include <optional>
#include <vector>

#include "arena.hpp"
#include "bot.hpp"
#include "core/data/scenario_loader.hpp"
#include "core/engine/engine.hpp"
#include "core/state/objectives.hpp"
#include "normal/army_plan.hpp"
#include "normal/charge.hpp"
#include "normal/move_score.hpp"
#include "normal/objectives.hpp"
#include "normal/value.hpp"
#include "session.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::ai;
using namespace wh40k::ai::normal;

namespace {

constexpr std::size_t kSouth = 0;
constexpr UnitId kMarines{1};

GameState fixture() {
    return load_scenario(wh40k::test::repo_root() / "tests/data/scenarios/m109_secure_24x24.json",
                         wh40k::test::repo_root());
}

// The fixture at Side A's Move Units step in battle round 1 (South controlled by Side A, not yet secured).
GameState at_move_units(GameState gs) {
    (void)start_game(gs);
    wh40k::test::play_neutral_until(gs, [](const GameState& s) { return s.flow.stage == Stage::MoveUnits; });
    EXPECT_EQ(gs.flow.stage, Stage::MoveUnits);
    return gs;
}

std::vector<Position> positions_of(const Unit& u) {
    std::vector<Position> out;
    for (const Model& m : u.models) out.push_back(m.position);
    return out;
}

// One area by hand: the enemy's level at the end of its next turn is `reach` for certain, its level now `now`.
ObjectiveOutlook one_area(int now, int reach, bool ours, bool theirs) {
    ObjectiveOutlook o;
    o.next.ours = ours;
    o.next.theirs = theirs;
    AreaOutlook a;
    a.index = kSouth;
    a.value_us = 1.0;
    a.value_them = 1.0;
    a.them_now = now;
    a.reach.add(reach, 1.0);
    o.areas.push_back(a);
    return o;
}

GameRecord play(const GameState& scenario, std::uint64_t seed, const BotConfig& bot,
                wh40k::client::GameSession* out = nullptr) {
    wh40k::client::GameSession session = wh40k::client::GameSession::new_game(
        scenario, seed, {true, true}, {!bot.plays_stratagems(), !bot.plays_stratagems()});
    const GameRecord record = play_bot_session(session, bot, bot);
    if (out != nullptr) *out = session;
    return record;
}

}  // namespace

TEST(M109_Terms, OurSecuredObjectiveHoldsOnEqualLevelsOnlyWithTheKey) {
    GameState gs = at_move_units(fixture());
    const Unit& us = *gs.find_unit(kMarines);
    const int oc = level_of_control(gs, gs.mission->objectives[kSouth])[0];
    ASSERT_GT(oc, 0);
    // The enemy matches our level for certain: unsecured, a tie loses it (14.02).
    ObjectiveOutlook o = one_area(0, oc, true, false);
    EXPECT_EQ(objective_terms(o, gs, us, positions_of(us), 1.0).score, 0.0);
    gs.mission->objectives[kSouth].secured_by = Side::A;
    EXPECT_EQ(objective_terms(o, gs, us, positions_of(us), 1.0).score, 0.0);  // the key off: as at M108
    o.secured = true;
    EXPECT_DOUBLE_EQ(objective_terms(o, gs, us, positions_of(us), 1.0).score, 1.0);  // 14.03: a tie keeps it
}

TEST(M109_Terms, AnEnemySecuredObjectiveIsDeniedOnlyByAGreaterLevel) {
    GameState gs = at_move_units(fixture());
    const Unit& us = *gs.find_unit(kMarines);
    gs.mission->objectives[kSouth].controller = Side::B;
    gs.mission->objectives[kSouth].secured_by = Side::B;
    // Nobody of theirs there: unsecured nothing to deny; secured, our unit there takes it back.
    ObjectiveOutlook o = one_area(0, 0, false, true);
    EXPECT_EQ(objective_terms(o, gs, us, positions_of(us), 1.0).deny, 0.0);
    o.secured = true;
    EXPECT_DOUBLE_EQ(objective_terms(o, gs, us, positions_of(us), 1.0).deny, 1.0);
    // Their level equal to ours: unsecured we would deny it; secured it stays theirs.
    const int oc = level_of_control(gs, gs.mission->objectives[kSouth])[0];
    ObjectiveOutlook tie = one_area(oc, 0, false, true);
    EXPECT_DOUBLE_EQ(objective_terms(tie, gs, us, positions_of(us), 1.0).deny, 1.0);
    tie.secured = true;
    EXPECT_EQ(objective_terms(tie, gs, us, positions_of(us), 1.0).deny, 0.0);
}

TEST(M109_Terms, AUnitWithAMovementPhaseRuleCountsWhatItWillControlAsSecured) {
    GameState gs = at_move_units(fixture());
    const Unit& us = *gs.find_unit(kMarines);
    const std::optional<ObjectiveOutlook> o = objective_outlook(gs, us, no_plan(gs, Side::A), turns_left(gs), 1.0);
    ASSERT_TRUE(o);
    EXPECT_TRUE(o->we_secure);  // BATTLELINE: Test Hold at the end of this Movement phase
    EXPECT_FALSE(o->secured);   // set only by the move score with the key
    GameState none = gs;
    none.secure_rules.clear();
    EXPECT_FALSE(objective_outlook(none, *none.find_unit(kMarines), no_plan(none, Side::A), turns_left(none), 1.0)->we_secure);
    // With the key: an enemy tie at their next turn's end no longer takes it.
    const int oc = level_of_control(gs, gs.mission->objectives[kSouth])[0];
    ObjectiveOutlook hand = one_area(0, oc, true, false);
    hand.we_secure = true;
    EXPECT_EQ(objective_terms(hand, gs, us, positions_of(us), 1.0).score, 0.0);
    hand.secured = true;
    EXPECT_DOUBLE_EQ(objective_terms(hand, gs, us, positions_of(us), 1.0).score, 1.0);
}

TEST(M109_Weights, TheKeyAndItsDefault) {
    EXPECT_EQ(MoveWeights{}.secured, 0.0);  // D-111: not measured better (part 7), so off
}

TEST(M109_Games, TheFixturesPlayCleanAndTheKeyChangesNothingWithoutRules) {
    BotConfig on;
    on.move.secured = 1.0;
    GameState without = fixture();
    without.secure_rules.clear();
    for (std::uint64_t seed = 1; seed <= 2; ++seed) {
        const GameRecord r = play(fixture(), seed, on);
        EXPECT_TRUE(r.finished) << "seed " << seed;
        EXPECT_EQ(r.rejected, 0u) << "seed " << seed;
        EXPECT_EQ(r.fallbacks, 0u) << "seed " << seed;
        wh40k::client::GameSession a = wh40k::client::GameSession::new_game(without, seed);
        wh40k::client::GameSession b = wh40k::client::GameSession::new_game(without, seed);
        const GameRecord ra = play(without, seed, on, &a);
        const GameRecord rb = play(without, seed, BotConfig{}, &b);
        EXPECT_EQ(ra.steps, rb.steps) << "seed " << seed;
        EXPECT_EQ(a.history(), b.history()) << "seed " << seed;
    }
}
