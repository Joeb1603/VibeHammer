#pragma once

// D-294: the bot's test scenarios. A scenario is a position from a game (data/bot_scenarios/positions/), a hard-coded
// opponent (scripted_player.hpp) and a number of the bot's turns to play. It is scored on the VP the bot gains, then on
// the VP it concedes; its checks say what a sensible player would have got done there. The same scenario is played with
// several dice seeds, and with a script on the bot's side as a yardstick. Headless, through GameSession, as the arena.
//
// The scenarios of the `held_out` set are never tuned on: they show whether a setting tuned on the others is better at
// the game or only at those positions.

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

#include "bot.hpp"
#include "core/engine/replay.hpp"
#include "core/state/game_state.hpp"
#include "scripted_player.hpp"

namespace wh40k::ai {

enum class ScenarioSet : std::uint8_t { Tuning, HeldOut };
[[nodiscard]] std::string_view scenario_set_name(ScenarioSet set);  // "tuning", "held_out"

// What a sensible player would have got done by the end of the run.
struct ScenarioCheck {
    enum class Kind : std::uint8_t {
        Controls,  // the bot controls the objective `name` when the run ends (14.02)
        Scores,    // the bot scores VP from the mission card `name`
        Charges,   // the unit makes a charge move (any of the bot's units without one)
        Destroys,  // the enemy unit is destroyed
    };
    Kind kind = Kind::Controls;
    std::string name;
    std::optional<core::UnitId> unit;
    friend bool operator==(const ScenarioCheck&, const ScenarioCheck&) = default;
};
[[nodiscard]] std::string check_text(const ScenarioCheck& check);

struct BotScenario {
    std::string file;  // its file's stem, for messages and --only
    std::string name;
    std::string asks;  // the question it puts to the bot, in a sentence
    ScenarioSet set = ScenarioSet::Tuning;
    core::Side bot = core::Side::A;
    Script opponent;
    int turns = 1;  // the bot's turns played, the one it starts in counted; 0: to the end of the battle
    std::vector<ScenarioCheck> checks;
    core::GameState start;  // the position with the scenario's edits made; its dice are set per run
};

// A scenario file, its position read from `repo_root`. Throws DataError for anything unknown or out of place: a key, a
// unit, an objective or a card that isn't in the position, a position of the other side's turn, a unit moved onto another,
// onto a wall or an obstacle, or off the battlefield.
[[nodiscard]] BotScenario load_bot_scenario(const std::filesystem::path& file, const std::filesystem::path& repo_root);
// Every *.json of the directory, by file name.
[[nodiscard]] std::vector<BotScenario> load_bot_scenarios(const std::filesystem::path& dir,
                                                          const std::filesystem::path& repo_root);

// A position file's state, and what is in it in words (units, places, cards, objectives), for writing a scenario.
[[nodiscard]] core::GameState read_position(const std::filesystem::path& path);
[[nodiscard]] std::string describe_position(const core::GameState& state);

// The position a replay reaches at the first Move Units decision of `side`'s turn in `round`, as a position file. Throws
// DataError when the replay never gets there. `from`: where it comes from, in words.
[[nodiscard]] nlohmann::json position_from_replay(const core::Replay& replay, const std::filesystem::path& repo_root,
                                                  int round, core::Side side, const std::string& from);
// The same of a bot game played from `battle` (the default bot on both sides) with this seed.
[[nodiscard]] nlohmann::json position_from_battle(const core::GameState& battle, std::uint64_t seed, int round,
                                                  core::Side side, const std::string& from);

// Who plays the bot's side: the bot with these settings, or (the yardstick) a script.
struct ScenarioPlayer {
    BotConfig config;
    std::optional<Script> script;
};

// One run: what happened from the position to its end.
struct ScenarioRun {
    int vp = 0;        // the VP the bot's side gained
    int conceded = 0;  // the VP its opponent gained
    int primary = 0;   // of `vp`
    int secondary = 0;
    int cards_scored = 0;  // its secondary cards that gave VP
    int turns = 0;         // its turns played
    int charges = 0;       // its charge moves made
    int unit_turns = 0;    // M156's measure: its units at the end of its turns, and those of them that were idle
    int idle_unit_turns = 0;
    std::vector<bool> checks;           // BotScenario::checks, in order
    std::vector<std::string> problems;  // a rejected action or a player that stopped: never expected
    friend bool operator==(const ScenarioRun&, const ScenarioRun&) = default;
};
[[nodiscard]] ScenarioRun play_scenario(const BotScenario& scenario, const ScenarioPlayer& player, std::uint64_t seed,
                                        std::size_t step_cap = 5000);

// Every scenario with the seeds 1 to `seeds`: [scenario][seed - 1]. `jobs` threads; the same whatever `jobs` is.
using SuiteRuns = std::vector<std::vector<ScenarioRun>>;
[[nodiscard]] SuiteRuns play_suite(const std::vector<BotScenario>& scenarios, const ScenarioPlayer& player, int seeds,
                                   int jobs, std::size_t step_cap = 5000);

// Means per turn of the bot's, so that a long scenario counts as much as a short one.
struct ScenarioScore {
    double vp = 0.0;
    double conceded = 0.0;
    double checks = 0.0;  // the share of its checks met (0 without any)
    double idle = 0.0;    // the share of its unit-turns that were idle
    int problems = 0;
};
[[nodiscard]] ScenarioScore score_of(const std::vector<ScenarioRun>& runs);
// The mean of the scenarios' scores (of the runs with checks for `checks`); the problems summed.
[[nodiscard]] ScenarioScore score_of(const SuiteRuns& runs);

// Two suites' runs of the same scenarios and seeds compared pair by pair: the mean gain of `after` in VP a turn, and in
// VP conceded a turn, with the standard error of each. The scenarios are fixed and share their seeds, so the error is
// that of the scenarios' mean from seed to seed (infinite with one seed).
struct SuiteChange {
    double vp = 0.0;
    double vp_error = 0.0;
    double conceded = 0.0;
    double conceded_error = 0.0;
};
[[nodiscard]] SuiteChange compare_suites(const SuiteRuns& before, const SuiteRuns& after);
// Whether tuning takes a change: it gains VP by more than twice the error, and doesn't concede more than it gains.
[[nodiscard]] bool worth_taking(const SuiteChange& change);

// The runs as JSON, for --save and --compare: by the scenario's file, so that a suite compares with an older one on the
// scenarios both have.
[[nodiscard]] nlohmann::json suite_json(const std::vector<BotScenario>& scenarios, const SuiteRuns& runs);
// The runs of `j` for these scenarios, in order; a scenario it lacks, or with fewer than `seeds` runs, is empty.
[[nodiscard]] SuiteRuns suite_from_json(const nlohmann::json& j, const std::vector<BotScenario>& scenarios, int seeds);

// A coordinate search over weight keys (weights.hpp), on the scenarios given.
struct TuneKey {
    std::string key;
    std::vector<std::string> values;
};
[[nodiscard]] std::vector<TuneKey> parse_tune(const std::string& text);  // "key=v1/v2;key2=v1"
struct TuneStep {
    std::string key;
    std::string value;
    SuiteChange change;  // against the best so far
    bool taken = false;
};
struct TuneResult {
    std::string weights;  // the weights text with the values taken appended
    std::vector<TuneStep> steps;
    // Of every run played: never expected. A value with any is not taken; with any on the weights it starts from, no value
    // is tried.
    int problems = 0;
};
[[nodiscard]] TuneResult tune(const std::vector<BotScenario>& scenarios, const std::string& weights,
                              const std::vector<TuneKey>& keys, int seeds, int jobs,
                              std::size_t step_cap = 5000);

}  // namespace wh40k::ai
