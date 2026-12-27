#include "core/rules/characteristics.hpp"

#include <algorithm>
#include <iterator>
#include <vector>

#include "core/rules/record_effects.hpp"

namespace wh40k::core {

namespace {

Modified whole(ModifiedValue v, const std::optional<int>& base) {
    if (!base) return unmodifiable(v);  // 02.02.01: a '-' characteristic is never modified
    return apply_modifiers(v, *base, {});
}

// M146 (D-148): with the records' modifiers and 02.02.02.
Modified with_records(const GameState& state, const Unit& unit, const Model& model, ModifiedValue v,
                      const std::optional<int>& base, const std::optional<SaveAgainst>& attack = std::nullopt) {
    if (!base && v != ModifiedValue::InvulnSave) return unmodifiable(v);
    const RecordValueEffects fx = attack ? record_characteristic_effects(state, unit, model, v, *attack)
                                         : record_characteristic_effects(state, unit, model, v);
    const bool set = std::any_of(fx.modifiers.begin(), fx.modifiers.end(),
                                 [](const Modifier& m) { return m.op == ModifierOp::Set; });
    if (v == ModifiedValue::InvulnSave && set) {
        // M161 (D-167, G3): a model without an invulnerable save gains one only by a rule that sets it ("has a 4+
        // invulnerable save"); the other modifiers then apply to the set value (02.02.01: set first).
        // M166 (D-172, own decision): a rule that gives a model "a 6+ invulnerable save" (Warp Field) never worsens a
        // better one it has, native or given by another rule: each set is weighed on its own with the other
        // modifiers, the native save last, and the model uses the best (05.03 Saving Throw: its best save; a tie keeps
        // the earlier).
        std::vector<Modifier> rest;
        std::copy_if(fx.modifiers.begin(), fx.modifiers.end(), std::back_inserter(rest),
                     [](const Modifier& m) { return m.op != ModifierOp::Set; });
        std::optional<Modified> best;
        for (const Modifier& m : fx.modifiers) {
            if (m.op != ModifierOp::Set) continue;
            std::vector<Modifier> one{m};
            one.insert(one.end(), rest.begin(), rest.end());
            Modified c = apply_modifiers(v, base.value_or(7), one, fx.ignore);
            if (!best || c.value < best->value) best = std::move(c);
        }
        if (base) {
            Modified native = apply_modifiers(v, *base, rest, fx.ignore);
            if (native.value < best->value) best = std::move(native);
        }
        return *best;
    }
    if (!base) return unmodifiable(v);
    return apply_modifiers(v, *base, fx.modifiers, fx.ignore);
}

}  // namespace

ModifiedDistance model_move(const Unit&, const Model& model) {
    return apply_distance_modifiers(ModifiedValue::Move, model.characteristics.move_mm.value_or(0.0f), {});
}

Modified model_toughness(const Unit&, const Model& model) {
    return whole(ModifiedValue::Toughness, model.characteristics.toughness);
}

Modified model_save(const Unit&, const Model& model) {
    return whole(ModifiedValue::Save, model.characteristics.save);
}

Modified model_invuln_save(const Unit&, const Model& model) {
    return whole(ModifiedValue::InvulnSave, model.characteristics.invuln_save);
}

Modified model_wounds(const Unit&, const Model& model) {
    return whole(ModifiedValue::Wounds, model.characteristics.wounds);
}

Modified model_leadership(const Unit&, const Model& model) {
    return whole(ModifiedValue::Leadership, model.characteristics.leadership);
}

Modified model_objective_control(const Unit& unit, const Model& model) {
    // 01.07 / 14.02: while a unit is battle-shocked, the OC of each of its models is '-'.
    if (unit.battle_shocked) {
        Modified m = unmodifiable(ModifiedValue::ObjectiveControl);
        m.base = model.characteristics.objective_control.value_or(0);
        Modifier shocked;
        shocked.op = ModifierOp::Set;
        shocked.source.core = CoreSource::BattleShocked;
        m.applied.push_back(shocked);
        return m;
    }
    return whole(ModifiedValue::ObjectiveControl, model.characteristics.objective_control);
}

std::optional<float> move_mm(const Unit& unit, const Model& model) {
    if (!model.characteristics.move_mm) return std::nullopt;
    return model_move(unit, model).value_mm;
}

int toughness(const Unit& unit, const Model& model) { return model_toughness(unit, model).value; }

std::optional<int> save_characteristic(const Unit& unit, const Model& model) {
    return model_save(unit, model).number();
}

std::optional<int> invuln_save_characteristic(const Unit& unit, const Model& model) {
    return model_invuln_save(unit, model).number();
}

int wounds_characteristic(const Unit& unit, const Model& model) { return model_wounds(unit, model).value; }

std::optional<int> leadership_characteristic(const Unit& unit, const Model& model) {
    return model_leadership(unit, model).number();
}

std::optional<int> objective_control_characteristic(const Unit& unit, const Model& model) {
    return model_objective_control(unit, model).number();
}

// ---- M146 (D-148): with the records in play ----

ModifiedDistance model_move(const GameState& state, const Unit& unit, const Model& model) {
    if (!records_in_play(state)) return model_move(unit, model);
    const RecordValueEffects fx = record_characteristic_effects(state, unit, model, ModifiedValue::Move);
    return apply_distance_modifiers(ModifiedValue::Move, model.characteristics.move_mm.value_or(0.0f), fx.modifiers,
                                    fx.ignore);
}

Modified model_toughness(const GameState& state, const Unit& unit, const Model& model) {
    if (!records_in_play(state)) return model_toughness(unit, model);
    return with_records(state, unit, model, ModifiedValue::Toughness, model.characteristics.toughness);
}

Modified model_save(const GameState& state, const Unit& unit, const Model& model) {
    if (!records_in_play(state)) return model_save(unit, model);
    return with_records(state, unit, model, ModifiedValue::Save, model.characteristics.save);
}

Modified model_invuln_save(const GameState& state, const Unit& unit, const Model& model) {
    if (!records_in_play(state)) return model_invuln_save(unit, model);
    return with_records(state, unit, model, ModifiedValue::InvulnSave, model.characteristics.invuln_save);
}

Modified model_leadership(const GameState& state, const Unit& unit, const Model& model) {
    if (!records_in_play(state)) return model_leadership(unit, model);
    return with_records(state, unit, model, ModifiedValue::Leadership, model.characteristics.leadership);
}

Modified model_objective_control(const GameState& state, const Unit& unit, const Model& model) {
    // M203 (D-233, MD1): a record's OC modifier "instead of" 01.07's '-' (Death Mask of Ollanius): the records' OC, the
    // battle-shock replaced (the pipeline's `instead_of`, D-147).
    if (records_in_play(state) && unit.battle_shocked) {
        const RecordValueEffects fx = record_characteristic_effects(state, unit, model, ModifiedValue::ObjectiveControl);
        if (std::any_of(fx.modifiers.begin(), fx.modifiers.end(),
                        [](const Modifier& m) { return m.instead_of == CoreSource::BattleShocked; })) {
            return with_records(state, unit, model, ModifiedValue::ObjectiveControl, model.characteristics.objective_control);
        }
    }
    // 01.07: a battle-shocked unit's OC is '-' (set, final: no record changes it).
    if (!records_in_play(state) || unit.battle_shocked) return model_objective_control(unit, model);
    return with_records(state, unit, model, ModifiedValue::ObjectiveControl, model.characteristics.objective_control);
}

std::optional<float> move_mm(const GameState& state, const Unit& unit, const Model& model) {
    if (!model.characteristics.move_mm) return std::nullopt;
    return model_move(state, unit, model).value_mm;
}

int toughness(const GameState& state, const Unit& unit, const Model& model) {
    return model_toughness(state, unit, model).value;
}

std::optional<int> save_characteristic(const GameState& state, const Unit& unit, const Model& model) {
    return model_save(state, unit, model).number();
}

std::optional<int> invuln_save_characteristic(const GameState& state, const Unit& unit, const Model& model) {
    return model_invuln_save(state, unit, model).number();
}

Modified model_save(const GameState& state, const Unit& unit, const Model& model, WeaponKind attack) {
    if (!records_in_play(state)) return model_save(unit, model);
    return model_save(state, unit, model, SaveAgainst{attack, false, {}, {}});
}

Modified model_save(const GameState& state, const Unit& unit, const Model& model, const SaveAgainst& attack) {
    return with_records(state, unit, model, ModifiedValue::Save, model.characteristics.save, attack);
}

Modified model_invuln_save(const GameState& state, const Unit& unit, const Model& model, WeaponKind attack) {
    if (!records_in_play(state)) return model_invuln_save(unit, model);
    return model_invuln_save(state, unit, model, SaveAgainst{attack, false, {}, {}});
}

Modified model_invuln_save(const GameState& state, const Unit& unit, const Model& model, const SaveAgainst& attack) {
    return with_records(state, unit, model, ModifiedValue::InvulnSave, model.characteristics.invuln_save, attack);
}

std::optional<int> leadership_characteristic(const GameState& state, const Unit& unit, const Model& model) {
    return model_leadership(state, unit, model).number();
}

std::optional<int> objective_control_characteristic(const GameState& state, const Unit& unit, const Model& model) {
    return model_objective_control(state, unit, model).number();
}

bool is_wounded(const Unit& unit, const Model& model) {
    return model.wounds_remaining < wounds_characteristic(unit, model);
}

}  // namespace wh40k::core
