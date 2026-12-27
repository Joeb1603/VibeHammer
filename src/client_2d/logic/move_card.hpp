#pragma once

// D-190 part 23 (the review of 2026-12-26): the action panel while a unit moves, as the mockups draw it: a heading, what
// the move may be, and a list of checks that are ticked or crossed as models are dragged. Everything it says is core's
// (max_move_distance_mm, move_end_problems, the scoring forecast); no rules here (D-024).

#include <optional>
#include <string>
#include <vector>

#include "core/state/game_state.hpp"
#include "overlay_plan.hpp"

namespace wh40k::client {

enum class CheckState {
    Open,   // nothing has moved yet: neither right nor wrong
    Good,
    Bad,
    Points  // the mission's: what this move changes for the VP
};

struct MoveCheck {
    CheckState state = CheckState::Open;
    std::string text;    // "The unit stays together"
    std::string detail;  // Bad: core's reason; Points: "End of your turn: 2 → 4 VP"
    friend bool operator==(const MoveCheck&, const MoveCheck&) = default;
};

struct MoveCard {
    std::string heading;  // "ADVANCE", "CHARGE MOVE"
    core::UnitId unit;
    std::vector<core::UnitId> targets;  // a charge's or a fight move's enemy units
    std::string line;    // "10 of 10 models · up to 11\""
    std::string prompt;  // the bar under the board: "Drag Legionaries 5: up to 11\"."
    bool started = false;  // a model has been moved
    std::vector<MoveCheck> checks;
    std::vector<std::string> problems;  // core's reasons the move can't end where it is (empty: it can)
    friend bool operator==(const MoveCard&, const MoveCard&) = default;
};

// The move being made (a pending MoveModels decision); nullopt otherwise. `to`, `facings`: where the models being dragged
// would be dropped now: the card as it would be were they let go there.
[[nodiscard]] std::optional<MoveCard> move_card(const core::GameState& state, const PositionOverrides& to = {},
                                                const FacingOverrides& facings = {});

}  // namespace wh40k::client
