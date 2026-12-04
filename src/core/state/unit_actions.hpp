#pragma once

// M108 (D-110): actions (16); M120 (D-122): the mission pack's actions (subjects, conditions, effects). An action is data: the card of 16.01 (STARTS, UNITS, USE LIMIT, COMPLETES, EFFECT), held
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

#include "core/state/mission.hpp"
#include "core/state/mission_state.hpp"
#include "core/types/ids.hpp"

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

// ---- M120 (D-122): the mission pack's actions (docs/gdmissions/missions/) ----

// UNITS' "within range of one objective" / "within one terrain area" / EFFECT's "select one enemy unit": what the
// card's "that objective", "that terrain area" or selected unit is. The player selects it as the unit starts the action
// (action::StartAction::subject). Appended at the end only (JSON names).
enum class ActionSubject : std::uint8_t {
    None,         // no subject (M108's actions)
    Objective,    // an objective the unit is within range of (14.01)
    TerrainArea,  // a terrain area the unit is within (D-009)
    EnemyUnit,    // an enemy unit on the battlefield (Surveil the Foe)
};
// UNITS: where the subject terrain area must be. Appended at the end only (JSON names).
enum class ActionArea : std::uint8_t {
    Any,
    NotWithinYourTerritory,       // Plunder: "a terrain area that is not within your territory"
    WithinOpponentsTerritory,     // Vanguard Operation: "one terrain area that is within your opponent's territory"
    ObjectiveOrNotWithinYourZone, // Booby Trap: "within range of one objective (excluding your home objective) or
                                  // within one terrain area that is not within your deployment zone"
};
// COMPLETES' condition ("End of your turn, if ..."). Appended at the end only (JSON names).
enum class ActionCondition : std::uint8_t {
    None,
    UnitControlsSubject,   // "if your unit controls that objective" / "if that unit is controlling that objective"
    NoEnemyWithinSubject,  // Vanguard Operation: "if no enemy units are within that terrain area"
};
// RESTRICTIONS. Appended at the end only (JSON names).
enum class ActionRestriction : std::uint8_t {
    None,
    NotWithOnlyOneMarker,  // Sensor Sweep: "cannot start this action if there is only one operation marker on the
                           // battlefield"
};

[[nodiscard]] std::string_view action_subject_name(ActionSubject v);  // "Objective"; also the JSON name
[[nodiscard]] std::string_view action_area_name(ActionArea v);
[[nodiscard]] std::string_view action_condition_name(ActionCondition v);
[[nodiscard]] std::string_view action_restriction_name(ActionRestriction v);
[[nodiscard]] std::optional<ActionSubject> action_subject_from_name(std::string_view name);
[[nodiscard]] std::optional<ActionArea> action_area_from_name(std::string_view name);
[[nodiscard]] std::optional<ActionCondition> action_condition_from_name(std::string_view name);
[[nodiscard]] std::optional<ActionRestriction> action_restriction_from_name(std::string_view name);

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
    // ActionCompleted event and the side's record (ActionRecord::completed), which a mission scores from (M121), and the
    // M120 effects below.
    std::string effect;

    // ---- M120 (D-122): the mission pack's cards. Every field has a default (JSON: omitted at it), so M108's actions
    // read and write as before. ----
    // The player whose card this is (UNITS' "friendly unit"): only that player's units can start it. nullopt: both
    // players (M108's actions).
    std::optional<Side> side;
    // UNITS: the subject the unit starts it with, and what it must be.
    ActionSubject subject = ActionSubject::None;
    // An Objective subject: of this kind ("one central objective"); Unspecified: any objective.
    ObjectiveKind objective_kind = ObjectiveKind::Unspecified;
    // An Objective subject (or Booby Trap's objective): "(excluding your home objective)".
    bool exclude_home_objective = false;
    // An Objective subject: "that does not have any of your operation markers within range of it" (Extract
    // Intelligence; D-121's markers within range).
    bool no_own_markers = false;
    // A TerrainArea subject: where it must be.
    ActionArea area = ActionArea::Any;
    // The subject has no tag of this name of your army's ("that is not decoyed", "that you have not yet trapped", "that
    // has not been surveilled this turn": a tag that lasts until the end of the turn). Empty: no such condition.
    std::string not_tagged;
    // An EnemyUnit subject: within this many inches of the unit and visible to it ("within 18\" of and visible to your
    // unit"). Must be above 0 for an EnemyUnit subject.
    float enemy_within_in = 0.0f;
    // USE LIMIT's "Each unit that starts this action this phase must be within range of a different objective" (or
    // "within a different terrain area"): no two starts of it by one player this phase with the same subject.
    bool different_subject = false;
    // COMPLETES' condition, checked at the end of the turn (14.02's controlling at that point).
    ActionCondition completes_if = ActionCondition::None;
    ActionRestriction restriction = ActionRestriction::None;
    // EFFECT: the subject gets this tag of your army's (D-121), with this lifetime ("until the end of the turn": the
    // surveilled enemy unit). Empty: no tag.
    std::string effect_tag;
    TagLifetime effect_tag_lifetime = TagLifetime::Battle;
    // EFFECT: "place one of your operation markers within range of that objective" / "within that terrain area": one
    // of your operation markers is attached to the subject (D-120).
    bool effect_place_marker = false;
    // EFFECT: "remove one operation marker from the battlefield" (Sensor Sweep): which one is the player's decision at
    // the completion (decision::RemoveOperationMarker). Only with COMPLETES at the end of the turn.
    bool effect_remove_marker = false;
    // M127 (D-129): the secondary card whose action this is: only a player for whom that card is active can start it
    // (both players' decks have it, so `side` is unset). JSON "secondary", omitted when empty.
    std::string secondary;
    friend bool operator==(const ActionDefinition&, const ActionDefinition&) = default;
};

// 16.01: the action a unit is performing, from its start until it completes or does not (Unit::performing).
struct PerformingAction {
    std::size_t action = 0;  // an index into GameState::actions
    // M120 (D-122): its subject ("that objective"), for an action that has one. JSON "subject", omitted when absent.
    std::optional<MissionSubject> subject;
    friend bool operator==(const PerformingAction&, const PerformingAction&) = default;
};

// M120 (D-122): one start this phase of an action with a different-subject USE LIMIT.
struct ActionStartRecord {
    std::size_t action = 0;
    MissionSubject subject;
    friend bool operator==(const ActionStartRecord&, const ActionStartRecord&) = default;
};

// 16.01 USE LIMIT and its completions: one side's record, each list indexed by action (sized to GameState::actions
// when the side first starts one; empty before).
struct ActionRecord {
    std::vector<int> started_this_turn;  // the starts this turn (USE LIMIT "once per turn"); zeroed when a turn ends
    std::vector<int> completed;          // the completions this battle (the EFFECT's record)
    // M120 (D-122): the subjects of this phase's starts of different-subject actions; cleared when the phase ends. JSON
    // "subjects_this_phase", omitted when empty.
    std::vector<ActionStartRecord> subjects_this_phase;
    [[nodiscard]] bool empty() const noexcept {
        return started_this_turn.empty() && completed.empty() && subjects_this_phase.empty();
    }
    friend bool operator==(const ActionRecord&, const ActionRecord&) = default;
};

}  // namespace wh40k::core
