#include "normal/reserves.hpp"

#include <algorithm>
#include <cstdio>
#include <utility>
#include <variant>

#include "core/engine/engine.hpp"
#include "core/state/deployment.hpp"
#include "core/state/reserves.hpp"
#include "simulator.hpp"
#include "unit_style.hpp"

namespace wh40k::ai::normal {

namespace {

using core::GameAction;
using core::GameState;

// The candidate anchors: towards each enemy unit on the battlefield (its first model), each objective area under a
// mission, the middle of each battlefield edge, and core's own anchor (its proposal's).
std::vector<core::Position> anchors(const GameState& state, core::Side side) {
    std::vector<core::Position> out{core::reserves_anchor(state, side)};
    for (const core::Unit& u : state.units) {
        if (u.side == side || u.models.empty()) continue;
        out.push_back(u.models.front().position);
    }
    if (state.mission) {
        for (const core::ObjectiveArea& o : state.mission->objectives) out.push_back(o.centre);
    }
    const float w = state.battlefield.width_mm;
    const float d = state.battlefield.depth_mm;
    for (const core::Position& p : {core::Position{0.5f * w, 0.0f, 0.0f}, core::Position{0.5f * w, d, 0.0f},
                                    core::Position{0.0f, 0.5f * d, 0.0f}, core::Position{w, 0.5f * d, 0.0f}}) {
        out.push_back(p);
    }
    return out;
}

}  // namespace

std::optional<ArrivalPick> best_arrival(analysis::OddsCache& cache, const GameState& state, core::UnitId unit,
                                        std::uint64_t seed, const MoveWeights& weights) {
    const core::Unit* u = core::find_in_reserves(state, unit);
    if (u == nullptr || !state.pending) return std::nullopt;
    const core::Side side = state.pending->side;
    std::vector<core::action::DeployUnit> candidates;
    for (const core::Position& a : anchors(state, u->side)) {
        std::optional<core::action::DeployUnit> p = core::propose_set_up_near(state, unit, a);
        if (p && std::find(candidates.begin(), candidates.end(), *p) == candidates.end()) candidates.push_back(*p);
    }
    std::optional<ArrivalPick> best;
    for (const core::action::DeployUnit& c : candidates) {
        Simulator sim(state, seed);
        if (!sim.step(side, c).ok()) continue;  // the engine decides what is legal
        const core::Unit* arrived = sim.state().find_unit(unit);
        if (arrived == nullptr) continue;
        std::vector<core::Position> positions;
        for (const core::Model& m : arrived->models) positions.push_back(m.position);
        // Scored as a unit standing where it arrived (its shooting and charge this turn, the enemy's reply).
        MoveScoreContext ctx(cache, sim.state(), unit, weights, nullptr, nullptr);
        const MoveScore score =
            refine_move_score(ctx, PlannedEnd{core::MoveType::RemainStationary, positions, 0.0f}, sim.state(), seed, true);
        if (!best || score.total > best->value) {
            char buf[160];
            std::snprintf(buf, sizeof buf, " (score %.3f of %zu spots; 20.04)", score.total, candidates.size());
            best = ArrivalPick{c, score.total,
                               "Ingress move: " + client::unit_display_name(state, unit) + " arrives from strategic reserves" +
                                   std::string(buf)};
        }
    }
    return best;
}

std::optional<PolicyResult> decide_arrival(analysis::OddsCache& cache, const GameState& state, core::Side side,
                                           const std::vector<GameAction>& legal, std::uint64_t seed,
                                           const MoveWeights& weights) {
    std::optional<core::UnitId> unit;
    for (const GameAction& a : legal) {
        const core::UnitId id = std::visit(
            [](const auto& x) -> core::UnitId {
                using T = std::decay_t<decltype(x)>;
                if constexpr (std::is_same_v<T, core::action::DeployUnit> || std::is_same_v<T, core::action::StartMove>) {
                    return x.unit;
                } else {
                    return core::UnitId{0};
                }
            },
            a);
        if (core::find_in_reserves(state, id) != nullptr && (!unit || id < *unit)) unit = id;
    }
    if (!unit) return std::nullopt;
    if (std::optional<ArrivalPick> pick = best_arrival(cache, state, *unit, seed, weights)) {
        return PolicyResult{pick->action, pick->why, {}};
    }
    const GameAction stay = core::action::StartMove{*unit, core::MoveType::RemainStationary, std::nullopt};
    if (std::find(legal.begin(), legal.end(), stay) != legal.end()) {
        return PolicyResult{stay, client::unit_display_name(state, *unit) +
                                      " stays in strategic reserves: no legal spot to arrive (20.04)",
                            {}};
    }
    // M182b (D-202): a unit that must make an ingress move (ArrivalRules::must, D-199: the engine offers no staying)
    // arrives at the engine's own proposal (D-004) when no candidate of its own is legal, never at a stay it can't make
    // (before, the defaults' answer and the bot's fallback found a legal one: no stall, so behind the rule_answers key).
    if (const core::Unit* u = weights.rule_answers > 0.0 ? core::find_in_reserves(state, *unit) : nullptr;
        u != nullptr && core::arrival_rules(state, *u).must) {
        for (const GameAction& a : legal) {
            const auto* d = std::get_if<core::action::DeployUnit>(&a);
            if (d != nullptr && d->unit == *unit && !core::is_template(a)) {
                return PolicyResult{a, client::unit_display_name(state, *unit) +
                                           " must arrive from strategic reserves: the engine's set-up (20.04, D-199, D-202)",
                                    {}};
            }
        }
    }
    (void)side;
    return std::nullopt;
}

std::optional<RapidIngressPick> best_rapid_ingress(analysis::OddsCache& cache, const GameState& state, std::uint64_t seed,
                                                   const MoveWeights& weights) {
    const std::optional<core::WindowInfo> w = core::window_info(state);
    if (!w) return std::nullopt;
    std::optional<RapidIngressPick> best;
    for (const core::StratagemOption& o : w->options) {
        if (o.stratagem != core::Stratagem::RapidIngress) continue;
        for (const core::UnitId target : o.targets) {
            // Its arrival, from the IngressMove decision the stratagem leads to (the same candidates and score as in its
            // own Move Units step).
            const GameAction use = core::action::UseStratagem{core::Stratagem::RapidIngress, target, std::nullopt};
            Simulator sim(state, seed);
            if (!sim.step(w->side, use).ok()) continue;
            const std::optional<ArrivalPick> pick = best_arrival(cache, sim.state(), target, seed, weights);
            if (!pick || pick->value <= 0.0) continue;
            if (!best || pick->value > best->value) {
                char buf[96];
                std::snprintf(buf, sizeof buf, " (its arrival scores %.3f; 15.07)", pick->value);
                best = RapidIngressPick{use, pick->value,
                                        "Rapid Ingress: " + client::unit_display_name(state, target) + " arrives now" + buf};
            }
        }
    }
    return best;
}

}  // namespace wh40k::ai::normal
