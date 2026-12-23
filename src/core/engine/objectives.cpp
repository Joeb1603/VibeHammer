// 14 Objectives and the D-084 mission (M86): the control checks at the end of each phase and turn (14.02, 14.03)
// and the Command phase scoring; M109 (D-111): securing objectives (14.03). The queries they use are in core/state/objectives.hpp.

#include "core/engine/internal.hpp"
#include "core/rules/record_effects.hpp"
#include "core/rules/securing.hpp"
#include "core/state/objectives.hpp"

namespace wh40k::core::detail {

void update_objective_control(GameState& state, bool end_of_phase, Events& events) {
    if (!state.mission) return;
    for (std::size_t i = 0; i < state.mission->objectives.size(); ++i) {
        // Levels first (they read the whole state), then the area is updated.
        const std::array<int, 2> levels = level_of_control(state, state.mission->objectives[i]);
        ObjectiveArea& area = state.mission->objectives[i];
        const ControlOutcome next = determine_control(area, levels, end_of_phase);
        const bool changed = next.controller != area.controller;
        if (area.secured_by && next.secured_by != area.secured_by) {
            // M109 (D-111): 14.03: the opponent's level of control was greater at the end of a phase.
            events.push_back(event::SecuredObjectiveLost{i, area.name, *area.secured_by, levels});
        }
        area.controller = next.controller;
        area.secured_by = next.secured_by;
        if (changed) events.push_back(event::ObjectiveControlChanged{i, area.name, area.controller, levels});
    }
    // M174 (D-187, OB1): "that your unit was controlling at the end of the previous phase": at the end of each phase,
    // the objectives each unit is controlling (its player controls it, the unit within range of it: own decision),
    // recorded only for a record that reads it, and read once this phase's end step is left (publish_controlled_objectives).
    if (end_of_phase && any_record(state, &RuleRecord::reads_controlled)) {
        for (Unit& u : state.units) {
            u.controlling_objectives.clear();
            for (std::uint32_t i = 0; i < state.mission->objectives.size(); ++i) {
                const ObjectiveArea& area = state.mission->objectives[i];
                if (area.controller != u.side) continue;
                if (std::any_of(u.models.begin(), u.models.end(),
                                [&area](const Model& m) { return model_within_objective(m, area); })) {
                    u.controlling_objectives.push_back(i);
                }
            }
        }
        // A unit not on the battlefield controls nothing (14.02): none kept from before it left.
        for (Unit& u : state.reserves) u.controlling_objectives.clear();
        for (EmbarkedUnit& e : state.embarked) e.unit.controlling_objectives.clear();
    }
}

void publish_controlled_objectives(GameState& state) {
    // M174 (D-187, OB1; Codex on PR 141): the end step's rules read the previous phase's; from here on, this phase's.
    if (!any_record(state, &RuleRecord::reads_controlled)) return;
    const auto publish = [](Unit& u) {
        u.controlled_objectives = std::move(u.controlling_objectives);
        u.controlling_objectives.clear();
    };
    for (Unit& u : state.units) publish(u);
    for (Unit& u : state.reserves) publish(u);
    for (EmbarkedUnit& e : state.embarked) publish(e.unit);
}

void secure_objectives(GameState& state, Phase phase, Events& events) {
    if (!state.mission || state.secure_rules.empty()) return;
    const Side side = turn_side(state);
    for (const SecureCandidate& c : objectives_to_secure(state, phase, side)) {
        ObjectiveArea& area = state.mission->objectives[c.objective];
        area.secured_by = side;  // 14.03: it remains under their control until the opponent's level is greater
        events.push_back(event::ObjectiveSecured{c.objective, area.name, side, c.unit, c.rule,
                                                 state.secure_rules[c.rule].name});
    }
}

}  // namespace wh40k::core::detail
