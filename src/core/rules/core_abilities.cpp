#include "core/rules/core_abilities.hpp"

#include <algorithm>

namespace wh40k::core {

namespace {

// The lowest or highest of `values`; nullopt when empty.
std::optional<int> lowest(const std::vector<int>& values) {
    if (values.empty()) return std::nullopt;
    return *std::min_element(values.begin(), values.end());
}
std::optional<int> highest(const std::vector<int>& values) {
    if (values.empty()) return std::nullopt;
    return *std::max_element(values.begin(), values.end());
}

template <typename T, typename F>
std::vector<int> numbers(const std::vector<AbilityText>& abilities, F number) {
    std::vector<int> out;
    for (const T& t : core_ability_instances<T>(abilities)) out.push_back(number(t));
    return out;
}

}  // namespace

std::vector<unit_ability::Unknown> unreadable_core_abilities(const std::vector<AbilityText>& abilities) {
    return core_ability_instances<unit_ability::Unknown>(abilities);
}

std::optional<int> feel_no_pain(const std::vector<AbilityText>& abilities) {
    return lowest(numbers<unit_ability::FeelNoPain>(abilities, [](const auto& a) { return a.x; }));
}

std::optional<int> firing_deck(const std::vector<AbilityText>& abilities) {
    return highest(numbers<unit_ability::FiringDeck>(abilities, [](const auto& a) { return a.x; }));
}

std::optional<int> lone_operative_inches(const std::vector<AbilityText>& abilities) {
    return highest(numbers<unit_ability::LoneOperative>(abilities, [](const auto& a) { return a.distance_in(); }));
}

std::optional<int> damaged(const std::vector<AbilityText>& abilities) {
    return lowest(numbers<unit_ability::Damaged>(abilities, [](const auto& a) { return a.x; }));
}

std::optional<int> scouts_inches(const std::vector<AbilityText>& abilities) {
    return highest(numbers<unit_ability::Scouts>(abilities, [](const auto& a) { return a.x_in; }));
}

std::optional<int> scouts_inches(std::span<const std::vector<AbilityText>> per_model) {
    std::optional<int> unit;
    for (const std::vector<AbilityText>& model : per_model) {
        const std::optional<int> own = scouts_inches(model);
        if (!own) return std::nullopt;  // 24.31: every model must have Scouts
        unit = unit ? std::min(*unit, *own) : *own;
    }
    return unit;
}

std::vector<DiceExpr> deadly_demise(const std::vector<AbilityText>& abilities) {
    std::vector<DiceExpr> out;
    for (const auto& a : core_ability_instances<unit_ability::DeadlyDemise>(abilities)) out.push_back(a.x);
    return out;
}

}  // namespace wh40k::core
