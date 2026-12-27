// D-181 (the clarity batch, playtest 2026-12-20): the board and the flow. Deploying in ranks (item 2), the objective's
// levels of control on the mission pack (item 7), the bot's phase notice (item 5), the end-of-round summary (item 9),
// the battlefield's centre (item 20), why a unit can't shoot (item 15), the attack batch's button by its weapon
// (item 17) and the roll-off's winner (item 1).

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "action_text.hpp"
#include "core/data/scenario_loader.hpp"
#include "core/engine/engine.hpp"
#include "core/state/mission_pack.hpp"
#include "battlefield_view.hpp"
#include "deploy_plan.hpp"
#include "dice_cards.hpp"
#include "mission_view.hpp"
#include "phase_track.hpp"
#include "session.hpp"
#include "support/army_fixtures.hpp"
#include "support/engine_helpers.hpp"
#include "support/monster_fixtures.hpp"
#include "terrain_view.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::client;
using wh40k::test::repo_root;
namespace mf = wh40k::test::monsters;

namespace {

bool contains(const std::string& s, const std::string& part) { return s.find(part) != std::string::npos; }

GameState stock_battle(Side first) {
    return wh40k::test::custom_battle(wh40k::test::stock_army(wh40k::test::csm()),
                                      wh40k::test::stock_army(wh40k::test::tyranids()), first,
                                      DeploymentMode::Hand);
}

GameState mission_pack_started() {
    GameState gs = load_scenario(repo_root() / "tests/data/scenarios/m128_secondaries.json", repo_root());
    std::vector<LogEntry> log;
    log.push_back(LogEntry{"start", start_game(gs)});
    return gs;
}

}  // namespace

TEST(D181_Ranks, TheUnitIsSetOutInRowsRoundItsCentre) {
    GameState gs = stock_battle(Side::B);
    start_game(gs);
    DeployPlan plan = DeployPlan::start(gs, UnitId{3}).value();  // 10 Chaos Terminators
    const Position c = plan.centre();
    plan.arrange_in_ranks(2, wh40k::test::in(0.25f), true);
    ASSERT_EQ(plan.models().size(), 10u);
    std::vector<float> ys;
    for (const DeployPlan::Placed& m : plan.models()) {
        if (std::none_of(ys.begin(), ys.end(), [&](float y) { return std::fabs(y - m.position.y) < 0.01f; })) {
            ys.push_back(m.position.y);
        }
    }
    EXPECT_EQ(ys.size(), 2u);  // two ranks
    EXPECT_NEAR(plan.centre().x, c.x, 0.1f);
    EXPECT_NEAR(plan.centre().y, c.y, 0.1f);
    // The front rank is the first five models, on the +y side (the front facing north).
    EXPECT_GT(plan.models()[0].position.y, plan.models()[9].position.y);
    // No two bases overlap.
    for (std::size_t i = 0; i < plan.models().size(); ++i) {
        for (std::size_t j = i + 1; j < plan.models().size(); ++j) {
            const auto& a = plan.models()[i];
            const auto& b = plan.models()[j];
            const float d = std::hypot(a.position.x - b.position.x, a.position.y - b.position.y);
            EXPECT_GT(d, (a.base.diameter_mm + b.base.diameter_mm) * 0.5f) << i << " " << j;
        }
    }
    // One rank: a single row.
    plan.arrange_in_ranks(1, wh40k::test::in(0.25f), true);
    for (const DeployPlan::Placed& m : plan.models()) EXPECT_NEAR(m.position.y, plan.models()[0].position.y, 0.01f);
}

