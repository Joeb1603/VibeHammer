#pragma once

// M122 (D-124): a mission card's rules beyond its scoring (docs/gdmissions/missions/): selections a player makes at
// the start of the battle (Locate and Deny), the start of their turn (Punishment) or the end of their turn (Consecrate:
// one for each of their units with a tag), and "each time" triggers (Consecrate: each time a friendly unit destroys a
// unit; Surveil the Foe: each time a friendly unit ends a move). Each rule's effects make M119's tags and operation
// markers (core/engine/mission_state.hpp). Plain value types, held in ScoringCard::rules (JSON "rules", omitted when
// empty). The candidates are counts of the scoring language (core/state/scoring.hpp); the rules' engine is
// engine/card_rules.cpp.

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/state/mission_state.hpp"
#include "core/types/ids.hpp"

namespace wh40k::core {

struct ScoringCount;  // core/state/scoring.hpp

// When a card rule applies, relative to the card's player.
enum class CardRuleWhen : std::uint8_t {
    StartOfBattle,               // "START OF THE BATTLE" (Locate and Deny)
    StartOfYourTurn,             // "START OF YOUR TURN" (Punishment)
    EndOfYourTurn,               // "At the end of your turn" (Consecrate)
    EachTimeYourUnitDestroysAUnit,  // "Each time a friendly unit destroys a unit" (Consecrate)
    EachTimeYourUnitEndsAMove,      // "Each time a friendly unit ends a move" (Surveil the Foe)
    WhenDrawn,  // M127 (D-129): a secondary card's "WHEN DRAWN" selections (Beacon, A Tempting Target, ...)
};
[[nodiscard]] std::string_view card_rule_when_name(CardRuleWhen when);  // also the JSON name: "start_of_the_battle", ...
[[nodiscard]] std::optional<CardRuleWhen> card_rule_when_from_name(std::string_view name);

// Whether a rule applies when its player selects something (the first three, and M127's WHEN DRAWN).
[[nodiscard]] constexpr bool is_selection(CardRuleWhen when) noexcept {
    return when == CardRuleWhen::StartOfBattle || when == CardRuleWhen::StartOfYourTurn ||
           when == CardRuleWhen::EndOfYourTurn || when == CardRuleWhen::WhenDrawn;
}

struct CardRule {
    CardRuleWhen when = CardRuleWhen::StartOfYourTurn;
    // A selection: the items to select from (the union of these counts, from the card player's point of view: all
    // objectives, all terrain areas or all units), between `min` and `max` of them. Fewer candidates than `min`: the
    // `otherwise` candidates and count ("If you cannot, select one enemy unit ..."), or, without them, every candidate
    // ("If you cannot, do so for each terrain area ..."). No candidate at all: nothing is selected.
    std::vector<ScoringCount> select;
    int min = 0;
    int max = 1;
    std::vector<ScoringCount> otherwise;
    int otherwise_count = 1;
    // "For each of your <tag> units, you can select one objective it is within range of": one selection per friendly
    // unit with this tag (yours), its candidates' "those" the objectives that unit is within range of.
    std::string for_each_unit_tagged;
    // The effects on each selected item (or, for EachTimeYourUnitDestroysAUnit, on the friendly unit): a tag owned by the
    // card's player with its lifetime, one of their operation markers placed on it (an objective or a terrain area), the
    // selecting unit's `for_each_unit_tagged` tag removed.
    std::string tag;
    TagLifetime lifetime = TagLifetime::Battle;
    bool place_marker = false;
    bool remove_unit_tag = false;
    // EachTimeYourUnitEndsAMove: remove that player's operation markers within range of each objective the unit is
    // within range of ("the opponent": Surveil the Foe).
    bool remove_opponents_markers = false;
    // M128 (D-130): the card player's opponent makes the selection ("Your opponent selects one objective ... to be your
    // tempting target"); what it makes is still the card player's.
    bool opponent_selects = false;
    // M128 (D-130): "For each objective, you can select one friendly unit on the battlefield to guard that objective":
    // one selection for each objective (in order), whose `tag` goes on that objective, `about` the unit selected.
    bool for_each_objective = false;
    friend bool operator==(const CardRule&, const CardRule&) = default;
};

// A selection owed (Mission::selections_due, state): card `card`'s rule `rule`, for `unit` when the rule selects for
// each tagged unit, for `objective` (M128, D-130) when it selects for each objective. Resolved in order, each as its
// player's decision (SelectCardItems).
struct SelectionDue {
    std::size_t card = 0;
    std::size_t rule = 0;
    std::optional<UnitId> unit;
    std::optional<std::size_t> objective;
    friend bool operator==(const SelectionDue&, const SelectionDue&) = default;
};

}  // namespace wh40k::core
