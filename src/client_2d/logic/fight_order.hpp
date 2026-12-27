#pragma once

// D-190 part 25: the Fight phase's order, as the mockups list it: who has fought, who fights now, who can be picked next
// and who waits (12.04). Read from core's fight sequence, the units' flags and the log; display only (D-024).

#include <optional>
#include <string>
#include <vector>

#include "core/state/game_state.hpp"
#include "session.hpp"

namespace wh40k::client {

enum class FightTurn { Fought, Now, Next, Waiting };

struct FightOrderRow {
    core::UnitId unit;
    core::Side side = core::Side::A;
    std::string name;
    FightTurn turn = FightTurn::Waiting;
    std::string note;  // "charged · fought", "fighting now", "you pick next", "they pick after"
    friend bool operator==(const FightOrderRow&, const FightOrderRow&) = default;
};

struct FightOrder {
    std::vector<FightOrderRow> rows;
    std::string rule;   // how the order works now, in a sentence
    std::string after;  // while a unit fights: who is picked after it; empty when nobody is left
    friend bool operator==(const FightOrder&, const FightOrder&) = default;
};

// While the Fight step runs; nullopt otherwise. `you`: the human's side (nullopt: two humans, or none, so the sides are
// named). `log`: the session's, for the order the units fought in.
[[nodiscard]] std::optional<FightOrder> fight_order(const core::GameState& state, std::optional<core::Side> you,
                                                    const std::vector<LogEntry>* log);

}  // namespace wh40k::client
