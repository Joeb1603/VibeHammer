#include "core/data/unit_files.hpp"

#include <array>

namespace wh40k::core {

namespace {

// D-137: the eleven datasheets of M134 and the folders they moved to (byte for byte the same files).
constexpr std::array<LegacyUnitFile, 11> kLegacy{{
    {"data/units/chaos_lord.json", "data/units/chaos_chaos_space_marines/chaos_lord.json"},
    {"data/units/chaos_terminator_squad.json", "data/units/chaos_chaos_space_marines/chaos_terminator_squad.json"},
    {"data/units/genestealers.json", "data/units/tyranids/genestealers.json"},
    {"data/units/havocs.json", "data/units/chaos_chaos_space_marines/havocs.json"},
    {"data/units/hive_tyrant.json", "data/units/tyranids/hive_tyrant.json"},
    {"data/units/intercessor_squad.json", "data/units/imperium_space_marines/intercessor_squad.json"},
    {"data/units/legionaries.json", "data/units/chaos_chaos_space_marines/legionaries.json"},
    {"data/units/screamer_killer.json", "data/units/tyranids/screamer_killer.json"},
    {"data/units/termagants.json", "data/units/tyranids/termagants.json"},
    {"data/units/tyrannofex.json", "data/units/tyranids/tyrannofex.json"},
    {"data/units/tyrant_guard.json", "data/units/tyranids/tyrant_guard.json"},
}};

}  // namespace

std::span<const LegacyUnitFile> legacy_unit_files() { return kLegacy; }

std::string canonical_unit_file(std::string_view unit_file) {
    for (const LegacyUnitFile& l : kLegacy) {
        if (l.old_path == unit_file) return std::string(l.path);
    }
    return std::string(unit_file);
}

std::string unfrozen_path(std::string_view path) {
    constexpr std::string_view kFrozen = "data/frozen/";
    if (!path.starts_with(kFrozen)) return std::string(path);
    const std::string_view rest = path.substr(kFrozen.size());
    const std::size_t slash = rest.find('/');
    if (slash == 0 || slash == std::string_view::npos || slash + 1 == rest.size()) return std::string(path);
    return "data/" + std::string(rest.substr(slash + 1));
}

}  // namespace wh40k::core
