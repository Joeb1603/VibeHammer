// M111 (D-113): Transports (18) and Firing Deck (24.14). The units embarked within a TRANSPORT are in
// GameState::embarked, not on the battlefield (app 01.02.04).
// - Embarking (18.02): just after a normal, advance or fall-back move the unit's player decides (the Embark decision):
//   Embark (the unit leaves the battlefield) or DeclineEmbark.
// - The disembark move (18.04): from the Move Units step, which waits for each embarked unit (09.02, app 09.02.01):
//   StartMove RemainStationary (it stays embarked) or StartDisembark in the mode 18.04 gives; Combat's hazard rolls
//   (06.03, 06.02) on the embarked unit; then its set-up (DisembarkSetUp: DeployUnit, or CancelDisembark); Tactical's
//   following normal or advance move (DisembarkedMove).
// - The emergency disembark (18.05): queued when a TRANSPORT model is destroyed (model_destroyed), resolved once no
//   attack is in progress, before any deadly demise (24.08's example): its hazard rolls, then its set-up
//   (EmergencyDisembark: DeployUnit, or CannotSetUp when no model can be set up).
// - Firing Deck (24.14): the weapons appended to the TRANSPORT model for its attacks, then removed.
// The set-up's rules are set_up_problems' (core/state/deployment.hpp), which reads where the unit is.

#include <algorithm>
#include <stdexcept>
#include <string>
#include <utility>
#include <variant>

#include "core/engine/engine.hpp"
#include "core/engine/internal.hpp"
#include "core/state/mission_pack.hpp"
#include "core/geometry/pose.hpp"
#include "core/model/keywords.hpp"
#include "core/rules/core_abilities.hpp"
#include "core/rules/mortal_wounds.hpp"
#include "core/rules/record_effects.hpp"
#include "core/state/deployment.hpp"
#include "core/state/queries.hpp"
#include "core/state/transports.hpp"
#include "core/rules/characteristics.hpp"

