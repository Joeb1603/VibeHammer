#pragma once

// Plain data types of the attack rules (04, 05) that GameState stores while an attack is in
// progress. Kept free of GameState so state/flow.hpp can include them; the functions that use them
// live in attacks.hpp and attack_sequence.hpp.

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

#include "core/model/dice_expr.hpp"
#include "core/model/weapon.hpp"
#include "core/state/rule_uses.hpp"
#include "core/types/ids.hpp"

namespace wh40k::core {

enum class AttackType : std::uint8_t {
    Shooting,  // ranged attacks with ranged weapons (04.01 While Shooting)
    Fighting,  // melee attacks with melee weapons (04.01 While Fighting)
};

// Facts about the attacking unit that the caller (Shooting/Fight phase, M8/M10) determines.
struct AttackContext {
    AttackType type = AttackType::Shooting;
    // 24.16 [HEAVY]: in your Shooting phase, the attacking unit is unengaged, was not set up on the
    // battlefield this turn, and no model in it has moved more than 3" this turn.
    bool heavy_conditions_met = false;
    // D-097 (M96): 15.09 snap shooting: only an unmodified 6 hits (and is not a critical hit), [TORRENT] still hits
    // automatically, no hit roll is re-rolled, no new target (04.03.03); [HEAVY] and 17.03 are off (07.02.01).
    bool snap_shooting = false;
    // M99 (D-101): 24.21 [LANCE]: the attacking unit made a charge move this turn. Omitted from JSON when false.
    bool charged = false;
    // M207 (D-237): a rule's shooting whose hits need an unmodified 6, whatever the BS and the modifiers
    // (Counterstrategist). Unlike snap shooting its 6s are critical hits and its hit rolls can be re-rolled. Omitted from
    // JSON when false.
    bool hits_on_sixes = false;
    friend bool operator==(const AttackContext&, const AttackContext&) = default;
};

// D-073: a rule that gave a selection -1 to its hit rolls when its targets were selected (each is recorded once).
enum class HitModifierRule : std::uint8_t {
    CloseQuartersMonster,  // 10.06: a MONSTER/VEHICLE model in close-quarters shooting
    EngagedMonsterTarget,  // 17.03: the target is an engaged enemy MONSTER/VEHICLE unit
    Damaged,               // M117 (D-119): the app's 24.39: the attacking model is damaged
    Fortification,         // M168b (D-175): the target is only within Engagement Range of the rule's FORTIFICATIONs
};

// 04.01 + 04.02: one weapon selected by one model, the profile it uses (D-001: chosen per model),
// and its target. A melee weapon splitting its attacks (04.02) appears once per target.
struct WeaponSelection {
    ModelId attacker;
    std::size_t weapon_index = 0;   // into Model::weapons
    std::size_t profile_index = 0;  // into Weapon::profiles
    UnitId target;
    // 04.02 Splitting Melee Attacks: attacks declared against this target. nullopt = all of them.
    std::optional<int> declared_attacks;
    // Recorded in the Select Targets step, because Gather Attack Dice refers back to it:
    bool target_within_half_range = false;  // 24.30 [RAPID FIRE]
    int target_models_at_selection = 0;     // 24.05 [BLAST]
    // Hit roll modifier from the shooting type and the target, before the D-011 cap (10.06: -1 for a
    // MONSTER/VEHICLE model unless a [CLOSE-QUARTERS] weapon targets a unit its unit is engaged with; 17.03: -1 at an
    // engaged MONSTER/VEHICLE unit, with the same exception; both count, D-073).
    int hit_modifier = 0;
    // D-073: the rules behind hit_modifier (-1 each), for clients to explain. Omitted from JSON when empty.
    std::vector<HitModifierRule> hit_modifier_rules{};
    // D-089 (M88): 13.08 the target has the benefit of cover against this model's attacks (decided here, at Select
    // Targets): the attacks' BS is worsened by 1 (attacks.cpp). Omitted from JSON when false.
    bool benefit_of_cover = false;
    // M101 (D-103): 10.07: the highest unmodified hit roll that fails whatever the BS: 1 (05.01), or 5 or 3 for an
    // [INDIRECT FIRE] weapon in indirect shooting (decided at Select Targets). Omitted from JSON when 1.
    int hit_fails_to = 1;
    // M102 (D-104): a melee weapon's random A, rolled after Select Weapons and before Select Targets (04.02 needs it):
    // the weapon's A for this selection. Omitted from JSON when absent (a fixed A, or a ranged weapon).
    std::optional<int> rolled_attacks{};
    // M112 (D-114): 15.03 Epic Challenge: this melee weapon has the [PRECISION] ability (24.28) "until the end of the
    // phase" (the selected CHARACTER model's weapon that lacks it). Omitted from JSON when false.
    bool precision = false;
    // M146 (D-148): 22.05 Plunging Fire: a TOWERING attacking model's ranged attack at a visible unit within 12" (none
    // by or at AIRCRAFT, 23.03) has its BS improved by 1 (decided here, as the benefit of cover). The height clause
    // waits for the z axis (TODO(z), D-087). Omitted from JSON when false.
    bool plunging_fire = false;
    // M210 (D-240, LA4): the weapon's attacks are resolved against this unit without selecting it as a target (the
    // Deathstrike's Plasma Warhead): a friendly unit too, no rule about its attacks' targets hears it, and no new target
    // (04.03.03). Omitted from JSON when false.
    bool no_target = false;
    friend bool operator==(const WeaponSelection&, const WeaponSelection&) = default;
};

// 04.03.03 Target No Longer Eligible or Viable (D-093, M92): a weapon selection whose target is gone, given a new one.
struct AttackRetarget {
    std::size_t selection = 0;  // index into the attack's WeaponSelection list
    UnitId target;              // the new target
    friend bool operator==(const AttackRetarget&, const AttackRetarget&) = default;
};

// D-006 / 04.03 Identical Attacks: everything that still affects an attack from the hit roll onward.
// Two attacks against the same target are identical iff their AttackProfiles are equal.
struct AttackProfile {
    std::optional<int> skill;  // BS/WS; nullopt for [TORRENT] (auto-hit, 24.37)
    bool torrent = false;
    int strength = 0;
    int armour_penetration = 0;
    DiceExpr damage;
    // Sum of applicable hit / wound roll modifiers, before the D-011 cap. Includes [HEAVY] +1 only when
    // it applies (24.16), and [LANCE]'s +1 to wound after a charge move (24.21). `damage` includes [MELTA X]'s +X
    // within half range (24.25).
    int hit_modifier = 0;
    int wound_modifier = 0;
    // Remaining abilities that act at hit roll or later (e.g. [TWIN-LINKED], [HAZARDOUS],
    // [DEVASTATING WOUNDS], unrecognised text), in a canonical order. Abilities used up when weapons,
    // targets or dice are selected/gathered ([ASSAULT], [CLOSE-QUARTERS], [RAPID FIRE], [BLAST]) are
    // excluded (D-006).
    std::vector<WeaponAbility> attack_time_abilities;
    // D-097 (M96): the attack is a snap shot (15.09): judge_hit_rolls hits only on an unmodified 6, never critical.
    bool snap_shooting = false;
    // M99 (D-101): 24.03 [ANTI-X Y+]: an unmodified wound roll of this or more is a critical wound (05.02: 6; lower
    // against a target unit with the weapon's keyword X). Omitted from JSON when 6.
    int critical_wound_on = 6;
    // M146 (D-148): a record's critical threshold for the hit roll (05.01: an unmodified 6 otherwise).
    int critical_hit_on = 6;
    // M163 (D-169): a record's threshold for a successful hit or wound roll only ("a successful unmodified Hit roll of
    // 5+ scores a Critical Hit": a roll that fails after its modifiers stays a failure). Omitted from JSON when 6.
    int critical_hit_on_success = 6;
    int critical_wound_on_success = 6;
    // M101 (D-103): 10.07: an unmodified hit roll of this or less fails (05.01: 1; indirect shooting: 5 or 3). A value
    // above 1 marks the attacks of an [INDIRECT FIRE] weapon in indirect shooting, whose hit rolls can't be re-rolled.
    // Omitted from JSON when 1.
    int unmodified_hit_fails_to = 1;
    // M147 (D-149): the records' re-rolls and roll changes of this attack's hit, wound and damage rolls, decided when its
    // batch is gathered (as the other record effects, D-148): two attacks with different ones are not identical (D-006).
    // Omitted from JSON when empty.
    std::vector<RuleBlockRef> roll_rules{};
    // M151 (D-153): Hive Predators: an attack that scores a critical hit against a CHARACTER unit has [PRECISION] (its
    // pool split off after the wound rolls, app 05.03.02). Omitted from JSON when false.
    bool precision_on_critical_hit = false;
    // M151 (D-153): Black Crusade: the [DEVASTATING WOUNDS] the record's effect gave this attack, whose mortal wounds its
    // unit's entry counts (record, effect, block). Omitted from JSON when none.
    std::optional<RuleBlockRef> devastating_count{};
    // M161 (D-167, G5): "on a Critical Wound, improve the Armour Penetration characteristic of that attack": the AP of
    // the attacks that score a critical wound (their pool split off after the wound rolls, app 05.03.02). Omitted from
    // JSON when absent.
    std::optional<int> critical_wound_ap{};
    // M161 (D-167, S2): a record's "hits are scored on unmodified Hit rolls of X+" for this unit's snap shots (15.09:
    // otherwise only a 6). Omitted from JSON when absent.
    std::optional<int> snap_hits_on{};
    friend bool operator==(const AttackProfile&, const AttackProfile&) = default;
};

// ---- D-069 Random Characteristics (app-only rule; the functions are in random_characteristics.hpp) ----

// One roll of a random characteristic (01.05): the D6 rolled, in order (a D3 is one D6 halved, rounding up), and the
// result (the dice, halved for a D3, plus the expression's modifier).
struct CharacteristicRoll {
    std::vector<int> dice;
    int value = 0;
    friend bool operator==(const CharacteristicRoll&, const CharacteristicRoll&) = default;
};

// D-069 (04.03 Gather Attack Dice): a selection whose weapon has a random A, not rolled yet. It is rolled for that
// model and weapon when its batch is gathered for resolution; the [BLAST] / [RAPID FIRE] dice are added after.
struct RandomAttackDice {
    std::size_t selection = 0;  // index into the WeaponSelection list
    ModelId model;              // the selection's attacker
    DiceExpr attacks;           // the weapon's A, e.g. D6+3
    int bonus = 0;              // 24.05 [BLAST] and 24.30 [RAPID FIRE] dice, added after the roll
    // M102 (D-104): 24.30 [RAPID FIRE X] with a random X, within half range: rolled after the A (a fixed A rolls no
    // dice). Omitted from JSON when absent.
    std::optional<DiceExpr> rapid_fire{};
    friend bool operator==(const RandomAttackDice&, const RandomAttackDice&) = default;
};

// D-069: one selection's random A, rolled.
struct AttackDiceRoll {
    std::size_t selection = 0;
    ModelId model;
    DiceExpr attacks;
    CharacteristicRoll roll;  // the A rolled (no dice for a fixed A)
    int bonus = 0;            // added after the roll
    // M102 (D-104): the random X of 24.30 [RAPID FIRE X], rolled after the A. Omitted from JSON when absent.
    std::optional<CharacteristicRoll> rapid_fire{};
    [[nodiscard]] int total() const noexcept { return roll.value + bonus + (rapid_fire ? rapid_fire->value : 0); }
    friend bool operator==(const AttackDiceRoll&, const AttackDiceRoll&) = default;
};

// 04.03: the attack dice gathered together because they come from identical attacks (D-006) against
// the same target.
struct AttackBatch {
    UnitId target;
    AttackProfile profile;
    std::vector<std::size_t> selections;  // indices into the WeaponSelection list
    // The dice gathered so far: the fixed-A selections' (with their bonus dice). D-069: a random A is added when it
    // is rolled, as the batch is gathered for resolution.
    int attack_dice = 0;
    // D-069: the selections whose random A is still to be rolled (empty for fixed A, and once rolled). Omitted from
    // JSON when empty.
    std::vector<RandomAttackDice> random_attacks{};
    friend bool operator==(const AttackBatch&, const AttackBatch&) = default;
};

// ---- 05.01 Hit Rolls (the functions are in attack_sequence.hpp) ----

enum class HitOutcome : std::uint8_t { Fail, Hit, CriticalHit, AutoHit };

struct HitRoll {
    std::optional<int> unmodified;  // nullopt: [TORRENT] automatically hits, no roll is made (24.37)
    std::optional<int> modified;
    HitOutcome outcome = HitOutcome::Fail;
    friend bool operator==(const HitRoll&, const HitRoll&) = default;
};

struct HitRolls {
    std::vector<HitRoll> rolls;
    // 24.36 [SUSTAINED HITS X]: the additional hits scored by critical hits (X each). They are hits, not
    // critical hits (D-071), and have no roll of their own.
    int sustained_hits = 0;
    // M102 (D-104): with a random X, one roll per critical hit (made once the hit rolls stand); `sustained_hits` is
    // their sum. Omitted from JSON when empty.
    std::vector<CharacteristicRoll> sustained_rolls{};
    [[nodiscard]] int hits() const;  // every hit scored: rolls that hit (critical and automatic included) plus sustained
    [[nodiscard]] int rolled_hits() const;  // the rolls (or automatic hits) that hit, without the sustained hits
    [[nodiscard]] int critical_hits() const;
    friend bool operator==(const HitRolls&, const HitRolls&) = default;
};

// ---- 05.02 Wound Rolls (the functions are in attack_sequence.hpp) ----

enum class WoundOutcome : std::uint8_t { Fail, Wound, CriticalWound };

struct WoundRoll {
    int unmodified = 0;
    int modified = 0;
    WoundOutcome outcome = WoundOutcome::Fail;
    friend bool operator==(const WoundRoll&, const WoundRoll&) = default;
};

struct WoundRolls {
    int required = 0;
    std::vector<WoundRoll> rolls;
    // 24.23 [LETHAL HITS] (M100, D-102): the attacks that wound automatically (a critical hit each); no wound roll is
    // made for them and they are not critical wounds (app 01.05.01). Omitted from JSON when 0.
    int automatic = 0;
    [[nodiscard]] int wounds() const;  // includes critical wounds and automatic wounds
    [[nodiscard]] int critical_wounds() const;
    friend bool operator==(const WoundRolls&, const WoundRolls&) = default;
};

// 05.03 Create Groups: one group per CHARACTER model; one group for all other models with the same
// W, Sv and InSv characteristics.
struct AllocationGroup {
    std::vector<ModelId> models;
    bool character = false;
    int wounds = 0;  // W characteristic shared by the group
    std::optional<int> save;
    std::optional<int> invuln_save;
    friend bool operator==(const AllocationGroup&, const AllocationGroup&) = default;
};

}  // namespace wh40k::core
