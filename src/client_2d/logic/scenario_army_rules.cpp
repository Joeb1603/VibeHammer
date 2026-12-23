#include "scenario_army_rules.hpp"

#include <cstddef>
#include <exception>
#include <utility>

#include "core/data/datasheet.hpp"
#include "core/data/rules_inventory.hpp"
#include "core/data/scenario_loader.hpp"
#include "core/data/unit_files.hpp"

namespace wh40k::client {

namespace fs = std::filesystem;

namespace {

// A list unit and a scenario unit are the same when they name the same datasheet with the same model groups (type,
// count and weapons, in order). A list unit with a roster field the scenario can't carry here (attached, in reserves,
// embarked, an enhancement, a mark or selections) is never matched.
bool same_unit(const core::ArmyUnit& u, const nlohmann::json& s) {
    if (u.attached_to || u.reserves || u.embarked_in || u.enhancement || u.mark || !u.selected.empty()) return false;
    if (!s.is_object() || !s.contains("unit_file") || !s.contains("models") || !s.at("models").is_array()) return false;
    if (core::canonical_unit_file(s.at("unit_file").get<std::string>()) != core::canonical_unit_file(u.unit_file)) {
        return false;
    }
    const nlohmann::json& models = s.at("models");
    if (models.size() != u.models.size()) return false;
    for (std::size_t i = 0; i < u.models.size(); ++i) {
        const nlohmann::json& m = models[i];
        if (m.value("type", std::string{}) != u.models[i].type) return false;
        if (m.value("count", 0) != u.models[i].count) return false;
        if (m.value("weapons", std::vector<std::string>{}) != u.models[i].weapons) return false;
    }
    return true;
}

bool same_side(const core::ArmyList& list, const nlohmann::json& side) {
    if (!list.roster || !side.is_object() || !side.contains("units") || !side.at("units").is_array()) return false;
    const nlohmann::json& units = side.at("units");
    if (units.size() != list.units.size()) return false;
    for (std::size_t i = 0; i < list.units.size(); ++i) {
        if (!same_unit(list.units[i], units[i])) return false;
    }
    return true;
}

std::optional<core::ArmyList> stock_list_of(const nlohmann::json& side, const std::vector<core::Faction>& factions,
                                            const fs::path& repo_root) {
    for (const core::Faction& f : factions) {
        for (const std::string* file : {&f.default_army, &f.strike_force_army}) {
            if (file->empty()) continue;
            core::ArmyList list = core::load_army(repo_root / *file);
            if (same_side(list, side)) return list;
        }
    }
    return std::nullopt;
}

}  // namespace

std::optional<std::array<core::ArmyList, 2>> scenario_stock_lists(const nlohmann::json& scenario,
                                                                  const std::vector<core::Faction>& factions,
                                                                  const fs::path& repo_root) {
    if (!scenario.is_object() || !scenario.contains("sides") || !scenario.at("sides").is_object()) return std::nullopt;
    if (scenario.contains("army_rules") || scenario.contains("mission_pack")) return std::nullopt;  // already its own
    const nlohmann::json& sides = scenario.at("sides");
    if (!sides.contains("A") || !sides.contains("B")) return std::nullopt;
    std::optional<core::ArmyList> a = stock_list_of(sides.at("A"), factions, repo_root);
    if (!a) return std::nullopt;
    std::optional<core::ArmyList> b = stock_list_of(sides.at("B"), factions, repo_root);
    if (!b || a->faction == b->faction) return std::nullopt;
    return std::array<core::ArmyList, 2>{std::move(*a), std::move(*b)};
}

core::GameState load_scenario_game(const fs::path& scenario_path, const fs::path& repo_root, bool army_rules,
                                   const std::vector<core::Faction>& factions) {
    if (!army_rules) return core::load_scenario(scenario_path, repo_root);
    nlohmann::json scenario = core::read_json_file(scenario_path);
    const std::optional<std::array<core::ArmyList, 2>> lists = scenario_stock_lists(scenario, factions, repo_root);
    if (!lists) return core::load_scenario(scenario_path, repo_root);
    // 25.04: each roster's Warlord, as a custom battle writes it (the unit's "warlord" model).
    for (const auto& [key, list] : {std::pair{"A", &(*lists)[0]}, std::pair{"B", &(*lists)[1]}}) {
        if (const std::optional<core::ArmyWarlord>& w = list->roster->warlord; w && w->unit < list->units.size()) {
            scenario["sides"][key]["units"][w->unit]["warlord"] = w->model;
        }
    }
    const core::DatasheetResolver resolve = core::caching_datasheet_resolver(repo_root);
    core::add_army_rules(scenario, (*lists)[0], (*lists)[1], factions, resolve);  // D-147, D-148
    return core::build_game_state(scenario, resolve,
                                  [&repo_root](const std::string& file) { return core::read_json_file(repo_root / file); });
}

std::optional<std::string> scenario_army_rules_problem(const fs::path& scenario_path, const fs::path& repo_root,
                                                       const std::vector<core::Faction>& factions) {
    try {
        const nlohmann::json scenario = core::read_json_file(scenario_path);
        if (scenario.contains("army_rules")) return std::nullopt;
        if (scenario_stock_lists(scenario, factions, repo_root)) return std::nullopt;
        return std::string("this scenario's armies aren't stock army lists, so it plays without army rules");
    } catch (const std::exception& e) {
        return std::string("the scenario can't be read: ") + e.what();
    }
}

}  // namespace wh40k::client
