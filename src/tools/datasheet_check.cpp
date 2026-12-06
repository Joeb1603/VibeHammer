// M135 (D-137): wh40k_datasheet_check <repo root> <list file>: the engine's verdict on each datasheet file the list
// names (one repo-relative path a line), as one JSON object by path on stdout. tools/fetch_bsdata.py --all --checker
// runs it to write the coverage report (docs/dev/coverage/datasheets.json); D137_Datasheets checks the same verdicts.
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

#include <nlohmann/json.hpp>

#include "core/data/datasheet_check.hpp"

int main(int argc, char** argv) {
    if (argc != 3) {
        std::cerr << "usage: wh40k_datasheet_check <repo root> <file listing repo-relative unit files>\n";
        return 2;
    }
    const std::filesystem::path root = argv[1];
    std::ifstream list(argv[2]);
    if (!list) {
        std::cerr << "cannot open " << argv[2] << "\n";
        return 2;
    }
    nlohmann::json out = nlohmann::json::object();
    for (std::string line; std::getline(list, line);) {
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        if (line.empty()) continue;
        out[line] = wh40k::core::datasheet_check_json(wh40k::core::check_datasheet_file(root, line));
    }
    std::cout << out.dump(1) << "\n";
    return 0;
}
