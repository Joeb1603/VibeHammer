#pragma once

// Unit core abilities as data (M103, D-105): which a unit has (24.01, the app's 24.01.01) and which instance applies
// when it has several (24.02 Duplicated Abilities). Read-only queries over a unit's or a datasheet's abilities, for
// display now and for the rules of later milestones (Feel No Pain and Deadly Demise from M104). Abilities are listed
// per unit, so every model of the unit has each of them ("if every model in a unit has this ability", 24.09, 24.13,
// 24.20, 24.31, 24.33); the per-model form of 24.02's Scouts rule takes one list per model.

#include <optional>
#include <span>
#include <variant>
#include <vector>

#include "core/model/unit.hpp"

namespace wh40k::core {

// 24.01.01 (app): whether the abilities include the core ability T, "any numbers following the ability are irrelevant".
// An unreadable instance (unit_ability::Unknown) naming T does not count: it is not known to be T.
template <typename T>
[[nodiscard]] bool has_core_ability(const std::vector<AbilityText>& abilities) {
    for (const AbilityText& a : abilities) {
        if (a.ability && std::holds_alternative<T>(*a.ability)) return true;
    }
    return false;
}

// Every instance of T, in datasheet order (24.02: "multiple instances of the same core ability ... are not
// cumulative"; the queries below select the one that applies).
template <typename T>
[[nodiscard]] std::vector<T> core_ability_instances(const std::vector<AbilityText>& abilities) {
    std::vector<T> out;
    for (const AbilityText& a : abilities) {
        if (a.ability) {
            if (const T* t = std::get_if<T>(&*a.ability)) out.push_back(*t);
        }
    }
    return out;
}

// The core abilities whose names the engine can't read ("Deadly Demise" without its X, "Feel No Pain 5+*"), so that a
// rule which needs one refuses rather than ignores it.
[[nodiscard]] std::vector<unit_ability::Unknown> unreadable_core_abilities(const std::vector<AbilityText>& abilities);

// 24.02: "the controlling player must select which instance will apply". Where one instance is never worse for that
// player, it is the one selected (D-105, own decision):
// 24.12 Feel No Pain X+: the lowest X (a wound is not lost more often). nullopt: none.
[[nodiscard]] std::optional<int> feel_no_pain(const std::vector<AbilityText>& abilities);
// 24.14 Firing Deck X: the highest X ("up to X models").
[[nodiscard]] std::optional<int> firing_deck(const std::vector<AbilityText>& abilities);
// 24.24 Lone Operative: the highest distance in inches (12 for the plain form; the app's 24.24.01 takes the highest
// value among an attached unit's models too).
[[nodiscard]] std::optional<int> lone_operative_inches(const std::vector<AbilityText>& abilities);
// The app's 24.39 Damaged X: the lowest X (the model is damaged at fewer wounds).
[[nodiscard]] std::optional<int> damaged(const std::vector<AbilityText>& abilities);
// 24.31 Scouts X" for a unit whose models all have these abilities: the highest X (24.02: a number every model shares
// can be selected, and a longer scout move is never worse, 24.32: "up to" it).
[[nodiscard]] std::optional<int> scouts_inches(const std::vector<AbilityText>& abilities);
// 24.02's Scouts rule with one list per model: "you must select the lowest number not shared by every model in that
// unit". Read with its two examples (D-105, own decision): each model's highest X, then the lowest of those; nullopt
// when a model has no Scouts (24.31: "if every model in a unit has this ability") or there is no model.
[[nodiscard]] std::optional<int> scouts_inches(std::span<const std::vector<AbilityText>> per_model);
// 24.08 Deadly Demise X: every instance (the selection among several is left to the milestone that resolves it, M104).
[[nodiscard]] std::vector<DiceExpr> deadly_demise(const std::vector<AbilityText>& abilities);

}  // namespace wh40k::core
