#include "mission_picks.hpp"

#include <algorithm>
#include <utility>

#include "card_text.hpp"
#include "core/engine/engine.hpp"
#include "core/rules/card_rules.hpp"
#include "core/rules/secondaries.hpp"
#include "core/rules/unit_actions.hpp"
#include "unit_style.hpp"

namespace wh40k::client {
namespace {

const char* noun(core::ItemKind kind, bool plural) {
    switch (kind) {
        case core::ItemKind::Objective: return plural ? "objectives" : "objective";
        case core::ItemKind::TerrainArea: return plural ? "terrain areas" : "terrain area";
        case core::ItemKind::Unit: return plural ? "units" : "unit";
        default: break;
    }
    return plural ? "items" : "item";
}

}  // namespace

MissionPicks::MissionPicks(const core::GameState& state) {
    if (!state.pending) return;
    side_ = state.pending->side;
    battle_rounds_ = state.battle_rounds;
    if (std::holds_alternative<core::decision::ChooseSecondaryMissions>(state.pending->kind)) {
        if (!core::has_secondaries(state)) return;
        kind_ = Kind::SecondaryChoice;
        deck_ = state.mission->secondaries->deck;
        fixed_ = core::fixed_cards(state);
        return;
    }
    const auto* d = std::get_if<core::decision::SelectCardItems>(&state.pending->kind);
    if (d == nullptr || !state.mission || d->card >= state.mission->cards.size()) return;
    const std::optional<core::CardSelection> sel =
        core::card_selection(state, core::SelectionDue{d->card, d->rule, d->unit, d->objective});
    if (!sel) return;
    kind_ = Kind::CardSelection;
    due_ = *d;
    card_name_ = state.mission->cards[d->card].name;
    min_ = sel->min;
    max_ = sel->max;
    item_kind_ = sel->kind;
    for (const std::uint32_t id : sel->candidates) {
        Item item;
        item.id = id;
        switch (sel->kind) {
            case core::ItemKind::Objective: item.label = core::subject_label(state, core::objective_subject(id)); break;
            case core::ItemKind::TerrainArea:
                // D-282: the area as the board labels it ("Area 4", "Defender home"), not "terrain area 9 (Area 4)".
                item.label = id < state.terrain.size() && !state.terrain[id].name.empty()
                                 ? state.terrain[id].name
                                 : core::subject_label(state, core::area_subject(id));
                break;
            default: item.label = unit_display_name(state, core::UnitId{id}); break;
        }
        items_.push_back(std::move(item));
    }
    // Start from the smallest answer the rule allows: the first `min` candidates picked.
    for (std::size_t i = 0; i < items_.size() && static_cast<int>(item_order_.size()) < min_; ++i) toggle_item(i);
}

bool MissionPicks::fixed_picked(std::size_t i) const {
    return std::find(fixed_picks_.begin(), fixed_picks_.end(), i) != fixed_picks_.end();
}

void MissionPicks::toggle_fixed(std::size_t i) {
    if (i >= fixed_.size()) return;
    if (const auto it = std::find(fixed_picks_.begin(), fixed_picks_.end(), i); it != fixed_picks_.end()) {
        fixed_picks_.erase(it);
        return;
    }
    if (fixed_picks_.size() == 2) fixed_picks_.erase(fixed_picks_.begin());
    fixed_picks_.push_back(i);
}

std::vector<std::string> MissionPicks::fixed_lines(std::size_t i) const {
    if (i >= fixed_.size()) return {};
    for (const core::SecondaryCard& c : deck_) {
        if (c.name == fixed_[i]) return secondary_card_lines(c, core::SecondaryMode::Fixed, battle_rounds_);
    }
    return {};
}

std::vector<std::string> MissionPicks::deck_names() const {
    std::vector<std::string> out;
    for (const core::SecondaryCard& c : deck_) out.push_back(c.name);
    return out;
}

core::GameAction MissionPicks::tactical() { return core::action::ChooseSecondaryMissions{core::SecondaryMode::Tactical, {}}; }

std::optional<core::GameAction> MissionPicks::fixed_choice() const {
    if (fixed_picks_.size() != 2) return std::nullopt;
    std::vector<std::size_t> picks = fixed_picks_;
    std::sort(picks.begin(), picks.end());
    return core::action::ChooseSecondaryMissions{core::SecondaryMode::Fixed, {fixed_[picks[0]], fixed_[picks[1]]}};
}

std::optional<core::UnitId> MissionPicks::item_unit(std::size_t i) const {
    if (item_kind_ != core::ItemKind::Unit || i >= items_.size()) return std::nullopt;
    return core::UnitId{items_[i].id};
}

void MissionPicks::toggle_item(std::size_t i) {
    if (i >= items_.size()) return;
    if (items_[i].picked) {
        items_[i].picked = false;
        item_order_.erase(std::find(item_order_.begin(), item_order_.end(), i));
        return;
    }
    if (max_ <= 0) return;
    if (static_cast<int>(item_order_.size()) >= max_) {
        items_[item_order_.front()].picked = false;
        item_order_.erase(item_order_.begin());
    }
    items_[i].picked = true;
    item_order_.push_back(i);
}

std::size_t MissionPicks::picked_count() const { return item_order_.size(); }

core::GameAction MissionPicks::selection() const {
    std::vector<std::uint32_t> picked;
    for (const Item& item : items_) {
        if (item.picked) picked.push_back(item.id);
    }
    return core::action::SelectCardItems{due_.card, due_.rule, due_.unit, std::move(picked), due_.objective};
}

std::string MissionPicks::hint() const {
    if (kind_ == Kind::SecondaryChoice) {
        return "Use Tactical missions (two cards drawn at the start of each of your Command phases), or pick two of the "
               "cards below as your Fixed missions for the whole battle. Your choice stays secret until both players "
               "have chosen.";
    }
    if (kind_ != Kind::CardSelection) return {};
    const std::string amount = min_ == max_ ? std::to_string(min_) : std::to_string(min_) + " to " + std::to_string(max_);
    return card_name_ + ": select " + amount + " of the " + std::to_string(items_.size()) + " " +
           noun(item_kind_, items_.size() != 1) + " listed.";
}

std::optional<std::string> MissionPicks::problem(const core::GameState& state, const core::GameAction& action) {
    if (!state.pending) return std::string("nothing to decide");
    const core::ValidationResult v = core::validate_action(state, state.pending->side, action);
    if (v.ok()) return std::nullopt;
    return v.reasons.empty() ? std::string("refused") : v.reasons.front();
}

}  // namespace wh40k::client
