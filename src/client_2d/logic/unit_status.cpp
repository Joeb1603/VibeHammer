#include "unit_status.hpp"

#include <cmath>
#include <cstdio>

#include "core/state/queries.hpp"
#include "core/geometry/units.hpp"
#include "unit_style.hpp"

namespace wh40k::client {

std::optional<UnitStatus> unit_status(const core::GameState& state, core::UnitId id) {
    const core::Unit* unit = state.find_unit(id);
    if (unit == nullptr || unit->models.empty()) return std::nullopt;
    UnitStatus s;
    s.engaged_with = core::engaged_enemy_units(state, *unit);
    for (const core::Unit& other : state.units) {
        if (other.side == unit->side || other.models.empty()) continue;
        const std::optional<float> d = core::unit_distance(*unit, other);
        if (d && (!s.nearest_mm || *d < *s.nearest_mm)) {
            s.nearest_mm = d;
            s.nearest_enemy = other.id;
        }
    }
    return s;
}

std::string unit_status_text(const core::GameState& state, const UnitStatus& status) {
    if (status.engaged()) {
        std::string names;
        for (std::size_t i = 0; i < status.engaged_with.size(); ++i) {
            names += (i == 0 ? "" : i + 1 == status.engaged_with.size() ? " and " : ", ") +
                     unit_display_name(state, status.engaged_with[i]);
        }
        return "In combat with " + names;
    }
    if (!status.nearest_enemy || !status.nearest_mm) return "No enemy units on the battlefield";
    // Rounded down with the tolerance policy's EPS_MM (01.04), so a float distance a hair under its true value (2.08"
    // held as 2.0799999") still reads its own hundredth.
    const double gap_in = (static_cast<double>(*status.nearest_mm) + static_cast<double>(core::EPS_MM)) /
                          static_cast<double>(core::MM_PER_INCH);
    const double hundredths = std::floor(gap_in * 100.0);
    char inches[32];
    std::snprintf(inches, sizeof(inches), "%.2f", hundredths / 100.0);
    return "Not in combat: the nearest enemy, " + unit_display_name(state, *status.nearest_enemy) + ", is " + inches +
           "\" away";
}

}  // namespace wh40k::client
