#include "core/rules/aircraft.hpp"

#include <algorithm>

#include "core/model/keywords.hpp"
#include "core/rules/flying.hpp"
#include "core/state/queries.hpp"

namespace wh40k::core {

namespace {

std::string unit_label(UnitId id) { return "unit " + std::to_string(id.v); }
std::string model_label(ModelId id) { return "model " + std::to_string(id.v); }

}  // namespace

bool is_aircraft(const Unit& unit) { return has_keyword(unit, "Aircraft"); }

bool model_is_aircraft(const Unit& unit, const Model& model) { return model_has_keyword(unit, model, "Aircraft"); }

bool ignores_as_aircraft(const Unit& mover, const Unit& enemy) { return is_aircraft(enemy) && !can_fly(mover); }

bool engaged_solely_with_aircraft(const GameState& state, const Unit& unit) {
    const std::vector<UnitId> engaged = engaged_enemy_units(state, unit);
    if (engaged.empty()) return false;
    return std::all_of(engaged.begin(), engaged.end(), [&state](UnitId id) {
        const Unit* e = state.find_unit(id);
        return e != nullptr && is_aircraft(*e);
    });
}

std::optional<std::string> aircraft_move_problem(const Unit& unit, std::string_view move) {
    if (!is_aircraft(unit)) return std::nullopt;
    return "23.02: " + unit_label(unit.id) + " is an AIRCRAFT unit: it is only eligible to make an ingress move, not a " +
           std::string(move) + " move";
}

std::optional<std::string> aircraft_melee_problem(const Unit& attacker, const Model& model, const Unit& target) {
    if (is_aircraft(attacker) && !can_fly(target)) {
        return "23.04: " + unit_label(attacker.id) + " is an AIRCRAFT unit, which can only make melee attacks that "
               "target FLYING units (" + unit_label(target.id) + " can't FLY)";
    }
    if (is_aircraft(target) && !model_can_fly(attacker, model)) {
        return "23.04: only FLYING models can make melee attacks that target AIRCRAFT units (" + model_label(model.id) +
               " can't FLY; " + unit_label(target.id) + " is an AIRCRAFT unit)";
    }
    return std::nullopt;
}

bool may_select_as_charge_target(const Unit& unit, const Unit& target) { return !is_aircraft(target) || can_fly(unit); }

}  // namespace wh40k::core
