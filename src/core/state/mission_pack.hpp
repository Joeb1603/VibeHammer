#pragma once

// M126 (D-128): a mission-pack game, played through the Tournament Companion's mission sequence
// (docs/gdmissions/tournament_companion.md): each side's force disposition, the layout, the roll-offs for the
// Attacker and Defender (step 5) and for the first turn (step 10). Mission::pack holds the game's dispositions and
// layout (JSON "pack", omitted when absent, so every older file reads and writes as before); FlowState::roll_off holds
// a roll-off in progress. The steps are Stage::DetermineRoles and Stage::DetermineFirstTurn (engine/mission_sequence.cpp).

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "core/state/force_disposition.hpp"
#include "core/types/ids.hpp"

namespace wh40k::core {

struct GameState;

// The game's force dispositions (Companion step 1, by side_index) and its layout (step 3: the layout file's name, as
// the scenario names it).
struct MissionPack {
    std::array<ForceDisposition, 2> dispositions{};
    std::string layout;
    friend bool operator==(const MissionPack&, const MissionPack&) = default;
};

// Which roll-off: step 5's (the winner decides who is the Attacker) or step 10's (the winner takes the first turn).
enum class RollOffPurpose : std::uint8_t { Roles, FirstTurn };
[[nodiscard]] std::string_view roll_off_purpose_name(RollOffPurpose purpose);  // "roles", "first_turn"
[[nodiscard]] std::optional<RollOffPurpose> roll_off_purpose_from_name(std::string_view name);

// App 01.05.05 Roll Off: both players roll one D6 (Side A first, own decision) and the highest wins; on a tie both roll
// again. `rolls` by side_index, nullopt until that player has rolled (both cleared again after a tie).
struct RollOff {
    std::array<std::optional<int>, 2> rolls{};
    friend bool operator==(const RollOff&, const RollOff&) = default;
};

// The winner once both have rolled and the rolls differ.
[[nodiscard]] std::optional<Side> roll_off_winner(const RollOff& r);

// A mission-pack game: its mission has a pack (Mission::pack).
[[nodiscard]] bool is_mission_pack(const GameState& state);

// The roll-off of the current stage (DetermineRoles: Roles, DetermineFirstTurn: FirstTurn).
[[nodiscard]] std::optional<RollOffPurpose> roll_off_purpose(const GameState& state);

}  // namespace wh40k::core
