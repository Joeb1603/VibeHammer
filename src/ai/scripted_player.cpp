#include "scripted_player.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>
#include <variant>

#include "auto_charge_move.hpp"
#include "core/engine/engine.hpp"
#include "core/engine/movement.hpp"
#include "core/geometry/units.hpp"
#include "core/state/battlefield_roles.hpp"
#include "core/state/objectives.hpp"
#include "core/state/queries.hpp"
#include "directions.hpp"
#include "normal/defaults.hpp"
#include "shot_plan.hpp"
#include "simulator.hpp"
#include "state_hash.hpp"

namespace wh40k::ai {

namespace {

using core::GameAction;
using core::GameState;
using core::Position;

constexpr float kCrowdingInches = 12.0f;       // Hold: what a friendly unit already on an objective is worth in distance
constexpr float kChargeWithinInches = 10.0f;   // Charge: the longest charge declared (a 2D6 roll of 10 or more: 1 in 6)
constexpr std::size_t kMaxMoveTries = 24;      // simulated ways to make one move

Position centre_of(const core::Unit& u) {
    Position c;
    for (const core::Model& m : u.models) {
        c.x += m.position.x;
        c.y += m.position.y;
    }
    const auto n = static_cast<float>(std::max<std::size_t>(1, u.models.size()));
    return Position{c.x / n, c.y / n, 0.0f};
}

float distance(const Position& a, const Position& b) { return std::hypot(a.x - b.x, a.y - b.y); }

bool within_area(const core::Unit& u, const core::ObjectiveArea& area) {
    return std::any_of(u.models.begin(), u.models.end(),
                       [&](const core::Model& m) { return core::model_within_objective(m, area); });
}

// 14.01: how far the unit's closest model is from the area.
float gap_to(const core::Unit& u, const core::ObjectiveArea& area) {
    float best = std::numeric_limits<float>::max();
    for (const core::Model& m : u.models) best = std::min(best, core::objective_gap_mm(core::pose_of(m), area));
    return best;
}

const core::Unit* closest_enemy(const GameState& state, const core::Unit& u, std::optional<core::UnitId> named) {
    const core::Unit* best = nullptr;
    float best_gap = 0.0f;
    for (const core::Unit& e : state.units) {
        if (e.side == u.side || e.models.empty()) continue;
        if (named && e.id == *named) return &e;
        const std::optional<float> gap = core::unit_distance(u, e);
        if (gap && (best == nullptr || *gap < best_gap)) {
            best = &e;
            best_gap = *gap;
        }
    }
    return best;
}

const core::ObjectiveArea* objective_for(const GameState& state, const core::Unit& u, const ScriptOrder& order) {
    if (!state.mission) return nullptr;
    const core::ObjectiveArea* best = nullptr;
    float best_cost = 0.0f;
    const std::optional<std::size_t> enemy_home = core::home_objective(state, core::opponent(u.side));
    for (std::size_t i = 0; i < state.mission->objectives.size(); ++i) {
        const core::ObjectiveArea& area = state.mission->objectives[i];
        if (!order.objective.empty()) {
            if (area.name == order.objective) return &area;
            continue;
        }
        if (i == enemy_home) continue;
        float cost = gap_to(u, area);
        for (const core::Unit& f : state.units) {
            if (f.side == u.side && f.id != u.id && !f.models.empty() && within_area(f, area)) {
                cost += core::inches_to_mm(kCrowdingInches);
            }
        }
        if (best == nullptr || cost < best_cost) {
            best = &area;
            best_cost = cost;
        }
    }
    return best;
}

// Where the unit's plan sends it: the point its centre heads for; none: it stays.
std::optional<Position> goal_of(const GameState& state, const core::Unit& u, const ScriptOrder& order) {
    if (u.models.empty() || core::is_engaged(state, u)) return std::nullopt;
    if (order.plan == ScriptPlan::Hold) {
        const core::ObjectiveArea* area = objective_for(state, u, order);
        if (area == nullptr) return std::nullopt;
        // On it: half of its models or more are within range.
        const auto in = std::count_if(u.models.begin(), u.models.end(),
                                      [&](const core::Model& m) { return core::model_within_objective(m, *area); });
        if (2 * in >= static_cast<std::ptrdiff_t>(u.models.size())) return std::nullopt;
        return area->centre;
    }
    if (order.plan == ScriptPlan::Charge) {
        const core::Unit* e = closest_enemy(state, u, order.target);
        if (e != nullptr) return centre_of(*e);
    }
    return std::nullopt;
}

// The proposals that move every model by (dx, dy), furthest along first (D-027: none ends on one still to move), and the
// commit; nullopt if the engine wouldn't let it stand.
std::optional<std::vector<PlannedStep>> translated(const GameState& state, core::Side side, const core::Unit& u, float dx,
                                                   float dy) {
    std::vector<const core::Model*> order;
    for (const core::Model& m : u.models) order.push_back(&m);
    std::stable_sort(order.begin(), order.end(), [&](const core::Model* a, const core::Model* b) {
        return a->position.x * dx + a->position.y * dy > b->position.x * dx + b->position.y * dy;
    });
    Simulator sim(state, 1);
    std::vector<PlannedStep> steps;
    const auto step = [&](const GameAction& a) {
        steps.push_back(PlannedStep{state_hash(sim.state()), a, "Script: move"});
        return sim.step(side, a).ok();
    };
    for (const core::Model* m : order) {
        const Position end{m->position.x + dx, m->position.y + dy, m->position.z};
        if (!step(core::action::ProposeModelMove{m->id, {end}})) return std::nullopt;
    }
    if (!core::move_end_problems(sim.state()).empty() || !step(core::action::CommitUnitMove{})) return std::nullopt;
    return steps;
}

}  // namespace

std::string_view script_plan_name(ScriptPlan plan) {
    switch (plan) {
        case ScriptPlan::Stay: return "stay";
        case ScriptPlan::Hold: return "hold";
        case ScriptPlan::Charge: return "charge";
    }
    return "stay";
}

std::optional<ScriptPlan> script_plan_from_name(std::string_view name) {
    for (const ScriptPlan p : {ScriptPlan::Stay, ScriptPlan::Hold, ScriptPlan::Charge}) {
        if (script_plan_name(p) == name) return p;
    }
    return std::nullopt;
}

ScriptOrder ScriptedPlayer::order_of(core::UnitId unit) const {
    for (const ScriptOrder& o : script_.orders) {
        if (o.unit == unit) return o;
    }
    return ScriptOrder{unit, script_.plan, {}, std::nullopt};
}

std::optional<GameAction> ScriptedPlayer::move_units(const GameState& state, core::Side side,
                                                     const std::vector<GameAction>& legal) const {
    // The first unit offered, in the engine's order.
    const auto first = std::find_if(legal.begin(), legal.end(), [](const GameAction& a) {
        return std::holds_alternative<core::action::StartMove>(a);
    });
    if (first == legal.end()) return std::nullopt;
    const core::UnitId id = std::get<core::action::StartMove>(*first).unit;
    const auto offered = [&](core::MoveType type) -> std::optional<GameAction> {
        for (const GameAction& a : legal) {
            const auto* m = std::get_if<core::action::StartMove>(&a);
            if (m != nullptr && m->unit == id && m->move_type == type) return a;
        }
        return std::nullopt;
    };
    const core::Unit* u = state.find_unit(id);
    if (u == nullptr) return offered(core::MoveType::RemainStationary);
    const ScriptOrder order = order_of(id);
    const std::optional<Position> goal = goal_of(state, *u, order);
    if (!goal || u->side != side) return offered(core::MoveType::RemainStationary);
    float m_mm = std::numeric_limits<float>::max();
    for (const core::Model& m : u->models) m_mm = std::min(m_mm, m.characteristics.move_mm.value_or(0.0f));
    bool advance = false;
    if (order.plan == ScriptPlan::Hold) {
        const core::ObjectiveArea* area = objective_for(state, *u, order);
        advance = area != nullptr && gap_to(*u, *area) > m_mm;
    } else {
        const core::Unit* e = closest_enemy(state, *u, order.target);
        const std::optional<float> gap = e != nullptr ? core::unit_distance(*u, *e) : std::nullopt;
        advance = gap && *gap > m_mm + core::inches_to_mm(12.0f);  // out of a charge's reach whatever it does
    }
    if (advance) {
        if (auto a = offered(core::MoveType::Advance)) return a;
    }
    if (auto n = offered(core::MoveType::Normal)) return n;
    return offered(core::MoveType::RemainStationary);
}

std::optional<GameAction> ScriptedPlayer::move_models(const GameState& state, core::Side side) {
    if (!state.flow.move || !state.flow.move->paths.empty()) return std::nullopt;
    const core::MoveType type = state.flow.move->type;
    if (type != core::MoveType::Normal && type != core::MoveType::Advance) return std::nullopt;
    const core::Unit* u = state.find_unit(state.flow.move->unit);
    if (u == nullptr || u->models.empty()) return std::nullopt;
    const std::optional<Position> goal = goal_of(state, *u, order_of(u->id));
    if (!goal) return std::nullopt;
    float reach = std::numeric_limits<float>::max();
    for (const core::Model& m : u->models) {
        reach = std::min(reach, core::max_move_distance_mm(state, m.id).value_or(0.0f));
    }
    const Position from = centre_of(*u);
    const float whole = distance(from, *goal);
    if (!(whole > 0.0f) || !(reach > 0.0f)) return std::nullopt;
    struct Try {
        float left = 0.0f;  // from the unit's centre to the goal afterwards
        float dx = 0.0f;
        float dy = 0.0f;
    };
    std::vector<Try> tries;
    const float ux = (goal->x - from.x) / whole;
    const float uy = (goal->y - from.y) / whole;
    const float longest = std::min(reach, whole) - 0.05f;  // short of the maximum by less than a millimetre's rounding
    for (const client::UnitVector& turn : client::kDirections16) {
        if (turn.x < -0.01f) continue;  // never away from the goal
        for (const float share : {1.0f, 0.8f, 0.6f, 0.4f, 0.2f}) {
            const float dx = (ux * turn.x - uy * turn.y) * longest * share;
            const float dy = (ux * turn.y + uy * turn.x) * longest * share;
            tries.push_back(Try{distance(Position{from.x + dx, from.y + dy, 0.0f}, *goal), dx, dy});
        }
    }
    std::stable_sort(tries.begin(), tries.end(), [](const Try& a, const Try& b) { return a.left < b.left; });
    for (std::size_t i = 0; i < tries.size() && i < kMaxMoveTries; ++i) {
        if (tries[i].left >= whole) break;
        if (auto steps = translated(state, side, *u, tries[i].dx, tries[i].dy)) {
            plan_ = std::move(*steps);
            const GameAction a = plan_.front().action;
            plan_.erase(plan_.begin());
            return a;
        }
    }
    return std::nullopt;  // it stays where it is (the fallback commits the move)
}

std::optional<GameAction> ScriptedPlayer::shoot(const GameState& state, core::Side side,
                                                const std::vector<GameAction>& legal) const {
    if (script_.actions) {
        // One unit within range of an objective acts, the one with the fewest wounds left first (it shoots the least).
        const core::Unit* best = nullptr;
        std::optional<GameAction> start;
        int best_wounds = 0;
        for (const GameAction& a : legal) {
            const auto* s = std::get_if<core::action::StartAction>(&a);
            if (s == nullptr || core::is_template(a)) continue;
            const core::Unit* u = state.find_unit(s->unit);
            if (u == nullptr || !core::unit_within_range_of_objective(state, *u)) continue;
            int wounds = 0;
            for (const core::Model& m : u->models) wounds += m.wounds_remaining;
            if (best == nullptr || (u != best && wounds < best_wounds)) {
                best = u;
                best_wounds = wounds;
                start = a;
            }
        }
        if (start) return start;
    }
    for (const GameAction& a : legal) {
        const auto* t = std::get_if<core::action::Shoot>(&a);
        if (t == nullptr) continue;
        const core::Unit* u = state.find_unit(t->unit);
        if (u == nullptr) continue;
        const client::ShotPlan plan(state, t->unit, t->type);
        std::vector<std::pair<float, core::UnitId>> targets;  // the ordered target first, then the closest
        for (const client::ShotOption& o : plan.options()) {
            const core::UnitId id = o.declaration.target;
            if (std::any_of(targets.begin(), targets.end(), [&](const auto& x) { return x.second == id; })) continue;
            const core::Unit* e = state.find_unit(id);
            if (e == nullptr) continue;
            const float gap = order_of(t->unit).target == id ? -1.0f : core::unit_distance(*u, *e).value_or(0.0f);
            targets.emplace_back(gap, id);
        }
        std::stable_sort(targets.begin(), targets.end(),
                         [](const auto& x, const auto& y) { return x.first < y.first; });
        for (const auto& [gap, id] : targets) {
            const core::action::Shoot s = plan.every_weapon_at(id);
            if (!s.shots.empty() && core::validate_action(state, side, s).ok()) return s;
        }
    }
    return std::nullopt;  // the fallback ends the step
}

std::optional<GameAction> ScriptedPlayer::charge(const GameState& state, const std::vector<GameAction>& legal) const {
    for (const GameAction& a : legal) {
        const auto* d = std::get_if<core::action::DeclareCharge>(&a);
        if (d == nullptr || order_of(d->unit).plan != ScriptPlan::Charge) continue;
        const core::Unit* u = state.find_unit(d->unit);
        if (u == nullptr) continue;
        const core::Unit* e = closest_enemy(state, *u, std::nullopt);
        const std::optional<float> gap = e != nullptr ? core::unit_distance(*u, *e) : std::nullopt;
        if (gap && *gap <= core::inches_to_mm(kChargeWithinInches)) return a;
    }
    return std::nullopt;
}

std::optional<GameAction> ScriptedPlayer::charge_move(const GameState& state, core::Side side,
                                                      const std::vector<GameAction>& legal) {
    // The first target set that a charge move can be made against, one that names the ordered target first.
    std::vector<const core::action::StartChargeMove*> starts;
    for (const GameAction& a : legal) {
        if (const auto* s = std::get_if<core::action::StartChargeMove>(&a)) starts.push_back(s);
    }
    std::stable_partition(starts.begin(), starts.end(), [&](const core::action::StartChargeMove* s) {
        const std::optional<core::UnitId> named = order_of(s->unit).target;
        return named && std::find(s->targets.begin(), s->targets.end(), *named) != s->targets.end();
    });
    for (const core::action::StartChargeMove* s : starts) {
        Simulator sim(state, 1);
        std::vector<PlannedStep> steps;
        const auto step = [&](const GameAction& a) {
            steps.push_back(PlannedStep{state_hash(sim.state()), a, "Script: charge"});
            return sim.step(side, a).ok();
        };
        if (!step(*s) || !client::auto_charge_move_available(sim.state())) continue;
        const client::AutoChargeMove move = client::auto_charge_move(sim.state());
        if (!move.ok()) continue;
        if (!std::all_of(move.moves.begin(), move.moves.end(), step)) continue;
        if (!core::move_end_problems(sim.state()).empty() || !step(core::action::CommitUnitMove{})) continue;
        plan_.assign(steps.begin() + 1, steps.end());
        return steps.front().action;
    }
    return std::nullopt;  // the fallback makes no charge move
}

std::optional<GameAction> ScriptedPlayer::choose(const GameState& state, core::Side side,
                                                 const std::vector<GameAction>& legal) {
    using namespace core;
    const DecisionKind& kind = state.pending->kind;
    if (std::holds_alternative<decision::MoveUnits>(kind)) return move_units(state, side, legal);
    if (std::holds_alternative<decision::Shoot>(kind)) return shoot(state, side, legal);
    if (std::holds_alternative<decision::Charge>(kind)) return charge(state, legal);
    if (std::holds_alternative<decision::SelectChargeTargets>(kind)) return charge_move(state, side, legal);
    if (std::holds_alternative<decision::SelectUnitToFight>(kind)) {
        for (const GameAction& a : legal) {
            const auto* s = std::get_if<action::SelectToFight>(&a);
            const Unit* u = s != nullptr ? state.find_unit(s->unit) : nullptr;
            if (u != nullptr && is_engaged(state, *u)) return a;
        }
        return std::nullopt;
    }
    const bool fight_step = std::holds_alternative<decision::PileIn>(kind) ||
                            std::holds_alternative<decision::OverrunPileIn>(kind) ||
                            std::holds_alternative<decision::Consolidate>(kind);
    if (std::holds_alternative<decision::MoveModels>(kind) && !fight_step) return move_models(state, side);
    if (fight_step) {  // D-050's auto move, the first offered that is worth making
        PolicyResult r = normal::default_answer(state, side, legal, 1);
        plan_ = std::move(r.rest);
        return r.action;
    }
    return std::nullopt;
}

BotChoice ScriptedPlayer::decide(const GameState& state, core::Side side) {
    BotChoice out;
    out.reason = "Script";
    if (!state.pending || state.pending->side != side) {
        out.stopped = true;
        out.problems.push_back("D-294: the script has no decision to answer");
        return out;
    }
    const std::uint64_t hash = state_hash(state);
    const bool looping = guard_.visit(hash);
    std::optional<GameAction> chosen;
    if (!plan_.empty() && plan_.front().expect_hash == hash) {
        chosen = plan_.front().action;
        plan_.erase(plan_.begin());
    } else {
        plan_.clear();
        if (!looping) chosen = choose(state, side, core::legal_actions(state, side));
    }
    if (chosen && !core::is_template(*chosen) && core::validate_action(state, side, *chosen).ok()) {
        out.action = *chosen;
        return out;
    }
    plan_.clear();
    const FallbackResult fb = fallback_action(state, side);
    if (!fb.action) {
        out.stopped = true;
        out.problems = fb.problems;
        return out;
    }
    out.action = *fb.action;
    return out;
}

}  // namespace wh40k::ai
