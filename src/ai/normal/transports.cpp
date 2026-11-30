#include "normal/transports.hpp"

#include <limits>
#include <string>
#include <utility>
#include <variant>

#include "core/geometry/units.hpp"
#include "core/model/keywords.hpp"
#include "core/state/queries.hpp"
#include "core/state/transports.hpp"
#include "unit_style.hpp"

namespace wh40k::ai::normal {

namespace {

using core::GameAction;
using core::GameState;

PolicyResult single(GameAction a, std::string reason) { return PolicyResult{std::move(a), std::move(reason), {}}; }

// The distance (mm) from `unit` (on the battlefield) to the closest enemy unit; +inf with none.
float closest_enemy_mm(const GameState& state, const core::Unit& unit) {
    float best = std::numeric_limits<float>::infinity();
    for (const core::Unit& e : state.units) {
        if (e.side == unit.side || core::is_destroyed(e)) continue;
        if (const std::optional<float> d = core::unit_distance(unit, e)) best = std::min(best, *d);
    }
    return best;
}

bool far_from_enemy(const GameState& state, const core::Unit& unit) {
    return closest_enemy_mm(state, unit) > core::inches_to_mm(kRideKeepAwayIn) + core::EPS_MM;
}

}  // namespace

std::optional<PolicyResult> decide_disembark(const GameState& state, const std::vector<GameAction>& legal,
                                             const MoveWeights& weights) {
    // The lowest-id embarked unit among the answers (they are listed in id order).
    std::optional<core::UnitId> unit;
    for (const GameAction& a : legal) {
        if (const auto* m = std::get_if<core::action::StartMove>(&a)) {
            unit = m->unit;
            break;
        }
    }
    if (!unit) return std::nullopt;
    const std::string name = client::unit_display_name(state, *unit);
    std::optional<GameAction> stay;
    std::optional<core::action::StartDisembark> out;
    for (const GameAction& a : legal) {
        if (const auto* m = std::get_if<core::action::StartMove>(&a); m != nullptr && m->unit == *unit) stay = a;
        if (const auto* d = std::get_if<core::action::StartDisembark>(&a); d != nullptr && d->unit == *unit && !out &&
                                                                           d->mode != core::DisembarkMode::Combat) {
            out = *d;
        }
    }
    if (!stay) return std::nullopt;
    if (!out || !core::propose_disembark(state, *unit, out->mode)) {
        return single(*stay, "Stay embarked: " + name + " (no Rapid or Tactical Disembark set-up; never Combat)");
    }
    if (weights.ride > 0.0) {
        const core::EmbarkedUnit* e = core::find_embarked(state, *unit);
        const core::Unit* t = e != nullptr ? state.find_unit(e->transport) : nullptr;
        if (t != nullptr && far_from_enemy(state, *t)) {
            return single(*stay, "Stay embarked: " + name + " (ride: its TRANSPORT is more than 12\" from every enemy)");
        }
    }
    return single(*out, "Disembark (" + std::string(core::disembark_mode_name(out->mode)) + "): " + name +
                            " at its first chance (18.04)");
}

std::optional<PolicyResult> decide_disembark_set_up(const GameState&, const std::vector<GameAction>& legal) {
    for (const GameAction& a : legal) {
        if (const auto* d = std::get_if<core::action::DeployUnit>(&a); d != nullptr && !d->models.empty()) {
            return single(a, "Set the unit up at the engine's proposal (18.04 / 18.05)");
        }
    }
    for (const GameAction& a : legal) {
        if (std::holds_alternative<core::action::CancelDisembark>(a)) {
            return single(a, "Cancel the disembark: no set-up found (03.02.01)");
        }
        if (std::holds_alternative<core::action::CannotSetUp>(a)) {
            return single(a, "No model can be set up (18.05): the unit is destroyed");
        }
    }
    return std::nullopt;
}

std::optional<PolicyResult> decide_disembarked_move(const std::vector<GameAction>& legal) {
    for (const GameAction& a : legal) {
        if (const auto* m = std::get_if<core::action::StartMove>(&a); m != nullptr && m->move_type == core::MoveType::Normal) {
            return single(a, "A Normal move after the Tactical Disembark (18.04)");
        }
    }
    return std::nullopt;
}

std::optional<PolicyResult> decide_embark(const GameState& state, const std::vector<GameAction>& legal,
                                          const MoveWeights& weights) {
    std::optional<GameAction> decline;
    std::optional<GameAction> embark;
    for (const GameAction& a : legal) {
        if (std::holds_alternative<core::action::DeclineEmbark>(a) && !decline) decline = a;
        if (std::holds_alternative<core::action::Embark>(a) && !embark) embark = a;
    }
    if (!decline) return std::nullopt;
    if (weights.ride > 0.0 && embark) {
        const core::Unit* u = state.find_unit(std::get<core::action::Embark>(*embark).unit);
        if (u != nullptr && far_from_enemy(state, *u)) {
            return single(*embark, "Embark (ride): " + client::unit_display_name(state, u->id) +
                                       " is more than 12\" from every enemy unit (18.02)");
        }
    }
    return single(*decline, "Don't embark (18.02)");
}

}  // namespace wh40k::ai::normal
