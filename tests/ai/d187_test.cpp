// D-187 (M156d, the third playtest): reading the cards beyond one objective at a time and two scorings: a set's build-up
// (set_build), the end of the battle's scorings (late_cards), and a unit that alone holds an objective worth VP kept out
// of the attack groups (keep_holders). Each is a key of MoveWeights; at 0 the bot plays as before.

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "analysis/odds.hpp"
#include "core/data/scenario_loader.hpp"
#include "core/engine/engine.hpp"
#include "core/rules/scoring_forecast.hpp"
#include "core/state/mission_pack.hpp"
#include "normal/army_plan.hpp"
#include "normal/mission_values.hpp"
#include "normal/move_score.hpp"
#include "normal/objectives.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::ai;
using namespace wh40k::ai::normal;
using wh40k::test::in;
using wh40k::test::repo_root;

namespace {

// The M128 fixture (a mission-pack game: Take and Hold against Purge the Foe), every answer neutral, at the first
// player's first Movement phase, nothing controlled.
// With `b_disposition`, side B plays that force disposition instead (so side A plays the matrix's card against it).
GameState pack_at_movement(const char* b_disposition = nullptr) {
    std::filesystem::path path = repo_root() / "tests/data/scenarios/m128_secondaries.json";
    if (b_disposition != nullptr) {
        std::ifstream in_file(path);
        nlohmann::json j = nlohmann::json::parse(in_file);
        j["mission_pack"]["dispositions"]["B"] = b_disposition;
        path = std::filesystem::temp_directory_path() / (std::string("d187_") + b_disposition + ".json");
        std::ofstream(path) << j.dump();
    }
    GameState gs = load_scenario(path, repo_root());
    (void)start_game(gs);
    wh40k::test::play_neutral_until(gs, [](const GameState& g) { return g.flow.stage == Stage::MoveUnits; }, 600);
    EXPECT_EQ(gs.flow.stage, Stage::MoveUnits);
    for (ObjectiveArea& o : gs.mission->objectives) o.controller.reset();
    return gs;
}

}  // namespace

TEST(D187_Keys, TheDefaults) {
    const MoveWeights w;
    EXPECT_EQ(w.set_build, 1.0);
    EXPECT_EQ(w.late_cards, 0.5);
    EXPECT_EQ(w.keep_holders, 1.0);
    const CardReading r = card_reading(w);
    EXPECT_EQ(r.sets, 1.0);
    EXPECT_EQ(r.late, 0.5);
    EXPECT_TRUE(r.keep_holders);
    EXPECT_EQ(r.hold_denial, w.hold_denial);
}

TEST(D187_Sets, AnObjectiveTwoOrMoreShortOfASetIsWorthItsShare) {
    // Side A plays Inescapable Dominion (Take and Hold against Priority Assets: VP for 3 or more objectives, and for 2
    // or more). With nothing held, an objective alone scores none of those rows: D-136's one objective at a time values
    // them at 0. Its share of the set is above 0 for at least one side, and never below its value alone.
    const GameState gs = pack_at_movement("priority_assets");
    ASSERT_TRUE(is_mission_pack(gs));
    const ForecastPoints p = forecast_points(gs);
    bool larger = false;
    for (const Side side : {Side::A, Side::B}) {
        const std::vector<int> alone = objective_values(gs, side, p.next);
        const std::vector<int> sets = objective_values_with_sets(gs, side, p.next, 1.0);
        ASSERT_EQ(alone.size(), sets.size());
        for (std::size_t i = 0; i < alone.size(); ++i) {
            EXPECT_GE(sets[i], alone[i]);
            larger = larger || sets[i] > alone[i];
        }
        EXPECT_EQ(objective_values_with_sets(gs, side, p.next, 0.0), alone);  // at 0: D-136
    }
    EXPECT_TRUE(larger);
}

