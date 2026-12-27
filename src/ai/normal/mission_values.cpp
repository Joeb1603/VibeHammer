#include "normal/mission_values.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <utility>

#include "core/engine/engine.hpp"
#include "core/rules/scoring_forecast.hpp"
#include "core/state/mission_pack.hpp"
#include "normal/move_score.hpp"

namespace wh40k::ai::normal {
namespace {

using Points = ForecastPoints;

Points points(const core::GameState& state) {
    Points p;
    const core::Side turn = core::turn_side(state);
    const int round = state.flow.battle_round;
    p.now = core::scorings_after_turn(state, turn, round);
    p.next = core::scorings_after_turn(state, core::opponent(turn), turn == state.first_turn ? round : round + 1);
    // D-188: the end of the battle's (after the last battle round's second turn), unless now or next already has them.
    if (state.mission) {
        const int last = state.battle_rounds;
        const core::Side second = core::opponent(state.first_turn);
        const bool in_now = round == last && turn == second;
        const bool in_next = (turn == state.first_turn ? round : round + 1) == last && core::opponent(turn) == second;
        if (!in_now && !in_next) p.end = core::scorings_after_turn(state, second, last);
    }
    return p;
}

int scaled(int vp, double weight) { return static_cast<int>(std::lround(static_cast<double>(vp) * weight)); }

}  // namespace

ForecastPoints forecast_points(const core::GameState& state) { return points(state); }

bool cards_on(const core::GameState& state, double key) { return key > 0.0 && core::is_mission_pack(state); }

bool cards_on(const core::GameState& state, const MoveWeights& weights) {
    return cards_on(state, weights.mission_forecast);
}

CardReading card_reading(const MoveWeights& weights) {
    CardReading r;
    r.sets = weights.set_build;
    r.late = weights.late_cards;
    r.hold_denial = weights.hold_denial;
    r.keep_holders = weights.keep_holders > 0.0;
    return r;
}

std::vector<int> objective_values_with_sets(const core::GameState& state, core::Side side,
                                            std::span<const core::ScoringPoint> points, double sets) {
    std::vector<int> out = core::objective_values(state, side, points);
    if (!(sets > 0.0) || points.empty() || !state.mission) return out;
    const std::vector<core::ObjectiveArea>& areas = state.mission->objectives;
    // The pieces not held, most valuable alone first (then by index): the order the set is built in.
    std::vector<std::size_t> order;
    for (std::size_t i = 0; i < areas.size() && i < out.size(); ++i) {
        if (areas[i].controller != side) order.push_back(i);
    }
    if (order.size() < 2) return out;  // the last piece of a set is already its value alone
    std::stable_sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) { return out[a] > out[b]; });
    // The VP with the held objectives and `extra` added (a bit per piece of `order`), each set forecast once.
    core::GameState scratch = state;
    std::vector<core::ObjectiveArea>& held = scratch.mission->objectives;
    std::vector<std::pair<std::uint32_t, int>> seen;
    const auto vp_with = [&](std::uint32_t extra) {
        for (const auto& [mask, vp] : seen) {
            if (mask == extra) return vp;
        }
        for (std::size_t j = 0; j < order.size(); ++j) {
            held[order[j]].controller = (extra >> j) & 1U ? std::optional<core::Side>(side) : areas[order[j]].controller;
        }
        const int vp = core::forecast_vp(scratch, side, points);
        seen.emplace_back(extra, vp);
        return vp;
    };
    // Piece j at the k-th step of the build-up: added to the first k-1 other pieces, what it scores is the set's gain
    // there, shared by the k pieces it takes. Its value is the best of those shares (k = 1 is its value alone).
    const std::size_t n = std::min<std::size_t>(order.size(), 16);
    for (std::size_t j = 0; j < n; ++j) {
        std::uint32_t others = 0;
        std::size_t k = 1;
        for (std::size_t o = 0; o < n && k < n; ++o) {
            if (o == j) continue;
            others |= 1U << o;
            ++k;
            const int gain = vp_with(others | (1U << j)) - vp_with(others);
            if (gain > 0) out[order[j]] = std::max(out[order[j]], scaled(gain, sets / static_cast<double>(k)));
        }
    }
    return out;
}

CardValues card_values(const core::GameState& state, core::Side us, const CardReading& reading) {
    CardValues v;
    const Points p = points(state);
    const core::Side them = core::opponent(us);
    v.ours_now = objective_values_with_sets(state, us, p.now, reading.sets);
    v.theirs_now = objective_values_with_sets(state, them, p.now, reading.sets);
    v.ours_next = objective_values_with_sets(state, us, p.next, reading.sets);
    v.theirs_next = objective_values_with_sets(state, them, p.next, reading.sets);
    return v;
}

std::vector<int> area_vps(const core::GameState& state, core::Side side, bool cards, const CardReading& reading) {
    std::vector<int> out;
    if (!state.mission) return out;
    const std::vector<core::ObjectiveArea>& areas = state.mission->objectives;
    if (!cards) {
        for (const core::ObjectiveArea& a : areas) out.push_back(a.vp[core::side_index(side)]);
        return out;
    }
    const Points p = points(state);
    out = objective_values_with_sets(state, side, p.now, reading.sets);
    const std::vector<int> next = objective_values_with_sets(state, side, p.next, reading.sets);
    for (std::size_t i = 0; i < out.size() && i < next.size(); ++i) out[i] = std::max(out[i], next[i]);
    if (reading.late > 0.0 && !p.end.empty()) {  // D-188
        const std::vector<int> end = objective_values_with_sets(state, side, p.end, reading.sets);
        for (std::size_t i = 0; i < out.size() && i < end.size(); ++i) out[i] = std::max(out[i], scaled(end[i], reading.late));
    }
    return out;
}

