#include "normal/formation_shape.hpp"

#include <algorithm>
#include <cmath>

#include "bounds.hpp"

namespace wh40k::ai::normal {

namespace {
constexpr float kSlotGapMm = 0.5f;  // as movement.cpp's formations
constexpr double kMaxShare = 1.5;
}  // namespace

double line_share(const std::vector<core::Position>& positions, const std::vector<core::Base>& bases,
                  const core::Position& facing) {
    const std::size_t n = positions.size();
    if (n < kShapeMinModels || bases.size() != n) return 0.0;
    float cx = 0.0f;
    float cy = 0.0f;
    for (const core::Position& p : positions) {
        cx += p.x;
        cy += p.y;
    }
    cx /= static_cast<float>(n);
    cy /= static_cast<float>(n);
    float ax = facing.x - cx;
    float ay = facing.y - cy;
    const float al = std::sqrt(ax * ax + ay * ay);
    if (!(al > 1.0f)) return 0.0;
    ax /= al;
    ay /= al;
    float spacing = 0.0f;
    for (const core::Base& b : bases) spacing = std::max(spacing, 2.0f * avoid_radius_mm(b) + kSlotGapMm);
    // The models' own spacing along the frontage where they stand wider apart: the median distance to the nearest
    // other model beside it (its offset more across the line than along it), over the models with one; two ranks 2"
    // apart are still two ranks, two ranks closer to each other than their files are measured by their files, and a
    // model or two off on their own don't widen it.
    std::vector<float> nearest_beside;
    nearest_beside.reserve(n);
    for (std::size_t i = 0; i < n; ++i) {
        float nearest = -1.0f;
        for (std::size_t j = 0; j < n; ++j) {
            if (j == i) continue;
            const float dx = positions[j].x - positions[i].x;
            const float dy = positions[j].y - positions[i].y;
            const float lateral = std::fabs(dx * -ay + dy * ax);
            const float depth = std::fabs(dx * ax + dy * ay);
            if (lateral < depth) continue;
            const float d = std::sqrt(dx * dx + dy * dy);
            if (nearest < 0.0f || d < nearest) nearest = d;
        }
        if (nearest >= 0.0f) nearest_beside.push_back(nearest);
    }
    if (!nearest_beside.empty()) {
        std::sort(nearest_beside.begin(), nearest_beside.end());
        spacing = std::max(spacing, nearest_beside[(nearest_beside.size() - 1) / 2]);
    }
    float lo = 0.0f;
    float hi = 0.0f;
    for (std::size_t i = 0; i < n; ++i) {
        const float lateral = (positions[i].x - cx) * -ay + (positions[i].y - cy) * ax;
        lo = i == 0 ? lateral : std::min(lo, lateral);
        hi = i == 0 ? lateral : std::max(hi, lateral);
    }
    const double frontage = static_cast<double>(hi - lo);
    const double two = static_cast<double>((n + 1) / 2 - 1) * static_cast<double>(spacing);
    const double one = static_cast<double>(n - 1) * static_cast<double>(spacing);
    if (!(one > two)) return 0.0;
    return std::clamp((frontage - two) / (one - two), 0.0, kMaxShare);
}

}  // namespace wh40k::ai::normal
