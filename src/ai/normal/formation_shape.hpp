#pragma once

// D-194 (ranks): how much of one long line a unit's models stand in, for the move score's shape term and the arena's
// count of units ending a turn in a line. A pure function of positions and bases (no rule reads it).

#include <cstddef>
#include <vector>

#include "core/geometry/primitives.hpp"

namespace wh40k::ai::normal {

// The fewest models a unit has for its shape to count (fewer stand as they like: a line of three is two ranks' width).
inline constexpr std::size_t kShapeMinModels = 5;

// How far the models' frontage across the line to `facing` (the closest enemy unit's centroid, say) goes beyond the
// frontage of two ranks (ceil(n / 2) models abreast) as a share of how far one rank's (n abreast) goes beyond it: 0 for
// two ranks or deeper, 1 for one long line (more for models strung out wider still, capped at 1.5). Models abreast are
// spaced as the formations' (the largest base's circumscribed diameter plus 0.5 mm) or, where wider, at the median
// distance from each model to its nearest neighbour beside it (offset more across the line than along it). 0 with fewer
// than kShapeMinModels models, or `facing` on the models' centroid.
[[nodiscard]] double line_share(const std::vector<core::Position>& positions, const std::vector<core::Base>& bases,
                                const core::Position& facing);

}  // namespace wh40k::ai::normal
