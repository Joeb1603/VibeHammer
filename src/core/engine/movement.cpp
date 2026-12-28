// 09 Movement phase moves (09.04-09.07) and 03.01 Moving Units, as an engine sub-machine:
// StartMove -> [hazard casualties] -> ProposeModelMove* -> CommitUnitMove | ResetUnitMove.

#include "core/engine/movement.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <stdexcept>
#include <string>
#include <variant>

#include "core/dice/dice.hpp"
#include "core/engine/engine.hpp"
#include "core/engine/internal.hpp"
#include "core/engine/move_not_made.hpp"
#include "core/state/transports.hpp"
#include "core/geometry/closest.hpp"
#include "core/geometry/distance.hpp"
#include "core/geometry/engagement.hpp"
#include "core/geometry/oval.hpp"
#include "core/geometry/path.hpp"
#include "core/geometry/units.hpp"
#include "core/model/keywords.hpp"
#include "core/rules/aircraft.hpp"
#include "core/rules/charge.hpp"
#include "core/rules/core_abilities.hpp"
#include "core/rules/fight.hpp"
#include "core/rules/record_effects.hpp"
#include "core/rules/shooting.hpp"
#include "core/rules/flying.hpp"
#include "core/rules/leadership.hpp"
#include "core/rules/modifier_pipeline.hpp"
#include "core/rules/mortal_wounds.hpp"
#include "core/rules/random_characteristics.hpp"
#include "core/rules/super_heavy_walker.hpp"
#include "core/rules/surging.hpp"
#include "core/rules/terrain.hpp"
#include "core/state/objectives.hpp"
#include "core/state/pre_battle.hpp"
#include "core/state/queries.hpp"
#include "core/rules/characteristics.hpp"

