// M135 (D-137): wh40k_datasheet_check <repo root> <list file>: the engine's verdict on each datasheet file the list
// names (one repo-relative path a line), as one JSON object by path on stdout. tools/fetch_bsdata.py --all --checker
// runs it to write the coverage report (docs/dev/coverage/datasheets.json); D137_Datasheets checks the same verdicts.
// M143 (D-145): two more modes for tools/fetch_bsdata.py --swap and its test:
//   --lists <repo root> <list file>: each army list's problems (army_problems: D-079 for format 1, 25.01-25.04 and the
//     Companion's step 1 for format 2), {"problems": [{"unit", "reason"}]} or {"error": "..."} by path;
//   --states <repo root> <list file>: each scenario file's built state (load_scenario) as JSON, or {"error": "..."}.
// M145 (D-147): --rules <repo root> <list file>: each catalogue file's rules inventory (catalogue_inventory, with the
//   records of data/rules/ since M146, D-148), as
//   {"rules": [...], "not_selectable": N, "empty_links": N} or {"error": "..."} by path, for the army rules report.
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/data/army_list.hpp"
#include "core/data/datasheet_check.hpp"
#include "core/data/faction_index.hpp"
#include "core/data/rules_inventory.hpp"
#include "core/data/scenario_loader.hpp"
#include "core/serialization/json.hpp"

namespace {

namespace core = wh40k::core;

std::vector<std::string> read_listing(std::istream& in) {
    std::vector<std::string> out;
    for (std::string line; std::getline(in, line);) {
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        if (!line.empty()) out.push_back(line);
    }
    return out;
}

// A list's faction: data/factions.json's, else the faction catalogue of that id (D-142), as the builder finds it.
nlohmann::json list_problems(const std::filesystem::path& root, const std::string& file,
                             std::vector<core::Faction>& factions, const std::string& factions_error,
                             const core::DatasheetResolver& resolve) {
    const core::ArmyList list = core::load_army(root / file);
    const core::Faction* faction = core::find_faction(factions, list.faction);
    if (faction == nullptr) {
        for (const core::FactionIndexEntry& e : core::faction_index(root, factions)) {
            if (e.id != list.faction) continue;
            factions.push_back(core::catalogue_faction(root, e));
            faction = &factions.back();
            break;
        }
    }
    if (faction == nullptr) {
        // data/factions.json itself may not load on new data (a catalogue it names is gone): say so.
        return {{"error", factions_error.empty() ? "no faction '" + list.faction + "'" : factions_error}};
    }
    nlohmann::json problems = nlohmann::json::array();
    for (const core::ArmyProblem& p : core::army_problems(list, *faction, resolve)) {
        nlohmann::json row{{"reason", p.reason}};
        if (p.unit) row["unit"] = *p.unit;
        problems.push_back(std::move(row));
    }
    return {{"problems", std::move(problems)}};
}

}  // namespace

int main(int argc, char** argv) {
    const std::string mode = argc == 4 ? argv[1] : "";
    if (!(argc == 3 || (argc == 4 && (mode == "--lists" || mode == "--states" || mode == "--rules")))) {
        std::cerr << "usage: wh40k_datasheet_check [--lists | --states | --rules] <repo root> <file listing repo-relative files>\n";
        return 2;
    }
    const std::filesystem::path root = argv[argc - 2];
    std::ifstream list(argv[argc - 1]);
    if (!list) {
        std::cerr << "cannot open " << argv[argc - 1] << "\n";
        return 2;
    }
    const std::vector<std::string> files = read_listing(list);
    nlohmann::json out = nlohmann::json::object();
    if (mode.empty()) {
        for (const std::string& file : files) {
            out[file] = wh40k::core::datasheet_check_json(wh40k::core::check_datasheet_file(root, file));
        }
    } else if (mode == "--lists") {
        std::vector<core::Faction> factions;
        std::string factions_error;
        try {
            factions = core::load_factions(root);
        } catch (const std::exception& e) {
            factions_error = std::string("data/factions.json: ") + e.what();
        }
        factions.reserve(factions.size() + 64);  // catalogue factions are appended; keep pointers valid
        const core::DatasheetResolver resolve = core::caching_datasheet_resolver(root);
        for (const std::string& file : files) {
            try {
                out[file] = list_problems(root, file, factions, factions_error, resolve);
            } catch (const std::exception& e) {
                out[file] = {{"error", e.what()}};
            }
        }
    } else if (mode == "--rules") {
        const core::DatasheetResolver resolve = core::caching_datasheet_resolver(root);
        const core::RuleRecords records = core::load_rule_records(root);  // M146 (D-148): data/rules/
        for (const std::string& file : files) {
            try {
                const core::CatalogueInventory inv =
                    core::catalogue_inventory(core::load_catalogue(root, file), resolve, &records);
                out[file] = {{"rules", inv.rules}, {"not_selectable", inv.not_selectable},
                             {"empty_links", inv.empty_links}};
            } catch (const std::exception& e) {
                out[file] = {{"error", e.what()}};
            }
        }
    } else {
        for (const std::string& file : files) {
            try {
                nlohmann::json state;
                core::to_json(state, core::load_scenario(root / file, root));
                out[file] = {{"state", std::move(state)}};
            } catch (const std::exception& e) {
                out[file] = {{"error", e.what()}};
            }
        }
    }
    std::cout << out.dump(1) << "\n";
    return 0;
}
