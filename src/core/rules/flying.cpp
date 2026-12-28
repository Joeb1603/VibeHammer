#include "core/rules/flying.hpp"

#include <algorithm>

#include "core/geometry/units.hpp"
#include "core/model/attached.hpp"
#include "core/model/keywords.hpp"
#include "core/rules/core_abilities.hpp"

namespace wh40k::core {

namespace {

constexpr float kSkiesReductionInches = 2.0f;  // 21.03

}  // namespace

bool can_fly(const Unit& unit) { return has_keyword(unit, "Fly"); }

bool model_can_fly(const Unit& unit, const Model& model) { return model_has_keyword(unit, model, "Fly"); }

bool has_hover(const Unit& unit) {
    if (unit.attached.empty()) return has_core_ability<unit_ability::Hover>(unit.abilities);
    return std::any_of(unit.models.begin(), unit.models.end(), [&unit](const Model& m) {
        return has_core_ability<unit_ability::Hover>(model_abilities(unit, m));
    });
}

bool skies_move_type(MoveType type) {
    return type == MoveType::Normal || type == MoveType::Advance || type == MoveType::FallBack ||
           type == MoveType::Charge;
}

float skies_reduction_mm(const Unit& unit) { return has_hover(unit) ? 0.0f : inches_to_mm(kSkiesReductionInches); }

float after_taking_to_the_skies_mm(const Unit& unit, float max_mm) {
    return std::max(0.0f, max_mm - skies_reduction_mm(unit));
}

bool flies_through(const MoveInProgress& move, const Unit& unit, const Model& model) {
    return move.take_to_the_skies.value_or(false) && model_can_fly(unit, model);
}

}  // namespace wh40k::core
