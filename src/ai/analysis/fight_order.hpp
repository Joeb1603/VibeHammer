#pragma once

// M105 (D-107): 12.04's order for the bot's fight exchanges, through core's 24.13 query. In a Fight phase where neither
// unit made a charge move (two units still engaged from an earlier turn), the turn player's unit selects first, unless
// only the other unit is a Fights First unit by its datasheet: Resolve Fights First Combats starts with the turn player,
// who then has no Fights First unit, so "the other player selects their next unit". (After a charge both are Fights
// First units and the turn player selects first, as the exchanges always assumed.) No datasheet in data/units/ has the
// ability, so for every unit of ours this is false and the exchanges are as before.

#include "core/rules/core_abilities.hpp"
#include "core/state/game_state.hpp"

namespace wh40k::ai::analysis {

// In the Fight phase of `turn_players`' side, with neither unit having charged: does `other` fight first?
[[nodiscard]] inline bool other_fights_first(const core::Unit& turn_players, const core::Unit& other) {
    return core::has_fights_first(other) && !core::has_fights_first(turn_players);
}

}  // namespace wh40k::ai::analysis
