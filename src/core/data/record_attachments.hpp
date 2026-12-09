#pragma once

// M146 (D-148): where each record of a game's army rules attaches (D-147 section 4), computed once when the game is
// built (build_game_state), from the inventory's Record rules and the units as formed: an army rule to each unit (or
// attached part) whose datasheet links it, when the side's army faction is the record's and one of that datasheet's
// faction keywords (22.02); a datasheet ability to its datasheet's unit or part (19.04); a wargear ability to its
// bearers (22.04: a model-type entry's models of that type, a weapon entry's models that carry it); an enhancement to
// its model; a detachment rule to the army. A grant of a core ability or a keyword is written into the models then
// (Model::granted), with its source models (19.04).

#include <string>
#include <vector>

#include "core/data/datasheet.hpp"
#include "core/state/army_rules.hpp"
#include "core/types/ids.hpp"

namespace wh40k::core {

struct GameState;

// One datasheet's models in a formed unit: the unit itself, or one attached part (19.01).
struct BuiltPart {
    UnitId unit;
    Side side = Side::A;
    std::string datasheet;  // its name (the inventory's `units`)
    std::vector<std::string> faction_keywords;
    std::vector<ModelId> models;
    std::vector<EntryAbility> entry_abilities;
};

// Fills `rules.attachments` and the models' grants. Throws DataError when a Record rule's record is missing or stale.
void attach_records(GameState& state, ArmyRulesState& rules, const std::vector<BuiltPart>& parts);

}  // namespace wh40k::core
