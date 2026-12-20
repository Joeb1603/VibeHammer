#include "normal/mission_values.hpp"

#include <algorithm>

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
    return p;
}

}  // namespace

ForecastPoints forecast_points(const core::GameState& state) { return points(state); }

bool cards_on(const core::GameState& state, double key) { return key > 0.0 && core::is_mission_pack(state); }

bool cards_on(const core::GameState& state, const MoveWeights& weights) {
    return cards_on(state, weights.mission_forecast);
}

CardValues card_values(const core::GameState& state, core::Side us) {
    CardValues v;
    const Points p = points(state);
    const core::Side them = core::opponent(us);
    v.ours_now = core::objective_values(state, us, p.now);
    v.theirs_now = core::objective_values(state, them, p.now);
    v.ours_next = core::objective_values(state, us, p.next);
    v.theirs_next = core::objective_values(state, them, p.next);
    return v;
}

std::vector<int> area_vps(const core::GameState& state, core::Side side, bool cards) {
    std::vector<int> out;
    if (!state.mission) return out;
    const std::vector<core::ObjectiveArea>& areas = state.mission->objectives;
    if (!cards) {
        for (const core::ObjectiveArea& a : areas) out.push_back(a.vp[core::side_index(side)]);
        return out;
    }
    const Points p = points(state);
    out = core::objective_values(state, side, p.now);
    const std::vector<int> next = core::objective_values(state, side, p.next);
    for (std::size_t i = 0; i < out.size() && i < next.size(); ++i) out[i] = std::max(out[i], next[i]);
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

CardPositions::CardPositions(const core::GameState& origin, const core::Unit& us)
    : scratch_(origin), unit_(us.id), side_(us.side), points_(points(origin)) {
    base_ = forecast();
}

std::array<int, 4> CardPositions::forecast() const {
    const core::Side them = core::opponent(side_);
    return {core::forecast_vp(scratch_, side_, points_.now), core::forecast_vp(scratch_, them, points_.now),
            core::forecast_vp(scratch_, side_, points_.next), core::forecast_vp(scratch_, them, points_.next)};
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
    const std::array<int, 4> f = forecast();
    for (std::size_t i = 0; i < ends.size(); ++i) u->models[i].position = kept[i];
    const double now = static_cast<double>((f[0] - base_[0]) - (f[1] - base_[1]));
    const double next = static_cast<double>((f[2] - base_[2]) - (f[3] - base_[3]));
    return now + std::clamp(survive, 0.0, 1.0) * next;
}

}  // namespace wh40k::ai::normal
