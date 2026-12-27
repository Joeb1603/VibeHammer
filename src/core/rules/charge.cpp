#include "core/rules/charge.hpp"
#include "core/rules/aircraft.hpp"
#include "core/rules/unit_actions.hpp"

#include <algorithm>
#include <cmath>

#include "core/geometry/closest.hpp"
#include "core/geometry/distance.hpp"
#include "core/geometry/units.hpp"
#include "core/model/keywords.hpp"
#include "core/rules/core_abilities.hpp"
#include "core/rules/flying.hpp"
#include "core/rules/record_effects.hpp"
#include "core/state/queries.hpp"

namespace wh40k::core {

namespace {

std::string unit_label(UnitId id) { return "unit " + std::to_string(id.v); }


bool contains(std::span<const UnitId> ids, UnitId id) { return std::find(ids.begin(), ids.end(), id) != ids.end(); }

// The unit's charge in progress; nullptr when it has none.
const ChargeInProgress* charge_in_progress(const GameState& state, const Unit& unit) {
    return state.flow.charge && state.flow.charge->unit == unit.id ? &*state.flow.charge : nullptr;
}

// What is added to its Charge roll for a charge at `targets`: a record's modifier (D-152) and [HARPOONED]'s (D-172).
int charge_bonus_at(const GameState& state, const Unit& unit, const std::vector<UnitId>& targets) {
    const ChargeInProgress* c = charge_in_progress(state, unit);
    return record_charge_bonus(state, unit, targets) + (c != nullptr && c->harpooned ? kHarpoonBonus : 0);
}

// The charge's distance in inches with the bonus its targets give (02.02.01: never more than 12; Into the Fray, 15.11: 6),
// as the engine adds it to a roll that already has Into the Fray's change and 21.03's 2" in it.
int with_charge_bonus(int roll, int bonus, bool into_the_fray) {
    return bonus == 0 ? roll : std::clamp(roll + bonus, 0, into_the_fray ? 6 : 12);
}

}  // namespace

std::optional<int> charge_roll_needed(const GameState& state, const Unit& unit, const std::vector<UnitId>& targets) {
    float gap = 0.0f;  // the farthest target's
    for (const UnitId id : targets) {
        const Unit* target = state.find_unit(id);
        const std::optional<float> d = target != nullptr ? unit_distance(unit, *target) : std::nullopt;
        if (!d) return std::nullopt;
        gap = std::max(gap, *d);
    }
    if (targets.empty()) return std::nullopt;
    const ChargeInProgress* c = charge_in_progress(state, unit);
    const bool fray = c != nullptr && c->heroic == StratagemMode::IntoTheFray;
    const int skies = c != nullptr && c->take_to_the_skies.value_or(false) && !has_hover(unit) ? 2 : 0;  // 21.03, 24.17
    const int bonus = charge_bonus_at(state, unit, targets);
    // In the engine's order: Into the Fray's 6, 21.03's 2", the bonus. A cap can't be undone from the distance alone, so
    // each total is tried.
    for (int total = 2; total <= 12; ++total) {
        const int distance = with_charge_bonus(std::max(0, (fray ? std::min(total, 6) : total) - skies), bonus, fray);
        if (within(gap, inches_to_mm(static_cast<float>(distance)))) return total;
    }
    return 13;  // no roll reaches it
}

std::optional<int> charge_reach_in(const GameState& state, const Unit& unit, const std::vector<UnitId>& targets) {
    if (!unit.phase_flags.charge_roll) return std::nullopt;
    const ChargeInProgress* c = charge_in_progress(state, unit);
    // Into the Fray's change and 21.03's 2" are in the recorded roll already.
    return with_charge_bonus(*unit.phase_flags.charge_roll, charge_bonus_at(state, unit, targets),
                             c != nullptr && c->heroic == StratagemMode::IntoTheFray);
}

std::optional<std::string> declare_charge_problem(const GameState& state, const Unit& unit) {
    const std::string who = unit_label(unit.id);
    if (is_destroyed(unit)) {
        return "11.02: " + who + " is not on the battlefield";
    }
    if (unit.phase_flags.declared_charge) {
        return "11.02: " + who + " has already declared a charge this phase";
    }
    if (is_aircraft(unit)) {  // M114 (D-116)
        return "23.04: " + who + " is an AIRCRAFT unit and is not eligible to declare a charge";
    }
    if (is_engaged(state, unit)) {
        return "11.02: " + who + " is engaged and cannot declare a charge";
    }
    // M150 (D-152): unless a record makes it eligible to declare a charge in a turn in which it Advanced or Fell Back
    // (Eager for Vengeance).
    if (unit.turn_flags.advanced && !record_eligible_after(state, unit, true, MoveType::Advance)) {
        return "11.02: " + who + " made an advance move this turn and cannot declare a charge";
    }
    if (unit.turn_flags.fell_back && !record_eligible_after(state, unit, true, MoveType::FallBack)) {
        return "11.02: " + who + " made a fall-back move this turn and cannot declare a charge";
    }
    if (record_ineligible(state, unit, true)) {  // M161 (D-167, G4)
        return "11.02 (D-167): " + who + " is not eligible to declare a charge (a rule)";
    }
    if (action_bars_charge(unit)) {  // M108 (D-110)
        return "16.01: " + who + " started an action this turn and is not eligible to declare a charge";
    }
    if (unit.turn_flags.cannot_charge) {  // M111 (D-113): 18.04 Rapid / Combat, 18.05 After Moving
        return "18.04: " + who + " disembarked this turn (a Rapid, Combat or emergency disembark) and is not eligible to "
               "declare a charge until the end of the turn";
    }
    for (const Unit& other : state.units) {
        if (other.side == unit.side || is_destroyed(other)) {
            continue;
        }
        if (const auto d = unit_distance(unit, other); d && within(*d, inches_to_mm(kChargeRangeInches))) {
            return std::nullopt;
        }
    }
    return "11.02: " + who + " is not within 12\" of any enemy unit";
}

std::optional<std::string> harpoon_problem(const GameState& state, const Unit& unit, UnitId target) {
    const std::string who = unit_label(unit.id);
    const Unit* t = state.find_unit(target);
    if (t == nullptr || t->side == unit.side || is_destroyed(*t)) {
        return "D-172: [HARPOONED]: " + unit_label(target) + " is not an enemy unit on the battlefield";
    }
    if (std::find(unit.turn_flags.harpooned.begin(), unit.turn_flags.harpooned.end(), target) ==
        unit.turn_flags.harpooned.end()) {
        return "D-172: [HARPOONED]: " + unit_label(target) + " is not an enemy MONSTER or VEHICLE unit hit by an attack "
               "made by a [HARPOONED] weapon of " + who + " this turn";
    }
    if (const auto d = unit_distance(unit, *t); !d || !within(*d, inches_to_mm(kChargeRangeInches))) {
        return "D-172: [HARPOONED]: " + unit_label(target) + " is not within 12\" of " + who;
    }
    if (!may_select_as_charge_target(unit, *t)) {
        return "D-172: [HARPOONED]: " + who + " can't select " + unit_label(target) + " as a charge target (23.04), so "
               "it can't end its charge move engaged with it";
    }
    return std::nullopt;
}

std::vector<UnitId> harpoon_targets(const GameState& state, const Unit& unit) {
    std::vector<UnitId> out;
    for (const UnitId t : unit.turn_flags.harpooned) {
        if (!harpoon_problem(state, unit, t)) out.push_back(t);
    }
    return out;
}

std::vector<UnitId> eligible_charge_targets(const GameState& state, const Unit& unit, int charge_roll,
                                            std::optional<StratagemMode> heroic) {
    std::vector<UnitId> out;
    const float limit = inches_to_mm(std::min(kChargeRangeInches, static_cast<float>(charge_roll)));
    for (const Unit& other : state.units) {
        if (other.side == unit.side || is_destroyed(other)) {
            continue;
        }
        // M114 (D-116): 23.04: "Only FLYING units can select AIRCRAFT units as a charge target".
        if (!may_select_as_charge_target(unit, other)) continue;
        // D-097: 15.11 Heroic Intervention's modes. Leap to Defend: only enemy units that made a charge move this phase
        // (it is the end of their Charge phase, so this turn's charge moves). Into the Fray: enemy units within 6".
        if (heroic == StratagemMode::LeapToDefend && !other.turn_flags.made_charge_move) continue;
        if (heroic == StratagemMode::IntoTheFray) {
            if (const auto d = unit_distance(unit, other); !d || !within(*d, inches_to_mm(6.0f))) continue;
        }
        // M168b (D-175): a rule's charge names its only target (Merciless Pursuit: "you can only select that enemy
        // unit as the target of that charge").
        if (state.flow.charge && state.flow.charge->unit == unit.id && state.flow.charge->only_target &&
            *state.flow.charge->only_target != other.id) {
            continue;
        }
        // 11.04 Before Moving: within 12" and within the maximum distance (the charge roll).
        if (const auto d = unit_distance(unit, other); d && within(*d, limit)) {
            out.push_back(other.id);
        }
    }
    return out;
}

bool ends_closer_to_a_charge_target(const GameState& state, const Model& model, const Position& start,
                                    const Position& end, std::span<const UnitId> targets) {
    return ends_closer_to_a_charge_target(state, BasePose{start, model.base, model.facing_deg},
                                          BasePose{end, model.base, model.facing_deg}, targets);
}

bool ends_closer_to_unit(const BasePose& start, const BasePose& end, const Unit& target) {
    const auto before = model_distance_to_unit(start, target);
    const auto after = model_distance_to_unit(end, target);
    if (!before || !after || !more_than(*before, *after)) {
        return false;
    }
    // D-074 part 2: a turn does not count as moving closer, so the start is also measured at the end facing (only an
    // oval's distance depends on its facing).
    if (start.base.shape == BaseShape::Round || footprint_turn_deg(start.facing_deg, end.facing_deg) == 0.0) {
        return true;
    }
    const auto turned = model_distance_to_unit(BasePose{start.position, start.base, end.facing_deg}, target);
    return turned && more_than(*turned, *after);
}

bool ends_closer_to_a_charge_target(const GameState& state, const BasePose& start, const BasePose& end,
                                    std::span<const UnitId> targets) {
    for (const UnitId id : targets) {
        const Unit* target = state.find_unit(id);
        if (target == nullptr || is_destroyed(*target)) {
            continue;
        }
        if (ends_closer_to_unit(start, end, *target)) {
            return true;
        }
    }
    return false;
}

std::vector<std::string> charge_after_moving_problems(const GameState& state, const Unit& unit,
                                                      std::span<const UnitId> targets) {
    std::vector<std::string> out;
    const std::vector<UnitId> engaged = engaged_enemy_units(state, unit);
    for (const UnitId t : targets) {
        if (!contains(engaged, t)) {
            out.push_back("11.04: " + unit_label(unit.id) + " must end its charge move engaged with charge target " +
                          unit_label(t));
        }
    }
    for (const UnitId e : engaged) {
        if (!contains(targets, e)) {
            out.push_back("11.04: " + unit_label(unit.id) + " cannot end its charge move engaged with " +
                          unit_label(e) + ", which is not a charge target");
        }
    }
    return out;
}

// 24.13: a charge move's Fights First lasts the turn (11.04); D-097: 15.12 Counteroffensive's lasts the phase.
bool is_fights_first_unit(const Unit& unit) {
    // M105 (D-107): 24.13 from the datasheet too ("while every model in a unit has this ability"), in the same Resolve
    // Fights First Combats step as a charge's (11.04) and Counteroffensive's (15.12).
    return !is_destroyed(unit) &&
           (unit.turn_flags.fights_first || unit.phase_flags.fights_first || has_fights_first(unit));
}

bool is_fights_first_unit(const GameState& state, const Unit& unit) {
    return !is_destroyed(unit) &&
           (unit.turn_flags.fights_first || unit.phase_flags.fights_first || has_fights_first(state, unit));
}

}  // namespace wh40k::core
