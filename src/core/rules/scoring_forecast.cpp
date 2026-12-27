#include "core/rules/scoring_forecast.hpp"

#include <algorithm>
#include <array>
#include <limits>
#include <optional>
#include <utility>
#include <vector>

#include "core/model/keywords.hpp"
#include "core/rules/characteristics.hpp"
#include "core/state/mission_queries.hpp"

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

namespace {

// forecast_vp; with `per_card`, each card's share of it as counted (Mission::cards order), the caps taken off the later
// cards first.
int forecast(const GameState& state, Side side, std::span<const ScoringPoint> points, int now, std::vector<int>* per_card) {
    if (per_card != nullptr) per_card->assign(state.mission ? state.mission->cards.size() : 0, 0);
    if (!state.mission || points.empty()) return 0;
    const Mission& m = *state.mission;
    // D-084's house card: no caps (score_house_card).
    int total = 0;
    for (const ScoringBlock& block : house_scoring_card(m, side).blocks) total += block_vp(state, side, block, points);
    const bool this_round_only =
        std::all_of(points.begin(), points.end(), [now](const ScoringPoint& p) { return p.round == now; });
    for (const CardKind kind : {CardKind::Primary, CardKind::Secondary}) {
        int kind_total = 0;
        int battle_used = 0;
        int round_used = 0;
        std::vector<std::pair<std::size_t, int>> counted;
        for (std::size_t c = 0; c < m.cards.size(); ++c) {
            const ScoringCard& card = m.cards[c];
            if (card.side != side || card.kind != kind) continue;
            battle_used += card_total(card);
            round_used += scored_in_round(card, now);
            if (!card.active) continue;
            int card_vp = 0;
            for (const ScoringBlock& block : card.blocks) card_vp += block_vp(state, side, block, points);
            card_vp = std::min(card_vp, room(card.cap, card_total(card)));
            kind_total += card_vp;
            counted.emplace_back(c, card_vp);
        }
        const VpCap& cap = kind == CardKind::Primary ? m.vp_caps.primary : m.vp_caps.secondary;
        kind_total = std::min(kind_total, room(cap.battle, battle_used));
        kind_total = std::min(kind_total, room(cap.round, this_round_only ? round_used : 0));
        total += kind_total;
        if (per_card == nullptr) continue;
        for (const auto& [c, vp] : counted) {
            (*per_card)[c] = std::min(vp, kind_total);
            kind_total -= (*per_card)[c];
        }
    }
    return total;
}

}  // namespace

int forecast_vp(const GameState& state, Side side, std::span<const ScoringPoint> points) {
    return forecast(state, side, points, state.flow.battle_round, nullptr);
}

