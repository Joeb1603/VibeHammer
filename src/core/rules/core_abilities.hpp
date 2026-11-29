#pragma once

// Unit core abilities as data (M103, D-105): which a unit has (24.01, the app's 24.01.01) and which instance applies
// when it has several (24.02 Duplicated Abilities). Read-only queries over a unit's or a datasheet's abilities, for
// display now and for the rules of later milestones (Feel No Pain and Deadly Demise from M104). Abilities are listed
// per unit, so every model of the unit has each of them ("if every model in a unit has this ability", 24.09, 24.13,
// 24.20, 24.31, 24.33); the per-model form of 24.02's Scouts rule takes one list per model.

#include <optional>
#include <span>
#include <string>
#include <variant>
#include <vector>

#include "core/model/unit.hpp"
#include "core/state/game_state.hpp"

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

// ---- The rules of M105 (D-107): Stealth, Lone Operative and Fights First, applied ----

// 24.33 Stealth: "If every model in a unit has this ability, each time a ranged attack targets that unit, that unit has
// the benefit of cover against that attack (13.08)." Abilities are per unit (D-105), so the unit has it or not.
[[nodiscard]] bool has_stealth(const Unit& unit);

// 24.13 Fights First as a datasheet ability: "While every model in a unit has this ability, that unit is a Fights First
// unit" (12.04). The charge's Fights First (11.04) and Counteroffensive's (15.12) are flags: is_fights_first_unit.
[[nodiscard]] bool has_fights_first(const Unit& unit);

// App 02.02.01 Other Modified Rules: "Detection range and Lone Operative cannot be better than 9" or worse than 30""
// (D-107, own decision: applied to the ability's X as well as to modifiers, of which the game has none).
inline constexpr int kLoneOperativeMinInches = 9;
inline constexpr int kLoneOperativeMaxInches = 30;

// 24.24 Lone Operative X": the distance in mm, nullopt when the unit doesn't have it. Of several instances the highest
// (24.02, D-105; the app's 24.24.01 takes the highest among a unit's models), bounded by app 02.02.01 (9" to 30").
// TODO(M107): "unless part of an attached unit" (the app's 24.24.01: an attached unit whose every model has it, or
// whose remaining models all have it once below starting strength, has it). No unit is attached before M107.
[[nodiscard]] std::optional<float> lone_operative_mm(const Unit& unit);

// 24.24: `observer`, a model of an enemy unit of `target`, is more than `target`'s Lone Operative distance from every
// model of `target` (D-009: within is edge to edge, EPS_MM), so `target` is not visible to it ("this unit is not
// visible to enemy models unless they are within X" of this unit") and its [INDIRECT FIRE] weapons can't target it
// ("unless the attacking model is within X" of this unit"). False without the ability, for a friendly observer, or for
// a target with no models.
[[nodiscard]] bool beyond_lone_operative(const GameState& state, const Model& observer, const Unit& target);

// The rule-cited reasons for the two refusals of beyond_lone_operative (the observer's distance to the unit in them).
[[nodiscard]] std::string lone_operative_visibility_text(const Model& observer, const Unit& target);
[[nodiscard]] std::string lone_operative_indirect_text(const Model& observer, const Unit& target,
                                                       const std::string& profile);

// ---- The rules of M106 (D-108): Infiltrators and Scouts, applied ----

// 24.20 Infiltrators: "During deployment, if every model in a unit has this ability, it can be set up anywhere on the
// battlefield that is more than 8" horizontally from your opponent's deployment zone and all enemy units." Abilities
// are per unit (D-105).
[[nodiscard]] bool has_infiltrators(const Unit& unit);

// 24.31 / 24.32 Scouts X": the scout move's maximum distance in mm (24.02's instance: the highest X, D-105), nullopt
// without the ability. TODO(M107): for an attached unit, 24.02's per-model rule (scouts_inches with one list per model).
[[nodiscard]] std::optional<float> scout_move_mm(const Unit& unit);

}  // namespace wh40k::core
