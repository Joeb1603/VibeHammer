// D-294: the bot's test scenarios (scenario_suite.hpp) and the hard-coded player they set against it
// (scripted_player.hpp).

#include <gtest/gtest.h>

#include <algorithm>
#include <filesystem>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

#include "core/data/load_error.hpp"
#include "core/data/scenario_loader.hpp"
#include "core/data/text_file.hpp"
#include "core/geometry/units.hpp"
#include "core/rules/secondaries.hpp"
#include "core/state/mission_queries.hpp"
#include "core/state/objectives.hpp"
#include "scenario_suite.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::ai;
using wh40k::test::repo_root;
using Json = nlohmann::json;

namespace {

std::filesystem::path scenario_dir() { return repo_root() / "data/bot_scenarios"; }

// A shipped scenario's file with `edit` made to it, loaded.
template <typename Edit>
BotScenario edited(const std::string& file, const Edit& edit) {
    Json j = read_json_file(scenario_dir() / (file + ".json"));
    edit(j);
    const auto path = std::filesystem::path(::testing::TempDir()) /
                      ("d294_" + std::string(::testing::UnitTest::GetInstance()->current_test_info()->name()) + ".json");
    write_text_file(path, j.dump());
    return load_bot_scenario(path, repo_root());
}

ScenarioPlayer script(ScriptPlan plan, bool actions = false) {
    ScenarioPlayer p;
    p.script = Script{plan, {}, actions};
    return p;
}

ScenarioRun run_of(int vp, int conceded, int turns = 1) {
    ScenarioRun r;
    r.vp = vp;
    r.conceded = conceded;
    r.turns = turns;
    return r;
}

}  // namespace

// Every shipped scenario loads, both sets are there, and no position is used by both: a held-out scenario on a tuned
// position would not show overfitting.
TEST(D294_Scenarios, TheShippedScenariosLoadAndTheHeldOutOnesHaveTheirOwnPositions) {
    std::set<std::string> tuning;
    std::set<std::string> held_out;
    for (const auto& entry : std::filesystem::directory_iterator(scenario_dir())) {
        if (entry.path().extension() != ".json") continue;
        const Json j = read_json_file(entry.path());
        (j.at("set") == "tuning" ? tuning : held_out).insert(j.at("position").get<std::string>());
    }
    EXPECT_FALSE(tuning.empty());
    EXPECT_FALSE(held_out.empty());
    for (const std::string& p : held_out) EXPECT_EQ(tuning.count(p), 0U) << p;
    for (const BotScenario& s : load_bot_scenarios(scenario_dir(), repo_root())) {
        EXPECT_FALSE(s.asks.empty()) << s.file;
        ASSERT_TRUE(s.start.pending) << s.file;
        EXPECT_EQ(s.start.pending->side, s.bot) << s.file;
    }
}

TEST(D294_Scenarios, AFileWithSomethingUnknownIsRefused) {
    EXPECT_THROW(edited("centre_open", [](Json& j) { j["turn"] = 2; }), DataError);
    EXPECT_THROW(edited("centre_open", [](Json& j) { j["remove"] = {99}; }), DataError);
    EXPECT_THROW(edited("centre_open", [](Json& j) { j["opponent"] = {{"style", "sit"}}; }), DataError);
    EXPECT_THROW(edited("centre_open", [](Json& j) { j["checks"] = {{{"controls", "Middle"}}}; }), DataError);
    EXPECT_THROW(edited("centre_open", [](Json& j) { j["checks"] = {{{"scores", "Cleanse"}}}; }), DataError);
    EXPECT_THROW(edited("centre_open", [](Json& j) { j["checks"] = {{{"destroys", 1}}}; }), DataError);
    // Onto unit 4, off the battlefield, and an order for the bot's own unit.
    EXPECT_THROW(edited("centre_open", [](Json& j) { j["move"] = {{{"unit", 2}, {"to_in", {5.8, 47.1}}}}; }), DataError);
    EXPECT_THROW(edited("centre_open", [](Json& j) { j["move"] = {{{"unit", 2}, {"to_in", {1, 1}}}}; }), DataError);
    EXPECT_THROW(edited("centre_open",
                        [](Json& j) {
                            j["opponent"] = {{"style", "stay"}, {"orders", {{{"unit", 1}, {"style", "hold"}}}}};
                        }),
                 DataError);
    // Onto the South centre's wall (D-087), an order to charge its own side, and the other side's turn.
    EXPECT_THROW(edited("secondary_action", [](Json& j) { j["move"] = {{{"unit", 2}, {"to_in", {18.5, 27}}}}; }), DataError);
    EXPECT_THROW(edited("home_under_charge", [](Json& j) { j["opponent"]["orders"][0]["target"] = 8; }), DataError);
    EXPECT_THROW(edited("game_against_charger", [](Json& j) { j["bot"] = "B"; }), DataError);
    // Unit 8 was destroyed earlier in that game: still in the state, but not on the battlefield.
    EXPECT_THROW(edited("last_turn_charge", [](Json& j) { j["checks"] = {{{"destroys", 8}}}; }), DataError);
}

