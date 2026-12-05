#pragma once

// M134 (D-136): what the objectives are worth in a mission-pack game, read from the mission's cards through core's
// read-only scoring forecast (core/rules/scoring_forecast.hpp), in place of D-084's per-objective VP
// (ObjectiveArea::vp, 0 there): the VP each side's own cards would give for controlling each objective at the scorings
// that read the battlefield as the turn in progress ends, and as the next one ends. Elsewhere (the house mission) the
// values are D-084's, as before.

#include <vector>

#include "core/state/game_state.hpp"

namespace wh40k::ai::normal {

struct MoveWeights;

// Whether the bot reads the cards: a mission-pack game and `key` (MoveWeights::mission_forecast) above 0.
[[nodiscard]] bool cards_on(const core::GameState& state, double key);
[[nodiscard]] bool cards_on(const core::GameState& state, const MoveWeights& weights);

// Per objective (Mission::objectives order), the VP of controlling it, timed from the turn in progress: `now`, at the
// scorings after this turn (its End of Turn step, the next Command phase); `next`, after the next turn.
struct CardValues {
    std::vector<int> ours_now;
    std::vector<int> theirs_now;
    std::vector<int> ours_next;
    std::vector<int> theirs_next;
};
[[nodiscard]] CardValues card_values(const core::GameState& state, core::Side us);

// What each objective is worth to `side` per scoring: D-084's ObjectiveArea::vp, or with `cards` (cards_on) the larger
// of the side's card values as this turn and as the next one end.
[[nodiscard]] std::vector<int> area_vps(const core::GameState& state, core::Side side, bool cards);

}  // namespace wh40k::ai::normal
