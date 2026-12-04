#pragma once

// M127 (D-129): the secondary missions' read-only side (core/state/secondary.hpp): the deck's cards, each player's
// active cards, the Fixed missions a player can select, WHEN DRAWN's conditions, the card a deck card becomes when it is
// active, whether a Tactical card's conditions are met, and the data check. The engine is engine/secondaries.cpp.

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/rules/scoring.hpp"
#include "core/state/game_state.hpp"
#include "core/state/secondary.hpp"

namespace wh40k::core {

// Whether the game's mission has a secondary deck (a mission-pack game whose mission file names one).
[[nodiscard]] bool has_secondaries(const GameState& state);

// `side`'s hand (nullptr without secondaries).
[[nodiscard]] const SecondaryHand* secondary_hand(const GameState& state, Side side);

// The deck's card of that name, or nullptr.
[[nodiscard]] const SecondaryCard* find_secondary_card(const GameState& state, std::string_view name);

// The index in Mission::cards of `side`'s secondary card of that name (active or not), or none.
[[nodiscard]] std::optional<std::size_t> secondary_card_index(const GameState& state, Side side, std::string_view name);

// The indices in Mission::cards of `side`'s active secondary cards, in order.
[[nodiscard]] std::vector<std::size_t> active_secondaries(const GameState& state, Side side);

// Whether `side` has an active secondary card of that name ("If the <card> Secondary Mission is active for you").
[[nodiscard]] bool secondary_active(const GameState& state, Side side, std::string_view name);

// Step 6: the deck's cards that can be selected as Fixed missions, and every pair of them (deck order).
[[nodiscard]] std::vector<std::string> fixed_cards(const GameState& state);
[[nodiscard]] std::vector<std::vector<std::string>> fixed_pairs(const GameState& state);

// Whether a card `side` has just drawn is redrawn by its WHEN DRAWN section now: it has a redraw, each of its conditions
// holds and a card is left in `side`'s deck to draw.
[[nodiscard]] bool when_drawn_redraw_applies(const GameState& state, Side side, const SecondaryCard& card);

// The card `card` is for `side` while active in `mode`: its Fixed or Tactical blocks, a Fixed card's cap (the mission's
// per-Fixed-card cap, VpCaps::fixed_card), its rules.
[[nodiscard]] ScoringCard secondary_scoring_card(const GameState& state, const SecondaryCard& card, Side side,
                                                 SecondaryMode mode);

// Whether `side`'s secondary card Mission::cards[ci] has a block due at `moment` of `turn_side`'s turn with a row
// achieved (the Companion's "if you met the conditions").
[[nodiscard]] bool secondary_conditions_met(const GameState& state, std::size_t ci, ScoringMoment moment,
                                            Side turn_side);

// The number of D6 a draw from a deck of `n` cards rolls at a time (D-129: the smallest k with 6^k >= n).
[[nodiscard]] int secondary_draw_dice(std::size_t n);

// D-129: refuses (DataError, naming `where`) a secondary deck the game can't play: no cards or duplicate names, a card
// without Tactical blocks, a Fixed card without blocks, a block scored at a moment other than the end of a turn or of
// the last battle round, a WHEN DRAWN condition without a redraw or naming a card not in the deck, an action of a card
// not in the deck, a hand naming cards not in the deck, a deck without a mission-pack game; and each card's blocks and
// rules through check_scoring_data.
void check_secondary_data(const GameState& state, std::string_view where);

}  // namespace wh40k::core
