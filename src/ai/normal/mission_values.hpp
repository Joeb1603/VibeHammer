#pragma once

// M134 (D-136): what the objectives are worth in a mission-pack game, read from the mission's cards through core's
// read-only scoring forecast (core/rules/scoring_forecast.hpp), in place of D-084's per-objective VP
// (ObjectiveArea::vp, 0 there): the VP each side's own cards would give for controlling each objective at the scorings
// that read the battlefield as the turn in progress ends, and as the next one ends. Elsewhere (the house mission) the
// values are D-084's, as before.

#include <array>
#include <span>
#include <vector>

#include "core/rules/scoring_forecast.hpp"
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

// D-182: the scorings after the turn in progress (`now`) and after the next one (`next`), as card_values reads them.
struct ForecastPoints {
    std::vector<core::ScoringPoint> now;
    std::vector<core::ScoringPoint> next;
};
[[nodiscard]] ForecastPoints forecast_points(const core::GameState& state);

// What each objective is worth to `side` per scoring: D-084's ObjectiveArea::vp, or with `cards` (cards_on) the larger
// of the side's card values as this turn and as the next one end.
[[nodiscard]] std::vector<int> area_vps(const core::GameState& state, core::Side side, bool cards);

// D-182 (MoveWeights::card_positions): whether an active card of either player counts units by where they stand (a
// row over the units set, a guard's tag about a unit within range): what moving a unit can change on the cards.
[[nodiscard]] bool cards_read_positions(const core::GameState& state);

// D-182: what the active cards (both players') would score for where one of our units ends its move, everything else as
// in `origin`: the VP our cards gain less the VP the opponent's cards gain, at the scorings after this turn (as it
// ends, read before the enemy acts) and after the next one (x `survive`, the share of the unit left then; a unit gone
// scores nothing there). Control stays as it is (the objective terms value it). Built once per move decision: one
// scratch copy, the unit's models placed on it for each end.
class CardPositions {
public:
    CardPositions(const core::GameState& origin, const core::Unit& us);
    [[nodiscard]] double vp(std::span<const core::Position> ends, double survive);

private:
    core::GameState scratch_;
    core::UnitId unit_;
    core::Side side_ = core::Side::A;
    ForecastPoints points_;
    std::array<int, 4> base_{};  // ours now, theirs now, ours next, theirs next
    std::array<int, 4> forecast() const;
};

}  // namespace wh40k::ai::normal
