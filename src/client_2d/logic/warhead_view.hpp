#pragma once

// M211b (D-244): the Deathstrike's missile on the board (M210, D-240): its target marker's 6" circle and the units within
// it, whichever side's they are ([PLASMA WARHEAD] resolves its attacks against each), while the marker is being placed
// (at the mouse) and once it stands. Built from core's read-only queries (D-024): core decides who is within reach.

#include <optional>
#include <span>
#include <string>
#include <vector>

#include "core/engine/actions.hpp"
#include "core/geometry/primitives.hpp"
#include "core/state/game_state.hpp"
#include "core/state/rule_record.hpp"
#include "core/types/ids.hpp"

namespace wh40k::client {

struct WarheadView {
    core::UnitId unit{};  // the unit whose missile it is
    core::Side side = core::Side::A;
    core::Position at{};
    float radius_mm = 0.0f;  // 6" from the marker's centre (a unit is hit when a model's base is within it)
    bool placing = false;    // the spot under the mouse, not placed yet
    std::vector<core::UnitId> enemies;  // the units the missile would hit now, by whose they are (unit order)
    std::vector<core::UnitId> own;      // `side`'s, the missile's own unit too
    friend bool operator==(const WarheadView&, const WarheadView&) = default;
};

// The place_marker step the pending PlaceMarker decision answers (D-175, D-187, D-240); nullptr at any other decision.
[[nodiscard]] const core::RecordPlaceMarker* placing_step(const core::GameState& state);
// The unit whose target marker the pending PlaceMarker decision places or moves (its missile not fired yet); nullopt at any
// other decision, a Tunnel Marker's included.
[[nodiscard]] std::optional<core::UnitId> placing_warhead(const core::GameState& state);
// Each target marker on the battlefield whose missile can still be fired (its unit alive, the [ONE SHOT] weapon unspent),
// and with `mouse` the one being placed there first (the marker it would move is left out). Empty with no such rule in play.
[[nodiscard]] std::vector<WarheadView> warhead_views(const core::GameState& state,
                                                     std::optional<core::Position> mouse = std::nullopt);

// A Shoot that fires the missile: its standing marker's view (core's resolved_shots makes its attacks against each unit
// within reach, though the declaration names one enemy unit); nullopt for any other action.
[[nodiscard]] std::optional<WarheadView> warhead_shot(const core::GameState& state, const core::GameAction& action);

// Why the unit's missile can't be fired at any enemy unit now with this shooting type (an engaged Deathstrike fires it with
// close-quarters shooting, 10.06), as the engine says it, without its rule citation: "Deathstrike 1 did not Remain Stationary
// this turn", "no enemy unit is within 6\" of its target marker"; nullopt when it can, or for a unit with no missile left.
[[nodiscard]] std::optional<std::string> warhead_refusal(const core::GameState& state, core::UnitId unit,
                                                         core::ShootingType type = core::ShootingType::Normal);

// The button of a unit selected to shoot with no weapon, only for its marker (D-240): "Place target marker (no shooting)",
// "Move target marker (no shooting)" once it has one.
[[nodiscard]] std::string marker_only_label(const core::GameState& state, core::UnitId unit);

// "Termagants 3 and Carnifex 5", "no enemy unit".
[[nodiscard]] std::string warhead_enemies_text(const core::GameState& state, const WarheadView& view);
// "Cadian Shock Troops 2"; empty when no unit of the missile's own side is within reach.
[[nodiscard]] std::string warhead_own_text(const core::GameState& state, const WarheadView& view);
// The board's hover lines at `at`, for each standing view whose circle holds the point: "Deathstrike 1's target marker:
// ..." then, indented, the units it would hit and its own side's among them.
[[nodiscard]] std::vector<std::string> warhead_tooltip(const core::GameState& state, std::span<const WarheadView> views,
                                                       const core::Position& at);

}  // namespace wh40k::client
