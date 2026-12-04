// M126 (D-128): the mission pack's queries (core/state/mission_pack.hpp).

#include "core/state/mission_pack.hpp"

#include "core/state/game_state.hpp"

namespace wh40k::core {

std::string_view roll_off_purpose_name(RollOffPurpose purpose) {
    switch (purpose) {
        case RollOffPurpose::Roles: return "roles";
        case RollOffPurpose::FirstTurn: return "first_turn";
    }
    return "roles";
}

std::optional<RollOffPurpose> roll_off_purpose_from_name(std::string_view name) {
    for (const RollOffPurpose p : {RollOffPurpose::Roles, RollOffPurpose::FirstTurn}) {
        if (roll_off_purpose_name(p) == name) return p;
    }
    return std::nullopt;
}

std::optional<Side> roll_off_winner(const RollOff& r) {
    const std::optional<int>& a = r.rolls[side_index(Side::A)];
    const std::optional<int>& b = r.rolls[side_index(Side::B)];
    if (!a || !b || *a == *b) return std::nullopt;
    return *a > *b ? Side::A : Side::B;
}

bool is_mission_pack(const GameState& state) { return state.mission && state.mission->pack; }

std::optional<RollOffPurpose> roll_off_purpose(const GameState& state) {
    if (state.flow.stage == Stage::DetermineRoles) return RollOffPurpose::Roles;
    if (state.flow.stage == Stage::DetermineFirstTurn) return RollOffPurpose::FirstTurn;
    return std::nullopt;
}

}  // namespace wh40k::core
