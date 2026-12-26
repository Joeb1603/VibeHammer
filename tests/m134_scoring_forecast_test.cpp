// M134 (D-136): the read-only scoring forecast (core/rules/scoring_forecast.hpp) the bot values objectives with in a
// mission-pack game: the scorings after a turn, the VP a side's cards would score there, and each objective's worth.
// On the M123 fixture (Hammer and Anvil, Side A first) with one card, Battlefield Dominance (Take and Hold), for Side A,
// and on the house mission (D-084).

#include <gtest/gtest.h>

#include <initializer_list>
#include <optional>
#include <utility>
#include <vector>

#include "core/data/primary_cards.hpp"
#include "core/data/scenario_loader.hpp"
#include "core/rules/scoring.hpp"
#include "core/rules/scoring_forecast.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using wh40k::test::repo_root;

namespace {

constexpr std::size_t kCentre = 0;  // the fixture's central objective
constexpr std::size_t kAHome = 1;   // Side A's home objective
constexpr std::size_t kBHome = 2;   // Side B's home objective

// The M123 fixture in battle round 1, Side A's turn, with Battlefield Dominance as Side A's only card.
GameState dominance() {
    GameState gs = load_scenario(repo_root() / "tests/data/scenarios/m123_primaries_44x60.json", repo_root());
    gs.mission->cards.clear();
    attach_primary_card(gs, load_primary_card(repo_root() / "data/missions/primaries/take_and_hold/battlefield_dominance.json",
                                              Side::A));
    gs.flow.battle_round = 1;
    gs.flow.turn_in_round = 0;
    gs.first_turn = Side::A;
    for (ObjectiveArea& o : gs.mission->objectives) o.controller.reset();
    return gs;
}

void control(GameState& gs, std::initializer_list<std::pair<std::size_t, Side>> now) {
    for (ObjectiveArea& o : gs.mission->objectives) o.controller.reset();
    for (const auto& [o, s] : now) gs.mission->objectives[o].controller = s;
}

}  // namespace

TEST(D136_Forecast, TheScoringsAfterEachTurn) {
    const GameState gs = dominance();
    using P = ScoringPoint;
    using M = ScoringMoment;
    // The first player's turn: its End of Turn step, then the second player's Command phase in the same round.
    EXPECT_EQ(scorings_after_turn(gs, Side::A, 1),
              (std::vector<P>{{M::EndOfTurn, Side::A, 1}, {M::StartOfCommandPhase, Side::B, 1},
                              {M::EndOfCommandPhase, Side::B, 1}}));
    // The second player's: then the first player's Command phase in the next round.
    EXPECT_EQ(scorings_after_turn(gs, Side::B, 1),
              (std::vector<P>{{M::EndOfTurn, Side::B, 1}, {M::StartOfCommandPhase, Side::A, 2},
                              {M::EndOfCommandPhase, Side::A, 2}}));
    // The last battle round's second turn: the end of the round and of the battle.
    EXPECT_EQ(scorings_after_turn(gs, Side::B, 5),
              (std::vector<P>{{M::EndOfTurn, Side::B, 5}, {M::EndOfLastRound, Side::B, 5}, {M::EndOfBattle, Side::B, 5}}));
    EXPECT_EQ(scorings_after_turn(gs, Side::A, 5).size(), 3u);
    EXPECT_TRUE(scorings_after_turn(gs, Side::A, 0).empty());
    EXPECT_TRUE(scorings_after_turn(gs, Side::B, 6).empty());
}

TEST(D136_Forecast, BlockDueInAGivenBattleRoundIsBlockDueThen) {
    GameState gs = dominance();
    const ScoringCard& card = gs.mission->cards.front();
    for (int round = 1; round <= 5; ++round) {
        GameState at = gs;
        at.flow.battle_round = round;
        for (const ScoringBlock& b : card.blocks) {
            for (const ScoringMoment m : {ScoringMoment::EndOfTurn, ScoringMoment::EndOfCommandPhase,
                                          ScoringMoment::EndOfLastRound}) {
                for (const Side t : {Side::A, Side::B}) {
                    EXPECT_EQ(block_due(gs, b, Side::A, m, t, round), block_due(at, b, Side::A, m, t)) << round;
                }
            }
        }
    }
}

