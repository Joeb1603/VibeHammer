#pragma once

// M115 (D-117): 24.35 Super-Heavy Walker and 17.02 FRAME, as read-only queries. The declaration (gaining MOBILE) is the
// GainMobile decision, asked by the engine (engine/movement.cpp); these say who makes it and what the move passes.

#include "core/model/unit.hpp"
#include "core/rules/move_types.hpp"
#include "core/state/flow.hpp"
#include "core/state/terrain.hpp"

namespace wh40k::core {

inline constexpr float kSuperHeavyTerrainInches = 4.0f;  // 24.35: "terrain features that are 4" or less in height"

// 24.35 "a unit with this ability" (19.04: one or more models now in the unit have it among their own datasheet's
// abilities; D-117, own decision as D-115's Hover).
[[nodiscard]] bool has_super_heavy_walker(const Unit& unit);

// 24.35 "Each time a unit with this ability makes a normal, advance or fall-back move".
[[nodiscard]] bool super_heavy_move_type(MoveType type);

// The move in progress is a Super-Heavy Walker unit's normal, advance or fall-back move (24.35 applies to it).
[[nodiscard]] bool walks_super_heavy(const MoveInProgress& move, const Unit& unit);

// 24.35: such a move's models pass `other`'s `model` (an enemy model; friendly ones pass anyway, 03.01): every model but
// a TITANIC one (19.03: its own keywords).
[[nodiscard]] bool walks_through_model(const Unit& other, const Model& model);

// 24.35: such a move passes the terrain feature: 4" or less in height (a feature without a height does not: D-117), or
// any Dense feature when the unit gained MOBILE (13.06).
[[nodiscard]] bool walks_through_feature(const MoveInProgress& move, const TerrainFeature& feature);

// 17.02: a FRAME model: the FRAME keyword (19.03: the model's own) or no base (Base::hull, D-117). The engine measures
// every model to and from its footprint (D-074), so this reads nothing but which models 17.02 names.
[[nodiscard]] bool is_frame_model(const Unit& unit, const Model& model);

}  // namespace wh40k::core
