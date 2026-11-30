#pragma once

// M113 (D-115): the bot's flying and surging (21). It answers both new decisions:
// - 21.03's TakeToTheSkies: with Hover (24.17) it always takes to the skies (no distance lost, more ways to move: rules
//   knowledge, takes_to_the_skies_by_default); otherwise it stays on the ground, unless the move planner chose to take
//   to the skies for a normal or fall-back move (`take_to_the_skies` on: normal/movement.cpp plans both ways), whose plan
//   answers the decision itself.
// - 21.02's SurgeMove: with `surge` on, a surge move at the first closest enemy unit (its models placed by the charge's
//   auto move, D-056, continue_charge_move); declined at 0, and when the offer comes back after a move that didn't
//   stand (D-005: its roll stands, so it would only fail again).
// Deterministic; legality only from the engine.

#include <optional>
#include <vector>

#include "bot.hpp"
#include "core/engine/actions.hpp"
#include "core/state/game_state.hpp"
#include "normal/move_score.hpp"

namespace wh40k::ai::normal {

[[nodiscard]] std::optional<PolicyResult> decide_take_to_the_skies(const core::GameState& state,
                                                                   const std::vector<core::GameAction>& legal);
// M115 (D-117): 24.35's GainMobile: never (a battle-shock risk for a passage our scenarios don't need; no key).
[[nodiscard]] std::optional<PolicyResult> decide_gain_mobile(const core::GameState& state,
                                                             const std::vector<core::GameAction>& legal);
[[nodiscard]] std::optional<PolicyResult> decide_surge_move(const core::GameState& state,
                                                            const std::vector<core::GameAction>& legal,
                                                            const MoveWeights& weights);

}  // namespace wh40k::ai::normal
