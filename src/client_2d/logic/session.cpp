#include "session.hpp"

#include <algorithm>
#include <fstream>
#include <stdexcept>
#include <utility>
#include <variant>

#include "action_text.hpp"
#include "core/data/load_error.hpp"
#include "core/data/text_file.hpp"
#include "core/serialization/engine_json.hpp"
#include "core/serialization/json.hpp"

namespace wh40k::client {

namespace {

std::string side_name(core::Side s) { return s == core::Side::A ? "Side A" : "Side B"; }

}  // namespace

GameSession::GameSession(core::GameState initial, std::array<bool, 2> auto_roll, std::array<bool, 2> auto_decline)
    : match_(std::move(initial), core::RollMode::Paced), auto_roll_(auto_roll), auto_decline_(auto_decline) {
    log_.push_back(LogEntry{"Start", match_.events()});  // Match starts the game if it hasn't started
    note_checkpoint();                                     // D-184: step 0
    roll_automatically();                                  // D-095
}

GameSession::GameSession(core::GameState initial, NoAutoRoll) : match_(std::move(initial), core::RollMode::Paced) {
    log_.push_back(LogEntry{"Start", match_.events()});
    note_checkpoint();  // D-184: step 0
}

GameSession GameSession::new_game(core::GameState scenario, std::optional<std::uint64_t> seed,
                                  std::array<bool, 2> auto_roll, std::array<bool, 2> auto_decline) {
    if (seed) {
        scenario.dice.seed = *seed;  // M13: seed override at game start
        scenario.dice.position = 0;
    }
    return GameSession(std::move(scenario), auto_roll, auto_decline);
}

GameSession GameSession::from_steps(core::GameState initial, const std::vector<core::ReplayStep>& steps) {
    GameSession s(std::move(initial), NoAutoRoll{});
    for (std::size_t i = 0; i < steps.size(); ++i) {
        if (s.deciding_side() != steps[i].side) {
            throw core::DataError("step " + std::to_string(i + 1) + " is for " + side_name(steps[i].side) +
                                  ", but " + side_name(s.deciding_side()) + " must act");
        }
        const core::ValidationResult r = s.submit_one(steps[i].action);
        if (!r.ok()) {
            throw core::DataError("step " + std::to_string(i + 1) + " is invalid: " + r.reasons.front());
        }
    }
    return s;
}

nlohmann::json GameSession::to_save_json() const {
    return nlohmann::json{{"format", core::kReplayFormatCurrent},  // D-096, D-097, D-099, D-108, D-114, D-128, D-199 (9)
                          {"kind", "vibehammer-save"},
                          {"initial", initial()},
                          {"steps", history()},
                          {"state", state()}};
}

GameSession GameSession::from_save_json(const nlohmann::json& j) {
    try {
        if (!j.is_object() || !j.contains("kind")) {
            return GameSession(j.get<core::GameState>(), NoAutoRoll{});  // a bare GameState: no history
        }
        const nlohmann::json& format = j.at("format");
        const bool rolls_inline = format == core::kReplayFormatRollsInline;
        const bool rolls_recorded = format == core::kReplayFormatRollsRecorded;
        const bool windows_recorded = format == core::kReplayFormatWindowsRecorded;
        const bool reactions_recorded = format == core::kReplayFormatReactionsRecorded;
        const bool own_turn = format == core::kReplayFormatOwnTurnStratagems;
        const bool pre_battle = format == core::kReplayFormatPreBattle;
        if (j.at("kind") != "vibehammer-save" || (!rolls_inline && !rolls_recorded && !windows_recorded &&
                                                  !reactions_recorded && !own_turn && !pre_battle &&
                                                  !core::replay_format_paced(format.get<int>()))) {
            throw core::DataError("not a VibeHammer save (format 1 to 9)");
        }
        const core::GameState initial = j.at("initial").get<core::GameState>();
        std::vector<core::ReplayStep> steps = j.at("steps").get<std::vector<core::ReplayStep>>();
        if (rolls_inline) steps = core::with_roll_steps(initial, steps);  // D-095: format 1, every roll inside its step
        // D-096: format 2, without its windows and with a batch's damage in one roll.
        if (rolls_recorded) steps = core::with_roll_steps_from_format2(initial, steps);
        // D-097: format 3, without the windows that follow no roll (15.08, 15.11, 15.12).
        if (windows_recorded) steps = core::with_roll_steps_from_format3(initial, steps);
        // D-099: format 4, without the windows just after a charge move (15.06).
        if (reactions_recorded) steps = core::with_roll_steps_from_format4(initial, steps);
        // D-108: format 5, without the Resolve Pre-battle Abilities step (every scout move skipped; formats 1 to 4 too).
        if (own_turn) steps = core::with_roll_steps_from_format5(initial, steps);
        // D-114: format 6, without the windows just after a unit is selected to fight (15.03) and at the start of the
        // opponent's Shooting phase (15.10).
        if (pre_battle) steps = core::with_roll_steps_from_format6(initial, steps);
        // D-199 (M181b): formats 7 and 8, without the windows opened again once a core stratagem's effect is resolved.
        if (format == core::kReplayFormatLastCoreStratagems || format == core::kReplayFormatMissionSequence) {
            steps = core::with_roll_steps_from_format8(initial, steps);
        }
        GameSession s = from_steps(initial, steps);
        // D-199 (M181b): a save of format 8 or older taken while a core stratagem's effect was resolved (15.06, 15.07,
        // 15.08, 15.11) never kept the window that opens again after it; the game it plays keeps it, the rest the same.
        core::GameState played = s.state();
        if (format != core::kReplayFormatReopenedWindows) played.flow.reopen_window.reset();
        if (!(played == j.at("state").get<core::GameState>())) {
            throw core::DataError("the save's state does not match its initial state and steps");
        }
        return s;
    } catch (const nlohmann::json::exception& e) {
        throw core::DataError(std::string("not a valid VibeHammer save: ") + e.what());  // missing or bad fields
    }
}

void GameSession::save(const std::filesystem::path& path) const {
    if (path.has_parent_path()) std::filesystem::create_directories(path.parent_path());
    core::write_text_file(path, to_save_json().dump(2) + '\n');  // D-183: whole or not at all
}

GameSession GameSession::load(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) throw core::DataError("cannot read '" + path.string() + "'");
    nlohmann::json j;
    try {
        in >> j;
    } catch (const nlohmann::json::exception& e) {
        throw core::DataError("'" + path.string() + "' is not valid JSON: " + e.what());
    }
    return from_save_json(j);
}

