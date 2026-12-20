#include "normal/flying.hpp"

#include <algorithm>
#include <string>
#include <utility>
#include <variant>

#include "core/state/queries.hpp"
#include "normal/rule_positions.hpp"
#include "simulator.hpp"
#include "unit_style.hpp"

namespace wh40k::ai::normal {

namespace {

PolicyResult single(core::GameAction a, std::string reason) { return PolicyResult{std::move(a), std::move(reason), {}}; }

}  // namespace

std::optional<PolicyResult> decide_take_to_the_skies(const core::GameState& state,
                                                     const std::vector<core::GameAction>& legal) {
    if (!state.pending) return std::nullopt;
    const auto* d = std::get_if<core::decision::TakeToTheSkies>(&state.pending->kind);
    if (d == nullptr) return std::nullopt;
    const bool take = takes_to_the_skies_by_default(state, d->unit);
    const core::GameAction answer = core::action::TakeToTheSkies{d->unit, take};
    if (std::find(legal.begin(), legal.end(), answer) == legal.end()) return std::nullopt;
    const std::string who = client::unit_display_name(state, d->unit);
    return single(answer, take ? who + ": takes to the skies (21.03): with Hover it loses no distance (24.17)"
                               : who + ": stays on the ground (21.03: taking to the skies would cost 2\")");
}

std::optional<PolicyResult> decide_gain_mobile(const core::GameState& state,
                                               const std::vector<core::GameAction>& legal) {
    if (!state.pending) return std::nullopt;
    const auto* d = std::get_if<core::decision::GainMobile>(&state.pending->kind);
    if (d == nullptr) return std::nullopt;
    const core::GameAction answer = core::action::GainMobile{d->unit, false};
    if (std::find(legal.begin(), legal.end(), answer) == legal.end()) return std::nullopt;
    return single(answer, client::unit_display_name(state, d->unit) + ": doesn't gain MOBILE (24.35)");
}

std::optional<PolicyResult> decide_surge_move(const core::GameState& state, const std::vector<core::GameAction>& legal,
                                              const MoveWeights& weights) {
    if (!state.pending) return std::nullopt;
    const auto* d = std::get_if<core::decision::SurgeMove>(&state.pending->kind);
    if (d == nullptr) return std::nullopt;
    const std::string who = client::unit_display_name(state, d->unit);
    const core::GameAction decline = core::action::DeclineSurgeMove{d->unit};
    // M169 (D-176): a rule's surge move (an army rule's record, D-166 / D-174) is made with the rule_positions key on.
    const bool rule_surge = rule_surge_offered(state) && weights.rule_positions > 0.0;
    if (!(weights.surge > 0.0) && !rule_surge) return single(decline, who + ": no surge move (21.01; the bot's surge key is 0)");
    const bool retry = !state.flow.surges.empty() && state.flow.surges.front().distance_in.has_value();
    if (retry) return single(decline, who + ": no surge move: its move didn't stand, and its roll stands (D-005)");
    // 03.03: a unit out of coherency (after its casualties) would have to end the move in coherency: no move stands.
    if (const core::Unit* u = state.find_unit(d->unit)) {
        const core::CoherencyResult c = core::unit_coherency(*u);
        if (!c.isolated.empty() || !c.too_far.empty()) {
            return single(decline, who + ": no surge move: the unit is out of coherency (03.03)");
        }
    }
    for (const core::GameAction& a : legal) {
        if (const auto* s = std::get_if<core::action::StartSurgeMove>(&a)) {
            return single(a, who + ": surge move (21.02) at " + client::unit_display_name(state, s->target));
        }
    }
    return single(decline, who + ": no surge move: no surge target");
}

}  // namespace wh40k::ai::normal
