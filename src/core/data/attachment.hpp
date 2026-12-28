#pragma once

// D-109 (M107): 19.01 Forming Attached Units, 24.22 Leader and 24.34 Support, as list-building rules shared by the army
// list (army_problems) and the scenario (build_game_state). Before the battle, in the Muster Armies step, each leader
// and support unit can be attached to one friendly bodyguard unit it can lead (its datasheet's `bodyguards`, from
// BSData); each bodyguard has at most one leader and one support; a unit attached to another can't be a bodyguard
// (D-109 part 3, own decision). Read-only and deterministic.
// M210 (D-240): a datasheet's `joins` (UnitJoin: the unit joins another in the Declare Battle Formations step and counts
// as part of it) and `leaders` (LeaderLimit: more than one Leader unit) are read here too, where the caller has set them
// (roster_role_sheets, or a scenario's unit).

#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "core/data/datasheet.hpp"
#include "core/model/unit.hpp"

namespace wh40k::core {

// 24.22 / 24.34: the datasheet's role from its Leader or Support core ability (Leader when it has both); nullopt for
// neither. Joined for a datasheet that `joins` a unit (D-240).
[[nodiscard]] std::optional<AttachedRole> leader_role(const Datasheet& sheet);

// M181b (D-199, LS2): the datasheet with its Leader ability replaced with the Support ability (24.34; "replace this
// unit's Leader ability with the Support ability (this unit can still be attached to the same units)"); unchanged without
// a Leader ability.
[[nodiscard]] Datasheet as_support(const Datasheet& sheet);

// 19.01: why `leader` can't lead `bodyguard` (no Leader or Support, or the bodyguard's datasheet isn't in its
// `bodyguards`), rule-cited; nullopt when it can.
[[nodiscard]] std::optional<std::string> cannot_lead(const Datasheet& leader, const Datasheet& bodyguard);

// M210 (D-240, LA1): why `unit` can't join a unit of the datasheet `other` that the units `leading` lead, by its `joins`:
// not one of its "units", or led by none of its "led_by". Rule-cited; nullopt when it can.
[[nodiscard]] std::optional<std::string> cannot_join(const Datasheet& unit, const Datasheet& other,
                                                     std::span<const Datasheet* const> leading);

// 19.01 / D-240: why unit i of the list can't be attached to unit b (cannot_lead, or cannot_join with the units attached
// to b leading it), by their datasheets alone: neither the slots nor a unit's other attachments (attachment_problems).
[[nodiscard]] std::optional<std::string> cannot_attach(std::span<const Datasheet* const> sheets,
                                                       std::span<const std::optional<std::size_t>> attached_to,
                                                       std::size_t i, std::size_t b);

// The unit of the list that unit `i` is part of: the last of the units it is attached to in turn (a unit that joined a
// unit leading another is part of the attached unit: D-240); `i` itself when it is attached to none. A chain that leaves
// the list or comes back to itself ends where it breaks (attachment_problems reports it).
[[nodiscard]] std::size_t attached_root(std::span<const std::optional<std::size_t>> attached_to, std::size_t i);

struct AttachmentProblem {
    std::size_t unit = 0;  // the attached unit's index (or the second leader's, for a bodyguard led twice)
    std::string reason;    // rule-cited: "19.01: ...", "24.22: ...", "24.34: ..."
    friend bool operator==(const AttachmentProblem&, const AttachmentProblem&) = default;
};

// The problems of one side's attachments: `sheets[i]` is unit i's datasheet and `attached_to[i]` the index of the
// bodyguard it is attached to, or of the unit it joined (nullopt: not attached). Both spans have one entry per unit. In
// unit order. M210 (D-240): a unit that must join one ("must") and can, in none, is a problem; one that can't is none: it
// takes no part in the battle (takes_no_part).
[[nodiscard]] std::vector<AttachmentProblem> attachment_problems(std::span<const Datasheet* const> sheets,
                                                                 std::span<const std::optional<std::size_t>> attached_to);

// M210 (D-240, LA1): "If it is not possible to join this model to a COMMAND SQUAD, it does not take part in the battle and
// counts as having been destroyed": unit i must join a unit and joined none (attachment_problems says when it could).
[[nodiscard]] bool takes_no_part(const Datasheet& sheet, bool attached);

}  // namespace wh40k::core
