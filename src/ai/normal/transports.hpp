#pragma once

// M111 (D-113): the bot's transports (18). It answers every new decision: an embarked unit disembarks at its first chance
// in Move Units (after the bot's units on the battlefield have moved, so after its TRANSPORT's own move: a Rapid
// Disembark then, a Tactical one when the TRANSPORT stayed), at the engine's proposal, and never by a Combat Disembark
// (it stays embarked instead); a disembark set-up takes the engine's proposal (or cancels without one); an emergency
// disembark takes the engine's plan (or CannotSetUp); a Tactical Disembark's move is a Normal move planned as any other;
// no unit embarks and no Firing Deck weapon is taken (the shooting plan fires the TRANSPORT's own weapons). `ride`
// (MoveWeights, 0 or 1): stay embarked while the TRANSPORT is more than 12" from every enemy unit, and embark after a
// move that ends more than 12" from every enemy unit. Deterministic; legality only from the engine.

#include <optional>
#include <vector>

#include "bot.hpp"
#include "core/engine/actions.hpp"
#include "core/state/game_state.hpp"
#include "normal/move_score.hpp"

namespace wh40k::ai::normal {

// 12": the distance `ride` keeps an embarked unit aboard (or embarks one) beyond, from every enemy unit.
inline constexpr float kRideKeepAwayIn = 12.0f;

// The Move Units decision (09.02) once only embarked units are left to select (`legal` holds only their answers): the
// lowest-id one disembarks or stays embarked.
[[nodiscard]] std::optional<PolicyResult> decide_disembark(const core::GameState& state,
                                                           const std::vector<core::GameAction>& legal,
                                                           const MoveWeights& weights);
// 18.04 DisembarkSetUp: the engine's proposal, else CancelDisembark. 18.05 EmergencyDisembark: the plan, else
// CannotSetUp.
[[nodiscard]] std::optional<PolicyResult> decide_disembark_set_up(const core::GameState& state,
                                                                  const std::vector<core::GameAction>& legal);
// 18.04 DisembarkedMove: a Normal move (then planned by the movement policy).
[[nodiscard]] std::optional<PolicyResult> decide_disembarked_move(const std::vector<core::GameAction>& legal);
// 18.02 Embark: declined, unless `ride` and the unit is more than 12" from every enemy unit (the first TRANSPORT offered).
[[nodiscard]] std::optional<PolicyResult> decide_embark(const core::GameState& state,
                                                        const std::vector<core::GameAction>& legal,
                                                        const MoveWeights& weights);

}  // namespace wh40k::ai::normal
