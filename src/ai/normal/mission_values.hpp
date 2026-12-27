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

// D-188: how the bot reads the cards beyond D-136's one objective at a time and two scorings (MoveWeights keys; all 0:
// as before).
// - `sets` (MoveWeights::set_build): an objective not held is also worth its share of a set: what holding it adds once
//   the side holds every other objective, over the objectives the side doesn't hold now (so a set two or more short is
//   worth something, more as it builds up); the larger of that x `sets` and its value alone.
// - `late` (MoveWeights::late_cards): the scorings at the end of the battle (after the last battle round's second turn)
//   count too, x `late`, where they are not already this turn's or the next.
// - `hold_denial` (D-182) and `keep_holders` (D-188: a unit that alone holds an objective worth VP stays out of the attack
//   groups, so the area sets keep it there) are the army plan's.
struct CardReading {
    double sets = 0.0;
    double late = 0.0;
    double hold_denial = 0.0;
    bool keep_holders = false;
    friend bool operator==(const CardReading&, const CardReading&) = default;
};
[[nodiscard]] CardReading card_reading(const MoveWeights& weights);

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
[[nodiscard]] CardValues card_values(const core::GameState& state, core::Side us, const CardReading& reading = {});

// D-182: the scorings after the turn in progress (`now`) and after the next one (`next`), as card_values reads them.
struct ForecastPoints {
    std::vector<core::ScoringPoint> now;
    std::vector<core::ScoringPoint> next;
    std::vector<core::ScoringPoint> end;  // D-188: the end of the battle's, when neither `now` nor `next` has them
};
[[nodiscard]] ForecastPoints forecast_points(const core::GameState& state);

// What each objective is worth to `side` per scoring: D-084's ObjectiveArea::vp, or with `cards` (cards_on) the larger
// of the side's card values as this turn and as the next one end (and, with D-188's `late`, x late at the end of the
// battle).
[[nodiscard]] std::vector<int> area_vps(const core::GameState& state, core::Side side, bool cards,
                                        const CardReading& reading = {});

// D-188 (`sets`): objective_values with each objective not held also worth its best share of a set on the way up
// (CardReading::sets): the gain where it completes a row, shared by the pieces that takes.
[[nodiscard]] std::vector<int> objective_values_with_sets(const core::GameState& state, core::Side side,
                                                          std::span<const core::ScoringPoint> points, double sets);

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
    // D-188: `late`, CardReading::late (the end of the battle's scorings, x late x survive).
    CardPositions(const core::GameState& origin, const core::Unit& us, double late = 0.0);
    [[nodiscard]] double vp(std::span<const core::Position> ends, double survive);

private:
    core::GameState scratch_;
    core::UnitId unit_;
    core::Side side_ = core::Side::A;
    ForecastPoints points_;
    double late_ = 0.0;
    std::array<int, 6> base_{};  // ours now, theirs now, ours next, theirs next, ours at the end, theirs at the end
    std::array<int, 6> forecast() const;
};

// D-293 (MoveWeights::card_reach): where one of our units could stand at the end of our next turn to score our active
// cards then: a grid of spots over the battlefield, each with the VP our cards gain with the unit gathered about it,
// everything else as in `origin`, over the unit standing where it is. Only the spots that gain; none in our last turn.
struct CardSpot {
    core::Position at;
    double vp = 0.0;
};
[[nodiscard]] std::vector<CardSpot> card_spots(const core::GameState& origin, const core::Unit& us);

}  // namespace wh40k::ai::normal
