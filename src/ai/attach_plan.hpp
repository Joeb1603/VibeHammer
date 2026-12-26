#pragma once

// M107 (D-109): the bot's Muster Armies step (19.01, 24.22, 24.34). Before a custom battle a player attaches its
// leader and support units to bodyguard units; for a bot side (its `attach` key on) attach_leaders does it: each leader
// or support unit its list leaves unattached, in list order, is attached to the eligible bodyguard unit with the most
// points (ties: the first in the list), as long as the list stays legal (core's army_problems). A list's own
// attachments are kept. Deterministic; only core's list rules decide what is legal. Only a legal list is changed, but
// M182b (D-202): a list illegal only because a Leader the army makes Support (D-199's LS2, core's roster_support) is
// free (25.04) has that unit attached first, as Support, to the bodyguard with the most points that makes the list
// legal.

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

// M114 (D-116): 23.01 "all AIRCRAFT units must be placed in strategic reserves": each unit of the list (attached to none)
// whose datasheet has the AIRCRAFT keyword goes into strategic reserves. Rules knowledge (no key), done first in the
// bot's Muster step. A list with no AIRCRAFT unit (or a datasheet that can't be read) is returned as it is.
[[nodiscard]] core::ArmyList place_aircraft(const core::ArmyList& list, const core::DatasheetResolver& resolve);

}  // namespace wh40k::ai
