#pragma once

// D-293: what completing an action (16.01, D-122) would leave on the battlefield, for a player that weighs starting one
// (the bot): the EFFECT applied to a scratch copy, as the engine applies it. Nothing here starts an action in a game.

#include <cstddef>
#include <optional>

#include "core/state/game_state.hpp"
#include "core/state/mission_state.hpp"
#include "core/types/ids.hpp"

namespace wh40k::core {

// `scratch` as if `unit` had just completed `action` (an index into GameState::actions) on `subject`: the side's record
// and the turn history, the card's tag and operation marker, and, for an action that removes an operation marker, the
// one at `marker` (an index into MissionState::markers; none removed when absent). COMPLETES' condition is the caller's
// to check. The unit must be on the battlefield (logic_error otherwise).
void complete_action_on_scratch(GameState& scratch, UnitId unit, std::size_t action,
                                const std::optional<MissionSubject>& subject,
                                std::optional<std::size_t> marker = std::nullopt);

}  // namespace wh40k::core
