// M122 (D-124): the cards' rules beyond scoring (core/state/card_rules.hpp). Selections are queued when their moment
// comes (the start of the battle, the start or end of the card player's turn) and made one at a time as their player's
// decision (SelectCardItems), in the order queued; a due with nothing to select is passed over, and whatever is left is
// dropped when the step ends. "Each time" triggers apply at once, where the engine records the destruction (D-121) or
// the end of the move (03.01).

#include <algorithm>
#include <string>

#include "core/engine/internal.hpp"
#include "core/engine/mission_state.hpp"
#include "core/model/keywords.hpp"
#include "core/rules/card_rules.hpp"
#include "core/state/mission_queries.hpp"
#include "core/state/queries.hpp"

namespace wh40k::core::detail {

namespace {

bool has_rules(const GameState& state) {
    if (!state.mission || !state.mission->state) return false;
    return std::any_of(state.mission->cards.begin(), state.mission->cards.end(),
                       [](const ScoringCard& c) { return !c.rules.empty(); });
}

MissionSubject subject_of(ItemKind kind, std::uint32_t item) {
    switch (kind) {
        case ItemKind::Objective: return objective_subject(item);
        case ItemKind::TerrainArea: return area_subject(item);
        default: return unit_subject(UnitId{item});
    }
}

// The index of the first due the decision answers (card, rule, unit, objective), or none.
std::optional<std::size_t> due_index(const GameState& state, std::size_t card, std::size_t rule,
                                     std::optional<UnitId> unit, std::optional<std::size_t> objective) {
    const std::vector<SelectionDue>& dues = state.mission->selections_due;
    for (std::size_t i = 0; i < dues.size(); ++i) {
        if (dues[i].card == card && dues[i].rule == rule && dues[i].unit == unit && dues[i].objective == objective) {
            return i;
        }
    }
    return std::nullopt;
}

// Every subset of `candidates` with between `min` and `max` items, largest first, each in candidate order; `limit`
// bounds the list (D-124: past it, the answers are templates: the first `k` candidates for each size, and each candidate
// alone).
void subsets(const std::vector<std::uint32_t>& candidates, int min, int max, std::size_t limit,
             std::vector<std::vector<std::uint32_t>>& out) {
    const int n = static_cast<int>(candidates.size());
    for (int k = max; k >= min; --k) {
        if (k == 0) {
            out.emplace_back();
            continue;
        }
        std::vector<int> idx(static_cast<std::size_t>(k));
        for (int i = 0; i < k; ++i) idx[static_cast<std::size_t>(i)] = i;
        while (true) {
            if (out.size() >= limit) return;
            std::vector<std::uint32_t> pick;
            for (const int i : idx) pick.push_back(candidates[static_cast<std::size_t>(i)]);
            out.push_back(std::move(pick));
            int i = k - 1;
            while (i >= 0 && idx[static_cast<std::size_t>(i)] == n - k + i) --i;
            if (i < 0) break;
            ++idx[static_cast<std::size_t>(i)];
            for (int j = i + 1; j < k; ++j) idx[static_cast<std::size_t>(j)] = idx[static_cast<std::size_t>(j - 1)] + 1;
        }
    }
}

std::uint64_t subset_count(int n, int min, int max) {
    std::uint64_t total = 0;
    for (int k = min; k <= max; ++k) {
        std::uint64_t c = 1;
        for (int i = 0; i < k; ++i) {
            c = c * static_cast<std::uint64_t>(n - i) / static_cast<std::uint64_t>(i + 1);
            if (c > 100000) return 100000;
        }
        total += c;
        if (total > 100000) return 100000;
    }
    return total;
}

constexpr std::size_t kMaxListedSelections = 256;

}  // namespace

void queue_card_selections(GameState& state, CardRuleWhen when, Side side) {
    if (!has_rules(state)) return;
    for (std::size_t ci = 0; ci < state.mission->cards.size(); ++ci) {
        // M127 (D-129): a secondary card no longer active has no rules.
        if (state.mission->cards[ci].side == side && state.mission->cards[ci].active) {
            queue_card_rule_selections(state, ci, when);
        }
    }
}

void queue_card_rule_selections(GameState& state, std::size_t ci, CardRuleWhen when) {
    Mission& m = *state.mission;
    const Side side = m.cards[ci].side;
    for (std::size_t ri = 0; ri < m.cards[ci].rules.size(); ++ri) {
        const CardRule& r = m.cards[ci].rules[ri];
        if (r.when != when) continue;
        if (r.for_each_objective) {
            // M128 (D-130): "For each objective, you can select ...": one selection each, in objective order.
            for (std::size_t o = 0; o < m.objectives.size(); ++o) {
                m.selections_due.push_back(SelectionDue{ci, ri, std::nullopt, o});
            }
            continue;
        }
        if (r.for_each_unit_tagged.empty()) {
            m.selections_due.push_back(SelectionDue{ci, ri, std::nullopt, std::nullopt});
            continue;
        }
        // "For each of your <tag> units": one selection each, in unit order.
        for (const Unit& u : state.units) {
            if (u.side == side && !is_destroyed(u) && has_tag(state, r.for_each_unit_tagged, unit_subject(u.id), side)) {
                m.selections_due.push_back(SelectionDue{ci, ri, u.id, std::nullopt});
            }
        }
    }
}

void clear_card_selections(GameState& state) {
    if (state.mission) state.mission->selections_due.clear();
}

std::optional<PendingDecision> card_selection_decision(const GameState& state) {
    if (!state.mission) return std::nullopt;
    for (const SelectionDue& due : state.mission->selections_due) {
        if (const std::optional<CardSelection> s = card_selection(state, due)) {
            return PendingDecision{s->side, decision::SelectCardItems{due.card, due.rule, due.unit, due.objective}};
        }
    }
    return std::nullopt;
}

std::vector<GameAction> legal_for(const GameState& state, const decision::SelectCardItems& d) {
    std::vector<GameAction> out;
    const std::optional<CardSelection> s = card_selection(state, SelectionDue{d.card, d.rule, d.unit, d.objective});
    if (!s) return out;
    std::vector<std::vector<std::uint32_t>> picks;
    const int n = static_cast<int>(s->candidates.size());
    if (subset_count(n, s->min, s->max) <= kMaxListedSelections) {
        subsets(s->candidates, s->min, s->max, kMaxListedSelections, picks);
    } else {
        // Templates (D-124): the first k candidates for each size, then each candidate alone.
        for (int k = s->max; k >= s->min; --k) {
            picks.emplace_back(s->candidates.begin(), s->candidates.begin() + k);
        }
        if (s->min <= 1 && s->max >= 1) {
            for (int i = 1; i < n; ++i) picks.push_back({s->candidates[static_cast<std::size_t>(i)]});
        }
    }
    for (std::vector<std::uint32_t>& p : picks) {
        out.push_back(action::SelectCardItems{d.card, d.rule, d.unit, std::move(p), d.objective});
    }
    return out;
}

ValidationResult validate_details(const GameState& state, Side, const action::SelectCardItems& a) {
    const auto& d = std::get<decision::SelectCardItems>(state.pending->kind);
    if (a.card != d.card || a.rule != d.rule || a.unit != d.unit || a.objective != d.objective) {
        return ValidationResult::failure("D-124: the decision is another card rule's selection");
    }
    const std::optional<CardSelection> s = card_selection(state, SelectionDue{d.card, d.rule, d.unit, d.objective});
    if (!s) return ValidationResult::failure("D-124: there is nothing to select");
    const std::string& name = state.mission->cards[a.card].name;
    const int n = static_cast<int>(a.items.size());
    if (n < s->min || n > s->max) {
        return ValidationResult::failure("D-124: " + name + ": select " +
                                         (s->min == s->max ? std::to_string(s->min)
                                                           : std::to_string(s->min) + " to " + std::to_string(s->max)) +
                                         ", not " + std::to_string(n));
    }
    for (std::size_t i = 0; i < a.items.size(); ++i) {
        if (std::find(s->candidates.begin(), s->candidates.end(), a.items[i]) == s->candidates.end()) {
            return ValidationResult::failure("D-124: " + name + ": " + std::to_string(a.items[i]) +
                                             " is not one of the items that can be selected");
        }
        if (std::find(a.items.begin(), a.items.begin() + static_cast<std::ptrdiff_t>(i), a.items[i]) !=
            a.items.begin() + static_cast<std::ptrdiff_t>(i)) {
            return ValidationResult::failure("D-124: " + name + ": " + std::to_string(a.items[i]) +
                                             " is selected twice");
        }
    }
    return ValidationResult::success();
}

void apply_details(GameState& state, Side, const action::SelectCardItems& a, DiceSource&, Events& events) {
    const std::optional<CardSelection> s = card_selection(state, SelectionDue{a.card, a.rule, a.unit, a.objective});
    const ItemKind kind = s ? s->kind : ItemKind::Objective;
    // The due answered, and every due passed over before it, are done.
    if (const std::optional<std::size_t> i = due_index(state, a.card, a.rule, a.unit, a.objective)) {
        auto& dues = state.mission->selections_due;
        dues.erase(dues.begin(), dues.begin() + static_cast<std::ptrdiff_t>(*i) + 1);
    }
    const ScoringCard card = state.mission->cards[a.card];
    const CardRule& rule = card.rules[a.rule];
    events.push_back(event::CardItemsSelected{card.side, a.card, card.name, a.rule, a.unit, a.items});
    for (const std::uint32_t item : a.items) {
        const MissionSubject subject = subject_of(kind, item);
        if (rule.for_each_objective && a.objective) {
            // M128 (D-130): the objective is tagged, about the unit selected (Burden of Trust's guard).
            events.push_back(
                add_tag(state, MissionTag{rule.tag, objective_subject(*a.objective), card.side, rule.lifetime, 0, subject}));
            continue;
        }
        if (!rule.tag.empty()) {
            events.push_back(add_tag(state, MissionTag{rule.tag, subject, card.side, rule.lifetime, 0, std::nullopt}));
        }
        if (rule.place_marker) events.push_back(place_operation_marker(state, card.side, subject));
    }
    if (rule.remove_unit_tag && a.unit && !a.items.empty()) {
        if (auto e = remove_tag(state, rule.for_each_unit_tagged, unit_subject(*a.unit), card.side)) {
            events.push_back(std::move(*e));
        }
    }
}

void card_rules_unit_destroyed(GameState& state, UnitId by, Events& events) {
    if (!has_rules(state) || battle_turn(state) == 0) return;
    const Unit* u = state.find_unit(by);
    if (u == nullptr || is_destroyed(*u)) return;
    const Side side = u->side;
    for (const ScoringCard& card : state.mission->cards) {
        if (card.side != side || !card.active) continue;  // M127 (D-129): an inactive secondary card has no rules
        for (const CardRule& r : card.rules) {
            if (r.when != CardRuleWhen::EachTimeYourUnitDestroysAUnit) continue;
            events.push_back(add_tag(state, MissionTag{r.tag, unit_subject(by), side, r.lifetime, 0, std::nullopt}));
        }
    }
}

void card_rules_move_ended(GameState& state, UnitId unit, Events& events) {
    if (!has_rules(state) || battle_turn(state) == 0) return;
    const Unit* u = state.find_unit(unit);
    if (u == nullptr || is_destroyed(*u)) return;
    const Side side = u->side;
    bool remove = false;
    for (const ScoringCard& card : state.mission->cards) {
        if (card.side != side || !card.active) continue;  // M127 (D-129)
        for (const CardRule& r : card.rules) {
            remove = remove || (r.when == CardRuleWhen::EachTimeYourUnitEndsAMove && r.remove_opponents_markers);
        }
    }
    if (!remove) return;
    // Surveil the Foe: the opponent's markers within range of each objective the unit ends its move within range of.
    std::vector<std::size_t> markers;
    for (const std::size_t o : objectives_in_range(state, *u)) {
        for (const std::size_t m : markers_within_range_of(state, o, opponent(side))) {
            if (std::find(markers.begin(), markers.end(), m) == markers.end()) markers.push_back(m);
        }
    }
    std::sort(markers.rbegin(), markers.rend());  // highest index first, so the others stay valid
    for (const std::size_t m : markers) events.push_back(remove_operation_marker(state, m));
}

}  // namespace wh40k::core::detail
