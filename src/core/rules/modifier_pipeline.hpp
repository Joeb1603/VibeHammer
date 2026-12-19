#pragma once

// M145 (D-147): the modifier pipeline. Every characteristic, roll and rule value the game modifies goes through
// apply_modifiers (a whole number), apply_distance_modifiers (a distance in mm) or apply_dice_modifiers (a random
// characteristic), so app 02.02.01 (Modifiers: their order and limits), app 02.02.02 (Ignore Modifiers) and D-011's cap
// on hit and wound rolls live in this one place. Each value comes back with every modifier and its source.
//
// The sources today are the core rules' (CoreSource); a record's (M146 onwards) is named by its index.

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "core/model/dice_expr.hpp"

namespace wh40k::core {

// What a modifier changes (02.02.01: "a value, characteristic or roll").
enum class ModifiedValue : std::uint8_t {
    // a model's characteristics (02.01)
    Move,
    Toughness,
    Save,
    InvulnSave,
    Wounds,
    Leadership,
    ObjectiveControl,
    // a weapon's characteristics in an attack (02.01)
    Range,
    Attacks,
    Skill,  // BS or WS
    Strength,
    ArmourPenetration,
    Damage,
    // dice rolls (02.02.01 "When modifying dice rolls")
    HitRoll,
    WoundRoll,
    SaveRoll,
    AdvanceRoll,
    ChargeRoll,
    BattleShockRoll,
    HazardRoll,
    FeelNoPainRoll,
    DeadlyDemiseRoll,
    MobileRoll,
    SurgeRoll,
    // other values (02.02.01 "Other modified rules")
    ChargeDistance,  // 21.03: the charge move's maximum distance (its own value, not the charge roll)
    DetectionRange,  // 13.09
    LoneOperative,   // 24.24
    StratagemCost,   // 15.01
    AuraRange,       // 22.01: an aura's range (M146: records)
};

[[nodiscard]] std::string to_string(ModifiedValue v);
[[nodiscard]] bool is_roll(ModifiedValue v) noexcept;

// 02.02.01's steps 1-5 (step 6 rounds fractions up).
enum class ModifierOp : std::uint8_t { Set, Multiply, Add, Divide, Subtract };

// The core rules that modify a value today, each with its rule number (rule_number).
enum class CoreSource : std::uint8_t {
    Heavy,                  // 24.16 [HEAVY]: +1 to hit
    Lance,                  // 24.21 [LANCE]: +1 to wound after a charge move
    Melta,                  // 24.25 [MELTA X]: +X D within half range
    RapidFire,              // 24.30 [RAPID FIRE X]: +X A within half range
    Blast,                  // 24.05 [BLAST]: +X A per five models
    Cleave,                 // 24.06 [CLEAVE X]: +X A per five models
    BenefitOfCover,         // 13.08 (with 24.33 Stealth, 15.10 Smokescreen, 10.07): BS worsened by 1
    CloseQuartersShooting,  // 10.06: -1 to hit for a MONSTER/VEHICLE model
    EngagedMonsterTarget,   // 17.03: -1 to hit at an engaged MONSTER/VEHICLE unit
    Damaged,                // app 24.39: -1 to hit
    Anti,                   // 24.03 [ANTI-X Y+]: a critical wound on Y+ against X
    IndirectShooting,       // 10.07: an unmodified hit roll of 1-3 fails
    SnapShooting,           // 15.09: only an unmodified 6 hits
    EpicChallenge,          // 15.03: [PRECISION] on the CHARACTER model's melee weapons
    ArmourPenetration,      // 05.03: the attack's AP modifies the save roll
    IntoTheFray,            // 15.11: a charge roll greater than 6 (after modifiers) is changed to 6
    TakeToTheSkies,         // 21.03: subtract 2" from the maximum distance
    BattleShocked,          // 01.07 / 14.02: a battle-shocked unit's OC is '-'
    PlungingFire,           // 22.05 (M146, D-148): a TOWERING model's ranged attack at a unit within 12": BS +1
    TestOnly,               // a test's own source (tests only)
    Fortification,          // M168b (D-175): the hand-written Fortification rule: -1 to hit at a unit it holds
};

[[nodiscard]] std::string rule_number(CoreSource s);  // "24.16", "13.08", ...
[[nodiscard]] std::string to_string(CoreSource s);    // "[HEAVY]", "Benefit of Cover", ...

// Where a modifier comes from: a core rule, or (M146 onwards) a record of the state's army rules.
struct ModifierSource {
    std::optional<CoreSource> core;
    std::optional<std::uint32_t> record;
    friend bool operator==(const ModifierSource&, const ModifierSource&) = default;
};

struct Modifier {
    ModifierOp op = ModifierOp::Add;
    DiceExpr amount = DiceExpr::fixed(0);  // a number (or dice: +D3 attacks, apply_dice_modifiers only)
    // Its own limit ("improve the Sv by 1 (to a maximum of 3+)"): applying it can't take the value past this, in the
    // value's numbers, in the direction the modifier moves it.
    std::optional<int> bound;
    // "Not cumulative with ...": of the modifiers that share a non-zero group, only the best for the value's owner
    // applies (the largest improvement).
    std::uint8_t not_cumulative = 0;
    // Death Mask of Ollanius' "instead of": this modifier replaces those of that source (they are dropped).
    std::optional<CoreSource> instead_of;
    ModifierSource source;
    friend bool operator==(const Modifier&, const Modifier&) = default;
};

[[nodiscard]] Modifier core_modifier(ModifierOp op, int amount, CoreSource source);

// 02.02.01 "Improving / worsening": WS, BS, Sv, InSv and Ld improve by subtracting from the number before the plus sign;
// AP improves by subtracting (more negative) and worsens by adding (to a maximum of 0); every other value improves by
// adding. A roll improves by adding.
[[nodiscard]] Modifier improve(ModifiedValue v, int by, ModifierSource source);
[[nodiscard]] Modifier worsen(ModifiedValue v, int by, ModifierSource source);
// Whether a modifier is beneficial for the value's owner (02.02.02's choice).
[[nodiscard]] bool improves(ModifiedValue v, const Modifier& m);

// 02.02.02 Ignore Modifiers: a rule lets the owner ignore some or all modifiers of the value. D-147 (own decision): the
// owner ignores every detrimental modifier and keeps every beneficial one (never worse for them, as D-105).
struct IgnoreModifiers {
    bool detrimental = false;
};

// A whole-number value with its modifiers. `none` is a characteristic of '-' (OC of a battle-shocked unit): it
// can't be modified and has no number.
struct Modified {
    int base = 0;
    int value = 0;
    bool none = false;
    std::vector<Modifier> applied;  // in 02.02.01's order
    std::vector<Modifier> ignored;  // 02.02.02 (and the ones another replaced, `instead_of`)
    bool limited = false;           // a limit of 02.02.01 (or a modifier's own bound) changed the value
    [[nodiscard]] std::optional<int> number() const { return none ? std::nullopt : std::optional<int>(value); }
};

// The limits after all modifiers (02.02.01), in the value's numbers: nullopt where there is none on that side.
struct ValueLimits {
    std::optional<int> min;
    std::optional<int> max;
};
[[nodiscard]] ValueLimits value_limits(ModifiedValue v);

// The one place 02.02.01 is applied to a whole number: the modifiers dropped by 02.02.02 and by `instead_of`, then
// step 1 (set; a set to 0 or to '-' is final, D-147), 2 multiply, 3 add, 4 divide, 5 subtract, 6 round fractions up,
// then the limits. D-147 (own decision): the limits bind only a modified value (02.02.01: "after all modifiers have been
// applied"), so a characteristic as printed is read as it is; detection range and Lone Operative are bounded always
// (D-107). Every amount must be fixed (logic_error otherwise).
[[nodiscard]] Modified apply_modifiers(ModifiedValue v, int base, std::span<const Modifier> modifiers,
                                       const IgnoreModifiers& ignore = {});
// A characteristic of '-' (02.02.01: never modified).
[[nodiscard]] Modified unmodifiable(ModifiedValue v);

// A distance (M, Range, the charge distance) in mm: the modifiers' amounts are inches. With no modifier the value is
// the base exactly (bit for bit).
struct ModifiedDistance {
    float base_mm = 0.0f;
    float value_mm = 0.0f;
    std::vector<Modifier> applied;
    std::vector<Modifier> ignored;
    bool limited = false;
};
[[nodiscard]] ModifiedDistance apply_distance_modifiers(ModifiedValue v, float base_mm,
                                                        std::span<const Modifier> modifiers,
                                                        const IgnoreModifiers& ignore = {});

// A random characteristic (A, D: 02.02.03): a set replaces the expression, fixed additions and subtractions are added
// to its modifier (D6+1 with +2 is D6+3; 02.02.03: the "+1" of D6+1 is part of the characteristic), and dice amounts
// (+D3) are kept apart to be rolled. The limits (A, D at least 1) are applied to the result once rolled:
// limited_dice_result.
struct ModifiedDice {
    DiceExpr base;
    DiceExpr value;
    std::vector<DiceExpr> extra_dice;  // random amounts to add (+D3)
    std::vector<Modifier> applied;
    std::vector<Modifier> ignored;
};
[[nodiscard]] ModifiedDice apply_dice_modifiers(ModifiedValue v, const DiceExpr& base,
                                                std::span<const Modifier> modifiers,
                                                const IgnoreModifiers& ignore = {});
[[nodiscard]] int limited_dice_result(ModifiedValue v, int rolled, bool modified);

// ---- Dice rolls (02.02.01 "When modifying dice rolls") ----

// D-011 / app 02.02.01: hit and wound rolls can never be modified by more than -1 or +1 in total.
[[nodiscard]] constexpr int cap_hit_wound_modifier(int net_modifier) noexcept {
    return net_modifier < -1 ? -1 : (net_modifier > 1 ? 1 : net_modifier);
}
// D-011 / app 02.02.01: a result that would be less than 1 is changed to 1; a D6 can be modified above 6.
[[nodiscard]] constexpr int modified_result(int unmodified, int modifier) noexcept {
    return unmodified + modifier < 1 ? 1 : unmodified + modifier;
}

// The net modifier of a roll (the additions less the subtractions), each with its source.
struct RollModifiers {
    std::vector<Modifier> applied;
    std::vector<Modifier> ignored;
    int net = 0;  // before any cap
    // D-011: the net modifier a hit or wound roll applies (capped to -1..+1); every other roll's is `net`.
    [[nodiscard]] int applied_net(ModifiedValue roll) const;
};
[[nodiscard]] RollModifiers roll_modifiers(ModifiedValue roll, std::span<const Modifier> modifiers,
                                           const IgnoreModifiers& ignore = {});

// A roll's result: the unmodified roll with its net modifier (D-011's cap for hit and wound rolls), at least 1; a
// charge roll at most 12 (02.02.01); `at_most` a rule's own limit after modifiers (15.11 Into the Fray: 6).
[[nodiscard]] int modified_roll(ModifiedValue roll, int unmodified, int net_modifier,
                                std::optional<int> at_most = std::nullopt);

}  // namespace wh40k::core
