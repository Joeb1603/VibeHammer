#include "core/rules/leadership.hpp"
#include "core/rules/characteristics.hpp"

#include <optional>
#include <stdexcept>

namespace wh40k::core {

std::optional<int> leadership_target(const Unit& unit) {
    // 01.06: "equal to or greater than one or more of the Ld characteristics" == >= the lowest one.
    std::optional<int> best;
    for (const Model& m : unit.models) {
        const std::optional<int> ld = leadership_characteristic(unit, m);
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

void apply_battle_shock_roll(Unit& unit, const BattleShockRoll& roll) {
    if (roll.becomes_battle_shocked) {
        unit.battle_shocked = true;  // 01.07: that unit, and each model in it, is battle-shocked
    }
}

std::optional<int> objective_control(const Unit& unit, const Model& model) {
    return objective_control_characteristic(unit, model);  // 01.07: '-' while battle-shocked (D-147's pipeline)
}

}  // namespace wh40k::core
