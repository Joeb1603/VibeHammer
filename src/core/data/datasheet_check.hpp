#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace wh40k::core {

// M135 (D-137): the engine's verdict on one datasheet file, for the coverage report
// (docs/dev/coverage/datasheets.json, written by tools/fetch_bsdata.py --all through the wh40k_datasheet_check
// executable) and D137_Datasheets, which checks every file against the report.
struct RefusedProfile {
    std::string weapon;
    std::string profile;
    std::string reason;  // unimplemented_ability_problem's rule-cited reason (D-071)
    friend bool operator==(const RefusedProfile&, const RefusedProfile&) = default;
};

struct DatasheetCheck {
    bool loads = false;
    std::string problem;                            // the loader's reason when it doesn't load
    bool list_building = false;                     // D-079 (only when it loads)
    std::vector<RefusedProfile> refused_profiles;   // D-071 (only when it loads)
    std::vector<std::string> unreadable_abilities;  // D-105: core ability names read as unit_ability::Unknown
    // The claims the sweep tests make of the eleven datasheets of M134 (D-071, D-102, D-105, D-115, D-116, D-117), as
    // flags over every datasheet, read from the file whether it loads or not, sorted: "AIRCRAFT", "FLY", "FRAME" (a
    // keyword), "Hover", "Super-Heavy Walker" (a typed core ability), "hull" (a model type without a base, 17.02),
    // "surge move" (an ability's text names one, 21.02).
    std::vector<std::string> flags;
    friend bool operator==(const DatasheetCheck&, const DatasheetCheck&) = default;
};

// `unit_file` is repo-relative (data/units/<catalogue>/<datasheet>.json); a reason never names the repo's location.
[[nodiscard]] DatasheetCheck check_datasheet_file(const std::filesystem::path& repo_root, const std::string& unit_file);

// The report's form: "loads", then "problem" or "list_building", then the lists and flags only when not empty.
[[nodiscard]] nlohmann::json datasheet_check_json(const DatasheetCheck& check);

}  // namespace wh40k::core
