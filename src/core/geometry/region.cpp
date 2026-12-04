#include "core/geometry/region.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

#include "core/geometry/distance.hpp"
#include "core/geometry/oval.hpp"
#include "core/geometry/units.hpp"

namespace wh40k::core {

using oval_detail::Vec;
using oval_detail::cross;
using oval_detail::length;
using oval_detail::to_vec;

namespace {

using Poly = std::vector<Vec>;

constexpr double kEps = static_cast<double>(EPS_MM);
// Pieces with less area are slivers left by clipping at a tangent or a shared vertex: dropped (mm^2).
constexpr double kMinPieceAreaMm2 = 1e-3;
// Consecutive vertices closer than this are one vertex (mm).
constexpr double kSameVertexMm = 1e-7;
// D-120: the coarse polygon round a cut-out: 16 sides, its apothem 1 mm beyond the circle, so it holds the fine
// circumscribed polygon (within EPS_MM/2 of the circle) with room to spare.
constexpr int kCoarseSides = 16;
constexpr double kCoarseMarginMm = 1.0;
// Boxes are grown by this much before pruning, so float rounding can never skip a piece that really touches.
constexpr float kPadMm = 0.1f;

double doubled_area(const Poly& p) {
    double a = 0.0;
    for (std::size_t i = 0; i < p.size(); ++i) a += cross(p[i], p[(i + 1) % p.size()]);
    return a;
}

// The part of `poly` where cross(d, p - o) >= 0 (Sutherland-Hodgman against one half-plane).
Poly clip(const Poly& poly, Vec o, Vec d) {
    Poly out;
    const std::size_t n = poly.size();
    if (n == 0) return out;
    out.reserve(n + 1);
    for (std::size_t i = 0; i < n; ++i) {
        const Vec cur = poly[i];
        const Vec nxt = poly[(i + 1) % n];
        const double fc = cross(d, cur - o);
        const double fn = cross(d, nxt - o);
        if (fc >= 0.0) out.push_back(cur);
        if ((fc > 0.0 && fn < 0.0) || (fc < 0.0 && fn > 0.0)) {
            const double t = fc / (fc - fn);
            out.push_back(cur + (nxt - cur) * t);
        }
    }
    return out;
}

// Inside the edge from a to b of a counter-clockwise polygon (its left side).
Poly keep_inside(const Poly& poly, Vec a, Vec b) { return clip(poly, a, b - a); }
// Beyond it (its right side).
Poly keep_outside(const Poly& poly, Vec a, Vec b) { return clip(poly, a, a - b); }

// Consecutive repeated vertices removed; empty when fewer than 3 are left or the area is a sliver's.
Poly cleaned(const Poly& poly) {
    Poly out;
    for (const Vec& v : poly) {
        if (!out.empty() && length(v - out.back()) < kSameVertexMm) continue;
        out.push_back(v);
    }
    while (out.size() > 1 && length(out.front() - out.back()) < kSameVertexMm) out.pop_back();
    if (out.size() < 3 || 0.5 * doubled_area(out) < kMinPieceAreaMm2) return {};
    return out;
}

Poly to_poly(std::span<const Position> v) {
    Poly p;
    p.reserve(v.size());
    for (const Position& q : v) p.push_back(to_vec(q));
    return p;
}

// The polygon in float mm, repeated vertices (after rounding) removed; nullopt-like empty when it degenerates.
std::vector<Position> to_positions(const Poly& p) {
    std::vector<Position> out;
    out.reserve(p.size());
    for (const Vec& v : p) {
        const Position q{static_cast<float>(v.x), static_cast<float>(v.y), 0.0f};
        if (!out.empty() && out.back() == q) continue;
        out.push_back(q);
    }
    while (out.size() > 1 && out.front() == out.back()) out.pop_back();
    if (out.size() < 3 || 0.5 * polygon_doubled_area(out) < kMinPieceAreaMm2) return {};
    return out;
}

std::vector<Poly> difference(const Poly& a, const Poly& b) {
    std::vector<Poly> out;
    const std::size_t n = b.size();
    for (std::size_t i = 0; i < n; ++i) {
        Poly piece = keep_outside(a, b[i], b[(i + 1) % n]);
        for (std::size_t j = 0; j < i && !piece.empty(); ++j) piece = keep_inside(piece, b[j], b[(j + 1) % n]);
        piece = cleaned(piece);
        if (!piece.empty()) out.push_back(std::move(piece));
    }
    return out;
}

// A regular polygon round centre c: `sides` vertices at `radius`, the first at `start_deg` (counter-clockwise).
Poly regular_polygon(Vec c, double radius, int sides, double start_deg) {
    Poly p;
    p.reserve(static_cast<std::size_t>(sides));
    for (int k = 0; k < sides; ++k) {
        double s = 0.0;
        double co = 0.0;
        oval_detail::sin_cos_deg(start_deg + 360.0 * static_cast<double>(k) / static_cast<double>(sides), s, co);
        p.push_back(Vec{c.x + radius * co, c.y + radius * s});
    }
    return p;
}

// The radius of a regular polygon's vertices with apothem `apothem` and `sides` sides.
double vertex_radius(double apothem, int sides) {
    double s = 0.0;
    double c = 0.0;
    oval_detail::sin_cos_deg(180.0 / static_cast<double>(sides), s, c);
    return apothem / c;
}

struct Box {
    double min_x = 0.0;
    double min_y = 0.0;
    double max_x = 0.0;
    double max_y = 0.0;
};

Box box_of(const Poly& p) {
    Box b{p[0].x, p[0].y, p[0].x, p[0].y};
    for (const Vec& v : p) {
        b.min_x = std::min(b.min_x, v.x);
        b.min_y = std::min(b.min_y, v.y);
        b.max_x = std::max(b.max_x, v.x);
        b.max_y = std::max(b.max_y, v.y);
    }
    return b;
}

bool boxes_meet(const Box& a, const Box& b) {
    return a.min_x <= b.max_x && b.min_x <= a.max_x && a.min_y <= b.max_y && b.min_y <= a.max_y;
}

// `pieces` minus the cut-out circle (centre c, radius r), taken as its circumscribed polygon within EPS_MM/2: each piece
// meeting the coarse 16-gon H round the circle becomes its part beyond H, and the band of it between H and the fine
// polygon, cut along the rays from c through the fine polygon's vertices into small convex pieces.
std::vector<Poly> minus_cutout(const std::vector<Poly>& pieces, Vec c, double r) {
    const int n = region_detail::circumscribed_sides(r, 0.5 * kEps);
    const Poly fine = regular_polygon(c, vertex_radius(r, n), n, 0.0);
    const double coarse_apothem = r + kCoarseMarginMm;
    const double coarse_radius = vertex_radius(coarse_apothem, kCoarseSides);
    const Poly coarse = regular_polygon(c, coarse_radius, kCoarseSides, 0.0);
    const Box coarse_box = box_of(coarse);
    std::vector<Poly> out;
    for (const Poly& p : pieces) {
        if (!boxes_meet(box_of(p), coarse_box)) {
            out.push_back(p);
            continue;
        }
        for (Poly& q : difference(p, coarse)) out.push_back(std::move(q));
        Poly near = p;
        for (std::size_t j = 0; j < coarse.size() && !near.empty(); ++j) {
            near = keep_inside(near, coarse[j], coarse[(j + 1) % coarse.size()]);
        }
        near = cleaned(near);
        if (near.empty()) continue;
        const Box near_box = box_of(near);
        for (int k = 0; k < n; ++k) {
            const Vec a = fine[static_cast<std::size_t>(k)];
            const Vec b = fine[static_cast<std::size_t>((k + 1) % n)];
            // The cone's part out to the coarse polygon's corners: its box, to skip the cones far from `near`.
            const Vec ra = c + (a - c) * (coarse_radius / length(a - c));
            const Vec rb = c + (b - c) * (coarse_radius / length(b - c));
            if (!boxes_meet(box_of(Poly{a, b, rb, ra}), near_box)) continue;
            Poly q = clip(near, c, a - c);  // counter-clockwise of the ray c -> a: cross(a - c, p - c) >= 0
            q = clip(q, c, c - b);          // clockwise of the ray c -> b: cross(b - c, p - c) <= 0
            q = keep_outside(q, a, b);      // beyond the fine polygon's edge a -> b
            q = cleaned(q);
            if (!q.empty()) out.push_back(std::move(q));
        }
    }
    return out;
}

Rect rect_of(const TerrainShape& s) { return shape_bounds(s); }

Rect grown(const Rect& r, float by) { return Rect{r.min_x - by, r.min_y - by, r.max_x + by, r.max_y + by}; }

bool rects_meet(const Rect& a, const Rect& b) {
    return a.min_x <= b.max_x && b.min_x <= a.max_x && a.min_y <= b.max_y && b.min_y <= a.max_y;
}

// The distance between two boxes (0 when they meet): a lower bound of the distance between what they hold.
float rect_gap(const Rect& a, const Rect& b) {
    const float dx = std::max({0.0f, a.min_x - b.max_x, b.min_x - a.max_x});
    const float dy = std::max({0.0f, a.min_y - b.max_y, b.min_y - a.max_y});
    return std::sqrt(dx * dx + dy * dy);
}

Rect pose_box(const BasePose& pose) {
    const BaseExtents e = base_extents(pose.base, pose.facing_deg);
    return Rect{pose.position.x - e.half_x_mm, pose.position.y - e.half_y_mm, pose.position.x + e.half_x_mm,
                pose.position.y + e.half_y_mm};
}

}  // namespace

namespace region_detail {

std::vector<std::vector<Position>> convex_difference(std::span<const Position> a, std::span<const Position> b) {
    std::vector<std::vector<Position>> out;
    for (const Poly& p : difference(to_poly(a), to_poly(b))) {
        std::vector<Position> q = to_positions(p);
        if (!q.empty()) out.push_back(std::move(q));
    }
    return out;
}

bool convex_polygons_overlap(std::span<const Position> a, std::span<const Position> b, double min_area_mm2) {
    Poly p = to_poly(a);
    const Poly q = to_poly(b);
    for (std::size_t j = 0; j < q.size() && !p.empty(); ++j) p = keep_inside(p, q[j], q[(j + 1) % q.size()]);
    return p.size() >= 3 && 0.5 * doubled_area(p) > min_area_mm2;
}

std::vector<Position> clip_to_left(std::span<const Position> poly, const Position& a, const Position& b) {
    return to_positions(cleaned(keep_inside(to_poly(poly), to_vec(a), to_vec(b))));
}

int circumscribed_sides(double radius_mm, double tolerance_mm) {
    for (int n = 8;; n *= 2) {
        if (vertex_radius(radius_mm, n) - radius_mm <= tolerance_mm) {
            // The fewest sides between n / 2 and n that hold the tolerance.
            int lo = n / 2;
            int hi = n;
            while (hi - lo > 1) {
                const int mid = (lo + hi) / 2;
                if (vertex_radius(radius_mm, mid) - radius_mm <= tolerance_mm) {
                    hi = mid;
                } else {
                    lo = mid;
                }
            }
            return std::max(8, hi);
        }
        if (n > (1 << 20)) return n;
    }
}

}  // namespace region_detail

RegionGeometry build_region(std::span<const TerrainShape> parts, std::span<const TerrainShape> cutouts,
                            const Rect& field) {
    RegionGeometry g;
    g.field = field;
    std::vector<Poly> inside;
    for (const TerrainShape& p : parts) inside.push_back(to_poly(p.vertices));
    for (const TerrainShape& c : cutouts) inside = minus_cutout(inside, to_vec(c.centre), 0.5 * static_cast<double>(c.diameter_mm));
    std::vector<Poly> outside{Poly{Vec{field.min_x, field.min_y}, Vec{field.max_x, field.min_y},
                                   Vec{field.max_x, field.max_y}, Vec{field.min_x, field.max_y}}};
    for (const TerrainShape& p : parts) {
        const Poly part = to_poly(p.vertices);
        std::vector<Poly> next;
        for (const Poly& o : outside) {
            for (Poly& q : difference(o, part)) next.push_back(std::move(q));
        }
        outside = std::move(next);
    }
    for (const Poly& p : inside) {
        std::vector<Position> q = to_positions(p);
        if (q.empty()) continue;
        g.inside.push_back(polygon_shape(std::move(q)));
        g.inside_bounds.push_back(rect_of(g.inside.back()));
    }
    for (const Poly& p : outside) {
        std::vector<Position> q = to_positions(p);
        if (q.empty()) continue;
        g.outside.push_back(polygon_shape(std::move(q)));
        g.outside_bounds.push_back(rect_of(g.outside.back()));
    }
    for (const TerrainShape& c : cutouts) {
        g.outside.push_back(circle_shape(c.centre, c.diameter_mm));
        g.outside_bounds.push_back(rect_of(g.outside.back()));
    }
    if (!g.inside_bounds.empty()) {
        g.bounds = g.inside_bounds.front();
        for (const Rect& r : g.inside_bounds) {
            g.bounds.min_x = std::min(g.bounds.min_x, r.min_x);
            g.bounds.min_y = std::min(g.bounds.min_y, r.min_y);
            g.bounds.max_x = std::max(g.bounds.max_x, r.max_x);
            g.bounds.max_y = std::max(g.bounds.max_y, r.max_y);
        }
    }
    return g;
}

bool region_within(const RegionGeometry& region, const BasePose& pose) {
    const Rect box = grown(pose_box(pose), EPS_MM + kPadMm);
    for (std::size_t i = 0; i < region.inside.size(); ++i) {
        if (!rects_meet(box, region.inside_bounds[i])) continue;
        if (within_shape(pose, region.inside[i])) return true;
    }
    return false;
}

bool region_wholly_within(const RegionGeometry& region, const BasePose& pose) {
    if (!wholly_within(region.field, pose)) return false;
    const Rect box = grown(pose_box(pose), kPadMm);
    for (std::size_t i = 0; i < region.outside.size(); ++i) {
        if (!rects_meet(box, region.outside_bounds[i])) continue;
        if (overlaps_shape(pose, region.outside[i])) return false;
    }
    return true;
}

float region_distance(const RegionGeometry& region, const BasePose& pose) {
    const Rect box = pose_box(pose);
    float best = std::numeric_limits<float>::infinity();
    for (std::size_t i = 0; i < region.inside.size(); ++i) {
        if (rect_gap(box, region.inside_bounds[i]) - kPadMm >= best) continue;
        best = std::min(best, std::max(0.0f, shape_signed_distance(pose, region.inside[i])));
        if (best <= 0.0f) return 0.0f;
    }
    return best;
}

float shapes_signed_distance(const TerrainShape& a, const TerrainShape& b) {
    if (a.is_circle() && b.is_circle()) {
        return static_cast<float>(length(to_vec(a.centre) - to_vec(b.centre)) - 0.5 * static_cast<double>(a.diameter_mm) -
                                  0.5 * static_cast<double>(b.diameter_mm));
    }
    if (a.is_circle()) {
        return static_cast<float>(point_shape_signed_distance(to_vec(a.centre), b) - 0.5 * static_cast<double>(a.diameter_mm));
    }
    if (b.is_circle()) {
        return static_cast<float>(point_shape_signed_distance(to_vec(b.centre), a) - 0.5 * static_cast<double>(b.diameter_mm));
    }
    const terrain_detail::PolygonConvex pa = terrain_detail::polygon_convex(a);
    const terrain_detail::PolygonConvex pb = terrain_detail::polygon_convex(b);
    return static_cast<float>(oval_detail::convex_signed_distance(pa.convex(), pb.convex()).value);
}

bool region_within(const RegionGeometry& region, const TerrainShape& shape) {
    const Rect box = grown(shape_bounds(shape), EPS_MM + kPadMm);
    for (std::size_t i = 0; i < region.inside.size(); ++i) {
        if (!rects_meet(box, region.inside_bounds[i])) continue;
        if (shapes_signed_distance(shape, region.inside[i]) <= EPS_MM) return true;
    }
    return false;
}

bool region_wholly_within(const RegionGeometry& region, const TerrainShape& shape) {
    if (!shape_wholly_within(shape, region.field)) return false;
    const Rect box = grown(shape_bounds(shape), kPadMm);
    for (std::size_t i = 0; i < region.outside.size(); ++i) {
        if (!rects_meet(box, region.outside_bounds[i])) continue;
        if (shapes_signed_distance(shape, region.outside[i]) < -EPS_MM) return false;
    }
    return true;
}

float region_distance(const RegionGeometry& region, const TerrainShape& shape) {
    const Rect box = shape_bounds(shape);
    float best = std::numeric_limits<float>::infinity();
    for (std::size_t i = 0; i < region.inside.size(); ++i) {
        if (rect_gap(box, region.inside_bounds[i]) - kPadMm >= best) continue;
        best = std::min(best, std::max(0.0f, shapes_signed_distance(shape, region.inside[i])));
        if (best <= 0.0f) return 0.0f;
    }
    return best;
}

double region_area(const RegionGeometry& region) {
    double a = 0.0;
    for (const TerrainShape& p : region.inside) a += 0.5 * polygon_doubled_area(p.vertices);
    return a;
}

}  // namespace wh40k::core
