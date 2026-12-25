#pragma once

// Replays (an initial GameState plus (side, action) steps reproduce the game exactly) and Match, the
// running event log (D-014).

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/engine/actions.hpp"
#include "core/engine/events.hpp"
#include "core/engine/validation.hpp"
#include "core/state/game_state.hpp"

namespace wh40k::core {

struct ReplayStep {
    Side side = Side::A;
    GameAction action;
    friend bool operator==(const ReplayStep&, const ReplayStep&) = default;
};

// Either a scenario file (repo-relative) and a dice seed, or a full GameState (D-014).
struct ReplayInitial {
    std::optional<std::string> scenario;
    std::uint64_t seed = 0;
    std::optional<GameState> state;
    friend bool operator==(const ReplayInitial&, const ReplayInitial&) = default;
};

// D-095 (M94): format 1 records only the players' choices, every roll made inside the action that led to it
// (apply_action); format 2 also records each roll as a RollDice step (apply_action_paced), as a GameSession plays it.
// D-096 (M95): format 3 also records each reaction window's answer (UseStratagem, DeclineStratagems), and a random D as
// one Damage roll per attack that inflicts damage (format 2 made a batch's in one).
// D-097 (M96): format 4 also records the answers to the windows that follow no roll (15.08 Fire Overwatch and 15.11
// Heroic Intervention at the end of a phase, 15.12 Counteroffensive after a fight), and what they lead to (a snap shot,
// a heroic charge).
// D-099 (M97): format 5 also records the answers to the windows just after a charge move (15.06 Crushing Impact) and
// what they lead to (its selection, roll and casualties). Formats 1 to 4 are converted.
// D-108 (M106): format 6 also records the Resolve Pre-battle Abilities step's answers (24.31: SkipScoutMove, or
// StartScoutMove and the scout move's steps). Formats 1 to 5 never met the step: converted, each skips every scout move
// there (the deciding side's lowest unit id first), so they play the game they recorded; where the file's next step
// answers the step itself (a builder's format-1 inline Match records its answers like any other choice), it is played.
inline constexpr int kReplayFormatRollsInline = 1;
inline constexpr int kReplayFormatRollsRecorded = 2;
inline constexpr int kReplayFormatWindowsRecorded = 3;
inline constexpr int kReplayFormatReactionsRecorded = 4;
inline constexpr int kReplayFormatOwnTurnStratagems = 5;
inline constexpr int kReplayFormatPreBattle = 6;
// D-114 (M112): format 7 also records the answers to the windows just after a unit is selected to fight (15.03 Epic
// Challenge) and at the start of the opponent's Shooting phase (15.10 Smokescreen). Formats 1 to 6 are converted: each
// such window waiting before a recorded step or at the end is declined (format 6's steps answer everything else).
inline constexpr int kReplayFormatLastCoreStratagems = 7;
// M126 (D-128): format 8 may also record a mission-pack game's mission sequence (each roll-off's RollDice{RollOff} and
// the winner's ChooseAttacker), which format 7 never met. A format-7 file is its format-8 form with the same steps.
inline constexpr int kReplayFormatMissionSequence = 8;
// M181b (D-199, W1): format 9 also records the answers to a window opened again once the effect of the core stratagem
// that closed it is resolved (15.06, 15.07, 15.08, 15.11; `StratagemWindow::reopened`), which formats 1 to 8 never met:
// converted, each such window waiting before a recorded step or at the end is declined (as D-114's).
inline constexpr int kReplayFormatReopenedWindows = 9;
inline constexpr int kReplayFormatCurrent = kReplayFormatReopenedWindows;  // what a paced Match and a GameSession write

// Formats 7 to 9 record every roll, window and answer as a step (played paced).
[[nodiscard]] constexpr bool replay_format_paced(int format) noexcept {
    return format == kReplayFormatLastCoreStratagems || format == kReplayFormatMissionSequence ||
           format == kReplayFormatReopenedWindows;
}

struct Replay {
    int format = kReplayFormatRollsInline;
    std::string description;
    ReplayInitial initial;
    std::vector<ReplayStep> steps;
    nlohmann::json expect;  // replay_expectation() of the final state; null: not checked
    friend bool operator==(const Replay&, const Replay&) = default;
};

void to_json(nlohmann::json& j, const ReplayStep& v);
void from_json(const nlohmann::json& j, ReplayStep& v);
void to_json(nlohmann::json& j, const ReplayInitial& v);
void from_json(const nlohmann::json& j, ReplayInitial& v);
void to_json(nlohmann::json& j, const Replay& v);
void from_json(const nlohmann::json& j, Replay& v);

[[nodiscard]] Replay load_replay(const std::filesystem::path& path);
void save_replay(const Replay& replay, const std::filesystem::path& path);

// The replay's starting state (not yet started).
[[nodiscard]] GameState replay_initial_state(const Replay& replay, const std::filesystem::path& repo_root);

struct ReplayResult {
    GameState final_state;
    std::vector<GameEvent> events;
    std::optional<std::size_t> failed_step;  // the first step that did not validate
    std::vector<std::string> reasons;        // its validation reasons
    [[nodiscard]] bool ok() const noexcept { return !failed_step.has_value(); }
};

// Builds the initial state, starts the game if needed, then validates and applies every step: format 1 with every
// roll made and every window declined inside its step (start_game, apply_action); format 7 stopping at each roll,
// window and pre-battle decision for its recorded step (start_game_paced, apply_action_paced; D-095, D-096, D-097,
// D-099, D-108, D-114); format 6 as format 7 with D-114's windows declined; format 5 as format 6 with the scout moves
// skipped (D-108); format 4 also with D-099's windows
// (AfterChargeMove) declined; format 3 with D-097's and D-099's declined; format 2 with every window declined and a
// batch's further Damage rolls made where it recorded one (D-096: the same game). Formats 1 to 5 skip every scout move.
[[nodiscard]] ReplayResult run_replay(const Replay& replay, const std::filesystem::path& repo_root);

// D-095 (M94), D-096 (M95), D-097 (M96), D-099 (M97): a format-1 step list from `initial` (started here if it hasn't
// started) as format 5: played through a paced Match, with each roll and window that the start and every step lead to
// recorded as its step (each roll made, each window declined). The game is the same (the closure). Throws DataError on
// a step that doesn't validate.
[[nodiscard]] std::vector<ReplayStep> with_roll_steps(GameState initial, const std::vector<ReplayStep>& steps);
// D-096: the same from a format-2 step list, step by step: each window waiting before a recorded step is declined,
// after a recorded Damage roll the batch's further Damage rolls are made (format 2 made them in one), and the windows
// waiting at the end are declined; a roll waiting at the end stays (a save can stop at one).
[[nodiscard]] std::vector<ReplayStep> with_roll_steps_from_format2(GameState initial,
                                                                   const std::vector<ReplayStep>& steps);
// D-097: the same from a format-3 step list: each of D-097's windows (EndOfPhase, AfterAttacks) and D-099's
// (AfterChargeMove) waiting before a recorded step or at the end is declined; the recorded steps answer every roll and
// M95 window.
[[nodiscard]] std::vector<ReplayStep> with_roll_steps_from_format3(GameState initial,
                                                                   const std::vector<ReplayStep>& steps);
// D-099 (M97): the same from a format-4 step list: each of D-099's windows (AfterChargeMove) waiting before a recorded
// step or at the end is declined.
[[nodiscard]] std::vector<ReplayStep> with_roll_steps_from_format4(GameState initial,
                                                                   const std::vector<ReplayStep>& steps);
// D-108 (M106): the same from a format-5 step list: each PreBattleAbilities decision waiting before a recorded step or
// at the end is answered by skipping the scout move of the deciding side's lowest-id unit to resolve.
// D-114 (M112): formats 3 to 5 also have D-114's windows declined.
[[nodiscard]] std::vector<ReplayStep> with_roll_steps_from_format5(GameState initial,
                                                                   const std::vector<ReplayStep>& steps);
// D-114 (M112): the same from a format-6 step list: each of D-114's windows (AfterSelectedToFight, StartOfPhase)
// waiting before a recorded step or at the end is declined.
[[nodiscard]] std::vector<ReplayStep> with_roll_steps_from_format6(GameState initial,
                                                                   const std::vector<ReplayStep>& steps);
// M181b (D-199): the same from a format-7 or format-8 step list: each window opened again (`StratagemWindow::reopened`)
// waiting before a recorded step or at the end is declined. Formats 3 to 6 have them declined too.
[[nodiscard]] std::vector<ReplayStep> with_roll_steps_from_format8(GameState initial,
                                                                   const std::vector<ReplayStep>& steps);
// The same for a replay: a format-9 replay is returned as it is (D-199); a format-1 to 8 one comes back as format 9, its
// other fields unchanged (its expect block holds: the final state is the same). D-108: every format before 6 has the
// scout moves skipped (none of them recorded the step).
[[nodiscard]] Replay with_roll_steps(const Replay& replay, const std::filesystem::path& repo_root);

// D-108: whether `state` waits for a PreBattleAbilities answer, and the skip an older file stands for there (the
// deciding side's lowest-id unit to resolve).
[[nodiscard]] bool pre_battle_decision_pending(const GameState& state);
[[nodiscard]] std::optional<GameAction> unrecorded_pre_battle_answer(const GameState& state);

// What a replay file's `expect` block records: result, stage, battle round, and every model's
// wounds and position.
[[nodiscard]] nlohmann::json replay_expectation(const GameState& state);

// D-095 (M94): how a Match applies its steps. Inline: every roll is made inside the step that leads to it
// (start_game, apply_action), so a RollDice is never pending and never recorded (a format-1 replay); D-096: every
// window is declined there too. Paced: the match stops at each roll and window, a player answers it with a step, which
// is recorded like any other (format 5).
enum class RollMode : std::uint8_t { Inline, Paced };

// A game in progress with its log: the initial state, every accepted step and every event.
class Match {
public:
    // Starts the game if `initial` has not started.
    explicit Match(GameState initial, RollMode mode = RollMode::Inline);

