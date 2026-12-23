#include "wound_table.hpp"

#include "core/rules/attack_sequence.hpp"

namespace wh40k::client {

std::vector<WoundTableRow> wound_table(int strength, int toughness) {
    std::vector<WoundTableRow> rows = {
        {"S twice T or more", 2, false},
        {"S greater than T", 3, false},
        {"S equal to T", 4, false},
        {"S less than T", 5, false},
        {"S half T or less", 6, false},
    };
    const int need = core::required_wound_roll(strength, toughness);  // 05.02: core's row
    for (WoundTableRow& r : rows) r.applies = r.need == need;
    return rows;
}

}  // namespace wh40k::client
