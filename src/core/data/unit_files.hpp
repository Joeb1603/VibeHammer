#pragma once

#include <span>
#include <string>
#include <string_view>

namespace wh40k::core {

// M135 (D-137): a datasheet lives in the folder of the BSData catalogue that defines it,
// data/units/<catalogue>/<datasheet>.json. Until M134 the eleven datasheets of the time were flat files
// (data/units/<datasheet>.json); a file written then (a saved army list, the settings, a scenario) still names them so.
// This fixed table reads each old path as its new one; it never grows (every later datasheet has only its new path).
struct LegacyUnitFile {
    std::string_view old_path;  // e.g. "data/units/legionaries.json"
    std::string_view path;      // e.g. "data/units/chaos_chaos_space_marines/legionaries.json"
};

// The eleven, in the order of their old paths.
[[nodiscard]] std::span<const LegacyUnitFile> legacy_unit_files();

// A repo-relative unit file as the engine reads it: an old flat path of the table becomes its new path, any other path
// is returned unchanged.
[[nodiscard]] std::string canonical_unit_file(std::string_view unit_file);

}  // namespace wh40k::core
