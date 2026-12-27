#pragma once

// Human-readable labels for actions, for the decision panel's buttons. Formatting only.

#include <optional>
#include <string>
#include <vector>

#include "core/engine/actions.hpp"
#include "core/engine/engine.hpp"
#include "core/rules/move_types.hpp"
#include "core/state/game_state.hpp"

namespace wh40k::client {

[[nodiscard]] std::string action_label(const core::GameState& state, const core::GameAction& action);
// D-190 part 27 (Joe's playtest of 2026-12-26: "hovering over things should highlight them"): the units an action names,
// for their rings on the board while its button is under the mouse: the unit that acts, the enemy or TRANSPORT it is
// about and the units a selection holds, each once and in that order; none for an action about no unit. A model's
// action (a wound healed) names its unit. Only units on the battlefield.
[[nodiscard]] std::vector<core::UnitId> action_units(const core::GameState& state, const core::GameAction& action);
// Look A (D-190, part 4): a move type as the player reads it ("Remain stationary", "Fall back", "Pile-in"; core's
// names are identifiers such as "RemainStationary").
[[nodiscard]] std::string move_type_words(core::MoveType type);

// D-185 (the playability review's item 3): a log step's heading in words, from the state before it: the side's army
// name and the action as its button reads ("Tyranids: Declare charge: Termagants 2").
[[nodiscard]] std::string step_heading(const core::GameState& before, core::Side side, const core::GameAction& action);

// D-097: the label of declining a window that follows no roll: "No stratagem"; M169 (D-176, the user's answer 9 of
// 2026-12-14): "Decline" when it offers only a rule's use (no stratagem), "Use none" when it offers both.
[[nodiscard]] std::string window_decline_label(const core::WindowInfo& info);

// D-095 (M94): what a roll is called, as the dice pop-up's cards title it: "Hit rolls", "Charge roll", "Attack dice".
[[nodiscard]] std::string roll_label(core::RollKind roll);
// M108 (D-110): what the unit is doing (16.01), for its hover box: "Performing the action Test Beacon (completes at the
// end of the turn)"; nullopt when it performs none.
// M113 (D-115): a hint under the headline for 21.03's TakeToTheSkies and 21.02's SurgeMove decisions; nullopt otherwise.
// M133 (D-135): and mission_hint's for the mission decisions.
[[nodiscard]] std::optional<std::string> decision_hint(const core::GameState& state);
// M153 (D-155): the decision panel's headline: core's describe, with a record's rule named in place of its index for
// ChooseRuleOption and SelectRuleTargets ("Side A: choose one of Dark Pacts' 2 options (D-150)").
[[nodiscard]] std::string decision_headline(const core::GameState& state, const core::PendingDecision& pending);
// M133 (D-135): a hint for the Attacker's choice (step 5), a secondary mission step (the card in words) and the marker
// an action removes; nullopt for any other decision.
[[nodiscard]] std::optional<std::string> mission_hint(const core::GameState& state);
// M113 (D-115): a line under a move in progress that takes to the skies, or a surge move; nullopt otherwise.
[[nodiscard]] std::optional<std::string> move_note(const core::GameState& state);

[[nodiscard]] std::optional<std::string> performing_text(const core::GameState& state, const core::Unit& unit);

}  // namespace wh40k::client
