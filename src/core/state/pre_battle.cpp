#include "core/state/pre_battle.hpp"

#include <algorithm>
#include <cstddef>

#include "core/geometry/distance.hpp"
#include "core/geometry/oval.hpp"
#include "core/rules/aircraft.hpp"
#include "core/rules/core_abilities.hpp"
#include "core/state/queries.hpp"
#include "core/state/reserves.hpp"
#include "core/state/transports.hpp"

namespace wh40k::core {

bool wholly_within_own_deployment_zone(const GameState& state, const Unit& unit) {
    if (unit.models.empty()) return false;
    const Rect zone = zone_rect(state.battlefield, state.side(unit.side).deployment_zone);
    return std::all_of(unit.models.begin(), unit.models.end(),
                       [&](const Model& m) { return wholly_within(zone, pose_of(m)); });  // D-009, D-074
}

bool can_make_scout_move(const GameState& state, const Unit& unit) {
    // M111 (D-113): or a DEDICATED TRANSPORT every model embarked within which has Scouts (24.31's third option).
    if (unit.models.empty() || !scout_move_distance_mm(state, unit)) return false;
    if (is_aircraft(unit)) return false;  // M114 (D-116): 23.02, only an ingress move
    // 02.02: a model with M '-' can be set up but cannot otherwise be moved.
    if (!std::all_of(unit.models.begin(), unit.models.end(),
                     [](const Model& m) { return m.characteristics.move_mm.has_value(); })) {
        return false;
    }
    return wholly_within_own_deployment_zone(state, unit);  // 24.32 Eligible If
}

bool can_set_up_from_reserves(const GameState& state, const Unit& unit) {
    // M110 (D-112): 24.31 "If that unit is in strategic reserves, you can set up that unit anywhere that is wholly within
    // your deployment zone" (every model has the ability: scout_move_mm, D-109's per-model rule).
    // M114 (D-116): not an AIRCRAFT unit (own decision: 23.02, it arrives only by an ingress move).
    return find_in_reserves(state, unit.id) != nullptr && !unit.models.empty() && scout_move_mm(unit).has_value() &&
           !is_aircraft(unit);
}

std::vector<UnitId> scout_move_units(const GameState& state) {
    std::vector<UnitId> out;
    for (const Unit& u : state.units) {
        if (can_make_scout_move(state, u)) out.push_back(u.id);
    }
    for (const Unit& u : state.reserves) {
        if (can_set_up_from_reserves(state, u)) out.push_back(u.id);  // M110 (D-112): 24.31's reserves option
    }
    std::sort(out.begin(), out.end());
    return out;
}

std::optional<Side> side_to_resolve(const GameState& state) {
    if (!state.flow.pre_battle) return std::nullopt;
    const PreBattleStep& step = *state.flow.pre_battle;
    const Side first = state.first_turn;
    const Side second = opponent(first);
    const auto left = [&](Side side) {
        return std::count_if(step.units.begin(), step.units.end(), [&](UnitId id) {
            const Unit* u = state.find_unit(id);
            if (u == nullptr) u = find_in_reserves(state, id);  // M110 (D-112)
            return u != nullptr && u->side == side;
        });
    };
    const auto left_first = left(first);
    const auto left_second = left(second);
    if (left_first == 0 && left_second == 0) return std::nullopt;
    if (left_second == 0) return first;  // the side with units left resolves the rest
    if (left_first == 0) return second;
    // FAQ Q54: the players alternate, starting with the player who will take the first turn.
    return step.resolved[side_index(first)] <= step.resolved[side_index(second)] ? first : second;
}

bool pre_battle_pending(const GameState& state, UnitId unit) {
    if (!state.flow.pre_battle) return false;
    const std::vector<UnitId>& units = state.flow.pre_battle->units;
    return std::find(units.begin(), units.end(), unit) != units.end();
}

std::vector<std::string> scout_move_end_problems(const GameState& state, const Unit& unit) {
    std::vector<std::string> out;
    for (const Unit& enemy : state.units) {
        if (enemy.side == unit.side || enemy.models.empty()) continue;
        // The closest pair (edge to edge, 01.04), if it is within 8" (D-009).
        std::optional<float> closest;
        ModelId at;
        for (const Model& m : unit.models) {
            for (const Model& e : enemy.models) {
                const float d = base_distance(pose_of(m), pose_of(e));
                if (!closest || d < *closest) {
                    closest = d;
                    at = m.id;
                }
            }
        }
        if (closest && !more_than(*closest, kScoutKeepAwayMm)) {
            out.push_back("24.32: unit " + std::to_string(unit.id.v) +
                          " must end its scout move more than 8\" horizontally from every enemy unit (model " +
                          std::to_string(at.v) + " is " + format_inches(*closest) + " from unit " +
                          std::to_string(enemy.id.v) + ")");
        }
    }
    return out;
}

}  // namespace wh40k::core
