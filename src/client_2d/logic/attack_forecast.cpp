#include "attack_forecast.hpp"

#include <cstdio>

#include "board_interaction.hpp"
#include "core/rules/attack_sequence.hpp"
#include "core/rules/characteristics.hpp"
#include "core/rules/scoring_forecast.hpp"
#include "unit_style.hpp"
#include "warhead_view.hpp"

namespace wh40k::client {

namespace {

std::string one_decimal(double v) {
    char text[32];
    std::snprintf(text, sizeof(text), "%.1f", v);
    return text;
}

std::optional<AttackForecast> at_target(const std::vector<AttackForecast>& all, core::UnitId target) {
    for (const AttackForecast& f : all) {
        if (f.target == target) return f;
    }
    return std::nullopt;
}

// Whether `a` does more to the target than `b`: more models destroyed, then more damage (a hundredth apart).
bool better(const AttackForecast& a, const AttackForecast& b) {
    if (a.models_destroyed > b.models_destroyed + 0.01) return true;
    if (a.models_destroyed + 0.01 < b.models_destroyed) return false;
    return a.damage > b.damage + 0.01;
}

// One model with several wounds: "0.0 of 1 model" says nothing its wounds don't.
bool one_big_model(const AttackForecast& f) { return f.target_models == 1 && f.target_wounds > 1; }

}  // namespace

MissileHits missile_hits(const core::GameState& state, const core::GameAction& action,
                         const std::vector<AttackForecast>& forecasts) {
    MissileHits hits;
    const std::optional<WarheadView> missile = warhead_shot(state, action);
    if (!missile) return hits;
    const auto cast = [&](const std::vector<core::UnitId>& units, std::vector<AttackForecast>& out) {
        for (const core::UnitId id : units) {
            if (const std::optional<AttackForecast> f = at_target(forecasts, id)) out.push_back(*f);
        }
    };
    cast(missile->enemies, hits.enemies);
    cast(missile->own, hits.own);
    return hits;
}

std::string forecast_text(const AttackForecast& f) {
    const std::string rolls = "Expected: " + one_decimal(f.hits) + " hits, " + one_decimal(f.unsaved) + " unsaved, ";
    if (one_big_model(f)) return rolls + forecast_short(f);
    std::string text = rolls + one_decimal(f.models_destroyed) + " of " + std::to_string(f.target_models) +
                       (f.target_models == 1 ? " model" : " models") + " destroyed";
    // The wounds tell weapons apart on a target with several wounds a model.
    if (f.target_wounds > f.target_models) {
        text += " (" + one_decimal(f.damage) + " of " + std::to_string(f.target_wounds) + " wounds)";
    }
    return text;
}

std::string forecast_short(const AttackForecast& f) {
    if (one_big_model(f)) return one_decimal(f.damage) + " of " + std::to_string(f.target_wounds) + " wounds";
    std::string text = one_decimal(f.models_destroyed) + " of " + std::to_string(f.target_models) +
                       (f.target_models == 1 ? " model" : " models");
    if (f.target_wounds > f.target_models) text += " (" + one_decimal(f.damage) + " wounds)";
    return text;
}

std::optional<BestChoice> best_choice(const std::vector<core::GameAction>& choices, core::UnitId target,
                                      const core::GameState& state, const AttackForecaster& forecaster) {
    if (!forecaster) return std::nullopt;
    std::optional<BestChoice> best;
    for (std::size_t i = 0; i < choices.size(); ++i) {
        const std::vector<AttackForecast> all = forecaster(state, choices[i]);
        const std::optional<AttackForecast> f = at_target(all, target);
        if (!f || !missile_hits(state, choices[i], all).own.empty()) continue;  // D-244: never one that hits its own side
        if (!best || better(*f, best->forecast)) best = BestChoice{i, *f};
    }
    return best;
}

void annotate_forecasts(std::vector<MenuEntry>& menu, const core::GameState& state, const AttackForecaster& forecaster) {
    if (!forecaster) return;
    std::optional<std::size_t> best;
    std::size_t forecasts = 0;
    for (std::size_t i = 0; i < menu.size(); ++i) {
        MenuEntry& e = menu[i];
        e.best = false;
        if (e.custom || e.cancel || !e.target) continue;
        const std::vector<AttackForecast> all = forecaster(state, e.action);
        e.forecast = at_target(all, *e.target);
        e.missile = missile_hits(state, e.action, all);
        if (!e.forecast) continue;
        ++forecasts;
        if (!e.missile.own.empty()) continue;
        if (!best || better(*e.forecast, *menu[*best].forecast)) best = i;
    }
    if (best && forecasts > 1) menu[*best].best = true;
}

std::optional<std::size_t> default_entry(const std::vector<MenuEntry>& menu) {
    std::optional<std::size_t> first;
    for (std::size_t i = 0; i < menu.size(); ++i) {
        if (!menu[i].forecast || !menu[i].missile.own.empty()) continue;
        if (menu[i].best) return i;
        if (!first) first = i;
    }
    return first;
}

std::optional<std::size_t> fire_entry(const std::vector<MenuEntry>& menu, std::optional<std::size_t> focus) {
    if (!focus || *focus >= menu.size() || !menu[*focus].missile.own.empty()) return std::nullopt;
    return focus;
}

std::optional<TargetPanelView> target_panel_view(const core::GameState& state, core::UnitId target,
                                                 std::optional<core::UnitId> attacker,
                                                 std::optional<core::WeaponKind> kind) {
    const core::Unit* u = state.find_unit(target);
    if (u == nullptr || u->models.empty()) return std::nullopt;
    const core::Model& m = u->models.front();
    TargetPanelView v;
    v.name = unit_display_name(state, target);
    // 05.02 / 19.02: the T the wound rolls use (an attached unit's bodyguard's, the highest), as the forecast reads it.
    v.toughness = core::target_toughness(state, *u);
    const core::Modified sv = kind ? core::model_save(state, *u, m, *kind) : core::model_save(state, *u, m);
    if (!sv.none) v.save = sv.value;
    const core::Modified inv = kind ? core::model_invuln_save(state, *u, m, *kind) : core::model_invuln_save(state, *u, m);
    if (!inv.none && inv.value > 0) v.invulnerable = inv.value;
    v.wounds = core::wounds_characteristic(*u, m);
    v.models = static_cast<int>(u->models.size());
    for (const core::Model& each : u->models) v.wounds_left += each.wounds_remaining;
    v.vp_if_destroyed = core::destroy_value(state, core::opponent(u->side), target, attacker);
    return v;
}

}  // namespace wh40k::client
