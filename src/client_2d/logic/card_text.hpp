#pragma once

// M133 (D-135): a mission card's scoring and rules in words, for the Mission panel and the secondary picker. Built only
// from the scoring language's structure (core/state/scoring.hpp, card_rules.hpp, secondary.hpp): no rules prose is
// stored anywhere (the cards are Games Workshop's), so these are our own words for what each block, row and rule counts.
// Raylib- and ImGui-free (D-024): display only.

#include <string>
#include <vector>

#include "core/state/card_rules.hpp"
#include "core/state/scoring.hpp"
#include "core/state/secondary.hpp"

namespace wh40k::client {

// D-161 (playtest item 3): the card's aim in one line, in our own words (empty for a card without one). card_lines and
// secondary_card_lines start with it ("Aim: ...").
[[nodiscard]] std::string card_summary(const std::string& name);
// What a count counts: "objectives (controlled by you, central)", "enemy units destroyed this turn".
[[nodiscard]] std::string count_text(const core::ScoringCount& count);
// A row: "+3 VP per objective (controlled by you)", "or: 5 VP if 2 or more ...", "and then: ...".
[[nodiscard]] std::string row_text(const core::ScoringRow& row);
// When a block is scored: "Battle rounds 2-5, at the end of your Command phase (at the end of your turn in the last
// battle round); up to 15 VP".
[[nodiscard]] std::string block_heading(const core::ScoringBlock& block, int battle_rounds);
// The heading, then each row indented by two spaces.
[[nodiscard]] std::vector<std::string> block_lines(const core::ScoringBlock& block, int battle_rounds);
// A card rule: "At the start of your turn: select 1 enemy unit (...): tag it condemned (until the start of your next
// turn)".
[[nodiscard]] std::string rule_text(const core::CardRule& rule);
// A card as held: its blocks, its cap over the battle, its rules.
[[nodiscard]] std::vector<std::string> card_lines(const core::ScoringCard& card, int battle_rounds);
// A secondary card of the deck as a Fixed or a Tactical mission (its blocks for that mode), its WHEN DRAWN (Tactical)
// and its rules. A card with no Fixed blocks as Fixed: one line saying it can't be one.
[[nodiscard]] std::vector<std::string> secondary_card_lines(const core::SecondaryCard& card, core::SecondaryMode mode,
                                                            int battle_rounds);

}  // namespace wh40k::client