TEST(D187_Sets, EveryPieceOfAThreeOrMoreSetCountsWithMoreObjectivesThanThree) {
    // Inescapable Dominion's "3 or more" with more objectives than 3: holding every objective but one still meets it,
    // so a piece's worth is read where it completes the set on the way up, not where the last one would.
    GameState gs = pack_at_movement("priority_assets");
    while (gs.mission->objectives.size() < 5) {  // the fixture's layout has 3: two more, each a copy moved along
        ObjectiveArea extra = gs.mission->objectives.front();
        extra.name = "Extra " + std::to_string(gs.mission->objectives.size());
        extra.centre.x += static_cast<float>(gs.mission->objectives.size()) * in(6.0f);
        gs.mission->objectives.push_back(extra);
    }
    const Side side = Side::A;
    std::vector<ScoringPoint> pts;
    for (int round = 1; round <= gs.battle_rounds && pts.empty(); ++round) {
        for (const ScoringPoint& p : scorings_after_turn(gs, side, round)) {
            GameState all = gs;
            for (ObjectiveArea& o : all.mission->objectives) o.controller = side;
            const ScoringPoint one[] = {p};
            if (forecast_vp(all, side, one) > 0) pts.push_back(p);
        }
    }
    ASSERT_FALSE(pts.empty());
    const std::vector<int> alone = objective_values(gs, side, pts);
    const std::vector<int> sets = objective_values_with_sets(gs, side, pts, 1.0);
    for (std::size_t i = 0; i < sets.size(); ++i) EXPECT_GT(sets[i], alone[i]) << "objective " << i;
}

TEST(D187_Sets, TheLastPieceIsItsValueAlone) {
    // Every objective but one held: the set is one short, its value alone already counts it.
    GameState gs = pack_at_movement();
    const ForecastPoints p = forecast_points(gs);
    const Side side = Side::A;
    for (std::size_t i = 1; i < gs.mission->objectives.size(); ++i) gs.mission->objectives[i].controller = side;
    EXPECT_EQ(objective_values_with_sets(gs, side, p.next, 1.0), objective_values(gs, side, p.next));
}

TEST(D187_Late, TheEndOfTheBattleIsReadOnlyWithTheKey) {
    const GameState gs = pack_at_movement();
    const ForecastPoints p = forecast_points(gs);
    ASSERT_FALSE(p.end.empty());  // battle round 1: neither this turn's nor the next one's scorings end the battle
    EXPECT_EQ(p.end.back().round, gs.battle_rounds);
    for (const Side side : {Side::A, Side::B}) {
        const std::vector<int> before = area_vps(gs, side, true);
        CardReading late;
        late.late = 0.5;
        const std::vector<int> after = area_vps(gs, side, true, late);
        ASSERT_EQ(before.size(), after.size());
        for (std::size_t i = 0; i < before.size(); ++i) EXPECT_GE(after[i], before[i]);
        EXPECT_EQ(area_vps(gs, side, true, CardReading{}), before);
    }
}

TEST(D187_KeepHolders, AUnitAloneOnAnObjectiveWorthVpJoinsNoAttackGroup) {
    GameState gs = pack_at_movement();
    const Side side = turn_side(gs);
    // The objective worth the most to either side, held by our first unit alone.
    const std::vector<int> ours = area_vps(gs, side, true);
    const std::vector<int> theirs = area_vps(gs, opponent(side), true);
    std::size_t best = 0;
    for (std::size_t i = 0; i < ours.size(); ++i) {
        if (ours[i] + theirs[i] > ours[best] + theirs[best]) best = i;
    }
    ASSERT_GT(ours[best] + theirs[best], 0);
    ObjectiveArea& area = gs.mission->objectives[best];
    std::vector<Unit*> mine;
    for (Unit& u : gs.units) {
        if (u.side == side && !u.models.empty()) mine.push_back(&u);
    }
    ASSERT_GE(mine.size(), 2u);
    for (Model& m : mine.front()->models) m.position = area.centre;  // stacked: OC within range is all that is read
    for (std::size_t k = 1; k < mine.size(); ++k) {
        ASSERT_EQ(oc_within(*mine[k], area), 0) << "another unit of ours holds it too";
    }
    area.controller = side;
    analysis::OddsCache cache;
    CardReading keep;
    keep.keep_holders = true;
    keep.hold_denial = 1.0;
    const ArmyPlan plan = army_plan(cache, gs, side, nullptr, true, keep);
    EXPECT_EQ(plan.group_of(mine.front()->id), nullptr);
}
