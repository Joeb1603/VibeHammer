#pragma once

// M107 (D-109): the bot's Muster Armies step (19.01, 24.22, 24.34). Before a custom battle a player attaches its
// leader and support units to bodyguard units; for a bot side (its `attach` key on) attach_leaders does it: each leader
// or support unit its list leaves unattached, in list order, is attached to the eligible bodyguard unit with the most
// points (ties: the first in the list), as long as the list stays legal (core's army_problems). A list's own
// attachments are kept. Deterministic; only core's list rules decide what is legal.

#include "core/data/army_list.hpp"

namespace wh40k::ai {

[[nodiscard]] core::ArmyList attach_leaders(const core::ArmyList& list, const core::Faction& faction,
                                            const core::DatasheetResolver& resolve);

// M110 (D-112): the bot's Declare Battle Formations choice (20.01), its `reserves` key on: each unit of a legal list
// that leads no other and whose every model has 24.09 Deep Strike (its datasheet's, and each attached part's) goes into
// strategic reserves, in list order, as long as the list stays legal (core's army_problems: the 50% limit, the zone).
// A list's own flags are kept.
[[nodiscard]] core::ArmyList place_reserves(const core::ArmyList& list, const core::Faction& faction,
                                            const core::DatasheetResolver& resolve);

}  // namespace wh40k::ai
