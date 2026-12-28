// 10.02 Shoot: select a unit and its shooting type, declare every model's weapons, profiles and
// targets (04.01, 04.02), then resolve the attacks through the attack flow (04.03, 05).

#include <string>
#include <utility>
#include <vector>

#include "core/engine/engine.hpp"
#include "core/engine/internal.hpp"
#include "core/state/transports.hpp"
#include "core/model/keywords.hpp"
#include "core/rules/record_effects.hpp"
#include "core/rules/shooting.hpp"

namespace wh40k::core::detail {

std::vector<GameAction> legal_for(const GameState& state, const decision::Shoot&) {
    std::vector<GameAction> out{action::EndShootStep{}};  // 10.02: shooting is optional
    const Side side = state.pending ? state.pending->side : turn_side(state);
    for (const Unit& u : state.units) {
        if (u.side != side) {
            continue;
        }
        for (const ShootingType type : eligible_shooting_types(state, u)) {
            // D-004 / D-016: a template per unit and shooting type that has at least one valid shot.
            // M210 (D-240): or a rule of its own it uses as it is selected to shoot (Designate Target, Adjust Target).
            if (has_shot_option(state, u, type) || places_target_marker(state, u)) {
                out.push_back(action::Shoot{u.id, type, {}});
            }
        }
    }
    // D-099 (M97): 15.05 Explosives, for each unit it can target, after every Shoot template (the earlier answers keep
    // their indices).
    append_shoot_step_stratagems(state, side, out);  // M149 (D-151): with 15.01.01's changes and the faction ones
    append_start_actions(state, side, out);  // M108 (D-110): 16.01, after them (only in a game with actions)
    return out;
}

std::optional<PendingDecision> snap_shoot_decision(const GameState& state) {
    const Unit& u = *state.find_unit(state.flow.snap_shooter.value());
    return PendingDecision{u.side, decision::SnapShoot{u.id}};
}

// D-097 (M96): 15.08 Fire Overwatch's unit shoots using snap shooting (15.09): its one answer is that unit's snap Shoot
// (a template, D-016).
std::vector<GameAction> legal_for(const GameState&, const decision::SnapShoot& d) {
    return {action::Shoot{d.unit, ShootingType::Snap, {}}};
}

ValidationResult validate_details(const GameState& state, Side side, const action::Shoot& a) {
    const Unit* u = state.find_unit(a.unit);
    if (u == nullptr) {
        return ValidationResult::failure("10.02: " + unit_label(a.unit) + " does not exist");
    }
    if (u->side != side) {
        return ValidationResult::failure("10.02: " + unit_label(a.unit) + " is not a friendly unit");
    }
    if (state.pending && std::holds_alternative<decision::SnapShoot>(state.pending->kind)) {
        // D-097: 15.08 Fire Overwatch's unit, and only snap shooting (15.09).
        const UnitId shooter = std::get<decision::SnapShoot>(state.pending->kind).unit;
        if (a.unit != shooter) {
            return ValidationResult::failure("15.08: Fire Overwatch's unit is " + unit_label(shooter) + ", not " +
                                             unit_label(a.unit));
        }
        if (a.type != ShootingType::Snap) {
            return ValidationResult::failure("15.08: Fire Overwatch's unit shoots using snap shooting (15.09)");
        }
    } else if (state.pending && std::holds_alternative<decision::RuleShoot>(state.pending->kind)) {
        // M168b (D-175): a rule's unit shoots "as if it were your Shooting phase", at the rule's target only.
        if (auto problem = rule_shot_problem(state, a)) {
            return ValidationResult::failure(std::move(*problem));
        }
    } else if (a.type == ShootingType::Snap) {
        return ValidationResult::failure("15.09: snap shooting is made only as a rule allows it (15.08 Fire Overwatch)");
    }
    if (auto problem = unit_shoot_problem(state, *u)) {
        return ValidationResult::failure(std::move(*problem));
    }
    if (auto problem = shooting_type_problem(state, *u, a.type)) {
        return ValidationResult::failure(std::move(*problem));
    }
    ValidationResult r;
    if (!a.firing_deck.empty()) {
        // M111 (D-113): 24.14: the shots may use the embarked models' weapons, appended to the TRANSPORT model's own.
        if (auto problem = firing_deck_problem(state, a)) return ValidationResult::failure(std::move(*problem));
        const GameState with = with_firing_deck(state, a);
        r.reasons = shot_problems(with, *with.find_unit(a.unit), a.type, a.shots);
        return r;
    }
    r.reasons = shot_problems(state, *u, a.type, a.shots);
    return r;
}

void apply_details(GameState& state, Side, const action::Shoot& a, DiceSource&, Events& events) {
    begin_firing_deck(state, a, events);  // M111 (D-113): 24.14, as the TRANSPORT is selected to shoot
    Unit& u = *state.find_unit(a.unit);
    // 04.02: the Select Targets facts are recorded before anything is rolled.
    std::vector<WeaponSelection> selections = make_weapon_selections(state, u, a.type, resolved_shots(state, u, a.shots));
    const AttackContext context = shooting_context(state, u, a.type);
    if (a.type == ShootingType::Snap) state.flow.snap_shooter.reset();  // D-097: Fire Overwatch's unit shoots now
    // M168b (D-175): a rule's unit keeps its rule's shooting until its attacks begin (start_attacks), so its rules
    // triggered as it is selected to shoot are resolved first, as any unit's.
    u.phase_flags.selected_to_shoot = true;  // 10.02 Select Unit
    // D-088 (M88): the unit makes ranged attacks this turn (13.09 Hidden reads it; kept only with terrain).
    if (!state.terrain.empty()) {
        // M174 (D-187, HD1): "Those attacks do not prevent your unit from being hidden": the record before them, kept
        // only with a record that keeps a unit hidden (a keep_hidden step).
        if (any_record(state, &RuleRecord::keeps_hidden)) u.ranged_attacks.before = u.ranged_attacks.this_turn;
        // Codex on PR 141: 13.09: selecting the unit is not making a ranged attack. With a record that reads "hidden"
        // ("when a friendly hidden PHOBOS unit is selected to attack"), the attacks are recorded as they start
        // (note_ranged_attacks), once the rules triggered as the unit is selected to shoot are resolved.
        if (!any_record(state, &RuleRecord::reads_hidden)) u.ranged_attacks.this_turn = true;
    }
    // M108 (D-110): 10.04-10.07 / 15.09 After Shooting: not eligible to start an action until the end of the phase
    // (recorded only in a game with actions, so every other state is as before).
    if (!state.actions.empty()) u.phase_flags.cannot_start_action = true;
    events.push_back(event::ShootingStarted{a.unit, a.type, selections});
    report_unreadable_target_abilities(state, selections, events);  // M105 (D-107): 24.33 / 24.24 not applied
    report_unreadable_damaged(u, events);                            // M117 (D-119): 24.39 not applied
    if (records_in_play(state)) {
        // M210 (D-240): a Plasma Warhead selects no target.
        std::vector<WeaponSelection> aimed_at = selections;
        std::erase_if(aimed_at, [](const WeaponSelection& s) { return s.no_target; });
        mark_targeted(state, aimed_at);  // M158 (D-164): "selected as the target of one or more attacks this phase"
        // M148 (D-150): the rules triggered as the unit is selected to shoot (a Dark Pact) are resolved first; its
        // attacks, recorded at Select Targets (04.02), are made after them. M149 (D-151): then the stratagems used
        // "just after an enemy unit has selected its targets" (Contemptuous Disregard, Rapid Regeneration), which read
        // the targets from the deferred attacks.
        state.flow.deferred_shooting = DeferredShooting{a.unit, context, selections, a.type};
        Trigger selected;
        selected.kind = RecordTrigger::SelectedToShoot;
        selected.unit = a.unit;
        Trigger targets = selected;
        targets.kind = RecordTrigger::TargetsSelected;
        note_aimed(state, a.unit, selections, targets);  // M209 (D-239, F2)
        const bool fired = fire_trigger(state, selected, events);
        const bool aimed = fire_trigger(state, targets, events);
        if (fire_targeted(state, a.unit, aimed_at, events) || aimed || fired) return;  // M159 (D-165)
        state.flow.deferred_shooting.reset();
    }
    note_ranged_attacks(state, a.unit);  // M174 (D-187; Codex on PR 141)
    start_attacks(state, a.unit, context, std::move(selections), events, a.type);  // 04.03; apply_action advances
}

void note_ranged_attacks(GameState& state, UnitId unit) {
    if (state.terrain.empty() || !any_record(state, &RuleRecord::reads_hidden)) return;
    if (Unit* u = state.find_unit(unit)) u->ranged_attacks.this_turn = true;  // D-088: 13.09 reads it
}

ValidationResult validate_details(const GameState&, Side, const action::EndShootStep&) {
    return ValidationResult::success();
}

void apply_details(GameState& state, Side, const action::EndShootStep&, DiceSource& dice, Events& events) {
    next_stage(state, dice, events);  // 10.03 End of Shooting Phase
}

}  // namespace wh40k::core::detail