core::Replay GameSession::to_replay(std::string description) const { return match_.to_replay(std::move(description)); }

bool GameSession::undo() {
    if (history().empty()) return false;
    truncate(history().size() - 1);
    return true;
}

void GameSession::truncate(std::size_t n) {
    const std::vector<core::ReplayStep>& h = history();
    if (n >= h.size()) return;
    // D-095: a roll is never taken back on its own: back to before the last step that isn't a roll. D-096: nor a
    // declined window. D-108: nor a scout move the session skipped for its side.
    const auto automatic = [this](const core::ReplayStep& step) {
        return std::holds_alternative<core::action::RollDice>(step.action) ||
               std::holds_alternative<core::action::DeclineStratagems>(step.action) ||
               (std::holds_alternative<core::action::SkipScoutMove>(step.action) && auto_skip_scouts(step.side));
    };
    while (n > 0 && automatic(h[n])) --n;
    rewind_to(n);  // D-184: from the latest checkpoint, the session's settings kept
    roll_automatically();
}

std::vector<std::size_t> GameSession::checkpoint_steps() const {
    std::vector<std::size_t> out;
    out.reserve(checkpoints_.size());
    for (const Checkpoint& c : checkpoints_) out.push_back(c.steps);
    return out;
}

void GameSession::note_checkpoint() {
    const std::size_t steps = history().size();
    if (steps % kCheckpointSteps != 0) return;
    if (!checkpoints_.empty() && checkpoints_.back().steps >= steps) return;
    checkpoints_.push_back(Checkpoint{steps, match_.events().size(), state()});
}

void GameSession::rewind_to(std::size_t n) {
    if (n >= history().size()) return;
    while (checkpoints_.size() > 1 && checkpoints_.back().steps > n) checkpoints_.pop_back();
    const Checkpoint c = checkpoints_.back();  // step 0's at least (the first is kept at construction)
    const std::vector<core::ReplayStep> again(history().begin() + static_cast<std::ptrdiff_t>(c.steps),
                                              history().begin() + static_cast<std::ptrdiff_t>(n));
    match_.rewind(c.steps, c.state, c.events);
    log_.erase(log_.begin() + static_cast<std::ptrdiff_t>(c.steps + 1), log_.end());  // "Start", then one per step
    for (const core::ReplayStep& step : again) {
        // Deterministic: each step was accepted from this very state before, so none is refused.
        if (!submit_one(step.action).ok()) throw std::logic_error("GameSession: a step was refused on undo");
    }
}

