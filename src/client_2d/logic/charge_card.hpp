#pragma once

// D-190 part 25 (the review of 2026-12-26): the action panel's charge, as the mockups draw it: who a unit can charge, how
// far each is, what 2D6 it needs and how likely that is, before the roll and after it. The distances and targets are
// core's (01.04, 11.04); the chance is 2D6's own arithmetic. Display only (D-024).

#include <optional>
#include <string>
#include <vector>

#include "core/state/game_state.hpp"
#include "session.hpp"

namespace wh40k::client {

// One enemy unit a charge could be at.
struct ChargeOption {
    core::UnitId target;
    std::string distance;  // "6.9\"", edge to edge
    int needed = 0;        // the lowest 2D6 that reaches it (11.04: within the roll's distance), a rule's bonus taken off,
                           // and 2" more when the unit takes to the skies (21.03)
    int percent = 0;       // the chance of that on 2D6
    bool reached = false;  // after the roll: it can be selected as a target
    std::optional<int> max_in;  // after the roll: how far a charge at it alone can go, a rule's bonus counted
    friend bool operator==(const ChargeOption&, const ChargeOption&) = default;
};

struct ChargeCard {
    core::UnitId unit;
    std::vector<ChargeOption> options;  // within 12", the closest first
    std::optional<int> max_in;          // after the roll: how far it can go
    friend bool operator==(const ChargeCard&, const ChargeCard&) = default;
};

// The chance (in per cent, rounded) of `needed` or more on 2D6.
[[nodiscard]] int two_d6_percent(int needed);

// The unit's charge, before its roll (any unit) or while its targets are picked (SelectChargeTargets).
[[nodiscard]] std::optional<ChargeCard> charge_card(const core::GameState& state, core::UnitId unit);

// The unit whose charge targets are being picked now; nullopt at any other decision.
[[nodiscard]] std::optional<core::UnitId> picking_charge_targets(const core::GameState& state);

// The dice of the unit's last Charge roll in the log, as a re-roll left them; nullopt when the log has none.
[[nodiscard]] std::optional<core::TwoD6> last_charge_dice(const std::vector<LogEntry>& log, core::UnitId unit);

// The enemy units that could use Heroic Intervention (15.11) were the Charge phase to end as things stand (core's
// forecast of the window's own checks, their CP included), by name: "Genestealers 2"; empty: none could.
[[nodiscard]] std::string heroic_intervention_risk(const core::GameState& state, core::Side charging);

}  // namespace wh40k::client
