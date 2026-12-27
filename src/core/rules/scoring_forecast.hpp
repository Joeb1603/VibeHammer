#pragma once

// M134 (D-136): a read-only forecast of a mission's scoring (roadmap Phase 5, item 1): what a side's cards would score
// at the scorings that read the battlefield as a turn ends, were it as it is now, and what controlling each objective
// is worth to them there. The bot values objectives with it in a mission-pack game; nothing here changes the state.

#include <optional>
#include <span>
#include <vector>

#include "core/rules/scoring.hpp"
#include "core/state/game_state.hpp"

namespace wh40k::core {

// One scoring: a moment of `turn_side`'s turn in battle round `round` (ScoringMoment, as the engine scores).
struct ScoringPoint {
    ScoringMoment moment = ScoringMoment::EndOfTurn;
    Side turn_side = Side::A;
    int round = 1;
    friend bool operator==(const ScoringPoint&, const ScoringPoint&) = default;
};

// The scorings that read the battlefield as `turn_side`'s turn in battle round `round` ends (14.02.01: control is
// determined as each phase ends, and nothing moves between the end of a turn and the next Command phase's end): that
// turn's End of Turn step, then the next player's Command phase (its start and its end), or, after the last battle
// round's second turn, the end of that round and of the battle. Empty outside 1 .. battle_rounds.
[[nodiscard]] std::vector<ScoringPoint> scorings_after_turn(const GameState& state, Side turn_side, int round);

// The VP `side`'s cards would score at `points` were the battlefield as in `state`: each active card's blocks due there
// (block_due), its achieved rows (evaluate_block), up to the block's cap, the card's cap left and the source's battle
// and battle-round caps (Mission::vp_caps; a round's cap counts what was scored in the current round only when the
// point is in it). D-084's house card counts as the engine scores it (no cap). A Tactical secondary card counts as if
// achieved.
[[nodiscard]] int forecast_vp(const GameState& state, Side side, std::span<const ScoringPoint> points);
// D-293: forecast_vp over a run of turns: each battle round's points at that round's cap, and what they score written
// into `scratch`'s cards (ScoringCard::vp_by_round), so the next call has only what the caps leave. A Tactical card that
// scores is no longer active (D-129: achieved, it is discarded).
int count_forecast_vp(GameState& scratch, Side side, std::span<const ScoringPoint> points);

// Per objective (Mission::objectives order): forecast_vp with `side` controlling it less forecast_vp with nobody
// controlling it, every other objective as it is (14.02); never below 0. Empty without a mission.
[[nodiscard]] std::vector<int> objective_values(const GameState& state, Side side, std::span<const ScoringPoint> points);

// D-190 (look A part 10): what destroying `target` now would add to `side`'s VP at the scorings after the turn in
// progress (scorings_after_turn of its player and round): forecast_vp with the unit destroyed by `by` (its models and
// the unit recorded in the turn history as the engine records them, D-121, and the unit off the battlefield) less
// forecast_vp as things stand; never below 0. Objective control is left as it is (14.02.01: determined as phases end).
// 0 without a mission, outside the battle or for a unit not on the battlefield. Read-only (one scratch copy).
[[nodiscard]] int destroy_value(const GameState& state, Side side, UnitId target, std::optional<UnitId> by);

// D-190 (look A part 11): the objectives whose control by the card's player, every other objective as it is (14.02),
// would make row `row` of block `block` of card `card` achieved (evaluate_block); empty when no objective would, or when
// the row is achieved already. Read-only (one scratch copy).
[[nodiscard]] std::vector<std::size_t> objectives_for_row(const GameState& state, std::size_t card, std::size_t block,
                                                         std::size_t row);

// D-293 (the playtest of 2026-12-26): per unit of `side`'s opponent on the battlefield (GameState::units order, a unit
// with models), what destroying it is worth at `points`: the VP `side`'s cards gain less the VP the opponent's cards
// gain, were it destroyed now by `by` (nullopt: by no unit) with every model, as the engine records it in the mission
// state's turn history (its starting objectives and areas, its starting strength, each model's CHARACTER keyword and W;
// `by`'s objectives within range) and removes its models (as destroy_value). Below 0 when our cards score for it while it
// stands (Surveil the Foe). Objective control is left as it is (the objective values'). All 0 without a mission that
// keeps its state (Mission::state).
struct KillValue {
    UnitId unit;
    int vp = 0;
    friend bool operator==(const KillValue&, const KillValue&) = default;
};
[[nodiscard]] std::vector<KillValue> kill_values(const GameState& state, Side side, std::span<const ScoringPoint> points,
                                                 std::optional<UnitId> by = std::nullopt);

}  // namespace wh40k::core
