#include "normal/rule_positions.hpp"

#include <algorithm>
#include <cstdio>
#include <limits>
#include <string>
#include <utility>
#include <variant>

#include "core/engine/engine.hpp"
#include "core/geometry/oval.hpp"
#include "core/geometry/pose.hpp"
#include "core/geometry/units.hpp"
#include "core/rules/record_effects.hpp"
#include "core/state/deployment.hpp"
#include "core/state/queries.hpp"
#include "core/state/reserves.hpp"
#include "directions.hpp"
#include "simulator.hpp"
#include "unit_style.hpp"

namespace wh40k::ai::normal {

namespace {

using core::GameAction;
using core::GameState;

// The anchors a rule's set-up is scanned towards: each enemy unit on the battlefield (its first model) and each
// objective under a mission. The engine's own proposal is the other candidate.
std::vector<core::Position> set_up_anchors(const GameState& state, core::Side side) {
    std::vector<core::Position> out;
    for (const core::Unit& u : state.units) {
        if (u.side == side || u.models.empty()) continue;
        out.push_back(u.models.front().position);
    }
    if (state.mission) {
        for (const core::ObjectiveArea& o : state.mission->objectives) out.push_back(o.centre);
    }
    return out;
}

// The marker step being resolved (its diameter, for the candidate rings), or nullptr.
const core::RecordPlaceMarker* running_marker(const GameState& state) {
    if (!state.flow.rule_running || !state.army_rules) return nullptr;
    const core::RuleResolution& res = *state.flow.rule_running;
    if (res.rule.record >= state.army_rules->records.size()) return nullptr;
    const core::RuleRecord& r = state.army_rules->records[res.rule.record];
    if (res.rule.effect >= r.effects.size()) return nullptr;
    const core::RecordEffect& e = r.effects[res.rule.effect];
    if (res.step >= e.steps.size()) return nullptr;
    return std::get_if<core::RecordPlaceMarker>(&e.steps[res.step]);
}

// The gap from a marker of `diameter` at `at` to the closest enemy model of `side`'s opponent (infinity with none).
float enemy_gap(const GameState& state, core::Side side, const core::Position& at, float diameter) {
    const core::BasePose pose{at, core::Base{core::BaseShape::Round, diameter, 0.0f}, 0.0f};
    float gap = std::numeric_limits<float>::infinity();
    for (const core::Unit& e : state.units) {
        if (e.side == side) continue;
        for (const core::Model& m : e.models) gap = std::min(gap, core::base_distance(pose, core::pose_of(m)));
    }
    return gap;
}

}  // namespace

std::optional<PolicyResult> decide_rule_set_up(analysis::OddsCache& cache, const GameState& state, core::Side side,
                                               const std::vector<GameAction>& legal, std::uint64_t seed,
                                               const MoveWeights& weights) {
    if (!state.pending) return std::nullopt;
    const auto* d = std::get_if<core::decision::SetUpByRule>(&state.pending->kind);
    if (d == nullptr) return std::nullopt;
    const core::Unit* u = core::find_undeployed(state, d->unit);
    if (u == nullptr) u = core::find_in_reserves(state, d->unit);  // a subject from Reserves (Screaming Descent)
    if (u == nullptr) return std::nullopt;
    std::vector<core::action::DeployUnit> candidates;
    for (const GameAction& a : legal) {  // the engine's own proposal first (D-004)
        const auto* p = std::get_if<core::action::DeployUnit>(&a);
        if (p != nullptr && !core::is_template(a)) candidates.push_back(*p);
    }
    for (const core::Position& a : set_up_anchors(state, u->side)) {
        std::optional<core::action::DeployUnit> p = core::propose_set_up_near(state, d->unit, a);
        if (p && std::find(candidates.begin(), candidates.end(), *p) == candidates.end()) candidates.push_back(*p);
    }
    std::optional<PolicyResult> best;
    double best_value = 0.0;
    for (const core::action::DeployUnit& c : candidates) {
        Simulator sim(state, seed);
        if (!sim.step(side, c).ok()) continue;  // the engine decides what is legal
        const core::Unit* placed = sim.state().find_unit(d->unit);
        if (placed == nullptr) continue;
        std::vector<core::Position> positions;
        for (const core::Model& m : placed->models) positions.push_back(m.position);
        // Scored as a unit standing where it was set up (its shooting and charge this turn, the enemy's reply), as an
        // ingress move's arrival (best_arrival).
        MoveScoreContext ctx(cache, sim.state(), d->unit, weights, nullptr, nullptr);
        const MoveScore score =
            refine_move_score(ctx, PlannedEnd{core::MoveType::RemainStationary, positions, 0.0f}, sim.state(), seed, true);
        if (!best || score.total > best_value) {
            char buf[160];
            std::snprintf(buf, sizeof buf, " (score %.3f of %zu spots; D-176)", score.total, candidates.size());
            best = PolicyResult{c,
                                client::unit_display_name(state, d->unit) + " is set up by " +
                                    core::record_name(state, d->record) + std::string(buf),
                                {}};
            best_value = score.total;
        }
    }
    return best;
}

std::optional<PolicyResult> decide_place_marker(const GameState& state, core::Side side,
                                                const std::vector<GameAction>& legal) {
    if (!state.pending) return std::nullopt;
    const auto* d = std::get_if<core::decision::PlaceMarker>(&state.pending->kind);
    const core::RecordPlaceMarker* step = running_marker(state);
    if (d == nullptr || step == nullptr) return std::nullopt;
    std::vector<core::Position> spots;
    for (const GameAction& a : legal) {  // the engine's own spot first (D-004)
        if (const auto* p = std::get_if<core::action::PlaceMarker>(&a)) spots.push_back(p->position);
    }
    // Rings round each model of the rule's unit, 16 points each, at a quarter and three quarters of the reach the step
    // allows (its `within_in`), the marker's edge that far from the model's base.
    if (const core::Unit* u = state.find_unit(d->unit)) {
        const float reach = core::inches_to_mm(static_cast<float>(step->within_in));
        for (const core::Model& m : u->models) {
            for (const float part : {0.25f, 0.75f}) {
                const float r = core::circumscribed_radius(m.base) + 0.5f * step->diameter_mm + part * reach;
                for (const client::UnitVector& dir : client::kDirections16) {  // a constant table (D-054)
                    spots.push_back(core::Position{m.position.x + r * dir.x, m.position.y + r * dir.y, 0.0f});
                }
            }
        }
    }
    std::optional<core::Position> best;
    float best_gap = -1.0f;
    for (const core::Position& at : spots) {
        const GameAction a = core::action::PlaceMarker{at};
        if (!core::validate_action(state, side, a).ok()) continue;
        const float gap = enemy_gap(state, side, at, step->diameter_mm);
        if (!best || gap > best_gap + core::EPS_MM) {
            best = at;
            best_gap = gap;
        }
    }
    if (!best) return std::nullopt;
    char buf[96];
    std::snprintf(buf, sizeof buf, " %.1f\" from the closest enemy model (D-176)", core::mm_to_inches(best_gap));
    return PolicyResult{core::action::PlaceMarker{*best},
                        step->name + " placed by " + client::unit_display_name(state, d->unit) + buf, {}};
}

bool rule_surge_offered(const GameState& state) {
    if (!state.pending || !std::holds_alternative<core::decision::SurgeMove>(state.pending->kind)) return false;
    return !state.flow.surges.empty() && state.flow.surges.front().record.has_value();
}

}  // namespace wh40k::ai::normal
