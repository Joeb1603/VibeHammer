#include "core/rules/fight.hpp"

#include <algorithm>
#include <stdexcept>

#include "core/geometry/closest.hpp"
#include "core/geometry/distance.hpp"
#include "core/geometry/engagement.hpp"
#include "core/geometry/units.hpp"
#include "core/model/keywords.hpp"
#include "core/geometry/oval.hpp"
#include "core/geometry/within_range.hpp"
#include "core/rules/aircraft.hpp"
#include "core/rules/attacks.hpp"
#include "core/rules/charge.hpp"
#include "core/rules/record_effects.hpp"
#include "core/state/objectives.hpp"
#include "core/state/queries.hpp"
#include "core/rules/weapon_abilities.hpp"

namespace wh40k::core {

namespace {

std::string unit_label(UnitId id) { return "unit " + std::to_string(id.v); }
std::string model_label(ModelId id) { return "model " + std::to_string(id.v); }

bool contains(std::span<const UnitId> ids, UnitId id) { return std::find(ids.begin(), ids.end(), id) != ids.end(); }

// Enemy units within `inches` of `unit` (edge to edge, D-009), in GameState order. M114 (D-116): 23.02: `selecting`, a
// pile-in or consolidation move's selection, leaves out the AIRCRAFT units `unit` ignores (unless it can FLY).
std::vector<UnitId> enemy_units_within(const GameState& state, const Unit& unit, float inches, bool selecting = false) {
    std::vector<UnitId> out;
    for (const Unit& other : state.units) {
        if (other.side == unit.side || is_destroyed(other)) continue;
        if (selecting && ignores_as_aircraft(unit, other)) continue;
        if (const auto d = unit_distance(unit, other); d && within(*d, inches_to_mm(inches))) {
            out.push_back(other.id);
        }
    }
    return out;
}

// M114 (D-116): 23.02: the enemy units `unit` is engaged with, for a pile-in or consolidation move's selection: those it
// doesn't ignore as AIRCRAFT units (all of them when it can FLY). Empty when it is engaged with AIRCRAFT units alone, so
// the selection is made as if it were unengaged (own decision).
std::vector<UnitId> engaged_units_selected(const GameState& state, const Unit& unit) {
    std::vector<UnitId> out = engaged_enemy_units(state, unit);
    std::erase_if(out, [&](UnitId id) {
        const Unit* e = state.find_unit(id);
        return e != nullptr && ignores_as_aircraft(unit, *e);
    });
    return out;
}

// M168b (D-175, Codex review): a rule forbids `unit` to target `target` for the rest of the phase (Formless Horror).
bool rule_forbids_target(const Unit& unit, UnitId target) {
    return std::find(unit.phase_flags.cannot_target.begin(), unit.phase_flags.cannot_target.end(), target) !=
           unit.phase_flags.cannot_target.end();
}

// M114 (D-116): 04.02 While Fighting with 23.04: the enemy units engaged with `model` that it may make melee attacks at.
std::vector<UnitId> melee_targets_of(const GameState& state, const Unit& unit, const Model& model) {
    std::vector<UnitId> out = enemy_units_engaged_with_model(state, unit, pose_of(model));
    std::erase_if(out, [&](UnitId id) {
        const Unit* e = state.find_unit(id);
        return (e != nullptr && aircraft_melee_problem(unit, model, *e).has_value()) || rule_forbids_target(unit, id);
    });
    // M203 (D-233, ST3): "each time a model in your unit fights, it can only target that enemy unit" (ENGINE OF WRATH).
    // With "if_eligible" whether one of them is an eligible target depends on the weapon (Hunter, app 04.01.03), so
    // that form is read per profile (melee_only_target_problem; Codex on PR 204).
    if (records_in_play(state)) {
        if (const std::optional<OnlyTargets> only = record_only_targets(state, unit, WeaponKind::Melee);
            only && !only->if_eligible) {
            std::erase_if(out, [&only](UnitId id) {
                return std::find(only->units.begin(), only->units.end(), id) == only->units.end();
            });
        }
    }
    return out;
}

// M203 (D-233, ST3): an "only_target" block of melee attacks for `model` making attacks with `profile` at `target`:
// only the units it lists; with "if_eligible", only while one of them is an eligible target for that profile (engaged
// with the model, and not refused by its Hunter restriction).
std::optional<std::string> melee_only_target_problem(const GameState& state, const Unit& unit, const Model& model,
                                                     const WeaponProfile& profile, UnitId target) {
    if (!records_in_play(state)) return std::nullopt;
    const std::optional<OnlyTargets> only = record_only_targets(state, unit, WeaponKind::Melee);
    const auto listed = [&only](UnitId id) {
        return std::find(only->units.begin(), only->units.end(), id) != only->units.end();
    };
    if (!only || listed(target)) return std::nullopt;
    if (only->if_eligible) {
        const std::vector<UnitId> targets = melee_targets_of(state, unit, model);
        const bool eligible = std::any_of(targets.begin(), targets.end(), [&](UnitId id) {
            const Unit* t = state.find_unit(id);
            return listed(id) && t != nullptr && !hunter_problem(profile, *t);
        });
        if (!eligible) return std::nullopt;
    }
    return "D-233: " + model_label(model.id) + " can only target the units its rule selected (not " +
           unit_label(target) + ")";
}


// A melee profile V1 can resolve: no unimplemented ability (D-026, D-071; M102, D-104: a random A is rolled before
// Select Targets). A model whose only melee weapons fail this cannot make melee attacks in V1, so it is not required to
// (D-021).
// M100 (D-102): nor a [ONE SHOT] profile of a weapon already selected this battle (24.26).
bool usable_melee_profile(const Weapon& w, const WeaponProfile& p) {
    return p.kind == WeaponKind::Melee && !unimplemented_ability_problem(p) && !one_shot_problem(w, p);
}

bool usable_melee_weapon(const Weapon& w) {
    return std::any_of(w.profiles.begin(), w.profiles.end(),
                       [&w](const WeaponProfile& p) { return usable_melee_profile(w, p); });
}

bool has_melee_weapon(const Model& m) { return std::any_of(m.weapons.begin(), m.weapons.end(), usable_melee_weapon); }

// 24.11 / D-071: what a model must select. Weapons it can't use (D-026, D-071, D-069) count as absent, so a
// model whose only other melee weapon is refused selects its [EXTRA ATTACKS] weapons alone.
struct MeleeSelectionRule {
    std::vector<std::size_t> extra_attacks;  // usable [EXTRA ATTACKS] weapons: all must be selected
    bool has_other = false;                  // a usable other melee weapon: exactly one must be selected
};

MeleeSelectionRule selection_rule(const Model& m) {
    MeleeSelectionRule r;
    for (std::size_t w = 0; w < m.weapons.size(); ++w) {
        if (!usable_melee_weapon(m.weapons[w])) continue;
        if (is_extra_attacks_weapon(m.weapons[w])) {
            r.extra_attacks.push_back(w);
        } else {
            r.has_other = true;
        }
    }
    return r;
}

// M102 (D-104): the random-A weapons the unit fighting has selected (04.01) and rolled, if any.
std::span<const MeleeRandomAttacks> fight_random_attacks(const GameState& state, const Unit& unit) {
    if (!state.flow.fight || state.flow.fight->unit != unit.id) return {};
    return state.flow.fight->random_attacks;
}

const MeleeRandomAttacks* random_entry(std::span<const MeleeRandomAttacks> entries, ModelId model, std::size_t weapon) {
    for (const MeleeRandomAttacks& e : entries) {
        if (e.weapon.model == model && e.weapon.weapon_index == weapon) return &e;
    }
    return nullptr;
}

// The checks on one model's declaration (D-021), not counting the "every able model" rule.
std::optional<std::string> declaration_problem(const GameState& state, const Unit& unit, const MeleeDeclaration& d) {
    const Model* model = find_model(unit, d.model);
    if (model == nullptr) {
        return "04.01: " + model_label(d.model) + " is not a model in " + unit_label(unit.id);
    }
    if (d.weapon_index >= model->weapons.size()) {
        return "04.01: " + model_label(d.model) + " has no weapon " + std::to_string(d.weapon_index);
    }
    const Weapon& weapon = model->weapons[d.weapon_index];
    if (d.profile_index >= weapon.profiles.size()) {
        return "04.01: '" + weapon.name + "' has no profile " + std::to_string(d.profile_index);
    }
    const WeaponProfile& profile = weapon.profiles[d.profile_index];
    if (profile.kind != WeaponKind::Melee) {
        return "04.01: '" + profile.name + "' is not a melee weapon; models fight with melee weapons";
    }
    if (auto p = unimplemented_ability_problem(profile)) return p;  // D-026, D-071, D-069 (a random A)
    if (auto p = one_shot_problem(weapon, profile)) return p;       // 24.26 (M100, D-102)
    int a = 0;
    // M148 (D-150): with the records' modifiers of its A (Chance for Glory).
    const DiceExpr attacks = record_weapon_attacks(state, unit, *model, profile).value_or(profile.attacks);
    if (attacks.is_fixed()) {
        a = attacks.fixed_value();
    } else {
        // M102 (D-104): a random A is rolled after Select Weapons, before Select Targets (04.02 needs the number).
        const MeleeRandomAttacks* e = random_entry(fight_random_attacks(state, unit), d.model, d.weapon_index);
        if (e == nullptr || e->weapon.profile_index != d.profile_index || !e->roll) {
            return "04.02: '" + profile.name + "' has a random A (" + to_string(profile.attacks) + "): " +
                   model_label(d.model) + " selects it and rolls its A before selecting its targets (D-104)";
        }
        a = e->roll->value;
    }
    if (d.targets.empty()) {
        return "04.02: select one or more targets for " + model_label(d.model) + "'s '" + profile.name + "'";
    }
    if (static_cast<int>(d.targets.size()) > a) {
        return "04.02: '" + profile.name + "' (A" + std::to_string(a) + ") cannot select " +
               std::to_string(d.targets.size()) + " targets";
    }
    const std::vector<UnitId> engaged = enemy_units_engaged_with_model(state, unit, pose_of(*model));
    int total = 0;
    for (std::size_t i = 0; i < d.targets.size(); ++i) {
        const MeleeTarget& t = d.targets[i];
        for (std::size_t k = 0; k < i; ++k) {
            if (d.targets[k].unit == t.unit) {
                return "04.02: " + unit_label(t.unit) + " is selected more than once for " + model_label(d.model);
            }
        }
        if (!contains(engaged, t.unit)) {
            return "04.02: " + unit_label(t.unit) + " is not an enemy unit engaged with " + model_label(d.model);
        }
        if (rule_forbids_target(unit, t.unit)) {  // M168b (D-175, Codex review): Formless Horror
            return "D-175: " + unit_label(unit.id) + " cannot target " + unit_label(t.unit) + " this phase (a rule)";
        }
        // M203 (D-233, ST3): "it can only target that enemy unit" (an only_target block).
        if (auto p = melee_only_target_problem(state, unit, *model, profile, t.unit)) return p;
        if (const Unit* target = state.find_unit(t.unit)) {
            if (auto p = aircraft_melee_problem(unit, *model, *target)) return p;  // M114 (D-116): 23.04
            if (auto p = hunter_problem(profile, *target)) return p;               // app 04.01.03 (M136, D-138)
        }
        if (d.targets.size() > 1 && t.attacks < 1) {
            return "04.02: declare at least one attack against each target (Splitting Melee Attacks)";
        }
        total += t.attacks;
    }
    if (total != a) {
        return "04.02: " + model_label(d.model) + "'s '" + profile.name + "' has " + std::to_string(a) +
               " attacks but " + std::to_string(total) + " are declared";
    }
    return std::nullopt;
}

}  // namespace

std::string_view fight_type_name(FightType t) { return t == FightType::Normal ? "Normal" : "Overrun"; }
std::string_view fight_type_rule(FightType t) { return t == FightType::Normal ? "12.05" : "12.06"; }

std::optional<FightType> fight_type_from_name(std::string_view name) {
    if (name == "Normal") return FightType::Normal;
    if (name == "Overrun") return FightType::Overrun;
    return std::nullopt;
}

std::vector<UnitId> enemy_units_engaged_with_model(const GameState& state, const Unit& unit, const Model& model,
                                                   const Position& pos) {
    return enemy_units_engaged_with_model(state, unit, BasePose{pos, model.base, model.facing_deg});
}

std::vector<UnitId> enemy_units_engaged_with_model(const GameState& state, const Unit& unit, const BasePose& pose) {
    std::vector<UnitId> out;
    for (const Unit& other : state.units) {
        if (other.side == unit.side) continue;
        for (const Model& them : other.models) {
            // 03.04 (models_engaged): within 2" of it, each base with its facing (D-074).
            if (bases_within(pose, pose_of(them), kEngagementRangeMm)) {
                out.push_back(other.id);
                break;
            }
        }
    }
    return out;
}

bool in_base_contact_with_enemy(const GameState& state, const Unit& unit, const Model& model, const Position& pos) {
    return in_base_contact_with_enemy(state, unit, BasePose{pos, model.base, model.facing_deg});
}

bool in_base_contact_with_enemy(const GameState& state, const Unit& unit, const BasePose& pose) {
    for (const Unit& other : state.units) {
        if (other.side == unit.side) continue;
        for (const Model& m : other.models) {
            if (in_base_contact(base_distance(pose, pose_of(m)))) return true;
        }
    }
    return false;
}

bool engaged_for_selection(const GameState& state, const Unit& unit) {
    return is_engaged(state, unit) && !engaged_units_selected(state, unit).empty();
}

bool eligible_to_pile_in(const GameState& state, const Unit& unit) {
    if (is_destroyed(unit) || phase_of(state.flow.stage) != Phase::Fight) return false;
    if (is_aircraft(unit)) return false;  // M114 (D-116): 23.02, only an ingress move
    return is_engaged(state, unit) || unit.turn_flags.made_charge_move || unit.phase_flags.selected_for_overrun;
}

std::vector<UnitId> pile_in_target_options(const GameState& state, const Unit& unit) {
    // M114 (D-116): 23.02: unless the unit can FLY, AIRCRAFT units are ignored for selecting enemy units.
    if (engaged_for_selection(state, unit)) return engaged_units_selected(state, unit);
    return enemy_units_within(state, unit, kPileInTargetRangeInches, true);
}

std::optional<std::string> pile_in_targets_problem(const GameState& state, const Unit& unit,
                                                   std::span<const UnitId> targets) {
    if (targets.empty()) return "12.03: select one or more pile-in targets";
    const std::vector<UnitId> options = pile_in_target_options(state, unit);
    for (std::size_t i = 0; i < targets.size(); ++i) {
        if (std::find(targets.begin(), targets.begin() + static_cast<std::ptrdiff_t>(i), targets[i]) !=
            targets.begin() + static_cast<std::ptrdiff_t>(i)) {
            return "12.03: " + unit_label(targets[i]) + " is selected as a pile-in target more than once";
        }
        if (!contains(options, targets[i])) {
            const Unit* t = state.find_unit(targets[i]);
            if (t != nullptr && t->side != unit.side && ignores_as_aircraft(unit, *t)) {
                return "23.02: " + unit_label(unit.id) + " can't FLY, so it ignores AIRCRAFT units (" +
                       unit_label(targets[i]) + ") when selecting its pile-in targets";
            }
            return engaged_for_selection(state, unit)
                       ? "12.03: " + unit_label(unit.id) + " is engaged, so its pile-in targets are the enemy "
                                                           "units it is engaged with"
                       : "12.03: " + unit_label(targets[i]) + " is not an enemy unit within 5\" of " +
                             unit_label(unit.id);
        }
    }
    if (engaged_for_selection(state, unit) && targets.size() != options.size()) {
        return "12.03: " + unit_label(unit.id) + " is engaged, so it must select every enemy unit it is engaged "
                                                 "with as a pile-in target";
    }
    return std::nullopt;
}

bool eligible_to_fight(const GameState& state, const Unit& unit) {
    if (is_destroyed(unit) || unit.phase_flags.selected_to_fight) return false;
    return is_engaged(state, unit) || unit.phase_flags.engaged_at_fight_step_start ||
           unit.turn_flags.made_charge_move || unit.phase_flags.forced_to_fight;
}

std::optional<std::string> fight_type_problem(const GameState& state, const Unit& unit, FightType type) {
    const std::string who = unit_label(unit.id);
    if (!eligible_to_fight(state, unit)) {
        return "12.04: " + who + " is not eligible to fight";  // also the Appendix FAQ for overrun fights
    }
    const bool engaged = is_engaged(state, unit);
    if (type == FightType::Normal && !engaged) {
        return "12.05: " + who + " is unengaged; a normal fight needs an engaged unit";
    }
    if (type == FightType::Overrun && engaged && unit.phase_flags.engaged_at_fight_step_start) {
        return "12.06: " + who + " is engaged and was engaged at the start of the Fight step; an overrun fight "
                                 "needs it to be unengaged, or to have become engaged during the Fight phase";
    }
    return std::nullopt;
}

bool may_pass_fight(const GameState& state, Side side) {
    bool any = false;
    for (const Unit& u : state.units) {
        if (u.side != side || !eligible_to_fight(state, u)) continue;
        any = true;
        if (!enemy_units_within(state, u, kPassRangeInches).empty()) return false;
    }
    return any;
}

std::optional<ConsolidationMode> consolidation_mode(const GameState& state, const Unit& unit) {
    // M114 (D-116): 23.02: unless the unit can FLY, AIRCRAFT units are ignored for selecting enemy units.
    if (engaged_for_selection(state, unit)) return ConsolidationMode::Ongoing;
    if (!enemy_units_within(state, unit, kEngagingRangeInches, true).empty()) return ConsolidationMode::Engaging;
    // M90 (D-091): objectives come from the mission; without one there is no Objective mode (D-022).
    if (!objectives_within(state, unit, kObjectiveConsolidationRangeInches).empty()) return ConsolidationMode::Objective;
    return std::nullopt;
}

std::vector<UnitId> consolidation_target_options(const GameState& state, const Unit& unit) {
    const auto mode = consolidation_mode(state, unit);
    if (!mode || *mode == ConsolidationMode::Objective) return {};
    if (*mode == ConsolidationMode::Ongoing) return engaged_units_selected(state, unit);
    return enemy_units_within(state, unit, kEngagingRangeInches, true);
}

std::vector<std::size_t> consolidation_objective_options(const GameState& state, const Unit& unit) {
    // M174b (D-189, MV4): or, by a rule, regardless of the mode's Before Moving restrictions (an objective within 3").
    if (consolidation_mode(state, unit) != ConsolidationMode::Objective &&
        !(records_in_play(state) && record_objective_mode(state, unit))) {
        return {};
    }
    return objectives_within(state, unit, kObjectiveConsolidationRangeInches);
}

bool objective_mode_regardless(const GameState& state, const Unit& unit) {
    const auto mode = consolidation_mode(state, unit);
    return mode && *mode != ConsolidationMode::Objective && records_in_play(state) && record_objective_mode(state, unit);
}

bool eligible_to_consolidate(const GameState& state, const Unit& unit) {
    // M114 (D-116): 23.02: an AIRCRAFT unit is only eligible to make an ingress move.
    return !is_destroyed(unit) && unit.phase_flags.eligible_to_fight_this_phase && !unit.phase_flags.consolidated &&
           !is_aircraft(unit) && consolidation_mode(state, unit).has_value();
}

std::optional<std::string> consolidation_choice_problem(const GameState& state, const Unit& unit,
                                                        std::span<const UnitId> targets,
                                                        std::optional<std::size_t> objective) {
    const auto mode = consolidation_mode(state, unit);
    if (!mode) return "12.08: " + unit_label(unit.id) + " meets no consolidation mode's conditions";
    // M174b (D-189, MV4): the objective mode selected by a rule regardless of its Before Moving restrictions.
    if (*mode == ConsolidationMode::Objective || (objective && objective_mode_regardless(state, unit))) {
        // M90 (D-091): select one of the objectives within 3", and no enemy unit.
        if (!targets.empty()) {
            return "12.08: " + unit_label(unit.id) +
                   " has no enemy unit within 3\" (Objective Consolidation), so it selects an objective, not enemy units";
        }
        if (!objective) return "12.08: select one of the objectives within 3\" of " + unit_label(unit.id);
        const std::vector<std::size_t> options = objectives_within(state, unit, kObjectiveConsolidationRangeInches);
        if (std::find(options.begin(), options.end(), *objective) == options.end()) {
            const bool known = state.mission && *objective < state.mission->objectives.size();
            return "12.08: " +
                   (known ? state.mission->objectives[*objective].name : "objective " + std::to_string(*objective)) +
                   " is not an objective within 3\" of " + unit_label(unit.id) + " (Objective Consolidation)";
        }
        return std::nullopt;
    }
    if (objective) {
        return "12.08: " + unit_label(unit.id) +
               (*mode == ConsolidationMode::Ongoing ? " is engaged (Ongoing Consolidation)"
                                                    : " is within 3\" of an enemy unit (Engaging Consolidation)") +
               ", so it selects enemy units, not an objective";
    }
    if (targets.empty()) return "12.08: select one or more enemy units";
    const std::vector<UnitId> options = consolidation_target_options(state, unit);
    for (std::size_t i = 0; i < targets.size(); ++i) {
        if (std::find(targets.begin(), targets.begin() + static_cast<std::ptrdiff_t>(i), targets[i]) !=
            targets.begin() + static_cast<std::ptrdiff_t>(i)) {
            return "12.08: " + unit_label(targets[i]) + " is selected more than once";
        }
        if (!contains(options, targets[i])) {
            const Unit* t = state.find_unit(targets[i]);
            if (t != nullptr && t->side != unit.side && ignores_as_aircraft(unit, *t)) {
                return "23.02: " + unit_label(unit.id) + " can't FLY, so it ignores AIRCRAFT units (" +
                       unit_label(targets[i]) + ") when selecting enemy units for its consolidation move";
            }
            return *mode == ConsolidationMode::Ongoing
                       ? "12.08: " + unit_label(unit.id) + " is engaged (Ongoing Consolidation), so it selects the "
                                                           "enemy units it is engaged with"
                       : "12.08: " + unit_label(targets[i]) + " is not an enemy unit within 3\" of " +
                             unit_label(unit.id) + " (Engaging Consolidation)";
        }
    }
    if (*mode == ConsolidationMode::Ongoing && targets.size() != options.size()) {
        return "12.08: Ongoing Consolidation selects every enemy unit " + unit_label(unit.id) + " is engaged with";
    }
    return std::nullopt;
}

bool ends_within_or_closer_to_objective(const BasePose& start, const BasePose& end, const ObjectiveArea& area) {
    if (within_objective(end, area)) return true;
    const float after = objective_gap_mm(end, area);
    if (!more_than(objective_gap_mm(start, area), after)) return false;
    // D-074 part 2: a turn does not count as moving closer, so the start is also measured at the end facing.
    if (start.base.shape == BaseShape::Round || footprint_turn_deg(start.facing_deg, end.facing_deg) == 0.0) return true;
    return more_than(objective_gap_mm(BasePose{start.position, start.base, end.facing_deg}, area), after);
}

bool ends_closer_to_closest_target(const GameState& state, const Model& model, const Position& start,
                                   const Position& end, std::span<const UnitId> targets) {
    return ends_closer_to_closest_target(state, BasePose{start, model.base, model.facing_deg},
                                         BasePose{end, model.base, model.facing_deg}, targets);
}

bool ends_closer_to_closest_target(const GameState& state, const BasePose& start, const BasePose& end,
                                   std::span<const UnitId> targets) {
    std::vector<const Unit*> units;
    std::vector<std::vector<PosedModel>> candidates;
    for (const UnitId id : targets) {
        const Unit* t = state.find_unit(id);
        if (t == nullptr || is_destroyed(*t)) continue;
        units.push_back(t);
        candidates.push_back(posed_models(*t));
    }
    // D-010: every unit tied for closest to the model's start (its start position and facing, D-022) counts
    // (geometry's tie tolerance).
    const PosedModel from{ModelId{}, start.position, start.base, start.facing_deg};
    for (const std::size_t i : closest_units(std::span<const PosedModel>(&from, 1),
                                             std::span<const std::vector<PosedModel>>(candidates))) {
        if (ends_closer_to_unit(start, end, *units[i])) return true;  // D-074 part 2: a turn does not count
    }
    return false;
}

std::vector<std::string> still_engaged_problems(const GameState& state, const Unit& unit,
                                                std::span<const ModelStart> starts, std::string_view rule) {
    std::vector<std::string> out;
    for (const ModelStart& s : starts) {
        const Model* m = find_model(unit, s.model);
        if (m == nullptr) continue;
        // D-074: at its start position and facing, then where it is now.
        const auto before = enemy_units_engaged_with_model(state, unit, BasePose{s.position, m->base, s.facing_deg});
        const auto after = enemy_units_engaged_with_model(state, unit, pose_of(*m));
        for (const UnitId e : before) {
            if (!contains(after, e)) {
                out.push_back(std::string(rule) + ": " + model_label(m->id) + " started the move engaged with " +
                              unit_label(e) + " and must still be engaged with it");
            }
        }
    }
    return out;
}

std::vector<std::string> melee_problems(const GameState& state, const Unit& unit,
                                        std::span<const MeleeDeclaration> declarations) {
    std::vector<std::string> out;
    if (declarations.empty()) {
        out.push_back("D-021: declare a melee weapon and targets for every model of " + unit_label(unit.id) +
                      " that can fight (an empty Fight action is the template legal_actions returns)");
        return out;
    }
    for (std::size_t i = 0; i < declarations.size(); ++i) {
        const MeleeDeclaration& d = declarations[i];
        bool duplicate = false;
        for (std::size_t k = 0; k < i && !duplicate; ++k) duplicate = declarations[k].model == d.model;
        // 24.11: a model with [EXTRA ATTACKS] weapons selects them in addition to one other melee weapon.
        const Model* model = duplicate ? find_model(unit, d.model) : nullptr;
        const bool extra = model != nullptr && !selection_rule(*model).extra_attacks.empty();
        bool same_weapon = false;
        bool two_others = false;
        for (std::size_t k = 0; k < i && extra; ++k) {
            const MeleeDeclaration& e = declarations[k];
            if (e.model != d.model) continue;
            same_weapon = same_weapon || e.weapon_index == d.weapon_index;
            const auto is_other = [&](const MeleeDeclaration& x) {
                return x.weapon_index < model->weapons.size() && !is_extra_attacks_weapon(model->weapons[x.weapon_index]);
            };
            two_others = two_others || (is_other(e) && is_other(d));
        }
        if (duplicate && !extra) {
            out.push_back("04.01: " + model_label(d.model) + " must select one melee weapon, not more");
        } else if (same_weapon) {
            out.push_back("04.01: " + model_label(d.model) + " selected weapon " + std::to_string(d.weapon_index) +
                          " more than once (to attack several units with it, split its attacks, 04.02)");
        } else if (two_others) {
            out.push_back("24.11: " + model_label(d.model) + " must select its [EXTRA ATTACKS] weapons and only one "
                                                              "of its other melee weapons");
        } else if (auto p = declaration_problem(state, unit, d)) {
            out.push_back(std::move(*p));
        }
    }
    // 04.01 While Fighting: every model that can attack must select one melee weapon (D-021), and 24.11 all of
    // its [EXTRA ATTACKS] weapons plus at most one other melee weapon (D-071; the other is optional, 24.11.01, D-093).
    for (const Model& m : unit.models) {
        if (!has_melee_weapon(m) || melee_targets_of(state, unit, m).empty()) continue;  // M114 (D-116): 23.04
        std::vector<std::size_t> declared;
        for (const MeleeDeclaration& d : declarations) {
            if (d.model == m.id) declared.push_back(d.weapon_index);
        }
        if (declared.empty()) {
            out.push_back("04.01: " + model_label(m.id) + " is engaged with an enemy unit and must select one melee "
                                                          "weapon (D-021)");
            continue;
        }
        // M102 (D-104): a random-A weapon it selected before its A was rolled is declared.
        for (const MeleeRandomAttacks& e : fight_random_attacks(state, unit)) {
            if (e.weapon.model != m.id) continue;
            const bool found = std::any_of(declarations.begin(), declarations.end(), [&](const MeleeDeclaration& d) {
                return d.model == m.id && d.weapon_index == e.weapon.weapon_index &&
                       d.profile_index == e.weapon.profile_index;
            });
            if (!found) {
                out.push_back("04.01: " + model_label(m.id) + " selected '" +
                              m.weapons[e.weapon.weapon_index].profiles[e.weapon.profile_index].name +
                              "' and rolled its A, so it declares it (D-104)");
            }
        }
        if (std::none_of(m.weapons.begin(), m.weapons.end(), is_extra_attacks_weapon)) continue;  // 04.01 alone
        const MeleeSelectionRule rule = selection_rule(m);
        if (rule.extra_attacks.empty()) continue;  // its [EXTRA ATTACKS] weapons are refused: 04.01 alone
        for (const std::size_t w : rule.extra_attacks) {
            if (std::find(declared.begin(), declared.end(), w) == declared.end()) {
                out.push_back("24.11: " + model_label(m.id) + " must select all of its [EXTRA ATTACKS] weapons ('" +
                              m.weapons[w].name + "' is not selected)");
            }
        }
        // 24.11.01 (app-only, D-093, M92): it does not need to select a weapon without [EXTRA ATTACKS] to attack with
        // its [EXTRA ATTACKS] weapons, so leaving out the other melee weapon is allowed (two others are still refused).
    }
    return out;
}

bool can_make_melee_attacks(const GameState& state, const Unit& unit) {
    return std::any_of(unit.models.begin(), unit.models.end(), [&](const Model& m) {
        return has_melee_weapon(m) && !melee_targets_of(state, unit, m).empty();  // M114 (D-116): 23.04
    });
}

std::vector<MeleeDeclaration> melee_options(const GameState& state, const Unit& unit) {
    std::vector<MeleeDeclaration> out;
    const std::span<const MeleeRandomAttacks> rolled = fight_random_attacks(state, unit);
    for (const Model& m : unit.models) {
        const auto engaged = melee_targets_of(state, unit, m);  // M114 (D-116): 23.04
        // M102 (D-104): a model that selected a random-A weapon other than an [EXTRA ATTACKS] one (04.01) keeps it.
        const bool other_selected = std::any_of(rolled.begin(), rolled.end(), [&](const MeleeRandomAttacks& e) {
            return e.weapon.model == m.id && !is_extra_attacks_weapon(m.weapons[e.weapon.weapon_index]);
        });
        for (std::size_t w = 0; w < m.weapons.size(); ++w) {
            const MeleeRandomAttacks* entry = random_entry(rolled, m.id, w);
            if (other_selected && entry == nullptr && !is_extra_attacks_weapon(m.weapons[w])) continue;
            for (std::size_t p = 0; p < m.weapons[w].profiles.size(); ++p) {
                const WeaponProfile& profile = m.weapons[w].profiles[p];
                if (!usable_melee_profile(m.weapons[w], profile)) {
                    continue;
                }
                if (entry != nullptr && entry->weapon.profile_index != p) continue;  // D-104: the profile selected
                int a = 0;
                const DiceExpr attacks = record_weapon_attacks(state, unit, m, profile).value_or(profile.attacks);  // D-150
                if (attacks.is_fixed()) {
                    a = attacks.fixed_value();
                } else if (entry != nullptr && entry->roll) {
                    a = entry->roll->value;  // D-104: its rolled A
                } else {
                    continue;  // D-104: a random A is offered once it is rolled (random_attack_weapon_options)
                }
                for (const UnitId target : engaged) {
                    const Unit* t = state.find_unit(target);
                    if (t != nullptr && hunter_problem(profile, *t)) continue;  // app 04.01.03 (M136, D-138)
                    if (melee_only_target_problem(state, unit, m, profile, target)) continue;  // M203 (D-233, ST3)
                    out.push_back(MeleeDeclaration{m.id, w, p, {MeleeTarget{target, a}}});
                }
            }
        }
    }
    return out;
}

std::vector<MeleeWeaponChoice> random_attack_weapon_options(const GameState& state, const Unit& unit) {
    std::vector<MeleeWeaponChoice> out;
    for (const Model& m : unit.models) {
        if (melee_targets_of(state, unit, m).empty()) continue;  // 04.02: it has no target (M114, D-116: 23.04)
        for (std::size_t w = 0; w < m.weapons.size(); ++w) {
            for (std::size_t p = 0; p < m.weapons[w].profiles.size(); ++p) {
                const WeaponProfile& profile = m.weapons[w].profiles[p];
                if (!profile.attacks.is_fixed() && usable_melee_profile(m.weapons[w], profile)) {
                    out.push_back(MeleeWeaponChoice{m.id, w, p});
                }
            }
        }
    }
    return out;
}

std::vector<MeleeWeaponChoice> default_random_attack_weapons(const GameState& state, const Unit& unit) {
    std::vector<MeleeWeaponChoice> out;
    for (const MeleeWeaponChoice& c : random_attack_weapon_options(state, unit)) {
        const Model& m = *find_model(unit, c.model);
        // One profile per weapon (D-001), every [EXTRA ATTACKS] weapon and one other (24.11).
        const bool taken = std::any_of(out.begin(), out.end(), [&](const MeleeWeaponChoice& o) {
            return o.model == c.model &&
                   (o.weapon_index == c.weapon_index || (!is_extra_attacks_weapon(m.weapons[o.weapon_index]) &&
                                                         !is_extra_attacks_weapon(m.weapons[c.weapon_index])));
        });
        if (!taken) out.push_back(c);
    }
    return out;
}

std::optional<std::string> random_attack_weapons_problem(const GameState& state, const Unit& unit,
                                                         std::span<const MeleeWeaponChoice> weapons) {
    if (!fight_random_attacks(state, unit).empty()) {
        return "04.01: " + unit_label(unit.id) + " has already selected its random-A melee weapons (D-104)";
    }
    if (weapons.empty()) return "04.01: select one or more melee weapons with a random A (D-104)";
    const std::vector<MeleeWeaponChoice> options = random_attack_weapon_options(state, unit);
    for (std::size_t i = 0; i < weapons.size(); ++i) {
        const MeleeWeaponChoice& c = weapons[i];
        if (std::find(options.begin(), options.end(), c) == options.end()) {
            return "04.01: weapon " + std::to_string(c.weapon_index) + " profile " + std::to_string(c.profile_index) +
                   " of " + model_label(c.model) + " is not a usable melee weapon with a random A of an engaged "
                   "model of " + unit_label(unit.id) + " (D-104)";
        }
        const Model& m = *find_model(unit, c.model);
        for (std::size_t k = 0; k < i; ++k) {
            const MeleeWeaponChoice& o = weapons[k];
            if (o.model != c.model) continue;
            if (o.weapon_index == c.weapon_index) {
                return "04.01: " + model_label(c.model) + " selected weapon " + std::to_string(c.weapon_index) +
                       " more than once";
            }
            if (!is_extra_attacks_weapon(m.weapons[o.weapon_index]) && !is_extra_attacks_weapon(m.weapons[c.weapon_index])) {
                return "04.01: " + model_label(c.model) + " must select one melee weapon, not more (24.11: only "
                       "[EXTRA ATTACKS] weapons are selected in addition to it)";
            }
        }
    }
    return std::nullopt;
}

std::vector<WeaponSelection> make_melee_selections(const GameState& state,
                                                   std::span<const MeleeDeclaration> declarations) {
    std::vector<WeaponSelection> out;
    const std::span<const MeleeRandomAttacks> rolled =
        state.flow.fight ? std::span<const MeleeRandomAttacks>(state.flow.fight->random_attacks)
                         : std::span<const MeleeRandomAttacks>();
    for (const MeleeDeclaration& d : declarations) {
        const bool split = d.targets.size() > 1;
        const MeleeRandomAttacks* entry = random_entry(rolled, d.model, d.weapon_index);
        for (const MeleeTarget& t : d.targets) {
            WeaponSelection sel = select_weapon_target(state, d.model, d.weapon_index, d.profile_index, t.unit,
                                                       split ? std::optional<int>(t.attacks) : std::nullopt);
            if (entry != nullptr && entry->roll) sel.rolled_attacks = entry->roll->value;  // M102 (D-104)
            // 15.03 Epic Challenge (M112, D-114): "until the end of the phase, that model's melee weapons have the
            // [PRECISION] ability".
            // D-147: the grant is the weapon abilities query's; the selection records it (saved, D-114).
            if (const Unit* owner = find_unit_of_model(state, d.model); owner != nullptr) {
                const Model& m = *find_model(*owner, d.model);
                const WeaponProfile& wp = m.weapons[d.weapon_index].profiles[d.profile_index];
                if (weapon_abilities(*owner, m, wp).granted_has<ability::Precision>()) sel.precision = true;
            }
            out.push_back(std::move(sel));
        }
    }
    return out;
}

std::optional<std::string> melee_only_target_reason(const GameState& state, const Unit& unit, const Model& model,
                                                    const WeaponProfile& profile, UnitId target) {
    return melee_only_target_problem(state, unit, model, profile, target);
}

}  // namespace wh40k::core
