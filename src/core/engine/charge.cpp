// 11.02 Charge: declare a charge, make the charge roll, then select charge targets and make the charge
// move (11.04, run by the movement sub-machine) or make no charge move. D-018 covers reverted moves.

#include <algorithm>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "core/dice/dice.hpp"
#include "core/engine/engine.hpp"
#include "core/engine/internal.hpp"
#include "core/model/keywords.hpp"
#include "core/rules/aircraft.hpp"
#include "core/rules/charge.hpp"
#include "core/rules/flying.hpp"
#include "core/rules/record_effects.hpp"
#include "core/state/queries.hpp"

namespace wh40k::core::detail {

namespace {

const ChargeInProgress& charge_of(const GameState& state) {
    if (!state.flow.charge) {
        throw std::logic_error("charge: no charge in progress");
    }
    return *state.flow.charge;
}

// M166 (D-172): the unit [HARPOONED] was used on in the charge in progress, if any.
std::optional<UnitId> harpooned_unit(const GameState& state) {
    return state.flow.charge ? state.flow.charge->harpooned : std::nullopt;
}
constexpr int kHarpoonBonus = 2;

int charge_roll_of(const Unit& u) {
    if (!u.phase_flags.charge_roll) {
        throw std::logic_error("charge: the unit has no charge roll");
    }
    return *u.phase_flags.charge_roll;
}

}  // namespace

void resolve_charge(GameState& state, bool charge_move_made, std::string reason, Events& events) {
    const UnitId unit = charge_of(state).unit;
    events.push_back(event::ChargeResolved{unit, charge_move_made, std::move(reason)});
    state.flow.charge.reset();
    state.flow.activation.reset();
}

std::optional<PendingDecision> charge_decision(const GameState& state) {
    const ChargeInProgress& c = charge_of(state);
    const Unit& u = *state.find_unit(c.unit);
    if (!c.take_to_the_skies && !u.phase_flags.charge_roll && can_fly(u)) {
        // M113 (D-115): 21.03 / FAQ Q57: a FLYING unit declares whether it takes to the skies before its charge roll
        // (a heroic charge too, own decision).
        return PendingDecision{u.side, decision::TakeToTheSkies{c.unit, MoveType::Charge}};
    }
    if (!u.phase_flags.charge_roll) {
        return PendingDecision{u.side, decision::RollDice{RollKind::Charge, c.unit}};  // D-095: 11.02 Make Charge Roll
    }
    return PendingDecision{u.side, decision::SelectChargeTargets{c.unit}};
}

// D-097 (M96): the Heroic Intervention mode of the charge in progress, if any.
std::optional<StratagemMode> heroic_of(const GameState& state) {
    return state.flow.charge ? state.flow.charge->heroic : std::nullopt;
}

// D-097: 15.11 Into the Fray: "if the result is greater than 6 (after modifiers), change it to 6".
int into_the_fray(const GameState& state, int total) {
    return heroic_of(state) == StratagemMode::IntoTheFray ? std::min(total, 6) : total;
}

// The charge move's maximum distance. M113 (D-115): 21.03 / FAQ Q59: a FLYING unit taking to the skies subtracts 2" from
// it (24.17 Hover: nothing), after Into the Fray's change to the roll (own decision on the order), never below 0.
int charge_distance(const GameState& state, int total) {
    int distance = into_the_fray(state, total);
    if (state.flow.charge && state.flow.charge->take_to_the_skies.value_or(false)) {
        if (const Unit* u = state.find_unit(state.flow.charge->unit); u != nullptr && !has_hover(*u)) {
            distance = std::max(0, distance - 2);
        }
    }
    return distance;
}

// The roll's event: the eligible targets at its distance, Into the Fray's change and taking to the skies' (D-115).
event::ChargeRolled charge_rolled(const GameState& state, const Unit& u, const TwoD6& roll) {
    const int capped = into_the_fray(state, roll.total());
    const int distance = charge_distance(state, roll.total());
    return event::ChargeRolled{u.id, roll, eligible_charge_targets(state, u, distance, heroic_of(state)),
                               capped != roll.total() ? std::optional<int>(capped) : std::nullopt,
                               distance != capped ? std::optional<int>(distance) : std::nullopt};
}

// D-095 (M94): 11.02 Make Charge Roll, for the charge in progress: the maximum distance of the charge move. With no
// charge target within it (11.04 Before Moving), the charge fails at once.
void make_charge_roll(GameState& state, DiceSource& dice, Events& events) {
    const Unit& u = *state.find_unit(charge_of(state).unit);
    const TwoD6 roll = roll_2d6(dice);
    events.push_back(charge_rolled(state, u, roll));
    // D-096: then 15.02's window, if any; the roll stands once it closes.
    after_roll(state, RollKind::Charge, u.id, 0, {roll.dice[0], roll.dice[1]}, {}, events);
}

namespace {

// M150 (D-152): with a record's charge-roll modifier, the targets that can be selected: every unit within the widest
// roll, each set checked with its own roll (charge_roll_for). Without one, eligible_charge_targets at the roll.
std::vector<std::vector<UnitId>> charge_target_sets(const GameState& state, const Unit& u) {
    const int roll = charge_roll_of(u);
    const std::optional<StratagemMode> heroic = heroic_of(state);
    std::vector<UnitId> enemies;
    if (records_in_play(state)) {
        for (const Unit& e : state.units) {
            if (e.side != u.side && !is_destroyed(e)) enemies.push_back(e.id);
        }
    }
    // M160 (D-166, M1): a modifier for every Charge roll too (an untargeted one, "-2": the widest may be the roll itself).
    const std::optional<UnitId> harpooned = harpooned_unit(state);
    const bool modified = harpooned || (!enemies.empty() && !record_charge_modifiers(state, u, enemies).empty());
    // M163 (D-169, Codex on PR 120): the bound of every set, no target's penalty in it (Siegecraft narrows only the sets
    // that select its unit, checked below).
    const int widest = modified ? std::max(roll, charge_roll_for(state, u, enemies, true)) : roll;
    std::vector<std::vector<UnitId>> out = nonempty_subsets(eligible_charge_targets(state, u, widest, heroic));
    if (const std::optional<RuleBlockRef> ref = charge_of(state).target_rule) {
        // M168 (D-174): a Charge roll re-rolled "that targets" units of a filter: each set includes one (Raider's Due).
        const auto& x = std::get<RecordReroll>(record_block(state, *ref));
        std::erase_if(out, [&](const std::vector<UnitId>& set) {
            return std::none_of(set.begin(), set.end(), [&](UnitId t) {
                const Unit* e = state.find_unit(t);
                return e != nullptr && record_unit_matches(state, *x.charge_target, u.side, *e);
            });
        });
    }
    if (!modified) return out;
    // M166 (D-172): [HARPOONED]: the charge move must end engaged with that unit, so it is in every set (11.04 After
    // Moving then requires it).
    if (harpooned) {
        std::erase_if(out, [&](const std::vector<UnitId>& set) {
            return std::find(set.begin(), set.end(), *harpooned) == set.end();
        });
    }
    std::erase_if(out, [&](const std::vector<UnitId>& set) {
        const std::vector<UnitId> reach = eligible_charge_targets(state, u, charge_roll_for(state, u, set), heroic);
        return std::any_of(set.begin(), set.end(),
                           [&reach](UnitId t) { return std::find(reach.begin(), reach.end(), t) == reach.end(); });
    });
    return out;
}

}  // namespace

int charge_roll_for(const GameState& state, const Unit& u, const std::vector<UnitId>& targets, bool widest) {
    const int roll = charge_roll_of(u);
    // M166 (D-172): [HARPOONED]'s +2 to the charge rolls of the unit this phase.
    const int harpoon = harpooned_unit(state) && state.flow.charge->unit == u.id ? kHarpoonBonus : 0;
    const int bonus = record_charge_bonus(state, u, targets, widest) + harpoon;
    if (bonus == 0) return roll;
    // 02.02.01: a charge roll is never greater than 12; 15.11 Into the Fray's 6 (own decision: on the roll as it stands).
    return into_the_fray(state, std::clamp(roll + bonus, 0, 12));
}

event::ChargeRolled charge_roll_result(const GameState& state, UnitId unit, const std::vector<int>& faces) {
    return charge_rolled(state, *state.find_unit(unit), TwoD6{{faces.at(0), faces.at(1)}});
}

// D-096: the charge roll as it stands once its window closes (M94's consequence): the maximum distance of the charge
// move; with no charge target within it, the charge fails.
void apply_charge_roll(GameState& state, const std::vector<int>& faces, Events& events) {
    Unit& u = *state.find_unit(charge_of(state).unit);
    const int total = charge_distance(state, faces.at(0) + faces.at(1));
    u.phase_flags.charge_roll = total;
    const std::optional<StratagemMode> heroic = heroic_of(state);
    // M160 (D-166, M1): with a record's modifier the targets are charge_target_sets' alone (it may reduce the roll).
    std::vector<UnitId> enemies;
    if (records_in_play(state)) {
        for (const Unit& e : state.units) {
            if (e.side != u.side && !is_destroyed(e)) enemies.push_back(e.id);
        }
    }
    const bool modified = harpooned_unit(state) || charge_of(state).target_rule ||  // M168 (D-174)
                          (!enemies.empty() && !record_charge_modifiers(state, u, enemies).empty());
    if (!modified && !eligible_charge_targets(state, u, total, heroic).empty()) return;
    if (!charge_target_sets(state, u).empty()) return;  // M150 (D-152): within reach with a record's modifier
    // 11.02 Attempt Charge: no charge move is possible without a charge target (11.04 Before Moving). D-097: a heroic
    // charge's mode narrows the targets (15.11).
    const std::string roll = "the charge roll (" + std::to_string(total) + "\")";
    std::string reason;
    if (const std::optional<UnitId> h = harpooned_unit(state)) {
        // M166 (D-172): the charge move must end engaged with the harpooned unit.
        reason = "D-172: [HARPOONED]: " + unit_label(*h) + " is not within 12\" and within the charge roll (" +
                 std::to_string(std::min(12, total + kHarpoonBonus)) + "\") of " + unit_label(u.id) + "; the charge fails";
    } else if (heroic == StratagemMode::LeapToDefend) {
        reason = "15.11: Leap to Defend: no enemy unit that made a charge move this phase is within 12\" and within " +
                 roll + " of " + unit_label(u.id) + "; the charge fails";
    } else if (heroic == StratagemMode::IntoTheFray) {
        reason = "15.11: Into the Fray: no enemy unit is within 6\" and within " + roll + " of " + unit_label(u.id) +
                 "; the charge fails";
    } else {
        reason = "11.02: no enemy unit is within 12\" and within " + roll + " of " + unit_label(u.id) +
                 "; the charge fails";
    }
    resolve_charge(state, false, std::move(reason), events);
}

// ---- 11.02 Charge: declare a charge, or end the step ----

std::vector<GameAction> legal_for(const GameState& state, const decision::Charge&) {
    std::vector<GameAction> out{action::EndChargeStep{}};  // 11.02: charging is optional
    const Side side = state.pending ? state.pending->side : turn_side(state);
    for (const Unit& u : state.units) {
        if (u.side == side && !declare_charge_problem(state, u)) {
            out.push_back(action::DeclareCharge{u.id});
            // M166 (D-172): or using [HARPOONED] on an enemy unit it hit (none without such a weapon's hit this turn).
            for (const UnitId t : harpoon_targets(state, u)) out.push_back(action::DeclareCharge{u.id, t});
        }
    }
    return out;
}

ValidationResult validate_details(const GameState& state, Side side, const action::DeclareCharge& a) {
    const Unit* u = state.find_unit(a.unit);
    if (u == nullptr) {
        return ValidationResult::failure("11.02: " + unit_label(a.unit) + " does not exist");
    }
    if (u->side != side) {
        return ValidationResult::failure("11.02: " + unit_label(a.unit) + " is not a friendly unit");
    }
    if (auto problem = declare_charge_problem(state, *u)) {
        return ValidationResult::failure(std::move(*problem));
    }
    if (a.harpooned) {
        if (auto problem = harpoon_problem(state, *u, *a.harpooned)) return ValidationResult::failure(std::move(*problem));
    }
    return ValidationResult::success();
}

void declare_charge(GameState& state, UnitId unit, std::optional<StratagemMode> heroic, Events& events,
                    std::optional<UnitId> harpooned) {
    Unit& u = *state.find_unit(unit);
    u.phase_flags.declared_charge = true;  // 11.02 Declare Charge
    events.push_back(event::ChargeDeclared{u.id});
    state.flow.activation = Activation{u.id, ActivationKind::Move};  // 01.03: selected to move
    state.flow.charge = ChargeInProgress{u.id, heroic};
    state.flow.charge->harpooned = harpooned;  // M166 (D-172)
    // D-095 (M94): 11.02 Make Charge Roll waits for the charging unit's player (charge_decision, make_charge_roll).
    // M159 (D-165, T6): "each time a unit declares a charge": its rules resolve before the Charge roll (01.03.02).
    if (trigger_in_play(state, RecordTrigger::DeclaresCharge)) {
        Trigger t;
        t.kind = RecordTrigger::DeclaresCharge;
        t.unit = unit;
        (void)fire_trigger(state, t, events);
    }
}

void apply_details(GameState& state, Side, const action::DeclareCharge& a, DiceSource&, Events& events) {
    declare_charge(state, a.unit, std::nullopt, events, a.harpooned);
}

ValidationResult validate_details(const GameState&, Side, const action::EndChargeStep&) {
    return ValidationResult::success();
}

void apply_details(GameState& state, Side, const action::EndChargeStep&, DiceSource& dice, Events& events) {
    next_stage(state, dice, events);  // 11.03 End of Charge Phase
}

// ---- 11.04 Before Moving: select charge targets, or make no charge move ----

std::vector<GameAction> legal_for(const GameState& state, const decision::SelectChargeTargets& d) {
    const Unit& u = *state.find_unit(d.unit);
    std::vector<GameAction> out;
    for (auto& targets : charge_target_sets(state, u)) out.push_back(action::StartChargeMove{d.unit, std::move(targets)});
    out.push_back(action::SkipChargeMove{d.unit});
    return out;
}

ValidationResult validate_details(const GameState& state, Side, const action::StartChargeMove& a) {
    const auto& d = std::get<decision::SelectChargeTargets>(state.pending->kind);
    if (a.unit != d.unit) {
        return ValidationResult::failure("11.04: the charge being resolved is " + unit_label(d.unit) + "'s, not " +
                                         unit_label(a.unit) + "'s");
    }
    if (a.targets.empty()) {
        return ValidationResult::failure("11.04: select one or more enemy units as charge targets");
    }
    const Unit& u = *state.find_unit(d.unit);
    const int roll = charge_roll_for(state, u, a.targets);  // M150 (D-152): with a record's modifier for these targets
    const std::optional<StratagemMode> heroic = heroic_of(state);
    const std::vector<UnitId> eligible = eligible_charge_targets(state, u, roll, heroic);
    ValidationResult r;
    if (const std::optional<UnitId> h = harpooned_unit(state);
        h && std::find(a.targets.begin(), a.targets.end(), *h) == a.targets.end()) {
        r.reasons.push_back("D-172: [HARPOONED]: " + unit_label(d.unit) + " must end this charge move engaged with " +
                            unit_label(*h) + ", so it is a charge target (11.04)");
    }
    if (const std::optional<RuleBlockRef> ref = charge_of(state).target_rule) {
        // M168 (D-174): the Charge roll was re-rolled for a charge "that targets" units of the block's filter.
        const auto& x = std::get<RecordReroll>(record_block(state, *ref));
        if (std::none_of(a.targets.begin(), a.targets.end(), [&](UnitId t) {
                const Unit* e = state.find_unit(t);
                return e != nullptr && record_unit_matches(state, *x.charge_target, u.side, *e);
            })) {
            r.reasons.push_back("D-174: " + record_name(state, ref->record) + " re-rolled this Charge roll, so a charge "
                                "target is one of the units it names");
        }
    }
    for (std::size_t i = 0; i < a.targets.size(); ++i) {
        const UnitId t = a.targets[i];
        if (std::find(a.targets.begin(), a.targets.begin() + static_cast<std::ptrdiff_t>(i), t) !=
            a.targets.begin() + static_cast<std::ptrdiff_t>(i)) {
            r.reasons.push_back("11.04: " + unit_label(t) + " is selected as a charge target more than once");
        } else if (std::find(eligible.begin(), eligible.end(), t) == eligible.end()) {
            const Unit* target = state.find_unit(t);
            if (target != nullptr && target->side != u.side && !may_select_as_charge_target(u, *target)) {
                // M114 (D-116): 23.04.
                r.reasons.push_back("23.04: only FLYING units can select AIRCRAFT units as a charge target (" +
                                    unit_label(t) + " is an AIRCRAFT unit; " + unit_label(d.unit) + " can't FLY)");
            } else if (heroic == StratagemMode::LeapToDefend) {
                r.reasons.push_back("15.11: Leap to Defend: " + unit_label(t) + " is not an enemy unit that made a "
                                    "charge move this phase, within the charge roll (" + std::to_string(roll) +
                                    "\") of " + unit_label(d.unit));
            } else if (heroic == StratagemMode::IntoTheFray) {
                r.reasons.push_back("15.11: Into the Fray: " + unit_label(t) + " is not an enemy unit within 6\" and "
                                    "within the charge roll (" + std::to_string(roll) + "\") of " + unit_label(d.unit));
            } else {
                r.reasons.push_back("11.04: " + unit_label(t) + " is not an enemy unit within 12\" and within the "
                                    "charge roll (" + std::to_string(roll) + "\") of " + unit_label(d.unit));
            }
        }
    }
    return r;
}

void apply_details(GameState& state, Side, const action::StartChargeMove& a, DiceSource&, Events& events) {
    const Unit& u = *state.find_unit(a.unit);
    events.push_back(event::ChargeTargetsSelected{u.id, a.targets});
    events.push_back(event::MoveStarted{u.id, MoveType::Charge, std::nullopt});
    MoveInProgress mv;
    mv.unit = u.id;
    mv.type = MoveType::Charge;
    mv.targets = a.targets;  // until the end of this move, each is a charge target (11.04)
    mv.take_to_the_skies = charge_of(state).take_to_the_skies;  // M113 (D-115): the charge's declaration (21.03)
    for (const Model& m : u.models) {
        mv.starts.push_back(ModelStart{m.id, m.position, m.facing_deg});
    }
    state.flow.move = std::move(mv);
    // M174 (D-187, TG1): "when an enemy unit selects charge targets": its rules and stratagems resolve before the move.
    if (trigger_in_play(state, RecordTrigger::SelectsChargeTargets)) {
        Trigger t;
        t.kind = RecordTrigger::SelectsChargeTargets;
        t.unit = a.unit;
        (void)fire_trigger(state, t, events);
    }
}

ValidationResult validate_details(const GameState& state, Side, const action::SkipChargeMove& a) {
    const auto& d = std::get<decision::SelectChargeTargets>(state.pending->kind);
    if (a.unit != d.unit) {
        return ValidationResult::failure("11.02: the charge being resolved is " + unit_label(d.unit) + "'s, not " +
                                         unit_label(a.unit) + "'s");
    }
    return ValidationResult::success();
}

void apply_details(GameState& state, Side, const action::SkipChargeMove& a, DiceSource&, Events& events) {
    // 11.02 Attempt Charge: the unit does not make a charge move; the charge is resolved.
    resolve_charge(state, false, "11.02: " + unit_label(a.unit) + " does not make a charge move; the charge fails",
                   events);
}

}  // namespace wh40k::core::detail
