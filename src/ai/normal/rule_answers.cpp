#include "normal/rule_answers.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <string>
#include <utility>
#include <variant>

#include "core/engine/engine.hpp"
#include "core/engine/movement.hpp"
#include "core/geometry/oval.hpp"
#include "core/geometry/pose.hpp"
#include "core/geometry/terrain_shape.hpp"
#include "core/geometry/units.hpp"
#include "core/model/keywords.hpp"
#include "core/rules/record_effects.hpp"
#include "core/state/objectives.hpp"
#include "core/state/queries.hpp"
#include "core/state/rule_uses.hpp"
#include "core/state/transports.hpp"
#include "core/state/triggered_rules.hpp"
#include "move_plan.hpp"
#include "normal/mission_values.hpp"
#include "shot_plan.hpp"
#include "simulator.hpp"
#include "state_hash.hpp"
#include "unit_style.hpp"

namespace wh40k::ai::normal {

namespace {

using core::GameAction;
using core::GameState;

PolicyResult single(GameAction a, std::string reason) { return PolicyResult{std::move(a), std::move(reason), {}}; }

// The step the running rule is resolving (the ChooseRuleOption's or the PlaceMarker's), or nullptr.
const core::RecordStep* running_step(const GameState& state) {
    if (!state.flow.rule_running || !state.army_rules) return nullptr;
    const core::RuleResolution& res = *state.flow.rule_running;
    if (res.rule.record >= state.army_rules->records.size()) return nullptr;
    const core::RuleRecord& r = state.army_rules->records[res.rule.record];
    if (res.rule.effect >= r.effects.size()) return nullptr;
    const core::RecordEffect& e = r.effects[res.rule.effect];
    if (res.step >= e.steps.size()) return nullptr;
    return &e.steps[res.step];
}

// What each objective is worth to `side` per scoring (the bot's objective values: D-084's, or the cards' with
// mission_forecast on).
std::vector<int> objective_worth(const GameState& state, core::Side side, const MoveWeights& weights) {
    return area_vps(state, side, cards_on(state, weights), card_reading(weights));
}

int worth_of(const std::vector<int>& worth, std::size_t i) { return i < worth.size() ? worth[i] : 0; }

// The gap (mm) from `unit`'s closest model to the objective; +inf without a unit.
float unit_objective_gap(const core::Unit* unit, const core::ObjectiveArea& area) {
    float best = std::numeric_limits<float>::infinity();
    if (unit == nullptr) return best;
    for (const core::Model& m : unit->models) best = std::min(best, core::objective_gap_mm(core::pose_of(m), area));
    return best;
}

// The gap from a round marker of `diameter` at `at` to the closest enemy model of `side`'s opponent (+inf with none).
float enemy_gap(const GameState& state, core::Side side, const core::Position& at, float diameter) {
    const core::BasePose pose{at, core::Base{core::BaseShape::Round, diameter, 0.0f}, 0.0f};
    float gap = std::numeric_limits<float>::infinity();
    for (const core::Unit& e : state.units) {
        if (e.side == side) continue;
        for (const core::Model& m : e.models) gap = std::min(gap, core::base_distance(pose, core::pose_of(m)));
    }
    return gap;
}

// The marker's keep-away from the enemy for its unit's set-up by it (a cost change's `cost_marker_more_than_in` and
// `cost_marker_in` of the same record and marker name), in inches: own decision (D-202), the token is placed with room
// for that whole set-up; 9" without one (20.04's ingress keep-away).
float token_keep_away_in(const GameState& state, const core::RecordPlaceMarker& step) {
    const core::RuleResolution& res = *state.flow.rule_running;
    const core::RuleRecord& r = state.army_rules->records[res.rule.record];
    float best = 0.0f;
    for (const core::RecordEffect& e : r.effects) {
        if (e.cost_marker != step.name) continue;
        best = std::max(best, static_cast<float>(e.cost_marker_more_than_in + e.cost_marker_in));
    }
    return best > 0.0f ? best : 9.0f;
}

// 14.01.01: a 40 mm objective marker; a model surging towards an objective stops with its base at the marker's edge.
constexpr float kMarkerRadiusMm = 0.5f * core::kObjectiveMarkerDiameterMm;

}  // namespace

std::optional<PolicyResult> decide_rule_shoot(const GameState& state, core::Side side, const std::vector<GameAction>& legal) {
    if (!state.pending) return std::nullopt;
    const auto* d = std::get_if<core::decision::RuleShoot>(&state.pending->kind);
    if (d == nullptr) return std::nullopt;
    bool snap = false;
    bool normal = false;
    for (const GameAction& a : legal) {
        const auto* s = std::get_if<core::action::Shoot>(&a);
        if (s == nullptr || s->unit != d->unit) continue;
        snap = snap || s->type == core::ShootingType::Snap;
        normal = normal || s->type == core::ShootingType::Normal;
    }
    if (!snap || !normal) return std::nullopt;  // one shooting type (or none): the defaults' answer
    // D-189 (ST2): "snap shooting, or ... normal shooting": 15.09's snap shooting hits only on unmodified 6s, so the
    // normal shooting's attacks, every weapon at the rule's one target (ShotPlan keeps a RuleShoot's target, D-176).
    // every_weapon_at, not expand(): expand() fires only the plan's default weapon on a uniform loadout (one gun of a
    // many-gunned vehicle), where the snap shooting it replaces fires every weapon (fallback.hpp, D-175).
    const core::action::Shoot a =
        client::ShotPlan(state, d->unit, core::ShootingType::Normal).every_weapon_at(d->target);
    if (a.shots.empty() || !core::validate_action(state, side, a).ok()) return std::nullopt;
    return single(a, client::unit_display_name(state, d->unit) + " shoots by " + core::record_name(state, d->record) +
                         ": normal shooting rather than snap shooting (15.09; D-189, D-202)");
}

std::optional<PolicyResult> assault_disembark(const GameState& state, const std::vector<GameAction>& legal,
                                              const std::optional<PolicyResult>& base) {
    std::optional<core::UnitId> unit;
    if (base) {
        const auto* d = std::get_if<core::action::StartDisembark>(&base->action);
        if (d == nullptr || d->mode != core::DisembarkMode::Rapid) return std::nullopt;  // stays, or another mode
        unit = d->unit;
    } else {
        // It must disembark (no staying listed): the first embarked unit among the answers.
        for (const GameAction& a : legal) {
            if (const auto* d = std::get_if<core::action::StartDisembark>(&a)) {
                unit = d->unit;
                break;
            }
        }
    }
    if (!unit) return std::nullopt;
    const GameAction assault = core::action::StartDisembark{*unit, core::DisembarkMode::Assault};
    if (std::find(legal.begin(), legal.end(), assault) == legal.end()) return std::nullopt;
    if (!core::propose_disembark(state, *unit, core::DisembarkMode::Assault)) return std::nullopt;
    // App 18.06 against 18.04's Rapid Disembark: the same set-up (wholly within 3"), and the unit stays eligible to
    // declare a charge this turn.
    return single(assault, "Disembark (Assault): " + client::unit_display_name(state, *unit) +
                               " can still declare a charge (app 18.06; D-189, D-202)");
}

std::optional<PolicyResult> decide_anywhere_marker(const GameState& state, core::Side side,
                                                   const std::vector<GameAction>& legal, const MoveWeights& weights) {
    if (!state.pending || !std::holds_alternative<core::decision::PlaceMarker>(state.pending->kind)) return std::nullopt;
    const core::RecordStep* st = running_step(state);
    const auto* step = st != nullptr ? std::get_if<core::RecordPlaceMarker>(st) : nullptr;
    if (step == nullptr || !step->anywhere) return std::nullopt;
    // The candidates: the engine's own spot first (D-004: nearest the centre), then each objective's centre and two
    // rings of 16 round it (3" and 6"), so the token can stand by any objective.
    std::vector<core::Position> spots;
    for (const GameAction& a : legal) {
        if (const auto* p = std::get_if<core::action::PlaceMarker>(&a)) spots.push_back(p->position);
    }
    if (state.mission) {
        for (const core::ObjectiveArea& o : state.mission->objectives) {
            spots.push_back(o.centre);
            for (const float ring_in : {3.0f, 6.0f}) {
                const float r = core::inches_to_mm(ring_in);
                for (int k = 0; k < 16; ++k) spots.push_back(core::point_around(o.centre, r, 22.5 * k));
            }
        }
    }
    const std::vector<int> worth = objective_worth(state, side, weights);
    const float keep_mm = core::inches_to_mm(token_keep_away_in(state, *step));
    const core::Position centre{0.5f * state.battlefield.width_mm, 0.5f * state.battlefield.depth_mm, 0.0f};
    // Ranked: far enough from the enemy for the unit's set-up by it (own decision, D-202), then the objective worth the
    // most that the token stands within range of (+1 for any objective), then nearest the centre; with no spot that far,
    // the farthest from the enemy (D-176's marker rule).
    struct Rank {
        bool safe = false;
        int vp = -1;
        float tie = 0.0f;  // safe: minus the distance to the centre; otherwise the enemy gap
    };
    const auto better = [](const Rank& a, const Rank& b) {
        if (a.safe != b.safe) return a.safe;
        if (a.safe && a.vp != b.vp) return a.vp > b.vp;
        return a.tie > b.tie + core::EPS_MM;
    };
    std::optional<core::Position> best;
    Rank best_rank;
    for (const core::Position& at : spots) {
        if (!core::validate_action(state, side, core::action::PlaceMarker{at}).ok()) continue;
        Rank r;
        const float gap = enemy_gap(state, side, at, step->diameter_mm);
        r.safe = gap > keep_mm + core::EPS_MM;
        if (r.safe) {
            const core::BasePose pose{at, core::Base{core::BaseShape::Round, step->diameter_mm, 0.0f}, 0.0f};
            r.vp = 0;
            if (state.mission) {
                for (std::size_t i = 0; i < state.mission->objectives.size(); ++i) {
                    if (core::within_objective(pose, state.mission->objectives[i])) r.vp = std::max(r.vp, worth_of(worth, i) + 1);
                }
            }
            r.tie = -std::hypot(at.x - centre.x, at.y - centre.y);
        } else {
            r.tie = gap;
        }
        if (!best || better(r, best_rank)) {
            best = at;
            best_rank = r;
        }
    }
    if (!best) return std::nullopt;
    std::string why = step->name + " placed for " +
                      client::unit_display_name(state, std::get<core::decision::PlaceMarker>(state.pending->kind).unit);
    char buf[128];
    if (best_rank.safe) {
        std::snprintf(buf, sizeof buf, ": more than %.0f\" from the enemy%s (D-202)", static_cast<double>(core::mm_to_inches(keep_mm)),
                      best_rank.vp > 0 ? ", by an objective worth the most" : ", nearest the centre");
    } else {
        std::snprintf(buf, sizeof buf, ": %.1f\" from the closest enemy model, the farthest it can be (D-202)",
                      static_cast<double>(core::mm_to_inches(best_rank.tie)));
    }
    why += buf;
    return single(core::action::PlaceMarker{*best}, why);
}

std::optional<PolicyResult> surge_objective_instead(const GameState& state, const std::vector<GameAction>& legal,
                                                    const MoveWeights& weights) {
    if (!state.pending || !state.mission) return std::nullopt;
    const auto* d = std::get_if<core::decision::SurgeMove>(&state.pending->kind);
    if (d == nullptr) return std::nullopt;
    const core::Unit* u = state.find_unit(d->unit);
    if (u == nullptr || core::unit_within_range_of_objective(state, *u)) return std::nullopt;  // it stands on one already
    const std::vector<int> worth = objective_worth(state, u->side, weights);
    std::optional<GameAction> best;
    int best_vp = 0;
    for (const GameAction& a : legal) {
        const auto* s = std::get_if<core::action::StartSurgeMove>(&a);
        if (s == nullptr || !s->instead || !s->objective || *s->objective >= state.mission->objectives.size()) continue;
        const core::ObjectiveArea& area = state.mission->objectives[*s->objective];
        if (area.controller == u->side) continue;  // its side holds it already
        const int vp = worth_of(worth, *s->objective);
        if (vp > best_vp) {
            best = a;
            best_vp = vp;
        }
    }
    if (!best) return std::nullopt;
    const std::size_t k = *std::get<core::action::StartSurgeMove>(*best).objective;
    return single(*best, client::unit_display_name(state, d->unit) + ": surge move towards objective " +
                             state.mission->objectives[k].name + " instead of a surge target (worth " +
                             std::to_string(best_vp) + " VP; D-189, D-202)");
}

std::optional<PolicyResult> continue_objective_surge(const GameState& state, core::Side side, std::uint64_t seed) {
    if (!state.pending || !state.mission || !state.flow.move) return std::nullopt;
    const core::MoveInProgress& mv = *state.flow.move;
    const auto* d = std::get_if<core::decision::MoveModels>(&state.pending->kind);
    if (d == nullptr || mv.type != core::MoveType::Surge || !mv.targets.empty() || !mv.toward_objective ||
        !mv.paths.empty() || *mv.toward_objective >= state.mission->objectives.size()) {
        return std::nullopt;
    }
    const core::Unit* u = state.find_unit(mv.unit);
    if (u == nullptr) return std::nullopt;
    const core::Position goal = state.mission->objectives[*mv.toward_objective].centre;
    const std::string reason = client::unit_display_name(state, mv.unit) + ": surge move straight towards objective " +
                               state.mission->objectives[*mv.toward_objective].name + " (21.02; D-189, D-202)";
    // The models closest to the objective move first (none ends on a model not yet moved, D-027); each straight towards
    // the objective's centre, stopping with its base at the marker's edge; the whole move tried at its full distance,
    // then shorter. A model a move would not take is left where it is (21.02: "each moved model").
    std::vector<const core::Model*> order;
    for (const core::Model& m : u->models) order.push_back(&m);
    std::stable_sort(order.begin(), order.end(), [&goal](const core::Model* a, const core::Model* b) {
        return std::hypot(a->position.x - goal.x, a->position.y - goal.y) <
               std::hypot(b->position.x - goal.x, b->position.y - goal.y);
    });
    for (const float part : {1.0f, 0.75f, 0.5f, 0.25f}) {
        Simulator sim(state, seed);
        std::vector<PlannedStep> steps;
        for (const core::Model* m : order) {
            const std::optional<float> reach = core::max_move_distance_mm(sim.state(), m->id);
            if (!reach) continue;
            const float dx = goal.x - m->position.x;
            const float dy = goal.y - m->position.y;
            const float dist = std::hypot(dx, dy);
            const float stop = core::circumscribed_radius(m->base) + kMarkerRadiusMm + 0.5f;
            float travel = std::min(part * *reach, dist - stop);
            for (int tries = 0; tries < 3 && travel > 1.0f; ++tries, travel *= 0.5f) {
                const core::Position to{m->position.x + dx / dist * travel, m->position.y + dy / dist * travel, 0.0f};
                const GameAction a = client::extend_path(sim.state(), m->id, to);
                const std::uint64_t hash = state_hash(sim.state());
                if (sim.step(side, a).ok()) {
                    steps.push_back(PlannedStep{hash, a, reason});
                    break;
                }
            }
        }
        if (steps.empty() || !core::move_end_problems(sim.state()).empty()) continue;
        const std::uint64_t hash = state_hash(sim.state());
        std::vector<core::GameEvent> events;
        if (!sim.step(side, core::action::CommitUnitMove{}, &events).ok()) continue;
        if (std::any_of(events.begin(), events.end(), [](const core::GameEvent& e) {
                return std::holds_alternative<core::event::UnitMoveReverted>(e);
            })) {
            continue;
        }
        steps.push_back(PlannedStep{hash, core::action::CommitUnitMove{}, reason});
        PolicyResult r{steps.front().action, reason, {}};
        r.rest.assign(std::make_move_iterator(steps.begin() + 1), std::make_move_iterator(steps.end()));
        return r;
    }
    return std::nullopt;  // the charge's auto move and its fall-backs (normal/charge.hpp)
}

std::optional<PolicyResult> decide_rule_option(const GameState& state, core::Side side, const std::vector<GameAction>& legal,
                                               const MoveWeights& weights) {
    if (!state.pending) return std::nullopt;
    const auto* d = std::get_if<core::decision::ChooseRuleOption>(&state.pending->kind);
    const core::RecordStep* st = running_step(state);
    if (d == nullptr || st == nullptr) return std::nullopt;
    const core::RuleResolution& res = *state.flow.rule_running;
    if (res.rule.record != d->record || res.rule.effect != d->effect) return std::nullopt;
    const core::Unit* own = res.rule.unit ? state.find_unit(*res.rule.unit) : nullptr;
    const std::string rule = core::record_name(state, d->record);
    // The plain options the engine lists (no set of options).
    std::vector<std::uint32_t> options;
    for (const GameAction& a : legal) {
        const auto* c = std::get_if<core::action::ChooseRuleOption>(&a);
        if (c != nullptr && (c->option & core::kOptionSet) == 0) options.push_back(c->option);
    }
    if (options.empty()) return std::nullopt;
    const auto answer = [&](std::uint32_t o, const std::string& why) {
        return single(core::action::ChooseRuleOption{o}, rule + ": " + why + " (D-202)");
    };
    if (const auto* sf = std::get_if<core::RecordSelectFeature>(st)) {
        // D-187 (TR3): the feature holding the most units its step names (the units its effect holds for while they are
        // within it), then the nearest the rule's unit.
        const auto candidates = core::feature_candidates(state, res.rule.unit, *sf);
        std::optional<std::uint32_t> best;
        int best_units = -1;
        float best_gap = 0.0f;
        for (const std::uint32_t o : options) {
            if (o >= candidates.size()) continue;
            const core::TerrainShape& shape = state.terrain[candidates[o].first].features[candidates[o].second].shape;
            int units = 0;
            for (const core::Unit& v : state.units) {
                if (core::is_destroyed(v) || !core::record_unit_matches(state, sf->units, res.rule.side, v)) continue;
                if (std::any_of(v.models.begin(), v.models.end(),
                                [&shape](const core::Model& m) { return core::within_shape(core::pose_of(m), shape); })) {
                    ++units;
                }
            }
            float gap = std::numeric_limits<float>::infinity();
            if (own != nullptr) {
                for (const core::Model& m : own->models) gap = std::min(gap, std::max(0.0f, core::shape_signed_distance(core::pose_of(m), shape)));
            }
            if (!best || units > best_units || (units == best_units && gap < best_gap - core::EPS_MM)) {
                best = o;
                best_units = units;
                best_gap = gap;
            }
        }
        if (!best) return std::nullopt;
        const auto& c = candidates[*best];
        return answer(*best, "terrain feature " + state.terrain[c.first].features[c.second].name + " (" +
                                 std::to_string(best_units) + " of the units it names within it)");
    }
    if (!state.mission) return std::nullopt;
    const std::vector<int> worth = objective_worth(state, side, weights);
    if (const auto* sec = std::get_if<core::RecordSecure>(st); sec != nullptr && sec->select) {
        // D-187 (OB1): the objective worth the most to the side (listed first on equal worth).
        const std::vector<std::uint32_t> candidates = core::secure_candidates(state, res.rule.side, res.rule.unit, *sec);
        std::optional<std::uint32_t> best;
        int best_vp = 0;
        for (const std::uint32_t o : options) {
            if (o >= candidates.size()) continue;
            const int vp = worth_of(worth, candidates[o]);
            if (!best || vp > best_vp) {
                best = o;
                best_vp = vp;
            }
        }
        if (!best) return std::nullopt;
        return answer(*best, "secures objective " + state.mission->objectives[candidates[*best]].name + " (worth " +
                                 std::to_string(best_vp) + " VP)");
    }
    if (const auto* ch = std::get_if<core::RecordChoose>(st); ch != nullptr && ch->objectives && ch->options == 0) {
        // D-192: a choice of the objective markers alone (option i is objective i): the one worth the most, discounted by
        // the distance from the rule's unit (12" away halves it; own decision, D-202).
        std::optional<std::uint32_t> best;
        double best_score = 0.0;
        for (const std::uint32_t o : options) {
            if (o >= state.mission->objectives.size()) continue;
            const float gap = unit_objective_gap(own, state.mission->objectives[o]);
            const double away = std::isfinite(gap) ? static_cast<double>(core::mm_to_inches(gap)) / 12.0 : 0.0;
            const double score = static_cast<double>(worth_of(worth, o) + 1) / (1.0 + away);
            if (!best || score > best_score + 1e-9) {
                best = o;
                best_score = score;
            }
        }
        if (!best) return std::nullopt;
        return answer(*best, "objective " + state.mission->objectives[*best].name + " (worth " +
                                 std::to_string(worth_of(worth, *best)) + " VP, nearest the unit for its worth)");
    }
    return std::nullopt;
}

}  // namespace wh40k::ai::normal
