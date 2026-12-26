// M134 (D-136): the bot for missions. In a mission-pack game the objectives are valued by what the mission's cards give
// for controlling them (normal/mission_values.hpp, through core's read-only scoring forecast), in place of D-084's
// per-objective VP; the house mission is valued as before. The arena's matrix covers every pairing on each of its
// layouts, and a custom battle on the pack plays clean.

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <set>
#include <string>
#include <tuple>
#include <variant>
#include <vector>

#include "arena.hpp"
#include "attach_plan.hpp"
#include "bot.hpp"
#include "bot_configs.hpp"
#include "core/data/army_list.hpp"
#include "core/data/datasheet.hpp"
#include "core/data/scenario_loader.hpp"
#include "core/engine/engine.hpp"
#include "core/engine/replay.hpp"
#include "core/rules/scoring_forecast.hpp"
#include "core/state/mission_pack.hpp"
#include "normal/army_plan.hpp"
#include "normal/charge.hpp"
#include "normal/mission_values.hpp"
#include "normal/move_score.hpp"
#include "normal/objectives.hpp"
#include "normal/value.hpp"
#include "session.hpp"
#include "state_hash.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::ai;
using namespace wh40k::ai::normal;
using wh40k::test::repo_root;
using Json = nlohmann::json;

namespace {

// M139 (D-141): a list without its roster (format 1): a stock list as it was before M139.
ArmyList format_one(ArmyList list) {
    list.roster.reset();
    return list;
}

// The M128 fixture (a mission-pack game: Take and Hold against Purge the Foe, the 18 secondary cards), every answer
// neutral, at the first player's first Movement phase.
GameState pack_at_movement() {
    GameState gs = load_scenario(repo_root() / "tests/data/scenarios/m128_secondaries.json", repo_root());
    (void)start_game(gs);
    wh40k::test::play_neutral_until(gs, [](const GameState& g) { return g.flow.stage == Stage::MoveUnits; }, 600);
    EXPECT_EQ(gs.flow.stage, Stage::MoveUnits);
    return gs;
}

std::vector<int> larger(const std::vector<int>& a, const std::vector<int>& b) {
    std::vector<int> out(a);
    for (std::size_t i = 0; i < out.size(); ++i) out[i] = std::max(out[i], b[i]);
    return out;
}

}  // namespace

TEST(M134_Values, InAMissionPackGameTheAreasAreWorthWhatTheCardsGive) {
    GameState gs = pack_at_movement();
    ASSERT_TRUE(is_mission_pack(gs));
    const Side us = turn_side(gs);
    // Our side holds every objective but one: the cards make each worth something.
    for (ObjectiveArea& o : gs.mission->objectives) o.controller = us;
    gs.mission->objectives.front().controller.reset();
    EXPECT_TRUE(cards_on(gs, 1.0));
    EXPECT_FALSE(cards_on(gs, 0.0));
    const std::vector<ScoringPoint> now = scorings_after_turn(gs, us, gs.flow.battle_round);
    const std::vector<ScoringPoint> next = scorings_after_turn(
        gs, opponent(us), us == gs.first_turn ? gs.flow.battle_round : gs.flow.battle_round + 1);
    const std::vector<int> cards = area_vps(gs, us, true);
    EXPECT_EQ(cards, larger(objective_values(gs, us, now), objective_values(gs, us, next)));
    EXPECT_TRUE(std::any_of(cards.begin(), cards.end(), [](int v) { return v > 0; }));
    // Without the cards, D-084's per-objective VP: none in a mission-pack game.
    for (const int v : area_vps(gs, us, false)) EXPECT_EQ(v, 0);
    // The timed values.
    const CardValues cv = card_values(gs, us);
    EXPECT_EQ(cv.ours_now, objective_values(gs, us, now));
    EXPECT_EQ(cv.theirs_now, objective_values(gs, opponent(us), now));
    EXPECT_EQ(cv.ours_next, objective_values(gs, us, next));
    EXPECT_EQ(cv.theirs_next, objective_values(gs, opponent(us), next));
}

