#pragma once

// Unit core abilities as data (M103, D-105): which a unit has (24.01, the app's 24.01.01) and which instance applies
// when it has several (24.02 Duplicated Abilities). Read-only queries over a unit's or a datasheet's abilities, for
// display now and for the rules of later milestones (Feel No Pain and Deadly Demise from M104). A datasheet lists them
// per unit, so every model of a unit that isn't attached has each of them; in an attached unit each model has its own
// datasheet's (D-109, M107: model_abilities, every_model_has, 24.02's per-model Scouts rule).

#include <optional>
#include <span>
#include <string>
#include <variant>
#include <vector>

#include "core/model/attached.hpp"
#include "core/model/keywords.hpp"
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

// D-109 (M107): "if every model in a unit has this ability" (24.09, 24.13, 24.20, 24.31, 24.33): for an attached unit,
// every model now in it has T among its own datasheet's abilities (19.04, D-109 part 5: a leader's alone gives its unit
// none; a lone leader left has its own). For a unit that isn't attached, its abilities (D-105: per unit).
// M146 (D-148): a record's grant of T to the model (Model::granted), while its source is in the unit (19.04).
template <typename T>
[[nodiscard]] bool has_granted_core_ability(const Unit& unit, const Model& model) {
    for (const GrantedRule& g : model.granted) {
        if (g.ability && g.ability->ability && std::holds_alternative<T>(*g.ability->ability) &&
            granted_in_effect(unit, g)) {
            return true;
        }
    }
    return false;
}

// M161 (D-167, G1): a record's grant in effect now: granted_in_effect, or a conditional grant (GrantedRule::effect)
// while its source is in the unit and its effect's "while" holds for the unit's state (defined with the records'
// queries, core/rules/record_effects.cpp).
[[nodiscard]] bool grant_holds_now(const GameState& state, const Unit& unit, const GrantedRule& g);

template <typename T>
[[nodiscard]] bool has_granted_core_ability(const GameState& state, const Unit& unit, const Model& model) {
    for (const GrantedRule& g : model.granted) {
        if (g.ability && g.ability->ability && std::holds_alternative<T>(*g.ability->ability) &&
            grant_holds_now(state, unit, g)) {
            return true;
        }
    }
    return false;
}

// M161 (D-167, G1): every_model_has with the conditional grants read now (the same without a grant).
template <typename T>
[[nodiscard]] bool every_model_has(const GameState& state, const Unit& unit) {
    if (unit.attached.empty() && has_core_ability<T>(unit.abilities)) return true;
    if (unit.models.empty()) return false;
    for (const Model& m : unit.models) {
        const bool own = !unit.attached.empty() && has_core_ability<T>(model_abilities(unit, m));
        if (!own && (m.granted.empty() || !has_granted_core_ability<T>(state, unit, m))) return false;
    }
    return true;
}

template <typename T>
[[nodiscard]] bool every_model_has(const Unit& unit) {
    if (unit.attached.empty()) {
        if (has_core_ability<T>(unit.abilities)) return true;
        // M146 (D-148): every model granted it by a record (the first model without a grant ends the loop).
        if (unit.models.empty()) return false;
        for (const Model& m : unit.models) {
            if (m.granted.empty() || !has_granted_core_ability<T>(unit, m)) return false;
        }
        return true;
    }
    if (unit.models.empty()) return false;
    for (const Model& m : unit.models) {
        if (!has_core_ability<T>(model_abilities(unit, m)) && !has_granted_core_ability<T>(unit, m)) return false;
    }
    return true;
}

// The core abilities whose names the engine can't read ("Deadly Demise" without its X, "Feel No Pain 5+*"), so that a
// rule which needs one refuses rather than ignores it.
[[nodiscard]] std::vector<unit_ability::Unknown> unreadable_core_abilities(const std::vector<AbilityText>& abilities);

// 24.02: "the controlling player must select which instance will apply". Where one instance is never worse for that
// player, it is the one selected (D-105, own decision):
// 24.12 Feel No Pain X+: the lowest X (a wound is not lost more often). nullopt: none.
// D-144 follow-up: of the instances that apply to a wound of `origin` (a restricted one, "against mortal wounds", only
// to such a wound; the default origin is a normal attack's wound, neither a mortal wound nor a psychic attack's).
[[nodiscard]] std::optional<int> feel_no_pain(const std::vector<AbilityText>& abilities, WoundOrigin origin = {});
// D-109 (M107): 24.12 "Each time a model with this ability would lose a wound": the model's own datasheet's (19.04),
// and for the unit the lowest X among its models (nullopt when none has it). For a unit that isn't attached both are
// feel_no_pain(unit.abilities). D-144 follow-up: for a wound of `origin`.
[[nodiscard]] std::optional<int> model_feel_no_pain(const Unit& unit, const Model& model, WoundOrigin origin = {});
[[nodiscard]] std::optional<int> unit_feel_no_pain(const Unit& unit, WoundOrigin origin = {});
// M168 (D-174): the same with the records' conditional grants read now (grant_holds_now: a grant under a "while", from a
// passive effect or a stratagem's: Mutated Bodyguard, Ablative Carapace's 4+); exactly the forms above without one.
[[nodiscard]] std::optional<int> model_feel_no_pain(const GameState& state, const Unit& unit, const Model& model,
                                                    WoundOrigin origin = {});
