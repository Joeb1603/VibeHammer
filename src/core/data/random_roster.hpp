#pragma once

// M142 (D-144): random legal format-2 army lists (a roster, M139) for any faction catalogue and either battle size: the
// bot's list building for the arena's random armies of any faction and the soak. Each list is drawn deterministically
// from a seed (D-079's SplitMix64) and kept only when army_problems is empty (25.01-25.04, the Companion's step 1, the
// units' own problems, 19.01, 18.01, 20.01, the auto-layout). D-079's format-1 random_army is untouched, so the identity
// set's --random-armies 1 keeps its ten-datasheet pool. Read-only and deterministic.

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/data/army_list.hpp"

namespace wh40k::core {

// D-144: a datasheet left out of random rosters because playing it needs a whole new rule area (Phase 4), with the
// reason. Matched by the datasheet's repo-relative path.
struct RosterExclusion {
    std::string_view unit_file;
    std::string_view reason;
};
[[nodiscard]] const std::vector<RosterExclusion>& random_roster_exclusions();

// D-144: each datasheet the faction's catalogue offers, and why a random roster can't draw it (nullopt: it can, given
// the detachments). In the catalogue's order, each path once.
struct RosterPoolEntry {
    std::string name;
    std::optional<std::string> unit_file;
    std::optional<std::string> left_out;  // D-137 not converted, doesn't load, no list data, no legal unit, D-144 excluded
};
[[nodiscard]] std::vector<RosterPoolEntry> random_roster_pool(const Faction& faction, const DatasheetResolver& resolve);

// D-144: why no roster of the faction can be legal, whatever is drawn: it has no catalogue, its catalogue has no
// detachment (25.04 "select one or more detachments") and no muster rule that ignores that step (M144, D-146: Towering
// Example), or no datasheet that may be the Warlord with one of its faction keywords (25.02, 25.04). nullopt: it can be
// mustered (the two Titanicus catalogues can since M144).
[[nodiscard]] std::optional<std::string> unmusterable_reason(const Faction& faction);

// D-144: why a random roster of a faction that can be mustered can't be drawn: every CHARACTER datasheet that may be its
// Warlord is left out of the pool (random_roster_pool: e.g. Adeptus Custodes, whose every such datasheet has "Feel No
// Pain 5+*", refused by the engine, D-106). unmusterable_reason's first; nullopt: random_roster_army can draw one.
// M144 (D-146): with `size`, also when no datasheet that may be its Warlord fits the battle size's points (25.03: no
// Titan fits Incursion's 1,000).
[[nodiscard]] std::optional<std::string> undrawable_reason(const Faction& faction, const DatasheetResolver& resolve,
                                                           std::optional<BattleSize> size = std::nullopt);

// D-144: a random legal format-2 list of the faction (its catalogue: faction.loaded.data) at `size`: detachments within
// 25.03's DP (an Incursion army's 3DP detachment alone; 25.04's tag maxima), a force disposition they give (the
// Companion's step 1), an army faction keyword (25.02), the Warlord's unit (a CHARACTER datasheet with that keyword
// that may be the Warlord, 25.04), random units of the units available within the points, 25.03's unit limits and the
// category limits, enhancements up to 25.03's limit (on CHARACTER units, no EPIC HERO, Upgrades on any unit, each
// within its bearer condition and the points), every support unit attached (25.04, 19.01) and every DEDICATED TRANSPORT
// carrying a unit (18.01). Throws DataError when the faction has no catalogue or no attempt is legal (naming the last
// attempt's first problem). `stats` counts the attempts.
[[nodiscard]] ArmyList random_roster_army(const Faction& faction, const DatasheetResolver& resolve, std::uint64_t seed,
                                          BattleSize size, RandomArmyStats* stats = nullptr);

}  // namespace wh40k::core
