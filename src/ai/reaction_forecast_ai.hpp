#pragma once

// D-190 part 25: the client's reaction forecaster (client::ReactionForecaster): the attacks being made at the unit an
// answer is about, as they stand and with the answer used, from the bot's exact odds and core's own values. The answer is
// tried on a scratch copy with the bot's own dice (Simulator, D-054); the game's state and dice are never touched.

#include <optional>

#include "core/engine/actions.hpp"
#include "core/state/game_state.hpp"
#include "reaction_card.hpp"  // client logic: ReactionForecast

namespace wh40k::ai {

// nullopt when no attacks wait or some are already resolved, the answer's unit isn't one of their targets, or the answer
// can't be tried.
[[nodiscard]] std::optional<client::ReactionForecast> forecast_reaction(const core::GameState& state,
                                                                        const core::GameAction& answer);

}  // namespace wh40k::ai
