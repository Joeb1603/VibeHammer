#pragma once

// D-190 part 26 (the mockups' "Cover: BS 3+ -> 4+", "Wound 4+", "Save 5+"): what a weapon choice's rolls need against its
// target, as short chips over the forecast. Every number is core's: the attack's values with their modifiers
// (selection_attack_values), the hit and wound rolls judged face by face, and the save of the group the first attack is
// allocated to. No raylib.

#include <span>
#include <string>
#include <vector>

#include "core/model/weapon.hpp"
#include "core/rules/attacks.hpp"
#include "core/state/game_state.hpp"

namespace wh40k::client {

enum class ChipTone { Plain, Worse, Better };

struct RollChip {
    std::string text;
    ChipTone tone = ChipTone::Plain;
    std::string why{};  // the hover: what changed it; empty when nothing did
    friend bool operator==(const RollChip&, const RollChip&) = default;
};

// The chips of `selections` (one weapon profile at one target, as make_weapon_selections or make_melee_selections gives
// them): the hit roll's (with cover named when it is what changed the BS, 13.08), the wound roll's and the save's. The
// values are the first selection's; "(2 of 4)" when only some of the attacking models' shots are affected by cover.
// Empty for a target that is not on the battlefield.
[[nodiscard]] std::vector<RollChip> roll_chips(const core::GameState& state,
                                               std::span<const core::WeaponSelection> selections,
                                               const core::AttackContext& context, core::WeaponKind kind);

}  // namespace wh40k::client