// D-074: an oval is on the battlefield by its own shape. The Tyrannofex (92 x 120 mm, its length along x here) fits 50 mm
// from the south edge and not from the west one.
TEST(D294_Scenarios, AnOvalIsPlacedByItsShape) {
    const auto tyrannofex_at = [](double x, double y) {
        return edited("centre_open", [&](Json& j) {
            j["remove"] = {7, 8, 9, 11};
            j["move"] = {{{"unit", 10}, {"to_in", {x, y}}}};
        });
    };
    EXPECT_NO_THROW((void)tyrannofex_at(24.0, 50.0 / MM_PER_INCH));
    EXPECT_THROW((void)tyrannofex_at(50.0 / MM_PER_INCH, 30.0), DataError);
}

// 14.02: the edits leave the objectives with who stands on them, and the hand holds the cards named and no others.
TEST(D294_Scenarios, TheEditsChangeTheBoardAndTheHand) {
    const BotScenario s = load_bot_scenario(scenario_dir() / "secondary_action.json", repo_root());
    EXPECT_EQ(s.start.find_unit(UnitId{7}), nullptr);
    const auto controller = [&](const std::string& name) {
        for (const ObjectiveArea& a : s.start.mission->objectives) {
            if (a.name == name) return a.controller;
        }
        return std::optional<Side>{};
    };
    EXPECT_EQ(controller("South centre"), Side::A);
    EXPECT_EQ(controller("North centre"), std::nullopt);
    // D-121: the start of the turn, as cards read it, is the edited board's too.
    const TurnStart& start = s.start.mission->state->history.start;
    const auto& areas = s.start.mission->objectives;
    ASSERT_EQ(start.control.size(), areas.size());
    for (std::size_t i = 0; i < areas.size(); ++i) EXPECT_EQ(start.control[i], areas[i].controller) << areas[i].name;
    const UnitTurnStart* moved = turn_start_of(s.start, UnitId{2});
    ASSERT_NE(moved, nullptr);
    ASSERT_EQ(moved->objectives.size(), 1U);
    EXPECT_EQ(areas[moved->objectives.front()].name, "South centre");
    EXPECT_EQ(turn_start_of(s.start, UnitId{7}), nullptr);
    std::vector<std::string> hand;
    for (const std::size_t ci : active_secondaries(s.start, Side::A)) hand.push_back(s.start.mission->cards[ci].name);
    std::sort(hand.begin(), hand.end());
    EXPECT_EQ(hand, (std::vector<std::string>{"Assassination", "Cleanse"}));
}