int count_forecast_vp(GameState& scratch, Side side, std::span<const ScoringPoint> points) {
    int total = 0;
    std::vector<int> per_card;
    for (std::size_t first = 0; first < points.size();) {
        const int round = points[first].round;
        std::size_t last = first;
        while (last < points.size() && points[last].round == round) ++last;
        total += forecast(scratch, side, points.subspan(first, last - first), round, &per_card);
        for (std::size_t c = 0; c < per_card.size(); ++c) {
            if (per_card[c] <= 0 || round < 1) continue;
            ScoringCard& card = scratch.mission->cards[c];
            // D-129: a Tactical card achieved is discarded; a Fixed one goes on scoring.
            if (card.kind == CardKind::Secondary && scratch.mission->secondaries &&
                scratch.mission->secondaries->hands[side_index(side)].mode != SecondaryMode::Fixed) {
                card.active = false;
            }
            std::vector<int>& by_round = card.vp_by_round;
            if (by_round.size() < static_cast<std::size_t>(round)) by_round.resize(static_cast<std::size_t>(round), 0);
            by_round[static_cast<std::size_t>(round - 1)] += per_card[c];
        }
        first = last;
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

int destroy_value(const GameState& state, Side side, UnitId target, std::optional<UnitId> by) {
    if (!state.mission || state.result) return 0;
    const int round = state.flow.battle_round;
    const Side player = state.flow.turn_in_round == 0 ? state.first_turn : opponent(state.first_turn);
    const std::vector<ScoringPoint> points = scorings_after_turn(state, player, round);
    if (points.empty()) return 0;
    const Unit* unit = state.find_unit(target);
    if (unit == nullptr || is_destroyed(*unit)) return 0;
    GameState scratch = state;
    Unit* u = scratch.find_unit(target);
    const int turn = battle_turn(scratch);
    if (MissionState* ms = mission_state_mut(scratch); ms != nullptr && turn > 0) {
        for (const Model& m : u->models) {
            const bool character = is_character(*u, m);
            ms->history.destroyed_models.push_back(
                DestroyedModel{u->id, m.id, u->side, turn, character, wounds_characteristic(*u, m)});
            if (character) ++ms->history.character_models_destroyed[side_index(u->side)];
        }
        DestroyedUnit record;
        record.unit = target;
        record.side = u->side;
        record.turn = turn;
        if (by != target) record.by = by;
        if (record.by) {
            if (const Unit* b = scratch.find_unit(*record.by); b != nullptr) {
                record.by_within_range_of = objectives_in_range(scratch, *b);
            }
        }
        if (const UnitTurnStart* start = turn_start_of(scratch, target); start != nullptr) {
            record.started_within_range_of = start->objectives;
            record.started_within_areas = start->terrain_areas;
        }
        record.starting_strength = u->starting_strength;
        ms->history.destroyed_units.push_back(std::move(record));
        ms->history.left_battlefield.push_back(LeftBattlefield{target, u->side, turn, LeftHow::Destroyed});
    }
    u->models.clear();  // Rules Appendix, Destroyed: destroyed models are removed
    return std::max(0, forecast_vp(scratch, side, points) - forecast_vp(state, side, points));
}

std::vector<std::size_t> objectives_for_row(const GameState& state, std::size_t card, std::size_t block,
                                            std::size_t row) {
    std::vector<std::size_t> out;
    if (!state.mission || card >= state.mission->cards.size()) return out;
    const ScoringCard& c = state.mission->cards[card];
    if (block >= c.blocks.size() || row >= c.blocks[block].rows.size()) return out;
    // A row already achieved (its VP capped, or a lower row of an `or` chain) needs no objective's control.
    const std::vector<RowOutcome> now = evaluate_block(state, c.side, c.blocks[block]);
    if (row < now.size() && now[row].achieved) return out;
    GameState scratch = state;
    std::vector<ObjectiveArea>& objectives = scratch.mission->objectives;
    const ScoringBlock& b = scratch.mission->cards[card].blocks[block];
    for (std::size_t i = 0; i < objectives.size(); ++i) {
        if (objectives[i].controller == c.side) continue;
        const std::optional<Side> kept = objectives[i].controller;
        objectives[i].controller = c.side;
        const std::vector<RowOutcome> rows = evaluate_block(scratch, c.side, b);
        if (row < rows.size() && rows[row].achieved) out.push_back(i);
        objectives[i].controller = kept;
    }
    return out;
}

std::vector<KillValue> kill_values(const GameState& state, Side side, std::span<const ScoringPoint> points,
                                   std::optional<UnitId> by) {
    std::vector<KillValue> out;
    const Side them = opponent(side);
    for (const Unit& u : state.units) {
        if (u.side == them && !u.models.empty()) out.push_back(KillValue{u.id, 0});
    }
    if (out.empty() || points.empty() || !state.mission || !state.mission->state) return out;
    const int ours = forecast_vp(state, side, points);
    const int theirs = forecast_vp(state, them, points);
    std::vector<std::size_t> by_within;
    if (by) {
        if (const Unit* b = state.find_unit(*by)) by_within = objectives_in_range(state, *b);
    }
    const int turn = battle_turn(state);
    GameState scratch = state;
    for (KillValue& k : out) {
        const Unit* u = state.find_unit(k.unit);
        TurnHistory& h = scratch.mission->state->history;
        const TurnHistory kept = h;
        DestroyedUnit record;
        record.unit = u->id;
        record.side = u->side;
        record.turn = turn;
        record.by = by;
        record.by_within_range_of = by_within;
        if (const UnitTurnStart* start = turn_start_of(state, u->id)) {
            record.started_within_range_of = start->objectives;
            record.started_within_areas = start->terrain_areas;
        }
        record.starting_strength = u->starting_strength;
        h.destroyed_units.push_back(std::move(record));
        h.left_battlefield.push_back(LeftBattlefield{u->id, u->side, turn, LeftHow::Destroyed});
        for (const Model& m : u->models) {
            const bool character = is_character(*u, m);
            h.destroyed_models.push_back(
                DestroyedModel{u->id, m.id, u->side, turn, character, wounds_characteristic(*u, m)});
            if (character) ++h.character_models_destroyed[side_index(u->side)];
        }
        // Rules Appendix, Destroyed: its models are removed, for the rows that count units where they stand.
        std::vector<Model> models;
        models.swap(scratch.find_unit(k.unit)->models);
        k.vp = (forecast_vp(scratch, side, points) - ours) - (forecast_vp(scratch, them, points) - theirs);
        models.swap(scratch.find_unit(k.unit)->models);
        h = kept;
    }
    return out;
}

}  // namespace wh40k::core
