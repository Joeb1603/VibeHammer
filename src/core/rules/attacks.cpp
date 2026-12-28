#include "core/rules/attacks.hpp"

#include "core/rules/record_effects.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>
#include <variant>

#include "core/geometry/closest.hpp"
#include "core/geometry/distance.hpp"
#include "core/model/keywords.hpp"
#include "core/rules/core_abilities.hpp"
#include "core/state/queries.hpp"

namespace wh40k::core {

namespace {

// D-006: abilities that still affect the attack from the hit roll onward, other than those already
// captured by AttackProfile fields ([HEAVY] -> hit_modifier, [TORRENT] -> torrent). [EXTRA ATTACKS] is used
// up in the Select Weapons step (24.11, D-071), like [ASSAULT]. [IGNORES COVER] is used up in the Select Targets step,
// where the selection's benefit of cover is decided (24.18, 13.08; M90, D-091). M99 (D-101): [LANCE] is the profile's
// wound modifier, [MELTA X] its D and [ANTI-X Y+] its critical wound threshold, so they are not kept either.
bool is_attack_time_ability(const WeaponAbility& a) {
    return std::visit(
        [](const auto& x) {
            using T = std::decay_t<decltype(x)>;
            return !(std::is_same_v<T, ability::Assault> || std::is_same_v<T, ability::CloseQuarters> ||
                     std::is_same_v<T, ability::RapidFire> || std::is_same_v<T, ability::Blast> ||
                     std::is_same_v<T, ability::Heavy> || std::is_same_v<T, ability::Torrent> ||
                     std::is_same_v<T, ability::ExtraAttacks> || std::is_same_v<T, ability::IgnoresCover> ||
                     std::is_same_v<T, ability::Anti> || std::is_same_v<T, ability::Melta> ||
                     std::is_same_v<T, ability::Lance> ||
                     // M100 (D-102): [CLEAVE] is gathered dice, [ONE SHOT] is used up when the weapon is selected.
                     std::is_same_v<T, ability::Cleave> || std::is_same_v<T, ability::OneShot> ||
                     // M101 (D-103): [INDIRECT FIRE] is the shooting type and the facts of the selection.
                     std::is_same_v<T, ability::IndirectFire>);
        },
        a);
}

std::string upper_ascii(std::string s) {
    for (char& c : s) {
        if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
    }
    return s;
}

// Canonical order so that ability order in the data file doesn't split identical attacks.
bool ability_less(const WeaponAbility& a, const WeaponAbility& b) {
    if (a.index() != b.index()) {
        return a.index() < b.index();
    }
    const auto* ua = std::get_if<ability::Unknown>(&a);
    const auto* ub = std::get_if<ability::Unknown>(&b);
    return ua != nullptr && ub != nullptr && ua->text < ub->text;
}

const Unit& require_unit(const GameState& state, UnitId id) {
    const Unit* u = state.find_unit(id);
    if (u == nullptr) {
        throw std::logic_error("attacks: unknown unit " + std::to_string(id.v));
    }
    return *u;
}

const Model& require_model(const GameState& state, ModelId id) {
    const Model* m = find_model(state, id);
    if (m == nullptr) {
        throw std::logic_error("attacks: unknown model " + std::to_string(id.v));
    }
    return *m;
}

const WeaponProfile& profile_of(const Model& model, std::size_t weapon_index, std::size_t profile_index) {
    if (weapon_index >= model.weapons.size() ||
        profile_index >= model.weapons[weapon_index].profiles.size()) {
        throw std::logic_error("attacks: model " + std::to_string(model.id.v) +
                               " has no weapon/profile at that index");
    }
    return model.weapons[weapon_index].profiles[profile_index];
}

}  // namespace

const WeaponProfile& selected_profile(const GameState& state, const WeaponSelection& sel) {
    return profile_of(require_model(state, sel.attacker), sel.weapon_index, sel.profile_index);
}

WeaponSelection select_weapon_target(const GameState& state, ModelId attacker, std::size_t weapon_index,
                                     std::size_t profile_index, UnitId target,
                                     std::optional<int> declared_attacks) {
    const Model& model = require_model(state, attacker);
    const WeaponProfile& wp = profile_of(model, weapon_index, profile_index);
    const Unit& target_unit = require_unit(state, target);

    WeaponSelection sel;
    sel.attacker = attacker;
    sel.weapon_index = weapon_index;
    sel.profile_index = profile_index;
    sel.target = target;
    sel.declared_attacks = declared_attacks;
    sel.target_models_at_selection = static_cast<int>(target_unit.models.size());
    std::optional<float> range = wp.range_mm;
    if (records_in_play(state)) {  // M174b (D-189, WA3): its Range as the records modify it
        if (const Unit* own = find_unit_of_model(state, attacker)) range = record_weapon_range_mm(state, *own, model, wp);
    }
    if (range) {
        // 24.30 / D-009: the target unit is within half range if any of its models is (D-074: each base with its
        // facing).
        const PosedModel from = posed_of(model);
        const auto targets = posed_models(target_unit);
        const auto d = closest_distance(std::span<const PosedModel>(&from, 1), std::span<const PosedModel>(targets));
        sel.target_within_half_range = d.has_value() && within(*d, *range * 0.5f);
    }
    // M203 (D-233, AT3): "that target is always considered to be within half range of that weapon" (a half_range block).
    if (!sel.target_within_half_range && records_in_play(state)) {
        if (const Unit* own = find_unit_of_model(state, attacker);
            own != nullptr && record_attack_effects(state, *own, model, wp, target_unit).always_half_range) {
            sel.target_within_half_range = true;
        }
    }
    // M117 (D-119): the app's 24.39 Damaged: "While a model is damaged, that model's attacks have -1 to hit rolls", for
    // every attack it makes, ranged or melee, decided when its targets are selected (own decision: the attacking model's
    // wounds can't change before its own hit rolls). 24.29 [PSYCHIC] ignores it, as 10.06's and 17.03's -1.
    if (const Unit* own = find_unit_of_model(state, attacker);
        own != nullptr && !ignores_hit_penalties(weapon_abilities(state, *own, model, wp)) && is_damaged(*own, model)) {
        sel.hit_modifier -= 1;
        sel.hit_modifier_rules.push_back(HitModifierRule::Damaged);
    }
    return sel;
}

std::optional<std::string> hunter_problem(const WeaponProfile& weapon, const Unit& target) {
    if (weapon.hunter.empty() || has_any_keyword(target, weapon.hunter)) return std::nullopt;
    std::string keywords;
    for (std::size_t i = 0; i < weapon.hunter.size(); ++i) {
        keywords += (i == 0 ? "" : (i + 1 == weapon.hunter.size() ? " or " : ", ")) + weapon.hunter[i];
    }
    return "04.01.03 (app, D-138): '" + weapon.name + "' is a Hunter profile; it can only target units with " +
           keywords + ", and unit " + std::to_string(target.id.v) + " has none of them";
}

std::optional<std::string> unimplemented_ability_problem(const WeaponProfile& weapon) {
    // D-069: a random A or D is rolled; M102 (D-104): a random A on a melee weapon too, after Select Weapons and before
    // Select Targets. [TWIN-LINKED] (24.38) is implemented since M61 (D-072); [DEVASTATING WOUNDS] (24.10), [ANTI-X Y+]
    // (24.03), [MELTA X] (24.25) and [LANCE] (24.21) since M99 (D-101); M102 (D-104): 24.23's choice with [DEVASTATING
    // WOUNDS] is the attacker's decision, and a random X of [SUSTAINED HITS] and [RAPID FIRE] is rolled.
    // App 24.37.01 (M101, D-103): "[TORRENT] weapons cannot have [INDIRECT FIRE] or [PRECISION]": such a profile is
    // malformed data, refused rather than resolved.
    if (weapon.has<ability::Torrent>() && (weapon.has<ability::IndirectFire>() || weapon.has<ability::Precision>())) {
        return "24.37: '" + weapon.name + "' is a [TORRENT] weapon with [INDIRECT FIRE] or [PRECISION], which a "
               "[TORRENT] weapon cannot have (D-103); it can't be selected";
    }
    // D-071: an ability the engine does not recognise (a datasheet's own weapon ability, a random X on another ability,
    // ...) is refused, rather than ignored.
    if (const auto* unknown = weapon.get<ability::Unknown>()) {
        return "D-071: '" + weapon.name + "' has [" + upper_ascii(unknown->text) +
               "], which the engine does not implement yet; weapons with it can't be selected";
    }
    return std::nullopt;
}

namespace {
// 24.02 Duplicated Abilities (the controlling player selects one instance): D-071 took the highest fixed X; M102 (D-104,
// own decision): with a random X among them, the instance with the higher mean, a fixed one on a tie.
const ability::SustainedHits* chosen_sustained(const AttackProfile& profile) {
    const ability::SustainedHits* best = nullptr;
    const auto mean2 = [](const ability::SustainedHits& s) {  // twice the mean, in whole numbers: D3 is 4, D6 is 7
        if (!s.random) return 2 * s.x;
        return s.random->num_dice * (s.random->sides + 1) + 2 * s.random->modifier;
    };
    for (const WeaponAbility& a : profile.attack_time_abilities) {
        const auto* s = std::get_if<ability::SustainedHits>(&a);
        if (s == nullptr) continue;
        if (best == nullptr || mean2(*s) > mean2(*best) || (mean2(*s) == mean2(*best) && best->random && !s->random)) {
            best = s;
        }
    }
    return best;
}
}  // namespace

int sustained_hits(const AttackProfile& profile) {
    const ability::SustainedHits* s = chosen_sustained(profile);
    return s == nullptr || s->random ? 0 : s->x;  // D-071 (24.02)
}

std::optional<DiceExpr> random_sustained_hits(const AttackProfile& profile) {
    const ability::SustainedHits* s = chosen_sustained(profile);
    if (s == nullptr || !s->random) return std::nullopt;
    return s->random;
}

bool lethal_hits(const AttackProfile& profile) {
    return std::any_of(profile.attack_time_abilities.begin(), profile.attack_time_abilities.end(),
                       [](const WeaponAbility& a) { return std::holds_alternative<ability::LethalHits>(a); });
}

bool condition_met(const ability::TargetCondition& condition, const Unit& target) {
    if (condition.always()) return true;
    return has_any_keyword(target, condition.keywords) != condition.non;  // app 02.05.01: "non-X"
}

bool ignores_hit_penalties(const WeaponAbilities& weapon) { return weapon.has<ability::Psychic>(); }

bool ignores_hit_penalties(const WeaponProfile& weapon) { return ignores_hit_penalties(WeaponAbilities(weapon)); }

std::optional<std::string> one_shot_problem(const Weapon& weapon, const WeaponProfile& profile) {
    if (weapon.one_shot_spent && profile.has<ability::OneShot>()) {
        return "24.26: '" + profile.name + "' is a [ONE SHOT] weapon that has already been selected to make attacks "
               "with this battle";
    }
    return std::nullopt;
}

void spend_one_shot_weapons(GameState& state, std::span<const WeaponSelection> selections) {
    for (const WeaponSelection& sel : selections) {
        if (!selected_profile(state, sel).has<ability::OneShot>()) continue;
        for (Unit& u : state.units) {
            if (Model* m = find_model(u, sel.attacker)) m->weapons[sel.weapon_index].one_shot_spent = true;
        }
    }
}

bool devastating_wounds(const AttackProfile& profile) {
    return std::any_of(profile.attack_time_abilities.begin(), profile.attack_time_abilities.end(),
                       [](const WeaponAbility& a) { return std::holds_alternative<ability::DevastatingWounds>(a); });
}

bool anti_applies(const ability::Anti& anti, const Unit& target) {
    return has_any_keyword(target, anti.keywords) != anti.non;  // app 02.05.01: "non-X" is a unit without the keyword
}

int anti_critical_wound_on(const WeaponProfile& weapon, const Unit& target) {
    int on = 6;  // 05.02: an unmodified 6
    for (const WeaponAbility& a : weapon.abilities) {
        const auto* anti = std::get_if<ability::Anti>(&a);
        if (anti != nullptr && anti_applies(*anti, target)) on = std::min(on, anti->threshold);  // D-101 (24.02)
    }
    return on;
}

AttackProfile selection_attack_profile(const WeaponProfile& weapon, const WeaponSelection& selection,
                                       const AttackContext& context, const Unit& target) {
    return to_attack_profile(attack_values(weapon, selection, context, &target));  // M145 (D-147)
}

CoreSource hit_modifier_source(HitModifierRule rule) {
    switch (rule) {
        case HitModifierRule::CloseQuartersMonster: return CoreSource::CloseQuartersShooting;
        case HitModifierRule::EngagedMonsterTarget: return CoreSource::EngagedMonsterTarget;
        case HitModifierRule::Damaged: return CoreSource::Damaged;
        case HitModifierRule::Fortification: return CoreSource::Fortification;  // M168b (D-175)
    }
    return CoreSource::Damaged;
}

AttackValues attack_values(const WeaponProfile& weapon, const WeaponSelection& selection, const AttackContext& context,
                           const Unit* target, const RecordAttackEffects* records) {
    // M146 (D-148): the records' effects on this attack (none: exactly as before). A granted ability is read as the
    // profile's own from here on.
    const bool by_records = records != nullptr && !records->empty();
    const auto has = [&weapon, records, by_records](auto tag) {
        using T = typename decltype(tag)::type;
        if (by_records && records->removes<T>()) return false;  // M174b (D-189, WA1): "Do not have [Heavy]"
        return weapon.has<T>() || (by_records && records->grants<T>());
    };
    const auto mods = [records, by_records](ModifiedValue value, std::vector<Modifier> core) {
        if (by_records) {
            for (Modifier& m : records->of(value)) core.push_back(std::move(m));
        }
        return core;
    };
    // 24.29 [PSYCHIC]: "you can ignore any or all modifiers to that attack's BS ... and any or all modifiers to the hit
    // roll" (the selection records no core penalty for it, D-102); a record's detrimental one is ignored too.
    const bool psychic = by_records && has(std::type_identity<ability::Psychic>{});
    const auto ignores = [records, by_records, psychic](ModifiedValue value) {
        IgnoreModifiers ig = by_records ? records->ignores(value) : IgnoreModifiers{};
        if (psychic && (value == ModifiedValue::Skill || value == ModifiedValue::HitRoll)) ig.detrimental = true;
        return ig;
    };
    AttackValues v;
    v.snap_shooting = context.snap_shooting;  // D-097: 15.09 (part of D-006's identical attacks)
    v.torrent = weapon.has<ability::Torrent>();
    // 13.08 (D-089): worsen the BS characteristic of the attack by 1 (3+ becomes 4+). The characteristic, not the hit
    // roll, so D-011's cap doesn't apply; [TORRENT] has no BS. 02.02.01 (D-093): after all modifiers a BS cannot be 7+
    // or worse, so 6+ stays 6+. (24.29, D-102: a [PSYCHIC] weapon's selection records no cover.)
    if (!v.torrent) {
        if (!weapon.skill) throw std::logic_error("05.01: weapon profile '" + weapon.name + "' has no BS/WS");
        std::vector<Modifier> skill;
        if (selection.benefit_of_cover) {
            skill.push_back(worsen(ModifiedValue::Skill, 1, ModifierSource{CoreSource::BenefitOfCover, std::nullopt}));
        }
        // 22.05 Plunging Fire (M146, D-148): improve the BS by 1.
        if (selection.plunging_fire) {
            skill.push_back(improve(ModifiedValue::Skill, 1, ModifierSource{CoreSource::PlungingFire, std::nullopt}));
        }
        v.skill = apply_modifiers(ModifiedValue::Skill, *weapon.skill, mods(ModifiedValue::Skill, std::move(skill)),
                                  ignores(ModifiedValue::Skill));
    }
    v.strength = apply_modifiers(ModifiedValue::Strength, weapon.strength, mods(ModifiedValue::Strength, {}),
                                 ignores(ModifiedValue::Strength));
    v.armour_penetration = apply_modifiers(ModifiedValue::ArmourPenetration, weapon.armour_penetration,
                                           mods(ModifiedValue::ArmourPenetration, {}),
                                           ignores(ModifiedValue::ArmourPenetration));
    // M161 (D-167, G5): the AP on a critical wound: the same modifiers and those "on a Critical Wound" (02.02.01).
    if (by_records && !records->critical_wound_ap.empty()) {
        std::vector<Modifier> ap = mods(ModifiedValue::ArmourPenetration, {});
        ap.insert(ap.end(), records->critical_wound_ap.begin(), records->critical_wound_ap.end());
        v.critical_wound_ap = apply_modifiers(ModifiedValue::ArmourPenetration, weapon.armour_penetration, ap,
                                              ignores(ModifiedValue::ArmourPenetration));
    }
    // 24.25 [MELTA X] (D-101): "if the target unit was within half range of that weapon in the Select Targets step ...
    // add X to that weapon's D characteristic". With two instances (24.02) the highest X is the player's best choice.
    std::vector<Modifier> damage;
    if (target != nullptr && selection.target_within_half_range) {
        int x = 0;
        for (const WeaponAbility& a : weapon.abilities) {
            if (const auto* melta = std::get_if<ability::Melta>(&a)) x = std::max(x, melta->x);
        }
        if (x != 0) damage.push_back(core_modifier(ModifierOp::Add, x, CoreSource::Melta));
    }
    v.damage = apply_dice_modifiers(ModifiedValue::Damage, weapon.damage, mods(ModifiedValue::Damage, std::move(damage)),
                                    ignores(ModifiedValue::Damage));
    // M146 (D-148): 02.02.01's limit (D at least 1) on a fixed D once modified (a record's -1 D, 05.04.02); a random D is
    // limited when rolled (characteristic_from_faces). [MELTA X] only adds, so nothing else changes.
    if (!v.damage.applied.empty() && v.damage.value.is_fixed()) {
        v.damage.value = DiceExpr::fixed(limited_dice_result(ModifiedValue::Damage, v.damage.value.fixed_value(), true));
    }
    // The hit roll: 24.16 [HEAVY]'s +1 in your Shooting phase when the conditions apply, then the -1s the selection
    // recorded (10.06, 17.03, 24.39; 24.29: none for a [PSYCHIC] weapon). D-011's cap is the hit roll's (net kept
    // uncapped here: part of the profile, so D-006 compares it).
    std::vector<Modifier> hit;
    if (context.type == AttackType::Shooting && context.heavy_conditions_met && has(std::type_identity<ability::Heavy>{})) {
        hit.push_back(core_modifier(ModifierOp::Add, 1, CoreSource::Heavy));
    }
    int recorded = selection.hit_modifier;
    for (const HitModifierRule r : selection.hit_modifier_rules) {
        hit.push_back(core_modifier(ModifierOp::Subtract, 1, hit_modifier_source(r)));
        recorded += 1;
    }
    if (recorded != 0) {  // a recorded modifier without its rule (no file has one): kept, unnamed
        Modifier m;
        m.op = recorded > 0 ? ModifierOp::Add : ModifierOp::Subtract;
        m.amount = DiceExpr::fixed(recorded > 0 ? recorded : -recorded);
        hit.push_back(m);
    }
    v.hit = roll_modifiers(ModifiedValue::HitRoll, mods(ModifiedValue::HitRoll, std::move(hit)), ignores(ModifiedValue::HitRoll));
    // 24.21 [LANCE] (M99, D-101): +1 to the wound roll if the attacking model's unit made a charge move this turn.
    std::vector<Modifier> wound;
    if (context.charged && has(std::type_identity<ability::Lance>{})) {
        wound.push_back(core_modifier(ModifierOp::Add, 1, CoreSource::Lance));
    }
    v.wound = roll_modifiers(ModifiedValue::WoundRoll, mods(ModifiedValue::WoundRoll, std::move(wound)),
                             ignores(ModifiedValue::WoundRoll));
    // 10.07 (M101, D-103). M207 (D-237): a rule's shooting in which only an unmodified 6 hits.
    v.unmodified_hit_fails_to = context.hits_on_sixes ? 5 : selection.hit_fails_to;
    // M161 (D-167, S2): a record's "hits are scored on unmodified Hit rolls of X+" when snap shooting (15.09: otherwise
    // only a 6 hits).
    if (v.snap_shooting && by_records && records->snap_hits_on < 6) v.snap_hits_on = records->snap_hits_on;
    for (const WeaponAbility& a : weapon.abilities) {
        if (is_attack_time_ability(a) && !(by_records && records->removes(a))) v.attack_time_abilities.push_back(a);
    }
    if (by_records) {  // M146 (D-148): the granted ones, kept for the attack as the profile's own
        for (const WeaponAbility& a : records->granted) {
            if (is_attack_time_ability(a) && !records->removes(a)) v.attack_time_abilities.push_back(a);
        }
        v.critical_hit_on = records->critical_hit_on;
        v.critical_hit_on_success = records->critical_hit_on_success;      // M163 (D-169)
        v.critical_wound_on_success = records->critical_wound_on_success;  // M163 (D-169)
        v.roll_rules = records->roll_rules;  // M147 (D-149)
        v.devastating_count = records->devastating_count;  // M151 (D-153)
        // Hive Predators: not for a weapon that has [PRECISION] already (or is given it).
        v.precision_on_critical_hit = records->precision_on_critical_hit && !weapon.has<ability::Precision>() &&
                                      !selection.precision &&
                                      std::none_of(records->granted.begin(), records->granted.end(), [](const WeaponAbility& a) {
                                          return std::holds_alternative<ability::Precision>(a);
                                      });
    }
    // 15.03 Epic Challenge (M112, D-114): the [PRECISION] the weapon abilities query granted at selection (24.28); part
    // of the profile, so its attacks are not identical to the same weapon's without it (D-006).
    if (selection.precision && !weapon.has<ability::Precision>()) v.attack_time_abilities.push_back(ability::Precision{});
    std::stable_sort(v.attack_time_abilities.begin(), v.attack_time_abilities.end(), ability_less);
    if (target != nullptr) {
        v.critical_wound_on = anti_critical_wound_on(weapon, *target);  // 24.03
        if (by_records) {
            v.critical_wound_on = std::min(v.critical_wound_on, records->critical_wound_on);  // D-148
            // M161 (D-167, G2): an [ANTI-X Y+] a record grants, as the profile's own (24.03; 24.02: the lowest Y).
            for (const WeaponAbility& a : records->granted) {
                const auto* anti = std::get_if<ability::Anti>(&a);
                if (anti != nullptr && anti_applies(*anti, *target)) v.critical_wound_on = std::min(v.critical_wound_on, anti->threshold);
            }
        }
        // 24.01 (M100, D-102): an ability followed by keywords "only applies if the target unit has one or more of
        // those keywords". One the target doesn't meet is left out; one it meets is kept without its condition, so
        // attacks that are identical from here on compare as identical (D-006).
        auto& abilities = v.attack_time_abilities;
        for (auto it = abilities.begin(); it != abilities.end();) {
            const bool keep = std::visit(
                [target](auto& a) {
                    using T = std::decay_t<decltype(a)>;
                    if constexpr (std::is_same_v<T, ability::LethalHits> ||
                                  std::is_same_v<T, ability::DevastatingWounds> ||
                                  std::is_same_v<T, ability::SustainedHits>) {
                        if (!condition_met(a.only_against, *target)) return false;
                        a.only_against = {};
                    }
                    return true;
                },
                *it);
            it = keep ? std::next(it) : abilities.erase(it);
        }
    }
    return v;
}

AttackProfile to_attack_profile(const AttackValues& v) {
    AttackProfile p;
    p.snap_shooting = v.snap_shooting;
    p.torrent = v.torrent;
    if (v.skill) p.skill = v.skill->value;
    p.strength = v.strength.value;
    p.armour_penetration = v.armour_penetration.value;
    p.damage = v.damage.value;
    p.hit_modifier = v.hit.net;
    p.wound_modifier = v.wound.net;
    p.attack_time_abilities = v.attack_time_abilities;
    p.critical_wound_on = v.critical_wound_on;
    p.critical_hit_on = v.critical_hit_on;
    p.critical_hit_on_success = v.critical_hit_on_success;      // M163 (D-169)
    p.critical_wound_on_success = v.critical_wound_on_success;  // M163 (D-169)
    p.unmodified_hit_fails_to = v.unmodified_hit_fails_to;
    p.roll_rules = v.roll_rules;  // M147 (D-149)
    p.precision_on_critical_hit = v.precision_on_critical_hit;  // M151 (D-153)
    p.devastating_count = v.devastating_count;
    if (v.critical_wound_ap) p.critical_wound_ap = v.critical_wound_ap->value;  // M161 (D-167, G5)
    p.snap_hits_on = v.snap_hits_on;                                             // M161 (D-167, S2)
    return p;
}

void apply_target_abilities(AttackProfile& profile, const WeaponProfile& weapon, const WeaponSelection& selection,
                            const Unit& target) {
    // 24.25 [MELTA X] (D-101): "if the target unit was within half range of that weapon in the Select Targets step ...
    // add X to that weapon's D characteristic". With two instances (24.02) the highest X is the player's best choice.
    if (selection.target_within_half_range) {
        int x = 0;
        for (const WeaponAbility& a : weapon.abilities) {
            if (const auto* melta = std::get_if<ability::Melta>(&a)) x = std::max(x, melta->x);
        }
        profile.damage.modifier = static_cast<std::int16_t>(profile.damage.modifier + x);
    }
    profile.critical_wound_on = anti_critical_wound_on(weapon, target);  // 24.03
    // 24.01 (M100, D-102): an ability followed by keywords "only applies if the target unit has one or more of those
    // keywords". One the target doesn't meet is left out; one it meets is kept without its condition, so attacks that
    // are identical from here on compare as identical (D-006).
    auto& abilities = profile.attack_time_abilities;
    for (auto it = abilities.begin(); it != abilities.end();) {
        const bool keep = std::visit(
            [&target](auto& a) {
                using T = std::decay_t<decltype(a)>;
                if constexpr (std::is_same_v<T, ability::LethalHits> || std::is_same_v<T, ability::DevastatingWounds> ||
                              std::is_same_v<T, ability::SustainedHits>) {
                    if (!condition_met(a.only_against, target)) return false;
                    a.only_against = {};
                }
                return true;
            },
            *it);
        it = keep ? std::next(it) : abilities.erase(it);
    }
}

AttackContext fighting_context(const Unit& unit) {
    AttackContext context;
    context.type = AttackType::Fighting;
    context.charged = unit.turn_flags.made_charge_move && !unit.turn_flags.no_charge_bonus;  // 24.21 [LANCE]; D-175
    return context;
}

bool is_extra_attacks_weapon(const Weapon& weapon) {
    return std::any_of(weapon.profiles.begin(), weapon.profiles.end(), [](const WeaponProfile& p) {
        return p.kind == WeaponKind::Melee && p.has<ability::ExtraAttacks>();
    });
}

std::vector<int> hazardous_weapon_modifiers(const GameState& state, std::span<const WeaponSelection> selections) {
    std::vector<int> out;
    if (!records_in_play(state)) return out;
    std::vector<std::pair<std::uint32_t, std::size_t>> seen;
    bool any = false;
    for (const WeaponSelection& sel : selections) {
        const WeaponProfile& profile = selected_profile(state, sel);
        const Unit* unit = find_unit_of_model(state, sel.attacker);
        const Model* model = unit != nullptr ? find_model(*unit, sel.attacker) : nullptr;
        // As hazardous_weapons_selected counts them (a model not found: the profile's own, unmodified).
        const bool hazardous = model != nullptr ? weapon_abilities(state, *unit, *model, profile).has<ability::Hazardous>()
                                                : profile.has<ability::Hazardous>();
        if (!hazardous) continue;
        const std::pair<std::uint32_t, std::size_t> key{sel.attacker.v, sel.weapon_index};
        if (std::find(seen.begin(), seen.end(), key) != seen.end()) continue;
        seen.push_back(key);
        out.push_back(model != nullptr ? record_hazard_modifier(state, *unit, *model, profile) : 0);
        any = any || out.back() != 0;
    }
    if (!any) out.clear();
    return out;
}

int hazardous_weapons_selected(const GameState& state, std::span<const WeaponSelection> selections) {
    std::vector<std::pair<std::uint32_t, std::size_t>> seen;  // (model, weapon): a split weapon counts once
    for (const WeaponSelection& sel : selections) {
        const WeaponProfile& profile = selected_profile(state, sel);
        bool hazardous = profile.has<ability::Hazardous>();
        if (records_in_play(state)) {
            // M161 (D-167, G2): a record's [HAZARDOUS] (Daemonic Ordnance, Discordant Disruption) counts as the profile's.
            // M174b (D-189, WA1): and a record's "Do not have [Hazardous]" takes the profile's own away (as
            // hazardous_weapon_modifiers reads it, so its modifiers stay one per roll).
            const Unit* unit = find_unit_of_model(state, sel.attacker);
            const Model* model = unit != nullptr ? find_model(*unit, sel.attacker) : nullptr;
            if (model != nullptr) hazardous = weapon_abilities(state, *unit, *model, profile).has<ability::Hazardous>();
        }
        if (!hazardous) continue;
        const std::pair<std::uint32_t, std::size_t> key{sel.attacker.v, sel.weapon_index};
        if (std::find(seen.begin(), seen.end(), key) == seen.end()) seen.push_back(key);
    }
    return static_cast<int>(seen.size());
}

AttackProfile make_attack_profile(const WeaponProfile& weapon, const AttackContext& context) {
    return to_attack_profile(attack_values(weapon, WeaponSelection{}, context, nullptr));  // M145 (D-147)
}

namespace {

// 24.02 Duplicated Abilities (the controlling player selects one instance): a profile can hold two instances of
// [BLAST], [CLEAVE] or [RAPID FIRE] once a record grants one (M174b, D-189). More attack dice are never worse for the
// attacker, so the highest X is the player's best choice (D-071); [RAPID FIRE] with a random X takes the higher mean, a
// fixed one on a tie (D-104, as [SUSTAINED HITS]).
template <typename T>
int highest_x(const WeaponProfile& weapon) {
    int x = 0;
    for (const WeaponAbility& a : weapon.abilities) {
        if (const auto* t = std::get_if<T>(&a)) x = std::max(x, t->x);
    }
    return x;
}

const ability::RapidFire* chosen_rapid_fire(const WeaponProfile& weapon) {
    const ability::RapidFire* best = nullptr;
    const auto mean2 = [](const ability::RapidFire& r) {  // twice the mean, in whole numbers: D3 is 4, D6 is 7
        if (!r.random) return 2 * r.x;
        return r.random->num_dice * (r.random->sides + 1) + 2 * r.random->modifier;
    };
    for (const WeaponAbility& a : weapon.abilities) {
        const auto* r = std::get_if<ability::RapidFire>(&a);
        if (r == nullptr) continue;
        if (best == nullptr || mean2(*r) > mean2(*best) || (mean2(*r) == mean2(*best) && best->random && !r->random)) {
            best = r;
        }
    }
    return best;
}

}  // namespace

SelectionDice selection_dice(const WeaponProfile& weapon, const WeaponSelection& selection,
                             const AttackContext& context) {
    // 04.01: ranged attacks with ranged weapons while shooting, melee attacks with melee weapons while
    // fighting.
    const WeaponKind expected = context.type == AttackType::Shooting ? WeaponKind::Ranged : WeaponKind::Melee;
    if (weapon.kind != expected) {
        throw std::logic_error("04.01: profile '" + weapon.name + "' cannot be used for this attack type");
    }
    // M102 (D-104): a melee weapon's random A is rolled before Select Targets; the selection then carries it.
    const bool rolled = weapon.kind == WeaponKind::Melee && selection.rolled_attacks.has_value();
    const bool random = !weapon.attacks.is_fixed() && !rolled;
    SelectionDice out;
    if (selection.declared_attacks) {
        // 04.02 Splitting Melee Attacks: gather only the attacks declared against this target.
        if (context.type != AttackType::Fighting) {
            throw std::logic_error("04.02: only melee attacks can be split between targets");
        }
        if (random) throw std::logic_error("D-104: a melee weapon's random A is rolled before its attacks are split");
        const int a = rolled ? *selection.rolled_attacks : weapon.attacks.fixed_value();
        if (*selection.declared_attacks < 1 || *selection.declared_attacks > a) {
            throw std::logic_error("04.02: declared attacks must be between 1 and the weapon's A");
        }
        out.dice = *selection.declared_attacks;
        return out;
    }

    int bonus = 0;
    std::optional<DiceExpr> rapid_fire;  // M102 (D-104): a random X, rolled after the A
    if (const auto* rf = chosen_rapid_fire(weapon); rf != nullptr && selection.target_within_half_range) {
        if (rf->random) {
            rapid_fire = rf->random;
        } else {
            bonus += rf->x;  // 24.30
        }
    }
    if (const int x = highest_x<ability::Blast>(weapon); x > 0) {
        bonus += x * (selection.target_models_at_selection / 5);  // 24.05, rounding down
    }
    // 24.06 [CLEAVE X] (M100, D-102): "if you only selected one target for all of that weapon's attacks" (a split
    // weapon returned above), X dice per five models in the target at Select Targets.
    if (const int x = highest_x<ability::Cleave>(weapon); x > 0) {
        bonus += x * (selection.target_models_at_selection / 5);
    }
    if (random || rapid_fire) {
        // D-069: rolled for this model and weapon when its batch is resolved (a fixed A with a random [RAPID FIRE] X
        // rolls only the X, D-104); a melee weapon's random A not rolled yet only in the bots' hypothetical volleys.
        out.random = weapon.attacks;
        out.rapid_fire = rapid_fire;
        out.bonus = bonus;  // added after the roll
    } else {
        out.dice = (rolled ? *selection.rolled_attacks : weapon.attacks.fixed_value()) + bonus;
    }
    return out;
}

int gather_attack_dice(const WeaponProfile& weapon, const WeaponSelection& selection, const AttackContext& context) {
    const SelectionDice d = selection_dice(weapon, selection, context);
    if (d.random) {
        throw std::logic_error("D-069: '" + weapon.name + "' has a random A or [RAPID FIRE] X (" + to_string(*d.random) +
                               "), which is rolled when its batch is resolved (selection_dice)");
    }
    return d.dice;
}

std::vector<AbilityEffect> ability_effects(const WeaponProfile& weapon, const WeaponSelection& selection,
                                           const AttackContext& context, const Unit* target) {
    std::vector<AbilityEffect> out;
    const bool split = selection.declared_attacks.has_value();  // 04.02: exactly the declared attacks
    for (const WeaponAbility& a : weapon.abilities) {
        AbilityEffect e;
        e.ability = a;
        if (const auto* rf = std::get_if<ability::RapidFire>(&a)) {
            if (!split && selection.target_within_half_range) {
                e.extra_attack_dice = rf->x;  // 24.30
                e.random_extra_dice = rf->random;  // M102 (D-104): rolled with the batch's attack dice
            }
        } else if (const auto* blast = std::get_if<ability::Blast>(&a)) {
            if (!split) e.extra_attack_dice = blast->x * (selection.target_models_at_selection / 5);  // 24.05
        } else if (std::holds_alternative<ability::Heavy>(a)) {
            if (context.type == AttackType::Shooting && context.heavy_conditions_met) e.hit_modifier = 1;  // 24.16
        } else if (std::holds_alternative<ability::Torrent>(a)) {
            e.active = true;  // 24.37
        } else if (std::holds_alternative<ability::SustainedHits>(a) || std::holds_alternative<ability::Hazardous>(a) ||
                   std::holds_alternative<ability::TwinLinked>(a)) {
            // 24.36 on each critical hit; 24.15 a hazard roll after the unit's attacks (D-071); 24.38 the wound rolls
            // can be re-rolled (D-072)
            e.active = true;
            if (const auto* sustained = std::get_if<ability::SustainedHits>(&a)) {
                e.condition_unmet = target != nullptr && !condition_met(sustained->only_against, *target);  // 24.01
            }
        } else if (std::holds_alternative<ability::ExtraAttacks>(a)) {
            e.active = context.type == AttackType::Fighting;  // 24.11: made in addition to another melee weapon
        } else if (std::holds_alternative<ability::IgnoresCover>(a)) {
            e.active = context.type == AttackType::Shooting;  // 24.18: the target can't have the benefit of cover
        } else if (const auto* dw = std::get_if<ability::DevastatingWounds>(&a)) {
            e.active = true;  // 24.10: on each critical wound (M99, D-101)
            e.condition_unmet = target != nullptr && !condition_met(dw->only_against, *target);  // 24.01 (M100)
        } else if (const auto* lethal = std::get_if<ability::LethalHits>(&a)) {
            e.active = true;  // 24.23: each critical hit wounds automatically (M100, D-102)
            e.condition_unmet = target != nullptr && !condition_met(lethal->only_against, *target);
        } else if (std::holds_alternative<ability::Psychic>(a)) {
            e.active = true;  // 24.29: hit penalties ignored
        } else if (const auto* cleave = std::get_if<ability::Cleave>(&a)) {
            if (!split) e.extra_attack_dice = cleave->x * (selection.target_models_at_selection / 5);  // 24.06
        } else if (std::holds_alternative<ability::OneShot>(a)) {
            e.active = true;  // 24.26: this is its one use
        } else if (std::holds_alternative<ability::IndirectFire>(a)) {
            e.active = selection.hit_fails_to > 1;  // 10.07: fired in indirect shooting (M101, D-103)
        } else if (std::holds_alternative<ability::Precision>(a)) {
            e.active = true;  // 24.28: a visible CHARACTER's group can be selected
        } else if (std::holds_alternative<ability::Harpooned>(a)) {
            // M166 (D-172): a hit on a MONSTER or VEHICLE unit counts for this unit's charge this turn.
            e.active = target != nullptr && (has_keyword(*target, "MONSTER") || has_keyword(*target, "VEHICLE"));
        } else if (std::holds_alternative<ability::PlasmaWarhead>(a)) {
            e.active = true;  // M210 (D-240): its attacks at each unit within 6" of its marker
        } else if (std::holds_alternative<ability::Lance>(a)) {
            if (context.charged) e.wound_modifier = 1;  // 24.21
        } else if (const auto* melta = std::get_if<ability::Melta>(&a)) {
            if (selection.target_within_half_range) e.damage_modifier = melta->x;  // 24.25
        } else if (const auto* anti = std::get_if<ability::Anti>(&a)) {
            if (target != nullptr && anti_applies(*anti, *target)) e.critical_wound_on = anti->threshold;  // 24.03
        }
        e.active = (e.active || e.extra_attack_dice > 0 || e.random_extra_dice.has_value() || e.hit_modifier != 0 || e.wound_modifier != 0 ||
                    e.damage_modifier != 0 || e.critical_wound_on != 0) &&
                   !e.condition_unmet;
        out.push_back(e);
    }
    if (selection.precision && !weapon.has<ability::Precision>()) {
        // 15.03 Epic Challenge (M112, D-114): the [PRECISION] the stratagem gives this weapon.
        AbilityEffect e;
        e.ability = ability::Precision{};
        e.active = true;
        out.push_back(e);
    }
    return out;
}

namespace {

// M174b (D-189, WA1): a dice-read ability ([RAPID FIRE], [BLAST], [CLEAVE]) granted or removed.
bool dice_ability(const WeaponAbility& a) {
    return std::holds_alternative<ability::RapidFire>(a) || std::holds_alternative<ability::Blast>(a) ||
           std::holds_alternative<ability::Cleave>(a);
}

bool dice_abilities_changed(const RecordAttackEffects& fx) {
    return std::any_of(fx.granted.begin(), fx.granted.end(), dice_ability) ||
           std::any_of(fx.removed.begin(), fx.removed.end(), dice_ability);
}

// The profile's abilities as selection_dice reads them: the removed kinds erased, the granted dice abilities added.
void apply_dice_abilities(const RecordAttackEffects& fx, WeaponProfile& profile) {
    std::erase_if(profile.abilities, [&fx](const WeaponAbility& a) { return fx.removes(a); });
    for (const WeaponAbility& a : fx.granted) {
        if (dice_ability(a) && !fx.removes(a)) profile.abilities.push_back(a);
    }
}

}  // namespace

SelectionDice record_selection_dice(const GameState& state, const Unit& attacker, const Model& model,
                                    const WeaponProfile& weapon, const WeaponSelection& selection,
                                    const AttackContext& context, const Unit& target, const RecordAttackEffects& fx) {
    // M148 (D-150): with the records' modifiers of its A (Chance for Glory).
    std::optional<WeaponProfile> modified;
    const AttackFacts facts{selection.target_within_half_range, selection.benefit_of_cover};  // M203 (D-233, AT3)
    if (auto modified_a = record_weapon_attacks(state, attacker, model, weapon, &facts)) {
        modified = weapon;
        modified->attacks = *modified_a;
    }
    // M174b (D-189, WA1): the abilities its A dice read ([RAPID FIRE], [BLAST], [CLEAVE]) as the records leave them:
    // granted ones added ("have [CLEAVE 1]", "have [BLAST 1]"), removed ones taken away ("Do not have [Blast]").
    if (dice_abilities_changed(fx)) {
        if (!modified) modified = weapon;
        apply_dice_abilities(fx, *modified);
    }
    // M168 (D-174): a target treated as containing fewer than five models for [BLAST] (Preservation Imperative).
    WeaponSelection counted = selection;
    if (counted.target_models_at_selection >= 5 && record_blast_fewer(state, target)) counted.target_models_at_selection = 4;
    // M174b (D-189, WA1): "[Rapid Fire] attacks benefit from [Rapid Fire] when targeting units up to that attack's
    // maximum range" (Codex Fire-Patterns): its target was within range at Select Targets (04.02).
    if (fx.rapid_fire_full_range) counted.target_within_half_range = true;
    return selection_dice(modified ? *modified : weapon, counted, context);
}

SaveAgainst save_against(const GameState& state, UnitId attacker, const WeaponSelection& selection,
                         const AttackProfile& profile, WeaponKind kind) {
    SaveAgainst against{kind, false, {}, {}};
    if (!records_in_play(state)) return against;
    const WeaponProfile& weapon = selected_profile(state, selection);
    against.psychic = std::any_of(weapon.abilities.begin(), weapon.abilities.end(), [](const WeaponAbility& a) {
        return std::holds_alternative<ability::Psychic>(a);
    });
    against.attacker_unit = attacker.v;
    against.attacker_model = selection.attacker.v;
    if (profile.damage.is_fixed()) against.damage = profile.damage.fixed_value();
    return against;
}

AttackValues selection_attack_values(const GameState& state, const WeaponSelection& selection,
                                    const AttackContext& context) {
    const WeaponProfile& wp = selected_profile(state, selection);
    const Unit& target = require_unit(state, selection.target);
    if (!records_in_play(state)) return attack_values(wp, selection, context, &target);
    const Unit& attacker = *find_unit_of_model(state, selection.attacker);
    const AttackFacts facts{selection.target_within_half_range, selection.benefit_of_cover};  // M203 (D-233, AT3)
    const RecordAttackEffects fx =
        record_attack_effects(state, attacker, require_model(state, selection.attacker), wp, target, &facts);
    return attack_values(wp, selection, context, &target, &fx);
}

std::vector<AttackBatch> gather_attack_batches(const GameState& state,
                                               std::span<const WeaponSelection> selections,
                                               const AttackContext& context) {
    std::vector<AttackBatch> batches;
    std::vector<std::vector<bool>> save_keys;  // per batch (attacker_save_key)
    std::vector<UnitId> target_order;  // 04.03 Select Enemy Unit: batches grouped per target
    for (std::size_t i = 0; i < selections.size(); ++i) {
        const WeaponSelection& sel = selections[i];
        const WeaponProfile& wp = selected_profile(state, sel);
        // The hit modifier, cover, [MELTA] and [ANTI] of this selection against its target (D-089, D-101).
        // M146 (D-148): with the records' effects on the attack (decided here, once its targets are selected).
        std::optional<RecordAttackEffects> fx;
        if (records_in_play(state)) {
            const AttackFacts facts{sel.target_within_half_range, sel.benefit_of_cover};  // M203 (D-233, AT3)
            fx = record_attack_effects(state, *find_unit_of_model(state, sel.attacker), require_model(state, sel.attacker),
                                       wp, require_unit(state, sel.target), &facts);
        }
        const AttackProfile profile =
            to_attack_profile(fx ? attack_values(wp, sel, context, &require_unit(state, sel.target), &*fx)
                                 : attack_values(wp, sel, context, &require_unit(state, sel.target)));
        const SelectionDice dice =
            fx ? record_selection_dice(state, *find_unit_of_model(state, sel.attacker), require_model(state, sel.attacker), wp,
                                       sel, context, require_unit(state, sel.target), *fx)
               : selection_dice(wp, sel, context);

        if (std::find(target_order.begin(), target_order.end(), sel.target) == target_order.end()) {
            target_order.push_back(sel.target);
        }
        // M174 (D-187, SV1; Codex on PR 141): a save against the attacks of some models splits the batch by attacker.
        std::vector<bool> save_key;
        if (records_in_play(state)) {
            if (const Unit* t = state.find_unit(sel.target)) {
                save_key = attacker_save_key(state, *t, *find_unit_of_model(state, sel.attacker),
                                             require_model(state, sel.attacker));
            }
        }
        std::size_t at = 0;
        while (at < batches.size() &&
               !(batches[at].target == sel.target && batches[at].profile == profile && save_keys[at] == save_key)) {
            ++at;
        }
        if (at == batches.size()) {
            batches.push_back(AttackBatch{sel.target, profile, {}, 0, {}});
            save_keys.push_back(save_key);
        }
        const auto it = batches.begin() + static_cast<std::ptrdiff_t>(at);
        it->selections.push_back(i);
        if (dice.random) {
            // D-069: rolled for this model and weapon when the batch is gathered for resolution (04.03).
            if (context.type == AttackType::Fighting) {
                throw std::logic_error("D-104: a melee weapon's random A is rolled before Select Targets");
            }
            it->random_attacks.push_back(RandomAttackDice{i, sel.attacker, *dice.random, dice.bonus, dice.rapid_fire});
        } else {
            it->attack_dice += dice.dice;
        }
    }
    // Keep every target's batches together, targets in first-appearance order.
    std::stable_sort(batches.begin(), batches.end(), [&](const AttackBatch& a, const AttackBatch& b) {
        const auto ia = std::find(target_order.begin(), target_order.end(), a.target);
        const auto ib = std::find(target_order.begin(), target_order.end(), b.target);
        return ia < ib;
    });
    return batches;
}

}  // namespace wh40k::core
