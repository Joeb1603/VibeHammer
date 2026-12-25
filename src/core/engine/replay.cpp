#include "core/engine/replay.hpp"

#include "core/state/reserves.hpp"

#include <stdexcept>
#include <utility>
#include <variant>

#include "core/data/datasheet.hpp"
#include "core/data/load_error.hpp"
#include "core/data/scenario_loader.hpp"
#include "core/data/text_file.hpp"
#include "core/engine/engine.hpp"
#include "core/serialization/engine_json.hpp"
#include "core/serialization/json.hpp"

namespace wh40k::core {

// ---- JSON ----

void to_json(nlohmann::json& j, const ReplayStep& v) { j = Json{{"side", v.side}, {"action", v.action}}; }
void from_json(const nlohmann::json& j, ReplayStep& v) {
    j.at("side").get_to(v.side);
    action::from_json(j.at("action"), v.action);
}

void to_json(nlohmann::json& j, const ReplayInitial& v) {
    if (v.state) {
        j = Json{{"state", *v.state}};
    } else {
        j = Json{{"scenario", v.scenario.value_or("")}, {"seed", v.seed}};
    }
}
void from_json(const nlohmann::json& j, ReplayInitial& v) {
    v = ReplayInitial{};
    if (j.contains("state")) {
        v.state = j.at("state").get<GameState>();
    } else {
        v.scenario = j.at("scenario").get<std::string>();
        j.at("seed").get_to(v.seed);
    }
}

void to_json(nlohmann::json& j, const Replay& v) {
    j = Json{{"format", v.format},
             {"description", v.description},
             {"initial", v.initial},
             {"steps", v.steps},
             {"expect", v.expect}};
}
void from_json(const nlohmann::json& j, Replay& v) {
    j.at("format").get_to(v.format);
    if (v.format != kReplayFormatRollsInline && v.format != kReplayFormatRollsRecorded &&
        v.format != kReplayFormatWindowsRecorded && v.format != kReplayFormatReactionsRecorded &&
        v.format != kReplayFormatOwnTurnStratagems && v.format != kReplayFormatPreBattle &&
        v.format != kReplayFormatLastCoreStratagems && v.format != kReplayFormatMissionSequence &&  // D-128
        v.format != kReplayFormatReopenedWindows) {  // D-199
        throw DataError("replay: unsupported format " + std::to_string(v.format));
    }
    j.at("description").get_to(v.description);
    j.at("initial").get_to(v.initial);
    j.at("steps").get_to(v.steps);
    v.expect = j.contains("expect") ? j.at("expect") : Json();
}

Replay load_replay(const std::filesystem::path& path) {
    try {
        return read_json_file(path).get<Replay>();
    } catch (const Json::exception& e) {
        throw DataError("replay '" + path.string() + "': " + e.what());
    }
}

void save_replay(const Replay& replay, const std::filesystem::path& path) {
    write_text_file(path, Json(replay).dump(2) + '\n');  // D-183: whole or not at all
}

// ---- running ----

GameState replay_initial_state(const Replay& replay, const std::filesystem::path& repo_root) {
    if (replay.initial.state) {
        return *replay.initial.state;
    }
    if (!replay.initial.scenario) {
        throw DataError("replay: initial state needs a scenario or a state");
    }
    GameState state = load_scenario(repo_root / *replay.initial.scenario, repo_root);
    state.dice = DiceState{replay.initial.seed, 0};
    return state;
}

bool pre_battle_decision_pending(const GameState& state) {
    return state.pending.has_value() && std::holds_alternative<decision::PreBattleAbilities>(state.pending->kind);
}

std::optional<GameAction> unrecorded_pre_battle_answer(const GameState& state) {
    if (!pre_battle_decision_pending(state) || !state.flow.pre_battle) return std::nullopt;
    for (const UnitId id : state.flow.pre_battle->units) {
        const Unit* u = state.find_unit(id);
        if (u == nullptr) u = find_in_reserves(state, id);  // M110 (D-112): 24.31's reserves option, skipped too
        if (u != nullptr && u->side == state.pending->side) return action::SkipScoutMove{id};
    }
    return std::nullopt;
}

namespace {

// D-108: whether a recorded step answers the Resolve Pre-battle Abilities step itself (an older format's file written by
// a builder that plays it: a format-1 inline Match records the answers like any other choice).
bool answers_pre_battle(const ReplayStep* next) {
    return next != nullptr && (std::holds_alternative<action::StartScoutMove>(next->action) ||
                               std::holds_alternative<action::SkipScoutMove>(next->action));
}

// D-108: every PreBattleAbilities decision waiting in `match` answered as an older file stands for (no scout move),
// unless `next`, the file's next recorded step, answers it itself.
void skip_pre_battle(Match& match, const ReplayStep* next = nullptr) {
    if (answers_pre_battle(next)) return;
    while (const std::optional<GameAction> skip = unrecorded_pre_battle_answer(match.state())) {
        const ValidationResult v = match.submit(match.state().pending->side, *skip);
        if (!v.ok()) throw std::logic_error("D-108: a scout move could not be skipped: " + v.reasons.front());
    }
}

// The same on a state played inline (a format-1 replay).
void skip_pre_battle_inline(GameState& state, std::vector<GameEvent>& events, const ReplayStep* next) {
    if (answers_pre_battle(next)) return;
    while (const std::optional<GameAction> skip = unrecorded_pre_battle_answer(state)) {
        auto more = apply_action(state, state.pending->side, *skip);
        events.insert(events.end(), more.begin(), more.end());
    }
}

bool damage_roll_pending(const GameState& state) {
    return roll_pending(state) && std::get<decision::RollDice>(state.pending->kind).roll == RollKind::Damage;
}

// D-095 / D-096: answers, in `match` (a paced one), every roll and window its last step led to: each roll made, each
// window declined, each recorded as a step (what format 1 leaves out).
void answer_all(Match& match, const ReplayStep* next) {
    skip_pre_battle(match, next);  // D-108: format 1 recorded no scout move unless its next step answers the step
    while (roll_pending(match.state()) || window_pending(match.state())) {
        const PendingDecision& p = *match.state().pending;
        GameAction answer = action::DeclineStratagems{};
        if (const auto* d = std::get_if<decision::RollDice>(&p.kind)) answer = action::RollDice{d->roll, d->unit};
        const ValidationResult v = match.submit(p.side, answer);
        if (!v.ok()) throw std::logic_error("D-096: an unrecorded roll or window was refused: " + v.reasons.front());
        skip_pre_battle(match, next);
    }
}

// D-096: declines every window waiting in `match` (format 2 recorded none).
void decline_windows(Match& match) {
    while (window_pending(match.state())) {
        const ValidationResult v = match.submit(match.state().pending->side, action::DeclineStratagems{});
        if (!v.ok()) throw std::logic_error("D-096: a window could not be declined: " + v.reasons.front());
    }
}

// D-096: after a recorded format-2 Damage roll (a batch's in one), the batch's further per-attack Damage rolls.
void more_damage_rolls(Match& match) {
    for (decline_windows(match); damage_roll_pending(match.state()); decline_windows(match)) {
        const auto& d = std::get<decision::RollDice>(match.state().pending->kind);
        const ValidationResult v = match.submit(match.state().pending->side, action::RollDice{d.roll, d.unit});
        if (!v.ok()) throw std::logic_error("D-096: a damage roll was refused: " + v.reasons.front());
    }
}

// D-097, D-099: a window of a timing `format` didn't record: format 3 none of D-097's (EndOfPhase, AfterAttacks) and
// D-099's (AfterChargeMove); format 4 none of D-099's.
bool unrecorded_window_pending(const GameState& state, int format) {
    if (!window_pending(state)) return false;
    // M181b (D-199): formats 1 to 8 none opened again once a core stratagem's effect was resolved.
    if (state.flow.window && state.flow.window->reopened) return format < kReplayFormatReopenedWindows;
    const WindowTiming t = std::get<decision::UseStratagems>(state.pending->kind).timing;
    // D-114 (M112): formats 1 to 6 none of D-114's (AfterSelectedToFight, StartOfPhase).
    if (t == WindowTiming::AfterSelectedToFight || t == WindowTiming::StartOfPhase) {
        return format < kReplayFormatLastCoreStratagems;
    }
    if (t == WindowTiming::AfterChargeMove) return format < kReplayFormatOwnTurnStratagems;
    return format < kReplayFormatReactionsRecorded && (t == WindowTiming::EndOfPhase || t == WindowTiming::AfterAttacks);
}

// Declines every window waiting in `match` of a timing `format` didn't record.
void decline_unrecorded_windows(Match& match, int format) {
    while (unrecorded_window_pending(match.state(), format)) {
        const ValidationResult v = match.submit(match.state().pending->side, action::DeclineStratagems{});
        if (!v.ok()) throw std::logic_error("D-097: a window could not be declined: " + v.reasons.front());
    }
}

bool is_damage_roll(const GameAction& a) {
    const auto* r = std::get_if<action::RollDice>(&a);
    return r != nullptr && r->roll == RollKind::Damage;
}

// D-096: plays a format-2 step list in `match` step by step (see with_roll_steps_from_format2). The first step that
// doesn't validate is returned with its reasons; the match stops before it.
std::optional<std::pair<std::size_t, ValidationResult>> play_format2(Match& match, const std::vector<ReplayStep>& steps) {
    for (std::size_t i = 0; i < steps.size(); ++i) {
        decline_windows(match);
        skip_pre_battle(match, &steps[i]);  // D-108
        ValidationResult v = match.submit(steps[i].side, steps[i].action);
        if (!v.ok()) return std::make_pair(i, std::move(v));
        if (is_damage_roll(steps[i].action)) more_damage_rolls(match);
    }
    decline_windows(match);
    skip_pre_battle(match);
    return std::nullopt;
}

// D-097, D-099: plays a format-3 or format-4 step list in `match` step by step (see with_roll_steps_from_format3 and
// with_roll_steps_from_format4), as play_format2.
// D-108 (M106): format 5 too (no window to decline: only the scout moves are skipped).
// D-114 (M112): format 6 too (D-114's windows declined; it recorded the scout moves, so none is skipped).
// M181b (D-199): formats 7 and 8 too (only the windows opened again declined).
std::optional<std::pair<std::size_t, ValidationResult>> play_format3_to_8(Match& match,
                                                                          const std::vector<ReplayStep>& steps,
                                                                          int format) {
    const bool skip_scouts = format < kReplayFormatPreBattle;
    for (std::size_t i = 0; i < steps.size(); ++i) {
        decline_unrecorded_windows(match, format);
        if (skip_scouts) skip_pre_battle(match, &steps[i]);  // D-108
        ValidationResult v = match.submit(steps[i].side, steps[i].action);
        if (!v.ok()) return std::make_pair(i, std::move(v));
    }
    decline_unrecorded_windows(match, format);
    if (skip_scouts) skip_pre_battle(match);
    return std::nullopt;
}

}  // namespace

ReplayResult run_replay(const Replay& replay, const std::filesystem::path& repo_root) {
    ReplayResult r;
    if (replay.format == kReplayFormatRollsRecorded || replay.format == kReplayFormatWindowsRecorded ||
        replay.format == kReplayFormatReactionsRecorded || replay.format == kReplayFormatOwnTurnStratagems ||
        replay.format == kReplayFormatPreBattle || replay.format == kReplayFormatLastCoreStratagems ||
        replay.format == kReplayFormatMissionSequence) {
        // D-096: format 2, D-097: format 3, D-099: format 4, D-108: format 5, D-114: format 6 and D-199: formats 7 and
        // 8, played as their format-9 form (the same game).
        Match match(replay_initial_state(replay, repo_root), RollMode::Paced);
        auto failed = replay.format == kReplayFormatRollsRecorded ? play_format2(match, replay.steps)
                                                                  : play_format3_to_8(match, replay.steps, replay.format);
        if (failed) {
            r.failed_step = failed->first;
            r.reasons = std::move(failed->second.reasons);
        }
        r.final_state = match.state();
        r.events = match.events();
        return r;
    }
    const bool paced = replay_format_paced(replay.format);  // D-095, D-096, D-097, D-099, D-108, D-114, D-128, D-199
    r.final_state = replay_initial_state(replay, repo_root);
    if (r.final_state.flow.stage == Stage::NotStarted) {
        auto events = paced ? start_game_paced(r.final_state) : start_game(r.final_state);
        r.events.insert(r.events.end(), events.begin(), events.end());
    }
    for (std::size_t i = 0; i < replay.steps.size(); ++i) {
        const ReplayStep& step = replay.steps[i];
        if (!paced) skip_pre_battle_inline(r.final_state, r.events, &step);  // D-108: format 1 recorded no scout move
        ValidationResult v = validate_action(r.final_state, step.side, step.action);
        if (!v.ok()) {
            r.failed_step = i;
            r.reasons = std::move(v.reasons);
            return r;
        }
        auto events = paced ? apply_action_paced(r.final_state, step.side, step.action)
                            : apply_action(r.final_state, step.side, step.action);
        r.events.insert(r.events.end(), events.begin(), events.end());
    }
    if (!paced) skip_pre_battle_inline(r.final_state, r.events, nullptr);
    return r;
}

std::vector<ReplayStep> with_roll_steps(GameState initial, const std::vector<ReplayStep>& steps) {
    Match match(std::move(initial), RollMode::Paced);
    answer_all(match, steps.empty() ? nullptr : &steps.front());
    for (std::size_t i = 0; i < steps.size(); ++i) {
        const ValidationResult v = match.submit(steps[i].side, steps[i].action);
        if (!v.ok()) {
            throw DataError("step " + std::to_string(i + 1) + " is invalid: " + v.reasons.front());
        }
        answer_all(match, i + 1 < steps.size() ? &steps[i + 1] : nullptr);
    }
    return match.steps();
}

std::vector<ReplayStep> with_roll_steps_from_format2(GameState initial, const std::vector<ReplayStep>& steps) {
    Match match(std::move(initial), RollMode::Paced);
    if (auto failed = play_format2(match, steps)) {
        throw DataError("step " + std::to_string(failed->first + 1) + " is invalid: " +
                        failed->second.reasons.front());
    }
    return match.steps();
}

std::vector<ReplayStep> with_roll_steps_from_format3(GameState initial, const std::vector<ReplayStep>& steps) {
    Match match(std::move(initial), RollMode::Paced);
    if (auto failed = play_format3_to_8(match, steps, kReplayFormatWindowsRecorded)) {
        throw DataError("step " + std::to_string(failed->first + 1) + " is invalid: " +
                        failed->second.reasons.front());
    }
    return match.steps();
}

std::vector<ReplayStep> with_roll_steps_from_format4(GameState initial, const std::vector<ReplayStep>& steps) {
    Match match(std::move(initial), RollMode::Paced);
    if (auto failed = play_format3_to_8(match, steps, kReplayFormatReactionsRecorded)) {
        throw DataError("step " + std::to_string(failed->first + 1) + " is invalid: " +
                        failed->second.reasons.front());
    }
    return match.steps();
}

std::vector<ReplayStep> with_roll_steps_from_format5(GameState initial, const std::vector<ReplayStep>& steps) {
    Match match(std::move(initial), RollMode::Paced);
    if (auto failed = play_format3_to_8(match, steps, kReplayFormatOwnTurnStratagems)) {  // D-108
        throw DataError("step " + std::to_string(failed->first + 1) + " is invalid: " +
                        failed->second.reasons.front());
    }
    return match.steps();
}

std::vector<ReplayStep> with_roll_steps_from_format6(GameState initial, const std::vector<ReplayStep>& steps) {
    Match match(std::move(initial), RollMode::Paced);
    if (auto failed = play_format3_to_8(match, steps, kReplayFormatPreBattle)) {  // D-114
        throw DataError("step " + std::to_string(failed->first + 1) + " is invalid: " +
                        failed->second.reasons.front());
    }
    return match.steps();
}

std::vector<ReplayStep> with_roll_steps_from_format8(GameState initial, const std::vector<ReplayStep>& steps) {
    Match match(std::move(initial), RollMode::Paced);
    if (auto failed = play_format3_to_8(match, steps, kReplayFormatMissionSequence)) {  // D-199
        throw DataError("step " + std::to_string(failed->first + 1) + " is invalid: " +
                        failed->second.reasons.front());
    }
    return match.steps();
}

Replay with_roll_steps(const Replay& replay, const std::filesystem::path& repo_root) {
    if (replay.format == kReplayFormatReopenedWindows) return replay;
    Replay out = replay;
    out.format = kReplayFormatReopenedWindows;  // D-199
    GameState initial = replay_initial_state(replay, repo_root);
    if (replay.format == kReplayFormatMissionSequence || replay.format == kReplayFormatLastCoreStratagems) {
        // D-199: the windows opened again declined (D-128: format 7 is format 8 with the same steps).
        out.steps = with_roll_steps_from_format8(std::move(initial), replay.steps);
    } else if (replay.format == kReplayFormatPreBattle) {
        out.steps = with_roll_steps_from_format6(std::move(initial), replay.steps);  // D-114
    } else if (replay.format == kReplayFormatOwnTurnStratagems) {
        out.steps = with_roll_steps_from_format5(std::move(initial), replay.steps);  // D-108
    } else if (replay.format == kReplayFormatReactionsRecorded) {
        out.steps = with_roll_steps_from_format4(std::move(initial), replay.steps);  // D-099
    } else if (replay.format == kReplayFormatWindowsRecorded) {
        out.steps = with_roll_steps_from_format3(std::move(initial), replay.steps);
    } else if (replay.format == kReplayFormatRollsRecorded) {
        out.steps = with_roll_steps_from_format2(std::move(initial), replay.steps);
    } else {
        out.steps = with_roll_steps(std::move(initial), replay.steps);
    }
    return out;
}

nlohmann::json replay_expectation(const GameState& state) {
    Json models = Json::array();
    for (const Unit& u : state.units) {
        for (const Model& m : u.models) {
            Json e{{"unit", u.id},
                   {"model", m.id},
                   {"wounds_remaining", m.wounds_remaining},
                   {"x_mm", m.position.x},
                   {"y_mm", m.position.y}};
            if (m.facing_deg != 0.0f) e["facing_deg"] = m.facing_deg;  // D-074: omitted when 0 (old files unchanged)
            models.push_back(std::move(e));
        }
    }
    Json result = nullptr;
    if (state.result) {
        result = *state.result;
    }
    return Json{{"stage", state.flow.stage},
                {"battle_round", state.flow.battle_round},
                {"result", result},
                {"models", models}};
}

// ---- Match ----

Match::Match(GameState initial, RollMode mode) : initial_(std::move(initial)), state_(initial_), mode_(mode) {
    if (state_.flow.stage == Stage::NotStarted) {
        events_ = mode_ == RollMode::Paced ? start_game_paced(state_) : start_game(state_);
    }
}

ValidationResult Match::submit(Side side, const GameAction& action) {
    ValidationResult v = validate_action(state_, side, action);
    if (!v.ok()) {
        return v;
    }
    SeededDice dice(state_.dice);  // as apply_action's 3-argument overload, with the reused scratch copy (M54)
    auto events = mode_ == RollMode::Paced ? apply_action_paced(state_, side, action, dice, scratch_.state)
                                           : apply_action(state_, side, action, dice, scratch_.state);
    events_.insert(events_.end(), events.begin(), events.end());
    steps_.push_back(ReplayStep{side, action});
    return v;
}

void Match::rewind(std::size_t steps, GameState state, std::size_t events) {
    if (steps > steps_.size() || events > events_.size()) {
        throw std::logic_error("Match::rewind: past the match's end");
    }
    steps_.erase(steps_.begin() + static_cast<std::ptrdiff_t>(steps), steps_.end());
    events_.erase(events_.begin() + static_cast<std::ptrdiff_t>(events), events_.end());
    state_ = std::move(state);
}

Replay Match::to_replay(std::string description) const {
    Replay r;
    r.format = mode_ == RollMode::Paced ? kReplayFormatCurrent : kReplayFormatRollsInline;
    r.description = std::move(description);
    r.initial.state = initial_;
    r.steps = steps_;
    r.expect = replay_expectation(state_);
    return r;
}

}  // namespace wh40k::core
