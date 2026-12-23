#pragma once

// Look A (D-190): the wound roll's table (05.02) for a wound roll's card, its five rows in words with the row that
// applies to this Strength and Toughness lit (Joe's ask of 2026-12-22). The row is core's own (required_wound_roll),
// so the card can never disagree with the roll. Display only (D-024). No raylib.

#include <string>
#include <vector>

namespace wh40k::client {

struct WoundTableRow {
    std::string when;   // "S twice T or more"
    int need = 0;       // 2 .. 6
    bool applies = false;
    friend bool operator==(const WoundTableRow&, const WoundTableRow&) = default;
};

// The five rows of 05.02, strongest first; exactly one applies to `strength` against `toughness`.
[[nodiscard]] std::vector<WoundTableRow> wound_table(int strength, int toughness);

}  // namespace wh40k::client
