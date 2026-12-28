#include "core/rules/shooting.hpp"

#include "core/rules/record_effects.hpp"
#include "core/rules/unit_actions.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cctype>
#include <cstdio>
#include <map>
#include <optional>
#include <stdexcept>
#include <utility>

#include "core/geometry/closest.hpp"
#include "core/geometry/distance.hpp"
#include "core/geometry/units.hpp"
#include "core/geometry/visibility.hpp"
#include "core/geometry/within_range.hpp"
#include "core/model/keywords.hpp"
#include "core/rules/aircraft.hpp"
#include "core/rules/attacks.hpp"
#include "core/rules/core_abilities.hpp"
#include "core/rules/stratagem_targets.hpp"
#include "core/rules/terrain.hpp"
#include "core/state/queries.hpp"
#include "core/rules/weapon_abilities.hpp"

namespace wh40k::core {

namespace {

struct ShootingTypeInfo {
    ShootingType type;
    std::string_view name;
    std::string_view rule;
};

constexpr std::array<ShootingTypeInfo, 5> kShootingTypes{{
    {ShootingType::Normal, "Normal", "10.04"},
    {ShootingType::Assault, "Assault", "10.05"},
    {ShootingType::CloseQuarters, "CloseQuarters", "10.06"},
    {ShootingType::Snap, "Snap", "15.09"},
    {ShootingType::Indirect, "Indirect", "10.07"},  // M101 (D-103): after the others, so their order is as before
}};

const ShootingTypeInfo& info(ShootingType t) {
    for (const auto& i : kShootingTypes) {
        if (i.type == t) return i;
    }
    throw std::logic_error("invalid ShootingType");
}

std::string unit_label(UnitId id) { return "unit " + std::to_string(id.v); }
std::string model_label(ModelId id) { return "model " + std::to_string(id.v); }

// [PISTOL] and [CLOSE-QUARTERS] are identical for all rules purposes (24.27); the loader parses both
// to ability::CloseQuarters.
bool is_close_quarters(const WeaponAbilities& a) { return a.has<ability::CloseQuarters>(); }

// The unit has a ranged weapon with a profile that satisfies `pred`.
template <typename Pred>
bool unit_has_ranged_profile(const Unit& unit, Pred pred) {
    for (const Model& m : unit.models) {
        for (const Weapon& w : m.weapons) {
            for (const WeaponProfile& p : w.profiles) {
                if (p.kind == WeaponKind::Ranged && pred(m, p)) {
                    return true;
                }
            }
        }
    }
    return false;
}

bool unit_is_monster_or_vehicle(const Unit& unit) {
    return std::any_of(unit.models.begin(), unit.models.end(),
                       [&unit](const Model& m) { return is_monster_or_vehicle(unit, m); });
}

bool engaged_with(const GameState& state, const Unit& unit, UnitId other) {
    const auto engaged = engaged_enemy_units(state, unit);
    return std::find(engaged.begin(), engaged.end(), other) != engaged.end();
}

// 06.01: the models that can block a line of sight from a model of `own` to `target`: every model on the
// battlefield except those in the observing and observed units. D-074: each with its facing.
std::vector<PosedModel> visibility_blockers(const GameState& state, const Unit* own, const Unit& target) {
    std::vector<PosedModel> blockers;
    for (const Unit& u : state.units) {
        if (u.id == target.id || (own != nullptr && u.id == own->id)) {
            continue;  // 06.01: models in the observing and observed units are ignored
        }
        for (const Model& m : u.models) blockers.push_back(posed_of(m));
    }
    return blockers;
}

// 06.01 Unit Visible: one or more of the target's models are visible to `observer` past `blockers`.
bool visible_past(const GameState& state, const Model& observer, const Unit& target, std::span<const PosedModel> blockers) {
    const PosedModel from = posed_of(observer);
    return std::any_of(target.models.begin(), target.models.end(),
                       [&](const Model& m) { return sees_past_models(state, from, posed_of(m), blockers); });
}

// M88 (D-088): the same with terrain: 13.09 Hidden, 13.10 Obscuring and 13.11 Solid (model_visible).
bool visible_past(TerrainView& view, const Model& observer, const Unit& target, std::span<const PosedModel> blockers) {
    for (const Model& m : target.models) {
        if (model_visible(view, observer, target, m, blockers)) return true;
    }
    return false;
}

// M54: the facts the declarations of one unit share, each worked out the first time a declaration needs it
// (the same queries a declaration made on its own before): the enemy units the shooting unit is engaged with
// (04.02, 10.06), whether a target unit is engaged (04.02) and whether a target unit is visible to a model
// (06.01). Only for one state and one shooting unit.
class TargetFacts {
public:
    TargetFacts(const GameState& state, const Unit& unit) : state_(state), unit_(unit) {}
    [[nodiscard]] const GameState& state() const noexcept { return state_; }

    // engaged_with(state, unit, target)
    bool engaged_with_us(UnitId target) {
        if (!engaged_) engaged_ = engaged_enemy_units(state_, unit_);
        return std::find(engaged_->begin(), engaged_->end(), target) != engaged_->end();
    }
    // is_engaged(state, target)
    bool target_engaged(const Unit& target) {
        for (const auto& [id, engaged] : target_engaged_) {
            if (id == target.id) return engaged;
        }
        const bool engaged = is_engaged(state_, target);
        target_engaged_.emplace_back(target.id, engaged);
        return engaged;
    }
    // unit_visible_to_model(state, model, target) (the blockers built once per observing and target unit)
    bool visible(const Model& model, const Unit& target) {
        const auto key = std::make_pair(model.id.v, target.id.v);
        const auto it = visible_.find(key);
        if (it != visible_.end()) return it->second;
        const Unit* own = find_unit_of_model(state_, model.id);
        const auto bkey = std::make_pair(own != nullptr ? std::uint64_t{own->id.v} + 1 : 0, target.id.v);
        auto b = blockers_.find(bkey);
        if (b == blockers_.end()) b = blockers_.emplace(bkey, visibility_blockers(state_, own, target)).first;
        bool v = false;
        if (beyond_lone_operative(state_, model, target)) {
            v = false;  // 24.24 (M105, D-107): not visible to enemy models more than X" away
        } else if (state_.terrain.empty()) {
            v = visible_past(state_, model, target, b->second);
        } else {
            if (!terrain_) terrain_.emplace(state_);  // M88: shared by every declaration of this unit
            v = visible_past(*terrain_, model, target, b->second);
        }
        visible_.emplace(key, v);
        return v;
    }
    // M174b (D-189, Codex on PR 150): whether `profile` is a [BLAST] weapon for attacks at `target`: its own or a
    // granted one (`abilities`), or one a record grants only for some targets (record_attack_effects, as the attack
    // dice read it: "heavy bolters that targeted that selected unit have [BLAST 1]"), so that 10.06's and 17.03's
    // [BLAST] refusals see it. Read only when a record of the unit's side could grant [BLAST] (as before otherwise).
    bool blast_against(const WeaponAbilities& abilities, const Unit& unit, const Model& model,
                       const WeaponProfile& profile, const Unit& target) {
        if (abilities.has<ability::Blast>()) return true;
        if (!may_grant_blast_) may_grant_blast_ = record_may_grant(state_, unit.side, ability::Blast{});
        if (!*may_grant_blast_) return false;
        const RecordAttackEffects fx = record_attack_effects(state_, unit, model, profile, target);
        return std::any_of(fx.granted.begin(), fx.granted.end(), [&fx](const WeaponAbility& a) {
            return std::holds_alternative<ability::Blast>(a) && !fx.removes(a);
        });
    }

