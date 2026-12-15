#pragma once

// M141 (D-143): a roster exported by New Recruit or BattleScribe (roster_export.hpp) made into a format-2 army list
// (D-141) of a faction, matched by BSData ids: each force-level selection's entryId chain against the faction
// catalogue's datasheets, detachments and enhancements (M137's ids) and the game system's battle sizes and force
// dispositions (the pinned ids below); within a unit, model selections by model type name and upgrades by wargear
// option or weapon name (our datasheet files keep no ids below the datasheet), the Warlord by the game system's Warlord
// entry. What can't be placed is listed with its entry. The list is not checked here: army_problems checks it like a
// hand-built one (25.01-25.04, D-079). Attachments, reserves and transports are not in an export and stay unset.
// Read-only and deterministic; touches no file (the resolver reads the datasheets).

#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/data/army_list.hpp"
#include "core/data/roster_export.hpp"
#include "core/data/scenario_loader.hpp"
#include "core/state/force_disposition.hpp"

namespace wh40k::core {

// The game system's ids at the pin (data/bsdata/catalogues/Warhammer 40,000.json, D-143).
inline constexpr std::string_view kBsdataIncursion = "d62d-db22-4893-4bc0";      // "1. Incursion (1000 Point limit)"
inline constexpr std::string_view kBsdataStrikeForce = "baf8-997f-e323-a090";    // "2. Strike Force (2000 Point limit)"
inline constexpr std::string_view kBsdataOnslaught = "4204-82d0-908c-a62a";      // "3. Onslaught" (hidden)
inline constexpr std::string_view kBsdataWarlordCategory = "5c0e-4c31-d51b-e470";
inline constexpr std::string_view kBsdataConfigurationCategory = "4ac9-fd30-1e3d-b249";
inline constexpr std::string_view kBsdataPointsCost = "51b2-306e-1021-d207";     // "pts"
// M162 (D-168): the Chaos Space Marines' "Mark of Chaos" group's (5581-5d38-90b8-f8cd) five entries and the keyword each
// gives (the Marks of Chaos).
inline constexpr std::pair<std::string_view, std::string_view> kBsdataMarks[] = {
    {"3bb3-78e-db85-353b", "KHORNE"},
    {"cb13-6792-cb2e-4702", "NURGLE"},
    {"a689-a7b8-9b47-1362", "SLAANESH"},
    {"f764-31bd-419d-576c", "TZEENTCH"},
    {"e9bb-ae3a-eba6-cbd8", "CHAOS UNDIVIDED"},
};
// The "Force Disposition" group's five entries.
[[nodiscard]] std::optional<ForceDisposition> bsdata_disposition(std::string_view entry_id) noexcept;

// An entry of the export the import couldn't place: the names down to it ("Legionaries > Legionary w/ chainsword >
// Plasma gun"), its entryId, and why (D-143-cited).
struct RosterUnmatched {
    std::string entry;
    std::string entry_id;
    std::string reason;
    friend bool operator==(const RosterUnmatched&, const RosterUnmatched&) = default;
};

struct RosterImport {
    RosterFormat format = RosterFormat::Ros;  // the export's form
    ArmyList list;                            // format 2 (a roster), of the faction
    std::vector<RosterUnmatched> unmatched;   // empty: every entry was placed
    std::optional<int> export_points;         // the roster's own "pts" total, when it gives one (a cross-check)
    friend bool operator==(const RosterImport&, const RosterImport&) = default;
};

// The import of `e`'s first force into a list of `faction` (its catalogue loaded: Faction::loaded, as load_factions and
// catalogue_faction give it). Throws DataError when the faction has no catalogue or the force names another catalogue.
[[nodiscard]] RosterImport import_roster(const RosterExport& e, const Faction& faction, const DatasheetResolver& resolve);

}  // namespace wh40k::core
