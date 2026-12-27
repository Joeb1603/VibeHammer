#pragma once

// D-190 part 31: the action panel while a side sets its units up by hand (D-081, D-082 part 2): which unit to place next,
// then that unit's checks as it is dragged, as the mockups' Movement panel. Every verdict is core's
// (set_up_problem_details, through DeployPlan::problems); no rules here (D-024).

#include <optional>
#include <string>
#include <vector>

#include "core/state/deployment.hpp"
#include "core/state/game_state.hpp"
#include "deploy_plan.hpp"
#include "move_card.hpp"

namespace wh40k::client {

struct DeployRow {
    core::UnitId unit;
    std::string name;  // "Legionaries 1 + Chaos Lord"
    std::string line;  // "11 models, 275 pts"
    friend bool operator==(const DeployRow&, const DeployRow&) = default;
};

struct DeployChooser {
    core::Side side = core::Side::A;
    std::string title;            // "Which unit next?"
    std::string line;             // "1 of your 4 units set up. They have 8 to go."
    std::vector<DeployRow> rows;  // the side's units still to place, in id order (D-081)
    friend bool operator==(const DeployChooser&, const DeployChooser&) = default;
};
// The pending DeployUnits decision's units to pick from; nullopt for any other decision.
[[nodiscard]] std::optional<DeployChooser> deploy_chooser(const core::GameState& state);
// The unit that needs no question: the only one its side has left to place; nullopt when there is a choice (or none).
[[nodiscard]] std::optional<core::UnitId> only_undeployed(const core::GameState& state, core::Side side);

struct DeployCard {
    std::string heading;  // "PLACING", "FROM RESERVES", "DISEMBARKING"
    core::UnitId unit;
    std::string line;    // "11 models, 275 pts"
    std::string prompt;  // the bar under the board
    std::vector<MoveCheck> checks;  // each of core's reasons is under one of them
    friend bool operator==(const DeployCard&, const DeployCard&) = default;
};
// `plan` as it stands now, with core's `problems` for it.
[[nodiscard]] DeployCard deploy_card(const core::GameState& state, const DeployPlan& plan,
                                     const std::vector<core::SetUpProblem>& problems);

}  // namespace wh40k::client
