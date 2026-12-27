#pragma once

// D-190 part 25: the log told a line per thing that happened ("Termagants 1 shot Legionaries 1: 2 slain"), for the left
// column during the bot's turn ("THEIR TURN SO FAR"). Read from the session's events; display only (D-024).

#include <optional>
#include <string>
#include <vector>

#include "core/state/game_state.hpp"
#include "session.hpp"

namespace wh40k::client {

struct StoryLine {
    std::string text;
    std::optional<core::Side> side;  // whose doing it was
    std::size_t entry = 0;           // the log entry it started in
    bool open = false;               // attacks still being made
    friend bool operator==(const StoryLine&, const StoryLine&) = default;
};

// The log's lines from its last TurnStarted on (`whole`: from the start), up to `count` entries.
[[nodiscard]] std::vector<StoryLine> turn_story(const core::GameState& state, const std::vector<LogEntry>& log,
                                                std::size_t count, bool whole = false);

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