TEST(D181_Ranks, AFrontToTheEastOrWestSetsTheRanksAlongX) {
    GameState gs = stock_battle(Side::B);
    start_game(gs);
    DeployPlan plan = DeployPlan::start(gs, UnitId{3}).value();  // 10 Chaos Terminators
    const Position c = plan.centre();
    // A zone on the west edge: the ranks stand one behind the other along x, the front to the east.
    plan.arrange_in_ranks(2, wh40k::test::in(0.25f), BattlefieldEdge::West);
    std::vector<float> xs;
    for (const DeployPlan::Placed& m : plan.models()) {
        if (std::none_of(xs.begin(), xs.end(), [&](float x) { return std::fabs(x - m.position.x) < 0.01f; })) {
            xs.push_back(m.position.x);
        }
    }
    EXPECT_EQ(xs.size(), 2u);  // two ranks, each a column
    EXPECT_GT(plan.models()[0].position.x, plan.models()[9].position.x);
    EXPECT_NEAR(plan.centre().x, c.x, 0.1f);
    EXPECT_NEAR(plan.centre().y, c.y, 0.1f);
    DeployPlan east = plan;
    east.arrange_in_ranks(2, wh40k::test::in(0.25f), BattlefieldEdge::East);
    EXPECT_LT(east.models()[0].position.x, east.models()[9].position.x);
    // From the south or the north edge it is as the bool form has it, wherever in the zone the unit is.
    for (const BattlefieldEdge home : {BattlefieldEdge::South, BattlefieldEdge::North}) {
        DeployPlan by_edge = plan;
        by_edge.arrange_in_ranks(2, wh40k::test::in(0.25f), home);
        DeployPlan by_bool = plan;
        by_bool.arrange_in_ranks(2, wh40k::test::in(0.25f), home == BattlefieldEdge::South);
        EXPECT_EQ(by_edge.models(), by_bool.models());
    }
}

// Codex's review of PR 133: four ranks of ten models are four nonempty rows (3, 3, 2, 2), round the unit's centre, and
// pressing the same button again leaves the unit where it is.
TEST(D181_Ranks, EveryRequestedRankHasModelsAndRepeatingItDoesNotMoveTheUnit) {
    GameState gs = stock_battle(Side::B);
    start_game(gs);
    DeployPlan plan = DeployPlan::start(gs, UnitId{3}).value();  // 10 Chaos Terminators
    const Position c = plan.centre();
    plan.arrange_in_ranks(4, wh40k::test::in(0.25f), true);
    std::vector<std::pair<float, int>> rows;
    for (const DeployPlan::Placed& m : plan.models()) {
        auto it = std::find_if(rows.begin(), rows.end(),
                               [&](const std::pair<float, int>& r) { return std::fabs(r.first - m.position.y) < 0.01f; });
        if (it == rows.end()) {
            rows.emplace_back(m.position.y, 1);
        } else {
            ++it->second;
        }
    }
    ASSERT_EQ(rows.size(), 4u);
    EXPECT_EQ(rows[0].second, 3);
    EXPECT_EQ(rows[1].second, 3);
    EXPECT_EQ(rows[2].second, 2);
    EXPECT_EQ(rows[3].second, 2);
    EXPECT_NEAR(plan.centre().x, c.x, 0.1f);
    EXPECT_NEAR(plan.centre().y, c.y, 0.1f);
    const std::vector<DeployPlan::Placed> once = plan.models();
    plan.arrange_in_ranks(4, wh40k::test::in(0.25f), true);
    for (std::size_t i = 0; i < once.size(); ++i) {
        EXPECT_NEAR(plan.models()[i].position.x, once[i].position.x, 0.01f);
        EXPECT_NEAR(plan.models()[i].position.y, once[i].position.y, 0.01f);
    }
}

TEST(D181_RoundSummary, AUnitDestroyedThisRoundIsListedAsLost) {
    GameState gs = mf::at_side_a_shooting();
    const RoundSnapshot start = round_snapshot(gs);
    // A destroyed unit keeps its entry in GameState::units with no models left.
    const auto victim = std::find_if(gs.units.begin(), gs.units.end(), [](const Unit& u) { return u.side == Side::B; });
    ASSERT_NE(victim, gs.units.end());
    victim->models.clear();
    const RoundSummary s = round_summary(start, gs);
    ASSERT_EQ(s.units_lost[1].size(), 1u);
    EXPECT_TRUE(s.units_lost[0].empty());
    // And a snapshot taken once it is destroyed doesn't list it again.
    const RoundSnapshot later = round_snapshot(gs);
    EXPECT_TRUE(round_summary(later, gs).units_lost[1].empty());
}

TEST(D181_Objectives, OnTheMissionPackTheLabelShowsEachSidesControl) {
    const GameState gs = mission_pack_started();
    ASSERT_TRUE(is_mission_pack(gs));
    const std::vector<ObjectiveMark> marks = objective_marks(gs);
    ASSERT_FALSE(marks.empty());
    for (const ObjectiveMark& m : marks) EXPECT_TRUE(contains(m.label, "  OC ")) << m.label;
    // Elsewhere the VP per side, as before.
    const GameState house = mf::at_side_a_shooting();
    for (const ObjectiveMark& m : objective_marks(house)) EXPECT_FALSE(contains(m.label, "OC")) << m.label;
}

