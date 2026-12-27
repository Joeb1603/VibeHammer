#include "reach_area.hpp"

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <limits>
#include <optional>
#include <utility>
#include <vector>

#include "base_shape.hpp"
#include "core/geometry/distance.hpp"
#include "core/geometry/oval.hpp"

namespace wh40k::client {

namespace {

using Interval = std::pair<float, float>;

core::ReachCircle shifted(core::ReachCircle c, float dx, float dy) {
    c.centre.x += dx;
    c.centre.y += dy;
    return c;
}

// The chord of circle `c` on line `y`, if it crosses it.
std::optional<Interval> chord(const core::ReachCircle& c, float y) {
    const float dy = y - c.centre.y;
    const float k2 = c.radius_mm * c.radius_mm - dy * dy;
    if (k2 <= 0.0f) return std::nullopt;
    const float k = std::sqrt(k2);
    return Interval{c.centre.x - k, c.centre.x + k};
}

// `parts` minus [a, b].
void subtract(std::vector<Interval>& parts, float a, float b) {
    std::vector<Interval> out;
    for (const Interval& p : parts) {
        if (b <= p.first || a >= p.second) {
            out.push_back(p);
            continue;
        }
        if (a > p.first) out.emplace_back(p.first, a);
        if (b < p.second) out.emplace_back(b, p.second);
    }
    parts = std::move(out);
}

// `parts` intersected with the union of `others` (each sorted or not).
void intersect_union(std::vector<Interval>& parts, std::vector<Interval> others) {
    std::sort(others.begin(), others.end());
    std::vector<Interval> merged;
    for (const Interval& o : others) {
        if (!merged.empty() && o.first <= merged.back().second) {
            merged.back().second = std::max(merged.back().second, o.second);
        } else {
            merged.push_back(o);
        }
    }
    std::vector<Interval> out;
    for (const Interval& p : parts) {
        for (const Interval& m : merged) {
            const float a = std::max(p.first, m.first);
            const float b = std::min(p.second, m.second);
            if (a < b) out.emplace_back(a, b);
        }
    }
    std::sort(out.begin(), out.end());
    parts = std::move(out);
}

// The part of line `y` in shadow `s`: the disc's chord, and (when `from` is outside the disc) the wedge
// between the tangents from `from`, beyond the chord through the tangent points: a straight line from
// `from` to a point there crosses that chord, which is inside the disc. A point in the wedge before that
// chord and outside the disc is reached before the line meets the disc.
std::vector<Interval> shadow_on_row(const Shadow& s, float y) {
    std::vector<Interval> out;
    if (const auto ch = chord(s.disc, y)) out.push_back(*ch);
    const float ux0 = s.disc.centre.x - s.from.x;
    const float uy0 = s.disc.centre.y - s.from.y;
    const float d = std::hypot(ux0, uy0);
    const float r = s.disc.radius_mm;
    if (!(r > 0.0f)) return out;
    if (d <= r) {  // starting inside the disc: every line from here touches it
        out.push_back(Interval{-std::numeric_limits<float>::max(), std::numeric_limits<float>::max()});
        return out;
    }
    const float ux = ux0 / d;
    const float uy = uy0 / d;
    const float sin_a = r / d;
    const float cos_a = std::sqrt(1.0f - sin_a * sin_a);
    // Tangent directions: u turned by +a and -a.
    const float t1x = ux * cos_a - uy * sin_a, t1y = ux * sin_a + uy * cos_a;
    const float t2x = ux * cos_a + uy * sin_a, t2y = -ux * sin_a + uy * cos_a;
    const float chord_at = (d * d - r * r) / d;  // distance along u from `from` to the tangent chord
    // Each condition is a*x + b*y + c >= 0 at (x, y), with v = p - from.
    struct HalfPlane {
        float a, b, c;
    };
    const float fx = s.from.x, fy = s.from.y;
    const HalfPlane planes[] = {
        // u's side of t1: cross(t1, v) <= 0  ->  -t1x*vy + t1y*vx >= 0
        {t1y, -t1x, -t1y * fx + t1x * fy},
        // u's side of t2: cross(t2, v) >= 0  ->  t2x*vy - t2y*vx >= 0
        {-t2y, t2x, t2y * fx - t2x * fy},
        // beyond the chord: dot(v, u) >= chord_at
        {ux, uy, -ux * fx - uy * fy - chord_at},
    };
    float lo = -std::numeric_limits<float>::max();
    float hi = std::numeric_limits<float>::max();
    for (const HalfPlane& h : planes) {
        const float rest = h.b * y + h.c;  // a*x + rest >= 0
        if (std::fabs(h.a) < 1e-9f) {
            if (rest < 0.0f) return out;  // no x on this row
            continue;
        }
        const float x = -rest / h.a;
        if (h.a > 0.0f) {
            lo = std::max(lo, x);
        } else {
            hi = std::min(hi, x);
        }
    }
    if (lo < hi) out.push_back(Interval{lo, hi});
    return out;
}

Shadow shifted(Shadow s, float dx, float dy) {
    s.from.x += dx;
    s.from.y += dy;
    s.disc = shifted(s.disc, dx, dy);
    return s;
}

core::Rect intersect(const core::Rect& a, const core::Rect& b) {
    return core::Rect{std::max(a.min_x, b.min_x), std::max(a.min_y, b.min_y), std::min(a.max_x, b.max_x),
                      std::min(a.max_y, b.max_y)};
}

// ---- D-074 part 3 (M66): shapes ----

// The discs that bound a shape (core::reach_shape_inner_radius_mm / _outer_radius_mm) decide a point only beyond this
// margin; nearer them core's exact test decides (far above the kernel's rounding).
constexpr float kDiscMarginMm = 0.001f;

const std::vector<core::ReachShape> kNoShapes;

core::ReachShape shifted(core::ReachShape s, float dx, float dy) {
    s.obstacle.position.x += dx;
    s.obstacle.position.y += dy;
    return s;
}

ShapeShadow shifted(ShapeShadow s, float dx, float dy) {
    s.from.x += dx;
    s.from.y += dy;
    s.shape = shifted(s.shape, dx, dy);
    return s;
}

// `region`'s groups and their shapes, kept in step: inside_any_shapes empty or one group per inside_any group (and
// M129's inside_any_terrain the same way).
void add_group(ReachRegion& region, std::vector<core::ReachCircle> circles, std::vector<core::ReachShape> shapes,
               std::vector<core::ReachTerrain> terrain) {
    const std::size_t before = region.inside_any.size();
    region.inside_any.push_back(std::move(circles));
    if (!shapes.empty() || !region.inside_any_shapes.empty()) {
        region.inside_any_shapes.resize(before);
        region.inside_any_shapes.push_back(std::move(shapes));
    }
    if (!terrain.empty() || !region.inside_any_terrain.empty()) {
        region.inside_any_terrain.resize(before);
        region.inside_any_terrain.push_back(std::move(terrain));
    }
}

// The convex set {x : holds(x)} on a line within [lo, hi], given the part [in_lo, in_hi] known to be inside it: its
// ends, each the midpoint of a bisection down to `tol` (an end of [lo, hi] that holds is that end).
template <typename Holds>
Interval convex_ends(const Holds& holds, float lo, float hi, float in_lo, float in_hi, float tol) {
    Interval out{lo, hi};
    if (!holds(lo)) {
        float a = lo;     // outside
        float b = in_lo;  // inside
        for (int i = 0; i < 64 && b - a > tol; ++i) {
            const float m = 0.5f * (a + b);
            if (holds(m)) {
                b = m;
            } else {
                a = m;
            }
        }
        out.first = 0.5f * (a + b);
    }
    if (!holds(hi)) {
        float c = in_hi;  // inside
        float d = hi;     // outside
        for (int i = 0; i < 64 && d - c > tol; ++i) {
            const float m = 0.5f * (c + d);
            if (holds(m)) {
                c = m;
            } else {
                d = m;
            }
        }
        out.second = 0.5f * (c + d);
    }
    return out;
}

// A convex set the rows meet in one interval: a ReachShape (D-074 part 3) or, M88, a ReachTerrain. The same
// arithmetic for both, so the shapes' rows are as before.
struct ShapeSet {
    const core::ReachShape& s;
    [[nodiscard]] core::Position centre() const { return s.obstacle.position; }
    [[nodiscard]] float outer() const { return core::reach_shape_outer_radius_mm(s); }
    [[nodiscard]] float inner() const { return core::reach_shape_inner_radius_mm(s); }
    [[nodiscard]] bool holds(const core::Position& p) const { return shape_holds(s, p); }
    [[nodiscard]] float signed_at(const core::Position& p) const {
        return core::signed_base_distance(core::BasePose{p, s.mover_base, s.mover_facing_deg}, s.obstacle);
    }
};

struct TerrainSet {
    const core::ReachTerrain& t;
    [[nodiscard]] core::Position centre() const { return core::reach_terrain_centre(t); }
    [[nodiscard]] float outer() const { return core::reach_terrain_outer_radius_mm(t); }
    [[nodiscard]] float inner() const { return core::reach_terrain_inner_radius_mm(t); }
    [[nodiscard]] bool holds(const core::Position& p) const { return terrain_holds(t, p); }
    [[nodiscard]] float signed_at(const core::Position& p) const {
        const core::Position c{p.x - t.offset.x, p.y - t.offset.y, 0.0f};
        return core::shape_signed_distance(core::BasePose{c, t.mover_base, t.mover_facing_deg}, t.shape);
    }
};

// The part of row `y` (within [x0, x1]) in `shape`: one interval or none (the shape is convex).
template <typename Set>
std::optional<Interval> set_on_row(const Set& shape, float y, float x0, float x1, float tol) {
    const float outer = shape.outer() + 1.0f;
    const core::Position c = shape.centre();
    const float dy = y - c.y;
    if (!(outer > 0.0f) || std::fabs(dy) >= outer) return std::nullopt;
    const float ko = std::sqrt(outer * outer - dy * dy);
    const float lo = std::max(x0, c.x - ko);
    const float hi = std::min(x1, c.x + ko);
    if (!(lo < hi)) return std::nullopt;
    const auto holds = [&](float x) { return shape.holds(core::Position{x, y, 0.0f}); };
    const float inner = shape.inner() - 2.0f * kDiscMarginMm;
    float in_lo = 0.0f;
    float in_hi = 0.0f;
    if (inner > 0.0f && std::fabs(dy) < inner) {
        const float ki = std::sqrt(inner * inner - dy * dy);
        in_lo = c.x - ki;
        in_hi = c.x + ki;
    } else {
        // The signed distance is convex along the row: its least value, by golden section.
        const auto f = [&](float x) { return shape.signed_at(core::Position{x, y, 0.0f}); };
        constexpr float kGolden = 0.6180339887f;
        float a = c.x - ko;
        float b = c.x + ko;
        float p = b - kGolden * (b - a);
        float q = a + kGolden * (b - a);
        float fp = f(p);
        float fq = f(q);
        for (int i = 0; i < 40 && b - a > tol * 0.25f; ++i) {
            if (fp < fq) {
                b = q;
                q = p;
                fq = fp;
                p = b - kGolden * (b - a);
                fp = f(p);
            } else {
                a = p;
                p = q;
                fp = fq;
                q = a + kGolden * (b - a);
                fq = f(q);
            }
        }
        const float best = fp < fq ? p : q;
        if (!holds(best)) return std::nullopt;
        in_lo = in_hi = best;
    }
    // Clip the inside interval to [lo, hi] (the row's part being worked on).
    if (in_hi < lo || in_lo > hi) {
        // The known inside part is off this part of the row; the set may still reach into it.
        if (in_hi < lo) {
            if (!holds(lo)) return std::nullopt;
            in_lo = in_hi = lo;
        } else {
            if (!holds(hi)) return std::nullopt;
            in_lo = in_hi = hi;
        }
    }
    in_lo = std::max(in_lo, lo);
    in_hi = std::min(in_hi, hi);
    return convex_ends(holds, lo, hi, in_lo, in_hi, tol);
}

std::optional<Interval> shape_on_row(const core::ReachShape& shape, float y, float x0, float x1, float tol) {
    return set_on_row(ShapeSet{shape}, y, x0, x1, tol);
}

std::optional<Interval> terrain_on_row(const core::ReachTerrain& terrain, float y, float x0, float x1, float tol) {
    return set_on_row(TerrainSet{terrain}, y, x0, x1, tol);
}

// The hull of shadow_on_row's pieces (the disc's shadow on the row is one interval), within [x0, x1].
std::optional<Interval> disc_shadow_on_row(const core::Position& from, const core::Position& centre, float radius, float y,
                                           float x0, float x1) {
    if (!(radius > 0.0f)) return std::nullopt;
    const std::vector<Interval> pieces = shadow_on_row(Shadow{from, core::ReachCircle{centre, radius, false, {}}}, y);
    if (pieces.empty()) return std::nullopt;
    float lo = std::numeric_limits<float>::max();
    float hi = -std::numeric_limits<float>::max();
    for (const Interval& i : pieces) {
        lo = std::min(lo, i.first);
        hi = std::max(hi, i.second);
    }
    lo = std::max(lo, x0);
    hi = std::min(hi, x1);
    if (!(lo < hi)) return std::nullopt;
    return Interval{lo, hi};
}

// A shadow (D-044) of a ShapeSet or TerrainSet: `from`, its set and the shadow's own test.
struct ShapeShadowSet {
    const ShapeShadow& s;
    [[nodiscard]] core::Position from() const { return s.from; }
    [[nodiscard]] ShapeSet set() const { return ShapeSet{s.shape}; }
    [[nodiscard]] bool holds(const core::Position& p) const { return shadow_holds(s, p); }
};

struct TerrainShadowSet {
    const TerrainShadow& s;
    [[nodiscard]] core::Position from() const { return s.from; }
    [[nodiscard]] TerrainSet set() const { return TerrainSet{s.terrain}; }
    [[nodiscard]] bool holds(const core::Position& p) const { return terrain_shadow_holds(s, p); }
};

// The part of row `y` (within [x0, x1]) in a shape's shadow: one interval or none (the shadow is convex).
template <typename ShadowSet>
std::optional<Interval> set_shadow_on_row(const ShadowSet& s, float y, float x0, float x1, float tol) {
    const auto set = s.set();
    const core::Position from = s.from();
    const core::Position c = set.centre();
    const float outer = set.outer() + 1.0f;
    const std::optional<Interval> bracket = disc_shadow_on_row(from, c, outer, y, x0, x1);
    if (!bracket) return std::nullopt;
    const float lo = bracket->first;
    const float hi = bracket->second;
    const auto holds = [&](float x) { return s.holds(core::Position{x, y, 0.0f}); };
    std::optional<Interval> known;
    const float inner = set.inner() - 2.0f * kDiscMarginMm;
    if (inner > 0.0f) {
        if (core::centre_distance(from, c) < inner) return Interval{lo, hi};  // every line from there meets it
        known = disc_shadow_on_row(from, c, inner, y, lo, hi);
    }
    if (!known) {
        // Beyond the centre, on the line from `from` through it: in the shadow (the centre is in the shape).
        const float ry = c.y - from.y;
        if (std::fabs(ry) > 1e-6f) {
            const float t = (y - from.y) / ry;
            const float x = from.x + t * (c.x - from.x);
            if (t >= 1.0f && x >= lo && x <= hi && holds(x)) known = Interval{x, x};
        }
    }
    if (!known) {
        // Samples across the bracket (at most 1024).
        const float width = hi - lo;
        const int n = std::clamp(static_cast<int>(std::ceil(width / tol)), 2, 1024);
        for (int i = 0; i <= n && !known; ++i) {
            const float x = lo + width * static_cast<float>(i) / static_cast<float>(n);
            if (holds(x)) known = Interval{x, x};
        }
    }
    if (!known) return std::nullopt;
    const float in_lo = std::max(known->first, lo);
    const float in_hi = std::min(known->second, hi);
    return convex_ends(holds, lo, hi, in_lo, in_hi, tol);
}

std::optional<Interval> shape_shadow_on_row(const ShapeShadow& s, float y, float x0, float x1, float tol) {
    return set_shadow_on_row(ShapeShadowSet{s}, y, x0, x1, tol);
}

std::optional<Interval> terrain_shadow_on_row(const TerrainShadow& s, float y, float x0, float x1, float tol) {
    return set_shadow_on_row(TerrainShadowSet{s}, y, x0, x1, tol);
}

core::ReachTerrain shifted(core::ReachTerrain t, float dx, float dy) {
    t.offset.x += dx;
    t.offset.y += dy;
    return t;
}

TerrainShadow shifted(TerrainShadow s, float dx, float dy) {
    s.from.x += dx;
    s.from.y += dy;
    s.terrain = shifted(s.terrain, dx, dy);
    return s;
}

// ---- D-190 part 27: the outlines ----

using core::oval_detail::Vec;

// A base's half axes at its facing, for its support points.
struct Axes {
    double a = 0.0;  // along u (the length)
    double b = 0.0;  // along v (the width)
    Vec u;
    Vec v;
    Axes(const core::Base& base, float facing_deg)
        : a(0.5 * static_cast<double>(base.shape == core::BaseShape::Round ? base.diameter_mm : base.length_mm)),
          b(0.5 * static_cast<double>(base.diameter_mm)) {
        const BaseAxes axes = base_axes(facing_deg);
        u = Vec{axes.ux, axes.uy};
        v = Vec{axes.vx, axes.vy};
    }
    // The point of the base (centred on the origin) furthest along the unit vector `n`.
    [[nodiscard]] Vec support(Vec n) const {
        const double p = a * dot(n, u);
        const double q = b * dot(n, v);
        const double l = std::sqrt(p * p + q * q);
        return l > 0.0 ? u * (a * p / l) + v * (b * q / l) : Vec{};
    }
    [[nodiscard]] double least_curvature_radius() const {
        const double longer = std::max(a, b);
        const double shorter = std::min(a, b);
        return longer > 0.0 ? shorter * shorter / longer : 0.0;
    }
};

template <typename Support>
std::vector<Vec> outline_of(const Support& support, double least_radius, double threshold) {
    if (!(threshold > -0.5 * least_radius)) return {};
    std::vector<Vec> out;
    out.reserve(static_cast<std::size_t>(kOutlineSteps));
    static const std::vector<Vec> normals = [] {
        std::vector<Vec> made;
        for (int k = 0; k < kOutlineSteps; ++k) {
            double s = 0.0;
            double c = 1.0;
            core::oval_detail::sin_cos_deg(360.0 * static_cast<double>(k) / kOutlineSteps, s, c);
            made.push_back(Vec{c, s});
        }
        return made;
    }();
    for (const Vec& n : normals) {
        out.push_back(support(n) + n * threshold);
    }
    return out;
}

// The part of row `y` in a reach_outline. Its points come by normal from +x counter-clockwise, so the lowest is the one
// for -y (three quarters round) and the highest the one for +y (a quarter): from one to the other each side only climbs.
std::optional<Interval> outline_on_row(const std::vector<Vec>& outline, double y) {
    const int n = static_cast<int>(outline.size());
    const int top = n / 4;
    const int bottom = 3 * n / 4;
    const auto at = [&](int i) { return outline[static_cast<std::size_t>((i + n) % n)]; };
    if (!(at(bottom).y < y && y < at(top).y)) return std::nullopt;
    // Where the side from the lowest point (step 0) to the highest (step n / 2) crosses the row.
    const auto crossing = [&](int direction) {
        int lo = 0;      // at or below the row
        int hi = n / 2;  // above it
        while (hi - lo > 1) {
            const int mid = (lo + hi) / 2;
            (at(bottom + direction * mid).y <= y ? lo : hi) = mid;
        }
        const Vec p = at(bottom + direction * lo);
        const Vec q = at(bottom + direction * hi);
        return q.y > p.y ? p.x + (q.x - p.x) * ((y - p.y) / (q.y - p.y)) : p.x;
    };
    const double left = crossing(-1);
    const double right = crossing(1);
    if (!(left < right)) return std::nullopt;
    return Interval{static_cast<float>(left), static_cast<float>(right)};
}

// A shape's or feature's outline for the rows, and for a shadow (D-044) its tangents from `from`.
struct RowOutline {
    std::vector<Vec> points;  // empty: no closed form, the rows are found by bisection
    bool shadow = false;
    bool from_inside = false;  // the shadow is everything
    Vec from;
    Vec right;  // the tangent points: every point of the outline is left of from->right and right of from->left
    Vec left;

