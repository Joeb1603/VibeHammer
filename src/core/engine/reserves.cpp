// M110 (D-112): strategic reserves (20). The units in reserves are in GameState::reserves, not on the battlefield (app
// 01.02.04). From battle round 2 (20.03) the Move Units step (09.02; app 09.02.03: the "Reinforcements step") waits for
// each of the active player's units in reserves: an ingress move (20.04; 24.09 Deep Strike), answered by the unit's
// set-up (action::DeployUnit, 03.02), or Remain Stationary (it stays in reserves, app 09.02.01). 15.07 Rapid Ingress
// makes an ingress move at the end of the opponent's Movement phase (the IngressMove decision), and 24.31 Scouts sets a
// unit up from reserves in the Resolve Pre-battle Abilities step. At the end of battle round 3 (20.03) the units still
// in reserves are destroyed. The set-up's rules are core/state/deployment.hpp's set_up_problems, which reads where the
// unit is (core/state/reserves.hpp).

#include <algorithm>
#include <stdexcept>
#include <string>
#include <utility>
#include <variant>

#include "core/engine/engine.hpp"
#include "core/engine/internal.hpp"
#include "core/geometry/pose.hpp"
#include "core/model/keywords.hpp"
#include "core/rules/aircraft.hpp"
#include "core/rules/record_effects.hpp"
#include "core/state/deployment.hpp"
#include "core/state/pre_battle.hpp"
#include "core/state/queries.hpp"
#include "core/state/reserves.hpp"

