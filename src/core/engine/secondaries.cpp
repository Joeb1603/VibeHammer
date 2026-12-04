// M127 (D-129): the secondary missions' engine (core/state/secondary.hpp, core/rules/secondaries.hpp). Step 6 (each
// player's ChooseSecondaryMissions, Side A first, revealed together), the draws at the start of a Tactical player's
// Command phase (each its RollDice{SecondaryDraw}, then WHEN DRAWN), the once-per-battle swap at the end of their
// Command phase, and at the end of each turn achieving (the turn's player first) and the turn player's discards for
// 1CP. What a player owes is queued in Secondaries::due and made one at a time as their decision, in order; a due that
// no longer applies is passed over, and whatever is left is dropped when the step ends.

#include <algorithm>
#include <string>

#include "core/engine/internal.hpp"
#include "core/rules/secondaries.hpp"

namespace wh40k::core::detail {

namespace {

Secondaries& secondaries(GameState& state) { return *state.mission->secondaries; }
SecondaryHand& hand_of(GameState& state, Side side) { return secondaries(state).hands[side_index(side)]; }

bool in(const std::vector<std::string>& names, std::string_view name) {
    return std::find(names.begin(), names.end(), name) != names.end();
}

// Whether a due can be made now (D-129: else it is passed over).
bool due_applies(const GameState& state, const SecondaryDue& due) {
    const SecondaryHand& hand = *secondary_hand(state, due.side);
    switch (due.step) {
        case SecondaryStep::Draw: return hand.mode == SecondaryMode::Tactical && !hand.deck.empty();
        case SecondaryStep::WhenDrawn: return secondary_active(state, due.side, due.card) && !hand.deck.empty();
        case SecondaryStep::Swap:
            return hand.mode == SecondaryMode::Tactical && !hand.swap_used && !hand.deck.empty() &&
                   state.command_points[side_index(due.side)] >= 1 && !active_secondaries(state, due.side).empty();
        case SecondaryStep::Achieve: {
            const std::optional<std::size_t> ci = secondary_card_index(state, due.side, due.card);
            return ci && state.mission->cards[*ci].active &&
                   secondary_conditions_met(state, *ci, static_cast<ScoringMoment>(due.moment), turn_side(state));
        }
        case SecondaryStep::Discard:
            return hand.mode == SecondaryMode::Tactical && !active_secondaries(state, due.side).empty();
    }
    return false;
}

std::optional<std::size_t> first_due(const GameState& state) {
    if (!has_secondaries(state)) return std::nullopt;
    const std::vector<SecondaryDue>& due = state.mission->secondaries->due;
    for (std::size_t i = 0; i < due.size(); ++i) {
        if (due_applies(state, due[i])) return i;
    }
    return std::nullopt;
}

// The due a decision answers (the first that applies), removed with every due passed over before it.
SecondaryDue take_due(GameState& state) {
    const std::optional<std::size_t> i = first_due(state);
    std::vector<SecondaryDue>& due = secondaries(state).due;
    const SecondaryDue out = due[*i];
    due.erase(due.begin(), due.begin() + static_cast<std::ptrdiff_t>(*i) + 1);
    return out;
}

void push_front(GameState& state, SecondaryDue due) {
    std::vector<SecondaryDue>& q = secondaries(state).due;
    q.insert(q.begin(), std::move(due));
}

// The card becomes active for `side` (a card drawn again after being shuffled back keeps its entry, D-129).
std::size_t activate(GameState& state, Side side, const std::string& name, SecondaryMode mode) {
    const SecondaryCard& def = *find_secondary_card(state, name);
    if (const std::optional<std::size_t> ci = secondary_card_index(state, side, name)) {
        state.mission->cards[*ci].active = true;
        return *ci;
    }
    state.mission->cards.push_back(secondary_scoring_card(state, def, side, mode));
    return state.mission->cards.size() - 1;
}

void deactivate(GameState& state, Side side, const std::string& name) {
    if (const std::optional<std::size_t> ci = secondary_card_index(state, side, name)) {
        state.mission->cards[*ci].active = false;
    }
}

// Back into the deck, in the deck's order.
void return_to_deck(GameState& state, Side side, const std::string& name) {
    std::vector<std::string>& deck = hand_of(state, side).deck;
    std::vector<std::string> ordered;
    for (const SecondaryCard& c : secondaries(state).deck) {
        if (c.name == name || in(deck, c.name)) ordered.push_back(c.name);
    }
    deck = std::move(ordered);
}

// A uniform pick among `n` cards from D6s (D-129): k dice read as a base-6 number, a value past the largest multiple of
// `n` rolled again.
std::size_t draw_index(DiceSource& dice, std::size_t n) {
    const int k = secondary_draw_dice(n);
    std::size_t range = 1;
    for (int i = 0; i < k; ++i) range *= 6;
    const std::size_t limit = n * (range / n);
    while (true) {
        std::size_t value = 0;
        for (int i = 0; i < k; ++i) value = value * 6 + static_cast<std::size_t>(dice.roll_d6() - 1);
        if (value < limit) return value % n;
    }
}

// WHEN DRAWN, for the card `side` has just drawn: its redraw (at once, or offered when "you can"), else its selections.
void when_drawn(GameState& state, Side side, const std::string& name, std::size_t ci, Events& events) {
    const SecondaryCard& def = *find_secondary_card(state, name);
    if (when_drawn_redraw_applies(state, side, def)) {
        if (def.when_drawn.optional) {
            push_front(state, SecondaryDue{side, SecondaryStep::WhenDrawn, name, 0});
            return;
        }
        secondary_redraw(state, side, name, events);
        return;
    }
    queue_card_rule_selections(state, ci, CardRuleWhen::WhenDrawn);
}

}  // namespace

void secondary_redraw(GameState& state, Side side, const std::string& name, Events& events) {
    const SecondaryCard& def = *find_secondary_card(state, name);
    SecondaryHand& hand = hand_of(state, side);
    deactivate(state, side, name);
    if (def.when_drawn.redraw == WhenDrawnRedraw::Discard) {
        hand.discarded.push_back(name);
        events.push_back(event::SecondaryMissionDiscarded{side, name, SecondaryDiscard::WhenDrawn,
                                                          state.command_points[side_index(side)]});
        push_front(state, SecondaryDue{side, SecondaryStep::Draw, {}, 0});
    } else {
        // "draw one new Secondary Mission card and shuffle this card back": back once the new card is drawn.
        events.push_back(event::SecondaryMissionDiscarded{side, name, SecondaryDiscard::ShuffledBack,
                                                          state.command_points[side_index(side)]});
        push_front(state, SecondaryDue{side, SecondaryStep::Draw, name, 0});
    }
}

// ---- Step 6 ----

std::optional<PendingDecision> secondary_choice_decision(const GameState& state) {
    if (!has_secondaries(state)) return std::nullopt;
    for (const Side side : {Side::A, Side::B}) {
        if (secondary_hand(state, side)->mode == SecondaryMode::Undecided) {
            return PendingDecision{side, decision::ChooseSecondaryMissions{}};
        }
    }
    return std::nullopt;
}

std::vector<GameAction> legal_for(const GameState& state, const decision::ChooseSecondaryMissions&) {
    std::vector<GameAction> out;
    out.push_back(action::ChooseSecondaryMissions{SecondaryMode::Tactical, {}});
    for (std::vector<std::string>& pair : fixed_pairs(state)) {
        out.push_back(action::ChooseSecondaryMissions{SecondaryMode::Fixed, std::move(pair)});
    }
    return out;
}

ValidationResult validate_details(const GameState& state, Side side, const action::ChooseSecondaryMissions& a) {
    if (state.pending->side != side) return ValidationResult::failure("D-129: it is the other player's choice");
    if (a.mode == SecondaryMode::Tactical) {
        if (!a.fixed.empty()) return ValidationResult::failure("D-129: a player using Tactical missions selects no Fixed ones");
        return ValidationResult::success();
    }
    if (a.mode != SecondaryMode::Fixed) return ValidationResult::failure("D-129: choose Fixed or Tactical missions");
    if (a.fixed.size() != 2 || a.fixed[0] == a.fixed[1]) {
        return ValidationResult::failure("D-129: a player using Fixed missions selects two different ones");
    }
    const std::vector<std::string> fixed = fixed_cards(state);
    for (const std::string& name : a.fixed) {
        if (!in(fixed, name)) return ValidationResult::failure("D-129: \"" + name + "\" cannot be a Fixed mission");
    }
    return ValidationResult::success();
}

void apply_details(GameState& state, Side side, const action::ChooseSecondaryMissions& a, DiceSource&, Events& events) {
    SecondaryHand& hand = hand_of(state, side);
    hand.mode = a.mode;
    hand.fixed = a.fixed;
    events.push_back(event::SecondaryMissionsChosen{side});  // noted down secretly
    if (secondary_hand(state, opponent(side))->mode == SecondaryMode::Undecided) return;
    // "Players then reveal these decisions": Fixed cards face-up and active; a Tactical deck shuffled face-down.
    event::SecondaryMissionsRevealed revealed;
    for (const Side s : {Side::A, Side::B}) {
        SecondaryHand& h = hand_of(state, s);
        revealed.modes[side_index(s)] = h.mode;
        revealed.fixed[side_index(s)] = h.fixed;
        if (h.mode == SecondaryMode::Tactical) {
            for (const SecondaryCard& c : secondaries(state).deck) h.deck.push_back(c.name);
        }
    }
    events.push_back(std::move(revealed));
    for (const Side s : {Side::A, Side::B}) {
        const std::vector<std::string> fixed = hand_of(state, s).fixed;
        for (const std::string& name : fixed) activate(state, s, name, SecondaryMode::Fixed);
    }
}

// ---- The steps' dues ----

void queue_secondary_draws(GameState& state, Side side) {
    if (!has_secondaries(state) || secondary_hand(state, side)->mode != SecondaryMode::Tactical) return;
    // "draw two Secondary Missions" (own decision: two each Command phase, as written).
    for (int i = 0; i < 2; ++i) secondaries(state).due.push_back(SecondaryDue{side, SecondaryStep::Draw, {}, 0});
}

void queue_secondary_swap(GameState& state, Side side) {
    if (!has_secondaries(state) || secondary_hand(state, side)->mode != SecondaryMode::Tactical) return;
    secondaries(state).due.push_back(SecondaryDue{side, SecondaryStep::Swap, {}, 0});
}

void queue_secondary_achieve(GameState& state, std::size_t ci, ScoringMoment moment) {
    const ScoringCard& card = state.mission->cards[ci];
    secondaries(state).due.push_back(
        SecondaryDue{card.side, SecondaryStep::Achieve, card.name, static_cast<std::uint8_t>(moment)});
}

void queue_secondary_discard(GameState& state, Side side) {
    if (secondary_hand(state, side)->mode != SecondaryMode::Tactical) return;
    secondaries(state).due.push_back(SecondaryDue{side, SecondaryStep::Discard, {}, 0});
}

void clear_secondary_dues(GameState& state) {
    if (!has_secondaries(state)) return;
    secondaries(state).due.clear();
    for (SecondaryHand& h : secondaries(state).hands) h.discard_cp_gained = false;
}

std::optional<PendingDecision> secondary_decision(const GameState& state) {
    const std::optional<std::size_t> i = first_due(state);
    if (!i) return std::nullopt;
    const SecondaryDue& due = state.mission->secondaries->due[*i];
    if (due.step == SecondaryStep::Draw) {
        return PendingDecision{due.side, decision::RollDice{RollKind::SecondaryDraw, UnitId{0}}};
    }
    return PendingDecision{due.side, decision::ResolveSecondary{due.step, due.card}};
}

// ---- A draw (RollDice{SecondaryDraw}) ----

void make_secondary_draw(GameState& state, Side side, DiceSource& dice, Events& events) {
    const SecondaryDue due = take_due(state);
    SecondaryHand& hand = hand_of(state, side);
    const std::size_t pick = draw_index(dice, hand.deck.size());
    const std::string name = hand.deck[pick];
    hand.deck.erase(hand.deck.begin() + static_cast<std::ptrdiff_t>(pick));
    if (!due.card.empty()) return_to_deck(state, side, due.card);  // WHEN DRAWN's shuffle back, after the new draw
    const std::size_t ci = activate(state, side, name, SecondaryMode::Tactical);
    events.push_back(event::SecondaryMissionDrawn{side, name});
    when_drawn(state, side, name, ci, events);
}

// ---- ResolveSecondary ----

std::vector<GameAction> legal_for(const GameState& state, const decision::ResolveSecondary& d) {
    std::vector<GameAction> out;
    const Side side = state.pending->side;
    switch (d.step) {
        case SecondaryStep::Achieve:
            out.push_back(action::ResolveSecondary{d.step, d.card});  // gain its VP (listed first)
            out.push_back(action::ResolveSecondary{d.step, std::nullopt});
            break;
        case SecondaryStep::WhenDrawn:
            out.push_back(action::ResolveSecondary{d.step, std::nullopt});  // keep it (listed first)
            out.push_back(action::ResolveSecondary{d.step, d.card});
            break;
        case SecondaryStep::Swap:
        case SecondaryStep::Discard:
            out.push_back(action::ResolveSecondary{d.step, std::nullopt});  // none (listed first)
            for (const std::size_t ci : active_secondaries(state, side)) {
                out.push_back(action::ResolveSecondary{d.step, state.mission->cards[ci].name});
            }
            break;
        case SecondaryStep::Draw:
            break;
    }
    return out;
}

ValidationResult validate_details(const GameState& state, Side side, const action::ResolveSecondary& a) {
    const auto& d = std::get<decision::ResolveSecondary>(state.pending->kind);
    if (a.step != d.step) return ValidationResult::failure("D-129: the decision is another secondary mission step");
    if (!a.card) return ValidationResult::success();
    switch (d.step) {
        case SecondaryStep::Achieve:
        case SecondaryStep::WhenDrawn:
            if (*a.card != d.card) return ValidationResult::failure("D-129: the decision is about \"" + d.card + "\"");
            return ValidationResult::success();
        case SecondaryStep::Swap:
            // "spend 1CP" (15.01: a player cannot spend CP they do not have).
            if (state.command_points[side_index(side)] < 1) {
                return ValidationResult::failure("D-129: the swap costs 1CP, and you have none");
            }
            [[fallthrough]];
        case SecondaryStep::Discard:
            if (!secondary_active(state, side, *a.card)) {
                return ValidationResult::failure("D-129: \"" + *a.card + "\" is not one of your active secondary missions");
            }
            return ValidationResult::success();
        case SecondaryStep::Draw:
            break;
    }
    return ValidationResult::failure("D-129: a draw is a roll");
}

void apply_details(GameState& state, Side side, const action::ResolveSecondary& a, DiceSource&, Events& events) {
    const SecondaryDue due = take_due(state);
    SecondaryHand& hand = hand_of(state, side);
    switch (a.step) {
        case SecondaryStep::WhenDrawn:
            if (a.card) {
                secondary_redraw(state, side, *a.card, events);
            } else if (const std::optional<std::size_t> ci = secondary_card_index(state, side, due.card)) {
                queue_card_rule_selections(state, *ci, CardRuleWhen::WhenDrawn);  // kept: its selections
            }
            return;
        case SecondaryStep::Swap:
            if (!a.card) return;
            // "(Once per battle) ... spend 1CP to discard one of your active Secondary Mission cards and draw one new".
            hand.swap_used = true;
            state.command_points[side_index(side)] -= 1;
            deactivate(state, side, *a.card);
            hand.discarded.push_back(*a.card);
            events.push_back(event::SecondaryMissionDiscarded{side, *a.card, SecondaryDiscard::Swap,
                                                              state.command_points[side_index(side)]});
            push_front(state, SecondaryDue{side, SecondaryStep::Draw, {}, 0});
            return;
        case SecondaryStep::Achieve: {
            if (!a.card) return;  // kept, without its VP
            const std::size_t ci = *secondary_card_index(state, side, *a.card);
            const int vp = score_card_due_blocks(state, ci, static_cast<ScoringMoment>(due.moment), events);
            deactivate(state, side, *a.card);
            hand.achieved.push_back(*a.card);
            events.push_back(event::SecondaryMissionAchieved{side, *a.card, vp});
            return;
        }
        case SecondaryStep::Discard:
            if (!a.card) return;
            deactivate(state, side, *a.card);
            hand.discarded.push_back(*a.card);
            if (!hand.discard_cp_gained) {
                hand.discard_cp_gained = true;  // "If you do, you gain 1CP" (own decision: once for the step)
                state.command_points[side_index(side)] += 1;
            }
            events.push_back(event::SecondaryMissionDiscarded{side, *a.card, SecondaryDiscard::EndOfTurn,
                                                              state.command_points[side_index(side)]});
            push_front(state, SecondaryDue{side, SecondaryStep::Discard, {}, 0});  // one or more: another
            return;
        case SecondaryStep::Draw:
            return;
    }
}

// ---- The End of Turn step ----

bool secondary_progress(GameState& state, Events& events) {
    if (state.flow.stage != Stage::EndOfTurn || !has_secondaries(state) || state.flow.end_of_turn_rules_done) {
        return false;
    }
    // The End of Turn step's rules run here, before the step ends, so that achieving and discarding can be decisions
    // with this turn's tags and history still in place (D-129).
    end_of_turn_rules(state, events);
    state.flow.end_of_turn_rules_done = true;
    return true;
}

}  // namespace wh40k::core::detail
