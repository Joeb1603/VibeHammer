#include "core/rules/core_abilities.hpp"

#include <algorithm>

#include "core/geometry/distance.hpp"
#include "core/model/attached.hpp"
#include "core/geometry/units.hpp"
#include "core/rules/record_effects.hpp"
#include "core/state/game_state.hpp"
#include "core/state/queries.hpp"
#include "core/state/rule_record.hpp"
#include "core/state/rule_uses.hpp"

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

std::string unit_text(UnitId id) { return "unit " + std::to_string(id.v); }
std::string model_text(ModelId id) { return "model " + std::to_string(id.v); }

}  // namespace

std::vector<unit_ability::Unknown> unreadable_core_abilities(const std::vector<AbilityText>& abilities) {
    return core_ability_instances<unit_ability::Unknown>(abilities);
}

std::optional<int> feel_no_pain(const std::vector<AbilityText>& abilities, WoundOrigin origin) {
    std::vector<int> xs;
    for (const unit_ability::FeelNoPain& f : core_ability_instances<unit_ability::FeelNoPain>(abilities)) {
        if (f.applies_to(origin)) xs.push_back(f.x);  // D-144 follow-up: a restriction of 24.12
    }
    return lowest(xs);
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

bool is_damaged(const Unit& unit, const Model& model) {
    const std::optional<int> x = damaged(model_abilities(unit, model));
    return x.has_value() && model.wounds_remaining <= *x;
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

namespace {

// D-109 (M107): each model's own abilities (19.04, D-109 part 5), for the per-model forms below.
std::vector<std::vector<AbilityText>> per_model_abilities(const Unit& unit) {
    std::vector<std::vector<AbilityText>> out;
    out.reserve(unit.models.size());
    for (const Model& m : unit.models) out.push_back(model_abilities(unit, m));
    return out;
}

}  // namespace

namespace {

// M146 (D-148): the lowest X of a record's Feel No Pain grants to the model in effect (19.04) for that origin.
std::optional<int> granted_feel_no_pain(const Unit& unit, const Model& model, WoundOrigin origin) {
    std::optional<int> best;
    for (const GrantedRule& g : model.granted) {
        if (!g.ability || !g.ability->ability || !granted_in_effect(unit, g)) continue;
        const auto* f = std::get_if<unit_ability::FeelNoPain>(&*g.ability->ability);
        if (f != nullptr && f->applies_to(origin) && (!best || f->x < *best)) best = f->x;
    }
    return best;
}

std::optional<int> lowest_of(std::optional<int> a, std::optional<int> b) {
    if (!a) return b;
    if (!b) return a;
    return std::min(*a, *b);
}

}  // namespace

std::optional<int> model_feel_no_pain(const Unit& unit, const Model& model, WoundOrigin origin) {
    const std::optional<int> own = feel_no_pain(model_abilities(unit, model), origin);
    if (model.granted.empty()) return own;
    return lowest_of(own, granted_feel_no_pain(unit, model, origin));  // 24.02 (D-105): the best instance
}

std::optional<int> unit_feel_no_pain(const Unit& unit, WoundOrigin origin) {
    if (unit.attached.empty()) {
        std::optional<int> best = feel_no_pain(unit.abilities, origin);
        for (const Model& m : unit.models) {
            if (!m.granted.empty()) best = lowest_of(best, granted_feel_no_pain(unit, m, origin));  // M146 (D-148)
        }
        return best;
    }
    std::optional<int> best;
    for (const Model& m : unit.models) {
        const std::optional<int> x = model_feel_no_pain(unit, m, origin);
        if (x && (!best || *x < *best)) best = x;
    }
    return best;
}

namespace {

// M168 (D-174): the lowest X of the model's Feel No Pain grants holding now (a conditional one's "while" read).
std::optional<int> granted_feel_no_pain_now(const GameState& state, const Unit& unit, const Model& model,
                                            WoundOrigin origin) {
    std::optional<int> best;
    for (const GrantedRule& g : model.granted) {
        if (!g.ability || !g.ability->ability) continue;
        const auto* f = std::get_if<unit_ability::FeelNoPain>(&*g.ability->ability);
        if (f == nullptr || !f->applies_to(origin) || (best && f->x >= *best)) continue;
        if (grant_holds_now(state, unit, g)) best = f->x;
    }
    return best;
}

// M181b (D-199, F7): an aura effect's Feel No Pain grant (No Hiding from the Watchers), never written into the models.
const unit_ability::FeelNoPain* aura_feel_no_pain_of(const RecordBlock& b) {
    const auto* g = std::get_if<RecordGrant>(&b);
    if (g == nullptr || !g->core_ability || !g->core_ability->ability) return nullptr;
    return std::get_if<unit_ability::FeelNoPain>(&*g->core_ability->ability);
}

bool has_aura_feel_no_pain(const RecordEffect& e) {
    return e.when == RecordWhen::Aura && !e.trigger &&
           std::any_of(e.blocks.begin(), e.blocks.end(), [](const RecordBlock& b) { return aura_feel_no_pain_of(b) != nullptr; });
}

// The lowest X of the aura Feel No Pain grants holding for `unit` now (each effect read as the readers read it, its
// "while" and its aura's reach: records_in_effect); nullopt with none in play.
std::optional<int> aura_feel_no_pain(const GameState& state, const Unit& unit, WoundOrigin origin) {
    if (!records_in_play(state)) return std::nullopt;
    const std::vector<RuleRecord>& records = state.army_rules->records;
    const bool any = std::any_of(records.begin(), records.end(), [](const RuleRecord& r) {
        return !r.stratagem && std::any_of(r.effects.begin(), r.effects.end(), has_aura_feel_no_pain);
    });
    if (!any) return std::nullopt;
    std::optional<int> best;
    for (const RecordInEffect& in : records_in_effect(state, unit, nullptr)) {
        const RecordEffect& e = records.at(in.record).effects.at(in.effect);
        if (!has_aura_feel_no_pain(e)) continue;
        for (std::size_t bi = 0; bi < e.blocks.size(); ++bi) {
            // A block of one of the effect's options holds only with that option chosen (as the readers' block_holds).
            const std::uint32_t o = bi < e.block_option.size() ? e.block_option[bi] : 0;
            if (o != 0 && !(in.option && (*in.option == kEveryOption || *in.option + 1 == o ||
                                          option_set_holds(*in.option, o - 1)))) {
                continue;
            }
            const unit_ability::FeelNoPain* f = aura_feel_no_pain_of(e.blocks[bi]);
            if (f != nullptr && f->applies_to(origin)) best = lowest_of(best, f->x);
        }
    }
    return best;
}

}  // namespace

std::optional<int> model_feel_no_pain(const GameState& state, const Unit& unit, const Model& model, WoundOrigin origin) {
    const std::optional<int> own = lowest_of(feel_no_pain(model_abilities(unit, model), origin),
                                             aura_feel_no_pain(state, unit, origin));  // M181b (D-199, F7)
    if (model.granted.empty()) return own;
    return lowest_of(own, granted_feel_no_pain_now(state, unit, model, origin));
}

std::optional<int> unit_feel_no_pain(const GameState& state, const Unit& unit, WoundOrigin origin) {
    if (unit.attached.empty()) {
        // M181b (D-199, F7): and an aura's.
        std::optional<int> best = lowest_of(feel_no_pain(unit.abilities, origin), aura_feel_no_pain(state, unit, origin));
        for (const Model& m : unit.models) {
            if (!m.granted.empty()) best = lowest_of(best, granted_feel_no_pain_now(state, unit, m, origin));
        }
        return best;
    }
    std::optional<int> best;
    for (const Model& m : unit.models) {
        const std::optional<int> x = model_feel_no_pain(state, unit, m, origin);
        if (x && (!best || *x < *best)) best = x;
    }
    return best;
}

bool has_feel_no_pain(const Unit& unit) {
    return has_core_ability<unit_ability::FeelNoPain>(all_part_abilities(unit));
}

std::vector<AbilityText> all_part_abilities(const Unit& unit) {
    std::vector<AbilityText> out = unit.abilities;
    for (const AttachedUnit& part : unit.attached) out.insert(out.end(), part.abilities.begin(), part.abilities.end());
    return out;
}

bool has_stealth(const Unit& unit) { return every_model_has<unit_ability::Stealth>(unit); }
bool has_stealth(const GameState& state, const Unit& unit) { return every_model_has<unit_ability::Stealth>(state, unit); }

bool has_fights_first(const Unit& unit) { return every_model_has<unit_ability::FightsFirst>(unit); }
bool has_fights_first(const GameState& state, const Unit& unit) {
    return every_model_has<unit_ability::FightsFirst>(state, unit);
}

namespace {

// M161 (D-167, G1): whether a model of the unit has a grant (the old forms are read exactly as before without one).
bool any_grant(const Unit& unit) {
    return std::any_of(unit.models.begin(), unit.models.end(), [](const Model& m) { return !m.granted.empty(); });
}

// M161 (D-167, G1): each model's own abilities with the core abilities granted to it now (`now`: a grant's test).
template <typename Now>
std::vector<std::vector<AbilityText>> per_model_with_grants(const Unit& unit, Now&& now) {
    std::vector<std::vector<AbilityText>> out;
    out.reserve(unit.models.size());
    for (const Model& m : unit.models) {
        std::vector<AbilityText> own = model_abilities(unit, m);
        for (const GrantedRule& g : m.granted) {
            if (g.ability && now(g)) own.push_back(*g.ability);
        }
        out.push_back(std::move(own));
    }
    return out;
}

// 24.24 with app 24.24.01 (D-109) over per-model lists: every model has it, at the highest value among them.
std::optional<int> lone_operative_of(const std::vector<std::vector<AbilityText>>& per_model) {
    std::optional<int> x;
    if (per_model.empty()) return x;
    for (const std::vector<AbilityText>& own : per_model) {
        const std::optional<int> v = lone_operative_inches(own);
        if (!v) return std::nullopt;
        if (!x || *v > *x) x = v;
    }
    return x;
}

std::optional<float> lone_operative_bounded(std::optional<int> x) {
    if (!x) return std::nullopt;
    // App 02.02.01 (D-107): no better than 9", no worse than 30".
    return inches_to_mm(static_cast<float>(std::clamp(*x, kLoneOperativeMinInches, kLoneOperativeMaxInches)));
}

}  // namespace

bool has_infiltrators(const Unit& unit) { return every_model_has<unit_ability::Infiltrators>(unit); }

bool has_deep_strike(const Unit& unit) { return every_model_has<unit_ability::DeepStrike>(unit); }

std::optional<float> scout_move_mm(const Unit& unit) {
    // D-109 (M107): an attached unit takes 24.02's per-model rule (D-105: each model's highest X, then the lowest).
    // M161 (D-167, G1): so does a unit with a grant (a conditional grant of Scouts is refused: never one here).
    std::optional<int> x;
    if (any_grant(unit)) {
        x = scouts_inches(per_model_with_grants(unit, [&unit](const GrantedRule& g) { return granted_in_effect(unit, g); }));
    } else {
        x = unit.attached.empty() ? scouts_inches(unit.abilities) : scouts_inches(per_model_abilities(unit));
    }
    if (!x) return std::nullopt;
    return inches_to_mm(static_cast<float>(*x));
}

std::optional<float> lone_operative_mm(const Unit& unit) {
    if (any_grant(unit)) {  // M161 (D-167, G1)
        return lone_operative_bounded(
            lone_operative_of(per_model_with_grants(unit, [&unit](const GrantedRule& g) { return granted_in_effect(unit, g); })));
    }
    std::optional<int> x;
    if (unit.attached.empty()) {
        x = lone_operative_inches(unit.abilities);
    } else if (every_model_has<unit_ability::LoneOperative>(unit)) {
        // 24.24 "unless part of an attached unit" with app 24.24.01 (D-109): an attached unit has it while every model
        // in it has it, at the highest value among them.
        for (const Model& m : unit.models) {
            const std::optional<int> own = lone_operative_inches(model_abilities(unit, m));
            if (own && (!x || *own > *x)) x = own;
        }
    }
    if (!x) return std::nullopt;
    // App 02.02.01 (D-107): no better than 9", no worse than 30".
    return inches_to_mm(static_cast<float>(std::clamp(*x, kLoneOperativeMinInches, kLoneOperativeMaxInches)));
}

std::optional<float> lone_operative_mm(const GameState& state, const Unit& unit) {
    if (record_lone_operative_lost(state, unit)) return std::nullopt;  // M181 (D-198, F8): Dead-shot
    if (!any_grant(unit)) return lone_operative_mm(unit);
    return lone_operative_bounded(lone_operative_of(
        per_model_with_grants(unit, [&](const GrantedRule& g) { return grant_holds_now(state, unit, g); })));
}

bool beyond_lone_operative(const GameState& state, const Model& observer, const Unit& target) {
    const std::optional<float> x = lone_operative_mm(state, target);
    if (!x) return false;
    const std::optional<float> d = model_distance_to_unit(observer, observer.position, target);
    if (!d || within(*d, *x)) return false;  // D-009: within X" of the unit, edge to edge
    // "Enemy models": a model of the target's own side is no observer the ability hides from.
    const Unit* own = find_unit_of_model(state, observer.id);
    return own == nullptr || own->side != target.side;
}

std::string lone_operative_visibility_text(const GameState& state, const Model& observer, const Unit& target) {
    const float x = lone_operative_mm(state, target).value_or(0.0f);
    const float d = model_distance_to_unit(observer, observer.position, target).value_or(0.0f);
    return "24.24: " + unit_text(target.id) + " has Lone Operative: it is not visible to enemy models more than " +
           format_inches(x) + " away (" + model_text(observer.id) + " is " + format_inches(d) + " from it)";
}

std::string lone_operative_indirect_text(const GameState& state, const Model& observer, const Unit& target,
                                         const std::string& profile) {
    const float x = lone_operative_mm(state, target).value_or(0.0f);
    const float d = model_distance_to_unit(observer, observer.position, target).value_or(0.0f);
    return "24.24: " + unit_text(target.id) + " has Lone Operative: [INDIRECT FIRE] weapons ('" + profile +
           "') can target it only from within " + format_inches(x) + " (" + model_text(observer.id) + " is " +
           format_inches(d) + " from it)";
}

}  // namespace wh40k::core