namespace {

bool row_reads_positions(const core::ScoringRow& row) {
    const core::ScoringCount& c = row.test.count;
    if (c.set == core::ScoringSet::Units || c.set == core::ScoringSet::OppositeEdges) return true;
    return c.set == core::ScoringSet::Objectives && c.objective.tag.about_within_range;
}

}  // namespace

bool cards_read_positions(const core::GameState& state) {
    if (!state.mission) return false;
    for (const core::ScoringCard& card : state.mission->cards) {
        if (!card.active) continue;
        for (const core::ScoringBlock& block : card.blocks) {
            for (const core::ScoringRow& row : block.rows) {
                if (row_reads_positions(row)) return true;
            }
        }
    }
    return false;
}

CardPositions::CardPositions(const core::GameState& origin, const core::Unit& us, double late)
    : scratch_(origin), unit_(us.id), side_(us.side), points_(points(origin)), late_(late) {
    if (!(late_ > 0.0)) points_.end.clear();
    base_ = forecast();
}

std::array<int, 6> CardPositions::forecast() const {
    const core::Side them = core::opponent(side_);
    const bool end = !points_.end.empty();
    return {core::forecast_vp(scratch_, side_, points_.now), core::forecast_vp(scratch_, them, points_.now),
            core::forecast_vp(scratch_, side_, points_.next), core::forecast_vp(scratch_, them, points_.next),
            end ? core::forecast_vp(scratch_, side_, points_.end) : 0, end ? core::forecast_vp(scratch_, them, points_.end) : 0};
}

double CardPositions::vp(std::span<const core::Position> ends, double survive) {
    core::Unit* u = scratch_.find_unit(unit_);
    if (u == nullptr || ends.size() != u->models.size()) return 0.0;
    std::vector<core::Position> kept;
    kept.reserve(ends.size());
    for (std::size_t i = 0; i < ends.size(); ++i) {
        kept.push_back(u->models[i].position);
        u->models[i].position = ends[i];
    }
    const std::array<int, 6> f = forecast();
    for (std::size_t i = 0; i < ends.size(); ++i) u->models[i].position = kept[i];
    const double now = static_cast<double>((f[0] - base_[0]) - (f[1] - base_[1]));
    const double next = static_cast<double>((f[2] - base_[2]) - (f[3] - base_[3]));
    const double end = static_cast<double>((f[4] - base_[4]) - (f[5] - base_[5]));  // 0 without D-188's late
    const double share = std::clamp(survive, 0.0, 1.0);
    return now + share * next + late_ * share * end;
}

std::vector<CardSpot> card_spots(const core::GameState& origin, const core::Unit& us) {
    constexpr float kSpacingMm = 4.0f * core::MM_PER_INCH;
    constexpr float kMarginMm = 3.0f * core::MM_PER_INCH;
    std::vector<CardSpot> out;
    const int round = origin.flow.battle_round;
    if (us.models.empty() || round >= origin.battle_rounds) return out;
    const std::vector<core::ScoringPoint> points = core::scorings_after_turn(origin, us.side, round + 1);
    if (points.empty()) return out;
    core::GameState s = origin;
    core::Unit& u = *s.find_unit(us.id);
    // The models gathered about the unit's centre, so that it can stand wholly within a zone.
    core::Position centre{};
    float widest = 0.0f;
    for (const core::Model& m : u.models) {
        centre.x += m.position.x / static_cast<float>(u.models.size());
        centre.y += m.position.y / static_cast<float>(u.models.size());
        widest = std::max(widest, std::max(m.base.diameter_mm, m.base.length_mm));
    }
    float spread = 0.0f;
    for (const core::Model& m : u.models) spread = std::max(spread, core::centre_distance(centre, m.position));
    const float gathered = widest * 0.75f * std::sqrt(static_cast<float>(u.models.size()));
    const float scale = spread > gathered ? gathered / spread : 1.0f;
    std::vector<core::Position> offsets;
    for (const core::Model& m : u.models) {
        offsets.push_back(core::Position{(m.position.x - centre.x) * scale, (m.position.y - centre.y) * scale});
    }
    const int base = core::forecast_vp(s, us.side, points);
    for (float y = kMarginMm; y <= s.battlefield.depth_mm - kMarginMm + 1.0f; y += kSpacingMm) {
        for (float x = kMarginMm; x <= s.battlefield.width_mm - kMarginMm + 1.0f; x += kSpacingMm) {
            for (std::size_t i = 0; i < offsets.size(); ++i) {
                u.models[i].position = core::Position{x + offsets[i].x, y + offsets[i].y};
            }
            const int gain = core::forecast_vp(s, us.side, points) - base;
            if (gain > 0) out.push_back(CardSpot{core::Position{x, y}, static_cast<double>(gain)});
        }
    }
    return out;
}

}  // namespace wh40k::ai::normal
