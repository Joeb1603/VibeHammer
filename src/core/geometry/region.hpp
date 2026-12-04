#pragma once

// M118 (D-120): a region of the battlefield of any shape: a union of convex polygons (its parts) minus circles (its
// cut-outs), such as a deployment zone of a deployment map (Tipping Point's steps, Search and Destroy's quarter with a
// circle cut out). Pure geometry on terrain_shape's exact convex kernels; the state that holds regions is in
// core/state/deployment_map.hpp and the queries that read them in core/state/battlefield_roles.hpp.
//
// A region is held twice, as disjoint convex pieces:
// - `inside`: pieces covering the region. A cut-out is taken as a polygon circumscribed about its circle, with so many
//   sides that it stays within EPS_MM/2 of the circle (D-120, own decision): near a cut-out's arc "within" and distances
//   are measured to that polygon, at most EPS_MM/2 from the arc. The pieces next to an arc are kept small (a band
//   between the arc and a coarse 16-gon round it), so the queries' box pruning stays cheap.
// - `outside`: pieces covering the battlefield minus the parts, then each cut-out's circle exactly. A base is wholly
//   within the region when it is wholly on the battlefield and overlaps no outside piece by more than EPS_MM (the
//   tolerance of D-009's rectangles, side by side): exact, the circles included.
//
// Deterministic: every piece comes from + - * / on the inputs and oval_detail's polynomial sine and cosine.

#include <span>
#include <vector>

#include "core/geometry/pose.hpp"
#include "core/geometry/primitives.hpp"
#include "core/geometry/terrain_shape.hpp"

namespace wh40k::core {

struct RegionGeometry {
    std::vector<TerrainShape> inside;   // disjoint convex polygons covering the region
    std::vector<Rect> inside_bounds;    // each inside piece's box
    std::vector<TerrainShape> outside;  // convex polygons covering the battlefield minus the parts, then the circles
    std::vector<Rect> outside_bounds;   // each outside piece's box
    Rect bounds;                        // the box round the inside pieces
    Rect field;                         // the battlefield
};

// The region: the union of `parts` (convex polygons) minus `cutouts` (circles), on the battlefield `field`.
[[nodiscard]] RegionGeometry build_region(std::span<const TerrainShape> parts, std::span<const TerrainShape> cutouts,
                                          const Rect& field);

// ---- D-009 for a base ----
// Within: some part of the base is within EPS_MM of the region.
[[nodiscard]] bool region_within(const RegionGeometry& region, const BasePose& pose);
// Wholly within: the base is wholly on the battlefield and overlaps no outside piece by more than EPS_MM.
[[nodiscard]] bool region_wholly_within(const RegionGeometry& region, const BasePose& pose);
// The distance from the base to the region (0 when they meet).
[[nodiscard]] float region_distance(const RegionGeometry& region, const BasePose& pose);

// ---- D-009 for a shape (a terrain area, an objective) ----
[[nodiscard]] bool region_within(const RegionGeometry& region, const TerrainShape& shape);
[[nodiscard]] bool region_wholly_within(const RegionGeometry& region, const TerrainShape& shape);
[[nodiscard]] float region_distance(const RegionGeometry& region, const TerrainShape& shape);

// The signed distance between two convex shapes (the gap, or minus the penetration depth).
[[nodiscard]] float shapes_signed_distance(const TerrainShape& a, const TerrainShape& b);

// The area of the region's inside pieces (mm^2).
[[nodiscard]] double region_area(const RegionGeometry& region);

namespace region_detail {
// A convex counter-clockwise polygon `a` minus a convex counter-clockwise polygon `b`: disjoint convex pieces
// covering a \ b (piece i lies beyond edge i of b and within edges 0 .. i-1). Pieces with no area are dropped.
[[nodiscard]] std::vector<std::vector<Position>> convex_difference(std::span<const Position> a,
                                                                   std::span<const Position> b);
// The convex counter-clockwise polygons `a` and `b` overlap with an area above `min_area_mm2`.
[[nodiscard]] bool convex_polygons_overlap(std::span<const Position> a, std::span<const Position> b,
                                           double min_area_mm2);
// The part of the convex counter-clockwise polygon `poly` on the left of the line from `a` to `b` (on it included);
// empty when nothing of it with an area is.
[[nodiscard]] std::vector<Position> clip_to_left(std::span<const Position> poly, const Position& a, const Position& b);
// The number of sides of a regular polygon circumscribed about a circle of radius `radius_mm` that stays within
// `tolerance_mm` of it.
[[nodiscard]] int circumscribed_sides(double radius_mm, double tolerance_mm);
}  // namespace region_detail

}  // namespace wh40k::core