    // record_only_targets(state, unit, Ranged): M214 (D-245): read once, not for every model, weapon and target.
    const std::optional<OnlyTargets>& only_targets() {
        if (!only_) only_ = records_in_play(state_) ? record_only_targets(state_, unit_, WeaponKind::Ranged) : std::nullopt;
        return *only_;
    }

    // The 06.01 reason `target` can't be selected by `model` (only when it isn't visible). M88 (D-088): with terrain,
    // visibility_problem's (13.09, 13.10 / 13.11 or 06.01).
    std::string not_visible_reason(const Model& model, const Unit& target) const {
        if (beyond_lone_operative(state_, model, target)) return lone_operative_visibility_text(state_, model, target);
        if (state_.terrain.empty()) {
            return "06.01: " + unit_label(target.id) + " is not visible to " + model_label(model.id);
        }
        return visibility_problem(state_, model, target).text;
    }

private:
    const GameState& state_;
    const Unit& unit_;
    std::optional<std::vector<UnitId>> engaged_;
    std::vector<std::pair<UnitId, bool>> target_engaged_;
    std::map<std::pair<std::uint32_t, std::uint32_t>, bool> visible_;  // (model, target unit)
    // by (observing unit id + 1, or 0 for none; target unit)
    std::map<std::pair<std::uint64_t, std::uint32_t>, std::vector<PosedModel>> blockers_;
    std::optional<TerrainView> terrain_;  // M88: only with terrain
    std::optional<std::optional<OnlyTargets>> only_;
    std::optional<bool> may_grant_blast_;  // M174b (D-189): record_may_grant(state, unit's side, [BLAST])

public:
    bool ignore_only_ = false;  // M203 (D-233, ST3): while an "only_target" block's own eligibility is read
};

// What a declaration's checks read of its weapon profile whatever the target (M214, D-245: worked out once a profile).
struct ProfileFacts {
    ProfileFacts(const GameState& state, const Unit& unit, const Model& model, const WeaponProfile& profile)
        : abilities(weapon_abilities(state, unit, model, profile)),           // D-147: in play
          range_mm(record_weapon_range_mm(state, unit, model, profile)) {}  // M174b (D-189, WA3): the modified Range
    WeaponAbilities abilities;
    std::optional<float> range_mm;
};

bool target_ok(const Unit& unit, const Model& model, const WeaponProfile& profile, const ProfileFacts& read,
               ShootingType type, const Unit& target, TargetFacts& facts);

// M203 (D-233, ST3): an "only_target" block of ranged attacks ("it can only target that enemy unit"; with "if_eligible",
// only while one of them is an eligible target for this model and weapon, read without the block).
std::optional<std::string> only_target_problem(const Unit& unit, const Model& model, const WeaponProfile& profile,
                                               ShootingType type, const Unit& target, TargetFacts& facts) {
    if (facts.ignore_only_) return std::nullopt;
    const std::optional<OnlyTargets>& only = facts.only_targets();
    if (!only || std::find(only->units.begin(), only->units.end(), target.id) != only->units.end()) return std::nullopt;
    if (only->if_eligible) {
        facts.ignore_only_ = true;
        const ProfileFacts read(facts.state(), unit, model, profile);
        const bool eligible = std::any_of(only->units.begin(), only->units.end(), [&](UnitId id) {
            const Unit* t = facts.state().find_unit(id);
            return t != nullptr && t->side != unit.side && target_ok(unit, model, profile, read, type, *t, facts);
        });
        facts.ignore_only_ = false;
        if (!eligible) return std::nullopt;
    }
    return "D-233: " + unit_label(unit.id) + " can only target the units " + record_name(facts.state(), only->record) +
           " selected";
}

// 10.07 (M101, D-103): an [INDIRECT FIRE] weapon fired in indirect shooting.
bool indirect_at(ShootingType type, const WeaponAbilities& abilities) {
    return type == ShootingType::Indirect && abilities.has<ability::IndirectFire>();
}

// 04.02 / 10.06: the target rules for one declaration (the target unit exists and is an enemy).
// D-097 (M96): 15.09 snap shooting: only an enemy unit within 24" of the unit (D-009: unit to unit).
bool within_snap_range(const Unit& unit, const Unit& target) {
    const auto d = unit_distance(unit, target);
    return d.has_value() && within(*d, inches_to_mm(24.0f));
}

std::optional<std::string> target_problem(const Unit& unit, const Model& model, const WeaponProfile& profile,
                                          ShootingType type, const Unit& target, TargetFacts& facts) {
    const WeaponAbilities abilities = weapon_abilities(facts.state(), unit, model, profile);  // D-147: in play
    const bool close_quarters = type == ShootingType::CloseQuarters;
    const bool snap = type == ShootingType::Snap;
    if (auto p = hunter_problem(profile, target)) return p;  // app 04.01.03 (M136, D-138)
    if ((std::find(unit.phase_flags.cannot_target.begin(), unit.phase_flags.cannot_target.end(), target.id) != unit.phase_flags.cannot_target.end())) {  // M168b (D-175): Formless Horror
        return "D-175: " + unit_label(unit.id) + " cannot target " + unit_label(target.id) + " this phase (a rule)";
    }
    if (auto p = only_target_problem(unit, model, profile, type, target, facts)) return p;  // M203 (D-233, ST3)
    if (snap && !within_snap_range(unit, target)) {
        return "15.09: " + unit_label(target.id) + " is not within 24\" of " + unit_label(unit.id) +
               " (snap shooting)";
    }
    if (snap && record_overwatch_forbidden(facts.state(), target)) {  // M161 (D-167, S2)
        return "15.08 (D-167): enemy units cannot use Fire Overwatch to shoot at " + unit_label(target.id) + " (a rule)";
    }
    if (snap && facts.target_engaged(target)) {
        // 07.02.01 Out of Phase Rules (app, D-097): 17.03 is "in your Shooting phase", so an engaged MONSTER/VEHICLE
        // unit is no exception when snap shooting.
        return "04.02: " + unit_label(target.id) + " is engaged; targets must be unengaged (snap shooting: 17.03 "
               "applies only in your Shooting phase)";
    }
    const bool monster_vehicle = is_monster_or_vehicle(unit, model);
    const bool target_engaged_with_us = facts.engaged_with_us(target.id);
    // M174b (D-189, Codex on PR 150): a [BLAST] granted for attacks at this target counts too (read only where needed).
    const auto blast = [&] { return facts.blast_against(abilities, unit, model, profile, target); };
    // M168b (D-175): a close_quarters block naming the weapon (Siege Shield) lets it target an enemy unit engaged with its
    // unit: neither [BLAST] check below refuses it (Codex review).
    const auto rule_allows = [&] {
        return close_quarters && target_engaged_with_us &&
               record_close_quarters_allows(facts.state(), unit, model, profile, target);
    };
    if (close_quarters && !monster_vehicle) {
        // 10.06 Non-MONSTER/Non-VEHICLE Models: only enemy units engaged with your unit.
        if (!target_engaged_with_us) {
            return "10.06: " + model_label(model.id) + " can only target enemy units engaged with " +
                   unit_label(unit.id) + " in close-quarters shooting";
        }
    } else if (close_quarters && target_engaged_with_us) {
        // 10.06 MONSTER/VEHICLE Models: may target units they are engaged with, except with [BLAST] (M168b, D-175:
        // unless a close_quarters block names the weapon: Siege Shield).
        if (blast() && !rule_allows()) {
            return "10.06: '" + profile.name + "' is a [BLAST] weapon and cannot target " + unit_label(target.id) +
                   ", which " + unit_label(unit.id) + " is engaged with";
        }
    } else if (facts.target_engaged(target) && !unit_is_monster_or_vehicle(target) &&
               !engagement_lifted(facts.state(), target, true)) {
        // 17.03: in your Shooting phase, enemy MONSTER/VEHICLE units that are engaged can be selected as targets.
        // M168b (D-175): so can a unit engaged only with FORTIFICATIONs holding the rule (Fortification). M210 (D-240,
        // LA3): or only with units it isn't considered engaged with for selecting targets (CALLOUS SACRIFICE).
        return "04.02: " + unit_label(target.id) + " is engaged; targets must be unengaged";
    }
    if (facts.target_engaged(target) && unit_is_monster_or_vehicle(target) && blast() && !rule_allows() &&
        !engagement_lifted(facts.state(), target, false)) {
        // Rules Appendix FAQ and the 17.03 diagram: [BLAST] weapons cannot target an engaged MONSTER/VEHICLE unit
        // (D-073).
        return "17.03: '" + profile.name + "' is a [BLAST] weapon and cannot target " + unit_label(target.id) +
               ", an engaged MONSTER/VEHICLE unit (Rules Appendix FAQ)";
    }
    // 24.24 (M105, D-107): a Lone Operative unit "cannot be targeted by [INDIRECT FIRE] weapons unless the attacking
    // model is within X" of this unit", in any shooting type.
    if (abilities.has<ability::IndirectFire>() && beyond_lone_operative(facts.state(), model, target)) {
        return lone_operative_indirect_text(facts.state(), model, target, profile.name);
    }
    // 10.07 (M101, D-103): "[INDIRECT FIRE] weapons in your unit can target units that are not visible to the attacking
    // model" in indirect shooting; every other weapon needs visibility as usual.
    if (!indirect_at(type, abilities) && !facts.visible(model, target)) {
        return facts.not_visible_reason(model, target);
    }
    if (auto p = record_targetable_problem(facts.state(), model, target)) return p;  // M161 (D-167, G4)
    // M174b (D-189, WA3): the Range as the records modify it.
    const std::optional<float> range = record_weapon_range_mm(facts.state(), unit, model, profile);
    if (!target_within_range_mm(model, range, target)) {
        return "04.02: " + unit_label(target.id) + " is not within range (" + format_inches(*range) + ") of " +
               model_label(model.id) + "'s '" + profile.name + "'";
    }
    return std::nullopt;
}

// M54: !target_problem(...), with the same checks, range before visibility (only the answer is needed, not
// which rule it breaks first, so the cheap test goes first; M214, D-245: the range before everything else).
bool target_ok(const Unit& unit, const Model& model, const WeaponProfile& profile, const ProfileFacts& read,
               ShootingType type, const Unit& target, TargetFacts& facts) {
    if (!target_within_range_mm(model, read.range_mm, target)) return false;  // 04.02
    const WeaponAbilities& abilities = read.abilities;
    const bool close_quarters = type == ShootingType::CloseQuarters;
    if (hunter_problem(profile, target)) return false;  // app 04.01.03 (M136, D-138)
    if ((std::find(unit.phase_flags.cannot_target.begin(), unit.phase_flags.cannot_target.end(), target.id) != unit.phase_flags.cannot_target.end())) return false;  // M168b (D-175)
    if (only_target_problem(unit, model, profile, type, target, facts)) return false;  // M203 (D-233, ST3)
    if (type == ShootingType::Snap && (!within_snap_range(unit, target) || facts.target_engaged(target) ||
                                       record_overwatch_forbidden(facts.state(), target))) {
        return false;  // 15.09, 04.02 (07.02.01: no 17.03 exception)
    }
    const bool monster_vehicle = is_monster_or_vehicle(unit, model);
    const bool target_engaged_with_us = facts.engaged_with_us(target.id);
    const auto blast = [&] { return facts.blast_against(abilities, unit, model, profile, target); };  // D-189 (Codex)
    const auto rule_allows = [&] {
        return close_quarters && target_engaged_with_us &&
               record_close_quarters_allows(facts.state(), unit, model, profile, target);  // D-175
    };
    if (close_quarters && !monster_vehicle) {
        if (!target_engaged_with_us) return false;  // 10.06
    } else if (close_quarters && target_engaged_with_us) {
        if (blast() && !rule_allows()) {
            return false;  // 10.06 (D-175: Siege Shield)
        }
    } else if (facts.target_engaged(target) && !unit_is_monster_or_vehicle(target) &&
               !engagement_lifted(facts.state(), target, true)) {
        return false;  // 04.02 (17.03: an engaged MONSTER/VEHICLE unit can be targeted; D-175, D-240: lifted)
    }
    if (facts.target_engaged(target) && unit_is_monster_or_vehicle(target) && blast() && !rule_allows() &&
        !engagement_lifted(facts.state(), target, false)) {
        return false;  // 17.03, Rules Appendix FAQ (D-073; D-175: Siege Shield)
    }
    // 24.24 (M105, D-107): no [INDIRECT FIRE] weapon from more than a Lone Operative's X" away.
    if (abilities.has<ability::IndirectFire>() && beyond_lone_operative(facts.state(), model, target)) return false;
    if (record_targetable_problem(facts.state(), model, target)) return false;  // M161 (D-167, G4)
    // 06.01 (10.07: not for an [INDIRECT FIRE] weapon in indirect shooting)
    return indirect_at(type, abilities) || facts.visible(model, target);
}

// M210 (D-240, LA4): the Deathstrike missile's "Plasma Warhead": "The bearer can only shoot with this weapon in your
// Shooting phase, and only if it Remained Stationary this turn and you did not use its Deathstrike Missile ability to
// Designate Target or Adjust Target this phase"; its attacks are resolved for each unit within 6" of the centre of its
// marker, so it needs one. Never in a rule's own shooting (app 07.02.01 Out of Phase Rules).
bool is_plasma_warhead(const WeaponProfile& profile) {
    return std::any_of(profile.abilities.begin(), profile.abilities.end(),
                       [](const WeaponAbility& a) { return std::holds_alternative<ability::PlasmaWarhead>(a); });
}

std::optional<std::string> plasma_warhead_problem(const GameState& state, const Unit& unit, const WeaponProfile& profile,
                                                  ShootingType type) {
    const std::string tail = " ('" + profile.name + "', Plasma Warhead)";
    if (type == ShootingType::Snap || !own_shooting_phase(state, unit)) {
        return "D-240: " + unit_label(unit.id) + " can only shoot with it in your Shooting phase" + tail;
    }
    if (!unit.turn_flags.remained_stationary) {
        return "D-240: " + unit_label(unit.id) + " did not Remain Stationary this turn" + tail;
    }
    if (unit.phase_flags.placed_marker) {
        return "D-240: " + unit_label(unit.id) + " placed or moved its marker this phase" + tail;
    }
    if (target_marker(state, unit) == nullptr) {
        return "D-240: " + unit_label(unit.id) + " has no marker on the battlefield" + tail;
    }
    return std::nullopt;
}

// M54: the checks of declaration_problem that don't depend on the target, as a yes/no (04.01, D-026, D-071,
// 10.05, 10.06). D-069: a random A or D is rolled, so it is no reason to refuse (D-002 is replaced).
bool profile_selectable(const GameState& state, const Unit& unit, const Model& model, const Weapon& weapon,
                        const WeaponProfile& profile, ShootingType type) {
    const bool plasma = is_plasma_warhead(profile);  // M210 (D-240): no range, no target
    if (profile.kind != WeaponKind::Ranged || (!profile.range_mm && !plasma)) return false;
    if (plasma && plasma_warhead_problem(state, unit, profile, type)) return false;
    const WeaponAbilities abilities = weapon_abilities(state, unit, model, profile);  // D-147: in play
    if (unimplemented_ability_problem(profile)) return false;
    if (one_shot_problem(weapon, profile)) return false;  // 24.26 (M100, D-102)
    if (type == ShootingType::Assault && !abilities.has<ability::Assault>()) return false;
    if (type == ShootingType::CloseQuarters && !is_monster_or_vehicle(unit, model) && !is_close_quarters(abilities)) {
        return false;
    }
    return true;
}

// M54: shot_options' walk (model, weapon, profile, target order), calling `found` with each valid declaration
// until it returns false. A declaration is valid exactly when declaration_problem finds nothing.
template <typename Found>
void for_each_shot_option(const GameState& state, const Unit& unit, ShootingType type, Found found) {
    TargetFacts facts(state, unit);
    for (const Model& model : unit.models) {
        for (std::size_t w = 0; w < model.weapons.size(); ++w) {
            if (!rule_shooting_allows(state, unit.id, model, model.weapons[w])) continue;  // M203 (D-233, ST3)
            for (std::size_t p = 0; p < model.weapons[w].profiles.size(); ++p) {
                const WeaponProfile& profile = model.weapons[w].profiles[p];
                if (!profile_selectable(state, unit, model, model.weapons[w], profile, type)) continue;
                const ProfileFacts read(state, unit, model, profile);
                for (const Unit& target : state.units) {
                    if (target.side == unit.side || is_destroyed(target)) {
                        continue;
                    }
                    // M210 (D-240): a Plasma Warhead's declaration names an enemy unit its attacks are resolved against.
                    const bool ok = is_plasma_warhead(profile) ? within_plasma_warhead(target_marker(state, unit)->position, target)
                                                               : target_ok(unit, model, profile, read, type, target, facts);
                    if (ok && !found(ShotDeclaration{model.id, w, p, target.id})) {
                        return;
                    }
                }
            }
        }
    }
}

// The checks on one declaration on its own (not 24.07 or duplicates, which need all of them).
std::optional<std::string> declaration_problem(const GameState& state, const Unit& unit, ShootingType type,
                                               const ShotDeclaration& shot, TargetFacts& facts) {
    const Model* model = find_model(unit, shot.model);
    if (model == nullptr) {
        return "04.01: " + model_label(shot.model) + " is not a model in " + unit_label(unit.id);
    }
    if (shot.weapon_index >= model->weapons.size()) {
        return "04.01: " + model_label(shot.model) + " has no weapon " + std::to_string(shot.weapon_index);
    }
    const Weapon& weapon = model->weapons[shot.weapon_index];
    if (shot.profile_index >= weapon.profiles.size()) {
        return "04.01: '" + weapon.name + "' has no profile " + std::to_string(shot.profile_index);
    }
    const WeaponProfile& profile = weapon.profiles[shot.profile_index];
    const bool plasma = is_plasma_warhead(profile);  // M210 (D-240): no range, no target
    if (profile.kind != WeaponKind::Ranged || (!profile.range_mm && !plasma)) {
        return "04.01: '" + profile.name + "' is not a ranged weapon; models shoot with ranged weapons";
    }
    if (auto p = unimplemented_ability_problem(profile)) return p;  // D-026, D-071 (D-069: random A / D are rolled)
    if (auto p = one_shot_problem(weapon, profile)) return p;       // 24.26 (M100, D-102)
    const WeaponAbilities abilities = weapon_abilities(state, unit, *model, profile);  // D-147: in play
    if (type == ShootingType::Assault && !abilities.has<ability::Assault>()) {
        return "10.05: '" + profile.name + "' is not an [ASSAULT] weapon; assault shooting can only select "
                                           "[ASSAULT] weapons";
    }
    if (type == ShootingType::CloseQuarters && !is_monster_or_vehicle(unit, *model) && !is_close_quarters(abilities)) {
        return "10.06: '" + profile.name + "' is not a [CLOSE-QUARTERS] weapon; non-MONSTER/VEHICLE models can "
                                           "only select [CLOSE-QUARTERS] weapons";
    }
    const Unit* target = state.find_unit(shot.target);
    if (target == nullptr || target->side == unit.side) {
        return "04.02: the target of '" + profile.name + "' must be an enemy unit";
    }
    if (is_destroyed(*target)) {
        return "04.02: " + unit_label(shot.target) + " is not on the battlefield";
    }
    if (plasma) {
        // M210 (D-240): "do not select a target": the declaration names one enemy unit its attacks are resolved against
        // (own decision: it is shot only while there is one), and no rule about a target applies.
        if (auto p = plasma_warhead_problem(state, unit, profile, type)) return p;
        if (!within_plasma_warhead(target_marker(state, unit)->position, *target)) {
            return "D-240: " + unit_label(target->id) + " is not within 6\" of the centre of " + unit_label(unit.id) +
                   "'s marker ('" + profile.name + "', Plasma Warhead)";
        }
        return std::nullopt;
    }
    return target_problem(unit, *model, profile, type, *target, facts);
}

}  // namespace

std::string_view shooting_type_name(ShootingType t) { return info(t).name; }
std::string_view shooting_type_rule(ShootingType t) { return info(t).rule; }

std::optional<ShootingType> shooting_type_from_name(std::string_view name) {
    for (const auto& i : kShootingTypes) {
        if (i.name == name) return i.type;
    }
    return std::nullopt;
}

std::optional<std::string> unit_shoot_problem(const GameState& state, const Unit& unit) {
    if (is_destroyed(unit)) {
        return "10.02: " + unit_label(unit.id) + " is not on the battlefield";
    }
    if (unit.phase_flags.selected_to_shoot) {
        return "10.02: " + unit_label(unit.id) + " has already been selected to shoot this phase";
    }
    // M150 (D-152): unless a record makes it eligible to shoot in a turn in which it Fell Back (Eager for Vengeance).
    if (unit.turn_flags.fell_back && !record_eligible_after(state, unit, false, MoveType::FallBack)) {
        return "09.07: " + unit_label(unit.id) + " made a fall-back move this turn and is not eligible to shoot";
    }
    if (record_ineligible(state, unit, false)) {  // M161 (D-167, G4)
        return "10.02 (D-167): " + unit_label(unit.id) + " is not eligible to shoot (a rule)";
    }
    if (action_bars_shooting(state, unit)) {  // M108 (D-110); M174b (D-189, AC1)
        return "16.01: " + unit_label(unit.id) + " started an action this turn and is not eligible to shoot";
    }
    if (unit.turn_flags.cannot_shoot) {  // M111 (D-113)
        return "24.14: " + unit_label(unit.id) + " was embarked within a TRANSPORT that resolved its Firing Deck this "
               "turn, so it is not eligible to shoot until the end of the turn";
    }
    return std::nullopt;
}

std::optional<std::string> shooting_type_problem(const GameState& state, const Unit& unit, ShootingType type) {
    const std::string rule(shooting_type_rule(type));
    const std::string who = unit_label(unit.id);
    const bool engaged = is_engaged(state, unit);
    const bool advanced = unit.turn_flags.advanced;
    // M150 (D-152): a record that makes the unit eligible to shoot in a turn in which it Advanced lifts the bar.
    const bool barred = advanced && !record_eligible_after(state, unit, false, MoveType::Advance);
    switch (type) {
        case ShootingType::Normal:
            if (engaged) return rule + ": " + who + " is engaged; normal shooting needs an unengaged unit";
            if (barred) return rule + ": " + who + " made an advance move this turn";
            return std::nullopt;
        case ShootingType::Assault:
            if (engaged) return rule + ": " + who + " is engaged; assault shooting needs an unengaged unit";
            if (!advanced) return rule + ": " + who + " did not make an advance move this turn";
            if (!unit_has_ranged_profile(unit, [&state, &unit](const Model& m, const WeaponProfile& p) {
                    return weapon_abilities(state, unit, m, p).has<ability::Assault>();
                })) {
                return rule + ": " + who + " has no [ASSAULT] weapons";  // 24.04
            }
            return std::nullopt;
        case ShootingType::CloseQuarters:
            if (!engaged) return rule + ": " + who + " is unengaged; close-quarters shooting needs an engaged unit";
            if (barred) return rule + ": " + who + " made an advance move this turn";
            if (!unit_is_monster_or_vehicle(unit) && !unit_has_ranged_profile(unit, [&state, &unit](const Model& m, const WeaponProfile& p) {
                    return is_close_quarters(weapon_abilities(state, unit, m, p));
                })) {
                return rule + ": " + who + " has no [CLOSE-QUARTERS] weapons and is not a MONSTER/VEHICLE unit";
            }
            return std::nullopt;
        case ShootingType::Snap:
            // D-097: 15.08 Fire Overwatch's unit is unengaged (its ELIGIBLE IF is the rule that allows it).
            if (engaged) return rule + ": " + who + " is engaged; Fire Overwatch's snap shooting needs an unengaged unit";
            return std::nullopt;
        case ShootingType::Indirect:
            // 10.07 (M101, D-103): unengaged, no advance move this turn, one or more [INDIRECT FIRE] weapons.
            if (engaged) return rule + ": " + who + " is engaged; indirect shooting needs an unengaged unit";
            if (barred) return rule + ": " + who + " made an advance move this turn";
            // M161 (D-167, G2): or one a record grants it now.
            if (!has_indirect_fire_weapon(state, unit)) return rule + ": " + who + " has no [INDIRECT FIRE] weapons";  // 24.19
            return std::nullopt;
    }
    throw std::logic_error("invalid ShootingType");
}

std::vector<ShootingType> eligible_shooting_types(const GameState& state, const Unit& unit) {
    std::vector<ShootingType> out;
    if (unit_shoot_problem(state, unit)) {
        return out;
    }
    for (const auto& i : kShootingTypes) {
        // D-097: snap shooting is never one of 10.02's shooting types (15.09: only as a rule allows it).
        if (i.type != ShootingType::Snap && !shooting_type_problem(state, unit, i.type)) {
            out.push_back(i.type);
        }
    }
    return out;
}

bool model_visible_to_model(const GameState& state, const Model& observer, const Unit& observed_unit,
                            const Model& observed) {
    if (beyond_lone_operative(state, observer, observed_unit)) return false;  // 24.24 (M105, D-107)
    const std::vector<PosedModel> blockers =
        visibility_blockers(state, find_unit_of_model(state, observer.id), observed_unit);
    if (state.terrain.empty()) return sees_past_models(state, posed_of(observer), posed_of(observed), blockers);
    TerrainView view(state);  // M88 (D-088)
    return model_visible(view, observer, observed_unit, observed, blockers);
}

bool has_indirect_fire_weapon(const Unit& unit) {
    return unit_has_ranged_profile(unit, [&unit](const Model& m, const WeaponProfile& p) {
        return weapon_abilities(unit, m, p).has<ability::IndirectFire>();
    });
}

bool has_indirect_fire_weapon(const GameState& state, const Unit& unit) {
    if (has_indirect_fire_weapon(unit) || !records_in_play(state)) return has_indirect_fire_weapon(unit);
    return unit_has_ranged_profile(unit, [&](const Model& m, const WeaponProfile& p) {
        return weapon_abilities(state, unit, m, p).has<ability::IndirectFire>();
    });
}

bool may_shoot_indirect(const GameState& state, const Unit& unit) {
    return has_indirect_fire_weapon(unit) || record_may_grant(state, unit.side, ability::IndirectFire{});
}

bool unit_visible_to_side(const GameState& state, Side side, const Unit& target) {
    for (const Unit& u : state.units) {
        if (u.side != side) continue;
        for (const Model& m : u.models) {
            if (unit_visible_to_model(state, m, target)) return true;
        }
    }
    return false;
}

bool unit_visible_to_model(const GameState& state, const Model& observer, const Unit& target) {
    if (beyond_lone_operative(state, observer, target)) return false;  // 24.24 (M105, D-107)
    const std::vector<PosedModel> blockers = visibility_blockers(state, find_unit_of_model(state, observer.id), target);
    if (state.terrain.empty()) return visible_past(state, observer, target, blockers);
    TerrainView view(state);  // M88 (D-088)
    return visible_past(view, observer, target, blockers);
}

bool target_within_range(const Model& model, const WeaponProfile& profile, const Unit& target) {
    return target_within_range_mm(model, profile.range_mm, target);
}

bool target_within_range_mm(const Model& model, std::optional<float> range_mm, const Unit& target) {
    if (!range_mm) {
        return false;
    }
    const BasePose from = pose_of(model);  // D-074: each base with its facing
    // D-009 Within, 01.04 edge to edge: the closest of the target's models is (M214, D-245: one of them is).
    return std::any_of(target.models.begin(), target.models.end(),
                       [&](const Model& t) { return bases_within(from, pose_of(t), *range_mm); });
}

std::vector<std::string> shot_problems(const GameState& state, const Unit& unit, ShootingType type,
                                       std::span<const ShotDeclaration> shots) {
    std::vector<std::string> out;
    if (shots.empty()) {
        // M210 (D-240): a unit with a rule it uses as it is selected to shoot ("in addition to resolving this model's
        // ranged attacks": Designate Target, Adjust Target) can be selected with no weapon to shoot.
        if (type != ShootingType::Snap && places_target_marker(state, unit)) return out;
        out.push_back("D-016: select at least one weapon and target for " + unit_label(unit.id) +
                      " (an empty Shoot action is the template legal_actions returns)");
        return out;
    }
    TargetFacts facts(state, unit);  // M54: shared by the declarations (the same queries, asked once)
    for (std::size_t i = 0; i < shots.size(); ++i) {
        if (auto p = declaration_problem(state, unit, type, shots[i], facts)) {
            out.push_back(std::move(*p));
            continue;
        }
        for (std::size_t j = 0; j < i; ++j) {
            if (shots[j].model == shots[i].model && shots[j].weapon_index == shots[i].weapon_index) {
                // 04.01 selects weapons, and each fires one profile (D-001, D-016).
                out.push_back("04.01: " + model_label(shots[i].model) + " selected weapon " +
                              std::to_string(shots[i].weapon_index) + " more than once (D-016: one profile and "
                              "one target per weapon)");
                break;
            }
        }
    }
    if (out.empty() && type == ShootingType::Snap) {
        // 15.09: only one enemy unit can be targeted.
        for (const ShotDeclaration& s : shots) {
            if (s.target != shots.front().target) {
                out.push_back("15.09: snap shooting can only target one enemy unit (" + unit_label(shots.front().target) +
                              " and " + unit_label(s.target) + " are both targeted)");
                break;
            }
        }
    }
    if (!out.empty() || type == ShootingType::CloseQuarters) {
        return out;
    }
    // 24.07: in another shooting type, each non-MONSTER/VEHICLE model selects either its
    // [CLOSE-QUARTERS] weapons or its other ranged weapons, not both.
    for (const Model& model : unit.models) {
        if (is_monster_or_vehicle(unit, model)) {
            continue;
        }
        bool cq = false;
        bool other = false;
        for (const ShotDeclaration& s : shots) {
            if (s.model == model.id) {
                const WeaponProfile& p = model.weapons[s.weapon_index].profiles[s.profile_index];
                (is_close_quarters(weapon_abilities(state, unit, model, p)) ? cq : other) = true;
            }
        }
        if (cq && other) {
            out.push_back("24.07: " + model_label(model.id) + " can select either its [CLOSE-QUARTERS] weapons or "
                          "its other ranged weapons, not both");
        }
    }
    return out;
}

std::vector<ShotDeclaration> shot_options(const GameState& state, const Unit& unit, ShootingType type) {
    std::vector<ShotDeclaration> out;
    for_each_shot_option(state, unit, type, [&](const ShotDeclaration& shot) {
        out.push_back(shot);
        return true;
    });
    return out;
}

bool has_shot_option(const GameState& state, const Unit& unit, ShootingType type) {
    bool any = false;
    for_each_shot_option(state, unit, type, [&](const ShotDeclaration&) {
        any = true;
        return false;  // the first one is enough
    });
    return any;
}

std::vector<HitModifierRule> hit_modifier_rules_for(const HitRuleFacts& f) {
    std::vector<HitModifierRule> out;
    // 10.06 MONSTER/VEHICLE Models: -1 to hit unless a [CLOSE-QUARTERS] weapon targets a unit this unit is engaged with.
    if (f.close_quarters_monster_vehicle_model && !f.close_quarters_at_engaged && !f.no_close_quarters_penalty) {
        out.push_back(HitModifierRule::CloseQuartersMonster);
    }
    // 17.03: -1 to hit a ranged attack at an engaged enemy MONSTER/VEHICLE unit, excluding attacks made with
    // [CLOSE-QUARTERS] weapons by models in a unit engaged with the target. Both modifiers count; D-011 caps the net at
    // the hit roll (D-073).
    if (f.target_engaged_monster_vehicle && !f.close_quarters_at_engaged) {
        out.push_back(HitModifierRule::EngagedMonsterTarget);
    }
    if (f.fortification_target) out.push_back(HitModifierRule::Fortification);  // M168b (D-175)
    return out;
}

bool cover_can_apply(const WeaponAbilities& weapon) {
    return !ignores_hit_penalties(weapon) && !weapon.has<ability::IgnoresCover>();
}

AttackContext shooting_context(const GameState& state, const Unit& unit, ShootingType type) {
    AttackContext context;
    context.type = AttackType::Shooting;
    context.snap_shooting = type == ShootingType::Snap;  // D-097: 15.09
    // 24.16: unengaged, not set up on the battlefield this turn (M110, D-112: an ingress move, 20.04), and no model has
    // moved more than 3" this turn. D-097: "in your Shooting phase", so never when snap shooting (07.02.01 Out of Phase
    // Rules).
    context.heavy_conditions_met = !context.snap_shooting && !is_engaged(state, unit) &&
                                   !unit.turn_flags.set_up_this_turn && !unit.turn_flags.moved_over_3in;
    // M207 (D-237): a rule's shooting whose hits need an unmodified 6 (Counterstrategist).
    context.hits_on_sixes = type != ShootingType::Snap && state.flow.rule_shooter &&
                            state.flow.rule_shooter->unit == unit.id && state.flow.rule_shooter->hits_on_sixes;
    context.charged = unit.turn_flags.made_charge_move && !unit.turn_flags.no_charge_bonus;  // 24.21 [LANCE] (M99, D-101): any weapon with the ability
    return context;
}

bool within_plasma_warhead(const Position& marker, const Unit& unit) {
    const BasePose centre{marker, Base{BaseShape::Round, 0.0f, 0.0f}, 0.0f};
    const std::optional<float> d = model_distance_to_unit(centre, unit);
    return d && within(*d, inches_to_mm(kPlasmaWarheadIn));
}

std::vector<ShotDeclaration> resolved_shots(const GameState& state, const Unit& unit,
                                            std::span<const ShotDeclaration> shots) {
    std::vector<ShotDeclaration> out;
    for (const ShotDeclaration& s : shots) {
        const Model* model = find_model(unit, s.model);
        const RuleMarker* marker =
            model != nullptr && is_plasma_warhead(model->weapons.at(s.weapon_index).profiles.at(s.profile_index))
                ? target_marker(state, unit)
                : nullptr;
        if (marker == nullptr) {
            out.push_back(s);
            continue;
        }
        const auto each = [&](auto of) {
            for (const Unit& u : state.units) {
                if (is_destroyed(u) || !of(u) || !within_plasma_warhead(marker->position, u)) continue;
                ShotDeclaration at = s;
                at.target = u.id;
                out.push_back(at);
            }
        };
        each([&unit](const Unit& u) { return u.side != unit.side; });
        each([&unit](const Unit& u) { return u.side == unit.side && u.id != unit.id; });
        each([&unit](const Unit& u) { return u.id == unit.id; });
    }
    return out;
}

std::vector<WeaponSelection> make_weapon_selections(const GameState& state, const Unit& unit, ShootingType type,
                                                    std::span<const ShotDeclaration> shots) {
    std::vector<WeaponSelection> out;
    // M88 (D-089): 13.08 per attacking model and target unit, worked out once each (only with terrain).
    std::optional<TerrainView> view;
    std::map<std::pair<std::uint32_t, std::uint32_t>, bool> cover;
    std::map<std::uint32_t, bool> seen_by_side;  // D-103 (10.07): by target unit
    for (const ShotDeclaration& s : shots) {
        WeaponSelection sel = select_weapon_target(state, s.model, s.weapon_index, s.profile_index, s.target);
        const Model& model = *find_model(unit, s.model);
        const WeaponProfile& profile = model.weapons[s.weapon_index].profiles[s.profile_index];
        const WeaponAbilities abilities = weapon_abilities(state, unit, model, profile);  // D-147: in play
        sel.no_target = is_plasma_warhead(profile);  // M210 (D-240)
        // Both exceptions: a [CLOSE-QUARTERS] weapon at a unit this unit is engaged with.
        std::optional<bool> cq_at_engaged;
        const auto close_quarters_at_engaged = [&] {
            if (!cq_at_engaged) cq_at_engaged = is_close_quarters(abilities) && engaged_with(state, unit, s.target);
            return *cq_at_engaged;
        };
        // 24.29 [PSYCHIC] (M100, D-102): "you can ignore any or all modifiers to that attack's BS ... and any or all
        // modifiers to the hit roll": the ones that worsen the attack are ignored (app 02.02.02), so neither -1 below
        // nor the benefit of cover is recorded for it.
        const bool penalties = !ignores_hit_penalties(abilities);
        const Unit* target = state.find_unit(s.target);
        if (penalties) {
            HitRuleFacts f;
            f.close_quarters_monster_vehicle_model =
                type == ShootingType::CloseQuarters && is_monster_or_vehicle(unit, model);
            f.target_engaged_monster_vehicle =
                target != nullptr && unit_is_monster_or_vehicle(*target) && is_engaged(state, *target);
            f.close_quarters_at_engaged = (f.close_quarters_monster_vehicle_model || f.target_engaged_monster_vehicle) &&
                                          close_quarters_at_engaged();
            if (records_in_play(state)) {  // M168b (D-175): Siege Shield, Fortification
                const std::optional<RecordCloseQuarters> cq = record_close_quarters(state, unit, model);
                // M203 (D-233, AT4): but the attacks of a weapon of its "except" abilities (Ceaseless Cannonade).
                f.no_close_quarters_penalty = cq && cq->no_hit_penalty && !record_close_quarters_penalty_kept(*cq, profile);
                f.fortification_target = target != nullptr && !abilities.has<ability::CloseQuarters>() &&
                                         fortification_engaged_only(state, *target);
            }
            for (const HitModifierRule r : hit_modifier_rules_for(f)) {
                sel.hit_modifier -= 1;
                sel.hit_modifier_rules.push_back(r);
            }
        }
        // 10.07 (M101, D-103): each attack of an [INDIRECT FIRE] weapon in indirect shooting: "the target has the
        // benefit of cover against that attack" (terrain or not; not against [IGNORES COVER], 24.18, and a [PSYCHIC]
        // weapon ignores the worsened BS, 24.29), and "an unmodified hit roll of 1-5 fails, unless your unit remained
        // stationary this turn and the target is visible to one or more friendly units, in which case an unmodified
        // hit roll of 1-3 fails instead".
        if (indirect_at(type, abilities) && target != nullptr) {
            if (cover_can_apply(abilities)) sel.benefit_of_cover = true;
            auto seen = seen_by_side.find(s.target.v);
            if (seen == seen_by_side.end()) {
                seen = seen_by_side.emplace(s.target.v, unit_visible_to_side(state, unit.side, *target)).first;
            }
            sel.hit_fails_to = unit.turn_flags.remained_stationary && seen->second ? 3 : 5;
        }
        // 24.33 Stealth (M105, D-107): "each time a ranged attack targets that unit, that unit has the benefit of cover
        // against that attack", terrain or not; not against [IGNORES COVER] (24.18: "including from rules that give a
        // model or unit the benefit of cover (e.g. Stealth)"), and a [PSYCHIC] weapon ignores the worsened BS (24.29).
        if (cover_can_apply(abilities) && !sel.benefit_of_cover && target != nullptr && has_stealth(state, *target)) {
            sel.benefit_of_cover = true;
        }
        // 22.05 Plunging Fire (M146, D-148): "each time a model makes a ranged attack that targets a visible unit
        // containing one or more models on ground level" (every model is, in 2D), "the attacking model has the TOWERING
        // keyword and the target unit is within 12"": improve the BS by 1. 23.03: not by or at AIRCRAFT.
        if (target != nullptr && model_has_keyword(unit, model, "Towering") && !is_aircraft(unit) &&
            !is_aircraft(*target)) {
            const std::optional<float> d = model_distance_to_unit(pose_of(model), *target);
            sel.plunging_fire = d && within(*d, inches_to_mm(12.0f)) &&
                                (!indirect_at(type, abilities) || unit_visible_to_model(state, model, *target));
        }
        // M146 (D-148): a record's benefit of cover (13.08), as Stealth's: not against [IGNORES COVER], and a [PSYCHIC]
        // weapon ignores the worsened BS.
        if (cover_can_apply(abilities) && !sel.benefit_of_cover && target != nullptr && record_cover(state, *target)) {
            sel.benefit_of_cover = true;
        }
        // 15.10 Smokescreen (M112, D-114): the target is the SMOKE unit, or a unit not fully visible to the attacking
        // model because of the SMOKE unit's models; not against [IGNORES COVER] (24.18), and a [PSYCHIC] weapon ignores
        // the worsened BS (24.29), as for Stealth.
        if (cover_can_apply(abilities) && !sel.benefit_of_cover && target != nullptr &&
            smokescreen_cover(state, model, *target)) {
            sel.benefit_of_cover = true;
        }
        // M168b (D-175): Malign Cover, as Smokescreen with the Noctilith Crown's models.
        if (cover_can_apply(abilities) && !sel.benefit_of_cover && target != nullptr && records_in_play(state) &&
            malign_cover(state, unit, *target)) {
            sel.benefit_of_cover = true;
        }
        // M181 (D-198, F7): Selfless Protector, as Malign Cover with the Knight Defender's models (an IMPERIAL KNIGHTS
        // target). The review of M181: 13.08's "if every model in that unit meets one or more of the conditions": each
        // model is an IMPERIAL KNIGHTS model the Knight Defender screens, or meets 13.08's own.
        if (cover_can_apply(abilities) && !sel.benefit_of_cover && target != nullptr && records_in_play(state) &&
            selfless_protector(state, unit, *target)) {
            if (!view) view.emplace(state);
            sel.benefit_of_cover = std::all_of(target->models.begin(), target->models.end(), [&](const Model& m) {
                return selfless_protector(state, unit, *target, &m).has_value() ||
                       model_meets_cover(*view, model, *target, m);
            });
        }
        // M203 (D-233, CV1): a record's screen (15.10's reading, or D-198's: every model screened or meeting 13.08).
        if (cover_can_apply(abilities) && !sel.benefit_of_cover && target != nullptr &&
            any_record(state, &RuleRecord::has_screen)) {
            if (!view) view.emplace(state);
            sel.benefit_of_cover = record_screen_cover(state, unit, model, *target, [&](const Model& m) {
                return !state.terrain.empty() && model_meets_cover(*view, model, *target, m);
            });
        }
        // 24.18 (M90, D-091): the target can't have the benefit of cover against an [IGNORES COVER] weapon's attacks.
        if (cover_can_apply(abilities) && !sel.benefit_of_cover && !state.terrain.empty() && target != nullptr) {
            // 13.08 (D-089): decided when the targets are selected; models lost later don't change it.
            if (!view) view.emplace(state);
            const auto key = std::make_pair(s.model.v, s.target.v);
            auto it = cover.find(key);
            if (it == cover.end()) it = cover.emplace(key, benefit_of_cover(*view, model, *target)).first;
            sel.benefit_of_cover = it->second;
        }
        // M161 (D-167, G4): a record's "no_cover" on the target, or [IGNORES COVER] granted for the attacks at it.
        if (sel.benefit_of_cover && target != nullptr && records_in_play(state) &&
            record_denies_cover(state, unit, model, profile, *target)) {
            sel.benefit_of_cover = false;
        }
        out.push_back(sel);
    }
    return out;
}

// M203 (D-233, ST3): a rule's shooting of some models and weapons only ("the Tempestor Aquilon can shoot with its sentry
// weapon"): RuleShooting's `models` and `weapons` (by name, or the part before " - ").
bool rule_shooting_allows(const GameState& state, UnitId unit, const Model& model, const Weapon& weapon) {
    if (!state.flow.rule_shooter || state.flow.rule_shooter->unit != unit) return true;
    const RuleShooting& r = *state.flow.rule_shooter;
    if (!r.models.empty() && std::find(r.models.begin(), r.models.end(), model.id) == r.models.end()) return false;
    if (r.weapons.empty()) return true;
    const auto lower = [](std::string_view x) {
        std::string out(x);
        for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return out;
    };
    const std::string name = lower(weapon.name);
    const std::size_t dash = name.find(" - ");
    const std::string stem = dash == std::string::npos ? name : name.substr(0, dash);
    return std::any_of(r.weapons.begin(), r.weapons.end(), [&](const std::string& w) {
        const std::string n = lower(w);
        return n == name || n == stem;
    });
}

}  // namespace wh40k::core