TEST(D181_PhaseNotice, TheBotsPhaseSaysWhatTheyMayBeAskedToDo) {
    const GameState gs = mf::at_side_a_shooting();
    const std::optional<PhaseNotice> n = phase_notice(gs, Side::A);
    ASSERT_TRUE(n.has_value());
    EXPECT_TRUE(contains(n->title, "Shooting phase")) << n->title;
    EXPECT_TRUE(contains(n->body, "save")) << n->body;
    GameState before = stock_battle(Side::A);
    EXPECT_FALSE(phase_notice(before, Side::A).has_value());  // not in a battle round
}

TEST(D181_RoundSummary, VpUnitsLostAndObjectivesPerSide) {
    GameState gs = mf::at_side_a_shooting();
    const RoundSnapshot start = round_snapshot(gs);
    EXPECT_EQ(start.battle_round, gs.flow.battle_round);
    EXPECT_FALSE(start.units[0].empty());
    EXPECT_FALSE(start.units[1].empty());
    // A unit gone since the start is listed as lost; nothing else changed.
    RoundSnapshot earlier = start;
    earlier.units[1].push_back({UnitId{999}, "Lost Squad"});
    const RoundSummary s = round_summary(earlier, gs);
    ASSERT_EQ(s.units_lost[1].size(), 1u);
    EXPECT_EQ(s.units_lost[1][0], "Lost Squad");
    EXPECT_TRUE(s.units_lost[0].empty());
    EXPECT_EQ(s.vp_scored[0], 0);
    EXPECT_EQ(s.vp_scored[1], 0);
}

// Codex's review of PR 133: VP scored once the next battle round started (its first Command phase, reached by the
// action that ended the round) are the next round's, not the summary's.
TEST(D181_RoundSummary, VpScoredAfterTheNextRoundStartedAreLeftOut) {
    std::vector<LogEntry> log;
    log.push_back(LogEntry{"round 1", {event::BattleRoundStarted{1}, event::VictoryPointsScored{Side::A, 0, "1", 5, 5}}});
    log.push_back(LogEntry{"end of round 1",
                           {event::VictoryPointsScored{Side::B, 0, "1", 3, 3}, event::BattleRoundEnded{1},
                            event::BattleRoundStarted{2}, event::VictoryPointsScored{Side::A, 1, "2", 4, 9}}});
    const std::array<int, 2> next = vp_since_round_started(log, 2);
    EXPECT_EQ(next[0], 4);
    EXPECT_EQ(next[1], 0);
    const std::array<int, 2> first = vp_since_round_started(log, 1);
    EXPECT_EQ(first[0], 9);
    EXPECT_EQ(first[1], 3);
    EXPECT_EQ(vp_since_round_started(log, 3), (std::array<int, 2>{}));
    // And the summary subtracts them from the totals it reports.
    GameState gs = mission_pack_started();
    const RoundSnapshot start = round_snapshot(gs);
    const RoundSummary s = round_summary(start, gs, {2, 1});
    EXPECT_EQ(s.vp_scored[0], -2);
    EXPECT_EQ(s.vp_scored[1], -1);
    EXPECT_EQ(s.vp_total[0], start.vp[0] - 2);
}

TEST(D181_Centre, TheCentreIsTheBattlefieldsMiddle) {
    const GameState gs = mission_pack_started();
    const CentreMarks c = centre_marks(gs);
    EXPECT_NEAR(c.centre.x, gs.battlefield.width_mm * 0.5f, 0.01f);
    EXPECT_NEAR(c.centre.y, gs.battlefield.depth_mm * 0.5f, 0.01f);
    EXPECT_TRUE(std::is_sorted(c.radii_mm.begin(), c.radii_mm.end()));
}

TEST(D181_CantShoot, AUnitThatHasShotSaysSo) {
    GameState gs = mf::at_side_a_shooting();
    EXPECT_FALSE(shooter_refusal_text(gs, gs.units[mf::kHavocs].id).has_value());
    ScriptedDice dice{1, 1, 1, 1};
    std::vector<ShotDeclaration> shots;
    for (std::size_t i = 1; i < gs.units[mf::kHavocs].models.size(); ++i) {
        shots.push_back(ShotDeclaration{gs.units[mf::kHavocs].models[i].id, 0, 0, gs.units[mf::kTyrant].id});
    }
    apply_action(gs, Side::A, action::Shoot{gs.units[mf::kHavocs].id, ShootingType::Normal, shots}, dice);
    const std::optional<std::string> why = shooter_refusal_text(gs, gs.units[mf::kHavocs].id);
    ASSERT_TRUE(why.has_value());
    EXPECT_FALSE(why->empty());
    EXPECT_FALSE(contains(*why, "10.0")) << *why;  // no rule codes
    EXPECT_FALSE(contains(*why, "unit 5")) << *why;  // the unit by name
}

