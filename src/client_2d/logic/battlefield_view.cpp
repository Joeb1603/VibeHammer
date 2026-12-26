#include "battlefield_view.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

#include "core/geometry/oval.hpp"
#include "core/geometry/region.hpp"
#include "core/geometry/terrain_shape.hpp"
#include "core/geometry/units.hpp"
#include "core/state/mission_pack.hpp"
#include "core/state/deployment_map.hpp"

namespace wh40k::client {

namespace {

// Two pieces' edges are one when they lie on the same line within this (mm): the pieces come from the same clips.
constexpr double kSharedEdgeMm = 0.01;

std::string side_text(core::Side s) { return s == core::Side::A ? "Side A" : "Side B"; }

// D-281: a side's army name where it has one, else "Side A" / "Side B".
std::string army_text(const core::GameState& state, core::Side s) {
    const std::string& name = state.side(s).name;
    return name.empty() ? side_text(s) : name;
}

bool boxes_touch(const core::Rect& a, const core::Rect& b, float pad) {
    return a.min_x <= b.max_x + pad && b.min_x <= a.max_x + pad && a.min_y <= b.max_y + pad && b.min_y <= a.max_y + pad;
}

// The parts of the edge [a, b] of piece `self` that no other piece's edge covers, as segments.
void outline_of_edge(const core::RegionGeometry& g, std::size_t self, const core::Position& a, const core::Position& b,
                     std::vector<std::array<core::Position, 2>>& out) {
    using core::oval_detail::Vec;
    const Vec va = core::oval_detail::to_vec(a);
    const Vec d = core::oval_detail::to_vec(b) - va;
    const double len = core::oval_detail::length(d);
    if (len <= kSharedEdgeMm) return;
    const core::Rect box{std::min(a.x, b.x), std::min(a.y, b.y), std::max(a.x, b.x), std::max(a.y, b.y)};
    std::vector<std::pair<double, double>> covered;
    for (std::size_t j = 0; j < g.inside.size(); ++j) {
        if (j == self || !boxes_touch(g.inside_bounds[j], box, 0.1f)) continue;
        const std::vector<core::Position>& v = g.inside[j].vertices;
        for (std::size_t k = 0; k < v.size(); ++k) {
            const Vec c = core::oval_detail::to_vec(v[k]);
            const Vec e = core::oval_detail::to_vec(v[(k + 1) % v.size()]);
            const Vec f = e - c;
            const double flen = core::oval_detail::length(f);
            if (flen <= kSharedEdgeMm) continue;
            // The other edge's span along [a, b], then the two lines' gap at that span's ends, measured to the other
            // edge's line: a short edge's direction is only as good as its float vertices, so neither edge's line is
            // extended past the span they share.
            const double tc = core::oval_detail::dot(d, c - va) / (len * len);
            const double te = core::oval_detail::dot(d, e - va) / (len * len);
            const double lo = std::max(0.0, std::min(tc, te));
            const double hi = std::min(1.0, std::max(tc, te));
            if (hi <= lo) continue;
            const auto gap = [&](double t) {
                const Vec p{va.x + d.x * t, va.y + d.y * t};
                return std::abs(core::oval_detail::cross(f, p - c)) / flen;
            };
            if (gap(lo) > kSharedEdgeMm || gap(hi) > kSharedEdgeMm) continue;
            covered.emplace_back(lo, hi);
        }
    }
    std::sort(covered.begin(), covered.end());
    double t = 0.0;
    const auto emit = [&](double from, double to) {
        if ((to - from) * len <= kSharedEdgeMm) return;
        const auto at = [&](double s) {
            return core::Position{static_cast<float>(va.x + d.x * s), static_cast<float>(va.y + d.y * s), 0.0f};
        };
        out.push_back({at(from), at(to)});
    };
    for (const auto& [lo, hi] : covered) {
        if (lo > t) emit(t, lo);
        t = std::max(t, hi);
    }
    if (t < 1.0) emit(t, 1.0);
}

ZoneView zone_view(const core::GameState& state, core::Side side) {
    ZoneView v;
    v.side = side;
    v.decided = roles_decided(state);
    v.role = core::role_of(state, side).value_or(core::BattleRole::Attacker);
    const core::RegionRef zone = core::zone_of(state, side);
    if (zone.geometry == nullptr) return v;
    const core::RegionGeometry& g = *zone.geometry;
    for (std::size_t i = 0; i < g.inside.size(); ++i) {
        const std::vector<core::Position>& p = g.inside[i].vertices;
        v.fill.push_back(p);
        for (std::size_t k = 0; k < p.size(); ++k) outline_of_edge(g, i, p[k], p[(k + 1) % p.size()], v.outline);
    }
    return v;
}

core::Position label_point(const core::GameState& state, core::BattlefieldEdge edge) {
    const float w = state.battlefield.width_mm;
    const float d = state.battlefield.depth_mm;
    switch (edge) {
        case core::BattlefieldEdge::North: return core::Position{0.5f * w, d, 0.0f};
        case core::BattlefieldEdge::South: return core::Position{0.5f * w, 0.0f, 0.0f};
        case core::BattlefieldEdge::East: return core::Position{w, d - core::inches_to_mm(6.0f), 0.0f};
        case core::BattlefieldEdge::West: return core::Position{0.0f, d - core::inches_to_mm(6.0f), 0.0f};
    }
    return core::Position{};
}

}  // namespace

bool roles_decided(const core::GameState& state) {
    if (!core::is_mission_pack(state)) return true;
    return state.flow.stage != core::Stage::NotStarted && state.flow.stage != core::Stage::DetermineRoles;
}

std::vector<ZoneView> zone_views(const core::GameState& state) {
    std::vector<ZoneView> out;
    if (!state.deployment_map) return out;
    for (const core::Side s : {core::Side::A, core::Side::B}) out.push_back(zone_view(state, s));
    return out;
}

std::optional<std::array<core::Position, 2>> territory_line(const core::GameState& state) {
    if (!state.deployment_map) return std::nullopt;
    return state.deployment_map->territory_line;
}

std::vector<RoleLabel> role_labels(const core::GameState& state) {
    std::vector<RoleLabel> out;
    const std::optional<core::Side> attacker = core::attacker_side(state);
    if (!attacker) return out;
    for (const core::Side s : {*attacker, core::opponent(*attacker)}) {
        RoleLabel l;
        l.side = s;
        l.role = s == *attacker ? core::BattleRole::Attacker : core::BattleRole::Defender;
        l.edge = core::battlefield_edge_of(state, s);
        l.at = label_point(state, l.edge);
        l.decided = roles_decided(state);
        l.text = l.decided ? std::string(l.role == core::BattleRole::Attacker ? "Attacker: " : "Defender: ") +
                                 army_text(state, s)  // D-281: the army, as the sidebar names it
                           : std::string(l.role == core::BattleRole::Attacker ? "Attacker's edge" : "Defender's edge");
        out.push_back(std::move(l));
    }
    return out;
}

std::optional<std::string> deployment_text(const core::GameState& state) {
    const std::optional<core::Side> attacker = core::attacker_side(state);
    if (!attacker) return std::nullopt;
    if (!roles_decided(state)) {
        return "Deployment: " + state.deployment_map->name + " (a roll-off decides who is the Attacker)";  // D-185
    }
    const core::Side defender = core::opponent(*attacker);
    return "Deployment: " + state.deployment_map->name + " (Attacker: " + side_text(*attacker) + ", " +
           std::string(core::battlefield_edge_name(core::battlefield_edge_of(state, *attacker))) +
           " edge; Defender: " + side_text(defender) + ", " +
           std::string(core::battlefield_edge_name(core::battlefield_edge_of(state, defender))) + " edge)";
}

core::Position zone_inner_point(const core::GameState& state, core::Side side) {
    const core::RegionRef zone = core::zone_of(state, side);
    if (zone.geometry == nullptr || zone.geometry->inside.empty()) {
        return core::Position{0.5f * (zone.rect.min_x + zone.rect.max_x), 0.5f * (zone.rect.min_y + zone.rect.max_y),
                              0.0f};
    }
    // The largest piece's vertex mean (inside it: the pieces are convex).
    const core::RegionGeometry& g = *zone.geometry;
    std::size_t best = 0;
    double best_area = -1.0;
    for (std::size_t i = 0; i < g.inside.size(); ++i) {
        const std::vector<core::Position>& p = g.inside[i].vertices;
        double area = 0.0;
        for (std::size_t k = 0; k < p.size(); ++k) {
            const core::Position& a = p[k];
            const core::Position& b = p[(k + 1) % p.size()];
            area += static_cast<double>(a.x) * b.y - static_cast<double>(b.x) * a.y;
        }
        if (area > best_area) {
            best_area = area;
            best = i;
        }
    }
    return core::shape_inner_point(g.inside[best]);
}

}  // namespace wh40k::client