TEST(D136_Forecast, TheVpTheCardWouldScoreAfterThisTurnAndTheNext) {
    GameState gs = dominance();
    const std::vector<ScoringPoint> now = scorings_after_turn(gs, Side::A, 1);
    const std::vector<ScoringPoint> next = scorings_after_turn(gs, Side::B, 1);
    // Rounds 1-2, at the end of your turn: 2 VP with more objectives than the opponent.
    control(gs, {{kCentre, Side::A}, {kBHome, Side::B}});
    EXPECT_EQ(forecast_vp(gs, Side::A, now), 0);  // one each
    control(gs, {{kCentre, Side::A}, {kAHome, Side::A}});
    EXPECT_EQ(forecast_vp(gs, Side::A, now), 2);
    // Rounds 2-5, at the end of your Command phase: 3 VP per objective, then 2 VP per one that isn't your home objective
    // while you control your home objective: centre and home, 3 x 2 + 2 x 1.
    EXPECT_EQ(forecast_vp(gs, Side::A, next), 8);
    // The opponent has no card.
    EXPECT_EQ(forecast_vp(gs, Side::B, next), 0);
    // The forecast changes nothing.
    const GameState before = gs;
    (void)objective_values(gs, Side::A, next);
    EXPECT_EQ(gs, before);
}

TEST(D136_Forecast, EachObjectiveIsWorthTheVpOfControllingIt) {
    GameState gs = dominance();
    const std::vector<ScoringPoint> now = scorings_after_turn(gs, Side::A, 1);
    const std::vector<ScoringPoint> next = scorings_after_turn(gs, Side::B, 1);
    // One each: taking Side A's home objective too makes it more (2 VP).
    control(gs, {{kCentre, Side::A}, {kBHome, Side::B}});
    std::vector<int> v = objective_values(gs, Side::A, now);
    ASSERT_EQ(v.size(), gs.mission->objectives.size());
    EXPECT_EQ(v[kAHome], 2);   // two against one with it, one against one without
    EXPECT_EQ(v[kCentre], 0);  // one against one with it, none against one without: no VP either way
    EXPECT_EQ(v[kBHome], 0);   // two against none with it, one against none with nobody on it: 2 VP either way
    // After the next turn: each objective controlled adds 3 VP, and 2 more with the home objective held (centre, home).
    control(gs, {{kCentre, Side::A}, {kAHome, Side::A}});
    v = objective_values(gs, Side::A, next);
    EXPECT_EQ(v[kCentre], 5);  // 8 with it, 3 without (the home objective alone: no "then" row)
    EXPECT_EQ(v[kAHome], 5);   // 8 with it, 3 without (the centre alone: the "then" row needs the home objective)
    EXPECT_EQ(v[kBHome], 5);   // 13 with it (3 x 3 + 2 x 2), 8 without
    // Never below 0.
    for (const int x : objective_values(gs, Side::B, next)) EXPECT_EQ(x, 0);
}

TEST(D136_Forecast, TheCapsHold) {
    GameState gs = dominance();
    const std::vector<ScoringPoint> next = scorings_after_turn(gs, Side::B, 1);
    control(gs, {{kCentre, Side::A}, {kAHome, Side::A}});
    ScoringCard& card = gs.mission->cards.front();
    card.vp_by_round.assign(5, 0);
    // The card's cap.
    card.cap = 6;
    EXPECT_EQ(forecast_vp(gs, Side::A, next), 6);
    card.cap.reset();
    // The source's battle cap, with 40 VP scored already.
    gs.mission->vp_caps.primary.battle = 45;
    card.vp_by_round[0] = 40;
    EXPECT_EQ(forecast_vp(gs, Side::A, next), 5);
    // The source's battle-round cap: what was scored in the current round counts only for a point in it.
    gs.mission->vp_caps.primary.battle.reset();
    gs.mission->vp_caps.primary.round = 7;
    card.vp_by_round[0] = 3;
    EXPECT_EQ(forecast_vp(gs, Side::A, next), 7);  // the next turn's scorings are in battle round 2
    control(gs, {{kCentre, Side::A}, {kAHome, Side::A}});
    EXPECT_EQ(forecast_vp(gs, Side::A, scorings_after_turn(gs, Side::A, 1)), 2);  // 7 - 3 left this round
    card.vp_by_round[0] = 6;
    EXPECT_EQ(forecast_vp(gs, Side::A, scorings_after_turn(gs, Side::A, 1)), 1);
}

