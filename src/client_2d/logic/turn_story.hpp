#pragma once

// D-190 part 25: the log told a line per thing that happened ("Termagants 1 shot Legionaries 1: 2 slain"), for the left
// column during the bot's turn ("THEIR TURN SO FAR"). Read from the session's events; display only (D-024).

#include <optional>
#include <string>
#include <vector>

#include "core/state/game_state.hpp"
#include "session.hpp"

namespace wh40k::client {

// What a line is about: a unit's doing, a stratagem, another rule, VP, CP, or dice that belong to no other line.
enum class StoryKind { Unit, Stratagem, Rule, Scoring, CommandPoints, Dice };

struct StoryLine {
    std::string text;
    std::optional<core::Side> side;  // whose doing it was
    std::size_t entry = 0;           // the log entry it started in
    bool open = false;               // attacks still being made
    // Part 26, the battle log: the unit or name the text starts with (its first `bold` characters), what the line is, its
    // unit, when it happened, and its rolls, one line each ("hit   6 4 2 1  need 4+ -> 2 hits, 1 critical").
    std::size_t bold = 0;
    StoryKind kind = StoryKind::Unit;
    std::optional<core::UnitId> unit;
    int round = 0;                   // 0: before the first battle round
    std::optional<core::Side> turn;
    core::Phase phase = core::Phase::None;
    std::vector<std::string> dice;
    friend bool operator==(const StoryLine&, const StoryLine&) = default;
};

// The log's lines from its last TurnStarted on, up to `count` entries. `whole`: from the start, with the lines only the
// battle log has (the CP gained, the rules used, the battle-shock tests passed, dice of no other line).
[[nodiscard]] std::vector<StoryLine> turn_story(const core::GameState& state, const std::vector<LogEntry>& log,
                                                std::size_t count, bool whole = false);

// The units that remained stationary (09.04) since the log's last TurnStarted, up to `count` entries: the state records
// it only where a rule reads it.
[[nodiscard]] std::vector<core::UnitId> stationary_this_turn(const std::vector<LogEntry>& log, std::size_t count);

// The battle log's filters. Dice: the lines with rolls; Rules: stratagems and rules; TheirTurns: the turns of `them`.
enum class StoryFilter { All, Dice, Rules, Scoring, TheirTurns };
[[nodiscard]] bool story_shows(const StoryLine& line, StoryFilter filter, core::Side them);
// "ROUND 2 \u00b7 YOUR TURN \u00b7 SHOOTING" (`you` nullopt: "SIDE A'S TURN"); "BEFORE THE BATTLE" before the first round.
[[nodiscard]] std::string story_heading(const StoryLine& line, std::optional<core::Side> you);

// The start of a player's turn for the Command phase's heading: the CP gained in it so far, and its battle-shock tests in
// a sentence ("Battle-shock: Genestealers 2 failed." or that no unit needed one). From the log since the last
// TurnStarted, up to `count` entries.
struct CommandStart {
    int cp_gained = 0;
    std::string battle_shock;
    friend bool operator==(const CommandStart&, const CommandStart&) = default;
};
[[nodiscard]] CommandStart command_start(const core::GameState& state, const std::vector<LogEntry>& log, std::size_t count,
                                         core::Side side);

}  // namespace wh40k::client
