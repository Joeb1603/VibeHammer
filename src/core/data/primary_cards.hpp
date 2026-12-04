#pragma once

// M123 (D-125): a primary mission card file (data/missions/primaries/<deck>/<card>.json, "kind":
// "vibehammer-primary-card"): the card's name, its deck (the force disposition that scores it), the opposing
// disposition it is drawn against, its scoring blocks and rules (core/state/scoring.hpp, core/state/card_rules.hpp) and
// its actions (core/state/unit_actions.hpp, M120). Card structure only: names, numbers and conditions, never the
// cards' prose. A mission file names a card for each side with "primaries": {"A": "<path>", "B": "<path>"}.

#include <filesystem>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/state/force_disposition.hpp"
#include "core/state/game_state.hpp"
#include "core/state/scoring.hpp"
#include "core/state/unit_actions.hpp"

namespace wh40k::core {

struct PrimaryCardFile {
    ForceDisposition deck = ForceDisposition::TakeAndHold;
    ForceDisposition opponent_deck = ForceDisposition::TakeAndHold;
    ScoringCard card;                     // its side the player's whose card it is
    std::vector<ActionDefinition> actions;  // each the card's player's (ActionDefinition::side)
};

// Reads a card file for `side`'s player, strictly (an unknown key, a bad name: DataError citing D-125). The card is
// checked against a game by check_scoring_data and its actions by check_actions_data once attached.
[[nodiscard]] PrimaryCardFile parse_primary_card(const nlohmann::json& j, Side side, const std::string& where);
[[nodiscard]] PrimaryCardFile load_primary_card(const std::filesystem::path& path, Side side);

// The card added to the game's mission (after its cards) and its actions to the game's actions. Two copies of one
// action (a mirror match's cards) become one action both players can perform (D-125). Throws DataError when the game
// has no mission.
void attach_primary_card(GameState& gs, const PrimaryCardFile& card);

}  // namespace wh40k::core