TEST(D136_Forecast, TheHouseMissionIsEachObjectivesVp) {
    // D-084: from battle round 2, at the start of your Command phase, each objective you control is worth its VP.
    GameState gs = load_scenario(repo_root() / "data/scenarios/incursion_objectives_44x60.json", repo_root());
    gs.flow.battle_round = 1;
    gs.first_turn = Side::A;
    ASSERT_FALSE(gs.mission->objectives.empty());
    for (ObjectiveArea& o : gs.mission->objectives) o.controller = Side::A;
    const std::vector<ScoringPoint> next = scorings_after_turn(gs, Side::B, 1);  // Side A's Command phase, round 2
    int total = 0;
    for (const ObjectiveArea& o : gs.mission->objectives) total += o.vp[0];
    EXPECT_EQ(forecast_vp(gs, Side::A, next), total);
    const std::vector<int> v = objective_values(gs, Side::A, next);
    for (std::size_t i = 0; i < v.size(); ++i) EXPECT_EQ(v[i], gs.mission->objectives[i].vp[0]) << i;
    // Side B's Command phase after Side A's turn: nothing in battle round 1 (first_scoring_round 2), its objectives' VP
    // from battle round 2.
    for (ObjectiveArea& o : gs.mission->objectives) o.controller = Side::B;
    int b_total = 0;
    for (const ObjectiveArea& o : gs.mission->objectives) b_total += o.vp[1];
    EXPECT_EQ(forecast_vp(gs, Side::B, scorings_after_turn(gs, Side::A, 1)), 0);
    EXPECT_EQ(forecast_vp(gs, Side::B, scorings_after_turn(gs, Side::A, 2)), b_total);
}

// D-190 (look A part 10): what destroying a unit now would add to a side's VP after the turn, for the shooting panel's
// "+N VP if it dies": Meatgrinder's 3 VP for each enemy unit destroyed this turn; nothing for one's own unit, nothing
// without a card that reads it, and the state unchanged.
TEST(D190_DestroyValue, MeatgrinderIsWorthThreeVpAUnit) {
    GameState gs = dominance();
    if (!gs.mission->state) gs.mission->state = MissionState{};
    attach_primary_card(gs, load_primary_card(repo_root() / "data/missions/primaries/purge_the_foe/meatgrinder.json",
                                              Side::A));
    // The fixture's units are set up by hand (D-081): on the battlefield for this test.
    for (Unit& u : gs.undeployed) gs.units.push_back(std::move(u));
    gs.undeployed.clear();
    std::optional<UnitId> mine;
    std::optional<UnitId> theirs;
    for (const Unit& u : gs.units) {
        if (u.side == Side::A && !mine) mine = u.id;
        if (u.side == Side::B && !theirs) theirs = u.id;
    }
    ASSERT_TRUE(mine && theirs);
    const GameState before = gs;
    EXPECT_EQ(destroy_value(gs, Side::A, *theirs, mine), 3);
    EXPECT_EQ(destroy_value(gs, Side::A, *mine, theirs), 0);
    EXPECT_EQ(gs, before);
    GameState no_card = gs;
    no_card.mission->cards.pop_back();
    EXPECT_EQ(destroy_value(no_card, Side::A, *theirs, mine), 0);
}

// D-190 (look A part 11): the objectives whose control would achieve a row: Battlefield Dominance's rows, with nothing
// controlled, are achieved by the objectives they name and by no others; the state unchanged.
TEST(D190_ObjectivesForRow, TheObjectivesWhoseControlAchievesTheRow) {
    GameState gs = dominance();
    const GameState before = gs;
    bool some = false;
    const ScoringCard& card = gs.mission->cards.front();
    for (std::size_t b = 0; b < card.blocks.size(); ++b) {
        for (std::size_t r = 0; r < card.blocks[b].rows.size(); ++r) {
            for (const std::size_t o : objectives_for_row(gs, 0, b, r)) {
                some = true;
                GameState with = gs;
                with.mission->objectives[o].controller = Side::A;
                const std::vector<RowOutcome> rows = evaluate_block(with, Side::A, card.blocks[b]);
                EXPECT_TRUE(rows[r].achieved) << b << " " << r << " " << o;
            }
        }
    }
    EXPECT_TRUE(some);
    EXPECT_EQ(gs, before);
    EXPECT_TRUE(objectives_for_row(gs, 99, 0, 0).empty());
}
