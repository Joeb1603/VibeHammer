#pragma once

// M127 (D-129): a secondary mission card file (data/missions/secondaries/<card>.json, "kind":
// "vibehammer-secondary-card"): the card's name, its Fixed mission's blocks (when it can be one), its Tactical
// mission's blocks, its WHEN DRAWN section, its rules (core/state/card_rules.hpp) and its actions
// (core/state/unit_actions.hpp, M120). Card structure only: names, numbers and conditions, never the cards' prose. A
// mission file names the deck with "secondary_deck": ["<path>", ...] (each player's deck is these cards).

#include <filesystem>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/state/game_state.hpp"
#include "core/state/secondary.hpp"
#include "core/state/unit_actions.hpp"

namespace wh40k::core {

struct SecondaryCardFile {
    SecondaryCard card;
    std::vector<ActionDefinition> actions;  // each ActionDefinition::secondary = the card's name, for both players
};

// Reads a card file strictly (an unknown key, a bad name: DataError citing D-129). The deck is checked against a game
// by check_secondary_data once attached.
[[nodiscard]] SecondaryCardFile parse_secondary_card(const nlohmann::json& j, const std::string& where);
[[nodiscard]] SecondaryCardFile load_secondary_card(const std::filesystem::path& path);

// The cards become the game's secondary deck (Mission::secondaries, its hands undecided) and their actions are added to
// the game's actions. Throws DataError when the game has no mission or already has a deck.
void attach_secondary_deck(GameState& gs, const std::vector<SecondaryCardFile>& cards);

}  // namespace wh40k::core
