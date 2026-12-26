#include "core/rules/scoring_forecast.hpp"

#include <algorithm>
#include <array>
#include <limits>
#include <optional>

namespace wh40k::core {
namespace {

int room(const std::optional<int>& cap, int used) {
    return cap ? std::max(0, *cap - used) : std::numeric_limits<int>::max();
}

int card_total(const ScoringCard& card) {
    int t = 0;
    for (const int v : card.vp_by_round) t += v;
    return t;
}

int scored_in_round(const ScoringCard& card, int round) {
    return round >= 1 && static_cast<std::size_t>(round) <= card.vp_by_round.size()
               ? card.vp_by_round[static_cast<std::size_t>(round - 1)]
               : 0;
}

// One block's VP at the points it is due at, before the card's and the source's caps.
int block_vp(const GameState& state, Side side, const ScoringBlock& block, std::span<const ScoringPoint> points) {
    int total = 0;
    for (const ScoringPoint& p : points) {
        if (!block_due(state, block, side, p.moment, p.turn_side, p.round)) continue;
        int vp = 0;
        for (const RowOutcome& r : evaluate_block(state, side, block)) {
            if (r.achieved) vp += r.vp;
        }
        total += block.cap ? std::min(vp, *block.cap) : vp;
    }
    return total;
}

}  // namespace

std::vector<ScoringPoint> scorings_after_turn(const GameState& state, Side turn_side, int round) {
    std::vector<ScoringPoint> out;
    if (round < 1 || round > state.battle_rounds) return out;
    // At most three; reserved, as GCC 13's -O3 otherwise reports a false stringop-overflow in the vector's growth.
    out.reserve(3);
    out.push_back(ScoringPoint{ScoringMoment::EndOfTurn, turn_side, round});
    const Side next = opponent(turn_side);
    if (turn_side == state.first_turn) {
        out.push_back(ScoringPoint{ScoringMoment::StartOfCommandPhase, next, round});
        out.push_back(ScoringPoint{ScoringMoment::EndOfCommandPhase, next, round});
    } else if (round < state.battle_rounds) {
        out.push_back(ScoringPoint{ScoringMoment::StartOfCommandPhase, next, round + 1});
        out.push_back(ScoringPoint{ScoringMoment::EndOfCommandPhase, next, round + 1});
    } else {
        out.push_back(ScoringPoint{ScoringMoment::EndOfLastRound, turn_side, round});
        out.push_back(ScoringPoint{ScoringMoment::EndOfBattle, turn_side, round});
    }
    return out;
}

int forecast_vp(const GameState& state, Side side, std::span<const ScoringPoint> points) {
    if (!state.mission || points.empty()) return 0;
    const Mission& m = *state.mission;
    // D-084's house card: no caps (score_house_card).
    int total = 0;
    for (const ScoringBlock& block : house_scoring_card(m, side).blocks) total += block_vp(state, side, block, points);
    const int now = state.flow.battle_round;
    const bool this_round_only =
        std::all_of(points.begin(), points.end(), [now](const ScoringPoint& p) { return p.round == now; });
    for (const CardKind kind : {CardKind::Primary, CardKind::Secondary}) {
        int kind_total = 0;
        int battle_used = 0;
        int round_used = 0;
        for (const ScoringCard& card : m.cards) {
            if (card.side != side || card.kind != kind) continue;
            battle_used += card_total(card);
            round_used += scored_in_round(card, now);
            if (!card.active) continue;
            int card_vp = 0;
            for (const ScoringBlock& block : card.blocks) card_vp += block_vp(state, side, block, points);
            kind_total += std::min(card_vp, room(card.cap, card_total(card)));
        }
        const VpCap& cap = kind == CardKind::Primary ? m.vp_caps.primary : m.vp_caps.secondary;
        kind_total = std::min(kind_total, room(cap.battle, battle_used));
        kind_total = std::min(kind_total, room(cap.round, this_round_only ? round_used : 0));
        total += kind_total;
    }
    return total;
}

std::vector<int> objective_values(const GameState& state, Side side, std::span<const ScoringPoint> points) {
    std::vector<int> out;
    if (!state.mission) return out;
    out.assign(state.mission->objectives.size(), 0);
    if (points.empty()) return out;
    GameState scratch = state;
    std::vector<ObjectiveArea>& objectives = scratch.mission->objectives;
    for (std::size_t i = 0; i < objectives.size(); ++i) {
        const std::optional<Side> kept = objectives[i].controller;
        objectives[i].controller = side;
        const int with = forecast_vp(scratch, side, points);
        objectives[i].controller = std::nullopt;
        const int without = forecast_vp(scratch, side, points);
        objectives[i].controller = kept;
        out[i] = std::max(0, with - without);
    }
    return out;
}

}  // namespace wh40k::core
