#include "head_to_head_ai.hpp"

#include <algorithm>

#include "analysis/odds.hpp"
#include "core/state/queries.hpp"

namespace wh40k::ai {

namespace {

int wounds_left(const core::Unit& u) {
    int w = 0;
    for (const core::Model& m : u.models) w += m.wounds_remaining;
    return w;
}

// What losing `damage` wounds is worth to `target`: its points share when both units have points (D-076's measure),
// else its share of 100.
double loss_value(const core::Unit& target, double damage, bool points) {
    if (points) return static_cast<double>(target.points) * damage / static_cast<double>(target.starting_wounds);
    const int w = wounds_left(target);
    return w > 0 ? 100.0 * damage / static_cast<double>(w) : 0.0;
}

client::Exchange exchange(const analysis::Volley& volley, analysis::OddsCache& cache, const core::Unit& target,
                          bool points, double scale = 1.0) {
    client::Exchange e;
    e.target_models = static_cast<int>(target.models.size());
    e.target_wounds = wounds_left(target);
    if (volley.empty()) return e;
    e.possible = true;
    if (scale <= 0.0) return e;  // every attacker gone before it fights back
    const analysis::AttackOutcome o = analysis::expected_outcome(cache, volley, analysis::snapshot_of(target, cache.records()));
    e.models_destroyed = o.models_destroyed * scale;
    e.damage = o.damage * scale;
    e.value = loss_value(target, e.damage, points);
    return e;
}

// The share of `unit`'s attacks left once it has lost `losses` (its models destroyed, expected).
double survivors(const core::Unit& unit, const client::Exchange& losses) {
    const double n = static_cast<double>(unit.models.size());
    return n > 0.0 ? std::clamp((n - losses.models_destroyed) / n, 0.0, 1.0) : 0.0;
}

}  // namespace

std::optional<client::HeadToHead> head_to_head(const core::GameState& state, core::UnitId yours, core::UnitId theirs) {
    const core::Unit* a = state.find_unit(yours);
    const core::Unit* b = state.find_unit(theirs);
    if (a == nullptr || b == nullptr || a->models.empty() || b->models.empty() || a->side == b->side) return std::nullopt;
    analysis::OddsCache cache;
    cache.set_records(analysis::records_view(state, 1.0));
    const bool points = a->points > 0 && b->points > 0 && a->starting_wounds > 0 && b->starting_wounds > 0;
    client::HeadToHead h;
    h.yours = yours;
    h.theirs = theirs;
    h.distance_mm = core::unit_distance(*a, *b).value_or(0.0f);
    analysis::ShotContext shot;
    shot.heavy = true;
    shot.gap_mm = h.distance_mm;
    h.you_shoot = exchange(analysis::unit_ranged_volley(cache, *a, *b, shot), cache, *b, points);
    h.they_shoot = exchange(analysis::unit_ranged_volley(cache, *b, *a, shot), cache, *a, points);
    const analysis::Volley a_melee = analysis::unit_melee_volley(cache, *a, *b);
    const analysis::Volley b_melee = analysis::unit_melee_volley(cache, *b, *a);
    h.you_charge = exchange(a_melee, cache, *b, points);
    h.they_hit_back = exchange(b_melee, cache, *a, points, survivors(*b, h.you_charge));
    h.they_charge = exchange(b_melee, cache, *a, points);
    h.you_hit_back = exchange(a_melee, cache, *b, points, survivors(*a, h.they_charge));
    return h;
}

}  // namespace wh40k::ai
