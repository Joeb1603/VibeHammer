#include "timeline.hpp"

#include <algorithm>
#include <chrono>
#include <ctime>
#include <string_view>
#include <utility>

#include "action_text.hpp"
#include "core/data/load_error.hpp"
#include "core/engine/engine.hpp"

namespace wh40k::client {

namespace {

// D-095 (M94): a format-2 replay records each roll as a step (the engine paced); format 1 makes them inside the steps.
Frame first_frame(core::GameState state, bool paced) {
    Frame f;
    if (state.flow.stage == core::Stage::NotStarted) {
        f.events = paced ? core::start_game_paced(state) : core::start_game(state);
    }
    f.state = std::move(state);
    f.label = "Start";
    return f;
}

std::string side_name(core::Side s) { return s == core::Side::A ? "Side A" : "Side B"; }

}  // namespace

Timeline Timeline::from_replay(const core::Replay& given, const std::filesystem::path& repo_root,
                               std::string source) {
    Timeline t;
    t.source_ = std::move(source);
    // D-096: a format-2 replay is shown as its format-5 form (its windows declined, its damage rolled per attack), and
    // D-097: a format-3 one too (the windows that follow no roll declined), and D-099: a format-4 one (the windows just
    // after a charge move declined); format 1 still plays inline.
    core::Replay replay = given;
    if (replay.format == core::kReplayFormatRollsRecorded || replay.format == core::kReplayFormatWindowsRecorded ||
        replay.format == core::kReplayFormatReactionsRecorded || replay.format == core::kReplayFormatOwnTurnStratagems ||
        replay.format == core::kReplayFormatPreBattle || replay.format == core::kReplayFormatLastCoreStratagems ||
        replay.format == core::kReplayFormatMissionSequence) {
        // D-199 (M181b): and a format-7 or format-8 one with the windows opened again (after 15.06, 15.07, 15.08 and
        // 15.11's effects) declined.
        // D-114: and a format-6 one with the windows of 15.03 and 15.10 declined.
        // D-108: and a format-5 one with its scout moves skipped (the Resolve Pre-battle Abilities step it never met).
        try {
            replay = core::with_roll_steps(given, repo_root);
        } catch (const core::DataError& e) {
            t.error_ = e.what();
            t.frames_.push_back(first_frame(core::replay_initial_state(given, repo_root), true));
            return t;
        }
    }
    const bool paced = core::replay_format_paced(replay.format);  // format 9 (D-199) once converted
    t.frames_.push_back(first_frame(core::replay_initial_state(replay, repo_root), paced));
    // D-108: a format-1 replay plays inline and never met the Resolve Pre-battle Abilities step: each scout move is
    // skipped there, a frame of its own.
    const auto skip_pre_battle = [&t, paced]() {
        if (paced) return;
        while (const std::optional<core::GameAction> skip = core::unrecorded_pre_battle_answer(t.frames_.back().state)) {
            Frame next;
            next.state = t.frames_.back().state;
            const core::Side side = next.state.pending->side;
            next.events = core::apply_action(next.state, side, *skip);
            next.label = "No scout move (not recorded, D-108): " + side_name(side) + " " + std::string(core::action_name(*skip));
            t.frames_.push_back(std::move(next));
        }
    };
    for (std::size_t i = 0; i < replay.steps.size(); ++i) {
        skip_pre_battle();
        const core::ReplayStep& step = replay.steps[i];
        Frame next;
        next.state = t.frames_.back().state;
        const core::ValidationResult v = core::validate_action(next.state, step.side, step.action);
        if (!v.ok()) {
            t.error_ = "Step " + std::to_string(i + 1) + " is invalid: " + v.reasons.front();
            break;
        }
        next.heading = step_heading(next.state, step.side, step.action);  // D-185: before the action
        next.events = paced ? core::apply_action_paced(next.state, step.side, step.action)
                            : core::apply_action(next.state, step.side, step.action);
        next.label = "Step " + std::to_string(i + 1) + ": " + side_name(step.side) + " " +
                     std::string(core::action_name(step.action));
        t.frames_.push_back(std::move(next));
    }
    if (t.error_.empty()) skip_pre_battle();
    return t;
}

namespace {
bool same_turn(const Frame& a, const Frame& b) {
    const core::FlowState& x = a.state.flow;
    const core::FlowState& y = b.state.flow;
    return x.battle_round == y.battle_round && x.turn_in_round == y.turn_in_round;
}
}  // namespace

std::size_t Timeline::next_turn(std::size_t from) const {
    if (frames_.empty()) return 0;
    std::size_t i = std::min(from, frames_.size() - 1);
    while (i + 1 < frames_.size()) {
        ++i;
        if (!same_turn(frames_[i], frames_[i - 1])) break;
    }
    return i;
}

std::size_t Timeline::previous_turn(std::size_t from) const {
    if (frames_.empty()) return 0;
    std::size_t i = std::min(from, frames_.size() - 1);
    if (i > 0) --i;  // at a turn's start already: the turn before
    while (i > 0 && same_turn(frames_[i], frames_[i - 1])) --i;
    return i;
}

std::chrono::year_month_day local_day(std::chrono::system_clock::time_point at) {
    // Not std::chrono::current_zone: it loads the time zone database (an exception where it can't be loaded).
    const std::time_t t = std::chrono::system_clock::to_time_t(at);
    std::tm local{};
#ifdef _WIN32
    if (localtime_s(&local, &t) != 0) return {};
#else
    if (localtime_r(&t, &local) == nullptr) return {};
#endif
    return std::chrono::year_month_day{std::chrono::year{local.tm_year + 1900},
                                       std::chrono::month{static_cast<unsigned>(local.tm_mon + 1)},
                                       std::chrono::day{static_cast<unsigned>(local.tm_mday)}};
}

std::string replay_file_stem(const std::string& day, const std::string& side_a, const std::string& side_b) {
    static constexpr std::string_view kBarred = "<>:\"/\\|?*";
    std::string out;
    for (const char c : day + " " + side_a + " vs " + side_b) {
        if (static_cast<unsigned char>(c) >= 0x20 && kBarred.find(c) == std::string_view::npos) out += c;
    }
    return out;
}

}  // namespace wh40k::client
