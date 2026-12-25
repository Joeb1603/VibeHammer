#pragma once

// M182b (D-202): a move that is "not made" (D-168, D-198). A rule's move (a record's move step, a rule's Fall Back or
// Normal move) and a pile-in or consolidation of a rolled distance can't be reset to another move: revert_move keeps the
// unit at the same MoveModels decision. Committed with no model moved where staying put would not stand (a Fall Back
// move of an engaged unit with nowhere to go, a rolled pile-in that can't end as 12.03 asks), the move is not made:
// CommitUnitMove ends it with a UnitMoveReverted whose last reason is one of the two texts below. A player (the bot) asks
// commit_not_made whether its commit ends the move that way, and a log reader asks move_not_made of the event, so the
// two outcomes are told apart from a commit the engine refuses (03.01: the move reverted, the unit selected again).

#include <string_view>

#include "core/engine/events.hpp"
#include "core/state/game_state.hpp"

namespace wh40k::core {

inline constexpr std::string_view kRuleMoveNotMade = "D-168: no model was moved, so the rule's move is not made";
inline constexpr std::string_view kFightMoveNotMade =
    "D-198: no model was moved, so the move of the rolled distance is not made";

// Whether committing the move in progress now ends it "not made" (D-168, D-198): its end has problems
// (move_end_problems), no model has moved, and it is a rule's move (not Overrun's Normal move instead of a
// consolidation) or a pile-in or consolidation of a rolled distance. False with no move in progress.
[[nodiscard]] bool commit_not_made(const GameState& state);

// Whether `e` is such a move's end (its last reason one of the two texts above), not a move reverted (03.01).
[[nodiscard]] bool move_not_made(const event::UnitMoveReverted& e);

}  // namespace wh40k::core