namespace wh40k::core {

namespace detail {

namespace {

const MoveInProgress& move_of(const GameState& state) {
    if (!state.flow.move) {
        throw std::logic_error("movement: no move in progress");
    }
    return *state.flow.move;
}

MoveInProgress& move_of(GameState& state) {
    if (!state.flow.move) {
        throw std::logic_error("movement: no move in progress");
    }
    return *state.flow.move;
}

std::string model_label(ModelId id) { return "model " + std::to_string(id.v); }

bool can_move(const Unit& u) {
    // 02.02: a model with M '-' can be set up but cannot otherwise be moved.
    return std::all_of(u.models.begin(), u.models.end(),
                       [&u](const Model& m) { return move_mm(u, m).has_value(); });
}

std::vector<ModelId> ids_of(const Unit& u) {
    std::vector<ModelId> out;
    for (const Model& m : u.models) out.push_back(m.id);
    return out;
}

// Clears the move, and the activation unless a charge (11.02) or a fight (12.06 overrun pile-in) is
// still being resolved.
void finish_move(GameState& state) {
    state.flow.move.reset();
    if (!state.flow.charge && !state.flow.fight) {
        state.flow.activation.reset();
    }
}

bool is_movement_phase_move(MoveType t) {
    return t == MoveType::Normal || t == MoveType::Advance || t == MoveType::FallBack;
}

// M160 (D-166, M1): a record's "do not make an Advance roll; instead add N\"" holds for the unit.
bool advance_instead(const GameState& state, const Unit& u) {
    return records_in_play(state) && record_advance_instead(state, u).has_value();
}

// M160 (D-166, M6): an engaged enemy unit's record makes the unit's Desperate Escape tests forced (app 09.07.01).
bool desperate_escape_forced(const GameState& state, const Unit& u) {
    return records_in_play(state) && record_enemy_fall_back(state, u).record.has_value();
}

// The terrain feature whose footprint is `shape` (PathFeatures name the battlefield's features by their shapes).
const TerrainFeature* feature_with_shape(const GameState& state, const TerrainShape* shape) {
    for (const TerrainArea& area : state.terrain) {
        for (const TerrainFeature& f : area.features) {
            if (&f.shape == shape) return &f;
        }
    }
    return nullptr;
}

// M160 (D-166, M2): once a move ends, the D6 a record's "move_through" owes when a moved model passed a terrain feature
// taller than its N" ("roll one D6: on a 1, that unit is Battle-shocked"): 24.35's RollDice{Mobile}, naming the record.
// Own decision: one roll, 24.35's, when both are owed.
void note_taller_terrain(GameState& state, const MoveInProgress& mv, const Unit& u) {
    if (state.terrain.empty() || state.flow.mobile_roll || !records_in_play(state)) return;
    const Rect field{0.0f, 0.0f, state.battlefield.width_mm, state.battlefield.depth_mm};
    for (const ModelPath& p : mv.paths) {
        const Model* m = find_model(u, p.model);
        if (m == nullptr) continue;
        const RecordMovePass pass = record_move_pass(state, u, *m, mv.type);
        if (!pass.taller_roll || !pass.record) continue;
        std::vector<PathFeature> taller;
        for (const TerrainArea& area : state.terrain) {
            for (const TerrainFeature& f : area.features) {
                if (pass.taller(f) && blocks_move(f, u, *m)) taller.push_back(PathFeature{&f.shape, f.name});
            }
        }
        if (taller.empty()) continue;
        std::vector<float> facings = p.facings;
        if (facings.empty() && m->base.shape != BaseShape::Round) facings.assign(p.points.size(), m->facing_deg);
        const PosedPathContext context{field, {}, {}, true, {}, taller, {}};
        for (const PathViolation& v : check_model_path(m->id, m->base, p.points, facings, context)) {
            if (v.kind == PathViolationKind::CrossesTerrain || v.kind == PathViolationKind::TurnCrossesTerrain) {
                state.flow.mobile_roll = u.id;
                state.flow.mobile_rule = *pass.record;
                return;
            }
        }
    }
}

void revert_move(GameState& state, std::vector<std::string> reasons, Events& events) {
    MoveInProgress& mv = move_of(state);
    Unit* u = state.find_unit(mv.unit);
    for (const ModelStart& s : mv.starts) {
        if (Model* m = find_model(*u, s.model)) {
            m->position = s.position;
            m->facing_deg = s.facing_deg;  // D-074: its facing at the start of the move too (03.01 Ending a Move)
        }
    }
    // M150 (D-152): a rule's move (outside the unit's Movement phase) goes back to its MoveModels decision, with the same
    // distance (as D-018's charge move); a Normal move instead of a consolidation goes back to the Consolidate decision
    // (as D-022's).
    // M181 (D-198, F1): a pile-in or consolidation whose random distance was rolled goes back to its MoveModels decision
    // with the same distance (as D-018's charge move), so a reverted move never rolls it again.
    const bool rolled = (mv.type == MoveType::PileIn || mv.type == MoveType::Consolidation) && mv.fight_move_in;
    if ((mv.rule_move() && !mv.instead_of_consolidation) || rolled) {  // M160 (D-166): a rule's Fall Back move too
        mv.paths.clear();
        mv.take_to_the_skies.reset();
        mv.mobile.reset();
        events.push_back(event::UnitMoveReverted{mv.unit, std::move(reasons)});
        return;
    }
    // 03 sidebar: the unit has not been selected to make that move, so it can be selected again. A charge
    // move goes back to selecting charge targets with the same charge roll (D-018).
    // Pile-in and consolidation moves go back to the same decision (D-022).
    if (is_movement_phase_move(mv.type) && !mv.rule_move()) {
        u->phase_flags.selected_to_move = false;
    }
    events.push_back(event::UnitMoveReverted{mv.unit, std::move(reasons)});
    // M113 (D-115): a reverted surge move goes back to its offer (the same roll, D-005).
    if (mv.type == MoveType::Surge) surge_move_reverted(state);
    finish_move(state);
}

// D-074 part 2 (M65): why a proposal's facings can't be used, or nullopt. None (no turn) or one per path vertex, each
// a finite number of degrees; a round base has no facing, so only 0s.
std::optional<std::string> facings_problem(const Model& m, const action::ProposeModelMove& a) {
    if (a.facings.empty()) return std::nullopt;
    if (a.facings.size() != a.path.size()) {
        return "D-074: " + model_label(a.model) + "'s move gives " + std::to_string(a.facings.size()) +
               " facings for " + std::to_string(a.path.size()) + " path points; give one facing per path point, or none";
    }
    for (std::size_t k = 0; k < a.facings.size(); ++k) {
        if (!std::isfinite(a.facings[k])) {
            return "D-074: " + model_label(a.model) + "'s facing at path point " + std::to_string(k + 1) +
                   " is not a finite number of degrees";
        }
    }
    if (m.base.shape == BaseShape::Round &&
        std::any_of(a.facings.begin(), a.facings.end(), [](float f) { return f != 0.0f; })) {
        return "D-074: " + model_label(a.model) + " has a round base, which has no facing; its facings must be 0";
    }
    return std::nullopt;
}

// D-074 part 2: a proposal's path as the kernel checks it and the state keeps it.
// - `points`: the move's start position, then each straight line's end (03.01).
// - `facings`: for an oval, its facing at each point, modulo 180 (footprint_facing_deg): the start facing first, then
//   the proposal's (or the start facing at every point when it gives none). Empty for a round base.
// - `kernel_facings`: the same, unwrapped: each is the one before plus the footprint turn between them (at most 90
//   degrees, footprint_turn_deg), so the kernel's own "shorter way" turn sweeps exactly that turn. Empty for a round
//   base (the kernel ignores a round base's facing).
struct ProposedPath {
    std::vector<Position> points;
    std::vector<float> facings;
    std::vector<float> kernel_facings;
};

ProposedPath proposed_path(const GameState& state, const Model& m, const action::ProposeModelMove& a) {
    ProposedPath p;
    p.points.reserve(a.path.size() + 1);
    p.points.push_back(*move_start_position(state, a.model));
    p.points.insert(p.points.end(), a.path.begin(), a.path.end());
    if (m.base.shape == BaseShape::Round) return p;
    const float start = footprint_facing_deg(move_start_facing_deg(state, a.model).value_or(0.0f));
    p.facings.reserve(p.points.size());
    p.kernel_facings.reserve(p.points.size());
    p.facings.push_back(start);
    p.kernel_facings.push_back(start);
    for (std::size_t k = 0; k < a.path.size(); ++k) {
        const float f = a.facings.empty() ? start : footprint_facing_deg(a.facings[k]);
        const double turn = footprint_turn_deg(p.facings.back(), f);
        p.kernel_facings.push_back(static_cast<float>(static_cast<double>(p.kernel_facings.back()) + turn));
        p.facings.push_back(f);
    }
    return p;
}

// The model's pose at a point of the path (a round base has facing 0).
BasePose pose_at(const Model& m, const ProposedPath& p, std::size_t i) {
    return BasePose{p.points[i], m.base, p.facings.empty() ? 0.0f : p.facings[i]};
}

// M113 (D-115): 21.03: a FLYING unit's normal, advance or fall-back move waits for its TakeToTheSkies answer (a charge
// move takes the charge's).
bool awaits_skies_declaration(const GameState& state, const MoveInProgress& mv) {
    if (mv.take_to_the_skies || mv.type == MoveType::Charge || !skies_move_type(mv.type)) return false;
    const Unit* u = state.find_unit(mv.unit);
    return u != nullptr && can_fly(*u);
}

// M115 (D-117): 24.35: a Super-Heavy Walker unit's normal, advance or fall-back move waits for its GainMobile answer
// (after 21.03's declaration, if it can FLY).
bool awaits_mobile_declaration(const GameState& state, const MoveInProgress& mv) {
    if (mv.mobile || !super_heavy_move_type(mv.type)) return false;
    const Unit* u = state.find_unit(mv.unit);
    return u != nullptr && has_super_heavy_walker(*u);
}

}  // namespace

// ---- StartMove for the moves that move models ----

std::vector<GameAction> legal_moves_for_unit(const GameState& state, const Unit& u) {
    std::vector<GameAction> out{action::StartMove{u.id, MoveType::RemainStationary, std::nullopt}};  // 09.04
    // M114 (D-116): 23.02: an AIRCRAFT unit is only eligible to make an ingress move (it remains stationary here).
    if (!can_move(u) || is_aircraft(u)) {
        return out;
    }
    const bool engaged = is_engaged(state, u);
    const bool records = records_in_play(state);
    // M114 (D-116): 23.02: being engaged solely with AIRCRAFT units does not prevent a normal or advance move.
    if (!engaged || engaged_solely_with_aircraft(state, u)) {
        out.push_back(action::StartMove{u.id, MoveType::Normal, std::nullopt});   // 09.05
        // M160 (D-166, M6): not within an enemy aura that forbids starting an Advance move there.
        if (!records || !record_advance_forbidden(state, u)) {
            out.push_back(action::StartMove{u.id, MoveType::Advance, std::nullopt});  // 09.06
        }
    }
    // M174b (D-189, MV5): "it cannot make a fall-back move" (Black Rage).
    if (engaged && !(records && record_cannot_fall_back(state, u))) {
        // M160 (D-166, M6): an engaged enemy unit's record makes its Desperate Escape tests forced (app 09.07.01).
        if (!u.battle_shocked && (!records || !record_enemy_fall_back(state, u).record)) {
            out.push_back(action::StartMove{u.id, MoveType::FallBack, FallBackMode::OrderedRetreat});  // 09.07
        }
        out.push_back(action::StartMove{u.id, MoveType::FallBack, FallBackMode::DesperateEscape});
        // M168b (D-175): a unit the Fortification rule spares can still declare models that will move over enemy models
        // (each then takes its test): listed with every model, any of them valid (validate_move_type).
        if (records && fortification_spares_tests(state, u)) {
            action::StartMove crossing{u.id, MoveType::FallBack, FallBackMode::DesperateEscape};
            for (const Model& m : u.models) crossing.crossing.push_back(m.id);
            out.push_back(std::move(crossing));
        }
    }
    return out;
}

ValidationResult validate_move_type(const GameState& state, const Unit& u, const action::StartMove& a) {
    if (a.move_type != MoveType::FallBack && a.fall_back_mode) {
        return ValidationResult::failure("09.02: only a Fall-back move selects a fall-back mode");
    }
    if (!a.crossing.empty()) {
        // M168b (D-175): only the models of a unit the Fortification rule spares declare that they will move over enemy
        // models, each a model of the unit, once.
        if (a.fall_back_mode != std::optional<FallBackMode>(FallBackMode::DesperateEscape) || !records_in_play(state) ||
            !fortification_spares_tests(state, u)) {
            return ValidationResult::failure("D-175: only a Desperate Escape whose tests the Fortification rule spares "
                                             "declares the models that will move over enemy models");
        }
        for (std::size_t i = 0; i < a.crossing.size(); ++i) {
            const ModelId id = a.crossing[i];
            if (find_model(u, id) == nullptr) {
                return ValidationResult::failure("D-175: model " + std::to_string(id.v) + " is not a model of " +
                                                 unit_label(u.id));
            }
            if (std::find(a.crossing.begin(), a.crossing.begin() + static_cast<std::ptrdiff_t>(i), id) !=
                a.crossing.begin() + static_cast<std::ptrdiff_t>(i)) {
                return ValidationResult::failure("D-175: model " + std::to_string(id.v) + " is declared twice");
            }
        }
    }
    if (a.move_type == MoveType::RemainStationary) {
        return ValidationResult::success();  // 09.04: eligible if any unit
    }
    if (!can_move(u)) {
        return ValidationResult::failure("02.02: " + unit_label(u.id) + " has a model with M '-' and cannot move");
    }
    // M114 (D-116): 23.02: an AIRCRAFT unit is only eligible to make an ingress move.
    if (a.move_type == MoveType::Normal || a.move_type == MoveType::Advance || a.move_type == MoveType::FallBack) {
        const char* name = a.move_type == MoveType::Normal    ? "normal"
                           : a.move_type == MoveType::Advance ? "advance"
                                                              : "fall-back";
        if (auto p = aircraft_move_problem(u, name)) return ValidationResult::failure(*p);
    }
    const bool engaged = is_engaged(state, u);
    // M114 (D-116): 23.02: being engaged solely with AIRCRAFT units does not prevent a normal or advance move.
    const bool barred = engaged && !engaged_solely_with_aircraft(state, u);
    switch (a.move_type) {
        case MoveType::Normal:
            if (barred) return ValidationResult::failure("09.05: a Normal move needs the unit to be unengaged");
            return ValidationResult::success();
        case MoveType::Advance:
            if (barred) return ValidationResult::failure("09.06: an Advance move needs the unit to be unengaged");
            if (records_in_play(state)) {
                if (const std::optional<std::uint32_t> ri = record_advance_forbidden(state, u)) {
                    return ValidationResult::failure("09.06 (D-166): " + unit_label(u.id) + " is within the range of " +
                                                     record_name(state, *ri) +
                                                     ", so it cannot start an Advance move there");
                }
            }
            return ValidationResult::success();
        case MoveType::FallBack:
            if (!engaged) return ValidationResult::failure("09.07: a Fall-back move needs the unit to be engaged");
            if (records_in_play(state) && record_cannot_fall_back(state, u)) {  // M174b (D-189, MV5)
                return ValidationResult::failure("09.07 (D-189): " + unit_label(u.id) + " cannot make a Fall-back move "
                                                 "(a rule)");
            }
            if (!a.fall_back_mode) return ValidationResult::failure("09.07: select a fall-back mode");
            if (*a.fall_back_mode == FallBackMode::OrderedRetreat && u.battle_shocked) {
                return ValidationResult::failure(
                    "09.07: a battle-shocked unit cannot select Ordered Retreat; it must select Desperate Escape");
            }
            if (*a.fall_back_mode == FallBackMode::OrderedRetreat && records_in_play(state)) {
                if (const std::optional<std::uint32_t> ri = record_enemy_fall_back(state, u).record) {
                    return ValidationResult::failure("app 09.07.01 (D-166): " + record_name(state, *ri) + ": the models of " +
                                                     unit_label(u.id) + " must take Desperate Escape tests; it must "
                                                     "select Desperate Escape");
                }
            }
            return ValidationResult::success();
        case MoveType::Charge:
            return ValidationResult::failure("09.02: a Charge move is made in the Charge phase (11.02, 11.04)");
        case MoveType::PileIn:
        case MoveType::Consolidation:
            return ValidationResult::failure("09.02: pile-in and consolidation moves are made in the Fight phase "
                                             "(12.03, 12.08)");
        case MoveType::Scout:
            return ValidationResult::failure("09.02: a scout move is made in the Resolve Pre-battle Abilities step "
                                             "(24.31, 24.32)");
        case MoveType::Surge:
            return ValidationResult::failure("09.02: a surge move is made when a rule allowing it is triggered (21.01, "
                                             "21.02)");
        case MoveType::RemainStationary:
            break;
    }
    return ValidationResult::success();
}

namespace {

// M176 (D-192, F6): the enemy units a Fall Back move's unit is engaged with as the move begins (03.04, before any
// Desperate Escape test), in unit order; only with a faction stratagem in play whose TARGET reads them
// ("fell_back_from").
std::vector<UnitId> fell_back_from(const GameState& state, const Unit& u) {
    std::vector<UnitId> out;
    if (!records_in_play(state)) return out;
    const ArmyRulesState& ar = *state.army_rules;
    // M179 (D-196, F2): or a rule's ends_move trigger that reads them.
    const bool reads = std::any_of(ar.records.begin(), ar.records.end(), [](const RuleRecord& r) {
        return (r.stratagem && r.stratagem->target.fell_back_from) ||
               std::any_of(r.effects.begin(), r.effects.end(),
                           [](const RecordEffect& e) { return e.trigger && e.trigger->fell_back_from; });
    });
    if (!reads) return out;
    const std::vector<PosedModel> own = posed_models(u);
    for (const Unit& other : state.units) {
        if (other.side == u.side || is_destroyed(other)) continue;
        const std::vector<PosedModel> enemy = posed_models(other);
        if (units_engaged(own, enemy)) out.push_back(other.id);
    }
    return out;
}

}  // namespace

void begin_move(GameState& state, const action::StartMove& a, DiceSource&, Events& events) {
    Unit& u = *state.find_unit(a.unit);
    events.push_back(event::MoveStarted{u.id, a.move_type, a.fall_back_mode});

    MoveInProgress mv;
    mv.unit = u.id;
    mv.type = a.move_type;
    mv.mode = a.fall_back_mode;
    // M168b (D-175): a battle-shocked unit engaged only with Fortifications takes no tests (decided as it is selected),
    // but for the models it declares will move over enemy models.
    if (mv.mode == FallBackMode::DesperateEscape && records_in_play(state)) mv.spared = fortification_spares_tests(state, u);
    if (mv.spared) mv.crossing = a.crossing;

    if (a.move_type == MoveType::Advance && u.phase_flags.advance_roll) {
        // 09.06 Before Moving: D-005: an advance roll already made this phase is reused (no roll is made).
        events.push_back(event::AdvanceRolled{u.id, *u.phase_flags.advance_roll, true});
    }
    // D-095 (M94): a new advance roll (09.06) and a Desperate Escape's hazard rolls (09.07) wait for the unit's player
    // (move_decision; make_advance_roll, make_desperate_escape_hazard_rolls).
    for (const Model& m : u.models) {
        mv.starts.push_back(ModelStart{m.id, m.position, m.facing_deg});
    }
    if (mv.type == MoveType::FallBack) mv.left = fell_back_from(state, u);  // M176 (D-192, F6)
    state.flow.activation = Activation{u.id, ActivationKind::Move};  // 01.03
    state.flow.move = std::move(mv);
    // M159 (D-165, T7): "each time a unit is selected to Advance / Fall Back / make a Normal move": its move type is
    // selected (09.02), before its Advance roll; the rules resolve before the move goes on (01.03.02).
    if (a.move_type != MoveType::RemainStationary && trigger_in_play(state, RecordTrigger::SelectedToMove)) {
        Trigger t;
        t.kind = RecordTrigger::SelectedToMove;
        t.unit = a.unit;
        t.move = a.move_type;
        (void)fire_trigger(state, t, events);
    }
}

// ---- M150 (D-152): a rule's move ----

void begin_rule_move(GameState& state, UnitId unit, int inches, bool instead_of_consolidation, Events& events,
                     std::optional<UnitId> toward) {
    const Unit& u = *state.find_unit(unit);
    events.push_back(event::MoveStarted{u.id, MoveType::Normal, std::nullopt});
    MoveInProgress mv;
    mv.unit = u.id;
    mv.type = MoveType::Normal;
    mv.rule_move_in = inches;  // app 03.01.04: "up to X\"" is its maximum distance
    mv.instead_of_consolidation = instead_of_consolidation;
    mv.toward = toward;  // M160 (D-166, M4)
    for (const Model& m : u.models) mv.starts.push_back(ModelStart{m.id, m.position, m.facing_deg});
    state.flow.activation = Activation{u.id, ActivationKind::Move};  // 01.03
    state.flow.move = std::move(mv);
}

void begin_rule_fall_back(GameState& state, UnitId unit, Events& events) {
    const Unit& u = *state.find_unit(unit);
    // M160 (D-166, M4): a rule's Fall Back move of up to M (09.07): Ordered Retreat, or Desperate Escape where it must
    // (a battle-shocked unit, 09.07; an engaged enemy unit's record, app 09.07.01). Own decision: the rule's move takes
    // Ordered Retreat when it may (the player selects no mode for it).
    const bool forced = u.battle_shocked || record_enemy_fall_back(state, u).record.has_value();
    const FallBackMode mode = forced ? FallBackMode::DesperateEscape : FallBackMode::OrderedRetreat;
    events.push_back(event::MoveStarted{u.id, MoveType::FallBack, mode});
    MoveInProgress mv;
    mv.unit = u.id;
    mv.type = MoveType::FallBack;
    mv.mode = mode;
    mv.rule_fall_back = true;
    if (mode == FallBackMode::DesperateEscape && records_in_play(state)) mv.spared = fortification_spares_tests(state, u);
    for (const Model& m : u.models) mv.starts.push_back(ModelStart{m.id, m.position, m.facing_deg});
    mv.left = fell_back_from(state, u);  // M176 (D-192, F6)
    state.flow.activation = Activation{u.id, ActivationKind::Move};  // 01.03
    state.flow.move = std::move(mv);
}

void remain_stationary_instead(GameState& state, UnitId unit, Events& events) {
    if (!state.flow.move || state.flow.move->unit != unit || state.flow.move->type != MoveType::FallBack) return;
    Unit& u = *state.find_unit(unit);
    // M160 (D-166, M6): "that enemy unit must Remain Stationary instead" (09.04): its Fall Back move is not made (no
    // model was moved, no roll made); it stays selected to move (09.02).
    finish_move(state);
    // M101 (D-103): 10.07; M174 (D-187, CN2): or a record that reads it ("if this model Remains Stationary").
    if (may_shoot_indirect(state, u) || any_record(state, &RuleRecord::reads_remained_stationary) ||
        has_target_marker_rule(state, u)) {  // M210 (D-240)
        u.turn_flags.remained_stationary = true;
    }
    events.push_back(event::UnitRemainedStationary{unit});
}

void note_move_ended(GameState& state, UnitId unit, std::optional<MoveType> type, const MoveInProgress* move) {
    if (!records_in_play(state) || phase_of(state.flow.stage) != Phase::Movement) return;
    if (!trigger_in_play(state, RecordTrigger::EndsMove)) return;
    state.flow.ended_move = EndedMove{unit, type};
    if (move != nullptr) state.flow.ended_move->moved_over = moved_over_units(state, *move);  // M168b (D-175)
    if (move != nullptr && type == MoveType::FallBack) state.flow.ended_move->left = move->left;  // M176 (D-192, F6)
}

// ---- D-095 (M94): the rolls a move waits for ----

// 09.06 Before Moving: the advance roll (D6), added to the unit's Move for this move; it stands for the phase (D-005).
void make_advance_roll(GameState& state, DiceSource& dice, Events& events) {
    const Unit& u = *state.find_unit(move_of(state).unit);
    const int roll = dice.roll_d6();
    events.push_back(event::AdvanceRolled{u.id, roll, false});
    after_roll(state, RollKind::Advance, u.id, 0, {roll}, {}, events);  // D-096: then 15.02's window, if any
}

// 09.07 Before Moving: Desperate Escape: a hazard roll for each model (06.03), made once per phase (D-005); the mortal
// wounds are then allocated by the unit's player (06.02, move_decision).
void make_desperate_escape_hazard_rolls(GameState& state, DiceSource& dice, Events& events) {
    Unit& u = *state.find_unit(move_of(state).unit);
    // M160 (D-166): a model whose tests a record passes rolls none; an engaged enemy's record modifies each.
    const std::vector<int> faces = roll_d6s(dice, desperate_escape_dice(state, u));
    u.phase_flags.desperate_escape_hazards_made = true;
    events.push_back(event::HazardRollsMade{u.id, judge_hazard_rolls(u, faces, desperate_escape_modifier(state, u))});
    after_roll(state, RollKind::Hazard, u.id, 0, faces, {}, events);  // D-096: then 15.02's window, if any
}

// D-096: the advance roll, or the Desperate Escape's hazard rolls, as they stand once their window closes.
void apply_move_roll(GameState& state, RollKind roll, const std::vector<int>& faces) {
    MoveInProgress& mv = move_of(state);
    Unit& u = *state.find_unit(mv.unit);
    if (roll == RollKind::Advance) {
        u.phase_flags.advance_roll = faces.at(0);  // 09.06; stands for the phase (D-005)
    } else if (roll == RollKind::Hazard) {
        mv.pending_mortal_wounds = judge_hazard_rolls(u, faces, desperate_escape_modifier(state, u)).mortal_wounds;  // 06.03
    } else {
        throw std::logic_error("movement: a move makes no " + std::string(roll_kind_name(roll)) + " roll");
    }
}

namespace {

// M181 (D-198, F1): a record's random pile-in or consolidation distance ("up to D3+3\"" instead of 3": DEVOUT PUSH),
// owed before the move (12.03 / 12.08), once (it stands for the move).
std::optional<FightMoveDistance> fight_move_roll_owed(const GameState& state, const MoveInProgress& mv, const Unit& u) {
    if ((mv.type != MoveType::PileIn && mv.type != MoveType::Consolidation) || mv.fight_move_in ||
        !records_in_play(state)) {
        return std::nullopt;
    }
    FightMoveDistance d = record_fight_move_distance(state, u, mv.type);
    if (!d.roll) return std::nullopt;
    return d;
}

// The base distance of a pile-in or consolidation move: 3", a record's set (the largest), or its random set as rolled.
float fight_move_base_in(const MoveInProgress& mv, const FightMoveDistance& d) {
    const float core = mv.type == MoveType::PileIn ? kPileInDistanceInches : kConsolidationDistanceInches;
    float base = std::max(core, static_cast<float>(d.base_in));
    if (mv.fight_move_in) base = std::max(base, static_cast<float>(*mv.fight_move_in));
    return base;
}

}  // namespace

void make_fight_move_roll(GameState& state, DiceSource& dice, Events& events) {
    MoveInProgress& mv = move_of(state);
    const Unit& u = *state.find_unit(mv.unit);
    const FightMoveDistance d = record_fight_move_distance(state, u, mv.type);
    if (!d.roll) throw std::logic_error("D-198: no record sets a random distance for this move");
    const CharacteristicRoll roll = roll_characteristic(dice, *d.roll);  // 01.05
    mv.fight_move_in = std::max(0, roll.value);
    event::RuleDiceRolled rolled{record_name(state, *d.roll_record), u.side, u.id, roll.dice};
    rolled.move_in = *mv.fight_move_in;
    events.push_back(std::move(rolled));
}

void describe_fight_move_roll(const GameState& state, RollDiceInfo& info) {
    if (!state.flow.move) return;
    const Unit* u = state.find_unit(state.flow.move->unit);
    if (u == nullptr) return;
    const FightMoveDistance d = record_fight_move_distance(state, *u, state.flow.move->type);
    if (!d.roll) return;
    info.dice = d.roll->num_dice;
    info.expression = to_string(*d.roll);
    info.rule = record_name(state, *d.roll_record);
}

// ---- the sub-machine ----

std::optional<PendingDecision> move_decision(const GameState& state) {
    const MoveInProgress& mv = move_of(state);
    const Unit& u = *state.find_unit(mv.unit);
    if (is_destroyed(u)) {
        return std::nullopt;  // the move ends (move_progress)
    }
    // M113 (D-115): 21.03 / FAQ Q57: a FLYING unit declares whether it takes to the skies first: before its advance roll
    // and (own decision) before a Desperate Escape's hazard rolls. A charge move's declaration is the charge's.
    if (awaits_skies_declaration(state, mv)) {
        return PendingDecision{u.side, decision::TakeToTheSkies{u.id, mv.type}};
    }
    // M115 (D-117): 24.35: "Before moving that unit" a Super-Heavy Walker unit can gain MOBILE (before its rolls too).
    if (awaits_mobile_declaration(state, mv)) return PendingDecision{u.side, decision::GainMobile{u.id, mv.type}};
    // D-095 (M94): the rolls made Before Moving wait for the unit's player.
    if (mv.type == MoveType::Advance && !u.phase_flags.advance_roll && !advance_instead(state, u)) {
        return PendingDecision{u.side, decision::RollDice{RollKind::Advance, u.id}};  // 09.06
    }
    // M160 (D-166, M6): a record of an engaged enemy unit made its tests forced after its mode was selected: progress
    // switches it to Desperate Escape.
    if (mv.mode == FallBackMode::OrderedRetreat && desperate_escape_forced(state, u)) return std::nullopt;
    if (mv.mode == FallBackMode::DesperateEscape && (!mv.spared || !mv.crossing.empty()) &&
        !u.phase_flags.desperate_escape_hazards_made && desperate_escape_dice(state, u) > 0) {  // M160 (D-166, M2): none when a record passes every model's test
        return PendingDecision{u.side, decision::RollDice{RollKind::Hazard, u.id}};  // 09.07 (06.03)
    }
    if (mv.pending_mortal_wounds > 0) {
        // 06.02 Select Model, answered once (D-013). Every mortal wound selects a model, so the player is
        // always asked, even when the selection is forced (D-051).
        return PendingDecision{u.side, decision::OrderCasualties{u.id}};
    }
    // M181 (D-198, F1): a record's random distance, rolled by the unit's player (D-095) before the move.
    if (fight_move_roll_owed(state, mv, u)) return PendingDecision{u.side, decision::RollDice{RollKind::FightMove, u.id}};
    return PendingDecision{u.side, decision::MoveModels{u.id}};
}

void resolve_move_mortal_wounds(GameState& state, const std::vector<ModelId>& priority, Events& events) {
    MoveInProgress& mv = move_of(state);
    Unit& u = *state.find_unit(mv.unit);
    const int count = mv.pending_mortal_wounds;
    mv.pending_mortal_wounds = 0;
    inflict_mortal_wounds_by_priority(state, u, count, priority, events);
}

void move_progress(GameState& state, DiceSource&, Events& events) {
    const MoveInProgress& mv = move_of(state);
    const Unit& u = *state.find_unit(mv.unit);
    if (is_destroyed(u)) {
        finish_move(state);  // every model was destroyed before it could move
        return;
    }
    if (mv.pending_mortal_wounds > 0) {
        // Not reached since D-051 (move_decision always asks); kept so progress can't stall.
        resolve_move_mortal_wounds(state, ids_of(u), events);
        return;
    }
    if (mv.mode == FallBackMode::OrderedRetreat && desperate_escape_forced(state, u)) {
        // M160 (D-166, M6): app 09.07.01: its models must take Desperate Escape tests: the move is a Desperate Escape.
        const std::uint32_t ri = *record_enemy_fall_back(state, u).record;
        move_of(state).mode = FallBackMode::DesperateEscape;
        events.push_back(event::RuleUsed{record_name(state, ri), opponent(u.side), u.id});
        return;
    }
    throw std::logic_error("move_progress: the move is waiting for a decision");
}

// ---- 03.01 MoveModels ----

std::vector<GameAction> legal_for(const GameState& state, const decision::MoveModels& d) {
    std::vector<GameAction> out;
    for (const Model& m : state.find_unit(d.unit)->models) {
        out.push_back(action::ProposeModelMove{m.id, {}});  // template: the path is open (D-004)
    }
    out.push_back(action::CommitUnitMove{});
    out.push_back(action::ResetUnitMove{});
    return out;
}

ValidationResult validate_details(const GameState& state, Side, const action::ProposeModelMove& a) {
    const MoveInProgress& mv = move_of(state);
    const Unit& u = *state.find_unit(mv.unit);
    const Model* m = find_model(u, a.model);
    if (m == nullptr) {
        return ValidationResult::failure("03.01: " + model_label(a.model) + " is not in the moving unit (" +
                                         unit_label(mv.unit) + ")");
    }
    if (a.path.empty()) {
        return ValidationResult::failure("03.01: the path is empty; give the end point of each straight line");
    }
    if (const auto problem = facings_problem(*m, a)) {
        return ValidationResult::failure(*problem);  // D-074 part 2
    }
    const ProposedPath path = proposed_path(state, *m, a);
    const BasePose start = pose_at(*m, path, 0);
    const BasePose end = pose_at(*m, path, path.points.size() - 1);

    // 02.02: a model with M '-' can be set up but cannot otherwise be moved (any move type, including
    // pile-in, consolidation and charge moves; D-074: nor turned).
    const std::optional<float> max_mm = max_move_distance_mm(state, a.model);
    if (!move_mm(state, u, *m) || !max_mm) {
        return ValidationResult::failure("02.02: " + model_label(a.model) + " has M '-' and cannot be moved");
    }
    ValidationResult r;
    // 03.01 Moving a Model in a Straight Line: total distance <= the move type's maximum distance. Rotating a model
    // does not count towards the distance it has moved (03.01), so this is the centre's straight lines only.
    const float length = path_length(path.points);
    const float max = *max_mm;
    if (more_than(length, max)) {
        r.reasons.push_back(std::string(move_type_rule(mv.type)) + ": " + model_label(a.model) + " would move " +
                            format_inches(length) + " but the maximum distance is " + format_inches(max));
    }
    // 03.01: enemy models and battlefield edges, for every straight line and (D-074) every turn. D-027: the path may
    // pass through friendly models but not end on any model at its current position (including models of this unit
    // already moved); the commit still checks 03.01 Ending a Move for the whole unit.
    // 17.01 (D-073): a MONSTER/VEHICLE model's Normal or Advance move may pass through (and turn through) enemy models
    // that are not MONSTER/VEHICLE models (still not end on them).
    std::vector<PosedModel> enemies;
    std::vector<PosedModel> passable;
    // M113 (D-115): 21.03: a FLYING model taking to the skies moves through every model (still not ending on one) and
    // every terrain feature (still not ending partway through one, D-087).
    const bool flies = flies_through(mv, u, *m);
    // M160 (D-166, M2): what a record's "move_through" lets this model pass in this move (nothing without records).
    const RecordMovePass pass_through =
        records_in_play(state) ? record_move_pass(state, u, *m, mv.type) : RecordMovePass{};
    if (flies) {
        enemies = posed_enemy_models(state, u.side);
    } else {
        // M114 (D-116): 23.02: "Each time a unit makes any type of move, its models can be moved through AIRCRAFT
        // models" (as 17.01's, still not ending on one). M115 (D-117): 24.35: a Super-Heavy Walker unit's normal, advance
        // or fall-back move passes every model but TITANIC ones.
        const bool through_non_monsters = moves_through_non_monster_enemies(mv.type, u, *m);
        const bool walker = walks_super_heavy(mv, u);
        for (const Unit& other : state.units) {
            if (other.side == u.side) continue;
            const bool aircraft = is_aircraft(other);
            for (const Model& o : other.models) {
                // M160 (D-166, M2): a record's "move_through" passes the enemy models of its filter (not ending on one).
                const bool pass = (aircraft && model_is_aircraft(other, o)) ||
                                  (through_non_monsters && !is_monster_or_vehicle(other, o)) ||
                                  (walker && walks_through_model(other, o)) || pass_through.passes_model(other, o);
                (pass ? passable : enemies).push_back(posed_of(o));
            }
        }
    }
    const std::vector<PosedModel> friends = posed_friendly_models(state, u.side);
    // M88 (D-087): 13.06 Dense features the model can't move through, and 03.01 the Light and Dense features it can't
    // end on (empty without terrain).
    PathFeatures features = path_features(state, u, *m);  // D-109: the model's own keywords
    if (flies) features.uncrossable.clear();  // 21.03: through all categories of terrain feature
    if (pass_through.any() && !features.uncrossable.empty()) {
        // M160 (D-166, M2): a record's terrain features (every one, those N" or less in height, or taller ones with the
        // D6 after the move).
        std::erase_if(features.uncrossable, [&](const PathFeature& pf) {
            const TerrainFeature* f = feature_with_shape(state, pf.shape);
            return f != nullptr && pass_through.passes_feature(*f);
        });
    }
    if (walks_super_heavy(mv, u) && !features.uncrossable.empty()) {
        // M115 (D-117): 24.35: through features 4" or less in height, and (MOBILE gained) every Dense feature (13.06).
        std::erase_if(features.uncrossable, [&](const PathFeature& pf) {
            for (const TerrainArea& area : state.terrain) {
                for (const TerrainFeature& f : area.features) {
                    if (&f.shape == pf.shape) return walks_through_feature(mv, f);
                }
            }
            return false;
        });
    }
    const PosedPathContext context{Rect{0.0f, 0.0f, state.battlefield.width_mm, state.battlefield.depth_mm},
                                   friends,
                                   enemies,
                                   flies || mv.escapes_through(a.model),  // 21.03; 09.07 (D-175)
                                   passable,
                                   features.uncrossable,
                                   features.no_end};
    for (const PathViolation& v : check_model_path(a.model, m->base, path.points, path.kernel_facings, context)) {
        r.reasons.push_back(v.reason);
    }
    if (mv.type == MoveType::Charge && !ends_closer_to_a_charge_target(state, start, end, mv.targets)) {
        // 11.04 While Moving (03.01: checked for each model that is moved; D-074: a turn does not count as moving
        // closer).
        r.reasons.push_back("11.04: " + model_label(a.model) + " must end its move closer to one or more charge "
                            "targets");
    }
    if (mv.toward && state.find_unit(*mv.toward) != nullptr &&
        !ends_closer_to_a_charge_target(state, start, end, std::vector<UnitId>{*mv.toward})) {
        // M160 (D-166, M4): "must end that move as close as possible to that enemy unit": its hard part, each model that
        // is moved ends closer to it. TODO(if-possible): "as close as possible".
        r.reasons.push_back("D-166: " + model_label(a.model) + " must end its move closer to " + unit_label(*mv.toward));
    }
    if (mv.type == MoveType::Surge && mv.toward_objective && state.mission &&
        *mv.toward_objective < state.mission->objectives.size()) {
        // M168b (D-175): Synaptic Goading: each model that is moved ends closer to the closest objective marker instead
        // (its hard part, as 21.02's). TODO(if-possible): "as close as possible".
        const ObjectiveArea& area = state.mission->objectives[*mv.toward_objective];
        // Codex review: measured to the marker itself, not its range circle (a model within range can still close in).
        if (!(objective_marker_gap_mm(end, area) < objective_marker_gap_mm(start, area) - EPS_MM)) {
            r.reasons.push_back("D-175: " + model_label(a.model) + " must end its move closer to objective " +
                                std::to_string(*mv.toward_objective + 1));
        }
    } else if (mv.type == MoveType::Surge && !ends_closer_to_a_charge_target(state, start, end, mv.targets)) {
        // M113 (D-115): 21.02 While Moving, its hard part (own decision, as D-022 / D-018): each model that is moved ends
        // closer to the surge target. TODO(if-possible): 21.02 "engaged with the surge target if possible", "as close as
        // possible" otherwise.
        r.reasons.push_back("21.02: " + model_label(a.model) + " must end its move closer to the surge target (" +
                            unit_label(mv.targets.empty() ? UnitId{} : mv.targets.front()) + ")");
    }
    const bool pile_in = mv.type == MoveType::PileIn;
    const bool ongoing = mv.consolidation_mode == ConsolidationMode::Ongoing;
    if (pile_in || mv.type == MoveType::Consolidation) {
        const std::string rule = pile_in ? "12.03" : "12.08";
        // 12.03 / 12.08 Ongoing While Moving: models in base contact with an enemy model cannot be moved (D-074: nor
        // turned; measured at the start pose).
        if ((pile_in || ongoing) && in_base_contact_with_enemy(state, u, start)) {
            r.reasons.push_back(rule + ": " + model_label(a.model) +
                                " is in base contact with an enemy model and cannot be moved");
        }
        if (const ObjectiveArea* area = move_objective(state, mv)) {
            // 12.08 Objective Consolidation While Moving (M90, D-091): each moved model ends within range of the
            // selected objective, or closer to it (D-074: a turn does not count as moving closer).
            // TODO(if-possible): 12.08 "within range ... if possible, or closer to it if not".
            if (!ends_within_or_closer_to_objective(start, end, *area)) {
                r.reasons.push_back("12.08: " + model_label(a.model) + " must end its move within range of " +
                                    area->name + " or closer to it (Objective Consolidation)");
            }
        } else if (!ends_closer_to_closest_target(state, start, end, mv.targets)) {
            // Each model that is moved must end its move closer to the closest target (D-022; D-074: a turn does not
            // count as moving closer).
            r.reasons.push_back(rule + ": " + model_label(a.model) + " must end its move closer to the closest " +
                                (pile_in ? "pile-in target" : "selected enemy unit"));
        }
        // TODO(if-possible): 12.03 / 12.08 While Moving: "and engaged with it if possible".
    }
    // TODO(if-possible): 11.04 While Moving: each model that can end its move within 1" of (and engaged
    // with) a charge target must do so. V1 leaves this to the player (CLAUDE.md "If possible" rules).
    return r;
}

void apply_details(GameState& state, Side, const action::ProposeModelMove& a, DiceSource&, Events& events) {
    MoveInProgress& mv = move_of(state);
    Model* m = find_model(*state.find_unit(mv.unit), a.model);
    ProposedPath path = proposed_path(state, *m, a);
    m->position = path.points.back();
    // D-074 part 2: an oval ends at its last facing (modulo 180). The path's facings are kept only when it turns the
    // model somewhere, so a path without a turn (every round model's) is stored and reported as before.
    std::vector<float> facings;
    if (!path.facings.empty()) {
        m->facing_deg = path.facings.back();
        const float first = path.facings.front();
        if (std::any_of(path.facings.begin(), path.facings.end(), [first](float f) { return f != first; })) {
            facings = path.facings;
        }
    }
    const float length = path_length(path.points);
    auto it = std::find_if(mv.paths.begin(), mv.paths.end(), [&](const ModelPath& p) { return p.model == a.model; });
    if (it == mv.paths.end()) {
        mv.paths.push_back(ModelPath{a.model, path.points, facings});
    } else {
        it->points = path.points;  // proposing again replaces the earlier path
        it->facings = facings;
    }
    events.push_back(event::ModelMoveProposed{mv.unit, a.model, std::move(path.points), length, std::move(facings)});
}

namespace {

// M182b (D-202): the two moves a commit with no model moved ends "not made" (D-168, D-198; move_not_made.hpp).
bool rule_move_unmade(const MoveInProgress& mv) {
    return mv.rule_move() && !mv.instead_of_consolidation && mv.paths.empty();
}
bool fight_move_unmade(const MoveInProgress& mv) {
    return (mv.type == MoveType::PileIn || mv.type == MoveType::Consolidation) && mv.fight_move_in && mv.paths.empty();
}

}  // namespace

ValidationResult validate_details(const GameState&, Side, const action::CommitUnitMove&) {
    return ValidationResult::success();  // always possible; failing end conditions revert the move (03.01)
}

void apply_details(GameState& state, Side, const action::CommitUnitMove&, DiceSource&, Events& events) {
    std::vector<std::string> problems = move_end_problems(state);
    if (!problems.empty()) {
        const MoveInProgress& rule = move_of(state);
        if (rule_move_unmade(rule)) {
            // M162 (D-168, own decision): a rule's move "can" be made: committed with no model moved where staying
            // put would not stand (a Fall Back move of an engaged unit with nowhere to go), it is not made.
            problems.emplace_back(kRuleMoveNotMade);
            events.push_back(event::UnitMoveReverted{rule.unit, std::move(problems)});
            finish_move(state);
            return;
        }
        if (fight_move_unmade(rule)) {
            // M181 (D-198, F1, the review of M181): a rolled pile-in or consolidation goes back to its MoveModels
            // decision with the same distance (revert_move); committed with no model moved where staying put would not
            // stand, it is not made, so the unit is never held at a move it can't make (as D-168's rule move).
            problems.emplace_back(kFightMoveNotMade);
            events.push_back(event::UnitMoveReverted{rule.unit, std::move(problems)});
            const MoveInProgress not_made = rule;
            finish_move(state);
            fight_move_not_made(state, not_made);
            return;
        }
        revert_move(state, std::move(problems), events);  // 03.01: the unit cannot make that move
        return;
    }
    const MoveInProgress mv = move_of(state);
    Unit& u = *state.find_unit(mv.unit);
    if (mv.type == MoveType::Scout) {
        // 24.32 (M106, D-108): the scout move stands and the unit's pre-battle ability is resolved. It is made before
        // the battle, so no turn flag is set (24.16 [HEAVY]'s "this turn" is a battle turn; own decision).
        events.push_back(event::UnitMoveCommitted{u.id, mv.type});
        scout_move_committed(state, u.id);
        finish_move(state);
        return;
    }
    // M113 (D-115): 21.02 "has not moved this phase", recorded only in a game with surge rules.
    if (!state.surge_rules.empty() || record_surges_in_play(state)) u.phase_flags.moved = true;  // M160 (D-166)
    if (mv.type == MoveType::Surge) {
        // 21.02 After Moving: "Your unit cannot move again this phase" (`moved`); the offer is resolved.
        events.push_back(event::UnitMoveCommitted{u.id, mv.type});
        action_after_move(state, u.id, mv.type, events);  // M108 (D-110): 16.01, a move ends the action it performs
        card_rules_move_ended(state, u.id, events);       // M122 (D-124): "each time a friendly unit ends a move"
        surge_move_committed(state);
        finish_move(state);
        any_move_ended(state, u.id, events, MoveType::Surge);  // M168b (D-175)
        return;
    }
    for (const ModelPath& p : mv.paths) {
        if (more_than(path_length(p.points), inches_to_mm(3.0f))) {
            u.turn_flags.moved_over_3in = true;  // 24.16 [HEAVY]
        }
    }
    if (mv.type == MoveType::Advance) u.turn_flags.advanced = true;   // 09.06 After Moving
    if (mv.type == MoveType::FallBack) u.turn_flags.fell_back = true;  // 09.07 After Moving
    // M111 (D-113): 18.04 Rapid Disembark reads "that TRANSPORT made a normal ... move this phase" (recorded only for a
    // unit with a transport capacity, so every other state is as before). M150 (D-152): app 09.05.01's "one Normal move
    // in a phase", recorded for every unit with records in play.
    if (mv.type == MoveType::Normal && (u.transport || records_in_play(state))) u.phase_flags.made_normal_move = true;
    // M174 (D-187, CN2): "In a turn a friendly Gravis unit made a normal move", recorded only for a record that reads it.
    if (mv.type == MoveType::Normal && any_record(state, &RuleRecord::reads_normal_move)) u.turn_flags.made_normal_move = true;
    events.push_back(event::UnitMoveCommitted{u.id, mv.type});
    action_after_move(state, u.id, mv.type, events);  // M108 (D-110): 16.01, a move ends the action it performs
    card_rules_move_ended(state, u.id, events);       // M122 (D-124): "each time a friendly unit ends a move"
    // M168b (D-175): "each time ... ends a move" (Floating Death) and the markers it removes: queued now, resolved once
    // the move is finished (finish_move below, on every path of this function).
    any_move_ended(state, u.id, events, mv.type);
    if (mv.rule_move()) {
        // M150 (D-152): a rule's move: app 07.02.01, it triggers no other phase-locked rule (ends_move); a Normal move
        // instead of a consolidation counts as the unit's consolidation (12.08: it has consolidated this phase).
        if (mv.instead_of_consolidation) rule_move_instead_of_consolidation(state, u.id, events);
        // M160 (D-166, M4): a rule's Desperate Escape: 09.07 After Moving's battle-shock roll.
        if (mv.rule_fall_back && mv.mode == FallBackMode::DesperateEscape && !u.battle_shocked) {
            state.flow.battle_shock_tests.push_back(u.id);
        }
        if (is_movement_phase_move(mv.type) && state.flow.stage == Stage::MoveUnits) offer_embark(state, u.id);
        if (mv.mobile.value_or(false)) state.flow.mobile_roll = u.id;
        note_taller_terrain(state, mv, u);  // M160 (D-166, M2)
        finish_move(state);
        return;
    }
    // M150 (D-152): a move that ended in the Movement phase fires ends_move once its After Moving decisions are made.
    if (is_movement_phase_move(mv.type)) note_move_ended(state, u.id, mv.type, &mv);
    if (mv.type == MoveType::PileIn || mv.type == MoveType::Consolidation) {
        fight_move_committed(state, mv, events);  // 12.02 / 12.06 / 12.07 / 12.08 After Moving
    }
    if (mv.type == MoveType::Charge) {
        // 11.04 After Moving: every model has Fights First (24.13) until the end of the turn.
        u.turn_flags.made_charge_move = true;
        // M203 (D-233, CN4): "was charged this turn": its charge targets, recorded only for a record that reads it.
        if (any_record(state, &RuleRecord::reads_was_charged)) {
            for (const UnitId target : mv.targets) {
                if (Unit* t = state.find_unit(target)) t->turn_flags.was_charged = true;
            }
        }
        // M168b (D-175): unless a rule's charge gives no Charge bonus (Merciless Pursuit: own decision, Fights First
        // and [LANCE]).
        if (state.flow.charge && state.flow.charge->unit == u.id && state.flow.charge->no_bonus) {
            u.turn_flags.no_charge_bonus = true;
        } else {
            u.turn_flags.fights_first = true;
        }
        // M160 (D-166, M2): a record's D6 for a taller feature passed; own decision: rolled once the window just after
        // the charge move (15.06, ends_charge_move rules) is closed.
        note_taller_terrain(state, mv, u);
        finish_move(state);
        resolve_charge(state, true, "", events);  // 11.02 Attempt Charge: the charge is resolved
        // D-099 (M97): just after the unit ends its charge move, 15.06 Crushing Impact's window (in its player's own
        // Charge phase only, so never after a heroic charge).
        // M159 (D-165, T6): with the records' rules "each time this unit ends a Charge move" (a heroic one too).
        if (trigger_in_play(state, RecordTrigger::EndsChargeMove)) {
            Trigger t;
            t.kind = RecordTrigger::EndsChargeMove;
            t.unit = mv.unit;
            fire_or_open_window(state, t, WindowTiming::AfterChargeMove, events);
        } else {
            open_window(state, WindowTiming::AfterChargeMove, mv.unit);
        }
        return;
    }
    if (mv.mode == FallBackMode::DesperateEscape && !u.battle_shocked) {
        // 09.07 After Moving: Desperate Escape battle-shock roll (01.07; one roll, D-015). D-095 (M94): it waits for the
        // unit's player once the move is over (FlowState::battle_shock_tests).
        state.flow.battle_shock_tests.push_back(u.id);
    }
    // M111 (D-113): 18.02: "after making a normal, advance or fall-back move" the unit can embark within a friendly
    // TRANSPORT (the Embark decision, after the move's After Moving).
    if (is_movement_phase_move(mv.type) && state.flow.stage == Stage::MoveUnits) offer_embark(state, u.id);
    // M115 (D-117): 24.35: "when that move ends, roll one D6" (its RollDice comes first, before the Embark decision).
    if (mv.mobile.value_or(false)) state.flow.mobile_roll = u.id;
    note_taller_terrain(state, mv, u);  // M160 (D-166, M2)
    finish_move(state);
}

ValidationResult validate_details(const GameState&, Side, const action::ResetUnitMove&) {
    return ValidationResult::success();
}

// ---- M113 (D-115): 21.03 Taking to the skies ----

std::vector<GameAction> legal_for(const GameState&, const decision::TakeToTheSkies& d) {
    // "can declare": staying on the ground is listed first.
    return {action::TakeToTheSkies{d.unit, false}, action::TakeToTheSkies{d.unit, true}};
}

ValidationResult validate_details(const GameState& state, Side, const action::TakeToTheSkies& a) {
    const auto& d = std::get<decision::TakeToTheSkies>(state.pending->kind);
    if (a.unit != d.unit) {
        return ValidationResult::failure("21.03: " + unit_label(d.unit) + " is the FLYING unit declaring for its " +
                                         std::string(move_type_name(d.move_type)) + " move, not " +
                                         unit_label(a.unit));
    }
    return ValidationResult::success();
}

void apply_details(GameState& state, Side, const action::TakeToTheSkies& a, DiceSource&, Events& events) {
    const Unit& u = *state.find_unit(a.unit);
    MoveType type = MoveType::Charge;
    if (state.flow.move && state.flow.move->unit == a.unit) {
        state.flow.move->take_to_the_skies = a.take;  // 21.03: a normal, advance or fall-back move
        type = state.flow.move->type;
    } else if (state.flow.charge && state.flow.charge->unit == a.unit) {
        state.flow.charge->take_to_the_skies = a.take;  // FAQ Q57: before the charge roll
    } else {
        throw std::logic_error("D-115: no move or charge is waiting for a declaration");
    }
    events.push_back(event::TakeToTheSkiesDeclared{a.unit, type, a.take, a.take && has_hover(u)});
}

// ---- M115 (D-117): 24.35 Super-Heavy Walker: gaining MOBILE ----

std::vector<GameAction> legal_for(const GameState&, const decision::GainMobile& d) {
    // "you can select": not gaining it is listed first.
    return {action::GainMobile{d.unit, false}, action::GainMobile{d.unit, true}};
}

ValidationResult validate_details(const GameState& state, Side, const action::GainMobile& a) {
    const auto& d = std::get<decision::GainMobile>(state.pending->kind);
    if (a.unit != d.unit) {
        return ValidationResult::failure("24.35: " + unit_label(d.unit) + " is the Super-Heavy Walker unit selecting for "
                                         "its " + std::string(move_type_name(d.move_type)) + " move, not " +
                                         unit_label(a.unit));
    }
    return ValidationResult::success();
}

void apply_details(GameState& state, Side, const action::GainMobile& a, DiceSource&, Events& events) {
    if (!state.flow.move || state.flow.move->unit != a.unit) throw std::logic_error("D-117: no move waits for GainMobile");
    state.flow.move->mobile = a.gain;  // 24.35: MOBILE until the move ends
    events.push_back(event::MobileDeclared{a.unit, state.flow.move->type, a.gain});
}

std::optional<PendingDecision> mobile_roll_decision(const GameState& state) {
    if (!state.flow.mobile_roll) return std::nullopt;
    const Unit* u = state.find_unit(*state.flow.mobile_roll);
    if (u == nullptr) throw std::logic_error("D-117: the unit owing 24.35's D6 is not on the battlefield");
    return PendingDecision{u->side, decision::RollDice{RollKind::Mobile, u->id}};
}

void make_mobile_roll(GameState& state, DiceSource& dice, Events& events) {
    if (!state.flow.mobile_roll) throw std::logic_error("D-117: no Super-Heavy Walker roll is owed");
    Unit& u = *state.find_unit(*state.flow.mobile_roll);
    state.flow.mobile_roll.reset();
    // M160 (D-166, M2): or a record's D6 after its move passed a taller terrain feature (the same: on a 1, battle-shocked).
    const std::optional<std::uint32_t> rule = state.flow.mobile_rule;
    state.flow.mobile_rule.reset();
    const int roll = dice.roll_d6();
    const bool shocked = roll == 1;  // 24.35: "on a 1, that unit is battle-shocked"
    events.push_back(event::MobileRolled{u.id, roll, shocked, rule ? record_name(state, *rule) : std::string{}});
    if (shocked && !u.battle_shocked) {
        u.battle_shocked = true;              // 01.07
        action_after_battle_shock(state, u, events);  // M108 (D-110): an action it performs ends
    }
}

void apply_details(GameState& state, Side, const action::ResetUnitMove&, DiceSource&, Events& events) {
    revert_move(state, {}, events);
}

}  // namespace detail

// ---- public queries ----

std::optional<float> max_move_distance_mm(const GameState& state, ModelId model) {
    if (!state.flow.move) return std::nullopt;
    const MoveInProgress& mv = *state.flow.move;
    const Unit* u = state.find_unit(mv.unit);
    const Model* m = u == nullptr ? nullptr : find_model(*u, model);
    if (m == nullptr || !move_mm(state, *u, *m)) return std::nullopt;
    if (mv.type == MoveType::Charge) {
        if (!u->phase_flags.charge_roll) return std::nullopt;
        // 11.04: the charge roll (M150, D-152: with a record's modifier for its charge targets).
        return inches_to_mm(static_cast<float>(detail::charge_roll_for(state, *u, mv.targets)));
    }
    // 24.32: the X" in Scouts X" (M106, D-108); M111 (D-113): a DEDICATED TRANSPORT's, its embarked units' (24.31).
    if (mv.type == MoveType::Scout) return scout_move_distance_mm(state, *u);
    if (mv.type == MoveType::PileIn || mv.type == MoveType::Consolidation) {
        // 12.03 / 12.08; M150 (D-152): a record's additional distance (Overrun's 3"); M160 (D-166, M5): "6\" instead of
        // 3\"", "+N\"".
        const float base = mv.type == MoveType::PileIn ? kPileInDistanceInches : kConsolidationDistanceInches;
        if (!records_in_play(state)) return inches_to_mm(base);
        const FightMoveDistance d = record_fight_move_distance(state, *u, mv.type);
        // M181 (D-198, F1): a random distance not yet rolled isn't known.
        if (d.roll && !mv.fight_move_in) return std::nullopt;
        return inches_to_mm(detail::fight_move_base_in(mv, d) + static_cast<float>(d.add_in + d.engaged_add_in));
    }
    if (mv.type == MoveType::Surge) return surge_move_distance_mm(state, *u);  // M113 (D-115): 21.02, rolled
    // M113 (D-115): 21.03: while a FLYING unit's declaration waits, the maximum distance isn't known.
    if (detail::awaits_skies_declaration(state, mv)) return std::nullopt;
    // 09.05 / 09.07: M (D-147: in play). M150 (D-152): a rule's Normal move "of up to X\"" (app 03.01.04: X is its
    // maximum distance).
    // M175 (D-191, F1): a rule's Normal move of up to M reads M.
    float max = mv.rule_move_in ? inches_to_mm(static_cast<float>(*mv.rule_move_in)) : *move_mm(state, *u, *m);
    if (mv.type == MoveType::Advance) {
        if (const std::optional<RecordAdvanceInstead> instead =
                records_in_play(state) ? record_advance_instead(state, *u) : std::nullopt) {
            // M160 (D-166, M1): "do not make an Advance roll; instead add N\" to the Move characteristic": a modifier of M
            // with the others, in 02.02.01's order (added before a division).
            RecordValueEffects fx = record_characteristic_effects(state, *u, *m, ModifiedValue::Move);
            Modifier add;
            add.op = ModifierOp::Add;
            add.amount = DiceExpr::fixed(instead->inches);
            add.source.record = instead->record;
            fx.modifiers.push_back(add);
            max = apply_distance_modifiers(ModifiedValue::Move, m->characteristics.move_mm.value_or(0.0f), fx.modifiers,
                                           fx.ignore)
                      .value_mm;
        } else {
            if (!u->phase_flags.advance_roll) return std::nullopt;  // D-095: the advance roll waits to be made
            max += inches_to_mm(static_cast<float>(advance_roll_total(state, *u)));  // 09.06: advance roll + M
        }
    }
    // M113 (D-115): 21.03 "Subtract 2" from the maximum distance" (24.17 Hover: nothing), for every model of the unit.
    if (mv.take_to_the_skies.value_or(false)) max = after_taking_to_the_skies_mm(*u, max);
    return max;
}

bool moves_through_non_monster_enemies(MoveType type, const Unit& unit, const Model& model) {
    // 17.01: normal (09.05) and advance (09.06) moves only; not Fall Back, charge, pile-in or consolidation (D-073).
    return (type == MoveType::Normal || type == MoveType::Advance) && is_monster_or_vehicle(unit, model);
}

namespace {

// D-074 part 2: a reach area for the pair (`m` moving at `facing`, other model `o`): today's circle for a round pair,
// a ReachShape with `threshold_mm` otherwise (the same set: a round pair's circle has radius both radii + threshold).
struct ReachArea {
    Base mover;  // the moving model's base
    float facing = 0.0f;
    bool round_mover = true;  // the moving model's base is round
    [[nodiscard]] bool circle_for(const Model& o) const { return round_mover && o.base.shape == BaseShape::Round; }
    [[nodiscard]] ReachShape shape(const Model& o, float threshold_mm, bool engagement) const {
        return ReachShape{mover, facing, pose_of(o), threshold_mm, engagement, o.id};
    }
    // Whether a shape with `threshold_mm` can hold any point: it lies inside the disc of radius circumscribed +
    // circumscribed + threshold round the other model (as a circle is kept only with a positive radius).
    [[nodiscard]] bool may_hold(const Model& o, float threshold_mm) const {
        return circumscribed_radius(mover) + circumscribed_radius(o.base) + threshold_mm > 0.0f;
    }
};

// D-074 part 2: keeps MoveReach::required_any_shapes either empty or one group per required_any group.
void add_required_group(MoveReach& reach, std::vector<ReachCircle> circles, std::vector<ReachShape> shapes,
                        std::vector<ReachTerrain> terrain = {}) {
    const std::size_t before = reach.required_any.size();
    reach.required_any.push_back(std::move(circles));
    if (!shapes.empty() || !reach.required_any_shapes.empty()) {
        reach.required_any_shapes.resize(before);  // the earlier groups had no shape (a no-op once they are in step)
        reach.required_any_shapes.push_back(std::move(shapes));
    }
    if (!terrain.empty() || !reach.required_any_terrain.empty()) {  // M129 (D-131), the same way
        reach.required_any_terrain.resize(before);
        reach.required_any_terrain.push_back(std::move(terrain));
    }
}

// D-074 part 2: the "closer" threshold's start distance to `target`: from the start position at the start facing,
// and (a turn does not count as moving closer) at the facing the reach is for, whichever is smaller.
std::optional<float> closer_before(const BasePose& start, float facing, const Unit& target) {
    std::optional<float> before = model_distance_to_unit(start, target);
    if (before && start.base.shape != BaseShape::Round && footprint_turn_deg(start.facing_deg, facing) != 0.0) {
        const auto turned = model_distance_to_unit(BasePose{start.position, start.base, facing}, target);
        if (turned) before = std::min(*before, *turned);
    }
    return before;
}

}  // namespace

bool reach_terrain_contains(const ReachTerrain& t, const Position& centre) {
    const Position c{centre.x - t.offset.x, centre.y - t.offset.y, 0.0f};
    return shape_signed_distance(BasePose{c, t.mover_base, t.mover_facing_deg}, t.shape) < t.threshold_mm;
}

Position reach_terrain_centre(const ReachTerrain& t) {
    const Position p = shape_inner_point(t.shape);
    return Position{p.x + t.offset.x, p.y + t.offset.y, 0.0f};
}

float reach_terrain_inner_radius_mm(const ReachTerrain& t) {
    const Position p = shape_inner_point(t.shape);
    const double inradius = -point_shape_signed_distance(oval_detail::to_vec(p), t.shape);
    return inscribed_radius(t.mover_base) + static_cast<float>(std::max(0.0, inradius)) + t.threshold_mm;
}

float reach_terrain_outer_radius_mm(const ReachTerrain& t) {
    const Position p = shape_inner_point(t.shape);
    float far = t.shape.is_circle() ? t.shape.diameter_mm * 0.5f : 0.0f;
    for (const Position& v : t.shape.vertices) far = std::max(far, centre_distance(p, v));
    return circumscribed_radius(t.mover_base) + far + t.threshold_mm;
}

bool reach_shape_contains(const ReachShape& shape, const Position& centre) {
    return signed_base_distance(BasePose{centre, shape.mover_base, shape.mover_facing_deg}, shape.obstacle) <
           shape.threshold_mm;
}

float reach_shape_inner_radius_mm(const ReachShape& shape) {
    return inscribed_radius(shape.mover_base) + inscribed_radius(shape.obstacle.base) + shape.threshold_mm;
}

float reach_shape_outer_radius_mm(const ReachShape& shape) {
    return circumscribed_radius(shape.mover_base) + circumscribed_radius(shape.obstacle.base) + shape.threshold_mm;
}

std::optional<MoveReach> move_reach(const GameState& state, ModelId model) {
    const Model* m = find_model(state, model);
    return move_reach(state, model, m == nullptr ? 0.0f : m->facing_deg);
}

std::optional<MoveReach> move_reach(const GameState& state, ModelId model, float facing_deg) {
    if (!state.flow.move) return std::nullopt;
    const MoveInProgress& mv = *state.flow.move;
    const Unit* u = state.find_unit(mv.unit);
    const Model* m = u == nullptr ? nullptr : find_model(*u, model);
    const std::optional<float> max = max_move_distance_mm(state, model);
    const std::optional<Position> start = move_start_position(state, model);
    if (m == nullptr || !max || !start) return std::nullopt;
    const bool round_mover = m->base.shape == BaseShape::Round;
    // D-074: the facing the reach is for (the end of the next straight line); a round base has none.
    const float facing = round_mover ? 0.0f : footprint_facing_deg(facing_deg);
    const BasePose start_pose{*start, m->base, round_mover ? 0.0f : move_start_facing_deg(state, model).value_or(0.0f)};
    const ReachArea area{m->base, facing, round_mover};
    MoveReach reach;
    reach.start = *start;
    reach.max_mm = *max;
    reach.from = m->position;
    float moved = 0.0f;
    for (const ModelPath& p : mv.paths) {
        if (p.model == model) moved = path_length(p.points);
    }
    reach.remaining_mm = std::max(0.0f, *max - moved);
    reach.facing_deg = facing;
    // 03.01: the base can't cross the battlefield's edge: its centre stays its half extents inside (D-074: at
    // `facing`; for a round base its radius, as before).
    const BaseExtents ext = base_extents(m->base, facing);
    reach.centre_bounds = Rect{ext.half_x_mm, ext.half_y_mm, state.battlefield.width_mm - ext.half_x_mm,
                               state.battlefield.depth_mm - ext.half_y_mm};
    // 09.05 / 09.06 / 09.07 After Moving: the unit must be unengaged.
    reach.must_end_unengaged =
        mv.type == MoveType::Normal || mv.type == MoveType::Advance || mv.type == MoveType::FallBack;
    // 09.07 While Moving: a Desperate Escape may move through enemy models. M113 (D-115): 21.03: so may a FLYING model
    // taking to the skies, and through every terrain feature too.
    const bool flies = flies_through(mv, *u, *m);
    const bool through_enemies = flies || mv.escapes_through(m->id);  // 09.07 (D-175)
    // 17.01 (D-073): a MONSTER/VEHICLE model's Normal or Advance move passes non-MONSTER/VEHICLE enemy models.
    const bool through_non_monsters = moves_through_non_monster_enemies(mv.type, *u, *m);
    const bool walker = walks_super_heavy(mv, *u);  // M115 (D-117): 24.35
    // M160 (D-166, M2): a record's "move_through" (nothing without records in play).
    const RecordMovePass pass_through =
        records_in_play(state) ? record_move_pass(state, *u, *m, mv.type) : RecordMovePass{};
    // D-074 / 03.01 Rotating a Model: the next straight line starts after turning at `from` to `facing`, which must
    // clear the battlefield edge and every enemy model the line may not pass through.
    const double turn = round_mover ? 0.0 : footprint_turn_deg(m->facing_deg, facing);
    const BasePose turning{m->position, m->base, m->facing_deg};
    const float turn_to = static_cast<float>(static_cast<double>(m->facing_deg) + turn);
    const Rect battlefield{0.0f, 0.0f, state.battlefield.width_mm, state.battlefield.depth_mm};
    if (turn != 0.0) reach.turn_blocked = rotation_against_edge(battlefield, turning, turn_to).blocked;
    const float r = round_mover ? base_radius(m->base) : 0.0f;  // a round mover's radius (round pairs only)
    for (const Unit& other : state.units) {
        const bool aircraft = other.side != u->side && is_aircraft(other);  // M114 (D-116)
        for (const Model& o : other.models) {
            if (o.id == m->id) continue;
            const bool circle = area.circle_for(o);
            const float touching = circle ? r + base_radius(o.base) : 0.0f;
            if (other.side != u->side && !through_enemies &&
                !(through_non_monsters && !is_monster_or_vehicle(other, o)) &&
                !(aircraft && model_is_aircraft(other, o)) &&  // M114 (D-116): 23.02, through AIRCRAFT models
                !(walker && walks_through_model(other, o)) &&  // M115 (D-117): 24.35
                !(other.side != u->side && pass_through.passes_model(other, o))) {  // M160 (D-166, M2)
                // 03.01: its base cannot be moved through enemy models (check_model_path's limit).
                if (circle) {
                    reach.blocking.push_back(ReachCircle{o.position, touching - EPS_MM, false, o.id});
                } else {
                    reach.blocking_shapes.push_back(area.shape(o, -EPS_MM, false));
                }
                if (turn != 0.0 && !reach.turn_blocked) {
                    reach.turn_blocked = rotation_against_base(turning, turn_to, pose_of(o)).blocked;
                }
            }
            // D-046: 11.04 After Moving: the unit cannot be engaged with enemy units that are not charge
            // targets, so no model may end within their engagement range.
            // M113 (D-115): 21.02 After Moving, the same for a surge move and its surge target.
            const bool non_target = (mv.type == MoveType::Charge || mv.type == MoveType::Surge) &&
                                    other.side != u->side &&
                                    std::find(mv.targets.begin(), mv.targets.end(), other.id) == mv.targets.end();
            if (other.side != u->side && mv.type == MoveType::Scout) {
                // 24.32 After Moving (M106, D-108): more than 8" from every enemy unit, so no model ends within 8" of
                // an enemy model (EPS policy). Not an engagement range (drop_fix keeps those apart).
                if (circle) {
                    reach.forbidden.push_back(ReachCircle{o.position, touching + kScoutKeepAwayMm + EPS_MM, false, o.id});
                } else {
                    reach.forbidden_shapes.push_back(area.shape(o, kScoutKeepAwayMm + EPS_MM, false));
                }
            } else if (other.side != u->side && (reach.must_end_unengaged || non_target)) {
                // 03.04: within 2" is engaged; ending more than 2" away (EPS policy) is unengaged.
                if (circle) {
                    reach.forbidden.push_back(
                        ReachCircle{o.position, touching + kEngagementRangeMm + EPS_MM, true, o.id});
                } else {
                    reach.forbidden_shapes.push_back(area.shape(o, kEngagementRangeMm + EPS_MM, true));
                }
            } else if (circle) {
                reach.forbidden.push_back(ReachCircle{o.position, touching, false, o.id});  // 03.01: not on it
            } else {
                reach.forbidden_shapes.push_back(area.shape(o, 0.0f, false));
            }
        }
    }
    // M88 (D-087): the terrain features. 03.01 / 13.06: no move ends on a Light or Dense feature; 13.06: a Dense
    // feature over 2" tall stops a model that can't move through it (its straight lines and, for an oval, its turn).
    for (std::size_t a = 0; a < state.terrain.size(); ++a) {
        const std::vector<TerrainFeature>& features = state.terrain[a].features;
        for (std::size_t f = 0; f < features.size(); ++f) {
            const TerrainFeature& feature = features[f];
            if (is_solid(feature.category)) {
                reach.forbidden_terrain.push_back(ReachTerrain{m->base, facing, feature.shape, Position{}, 0.0f, a, f});
            }
            if (!flies && blocks_move(feature, *u, *m) &&  // D-109: the model's own keywords; D-115: 21.03
                !(walker && walks_through_feature(mv, feature)) &&  // M115 (D-117): 24.35
                !(pass_through.any() && pass_through.passes_feature(feature))) {  // M160 (D-166, M2)
                reach.blocking_terrain.push_back(
                    ReachTerrain{m->base, facing, feature.shape, Position{}, -EPS_MM, a, f});
                if (turn != 0.0 && !reach.turn_blocked) {
                    reach.turn_blocked = rotation_against_shape(turning, turn_to, feature.shape).blocked;
                }
            }
        }
    }
    // The "closer" areas: inside a circle (round pair) or shape round each model of `target`, `before - EPS` closer.
    const auto add_closer = [&](const Unit& target, float before, std::vector<ReachCircle>& closer,
                                std::vector<ReachShape>& closer_shapes) {
        for (const Model& t : target.models) {
            if (area.circle_for(t)) {
                const float radius = r + base_radius(t.base) + before - EPS_MM;
                if (radius > 0.0f) closer.push_back(ReachCircle{t.position, radius, false, t.id});
            } else if (area.may_hold(t, before - EPS_MM)) {
                closer_shapes.push_back(area.shape(t, before - EPS_MM, false));
            }
        }
    };
    if (mv.type == MoveType::Charge || (mv.type == MoveType::Surge && !mv.toward_objective)) {
        // D-046: 11.04 While Moving: end closer to one or more charge targets, each measured from the
        // start (as ends_closer_to_a_charge_target; D-074: a turn does not count). TODO(if-possible): "within 1" /
        // engaged if it can" is left to the player, and "engaged with all charge targets" is checked when the move
        // ends. M113 (D-115): 21.02 While Moving the same for a surge move: closer to the surge target (its one target).
        std::vector<ReachCircle> closer;
        std::vector<ReachShape> closer_shapes;
        for (const UnitId id : mv.targets) {
            const Unit* t = state.find_unit(id);
            if (t == nullptr || is_destroyed(*t)) continue;
            const std::optional<float> before = closer_before(start_pose, facing, *t);
            if (!before) continue;
            add_closer(*t, *before, closer, closer_shapes);
        }
        add_required_group(reach, std::move(closer), std::move(closer_shapes));
        return reach;
    }
    const bool pile_in = mv.type == MoveType::PileIn;
    const bool consolidation = mv.type == MoveType::Consolidation;
    if (!pile_in && !consolidation) return reach;
    const bool ongoing = mv.consolidation_mode == ConsolidationMode::Ongoing;
    // 12.03 / 12.08 Ongoing While Moving: a model in base contact with an enemy model cannot be moved (D-074: nor
    // turned; at its start pose).
    if ((pile_in || ongoing) && in_base_contact_with_enemy(state, *u, start_pose)) {
        reach.immobile = true;
        return reach;
    }
    if (const ObjectiveArea* objective = move_objective(state, mv)) {
        // 12.08 Objective Consolidation While Moving (M90, D-091): end within range of the selected objective (a gap
        // of at most EPS to the area, D-009), or closer to it than at the start, as
        // ends_within_or_closer_to_objective (D-074 part 2: a turn does not count as moving closer). The area is a
        // round "base" (objective_area_pose), so both are a circle for a round mover and a ReachShape for an oval.
        const BasePose obstacle = objective_area_pose(*objective);
        float before = objective_gap_mm(start_pose, *objective);
        if (!round_mover && footprint_turn_deg(start_pose.facing_deg, facing) != 0.0) {
            before = std::min(before, objective_gap_mm(BasePose{start_pose.position, m->base, facing}, *objective));
        }
        if (objective->shape) {
            // M129 (D-131): a polygon objective: the centres whose base is within EPS of the polygon, or closer to it
            // than at the start (shape_signed_distance < the threshold: objective_gap_mm's own measure), as
            // ReachTerrains for every mover.
            std::vector<ReachTerrain> group_terrain;
            for (const float threshold : {EPS_MM, before - EPS_MM}) {
                group_terrain.push_back(ReachTerrain{m->base, round_mover ? 0.0f : facing, *objective->shape, Position{},
                                                     threshold, *mv.objective, 0});
            }
            add_required_group(reach, {}, {}, std::move(group_terrain));
            return reach;
        }
        std::vector<ReachCircle> group;
        std::vector<ReachShape> group_shapes;
        for (const float threshold : {EPS_MM, before - EPS_MM}) {
            if (round_mover) {
                const float radius = r + base_radius(obstacle.base) + threshold;
                if (radius > 0.0f) group.push_back(ReachCircle{obstacle.position, radius, false, ModelId{}});
            } else if (circumscribed_radius(m->base) + circumscribed_radius(obstacle.base) + threshold > 0.0f) {
                group_shapes.push_back(ReachShape{m->base, facing, obstacle, threshold, false, ModelId{}});
            }
        }
        add_required_group(reach, std::move(group), std::move(group_shapes));
        return reach;
    }
    // While Moving: end closer to the closest target, measured from the start (D-022; ties: any, D-010),
    // as ends_closer_to_closest_target: the end's distance to that unit is "more than" EPS less.
    std::vector<const Unit*> targets;
    std::vector<std::vector<PosedModel>> candidates;
    for (const UnitId id : mv.targets) {
        const Unit* t = state.find_unit(id);
        if (t == nullptr || is_destroyed(*t)) continue;
        targets.push_back(t);
        candidates.push_back(posed_models(*t));
    }
    const PosedModel here{m->id, start_pose.position, m->base, start_pose.facing_deg};
    std::vector<ReachCircle> closer;
    std::vector<ReachShape> closer_shapes;
    for (const std::size_t i : closest_units(std::span<const PosedModel>(&here, 1),
                                             std::span<const std::vector<PosedModel>>(candidates))) {
        const std::optional<float> before = closer_before(start_pose, facing, *targets[i]);
        if (!before) continue;
        add_closer(*targets[i], *before, closer, closer_shapes);
    }
    add_required_group(reach, std::move(closer), std::move(closer_shapes));
    // 12.03 After Moving / 12.08 Ongoing After Moving: still engaged with every enemy unit it started
    // engaged with (as still_engaged_problems, from its start pose).
    if (pile_in || ongoing) {
        for (const UnitId e : enemy_units_engaged_with_model(state, *u, start_pose)) {
            const Unit* enemy = state.find_unit(e);
            if (enemy == nullptr) continue;
            std::vector<ReachCircle> engaged;
            std::vector<ReachShape> engaged_shapes;
            for (const Model& t : enemy->models) {
                if (area.circle_for(t)) {
                    engaged.push_back(
                        ReachCircle{t.position, r + base_radius(t.base) + kEngagementRangeMm + EPS_MM, true, t.id});
                } else {
                    engaged_shapes.push_back(area.shape(t, kEngagementRangeMm + EPS_MM, true));
                }
            }
            add_required_group(reach, std::move(engaged), std::move(engaged_shapes));
        }
    }
    return reach;
}

namespace {

// D-047: starting a pile-in or consolidation rolls nothing, so a roll here is a programmer error. M181 (D-198, F1): a
// record's random distance is a RollDice decision of its own, which the paced preview stops at (never rolled here).
class NoDice final : public DiceSource {
public:
    int roll_d6() override { throw std::logic_error("preview_fight_move: starting the move rolled a die"); }
};

}  // namespace

std::optional<GameState> preview_fight_move(const GameState& state, Side side, const GameAction& start) {
    if (!std::holds_alternative<action::StartPileIn>(start) &&
        !std::holds_alternative<action::StartConsolidation>(start)) {
        return std::nullopt;
    }
    // M150 (D-152): a Normal move instead of consolidating is not a fight move.
    if (const auto* c = std::get_if<action::StartConsolidation>(&start); c != nullptr && c->normal_move) {
        return std::nullopt;
    }
    if (!validate_action(state, side, start).ok()) return std::nullopt;
    GameState copy = state;
    NoDice dice;
    // M181 (D-198, F1): paced, so a random distance owed (RollDice{FightMove}) is left pending, not rolled.
    (void)apply_action_paced(copy, side, start, dice);
    if (!copy.flow.move) return std::nullopt;
    return copy;
}

std::optional<Position> move_start_position(const GameState& state, ModelId model) {
    if (!state.flow.move) return std::nullopt;
    for (const ModelStart& s : state.flow.move->starts) {
        if (s.model == model) return s.position;
    }
    return std::nullopt;
}

std::optional<float> move_start_facing_deg(const GameState& state, ModelId model) {
    if (!state.flow.move) return std::nullopt;
    for (const ModelStart& s : state.flow.move->starts) {
        if (s.model == model) return s.facing_deg;
    }
    return std::nullopt;
}

std::vector<std::string> move_end_problems(const GameState& state) {
    std::vector<std::string> out;
    if (!state.flow.move) return out;
    const MoveInProgress& mv = *state.flow.move;
    const Unit& u = *state.find_unit(mv.unit);

    // 03.01 Ending a Move: no model in the unit is on another model.
    for (const Model& m : u.models) {
        for (const Unit& other : state.units) {
            for (const Model& o : other.models) {
                if (o.id == m.id || (other.id == u.id && o.id < m.id)) continue;  // each pair once
                if (bases_overlap(pose_of(m), pose_of(o))) {  // D-074: each base with its facing
                    out.push_back("03.01: " + detail::unit_label(u.id) + "'s model " + std::to_string(m.id.v) +
                                  " is on model " + std::to_string(o.id.v));
                }
            }
        }
    }
    // M88 (D-087), 03.01 Ending a Move: no model in the unit is partway through a Light or Dense feature.
    if (!state.terrain.empty()) {
        for (const Model& m : u.models) {
            if (const std::optional<FeatureRef> f = solid_feature_under(state, pose_of(m))) {
                out.push_back("03.01: " + detail::unit_label(u.id) + "'s model " + std::to_string(m.id.v) +
                              " is partway through terrain feature " + feature_label(feature_of(state, *f)));
            }
        }
    }
    // 03.01 / 03.03: the unit is in coherency.
    const CoherencyResult coherency = unit_coherency(u);
    for (const ModelId id : coherency.isolated) {
        out.push_back("03.03: model " + std::to_string(id.v) + " is more than 2\" from every other model in " +
                      detail::unit_label(u.id));
    }
    for (const ModelId id : coherency.too_far) {
        out.push_back("03.03: model " + std::to_string(id.v) + " is more than 9\" from another model in " +
                      detail::unit_label(u.id));
    }
    if (mv.type == MoveType::Charge) {
        // 11.04 After Moving: engaged with every charge target, and with no other enemy unit.
        for (std::string& p : charge_after_moving_problems(state, u, mv.targets)) {
            out.push_back(std::move(p));
        }
        return out;
    }
    if (mv.type == MoveType::Surge) {
        // M113 (D-115): 21.02 After Moving: engaged with no enemy unit but the surge target.
        if (!mv.targets.empty()) {
            for (std::string& p : surge_after_moving_problems(state, u, mv.targets.front())) out.push_back(std::move(p));
        } else if (!state.flow.surges.empty() && state.flow.surges.front().instead) {
            // M174b (D-189, MV1): no surge target: engaged with no enemy unit.
            for (std::string& p : surge_after_moving_problems(state, u, std::nullopt)) out.push_back(std::move(p));
        }
        return out;
    }
    if (mv.type == MoveType::Scout) {
        // 24.32 After Moving (M106, D-108): more than 8" horizontally from every enemy unit.
        for (std::string& p : scout_move_end_problems(state, u)) out.push_back(std::move(p));
        return out;
    }
    if (mv.type == MoveType::PileIn) {
        // 12.03 After Moving: the unit is engaged, and models that started engaged stay engaged with those units.
        if (!is_engaged(state, u)) {
            out.push_back("12.03: " + detail::unit_label(u.id) + " must be engaged after its pile-in move");
        }
        for (std::string& p : still_engaged_problems(state, u, mv.starts, "12.03")) out.push_back(std::move(p));
        return out;
    }
    if (mv.type == MoveType::Consolidation) {
        // M150 (D-152): a record's additional distance (Overrun's) only "as long as your unit can end that move within
        // Engagement Range of one or more enemy units".
        // M160 (D-166, M5): beyond the distance without that condition ("6\" instead of 3\"", other "+N\"").
        const FightMoveDistance d = records_in_play(state) ? record_fight_move_distance(state, u, MoveType::Consolidation)
                                                           : FightMoveDistance{};
        if (d.engaged_add_in > 0 && !is_engaged(state, u)) {
            const float without = detail::fight_move_base_in(mv, d) + static_cast<float>(d.add_in);  // M181 (D-198, F1)
            for (const ModelPath& p : mv.paths) {
                if (more_than(path_length(p.points), inches_to_mm(without))) {
                    char inches[16];
                    std::snprintf(inches, sizeof inches, "%g", static_cast<double>(without));
                    out.push_back("12.08 (D-152): " + detail::unit_label(u.id) + "'s model " + std::to_string(p.model.v) +
                                  " moved more than " + inches + "\", and the additional distance needs the unit to end "
                                  "the move engaged with one or more enemy units");
                    break;
                }
            }
        }
        if (mv.consolidation_mode == ConsolidationMode::Ongoing) {
            for (std::string& p : still_engaged_problems(state, u, mv.starts, "12.08")) out.push_back(std::move(p));
        } else if (mv.consolidation_mode == ConsolidationMode::Engaging) {
            const std::vector<UnitId> engaged = engaged_enemy_units(state, u);
            for (const UnitId t : mv.targets) {
                if (std::find(engaged.begin(), engaged.end(), t) == engaged.end()) {
                    out.push_back("12.08: " + detail::unit_label(u.id) + " must end its Engaging Consolidation "
                                  "engaged with " + detail::unit_label(t));
                }
            }
        } else if (const ObjectiveArea* objective = move_objective(state, mv)) {
            // 12.08 Objective Consolidation After Moving (M90, D-091): the unit (one or more of its models, D-009) is
            // within range of the selected objective.
            const bool in_range = std::any_of(u.models.begin(), u.models.end(), [&](const Model& m) {
                return model_within_objective(m, *objective);
            });
            if (!in_range) {
                out.push_back("12.08: " + detail::unit_label(u.id) + " must end its Objective Consolidation within "
                              "range of " + objective->name);
            }
            // M174b (D-189, MV4): selected regardless of its Before Moving restrictions (Establish Supremacy), the app's
            // After Moving holds whole: "must be unengaged and within range" (app 12.08; the Designer's Note: "your unit
            // can move out of engagement range").
            if (mv.objective_regardless && is_engaged(state, u)) {
                out.push_back("12.08 (D-189): " + detail::unit_label(u.id) + " must end its Objective Consolidation "
                              "unengaged");
            }
        }
        return out;
    }
    // M160 (D-166, M6): "cannot ... end an Advance move within N\" of this unit" (an enemy aura).
    if (mv.type == MoveType::Advance && records_in_play(state)) {
        if (const std::optional<std::uint32_t> ri = record_advance_forbidden(state, u)) {
            out.push_back("09.06 (D-166): " + detail::unit_label(u.id) + " would end its Advance move within the range of " +
                          record_name(state, *ri));
        }
    }
    // 09.05 / 09.06 / 09.07 After Moving: the unit must be unengaged.
    if (is_engaged(state, u)) {
        out.push_back(std::string(move_type_rule(mv.type)) + ": " + detail::unit_label(u.id) +
                      " must be unengaged after a " + std::string(move_type_name(mv.type)) + " move");
    }
    // M174b (D-189, MV2): a rule's move that "must end that move within range of an objective" (Purgation Push).
    if (mv.end_in_objective_range && !unit_within_range_of_objective(state, u)) {
        out.push_back("D-189: " + detail::unit_label(u.id) + " must end its move within range of an objective (14.02)");
    }
    return out;
}

bool commit_not_made(const GameState& state) {
    if (!state.flow.move) return false;
    const MoveInProgress& mv = *state.flow.move;
    if (!detail::rule_move_unmade(mv) && !detail::fight_move_unmade(mv)) return false;
    return !move_end_problems(state).empty();
}

bool move_not_made(const event::UnitMoveReverted& e) {
    return !e.reasons.empty() && (e.reasons.back() == kRuleMoveNotMade || e.reasons.back() == kFightMoveNotMade);
}

}  // namespace wh40k::core
