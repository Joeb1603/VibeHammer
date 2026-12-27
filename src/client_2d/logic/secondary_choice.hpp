#pragma once

// D-190 part 26: a Tactical secondary mission's decision (D-129: redraw, swap, achieve or discard) as the action panel
// draws it: a question, a line of help, the cards to pick from with their words, and what keeping them reads. The answers
// are the engine's own. No raylib.

#include <optional>
#include <string>
#include <vector>

#include "core/engine/actions.hpp"
#include "core/state/game_state.hpp"

namespace wh40k::client {

struct SecondaryOption {
    std::string card;                // "Beacon"
    std::vector<std::string> lines;  // the card in words (its hover, or the panel's text when it is the only one)
    core::GameAction action;         // discard, swap or redraw it; achieve it
};

struct SecondaryChoice {
    std::string moment;    // "END OF YOUR TURN"
    std::string question;  // "Discard a card?"
    std::string help;
    std::vector<SecondaryOption> options;
    std::string verb;           // the button for a picked card: "Discard", "Swap", "Score"
    std::string price;          // "1 CP", "+1 CP"; empty: none
    std::string keep;           // "Keep all cards"
    core::GameAction keep_action;
    bool asks_about_one = false;  // achieve and WHEN DRAWN: one card, no picking
    bool keep_is_main = false;    // what Space does with one card: keep it (WHEN DRAWN) rather than the verb (achieve)
};

// nullopt unless the pending decision is one, with `answers` the actions that can answer it.
[[nodiscard]] std::optional<SecondaryChoice> secondary_choice(const core::GameState& state,
                                                              const std::vector<core::GameAction>& answers);

}  // namespace wh40k::client
