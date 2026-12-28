#pragma once

// M214 (D-245): "within X\" of" between two bases, asked far more often than how far apart they are. The bounding circles
// answer almost every question; the distance itself (D-074: an iteration when a base is an oval) is worked out only when
// they leave it open, so the answer is always within(base_distance(a, b), range).

#include "core/geometry/distance.hpp"
#include "core/geometry/oval.hpp"
#include "core/geometry/pose.hpp"

namespace wh40k::core {

namespace range_detail {
// Far more than the rounding of any distance here (mm).
inline constexpr double kSlackMm = 0.1;

[[nodiscard]] inline double centres_squared(const BasePose& a, const BasePose& b) noexcept {
    const double dx = static_cast<double>(a.position.x) - static_cast<double>(b.position.x);
    const double dy = static_cast<double>(a.position.y) - static_cast<double>(b.position.y);
    return dx * dx + dy * dy;
}
}  // namespace range_detail

// D-009 within, 01.04 edge to edge: within(base_distance(a, b), range_mm).
[[nodiscard]] inline bool bases_within(const BasePose& a, const BasePose& b, float range_mm) {
    const double d2 = range_detail::centres_squared(a, b);
    const double far = static_cast<double>(range_mm) + static_cast<double>(circumscribed_radius(a.base)) +
                       static_cast<double>(circumscribed_radius(b.base)) + range_detail::kSlackMm;
    if (far > 0.0 && d2 > far * far) return false;
    const double near = static_cast<double>(range_mm) + static_cast<double>(inscribed_radius(a.base)) +
                        static_cast<double>(inscribed_radius(b.base)) - range_detail::kSlackMm;
    if (range_mm >= 0.0f && near > 0.0 && d2 < near * near) return true;
    return within(base_distance(a, b), range_mm);
}

// Whether base_distance(a, b) is surely more than `best`, so that it can't be the least of several distances.
[[nodiscard]] inline bool surely_farther(const BasePose& a, const BasePose& b, float best) {
    if (a.base.shape == BaseShape::Round && b.base.shape == BaseShape::Round) return false;  // as cheap to work out
    const double reach = static_cast<double>(best) + static_cast<double>(circumscribed_radius(a.base)) +
                         static_cast<double>(circumscribed_radius(b.base)) + range_detail::kSlackMm;
    return range_detail::centres_squared(a, b) > reach * reach;
}

}  // namespace wh40k::core