namespace wh40k::core::detail {

namespace {

ValidationResult from_problems(std::vector<std::string> problems) {
    ValidationResult r;
    r.reasons = std::move(problems);
    return r;
}

EmbarkedUnit* find_embarked_mut(GameState& state, UnitId id) {
    for (EmbarkedUnit& e : state.embarked) {
        if (e.unit.id == id) return &e;
    }
    return nullptr;
}

DisembarkInProgress& current_mut(GameState& state) {
    if (state.flow.disembark) return *state.flow.disembark;
    if (!state.flow.emergency_disembarks.empty() && !state.flow.attack) return state.flow.emergency_disembarks.front();
    throw std::logic_error("D-113: no disembark move is in progress");
}

// The disembark in progress is over (set up, cancelled, or its unit destroyed).
void end_current(GameState& state) {
    if (state.flow.disembark) {
        state.flow.disembark.reset();
        return;
    }
    state.flow.emergency_disembarks.erase(state.flow.emergency_disembarks.begin());
}

// The embarked unit leaves `embarked` for `units` at its id position (`units` stays in id order).
Unit& take_out(GameState& state, UnitId id) {
    const auto it = std::find_if(state.embarked.begin(), state.embarked.end(),
                                 [id](const EmbarkedUnit& e) { return e.unit.id == id; });
    if (it == state.embarked.end()) throw std::logic_error("D-113: " + unit_label(id) + " is not embarked");
    Unit unit = std::move(it->unit);
    state.embarked.erase(it);
    const auto at = std::upper_bound(state.units.begin(), state.units.end(), id,
                                     [](UnitId value, const Unit& u) { return value < u.id; });
    return *state.units.insert(at, std::move(unit));
}

// The unit's models where `a` places them (03.02).
void place(Unit& unit, const action::DeployUnit& a) {
    for (const ModelPlacement& p : a.models) {
        Model* m = find_model(unit, p.model);
        m->position = p.position;
        m->facing_deg = m->base.shape == BaseShape::Round ? 0.0f : footprint_facing_deg(p.facing_deg);  // D-074
    }
}

// Each side still has a unit on the battlefield, embarked or in strategic reserves (D-007 as M110/M111 amend it).
bool both_sides_in_the_game(const GameState& state) {
    // D-271: a mission-pack game goes on once a side has nothing left (D-128), so what is owed is still made.
    if (is_mission_pack(state)) return true;
    for (const Side side : {Side::A, Side::B}) {
        bool any = std::any_of(state.units.begin(), state.units.end(),
                               [side](const Unit& u) { return u.side == side && !is_destroyed(u); });
        any = any || std::any_of(state.reserves.begin(), state.reserves.end(), [side](const Unit& u) { return u.side == side; });
        any = any || std::any_of(state.embarked.begin(), state.embarked.end(),
                                 [side](const EmbarkedUnit& e) { return e.unit.side == side && !e.unit.models.empty(); });
        if (!any) return false;
    }
    return true;
}

bool can_move_models(const Unit& u) {
    return !u.models.empty() && std::all_of(u.models.begin(), u.models.end(),
                                            [&u](const Model& m) { return move_mm(u, m).has_value(); });
}

// The embarked units the Move Units step waits for: `side`'s, not selected to move, within a TRANSPORT on the
// battlefield.
bool waits_for(const GameState& state, Side side, const EmbarkedUnit& e) {
    if (e.unit.side != side || e.unit.phase_flags.selected_to_move || e.unit.models.empty()) return false;
    const Unit* t = state.find_unit(e.transport);
    return t != nullptr && !is_destroyed(*t);
}

// The set-up's models left out (18.05: destroyed), in unit order.
std::vector<ModelId> left_out(const Unit& unit, const action::DeployUnit& a) {
    std::vector<ModelId> out;
    for (const Model& m : unit.models) {
        const bool placed = std::any_of(a.models.begin(), a.models.end(),
                                        [&m](const ModelPlacement& p) { return p.model == m.id; });
        if (!placed) out.push_back(m.id);
    }
    return out;
}

}  // namespace

Unit* find_any_unit(GameState& state, UnitId id) {
    if (Unit* u = state.find_unit(id)) return u;
    for (std::vector<Unit>* list : {&state.undeployed, &state.reserves}) {
        for (Unit& u : *list) {
            if (u.id == id) return &u;
        }
    }
    if (EmbarkedUnit* e = find_embarked_mut(state, id)) return &e->unit;
    return nullptr;
}

// ---- 09.02 Move Units: the embarked units ----

// M168b (D-175): an arrival_disembark block of the TRANSPORT (Aerial Seeding) holds, it was set up on the battlefield
// this turn, and the unit can disembark: it may not stay embarked.
bool must_disembark(const GameState& state, const EmbarkedUnit& e) {
    if (!records_in_play(state)) return false;
    const Unit* t = state.find_unit(e.transport);
    if (t == nullptr || is_destroyed(*t) || !t->turn_flags.set_up_this_turn) return false;
    return record_arrival_disembark(state, *t).has_value() && !disembark_problem(state, e.unit.id);
}

bool embarked_to_select(const GameState& state, Side side) {
    return std::any_of(state.embarked.begin(), state.embarked.end(),
                       [&](const EmbarkedUnit& e) { return waits_for(state, side, e); });
}

void append_embarked_moves(const GameState& state, Side side, std::vector<GameAction>& out) {
    for (const EmbarkedUnit& e : state.embarked) {
        if (!waits_for(state, side, e)) continue;
        // M168b (D-175): "must immediately disembark after it has been set up" (Aerial Seeding): no staying while it can.
        if (!must_disembark(state, e)) {
            out.push_back(action::StartMove{e.unit.id, MoveType::RemainStationary, std::nullopt});  // it stays embarked
        }
        if (!disembark_problem(state, e.unit.id)) {
            const DisembarkMode mode = required_disembark_mode(state, e.unit.id).value_or(DisembarkMode::Tactical);
            out.push_back(action::StartDisembark{e.unit.id, mode});
            if (mode == DisembarkMode::Tactical && !disembark_mode_problem(state, e.unit.id, DisembarkMode::Combat)) {
                out.push_back(action::StartDisembark{e.unit.id, DisembarkMode::Combat});
            }
        }
        // M174b (D-189, TP1): an assault or shock disembark by its TRANSPORT's rule (after the others).
        for (const DisembarkMode m : rule_disembark_modes(state, e.unit.id)) {
            if (!disembark_mode_problem(state, e.unit.id, m)) out.push_back(action::StartDisembark{e.unit.id, m});
        }
    }
}

ValidationResult validate_embarked_move(const GameState& state, Side side, const EmbarkedUnit& e,
                                        const action::StartMove& a) {
    const std::string who = unit_label(e.unit.id);
    if (e.unit.side != side) return ValidationResult::failure("09.02: " + who + " is not a friendly unit");
    if (!waits_for(state, side, e)) {
        if (e.unit.phase_flags.selected_to_move) {
            return ValidationResult::failure("09.02: " + who + " has already been selected to move this phase");
        }
        return ValidationResult::failure("18.03: " + who + " is embarked within a TRANSPORT that is not on the battlefield");
    }
    if (a.move_type != MoveType::RemainStationary || a.fall_back_mode) {
        return ValidationResult::failure("18.03: " + who + " is embarked within a TRANSPORT: it can stay embarked (remain "
                                         "stationary) or make a disembark move (18.04), not a " +
                                         std::string(move_type_name(a.move_type)) + " move");
    }
    if (must_disembark(state, e)) {
        return ValidationResult::failure("D-175: " + who + " must disembark from its TRANSPORT, just set up (a rule)");
    }
    return ValidationResult::success();
}

void apply_embarked_move(GameState& state, UnitId unit, Events& events) {
    find_embarked_mut(state, unit)->unit.phase_flags.selected_to_move = true;  // 09.02; it stays embarked
    events.push_back(event::UnitRemainedStationary{unit, false, true});
}

// ---- 18.04 Tactical Disembark: the normal or advance move that follows ----

std::optional<PendingDecision> disembarked_move_decision(const GameState& state) {
    if (!state.flow.disembarked_move) return std::nullopt;
    const Unit* u = state.find_unit(*state.flow.disembarked_move);
    if (u == nullptr) throw std::logic_error("D-113: the Tactical Disembark's unit is not on the battlefield");
    return PendingDecision{u->side, decision::DisembarkedMove{u->id}};
}

std::vector<GameAction> legal_for(const GameState&, const decision::DisembarkedMove& d) {
    return {action::StartMove{d.unit, MoveType::Normal, std::nullopt},
            action::StartMove{d.unit, MoveType::Advance, std::nullopt}};
}

ValidationResult validate_disembarked_move(const GameState& state, Side side, const action::StartMove& a) {
    const UnitId unit = std::get<decision::DisembarkedMove>(state.pending->kind).unit;
    if (a.unit != unit) {
        return ValidationResult::failure("18.04: " + unit_label(unit) + " makes its Tactical Disembark's move now, not " +
                                         unit_label(a.unit));
    }
    const Unit* u = state.find_unit(a.unit);
    if (u == nullptr || u->side != side) return ValidationResult::failure("09.02: " + unit_label(a.unit) + " is not a friendly unit");
    if (a.move_type != MoveType::Normal && a.move_type != MoveType::Advance) {
        return ValidationResult::failure("18.04: after a Tactical Disembark the unit makes a normal or advance move, not a " +
                                         std::string(move_type_name(a.move_type)) + " move");
    }
    return validate_move_type(state, *u, a);
}

void apply_disembarked_move(GameState& state, const action::StartMove& a, DiceSource& dice, Events& events) {
    state.flow.disembarked_move.reset();
    begin_move(state, a, dice, events);  // 09.02: it was selected to move with its disembark move
}

// ---- 18.02 Embarking ----

void offer_embark(GameState& state, UnitId unit) {
    if (!transports_to_embark(state, unit).empty()) state.flow.embark = unit;
}

std::optional<PendingDecision> embark_decision(const GameState& state) {
    if (!state.flow.embark) return std::nullopt;
    const Unit* u = state.find_unit(*state.flow.embark);
    if (u == nullptr) throw std::logic_error("D-113: the unit that may embark is not on the battlefield");
    return PendingDecision{u->side, decision::Embark{u->id}};
}

bool disembark_waits_for_rules(const GameState& state) {
    // Only a disembark move selected in the Move Units step, before its hazard rolls: the rules queued then are those
    // its selection triggered (the step's decision is made with the queue empty). Codex on PR 150: where its hazard
    // rolls stand from earlier in the phase (D-005), those its selection triggered still (`selection_rules`).
    const std::optional<DisembarkInProgress>& d = state.flow.disembark;
    return d && (!d->hazards_made || d->selection_rules) &&
           (state.flow.rule_running.has_value() || !state.flow.rule_queue.empty());
}

// M174b (D-189, TP1): a rule's embark step ("Your unit embarks within that TRANSPORT unit": Duty Is Never Done): the unit
// embarks within one of the TRANSPORTs it can (its player's choice of which); with none it stays (the step lapses).
void offer_rule_embark(GameState& state, UnitId unit, int within_in) {
    state.flow.embark = unit;
    state.flow.embark_rule_in = within_in;
    if (transports_to_embark(state, unit).empty()) {
        state.flow.embark.reset();
        state.flow.embark_rule_in = 0;
    }
}

// M204 (D-234, EM1): a rule's embark step of 18.02's form (`step`: its record, effect and step): the Embark decision,
// declinable, within the step's distance of a TRANSPORT of its filter; with `charging`, that enemy unit's charge targets
// are cleared once the unit embarks.
void offer_rule_embark_within(GameState& state, UnitId unit, RuleBlockRef step, std::optional<UnitId> charging) {
    state.flow.embark = unit;
    state.flow.embark_rule = step;
    state.flow.embark_clears_charge = charging;
    if (transports_to_embark(state, unit).empty()) {
        state.flow.embark.reset();
        state.flow.embark_rule.reset();
        state.flow.embark_clears_charge.reset();
    }
}

// M174b (D-189, TP1): a rule's disembark step ("Your unit can: Make a disembark move": Burning Vengeance): queued with the
// emergency disembarks, so it is made before the rule's next step; 18.04's ELIGIBLE IF (its TRANSPORT on the battlefield,
// not advanced or fallen back this phase) and its modes: Tactical where the unit can be set up so, Combat otherwise.
bool queue_rule_disembark(GameState& state, UnitId unit, Events& events) {
    const EmbarkedUnit* e = find_embarked(state, unit);
    if (e == nullptr || e->unit.models.empty()) return false;
    const Unit* t = state.find_unit(e->transport);
    if (t == nullptr || is_destroyed(*t) || t->turn_flags.advanced || t->turn_flags.fell_back) return false;
    DisembarkInProgress d;
    d.unit = unit;
    d.transport = e->transport;
    d.mode = propose_disembark(state, unit, DisembarkMode::Tactical) ? DisembarkMode::Tactical : DisembarkMode::Combat;
    d.by_rule = true;
    // D-005: Combat's hazard rolls stand for the phase.
    d.hazards_made = d.mode == DisembarkMode::Combat && e->unit.phase_flags.disembark_hazards_made;
    events.push_back(event::DisembarkStarted{unit, e->transport, d.mode});
    state.flow.emergency_disembarks.push_back(std::move(d));
    return true;
}

std::vector<GameAction> legal_for(const GameState& state, const decision::Embark& d) {
    std::vector<GameAction> out;
    // M174b (D-189, TP1): a rule's embark is no choice ("Your unit embarks"), only of which TRANSPORT.
    if (state.flow.embark_rule_in == 0) out.push_back(action::DeclineEmbark{d.unit});
    for (const UnitId t : transports_to_embark(state, d.unit)) out.push_back(action::Embark{d.unit, t});
    return out;
}

ValidationResult validate_details(const GameState& state, Side, const action::Embark& a) {
    const UnitId unit = std::get<decision::Embark>(state.pending->kind).unit;
    if (a.unit != unit) {
        return ValidationResult::failure("18.02: " + unit_label(unit) + " may embark now, not " + unit_label(a.unit));
    }
    if (auto p = embark_problem(state, a.unit, a.transport)) return ValidationResult::failure(std::move(*p));
    return ValidationResult::success();
}

void apply_details(GameState& state, Side side, const action::Embark& a, DiceSource&, Events& events) {
    state.flow.embark.reset();
    state.flow.embark_rule_in = 0;  // M174b (D-189)
    const std::optional<RuleBlockRef> rule = state.flow.embark_rule;
    const std::optional<UnitId> charging = state.flow.embark_clears_charge;
    state.flow.embark_rule.reset();
    state.flow.embark_clears_charge.reset();
    embark_unit(state, side, a.unit, a.transport, events);
    // M204 (D-234, EM1): "That enemy unit can then select new charge targets" (HASTY EXTRACTION): back to its Before
    // Moving (11.04), as Combat Embarkation's (D-199).
    std::optional<MoveInProgress>& mv = state.flow.move;
    if (rule && charging && mv && mv->type == MoveType::Charge && mv->unit == *charging) {
        mv.reset();
        events.push_back(event::ChargeTargetsCleared{record_name(state, rule->record), *charging, side});
    }
}

void embark_unit(GameState& state, Side side, UnitId unit, UnitId transport, Events& events) {
    Unit* u = state.find_unit(unit);
    // M108 (D-110): 16.01: leaving the battlefield ends the action it performs (its move already has).
    end_action(state, *u, "16.01: " + unit_label(unit) + " left the battlefield (it embarked within a TRANSPORT)", events);
    record_left_battlefield(state, *u, LeftHow::Embarked);  // M119 (D-121): the Companion's "Leaves the Battlefield"
    const auto it = std::find_if(state.units.begin(), state.units.end(), [unit](const Unit& x) { return x.id == unit; });
    EmbarkedUnit e{transport, std::move(*it)};
    state.units.erase(it);
    const auto at = std::upper_bound(state.embarked.begin(), state.embarked.end(), unit,
                                     [](UnitId value, const EmbarkedUnit& x) { return value < x.unit.id; });
    state.embarked.insert(at, std::move(e));
    events.push_back(event::UnitEmbarked{unit, transport, side});
}

ValidationResult validate_details(const GameState& state, Side, const action::DeclineEmbark& a) {
    const UnitId unit = std::get<decision::Embark>(state.pending->kind).unit;
    if (a.unit != unit) {
        return ValidationResult::failure("18.02: " + unit_label(unit) + " may embark now, not " + unit_label(a.unit));
    }
    if (state.flow.embark_rule_in > 0) {
        return ValidationResult::failure("D-189: " + unit_label(unit) + " embarks within a TRANSPORT by its rule");
    }
    return ValidationResult::success();
}

void apply_details(GameState& state, Side, const action::DeclineEmbark&, DiceSource&, Events&) {
    state.flow.embark.reset();
    state.flow.embark_rule_in = 0;
    state.flow.embark_rule.reset();  // M204 (D-234, EM1)
    state.flow.embark_clears_charge.reset();
}

// ---- 18.04 Disembark move ----

ValidationResult validate_details(const GameState& state, Side side, const action::StartDisembark& a) {
    const EmbarkedUnit* e = find_embarked(state, a.unit);
    if (e == nullptr) {
        return ValidationResult::failure("18.04: " + unit_label(a.unit) + " is not embarked within a TRANSPORT");
    }
    if (e->unit.side != side) return ValidationResult::failure("09.02: " + unit_label(a.unit) + " is not a friendly unit");
    if (auto p = disembark_mode_problem(state, a.unit, a.mode)) return ValidationResult::failure(std::move(*p));
    return ValidationResult::success();
}

void apply_details(GameState& state, Side, const action::StartDisembark& a, DiceSource&, Events& events) {
    EmbarkedUnit& e = *find_embarked_mut(state, a.unit);
    e.unit.phase_flags.selected_to_move = true;  // 09.02: selected to move (its move type: a disembark move)
    DisembarkInProgress d;
    d.unit = a.unit;
    d.transport = e.transport;
    d.mode = a.mode;
    // D-005: Combat's hazard rolls stand for the phase (a cancelled set-up tried again rolls none).
    d.hazards_made = a.mode == DisembarkMode::Combat && e.unit.phase_flags.disembark_hazards_made;
    state.flow.disembark = d;
    events.push_back(event::DisembarkStarted{a.unit, e.transport, a.mode});
    // M174b (D-189, TP1): "when a friendly unit embarked within a TRANSPORT is selected to move" (Aggressive
    // Disembarkation): its disembark move is selected (09.02), before its set-up.
    if (trigger_in_play(state, RecordTrigger::SelectedToMove) && embarked_targets_in_play(state)) {
        Trigger t;
        t.kind = RecordTrigger::SelectedToMove;
        t.unit = a.unit;
        state.flow.disembark->selection_rules = fire_trigger(state, t, events);
    }
}

ValidationResult validate_details(const GameState& state, Side, const action::CancelDisembark& a) {
    const UnitId unit = std::get<decision::DisembarkSetUp>(state.pending->kind).unit;
    if (a.unit != unit) {
        return ValidationResult::failure("18.04: " + unit_label(unit) + " is disembarking, not " + unit_label(a.unit));
    }
    // M168b (D-175): an arrival disembark is not cancelled while the engine can set the unit up (own decision: with
    // no legal set-up the unit stays embarked).
    if (const DisembarkInProgress* d = current_disembark(state); d != nullptr && d->arrival && propose_current_disembark(state).has_value()) {
        return ValidationResult::failure("D-175: " + unit_label(unit) + " must disembark as its TRANSPORT arrives, and "
                                         "can be set up");
    }
    return ValidationResult::success();
}

void apply_details(GameState& state, Side, const action::CancelDisembark& a, DiceSource&, Events& events) {
    const DisembarkInProgress d = current_mut(state);
    const bool no_set_up = !d.arrival && records_in_play(state) && !propose_current_disembark(state).has_value();
    end_current(state);
    // App 03.02 / 03.02.01: returned to its TRANSPORT; it has not been selected to move (an arrival disembark's unit was
    // never selected: D-175).
    if (!d.arrival) {
        EmbarkedUnit& e = *find_embarked_mut(state, a.unit);
        e.unit.phase_flags.selected_to_move = false;
        // M212 (D-242): one that must disembark (Aerial Seeding) and has no legal set-up stays embarked, as D-175 has it
        // for an arrival disembark: selected still, or the Move Units step would wait for it for ever.
        if (no_set_up && must_disembark(state, e)) e.unit.phase_flags.selected_to_move = true;
    }
    events.push_back(event::DisembarkCancelled{a.unit, d.transport});
}

// ---- the disembark in progress (18.04, 18.05) ----

std::optional<PendingDecision> disembark_decision(const GameState& state) {
    const DisembarkInProgress* d = current_disembark(state);
    if (d == nullptr) return std::nullopt;
    if (!both_sides_in_the_game(state)) return std::nullopt;  // D-007: the game ends (disembark_progress)
    const EmbarkedUnit* e = find_embarked(state, d->unit);
    if (e == nullptr || e->unit.models.empty()) return std::nullopt;  // destroyed by its hazard rolls
    const Side side = e->unit.side;
    const bool hazards = d->mode == DisembarkMode::Combat || d->mode == DisembarkMode::Emergency;
    if (hazards && !d->hazards_made) return PendingDecision{side, decision::RollDice{RollKind::Hazard, d->unit}};
    if (d->pending_mortal_wounds > 0) return PendingDecision{side, decision::OrderCasualties{d->unit}};  // 06.02, D-051
    if (d->mode == DisembarkMode::Emergency) return PendingDecision{side, decision::EmergencyDisembark{d->unit}};
    return PendingDecision{side, decision::DisembarkSetUp{d->unit}};
}

void disembark_progress(GameState& state, Events&) {
    if (!both_sides_in_the_game(state)) {
        // D-007: a side has nothing left in the game; the emergency disembarks owed lapse with it.
        state.flow.disembark.reset();
        state.flow.emergency_disembarks.clear();
        return;
    }
    // The unit was destroyed by its hazard rolls (UnitDestroyed was reported then): it goes into `units` with no models.
    const DisembarkInProgress d = current_mut(state);
    end_current(state);
    if (find_embarked(state, d.unit) != nullptr) take_out(state, d.unit);
}

void make_disembark_hazard_rolls(GameState& state, DiceSource& dice, Events& events) {
    DisembarkInProgress& d = current_mut(state);
    Unit& u = find_embarked_mut(state, d.unit)->unit;
    const std::vector<int> faces = roll_d6s(dice, static_cast<int>(u.models.size()));
    d.hazards_made = true;
    d.selection_rules = false;  // D-189: resolved before these rolls; the rules their results trigger follow the set-up
    if (d.mode == DisembarkMode::Combat) u.phase_flags.disembark_hazards_made = true;  // D-005: for the phase
    events.push_back(event::HazardRollsMade{u.id, judge_hazard_rolls(u, faces)});
    after_roll(state, RollKind::Hazard, u.id, 0, faces, {}, events);  // D-096: then 15.02's window, if any
}

void apply_disembark_hazard_roll(GameState& state, const std::vector<int>& faces) {
    DisembarkInProgress& d = current_mut(state);
    const Unit& u = find_embarked_mut(state, d.unit)->unit;
    d.pending_mortal_wounds = judge_hazard_rolls(u, faces).mortal_wounds;  // 06.03
}

int disembark_mortal_wounds_owed(const GameState& state, UnitId unit) {
    const DisembarkInProgress* d = current_disembark(state);
    return d != nullptr && d->unit == unit ? d->pending_mortal_wounds : 0;
}

void resolve_disembark_casualties(GameState& state, const std::vector<ModelId>& priority, Events& events) {
    DisembarkInProgress& d = current_mut(state);
    const int count = d.pending_mortal_wounds;
    d.pending_mortal_wounds = 0;
    // 06.02 on the embarked unit (not on the battlefield: a model destroyed there has no deadly demise to measure).
    inflict_mortal_wounds_by_priority(state, find_embarked_mut(state, d.unit)->unit, count, priority, events);
}

std::vector<GameAction> legal_for(const GameState& state, const decision::DisembarkSetUp& d) {
    std::vector<GameAction> out;
    std::optional<action::DeployUnit> proposal = propose_current_disembark(state);
    const bool arrival = current_disembark(state) != nullptr && current_disembark(state)->arrival;  // D-175
    if (proposal) out.push_back(std::move(*proposal));                            // the engine's proposal
    out.push_back(action::DeployUnit{d.unit, {}});                                // D-004: the template
    if (!arrival || out.size() == 1) out.push_back(action::CancelDisembark{d.unit});
    return out;
}

std::vector<GameAction> legal_for(const GameState& state, const decision::EmergencyDisembark& d) {
    std::vector<GameAction> out;
    const std::optional<EmergencyPlan> plan = emergency_disembark_plan(state);
    if (plan && !plan->proposal.models.empty()) {
        out.push_back(plan->proposal);
        out.push_back(action::DeployUnit{d.unit, {}});  // D-004: the template
    } else {
        out.push_back(action::CannotSetUp{d.unit});  // 18.05: no model can be set up, so each is destroyed
    }
    return out;
}

ValidationResult validate_disembark_set_up(const GameState& state, Side side, const action::DeployUnit& a) {
    const DisembarkInProgress* d = current_disembark(state);
    if (d == nullptr || d->unit != a.unit) {
        return ValidationResult::failure("18.04: " + unit_label(a.unit) + " is not the unit disembarking now");
    }
    return from_problems(set_up_problems(state, side, a));
}

void apply_disembark_set_up(GameState& state, Side side, const action::DeployUnit& a, Events& events) {
    const DisembarkInProgress d = current_mut(state);
    // 18.05: each model that can't be set up is destroyed (no deadly demise: it is not on the battlefield).
    std::vector<ModelId> destroyed;
    {
        EmbarkedUnit& e = *find_embarked_mut(state, d.unit);
        destroyed = left_out(e.unit, a);
        const Unit before = e.unit;
        for (const ModelId id : destroyed) {
            std::erase_if(e.unit.models, [id](const Model& m) { return m.id == id; });
            model_destroyed(state, before, id, events);
        }
    }
    end_current(state);
    Unit& unit = take_out(state, d.unit);
    place(unit, a);
    unit.turn_flags.set_up_this_turn = true;  // 18.02's "set up on the battlefield this turn", 24.16 [HEAVY]
    if (any_record(state, &RuleRecord::reads_set_up_phase)) unit.phase_flags.set_up = true;  // M207 (D-237)
    unit.turn_flags.disembarked = true;       // FAQ Q18
    // M203 (D-233, CN4): "disembarked from this TRANSPORT this turn", recorded only for a record that reads it.
    if (any_record(state, &RuleRecord::reads_disembarked_from)) unit.turn_flags.disembarked_from = d.transport;
    mark_moved(state, unit);                  // M113 (D-115): 21.02 "has not moved this phase"
    const bool shocked = d.mode == DisembarkMode::Combat || d.mode == DisembarkMode::Emergency;
    // Not eligible to declare a charge. M174b (D-189, TP1): app 18.06 Assault Disembark has no such After Moving.
    if (d.mode != DisembarkMode::Tactical && d.mode != DisembarkMode::Assault) unit.turn_flags.cannot_charge = true;
    // M163 (D-169): Raid Leader: a Rapid Disembark from a TRANSPORT that made a Normal move this turn (not its ingress
    // move: set up this turn) leaves the unit eligible to declare a charge. M164 (D-170): Assault Ramp: the transport's
    // own record does so for each unit disembarking from it.
    if (d.mode == DisembarkMode::Rapid && records_in_play(state)) {
        const Unit* transport = state.find_unit(d.transport);
        if (transport != nullptr && !transport->turn_flags.set_up_this_turn &&
            (record_charges_after_rapid_disembark(state, unit, unit) ||
             record_charges_after_rapid_disembark(state, *transport, unit))) {
            unit.turn_flags.cannot_charge = false;
        }
    }
    if (d.mode == DisembarkMode::Rapid && records_in_play(state)) {
        // M204 (D-234, EM1): disembarked after its TRANSPORT Advanced (Vanguard Honours): it "counts as having made a
        // Normal move that phase" and "cannot declare a charge that turn" (Raid Leader's waiver not read for it).
        const Unit* transport = state.find_unit(d.transport);
        if (transport != nullptr && transport->turn_flags.advanced && record_disembarks_after_advance(state, unit)) {
            unit.phase_flags.made_normal_move = true;
            unit.turn_flags.made_normal_move = true;
            unit.turn_flags.cannot_charge = true;
        }
    }
    if (shocked) {
        unit.battle_shocked = true;  // 18.04 Combat / 18.05 After Moving (01.07)
        orders_after_battle_shock(state, unit, events);  // M202 (D-232, OR1)
    }
    const UnitId id = unit.id;
    const bool empty = unit.models.empty();
    // M174b (D-189, TP1): a rule's disembark move ("Make a disembark move": Burning Vengeance) is the set-up alone.
    const bool moves = d.mode == DisembarkMode::Tactical && !d.by_rule && can_move_models(unit);
    events.push_back(event::UnitDisembarked{id, d.transport, d.mode, side, std::move(destroyed), shocked});
    if (empty) unit_destroyed(state, id, std::nullopt, false, events);  // D-121: 18.05, by no unit
    if (!empty) card_rules_move_ended(state, id, events);  // M122 (D-124): the disembark move ends
    if (!empty) note_move_ended(state, id, std::nullopt);  // M150 (D-152): ends_move
    if (!empty) any_move_ended(state, id, events);          // M168b (D-175)
    // M159 (D-165, T5): "each time a unit disembarks" (set up on the battlefield, 18.04).
    if (!empty && trigger_in_play(state, RecordTrigger::SetUp)) {
        Trigger t;
        t.kind = RecordTrigger::SetUp;
        t.unit = id;
        t.how = RecordSetUp::Disembark;
        (void)fire_trigger(state, t, events);
    }
    // 18.04 Tactical After Moving: "Select your unit to make a normal or advance move" (D-113: none for M '-').
    if (moves) state.flow.disembarked_move = id;
}

ValidationResult validate_emergency_cannot(const GameState& state, Side, const action::CannotSetUp& a) {
    const DisembarkInProgress* d = current_disembark(state);
    if (d == nullptr || d->mode != DisembarkMode::Emergency || d->unit != a.unit) {
        return ValidationResult::failure("18.05: " + unit_label(a.unit) + " is not making an emergency disembark move");
    }
    const std::optional<EmergencyPlan> plan = emergency_disembark_plan(state);
    if (plan && !plan->proposal.models.empty()) {
        return ValidationResult::failure("18.05: the engine can set up " + std::to_string(plan->proposal.models.size()) +
                                         " of " + unit_label(a.unit) + "'s models, so they are not all destroyed");
    }
    return ValidationResult::success();
}

void apply_emergency_cannot(GameState& state, Side side, const action::CannotSetUp& a, Events& events) {
    apply_disembark_set_up(state, side, action::DeployUnit{a.unit, {}}, events);  // every model left out: destroyed
}

// ---- 18.05: the emergency disembarks owed when a TRANSPORT model is destroyed ----

void queue_emergency_disembarks(GameState& state, const Unit& before, const Model& transport_model, Events& events) {
    if (!before.transport) return;
    for (const Unit* u : embarked_units(state, before.id)) {
        DisembarkInProgress d;
        d.unit = u->id;
        d.transport = before.id;
        d.mode = DisembarkMode::Emergency;
        d.transport_model = transport_model;
        state.flow.emergency_disembarks.push_back(std::move(d));
        events.push_back(event::DisembarkStarted{u->id, before.id, DisembarkMode::Emergency});
    }
}

// ---- M168b (D-175): Aerial Seeding's disembarks owed as its TRANSPORT arrives outside the Move Units step ----

void queue_arrival_disembarks(GameState& state, const Unit& transport, Events& events) {
    if (!records_in_play(state) || !record_arrival_disembark(state, transport)) return;
    // In its player's Move Units step the embarked units wait there, and can't stay embarked (must_disembark).
    if (state.flow.stage == Stage::MoveUnits && turn_side(state) == transport.side) return;
    // 18.04: its TRANSPORT made an ingress move. M174b (D-189, TP1): "must make a disembark/assault disembark move"
    // (Drop Pod Assault): an Assault Disembark (app 18.06: no After Moving restriction).
    const DisembarkMode mode =
        record_arrival_disembark(state, transport)->assault ? DisembarkMode::Assault : DisembarkMode::Rapid;
    for (const Unit* u : embarked_units(state, transport.id)) {
        DisembarkInProgress d;
        d.unit = u->id;
        d.transport = transport.id;
        d.mode = mode;
        d.arrival = true;
        state.flow.emergency_disembarks.push_back(std::move(d));
        events.push_back(event::DisembarkStarted{u->id, transport.id, mode});
    }
}

// ---- 20.03 with 18: a TRANSPORT destroyed in strategic reserves takes its embarked units with it ----

void destroy_embarked_within(GameState& state, UnitId transport, Events& events) {
    std::vector<UnitId> aboard;
    for (const Unit* u : embarked_units(state, transport)) aboard.push_back(u->id);
    for (const UnitId id : aboard) {
        const Side side = find_embarked(state, id)->unit.side;
        Unit& unit = take_out(state, id);
        unit.models.clear();
        unit.phase_flags = UnitPhaseFlags{};
        events.push_back(event::ReservesDestroyed{id, side});  // 20.03 (app 20.01.02: no "when destroyed" rule)
        unit_destroyed(state, id, std::nullopt, false, events);  // D-121
    }
}

// ---- 24.14 Firing Deck ----

void begin_firing_deck(GameState& state, const action::Shoot& a, Events& events) {
    if (a.type == ShootingType::Snap || state.flow.stage != Stage::Shoot) return;  // "In your Shooting phase"
    Unit* t = state.find_unit(a.unit);
    if (t == nullptr || t->models.empty()) return;
    const std::vector<const Unit*> aboard = embarked_units(state, a.unit);
    if (aboard.empty()) return;  // "if one or more units are embarked within it"
    if (!firing_deck_x(*t)) {
        // D-105: an unreadable instance is reported, not ignored.
        for (const unit_ability::Unknown& u : unreadable_core_abilities(t->abilities)) {
            if (u.ability == "Firing Deck") events.push_back(event::UnreadableAbility{t->id, u.text, "24.14"});
        }
        return;
    }
    event::FiringDeckWeapons e;
    e.transport = a.unit;
    for (const Unit* u : aboard) e.units.push_back(u->id);
    // Step 3: the TRANSPORT has the selected weapons in addition to its other weapons, until its attacks are resolved.
    Model& tm = t->models.front();
    e.first_index = tm.weapons.size();
    for (const FiringDeckWeapon& f : a.firing_deck) {
        const Model* m = nullptr;
        for (const Unit* u : aboard) {
            if (m == nullptr) m = find_model(*u, f.model);
        }
        if (m == nullptr) throw std::logic_error("24.14: model " + std::to_string(f.model.v) + " is not embarked");
        tm.weapons.push_back(m->weapons.at(f.weapon_index));
        e.models.push_back(f.model);
        e.weapons.push_back(m->weapons.at(f.weapon_index).name);
    }
    if (!a.firing_deck.empty()) state.flow.firing_deck = FiringDeckInProgress{a.unit, tm.id, e.first_index};
    // Step 4: until the end of the turn, the units embarked within it are not eligible to shoot.
    for (EmbarkedUnit& x : state.embarked) {
        if (x.transport == a.unit) x.unit.turn_flags.cannot_shoot = true;
    }
    events.push_back(std::move(e));
}

void end_firing_deck(GameState& state) {
    if (!state.flow.firing_deck) return;
    const FiringDeckInProgress f = *state.flow.firing_deck;
    state.flow.firing_deck.reset();
    if (Unit* t = state.find_unit(f.transport)) {
        if (Model* m = find_model(*t, f.model); m != nullptr && m->weapons.size() > f.own_weapons) {
            m->weapons.resize(f.own_weapons);
        }
    }
}

}  // namespace wh40k::core::detail
