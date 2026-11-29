#include "core/model/attached.hpp"

#include <algorithm>
#include <set>
#include <string>

#include "core/data/load_error.hpp"

namespace wh40k::core {

namespace {

bool part_has(const AttachedUnit& part, ModelId model) {
    return std::find(part.models.begin(), part.models.end(), model) != part.models.end();
}

}  // namespace

const AttachedUnit* attached_part_of(const Unit& unit, ModelId model) {
    for (const AttachedUnit& part : unit.attached) {
        if (part_has(part, model)) return &part;
    }
    return nullptr;
}

bool is_bodyguard_model(const Unit& unit, ModelId model) { return attached_part_of(unit, model) == nullptr; }

const std::vector<AbilityText>& model_abilities(const Unit& unit, const Model& model) {
    const AttachedUnit* part = attached_part_of(unit, model.id);
    return part != nullptr ? part->abilities : unit.abilities;
}

const AttachedUnit* attached_part(const Unit& unit, AttachedRole role) {
    for (const AttachedUnit& part : unit.attached) {
        if (part.role == role) return &part;
    }
    return nullptr;
}

int bodyguard_points(const Unit& unit) {
    int points = unit.points;
    for (const AttachedUnit& part : unit.attached) points -= part.points;
    return points;
}

int bodyguard_starting_wounds(const Unit& unit) {
    int wounds = unit.starting_wounds;
    for (const AttachedUnit& part : unit.attached) wounds -= part.starting_wounds;
    return wounds;
}

int models_left(const Unit& unit, const AttachedUnit& part) {
    return static_cast<int>(
        std::count_if(unit.models.begin(), unit.models.end(), [&part](const Model& m) { return part_has(part, m.id); }));
}

int bodyguard_models_left(const Unit& unit) {
    return static_cast<int>(std::count_if(unit.models.begin(), unit.models.end(),
                                          [&unit](const Model& m) { return is_bodyguard_model(unit, m.id); }));
}

std::string attached_unit_name(const Unit& unit) {
    std::string out = unit.name;
    for (const AttachedUnit& part : unit.attached) out += " + " + part.name;
    return out;
}

const char* role_name(AttachedRole role) { return role == AttachedRole::Leader ? "leader" : "support"; }

void check_attached_parts(const Unit& unit) {
    const std::string who = "unit " + std::to_string(unit.id.v) + " '" + unit.name + "'";
    int leaders = 0;
    int supports = 0;
    std::set<std::uint32_t> seen;
    for (const AttachedUnit& part : unit.attached) {
        (part.role == AttachedRole::Leader ? leaders : supports) += 1;
        if (part.models.empty()) throw DataError("state JSON: D-109: " + who + "'s attached " + part.name + " has no models");
        for (const ModelId id : part.models) {
            if (!seen.insert(id.v).second) {
                throw DataError("state JSON: D-109: " + who + "'s model " + std::to_string(id.v) +
                                " is in two attached parts");
            }
        }
    }
    if (leaders > 1 || supports > 1) {
        throw DataError("state JSON: 24.22 / 24.34 (D-109): " + who +
                        " has more than one leader or support unit attached");
    }
}

}  // namespace wh40k::core