TEST(M134_Values, TheHouseMissionIsValuedAsBefore) {
    GameState gs = load_scenario(repo_root() / "data/scenarios/incursion_objectives_44x60.json", repo_root());
    EXPECT_FALSE(cards_on(gs, 1.0));  // not a mission-pack game
    const std::vector<int> v = area_vps(gs, Side::A, cards_on(gs, 1.0));
    ASSERT_EQ(v.size(), gs.mission->objectives.size());
    for (std::size_t i = 0; i < v.size(); ++i) EXPECT_EQ(v[i], gs.mission->objectives[i].vp[0]);
}

TEST(M134_Values, TheObjectiveOutlookReadsTheCardsOnlyWithTheKey) {
    GameState gs = pack_at_movement();
    const Side us = turn_side(gs);
    const Unit* unit = nullptr;
    for (const Unit& u : gs.units) {
        if (u.side == us && !u.models.empty()) unit = &u;
    }
    ASSERT_NE(unit, nullptr);
    ArmyPlan plan = no_plan(gs, us);
    plan.read_cards = true;
    const std::optional<ObjectiveOutlook> with = objective_outlook(gs, *unit, plan, turns_left(gs), 1.0);
    const CardValues cv = card_values(gs, us);
    const auto positive = [](const std::vector<int>& v) {
        return std::any_of(v.begin(), v.end(), [](int x) { return x > 0; });
    };
    const bool valued = positive(cv.ours_now) || positive(cv.theirs_now) || positive(cv.ours_next) ||
                        positive(cv.theirs_next);
    ASSERT_EQ(with.has_value(), valued);
    if (with) {
        EXPECT_EQ(with->next.ours_now, positive(cv.ours_now));
        EXPECT_EQ(with->next.theirs, positive(cv.theirs_now));
        for (const AreaOutlook& a : with->areas) {
            // Each value is the cards' VP times the same rate (vp_share x the weight).
            EXPECT_EQ(a.value_them > 0.0, cv.theirs_now[a.index] > 0);
            EXPECT_EQ(a.value_us_now > 0.0, cv.ours_now[a.index] > 0);
            EXPECT_EQ(a.value_us > 0.0, cv.ours_next[a.index] + cv.theirs_next[a.index] > 0);
        }
    }
    // Without the key: D-084's VP (none here), so no scoring ahead is worth anything.
    plan.read_cards = false;
    const std::optional<ObjectiveOutlook> without = objective_outlook(gs, *unit, plan, turns_left(gs), 1.0);
    if (without) {
        for (const AreaOutlook& a : without->areas) {
            EXPECT_EQ(a.value_us, 0.0);
            EXPECT_EQ(a.value_them, 0.0);
            EXPECT_EQ(a.value_us_now, 0.0);
        }
        EXPECT_FALSE(without->next.ours_now);
    }
}

TEST(M134_Values, OursNowCountsOurLevelAgainstTheirsAtTheEndOfOurTurn) {
    // A synthetic outlook: our cards score the area as this turn ends; the unit's OC tips it.
    GameState gs = pack_at_movement();
    const Side us = turn_side(gs);
    const Unit* unit = nullptr;
    for (const Unit& u : gs.units) {
        if (u.side == us && !u.models.empty() && unit_oc(u) > 0) unit = &u;
    }
    ASSERT_NE(unit, nullptr);
    ObjectiveOutlook o;
    o.next.ours_now = true;
    AreaOutlook a;
    a.index = 0;
    a.value_us_now = 3.0;
    a.them_now = 0;
    a.others = 0;
    o.areas.push_back(a);
    // Ending within range of objective 0: its centre.
    std::vector<Position> ends;
    for (std::size_t i = 0; i < unit->models.size(); ++i) ends.push_back(gs.mission->objectives[0].centre);
    const ObjectiveTerms t = objective_terms(o, gs, *unit, ends, 1.0);
    EXPECT_DOUBLE_EQ(t.score, 3.0);
    // Their level is higher than ours with the unit: nothing.
    o.areas[0].them_now = 1000;
    EXPECT_DOUBLE_EQ(objective_terms(o, gs, *unit, ends, 1.0).score, 0.0);
    // Without the flag (any other game), as before.
    o.areas[0].them_now = 0;
    o.next.ours_now = false;
    EXPECT_DOUBLE_EQ(objective_terms(o, gs, *unit, ends, 1.0).score, 0.0);
}

