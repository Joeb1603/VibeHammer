#pragma once

// M113 (D-115): 21.03 Flying Models and 24.17 Hover, as read-only queries. The declaration (taking to the skies) is the
// TakeToTheSkies decision, asked by the engine (engine/movement.cpp, engine/charge.cpp); these say who can make it and
// what it changes: the maximum distance, and which models pass every model and terrain feature.

#include "core/model/unit.hpp"
#include "core/rules/move_types.hpp"
#include "core/state/flow.hpp"

namespace wh40k::core {

// 21.03: "Models with the FLY keyword, and units such models are part of, are said to be able to FLY": a FLYING unit is
// one with a FLY model (has_keyword, app 02.05.01; an attached unit through any of its models, D-109).
[[nodiscard]] bool can_fly(const Unit& unit);

// 21.03 "Each time a FLYING model moves": the model has the FLY keyword itself (model_has_keyword, 19.03: models in an
// attached unit don't gain the others' keywords).
[[nodiscard]] bool model_can_fly(const Unit& unit, const Model& model);

// 24.17 Hover, "this unit" (19.04: a rule that affects a unit applies to every model while its source is in the unit):
// one or more models now in the unit have Hover among their own datasheet's abilities (D-115, own decision).
[[nodiscard]] bool has_hover(const Unit& unit);

// 21.03: "a normal, advance, fall-back or charge move": the move types a FLYING unit can take to the skies in.
[[nodiscard]] bool skies_move_type(MoveType type);

// 21.03 "Subtract 2" from the maximum distance" / 24.17: what taking to the skies takes off the unit's maximum
// distance: 2" in mm, or 0 with Hover.
[[nodiscard]] float skies_reduction_mm(const Unit& unit);

// The maximum distance `max_mm` of the move after taking to the skies: less skies_reduction_mm, never below 0 (D-115,
// own decision on the floor).
[[nodiscard]] float after_taking_to_the_skies_mm(const Unit& unit, float max_mm);

// 21.03: the move in progress takes to the skies (`move.take_to_the_skies` is true) and `model` is a FLYING model, so
// its straight lines and turns pass every model and every terrain feature (it still can't end on one: 03.01, D-087).
[[nodiscard]] bool flies_through(const MoveInProgress& move, const Unit& unit, const Model& model);

}  // namespace wh40k::core
