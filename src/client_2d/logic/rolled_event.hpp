#pragma once

// D-190 part 25: a roll's event as it stands: the roll itself, or the one a re-roll (15.02 Command Re-roll, D-096) or a
// rule's change (D-149) rebuilt from its new dice. The log keeps both, so a view that reads the last one is right.

#include <variant>

#include "core/engine/events.hpp"

namespace wh40k::client {

// The `T` a re-roll or a rule's change left (ChargeRolled, BattleShockRolled, ...); nullptr for any other event.
template <class T>
[[nodiscard]] const T* rerolled_event(const core::GameEvent& ev) {
    if (const auto* d = std::get_if<core::event::DiceRerolled>(&ev)) return std::get_if<T>(&d->result);
    if (const auto* c = std::get_if<core::event::RollChangedByRule>(&ev)) return std::get_if<T>(&c->result);
    return nullptr;
}

// The same, or the roll as first made.
template <class T>
[[nodiscard]] const T* rolled_event(const core::GameEvent& ev) {
    if (const auto* first = std::get_if<T>(&ev)) return first;
    return rerolled_event<T>(ev);
}

}  // namespace wh40k::client
