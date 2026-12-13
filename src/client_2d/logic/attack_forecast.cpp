#include "attack_forecast.hpp"

#include <cstdio>

#include "board_interaction.hpp"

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

}  // namespace

std::string forecast_text(const AttackForecast& f) {
    std::string text = "Expected: " + one_decimal(f.hits) + " hits, " + one_decimal(f.unsaved) + " unsaved, " +
                       one_decimal(f.models_destroyed) + " of " + std::to_string(f.target_models) +
                       (f.target_models == 1 ? " model" : " models") + " destroyed";
    // The wounds tell weapons apart on a target with several wounds a model.
    if (f.target_wounds > f.target_models) {
        text += " (" + one_decimal(f.damage) + " of " + std::to_string(f.target_wounds) + " wounds)";
    }
    return text;
}

std::string forecast_short(const AttackForecast& f) {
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
        const std::optional<AttackForecast> f = at_target(forecaster(state, choices[i]), target);
        if (!f) continue;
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
        e.forecast = at_target(forecaster(state, e.action), *e.target);
        if (!e.forecast) continue;
        ++forecasts;
        if (!best || better(*e.forecast, *menu[*best].forecast)) best = i;
    }
    if (best && forecasts > 1) menu[*best].best = true;
}

}  // namespace wh40k::client
