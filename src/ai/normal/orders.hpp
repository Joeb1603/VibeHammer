#pragma once

// M202 (D-232): the bot's Orders, with its `orders` key on (MoveWeights): it uses every rule that issues Orders (Voice
// of Command's in its Command phase, a stratagem's or another rule's in its window), issues each Order to the unit that
// gains the most from it now, and also issues an Order to every other unit it can (OR3's "order_also"). An Order is
// read by the blocks its definition holds (a move, its shooting, its fighting, its defence, holding objectives), never
// by its name, and weighed against what the unit is about to do: in its player's turn before it moves, a unit with an
// enemy unit within its shooting reach shoots, one engaged fights, the rest move; in the opponent's turn every unit
// defends; a unit within range of an objective holds it. Legality only from the engine (D-054); deterministic.

#include <optional>
#include <vector>

#include "bot.hpp"
#include "core/engine/actions.hpp"
#include "core/state/game_state.hpp"
#include "normal/move_score.hpp"

namespace wh40k::ai::normal {

// The bot's answer to a decision about Orders (the window's use of a rule that issues them, its issue_order step's
// choice and its other units), or nullopt: not such a decision, or the key off.
[[nodiscard]] std::optional<PolicyResult> decide_orders(const core::GameState& state, core::Side side,
                                                        const std::vector<core::GameAction>& legal,
                                                        const MoveWeights& weights);

// The value to `side` of issuing the running issue_order step's option `option` now (0 for "issue no more Orders"), for
// tests and the decision above.
[[nodiscard]] double order_option_value(const core::GameState& state, std::uint32_t option);

// M212 (D-242): whether `answer` uses, in a window, a rule that issues Orders and has no use limit (Voice of Command).
// The chooser doesn't weigh one: it costs nothing and is always used, and the window opens again after each OFFICER's
// Orders, so the window's other rules are weighed once, when no more Orders are left, instead of once per OFFICER. A
// rule used once per battle round (Warrior Elite) is still weighed.
[[nodiscard]] bool is_free_orders_answer(const core::GameState& state, const core::GameAction& answer);

}  // namespace wh40k::ai::normal
