#pragma once

// M122 (D-124): the read-only side of the cards' rules beyond scoring (core/state/card_rules.hpp): a selection's
// candidates and how many to select, the data check. The engine applies them (core/engine/card_rules.cpp).

#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

#include "core/state/game_state.hpp"
#include "core/state/scoring.hpp"

namespace wh40k::core {

// A selection as its player makes it: who selects, what kind of item, the candidates (objective or terrain area
// indices, or unit ids, in a fixed order) and how many to select.
struct CardSelection {
    Side side = Side::A;
    ItemKind kind = ItemKind::Objective;
    std::vector<std::uint32_t> candidates;
    int min = 0;
    int max = 0;
    friend bool operator==(const CardSelection&, const CardSelection&) = default;
};

// The selection a due rule asks for now (the `otherwise` candidates when there are fewer than `min`; every candidate
// when there are fewer than `min` and no `otherwise`), or nothing when there is no candidate (or the due's unit is no
// longer on the battlefield with its tag).
[[nodiscard]] std::optional<CardSelection> card_selection(const GameState& state, const SelectionDue& due);

// The data check is check_scoring_data's (core/rules/scoring.hpp, citing D-124 for the rules).

}  // namespace wh40k::core
