#include "normal/mission_values.hpp"

#include <algorithm>

#include "core/engine/engine.hpp"
#include "core/rules/scoring_forecast.hpp"
#include "core/state/mission_pack.hpp"
#include "normal/move_score.hpp"

namespace wh40k::ai::normal {
namespace {

// The scorings after the turn in progress, and after the next one.
struct Points {
    std::vector<core::ScoringPoint> now;
    std::vector<core::ScoringPoint> next;
};

Points points(const core::GameState& state) {
    Points p;
    const core::Side turn = core::turn_side(state);
    const int round = state.flow.battle_round;
    p.now = core::scorings_after_turn(state, turn, round);
    p.next = core::scorings_after_turn(state, core::opponent(turn), turn == state.first_turn ? round : round + 1);
    return p;
}

}  // namespace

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

}  // namespace wh40k::ai::normal
