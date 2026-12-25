#pragma once

// D-109 (M107): 19.01 Forming Attached Units, 24.22 Leader and 24.34 Support, as list-building rules shared by the army
// list (army_problems) and the scenario (build_game_state). Before the battle, in the Muster Armies step, each leader
// and support unit can be attached to one friendly bodyguard unit it can lead (its datasheet's `bodyguards`, from
// BSData); each bodyguard has at most one leader and one support; a unit attached to another can't be a bodyguard
// (D-109 part 3, own decision). Read-only and deterministic.

#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "core/data/datasheet.hpp"
#include "core/model/unit.hpp"

namespace wh40k::core {

// 24.22 / 24.34: the datasheet's role from its Leader or Support core ability (Leader when it has both); nullopt for
// neither.
[[nodiscard]] std::optional<AttachedRole> leader_role(const Datasheet& sheet);

// M181b (D-199, LS2): the datasheet with its Leader ability replaced with the Support ability (24.34; "replace this
// unit's Leader ability with the Support ability (this unit can still be attached to the same units)"); unchanged without
// a Leader ability.
[[nodiscard]] Datasheet as_support(const Datasheet& sheet);

// 19.01: why `leader` can't lead `bodyguard` (no Leader or Support, or the bodyguard's datasheet isn't in its
// `bodyguards`), rule-cited; nullopt when it can.
[[nodiscard]] std::optional<std::string> cannot_lead(const Datasheet& leader, const Datasheet& bodyguard);

struct AttachmentProblem {
    std::size_t unit = 0;  // the attached unit's index (or the second leader's, for a bodyguard led twice)
    std::string reason;    // rule-cited: "19.01: ...", "24.22: ...", "24.34: ..."
    friend bool operator==(const AttachmentProblem&, const AttachmentProblem&) = default;
};

// The problems of one side's attachments: `sheets[i]` is unit i's datasheet and `attached_to[i]` the index of the
// bodyguard it is attached to (nullopt: not attached). Both spans have one entry per unit. In unit order.
[[nodiscard]] std::vector<AttachmentProblem> attachment_problems(std::span<const Datasheet* const> sheets,
                                                                 std::span<const std::optional<std::size_t>> attached_to);

}  // namespace wh40k::core
