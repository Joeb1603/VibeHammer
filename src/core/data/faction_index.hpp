#pragma once

// M140 (D-142): every faction catalogue as a custom battle's faction. The army builder offers each of the 36 faction
// catalogues of data/catalogues/ (M135, D-137), grouped by alliance (BSData's name prefix: Imperium, Chaos, Xenos) with
// the Space Marine chapters under Space Marines (a catalogue that imports the root entries of a faction catalogue of
// the same name family). data/factions.json keeps its two factions (D-079, D-141): their catalogues keep the factions'
// ids ("chaos_space_marines", "tyranids"), so every older army file and the settings read as before; every other
// catalogue is a faction whose id is its file's stem ("imperium_blood_angels"). Read-only and deterministic.

#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/data/army_list.hpp"
#include "core/data/catalogue.hpp"

namespace wh40k::core {

// One faction catalogue, read without its datasheets (parse_catalogue only): what the builder's faction list shows.
struct FactionIndexEntry {
    std::string id;           // the Faction::id a list of it records
    std::string catalogue;    // repo-relative, "data/catalogues/imperium_blood_angels.json"
    std::string bsdata_name;  // "Imperium - Adeptus Astartes - Blood Angels"
    std::string bsdata_id;    // M141 (D-143): BSData's catalogue id (an export's force names it)
    std::string name;         // "Blood Angels": the name's last part
    std::string alliance;     // "Imperium", "Chaos" or "Xenos" (D-142: a name without one of them is Xenos)
    std::optional<std::string> parent;  // the id of the faction it is a chapter of (D-142), else nullopt
    int datasheets = 0;       // offered and converted (a path)
    int detachments = 0;
    friend bool operator==(const FactionIndexEntry&, const FactionIndexEntry&) = default;
};

// The alliances in the order the builder lists them.
inline constexpr std::string_view kAlliances[] = {"Imperium", "Chaos", "Xenos"};

// Every faction catalogue under <repo_root>/data/catalogues (libraries left out), in display order: by alliance
// (kAlliances), then by name, each chapter right after its parent. `legacy` (load_factions) gives the ids of the
// catalogues data/factions.json names. Throws DataError on a malformed catalogue file.
[[nodiscard]] std::vector<FactionIndexEntry> faction_index(const std::filesystem::path& repo_root,
                                                           const std::vector<Faction>& legacy);
[[nodiscard]] const FactionIndexEntry* find_index_entry(const std::vector<FactionIndexEntry>& index, std::string_view id);
// M141 (D-143): the entry whose BSData catalogue id is `bsdata_id` (a roster export's force names it); nullptr: none.
[[nodiscard]] const FactionIndexEntry* find_index_entry_by_bsdata_id(const std::vector<FactionIndexEntry>& index,
                                                                     std::string_view bsdata_id);

// The faction an army of the catalogue `entry` is (load_catalogue with its derived data): its datasheets are the ones the
// catalogue offers with a path, its faction keyword the first army faction keyword (25.02, D-140), no stock lists.
// Throws DataError on a missing or malformed file.
[[nodiscard]] Faction catalogue_faction(const std::filesystem::path& repo_root, const FactionIndexEntry& entry);
// The same with the rule records already loaded (shared_rule_records), as every faction's records are the same: a loop
// over many factions reads data/rules/ once instead of once per faction (D-291).
[[nodiscard]] Faction catalogue_faction(const std::filesystem::path& repo_root, const FactionIndexEntry& entry,
                                        std::shared_ptr<const RuleRecords> records);
// The faction of each entry, in order, sharing one load of the rule records (D-291).
[[nodiscard]] std::vector<Faction> catalogue_factions(const std::filesystem::path& repo_root,
                                                      const std::vector<FactionIndexEntry>& entries);

}  // namespace wh40k::core
