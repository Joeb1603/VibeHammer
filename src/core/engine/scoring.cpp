// M121 (D-123): scoring the mission cards at the moments the rules put mission rules (08.01 for D-084's house mission,
// 08.05 the end of the Command phase, the End of Turn step 07.02, the end of the last battle round 07.03, the end of
// the battle), after the other rules triggered there; the turn's player first, then their opponent (own decision,
// D-123: the Companion's order for secondaries). Each block's rows are combined (core/rules/scoring.hpp) and the caps
// applied: the block's "up to", the card's, the source's per battle round and over the battle (VP over them are
// ignored).

#include <algorithm>
#include <limits>

#include "core/engine/internal.hpp"
#include "core/rules/scoring.hpp"
#include "core/rules/secondaries.hpp"

namespace wh40k::core::detail {

namespace {

// The VP still allowed by a cap (`used` already scored); unlimited without one.
int room(const std::optional<int>& cap, int used) {
    return cap ? std::max(0, *cap - used) : std::numeric_limits<int>::max();
}

int card_total(const ScoringCard& card) {
    int t = 0;
    for (const int v : card.vp_by_round) t += v;
    return t;
}

// The VP `side` has scored from `kind` cards: over the battle, and in battle round `round`.
std::pair<int, int> source_totals(const Mission& m, Side side, CardKind kind, int round) {
    int battle = 0;
    int in_round = 0;
    for (const ScoringCard& c : m.cards) {
        if (c.side != side || c.kind != kind) continue;
        battle += card_total(c);
        if (round >= 1 && static_cast<std::size_t>(round) <= c.vp_by_round.size()) {
            in_round += c.vp_by_round[static_cast<std::size_t>(round - 1)];
        }
    }
    return {battle, in_round};
}

int side_card_total(const Mission& m, Side side) {
    int t = 0;
    for (const ScoringCard& c : m.cards) {
        if (c.side == side) t += card_total(c);
    }
    return t;
}

void score_block(GameState& state, std::size_t ci, std::size_t bi, Events& events) {
    Mission& m = *state.mission;
    const std::vector<RowOutcome> rows = evaluate_block(state, m.cards[ci].side, m.cards[ci].blocks[bi]);
    // The round the VP count in: the current one (the end of the battle is in the last battle round, own decision).
    const int round = std::clamp(state.flow.battle_round, 1, state.battle_rounds);
    int block_used = 0;
    for (std::size_t ri = 0; ri < rows.size(); ++ri) {
        if (!rows[ri].achieved) continue;
        ScoringCard& card = m.cards[ci];
        const VpCap& source = card.kind == CardKind::Primary ? m.vp_caps.primary : m.vp_caps.secondary;
        const auto [battle_used, round_used] = source_totals(m, card.side, card.kind, round);
        const int allowed = std::min({room(card.blocks[bi].cap, block_used), room(card.cap, card_total(card)),
                                      room(source.battle, battle_used), room(source.round, round_used)});
        const int gained = std::min(rows[ri].vp, allowed);
        block_used += gained;
        if (card.vp_by_round.size() < static_cast<std::size_t>(state.battle_rounds)) {
            card.vp_by_round.resize(static_cast<std::size_t>(state.battle_rounds), 0);
        }
        card.vp_by_round[static_cast<std::size_t>(round - 1)] += gained;
        events.push_back(event::MissionVpScored{card.side, ci, card.name, bi, ri,
                                                static_cast<int>(rows[ri].items.size()), gained, rows[ri].vp - gained,
                                                side_card_total(m, card.side)});
    }
}

// D-084 (re-expressed in M121): the house mission's card for the turn's player, scored at the start of their Command
// phase; each row is one objective, scored as before (VictoryPointsScored, Mission::objective_vp).
void score_house_card(GameState& state, Side side, ScoringMoment moment, Side turn_side, Events& events) {
    Mission& m = *state.mission;
    const ScoringCard card = house_scoring_card(m, side);
    for (const ScoringBlock& block : card.blocks) {
        if (!block_due(state, block, side, moment, turn_side)) continue;
        const std::vector<RowOutcome> rows = evaluate_block(state, side, block);
        for (std::size_t ri = 0; ri < rows.size(); ++ri) {
            if (!rows[ri].achieved) continue;
            const std::size_t objective = *block.rows[ri].test.count.objective.index;
            m.objective_vp[side_index(side)] += rows[ri].vp;
            events.push_back(event::VictoryPointsScored{side, objective, m.objectives[objective].name, rows[ri].vp,
                                                        m.objective_vp[side_index(side)]});
        }
    }
}

// M127 (D-129): a Tactical secondary card scores only when its player achieves it (their decision).
bool is_tactical_secondary(const GameState& state, const ScoringCard& card) {
    return card.kind == CardKind::Secondary && has_secondaries(state) &&
           secondary_hand(state, card.side)->mode == SecondaryMode::Tactical &&
           find_secondary_card(state, card.name) != nullptr;
}

}  // namespace

void score_mission(GameState& state, ScoringMoment moment, Events& events) {
    if (!state.mission) return;
    const Side turn_side = core::turn_side(state);
    for (const Side side : {turn_side, opponent(turn_side)}) {
        score_house_card(state, side, moment, turn_side, events);
        for (std::size_t ci = 0; ci < state.mission->cards.size(); ++ci) {
            const ScoringCard& card = state.mission->cards[ci];
            if (card.side != side || !card.active) continue;  // M127 (D-129): an inactive secondary card scores nothing
            if (is_tactical_secondary(state, card)) {
                // M127 (D-129): "if you met the conditions ... you can gain the VP": the player's decision.
                if (secondary_conditions_met(state, ci, moment, turn_side)) queue_secondary_achieve(state, ci, moment);
                continue;
            }
            for (std::size_t bi = 0; bi < state.mission->cards[ci].blocks.size(); ++bi) {
                if (block_due(state, state.mission->cards[ci].blocks[bi], side, moment, turn_side)) {
                    score_block(state, ci, bi, events);
                }
            }
        }
        // M127 (D-129): then, at the end of their own turn, the turn's player can discard Tactical cards for 1CP.
        if (moment == ScoringMoment::EndOfTurn && side == turn_side && has_secondaries(state)) {
            queue_secondary_discard(state, side);
        }
    }
}

int score_card_due_blocks(GameState& state, std::size_t ci, ScoringMoment moment, Events& events) {
    const Side turn_side = core::turn_side(state);
    const int before = card_total(state.mission->cards[ci]);
    for (std::size_t bi = 0; bi < state.mission->cards[ci].blocks.size(); ++bi) {
        if (block_due(state, state.mission->cards[ci].blocks[bi], state.mission->cards[ci].side, moment, turn_side)) {
            score_block(state, ci, bi, events);
        }
    }
    return card_total(state.mission->cards[ci]) - before;
}

}  // namespace wh40k::core::detail
