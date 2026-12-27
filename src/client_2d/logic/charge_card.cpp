#include "charge_card.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>

#include "core/engine/engine.hpp"
#include "core/geometry/units.hpp"
#include "core/rules/aircraft.hpp"
#include "core/rules/charge.hpp"
#include "core/state/queries.hpp"
#include "rolled_event.hpp"
#include "unit_style.hpp"

namespace wh40k::client {

int two_d6_percent(int needed) {
    int ways = 0;
    for (int a = 1; a <= 6; ++a) {
        for (int b = 1; b <= 6; ++b) ways += a + b >= needed ? 1 : 0;
    }
    return static_cast<int>(std::lround(100.0 * ways / 36.0));
}

std::optional<core::UnitId> picking_charge_targets(const core::GameState& state) {
    if (!state.pending) return std::nullopt;
    const auto* d = std::get_if<core::decision::SelectChargeTargets>(&state.pending->kind);
    if (d == nullptr) return std::nullopt;
    return d->unit;
}

std::optional<ChargeCard> charge_card(const core::GameState& state, core::UnitId id) {
    const core::Unit* unit = state.find_unit(id);
    if (unit == nullptr || unit->models.empty()) return std::nullopt;
    ChargeCard card;
    card.unit = id;
    const bool picking = picking_charge_targets(state) == id;
    std::vector<core::UnitId> reached;
    if (picking) {
        // The engine's own answers: every unit in some legal set of targets.
        for (const core::GameAction& a : core::legal_actions(state, state.pending->side)) {
            if (const auto* s = std::get_if<core::action::StartChargeMove>(&a)) {
                reached.insert(reached.end(), s->targets.begin(), s->targets.end());
            }
        }
        if (const std::optional<int> roll = unit->phase_flags.charge_roll) card.max_in = *roll;
    }
    std::vector<std::pair<float, ChargeOption>> found;
    for (const core::Unit& other : state.units) {
        if (other.side == unit->side || other.models.empty()) continue;
        if (!core::may_select_as_charge_target(*unit, other)) continue;
        const std::optional<float> d = core::unit_distance(*unit, other);
        if (!d || !core::within(*d, core::inches_to_mm(core::kChargeRangeInches))) continue;
        ChargeOption o;
        o.target = other.id;
        const float in = *d / core::MM_PER_INCH;
        char text[32];
        // Rounded up, so a unit 7.02" away doesn't read as a 7's reach.
        std::snprintf(text, sizeof(text), "%.1f\"", std::ceil(static_cast<double>(in) * 10.0 - 0.005) / 10.0);
        o.distance = text;
        o.needed = core::charge_roll_needed(state, *unit, {other.id}).value_or(2);
        o.percent = two_d6_percent(o.needed);
        o.reached = std::find(reached.begin(), reached.end(), other.id) != reached.end();
        found.push_back({*d, o});
    }
    std::stable_sort(found.begin(), found.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    for (auto& f : found) card.options.push_back(std::move(f.second));
    return card;
}

std::optional<ChargeSet> charge_set(const core::GameState& state, core::UnitId id,
                                    const std::vector<core::UnitId>& targets) {
    const core::Unit* unit = state.find_unit(id);
    if (unit == nullptr) return std::nullopt;
    const std::optional<int> needed = core::charge_roll_needed(state, *unit, targets);
    if (!needed) return std::nullopt;
    return ChargeSet{*needed, two_d6_percent(*needed), core::charge_reach_in(state, *unit, targets)};
}

std::vector<std::string> charge_need_lines(const core::GameState& state, core::UnitId unit, std::size_t most) {
    std::vector<std::string> out;
    const std::optional<ChargeCard> card = charge_card(state, unit);
    if (!card) return out;
    for (const ChargeOption& o : card->options) {
        if (out.size() == most) break;
        if (o.needed > 12) continue;
        out.push_back(std::to_string(o.needed) + "+ reaches " + unit_display_name(state, o.target) + " (" +
                      std::to_string(o.percent) + "%)");
    }
    return out;
}

std::optional<core::TwoD6> last_charge_dice(const std::vector<LogEntry>& log, core::UnitId unit) {
    std::optional<core::TwoD6> dice;
    for (auto e = log.rbegin(); e != log.rend() && !dice; ++e) {
        for (const core::GameEvent& ev : e->events) {  // the entry's last: the roll as it stands
            if (const auto* r = rolled_event<core::event::ChargeRolled>(ev); r != nullptr && r->unit == unit) dice = r->roll;
        }
    }
    return dice;
}

std::string heroic_intervention_risk(const core::GameState& state, core::Side charging) {
    std::string names;
    for (const core::Unit& u : state.units) {
        if (u.side == charging || u.models.empty()) continue;
        constexpr std::array kModes{core::StratagemMode::LeapToDefend, core::StratagemMode::IntoTheFray};
        const bool could = std::any_of(kModes.begin(), kModes.end(), [&](core::StratagemMode m) {
            return !core::forecast_stratagem_problem(state, u.side, core::Stratagem::HeroicIntervention,
                                                     core::WindowTiming::EndOfPhase, std::nullopt, u.id, m);
        });
        if (could) names += (names.empty() ? "" : ", ") + unit_display_name(state, u.id);
    }
    return names;
}

}  // namespace wh40k::client