bool GameSession::declines_window() const {
    if (!core::window_pending(state())) return false;
    const core::Side side = state().pending->side;
    if (auto_decline(side)) return true;
    const std::vector<core::Stratagem>& declined = declined_[core::side_index(side)];
    if (declined.empty()) return false;
    // D-097: every stratagem the window offers is one the side doesn't play.
    const std::optional<core::WindowInfo> info = core::window_info(state());
    if (!info) return false;
    if (!info->rule_options.empty()) return false;  // M147 (D-149): a record's optional re-roll is no stratagem
    return std::all_of(info->options.begin(), info->options.end(), [&](const core::StratagemOption& o) {
        return std::find(declined.begin(), declined.end(), o.stratagem) != declined.end();
    });
}

bool GameSession::skips_scout_move() const {
    return state().pending && auto_skip_scouts(state().pending->side) &&
           core::unrecorded_pre_battle_answer(state()).has_value();
}

std::vector<core::GameAction> GameSession::roll_automatically() {
    std::vector<core::GameAction> made;
    while (state().pending) {
        const core::Side side = state().pending->side;
        core::GameAction answer;
        if (const auto* d = std::get_if<core::decision::RollDice>(&state().pending->kind); d && auto_roll(side)) {
            answer = core::action::RollDice{d->roll, d->unit};
        } else if (declines_window()) {
            answer = core::action::DeclineStratagems{};  // D-096, D-097
        } else if (skips_scout_move()) {
            answer = *core::unrecorded_pre_battle_answer(state());  // D-108: the lowest-id unit's skip
        } else {
            break;
        }
        if (!submit_one(answer).ok()) break;  // never refused; an engine error stops here
        made.push_back(answer);
    }
    return made;
}

std::vector<core::GameAction> GameSession::legal() const {
    if (!state().pending) return {};
    return core::legal_actions(state(), state().pending->side);
}

bool GameSession::declines(core::Side side, core::Stratagem s) const {
    if (auto_decline(side)) return true;
    const std::vector<core::Stratagem>& declined = declined_[core::side_index(side)];
    return std::find(declined.begin(), declined.end(), s) != declined.end();
}

std::vector<core::GameAction> GameSession::legal_offered() const {
    std::vector<core::GameAction> out = legal();
    if (!state().pending) return out;
    const core::Side side = state().pending->side;
    std::erase_if(out, [&](const core::GameAction& a) {
        const auto* u = std::get_if<core::action::UseStratagem>(&a);
        return u != nullptr && declines(side, u->stratagem);
    });
    return out;
}

core::Side GameSession::deciding_side() const {
    return state().pending ? state().pending->side : core::active_side(state());
}

core::ValidationResult GameSession::check(const core::GameAction& action) const {
    return core::validate_action(state(), deciding_side(), action);
}

core::ValidationResult GameSession::submit(const core::GameAction& action) {
    const std::size_t before = history().size();
    const core::ValidationResult v = submit_one(action);
    if (!v.ok()) return v;
    roll_automatically();  // D-095, D-096
    const bool stuck =
        (core::roll_pending(state()) && auto_roll(state().pending->side)) || declines_window() || skips_scout_move();
    if (stuck) {
        // An automatic answer failed (an engine error): take the action and its answers back, as if it had been refused.
        const core::ValidationResult failed = core::ValidationResult::failure(
            "Engine error (the action was not applied): a roll after it could not be made");
        rewind_to(before);  // D-184: from the latest checkpoint
        return failed;
    }
    return v;
}

core::ValidationResult GameSession::submit_one(const core::GameAction& action) {
    const core::Side side = deciding_side();
    const std::size_t before = match_.events().size();
    std::string heading = step_heading(match_.state(), side, action);  // D-185: before the action changes the state
    core::ValidationResult v;
    try {
        v = match_.submit(side, action);
    } catch (const std::exception& e) {
        // apply_action commits only on success, so the game is unchanged; report instead of crashing.
        return core::ValidationResult::failure(std::string("Engine error (the action was not applied): ") + e.what());
    }
    if (!v.ok()) return v;
    LogEntry entry;
    entry.label = "Step " + std::to_string(history().size()) + ": " + side_name(side) + " " +
                  std::string(core::action_name(action));
    if (const auto* r = std::get_if<core::action::RollDice>(&action)) {
        entry.label += " (" + std::string(core::roll_kind_name(r->roll)) + ")";  // D-095: which roll
    }
    entry.events.assign(match_.events().begin() + static_cast<std::ptrdiff_t>(before), match_.events().end());
    entry.heading = std::move(heading);
    log_.push_back(std::move(entry));
    note_checkpoint();  // D-184
    return v;
}

}  // namespace wh40k::client
