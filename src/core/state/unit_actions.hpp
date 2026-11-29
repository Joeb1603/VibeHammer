#pragma once

// M108 (D-110): actions (16). An action is data: the card of 16.01 (STARTS, UNITS, USE LIMIT, COMPLETES, EFFECT), held
// in GameState::actions (a scenario's "actions" block; no shipped scenario has one yet). A unit starts one as a decision
// of its player's (action::StartAction), performs it (Unit::performing) and completes it at its timing, unless it moves,
// leaves the battlefield or is battle-shocked first (16.01 Completing an Action, 01.07, FAQ Q16). The rules that use
// these values are in core/rules/unit_actions.hpp; the engine's part in engine/unit_actions.cpp. Named unit_actions so
// it is not mistaken for engine/actions.hpp (the engine's GameAction inputs).

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace wh40k::core {

// 16.01 STARTS: when the action is started. Every action of the missions in docs/gdmissions/missions/ starts in its
// player's Shooting phase; the engine offers it at the Shoot step (10.02), beside the units' shooting (D-110 part 3).
// Appended at the end only (JSON names).
enum class ActionStarts : std::uint8_t {
    YourShootingPhase,  // "Your Shooting phase" (the Shoot step, 10.02)
};

// 16.01 USE LIMIT: how many times friendly units can start it. Appended at the end only (JSON names).
enum class ActionUseLimit : std::uint8_t {
    OncePerTurn,  // "Once per turn": one start per player per turn
    Unlimited,    // "Unlimited"
};

// 16.01 COMPLETES: when it completes. Appended at the end only (JSON names).
enum class ActionCompletes : std::uint8_t {
    Immediately,  // "Immediately": as soon as it is started
    EndOfTurn,    // "End of the turn" / "End of your turn": the End of Turn step (07.02) of the turn it was started in
};

[[nodiscard]] std::string_view action_starts_name(ActionStarts v);        // "YourShootingPhase"; also the JSON name
[[nodiscard]] std::string_view action_use_limit_name(ActionUseLimit v);   // "OncePerTurn"
[[nodiscard]] std::string_view action_completes_name(ActionCompletes v);  // "EndOfTurn"
[[nodiscard]] std::optional<ActionStarts> action_starts_from_name(std::string_view name);
[[nodiscard]] std::optional<ActionUseLimit> action_use_limit_from_name(std::string_view name);
[[nodiscard]] std::optional<ActionCompletes> action_completes_from_name(std::string_view name);
// For the client: "your Shooting phase", "once per turn", "end of the turn".
[[nodiscard]] std::string_view action_starts_text(ActionStarts v);
[[nodiscard]] std::string_view action_use_limit_text(ActionUseLimit v);
[[nodiscard]] std::string_view action_completes_text(ActionCompletes v);

// 16.01: one action's card. Every field but `name` has a default, so a scenario names only what differs.
struct ActionDefinition {
    std::string name;  // e.g. "Test Beacon"
    ActionStarts starts = ActionStarts::YourShootingPhase;
    // STARTS' "from the second battle round onwards" (primary_reconnaissance.md): the first battle round it can start.
    int from_battle_round = 1;
    // UNITS: a friendly unit with one or more of these keywords (app 02.05.01: a unit has a keyword while one of its
    // models has it); empty: any friendly unit.
    std::vector<std::string> keywords;
    // UNITS: "within range of one objective" (14.01; D-094: a marker's 3"): a model of the unit within range of one or
    // more of the mission's objectives. Needs a mission.
    bool within_objective_range = false;
    ActionUseLimit use_limit = ActionUseLimit::OncePerTurn;
    ActionCompletes completes = ActionCompletes::EndOfTurn;
    // EFFECT, as text (shown by the client). The effect the engine applies is the completion itself: the
    // ActionCompleted event and the side's record (ActionRecord::completed), which a mission would score from (Phase 2).
    std::string effect;
    friend bool operator==(const ActionDefinition&, const ActionDefinition&) = default;
};

// 16.01: the action a unit is performing, from its start until it completes or does not (Unit::performing).
struct PerformingAction {
    std::size_t action = 0;  // an index into GameState::actions
    friend bool operator==(const PerformingAction&, const PerformingAction&) = default;
};

// 16.01 USE LIMIT and its completions: one side's record, each list indexed by action (sized to GameState::actions
// when the side first starts one; empty before).
struct ActionRecord {
    std::vector<int> started_this_turn;  // the starts this turn (USE LIMIT "once per turn"); zeroed when a turn ends
    std::vector<int> completed;          // the completions this battle (the EFFECT's record)
    [[nodiscard]] bool empty() const noexcept { return started_this_turn.empty() && completed.empty(); }
    friend bool operator==(const ActionRecord&, const ActionRecord&) = default;
};

}  // namespace wh40k::core
