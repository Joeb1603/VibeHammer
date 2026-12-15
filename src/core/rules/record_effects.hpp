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
#include <string_view>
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
// M149 (D-151): `unit` is within the aura of side `side`'s army rule named `rule` (its record's name: "Synapse"; the
// unit is then "within Synapse Range of your army").
[[nodiscard]] bool in_rule_aura(const GameState& state, Side side, std::string_view rule, const Unit& unit);
// M148 (D-150): `unit` matches the filter `f` read for side `side` (friendly or enemy to it, its selections by name,
// keywords).
[[nodiscard]] bool record_unit_matches(const GameState& state, const RecordUnitFilter& f, Side side, const Unit& unit);
// M159 (D-165): with the filter's "own" selection read as `owner`'s (the selection its rule made); without an owner an
// "own" filter holds for no unit (the form above too).
[[nodiscard]] bool record_unit_matches(const GameState& state, const RecordUnitFilter& f, Side side, const Unit& unit,
                                       std::optional<UnitId> owner);
// M150 (D-152): why `unit` can't make a rule's Normal move now (outside its Movement phase: Skulking Horrors,
// Millennia of Experience, Overrun's), or nullopt: on the battlefield, every model with a Move (02.02), not AIRCRAFT
// (23.02), unengaged (09.05; engaged solely with AIRCRAFT units does not count, 23.02) and no Normal move made this
// phase (app 09.05.01).
[[nodiscard]] std::optional<std::string> rule_move_problem(const GameState& state, const Unit& unit);
// M150 (D-152): `unit` is in side `side`'s selection named `name` (its focus of hatred).
[[nodiscard]] bool in_named_selection(const GameState& state, Side side, const std::string& name, UnitId unit);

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
    bool precision_on_critical_hit = false;          // M151 (D-153): Hive Predators
    std::optional<RuleBlockRef> devastating_count;  // M151 (D-153): Black Crusade's [DEVASTATING WOUNDS], counted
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

// M158 (D-164): `m` of `unit` is of a model filter of keywords, types and "bodyguard" (an effect's "models").
[[nodiscard]] bool record_model_matches(const RecordUnitFilter& f, const Unit& unit, const Model& m);

// M158 (D-164): the records' modifiers of a Battle-shock test (`battle_shock`) or a Leadership test taken for `unit`:
// modify blocks of "battle_shock_test" (Battle-shock tests) and "tests" (both, 01.06.01 / 01.07.02) that hold for it,
// an enemy aura's too (W2), each with its source. Empty without records in play.
[[nodiscard]] std::vector<Modifier> record_test_modifiers(const GameState& state, const Unit& unit, bool battle_shock);

// M148 (D-150): option `option` (0-based) of a triggered effect's choice in words, from the record as written: its
// grants as "[LETHAL HITS]", its other blocks as their JSON ("Option 2" if the record has none).
[[nodiscard]] std::string rule_option_label(const GameState& state, std::uint32_t record, std::uint32_t effect,
                                            std::uint32_t option);

// M148 (D-150): the A of `profile` (one of `model`'s weapons) with the records' modifiers of it (app 02.02.01; Chance
// for Glory's +1), read where the A is (04.02 and the attack dice); nullopt when none applies (or no record is in play).
[[nodiscard]] std::optional<DiceExpr> record_weapon_attacks(const GameState& state, const Unit& unit, const Model& model,
                                                            const WeaponProfile& profile);

// The weapon abilities the records grant `profile` (one of `model`'s weapons) now, added to `out`.
void add_record_weapon_abilities(const GameState& state, const Unit& unit, const Model& model,
                                 const WeaponProfile& profile, WeaponAbilities& out);

// 13.08: a record gives the unit the benefit of cover against ranged attacks.
[[nodiscard]] bool record_cover(const GameState& state, const Unit& unit);

// 01.07: the D6 the unit's battle-shock test rolls: 2, or 3 with a record's roll change (Synapse).
[[nodiscard]] int battle_shock_dice(const GameState& state, const Unit& unit);
// M159 (D-165, T8): 08.03 "in the Battle-shock step of your opponent's Command phase, if an enemy unit that is below
// its Starting Strength is within ... that enemy unit must take a Battle-shock test": the battle_shock_step blocks that
// hold for `unit` (an aura of the other side's reaching it): whether one does, their net modifier of that test, and
// whether the unit then takes no other Battle-shock test that phase.
struct BattleShockStepRule {
    bool holds = false;
    int add = 0;
    bool no_other_tests = false;
    std::optional<std::uint32_t> record;  // the first record with one (a modifier's source)
};
[[nodiscard]] BattleShockStepRule battle_shock_step_rule(const GameState& state, const Unit& unit);
// M153 (D-155): the records whose roll change makes the unit's battle-shock test 3D6 now (Synapse), each once, in record
// order; empty with none (battle_shock_dice is then 2).
[[nodiscard]] std::vector<std::uint32_t> battle_shock_dice_records(const GameState& state, const Unit& unit);

// ---- M153 (D-155): read-only views for the client ----

