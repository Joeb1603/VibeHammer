#pragma once

// D-190 part 32, the mockups' start screen: what its "New battle" page shows of the army builder's battle (the two armies
// as cards, the mission), and a saved game in a few words for the "Continue" row. Words and lists only, over ArmyBuilder:
// no raylib or ImGui.

#include <filesystem>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "army_builder.hpp"
#include "core/state/game_state.hpp"
#include "settings.hpp"

namespace wh40k::client {

struct ArmyCardRow {
    std::string text;  // "Legionaries \u00d710", "Chaos Lord \u00b7 Warlord"
    int points = 0;
    friend bool operator==(const ArmyCardRow&, const ArmyCardRow&) = default;
};

struct ArmyCard {
    core::Side side = core::Side::A;
    std::string owner;     // "YOU \u00b7 SIDE A", "BOT \u00b7 SIDE B", "PLAYER 1 \u00b7 SIDE A"
    std::string title;     // the faction
    std::string subtitle;  // "Pactbound Zealots \u00b7 Take and Hold"; a list without a roster: its name
    std::string list;      // the list's name, for the hover
    int points = 0;
    int limit = 0;
    std::vector<ArmyCardRow> rows;  // the Warlord first, then in list order
    friend bool operator==(const ArmyCard&, const ArmyCard&) = default;
};

[[nodiscard]] ArmyCard army_card(const ArmyBuilder& builder, core::Side side, core::Side human);

// The mission card's lines, label and value: the pack's pairing, deployment map and layout, or the objective mission's.
// `map`: the battlefield shown beside them (mission_map).
[[nodiscard]] std::vector<std::pair<std::string, std::string>> mission_lines(const ArmyBuilder& builder,
                                                                             const core::GameState* map);

// The battlefield the battle is fought on, with no units, for the card's small map: the pack's layout, or the scenario
// whose mission and terrain a battle without the pack takes. nullopt when its file can't be read.
[[nodiscard]] std::optional<core::GameState> mission_map(const ArmyBuilder& builder);

// "Round 2 \u00b7 vs bot", "Deployment \u00b7 hotseat", "Finished \u00b7 bot vs bot"; empty for a file that is no saved game.
[[nodiscard]] std::string save_summary(const std::filesystem::path& file);

// D-190 part 35: a replay file in words, for the replay list.
struct ReplayCard {
    std::string title;  // "Chaos Space Marines vs Tyranids"; the file's name when it can't be read
    std::string state;  // where it ends: "Round 2", "Deployment", "Finished, Tyranids won", "Finished, a draw"
    std::string topic;  // the file's name in words, without an example's milestone: "Cover bot game"
    std::string about;  // the file's own description
};
// `file` is relative to `root` (or absolute), as list_replays gives it.
[[nodiscard]] ReplayCard replay_card(const std::filesystem::path& root, const std::string& file);

// D-190 part 35: a problem as the start page shows it: plain_first without the rule and decision numbers at its end
// (the hover keeps the whole), nor those in its brackets: "kept once (25.04: each once)" -> "kept once (each once)".
[[nodiscard]] std::string problem_line(const std::string& problem);

// D-190 part 35: what loading a list for another battle size did to the battle, or "" when the size is the same: "Now an
// Incursion battle (1000 points). Tyranids changed to their Incursion list." `other` is the other side's list before.
[[nodiscard]] std::string size_change_note(const ArmyBuilder& builder, core::BattleSize before, core::Side loaded,
                                           const core::ArmyList& other);

}  // namespace wh40k::client
