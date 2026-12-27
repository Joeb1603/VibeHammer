#pragma once

// D-190 part 28: a side's stratagems (15.01) as the mockups' drawer groups them: those a unit can use now, each with its
// uses; those whose WHEN can still come this turn; those it can't. Which is which is core's (its legal answers and
// `stratagem_still_to_come`); no rules here (D-024) and no raylib.

#include <string>
#include <vector>

#include "army_rules_view.hpp"
#include "core/engine/actions.hpp"
#include "core/state/game_state.hpp"

namespace wh40k::client {

// A summary without the price at its end: "... each 4+ is a mortal wound (1CP)." -> "... is a mortal wound."
[[nodiscard]] std::string without_cost(std::string summary);

struct DrawerUse {
    core::UnitId unit;
    std::string label;  // "Use on Havocs 3"; a second way for the same unit in its action's words
    core::GameAction action;
    std::string full{};  // the action's own words, for the hover, when the label leaves something out
    friend bool operator==(const DrawerUse&, const DrawerUse&) = default;
};

struct DrawerCard {
    StratagemRow row;
    std::string name;   // "Let the Galaxy Burn"
    std::string price;  // "1 CP"
    std::string note;   // when it can be used, or why not
    std::vector<DrawerUse> uses;
    friend bool operator==(const DrawerCard&, const DrawerCard&) = default;
};

struct StratagemDrawer {
    core::Side side = core::Side::A;
    int command_points = 0;
    std::string rules;  // the side's detachment rules: "Veterans of the Long War"
    std::vector<DrawerCard> now;
    std::vector<DrawerCard> later;
    std::vector<DrawerCard> not_now;
    std::vector<DrawerCard> core_rest;  // the core ten not usable now but Command Re-roll, folded at the foot
    friend bool operator==(const StratagemDrawer&, const StratagemDrawer&) = default;
};
// Empty groups with army rules off.
[[nodiscard]] StratagemDrawer stratagem_drawer(const core::GameState& state, core::Side side);

}  // namespace wh40k::client
