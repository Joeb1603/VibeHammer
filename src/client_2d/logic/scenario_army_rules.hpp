#pragma once
// D-185 (the playability review's item 1): army rules in a scenario game. A scenario whose two sides are stock army
// lists (the same units with the same models and weapons, in order) can be played with army rules on: the lists'
// rosters give each side its army faction, detachment and Warlord, and core's add_army_rules its inventory and records,
// as a custom battle has them (D-147, D-148). Another scenario plays as it is. No rendering.

#include <array>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/data/army_list.hpp"
#include "core/state/game_state.hpp"

namespace wh40k::client {

// The stock lists (Faction::default_army or strike_force_army) the scenario's sides A and B are, or nullopt when a side
// is none of them. `repo_root` resolves the lists' files.
[[nodiscard]] std::optional<std::array<core::ArmyList, 2>> scenario_stock_lists(
    const nlohmann::json& scenario, const std::vector<core::Faction>& factions, const std::filesystem::path& repo_root);

// The scenario file's game: with `army_rules` and stock-list sides, with their rosters' Warlords and army rules on;
// otherwise exactly core::load_scenario's. Throws as load_scenario does.
[[nodiscard]] core::GameState load_scenario_game(const std::filesystem::path& scenario_path,
                                                 const std::filesystem::path& repo_root, bool army_rules,
                                                 const std::vector<core::Faction>& factions);

// Why a scenario can't have army rules ("its armies aren't stock lists"), or nullopt when it can. For the start screen.
[[nodiscard]] std::optional<std::string> scenario_army_rules_problem(const std::filesystem::path& scenario_path,
                                                                     const std::filesystem::path& repo_root,
                                                                     const std::vector<core::Faction>& factions);

}  // namespace wh40k::client
