#pragma once

// M119 (D-121): the mission state's mutators, for the cards' rules (M120's action effects, M122's card rules) and the
// tests. Each needs a game with mission state (Mission::state; logic_error otherwise, a programmer error) and returns the
// event that reports it. The engine records the turn history itself (engine/mission_state.cpp).

#include <cstddef>
#include <optional>
#include <string_view>

#include "core/engine/events.hpp"
#include "core/state/game_state.hpp"
#include "core/state/mission_state.hpp"

namespace wh40k::core {

// Adds the tag, dated this battle turn (its `turn` is set), or re-dates the one with its name, subject and owner (own
// decision, D-121): TagAdded. A subject (or `about`) out of range is a logic_error.
GameEvent add_tag(GameState& state, MissionTag tag);
// Removes the tag `name` on `subject` owned by `owner`: TagRemoved, or nothing when there is none.
std::optional<GameEvent> remove_tag(GameState& state, std::string_view name, const MissionSubject& subject, Side owner);
// Places one of `owner`'s operation markers on (attached to) an objective or a terrain area, dated this battle turn:
// OperationMarkerPlaced. A unit, or an index out of range, is a logic_error.
GameEvent place_operation_marker(GameState& state, Side owner, const MissionSubject& place);
// Removes the operation marker (an index into MissionState::markers): OperationMarkerRemoved.
GameEvent remove_operation_marker(GameState& state, std::size_t index);

}  // namespace wh40k::core