TEST(D181_RollOff, TheResultCardNamesTheWinner) {
    GameState gs = load_scenario(repo_root() / "tests/data/scenarios/m128_secondaries.json", repo_root());
    std::vector<LogEntry> log{LogEntry{"start", start_game_paced(gs)}};
    ScriptedDice dice{6, 2};
    while (roll_pending(gs)) {
        const auto& d = std::get<decision::RollDice>(gs.pending->kind);
        const Side who = gs.pending->side;
        log.push_back(LogEntry{"roll", apply_action_paced(gs, who, action::RollDice{d.roll, d.unit}, dice)});
        if (std::holds_alternative<decision::ChooseAttacker>(gs.pending->kind)) break;
    }
    const std::vector<DiceCard> cards = dice_cards(gs, log, 0);
    const auto it = std::find_if(cards.begin(), cards.end(), [](const DiceCard& c) { return c.title == "Roll-off result"; });
    ASSERT_NE(it, cards.end());
    ASSERT_TRUE(it->verdict.has_value());
    EXPECT_TRUE(*it->verdict);
    EXPECT_TRUE(contains(it->result, gs.side(Side::A).name + " won")) << it->result;
}

// D-281: before battle round 1 the header says so (no "Battle round 0", nobody's turn), the roll-off's verdict names the
// winner, the roles' answer names the armies, and the board's role labels do too.
TEST(D281_BeforeTheBattle, TheRollOffsAreNobodysTurn) {
    GameState gs = load_scenario(repo_root() / "tests/data/scenarios/m128_secondaries.json", repo_root());
    std::vector<LogEntry> log{LogEntry{"start", start_game_paced(gs)}};
    ASSERT_EQ(gs.flow.battle_round, 0);
    const PhaseTrack t = phase_track(gs);
    EXPECT_TRUE(t.before_battle);
    EXPECT_FALSE(t.turn.has_value());
    EXPECT_FALSE(contains(round_text(t), "round 0")) << round_text(t);
    EXPECT_TRUE(contains(round_text(t), "Before the battle")) << round_text(t);
    EXPECT_FALSE(contains(t.step, " Of ")) << t.step;

    ScriptedDice dice{6, 2};
    while (roll_pending(gs)) {
        const auto& d = std::get<decision::RollDice>(gs.pending->kind);
        const Side who = gs.pending->side;
        log.push_back(LogEntry{"roll", apply_action_paced(gs, who, action::RollDice{d.roll, d.unit}, dice)});
        if (std::holds_alternative<decision::ChooseAttacker>(gs.pending->kind)) break;
    }
    ASSERT_TRUE(gs.pending && std::holds_alternative<decision::ChooseAttacker>(gs.pending->kind));
    const std::vector<DiceCard> cards = dice_cards(gs, log, 0);
    const auto it = std::find_if(cards.begin(), cards.end(), [](const DiceCard& c) { return c.title == "Roll-off result"; });
    ASSERT_NE(it, cards.end());
    EXPECT_EQ(it->verdict_text, "Winner: " + gs.side(Side::A).name);

    gs.sides[0].name = "Space Marines";
    gs.sides[1].name = "Tyranids";
    EXPECT_EQ(action_label(gs, GameAction{action::ChooseAttacker{Side::B}}),
              "Attacker: Tyranids (Side B); Defender: Space Marines (Side A)");
    apply_action(gs, Side::A, action::ChooseAttacker{Side::B}, dice);
    const std::vector<RoleLabel> labels = role_labels(gs);
    ASSERT_EQ(labels.size(), 2u);
    EXPECT_EQ(labels[0].text, "Attacker: Tyranids");
    EXPECT_EQ(labels[1].text, "Defender: Space Marines");

    GameState start = gs;
    start.flow.stage = Stage::StartOfBattleRound;
    EXPECT_TRUE(contains(phase_track(start).step, "Start of Battle Round")) << phase_track(start).step;
}
