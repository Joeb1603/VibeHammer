#pragma once

// M142 (D-144): the soak. For every faction of the faction index (D-142), in its order, a random roster
// (core::random_roster_army, Strike Force by default) is built, written as an army file, read back (it must be equal and
// legal), and played bot against bot against the next musterable faction's roster: on the house mission (the objective
// scenario's block, D-084; the auto-layout) and on the mission pack (the rosters' dispositions, a layout of the matchup,
// D-128), each game to its end with every action accepted. A faction that can't be mustered at all
// (core::unmusterable_reason) or whose random roster can't be drawn (core::undrawable_reason: D-144's Phase 4
// exclusions) is reported and skipped; each faction's datasheets left out for Phase 4 are listed. Exceptions are caught
// per faction and game and reported.

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "arena.hpp"
#include "bot.hpp"
#include "core/data/army_list.hpp"

namespace wh40k::ai {

struct SoakOptions {
    std::uint64_t seed = 1;  // round r uses seed + r
    int rounds = 1;
    core::BattleSize size = core::BattleSize::StrikeForce;
    std::filesystem::path dir;          // where the army files are written (created)
    std::vector<std::string> only;      // faction ids to soak (empty: every faction); opponents are still the next
    bool house = true;                  // play on the house mission
    bool pack = true;                   // play on the mission pack
    std::size_t step_cap = 5000;
    BotConfig a;
    BotConfig b;
};

struct SoakGame {
    std::uint64_t seed = 0;
    std::string mission;   // "house" or "pack"
    std::string side_a;    // faction ids
    std::string side_b;
    bool clean = false;    // finished, nothing rejected or reverted, no exception
    int end_round = 0;
    std::size_t steps = 0;
    std::size_t rejected = 0;
    std::size_t reverted = 0;
    std::size_t fallbacks = 0;
    std::optional<core::Side> winner;
    std::vector<std::string> problems;
};

struct SoakFaction {
    std::string id;
    int round = 0;
    std::optional<std::string> unmusterable;  // core::undrawable_reason at the size (unmusterable_reason first): skipped
    bool phase4 = false;                      // skipped for D-144's Phase 4 exclusions, not by the rules
    bool battle_size = false;                 // M144 (D-146): skipped as no Warlord fits the size (25.03: the Titans)
    std::vector<std::string> unverified;      // M144 (D-146): its roster's core::unverified_limits notes
    std::vector<std::string> left_out;        // its datasheets left out of random rosters for Phase 4: "name: reason"
    std::string list;                         // a summary of its roster
    std::vector<std::string> problems;        // the build / save / load steps' failures
};

struct SoakReport {
    std::vector<SoakFaction> factions;
    std::vector<SoakGame> games;
    std::string text;  // one line per faction and per game, then the summary
    [[nodiscard]] bool clean() const;
};

// `source` gains every catalogue faction (add_catalogue_factions); its mission is the house mission's block.
[[nodiscard]] SoakReport run_soak(ArmySource& source, const std::filesystem::path& repo_root, const SoakOptions& options);

// One line summing up a roster: its detachments, disposition, Warlord, units, enhancements and points.
[[nodiscard]] std::string roster_summary(const core::ArmyList& list, const core::Faction& faction,
                                         const core::DatasheetResolver& resolve);

}  // namespace wh40k::ai
