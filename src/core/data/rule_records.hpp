#pragma once

// M146 (D-148): the army rules' records on disk: data/rules/<catalogue>/<name>.json (D-147 section 3), read strictly
// (core/state/rule_record.hpp), in path order. The inventory (core/data/rules_inventory.hpp) finds a rule's record by
// its source key; a game with army rules on copies the records of the rules it applies into its state.

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "core/state/rule_record.hpp"

namespace wh40k::core {

struct RuleRecords {
    std::vector<RuleRecord> records;
    std::vector<std::string> files;  // repo-relative, one per record
    [[nodiscard]] const RuleRecord* find(const RuleKey& key) const;
};

// Every record under <repo_root>/data/rules/ (none when the folder is absent). Throws DataError for a file that isn't a
// record, or two records for one source key.
[[nodiscard]] RuleRecords load_rule_records(const std::filesystem::path& repo_root);
// The same, shared (a faction's LoadedCatalogue holds it).
[[nodiscard]] std::shared_ptr<const RuleRecords> shared_rule_records(const std::filesystem::path& repo_root);

}  // namespace wh40k::core
