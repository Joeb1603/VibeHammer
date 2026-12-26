#pragma once

// M118 (D-120): what the board draws for a deployment map: each side's deployment zone of any shape (its convex pieces
// to fill and its outline), the dashed territory line, the Attacker's and the Defender's labels at their battlefield
// edges, and the Game panel's line naming the deployment. Read-only views of core's battlefield roles
// (core/state/battlefield_roles.hpp); no rules logic, no raylib or ImGui. Without a deployment map there is nothing to
// draw here (the board draws the strips as before M118).

#include <array>
#include <optional>
#include <string>
#include <vector>

#include "core/geometry/primitives.hpp"
#include "core/state/battlefield_roles.hpp"
#include "core/state/game_state.hpp"

namespace wh40k::client {

// A side's deployment zone on a map: convex polygons that cover it (mm, counter-clockwise), the cut-outs' arcs taken
// as the fine polygons core measures, and its outline as segments (the edges no other piece shares).
struct ZoneView {
    core::Side side = core::Side::A;
    core::BattleRole role = core::BattleRole::Attacker;
    bool decided = true;  // D-185: false while the mission pack's roll-off is still to decide the roles (drawn neutral)
    std::vector<std::vector<core::Position>> fill;
    std::vector<std::array<core::Position, 2>> outline;
};
// Side A's zone then side B's; empty without a deployment map.
[[nodiscard]] std::vector<ZoneView> zone_views(const core::GameState& state);

// The territory line's two ends (mm); nullopt without a deployment map.
[[nodiscard]] std::optional<std::array<core::Position, 2>> territory_line(const core::GameState& state);

// "Attacker: Tyranids" (D-281: the army's name, "Side A" without one) on the Attacker's battlefield edge, and the Defender's; empty without a map. `at` is the middle of a
// north or south edge, and an east or west edge's point 6" from its north end (the middle of those is where the home
// objectives of the mission pack's layouts sit).
struct RoleLabel {
    core::Side side = core::Side::A;
    core::BattleRole role = core::BattleRole::Attacker;
    core::BattlefieldEdge edge = core::BattlefieldEdge::North;
    core::Position at;  // on the edge (mm), as above
    std::string text;   // D-185: "Attacker's edge" while the roles are undecided (roles_decided)
    bool decided = true;
};
[[nodiscard]] std::vector<RoleLabel> role_labels(const core::GameState& state);

// The Game panel's line: "Deployment: Search and Destroy (Attacker: Side A, north-west; Defender: Side B)"; nullopt
// without a deployment map.
[[nodiscard]] std::optional<std::string> deployment_text(const core::GameState& state);

// D-185: whether the Attacker and the Defender are known: always with a map, but in a mission-pack game only once the
// roll-off's stage (Stage::DetermineRoles) is over; before that the board and the Game panel don't name a side for either.
[[nodiscard]] bool roles_decided(const core::GameState& state);

// A point inside a side's deployment zone: the middle of its largest piece (a map) or of its strip.
[[nodiscard]] core::Position zone_inner_point(const core::GameState& state, core::Side side);

}  // namespace wh40k::client
