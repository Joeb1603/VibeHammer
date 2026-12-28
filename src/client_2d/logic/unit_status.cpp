#include "unit_status.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "core/state/queries.hpp"
#include "core/geometry/units.hpp"
#include "unit_style.hpp"
#include "warhead_view.hpp"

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

std::optional<BusyUnit> busy_unit(const core::GameState& state) {
    const core::FlowState& f = state.flow;
    const bool fight_phase = core::phase_of(f.stage) == core::Phase::Fight;
    std::optional<BusyUnit> out;
    if (f.attack) {
        out = BusyUnit{f.attack->attacker, fight_phase ? "Fighting" : "Shooting"};
    } else if (f.fight) {
        out = BusyUnit{f.fight->unit, "Fighting"};
    } else if (f.charge) {
        out = BusyUnit{f.charge->unit, "Charging"};
    } else if (f.move) {
        const char* doing = f.move->type == core::MoveType::Advance    ? "Advancing"
                            : f.move->type == core::MoveType::FallBack ? "Falling back"
                                                                       : "Moving";
        out = BusyUnit{f.move->unit, doing};
    } else if (f.activation) {
        const char* doing = f.activation->kind == core::ActivationKind::Shoot   ? "Shooting"
                            : f.activation->kind == core::ActivationKind::Fight ? "Fighting"
                                                                                : "Moving";
        out = BusyUnit{f.activation->unit, doing};
    }
    if (out && state.find_unit(out->unit) == nullptr) return std::nullopt;  // not on the battlefield
    return out;
}

namespace {

std::string weapon_name(const core::GameState& state, core::ModelId model, std::size_t weapon) {
    const core::Model* m = core::find_model(state, model);
    if (m == nullptr || weapon >= m->weapons.size()) return {};
    return m->weapons[weapon].name;
}

void add_line(std::vector<FireLine>& out, FireLine line) {
    if (std::find(out.begin(), out.end(), line) == out.end()) out.push_back(std::move(line));
}

}  // namespace

std::vector<FireLine> fire_lines(const core::GameState& state, const core::GameAction& action) {
    std::vector<FireLine> out;
    if (const auto* shoot = std::get_if<core::action::Shoot>(&action)) {
        for (const core::ShotDeclaration& d : shoot->shots) {
            std::optional<core::Position> marker;  // M211b (D-244): the missile's
            if (const std::optional<WarheadView> missile = warhead_shot(state, core::action::Shoot{shoot->unit, shoot->type, {d}})) {
                marker = missile->at;
            }
            add_line(out, FireLine{d.model, d.target, weapon_name(state, d.model, d.weapon_index), marker});
        }
    } else if (const auto* fight = std::get_if<core::action::Fight>(&action)) {
        for (const core::MeleeDeclaration& d : fight->declarations) {
            for (const core::MeleeTarget& t : d.targets) {
                add_line(out, FireLine{d.model, t.unit, weapon_name(state, d.model, d.weapon_index)});
            }
        }
    }
    return out;
}

std::string unit_activity_word(const core::GameState& state, core::UnitId unit, bool stationary) {
    if (const std::optional<BusyUnit> busy = busy_unit(state); busy && busy->unit == unit) return busy->doing;
    const core::Unit* u = state.find_unit(unit);
    if (u == nullptr || u->models.empty()) return {};
    // The phase flags are reset when the next Movement phase starts (selected_to_shoot and selected_to_fight only at
    // their own phase's start), so before it (the next turn's Command phase) they are the previous turn's.
    const core::Stage stage = state.flow.stage;
    const bool this_turn = stage >= core::Stage::StartOfMovementPhase && stage <= core::Stage::EndOfTurn;
    if (this_turn && u->phase_flags.selected_to_fight) return "Fought";
    if (this_turn && u->phase_flags.selected_to_shoot) return "Shot";
    if (u->turn_flags.made_charge_move) return "Charged";
    if (u->turn_flags.advanced) return "Advanced";
    if (u->turn_flags.fell_back) return "Fell back";
    if (stationary || u->turn_flags.remained_stationary) return "Stationary";
    if (this_turn && u->phase_flags.selected_to_move) return "Moved";
    return {};
}

}  // namespace wh40k::client
