#include "core/rules/leadership.hpp"
#include "core/rules/characteristics.hpp"
#include "core/rules/modifier_pipeline.hpp"
#include "core/rules/record_effects.hpp"
#include "core/state/game_state.hpp"

#include <optional>
#include <stdexcept>

namespace wh40k::core {

namespace {

// M158 (D-164): the net of the records' modifiers of a Battle-shock test for `unit` (D-011's caps: 02.02.01).
int battle_shock_test_modifier(const GameState& state, const Unit& unit) {
    std::vector<Modifier> mods = record_test_modifiers(state, unit, true);
    // M159 (D-165, T8): the 08.03 test a battle_shock_step block has the unit take ("subtracting 1 from the result"; own
    // decision: its 08.03 test whatever made it due). Only 08.03's tests are made through these forms.
    if (const BattleShockStepRule step = battle_shock_step_rule(state, unit); step.holds && step.add != 0) {
        Modifier m;
        m.op = step.add > 0 ? ModifierOp::Add : ModifierOp::Subtract;
        m.amount = DiceExpr::fixed(step.add > 0 ? step.add : -step.add);
        m.source.record = step.record;
        mods.push_back(m);
    }
    if (mods.empty()) return 0;
    return roll_modifiers(ModifiedValue::BattleShockRoll, mods).applied_net(ModifiedValue::BattleShockRoll);
}

}  // namespace

std::optional<int> leadership_target(const Unit& unit) {
    // 01.06: "equal to or greater than one or more of the Ld characteristics" == >= the lowest one.
    std::optional<int> best;
    for (const Model& m : unit.models) {
        const std::optional<int> ld = leadership_characteristic(unit, m);
        if (ld && (!best || *ld < *best)) best = ld;
    }
    return best;
}

std::optional<int> leadership_target(const GameState& state, const Unit& unit) {
    if (!records_in_play(state)) return leadership_target(unit);
    std::optional<int> best;
    for (const Model& m : unit.models) {
        const std::optional<int> ld = leadership_characteristic(state, unit, m);
        if (ld && (!best || *ld < *best)) best = ld;
    }
    return best;
}

LeadershipRoll make_leadership_roll(DiceSource& dice, const Unit& unit) {
    const std::optional<int> best = leadership_target(unit);
    if (!best) {
        throw std::logic_error("01.06: unit '" + unit.name + "' has no model with an Ld characteristic");
    }
    LeadershipRoll r;
    r.roll = roll_2d6(dice);
    r.target = *best;
    r.success = r.roll.total() >= r.target;
    return r;
}

BattleShockRoll make_battle_shock_roll(DiceSource& dice, const Unit& unit) {
    BattleShockRoll r;
    r.leadership = make_leadership_roll(dice, unit);  // 01.07
    r.becomes_battle_shocked = !r.leadership.success;
    return r;
}

BattleShockRoll make_battle_shock_roll(DiceSource& dice, const GameState& state, const Unit& unit) {
    if (!records_in_play(state)) return make_battle_shock_roll(dice, unit);
    const std::optional<int> best = leadership_target(state, unit);
    if (!best) throw std::logic_error("01.06: unit '" + unit.name + "' has no model with an Ld characteristic");
    BattleShockRoll r;
    r.leadership.roll = roll_2d6(dice);
    if (battle_shock_dice(state, unit) == 3) r.leadership.third_die = dice.roll_d6();  // Synapse: 3D6 (D-148)
    r.leadership.modifier = battle_shock_test_modifier(state, unit);  // M158 (D-164)
    r.leadership.target = *best;
    r.leadership.success = r.leadership.total() >= r.leadership.target;  // 01.07
    r.becomes_battle_shocked = !r.leadership.success;
    return r;
}

BattleShockRoll battle_shock_roll_from_faces(const GameState& state, const Unit& unit, const std::vector<int>& faces) {
    const std::optional<int> best = leadership_target(state, unit);
    if (!best) throw std::logic_error("01.06: unit '" + unit.name + "' has no model with an Ld characteristic");
    if (faces.size() < 2) throw std::logic_error("01.06: a battle-shock roll has 2D6 or 3D6");
    BattleShockRoll r;
    r.leadership.roll = TwoD6{{faces[0], faces[1]}};
    if (faces.size() > 2) r.leadership.third_die = faces[2];
    r.leadership.modifier = battle_shock_test_modifier(state, unit);  // M158 (D-164)
    r.leadership.target = *best;
    r.leadership.success = r.leadership.total() >= r.leadership.target;  // 01.07
    r.becomes_battle_shocked = !r.leadership.success;
    return r;
}

void apply_battle_shock_roll(Unit& unit, const BattleShockRoll& roll) {
    if (roll.becomes_battle_shocked) {
        unit.battle_shocked = true;  // 01.07: that unit, and each model in it, is battle-shocked
    }
}

std::optional<int> objective_control(const Unit& unit, const Model& model) {
    return objective_control_characteristic(unit, model);  // 01.07: '-' while battle-shocked (D-147's pipeline)
}

std::optional<int> objective_control(const GameState& state, const Unit& unit, const Model& model) {
    return objective_control_characteristic(state, unit, model);  // M146 (D-148): with the records in play
}

}  // namespace wh40k::core
