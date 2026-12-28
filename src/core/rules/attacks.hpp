#pragma once

// 04 Making Attacks: selecting weapons and targets (inputs), identical attacks (D-006) and
// gathering attack dice (04.03). The dice are rolled by attack_sequence.hpp (05).
// The data types (AttackContext, WeaponSelection, AttackProfile, AttackBatch) are in attack_types.hpp.

#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "core/model/weapon.hpp"
#include "core/rules/attack_types.hpp"
#include "core/state/game_state.hpp"
#include "core/types/ids.hpp"
#include "core/rules/weapon_abilities.hpp"

namespace wh40k::core {

// Builds a WeaponSelection, recording the Select Targets facts from `state`. Does not check target
// eligibility (visible, in range, unengaged, 04.02): that belongs to the phases (M8/M10).
// Throws std::logic_error for unknown models/units or out-of-range indices.
[[nodiscard]] WeaponSelection select_weapon_target(const GameState& state, ModelId attacker,
                                                   std::size_t weapon_index, std::size_t profile_index,
                                                   UnitId target,
                                                   std::optional<int> declared_attacks = std::nullopt);

// The profile a selection uses. Throws std::logic_error if the attacker or indices are invalid.
[[nodiscard]] const WeaponProfile& selected_profile(const GameState& state, const WeaponSelection& sel);

[[nodiscard]] AttackProfile make_attack_profile(const WeaponProfile& weapon, const AttackContext& context);

// M99 (D-101): the profile of one selection's attacks against `target` (D-006: what gather_attack_batches compares):
// make_attack_profile, then the facts recorded at Select Targets and the target's keywords:
// - the selection's hit modifier (10.06, 17.03) and its benefit of cover (13.08: BS worsened by 1, no worse than 6+);
// - 24.25 [MELTA X]: +X to D when the target was within half range;
// - 24.03 [ANTI-X Y+]: the critical wound threshold against a target unit with the keyword (anti_critical_wound_on).
// The bots' hypothetical volleys call it with a selection they fill in themselves, so both read the rules here.
[[nodiscard]] AttackProfile selection_attack_profile(const WeaponProfile& weapon, const WeaponSelection& selection,
                                                     const AttackContext& context, const Unit& target);

// The [MELTA] and [ANTI] part of selection_attack_profile, on a profile made otherwise.
void apply_target_abilities(AttackProfile& profile, const WeaponProfile& weapon, const WeaponSelection& selection,
                            const Unit& target);

// M145 (D-147): an attack's values through the modifier pipeline (02.02.01), each with the modifiers that apply and
// their sources: the weapon's BS/WS (13.08's cover), S, AP, D (24.25 [MELTA X]), the hit roll's modifiers ([HEAVY],
// 10.06, 17.03, 24.39 Damaged, recorded at selection) and the wound roll's ([LANCE]), the critical wound threshold
// (24.03 [ANTI]), the abilities that act at the hit roll or later (24.01's conditions met; 15.03's [PRECISION]) and
// 10.07's and 15.09's facts. `target` nullptr: the weapon's values before a target (no [MELTA], no [ANTI], conditioned
// abilities kept with their condition).
struct AttackValues {
    bool torrent = false;
    std::optional<Modified> skill;  // nullopt for [TORRENT]
    Modified strength;
    Modified armour_penetration;
    ModifiedDice damage;
    RollModifiers hit;    // `net` is AttackProfile::hit_modifier (before D-011's cap)
    RollModifiers wound;  // `net` is AttackProfile::wound_modifier
    int critical_wound_on = 6;
    int critical_hit_on = 6;  // M146 (D-148)
    int critical_hit_on_success = 6;    // M163 (D-169): only a successful hit roll
    int critical_wound_on_success = 6;  // M163 (D-169): only a successful wound roll
    std::vector<RuleBlockRef> roll_rules;  // M147 (D-149): the records' re-rolls and roll changes
    bool precision_on_critical_hit = false;          // M151 (D-153): Hive Predators
    std::optional<RuleBlockRef> devastating_count;  // M151 (D-153): Black Crusade's count
    std::optional<Modified> critical_wound_ap;      // M161 (D-167, G5): the AP of an attack that scores a critical wound
    std::vector<WeaponAbility> attack_time_abilities;
    bool snap_shooting = false;
    int unmodified_hit_fails_to = 1;
    std::optional<int> snap_hits_on;  // M161 (D-167, S2): a record's X+ for snap shots
};
// M146 (D-148): `records` the records' effects on the attack (record_effects.hpp; nullptr: none).
struct RecordAttackEffects;
[[nodiscard]] AttackValues attack_values(const WeaponProfile& weapon, const WeaponSelection& selection,
                                         const AttackContext& context, const Unit* target,
                                         const RecordAttackEffects* records = nullptr);
// Exactly the AttackProfile the engine has always made from the same inputs (the saved field, D-006's comparison).
[[nodiscard]] AttackProfile to_attack_profile(const AttackValues& values);
// M153 (D-155): the values gather_attack_batches gives one selection's attacks against its target (the records' effects
// decided now, when records are in play; attack_values without them otherwise): to_attack_profile of it is the batch's
// AttackProfile. Read-only, for the client's previews and dice cards (each modifier with its source).
[[nodiscard]] AttackValues selection_attack_values(const GameState& state, const WeaponSelection& selection,
                                                   const AttackContext& context);

// M174 (D-187, SV1): the attacks 05.03's groups are read for: their type, and with records in play whether they are
// Psychic Attacks (22.03), the attacking model (a batch's is its first selection's) and, M203 (D-233, AT3), their D where
// it is fixed ("an attack with a Damage characteristic of 1"; `profile`: the batch's).
[[nodiscard]] SaveAgainst save_against(const GameState& state, UnitId attacker, const WeaponSelection& selection,
                                       const AttackProfile& profile, WeaponKind kind);

// M145 (D-147): the source of a hit modifier the selection recorded.
[[nodiscard]] CoreSource hit_modifier_source(HitModifierRule rule);

// The context of a unit's melee attacks (04.01 While Fighting): 24.21 [LANCE] reads whether it made a charge move this
// turn.
[[nodiscard]] AttackContext fighting_context(const Unit& unit);

// 24.03 [ANTI-X Y+]: the unmodified wound roll that is a critical wound for `weapon` against `target`: 6 (05.02), or
// the lowest Y of its [ANTI] instances whose keyword the target unit has (24.02 Duplicated Abilities: the controlling
// player selects one instance; the lowest Y that applies is always their best choice, D-101).
[[nodiscard]] int anti_critical_wound_on(const WeaponProfile& weapon, const Unit& target);
// Does this [ANTI] instance apply to the target unit (24.01: one or more of its keywords; "non-X": none of them)?
[[nodiscard]] bool anti_applies(const ability::Anti& anti, const Unit& target);

// 24.23 [LETHAL HITS] (M100, D-102): does the profile have it (each critical hit wounds automatically)?
[[nodiscard]] bool lethal_hits(const AttackProfile& profile);

// 24.01 (M100, D-102): does the target unit meet an ability's keyword condition (one or more of the keywords; "non-":
// none of them; no keywords: always)?
[[nodiscard]] bool condition_met(const ability::TargetCondition& condition, const Unit& target);

// 24.29 [PSYCHIC] (M100, D-102): the modifiers that worsen the attack's BS/WS or its hit roll are ignored (10.06's and
// 17.03's -1, 13.08's cover), and those that improve it are kept ([HEAVY]'s +1).
[[nodiscard]] bool ignores_hit_penalties(const WeaponAbilities& weapon);  // in play (D-147)
[[nodiscard]] bool ignores_hit_penalties(const WeaponProfile& weapon);    // the profile's own

// 24.26 [ONE SHOT] (M100, D-102): why `profile` of `weapon` can't be selected again: the weapon has already been
// selected to make attacks with this battle. nullopt if it can.
[[nodiscard]] std::optional<std::string> one_shot_problem(const Weapon& weapon, const WeaponProfile& profile);
// 24.26: the selections' [ONE SHOT] weapons are spent (called when the unit's attacks start).
void spend_one_shot_weapons(GameState& state, std::span<const WeaponSelection> selections);

// 24.10 [DEVASTATING WOUNDS]: does the profile have it (each critical wound ends the attack sequence for that attack and
// inflicts the weapon's D in mortal wounds)?
[[nodiscard]] bool devastating_wounds(const AttackProfile& profile);

// D-026 / D-071: the engine rejects weapons with an ability it does not recognise (ability::Unknown, e.g. a datasheet's
// own weapon ability) when they are selected, and (D-103) app 24.37.01's malformed [TORRENT] profiles. Every core weapon
// ability is implemented since M102 (D-104), a random A on a melee weapon and a random X included. Rule-cited reason,
// or nullopt if the profile can be used.
[[nodiscard]] std::optional<std::string> unimplemented_ability_problem(const WeaponProfile& weapon);

// App 04.01.03 Multiple Weapon Profiles (M136, D-138): "Hunter profiles can only target units with the specified
// keywords": a Hunter profile (WeaponProfile::hunter) and a target unit without any one of them (has_any_keyword: an
// attached unit has a keyword while one of its models has it, D-109). Rule-cited reason, or nullopt.
[[nodiscard]] std::optional<std::string> hunter_problem(const WeaponProfile& weapon, const Unit& target);

// 24.36 [SUSTAINED HITS X]: the X of an attack profile, 0 without the ability. D-071: with two instances
// (24.02 Duplicated Abilities, the controlling player selects one) the highest is used.
// M102 (D-104): 0 when the instance used has a random X; random_sustained_hits gives it (rolled per critical hit).
[[nodiscard]] int sustained_hits(const AttackProfile& profile);
[[nodiscard]] std::optional<DiceExpr> random_sustained_hits(const AttackProfile& profile);

// 24.11: is `weapon` an [EXTRA ATTACKS] weapon (one of its melee profiles has the ability; D-071)?
[[nodiscard]] bool is_extra_attacks_weapon(const Weapon& weapon);

// 24.15 [HAZARDOUS]: the number of [HAZARDOUS] weapons selected in the Select Weapons step: distinct
// (model, weapon) pairs whose selected profile has the ability, so a melee weapon splitting its attacks
// between targets counts once (D-071). Throws std::logic_error for an unknown model or index.
[[nodiscard]] int hazardous_weapons_selected(const GameState& state, std::span<const WeaponSelection> selections);
// M174b (D-189, RR1): the modifier of each of those hazard rolls (a record's "+1 to hazard rolls made for its X
// weapons"), in the same order; empty when none is modified.
[[nodiscard]] std::vector<int> hazardous_weapon_modifiers(const GameState& state,
                                                          std::span<const WeaponSelection> selections);

// 04.03 Gather Attack Dice for one selection, before anything is rolled: A, plus [RAPID FIRE X] if the target was
// within half range at selection (24.30), plus [BLAST X] per five target models at selection (24.05). A melee
// selection that split its attacks gathers exactly its declared attacks.
struct SelectionDice {
    int dice = 0;                    // the dice known now: a fixed A with its bonus dice; 0 for a random A
    std::optional<DiceExpr> random;  // D-069: a random A, rolled when the batch is gathered for resolution
    int bonus = 0;                   // D-069: with a random A, its [RAPID FIRE] / [BLAST] dice, added after the roll
    // M102 (D-104): a random [RAPID FIRE] X within half range, rolled after the A. With it `random` is the weapon's A
    // even when fixed (rolling no dice).
    std::optional<DiceExpr> rapid_fire{};
    friend bool operator==(const SelectionDice&, const SelectionDice&) = default;
};
// Throws std::logic_error on a weapon type that doesn't match the context or an invalid split. M102 (D-104): a melee
// selection with `rolled_attacks` gathers that A; without it a random melee A is returned as `random` (the bots'
// hypothetical volleys; the engine rolls it before Select Targets).
[[nodiscard]] SelectionDice selection_dice(const WeaponProfile& weapon, const WeaponSelection& selection,
                                           const AttackContext& context);
// M211 (D-241): the same with the records in play (gather_attack_batches' own reading, shared with the bot's odds): the
// records' modifiers of the A (M148), the abilities granted or removed that it reads (M174b), a target counted as fewer
// than five models for [BLAST] (M168) and [RAPID FIRE] up to the full range (M174b). `fx`: record_attack_effects of the
// same attack; `model` is one of `attacker`'s and `weapon` one of its profiles.
[[nodiscard]] SelectionDice record_selection_dice(const GameState& state, const Unit& attacker, const Model& model,
                                                  const WeaponProfile& weapon, const WeaponSelection& selection,
                                                  const AttackContext& context, const Unit& target,
                                                  const RecordAttackEffects& fx);
// The same for a weapon with a fixed A: selection_dice(...).dice. Precondition (std::logic_error otherwise): the A is
// fixed (D-069: a random A is rolled when its batch is resolved).
[[nodiscard]] int gather_attack_dice(const WeaponProfile& weapon, const WeaponSelection& selection,
                                     const AttackContext& context);

// 04.03 steps 1-2 for a whole attacking unit: groups the selections into batches of identical attacks
// per target. Batches are in first-appearance order (by target, then profile). The active player
// chooses which batch to resolve next (04.03 Select Enemy Unit / Gather Attack Dice; M5 engine). D-069: a selection
// with a random A is kept in its batch's random_attacks, to be rolled when the batch is resolved.
[[nodiscard]] std::vector<AttackBatch> gather_attack_batches(const GameState& state,
                                                             std::span<const WeaponSelection> selections,
                                                             const AttackContext& context);

// D-037: what each of a profile's abilities does to one selection, for clients to explain (read-only).
struct AbilityEffect {
    WeaponAbility ability;
    // It changes these attacks: [RAPID FIRE] / [BLAST] add dice, [HEAVY] adds 1 to hit, [TORRENT] hits
    // automatically, [SUSTAINED HITS] adds hits on critical hits, [HAZARDOUS] makes a hazard roll after the
    // unit's attacks and [EXTRA ATTACKS] is fought with in addition to another melee weapon (D-071); with
    // [TWIN-LINKED] the wound rolls can be re-rolled (D-072).
    // [ASSAULT] and [CLOSE-QUARTERS] act when the shooting type is chosen (10.05, 10.06), and unimplemented
    // abilities never act, so they are never active here.
    bool active = false;
    int extra_attack_dice = 0;  // 24.30 [RAPID FIRE X] within half range; 24.05 [BLAST X] per five models
    std::optional<DiceExpr> random_extra_dice{};  // M102 (D-104): a random [RAPID FIRE] X within half range
    int hit_modifier = 0;       // 24.16 [HEAVY]: +1 when its conditions apply
    // M99 (D-101):
    int wound_modifier = 0;     // 24.21 [LANCE]: +1 when the unit made a charge move this turn
    int damage_modifier = 0;    // 24.25 [MELTA X]: +X within half range
    int critical_wound_on = 0;  // 24.03 [ANTI-X Y+]: Y against a target with the keyword; 0 when it doesn't apply
    // M100 (D-102): the ability has a keyword condition the target doesn't meet (24.01): it does nothing here.
    bool condition_unmet = false;
    friend bool operator==(const AbilityEffect&, const AbilityEffect&) = default;
};

// One entry per ability on `weapon`, in profile order. The extra dice and modifiers are those
// gather_attack_dice, make_attack_profile and selection_attack_profile give for the same inputs. M99: `target` is the
// selection's target unit, for [ANTI] (without it [ANTI] is never active).
[[nodiscard]] std::vector<AbilityEffect> ability_effects(const WeaponProfile& weapon, const WeaponSelection& selection,
                                                         const AttackContext& context, const Unit* target = nullptr);


}  // namespace wh40k::core
