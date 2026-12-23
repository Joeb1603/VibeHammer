#include "core/rules/surging.hpp"

#include <string>

#include "core/data/load_error.hpp"
#include "core/geometry/closest.hpp"
#include "core/geometry/units.hpp"
#include "core/model/keywords.hpp"
#include "core/rules/aircraft.hpp"
#include "core/rules/record_effects.hpp"
#include "core/state/queries.hpp"
#include "core/state/rule_record.hpp"

namespace wh40k::core {

namespace {

std::string unit_label(UnitId id) { return "unit " + std::to_string(id.v); }

}  // namespace

bool unit_has_surge_rule(const GameState& state, const Unit& unit, std::size_t rule) {
    if (rule >= state.surge_rules.size()) return false;
    const SurgeRule& r = state.surge_rules[rule];
    if (r.side && *r.side != unit.side) return false;
    if (r.keywords.empty()) return true;
    for (const std::string& k : r.keywords) {
        if (has_keyword(unit, k)) return true;  // app 02.05.01 (D-109: an attached unit through its models)
    }
    return false;
}

std::vector<std::size_t> unit_surge_rules(const GameState& state, const Unit& unit) {
    std::vector<std::size_t> out;
    for (std::size_t r = 0; r < state.surge_rules.size(); ++r) {
        if (unit_has_surge_rule(state, unit, r)) out.push_back(r);
    }
    return out;
}

int remaining_wounds(const Unit& unit) {
    int total = 0;
    for (const Model& m : unit.models) total += m.wounds_remaining;
    return total;
}

bool surge_condition_met(SurgeCondition condition, const SurgeWatch& watch, const Unit* now) {
    const int models = now == nullptr ? 0 : static_cast<int>(now->models.size());
    const int wounds = now == nullptr ? 0 : remaining_wounds(*now);
    switch (condition) {
        case SurgeCondition::ModelDestroyed: return models < watch.models;
        case SurgeCondition::LostWound: return wounds < watch.wounds;
        case SurgeCondition::Hit: return watch.hit;
    }
    return false;
}

std::optional<std::string> surge_move_problem(const GameState& state, const Unit& unit) {
    if (unit.models.empty()) {
        return "21.02: " + unit_label(unit.id) + " has no models left on the battlefield";
    }
    if (auto p = aircraft_move_problem(unit, "surge")) return p;  // M114 (D-116): 23.02
    if (unit.battle_shocked) {
        return "21.02: " + unit_label(unit.id) + " is battle-shocked and cannot make a surge move";
    }
    if (is_engaged(state, unit)) {
        return "21.02: " + unit_label(unit.id) + " is engaged and cannot make a surge move";
    }
    if (unit.phase_flags.moved) {
        return "21.02: " + unit_label(unit.id) + " has moved this phase and cannot make a surge move";
    }
    return std::nullopt;
}

std::vector<UnitId> surge_targets(const GameState& state, const Unit& unit) {
    std::vector<UnitId> ids;
    std::vector<std::vector<PosedModel>> candidates;
    for (const Unit& other : state.units) {
        if (other.side == unit.side || other.models.empty()) continue;
        // M114 (D-116): 23.02: unless the unit can FLY, AIRCRAFT units are ignored for the closest enemy unit.
        if (ignores_as_aircraft(unit, other)) continue;
        ids.push_back(other.id);
        candidates.push_back(posed_models(other));
    }
    std::vector<UnitId> out;
    if (ids.empty() || unit.models.empty()) return out;
    const std::vector<PosedModel> from = posed_models(unit);
    for (const std::size_t i : closest_units(std::span<const PosedModel>(from),
                                             std::span<const std::vector<PosedModel>>(candidates))) {
        out.push_back(ids[i]);
    }
    return out;
}

std::vector<std::string> surge_after_moving_problems(const GameState& state, const Unit& unit,
                                                     std::optional<UnitId> target) {
    std::vector<std::string> out;
    for (const UnitId e : engaged_enemy_units(state, unit)) {
        if (e == target) continue;
        // M174b (D-189, MV1): a surge move to an objective instead has no surge target.
        out.push_back("21.02: " + unit_label(unit.id) + " cannot end its surge move engaged with " + unit_label(e) +
                      (target ? ", which is not the surge target (" + unit_label(*target) + ")"
                              : " (D-189: it moved toward an objective instead of a surge target)"));
    }
    return out;
}

std::optional<float> surge_move_distance_mm(const GameState& state, const Unit& unit) {
    if (state.flow.surges.empty() || state.flow.surges.front().unit != unit.id) return std::nullopt;
    const std::optional<int> d = state.flow.surges.front().distance_in;
    if (!d) return std::nullopt;
    return inches_to_mm(static_cast<float>(*d));
}

DiceExpr surge_offer_distance(const GameState& state, const SurgeOffer& offer) {
    if (offer.record && offer.step) {  // M168 (D-174): a stratagem's surge_move step
        const RecordEffect& e = state.army_rules->records.at(offer.record->record).effects.at(offer.record->effect);
        return std::get<RecordSurgeStep>(e.steps.at(offer.record->block)).distance;
    }
    if (offer.record) {
        const RecordBlock& b = state.army_rules->records.at(offer.record->record).effects.at(offer.record->effect).blocks.at(
            offer.record->block);
        return std::get<RecordSurge>(b).distance;
    }
    return state.surge_rules.at(offer.rule).distance;
}

std::string surge_offer_name(const GameState& state, const SurgeOffer& offer) {
    if (offer.record) return record_name(state, offer.record->record);
    return state.surge_rules.at(offer.rule).name;
}

void check_surge_rules_data(const GameState& state, std::string_view where) {
    const auto fail = [where](const std::string& what) { throw DataError(std::string(where) + ": D-115: " + what); };
    for (std::size_t i = 0; i < state.surge_rules.size(); ++i) {
        const SurgeRule& r = state.surge_rules[i];
        const std::string which = "surge rule " + std::to_string(i);
        if (r.name.empty()) fail(which + " has no name");
        for (std::size_t k = 0; k < i; ++k) {
            if (state.surge_rules[k].name == r.name) fail(which + " repeats the name '" + r.name + "'");
        }
        if (r.distance.max_value() <= 0 || r.distance.min_value() < 0) {
            fail(which + " ('" + r.name + "') has a distance of " + to_string(r.distance) +
                 "\": a surge move of up to more than 0\" (21.02 MAXIMUM DISTANCE)");
        }
        for (const std::string& k : r.keywords) {
            if (k.empty()) fail(which + " ('" + r.name + "') has an empty keyword");
        }
    }
}

}  // namespace wh40k::core
