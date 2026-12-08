#include "core/rules/characteristics.hpp"

#include <vector>

namespace wh40k::core {

namespace {

Modified whole(ModifiedValue v, const std::optional<int>& base) {
    if (!base) return unmodifiable(v);  // 02.02.01: a '-' characteristic is never modified
    return apply_modifiers(v, *base, {});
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

bool is_wounded(const Unit& unit, const Model& model) {
    return model.wounds_remaining < wounds_characteristic(unit, model);
}

}  // namespace wh40k::core
