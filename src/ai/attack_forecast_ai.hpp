#pragma once

// D-160 (the playtest feedback of 2026-12-12, item 7): the client's forecaster (client::AttackForecaster): a Shoot or
// Fight action's expected outcome at each of its targets, from the bot's exact odds (analysis::evaluate_shots /
// evaluate_melee: core's own roll functions, D-054), with the army rules' records in play read as the bot reads them
// (records_view, D-156). Read-only: it never changes the state, and it uses no dice.

#include <vector>

#include "attack_forecast.hpp"  // client logic: AttackForecast
#include "core/engine/actions.hpp"
#include "core/state/game_state.hpp"

namespace wh40k::ai {

[[nodiscard]] std::vector<client::AttackForecast> forecast_attack(const core::GameState& state,
                                                                  const core::GameAction& action);

}  // namespace wh40k::ai
