#pragma once

// D-182: the bot's answer to a mission card's selection (M122's SelectCardItems, D-124): each listed answer is played
// on a scratch copy and valued by core's scoring forecast (core/rules/scoring_forecast.hpp) for the card's player, at the
// scorings after this turn and after the next one (the better of the two, as area_vps reads them); the selecting player
// takes the most VP for its own card and the fewest for the opponent's. Ties, which are the rule at the moment of
// selection (a guard that isn't yet within range scores nothing):
// - a selection for one objective (Burden of Trust's guard, D-130): the unit closest to that objective, if it can be
//   within range of it after its next move (Move plus the advance's mean; with `records`, an OddsCache's records(), M
//   with the records' modifiers), a unit already named for another objective this turn after the others, else none
//   where none may be selected;
// - another selection of the player's own units (Beacon): the unit closest to the opponent's deployment zone;
// - anything else: the first listed (D-124's answer).

#include <cstdint>
#include <optional>
#include <vector>

#include "bot.hpp"
#include "core/engine/actions.hpp"
#include "core/state/game_state.hpp"

namespace wh40k::ai::normal {

[[nodiscard]] std::optional<PolicyResult> decide_card_items(const core::GameState& state, core::Side side,
                                                            const std::vector<core::GameAction>& legal,
                                                            std::uint64_t seed,
                                                            const core::GameState* records = nullptr);

}  // namespace wh40k::ai::normal
