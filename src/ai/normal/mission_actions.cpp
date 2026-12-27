#include "normal/mission_actions.hpp"

#include <algorithm>
#include <cstdio>
#include <limits>
#include <variant>

#include "core/engine/action_forecast.hpp"
#include "core/engine/engine.hpp"
#include "core/geometry/distance.hpp"
#include "core/rules/scoring_forecast.hpp"
#include "core/rules/unit_actions.hpp"
#include "core/state/mission_queries.hpp"
#include "core/state/objectives.hpp"
#include "core/state/queries.hpp"
#include "normal/action_picks.hpp"
#include "normal/charge.hpp"
#include "normal/mission_values.hpp"
#include "normal/move_score.hpp"
#include "normal/shooting.hpp"
#include "normal/value.hpp"
#include "unit_style.hpp"

namespace wh40k::ai::normal {
namespace {

using core::GameState;
using core::Side;
using Start = core::action::StartAction;

constexpr double kWorth = 1e-6;
constexpr int kMostSharing = 3;  // the units a set of one action is counted over

double sided_vp(const GameState& s, Side side, std::span<const core::ScoringPoint> points) {
    return static_cast<double>(core::forecast_vp(s, side, points) -
                               core::forecast_vp(s, core::opponent(side), points));
}

// The controller of each objective within `unit`'s range as it would be determined at the end of the phase where the
// models now stand (14.02: equal levels, neither player; 14.03: a secured one stays its owner's until beaten).
void redetermine_control(GameState& s, const core::Unit& unit) {
    for (const std::size_t i : core::objectives_in_range(s, unit)) {
        core::ObjectiveArea& area = s.mission->objectives[i];
        area.controller = core::determine_control(area, core::level_of_control(s, area), true).controller;
    }
}

// The turns either player has left after this one.
int own_turns_left(const GameState& s) { return s.battle_rounds - s.flow.battle_round; }

float marker_gap_mm(const GameState& s, Side side, const core::OperationMarker& m) {
    core::Position at{};
    if (m.place.kind == core::SubjectKind::Objective && m.place.index < s.mission->objectives.size()) {
        at = s.mission->objectives[m.place.index].centre;
    } else if (m.place.kind == core::SubjectKind::TerrainArea && m.place.index < s.terrain.size()) {
        at = core::shape_inner_point(s.terrain[m.place.index].shape);
    }
    float best = std::numeric_limits<float>::max();
    for (const core::Unit& u : s.units) {
        if (u.side != side) continue;
        for (const core::Model& model : u.models) best = std::min(best, core::centre_distance(model.position, at));
    }
    return best;
}

std::string subject_text(const GameState& state, const Start& a) {
    if (!a.subject) return "";
    if (a.subject->kind == core::SubjectKind::Unit) {
        return " on " + client::unit_display_name(state, core::UnitId{a.subject->index});
    }
    return " on " + core::subject_label(state, *a.subject);
}

}  // namespace

bool mission_actions_on(const GameState& state, const MoveWeights& weights) {
    return weights.mission_actions > 0.0 && !state.actions.empty() && cards_on(state, weights);
}

double rest_of_battle_vp(const GameState& state, Side side) {
    GameState s = state;
    double total = 0.0;
    double weight = 1.0;
    while (s.flow.battle_round <= s.battle_rounds) {
        total += weight * sided_vp(s, side, core::scorings_after_turn(s, core::turn_side(s), s.flow.battle_round));
        if (weight == 1.0 && s.mission && s.mission->state) {
            std::erase_if(s.mission->state->tags,
                          [](const core::MissionTag& t) { return t.lifetime == core::TagLifetime::EndOfTurn; });
        }
        weight *= kLaterTurn;
        if (s.flow.turn_in_round == 0) {
            s.flow.turn_in_round = 1;
        } else {
            s.flow.turn_in_round = 0;
            ++s.flow.battle_round;
        }
    }
    return total;
}

// ---- ActionValues ----

ActionValues::ActionValues(const GameState& state, Side side) : base_(state), side_(side) {
    std::vector<Start> performing;
    for (const core::Unit& u : base_.units) {
        if (u.side == side && u.performing && !u.models.empty() && !core::completion_problem(base_, u)) {
            performing.push_back(Start{u.id, u.performing->action, u.performing->subject});
        }
    }
    for (const Start& p : performing) core::complete_action_on_scratch(base_, p.unit, p.action, p.subject);
    refresh();
}

double ActionValues::completed_vp(const GameState& from, double from_vp, const Start& start, GameState* after) const {
    const core::ActionDefinition& def = from.actions.at(start.action);
    GameState s = from;
    core::Unit* u = s.find_unit(start.unit);
    if (u == nullptr || u->models.empty()) return 0.0;
    u->performing = core::PerformingAction{start.action, start.subject};
    if (def.completes == core::ActionCompletes::EndOfTurn && core::completion_problem(s, *u)) return 0.0;
    u->performing.reset();
    const int markers = core::markers_on_battlefield(s);
    double best = 0.0;
    if (def.effect_remove_marker && markers > 0) {
        // The marker is its player's choice as the action completes: the one worth the most.
        for (int m = 0; m < markers; ++m) {
            GameState removed = s;
            core::complete_action_on_scratch(removed, start.unit, start.action, start.subject, static_cast<std::size_t>(m));
            const double gain = rest_of_battle_vp(removed, side_) - from_vp;
            if (m == 0 || gain > best) {
                best = gain;
                if (after != nullptr) *after = std::move(removed);
            }
        }
        // The cards pay for the last marker left: the way there, one marker a turn, is worth its share of that.
        const int to_go = markers - 1;
        if (to_go > 1 && own_turns_left(s) >= to_go - 1) {
            double last = 0.0;
            for (int m = 0; m < markers; ++m) {
                GameState one = s;
                one.mission->state->markers = {s.mission->state->markers[static_cast<std::size_t>(m)]};
                one.flow.battle_round = std::min(s.battle_rounds, s.flow.battle_round + to_go - 1);
                GameState all = s;
                all.flow.battle_round = one.flow.battle_round;
                last = std::max(last, rest_of_battle_vp(one, side_) - rest_of_battle_vp(all, side_));
            }
            best += last / static_cast<double>(to_go);
        }
        return best;
    }
    core::complete_action_on_scratch(s, start.unit, start.action, start.subject);
    best = rest_of_battle_vp(s, side_) - from_vp;
    if (after != nullptr) *after = std::move(s);
    return best;
}

double ActionValues::vp(const Start& start, std::span<const Start> others) {
    GameState after;
    const bool shared = base_.actions.at(start.action).use_limit == core::ActionUseLimit::Unlimited && !others.empty();
    const double alone = completed_vp(base_, base_vp_, start, shared ? &after : nullptr);
    if (!shared || after.actions.empty()) return alone;  // it doesn't complete
    double best = alone;
    double total = alone;
    std::vector<Start> set{start};
    for (int n = 2; n <= kMostSharing; ++n) {
        const double now = rest_of_battle_vp(after, side_);
        std::optional<Start> next;
        GameState next_state;
        double most = kWorth;
        for (const Start& o : others) {
            if (o.action != start.action) continue;
            if (std::any_of(set.begin(), set.end(),
                            [&](const Start& t) { return t.unit == o.unit || t.subject == o.subject; })) {
                continue;
            }
            GameState s;
            const double gain = completed_vp(after, now, o, &s);
            if (gain > most) {
                most = gain;
                next = o;
                next_state = std::move(s);
            }
        }
        if (!next) break;
        total += most;
        best = std::max(best, total / static_cast<double>(n));
        set.push_back(*next);
        after = std::move(next_state);
    }
    return best;
}

void ActionValues::take(const Start& start) {
    core::complete_action_on_scratch(base_, start.unit, start.action, start.subject);
    refresh();
}

// ---- The Shoot step ----

std::optional<PolicyResult> decide_mission_action(analysis::OddsCache& cache, const GameState& state, Side side,
                                                  const std::vector<core::GameAction>& legal, std::uint64_t seed,
                                                  const MoveWeights& weights, const ShootTerrain* terrain) {
    if (!mission_actions_on(state, weights)) return std::nullopt;
    std::vector<Start> starts;
    for (const core::GameAction& a : legal) {
        if (const auto* s = std::get_if<Start>(&a)) starts.push_back(*s);
    }
    if (starts.empty()) return std::nullopt;
    const double rate = vp_share(state) * weights.mission_actions;
    ActionValues values(state, side);
    struct Cost {
        core::UnitId unit;
        double shares = 0.0;
    };
    std::vector<Cost> costs;
    std::optional<ShootingAim> aim;  // the shooting given up is priced as choose_shooting prices it
    const auto cost_of = [&](core::UnitId id) {
        for (const Cost& c : costs) {
            if (c.unit == id) return c.shares;
        }
        Cost c{id, 0.0};
        core::Unit acting = *state.find_unit(id);
        acting.turn_flags.started_action = true;  // 16.01: what it could no longer do, had it started one
        if (core::action_bars_shooting(state, acting)) {
            if (!aim) {
                aim.emplace(cache, state, side, objectives_on(state, weights) ? weights.objective_fire : 0.0, terrain,
                            weights.deadly_demise, kill_cards_weight(weights));
            }
            for (const core::GameAction& a : legal) {
                const auto* shoot = std::get_if<core::action::Shoot>(&a);
                if (shoot == nullptr || shoot->unit != id) continue;
                if (const auto plan = plan_shooting(cache, state, id, shoot->type, &*aim)) c.shares = std::max(c.shares, plan->value);
            }
        }
        if (core::action_bars_charge(acting)) {
            if (const auto charge = charge_prospect(cache, state, id, seed, 0.0, std::nullopt, nullptr, nullptr, false, false,
                                                    kill_cards_weight(weights), charge_loss_weight(weights))) {
                c.shares += charge->gain;
            }
        }
        costs.push_back(c);
        return c.shares;
    };
    std::optional<Start> best;
    double best_net = kWorth;
    double best_vp = 0.0;
    double best_cost = 0.0;
    for (const Start& s : starts) {
        const double vp = values.vp(s, starts);
        if (!(rate * vp > best_net)) continue;
        const double cost = cost_of(s.unit);
        const double net = rate * vp - cost;
        if (net > best_net) {
            best = s;
            best_net = net;
            best_vp = vp;
            best_cost = cost;
        }
    }
    if (!best) return std::nullopt;
    char buf[128];
    std::snprintf(buf, sizeof buf, " (%.1f VP over the battle, +%.2f against %.2f for shooting and charging; D-293)", best_vp,
                  rate * best_vp, best_cost);
    return PolicyResult{*best,
                        client::unit_display_name(state, best->unit) + ": " + state.actions[best->action].name +
                            subject_text(state, *best) + buf,
                        {}};
}

std::optional<PolicyResult> decide_remove_marker(const GameState& state, Side side,
                                                 const std::vector<core::GameAction>& legal) {
    if (!state.mission || !state.mission->state) return std::nullopt;
    const core::Unit* u = nullptr;
    std::optional<core::action::RemoveOperationMarker> best;
    double best_vp = 0.0;
    float best_gap = 0.0f;
    for (const core::GameAction& a : legal) {
        const auto* r = std::get_if<core::action::RemoveOperationMarker>(&a);
        if (r == nullptr || r->marker >= state.mission->state->markers.size()) continue;
        u = state.find_unit(r->unit);
        if (u == nullptr || !u->performing) return std::nullopt;
        GameState s = state;
        core::complete_action_on_scratch(s, u->id, u->performing->action, u->performing->subject, r->marker);
        const double vp = rest_of_battle_vp(s, side);
        const float gap = marker_gap_mm(state, side, state.mission->state->markers[r->marker]);
        if (!best || vp > best_vp + kWorth || (vp > best_vp - kWorth && gap > best_gap)) {
            best = *r;
            best_vp = vp;
            best_gap = gap;
        }
    }
    if (!best) return std::nullopt;
    return PolicyResult{*best, "Remove the operation marker that scores us the most gone, else the furthest (D-293)", {}};
}

// ---- The Movement phase ----

ActionPositions::ActionPositions(const GameState& origin, const core::Unit& us)
    : values_(origin, us.side), unit_(us.id) {
    GameState& s = values_.state();
    if (core::turn_side(s) != us.side) return;
    s.flow.stage = core::Stage::Shoot;
    const auto could_start = [&](std::size_t a) {
        const core::ActionDefinition& def = s.actions[a];
        return s.flow.battle_round >= def.from_battle_round && (!def.side || *def.side == us.side);
    };
    for (std::size_t a = 0; a < s.actions.size(); ++a) {
        if (could_start(a)) actions_.push_back(a);
    }
    if (actions_.empty()) return;
    // The units that have moved take the best action open to them, in unit order, as the Shoot step would.
    std::vector<core::UnitId> moved;
    for (const core::Unit& u : s.units) {
        if (u.side == us.side && u.id != us.id && u.phase_flags.selected_to_move && !u.models.empty()) moved.push_back(u.id);
    }
    // What they moved onto is controlled as the phase will end (14.02), or an action that completes only on an objective
    // its unit controls would look closed to them and open to `us`.
    for (const core::UnitId id : moved) redetermine_control(s, *s.find_unit(id));
    if (!moved.empty()) values_.refresh();
    for (const core::UnitId id : moved) {
        std::optional<Start> best;
        double most = kWorth;
        for (const std::size_t a : actions_) {
            for (const std::optional<core::MissionSubject>& subject : core::action_subjects(s, *s.find_unit(id), a)) {
                const Start start{id, a, subject};
                const double vp = values_.vp(start);
                if (vp > most) {
                    most = vp;
                    best = start;
                }
            }
        }
        if (!best) continue;
        values_.take(*best);
        core::ActionRecord& rec = s.action_records[core::side_index(us.side)];
        if (rec.started_this_turn.size() < s.actions.size()) rec.started_this_turn.resize(s.actions.size(), 0);
        ++rec.started_this_turn[best->action];
        if (s.actions[best->action].different_subject && best->subject) {
            rec.subjects_this_phase.push_back(core::ActionStartRecord{best->action, *best->subject});
        }
    }
    if (core::Unit* u = s.find_unit(unit_)) {
        u->turn_flags.advanced = false;
        u->turn_flags.fell_back = false;
    }
}

double ActionPositions::vp(std::span<const core::Position> ends) {
    if (actions_.empty()) return 0.0;
    GameState& s = values_.state();
    core::Unit* u = s.find_unit(unit_);
    if (u == nullptr || ends.size() != u->models.size()) return 0.0;
    std::vector<core::Position> kept;
    kept.reserve(ends.size());
    for (std::size_t i = 0; i < ends.size(); ++i) {
        kept.push_back(u->models[i].position);
        u->models[i].position = ends[i];
    }
    std::vector<std::optional<Side>> control;
    for (const core::ObjectiveArea& o : s.mission->objectives) control.push_back(o.controller);
    redetermine_control(s, *u);
    double best = 0.0;
    for (const std::size_t a : actions_) {
        for (const std::optional<core::MissionSubject>& subject : core::action_subjects(s, *u, a)) {
            // The value is the subject's; whether it completes from here is the position's.
            u->performing = core::PerformingAction{a, subject};
            const bool completes = s.actions[a].completes == core::ActionCompletes::Immediately ||
                                   !core::completion_problem(s, *u);
            u->performing.reset();
            if (!completes) continue;
            const std::tuple<std::size_t, int, std::uint32_t> key{a, subject ? static_cast<int>(subject->kind) : -1,
                                                                 subject ? subject->index : 0u};
            auto it = known_.find(key);
            if (it == known_.end()) {
                values_.refresh();  // with the control of this end
                it = known_.emplace(key, values_.vp(Start{unit_, a, subject})).first;
            }
            best = std::max(best, it->second);
        }
    }
    for (std::size_t i = 0; i < ends.size(); ++i) u->models[i].position = kept[i];
    for (std::size_t i = 0; i < control.size(); ++i) s.mission->objectives[i].controller = control[i];
    return best;
}

}  // namespace wh40k::ai::normal
