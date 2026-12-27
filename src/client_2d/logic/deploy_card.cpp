#include "deploy_card.hpp"

#include <algorithm>
#include <variant>

#include "action_text.hpp"
#include "core/state/reserves.hpp"
#include "core/state/transports.hpp"
#include "dice_cards.hpp"
#include "unit_style.hpp"

namespace wh40k::client {
namespace {

std::size_t still_to_place(const core::GameState& state, core::Side side) {
    return static_cast<std::size_t>(std::count_if(state.undeployed.begin(), state.undeployed.end(),
                                                  [side](const core::Unit& u) { return u.side == side; }));
}

bool has(const std::string& text, const char* part) { return text.find(part) != std::string::npos; }

// One check from the reasons that are about it: ticked without any, else crossed with the first and how many more.
MoveCheck check(std::string text, const std::vector<const std::string*>& reasons) {
    MoveCheck c;
    c.state = reasons.empty() ? CheckState::Good : CheckState::Bad;
    c.text = std::move(text);
    if (!reasons.empty()) {
        c.detail = sentence(plain_text(*reasons.front()));
        if (reasons.size() > 1) c.detail += " (+" + std::to_string(reasons.size() - 1) + " more)";
    }
    return c;
}

}  // namespace

std::optional<core::UnitId> only_undeployed(const core::GameState& state, core::Side side) {
    return still_to_place(state, side) == 1 ? first_undeployed(state, side) : std::nullopt;
}

std::optional<DeployChooser> deploy_chooser(const core::GameState& state) {
    if (!state.pending || !std::holds_alternative<core::decision::DeployUnits>(state.pending->kind)) return std::nullopt;
    DeployChooser out;
    out.side = state.pending->side;
    out.title = "Which unit next?";
    for (const core::Unit& u : state.undeployed) {
        if (u.side == out.side) out.rows.push_back({u.id, unit_display_name(state, u.id), models_and_points_text(u)});
    }
    const auto placed = static_cast<std::size_t>(std::count_if(
        state.units.begin(), state.units.end(), [&](const core::Unit& u) { return u.side == out.side; }));
    out.line = std::to_string(placed) + " of " + std::to_string(placed + out.rows.size()) + " units set up. The other side has " +
               std::to_string(still_to_place(state, core::opponent(out.side))) + " still to place.";
    return out;
}

DeployCard deploy_card(const core::GameState& state, const DeployPlan& plan,
                       const std::vector<core::SetUpProblem>& problems) {
    DeployCard card;
    card.unit = plan.unit();
    const std::string name = unit_display_name(state, plan.unit());
    // M110 (D-112): a unit from strategic reserves; M111 (D-113): a disembarking one; M168b (D-175): one a rule sets up.
    const core::Unit* u = core::find_undeployed(state, plan.unit());
    const core::Unit* reserve = core::find_in_reserves(state, plan.unit());
    const core::EmbarkedUnit* embarked = core::find_embarked(state, plan.unit());
    const core::DisembarkInProgress* d = core::current_disembark(state);
    const bool by_rule = state.pending && std::holds_alternative<core::decision::SetUpByRule>(state.pending->kind);
    std::string where = "Wholly in your deployment zone";
    card.heading = "PLACING";
    if (by_rule) {
        where = "Where its rule lets it be set up";
        card.heading = "SETTING UP";
    } else if (embarked != nullptr) {
        const bool emergency = d != nullptr && d->mode == core::DisembarkMode::Emergency;  // 18.05, else 18.04
        where = emergency ? "Wholly within 6\" of its destroyed transport" : "Close enough to its transport";
        card.heading = emergency ? "EMERGENCY DISEMBARK" : "DISEMBARKING";
    } else if (reserve != nullptr && state.flow.stage == core::Stage::PreBattle) {
        card.heading = "SETTING UP FROM RESERVES";  // 24.31: its own zone
    } else if (reserve != nullptr) {
        where = "Where units from reserves can arrive";  // 20.04, 24.09
        card.heading = "ARRIVING FROM RESERVES";
    } else if (infiltrators_view(state, plan.unit())) {
        // 24.20 lets it: its own zone stands too, however near an enemy unit is.
        where = "In your deployment zone, or more than 8\" from the enemy and theirs";
    }
    if (u == nullptr) u = reserve != nullptr ? reserve : embarked != nullptr ? &embarked->unit : nullptr;
    if (u != nullptr) card.line = models_and_points_text(*u);

    // Core's reasons under the check each is about: coherency (03.03), a base on another or in terrain (03.01, D-087), an
    // enemy too close (03.02's engaged), and the rest: where the unit may be set up at all.
    std::vector<const std::string*> area;
    std::vector<const std::string*> clear;
    std::vector<const std::string*> together;
    std::vector<const std::string*> engaged;
    for (const core::SetUpProblem& p : problems) {
        const std::string& r = p.reason;
        std::vector<const std::string*>& list = r.rfind("03.03", 0) == 0                                   ? together
                                                : r.rfind("03.01", 0) == 0 || r.rfind("D-087", 0) == 0     ? clear
                                                : has(r, "would be set up engaged with")                   ? engaged
                                                                                                           : area;
        list.push_back(&r);
    }
    card.checks.push_back(check(std::move(where), area));
    card.checks.push_back(check("The unit stays together (2\")", together));
    card.checks.push_back(check("No model on another, or in a wall", clear));
    if (!engaged.empty()) card.checks.push_back(check("Not in combat range of an enemy", engaged));
    card.prompt = problems.empty() ? "Drag " + name + " where you want it, then place it."
                                   : "Drag " + name + " to a spot where every check is ticked.";
    return card;
}

}  // namespace wh40k::client
