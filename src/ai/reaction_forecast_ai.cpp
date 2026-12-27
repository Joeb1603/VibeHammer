#include "reaction_forecast_ai.hpp"

#include <algorithm>
#include <vector>

#include "analysis/odds.hpp"
#include "core/rules/attack_sequence.hpp"
#include "core/rules/attacks.hpp"
#include "core/state/queries.hpp"
#include "simulator.hpp"
#include "state_hash.hpp"

namespace wh40k::ai {

namespace {

// The flow's attacks at `target` as they stand in `state`; nullopt when none wait.
std::optional<client::ReactionSide> read_attacks(const core::GameState& state, core::UnitId target) {
    const std::optional<client::WaitingAttacks> waiting = client::waiting_attacks(state);
    if (!waiting) return std::nullopt;
    const client::WaitingAttacks& flow = *waiting;
    const core::Unit* unit = state.find_unit(target);
    const core::WeaponSelection* first = nullptr;
    std::vector<core::WeaponSelection> at_target;
    core::WeaponKind kind = core::WeaponKind::Ranged;
    for (const core::WeaponSelection& s : *flow.selections) {
        if (s.target != target) continue;
        const core::Model* m = core::find_model(state, s.attacker);
        if (m == nullptr || s.weapon_index >= m->weapons.size()) return std::nullopt;
        const core::Weapon& w = m->weapons[s.weapon_index];
        if (s.profile_index >= w.profiles.size()) return std::nullopt;
        if (first == nullptr) {
            first = &s;
            kind = w.kind;
        }
        at_target.push_back(s);
    }
    if (unit == nullptr || unit->models.empty() || first == nullptr) return std::nullopt;
    client::ReactionSide out;
    const core::AttackValues v = core::selection_attack_values(state, *first, flow.context);
    out.strength = v.strength.value;
    out.ap = v.armour_penetration.value;
    out.hit_modifier = v.hit.net;
    out.wound_modifier = v.wound.net;
    const std::vector<core::AllocationGroup> groups = core::create_allocation_groups(
        state, *unit,
        core::save_against(state, core::find_unit_of_model(state, first->attacker)->id, *first,
                           core::to_attack_profile(v), kind));
    if (!groups.empty()) {
        for (int d = 2; d <= 6 && !out.save; ++d) {
            if (core::check_save_roll(d, groups.front(), out.ap).outcome != core::SaveOutcome::InflictsDamage) out.save = d;
        }
    }
    analysis::OddsCache cache;
    cache.set_records(analysis::records_view(state, 1.0));
    const std::vector<analysis::TargetOutcome> outcomes =
        analysis::evaluate_selections(cache, state, at_target, flow.context);
    // Attacks the target saves against differently (a psychic weapon beside others) have no one answer: no comparison.
    const auto at = std::find_if(outcomes.begin(), outcomes.end(),
                                 [&](const analysis::TargetOutcome& o) { return o.target == target; });
    if (at == outcomes.end()) return std::nullopt;
    out.models_lost = at->outcome.models_destroyed;
    return out;
}

}  // namespace

std::optional<client::ReactionForecast> forecast_reaction(const core::GameState& state, const core::GameAction& answer) {
    core::UnitId target{};
    if (const auto* s = std::get_if<core::action::UseStratagem>(&answer)) {
        target = s->unit;
    } else if (const auto* r = std::get_if<core::action::UseRule>(&answer); r != nullptr && r->unit) {
        target = *r->unit;
    } else {
        return std::nullopt;
    }
    if (!state.pending) return std::nullopt;
    // Once attacks have begun to be resolved (an attack just allocated, a model just destroyed) the flow's selections no
    // longer say what is still to come: counting them again would forecast losses already taken.
    if (state.flow.attack) {
        const core::AttackFlow& f = *state.flow.attack;
        if (f.current || std::any_of(f.batch_done.begin(), f.batch_done.end(), [](bool done) { return done; })) {
            return std::nullopt;
        }
    }
    const std::optional<client::ReactionSide> before = read_attacks(state, target);
    if (!before) return std::nullopt;
    Simulator sim(state, state_hash(state));
    core::DiceState dice{state_hash(state), 0};
    core::SeededDice source(dice);
    if (!sim.step_paced(state.pending->side, answer, source).ok()) return std::nullopt;
    // An answer whose rule still waits for a roll or a choice (Savage Roar's battle-shock test) hasn't changed anything yet:
    // no comparison, rather than one that says it does nothing.
    const core::FlowState& flow = sim.state().flow;
    if (flow.rule_running || flow.effect || flow.rule_queue.size() > state.flow.rule_queue.size()) return std::nullopt;
    const std::optional<client::ReactionSide> after = read_attacks(sim.state(), target);
    if (!after) return std::nullopt;
    return client::ReactionForecast{target, *before, *after};
}

}  // namespace wh40k::ai
