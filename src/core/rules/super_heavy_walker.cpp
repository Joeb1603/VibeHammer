#include "core/rules/super_heavy_walker.hpp"

#include <algorithm>

#include "core/geometry/distance.hpp"
#include "core/geometry/units.hpp"
#include "core/model/attached.hpp"
#include "core/model/keywords.hpp"
#include "core/rules/core_abilities.hpp"

namespace wh40k::core {

bool has_super_heavy_walker(const Unit& unit) {
    if (unit.attached.empty()) return has_core_ability<unit_ability::SuperHeavyWalker>(unit.abilities);
    return std::any_of(unit.models.begin(), unit.models.end(), [&unit](const Model& m) {
        return has_core_ability<unit_ability::SuperHeavyWalker>(model_abilities(unit, m));
    });
}

bool super_heavy_move_type(MoveType type) {
    return type == MoveType::Normal || type == MoveType::Advance || type == MoveType::FallBack;
}

bool walks_super_heavy(const MoveInProgress& move, const Unit& unit) {
    return super_heavy_move_type(move.type) && has_super_heavy_walker(unit);
}

bool walks_through_model(const Unit& other, const Model& model) { return !model_has_keyword(other, model, "Titanic"); }

bool walks_through_feature(const MoveInProgress& move, const TerrainFeature& feature) {
    if (move.mobile.value_or(false) && feature.category == TerrainCategory::Dense) return true;  // 13.06: MOBILE
    return feature.height_mm.has_value() && within(*feature.height_mm, inches_to_mm(kSuperHeavyTerrainInches));
}

bool is_frame_model(const Unit& unit, const Model& model) {
    return model.base.hull || model_has_keyword(unit, model, "Frame");
}

}  // namespace wh40k::core