    explicit RowOutline(std::vector<Vec> outline) : points(std::move(outline)) {}
    RowOutline(std::vector<Vec> outline, const core::Position& start)
        : points(std::move(outline)), shadow(true), from(core::oval_detail::to_vec(start)) {
        if (points.empty()) return;
        from_inside = true;
        for (std::size_t i = 0; i < points.size() && from_inside; ++i) {
            const Vec next = points[i + 1 < points.size() ? i + 1 : 0];
            from_inside = cross(next - points[i], from - points[i]) >= 0.0;
        }
        // Seen from outside a convex set its points span less than half a turn, so the cross products order them.
        right = left = points.front();
        for (const Vec& p : points) {
            if (cross(right - from, p - from) < 0.0) right = p;
            if (cross(left - from, p - from) > 0.0) left = p;
        }
    }

    // The part of row `y` in the set (or its shadow), one interval.
    [[nodiscard]] std::optional<Interval> on_row(float row) const {
        constexpr float kFar = std::numeric_limits<float>::max();
        if (shadow && from_inside) return Interval{-kFar, kFar};
        const double y = static_cast<double>(row);
        std::optional<Interval> out = outline_on_row(points, y);
        if (!shadow) return out;
        // Beyond the chord between the tangent points (inside the set), between the tangents.
        double lo = -std::numeric_limits<double>::max();
        double hi = std::numeric_limits<double>::max();
        // cross(q - p, (x, y) - p) >= 0
        const auto left_of = [&](Vec p, Vec q) {
            const Vec d = q - p;
            const double rest = d.x * (y - p.y) + d.y * p.x;  // rest - d.y * x >= 0
            if (std::fabs(d.y) < 1e-12) {
                if (rest < 0.0) hi = -std::numeric_limits<double>::max();
            } else if (d.y > 0.0) {
                hi = std::min(hi, rest / d.y);
            } else {
                lo = std::max(lo, rest / d.y);
            }
        };
        left_of(from, right);
        left_of(left, from);
        left_of(left, right);
        if (!(lo < hi)) return out;
        const auto narrowed = [](double v) {
            return static_cast<float>(std::clamp(v, -static_cast<double>(kFar), static_cast<double>(kFar)));
        };
        const Interval wedge{narrowed(lo), narrowed(hi)};
        if (!out) return wedge;
        return Interval{std::min(out->first, wedge.first), std::max(out->second, wedge.second)};
    }
};

}  // namespace

std::vector<core::oval_detail::Vec> reach_outline(const core::ReachShape& shape, double threshold_mm) {
    const Axes mover(shape.mover_base, shape.mover_facing_deg);
    const Axes other(shape.obstacle.base, shape.obstacle.facing_deg);
    const Vec c = core::oval_detail::to_vec(shape.obstacle.position);
    return outline_of([&](Vec n) { return c + other.support(n) + mover.support(n); },
                      mover.least_curvature_radius() + other.least_curvature_radius(), threshold_mm);
}

std::vector<core::oval_detail::Vec> reach_outline(const core::ReachTerrain& terrain, double threshold_mm) {
    const Axes mover(terrain.mover_base, terrain.mover_facing_deg);
    const Vec offset = core::oval_detail::to_vec(terrain.offset);
    if (terrain.shape.is_circle()) {
        const double r = 0.5 * static_cast<double>(terrain.shape.diameter_mm);
        const Vec c = core::oval_detail::to_vec(terrain.shape.centre) + offset;
        return outline_of([&](Vec n) { return c + n * r + mover.support(n); }, r + mover.least_curvature_radius(),
                          threshold_mm);
    }
    if (terrain.shape.vertices.empty()) return {};
    return outline_of(
        [&](Vec n) {
            Vec best = core::oval_detail::to_vec(terrain.shape.vertices.front());
            for (const core::Position& p : terrain.shape.vertices) {
                const Vec v = core::oval_detail::to_vec(p);
                if (dot(v, n) > dot(best, n)) best = v;
            }
            return offset + best + mover.support(n);
        },
        mover.least_curvature_radius(), threshold_mm);
}

const std::vector<core::ReachShape>& group_shapes(const ReachRegion& region, std::size_t g) {
    return g < region.inside_any_shapes.size() ? region.inside_any_shapes[g] : kNoShapes;
}

const std::vector<core::ReachTerrain>& group_terrain(const ReachRegion& region, std::size_t g) {
    static const std::vector<core::ReachTerrain> kNoTerrain;
    return g < region.inside_any_terrain.size() ? region.inside_any_terrain[g] : kNoTerrain;
}

bool shape_holds(const core::ReachShape& shape, const core::Position& p) {
    const float dx = p.x - shape.obstacle.position.x;
    const float dy = p.y - shape.obstacle.position.y;
    const float d2 = dx * dx + dy * dy;
    const float outer = core::reach_shape_outer_radius_mm(shape) + kDiscMarginMm;
    if (!(outer > 0.0f) || d2 > outer * outer) return false;
    const float inner = core::reach_shape_inner_radius_mm(shape) - kDiscMarginMm;
    if (inner > 0.0f && d2 < inner * inner) return true;
    return core::reach_shape_contains(shape, p);
}

bool shadow_holds(const ShapeShadow& s, const core::Position& p) {
    const core::ReachShape& shape = s.shape;
    const float outer = core::reach_shape_outer_radius_mm(shape) + kDiscMarginMm;
    if (!(outer > 0.0f)) return false;
    const float d = point_segment_distance(shape.obstacle.position, s.from, p);
    if (d > outer) return false;
    const float inner = core::reach_shape_inner_radius_mm(shape) - kDiscMarginMm;
    if (inner > 0.0f && d < inner) return true;
    const core::BasePose start{s.from, shape.mover_base, shape.mover_facing_deg};
    // 03.01 / D-044: the engine's own test for move_reach's blocking threshold (-EPS); for another threshold (an inset
    // region, D-052) the swept base's signed distance, which is below the threshold exactly when some placement on the
    // line is (shrinking a convex base commutes with sweeping it, D-074 part 1).
    if (shape.threshold_mm == -core::EPS_MM) return core::translation_crosses(start, p, shape.obstacle);
    return core::translation_signed_distance(start, p, shape.obstacle) < shape.threshold_mm;
}

bool terrain_holds(const core::ReachTerrain& terrain, const core::Position& p) {
    const core::Position c = core::reach_terrain_centre(terrain);
    const float dx = p.x - c.x;
    const float dy = p.y - c.y;
    const float d2 = dx * dx + dy * dy;
    const float outer = core::reach_terrain_outer_radius_mm(terrain) + kDiscMarginMm;
    if (!(outer > 0.0f) || d2 > outer * outer) return false;
    const float inner = core::reach_terrain_inner_radius_mm(terrain) - kDiscMarginMm;
    if (inner > 0.0f && d2 < inner * inner) return true;
    return core::reach_terrain_contains(terrain, p);
}

bool terrain_shadow_holds(const TerrainShadow& s, const core::Position& p) {
    const core::ReachTerrain& t = s.terrain;
    const float outer = core::reach_terrain_outer_radius_mm(t) + kDiscMarginMm;
    if (!(outer > 0.0f)) return false;
    const float d = point_segment_distance(core::reach_terrain_centre(t), s.from, p);
    if (d > outer) return false;
    const float inner = core::reach_terrain_inner_radius_mm(t) - kDiscMarginMm;
    if (inner > 0.0f && d < inner) return true;
    const core::Position from{s.from.x - t.offset.x, s.from.y - t.offset.y, 0.0f};
    const core::Position to{p.x - t.offset.x, p.y - t.offset.y, 0.0f};
    const core::BasePose start{from, t.mover_base, t.mover_facing_deg};
    // 13.06: the engine's own test for move_reach's blocking threshold (-EPS); for another threshold (an inset
    // region, D-052) the swept base's least signed distance along the line, as for a ShapeShadow.
    if (t.threshold_mm == -core::EPS_MM) return core::translation_crosses_shape(start, to, t.shape);
    const float margin = t.threshold_mm + core::EPS_MM;  // translation_crosses_shape tests -EPS: shift the shape
    if (!(margin > 0.0f)) return core::translation_crosses_shape(start, to, t.shape);
    // A grown base (by `margin`) crosses the shape exactly when the base comes within `margin` of crossing it.
    core::BasePose grown = start;
    grown.base.diameter_mm += 2.0f * margin;
    if (grown.base.shape == core::BaseShape::Oval) grown.base.length_mm += 2.0f * margin;
    return core::translation_crosses_shape(grown, to, t.shape);
}

float point_segment_distance(const core::Position& p, const core::Position& a, const core::Position& b) {
    const float dx = b.x - a.x, dy = b.y - a.y;
    const float len2 = dx * dx + dy * dy;
    float t = len2 > 0.0f ? ((p.x - a.x) * dx + (p.y - a.y) * dy) / len2 : 0.0f;
    t = std::clamp(t, 0.0f, 1.0f);
    return std::hypot(p.x - (a.x + t * dx), p.y - (a.y + t * dy));
}

bool hypot_less(float dx, float dy, float r) {
    // hypot(dx, dy) >= max(|dx|, |dy|) for any faithfully rounded hypot (the true value is at least that float).
    // This also answers r <= 0.
    if (std::fabs(dx) >= r || std::fabs(dy) >= r) return false;
    if (r > 1e-10f && r < 1e10f) {  // r * r far from underflow and overflow
        // Products of two floats are exact in double; the sum rounds by about 1e-16, far inside the margin.
        const double q = static_cast<double>(dx) * dx + static_cast<double>(dy) * dy;
        const double r2 = static_cast<double>(r) * r;
        if (q < r2 * (1.0 - 1e-6)) return true;
        if (q > r2 * (1.0 + 1e-6)) return false;
    }
    return std::hypot(dx, dy) < r;  // no fast answer (close to the edge, or not finite): the plain test
}

bool point_segment_closer_than(const core::Position& p, const core::Position& a, const core::Position& b, float r) {
    // The same arithmetic as point_segment_distance up to its hypot.
    const float dx = b.x - a.x, dy = b.y - a.y;
    const float len2 = dx * dx + dy * dy;
    float t = len2 > 0.0f ? ((p.x - a.x) * dx + (p.y - a.y) * dy) / len2 : 0.0f;
    t = std::clamp(t, 0.0f, 1.0f);
    return hypot_less(p.x - (a.x + t * dx), p.y - (a.y + t * dy), r);
}

ReachRegion model_region(const core::MoveReach& reach) {
    ReachRegion region;
    region.bounds = reach.centre_bounds;
    region.inside_all.push_back(core::ReachCircle{reach.from, reach.remaining_mm, false, {}});
    region.inside_any = reach.required_any;
    region.outside_all = reach.forbidden;
    for (const core::ReachCircle& c : reach.blocking) region.outside_shadows.push_back(Shadow{reach.from, c});  // D-044
    // D-074 part 3: the pairs that aren't round to round, as core's shapes; nothing at a facing the model can't turn
    // to (03.01).
    region.inside_any_shapes = reach.required_any_shapes;
    region.inside_any_terrain = reach.required_any_terrain;  // M129 (D-131)
    region.outside_shapes = reach.forbidden_shapes;
    for (const core::ReachShape& b : reach.blocking_shapes) region.outside_shape_shadows.push_back(ShapeShadow{reach.from, b});
    // M88 (D-087): the Light and Dense features, and the shadows of the Dense ones the model can't move through.
    region.outside_terrain = reach.forbidden_terrain;
    for (const core::ReachTerrain& t : reach.blocking_terrain) region.outside_terrain_shadows.push_back(TerrainShadow{reach.from, t});
    region.empty = reach.immobile || !(reach.remaining_mm > 0.0f) || reach.turn_blocked;
    return region;
}

ReachRegion unit_region(const core::GameState& state, core::UnitId unit, const core::Position& grab) {
    ReachRegion region;
    region.empty = true;
    const core::Unit* u = state.find_unit(unit);
    if (u == nullptr) return region;
    bool first = true;
    for (const core::Model& m : u->models) {
        const std::optional<core::MoveReach> reach = core::move_reach(state, m.id);
        if (!reach || reach->immobile) continue;  // the engine refuses this model's part of the drag
        // Model m ends at its position + (mouse - grab): the mouse is in m's region moved by (grab - pos).
        const float dx = grab.x - m.position.x;
        const float dy = grab.y - m.position.y;
        const ReachRegion own = model_region(*reach);
        if (own.empty) continue;  // no distance left: its part of the drag is refused, the rest still move
        const core::Rect b{own.bounds.min_x + dx, own.bounds.min_y + dy, own.bounds.max_x + dx, own.bounds.max_y + dy};
        region.bounds = first ? b : intersect(region.bounds, b);
        first = false;
        for (const core::ReachCircle& c : own.inside_all) region.inside_all.push_back(shifted(c, dx, dy));
        for (std::size_t k = 0; k < own.inside_any.size(); ++k) {
            std::vector<core::ReachCircle> g;
            for (const core::ReachCircle& c : own.inside_any[k]) g.push_back(shifted(c, dx, dy));
            std::vector<core::ReachShape> gs;  // D-074 part 3
            for (const core::ReachShape& sh : group_shapes(own, k)) gs.push_back(shifted(sh, dx, dy));
            std::vector<core::ReachTerrain> gt;  // M129 (D-131)
            for (const core::ReachTerrain& t : group_terrain(own, k)) gt.push_back(shifted(t, dx, dy));
            add_group(region, std::move(g), std::move(gs), std::move(gt));
        }
        const auto own_unit = [&](core::ModelId id) {
            for (const core::Model& o : u->models) {
                if (o.id == id) return true;
            }
            return false;
        };
        for (const core::ReachCircle& c : own.outside_all) {
            if (!own_unit(c.model)) region.outside_all.push_back(shifted(c, dx, dy));
        }
        for (const Shadow& s : own.outside_shadows) region.outside_shadows.push_back(shifted(s, dx, dy));
        for (const core::ReachShape& sh : own.outside_shapes) {
            if (!own_unit(sh.model)) region.outside_shapes.push_back(shifted(sh, dx, dy));
        }
        for (const ShapeShadow& s : own.outside_shape_shadows) region.outside_shape_shadows.push_back(shifted(s, dx, dy));
        // M88: every model's terrain (no feature is one of the unit's own).
        for (const core::ReachTerrain& t : own.outside_terrain) region.outside_terrain.push_back(shifted(t, dx, dy));
        for (const TerrainShadow& s : own.outside_terrain_shadows) {
            region.outside_terrain_shadows.push_back(shifted(s, dx, dy));
        }
    }
    region.empty = first;
    return region;
}

std::vector<ReachSpan> reach_spans(const ReachRegion& region, float y_step_mm) {
    std::vector<ReachSpan> out;
    if (region.empty || !(y_step_mm > 0.0f)) return out;
    float y_lo = region.bounds.min_y;
    float y_hi = region.bounds.max_y;
    for (const core::ReachCircle& c : region.inside_all) {
        y_lo = std::max(y_lo, c.centre.y - c.radius_mm);
        y_hi = std::min(y_hi, c.centre.y + c.radius_mm);
    }
    if (region.inside_all.empty()) return out;  // unbounded: never asked for
    // D-074 part 3: the shapes' row intervals by bisection, to within this much.
    const float tol = std::min(kShapeSpanToleranceMm, 0.5f * y_step_mm);
    // The parts' extent on the row (shapes are only worked out where they could matter).
    const auto extent = [](const std::vector<Interval>& parts) {
        return Interval{parts.front().first, parts.back().second};
    };
    // D-190 part 27: each shape's and feature's outline, worked out once for all the rows.
    const auto outlines = [](const auto& sets) {
        std::vector<RowOutline> made;
        made.reserve(sets.size());
        for (const auto& set : sets) made.emplace_back(reach_outline(set, static_cast<double>(set.threshold_mm)));
        return made;
    };
    std::vector<std::vector<RowOutline>> any_shapes;
    std::vector<std::vector<RowOutline>> any_terrain;
    for (std::size_t g = 0; g < region.inside_any.size(); ++g) {
        any_shapes.push_back(outlines(group_shapes(region, g)));
        any_terrain.push_back(outlines(group_terrain(region, g)));
    }
    const std::vector<RowOutline> out_shapes = outlines(region.outside_shapes);
    const std::vector<RowOutline> out_terrain = outlines(region.outside_terrain);
    std::vector<RowOutline> shape_shadows;
    for (const ShapeShadow& s : region.outside_shape_shadows) {
        shape_shadows.emplace_back(reach_outline(s.shape, static_cast<double>(s.shape.threshold_mm)), s.from);
    }
    std::vector<RowOutline> terrain_shadows;
    for (const TerrainShadow& s : region.outside_terrain_shadows) {
        terrain_shadows.emplace_back(reach_outline(s.terrain, static_cast<double>(s.terrain.threshold_mm)), s.from);
    }
    // The set's part of the row: from its outline, or by bisection when it has none.
    const auto on_row = [](const RowOutline& outline, float row, const auto& bisected) {
        return outline.points.empty() ? bisected() : outline.on_row(row);
    };
    for (float y = y_lo; y <= y_hi; y += y_step_mm) {
        std::vector<Interval> parts{{region.bounds.min_x, region.bounds.max_x}};
        for (const core::ReachCircle& c : region.inside_all) {
            const auto ch = chord(c, y);
            if (!ch) {
                parts.clear();
                break;
            }
            intersect_union(parts, {*ch});
        }
        for (std::size_t g = 0; g < region.inside_any.size(); ++g) {
            if (parts.empty()) break;
            std::vector<Interval> chords;
            for (const core::ReachCircle& c : region.inside_any[g]) {
                if (const auto ch = chord(c, y)) chords.push_back(*ch);
            }
            const std::vector<core::ReachShape>& shapes = group_shapes(region, g);
            if (!shapes.empty()) {
                const Interval e = extent(parts);
                for (std::size_t i = 0; i < shapes.size(); ++i) {
                    const auto by_bisection = [&] { return shape_on_row(shapes[i], y, e.first, e.second, tol); };
                    if (const auto in = on_row(any_shapes[g][i], y, by_bisection)) chords.push_back(*in);
                }
            }
            const std::vector<core::ReachTerrain>& terrain = group_terrain(region, g);  // M129 (D-131)
            if (!terrain.empty()) {
                const Interval e = extent(parts);
                for (std::size_t i = 0; i < terrain.size(); ++i) {
                    const auto by_bisection = [&] { return terrain_on_row(terrain[i], y, e.first, e.second, tol); };
                    if (const auto in = on_row(any_terrain[g][i], y, by_bisection)) chords.push_back(*in);
                }
            }
            intersect_union(parts, std::move(chords));
        }
        for (const core::ReachCircle& c : region.outside_all) {
            if (parts.empty()) break;
            if (const auto ch = chord(c, y)) subtract(parts, ch->first, ch->second);
        }
        for (const Shadow& s : region.outside_shadows) {
            if (parts.empty()) break;
            for (const Interval& i : shadow_on_row(s, y)) subtract(parts, i.first, i.second);
        }
        // The shapes, their shadows and (M88) the terrain's: each takes one interval off the row.
        const auto take_off = [&](const auto& sets, const std::vector<RowOutline>& set_outlines, const auto& bisect) {
            for (std::size_t i = 0; i < sets.size() && !parts.empty(); ++i) {
                const Interval e = extent(parts);
                const auto by_bisection = [&] { return bisect(sets[i], y, e.first, e.second, tol); };
                if (const auto in = on_row(set_outlines[i], y, by_bisection)) subtract(parts, in->first, in->second);
            }
        };
        take_off(region.outside_shapes, out_shapes, shape_on_row);
        take_off(region.outside_shape_shadows, shape_shadows, shape_shadow_on_row);
        take_off(region.outside_terrain, out_terrain, terrain_on_row);
        take_off(region.outside_terrain_shadows, terrain_shadows, terrain_shadow_on_row);
        for (const Interval& p : parts) {
            if (p.first < p.second) out.push_back(ReachSpan{y, p.first, p.second});
        }
    }
    return out;
}

ReachRegion trimmed_region(const ReachRegion& region) {
    ReachRegion out = region;
    if (region.empty || region.inside_all.empty()) return out;
    // Every point of the region is inside the smallest inside_all circle, so within `reach` of its centre.
    const core::ReachCircle* bound = &region.inside_all.front();
    for (const core::ReachCircle& c : region.inside_all) {
        if (c.radius_mm < bound->radius_mm) bound = &c;
    }
    const core::Position centre = bound->centre;
    const float reach = std::max(0.0f, bound->radius_mm);
    constexpr float kMarginMm = 1.0f;  // far more than the rounding of any distance on the battlefield
    // A circle no point within `reach` of the centre can be inside.
    const auto out_of_reach = [&](const core::ReachCircle& c) {
        return core::centre_distance(centre, c.centre) > reach + c.radius_mm + kMarginMm;
    };
    for (std::vector<core::ReachCircle>& group : out.inside_any) std::erase_if(group, out_of_reach);  // kept if empty
    std::erase_if(out.outside_all, out_of_reach);
    // A shadow's line runs from its `from` to the point, so it stays within the larger of their distances from the
    // centre (a disc is convex).
    std::erase_if(out.outside_shadows, [&](const Shadow& s) {
        const float line = std::max(reach, core::centre_distance(centre, s.from));
        return core::centre_distance(centre, s.disc.centre) > line + s.disc.radius_mm + kMarginMm;
    });
    // D-074 part 3: a shape lies inside its outer disc.
    const auto shape_out_of_reach = [&](const core::ReachShape& sh) {
        return core::centre_distance(centre, sh.obstacle.position) >
               reach + core::reach_shape_outer_radius_mm(sh) + kMarginMm;
    };
    for (std::vector<core::ReachShape>& group : out.inside_any_shapes) std::erase_if(group, shape_out_of_reach);
    std::erase_if(out.outside_shapes, shape_out_of_reach);
    std::erase_if(out.outside_shape_shadows, [&](const ShapeShadow& s) {
        const float line = std::max(reach, core::centre_distance(centre, s.from));
        return core::centre_distance(centre, s.shape.obstacle.position) >
               line + core::reach_shape_outer_radius_mm(s.shape) + kMarginMm;
    });
    // M88: a terrain area lies inside its outer disc too.
    const auto terrain_out_of_reach = [&](const core::ReachTerrain& t) {
        return core::centre_distance(centre, core::reach_terrain_centre(t)) >
               reach + core::reach_terrain_outer_radius_mm(t) + kMarginMm;
    };
    std::erase_if(out.outside_terrain, terrain_out_of_reach);
    for (std::vector<core::ReachTerrain>& group : out.inside_any_terrain) std::erase_if(group, terrain_out_of_reach);
    std::erase_if(out.outside_terrain_shadows, [&](const TerrainShadow& s) {
        const float line = std::max(reach, core::centre_distance(centre, s.from));
        return core::centre_distance(centre, core::reach_terrain_centre(s.terrain)) >
               line + core::reach_terrain_outer_radius_mm(s.terrain) + kMarginMm;
    });
    return out;
}

namespace {

constexpr double kRefusalMarginMm = 0.05;

// The distances along the ray origin + d * (ux, uy) at which the ideal point is inside circle `c` widened by
// `extra` (negative: shrunk), in double: the open interval (lo, hi), or nothing.
std::optional<std::pair<double, double>> ray_inside(const core::Position& origin, float ux, float uy,
                                                    const core::ReachCircle& c, double extra) {
    const double radius = static_cast<double>(c.radius_mm) + extra;
    if (!(radius > 0.0)) return std::nullopt;
    const double dx = static_cast<double>(c.centre.x) - origin.x;
    const double dy = static_cast<double>(c.centre.y) - origin.y;
    const double a = static_cast<double>(ux) * ux + static_cast<double>(uy) * uy;
    const double t = static_cast<double>(ux) * dx + static_cast<double>(uy) * dy;
    const double c0 = dx * dx + dy * dy - radius * radius;
    const double disc = t * t - a * c0;  // |origin + d u - centre|^2 < radius^2  <=>  a d^2 - 2 t d + c0 < 0
    if (!(disc > 0.0) || !(a > 0.0)) return std::nullopt;
    const double root = std::sqrt(disc);
    return std::make_pair((t - root) / a, (t + root) / a);
}

}  // namespace

RayRefusals::RayRefusals(const ReachRegion& region, const core::Position& origin, std::span<const float> cosines,
                         std::span<const float> sines, std::span<const float> distances)
    : rays_(std::min(cosines.size(), sines.size())), spots_(distances.size()), refused_(rays_ * spots_, 0) {
    if (spots_ == 0) return;
    const auto first_above = [&](double v) {  // the first distance > v
        return static_cast<std::size_t>(std::upper_bound(distances.begin(), distances.end(), v,
                                                         [](double x, float d) { return x < static_cast<double>(d); }) -
                                        distances.begin());
    };
    const auto first_at_least = [&](double v) {  // the first distance >= v
        return static_cast<std::size_t>(std::lower_bound(distances.begin(), distances.end(), v,
                                                         [](float d, double x) { return static_cast<double>(d) < x; }) -
                                        distances.begin());
    };
    char* const out = refused_.data();
    for (std::size_t i = 0; i < rays_; ++i) {
        char* const ray = out + i * spots_;
        // Certainly inside a forbidden circle: the distances strictly inside the shrunk circle's interval.
        for (const core::ReachCircle& c : region.outside_all) {
            const auto in = ray_inside(origin, cosines[i], sines[i], c, -kRefusalMarginMm);
            if (!in) continue;
            const std::size_t from = first_above(in->first);
            const std::size_t to = first_at_least(in->second);
            if (from < to) std::fill(ray + from, ray + to, char{1});
        }
    }
    std::vector<std::pair<std::size_t, std::size_t>> maybe;  // [from, to) index ranges
    for (std::size_t g = 0; g < region.inside_any.size(); ++g) {
        const std::vector<core::ReachCircle>& group = region.inside_any[g];
        // D-074 part 3: a shape of the group lies inside its outer disc, so only beyond that is it no help.
        std::vector<core::ReachCircle> bounds;
        for (const core::ReachShape& sh : group_shapes(region, g)) {
            bounds.push_back(core::ReachCircle{sh.obstacle.position, core::reach_shape_outer_radius_mm(sh), false,
                                               sh.model});
        }
        for (const core::ReachTerrain& t : group_terrain(region, g)) {  // M129 (D-131): inside its outer disc too
            bounds.push_back(core::ReachCircle{core::reach_terrain_centre(t), core::reach_terrain_outer_radius_mm(t),
                                               false, core::ModelId{}});
        }
        for (std::size_t i = 0; i < rays_; ++i) {
            // Perhaps inside one of the group's circles: the distances within the widened circle's closed interval.
            maybe.clear();
            for (const std::vector<core::ReachCircle>* list :
                 std::initializer_list<const std::vector<core::ReachCircle>*>{&group, &bounds}) {
                for (const core::ReachCircle& c : *list) {
                    const auto in = ray_inside(origin, cosines[i], sines[i], c, kRefusalMarginMm);
                    if (!in) continue;
                    const std::size_t from = first_at_least(in->first);
                    const std::size_t to = first_above(in->second);
                    if (from < to) maybe.emplace_back(from, to);
                }
            }
            std::sort(maybe.begin(), maybe.end());
            // Every distance outside all of them is refused.
            char* const ray = out + i * spots_;
            std::size_t next = 0;
            for (const auto& [from, to] : maybe) {
                if (from > next) std::fill(ray + next, ray + from, char{1});
                next = std::max(next, to);
            }
            if (next < spots_) std::fill(ray + next, ray + spots_, char{1});
        }
    }
}

bool in_region(const ReachRegion& region, const core::Position& p) {
    if (region.empty) return false;
    const core::Rect& b = region.bounds;
    if (p.x < b.min_x || p.x > b.max_x || p.y < b.min_y || p.y > b.max_y) return false;
    // Plain loops (the auto moves call this for thousands of candidate spots). M54: hypot_less, the same test.
    const auto inside = [&](const core::ReachCircle& c) {
        return hypot_less(p.x - c.centre.x, p.y - c.centre.y, c.radius_mm);
    };
    for (std::size_t i = 0; i < region.inside_all.size(); ++i) {
        if (!inside(region.inside_all[i])) return false;
    }
    for (std::size_t g = 0; g < region.inside_any.size(); ++g) {
        const std::vector<core::ReachCircle>& group = region.inside_any[g];
        bool any = false;
        for (std::size_t i = 0; i < group.size() && !any; ++i) any = inside(group[i]);
        if (!any && g < region.inside_any_shapes.size()) {  // D-074 part 3
            const std::vector<core::ReachShape>& shapes = region.inside_any_shapes[g];
            for (std::size_t i = 0; i < shapes.size() && !any; ++i) any = shape_holds(shapes[i], p);
        }
        if (!any && g < region.inside_any_terrain.size()) {  // M129 (D-131)
            const std::vector<core::ReachTerrain>& terrain = region.inside_any_terrain[g];
            for (std::size_t i = 0; i < terrain.size() && !any; ++i) any = terrain_holds(terrain[i], p);
        }
        if (!any) return false;
    }
    for (std::size_t i = 0; i < region.outside_all.size(); ++i) {
        if (inside(region.outside_all[i])) return false;
    }
    for (std::size_t i = 0; i < region.outside_shadows.size(); ++i) {
        const Shadow& s = region.outside_shadows[i];
        if (point_segment_closer_than(s.disc.centre, s.from, p, s.disc.radius_mm)) return false;
    }
    for (std::size_t i = 0; i < region.outside_shapes.size(); ++i) {
        if (shape_holds(region.outside_shapes[i], p)) return false;
    }
    for (std::size_t i = 0; i < region.outside_shape_shadows.size(); ++i) {
        if (shadow_holds(region.outside_shape_shadows[i], p)) return false;
    }
    for (std::size_t i = 0; i < region.outside_terrain.size(); ++i) {  // M88
        if (terrain_holds(region.outside_terrain[i], p)) return false;
    }
    for (std::size_t i = 0; i < region.outside_terrain_shadows.size(); ++i) {
        if (terrain_shadow_holds(region.outside_terrain_shadows[i], p)) return false;
    }
    return true;
}

}  // namespace wh40k::client
