#pragma once

// M214 (D-245): what the bot remembers while it thinks, attached to its own copies of a state (Bot::decide).

#include <memory>

#include "core/state/sight_memo.hpp"
#include "core/state/spot_memo.hpp"

namespace wh40k::core {

// GameState's memos, none unless the bot attached them: never part of the state (operator== and the JSON ignore them).
// The copies of a state share them, so a state with one stays on one thread.
struct StateMemos {
    std::shared_ptr<SightMemo> sight;  // which model sees which
    std::shared_ptr<SpotMemo> spots;   // where a base stands in contact with another
    friend bool operator==(const StateMemos&, const StateMemos&) { return true; }
};

}  // namespace wh40k::core
