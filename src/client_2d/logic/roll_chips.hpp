#pragma once

// D-190 part 26 (the mockups' "Cover: BS 3+ -> 4+", "Wound 4+", "Save 5+"): what a weapon choice's rolls need against its
// target, as short chips over the forecast. Every number is core's: the attack's values with their modifiers
// (selection_attack_values), the hit and wound rolls judged face by face, and the save of the group the first attack is
// allocated to. No raylib.

#include <optional>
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

// The lowest unmodified D6 that hits with this profile (05.01), as core judges it: with its modifiers, a snap shot's 6 and
// indirect fire's failures (10.07); nullopt when it makes no hit roll ([TORRENT]).
[[nodiscard]] std::optional<int> hit_needed(const core::AttackProfile& profile);
// The lowest unmodified D6 that wounds (05.02) where S against T needs `required` (WoundRolls::required), with the
// profile's modifier and critical wounds.
[[nodiscard]] std::optional<int> wound_needed_on(const core::AttackProfile& profile, int required);

// The lowest unmodified D6 that saves a model of `group` (05.04), by its Sv after AP or its InSv; nullopt when none does.
[[nodiscard]] std::optional<int> save_needed(const core::AllocationGroup& group, int armour_penetration);

// The chips of `selections` (one weapon profile at one target, as make_weapon_selections or make_melee_selections gives
// them): the hit roll's (with cover named when it is what changed the BS, 13.08), the wound roll's and the save's. The
// values are the first selection's; "(2 of 4)" when only some of the attacking models' shots are affected by cover.
// Empty for a target that is not on the battlefield.
[[nodiscard]] std::vector<RollChip> roll_chips(const core::GameState& state,
                                               std::span<const core::WeaponSelection> selections,
                                               const core::AttackContext& context, core::WeaponKind kind);

}  // namespace wh40k::client