// An aura in play (22.01): a record's passive aura effect of side `side`, the source models on the battlefield it is
// measured from with each one's range (its own "range_in", or another record's change of it: Synaptic Linchpin), and the
// units it applies to now (aura_holds), in unit order.
struct AuraSourceModel {
    ModelId model;
    float range_mm = 0.0f;
    friend bool operator==(const AuraSourceModel&, const AuraSourceModel&) = default;
};
struct AuraInPlay {
    std::uint32_t record = 0;
    std::uint32_t effect = 0;
    Side side = Side::A;
    std::vector<AuraSourceModel> sources;
    std::vector<UnitId> affected;
    friend bool operator==(const AuraInPlay&, const AuraInPlay&) = default;
};
// Every aura in play, by record, effect and side; empty with army rules off.
[[nodiscard]] std::vector<AuraInPlay> auras_in_play(const GameState& state);

// An effect of a record that holds for a unit (or one of its models) now: its passive effects and the triggered
// effects' persisting entries (with the option chosen), as the readers see them (for_each_effect).
struct RecordInEffect {
    std::uint32_t record = 0;
    std::uint32_t effect = 0;
    std::optional<std::uint32_t> option;
    friend bool operator==(const RecordInEffect&, const RecordInEffect&) = default;
};
// Those of `unit` (`model`: of that model; nullptr: of the unit as a whole), each once, in for_each_effect's order;
// empty with army rules off.
[[nodiscard]] std::vector<RecordInEffect> records_in_effect(const GameState& state, const Unit& unit, const Model* model);

// ---- M150 (D-152) ----

// A record makes `unit` eligible to shoot (`charge`: to declare a charge) in a turn in which it made a `move` move
// (Advance or FallBack: Eager for Vengeance's "eligible to shoot and declare a charge in a turn in which it Fell Back").
// Read by 10.02 (unit_shoot_problem, shooting_type_problem) and 11.02 (declare_charge_problem); false with no record.
[[nodiscard]] bool record_eligible_after(const GameState& state, const Unit& unit, bool charge, MoveType move);
// The net of the records' modifiers of `unit`'s charge roll for the charge targets `targets` (Eager for Vengeance: +1
// when its focus of hatred is one of them, 11.04); 0 with no record.
[[nodiscard]] int record_charge_bonus(const GameState& state, const Unit& unit, const std::vector<UnitId>& targets);
// M153 (D-155): the same modifiers, each with its record as source (record_charge_bonus is their net), for the client's
// charge card.
[[nodiscard]] std::vector<Modifier> record_charge_modifiers(const GameState& state, const Unit& unit,
                                                            const std::vector<UnitId>& targets);
// The consolidation block in force for `unit` (Overrun's, "until the end of the phase"), or nullopt.
[[nodiscard]] std::optional<RecordConsolidation> record_consolidation(const GameState& state, const Unit& unit);

// ---- M147 (D-149): re-rolls and roll changes ----

// The re-roll and set blocks (RecordReroll, RecordSetRoll) of `roll` that hold now for a roll of `unit`'s made for
// `model` (nullptr: for the unit: a "bearer" effect then holds when one of its models is in the unit; own decision),
// in record, effect and block order. Hit, wound and damage rolls take theirs from the attack (AttackProfile::roll_rules)
// instead: this is for the save, advance, charge and battle-shock rolls.
[[nodiscard]] std::vector<RuleBlockRef> record_roll_rules(const GameState& state, const Unit& unit, const Model* model,
                                                          RecordRoll roll);

// M148 (D-150): whether a re-roll or set block is the roller's decision: its effect's (D-149), or, in a triggered effect
// (whose "decision" is the use of the rule), the block's own ("reroll": {..., "decision": "optional"}).
[[nodiscard]] bool roll_rule_optional(const GameState& state, const RuleBlockRef& ref);

// A rule block's effect and block (the refs are the game's own: ArmyRulesState::records).
[[nodiscard]] const RecordEffect& record_effect(const GameState& state, const RuleBlockRef& ref);
[[nodiscard]] const RecordBlock& record_block(const GameState& state, const RuleBlockRef& ref);

// The record's name as the inventory shows it (a datasheet's ability, an enhancement), for events and the client.
[[nodiscard]] std::string record_name(const GameState& state, std::uint32_t record);

// 01.03.01: where a use of record `record`'s limited effect by `side`'s `unit` counts: the unit its attachment is in
// (the attachment holding for `unit`), or none for the army's (a detachment rule).
[[nodiscard]] std::optional<UnitId> record_use_unit(const GameState& state, std::uint32_t record, Side side,
                                                    UnitId unit);

// M151 (D-153): app 05.04.05: a fight-on-death block in force for `unit` (Death Frenzy's): its D6's success and its
// record. None without the records in play.
// M159 (D-165, T13): `on` 0: no roll (the model is not removed); else the D6's success with the block's modifiers for
// `unit`'s keywords folded in (a +1 to the roll is a success one lower; at least 1). A "melee" block holds only for a
// model destroyed by a melee attack (`by_melee`). The block kept: one with no roll first, then the lowest success.
// M159 (D-165): `model` is the dying model, read by a bearer's ("this_model") or a leader's block and an effect's
// "models" (none: any model of the unit, as before).
struct RecordFightOnDeathInForce {
    int on = 4;
    std::uint32_t record = 0;
};
[[nodiscard]] std::optional<RecordFightOnDeathInForce> record_fight_on_death(const GameState& state, const Unit& unit,
                                                                             bool by_melee = true,
                                                                             const Model* model = nullptr);

}  // namespace wh40k::core
