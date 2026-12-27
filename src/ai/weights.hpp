#pragma once

// D-294: the text form of the bot's weights ("delay=0.4,follow=0.2"), read by the arena's --weights flags and by the
// test scenarios (wh40k_bot_scenarios), which tune them. Moved out of arena_main.cpp unchanged.

#include <string>

#include "normal/move_score.hpp"

namespace wh40k::ai {

// Sets the keys `text` names in `w`, in order. Throws std::invalid_argument (or std::out_of_range) for an unknown key or
// a value the key doesn't take.
void apply_weights(const std::string& text, normal::MoveWeights& w);

}  // namespace wh40k::ai
