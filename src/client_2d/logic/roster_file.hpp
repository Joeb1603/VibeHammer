#pragma once

// M141 (D-143): a roster export on disk (a BattleScribe .ros or .rosz, or New Recruit's JSON export), read and imported
// into a format-2 army list. Core parses and imports bytes (core/data/roster_export.hpp, roster_import.hpp) and touches
// no export file; reading the file and finding the export's faction among the catalogues are here, for the army builder
// and the arena (wh40k_ai links this library).

#include <filesystem>
#include <string>
#include <vector>

#include "core/data/army_list.hpp"
#include "core/data/faction_index.hpp"
#include "core/data/roster_export.hpp"
#include "core/data/roster_import.hpp"

namespace wh40k::client {

// Whether the file is a roster export rather than an army file: a .ros or .rosz, or a file whose first bytes are a zip's
// ("PK") or an XML document ('<'), or a JSON object holding "roster" and no "vibehammer-army" kind.
[[nodiscard]] bool is_roster_export(const std::filesystem::path& file);

// The file's bytes. Throws core::DataError when it can't be read.
[[nodiscard]] std::string read_file_bytes(const std::filesystem::path& file);

// The export read from the file (core::parse_roster_export). Throws core::DataError.
[[nodiscard]] core::RosterExport read_roster_export(const std::filesystem::path& file);

// The faction catalogue the export's (first) force names, by BSData's catalogue id. Throws core::DataError, naming the
// force's catalogue, when data/catalogues has none.
[[nodiscard]] const core::FactionIndexEntry& export_faction_entry(const core::RosterExport& e,
                                                                  const std::vector<core::FactionIndexEntry>& index);

// Reads the file and imports it into a list of its faction: one of `factions` with that id (data/factions.json's two
// keep theirs, D-142), else the catalogue's faction (core::catalogue_faction), appended to `factions`. Throws
// core::DataError.
[[nodiscard]] core::RosterImport import_roster_file(const std::filesystem::path& file,
                                                    const std::filesystem::path& data_root,
                                                    std::vector<core::Faction>& factions,
                                                    const core::DatasheetResolver& resolve);

// One line per unmatched entry ("Legionaries > Banana gun (dead-beef-0001): D-143: ..."), for the arena and the logs.
[[nodiscard]] std::vector<std::string> unmatched_lines(const core::RosterImport& r);

}  // namespace wh40k::client