TEST(M134_Arena, TheMatrixCoversEveryPairingOnEachOfItsLayouts) {
    const MissionMatrix matrix =
        parse_mission_matrix(read_json_file(repo_root() / "data/missions/matrix.json"), "data/missions/matrix.json");
    std::set<std::tuple<ForceDisposition, ForceDisposition, std::string>> seen;
    for (std::size_t n = 0; n < 75; ++n) {
        const MissionPackChoice c = matrix_choice(matrix, n);
        const std::vector<std::string>* layouts = matchup_layouts(matrix, c.dispositions[0], c.dispositions[1]);
        ASSERT_NE(layouts, nullptr);
        EXPECT_NE(std::find(layouts->begin(), layouts->end(), c.layout), layouts->end());
        seen.emplace(c.dispositions[0], c.dispositions[1], c.layout);
    }
    EXPECT_EQ(seen.size(), 75u);
    EXPECT_EQ(matrix_choice(matrix, 75), matrix_choice(matrix, 0));  // in turn
}

TEST(M134_Bots, ACustomBattleOnTheMissionPackPlaysClean) {
    // Disruption against Priority Assets: Locate and Deny's selection at the start of the battle, the secondaries, the
    // roll-offs, the set-up by hand; the stock Incursion lists, the bots' Muster Armies step.
    const ArmySource source = load_army_source(repo_root());
    const MissionMatrix matrix =
        parse_mission_matrix(read_json_file(repo_root() / "data/missions/matrix.json"), "data/missions/matrix.json");
    const MissionPackChoice pack = matrix_choice(matrix, 23);
    ASSERT_EQ(pack.dispositions[0], ForceDisposition::Disruption);
    ASSERT_EQ(pack.dispositions[1], ForceDisposition::PriorityAssets);
    const Faction* csm = find_faction(source.factions, "chaos_space_marines");
    const Faction* tyr = find_faction(source.factions, "tyranids");
    ASSERT_TRUE(csm != nullptr && tyr != nullptr);
    BotConfig bot;
    // M139 (D-141): the stock lists without their rosters (format 1), as the arena plays them on the matrix.
    const GameState gs = mission_pack_battle_state(source, repo_root(), format_one(load_army(repo_root() / csm->default_army)),
                                                   format_one(load_army(repo_root() / tyr->default_army)), pack,
                                                   {bot.attaches(), bot.attaches()});
    ASSERT_TRUE(is_mission_pack(gs));
    const GameRecord r = play_bot_game(gs, 3, bot, bot, 40000);
    EXPECT_TRUE(r.finished) << (r.problems.empty() ? std::string() : r.problems.front());
    EXPECT_EQ(r.end_round, 5);
    EXPECT_EQ(r.rejected, 0u);
    EXPECT_EQ(r.reverted, 0u);
    EXPECT_EQ(r.fallbacks, 0u);
}

TEST(M134_Hash, AchievingOrDiscardingACardChangesTheBotsStateHash) {
    // Achieving, keeping or discarding a card changes nothing else the bot's state hash reads, so without the cards in
    // it M127's ResolveSecondary decisions in a row looked like one state to the loop guard (D-054): two cards achieved
    // at a turn's end made the third answer a fallback.
    const GameState gs = pack_at_movement();
    ASSERT_TRUE(gs.mission->secondaries.has_value());
    ASSERT_FALSE(gs.mission->cards.empty());
    const std::uint64_t before = state_hash(gs);
    GameState inactive = gs;
    inactive.mission->cards.front().active = false;
    EXPECT_NE(state_hash(inactive), before);
    GameState scored = gs;
    std::vector<int>& vp = scored.mission->cards.front().vp_by_round;
    if (vp.empty()) vp.assign(5, 0);
    vp[0] += 3;
    EXPECT_NE(state_hash(scored), before);
    GameState achieved = gs;
    achieved.mission->secondaries->hands[0].achieved.push_back("A card");
    EXPECT_NE(state_hash(achieved), before);
    GameState discarded = gs;
    discarded.mission->secondaries->hands[1].discarded.push_back("A card");
    EXPECT_NE(state_hash(discarded), before);
    GameState due = gs;
    due.mission->secondaries->due.push_back(SecondaryDue{Side::A, SecondaryStep::Achieve, "A card", 0});
    EXPECT_NE(state_hash(due), before);
    EXPECT_EQ(state_hash(gs), before);  // the same state, the same hash
}

