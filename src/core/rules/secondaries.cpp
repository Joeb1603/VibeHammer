// M127 (D-129): the secondary missions' read-only side (core/rules/secondaries.hpp).

#include "core/rules/secondaries.hpp"

#include <algorithm>
#include <string>

#include "core/data/load_error.hpp"
#include "core/state/mission_pack.hpp"

namespace wh40k::core {

namespace {

[[noreturn]] void fail(std::string_view where, const std::string& what) {
    throw DataError(std::string(where) + ": D-129: " + what);
}

bool deck_has(const Secondaries& s, std::string_view name) {
    return std::any_of(s.deck.begin(), s.deck.end(), [name](const SecondaryCard& c) { return c.name == name; });
}

// The moments a secondary card's block can be scored at: the ends of turns and of the last battle round (the
// Companion's "Achieving Secondary Missions").
bool secondary_trigger(ScoringTrigger t) {
    return t == ScoringTrigger::EndOfYourTurn || t == ScoringTrigger::EndOfATurn ||
           t == ScoringTrigger::EndOfOpponentsTurn || t == ScoringTrigger::EndOfOpponentsTurnOrLastRound;
}

}  // namespace

bool has_secondaries(const GameState& state) {
    return state.mission && state.mission->secondaries.has_value();
}

const SecondaryHand* secondary_hand(const GameState& state, Side side) {
    if (!has_secondaries(state)) return nullptr;
    return &state.mission->secondaries->hands[side_index(side)];
}

const SecondaryCard* find_secondary_card(const GameState& state, std::string_view name) {
    if (!has_secondaries(state)) return nullptr;
    for (const SecondaryCard& c : state.mission->secondaries->deck) {
        if (c.name == name) return &c;
    }
    return nullptr;
}

std::optional<std::size_t> secondary_card_index(const GameState& state, Side side, std::string_view name) {
    if (!state.mission) return std::nullopt;
    const std::vector<ScoringCard>& cards = state.mission->cards;
    for (std::size_t i = 0; i < cards.size(); ++i) {
        if (cards[i].kind == CardKind::Secondary && cards[i].side == side && cards[i].name == name) return i;
    }
    return std::nullopt;
}

std::vector<std::size_t> active_secondaries(const GameState& state, Side side) {
    std::vector<std::size_t> out;
    if (!state.mission) return out;
    const std::vector<ScoringCard>& cards = state.mission->cards;
    for (std::size_t i = 0; i < cards.size(); ++i) {
        if (cards[i].kind == CardKind::Secondary && cards[i].side == side && cards[i].active) out.push_back(i);
    }
    return out;
}

bool secondary_active(const GameState& state, Side side, std::string_view name) {
    const std::optional<std::size_t> i = secondary_card_index(state, side, name);
    return i && state.mission->cards[*i].active;
}

std::vector<std::string> fixed_cards(const GameState& state) {
    std::vector<std::string> out;
    if (!has_secondaries(state)) return out;
    for (const SecondaryCard& c : state.mission->secondaries->deck) {
        if (c.fixed) out.push_back(c.name);
    }
    return out;
}

std::vector<std::vector<std::string>> fixed_pairs(const GameState& state) {
    const std::vector<std::string> cards = fixed_cards(state);
    std::vector<std::vector<std::string>> out;
    for (std::size_t i = 0; i < cards.size(); ++i) {
        for (std::size_t j = i + 1; j < cards.size(); ++j) out.push_back({cards[i], cards[j]});
    }
    return out;
}

bool when_drawn_redraw_applies(const GameState& state, Side side, const SecondaryCard& card) {
    const WhenDrawn& w = card.when_drawn;
    if (w.redraw == WhenDrawnRedraw::None) return false;
    const SecondaryHand* hand = secondary_hand(state, side);
    if (hand == nullptr || hand->deck.empty()) return false;  // own decision: nothing to draw, no redraw
    if (w.first_round && state.flow.battle_round != 1) return false;
    if (!w.if_active.empty() && !secondary_active(state, side, w.if_active)) return false;
    if (w.if_test) {
        ScoringBlock block;
        ScoringRow row;
        row.test = *w.if_test;
        row.vp = 1;
        block.rows.push_back(std::move(row));
        if (!evaluate_block(state, side, block).front().achieved) return false;
    }
    return true;
}

ScoringCard secondary_scoring_card(const GameState& state, const SecondaryCard& card, Side side, SecondaryMode mode) {
    ScoringCard out;
    out.name = card.name;
    out.side = side;
    out.kind = CardKind::Secondary;
    if (mode == SecondaryMode::Fixed && card.fixed) {
        out.blocks = *card.fixed;
        // The Companion's step 14: "a maximum of 20VP per Fixed Secondary Mission card".
        if (state.mission) out.cap = state.mission->vp_caps.fixed_card;
    } else {
        out.blocks = card.tactical;
    }
    out.rules = card.rules;
    return out;
}

bool secondary_conditions_met(const GameState& state, std::size_t ci, ScoringMoment moment, Side turn_side) {
    const ScoringCard& card = state.mission->cards[ci];
    for (const ScoringBlock& block : card.blocks) {
        if (!block_due(state, block, card.side, moment, turn_side)) continue;
        for (const RowOutcome& r : evaluate_block(state, card.side, block)) {
            if (r.achieved) return true;
        }
    }
    return false;
}

int secondary_draw_dice(std::size_t n) {
    int k = 1;
    std::size_t range = 6;
    while (range < n) {
        range *= 6;
        ++k;
    }
    return k;
}

void check_secondary_data(const GameState& state, std::string_view where) {
    if (!has_secondaries(state)) {
        for (const ActionDefinition& a : state.actions) {
            if (!a.secondary.empty()) fail(where, "action \"" + a.name + "\" belongs to a secondary card, but there is no deck");
        }
        return;
    }
    const Secondaries& s = *state.mission->secondaries;
    const std::string dwhere = std::string(where) + ".secondaries";
    if (!is_mission_pack(state)) fail(dwhere, "a secondary deck is played in a mission-pack game (D-128)");
    if (s.deck.empty()) fail(dwhere, "the secondary deck has cards");
    GameState scratch = state;
    scratch.mission->cards.clear();
    scratch.mission->selections_due.clear();  // D-183: they index the game's own cards, checked with those (M122)
    for (std::size_t i = 0; i < s.deck.size(); ++i) {
        const SecondaryCard& c = s.deck[i];
        const std::string cwhere = dwhere + ".deck[" + std::to_string(i) + "]";
        if (c.name.empty()) fail(cwhere, "a card has a name");
        for (std::size_t j = 0; j < i; ++j) {
            if (s.deck[j].name == c.name) fail(cwhere, "card \"" + c.name + "\" is in the deck twice");
        }
        if (c.tactical.empty()) fail(cwhere, "card \"" + c.name + "\" has Tactical blocks");
        if (c.fixed && c.fixed->empty()) fail(cwhere, "card \"" + c.name + "\"'s Fixed mission has blocks");
        for (const std::vector<ScoringBlock>* blocks : {&c.tactical, c.fixed ? &*c.fixed : nullptr}) {
            if (blocks == nullptr) continue;
            for (const ScoringBlock& b : *blocks) {
                if (!secondary_trigger(b.trigger)) {
                    fail(cwhere, "card \"" + c.name + "\" scores at " + std::string(scoring_trigger_name(b.trigger)) +
                                     ": a secondary mission is achieved at the end of a turn");
                }
            }
        }
        const WhenDrawn& w = c.when_drawn;
        if (w.redraw == WhenDrawnRedraw::None &&
            (w.optional || w.first_round || !w.if_active.empty() || w.if_test.has_value())) {
            fail(cwhere, "card \"" + c.name + "\"'s WHEN DRAWN conditions have no redraw");
        }
        if (!w.if_active.empty() && !deck_has(s, w.if_active)) {
            fail(cwhere, "card \"" + c.name + "\"'s WHEN DRAWN names \"" + w.if_active + "\", which is not in the deck");
        }
        for (const SecondaryMode mode : {SecondaryMode::Tactical, SecondaryMode::Fixed}) {
            if (mode == SecondaryMode::Fixed && !c.fixed) continue;
            ScoringCard card = secondary_scoring_card(state, c, Side::A, mode);
            card.cap.reset();
            scratch.mission->cards.push_back(std::move(card));
        }
        if (w.if_test) {
            ScoringCard probe;
            probe.name = c.name + " (WHEN DRAWN)";
            probe.kind = CardKind::Secondary;
            ScoringBlock block;
            ScoringRow row;
            row.test = *w.if_test;
            row.vp = 1;
            block.rows.push_back(std::move(row));
            probe.blocks.push_back(std::move(block));
            scratch.mission->cards.push_back(std::move(probe));
        }
    }
    check_scoring_data(scratch, dwhere);
    for (const ActionDefinition& a : state.actions) {
        if (!a.secondary.empty() && !deck_has(s, a.secondary)) {
            fail(dwhere, "action \"" + a.name + "\" belongs to \"" + a.secondary + "\", which is not in the deck");
        }
    }
    for (const Side side : {Side::A, Side::B}) {
        const SecondaryHand& h = s.hands[side_index(side)];
        const std::string hwhere = dwhere + ".hands[" + std::to_string(side_index(side)) + "]";
        for (const std::vector<std::string>* names : {&h.fixed, &h.deck, &h.discarded, &h.achieved}) {
            for (const std::string& n : *names) {
                if (!deck_has(s, n)) fail(hwhere, "\"" + n + "\" is not in the deck");
            }
        }
        if (h.mode == SecondaryMode::Fixed && h.fixed.size() != 2) fail(hwhere, "a player using Fixed missions has two");
        if (h.mode != SecondaryMode::Fixed && !h.fixed.empty()) fail(hwhere, "only a player using Fixed missions has them");
        for (const std::string& n : h.fixed) {
            const SecondaryCard* c = find_secondary_card(state, n);
            if (c != nullptr && !c->fixed) fail(hwhere, "\"" + n + "\" cannot be a Fixed mission");
        }
    }
    for (const ScoringCard& card : state.mission->cards) {
        if (card.kind == CardKind::Secondary && !deck_has(s, card.name)) {
            fail(dwhere, "secondary card \"" + card.name + "\" is not in the deck");
        }
    }
}

}  // namespace wh40k::core
