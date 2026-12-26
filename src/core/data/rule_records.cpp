#include "core/data/rule_records.hpp"

#include <algorithm>
#include <fstream>

#include <nlohmann/json.hpp>

#include "core/data/load_error.hpp"

namespace wh40k::core {

const RuleRecord* RuleRecords::find(const RuleKey& key) const {
    for (const RuleRecord& r : records) {
        if (record_is_for(r, key)) return &r;
    }
    return nullptr;
}

RuleRecords load_rule_records(const std::filesystem::path& repo_root) {
    RuleRecords out;
    const std::filesystem::path dir = repo_root / "data" / "rules";
    std::error_code ec;
    if (!std::filesystem::is_directory(dir, ec)) return out;
    std::vector<std::filesystem::path> paths;
    for (const auto& e : std::filesystem::recursive_directory_iterator(dir)) {
        if (e.is_regular_file() && e.path().extension() == ".json") paths.push_back(e.path());
    }
    std::sort(paths.begin(), paths.end());  // path order, never the directory's
    for (const std::filesystem::path& p : paths) {
        const std::string rel = std::filesystem::relative(p, repo_root).generic_string();
        std::ifstream in(p, std::ios::binary);
        if (!in) throw DataError(rel + ": cannot be read");
        nlohmann::json j;
        try {
            // D-212 (the coordinator's ruling 5 of D-210): the file is read whole; `in >> j` stopped after the first
            // JSON value and ignored anything after it. Only white space may follow the record.
            j = nlohmann::json::parse(in);
        } catch (const nlohmann::json::exception& e) {
            throw DataError(rel + ": " + e.what());
        }
        RuleRecord r = parse_rule_record(j, rel);
        for (std::size_t i = 0; i < out.records.size(); ++i) {
            if (out.records[i].key == r.key) {
                throw DataError(rel + ": D-148: a second record for the source of " + out.files[i]);
            }
        }
        out.records.push_back(std::move(r));
        out.files.push_back(rel);
    }
    return out;
}

std::shared_ptr<const RuleRecords> shared_rule_records(const std::filesystem::path& repo_root) {
    return std::make_shared<const RuleRecords>(load_rule_records(repo_root));
}

}  // namespace wh40k::core
