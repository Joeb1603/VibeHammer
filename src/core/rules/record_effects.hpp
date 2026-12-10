#pragma once

// M146 (D-148): the army rules' records in play (GameState::army_rules: the records, where each attaches): which of
// their effects hold for a unit or a model now, read by the characteristic queries (core/rules/characteristics.hpp),
// the weapon abilities query, an attack's values when its batch is gathered, the benefit of cover and the battle-shock
// test. An effect holds:
// - always / {"while": {"led": true}}: for the unit (or models) its attachment names, while one of its source models is
//   in that unit (19.04, 22.04); an army's (a detachment rule) for every unit of its side;
// - as an aura (22.01): for a unit of its filter on the battlefield with a model within range of one of its source
//   models on the battlefield (a model is within range of its own aura); the same aura applies to a unit once, however
//   many sources reach it.
// A grant of a core ability or a keyword is written into the models when the game is built (Model::granted), so the
// unit-only queries read it. With army rules off (no attachment) every function here returns at its first check.

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "core/model/unit.hpp"
#include "core/model/weapon.hpp"
#include "core/rules/modifier_pipeline.hpp"
#include "core/rules/weapon_abilities.hpp"
#include "core/state/rule_record.hpp"
#include "core/state/rule_uses.hpp"

namespace wh40k::core {

struct GameState;

// Whether a record is in play (army rules on with an attachment): the off path's one check.
[[nodiscard]] bool records_in_play(const GameState& state) noexcept;

// The records' modifiers of a model's characteristic (M, T, Sv, InSv, Ld, OC), each with its record as source, and
// whether a record has its detrimental modifiers ignored (02.02.02).
struct RecordValueEffects {
    std::vector<Modifier> modifiers;
    IgnoreModifiers ignore;
};
[[nodiscard]] RecordValueEffects record_characteristic_effects(const GameState& state, const Unit& unit,
                                                               const Model& model, ModifiedValue value);

// What the records give one attack, decided when its batch is gathered (04.03; the batch's AttackProfile keeps the
// result, so a save is self-contained): the weapon abilities granted, the modifiers of its BS/WS, S, AP, D and of its
// hit and wound rolls (the attacker's, and those of attacks against the target, 05.04.02), the values whose
// detrimental modifiers are ignored (02.02.02) and its critical thresholds.
// M147 (D-149): and the re-rolls and roll changes of its hit, wound and damage rolls (AttackProfile::roll_rules).
struct RecordAttackEffects {
    std::vector<WeaponAbility> granted;
    std::vector<std::pair<ModifiedValue, Modifier>> modifiers;
    std::vector<ModifiedValue> ignore;
    int critical_hit_on = 6;
    int critical_wound_on = 6;
    std::vector<RuleBlockRef> roll_rules;
    [[nodiscard]] bool empty() const;
    [[nodiscard]] std::vector<Modifier> of(ModifiedValue value) const;
    [[nodiscard]] IgnoreModifiers ignores(ModifiedValue value) const;
    template <typename T>
    [[nodiscard]] bool grants() const {
        for (const WeaponAbility& a : granted) {
            if (std::holds_alternative<T>(a)) return true;
        }
        return false;
    }
};
[[nodiscard]] RecordAttackEffects record_attack_effects(const GameState& state, const Unit& attacker,
                                                        const Model& model, const WeaponProfile& profile,
                                                        const Unit& target);

// The weapon abilities the records grant `profile` (one of `model`'s weapons) now, added to `out`.
void add_record_weapon_abilities(const GameState& state, const Unit& unit, const Model& model,
                                 const WeaponProfile& profile, WeaponAbilities& out);

// 13.08: a record gives the unit the benefit of cover against ranged attacks.
[[nodiscard]] bool record_cover(const GameState& state, const Unit& unit);

// 01.07: the D6 the unit's battle-shock test rolls: 2, or 3 with a record's roll change (Synapse).
[[nodiscard]] int battle_shock_dice(const GameState& state, const Unit& unit);

// ---- M147 (D-149): re-rolls and roll changes ----

// The re-roll and set blocks (RecordReroll, RecordSetRoll) of `roll` that hold now for a roll of `unit`'s made for
// `model` (nullptr: for the unit: a "bearer" effect then holds when one of its models is in the unit; own decision),
// in record, effect and block order. Hit, wound and damage rolls take theirs from the attack (AttackProfile::roll_rules)
// instead: this is for the save, advance, charge and battle-shock rolls.
[[nodiscard]] std::vector<RuleBlockRef> record_roll_rules(const GameState& state, const Unit& unit, const Model* model,
                                                          RecordRoll roll);

// A rule block's effect and block (the refs are the game's own: ArmyRulesState::records).
[[nodiscard]] const RecordEffect& record_effect(const GameState& state, const RuleBlockRef& ref);
[[nodiscard]] const RecordBlock& record_block(const GameState& state, const RuleBlockRef& ref);

// The record's name as the inventory shows it (a datasheet's ability, an enhancement), for events and the client.
[[nodiscard]] std::string record_name(const GameState& state, std::uint32_t record);

// 01.03.01: where a use of record `record`'s limited effect by `side`'s `unit` counts: the unit its attachment is in
// (the attachment holding for `unit`), or none for the army's (a detachment rule).
[[nodiscard]] std::optional<UnitId> record_use_unit(const GameState& state, std::uint32_t record, Side side,
                                                    UnitId unit);

}  // namespace wh40k::core