namespace wh40k::core::detail {

namespace {

ValidationResult from_problems(std::vector<std::string> problems) {
    ValidationResult r;
    r.reasons = std::move(problems);
    return r;
}

// 20.03: from the second battle round onwards; M160 (D-166, R2): or earlier by a record's permission for the unit.
bool arrivals_open(const GameState& state, const Unit& unit) {
    if (unit.turn_flags.cannot_arrive) return false;  // M168b (D-175): a rule's deny_arrival (Psychostatic Disruption)
    if (state.flow.battle_round >= kFirstIngressRound) return true;
    return records_in_play(state) && arrival_rules(state, unit).open;
}

Unit* find_reserve(GameState& state, UnitId id) {
    for (Unit& u : state.reserves) {
        if (u.id == id) return &u;
    }
    return nullptr;
}

// The unit's models where `a` places them (03.02: it is on the battlefield from now on).
void place(Unit& unit, const action::DeployUnit& a) {
    for (const ModelPlacement& p : a.models) {
        Model* m = find_model(unit, p.model);
        m->position = p.position;
        // D-074: a round base has no facing; an oval's is stored modulo 180.
        m->facing_deg = m->base.shape == BaseShape::Round ? 0.0f : footprint_facing_deg(p.facing_deg);
    }
}

// M174 (D-187, TK1): "That token is then removed" (Teleport Homer): the unit's own token, once its Rapid Ingress set-up
// within the token's range is made.
void remove_ingress_token(GameState& state, Side side, UnitId unit, Events& events) {
    const RuleBlockRef ref = *state.flow.ingress_marker;
    state.flow.ingress_marker.reset();
    const std::string& name = record_effect(state, ref).cost_marker;
    const auto it = std::find_if(state.markers.begin(), state.markers.end(), [&](const RuleMarker& m) {
        return m.name == name && m.side == side && m.unit == unit;
    });
    if (it == state.markers.end()) return;
    events.push_back(event::MarkerChanged{record_name(state, ref.record), side, it->name, it->position, true, std::nullopt});
    state.markers.erase(it);
}

// M181b (D-199, F2): "This unit must make an ingress move in your next Movement phase" (Acrobatic Escape): the record that
// says so, while the unit can be set up (the engine's proposal finds a legal set-up); nullopt: it can stay.
std::optional<std::uint32_t> must_arrive(const GameState& state, const Unit& unit) {
    if (!records_in_play(state)) return std::nullopt;
    const std::optional<std::uint32_t> must = arrival_rules(state, unit).must;
    if (!must || !propose_set_up(state, unit.id)) return std::nullopt;
    return must;
}

}  // namespace

Unit& move_onto_battlefield(GameState& state, std::vector<Unit>& from, UnitId id) {
    const auto it = std::find_if(from.begin(), from.end(), [id](const Unit& u) { return u.id == id; });
    Unit unit = std::move(*it);
    from.erase(it);
    const auto at = std::upper_bound(state.units.begin(), state.units.end(), id,
                                     [](UnitId value, const Unit& u) { return value < u.id; });
    return *state.units.insert(at, std::move(unit));
}

bool reserves_to_select(const GameState& state, Side side) {
    // 20.03: in battle round 1 they can make no move but stay (M160, D-166: unless a record opens the unit's arrival).
    return std::any_of(state.reserves.begin(), state.reserves.end(), [&state, side](const Unit& u) {
        return u.side == side && !u.phase_flags.selected_to_move && arrivals_open(state, u);
    });
}

void append_reserves_moves(const GameState& state, Side side, std::vector<GameAction>& out) {
    for (const Unit& u : state.reserves) {
        if (u.side != side || u.phase_flags.selected_to_move || !arrivals_open(state, u)) continue;
        if (!must_arrive(state, u)) {  // M181b (D-199, F2)
            out.push_back(action::StartMove{u.id, MoveType::RemainStationary, std::nullopt});  // app 09.02.01: it stays
        }
        if (auto p = propose_set_up(state, u.id)) out.push_back(std::move(*p));             // 20.04: the proposal
        out.push_back(action::DeployUnit{u.id, {}});                                        // D-004: the template
    }
}

ValidationResult validate_reserves_move(const GameState& state, Side side, const Unit& unit, const action::StartMove& a) {
    const std::string who = unit_label(unit.id);
    if (unit.side != side) return ValidationResult::failure("09.02: " + who + " is not a friendly unit");
    if (!arrivals_open(state, unit)) {
        return ValidationResult::failure("20.03: " + who + " is in strategic reserves, and units arrive from strategic "
                                         "reserves only from the second battle round onwards");
    }
    if (unit.phase_flags.selected_to_move) {
        return ValidationResult::failure("09.02: " + who + " has already been selected to move this phase");
    }
    if (a.move_type != MoveType::RemainStationary || a.fall_back_mode) {
        return ValidationResult::failure("20.04: " + who + " is in strategic reserves: it can make an ingress move (set it "
                                         "up from strategic reserves) or remain stationary, not a " +
                                         std::string(move_type_name(a.move_type)) + " move");
    }
    if (const std::optional<std::uint32_t> must = must_arrive(state, unit)) {
        return ValidationResult::failure("20.04 (D-199): " + who + " must make an ingress move this phase (" +
                                         record_name(state, *must) + ")");
    }
    return ValidationResult::success();
}

void apply_reserves_move(GameState& state, UnitId unit, Events& events) {
    // 09.02: the unit is selected to move; 09.04 / app 09.02.01: it remains stationary, so it stays in reserves.
    find_reserve(state, unit)->phase_flags.selected_to_move = true;
    events.push_back(event::UnitRemainedStationary{unit, true});
}

ValidationResult validate_reserves_set_up(const GameState& state, Side side, const action::DeployUnit& a) {
    const Unit* u = find_in_reserves(state, a.unit);
    const std::string who = unit_label(a.unit);
    const DecisionKind& kind = state.pending->kind;
    if (std::holds_alternative<decision::DeployUnits>(kind)) {
        return ValidationResult::failure("20.01: " + who + " is in strategic reserves: it is not set up during "
                                         "deployment, but arrives later in the battle (20.03)");
    }
    if (const auto* d = std::get_if<decision::IngressMove>(&kind)) {
        // 15.07 EFFECT: the stratagem's unit makes its ingress move.
        if (a.unit != d->unit) {
            return ValidationResult::failure("15.07: Rapid Ingress's unit is " + unit_label(d->unit) + ", not " + who);
        }
    } else if (std::holds_alternative<decision::PreBattleAbilities>(kind)) {
        // 24.31: a Scouts unit in strategic reserves, still to resolve its pre-battle ability.
        if (u == nullptr || !pre_battle_pending(state, a.unit)) {
            return ValidationResult::failure("24.31: " + who + " is not a Scouts unit in strategic reserves with its "
                                             "pre-battle ability still to resolve");
        }
    } else {
        // 09.02 Move Units (answers checks the decision): an ingress move (20.04).
        if (u == nullptr) {
            return ValidationResult::failure("20.04: " + who + " is not in strategic reserves, so it can't make an "
                                             "ingress move (select a move type for it with StartMove)");
        }
        if (u->side != side) return ValidationResult::failure("09.02: " + who + " is not a friendly unit");
        if (!arrivals_open(state, *u)) {
            return ValidationResult::failure("20.03: units can make an ingress move only from the second battle round "
                                             "onwards");
        }
        if (u->phase_flags.selected_to_move) {
            return ValidationResult::failure("09.02: " + who + " has already been selected to move this phase");
        }
    }
    return from_problems(set_up_problems(state, side, a));
}

void apply_reserves_set_up(GameState& state, Side side, const action::DeployUnit& a, Events& events) {
    if (state.flow.stage == Stage::PreBattle) {
        // 24.31: set up wholly within its deployment zone, before the battle (no turn flag); its ability is resolved.
        Unit& unit = move_onto_battlefield(state, state.reserves, a.unit);
        place(unit, a);
        PreBattleStep& step = state.flow.pre_battle.value();
        std::erase(step.units, a.unit);
        step.resolved[side_index(side)] += 1;
        events.push_back(event::ScoutsSetUp{a.unit, side});
        return;
    }
    // 20.04: an ingress move. Whether its spot needed 24.09 is read before the unit leaves its reserves.
    const bool deep_strike = ingress_needs_deep_strike(state, a);
    const bool rapid = state.flow.ingress == a.unit;
    Unit& unit = move_onto_battlefield(state, state.reserves, a.unit);
    place(unit, a);
    unit.turn_flags.set_up_this_turn = true;  // 24.16 [HEAVY]
    if (any_record(state, &RuleRecord::reads_set_up_phase)) unit.phase_flags.set_up = true;  // M207 (D-237)
    // M158 (D-164): "set up using Deep Strike this turn" (recorded only with records in play: a record's only reader).
    if (deep_strike && records_in_play(state)) unit.turn_flags.deep_struck = true;
    mark_moved(state, unit);                  // M113 (D-115): 21.02 "has not moved this phase"
    if (rapid) {
        state.flow.ingress.reset();  // 15.07's effect is resolved
        if (state.flow.ingress_marker) remove_ingress_token(state, side, a.unit, events);  // M174 (D-187, TK1)
        offer_set_up_rules(state, a.unit);  // M207 (D-237)
    } else {
        unit.phase_flags.selected_to_move = true;  // 09.02: it was selected to move (its move type: the ingress move)
    }
    events.push_back(event::UnitArrived{a.unit, side, deep_strike});
    queue_arrival_disembarks(state, *state.find_unit(a.unit), events);  // M168b (D-175): Aerial Seeding
    card_rules_move_ended(state, a.unit, events);  // M122 (D-124): the ingress move ends (own decision: a move)
    note_move_ended(state, a.unit, std::nullopt);  // M150 (D-152): ends_move (09.02: the ingress move is a move)
    any_move_ended(state, a.unit, events);          // M168b (D-175)
    // M159 (D-165, T5): "each time a unit is set up on the battlefield from Reserves (using Deep Strike)".
    if (trigger_in_play(state, RecordTrigger::SetUp)) {
        Trigger t;
        t.kind = RecordTrigger::SetUp;
        t.unit = a.unit;
        t.how = deep_strike ? RecordSetUp::DeepStrike : RecordSetUp::Reserves;
        (void)fire_trigger(state, t, events);
    }
}

std::optional<PendingDecision> ingress_decision(const GameState& state) {
    if (!state.flow.ingress) return std::nullopt;
    const Unit* u = find_in_reserves(state, *state.flow.ingress);
    if (u == nullptr) throw std::logic_error("D-112: Rapid Ingress's unit is not in strategic reserves");
    return PendingDecision{u->side, decision::IngressMove{u->id}};
}

// D-004: the engine's proposal, then the template (D-112: Rapid Ingress is offered only when a proposal exists).
std::vector<GameAction> legal_for(const GameState& state, const decision::IngressMove& d) {
    std::vector<GameAction> out;
    if (auto p = propose_set_up(state, d.unit)) out.push_back(std::move(*p));
    out.push_back(action::DeployUnit{d.unit, {}});
    return out;
}

void destroy_reserves_at_end_of_round(GameState& state, Events& events) {
    const bool third = state.flow.battle_round == kReservesDestroyedRound;
    const bool last = state.flow.battle_round >= state.battle_rounds;  // app 20.01.02: the end of the final turn
    if ((!third && !last) || state.reserves.empty()) return;
    // 20.03: destroyed; app 20.01.02: no rule "when a model is destroyed" is triggered. Its points, starting strength
    // and starting wounds stay as built, so the opponent scores its full points (D-076), as D-081's CannotSetUp.
    // M114 (D-116): 20.03's exceptions at the end of the third battle round: repositioned units (20.02; an AIRCRAFT unit
    // placed back in reserves, 23.02), and the units embarked within one (they stay with it). App 20.01.02 at the end
    // of the final turn lists none.
    for (std::size_t i = 0; i < state.reserves.size();) {
        if (!last && state.reserves[i].repositioned) {
            ++i;
            continue;
        }
        const UnitId id = state.reserves[i].id;
        const Side side = state.reserves[i].side;
        Unit& unit = move_onto_battlefield(state, state.reserves, id);
        unit.models.clear();
        unit.phase_flags = UnitPhaseFlags{};
        events.push_back(event::ReservesDestroyed{id, side, !third});  // D-116: app 20.01.02 when not 20.03's
        unit_destroyed(state, id, std::nullopt, false, events);  // D-121: not on the battlefield, by no unit
        // M111 (D-113): a TRANSPORT's embarked units are strategic reserves units too (20.01), and have made no ingress
        // move: destroyed with it.
        destroy_embarked_within(state, id, events);
    }
}

void place_aircraft_in_reserves(GameState& state, Events& events) {
    // M114 (D-116): 23.02: "At the end of your opponent's turn, all AIRCRAFT units in your army that are on the
    // battlefield must be placed in strategic reserves": the units of the player whose turn it is not. Own decision: not
    // at the end of the final turn (the battle ends with them on the battlefield; app 20.01.02 would destroy them).
    const Side turn = turn_side(state);
    const bool final_turn = state.flow.battle_round >= state.battle_rounds && turn != state.first_turn;
    if (final_turn) return;
    std::vector<UnitId> aircraft;
    for (const Unit& u : state.units) {
        if (u.side != turn && !u.models.empty() && is_aircraft(u)) aircraft.push_back(u.id);
    }
    for (const UnitId id : aircraft) {
        const Side side = place_into_reserves(state, id, true);
        events.push_back(event::AircraftPlacedInReserves{id, side});
    }
}

Side place_into_reserves(GameState& state, UnitId id, bool end_turn_flags) {
    const auto it = std::find_if(state.units.begin(), state.units.end(), [id](const Unit& u) { return u.id == id; });
    record_left_battlefield(state, *it, LeftHow::Removed);  // M119 (D-121): "a rule removes that unit"
    Unit unit = std::move(*it);
    state.units.erase(it);
    // 20.02: a repositioned unit. Its models stay as they are (wounds, battle-shock: 20.02's example); its phase flags
    // end (and, for 23.02's AIRCRAFT, its turn flags: M114's); its embarked units stay embarked within it (D-113).
    // M160 (D-166, R1): a rule's removal keeps its turn flags (20.02: "a repositioned unit that is set up in the same
    // turn in which it made an advance, fall-back or disembark move has still made" it).
    unit.repositioned = true;
    if (end_turn_flags) unit.turn_flags = UnitTurnFlags{};
    unit.phase_flags = UnitPhaseFlags{};
    const Side side = unit.side;
    const auto at = std::upper_bound(state.reserves.begin(), state.reserves.end(), id,
                                     [](UnitId value, const Unit& u) { return value < u.id; });
    state.reserves.insert(at, std::move(unit));
    return side;
}

void remove_into_reserves(GameState& state, UnitId id, const std::string& rule, Events& events) {
    Unit* u = state.find_unit(id);
    if (u == nullptr || is_destroyed(*u)) return;  // own decision: a unit no longer on the battlefield stays where it is
    // 16.01: leaving the battlefield ends the action it performs (as embarking does, D-110).
    end_action(state, *u,
               "16.01: " + unit_label(id) + " left the battlefield (placed into strategic reserves by " + rule + ")", events);
    const Side side = place_into_reserves(state, id, false);
    events.push_back(event::UnitPlacedInReserves{id, side, rule});
}

}  // namespace wh40k::core::detail
