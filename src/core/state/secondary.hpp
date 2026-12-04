#pragma once

// M127 (D-129): the secondary missions (the Tournament Companion's step 6 and "Achieving Secondary Missions";
// docs/gdmissions/missions/secondary.md). A secondary card is data (a card file, core/data/secondary_cards.hpp): the
// blocks it scores as a Fixed mission (when it can be one) and as a Tactical mission, its WHEN DRAWN section, its rules
// (core/state/card_rules.hpp) and, beside it in GameState::actions, its actions (ActionDefinition::secondary). Both
// players' decks are the same cards (Mission::secondaries->deck, the mission file's "secondary_deck"). A card a player
// has drawn or selected is a ScoringCard of kind Secondary in Mission::cards (its blocks the mode's), scored while it is
// active (ScoringCard::active); each player's mode, the cards left in their deck and what they discarded and achieved
// are their SecondaryHand. Plain value types, held in Mission::secondaries (JSON "secondaries", omitted when absent).

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/state/card_rules.hpp"
#include "core/state/scoring.hpp"
#include "core/types/ids.hpp"

namespace wh40k::core {

// Step 6: Fixed or Tactical (Undecided until the player has chosen).
enum class SecondaryMode : std::uint8_t { Undecided, Fixed, Tactical };
[[nodiscard]] std::string_view secondary_mode_name(SecondaryMode mode);  // also the JSON name: "fixed", "tactical"
[[nodiscard]] std::optional<SecondaryMode> secondary_mode_from_name(std::string_view name);

// WHEN DRAWN: "discard this card and draw one new Secondary Mission card", or "draw one new Secondary Mission card and
// shuffle this card back into your Secondary Mission deck".
enum class WhenDrawnRedraw : std::uint8_t { None, Discard, ShuffleBack };
[[nodiscard]] std::string_view when_drawn_redraw_name(WhenDrawnRedraw redraw);  // "discard", "shuffle_back"
[[nodiscard]] std::optional<WhenDrawnRedraw> when_drawn_redraw_from_name(std::string_view name);

// A card's WHEN DRAWN redraw and its conditions (all of them must hold): "If it is the first battle round", "If the
// <card> Secondary Mission is active for you", "If there are no enemy units with ..." (a test of the scoring language,
// from the card player's point of view). `optional`: "you can". The card's WHEN DRAWN selections are its rules with
// CardRuleWhen::WhenDrawn (core/state/card_rules.hpp). Only Tactical missions are drawn (the Companion's When Drawn).
struct WhenDrawn {
    WhenDrawnRedraw redraw = WhenDrawnRedraw::None;
    bool optional = false;
    bool first_round = false;
    std::string if_active;
    std::optional<ScoringTest> if_test;
    friend bool operator==(const WhenDrawn&, const WhenDrawn&) = default;
};

// A secondary card's definition (the deck's).
struct SecondaryCard {
    std::string name;
    // A Fixed mission's blocks; absent: the card cannot be selected as a Fixed mission.
    std::optional<std::vector<ScoringBlock>> fixed;
    std::vector<ScoringBlock> tactical;
    WhenDrawn when_drawn;
    // The card's rules (selections and "each time" triggers), applying while the card is active, and its WHEN DRAWN
    // selections (Tactical).
    std::vector<CardRule> rules;
    friend bool operator==(const SecondaryCard&, const SecondaryCard&) = default;
};

// One player's secondary missions.
struct SecondaryHand {
    SecondaryMode mode = SecondaryMode::Undecided;
    std::vector<std::string> fixed;      // Fixed: the two cards selected
    std::vector<std::string> deck;       // Tactical: the cards still in the deck, in the deck's order
    std::vector<std::string> discarded;  // Tactical: the cards discarded, in order
    std::vector<std::string> achieved;   // Tactical: the cards achieved, in order
    bool swap_used = false;              // the once-per-battle 1CP swap at the end of the Command phase
    bool discard_cp_gained = false;      // this End of Turn step's 1CP for discarding (own decision: once per step)
    friend bool operator==(const SecondaryHand&, const SecondaryHand&) = default;
};

// What a player owes in the current step, in order, each its player's decision (D-129).
enum class SecondaryStep : std::uint8_t {
    Draw,       // a RollDice{SecondaryDraw}: draw one card from the deck (then, for a WHEN DRAWN shuffle back, `card`)
    WhenDrawn,  // "you can" redraw `card` (decision::ResolveSecondary)
    Swap,       // the once-per-battle swap: discard one active card for 1CP and draw one
    Achieve,    // `card`'s conditions are met: gain its VP and discard it (achieved), or keep it
    Discard,    // the turn's player can discard one or more active cards for 1CP
};
[[nodiscard]] std::string_view secondary_step_name(SecondaryStep step);  // "draw", "when_drawn", ...
[[nodiscard]] std::optional<SecondaryStep> secondary_step_from_name(std::string_view name);

// The moment an Achieve was offered at (core/rules/scoring.hpp's ScoringMoment, as its value).
struct SecondaryDue {
    Side side = Side::A;
    SecondaryStep step = SecondaryStep::Draw;
    std::string card;
    std::uint8_t moment = 0;
    friend bool operator==(const SecondaryDue&, const SecondaryDue&) = default;
};

struct Secondaries {
    std::vector<SecondaryCard> deck;  // the cards of each player's deck, in the deck's order
    std::array<SecondaryHand, 2> hands{};  // indexed by side_index
    std::vector<SecondaryDue> due;    // dropped when the step ends
    friend bool operator==(const Secondaries&, const Secondaries&) = default;
};

// Why a card left a player's active cards (event::SecondaryMissionDiscarded).
enum class SecondaryDiscard : std::uint8_t { WhenDrawn, ShuffledBack, Swap, EndOfTurn };
[[nodiscard]] std::string_view secondary_discard_name(SecondaryDiscard why);  // "when_drawn", ...
[[nodiscard]] std::optional<SecondaryDiscard> secondary_discard_from_name(std::string_view name);

}  // namespace wh40k::core
