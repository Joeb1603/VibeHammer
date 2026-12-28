#pragma once

// M211b (D-244): an issue_order step's decision (D-232, OR2: an OFFICER, an Order and a unit in one answer, "issue no
// more Orders" last) as the action panel draws it: each Order once with what it does, and under it the units it can be
// issued to. The answers are the engine's own. No raylib.

#include <optional>
#include <string>
#include <vector>

#include "core/engine/actions.hpp"
#include "core/state/game_state.hpp"

namespace wh40k::client {

struct OrderAnswer {
    core::UnitId unit{};    // the unit the Order is issued to
    std::string label;      // "Kasrkin 3"; "Kasrkin 3, by Cadian Castellan (model 1)" where another OFFICER can issue it too
    core::GameAction action;
};
struct OrderChoiceGroup {
    std::string order;   // "Take Aim!"
    std::string effect;  // "Improve its BS by 1."
    std::vector<OrderAnswer> answers;
};
struct OrderChoice {
    std::string rule;      // "Voice Of Command"
    std::string question;  // "Issue an Order"; "Select an Order" for a unit's own (Warrior Elite)
    std::string help;      // who issues it and how many are left, and how long an Order lasts
    std::vector<OrderChoiceGroup> groups;  // in the Orders' order
    std::string done;                      // "Issue no more Orders"
    core::GameAction done_action;
};

// nullopt unless the pending decision is an issue_order step's.
[[nodiscard]] std::optional<OrderChoice> order_choice(const core::GameState& state);

}  // namespace wh40k::client
