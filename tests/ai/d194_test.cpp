// D-194 (the user's ask of 2026-12-24: ranks look better than a really long line): the move score's shape term
// (MoveWeights::ranks, normal::line_share), the two-rank candidates it adds, and the arena's count of units in a line.

#include <gtest/gtest.h>

#include <string>
#include <variant>
#include <vector>

#include "analysis/odds.hpp"
#include "arena.hpp"
#include "core/engine/engine.hpp"
#include "core/geometry/terrain_shape.hpp"
#include "core/state/queries.hpp"
#include "normal/formation_shape.hpp"
#include "normal/move_score.hpp"
#include "normal/movement.hpp"
#include "test_helpers.hpp"

using namespace wh40k;
using namespace wh40k::core;
using namespace wh40k::ai;
using wh40k::test::at;
using wh40k::test::in;

namespace {

Base round_base(float mm) {
    Base b;
    b.shape = BaseShape::Round;
    b.diameter_mm = mm;
    return b;
}

// `n` models on 32 mm bases in `ranks` ranks along x, 1.3" apart (in coherency), the first rank at y = 10".
std::vector<Position> block(int n, int ranks) {
    std::vector<Position> out;
    const int per = (n + ranks - 1) / ranks;
    for (int i = 0; i < n; ++i) out.push_back(at(10.0f + 1.3f * static_cast<float>(i % per), 10.0f - 1.3f * (i / per)));
    return out;
}

// The V1 scenario at its first MoveUnits decision, a unit of five models or more starting a Normal move.
GameState termagants_moving() {
    GameState gs = wh40k::test::load_v1_scenario();
    start_game(gs);
    while (!(gs.pending && std::holds_alternative<decision::MoveUnits>(gs.pending->kind))) {
        const Side side = gs.pending.value().side;
        apply_action(gs, side, legal_actions(gs, side).front());
    }
    const Side side = gs.pending->side;
    for (const GameAction& a : legal_actions(gs, side)) {
        const auto* sm = std::get_if<action::StartMove>(&a);
        if (sm == nullptr || sm->move_type != MoveType::Normal) continue;
        const Unit* u = gs.find_unit(sm->unit);
        if (u != nullptr && u->models.size() >= normal::kShapeMinModels) {
            apply_action(gs, side, a);
            return gs;
        }
    }
    return gs;
}

}  // namespace

TEST(D194_LineShare, OneLongLineIsOneAndTwoRanksOrDeeperAreZero) {
    const std::vector<Base> bases(10, round_base(32.0f));
    // Each facing straight north of the block's centroid.
    EXPECT_NEAR(normal::line_share(block(10, 1), bases, at(10.0f + 1.3f * 4.5f, 30.0f)), 1.0, 1e-3);
    EXPECT_NEAR(normal::line_share(block(10, 2), bases, at(10.0f + 1.3f * 2.0f, 30.0f)), 0.0, 1e-3);
    EXPECT_DOUBLE_EQ(normal::line_share(block(10, 3), bases, at(10.0f + 1.3f * 1.5f, 30.0f)), 0.0);
    // Facing along the line (the enemy off its end): no frontage at all.
    EXPECT_DOUBLE_EQ(normal::line_share(block(10, 1), bases, at(40.0f, 10.0f)), 0.0);
}

TEST(D194_LineShare, FewerThanFiveModelsHaveNoShape) {
    const std::vector<Base> bases(4, round_base(32.0f));
    EXPECT_DOUBLE_EQ(normal::line_share(block(4, 1), bases, at(12.0f, 30.0f)), 0.0);
}

TEST(D194_LineShare, ModelsStandingWiderApartAreMeasuredAtTheirOwnSpacing) {
    // Ten models 2" apart edge to edge (3.26" centre to centre): one rank is still a line, two ranks still two ranks.
    const std::vector<Base> bases(10, round_base(32.0f));
    std::vector<Position> line;
    std::vector<Position> ranks;
    for (int i = 0; i < 10; ++i) {
        line.push_back(at(2.0f + 3.26f * static_cast<float>(i), 10.0f));
        ranks.push_back(at(2.0f + 3.26f * static_cast<float>(i % 5), 10.0f - 3.26f * static_cast<float>(i / 5)));
    }
    EXPECT_NEAR(normal::line_share(line, bases, at(2.0f + 3.26f * 4.5f, 30.0f)), 1.0, 1e-3);
    EXPECT_NEAR(normal::line_share(ranks, bases, at(2.0f + 3.26f * 2.0f, 30.0f)), 0.0, 1e-3);
}

TEST(D194_LineShare, RanksCloserTogetherThanTheirFilesAreStillTwoRanks) {
    // Two ranks of five, 3" apart within a rank and 1.3" between the ranks (the self-review's case).
    const std::vector<Base> bases(10, round_base(32.0f));
    std::vector<Position> ranks;
    for (int i = 0; i < 10; ++i) ranks.push_back(at(2.0f + 3.0f * static_cast<float>(i % 5), 10.0f - 1.3f * (i / 5)));
    EXPECT_NEAR(normal::line_share(ranks, bases, at(8.0f, 30.0f)), 0.0, 1e-3);
}

