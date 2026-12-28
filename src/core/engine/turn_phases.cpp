// Stage entry/exit work, stage decisions and the turn-structure actions (07-12).
// Movement (M7) is in movement.cpp, shooting (M8) in shooting.cpp, charges (M9) in charge.cpp and the
// Fight phase (M10) in fight.cpp.

#include <stdexcept>
#include <string>

#include "core/engine/engine.hpp"
#include "core/engine/internal.hpp"
#include "core/model/keywords.hpp"
#include "core/rules/record_effects.hpp"
#include "core/rules/shooting.hpp"
#include "core/state/deployment.hpp"
#include "core/state/pre_battle.hpp"
#include "core/state/queries.hpp"
#include "core/state/reserves.hpp"
#include "core/state/transports.hpp"

namespace wh40k::core::detail {

namespace {

bool is_phase_start(Stage s) {
    return s == Stage::StartOfCommandPhase || s == Stage::StartOfMovementPhase || s == Stage::StartOfShootingPhase ||
           s == Stage::StartOfChargePhase || s == Stage::StartOfFightPhase;
}

bool is_phase_end(Stage s) {
    return s == Stage::EndOfCommandPhase || s == Stage::EndOfMovementPhase || s == Stage::EndOfShootingPhase ||
           s == Stage::EndOfChargePhase || s == Stage::EndOfFightPhase;
}

// M148 (D-150): fires a trigger that names no unit (the start or end of a phase, a turn or a battle round, the Command
// phase's rules): false when no record is in play or nothing triggers.
bool fire_moment(GameState& state, RecordTrigger kind, Events& events) {
    if (!records_in_play(state)) return false;
    Trigger t;
    t.kind = kind;
    return fire_trigger(state, t, events);
}

void fire_moment_or_open_window(GameState& state, RecordTrigger kind, WindowTiming timing, Events& events) {
    if (!fire_moment(state, kind, events)) open_window(state, timing, std::nullopt);
}

}  // namespace

void end_of_phase_rules(GameState& state, Events& events) {
    fire_moment_or_open_window(state, RecordTrigger::EndOfPhase, WindowTiming::EndOfPhase, events);
}

void on_enter_stage(GameState& state, DiceSource&, Events& events) {
    const Stage stage = state.flow.stage;
    const Side side = turn_side(state);
    if (is_phase_end(stage)) {
        // 14.02.01 (app, D-097): at the end of each phase, objective control is determined first, before any other
        // rule there; then the end-of-phase window (15.08 Fire Overwatch, 15.11 Heroic Intervention).
        update_objective_control(state, true, events);  // 14.02 (D-084, M86)
        // M109 (D-111): 14.03: rules "at the end of your <phase> phase" secure what their units control (FAQ Q19:
        // control taken in this check counts), before the window (own decision: they are the active player's rules).
        secure_objectives(state, phase_of(stage), events);
        // M148 (D-150): with the records' rules "at the end of the phase", in 01.03.02's order. M168b (D-175, Codex
        // review): after the set back up rolls of the models destroyed in the phase (Chirurgeon), when there are any.
        if (state.flow.set_back_ups.empty()) {
            end_of_phase_rules(state, events);
        } else {
            state.flow.phase_end_rules_waiting = true;
        }
    }
    if (is_phase_start(stage)) {
        events.push_back(event::PhaseStarted{phase_of(stage), side});
    }
    // M148 (D-150): app 01.02.02: the effects that last "until the start of your next Command phase" end as it starts,
    // before its rules (a new focus of hatred).
    if (stage == Stage::StartOfCommandPhase) end_rule_effects(state, RuleLifetime::UntilYourNextCommandPhase, side);
    // M158 (D-164): "until the start of your next turn / Movement phase / Shooting phase"; the end-of lifetimes' turn or
    // Fight phase has started.
    if (!state.rule_effects.empty()) {
        if (stage == Stage::StartOfTurn) {
            end_rule_effects(state, RuleLifetime::UntilYourNextTurn, side);
            arm_rule_effects(state, RuleLifetime::UntilEndOfOpponentsNextTurn, side);
        }
        if (stage == Stage::StartOfMovementPhase) end_rule_effects(state, RuleLifetime::UntilYourNextMovementPhase, side);
        // M174 (D-187, DU1): "until the end of your opponent's next Movement phase": its start arms the effect.
        if (stage == Stage::StartOfMovementPhase) {
            arm_rule_effects(state, RuleLifetime::UntilEndOfOpponentsNextMovementPhase, side);
        }
        if (stage == Stage::StartOfShootingPhase) end_rule_effects(state, RuleLifetime::UntilYourNextShootingPhase, side);
        if (stage == Stage::StartOfFightPhase) arm_rule_effects(state, RuleLifetime::UntilEndOfYourNextFightPhase, side);
    }
    switch (stage) {
        case Stage::StartOfBattleRound:
            events.push_back(event::BattleRoundStarted{state.flow.battle_round});  // 07.01
            // M174 (D-187, PS1): "In a battle round, a ... PSYKER unit can use a number of psychic abilities whose total
            // psychic level does not exceed that PSYKER unit's psyker level": a new battle round's count starts at 0.
            // Every unit's: those in Strategic Reserves or embarked too (they use their abilities once back).
            for (Unit& u : state.units) u.psychic_levels = 0;
            for (Unit& u : state.reserves) u.psychic_levels = 0;
            for (EmbarkedUnit& e : state.embarked) e.unit.psychic_levels = 0;
            if (state.flow.battle_round == 1) {
                // M122 (D-124): the cards' "START OF THE BATTLE" rules, as the first battle round starts, the player
                // who takes the first turn first (own decision).
                queue_card_selections(state, CardRuleWhen::StartOfBattle, state.first_turn);
                queue_card_selections(state, CardRuleWhen::StartOfBattle, opponent(state.first_turn));
            }
            fire_moment(state, RecordTrigger::StartOfBattleRound, events);  // M148 (D-150)
            break;
        case Stage::StartOfTurn:
            events.push_back(event::TurnStarted{state.flow.battle_round, side});  // 07.02
            record_turn_start(state, events);  // M119 (D-121): the turn history's start of the turn
            // M122 (D-124): the cards' "START OF YOUR TURN" rules, once the tags that last until now have ended.
            queue_card_selections(state, CardRuleWhen::StartOfYourTurn, side);
            fire_moment(state, RecordTrigger::StartOfTurn, events);  // M148 (D-150)
            break;
        case Stage::StartOfCommandPhase:
            // D-084 (M86): in their own Command phase from the first scoring round, the player scores each objective
            // they control (controlled since the end of the opponent's turn: control changes only at the ends of
            // phases and turns, 14.02). M121 (D-123): as the house card's block, through the scoring language.
            score_mission(state, ScoringMoment::StartOfCommandPhase, events);
            queue_secondary_draws(state, side);  // M127 (D-129): a Tactical player draws two secondary missions
            fire_moment(state, RecordTrigger::StartOfPhase, events);  // M148 (D-150): Focus of Hatred
            break;
        case Stage::EndOfCommandPhase:
            queue_secondary_swap(state, side);  // M127 (D-129): the once-per-battle swap, before 08.05's scoring
            break;
        case Stage::GainCoreCP:
            gain_core_cp(state, events);  // 08.02
            break;
        case Stage::BattleShock:
            battle_shock_step(state);  // 08.03: each roll waits for the active player (D-095)
            break;
        case Stage::CommandAbilities:
            // M148 (D-150): 08.04: the rules used in the Command phase (Shadow in the Warp, in either player's), after
            // 08.03's battle-shock tests.
            fire_moment(state, RecordTrigger::CommandPhase, events);
            break;
        case Stage::StartOfMovementPhase:
            for (Unit& u : state.units) {
                u.phase_flags = UnitPhaseFlags{};  // 09.02 "not been selected to move this phase"; D-005 rolls
            }
            // M110 (D-112): 09.02 "You can select a unit on the battlefield, in strategic reserves, ..."
            for (Unit& u : state.reserves) u.phase_flags = UnitPhaseFlags{};
            // M111 (D-113): "... or embarked within a TRANSPORT".
            for (EmbarkedUnit& e : state.embarked) e.unit.phase_flags = UnitPhaseFlags{};
            fire_moment(state, RecordTrigger::StartOfPhase, events);  // M148 (D-150)
            break;
        case Stage::MoveUnits:
            // M159 (D-165, T9): app 09.02.03: the start of the Reinforcements step (its units set up during the Move
            // Units step, 20.03): the records' rules at its start.
            if (trigger_in_play(state, RecordTrigger::ReinforcementsStep)) {
                fire_moment(state, RecordTrigger::ReinforcementsStep, events);
            }
            break;
        case Stage::StartOfShootingPhase:
            for (Unit& u : state.units) {
                u.phase_flags.selected_to_shoot = false;  // 10.02 "not already been selected to shoot this phase"
            }
            for (EmbarkedUnit& e : state.embarked) e.unit.phase_flags.selected_to_shoot = false;  // D-113: 24.14 step 1
            // M112 (D-114): 15.10 Smokescreen: "Start of your opponent's Shooting phase" (the turn player's own rules at
            // the start of the phase would come first, 01.03.02; none exist).
            // M148 (D-150): with the records' rules at the start of the phase, in 01.03.02's order.
            fire_moment_or_open_window(state, RecordTrigger::StartOfPhase, WindowTiming::StartOfPhase, events);
            break;
        case Stage::StartOfChargePhase:
            for (Unit& u : state.units) {
                u.phase_flags.declared_charge = false;  // 11.02 "has not declared a charge this phase"
                u.phase_flags.charge_roll.reset();
            }
            fire_moment(state, RecordTrigger::StartOfPhase, events);  // M148 (D-150)
            break;
        case Stage::StartOfFightPhase:
        case Stage::PileIn:
        case Stage::Fight:
        case Stage::Consolidate:
            on_enter_fight_stage(state, events);  // fight.cpp
            if (stage == Stage::StartOfFightPhase) fire_moment(state, RecordTrigger::StartOfPhase, events);  // D-150
            break;
        case Stage::EndOfTurn:
            // 14.02: control at the end of each turn. 14.02.01 (app-only, D-093, M92): the first thing done at the end of
            // a turn, before any other rule there, so before 03.03 Regaining Coherency (a decision, stage_decision).
            update_objective_control(state, false, events);
            // M122 (D-124): the cards' "at the end of your turn" selections, after 03.03 and M120's marker removals.
            queue_card_selections(state, CardRuleWhen::EndOfYourTurn, side);
            fire_moment(state, RecordTrigger::EndOfTurn, events);  // M148 (D-150)
            break;
        case Stage::Deploy:
            // D-081: the side that sets up first (the one taking the second turn, unless it has no units). M126 (D-128):
            // in a mission-pack game the Defender (the Companion's step 8).
            events.push_back(event::DeploymentStarted{side_to_deploy(state).value_or(
                is_mission_pack(state) && state.attacker ? opponent(*state.attacker) : opponent(state.first_turn))});
            break;
        case Stage::DetermineRoles:
        case Stage::DetermineFirstTurn:
            start_roll_off(state);  // M126 (D-128): the Companion's steps 5 and 10
            break;
        case Stage::Redeploy:
            queue_deployed_rules(state);  // M150 (D-152): the Companion's step 9, the Attacker's rules first
            break;
        case Stage::PreBattle:
            // D-108: the side that resolves first (the one taking the first turn, unless it has no units to resolve).
            events.push_back(event::PreBattleStarted{side_to_resolve(state).value_or(state.first_turn)});
            break;
        case Stage::EndOfBattleRound:
            // M110 (D-112): 20.03 "At the end of the third battle round ... are destroyed" (app 20.01.02: and at the end
            // of the final turn).
            destroy_reserves_at_end_of_round(state, events);
            // M121 (D-123): 07.03 step 2: the mission rules at the end of the last battle round ("or the end of the
            // fifth battle round, whichever comes first").
            if (state.flow.battle_round >= state.battle_rounds) score_mission(state, ScoringMoment::EndOfLastRound, events);
            break;
        default:
            break;
    }
}

void on_leave_stage(GameState& state, Events& events) {
    const Stage stage = state.flow.stage;
    const Side side = turn_side(state);
    if (is_phase_end(stage)) {
        // 14.02's control at the end of the phase was determined on entering the step (14.02.01, D-097).
        end_phase_stratagems(state);  // D-096: 15.01's "in the same phase" ends
        end_rule_uses(state, RuleLimit::OncePerPhase);  // M147 (D-149): 01.03.01's "once per phase"
        end_rule_effects(state, RuleLifetime::Phase, side);  // M148 (D-150): app 01.02.02 "until the end of the phase"
        end_rule_effects(state, RuleLifetime::Attacks, side);  // M149 (D-151): attacks never made end with the phase
        end_rule_effects(state, RuleLifetime::UntilHasShot, side);  // M158 (D-164): a unit that never shot: the phase
        end_rule_effects(state, RuleLifetime::FightMove, side);  // M181 (D-198): a fight move never made: the phase
        if (stage == Stage::EndOfFightPhase) end_rule_effects(state, RuleLifetime::UntilEndOfYourNextFightPhase, side);
        if (stage == Stage::EndOfMovementPhase) {  // M174 (D-187, DU1)
            end_rule_effects(state, RuleLifetime::UntilEndOfOpponentsNextMovementPhase, side);
        }
        if (stage == Stage::EndOfFightPhase) {
            for (Unit& u : state.units) u.phase_flags.fights_first = false;  // D-097: 15.12's "until the end of the phase"
            remove_all_fighting_dead(state, events);  // M151 (D-153): app 05.04.05 "or until the end of the phase"
        } else if (!state.flow.fighting_dead.empty()) {
            remove_all_fighting_dead(state, events);  // M204 (D-234, SD1): a shoot on death's model that never shot
        }
        // M108 (D-110): 10.04-10.07 / 15.09 After Shooting: "until the end of the phase" (set only with actions).
        remove_markers_at_end_of_phase(state, events);  // M207 (D-237)
        // M112 (D-114): 15.03 Epic Challenge's and 15.10 Smokescreen's "until the end of the phase" too.
        if (!state.actions.empty()) end_phase_actions(state);  // M120 (D-122): USE LIMIT's "this phase"
        for (Unit& u : state.units) {
            u.phase_flags.cannot_start_action = false;
            u.phase_flags.epic_challenge.reset();
            u.phase_flags.smokescreen = false;
            u.phase_flags.moved = false;  // M113 (D-115): 21.02's "this phase" (set only with surge rules)
            u.phase_flags.targeted = false;  // M158 (D-164): "this phase" (set only with records in play)
            u.phase_flags.no_other_battle_shock_tests = false;  // M159 (D-165)
            u.phase_flags.rules_used.clear();    // M162 (D-168): "this phase" (set only with a record reading it)
            u.phase_flags.rules_passed.clear();
            u.phase_flags.stratagems.clear();  // M203 (D-233, CN4): "this phase" (set only with a record reading it)
            u.phase_flags.destroyed_unit = false;  // M164 (D-170): "this phase" (set only with a record reading it)
            u.phase_flags.set_up = false;  // M207 (D-237): "this phase" (set only with a record reading it)
            u.phase_flags.placed_marker = false;  // M210 (D-240, LA4): "this phase" (set only by such a step)
            u.phase_flags.destroyed_model = false;  // M174 (D-187, CN2): "this phase" (set only with a record reading it)
            // M150 (D-152): app 09.05.01's "in a phase" (recorded for every unit only with records in play).
            if (records_in_play(state)) u.phase_flags.made_normal_move = false;
        }
        // M121 (D-123): 08.05: the mission rules at the end of the Command phase, after the other rules there.
        if (stage == Stage::EndOfCommandPhase) score_mission(state, ScoringMoment::EndOfCommandPhase, events);
        publish_controlled_objectives(state);  // M174 (D-187, OB1): the phase has ended
        events.push_back(event::PhaseEnded{phase_of(stage), side});
    }
    switch (stage) {
        case Stage::StartOfBattleRound:
        case Stage::StartOfTurn:
            clear_card_selections(state);  // M122 (D-124): a selection not made by the step's end is dropped
            break;
        case Stage::StartOfCommandPhase:
        case Stage::EndOfCommandPhase:
        case Stage::EndOfBattleRound:
            clear_card_selections(state);  // M127 (D-129): WHEN DRAWN selections
            clear_secondary_dues(state);
            break;
        default:
            break;
    }
    switch (stage) {
        case Stage::EndOfTurn:
            // M127 (D-129): with a secondary deck the step's rules ran before its secondary missions' decisions.
            if (!state.flow.end_of_turn_rules_done) end_of_turn_rules(state, events);
            state.flow.end_of_turn_rules_done = false;
            clear_secondary_dues(state);
            // M119 (D-121): the tags that last "until the end of the turn" end last (M121 scores before this).
            expire_end_of_turn_tags(state, events);
            end_rule_uses(state, RuleLimit::OncePerTurn);  // M147 (D-149): 01.03.01's "once per turn"
            end_rule_effects(state, RuleLifetime::Turn, side);  // M148 (D-150): "until the end of the turn"
            end_rule_effects(state, RuleLifetime::UntilEndOfOpponentsNextTurn, side);  // M158 (D-164)
            events.push_back(event::TurnEnded{state.flow.battle_round, side});  // 07.02
            break;
        case Stage::EndOfBattleRound:
            end_rule_uses(state, RuleLimit::OncePerBattleRound);  // M147 (D-149)
            end_rule_effects(state, RuleLifetime::BattleRound, side);  // M148 (D-150)
            events.push_back(event::BattleRoundEnded{state.flow.battle_round});  // 07.03
            break;
        case Stage::DetermineRoles:
        case Stage::DetermineFirstTurn:
            state.flow.roll_off.reset();  // M126 (D-128)
            break;
        default:
            break;
    }
}

void end_of_turn_rules(GameState& state, Events& events) {
    clear_card_selections(state);  // M122 (D-124)
    // 14.02's end-of-turn control was determined on entering the step (14.02.01, D-093).
    // M108 (D-110): 16.01 COMPLETES "end of the turn", after 03.03 Regaining Coherency (own decision).
    if (!state.actions.empty()) complete_actions_at_end_of_turn(state, events);
    // M111 (D-113): the embarked units' too (24.14 step 4's "until the end of the turn").
    for (EmbarkedUnit& e : state.embarked) e.unit.turn_flags = UnitTurnFlags{};
    // M160 (D-166, R1): and a unit's in strategic reserves (a rule's removal keeps them for the rest of that turn only).
    for (Unit& u : state.reserves) u.turn_flags = UnitTurnFlags{};
    for (Unit& u : state.units) {
        u.turn_flags = UnitTurnFlags{};  // effects that last "until the end of the turn" end
        if (!state.terrain.empty()) {
            // D-088 (M88): 13.09 "this turn" becomes "the previous turn".
            u.ranged_attacks.previous_turn = u.ranged_attacks.this_turn;
            u.ranged_attacks.this_turn = false;
            u.ranged_attacks.before = false;  // M174 (D-187, HD1): only ever set with a keep_hidden record
        }
    }
    // M114 (D-116): 23.02, the last rule of the End of Turn step (own decision on the order).
    place_aircraft_in_reserves(state, events);
    // M121 (D-123): 07.02's End of Turn step: both players consult their mission, after every other rule there.
    // M127 (D-129): achieving a Tactical secondary card and discarding are queued here, as decisions.
    score_mission(state, ScoringMoment::EndOfTurn, events);
}

bool move_end_decision_pending(const GameState& state) {
    return mobile_roll_decision(state) || battle_shock_decision(state) || embark_decision(state);
}

std::optional<PendingDecision> stage_decision(const GameState& state) {
    // M115 (D-117): 24.35's D6 when a move with MOBILE gained has ended (own decision: before After Moving's 09.07
    // battle-shock roll and 18.02's Embark decision).
    if (auto d = mobile_roll_decision(state)) return d;
    // D-095 (M94): a battle-shock roll owed comes first, whatever the step (08.03, or 09.07 after a Desperate Escape).
    if (auto d = battle_shock_decision(state)) return d;
    const Side side = turn_side(state);
    // M111 (D-113): just after a move, its unit's 18.02 Embark decision; just after a Tactical Disembark, its move.
    if (auto d = embark_decision(state)) return d;
    if (auto d = disembarked_move_decision(state)) return d;
    switch (state.flow.stage) {
        case Stage::MoveUnits:
            // 09.02: the active player must select every unit before the step ends.
            for (const Unit& u : state.units) {
                if (u.side == side && !is_destroyed(u) && !u.phase_flags.selected_to_move) {
                    return PendingDecision{side, decision::MoveUnits{}};
                }
            }
            // M110 (D-112): from battle round 2, its units in strategic reserves too (20.03, 09.02.01).
            if (reserves_to_select(state, side)) return PendingDecision{side, decision::MoveUnits{}};
            // M111 (D-113): and its units embarked within a TRANSPORT on the battlefield (09.02, 18.03).
            if (embarked_to_select(state, side)) return PendingDecision{side, decision::MoveUnits{}};
            return std::nullopt;
        case Stage::Shoot:
            return PendingDecision{side, decision::Shoot{}};  // 10.02: shooting is optional
        case Stage::Charge:
            return PendingDecision{side, decision::Charge{}};  // 11.02: charging is optional
        case Stage::PileIn:
        case Stage::Fight:
        case Stage::Consolidate:
            return fight_stage_decision(state);
        case Stage::EndOfTurn:
            if (auto d = coherency_decision(state)) return d;  // 03.03 Regaining Coherency
            if (auto d = remove_marker_decision(state)) return d;  // M120 (D-122): an EFFECT removes a marker
            if (auto d = card_selection_decision(state)) return d;  // M122 (D-124): "at the end of your turn" selections
            return secondary_decision(state);  // M127 (D-129): achieving and discarding, once the step's rules ran
        case Stage::StartOfCommandPhase:
        case Stage::EndOfCommandPhase:
        case Stage::EndOfBattleRound:
            // M127 (D-129): the draws (each card's WHEN DRAWN selections before the next draw), the swap, the last
            // battle round's achieving.
            if (auto d = card_selection_decision(state)) return d;
            return secondary_decision(state);
        case Stage::StartOfBattleRound:
        case Stage::StartOfTurn:
            return card_selection_decision(state);  // M122 (D-124): start of the battle, start of your turn
        case Stage::Deploy:
            return deploy_decision(state);  // D-081: the next side sets up a unit
        case Stage::PreBattle:
            return pre_battle_decision(state);  // D-108: the next side resolves a pre-battle ability
        default:
            return std::nullopt;
    }
}

// ---- 09.02 Move Units ----

std::vector<GameAction> legal_for(const GameState& state, const decision::MoveUnits&) {
    std::vector<GameAction> out;
    const Side side = state.pending ? state.pending->side : turn_side(state);
    for (const Unit& u : state.units) {
        if (u.side == side && !is_destroyed(u) && !u.phase_flags.selected_to_move) {
            const auto moves = legal_moves_for_unit(state, u);
            out.insert(out.end(), moves.begin(), moves.end());
        }
    }
    append_reserves_moves(state, side, out);  // M110 (D-112): an ingress move (20.04) or stay in reserves
    append_embarked_moves(state, side, out);  // M111 (D-113): a disembark move (18.04) or stay embarked
    return out;
}

ValidationResult validate_details(const GameState& state, Side side, const action::StartMove& a) {
    if (state.pending && std::holds_alternative<decision::DisembarkedMove>(state.pending->kind)) {
        return validate_disembarked_move(state, side, a);  // D-113: 18.04 Tactical's normal or advance move
    }
    if (const Unit* r = find_in_reserves(state, a.unit)) return validate_reserves_move(state, side, *r, a);  // D-112
    if (const EmbarkedUnit* e = find_embarked(state, a.unit)) return validate_embarked_move(state, side, *e, a);  // D-113
    const Unit* u = state.find_unit(a.unit);
    if (u == nullptr) {
        return ValidationResult::failure("09.02: " + unit_label(a.unit) + " does not exist");
    }
    if (u->side != side) {
        return ValidationResult::failure("09.02: " + unit_label(a.unit) + " is not a friendly unit");
    }
    if (is_destroyed(*u)) {
        return ValidationResult::failure("09.02: " + unit_label(a.unit) +
                                         " is destroyed and cannot be selected (Rules Appendix: Destroyed)");
    }
    if (u->phase_flags.selected_to_move) {
        return ValidationResult::failure("09.02: " + unit_label(a.unit) +
                                         " has already been selected to move this phase");
    }
    return validate_move_type(state, *u, a);
}

void apply_details(GameState& state, Side, const action::StartMove& a, DiceSource& dice, Events& events) {
    if (state.flow.disembarked_move == a.unit) {
        apply_disembarked_move(state, a, dice, events);  // M111 (D-113): 18.04 Tactical Disembark's move
        return;
    }
    if (find_in_reserves(state, a.unit) != nullptr) {
        apply_reserves_move(state, a.unit, events);  // M110 (D-112): it remains stationary in strategic reserves
        return;
    }
    if (find_embarked(state, a.unit) != nullptr) {
        apply_embarked_move(state, a.unit, events);  // M111 (D-113): it stays embarked within its TRANSPORT
        return;
    }
    Unit* u = state.find_unit(a.unit);
    u->phase_flags.selected_to_move = true;  // 09.02: that unit is selected to move
    if (a.move_type == MoveType::RemainStationary) {
        // 09.04: no models are moved; no rules triggered by starting or ending a move.
        // M101 (D-103): 10.07 reads "remained stationary this turn" for a unit with an [INDIRECT FIRE] weapon.
        // M174 (D-187, CN2): or a record that reads it.
        // M210 (D-240): or a unit with a marker rule for its Plasma Warhead ("only if it Remained Stationary this turn").
        if (may_shoot_indirect(state, *u) || any_record(state, &RuleRecord::reads_remained_stationary) ||
            has_target_marker_rule(state, *u)) {
            u->turn_flags.remained_stationary = true;
        }
        events.push_back(event::UnitRemainedStationary{a.unit});
        return;
    }
    begin_move(state, a, dice, events);
}

}  // namespace wh40k::core::detail
