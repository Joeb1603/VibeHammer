#pragma once

// M113 (D-115): 21.01 / 21.02 Surge moves, as read-only queries over GameState: which units a rule that allows a surge
// move applies to, what triggers it among an enemy unit's attacks, whether a unit is eligible (21.02 ELIGIBLE IF), its
// surge targets (BEFORE MOVING) and its After Moving condition. The engine's part is engine/surging.cpp; the move itself
// runs through the movement sub-machine (engine/movement.cpp, MoveType::Surge).

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/state/game_state.hpp"

namespace wh40k::core {

// Does GameState::surge_rules[rule] apply to `unit`: its side (an army's rule) and one or more of its keywords (app
// 02.05.01; D-109: an attached unit through any of its models)? False for an index out of range.
[[nodiscard]] bool unit_has_surge_rule(const GameState& state, const Unit& unit, std::size_t rule);

// The indices of the rules that apply to `unit`, in file order.
[[nodiscard]] std::vector<std::size_t> unit_surge_rules(const GameState& state, const Unit& unit);

// The unit's remaining wounds, summed over its models (21.01 "lost a wound": fewer than when the attacks started).
[[nodiscard]] int remaining_wounds(const Unit& unit);

// D-115 part 5: what one unit's shooting did to `watch.unit`, now `now` (nullptr: no model left on the battlefield):
// whether the rule's condition holds "as a result of those attacks" (a model destroyed: fewer models; a wound lost:
// fewer remaining wounds; hit: a batch at it scored a hit).
[[nodiscard]] bool surge_condition_met(SurgeCondition condition, const SurgeWatch& watch, const Unit* now);

// 21.02 ELIGIBLE IF (the trigger aside): why `unit` can't make a surge move now, rule-cited, or nullopt: battle-shocked,
// engaged, moved this phase (UnitPhaseFlags::moved), or without models.
[[nodiscard]] std::optional<std::string> surge_move_problem(const GameState& state, const Unit& unit);

// 21.02 BEFORE MOVING: "Select the closest enemy unit to be the surge target": every enemy unit on the battlefield tied
// for closest to `unit` (edge to edge, D-010: its player selects among ties), in GameState order. Empty without one.
[[nodiscard]] std::vector<UnitId> surge_targets(const GameState& state, const Unit& unit);

// 21.02 AFTER MOVING: "Your unit cannot be engaged with one or more enemy units that were not the surge target".
// Rule-cited problems; empty when it holds. M174b (D-189, MV1): with no target (a surge move to an objective instead),
// engaged with no enemy unit.
[[nodiscard]] std::vector<std::string> surge_after_moving_problems(const GameState& state, const Unit& unit,
                                                                   std::optional<UnitId> target);

// 21.02 MAXIMUM DISTANCE: the surge move's distance for `unit` (the first offer's, once rolled), in mm; nullopt otherwise.
[[nodiscard]] std::optional<float> surge_move_distance_mm(const GameState& state, const Unit& unit);

// M160 (D-166, M3): the offer's distance and name: its scenario rule's, or its record's "surge" block's.
[[nodiscard]] DiceExpr surge_offer_distance(const GameState& state, const SurgeOffer& offer);
[[nodiscard]] std::string surge_offer_name(const GameState& state, const SurgeOffer& offer);

// The surge rules' data (D-115 part 4): throws DataError (`where`: "scenario", "state JSON") for a rule with no name, a
// repeated name, an empty keyword, or a distance whose most is not above 0.
void check_surge_rules_data(const GameState& state, std::string_view where);

}  // namespace wh40k::core
