#pragma once

// M145 (D-147): the rules inventory. Every rule an army brings beyond the core rules (22): its army rules, its
// datasheets' and wargear's abilities, its detachments' rules, its enhancements and its detachments' stratagems, each
// with a source key, the hash of its source text and whether it is applied: by the engine (a core ability typed from
// its name, or a detachment entry that only repeats a core weapon ability), by a record (M146 onwards), by hand-written
// code (M151 onwards), or not, with a rule-cited reason. The pre-game notice, the datasheet window's labels, the
// builder's coverage line and the coverage report (docs/dev/coverage/army_rules.md) all read it.
//
// Structure only: names, ids and hashes, never the text (D-125, D-135).

#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/data/army_list.hpp"
#include "core/data/catalogue.hpp"
#include "core/data/rule_records.hpp"
#include "core/data/scenario_loader.hpp"
#include "core/state/army_rules.hpp"

namespace wh40k::core {

// FNV-1a 64 of the text's bytes exactly as stored, "fnv1a64:" and 16 hex digits (the fetch tool's fnv1a64).
[[nodiscard]] std::string fnv1a64(std::string_view text);

// What the inventory reads of one side.
struct InventorySide {
    const ArmyList* list = nullptr;
    const Catalogue* catalogue = nullptr;  // the faction catalogue (nullptr: a format-1 list's faction without one)
    const RuleRecords* records = nullptr;  // M146 (D-148): the records (nullptr: none)
};

// A side's rules, in this order: the army's (army rules, detachment rules, stratagems), then each unit's (core
// abilities, datasheet abilities, wargear abilities, enhancement), list order. A format-1 list has no roster: no army
// faction (22.02), no detachment and no enhancement. Throws DataError when a unit's datasheet can't be resolved.
[[nodiscard]] SideInventory side_inventory(const InventorySide& side, const DatasheetResolver& resolve);

// Every rule a faction catalogue offers (each datasheet it offers that has a file, each detachment, enhancement and
// stratagem), for the coverage report. Army rules are judged as if the army faction were on the datasheet. Entry
// abilities on entries list building can't select (D-147 6.3) are counted in `not_selectable`, not listed.
struct CatalogueInventory {
    std::vector<InventoryRule> rules;
    int not_selectable = 0;  // entry abilities outside model-type and weapon entries
    int empty_links = 0;     // rule links without text
};
[[nodiscard]] CatalogueInventory catalogue_inventory(const Catalogue& catalogue, const DatasheetResolver& resolve,
                                                     const RuleRecords* records = nullptr);

// The catalogue's view of a part of it, judged as catalogue_inventory judges it (the same statuses and reasons),
// without resolving every datasheet: one datasheet's rules (its abilities and its weapon entries' abilities; `unit_file`
// names it in the catalogue's offer, for its id), and the detachments' rules, stratagems and every enhancement. The
// army builder's labels read them, so they say what a battle with army rules on applies.
[[nodiscard]] std::vector<InventoryRule> datasheet_inventory(const Catalogue& catalogue, const Datasheet& datasheet,
                                                             const std::string& unit_file,
                                                             const RuleRecords* records = nullptr);
[[nodiscard]] std::vector<InventoryRule> roster_inventory(const Catalogue& catalogue,
                                                          const RuleRecords* records = nullptr);

// The scenario's "army_rules" block for two lists (custom battles): each side's inventory, with the records of each
// faction's LoadedCatalogue (M146, D-148): a rule with a fresh record is applied by it, and its record is copied in.
void add_army_rules(nlohmann::json& scenario, const ArmyList& a, const ArmyList& b, const std::vector<Faction>& factions,
                    const DatasheetResolver& resolve);

}  // namespace wh40k::core