// ==== The M134 replay: tests/replays/m134_mission_pack_bot_game.json ====
// A whole bot game on the mission pack, from a test-only fixture scenario (the stock Incursion lists, the bots' leaders
// attached, on the matrix's pairing 23, Disruption against Priority Assets, on its first layout), so the file names the
// scenario and a seed rather than embedding the state.

namespace {

constexpr const char* kM134Fixture = "tests/data/scenarios/m134_mission_pack.json";
constexpr const char* kM134File = "m134_mission_pack_bot_game.json";
constexpr std::uint64_t kM134Seed = 134;

std::filesystem::path m134_replay_path() { return std::filesystem::path(WH40K_REPLAY_DIR) / kM134File; }

// The fixture as the builder makes it now: mission_pack_battle_scenario on the stock Incursion lists, each with its
// leaders attached as the bot's Muster Armies step does (attach_leaders).
Json m134_fixture_json() {
    const ArmySource source = load_army_source(repo_root());
    const MissionMatrix matrix =
        parse_mission_matrix(read_json_file(repo_root() / "data/missions/matrix.json"), "data/missions/matrix.json");
    const Faction* csm = find_faction(source.factions, "chaos_space_marines");
    const Faction* tyr = find_faction(source.factions, "tyranids");
    EXPECT_TRUE(csm != nullptr && tyr != nullptr);
    // M139 (D-141): the stock lists without their rosters (format 1), as the arena plays them on the matrix.
    const ArmyList a = attach_leaders(format_one(load_army(repo_root() / csm->default_army)), *csm, source.resolve);
    const ArmyList b = attach_leaders(format_one(load_army(repo_root() / tyr->default_army)), *tyr, source.resolve);
    Json j = mission_pack_battle_scenario(a, b, source.factions, source.resolve, matrix_choice(matrix, 23));
    j["notes"] = "Test-only (M134, D-136): the stock Incursion lists (Chaos Space Marines as Side A, the Tyranids as Side "
                 "B), each with its leaders attached as the bot's Muster Armies step, on the mission pack: the matrix's "
                 "pairing 23 (Disruption against Priority Assets) on its first layout. Made by "
                 "M134_Replay.DISABLED_RegenerateM134Replay; the replay m134_mission_pack_bot_game.json plays from it.";
    return j;
}

struct M134Game {
    Replay replay;
    GameRecord record;
};

M134Game play_m134_bot_game() {
    M134Game g;
    g.replay.description =
        "M134 (D-136): a whole game played by the bot on both sides of a mission-pack game (" + std::string(kM134Fixture) +
        ": the stock Incursion lists, Disruption against Priority Assets on the matchup's first layout) with dice seed " +
        std::to_string(kM134Seed) +
        ", at the default weights (mission_forecast 1: the objectives valued by the cards): the roll-offs, the "
        "secondaries, Locate and Deny's selection, five battle rounds scored by the cards. Replaying it needs only the "
        "engine.";
    g.replay.initial.scenario = kM134Fixture;
    g.replay.initial.seed = kM134Seed;
    wh40k::client::GameSession session(replay_initial_state(g.replay, repo_root()));
    // M156 (D-162): the M134 bot (purpose and aggression on by default since M156).
    g.record = play_bot_session(session, wh40k::test::without_d188(wh40k::test::without_d182(wh40k::test::without_m156())),
                                wh40k::test::without_d188(wh40k::test::without_d182(wh40k::test::without_m156())),
                                40000);
    g.replay.steps = session.history();
    g.replay.format = kReplayFormatCurrent;
    g.replay.expect = replay_expectation(session.state());
    return g;
}

int card_vp(const GameState& gs, Side side) {
    int vp = 0;
    for (const ScoringCard& c : gs.mission->cards) {
        if (c.side != side) continue;
        for (const int v : c.vp_by_round) vp += v;
    }
    return vp;
}

}  // namespace

