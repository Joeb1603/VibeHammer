// M133 (D-135): a custom battle played as a mission-pack game: core's mission_pack_battle_scenario (the two lists'
// units under a "mission_pack" block: the matrix's mission and primaries, the layout's battlefield, objectives and
// terrain, the roll-offs and the set-up by hand of M126-M128). D135_Replay: tests/replays/m133_custom_mission_pack.json.

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <string>
#include <variant>

#include "core/data/army_list.hpp"
#include "core/data/datasheet.hpp"
#include "core/data/load_error.hpp"
#include "core/data/scenario_loader.hpp"
#include "core/engine/engine.hpp"
#include "core/engine/replay.hpp"
#include "core/rules/secondaries.hpp"
#include "core/state/mission_pack.hpp"
#include "support/army_fixtures.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using wh40k::test::army_resolver;
using wh40k::test::csm;
using wh40k::test::decider;
using wh40k::test::neutral_action;
using wh40k::test::repo_root;
using wh40k::test::tyranids;
using Json = nlohmann::json;

namespace {

bool has(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

// M139 (D-141): the stock Strike Force lists as they were (format 1: a free disposition, Reconnaissance here).
ArmyList stock_sf(const Faction& f) { return wh40k::test::format_one(load_army(repo_root() / f.strike_force_army)); }

MissionPackChoice recon_v_assets() {
    MissionPackChoice p;
    p.dispositions = {ForceDisposition::Reconnaissance, ForceDisposition::PriorityAssets};
    p.layout = "data/layouts/priority_assets_vs_reconnaissance_2.json";
    return p;
}

GameState build(const Json& scenario) {
    return build_game_state(scenario, army_resolver(),
                            [](const std::string& file) { return read_json_file(repo_root() / file); });
}

}  // namespace

TEST(D135_Scenario, TheListsUnitsUnderAMissionPackBlock) {
    const ArmyList a = stock_sf(csm());
    const ArmyList b = stock_sf(tyranids());
    const Json j = mission_pack_battle_scenario(a, b, wh40k::test::factions(), army_resolver(), recon_v_assets());
    EXPECT_EQ(j.at("mission_pack").at("matrix"), "data/missions/matrix.json");
    EXPECT_EQ(j.at("mission_pack").at("dispositions").at("A"), "reconnaissance");
    EXPECT_EQ(j.at("mission_pack").at("dispositions").at("B"), "priority_assets");
    for (const char* key : {"battlefield", "deployment", "first_turn", "mission", "terrain", "points_limit"}) {
        EXPECT_FALSE(j.contains(key)) << key;
    }
    EXPECT_EQ(j.at("sides").at("A").at("units").size(), a.units.size());
    for (const char* side : {"A", "B"}) {
        EXPECT_FALSE(j.at("sides").at(side).contains("deployment_zone"));
        for (const Json& u : j.at("sides").at(side).at("units")) EXPECT_FALSE(u.contains("formation"));
    }
    EXPECT_TRUE(has(j.at("notes").get<std::string>(), "Reconnaissance (Side A) against Priority Assets (Side B)"));
    // It builds as the matrix and the layout say.
    const GameState gs = build(j);
    ASSERT_TRUE(is_mission_pack(gs));
    EXPECT_EQ(gs.mission->pack->layout, "Priority Assets vs Reconnaissance: Layout 2");
    EXPECT_EQ(gs.undeployed.size(), a.units.size() + b.units.size());
    EXPECT_TRUE(has_secondaries(gs));
    EXPECT_EQ(gs.mission->objectives.size(), 5u);
}

TEST(D135_Scenario, ReservesGiveThePointsLimitAndListProblemsAreRefused) {
    ArmyList a = stock_sf(csm());
    const ArmyList b = stock_sf(tyranids());
    a.units.front().reserves = true;
    const Json j = mission_pack_battle_scenario(a, b, wh40k::test::factions(), army_resolver(), recon_v_assets());
    EXPECT_EQ(j.at("points_limit"), 2000);
    EXPECT_TRUE(j.at("sides").at("A").at("units").front().at("reserves").get<bool>());
    const GameState gs = build(j);
    EXPECT_EQ(gs.reserves.size(), 1u);
    // The same faction twice is refused (D-079), as a custom battle is.
    EXPECT_THROW((void)mission_pack_battle_scenario(b, b, wh40k::test::factions(), army_resolver(), recon_v_assets()),
                 DataError);
    // A layout not of the matchup is refused when the game is built (D-128).
    MissionPackChoice wrong = recon_v_assets();
    wrong.layout = "data/layouts/take_and_hold_mirror_1.json";
    try {
        (void)build(mission_pack_battle_scenario(stock_sf(csm()), b, wh40k::test::factions(), army_resolver(), wrong));
        ADD_FAILURE() << "a layout of another matchup was accepted";
    } catch (const DataError& e) {
        EXPECT_TRUE(has(e.what(), "D-128")) << e.what();
    }
}

// ==== D135_Replay: tests/replays/m133_custom_mission_pack.json ====

namespace {

std::filesystem::path m133_path() { return repo_root() / "tests/replays/m133_custom_mission_pack.json"; }

GameState m133_initial() {
    GameState gs = build(
        mission_pack_battle_scenario(stock_sf(csm()), stock_sf(tyranids()), wh40k::test::factions(), army_resolver(),
                                     recon_v_assets()));
    gs.dice.seed = 133;
    return gs;
}

// Every answer neutral (the roll-offs, Tactical secondaries, the armies set up at the proposals, every roll made) to the
// first Movement phase: the first player's two secondary cards drawn.
Match m133_match(GameState initial) {
    Match match(std::move(initial), RollMode::Paced);
    for (int guard = 0; guard < 600 && match.state().pending; ++guard) {
        const GameState& gs = match.state();
        if (gs.flow.stage == Stage::MoveUnits) break;
        GameAction a = neutral_action(gs);
        if (window_pending(gs)) a = action::DeclineStratagems{};
        const ValidationResult v = match.submit(decider(gs), a);
        if (!v.ok()) {
            ADD_FAILURE() << v.reasons.front();
            break;
        }
    }
    return match;
}

}  // namespace

TEST(D135_Replay, TheM133ReplayIsACustomBattleOnTheMissionPack) {
    const Replay saved = load_replay(m133_path());
    EXPECT_EQ(saved.format, kReplayFormatMissionSequence);  // written before format 9 (D-199)
    const ReplayResult r = run_replay(saved, repo_root());
    ASSERT_TRUE(r.ok()) << *r.failed_step << ": " << r.reasons.front();
    EXPECT_EQ(replay_expectation(r.final_state), saved.expect);
    EXPECT_EQ(r.final_state.flow.stage, Stage::MoveUnits);
    EXPECT_FALSE(active_secondaries(r.final_state, r.final_state.first_turn).empty());
    const Match match = m133_match(m133_initial());
    EXPECT_EQ(match.steps(), saved.steps);
    EXPECT_EQ(match.state(), r.final_state);
}

// Writes tests/replays/m133_custom_mission_pack.json. Run on purpose only:
//   wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D135_Replay.DISABLED_RegenerateM133Replay
TEST(D135_Replay, DISABLED_RegenerateM133Replay) {
    const Match match = m133_match(m133_initial());
    Replay replay = match.to_replay(
        "M133 (D-135): a custom battle on the mission pack (mission_pack_battle_scenario): the two stock Strike Force "
        "lists, Reconnaissance (Side A) against Priority Assets (Side B) on the matchup's second layout, seed 133. "
        "Every answer neutral: the roll-offs, Tactical secondaries, the armies set up by hand at the proposals; it "
        "stops as the first Movement phase starts, the first player's secondary cards drawn.");
    const ReplayResult r = run_replay(replay, repo_root());
    ASSERT_TRUE(r.ok()) << *r.failed_step << ": " << r.reasons.front();
    replay.expect = replay_expectation(r.final_state);
    std::printf("steps %zu\n", replay.steps.size());
    save_replay(replay, m133_path());
}