// A hand is of Tactical cards: a Fixed player's cards score by other blocks.
TEST(D294_Scenarios, AHandIsRefusedOnAPositionWithFixedSecondaries) {
    Json position = read_json_file(scenario_dir() / "positions/meh_r2A.json");
    position["state"]["mission"]["secondaries"]["hands"][0] = {{"mode", "fixed"},
                                                               {"fixed", {"Assassination", "Engage on All Fronts"}}};
    const auto path = std::filesystem::path(::testing::TempDir()) / "d294_fixed_position.json";
    write_text_file(path, position.dump());
    EXPECT_THROW(edited("secondary_action", [&](Json& j) { j["position"] = path.string(); }), DataError);
    EXPECT_NO_THROW(edited("secondary_action", [&](Json& j) {
        j["position"] = path.string();
        j.erase("hand");
        j.erase("checks");
    }));
}

// The same seed plays the same game, whatever the number of threads; another seed another one.
TEST(D294_Suite, ARunIsAFunctionOfTheSeed) {
    const std::vector<BotScenario> scenarios{load_bot_scenario(scenario_dir() / "good_charge.json", repo_root())};
    const SuiteRuns one = play_suite(scenarios, script(ScriptPlan::Charge), 4, 1);
    EXPECT_EQ(one, play_suite(scenarios, script(ScriptPlan::Charge), 4, 3));
    ASSERT_EQ(one.front().size(), 4U);
    EXPECT_TRUE(std::any_of(one.front().begin() + 1, one.front().end(),
                            [&](const ScenarioRun& r) { return !(r == one.front().front()); }));
}

// The bot plays a scenario to its end with every action accepted, and its VP are its cards'.
TEST(D294_Suite, TheBotPlaysAScenario) {
    const BotScenario s = load_bot_scenario(scenario_dir() / "last_turn_charge.json", repo_root());
    const ScenarioRun r = play_scenario(s, ScenarioPlayer{}, 1);
    EXPECT_TRUE(r.problems.empty()) << r.problems.front();
    EXPECT_EQ(r.turns, 1);
    EXPECT_EQ(r.vp, r.primary + r.secondary);
    EXPECT_EQ(r.checks.size(), s.checks.size());
}

// Hold walks to the empty centre and does the mission's action there; Charge charges; Stay does neither.
TEST(D294_Script, EachPlanDoesWhatItSays) {
    const BotScenario action = load_bot_scenario(scenario_dir() / "secondary_action.json", repo_root());
    const ScenarioRun with = play_scenario(action, script(ScriptPlan::Hold, true), 1);
    EXPECT_TRUE(with.problems.empty());
    EXPECT_EQ(with.checks, std::vector<bool>{true});  // Cleanse, completed at the end of the turn (16.01)
    EXPECT_EQ(play_scenario(action, script(ScriptPlan::Hold, false), 1).checks, std::vector<bool>{false});

    // Plunder's terrain area must not be within the player's territory (D-120): the scenario's position allows it.
    const BotScenario plunder = load_bot_scenario(scenario_dir() / "plunder_action.json", repo_root());
    EXPECT_EQ(play_scenario(plunder, script(ScriptPlan::Hold, true), 1).checks, std::vector<bool>{true});

    BotScenario open = load_bot_scenario(scenario_dir() / "centre_open.json", repo_root());
    open.checks = {ScenarioCheck{ScenarioCheck::Kind::Controls, "South centre", std::nullopt}};
    EXPECT_EQ(play_scenario(open, script(ScriptPlan::Hold), 1).checks, std::vector<bool>{true});
    EXPECT_EQ(play_scenario(open, script(ScriptPlan::Stay), 1).checks, std::vector<bool>{false});

    const BotScenario charge = load_bot_scenario(scenario_dir() / "last_turn_charge.json", repo_root());
    EXPECT_EQ(play_scenario(charge, script(ScriptPlan::Stay), 1).charges, 0);
    int charges = 0;
    const SuiteRuns charging = play_suite({charge}, script(ScriptPlan::Charge), 4, 2);
    for (const ScenarioRun& r : charging.front()) charges += r.charges;
    EXPECT_GT(charges, 0);
}

