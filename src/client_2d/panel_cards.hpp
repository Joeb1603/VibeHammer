#pragma once

// D-190 part 25: the action panel's cards for a charge, the fight's order and a reaction, drawn as the mockups draw them
// from the client logic's views (charge_card.hpp, fight_order.hpp, reaction_card.hpp). Drawing only: the panel
// (decision_panel.cpp) draws the buttons at its foot and answers them.

#include <imgui.h>

#include <optional>
#include <string>
#include <vector>

#include "charge_card.hpp"
#include "core/dice/dice.hpp"
#include "deploy_card.hpp"
#include "fight_order.hpp"
#include "reaction_card.hpp"
#include "secondary_choice.hpp"

namespace wh40k::client {

// The price chip after a title ("1 CP"), an amber box centred on a line of `height` at `p`, and its width (0: no price).
void price_chip(const std::string& price, ImVec2 p, float height);
[[nodiscard]] float price_width(const std::string& price);

// "Your save        4+ -> 3+": a row of the panel's tables, a rule under it.
struct PanelRow {
    std::string label;
    std::string value;
    std::string after;    // the value it changes to, in green when `better`, red otherwise; empty: unchanged
    bool better = false;
};
void draw_panel_row(const PanelRow& row);

// "Terminators 3 -> Genestealers 2", each in its side's colour, large.
void draw_matchup_title(const core::GameState& gs, core::UnitId from, const std::vector<core::UnitId>& to);

// Picking the targets of a rolled charge: `targets`, those chosen so far; `dice`, the roll's; `risk`, the enemy units
// that could use Heroic Intervention.
void draw_charge_card(const core::GameState& gs, const ChargeCard& card, const std::vector<core::UnitId>& targets,
                      const std::optional<core::TwoD6>& dice, const std::string& risk);
// Before any charge is declared: each unit that can, its closest target, what it needs and the chance; `picked`: the one
// chosen to charge.
struct UnitRows {
    std::optional<core::UnitId> clicked;
    std::optional<core::UnitId> hovered;  // the unit whose row is under the mouse
    std::optional<core::UnitId> sheet;    // the unit right-clicked, for its datasheet (the deployment's list)
};
UnitRows draw_charge_chances(const core::GameState& gs, const std::vector<ChargeCard>& cards,
                               std::optional<core::UnitId> picked);

// `pickable`: the units whose rows answer a click; any row's unit is `hovered`, to ring it on the board.
UnitRows draw_fight_order(const core::GameState& gs, const FightOrder& order, const std::vector<core::UnitId>& pickable);

// D-190 part 31: the units still to set up, each a row to click.
UnitRows draw_deploy_rows(const core::GameState& gs, core::Side side, const std::vector<DeployRow>& rows);

// Which offer of the window is picked (of its offers, then of that offer's units).
struct ReactionPick {
    std::size_t offer = 0;
    std::size_t choice = 0;
    friend bool operator==(const ReactionPick&, const ReactionPick&) = default;
};
struct ReactionDrawn {
    std::optional<ReactionPick> clicked;
    std::optional<core::UnitId> hovered;  // the unit of the row under the mouse
};
// `hover`: a stratagem's or rule's summary by its button's whole label, for a rule without a card.
ReactionDrawn draw_reaction_card(const core::GameState& gs, const ReactionCard& card,
                                 const std::optional<ReactionPick>& picked,
                                 const std::optional<ReactionForecast>& forecast, const std::string& effect);

// D-190 part 26: a secondary mission's decision; `picked`: of its options. Returns the option clicked.
std::optional<std::size_t> draw_secondary_choice(const SecondaryChoice& choice, std::optional<std::size_t> picked);

// D-190 part 26: whose models take the damage: the unit, the damage still to place (`random`: at most that) and what to do.
void draw_casualty_card(const core::GameState& gs, core::UnitId unit, int damage_left, bool random, bool forced);

}  // namespace wh40k::client
