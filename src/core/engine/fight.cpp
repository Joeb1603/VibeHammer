// 12 Fight phase: the Pile In step (12.02), the Fight step's alternation (12.04, D-020) with passing
// (Appendix: Eligible to Fight, but Unable to Fight), units selected to fight (12.04-12.06, melee
// declarations D-021, resolved by the attack flow), the Consolidate step (12.07) and the units an
// Engaging Consolidation forces to fight (12.08). Pile-in and consolidation moves run through the
// movement sub-machine (engine/movement.cpp).

#include <algorithm>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "core/engine/engine.hpp"
#include "core/engine/internal.hpp"
#include "core/model/keywords.hpp"
#include "core/rules/aircraft.hpp"
#include "core/rules/charge.hpp"
#include "core/rules/fight.hpp"
#include "core/rules/random_characteristics.hpp"
#include "core/rules/record_effects.hpp"
#include "core/state/queries.hpp"

namespace wh40k::core::detail {

namespace {


bool has_pile_in_option(const GameState& state, const Unit& u) {
    return eligible_to_pile_in(state, u) && !u.phase_flags.piled_in && !pile_in_target_options(state, u).empty();
}

template <typename Pred>
bool side_has(const GameState& state, Side side, Pred pred) {
    return std::any_of(state.units.begin(), state.units.end(),
                       [&](const Unit& u) { return u.side == side && pred(u); });
}

// 12.02 / 12.07: the player whose turn it is resolves all of their moves first, followed by their
// opponent. `has_option` says whether a unit can make the step's move now.
template <typename Pred>
std::optional<Side> step_side(const GameState& state, Pred has_option) {
    const Side turn = turn_side(state);
    for (const Side s : {turn, opponent(turn)}) {
        if (!state.flow.step_done[side_index(s)] && side_has(state, s, has_option)) return s;
    }
    return std::nullopt;
}

// Once the opponent acts in a Pile In or Consolidate step, the turn player's moves are over.
void note_step_actor(GameState& state, Side side) {
    const Side turn = turn_side(state);
    if (side != turn) state.flow.step_done[side_index(turn)] = true;
}

bool can_select_to_fight(const GameState& state, Side side, FightSubStep sub_step) {
    return side_has(state, side, [&](const Unit& u) {
        return eligible_to_fight(state, u) && (sub_step == FightSubStep::Remaining || is_fights_first_unit(state, u));
    });
}

bool any_fights_first_eligible(const GameState& state) {
    return std::any_of(state.units.begin(), state.units.end(),
                       [&](const Unit& u) { return eligible_to_fight(state, u) && is_fights_first_unit(state, u); });
}

bool any_eligible(const GameState& state, std::optional<Side> side = std::nullopt) {
    return std::any_of(state.units.begin(), state.units.end(), [&](const Unit& u) {
        return (!side || u.side == *side) && eligible_to_fight(state, u);
    });
}

// 12.08 Eligible If: remember every unit that is eligible to fight at some point this phase.
void refresh_fight_eligibility(GameState& state) {
    for (Unit& u : state.units) {
        if (eligible_to_fight(state, u)) u.phase_flags.eligible_to_fight_this_phase = true;
    }
}

void end_fight_step(GameState& state, std::string reason, Events& events) {
    const bool anything = std::any_of(state.units.begin(), state.units.end(),
                                      [](const Unit& u) { return u.phase_flags.eligible_to_fight_this_phase; });
    if (anything) events.push_back(event::FightStepEnded{std::move(reason)});
    state.flow.fight_sequence.reset();
}

std::string side_name(Side s) { return side_label(s); }

void finish_fight(GameState& state) {
    const FightInProgress f = *state.flow.fight;
    const Side side = state.find_unit(f.unit)->side;
    state.flow.fight.reset();
    state.flow.activation.reset();
    if (!f.forced && state.flow.fight_sequence) {
        FightSequence& seq = *state.flow.fight_sequence;
        seq.selecting = opponent(side);  // 12.04: players alternate
        seq.last_pass.reset();
        if (seq.sub_step == FightSubStep::Remaining && any_fights_first_eligible(state)) {
            seq.sub_step = FightSubStep::FightsFirst;  // 12.04; D-020: the alternation continues
        }
    }
    if (state.flow.stage == Stage::Fight) refresh_fight_eligibility(state);
    // D-097: 15.12 Counteroffensive's window, just after the unit has resolved its attacks in the Fight step (its
    // [HAZARDOUS] rolls and their mortal wounds first: the active player's mandatory rules, 01.03.02), even with no
    // attacks made (FAQ Q2). A forced fight (12.08) is the Consolidate step's.
    if (state.flow.stage == Stage::Fight && !f.forced) open_window(state, WindowTiming::AfterAttacks, f.unit);
}

// D-097: 15.12 Counteroffensive's unit while it must be the next unit `side` selects to fight, if it can be selected now
// (eligible, a Fights First unit in that step, a fight type open); otherwise the requirement lapses (nullopt).
std::optional<UnitId> must_fight_next(const GameState& state, Side side) {
    if (!state.flow.fight_sequence || !state.flow.fight_sequence->next_to_fight) return std::nullopt;
    const FightSequence& seq = *state.flow.fight_sequence;
    const Unit* u = state.find_unit(*seq.next_to_fight);
    if (u == nullptr || u->side != side || !eligible_to_fight(state, *u)) return std::nullopt;
    if (seq.sub_step == FightSubStep::FightsFirst && !is_fights_first_unit(state, *u)) return std::nullopt;
    for (const FightType t : {FightType::Normal, FightType::Overrun}) {
        if (!fight_type_problem(state, *u, t)) return u->id;
    }
    return std::nullopt;
}

// D-097: the player of Counteroffensive's unit has made their next selection (or passed): the requirement is over.
void clear_next_to_fight(GameState& state, Side side) {
    if (!state.flow.fight_sequence || !state.flow.fight_sequence->next_to_fight) return;
    const Unit* u = state.find_unit(*state.flow.fight_sequence->next_to_fight);
    if (u == nullptr || u->side == side) state.flow.fight_sequence->next_to_fight.reset();
}

}  // namespace

// Every non-empty subset of the first 10 of `ids` (at most 2^10 - 1), in bit order; D-183: then, with more than 10, each
// further one alone and in a pair with each one before it, so every unit is in a set listed.
std::vector<std::vector<UnitId>> nonempty_subsets(const std::vector<UnitId>& ids) {
    std::vector<std::vector<UnitId>> out;
    const std::size_t n = std::min<std::size_t>(ids.size(), 10);
    for (std::size_t mask = 1; mask < (std::size_t{1} << n); ++mask) {
        std::vector<UnitId> s;
        for (std::size_t i = 0; i < n; ++i) {
            if ((mask >> i) & 1u) s.push_back(ids[i]);
        }
        out.push_back(std::move(s));
    }
    for (std::size_t i = n; i < ids.size(); ++i) {
        out.push_back({ids[i]});
        for (std::size_t j = 0; j < i; ++j) out.push_back({ids[j], ids[i]});
    }
    return out;
}

// ---- stage entry, decisions and automatic progress ----

void on_enter_fight_stage(GameState& state, Events& events) {
    switch (state.flow.stage) {
        case Stage::StartOfFightPhase:
            for (Unit& u : state.units) {
                UnitPhaseFlags& f = u.phase_flags;
                f.piled_in = f.engaged_at_fight_step_start = f.selected_to_fight = false;
                f.eligible_to_fight_this_phase = f.selected_for_overrun = f.forced_to_fight = false;
                f.consolidated = false;
            }
            state.flow.fight_sequence.reset();
            state.flow.fight.reset();
            state.flow.forced_fights.clear();
            break;
        case Stage::PileIn:
        case Stage::Consolidate:
            state.flow.step_done = {false, false};
            break;
        case Stage::Fight:
            for (Unit& u : state.units) {
                u.phase_flags.engaged_at_fight_step_start = !is_destroyed(u) && is_engaged(state, u);
            }
            refresh_fight_eligibility(state);
            report_unreadable_fights_first(state, events);  // M105 (D-107): 24.13 that can't be read, not applied
            // 12.04 Resolve Fights First Combats, starting with the player whose turn it is.
            state.flow.fight_sequence = FightSequence{FightSubStep::FightsFirst, turn_side(state), std::nullopt};
            break;
        default:
            break;
    }
}

std::optional<PendingDecision> fight_stage_decision(const GameState& state) {
    switch (state.flow.stage) {
        case Stage::PileIn:
            if (const auto s = step_side(state, [&](const Unit& u) { return has_pile_in_option(state, u); })) {
                return PendingDecision{*s, decision::PileIn{}};
            }
            return std::nullopt;
        case Stage::Fight: {
            if (!state.flow.fight_sequence) return std::nullopt;
            const FightSequence& seq = *state.flow.fight_sequence;
            if (can_select_to_fight(state, seq.selecting, seq.sub_step)) {
                return PendingDecision{seq.selecting, decision::SelectUnitToFight{}};
            }
            return std::nullopt;  // fight_stage_progress applies 12.04's "if this is not possible"
        }
        case Stage::Consolidate:
            if (const auto s = step_side(state, [&](const Unit& u) { return eligible_to_consolidate(state, u); })) {
                return PendingDecision{*s, decision::Consolidate{}};
            }
            return std::nullopt;
        default:
            return std::nullopt;
    }
}

bool fight_stage_progress(GameState& state, Events& events) {
    if (state.flow.stage != Stage::Fight || !state.flow.fight_sequence) return false;
    FightSequence& seq = *state.flow.fight_sequence;
    const Side s = seq.selecting;
    const Side other = opponent(s);
    const bool other_just_passed = seq.last_pass == other;
    if (seq.sub_step == FightSubStep::FightsFirst) {
        if (!any_fights_first_eligible(state)) {
            seq.sub_step = FightSubStep::Remaining;  // 12.04: this player selects their next unit there
        } else if (other_just_passed) {
            seq.sub_step = FightSubStep::Remaining;  // D-020: a pass can't stall the Fights First step
        } else {
            seq.selecting = other;
        }
        return true;
    }
    if (!any_eligible(state)) {
        end_fight_step(state, "12.04: no units are eligible to fight", events);
    } else if (other_just_passed) {
        end_fight_step(state,
                       "Appendix: " + side_name(other) + " passed and " + side_name(s) +
                           " has no units eligible to fight",
                       events);
    } else {
        seq.selecting = other;
    }
    return true;
}

// ---- 12.02 Pile In ----

std::vector<GameAction> legal_for(const GameState& state, const decision::PileIn&) {
    const Side side = state.pending ? state.pending->side : turn_side(state);
    std::vector<GameAction> out{action::EndPileIns{}};
    for (const Unit& u : state.units) {
        if (u.side != side || !has_pile_in_option(state, u)) continue;
        const std::vector<UnitId> options = pile_in_target_options(state, u);
        if (engaged_for_selection(state, u)) {  // M114 (D-116): 23.02
            out.push_back(action::StartPileIn{u.id, options});
        } else {
            for (auto& s : nonempty_subsets(options)) out.push_back(action::StartPileIn{u.id, std::move(s)});
        }
    }
    append_pile_in_step_stratagems(state, side, out);  // M181 (D-198, F1): "selected to make a pile-in move"
    return out;
}

std::vector<GameAction> legal_for(const GameState& state, const decision::OverrunPileIn& d) {
    const Unit& u = *state.find_unit(d.unit);
    std::vector<GameAction> out;
    const std::vector<UnitId> options = pile_in_target_options(state, u);
    if (engaged_for_selection(state, u)) {  // M114 (D-116): 23.02
        out.push_back(action::StartPileIn{u.id, options});
    } else {
        for (auto& s : nonempty_subsets(options)) out.push_back(action::StartPileIn{u.id, std::move(s)});
    }
    out.push_back(action::SkipPileIn{u.id});
    append_pile_in_step_stratagems(state, u.side, out);  // the review of M181 (D-198, F1): DEVOUT PUSH at 12.06's move
    return out;
}

ValidationResult validate_details(const GameState& state, Side side, const action::StartPileIn& a) {
    const Unit* u = state.find_unit(a.unit);
    if (u == nullptr || u->side != side || is_destroyed(*u)) {
        return ValidationResult::failure("12.02: " + unit_label(a.unit) + " is not a friendly unit on the battlefield");
    }
    if (const auto* d = std::get_if<decision::OverrunPileIn>(&state.pending->kind)) {
        if (a.unit != d->unit) {
            return ValidationResult::failure("12.06: the overrunning unit is " + unit_label(d->unit));
        }
    } else {
        if (auto p = aircraft_move_problem(*u, "pile-in")) return ValidationResult::failure(*p);  // M114 (D-116)
        if (!eligible_to_pile_in(state, *u)) {
            return ValidationResult::failure("12.03: " + unit_label(a.unit) +
                                             " is not eligible to pile in (it is unengaged and did not make a charge "
                                             "move this turn)");
        }
        if (u->phase_flags.piled_in) {
            return ValidationResult::failure("12.02: " + unit_label(a.unit) +
                                             " has already made a pile-in move this step");
        }
    }
    if (auto p = pile_in_targets_problem(state, *u, a.targets)) return ValidationResult::failure(std::move(*p));
    return ValidationResult::success();
}

void apply_details(GameState& state, Side side, const action::StartPileIn& a, DiceSource&, Events& events) {
    const Unit& u = *state.find_unit(a.unit);
    if (!state.flow.fight) {
        note_step_actor(state, side);
        state.flow.activation = Activation{u.id, ActivationKind::Move};  // 01.03: selected to move
    }
    events.push_back(event::PileInStarted{u.id, a.targets});
    events.push_back(event::MoveStarted{u.id, MoveType::PileIn, std::nullopt});
    MoveInProgress mv;
    mv.unit = u.id;
    mv.type = MoveType::PileIn;
    mv.targets = a.targets;  // 12.03 Before Moving
    for (const Model& m : u.models) mv.starts.push_back(ModelStart{m.id, m.position, m.facing_deg});
    state.flow.move = std::move(mv);
}

ValidationResult validate_details(const GameState& state, Side, const action::SkipPileIn& a) {
    const auto& d = std::get<decision::OverrunPileIn>(state.pending->kind);
    if (a.unit != d.unit) return ValidationResult::failure("12.06: the overrunning unit is " + unit_label(d.unit));
    return ValidationResult::success();
}

void apply_details(GameState& state, Side, const action::SkipPileIn& a, DiceSource&, Events&) {
    state.flow.fight->overrun_pile_in_pending = false;  // 12.06: "can make" the additional pile-in move
    // The review of M181 (D-198, F1): a pile-in's distance for the move it skips ends with it.
    end_unit_rule_effects(state, RuleLifetime::FightMove, a.unit);
}

ValidationResult validate_details(const GameState&, Side, const action::EndPileIns&) {
    return ValidationResult::success();
}

void apply_details(GameState& state, Side side, const action::EndPileIns&, DiceSource&, Events&) {
    note_step_actor(state, side);
    state.flow.step_done[side_index(side)] = true;
    // M181 (D-198, F1): a pile-in's distance for a unit that made none ends with its player's pile-ins.
    for (const Unit& u : state.units) {
        if (u.side == side) end_unit_rule_effects(state, RuleLifetime::FightMove, u.id);
    }
}

// ---- 12.04 Fight: select a unit to fight, or pass ----

std::vector<GameAction> legal_for(const GameState& state, const decision::SelectUnitToFight&) {
    const FightSequence& seq = *state.flow.fight_sequence;
    const std::optional<UnitId> must = must_fight_next(state, seq.selecting);  // D-097: 15.12
    std::vector<GameAction> out;
    for (const Unit& u : state.units) {
        if (u.side != seq.selecting || !eligible_to_fight(state, u)) continue;
        if (must && u.id != *must) continue;
        if (seq.sub_step == FightSubStep::FightsFirst && !is_fights_first_unit(state, u)) continue;
        for (const FightType t : {FightType::Normal, FightType::Overrun}) {
            if (!fight_type_problem(state, u, t)) out.push_back(action::SelectToFight{u.id, t});
        }
    }
    if (may_pass_fight(state, seq.selecting)) out.push_back(action::PassFight{});
    return out;
}

std::vector<GameAction> legal_for(const GameState& state, const decision::ForcedFight&) {
    std::vector<GameAction> out;
    for (const UnitId id : state.flow.forced_fights) {
        const Unit& u = *state.find_unit(id);
        if (state.pending && u.side != state.pending->side) continue;  // D-183: another player's (app 05.04.05's) waits
        for (const FightType t : {FightType::Normal, FightType::Overrun}) {
            if (!fight_type_problem(state, u, t)) out.push_back(action::SelectToFight{u.id, t});
        }
    }
    return out;
}

ValidationResult validate_details(const GameState& state, Side side, const action::SelectToFight& a) {
    const Unit* u = state.find_unit(a.unit);
    if (u == nullptr || u->side != side) {
        return ValidationResult::failure("12.04: " + unit_label(a.unit) + " is not a friendly unit");
    }
    if (std::holds_alternative<decision::ForcedFight>(state.pending->kind)) {
        const auto& forced = state.flow.forced_fights;
        if (std::find(forced.begin(), forced.end(), a.unit) == forced.end()) {
            return ValidationResult::failure("12.08: " + unit_label(a.unit) +
                                             " is not one of the units that must now be selected to fight");
        }
    } else if (const std::optional<UnitId> must = must_fight_next(state, side); must && a.unit != *must) {
        return ValidationResult::failure("15.12: Counteroffensive: " + unit_label(*must) + " must be the next unit " +
                                         side_label(side) + " selects to fight");
    } else if (state.flow.fight_sequence->sub_step == FightSubStep::FightsFirst && !is_fights_first_unit(state, *u)) {
        return ValidationResult::failure("12.04: only Fights First units can be selected in the Resolve Fights First "
                                         "Combats step");
    }
    if (auto p = fight_type_problem(state, *u, a.type)) return ValidationResult::failure(std::move(*p));
    return ValidationResult::success();
}

void apply_details(GameState& state, Side, const action::SelectToFight& a, DiceSource&, Events& events) {
    // 12.08: a unit is selected as a forced fight while it is on the forced list (the ForcedFight decision
    // comes before SelectUnitToFight while the list is non-empty). Not read from state.pending: the engine
    // clears it before apply_details runs.
    auto& forced_list = state.flow.forced_fights;
    const auto forced_it = std::find(forced_list.begin(), forced_list.end(), a.unit);
    const bool forced = forced_it != forced_list.end();
    Unit& u = *state.find_unit(a.unit);
    u.phase_flags.selected_to_fight = true;  // 12.04: that unit is selected to fight
    u.phase_flags.eligible_to_fight_this_phase = true;
    if (a.type == FightType::Overrun) u.phase_flags.selected_for_overrun = true;  // 12.03 Eligible If
    if (forced) {
        forced_list.erase(forced_it);
    } else {
        state.flow.fight_sequence->last_pass.reset();
        clear_next_to_fight(state, u.side);  // D-097: 15.12's "next unit you select" is this selection
    }
    state.flow.activation = Activation{u.id, ActivationKind::Fight};  // 01.03
    state.flow.fight = FightInProgress{u.id, a.type, a.type == FightType::Overrun, false, forced};
    events.push_back(event::UnitSelectedToFight{u.id, a.type, forced});
    // M112 (D-114): 15.03 Epic Challenge's window, "just after a friendly CHARACTER unit is selected to fight" (in the
    // Fight step or as a forced fight: its WHEN is the Fight phase).
    // M148 (D-150): with the rules triggered as the unit is selected to fight (a Dark Pact), in 01.03.02's order.
    Trigger selected;
    selected.kind = RecordTrigger::SelectedToFight;
    selected.unit = u.id;
    fire_or_open_window(state, selected, WindowTiming::AfterSelectedToFight, events);
}

ValidationResult validate_details(const GameState& state, Side side, const action::PassFight&) {
    if (!may_pass_fight(state, side)) {
        return ValidationResult::failure("12.04: " + side_label(side) +
                                         " cannot pass while a unit of theirs that is eligible to fight is within 5\" "
                                         "of an enemy unit (Appendix: Eligible to Fight, but Unable to Fight)");
    }
    return ValidationResult::success();
}

void apply_details(GameState& state, Side side, const action::PassFight&, DiceSource&, Events& events) {
    events.push_back(event::FightPassed{side});
    clear_next_to_fight(state, side);  // D-097 (the user's ruling): a pass ends 15.12's requirement
    FightSequence& seq = *state.flow.fight_sequence;
    const Side other = opponent(side);
    if (seq.last_pass == other) {
        end_fight_step(state, "Appendix: both players passed in succession", events);
    } else if (!any_eligible(state, other)) {
        end_fight_step(state,
                       "Appendix: " + side_label(side) + " passed and " + side_label(other) +
                           " has no units eligible to fight",
                       events);
    } else {
        seq.selecting = other;  // the sequence returns to the opponent
        seq.last_pass = side;
    }
}

// ---- a unit selected to fight (12.04-12.06) ----

std::optional<PendingDecision> fight_decision(const GameState& state) {
    const FightInProgress& f = *state.flow.fight;
    const Unit& u = *state.find_unit(f.unit);
    if (f.attacks_started) return std::nullopt;
    if (f.overrun_pile_in_pending) {
        if (eligible_to_pile_in(state, u) && !pile_in_target_options(state, u).empty()) {
            return PendingDecision{u.side, decision::OverrunPileIn{u.id}};  // 12.06
        }
        return std::nullopt;
    }
    // M102 (D-104): the random A of the melee weapons selected waits for its roll, before Select Targets (04.02).
    const bool unrolled = std::any_of(f.random_attacks.begin(), f.random_attacks.end(),
                                      [](const MeleeRandomAttacks& e) { return !e.roll; });
    if (unrolled) return PendingDecision{u.side, decision::RollDice{RollKind::MeleeAttacks, u.id}};
    if (can_make_melee_attacks(state, u)) return PendingDecision{u.side, decision::DeclareMeleeAttacks{u.id}};
    return std::nullopt;
}

void fight_progress(GameState& state, Events& events) {
    FightInProgress& f = *state.flow.fight;
    // M151 (D-153): app 05.04.05: the unit has fought (or can't): its destroyed models still in play are removed.
    if (!state.flow.fighting_dead.empty() && (f.attacks_started || !f.overrun_pile_in_pending)) {
        remove_fighting_dead(state, f.unit, events);
    }
    if (f.attacks_started) {
        finish_fight(state);  // 04.03: its attacks have been resolved
    } else if (f.overrun_pile_in_pending) {
        f.overrun_pile_in_pending = false;  // no pile-in move is possible
    } else {
        events.push_back(event::MeleeAttacksDeclared{f.unit, {}});  // no model can make a melee attack
        finish_fight(state);
    }
}

std::vector<GameAction> legal_for(const GameState& state, const decision::DeclareMeleeAttacks& d) {
    std::vector<GameAction> out{action::Fight{d.unit, {}}};  // template: the declarations are open (D-021)
    // M102 (D-104): a random A is rolled after Select Weapons, before Select Targets: its weapons are selected first.
    const Unit& u = *state.find_unit(d.unit);
    if (state.flow.fight && state.flow.fight->random_attacks.empty()) {
        std::vector<MeleeWeaponChoice> weapons = default_random_attack_weapons(state, u);
        if (!weapons.empty()) out.push_back(action::SelectRandomAttackWeapons{d.unit, std::move(weapons)});
    }
    return out;
}

ValidationResult validate_details(const GameState& state, Side, const action::SelectRandomAttackWeapons& a) {
    const auto& d = std::get<decision::DeclareMeleeAttacks>(state.pending->kind);
    if (a.unit != d.unit) {
        return ValidationResult::failure("04.01: the unit fighting is " + unit_label(d.unit) + ", not " +
                                         unit_label(a.unit));
    }
    if (auto p = random_attack_weapons_problem(state, *state.find_unit(a.unit), a.weapons)) {
        return ValidationResult::failure(std::move(*p));
    }
    return ValidationResult::success();
}

void apply_details(GameState& state, Side, const action::SelectRandomAttackWeapons& a, DiceSource&, Events&) {
    // M102 (D-104): 04.01 for these weapons; their A waits for its roll (fight_decision).
    const Unit& u = *state.find_unit(a.unit);
    for (const MeleeWeaponChoice& c : a.weapons) {
        const Model& m = *find_model(u, c.model);
        const WeaponProfile& p = m.weapons[c.weapon_index].profiles[c.profile_index];
        // M148 (D-150): the A with the records' modifiers of it (D3 with +1: D3+1).
        state.flow.fight->random_attacks.push_back(
            MeleeRandomAttacks{c, record_weapon_attacks(state, u, m, p).value_or(p.attacks), std::nullopt});
    }
}

namespace {
// The dice of the fight's random-A rolls: each its expression's, in order.
std::vector<CharacteristicRoll> melee_rolls_from_faces(const std::vector<MeleeRandomAttacks>& entries,
                                                       const std::vector<int>& faces) {
    std::vector<CharacteristicRoll> out;
    std::size_t next = 0;
    for (const MeleeRandomAttacks& e : entries) {
        const auto n = static_cast<std::size_t>(e.attacks.num_dice);
        if (next + n > faces.size()) throw std::logic_error("D-104: too few dice for the melee random attacks");
        out.push_back(characteristic_from_faces(e.attacks, std::span<const int>(faces).subspan(next, n)));
        next += n;
    }
    if (next != faces.size()) throw std::logic_error("D-104: too many dice for the melee random attacks");
    return out;
}
}  // namespace

int melee_attacks_dice(const GameState& state) {
    int n = 0;
    for (const MeleeRandomAttacks& e : state.flow.fight.value().random_attacks) n += e.attacks.num_dice;
    return n;
}

void make_melee_attacks_roll(GameState& state, DiceSource& dice, Events& events) {
    const FightInProgress& f = state.flow.fight.value();
    const std::vector<int> faces = roll_d6s(dice, melee_attacks_dice(state));
    events.push_back(melee_attacks_roll_result(state, faces));
    after_roll(state, RollKind::MeleeAttacks, f.unit, 0, faces, {}, events);  // D-096: 15.02's window
}

void apply_melee_attacks_roll(GameState& state, const std::vector<int>& faces) {
    FightInProgress& f = state.flow.fight.value();
    const std::vector<CharacteristicRoll> rolls = melee_rolls_from_faces(f.random_attacks, faces);
    for (std::size_t i = 0; i < rolls.size(); ++i) f.random_attacks[i].roll = rolls[i];
}

event::MeleeAttacksRolled melee_attacks_roll_result(const GameState& state, const std::vector<int>& faces) {
    const FightInProgress& f = state.flow.fight.value();
    event::MeleeAttacksRolled e{f.unit, f.random_attacks};
    const std::vector<CharacteristicRoll> rolls = melee_rolls_from_faces(f.random_attacks, faces);
    for (std::size_t i = 0; i < rolls.size(); ++i) e.rolls[i].roll = rolls[i];
    return e;
}

ValidationResult validate_details(const GameState& state, Side, const action::Fight& a) {
    const auto& d = std::get<decision::DeclareMeleeAttacks>(state.pending->kind);
    if (a.unit != d.unit) {
        return ValidationResult::failure("04.02: the unit fighting is " + unit_label(d.unit) + ", not " +
                                         unit_label(a.unit));
    }
    ValidationResult r;
    r.reasons = melee_problems(state, *state.find_unit(a.unit), a.declarations);
    return r;
}

void apply_details(GameState& state, Side, const action::Fight& a, DiceSource&, Events& events) {
    std::vector<WeaponSelection> selections = make_melee_selections(state, a.declarations);
    events.push_back(event::MeleeAttacksDeclared{a.unit, selections});
    report_unreadable_damaged(*state.find_unit(a.unit), events);  // M117 (D-119): 24.39 not applied
    state.flow.fight->attacks_started = true;
    // 24.21 [LANCE] (D-101): the context records whether the unit made a charge move this turn.
    const AttackContext context = fighting_context(*state.find_unit(a.unit));
    if (records_in_play(state)) {
        mark_targeted(state, selections);  // M158 (D-164)
        // M149 (D-151): the stratagems used "just after an enemy unit has selected its targets" (Contemptuous
        // Disregard, Rapid Regeneration) come first; the declared attacks wait for them (as M148's selected to shoot).
        state.flow.deferred_shooting = DeferredShooting{a.unit, context, selections, ShootingType::Normal};
        Trigger targets;
        targets.kind = RecordTrigger::TargetsSelected;
        targets.unit = a.unit;
        note_aimed(state, a.unit, selections, targets);  // M209 (D-239, F2)
        const bool aimed = fire_trigger(state, targets, events);
        if (fire_targeted(state, a.unit, selections, events) || aimed) return;  // M159 (D-165)
        state.flow.deferred_shooting.reset();
    }
    start_attacks(state, a.unit, context, std::move(selections), events);
}

// ---- 12.07 Consolidate ----

std::vector<GameAction> legal_for(const GameState& state, const decision::Consolidate&) {
    const Side side = state.pending ? state.pending->side : turn_side(state);
    std::vector<GameAction> out{action::EndConsolidations{}};
    for (const Unit& u : state.units) {
        if (u.side != side || !eligible_to_consolidate(state, u)) continue;
        const auto mode = consolidation_mode(state, u);
        if (mode == ConsolidationMode::Objective) {
            // M90 (D-091): one action per objective within 3".
            for (const std::size_t o : consolidation_objective_options(state, u)) {
                out.push_back(action::StartConsolidation{u.id, {}, o});
            }
            continue;
        }
        const std::vector<UnitId> options = consolidation_target_options(state, u);
        if (mode == ConsolidationMode::Ongoing) {
            out.push_back(action::StartConsolidation{u.id, options});
        } else {
            for (auto& s : nonempty_subsets(options)) out.push_back(action::StartConsolidation{u.id, std::move(s)});
        }
        // M174b (D-189, MV4): the objective mode regardless (after the mode's own answers).
        if (objective_mode_regardless(state, u)) {
            for (const std::size_t o : consolidation_objective_options(state, u)) {
                out.push_back(action::StartConsolidation{u.id, {}, o});
            }
        }
    }
    if (records_in_play(state)) {
        // M150 (D-152): a Normal move instead of the consolidation move (Overrun), then the stratagems used "just before
        // a unit Consolidates".
        for (const Unit& u : state.units) {
            if (u.side == side && !normal_move_instead_problem(state, u)) {
                action::StartConsolidation a{u.id, {}, std::nullopt};
                a.normal_move = true;
                out.push_back(std::move(a));
            }
        }
        append_consolidate_step_stratagems(state, side, out);
    }
    return out;
}

ValidationResult validate_details(const GameState& state, Side side, const action::StartConsolidation& a) {
    const Unit* u = state.find_unit(a.unit);
    if (u == nullptr || u->side != side || is_destroyed(*u)) {
        return ValidationResult::failure("12.07: " + unit_label(a.unit) + " is not a friendly unit on the battlefield");
    }
    if (u->phase_flags.consolidated) {
        return ValidationResult::failure("12.07: " + unit_label(a.unit) +
                                         " has already made a consolidation move this step");
    }
    if (!u->phase_flags.eligible_to_fight_this_phase) {
        return ValidationResult::failure("12.08: " + unit_label(a.unit) + " was not eligible to fight this phase");
    }
    if (auto p = aircraft_move_problem(*u, "consolidation")) return ValidationResult::failure(*p);  // M114 (D-116)
    if (a.normal_move) {  // M150 (D-152)
        if (!a.targets.empty() || a.objective) {
            return ValidationResult::failure("12.08 (D-152): a Normal move instead of a consolidation selects no enemy "
                                             "unit or objective");
        }
        if (auto p = normal_move_instead_problem(state, *u)) return ValidationResult::failure(std::move(*p));
        return ValidationResult::success();
    }
    if (auto p = consolidation_choice_problem(state, *u, a.targets, a.objective)) {
        return ValidationResult::failure(std::move(*p));
    }
    return ValidationResult::success();
}

void apply_details(GameState& state, Side side, const action::StartConsolidation& a, DiceSource&, Events& events) {
    note_step_actor(state, side);
    if (a.normal_move) {
        // M150 (D-152): instead of making that consolidation move, a Normal move of up to X" (Overrun's 6").
        const std::optional<RecordConsolidation> c = record_consolidation(state, *state.find_unit(a.unit));
        begin_rule_move(state, a.unit, c.value().normal_move_in, true, events);
        return;
    }
    const Unit& u = *state.find_unit(a.unit);
    // 12.08: the first mode that applies. M174b (D-189, MV4): or the objective mode a rule lets it select regardless.
    const bool regardless = a.objective && objective_mode_regardless(state, u);
    const ConsolidationMode mode = regardless ? ConsolidationMode::Objective : *consolidation_mode(state, u);
    state.flow.activation = Activation{u.id, ActivationKind::Move};
    std::string objective_name;
    if (a.objective && state.mission) objective_name = state.mission->objectives[*a.objective].name;
    events.push_back(event::ConsolidationStarted{u.id, mode, a.targets, a.objective, objective_name});
    events.push_back(event::MoveStarted{u.id, MoveType::Consolidation, std::nullopt});
    MoveInProgress mv;
    mv.unit = u.id;
    mv.type = MoveType::Consolidation;
    mv.targets = a.targets;
    mv.consolidation_mode = mode;
    mv.objective = a.objective;  // M90 (D-091): Objective Consolidation only
    mv.objective_regardless = regardless;  // M174b (D-189, MV4)
    for (const Model& m : u.models) mv.starts.push_back(ModelStart{m.id, m.position, m.facing_deg});
    state.flow.move = std::move(mv);
}

ValidationResult validate_details(const GameState&, Side, const action::EndConsolidations&) {
    return ValidationResult::success();
}

void apply_details(GameState& state, Side side, const action::EndConsolidations&, DiceSource&, Events&) {
    note_step_actor(state, side);
    state.flow.step_done[side_index(side)] = true;
    for (const Unit& u : state.units) {  // M181 (D-198, F1): as its pile-ins'
        if (u.side == side) end_unit_rule_effects(state, RuleLifetime::FightMove, u.id);
    }
}

// M150 (D-152): why `u` can't make a Normal move instead of its consolidation move now, or nullopt: it is about to
// consolidate (12.07), a record in force allows it (Overrun's), within its aura ("within Synapse Range of your army"),
// unengaged and able to make a Normal move (09.05, app 09.05.01).
std::optional<std::string> normal_move_instead_problem(const GameState& state, const Unit& u) {
    const std::string who = unit_label(u.id);
    const std::optional<RecordConsolidation> c = record_consolidation(state, u);
    if (!c || c->normal_move_in == 0) return "12.08 (D-152): no rule lets " + who + " make a Normal move instead";
    if (!eligible_to_consolidate(state, u)) return "12.07: " + who + " is not eligible to consolidate";
    if (!c->normal_move_in_aura.empty() && !in_rule_aura(state, u.side, c->normal_move_in_aura, u)) {
        return "12.08 (D-152): " + who + " is not within " + c->normal_move_in_aura + " Range of its army";
    }
    if (auto p = rule_move_problem(state, u)) return p;
    return std::nullopt;
}

void rule_move_instead_of_consolidation(GameState& state, UnitId unit, Events&) {
    Unit& u = *state.find_unit(unit);
    u.phase_flags.consolidated = true;  // 12.07: the unit has resolved its consolidation this step
    if (state.flow.stage == Stage::Fight) refresh_fight_eligibility(state);
}

// ---- 12.08 forced fights ----

bool drop_impossible_forced_fights(GameState& state, Events& events) {
    bool dropped = false;
    const std::vector<UnitId> forced = state.flow.forced_fights;
    for (const UnitId id : forced) {
        const Unit* u = state.find_unit(id);
        if (u != nullptr && !is_destroyed(*u) &&
            (!fight_type_problem(state, *u, FightType::Normal) || !fight_type_problem(state, *u, FightType::Overrun))) {
            continue;
        }
        std::erase(state.flow.forced_fights, id);
        remove_fighting_dead(state, id, events);  // app 05.04.05: a destroyed model kept in play for this fight
        dropped = true;
    }
    return dropped;
}

std::optional<PendingDecision> forced_fight_decision(const GameState& state) {
    const Unit& u = *state.find_unit(state.flow.forced_fights.front());
    return PendingDecision{u.side, decision::ForcedFight{}};  // "your opponent must select each of those units"
}

// ---- pile-in and consolidation moves that ended (called by the movement sub-machine) ----

void fight_move_not_made(GameState& state, const MoveInProgress& mv) {
    // M181 (D-198, F1, the review of M181): its random distance ends with it, as at a commit, and the unit can't be
    // selected for that move again this step (D-018's "the same roll": no second roll), but nothing happens After
    // Moving (no Engaging Consolidation's forced fights: the move was not made).
    end_unit_rule_effects(state, RuleLifetime::FightMove, mv.unit);
    Unit& u = *state.find_unit(mv.unit);
    if (mv.type == MoveType::PileIn) {
        if (state.flow.fight && state.flow.fight->unit == u.id && state.flow.fight->overrun_pile_in_pending) {
            state.flow.fight->overrun_pile_in_pending = false;  // 12.06: as SkipPileIn
        } else {
            u.phase_flags.piled_in = true;
        }
    } else {
        u.phase_flags.consolidated = true;
    }
    if (state.flow.stage == Stage::Fight) refresh_fight_eligibility(state);
}

void fight_move_committed(GameState& state, const MoveInProgress& mv, Events& events) {
    // M181 (D-198, F1): "can move up to D3+3\"" for that move: its distance ends with it.
    end_unit_rule_effects(state, RuleLifetime::FightMove, mv.unit);
    Unit& u = *state.find_unit(mv.unit);
    if (mv.type == MoveType::PileIn) {
        if (state.flow.fight && state.flow.fight->unit == u.id && state.flow.fight->overrun_pile_in_pending) {
            state.flow.fight->overrun_pile_in_pending = false;  // 12.06: the additional pile-in move
        } else {
            u.phase_flags.piled_in = true;  // 12.02: one pile-in move per unit this step
        }
    } else if (mv.type == MoveType::Consolidation) {
        u.phase_flags.consolidated = true;
        if (mv.consolidation_mode == ConsolidationMode::Engaging) {
            // 12.08 Engaging Consolidation After Moving: each engaged enemy unit that has not been selected to
            // fight this phase becomes eligible to fight and must be selected to fight, one at a time.
            std::vector<UnitId> forced;
            for (const UnitId e : engaged_enemy_units(state, u)) {
                Unit& enemy = *state.find_unit(e);
                if (enemy.phase_flags.selected_to_fight) continue;
                enemy.phase_flags.forced_to_fight = true;
                enemy.phase_flags.eligible_to_fight_this_phase = true;
                forced.push_back(e);
            }
            if (!forced.empty()) {
                events.push_back(event::UnitsForcedToFight{forced});
                state.flow.forced_fights.insert(state.flow.forced_fights.end(), forced.begin(), forced.end());
            }
        }
    }
    if (state.flow.stage == Stage::Fight) refresh_fight_eligibility(state);
}

}  // namespace wh40k::core::detail