TEST(D194_LineShare, AShapeWiderThanALineIsCapped) {
    // Two clumps far apart: wider than the five abreast at their own spacing.
    const std::vector<Base> bases(6, round_base(32.0f));
    const std::vector<Position> clumps{at(2, 10), at(3.3f, 10), at(2, 11.3f), at(30, 10), at(31.3f, 10), at(30, 11.3f)};
    EXPECT_DOUBLE_EQ(normal::line_share(clumps, bases, at(16.0f, 30.0f)), 1.5);
}

TEST(D194_ShapeTerm, ALineCostsRanksAndTwoRanksNothing) {
    const GameState gs = termagants_moving();
    ASSERT_TRUE(gs.flow.move.has_value());
    const UnitId unit = gs.flow.move->unit;
    const Unit* u = gs.find_unit(unit);
    ASSERT_NE(u, nullptr);
    ASSERT_GE(u->models.size(), normal::kShapeMinModels);
    std::vector<normal::MoveCandidate> line;
    std::vector<normal::MoveCandidate> ranks;
    for (const normal::MoveCandidate& c : normal::move_candidates(gs)) {
        if (c.label.rfind("into line abreast", 0) == 0) line.push_back(c);
        if (c.label.rfind("into two ranks", 0) == 0) ranks.push_back(c);
    }
    ASSERT_FALSE(line.empty());
    ASSERT_FALSE(ranks.empty());
    analysis::OddsCache cache;
    normal::MoveWeights off;
    off.ranks = 0.0;
    const normal::MoveWeights on;  // the default
    ASSERT_GT(on.ranks, 0.0);
    normal::MoveScoreContext ctx_off(cache, gs, unit, off);
    normal::MoveScoreContext ctx_on(cache, gs, unit, on);
    const normal::PlannedEnd l{MoveType::Normal, line.front().ends, line.front().longest_mm};
    const normal::PlannedEnd r{MoveType::Normal, ranks.front().ends, ranks.front().longest_mm};
    const normal::MoveScore l_off = normal::score_move_plan(ctx_off, l);
    const normal::MoveScore l_on = normal::score_move_plan(ctx_on, l);
    const normal::MoveScore r_on = normal::score_move_plan(ctx_on, r);
    EXPECT_DOUBLE_EQ(l_off.shape, 0.0);
    EXPECT_LT(l_on.shape, -0.5 * on.ranks);
    EXPECT_GE(l_on.shape, -1.5 * on.ranks);
    EXPECT_NEAR(l_on.total, l_off.total + l_on.shape, 1e-12);
    EXPECT_DOUBLE_EQ(r_on.shape, 0.0);
}

TEST(D194_Candidates, RankSpotsAddTwoRanksInTerrainAndChangeNothingWhenOff) {
    GameState gs = termagants_moving();
    ASSERT_TRUE(gs.flow.move.has_value());
    const Unit* u = gs.find_unit(gs.flow.move->unit);
    ASSERT_NE(u, nullptr);
    Position c{0.0f, 0.0f, 0.0f};
    for (const Model& m : u->models) {
        c.x += m.position.x / static_cast<float>(u->models.size());
        c.y += m.position.y / static_cast<float>(u->models.size());
    }
    // A ruin 8" by 6" with a Dense wall, centred 6" from the unit towards the battlefield's middle.
    const float dir = c.y < 0.5f * gs.battlefield.depth_mm ? 1.0f : -1.0f;
    const float cx = c.x;
    const float cy = c.y + dir * in(6.0f);
    TerrainFeature wall;
    wall.name = "Ruin wall";
    wall.category = TerrainCategory::Dense;
    wall.height_mm = in(5);
    wall.shape = polygon_shape({Position{cx - in(3), cy - in(0.25f), 0}, Position{cx + in(3), cy - in(0.25f), 0},
                                        Position{cx + in(3), cy + in(0.25f), 0}, Position{cx - in(3), cy + in(0.25f), 0}});
    TerrainArea ruin;
    ruin.name = "Ruin";
    ruin.shape = polygon_shape({Position{cx - in(4), cy - in(3), 0}, Position{cx + in(4), cy - in(3), 0},
                                        Position{cx + in(4), cy + in(3), 0}, Position{cx - in(4), cy + in(3), 0}});
    ruin.features.push_back(wall);
    gs.terrain.push_back(ruin);
    const std::vector<normal::MoveCandidate> before = normal::move_candidates(gs, nullptr, false, true);
    const std::vector<normal::MoveCandidate> off = normal::move_candidates(gs, nullptr, false, true, false);
    ASSERT_EQ(before.size(), off.size());
    for (std::size_t i = 0; i < off.size(); ++i) EXPECT_EQ(before[i].label, off[i].label);
    const std::vector<normal::MoveCandidate> on = normal::move_candidates(gs, nullptr, false, true, true);
    EXPECT_GT(on.size(), off.size());
    bool ranks_in_cover = false;
    for (const normal::MoveCandidate& m : on) {
        if (m.label.find("Ruin, into two ranks") != std::string::npos) ranks_in_cover = true;
    }
    EXPECT_TRUE(ranks_in_cover);
}

TEST(D194_Arena, TheSummaryCountsUnitsInALine) {
    const GameState scenario = wh40k::test::load_v1_scenario();
    const ArenaResult r = run_arena(scenario, 2, 1, BotConfig{}, BotConfig{});
    EXPECT_TRUE(r.clean()) << format_arena(r, scenario);
    EXPECT_NE(format_arena(r, scenario).find("units in a line at their turn's end (D-194)"), std::string::npos);
}