// A long scenario counts as much as a short one: the scores are per turn, and each scenario weighs the same.
TEST(D294_Suite, ScoresAndComparisonsArePerTurn) {
    const SuiteRuns before{{run_of(4, 6, 2), run_of(8, 2, 2)}, {run_of(5, 0), run_of(5, 0)}};
    EXPECT_DOUBLE_EQ(score_of(before).vp, 4.0);        // (2 + 4) / 2 and 5
    EXPECT_DOUBLE_EQ(score_of(before).conceded, 1.0);  // (3 + 1) / 2 and 0
    const SuiteRuns after{{run_of(8, 6, 2), run_of(12, 2, 2)}, {run_of(7, 1), run_of(7, 1)}};
    const SuiteChange c = compare_suites(before, after);
    EXPECT_DOUBLE_EQ(c.vp, 2.0);
    EXPECT_DOUBLE_EQ(c.vp_error, 0.0);
    EXPECT_DOUBLE_EQ(c.conceded, 0.5);
    EXPECT_TRUE(worth_taking(c));
    EXPECT_FALSE(worth_taking(compare_suites(after, before)));
    // The dice's spread: +4 and 0 are a mean of 2 with an error of 2, so nothing is known.
    EXPECT_FALSE(worth_taking(compare_suites({{run_of(0, 0), run_of(0, 0)}}, {{run_of(4, 0), run_of(0, 0)}})));
    EXPECT_FALSE(worth_taking(compare_suites({{run_of(0, 0)}}, {{run_of(9, 0)}})));  // one seed
    // Two scenarios lucky on the same seeds know no more than one: gains of 0, 0, 4, 4 in both.
    const std::vector<ScenarioRun> none(4, run_of(0, 0));
    const std::vector<ScenarioRun> lucky{run_of(0, 0), run_of(0, 0), run_of(4, 0), run_of(4, 0)};
    EXPECT_NEAR(compare_suites({none, none}, {lucky, lucky}).vp_error, 1.1547, 1e-4);
    // VP bought with more VP conceded.
    EXPECT_FALSE(worth_taking(compare_suites({{run_of(0, 0), run_of(0, 0)}}, {{run_of(2, 3), run_of(2, 3)}})));
}

TEST(D294_Suite, SavedRunsCompareWithTheScenariosTheyHave) {
    BotScenario a;
    a.file = "a";
    BotScenario b;
    b.file = "b";
    const SuiteRuns runs{{run_of(3, 1), run_of(4, 1)}};
    const Json saved = Json::parse(suite_json({a}, runs).dump());
    const SuiteRuns back = suite_from_json(saved, {a, b}, 2);
    ASSERT_EQ(back.size(), 2U);
    EXPECT_EQ(back[0], runs[0]);
    EXPECT_TRUE(back[1].empty());
    EXPECT_TRUE(suite_from_json(saved, {a}, 3)[0].empty());  // fewer seeds than asked for
}

TEST(D294_Tune, ReadsItsKeysAndRefusesUnknownOnes) {
    const std::vector<TuneKey> keys = parse_tune("objective=1/2;aggression=0.5");
    ASSERT_EQ(keys.size(), 2U);
    EXPECT_EQ(keys[0].key, "objective");
    EXPECT_EQ(keys[0].values, (std::vector<std::string>{"1", "2"}));
    EXPECT_THROW((void)parse_tune("no_such_key=1"), std::invalid_argument);
    EXPECT_THROW((void)parse_tune("objective"), std::invalid_argument);
    EXPECT_THROW((void)parse_tune("objective="), std::invalid_argument);
}

// Runs cut short on the settings it starts from say nothing about their VP, so nothing is tried against them.
TEST(D294_Tune, StopsWhenItsBaselineHasProblems) {
    const std::vector<BotScenario> scenarios{load_bot_scenario(scenario_dir() / "last_turn_charge.json", repo_root())};
    const TuneResult r = tune(scenarios, "aggression=0.5", parse_tune("objective=2"), 2, 2, /*step_cap=*/1);
    EXPECT_GT(r.problems, 0);
    EXPECT_TRUE(r.steps.empty());
    EXPECT_EQ(r.weights, "aggression=0.5");
}
