// M113 (D-115): 21.01 / 21.02 Surge moves. A rule that allows a surge move is data (GameState::surge_rules, the app's
// "In your opponent's Shooting phase, when an enemy unit has shot, if ... as a result of those attacks, this unit can
// make a surge move of up to D6"" form). While a unit shoots in its Shooting phase the enemy units with a rule are
// watched (AttackFlow::surge_watch); once its attacks are resolved each unit whose rule triggered is offered a surge move
// in turn (FlowState::surges): SurgeMove (decline, or start at the closest enemy unit), the distance roll, then the move
// itself through the movement sub-machine (MoveType::Surge; engine/movement.cpp).

#include <algorithm>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "core/engine/engine.hpp"
#include "core/engine/internal.hpp"
#include "core/rules/random_characteristics.hpp"
#include "core/rules/record_effects.hpp"
#include "core/rules/surging.hpp"
#include "core/state/objectives.hpp"
#include "core/state/queries.hpp"

namespace wh40k::core {

namespace detail {

namespace {

SurgeOffer& front_offer(GameState& state) {
    if (state.flow.surges.empty()) throw std::logic_error("D-115: no surge move is offered");
    return state.flow.surges.front();
}

const SurgeOffer& front_offer(const GameState& state) {
    if (state.flow.surges.empty()) throw std::logic_error("D-115: no surge move is offered");
    return state.flow.surges.front();
}

// The reason the front offer lapses now (21.02 ELIGIBLE IF, or no surge target), or nullopt.
std::optional<std::string> offer_problem(const GameState& state, const SurgeOffer& offer) {
    const Unit* u = state.find_unit(offer.unit);
    if (u == nullptr || u->models.empty()) {
        return "21.02: " + unit_label(offer.unit) + " is no longer on the battlefield";
    }
    if (auto problem = surge_move_problem(state, *u)) return problem;
    if (surge_targets(state, *u).empty()) {
        return "21.02: no enemy unit is on the battlefield to be " + unit_label(offer.unit) + "'s surge target";
    }
    return std::nullopt;
}

// 21.02: the surge move starts: its distance is known, so the models move (01.03: its player is the active player).
void begin_surge_move(GameState& state, const SurgeOffer& offer, Events& events) {
    const Unit& u = *state.find_unit(offer.unit);
    events.push_back(event::MoveStarted{u.id, MoveType::Surge, std::nullopt});
    MoveInProgress mv;
    mv.unit = u.id;
    mv.type = MoveType::Surge;
    // 21.02 BEFORE MOVING: the surge target. M174b (D-189, MV1): none when the closest objective is selected instead.
    if (!offer.instead) mv.targets = {*offer.target};
    mv.toward_objective = offer.objective;  // M168b (D-175): Synaptic Goading's closest objective marker instead
    for (const Model& m : u.models) mv.starts.push_back(ModelStart{m.id, m.position, m.facing_deg});
    state.flow.activation = Activation{u.id, ActivationKind::Move};  // 01.03
    state.flow.move = std::move(mv);
}

}  // namespace

// ---- watching a unit's shooting ----

void watch_surges(const GameState& state, AttackFlow& f) {
    // M160 (D-166, M3): or a record's "surge" block in play.
    const bool records = record_surges_in_play(state);
    if (state.surge_rules.empty() && !records) return;  // every other state reads and writes as before
    // 21.01: "In your opponent's Shooting phase, when an enemy unit has shot": a unit's shooting in the Shoot step of
    // its player's Shooting phase (not Fire Overwatch's snap shots: the opponent's Movement phase).
    if (f.context.type != AttackType::Shooting || f.context.snap_shooting || state.flow.stage != Stage::Shoot) return;
    const Unit* attacker = state.find_unit(f.attacker);
    if (attacker == nullptr) return;
    for (const Unit& u : state.units) {
        if (u.side == attacker->side || u.models.empty()) continue;
        if (unit_surge_rules(state, u).empty() && (!records || record_surges(state, u).empty())) continue;
        f.surge_watch.push_back(SurgeWatch{u.id, static_cast<int>(u.models.size()), remaining_wounds(u), false});
    }
}

void mark_surge_hit(AttackFlow& f, UnitId target) {
    for (SurgeWatch& w : f.surge_watch) {
        if (w.unit == target) w.hit = true;
    }
}

void queue_surges(GameState& state, const AttackFlow& f, Events& events) {
    for (const SurgeWatch& w : f.surge_watch) {
        const Unit* now = state.find_unit(w.unit);
        if (now != nullptr && now->models.empty()) now = nullptr;
        if (now == nullptr) continue;  // nothing left to move
        // Its first rule (in file order) whose condition holds: 21.02 allows one move a phase anyway (own decision).
        bool offered = false;
        for (const std::size_t r : unit_surge_rules(state, *now)) {
            if (!surge_condition_met(state.surge_rules[r].condition, w, now)) continue;
            state.flow.surges.push_back(SurgeOffer{w.unit, r, std::nullopt, std::nullopt});
            events.push_back(event::SurgeMoveTriggered{w.unit, r, state.surge_rules[r].name, f.attacker});
            offered = true;
            break;
        }
        // M160 (D-166, M3): then its records' "surge" blocks (the scenario's rules first, own decision), the first whose
        // condition holds.
        if (offered || !record_surges_in_play(state)) continue;
        for (const RecordSurgeRule& r : record_surges(state, *now)) {
            if (!surge_condition_met(r.surge.condition, w, now)) continue;
            SurgeOffer offer{w.unit, 0, std::nullopt, std::nullopt};
            offer.record = r.ref;
            state.flow.surges.push_back(offer);
            events.push_back(event::SurgeMoveTriggered{w.unit, 0, record_name(state, r.ref.record), f.attacker});
            break;
        }
    }
}

float objective_marker_gap_mm(const BasePose& pose, const ObjectiveArea& area) {
    if (!area.marker || area.shape) return objective_gap_mm(pose, area);
    return base_distance(pose, BasePose{area.centre, Base{BaseShape::Round, kObjectiveMarkerDiameterMm, 0.0f}, 0.0f});
}

namespace {

// M168b (D-175): the objective markers closest to `unit` (its models' least gap to each; ties kept), for a surge_options
// block's "end that move as close as possible to the closest objective marker" (Synaptic Goading).
std::vector<std::size_t> closest_objectives(const GameState& state, const Unit& unit) {
    std::vector<std::size_t> out;
    if (!state.mission) return out;
    std::optional<float> best;
    const auto& objectives = state.mission->objectives;
    for (std::size_t k = 0; k < objectives.size(); ++k) {
        float gap = 0.0f;
        bool any = false;
        for (const Model& m : unit.models) {
            const float g = objective_marker_gap_mm(pose_of(m), objectives[k]);  // Codex review: the marker itself
            gap = any ? std::min(gap, g) : g;
            any = true;
        }
        if (!any) continue;
        if (!best || gap < *best - EPS_MM) {
            best = gap;
            out = {k};
        } else if (gap <= *best + EPS_MM) {
            out.push_back(k);
        }
    }
    return out;
}

std::vector<std::size_t> surge_objective_options(const GameState& state, const Unit& unit, bool instead = false) {
    const std::optional<RecordSurgeOptions> o = record_surge_options(state, unit);
    if (!o || !(instead ? o->objective_instead : o->objective)) return {};
    return closest_objectives(state, unit);
}

}  // namespace

bool offer_surge_moment(GameState& state, Events&) {
    if (!records_in_play(state) || !trigger_in_play(state, RecordTrigger::MakesSurgeMove)) return false;
    SurgeOffer& offer = front_offer(state);
    if (offer.offered || offer.target || offer_problem(state, offer)) return false;
    offer.offered = true;
    // "just before ... makes a surge move" (Synaptic Goading): the moment's stratagems, at once (own decision: before
    // its player decides whether to make the move).
    Trigger t;
    t.kind = RecordTrigger::MakesSurgeMove;
    t.unit = offer.unit;
    return open_moment_window(state, t);
}

// ---- the offers ----

bool surge_offer_pending(const GameState& state) {
    return !state.flow.surges.empty() && !state.flow.attack && !state.flow.move;
}

std::optional<PendingDecision> surge_decision(const GameState& state) {
    const SurgeOffer& offer = front_offer(state);
    const Unit* u = state.find_unit(offer.unit);
    if (offer.target) {
        // 21.02 MAXIMUM DISTANCE: the rule's random distance, rolled by the unit's player (D-095).
        if (u != nullptr && !offer.distance_in) return PendingDecision{u->side, decision::RollDice{RollKind::Surge, u->id}};
        throw std::logic_error("D-115: a surge move with its distance known is not in progress");
    }
    if (offer_problem(state, offer)) return std::nullopt;  // the offer lapses (surge_progress)
    return PendingDecision{u->side, decision::SurgeMove{u->id}};
}

void surge_progress(GameState& state, Events& events) {
    const SurgeOffer offer = front_offer(state);
    const std::optional<std::string> problem = offer_problem(state, offer);
    if (!problem) throw std::logic_error("D-115: the surge move offer waits for its unit's player");
    events.push_back(event::SurgeMoveNotAllowed{offer.unit, *problem});
    state.flow.surges.erase(state.flow.surges.begin());
}

std::vector<GameAction> legal_for(const GameState& state, const decision::SurgeMove& d) {
    std::vector<GameAction> out{action::DeclineSurgeMove{d.unit}};  // 21.01 "can": no move listed first
    if (const Unit* u = state.find_unit(d.unit)) {
        for (const UnitId t : surge_targets(state, *u)) out.push_back(action::StartSurgeMove{d.unit, t});
        // M168b (D-175): with a surge_options block, the same ending closer to the closest objective marker instead
        // (after them: the earlier answers keep their indices).
        for (const std::size_t k : surge_objective_options(state, *u)) {
            for (const UnitId t : surge_targets(state, *u)) out.push_back(action::StartSurgeMove{d.unit, t, k});
        }
        // M174b (D-189, MV1): "instead of selecting a surge target, you can select the closest objective": one answer
        // per closest objective (the answer's target is the closest enemy unit, as the offer's place-holder; no surge
        // target is selected).
        const std::vector<UnitId> targets = surge_targets(state, *u);
        if (!targets.empty()) {
            for (const std::size_t k : surge_objective_options(state, *u, true)) {
                out.push_back(action::StartSurgeMove{d.unit, targets.front(), k, true});
            }
        }
    }
    return out;
}

ValidationResult validate_details(const GameState& state, Side, const action::DeclineSurgeMove& a) {
    const auto& d = std::get<decision::SurgeMove>(state.pending->kind);
    if (a.unit != d.unit) {
        return ValidationResult::failure("21.01: the surge move offered is " + unit_label(d.unit) + "'s, not " +
                                         unit_label(a.unit) + "'s");
    }
    return ValidationResult::success();
}

void apply_details(GameState& state, Side, const action::DeclineSurgeMove& a, DiceSource&, Events& events) {
    events.push_back(event::SurgeMoveDeclined{a.unit});
    state.flow.surges.erase(state.flow.surges.begin());
}

ValidationResult validate_details(const GameState& state, Side, const action::StartSurgeMove& a) {
    const auto& d = std::get<decision::SurgeMove>(state.pending->kind);
    if (a.unit != d.unit) {
        return ValidationResult::failure("21.02: the surge move offered is " + unit_label(d.unit) + "'s, not " +
                                         unit_label(a.unit) + "'s");
    }
    const Unit& u = *state.find_unit(d.unit);
    const std::vector<UnitId> targets = surge_targets(state, u);
    if (std::find(targets.begin(), targets.end(), a.target) == targets.end()) {
        std::string closest;
        for (const UnitId t : targets) closest += (closest.empty() ? "" : ", ") + unit_label(t);
        return ValidationResult::failure("21.02: " + unit_label(a.target) + " is not the closest enemy unit to " +
                                         unit_label(a.unit) + " (the surge target is " + closest + ")");
    }
    if (a.instead && !a.objective) {
        return ValidationResult::failure("D-189: a surge move instead of a surge target names the closest objective");
    }
    if (a.objective) {
        const std::vector<std::size_t> options = surge_objective_options(state, u, a.instead);
        if (std::find(options.begin(), options.end(), *a.objective) == options.end()) {
            if (a.instead) {
                return ValidationResult::failure("D-189: " + unit_label(a.unit) + " can select the closest objective "
                                                 "instead of a surge target only by a rule, and objective " +
                                                 std::to_string(*a.objective + 1) + " is not the closest");
            }
            return ValidationResult::failure("D-175: " + unit_label(a.unit) + " can end its surge move closer to the "
                                             "closest objective marker only by a rule, and objective " +
                                             std::to_string(*a.objective + 1) + " is not the closest");
        }
    }
    return ValidationResult::success();
}

void apply_details(GameState& state, Side, const action::StartSurgeMove& a, DiceSource&, Events& events) {
    SurgeOffer& offer = front_offer(state);
    offer.target = a.target;  // 21.02 BEFORE MOVING
    offer.objective = a.objective;  // M168b (D-175)
    offer.instead = a.instead;      // M174b (D-189, MV1)
    events.push_back(event::SurgeMoveStarted{a.unit, a.target, a.instead});
    const DiceExpr distance = surge_offer_distance(state, offer);  // M160 (D-166): a record's too
    if (offer.distance_in) {
        // D-005: the roll made for this offer stands: no dice are rolled again.
        events.push_back(event::SurgeRolled{a.unit, to_string(distance), {}, *offer.distance_in, true});
    } else if (distance.is_fixed()) {
        offer.distance_in = distance.fixed_value();  // a fixed distance is not rolled
        events.push_back(event::SurgeRolled{a.unit, to_string(distance), {}, *offer.distance_in, false});
    } else {
        return;  // the distance roll waits for the unit's player (surge_decision)
    }
    begin_surge_move(state, offer, events);
}

// ---- the distance roll ----

void make_surge_roll(GameState& state, DiceSource& dice, Events& events) {
    SurgeOffer& offer = front_offer(state);
    const DiceExpr distance = surge_offer_distance(state, offer);  // M160 (D-166): a record's too
    const CharacteristicRoll roll = roll_characteristic(dice, distance);  // 01.05 (a D3 halved, rounding up)
    offer.distance_in = std::max(0, roll.value);
    events.push_back(event::SurgeRolled{offer.unit, to_string(distance), roll.dice, *offer.distance_in, false});
    // 15.02 Command Re-roll doesn't list it: no window, the roll stands (D-096). M168b (D-175): a record's re-roll
    // (Synaptic Goading) is offered in D-096's window after it (none opens when none can be used).
    if (records_in_play(state)) {
        after_roll(state, RollKind::Surge, offer.unit, 0, roll.dice, {}, events);
        return;
    }
    begin_surge_move(state, offer, events);
}

void apply_surge_roll(GameState& state, const std::vector<int>& faces, Events& events) {
    SurgeOffer& offer = front_offer(state);
    offer.distance_in = std::max(0, characteristic_from_faces(surge_offer_distance(state, offer), faces).value);
    begin_surge_move(state, offer, events);
}

event::RerolledRoll surge_roll_result(const GameState& state, const std::vector<int>& faces) {
    const SurgeOffer& offer = front_offer(state);
    const DiceExpr distance = surge_offer_distance(state, offer);
    return event::SurgeRolled{offer.unit, to_string(distance), faces,
                              std::max(0, characteristic_from_faces(distance, faces).value), false};
}

void describe_surge_roll(const GameState& state, RollDiceInfo& info) {
    if (state.flow.surges.empty()) return;
    const DiceExpr distance = surge_offer_distance(state, state.flow.surges.front());  // M160 (D-166)
    info.dice = distance.num_dice;
    info.expression = to_string(distance);
}

// ---- the end of the move ----

void surge_move_committed(GameState& state) {
    state.flow.surges.erase(state.flow.surges.begin());  // the offer is resolved
}

void surge_move_reverted(GameState& state) {
    // 03 sidebar: the unit has not been selected to make that move: back to its offer, the roll standing (D-005).
    front_offer(state).target.reset();
}

void mark_moved(GameState& state, Unit& unit) {
    // 21.02, only with surge rules (M160, D-166: or a record's in play).
    if (!state.surge_rules.empty() || record_surges_in_play(state)) unit.phase_flags.moved = true;
}

}  // namespace detail

}  // namespace wh40k::core
