// M122 (D-124): a card rule's selection as its player makes it (core/rules/card_rules.hpp).

#include "core/rules/card_rules.hpp"

#include <algorithm>

#include "core/model/keywords.hpp"
#include "core/rules/scoring.hpp"
#include "core/state/mission_queries.hpp"
#include "core/state/queries.hpp"

namespace wh40k::core {

namespace {

std::vector<std::uint32_t> union_of(const GameState& state, Side side, const std::vector<ScoringCount>& counts,
                                    const std::vector<std::uint32_t>& those) {
    std::vector<std::uint32_t> out;
    for (const ScoringCount& c : counts) {
        for (const std::uint32_t v : count_items(state, side, c, those)) {
            if (std::find(out.begin(), out.end(), v) == out.end()) out.push_back(v);
        }
    }
    std::sort(out.begin(), out.end());  // a fixed order: by index or unit id
    return out;
}

}  // namespace

std::optional<CardSelection> card_selection(const GameState& state, const SelectionDue& due) {
    if (!state.mission || due.card >= state.mission->cards.size()) return std::nullopt;
    const ScoringCard& card = state.mission->cards[due.card];
    if (due.rule >= card.rules.size() || !card.active) return std::nullopt;  // M127 (D-129): an inactive card
    const CardRule& rule = card.rules[due.rule];
    if (!is_selection(rule.when) || rule.select.empty()) return std::nullopt;
    // M128 (D-130): a selection for each objective names its objective.
    if (rule.for_each_objective != due.objective.has_value() ||
        (due.objective && *due.objective >= state.mission->objectives.size())) {
        return std::nullopt;
    }
    std::vector<std::uint32_t> those;
    if (due.unit) {
        // "For each of your <tag> units, ... one objective it is within range of": that unit, still on the battlefield
        // with its tag; "those" are the objectives it is within range of.
        const Unit* u = state.find_unit(*due.unit);
        if (u == nullptr || is_destroyed(*u) ||
            !has_tag(state, rule.for_each_unit_tagged, unit_subject(*due.unit), card.side)) {
            return std::nullopt;
        }
        for (const std::size_t o : objectives_in_range(state, *u)) those.push_back(static_cast<std::uint32_t>(o));
    }
    std::vector<std::uint32_t> candidates = union_of(state, card.side, rule.select, those);
    int min = rule.min;
    int max = rule.max;
    if (static_cast<int>(candidates.size()) < min && !rule.otherwise.empty()) {
        // "If you cannot, select one enemy unit that is on the battlefield."
        candidates = union_of(state, card.side, rule.otherwise, those);
        min = rule.otherwise_count;
        max = rule.otherwise_count;
    }
    // "If you cannot, do so for each terrain area that is not within your deployment zone": every candidate.
    const int n = static_cast<int>(candidates.size());
    min = std::min(min, n);
    max = std::min(max, n);
    if (n == 0 || max == 0) return std::nullopt;
    // M128 (D-130): "Your opponent selects ...".
    const Side chooser = rule.opponent_selects ? opponent(card.side) : card.side;
    return CardSelection{chooser, item_kind(rule.select.front().set), std::move(candidates), min, max};
}

}  // namespace wh40k::core
