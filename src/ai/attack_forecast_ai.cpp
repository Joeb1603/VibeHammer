#include "attack_forecast_ai.hpp"

#include "analysis/odds.hpp"

namespace wh40k::ai {

std::vector<client::AttackForecast> forecast_attack(const core::GameState& state, const core::GameAction& action) {
    analysis::OddsCache cache;
    cache.set_records(analysis::records_view(state, 1.0));
    std::vector<analysis::TargetOutcome> outcomes;
    if (const auto* s = std::get_if<core::action::Shoot>(&action)) {
        if (s->shots.empty() || !s->firing_deck.empty()) return {};  // a template, or 24.14's lent weapons (not priced)
        outcomes = analysis::evaluate_shots(cache, state, s->unit, s->type, s->shots);
    } else if (const auto* f = std::get_if<core::action::Fight>(&action)) {
        if (f->declarations.empty()) return {};
        outcomes = analysis::evaluate_melee(cache, state, f->unit, f->declarations);
    } else {
        return {};
    }
    std::vector<client::AttackForecast> out;
    for (const analysis::TargetOutcome& o : outcomes) {
        const core::Unit* t = state.find_unit(o.target);
        if (t == nullptr) continue;
        client::AttackForecast f;
        f.target = o.target;
        f.attack_dice = o.outcome.attack_dice;
        f.hits = o.outcome.hits;
        f.wounds = o.outcome.wounds;
        f.unsaved = o.outcome.unsaved;
        f.damage = o.outcome.damage;
        f.models_destroyed = o.outcome.models_destroyed;
        f.target_models = static_cast<int>(t->models.size());
        for (const core::Model& m : t->models) f.target_wounds += m.wounds_remaining;
        out.push_back(f);
    }
    return out;
}

}  // namespace wh40k::ai
