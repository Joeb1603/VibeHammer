#pragma once

// M133 (D-135): the decision bar's pickers for two mission decisions that a button per answer shows badly: the secondary
// choice (the Tournament Companion's step 6: Tactical, or two Fixed cards of the deck, which are dozens of pairs as
// buttons) and a card rule's selection (D-124: a checklist of its candidates, min to max of them; the engine lists every
// subset only while there are few). Display state only (D-024): the answers are checked with core's validate_action
// before the bar offers them, and still go through GameSession::submit.

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "core/engine/actions.hpp"
#include "core/state/game_state.hpp"
#include "core/state/scoring.hpp"

namespace wh40k::client {

class MissionPicks {
public:
    enum class Kind { None, SecondaryChoice, CardSelection };

    MissionPicks() = default;
    // Inactive unless the pending decision is ChooseSecondaryMissions or SelectCardItems.
    explicit MissionPicks(const core::GameState& state);

    [[nodiscard]] Kind kind() const noexcept { return kind_; }
    [[nodiscard]] bool active() const noexcept { return kind_ != Kind::None; }

    // ---- The secondary choice ----
    // The cards that can be Fixed missions, in the deck's order, and which are picked (two make a Fixed choice; a third
    // pick replaces the earlier of the two).
    [[nodiscard]] const std::vector<std::string>& fixed_cards() const noexcept { return fixed_; }
    [[nodiscard]] bool fixed_picked(std::size_t i) const;
    void toggle_fixed(std::size_t i);
    // A card of the deck as a Fixed or a Tactical mission, in words (card_text.hpp), for the picker's hover.
    [[nodiscard]] std::vector<std::string> fixed_lines(std::size_t i) const;
    [[nodiscard]] std::vector<std::string> deck_names() const;  // every card of the deck (Tactical draws from them)
    [[nodiscard]] static core::GameAction tactical();
    // The Fixed choice of the two picked cards, in the deck's order; nullopt until two are picked.
    [[nodiscard]] std::optional<core::GameAction> fixed_choice() const;

    // ---- A card rule's selection ----
    struct Item {
        std::uint32_t id = 0;  // the objective or terrain area index, or the unit id
        std::string label;
        bool picked = false;
    };
    [[nodiscard]] const std::vector<Item>& items() const noexcept { return items_; }
    // The unit item `i` is, for the board's ring while the mouse rests on it; nullopt for an objective or an area.
    [[nodiscard]] std::optional<core::UnitId> item_unit(std::size_t i) const;
    // Picks or unpicks an item; past `max` picks the earliest pick is dropped.
    void toggle_item(std::size_t i);
    [[nodiscard]] int min() const noexcept { return min_; }
    [[nodiscard]] int max() const noexcept { return max_; }
    [[nodiscard]] std::size_t picked_count() const;
    [[nodiscard]] std::string card_name() const { return card_name_; }
    // The selection of the picked items, in the candidates' order.
    [[nodiscard]] core::GameAction selection() const;
    // "Select 1 to 2 of the 5 objectives listed (Punishment)": the bar's hint.
    [[nodiscard]] std::string hint() const;

    // Why `action` would be refused now (core's validate_action, its first reason), or nullopt.
    [[nodiscard]] static std::optional<std::string> problem(const core::GameState& state, const core::GameAction& action);

private:
    Kind kind_ = Kind::None;
    core::Side side_ = core::Side::A;
    int battle_rounds_ = 0;
    std::vector<core::SecondaryCard> deck_;   // a copy, for the words
    std::vector<std::string> fixed_;
    std::vector<std::size_t> fixed_picks_;    // indices into fixed_, oldest first
    core::decision::SelectCardItems due_;
    std::string card_name_;
    std::vector<Item> items_;
    std::vector<std::size_t> item_order_;     // indices into items_, oldest pick first
    int min_ = 0;
    int max_ = 0;
    core::ItemKind item_kind_ = core::ItemKind::Objective;
};

}  // namespace wh40k::client
