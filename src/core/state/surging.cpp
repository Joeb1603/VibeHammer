#include "core/state/surging.hpp"

#include <stdexcept>

namespace wh40k::core {

std::string_view surge_condition_name(SurgeCondition c) {
    switch (c) {
        case SurgeCondition::ModelDestroyed: return "model_destroyed";
        case SurgeCondition::LostWound: return "lost_wound";
        case SurgeCondition::Hit: return "hit";
    }
    throw std::logic_error("invalid SurgeCondition");
}

std::optional<SurgeCondition> surge_condition_from_name(std::string_view name) {
    for (const SurgeCondition c : {SurgeCondition::ModelDestroyed, SurgeCondition::LostWound, SurgeCondition::Hit}) {
        if (surge_condition_name(c) == name) return c;
    }
    return std::nullopt;
}

std::string surge_rule_text(const SurgeRule& rule) {
    std::string condition;
    switch (rule.condition) {
        case SurgeCondition::ModelDestroyed: condition = "a model in this unit was destroyed"; break;
        case SurgeCondition::LostWound: condition = "this unit lost a wound"; break;
        case SurgeCondition::Hit: condition = "this unit was hit"; break;
    }
    return "In your opponent's Shooting phase, when an enemy unit has shot, if " + condition +
           " as a result of those attacks, this unit can make a surge move of up to " + to_string(rule.distance) + "\"";
}

}  // namespace wh40k::core
