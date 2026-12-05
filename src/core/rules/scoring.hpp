#pragma once

// M121 (D-123): the scoring language's read-only side: counting a set's items, testing a row, evaluating a block as the
// Tournament Companion combines its rows, when a block is due, D-084's house card, and the data check. The engine scores
// with these (core/engine/scoring.cpp); the bot's forecast (M134) can call them on a copy.

#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

#include "core/state/game_state.hpp"
#include "core/state/scoring.hpp"

namespace wh40k::core {

// The items a count yields for the card's player `side` (objective or area indices, unit ids, model or marker indices,
// quarter indices), in a fixed order. `those`: the items "those" refers to (empty when there are none).
[[nodiscard]] std::vector<std::uint32_t> count_items(const GameState& state, Side side, const ScoringCount& count,
                                                     const std::vector<std::uint32_t>& those);

// A row's outcome in one scoring: whether it was achieved, the items its test counted, and the VP it is worth.
struct RowOutcome {
    bool achieved = false;
    std::vector<std::uint32_t> items;
    int vp = 0;
    friend bool operator==(const RowOutcome&, const RowOutcome&) = default;
};

// One scoring of a block for its card's player: each row's outcome, combined (an `or` chain gives only its highest
// achieved row VP; a cumulative row needs the row above achieved), before any cap. Rows that don't score have vp 0.
[[nodiscard]] std::vector<RowOutcome> evaluate_block(const GameState& state, Side side, const ScoringBlock& block);

// The moments the engine scores at (07.02, 07.03, 08.01, 08.05), for the turn's player `turn_side`.
enum class ScoringMoment : std::uint8_t {
    StartOfCommandPhase,  // 08.01 (D-084)
    EndOfCommandPhase,    // 08.05
    EndOfTurn,            // the End of Turn step (07.02)
    EndOfLastRound,       // the End of Battle Round step of the last battle round (07.03)
    EndOfBattle,          // after the last battle round
};

// Whether the block is scored for its card's player `side` at this moment of `turn_side`'s turn in the current battle
// round (its rounds and its trigger).
[[nodiscard]] bool block_due(const GameState& state, const ScoringBlock& block, Side side, ScoringMoment moment,
                             Side turn_side);
// M134 (D-136): the same in battle round `round` (the forecast's later turns).
[[nodiscard]] bool block_due(const GameState& state, const ScoringBlock& block, Side side, ScoringMoment moment,
                             Side turn_side, int round);

// D-084 (re-expressed in M121): the house mission's card for `side`, built from its block: from first_scoring_round,
// at the start of the side's Command phase, a row per objective worth VP to the side ("you control <objective>").
[[nodiscard]] ScoringCard house_scoring_card(const Mission& mission, Side side);

// The battle rounds a block covers, inclusive (last_round 0: to the last battle round).
[[nodiscard]] int block_last_round(const GameState& state, const ScoringBlock& block);

// D-123: refuses (DataError, naming `where`) cards the game can't score: no name, no blocks or rows, rounds outside
// 1 .. battle_rounds, an `or` or cumulative first row, a filter its set doesn't take, a nested filter that isn't an
// objective's, "those" items of another kind, a tag without a name, an action no card or scenario has, counts that
// need mission state, a deployment map or terrain the game doesn't have, VP or caps outside 0 .. 1000, a per-round
// record that isn't one per battle round.
void check_scoring_data(const GameState& state, std::string_view where);

}  // namespace wh40k::core