[[nodiscard]] std::optional<int> unit_feel_no_pain(const GameState& state, const Unit& unit, WoundOrigin origin = {});
// D-144 follow-up: whether any part of the unit has a readable Feel No Pain at all, whatever it applies to (for the
// unreadable checks).
[[nodiscard]] bool has_feel_no_pain(const Unit& unit);
// Every ability of the unit's parts: its own (the bodyguard's), then each leading part's (D-109), for the unreadable
// checks.
[[nodiscard]] std::vector<AbilityText> all_part_abilities(const Unit& unit);
// 24.14 Firing Deck X: the highest X ("up to X models").
[[nodiscard]] std::optional<int> firing_deck(const std::vector<AbilityText>& abilities);
// 24.24 Lone Operative: the highest distance in inches (12 for the plain form; the app's 24.24.01 takes the highest
// value among an attached unit's models too).
[[nodiscard]] std::optional<int> lone_operative_inches(const std::vector<AbilityText>& abilities);
// The app's 24.39 Damaged X: the lowest X (the model is damaged at fewer wounds).
[[nodiscard]] std::optional<int> damaged(const std::vector<AbilityText>& abilities);
// M117 (D-119): the app's 24.39 Damaged X: "While a model's remaining wounds are equal to or less than X, that model is
// damaged" (its own datasheet's instances, 19.04: model_abilities; the lowest X, D-105). False without the ability.
[[nodiscard]] bool is_damaged(const Unit& unit, const Model& model);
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
// the benefit of cover against that attack (13.08)." every_model_has (D-109: per model in an attached unit).
[[nodiscard]] bool has_stealth(const Unit& unit);
// M161 (D-167, G1): with a conditional grant read now (Stealth while a condition holds).
[[nodiscard]] bool has_stealth(const GameState& state, const Unit& unit);

// 24.13 Fights First as a datasheet ability: "While every model in a unit has this ability, that unit is a Fights First
// unit" (12.04). The charge's Fights First (11.04) and Counteroffensive's (15.12) are flags: is_fights_first_unit.
[[nodiscard]] bool has_fights_first(const Unit& unit);
// M161 (D-167, G1): with a conditional grant read now (Fights First while within 6\" of a friendly unit).
[[nodiscard]] bool has_fights_first(const GameState& state, const Unit& unit);

// App 02.02.01 Other Modified Rules: "Detection range and Lone Operative cannot be better than 9" or worse than 30""
// (D-107, own decision: applied to the ability's X as well as to modifiers, of which the game has none).
inline constexpr int kLoneOperativeMinInches = 9;
inline constexpr int kLoneOperativeMaxInches = 30;

// 24.24 Lone Operative X": the distance in mm, nullopt when the unit doesn't have it. Of several instances the highest
// (24.02, D-105; the app's 24.24.01 takes the highest among a unit's models), bounded by app 02.02.01 (9" to 30").
// D-109 (M107): "unless part of an attached unit": the app's 24.24.01: an attached unit has it while every model now in
// it has it (so also once below starting strength with only such models left), at the highest X among them.
// M161 (D-167, G1): a record's grant of Lone Operative X" counts as the datasheet's (every model has it, own or granted,
// at the highest X), and the form with the state reads a conditional grant ("while this model is within 3\" of ...").
[[nodiscard]] std::optional<float> lone_operative_mm(const Unit& unit);
[[nodiscard]] std::optional<float> lone_operative_mm(const GameState& state, const Unit& unit);

// 24.24: `observer`, a model of an enemy unit of `target`, is more than `target`'s Lone Operative distance from every
// model of `target` (D-009: within is edge to edge, EPS_MM), so `target` is not visible to it ("this unit is not
// visible to enemy models unless they are within X" of this unit") and its [INDIRECT FIRE] weapons can't target it
// ("unless the attacking model is within X" of this unit"). False without the ability, for a friendly observer, or for
// a target with no models.
[[nodiscard]] bool beyond_lone_operative(const GameState& state, const Model& observer, const Unit& target);

// The rule-cited reasons for the two refusals of beyond_lone_operative (the observer's distance to the unit in them).
[[nodiscard]] std::string lone_operative_visibility_text(const GameState& state, const Model& observer, const Unit& target);
[[nodiscard]] std::string lone_operative_indirect_text(const GameState& state, const Model& observer, const Unit& target,
                                                       const std::string& profile);

// ---- The rules of M106 (D-108): Infiltrators and Scouts, applied ----

// 24.20 Infiltrators: "During deployment, if every model in a unit has this ability, it can be set up anywhere on the
// battlefield that is more than 8" horizontally from your opponent's deployment zone and all enemy units."
// every_model_has (D-109: per model in an attached unit).
[[nodiscard]] bool has_infiltrators(const Unit& unit);

// M110 (D-112): 24.09 Deep Strike: "Each time this unit makes an ingress move (20.04), if every model in this unit has
// this ability, it can be set up anywhere on the battlefield that is more than 8" horizontally from all enemy units".
// every_model_has (D-109: per model in an attached unit).
[[nodiscard]] bool has_deep_strike(const Unit& unit);

// 24.31 / 24.32 Scouts X": the scout move's maximum distance in mm (24.02's instance: the highest X, D-105), nullopt
// without the ability. D-109 (M107): for an attached unit, 24.02's per-model rule (scouts_inches with one list per
// model). M161 (D-167, G1): a record's grant of Scouts X" counts as each model's own (24.02's per-model rule then).
[[nodiscard]] std::optional<float> scout_move_mm(const Unit& unit);

}  // namespace wh40k::core
