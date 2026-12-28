#include "warhead_view.hpp"

#include <algorithm>
#include <variant>

#include "core/engine/engine.hpp"
#include "core/geometry/distance.hpp"
#include "core/geometry/units.hpp"
#include "core/model/weapon.hpp"
#include "core/rules/record_effects.hpp"
#include "core/rules/shooting.hpp"
#include "core/state/decision.hpp"
#include "core/state/queries.hpp"
#include "core/state/triggered_rules.hpp"
#include "unit_style.hpp"

namespace wh40k::client {

namespace {

// Its [PLASMA WARHEAD] weapon not fired yet (24.26 [ONE SHOT]).
bool has_warhead(const core::Unit& unit) {
    return std::any_of(unit.models.begin(), unit.models.end(), [](const core::Model& m) {
        return std::any_of(m.weapons.begin(), m.weapons.end(), [](const core::Weapon& w) {
            return !w.one_shot_spent && std::any_of(w.profiles.begin(), w.profiles.end(), [](const core::WeaponProfile& p) {
                return p.has<core::ability::PlasmaWarhead>();
            });
        });
    });
}

WarheadView view_at(const core::GameState& state, const core::Unit& unit, const core::Position& at, bool placing) {
    WarheadView v;
    v.unit = unit.id;
    v.side = unit.side;
    v.at = at;
    v.radius_mm = core::inches_to_mm(core::kPlasmaWarheadIn);
    v.placing = placing;
    for (const core::Unit& u : state.units) {
        if (u.models.empty() || !core::within_plasma_warhead(at, u)) continue;
        (u.side == unit.side ? v.own : v.enemies).push_back(u.id);
    }
    return v;
}

std::string names(const core::GameState& state, const std::vector<core::UnitId>& units) {
    std::string s;
    for (std::size_t i = 0; i < units.size(); ++i) {
        s += (i == 0 ? "" : i + 1 == units.size() ? " and " : ", ") + unit_player_name(state, units[i]);
    }
    return s;
}

}  // namespace

const core::RecordPlaceMarker* placing_step(const core::GameState& state) {
    if (!state.pending || !std::holds_alternative<core::decision::PlaceMarker>(state.pending->kind) ||
        !state.flow.rule_running || !state.army_rules) {
        return nullptr;
    }
    const core::RuleResolution& res = *state.flow.rule_running;
    if (res.rule.record >= state.army_rules->records.size()) return nullptr;
    const std::vector<core::RecordEffect>& effects = state.army_rules->records[res.rule.record].effects;
    if (res.rule.effect >= effects.size() || res.step >= effects[res.rule.effect].steps.size()) return nullptr;
    return std::get_if<core::RecordPlaceMarker>(&effects[res.rule.effect].steps[res.step]);
}

std::optional<core::UnitId> placing_warhead(const core::GameState& state) {
    const core::RecordPlaceMarker* step = placing_step(state);
    if (step == nullptr || !step->replaces) return std::nullopt;
    const core::UnitId unit = std::get<core::decision::PlaceMarker>(state.pending->kind).unit;
    const core::Unit* u = state.find_unit(unit);
    return u != nullptr && has_warhead(*u) ? std::optional(unit) : std::nullopt;
}

std::vector<WarheadView> warhead_views(const core::GameState& state, std::optional<core::Position> mouse) {
    std::vector<WarheadView> out;
    if (!core::records_in_play(state)) return out;
    const std::optional<core::UnitId> placing = mouse ? placing_warhead(state) : std::nullopt;
    if (placing) out.push_back(view_at(state, *state.find_unit(*placing), *mouse, true));
    if (state.markers.empty()) return out;
    for (const core::Unit& u : state.units) {
        if (u.models.empty() || placing == std::optional(u.id) || !has_warhead(u)) continue;
        if (const core::RuleMarker* m = core::target_marker(state, u)) out.push_back(view_at(state, u, m->position, false));
    }
    return out;
}

std::optional<WarheadView> warhead_shot(const core::GameState& state, const core::GameAction& action) {
    const auto* shoot = std::get_if<core::action::Shoot>(&action);
    const core::Unit* u = shoot != nullptr ? state.find_unit(shoot->unit) : nullptr;
    if (u == nullptr) return std::nullopt;
    const core::RuleMarker* marker = core::target_marker(state, *u);
    if (marker == nullptr) return std::nullopt;
    const bool fired = std::any_of(shoot->shots.begin(), shoot->shots.end(), [&](const core::ShotDeclaration& s) {
        const core::Model* m = core::find_model(*u, s.model);
        return m != nullptr && s.weapon_index < m->weapons.size() &&
               s.profile_index < m->weapons[s.weapon_index].profiles.size() &&
               m->weapons[s.weapon_index].profiles[s.profile_index].has<core::ability::PlasmaWarhead>();
    });
    return fired ? std::optional(view_at(state, *u, marker->position, false)) : std::nullopt;
}

std::optional<std::string> warhead_refusal(const core::GameState& state, core::UnitId unit, core::ShootingType type) {
    const core::Unit* u = state.find_unit(unit);
    if (u == nullptr) return std::nullopt;
    std::optional<core::ShotDeclaration> missile;
    for (const core::Model& m : u->models) {
        for (std::size_t w = 0; w < m.weapons.size() && !missile; ++w) {
            if (m.weapons[w].one_shot_spent) continue;
            for (std::size_t p = 0; p < m.weapons[w].profiles.size() && !missile; ++p) {
                if (m.weapons[w].profiles[p].has<core::ability::PlasmaWarhead>()) missile = core::ShotDeclaration{m.id, w, p, {}};
            }
        }
    }
    if (!missile) return std::nullopt;
    std::string why;
    for (const core::Unit& enemy : state.units) {
        if (enemy.side == u->side || enemy.models.empty()) continue;
        missile->target = enemy.id;
        const core::ValidationResult v =
            core::validate_action(state, u->side, core::action::Shoot{unit, type, {*missile}});
        if (v.ok()) return std::nullopt;
        why = v.reasons.front();
    }
    if (why.empty()) return std::nullopt;
    if (why.find("is not within 6\"") != std::string::npos) return std::string("no enemy unit is within 6\" of its target marker");
    // "D-240: unit 1 did not Remain Stationary this turn ('Deathstrike missile', Plasma Warhead)".
    if (const std::size_t code = why.find(": "); code != std::string::npos) why.erase(0, code + 2);
    if (const std::size_t tail = why.rfind(" ('"); tail != std::string::npos) why.erase(tail);
    const std::string label = "unit " + std::to_string(unit.v);
    if (why.rfind(label + " ", 0) == 0) why.replace(0, label.size(), unit_player_name(state, unit));
    return why;
}

std::string marker_only_label(const core::GameState& state, core::UnitId unit) {
    const core::Unit* u = state.find_unit(unit);
    const bool stands = u != nullptr && core::target_marker(state, *u) != nullptr;
    return std::string(stands ? "Move" : "Place") + " target marker (no shooting)";
}

std::string warhead_enemies_text(const core::GameState& state, const WarheadView& view) {
    return view.enemies.empty() ? std::string("no enemy unit") : names(state, view.enemies);
}

std::string warhead_own_text(const core::GameState& state, const WarheadView& view) { return names(state, view.own); }

std::vector<std::string> warhead_tooltip(const core::GameState& state, std::span<const WarheadView> views,
                                         const core::Position& at) {
    std::vector<std::string> out;
    for (const WarheadView& v : views) {
        if (v.placing || core::centre_distance(v.at, at) > v.radius_mm) continue;
        out.push_back(unit_player_name(state, v.unit) +
                      "'s target marker: its missile hits every unit within 6\" of it, friend or foe");
        out.push_back("  Would hit now: " + warhead_enemies_text(state, v) +
                      (v.own.empty() ? std::string() : "; on its own side: " + warhead_own_text(state, v)));
    }
    return out;
}

}  // namespace wh40k::client