TEST(M134_Replay, TheFixtureIsTheStockListsOnThePack) {
    const Json saved = read_json_file(repo_root() / kM134Fixture);
    EXPECT_EQ(saved, m134_fixture_json());
    const GameState gs = load_scenario(repo_root() / kM134Fixture, repo_root());
    ASSERT_TRUE(is_mission_pack(gs));
    EXPECT_EQ(gs.mission->pack->dispositions[0], ForceDisposition::Disruption);
    EXPECT_EQ(gs.mission->pack->dispositions[1], ForceDisposition::PriorityAssets);
}

TEST(M134_Replay, TheBotGameReplaysToItsResultWithCoreOnly) {
    const Replay saved = load_replay(m134_replay_path());
    ASSERT_TRUE(saved.initial.scenario.has_value());
    EXPECT_EQ(*saved.initial.scenario, kM134Fixture);
    EXPECT_EQ(saved.initial.seed, kM134Seed);
    EXPECT_EQ(saved.format, kReplayFormatMissionSequence);  // written before format 9 (D-199)
    const ReplayResult r = run_replay(saved, repo_root());
    ASSERT_TRUE(r.ok()) << "step " << *r.failed_step << ": " << r.reasons.front();
    EXPECT_EQ(replay_expectation(r.final_state), saved.expect);
    ASSERT_TRUE(r.final_state.result.has_value());
    EXPECT_EQ(r.final_state.flow.battle_round, 5);
    // Both sides' cards scored (primaries and secondaries).
    EXPECT_GT(card_vp(r.final_state, Side::A), 0);
    EXPECT_GT(card_vp(r.final_state, Side::B), 0);
}

TEST(M134_Replay, TheSavedFileMatchesTheGame) {
    // The bot at the default weights and the replay's seed plays exactly the saved game now (D-054), clean.
    const Replay saved = load_replay(m134_replay_path());
    const M134Game g = play_m134_bot_game();
    EXPECT_TRUE(g.record.finished);
    EXPECT_EQ(g.record.rejected, 0u);
    EXPECT_EQ(g.record.reverted, 0u);
    EXPECT_EQ(g.record.fallbacks, 0u);
    ASSERT_EQ(saved.steps.size(), g.replay.steps.size());
    for (std::size_t i = 0; i < saved.steps.size(); ++i) {
        ASSERT_EQ(Json(saved.steps[i]).dump(), Json(g.replay.steps[i]).dump()) << "step " << i;
    }
    // M181b (D-199): the file is format 8 and a game is recorded as format 9 since; the same steps (no window opened
    // again in it), so the file converts to exactly the game.
    EXPECT_EQ(with_roll_steps(saved, repo_root()), g.replay);
    Replay as_written = g.replay;
    as_written.format = saved.format;
    EXPECT_EQ(Json(saved).dump(2), Json(as_written).dump(2));
}

// Writes tests/data/scenarios/m134_mission_pack.json and tests/replays/m134_mission_pack_bot_game.json. Run on purpose
// only:
//   wh40k_ai_tests --gtest_also_run_disabled_tests --gtest_filter=M134_Replay.DISABLED_RegenerateM134Replay
TEST(M134_Replay, DISABLED_RegenerateM134Replay) {
    {
        std::ofstream out(repo_root() / kM134Fixture);
        out << m134_fixture_json().dump(2) << "\n";
    }
    const M134Game g = play_m134_bot_game();
    ASSERT_TRUE(g.record.finished);
    ASSERT_EQ(g.record.rejected, 0u);
    ASSERT_EQ(g.record.reverted, 0u);
    ASSERT_EQ(g.record.fallbacks, 0u);
    const ReplayResult r = run_replay(g.replay, repo_root());
    ASSERT_TRUE(r.ok()) << "step " << *r.failed_step << ": " << r.reasons.front();
    if (::testing::Test::HasFailure()) return;  // never overwrite the committed replay with a broken game
    std::printf("steps %zu\n", g.replay.steps.size());
    save_replay(g.replay, m134_replay_path());
}
