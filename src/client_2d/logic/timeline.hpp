#pragma once

#include <chrono>
#include <cstddef>
#include <filesystem>
#include <string>
#include <vector>

#include "core/engine/events.hpp"
#include "core/engine/replay.hpp"
#include "core/state/game_state.hpp"

namespace wh40k::client {

// One snapshot: the state after a replay step, and the events that step produced.
struct Frame {
    core::GameState state;
    std::vector<core::GameEvent> events;
    std::string label;  // e.g. "Step 4: Side A EndShootStep"
    std::string heading;  // D-185 (item 3): the step in words for the player's log (step_heading); empty for the start
};

// The sequence of states of a replay, for stepping forward and back. Built only through the engine API
// (start_game / validate_action / apply_action) on the timeline's own copies.
class Timeline {
public:
    // Every step of a replay. Stops at the first invalid step and records why in error().
    static Timeline from_replay(const core::Replay& replay, const std::filesystem::path& repo_root,
                                std::string source);

    [[nodiscard]] std::size_t size() const noexcept { return frames_.size(); }
    [[nodiscard]] const Frame& frame(std::size_t i) const { return frames_.at(i); }
    [[nodiscard]] const std::string& source() const noexcept { return source_; }
    [[nodiscard]] const std::string& error() const noexcept { return error_; }

    // D-190 part 39: where the turn after (before) frame `from`'s starts, for the replay's jumps: the first frame of the
    // next turn, else the last frame; the first frame of this turn, or of the one before when already there.
    [[nodiscard]] std::size_t next_turn(std::size_t from) const;
    [[nodiscard]] std::size_t previous_turn(std::size_t from) const;

private:
    std::vector<Frame> frames_;
    std::string source_;
    std::string error_;
};

// The day `at` falls on by the player's own clock and time zone (not UTC's, a day off around midnight); not ok() when the
// system can't tell.
[[nodiscard]] std::chrono::year_month_day local_day(std::chrono::system_clock::time_point at);

// "2026-12-27 Chaos Space Marines vs Tyranids": an exported replay's file name without its extension, any character a file
// name can't have (on Windows too) left out.
[[nodiscard]] std::string replay_file_stem(const std::string& day, const std::string& side_a, const std::string& side_b);

}  // namespace wh40k::client