    // Validates and, if valid, applies and records the action. The state is unchanged if invalid.
    ValidationResult submit(Side side, const GameAction& action);

    [[nodiscard]] RollMode roll_mode() const noexcept { return mode_; }

    [[nodiscard]] const GameState& state() const noexcept { return state_; }
    [[nodiscard]] const GameState& initial_state() const noexcept { return initial_; }
    [[nodiscard]] const std::vector<ReplayStep>& steps() const noexcept { return steps_; }
    [[nodiscard]] const std::vector<GameEvent>& events() const noexcept { return events_; }

    // D-184: takes the match back to an earlier point of its own: the first `steps` steps and `events` events kept,
    // with `state` the state after them (a copy the caller kept when the match was there: a checkpoint). Undo then
    // replays only the steps after the checkpoint instead of the whole game. Precondition: `steps` and `events` are at
    // most the current counts and `state` is what the match was after its first `steps` steps (a programmer error
    // otherwise: std::logic_error when a count is too large).
    void rewind(std::size_t steps, GameState state, std::size_t events);

    // A replay of this match from its initial state, with the current state as its expectation: format 1 for an
    // Inline match, format 7 for a Paced one (D-095, D-096, D-097, D-099, D-108, D-114).
    [[nodiscard]] Replay to_replay(std::string description) const;

private:
    // M54: apply_action's rollback copy, reused from one submit to the next (copy assignment keeps its
    // allocations). Scratch only, not part of the match: a copied Match starts with an empty one.
    struct Scratch {
        GameState state;
        Scratch() = default;
        Scratch(const Scratch&) {}
        Scratch& operator=(const Scratch&) { return *this; }
        Scratch(Scratch&&) = default;
        Scratch& operator=(Scratch&&) = default;
        ~Scratch() = default;
    };

    GameState initial_;
    GameState state_;
    std::vector<ReplayStep> steps_;
    std::vector<GameEvent> events_;
    Scratch scratch_;
    RollMode mode_ = RollMode::Inline;
};

}  // namespace wh40k::core
