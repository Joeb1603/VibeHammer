#include "unit_style.hpp"
#include "normal/shooting.hpp"

#include "core/rules/scoring_forecast.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <numeric>
#include <utility>
#include <variant>

#include "core/model/keywords.hpp"
#include "core/rules/attacks.hpp"
#include "core/rules/shooting.hpp"
#include "core/geometry/distance.hpp"
#include "core/state/queries.hpp"
#include "analysis/threat.hpp"
#include "core/state/objectives.hpp"
#include "normal/army_plan.hpp"
#include "normal/charge.hpp"
#include "normal/mission_values.hpp"
#include "normal/objectives.hpp"
#include "normal/target_marker.hpp"
#include "normal/value.hpp"

namespace wh40k::ai::normal {

namespace {

using Loadout = std::vector<core::ShotDeclaration>;

constexpr std::size_t kMaxLoadouts = 64;  // per model; far more than any V1 model has (D-054: a fixed budget)
constexpr int kDescentPasses = 3;
constexpr double kBetter = 1e-9;  // a change must beat the current value by more than this (ties keep it)
constexpr double kFinishReportOdds = 0.25;  // D-083 part 3: the reason says "to finish" from this chance of a wipe

const core::WeaponProfile& profile_of(const core::Model& m, const core::ShotDeclaration& d) {
    return m.weapons[d.weapon_index].profiles[d.profile_index];
}

// Every combination of one option per weapon (in first-appearance order), capped at kMaxLoadouts.
void add_products(const std::vector<std::vector<core::ShotDeclaration>>& per_weapon, std::vector<Loadout>& out) {
    if (per_weapon.empty()) return;
    std::vector<std::size_t> pick(per_weapon.size(), 0);
    for (;;) {
        if (out.size() >= kMaxLoadouts) return;
        Loadout l;
        for (std::size_t w = 0; w < per_weapon.size(); ++w) l.push_back(per_weapon[w][pick[w]]);
        out.push_back(std::move(l));
        std::size_t w = 0;
        while (w < per_weapon.size() && ++pick[w] == per_weapon[w].size()) pick[w++] = 0;
        if (w == per_weapon.size()) return;
    }
}

// A model's candidate loadouts from shot_options: one profile and target per weapon (D-016), within one weapon
// set when 24.07 applies (its [CLOSE-QUARTERS] weapons or its others; not in close-quarters shooting, and not
// for MONSTER / VEHICLE models).
std::vector<Loadout> loadouts_for(const core::Unit& unit, const core::Model& model, core::ShootingType type,
                                  const std::vector<core::ShotDeclaration>& options) {
    const bool one_set = type != core::ShootingType::CloseQuarters && !core::is_monster_or_vehicle(unit, model);
    std::vector<Loadout> out;
    for (const int set : {0, 1}) {
        std::vector<std::vector<core::ShotDeclaration>> per_weapon;
        std::vector<std::size_t> weapons;
        for (const core::ShotDeclaration& d : options) {
            if (d.model != model.id) continue;
            const bool cq = profile_of(model, d).has<core::ability::CloseQuarters>();
            if (one_set && cq != (set == 1)) continue;
            if (!one_set && set == 1) continue;  // every weapon goes in the one set
            const auto it = std::find(weapons.begin(), weapons.end(), d.weapon_index);
            if (it == weapons.end()) {
                weapons.push_back(d.weapon_index);
                per_weapon.push_back({d});
            } else {
                per_weapon[static_cast<std::size_t>(it - weapons.begin())].push_back(d);
            }
        }
        add_products(per_weapon, out);
    }
    return out;
}

// D-077 (M68): does the unit carry a [HAZARDOUS] ranged profile it can use (24.15)? Only then are its declarations
// priced for the hazard (the M67 arithmetic otherwise).
bool has_hazardous_ranged(const core::Unit& u) {
    for (const core::Model& m : u.models) {
        for (const core::Weapon& w : m.weapons) {
            for (const core::WeaponProfile& p : w.profiles) {
                if (p.kind == core::WeaponKind::Ranged && p.has<core::ability::Hazardous>()) return true;
            }
        }
    }
    return false;
}

// M211 (D-241): a [PLASMA WARHEAD]'s declaration: its attacks are made at every unit within 6" of its unit's marker.
bool is_warhead(const core::Unit& u, const core::ShotDeclaration& d) {
    const core::Model* m = core::find_model(u, d.model);
    return m != nullptr && profile_of(*m, d).has<core::ability::PlasmaWarhead>();
}

// The declaration's value in unit shares; nullopt if the engine would refuse it. D-077 (M68): with `hazardous`, less
// the expected loss to the unit's own hazard rolls (24.15: one per [HAZARDOUS] weapon selected, the engine's count;
// 06.03, 06.02 through core), in its own unit shares. M211 (D-241): a [PLASMA WARHEAD]'s attacks at every unit within
// reach of its marker, our own units' losses against it, less `held` (what keeping the missile for a later turn is worth).
std::optional<double> declaration_value(analysis::OddsCache& cache, const core::GameState& state, core::UnitId unit,
                                        core::ShootingType type, const std::vector<core::ShotDeclaration>& shots,
                                        std::vector<analysis::TargetOutcome>* outcomes = nullptr,
                                        bool hazardous = false, const ShootingAim* aim = nullptr, double held = 0.0) {
    if (shots.empty()) return 0.0;
    const bool warheads = cache.reads().warheads;
    const std::vector<core::AttackBatch> batches = analysis::shooting_batches(state, unit, type, shots, warheads);
    if (batches.empty()) return std::nullopt;
    std::vector<analysis::TargetOutcome> outs = evaluate_in_best_order(cache, state, batches);
    double own = 0.0;  // our own units' shares (D-240: "each unit within 6\"")
    if (warheads) {
        const core::Unit& u = *state.find_unit(unit);
        std::erase_if(outs, [&](const analysis::TargetOutcome& o) {
            const core::Unit* t = state.find_unit(o.target);
            if (t == nullptr || t->side != u.side) return false;
            own += unit_share(state, *t, o.outcome.model_equivalents);
            return true;
        });
        if (std::any_of(shots.begin(), shots.end(), [&u](const auto& d) { return is_warhead(u, d); })) own += held;
    }
    double v = share_value(state, outs) - own;
    if (hazardous) {
        const core::Unit& u = *state.find_unit(unit);
        const int rolls = core::hazardous_weapons_selected(state, core::make_weapon_selections(state, u, type, shots));
        if (rolls > 0) v -= unit_share(state, u, analysis::hazard_model_equivalents(u, rolls, cache.records()));
    }
    if (aim != nullptr && aim->active()) v += aim->bonus(outs, unit);  // D-083 part 3 (M81); D-293: the shooter
    if (outcomes != nullptr) *outcomes = std::move(outs);
    return v;
}

std::vector<core::ShotDeclaration> flatten(const std::vector<Loadout>& per_model) {
    std::vector<core::ShotDeclaration> out;
    for (const Loadout& l : per_model) out.insert(out.end(), l.begin(), l.end());
    return out;
}

// The best order of `volley` whose first batch is `first`: the rest permuted (or by damage per attack).
double best_value_starting_with(analysis::OddsCache& cache, std::span<const analysis::VolleyBatch> volley,
                                std::size_t first, const analysis::TargetSnapshot& target) {
    analysis::Volley rest;
    for (std::size_t i = 0; i < volley.size(); ++i) {
        if (i != first) rest.push_back(volley[i]);
    }
    const std::vector<std::size_t> rest_order = best_batch_order(cache, rest, target);
    analysis::Volley ordered{volley[first]};
    for (const std::size_t i : rest_order) ordered.push_back(rest[i]);
    return analysis::expected_outcome(cache, ordered, target).model_equivalents;
}

}  // namespace

std::vector<analysis::TargetOutcome> evaluate_in_best_order(analysis::OddsCache& cache, const core::GameState& state,
                                                           std::span<const core::AttackBatch> batches) {
    std::vector<analysis::TargetOutcome> out;
    std::vector<core::UnitId> targets;
    for (const core::AttackBatch& b : batches) {
        if (std::find(targets.begin(), targets.end(), b.target) == targets.end()) targets.push_back(b.target);
    }
    for (const core::UnitId t : targets) {
        const core::Unit* unit = state.find_unit(t);
        if (unit == nullptr || unit->models.empty()) continue;
        analysis::Volley v;
        for (const core::AttackBatch& b : batches) {
            if (b.target == t) v.push_back(analysis::volley_batch(b));
        }
        const analysis::TargetSnapshot snap = analysis::snapshot_of(*unit, cache.records());
        const std::vector<std::size_t> order = best_batch_order(cache, v, snap);
        analysis::Volley ordered;
        for (const std::size_t i : order) ordered.push_back(v[i]);
        out.push_back(analysis::TargetOutcome{t, analysis::expected_outcome(cache, ordered, snap)});
    }
    return out;
}

namespace {

// Each model's starting loadout (its best valued alone against the fresh targets), then coordinate descent on the
// whole volley: overkill and mixed profiles are judged together. `current` gets the result; nullopt if the starting
// combination broke a rule (not expected: each model's own choice).
std::optional<double> descend(analysis::OddsCache& cache, const core::GameState& state, core::UnitId unit,
                              core::ShootingType type, const std::vector<std::vector<Loadout>>& cands,
                              std::vector<Loadout>& current, bool hazardous, const ShootingAim* aim, double held = 0.0) {
    current.clear();
    for (const std::vector<Loadout>& mine : cands) {
        Loadout best;
        double best_value = -1.0;
        for (const Loadout& l : mine) {
            const std::optional<double> v = declaration_value(cache, state, unit, type, l, nullptr, hazardous, aim, held);
            if (v && *v > best_value + kBetter) {
                best_value = *v;
                best = l;
            }
        }
        current.push_back(std::move(best));
    }
    std::optional<double> value =
        declaration_value(cache, state, unit, type, flatten(current), nullptr, hazardous, aim, held);
    if (!value) return std::nullopt;
    for (int pass = 0; pass < kDescentPasses; ++pass) {
        bool improved = false;
        for (std::size_t i = 0; i < current.size(); ++i) {
            if (cands[i].size() < 2) continue;
            for (const Loadout& l : cands[i]) {
                if (l == current[i]) continue;
                std::vector<Loadout> trial = current;
                trial[i] = l;
                const std::optional<double> v =
                    declaration_value(cache, state, unit, type, flatten(trial), nullptr, hazardous, aim, held);
                if (v && *v > *value + kBetter) {
                    value = v;
                    current = std::move(trial);
                    improved = true;
                }
            }
        }
        if (!improved) break;
    }
    return value;
}

// D-083 part 3 (M81): each model's loadouts with the most shots at `target` (all of them if none has one: a model
// that can't reach it shoots as it likes). M211 (D-241): a [PLASMA WARHEAD] has no target of its own to concentrate.
std::vector<std::vector<Loadout>> concentrated_on(const core::Unit& u, const std::vector<std::vector<Loadout>>& cands,
                                                  core::UnitId target) {
    std::vector<std::vector<Loadout>> out;
    for (const std::vector<Loadout>& mine : cands) {
        const auto at = [&](const Loadout& l) {
            return std::count_if(l.begin(), l.end(), [&](const core::ShotDeclaration& d) {
                return d.target == target && !is_warhead(u, d);
            });
        };
        std::ptrdiff_t most = 0;
        for (const Loadout& l : mine) most = std::max(most, at(l));
        std::vector<Loadout> keep;
        for (const Loadout& l : mine) {
            if (at(l) == most) keep.push_back(l);
        }
        out.push_back(std::move(keep));
    }
    return out;
}

// D-083 part 3 (M81): the focus, a target the declaration likely destroys while it has a reply to lose, and a
// concentrated choice.
std::string aim_notes(const core::GameState& state, const ShootingChoice& choice, const ShootingAim& aim) {
    std::string text;
    char buf[64];
    for (const analysis::TargetOutcome& o : choice.outcomes) {
        const std::string name = client::unit_display_name(state, o.target);
        if (aim.focus(o.target)) text += ", on the focus " + name;
        if (o.outcome.p_wipe() >= kFinishReportOdds && aim.reply(o.target) > 0.0) {
            std::snprintf(buf, sizeof buf, " (%.0f%% to destroy it)", 100.0 * o.outcome.p_wipe());
            text += ", to finish " + name + buf;
        }
    }
    if (choice.concentrated) {
        text += ", concentrated on " + client::unit_display_name(state, *choice.concentrated) + " (a split is worth no more)";
    }
    for (const analysis::TargetOutcome& o : choice.outcomes) {  // M87 (D-086)
        if (const std::optional<std::size_t> a = aim.held_area(o.target); a && state.mission) {
            text += ", to contest " + state.mission->objectives[*a].name;
        }
    }
    return text;
}

}  // namespace

std::optional<ShootingChoice> plan_shooting(analysis::OddsCache& cache, const core::GameState& state, core::UnitId unit,
                                            core::ShootingType type, const ShootingAim* aim) {
    const core::Unit* u = state.find_unit(unit);
    if (u == nullptr) return std::nullopt;
    std::vector<core::ShotDeclaration> options = core::shot_options(state, *u, type);
    if (options.empty()) return std::nullopt;
    const bool hazardous = has_hazardous_ranged(*u);  // D-077
    if (aim != nullptr && !aim->active()) aim = nullptr;
    // M211 (D-241): a [PLASMA WARHEAD]'s declarations are one and the same (its attacks are made at every unit within 6"
    // of its marker, whichever enemy unit is named): the first is kept, and each loadout is tried without it too, so the
    // missile is kept while a later turn's spot is worth more.
    double held = 0.0;
    bool warhead = false;
    if (cache.reads().warheads) {
        std::erase_if(options, [&](const core::ShotDeclaration& d) { return is_warhead(*u, d) && std::exchange(warhead, true); });
        if (warhead) held = WarheadValues(cache, state, unit).held();
    }

    std::vector<std::vector<Loadout>> cands;
    for (const core::Model& m : u->models) {
        cands.push_back(loadouts_for(*u, m, type, options));
        if (!warhead) continue;
        std::vector<Loadout> kept;  // the loadouts that keep the missile
        for (Loadout l : cands.back()) {
            if (std::erase_if(l, [u](const core::ShotDeclaration& d) { return is_warhead(*u, d); }) > 0 &&
                std::find(kept.begin(), kept.end(), l) == kept.end()) {
                kept.push_back(std::move(l));
            }
        }
        cands.back().insert(cands.back().end(), kept.begin(), kept.end());
    }
    std::vector<Loadout> current;
    std::optional<double> value = descend(cache, state, unit, type, cands, current, hazardous, aim, held);
    if (!value) return std::nullopt;
    std::optional<core::UnitId> concentrated;
    if (aim != nullptr) {
        // D-083 part 3 (M81): a split only when it beats the best concentrated declaration by kSplitMargin.
        std::vector<core::UnitId> targets;
        for (const Loadout& l : current) {
            for (const core::ShotDeclaration& d : l) {
                if (warhead && is_warhead(*u, d)) continue;
                if (std::find(targets.begin(), targets.end(), d.target) == targets.end()) targets.push_back(d.target);
            }
        }
        std::sort(targets.begin(), targets.end(), [](core::UnitId a, core::UnitId b) { return a.v < b.v; });
        if (targets.size() > 1) {
            std::optional<double> best_conc;
            std::vector<Loadout> best_loadouts;
            core::UnitId best_target{};
            for (const core::UnitId t : targets) {
                std::vector<Loadout> conc;
                const std::optional<double> v =
                    descend(cache, state, unit, type, concentrated_on(*u, cands, t), conc, hazardous, aim, held);
                if (v && (!best_conc || *v > *best_conc + kBetter)) {
                    best_conc = v;
                    best_loadouts = std::move(conc);
                    best_target = t;
                }
            }
            if (best_conc && !(*value > *best_conc + kSplitMargin)) {
                if (best_loadouts != current) concentrated = best_target;
                value = best_conc;
                current = std::move(best_loadouts);
            }
        }
    }
    ShootingChoice out;
    out.unit = unit;
    out.type = type;
    out.shots = flatten(current);
    out.concentrated = concentrated;
    if (out.shots.empty()) return std::nullopt;
    out.value = declaration_value(cache, state, unit, type, out.shots, &out.outcomes, hazardous, aim, held).value_or(0.0);
    return out;
}

std::optional<ShootingChoice> plan_snap_shooting(analysis::OddsCache& cache, const core::GameState& state,
                                                 core::UnitId unit) {
    const core::Unit* u = state.find_unit(unit);
    if (u == nullptr) return std::nullopt;
    constexpr core::ShootingType kSnap = core::ShootingType::Snap;
    const std::vector<core::ShotDeclaration> options = core::shot_options(state, *u, kSnap);
    if (options.empty()) return std::nullopt;
    const bool hazardous = has_hazardous_ranged(*u);  // D-077
    std::vector<core::UnitId> targets;
    for (const core::ShotDeclaration& o : options) {
        if (std::find(targets.begin(), targets.end(), o.target) == targets.end()) targets.push_back(o.target);
    }
    std::sort(targets.begin(), targets.end(), [](core::UnitId a, core::UnitId b) { return a.v < b.v; });
    std::optional<ShootingChoice> best;
    for (const core::UnitId t : targets) {
        // Each model's loadouts with every shot at `t` (15.09: one target).
        std::vector<std::vector<Loadout>> cands;
        for (const core::Model& m : u->models) {
            std::vector<Loadout> mine;
            for (const Loadout& l : loadouts_for(*u, m, kSnap, options)) {
                if (!l.empty() && std::all_of(l.begin(), l.end(), [t](const core::ShotDeclaration& d) { return d.target == t; })) {
                    mine.push_back(l);
                }
            }
            cands.push_back(std::move(mine));
        }
        std::vector<Loadout> current;
        const std::optional<double> value = descend(cache, state, unit, kSnap, cands, current, hazardous, nullptr);
        if (!value) continue;
        ShootingChoice c;
        c.unit = unit;
        c.type = kSnap;
        c.shots = flatten(current);
        if (c.shots.empty()) continue;
        c.value = declaration_value(cache, state, unit, kSnap, c.shots, &c.outcomes, hazardous, nullptr).value_or(0.0);
        if (!best || c.value > best->value + kBetter) best = std::move(c);
    }
    return best;
}

std::optional<ShootingChoice> choose_shooting(analysis::OddsCache& cache, const core::GameState& state,
                                              const std::vector<core::GameAction>& legal, double objective_fire,
                                              const ShootTerrain* terrain, std::vector<core::UnitId>* held,
                                              double deadly_demise, double kill_cards) {
    // D-083 part 3 (M81): focus fire, for the side shooting.
    std::optional<ShootingAim> aim;
    for (const core::GameAction& a : legal) {
        const auto* shoot = std::get_if<core::action::Shoot>(&a);
        const core::Unit* u = shoot != nullptr ? state.find_unit(shoot->unit) : nullptr;
        if (u == nullptr) continue;
        aim.emplace(cache, state, u->side, objective_fire, terrain, deadly_demise, kill_cards);
        break;
    }
    if (aim && !aim->active()) aim.reset();
    const ShootingAim* use = aim ? &*aim : nullptr;
    const auto at_focus = [&](const ShootingChoice& c) {
        return use != nullptr && std::any_of(c.shots.begin(), c.shots.end(),
                                             [&](const core::ShotDeclaration& d) { return use->focus(d.target); });
    };
    // M91 (D-092, hold_fire): a unit hidden now (13.09: every model) is scored staying where it is, with the engine's
    // best shooting now and holding fire (refine_move_score, as the Movement phase scores its ends); it is left out
    // when holding fire scores better. Judged once per unit and decision.
    const bool hold_fire = terrain != nullptr && terrain->sight && hold_fire_on(state, terrain->weights);
    std::optional<ArmyPlan> hold_plan;
    std::vector<std::pair<core::UnitId, bool>> judged;
    const auto holds = [&](core::UnitId id) {
        for (const auto& [unit, h] : judged) {
            if (unit == id) return h;
        }
        bool h = false;
        const core::Unit* u = state.find_unit(id);
        if (u != nullptr && !u->models.empty() && !u->turn_flags.fell_back && core::takes_cover_and_hides(*u)) {
            h = std::all_of(u->models.begin(), u->models.end(),
                            [&](const core::Model& m) { return terrain->sight->hidden_now(*u, m); });
            if (h) {
                if (!hold_plan) {
                    const PlanTerrain with{terrain->sight.get(), terrain->weights.plan_terrain};
                    hold_plan = army_plan(cache, state, u->side,
                                          plan_terrain_on(state, terrain->weights) ? &with : nullptr,
                                          terrain->weights.mission_forecast > 0.0, card_reading(terrain->weights));
                }
                MoveScoreContext ctx(cache, state, id, terrain->weights, &*hold_plan, terrain->sight);
                PlannedEnd stay;
                stay.type = u->turn_flags.advanced ? core::MoveType::Advance : core::MoveType::Normal;
                for (const core::Model& m : u->models) stay.positions.push_back(m.position);
                stay.longest_path_mm = u->turn_flags.moved_over_3in ? core::inches_to_mm(4.0f) : 0.0f;
                h = refine_move_score(ctx, stay, state, 0, false).holds_fire;
            }
        }
        judged.emplace_back(id, h);
        if (h && held != nullptr) held->push_back(id);
        return h;
    };
    std::optional<ShootingChoice> best;
    bool best_at_focus = false;
    for (const core::GameAction& a : legal) {
        const auto* shoot = std::get_if<core::action::Shoot>(&a);
        if (shoot == nullptr) continue;
        if (hold_fire && holds(shoot->unit)) continue;
        std::optional<ShootingChoice> c = plan_shooting(cache, state, shoot->unit, shoot->type, use);
        if (!c || !(c->value > kBetter)) continue;
        // D-083 part 3: a unit shooting at a focus target first (then the most valuable, as before).
        const bool focus = at_focus(*c);
        if (!best || (focus && !best_at_focus) || (focus == best_at_focus && c->value > best->value + kBetter)) {
            best = std::move(c);
            best_at_focus = focus;
        }
    }
    if (best && use != nullptr) best->notes = aim_notes(state, *best, *use);
    return best;
}

// ---- D-083 part 3 (M81): focus fire ----

ShootingAim::ShootingAim(analysis::OddsCache& cache, const core::GameState& state, core::Side side,
                         double objective_fire, const ShootTerrain* terrain, double deadly_demise, double kill_cards)
    : cache_(&cache), state_(&state), deadly_demise_(deadly_demise), side_(side) {
    std::array<int, 2> units{};
    for (const core::Unit& u : state.units) {
        if (!u.models.empty()) ++units[core::side_index(u.side)];
    }
    // D-293 (kill_cards): what destroying each enemy unit scores on the cards after this turn.
    if (kill_cards > 0.0 && cards_on(state, 1.0)) kill_rate_ = vp_share(state) * kill_cards;
    if (units[0] < 2 && units[1] < 2) {  // one unit a side: as before, but for the cards' kills
        active_ = kill_rate_ > 0.0;
        deadly_demise_ = 0.0;
        return;
    }
    active_ = true;
    // The enemy's turns left after this one (its turn in each battle round to come, and in this one if it goes second),
    // at most kFinishTurns.
    const int turns = std::max(0, state.battle_rounds - state.flow.battle_round + (state.flow.turn_in_round == 0 ? 1 : 0));
    finish_turns_ = static_cast<double>(std::min(kFinishTurns, turns));
    // M91 (D-092): the plan with terrain (plan_terrain), and the reply's (aim_terrain).
    analysis::TerrainSight* sight = terrain != nullptr ? terrain->sight.get() : nullptr;
    const bool plan_terrain = sight != nullptr && plan_terrain_on(state, terrain->weights);
    const PlanTerrain plan_with{sight, plan_terrain ? terrain->weights.plan_terrain : 0.0};
    if (sight != nullptr && aim_terrain_on(state, terrain->weights)) {
        sight_ = sight;
        aim_weight_ = std::clamp(terrain->weights.aim_terrain, 0.0, 1.0);
    }
    const ArmyPlan plan = army_plan(cache, state, side, plan_terrain ? &plan_with : nullptr,
                                    terrain == nullptr || terrain->weights.mission_forecast > 0.0,
                                    terrain == nullptr ? CardReading{} : card_reading(terrain->weights));
    for (const PlanGroup& g : plan.groups) {
        if (std::find(focus_.begin(), focus_.end(), g.target) == focus_.end()) focus_.push_back(g.target);
    }
    // M87 (D-086): the areas the enemy would score after our turn, as things stand. M134 (D-136): in a mission-pack
    // game read from its cards, what each is worth to the enemy's cards.
    const bool cards = cards_on(state, plan.read_cards ? 1.0 : 0.0);
    if (objective_fire > 0.0 && state.mission &&
        (cards ? turns_left(state) >= 1 : next_scorings(state, side, turns_left(state)).theirs)) {
        const double rate = vp_share(state) * objective_fire;
        const std::size_t theirs = 1 - core::side_index(side);
        const std::vector<int> vp = area_vps(state, core::opponent(side), cards, plan.reading);
        for (std::size_t i = 0; i < state.mission->objectives.size(); ++i) {
            const core::ObjectiveArea& area = state.mission->objectives[i];
            const std::array<int, 2> levels = core::level_of_control(state, area);
            const int lead = levels[theirs] - levels[1 - theirs];
            if (lead > 0 && vp[i] > 0) leads_.push_back(Lead{i, lead, rate * vp[i]});
        }
    }
}

std::optional<std::size_t> ShootingAim::held_area(core::UnitId target) const {
    const core::Unit* t = state_ != nullptr ? state_->find_unit(target) : nullptr;
    if (t == nullptr || !state_->mission) return std::nullopt;
    for (const Lead& l : leads_) {
        if (oc_within(*t, state_->mission->objectives[l.area]) > 0) return l.area;
    }
    return std::nullopt;
}

double ShootingAim::objective_bonus(std::span<const analysis::TargetOutcome> outcomes) const {
    if (leads_.empty() || state_ == nullptr || !state_->mission) return 0.0;
    double b = 0.0;
    for (const Lead& l : leads_) {
        // The OC the declaration takes off the enemy's level there: each target's OC in range times the share of its
        // models expected destroyed; credit in proportion to the lead it closes (all of it: the scoring denied).
        double lost = 0.0;
        for (const analysis::TargetOutcome& o : outcomes) {
            const core::Unit* t = state_->find_unit(o.target);
            if (t == nullptr || t->models.empty()) continue;
            const int in_range = oc_within(*t, state_->mission->objectives[l.area]);
            if (in_range == 0) continue;
            lost += static_cast<double>(in_range) *
                    std::min(1.0, o.outcome.models_destroyed / static_cast<double>(t->models.size()));
        }
        b += l.value * std::min(1.0, lost / static_cast<double>(l.lead));
    }
    return b;
}

bool ShootingAim::focus(core::UnitId target) const {
    return active_ && std::find(focus_.begin(), focus_.end(), target) != focus_.end();
}

double ShootingAim::reply(core::UnitId target) const {
    if (!active_ || !(finish_turns_ > 0.0)) return 0.0;
    for (const auto& [id, r] : replies_) {
        if (id == target) return r;
    }
    double best = 0.0;
    const core::Unit* e = state_->find_unit(target);
    if (e != nullptr && !e->models.empty() && e->side != side_) {
        const analysis::ThreatRanges reach = analysis::threat_ranges(*e, cache_ != nullptr ? cache_->records() : nullptr);  // M154 (D-156)
        const bool engaged = core::is_engaged(*state_, *e);
        const std::vector<core::UnitId> engaged_with = core::engaged_enemy_units(*state_, *e);
        for (const core::Unit& u : state_->units) {
            if (u.side != side_ || u.models.empty()) continue;
            const float gap = core::unit_distance(*e, u).value_or(0.0f);
            const bool with_u = std::find(engaged_with.begin(), engaged_with.end(), u.id) != engaged_with.end();
            double v = 0.0;
            // Its shooting after a Normal move towards u (judged by who is engaged now, next_turn_shot), and, unengaged,
            // its charge after the move; engaged with u, it fights u.
            if (std::optional<analysis::ShotContext> ctx =
                    next_turn_shot(*state_, *e, u, std::max(0.0f, gap - reach.move_mm))) {
                const double plain = ranged_share(*cache_, *state_, *e, u, *ctx);
                if (sight_ == nullptr) {
                    v += plain;
                } else {
                    // M91 (D-092): our unit's area cover where it stands, and whether the target's models see it now
                    // (it shoots this turn, so it isn't hidden in the enemy's turn: 13.09).
                    const analysis::UnitView view = analysis::unit_view(*sight_, *e, u, false);
                    double terrain = 0.0;
                    if (view.visible) {
                        ctx->target_cover = view.cover;
                        terrain = view.cover ? ranged_share(*cache_, *state_, *e, u, *ctx) : plain;
                    }
                    v += (1.0 - aim_weight_) * plain + aim_weight_ * terrain;
                }
            }
            if (with_u) {
                v += melee_share(*cache_, *state_, *e, u);
            } else if (!engaged) {
                v += reach.p_charge_after_move(gap) * melee_share(*cache_, *state_, *e, u);
            }
            best = std::max(best, v);
        }
    }
    replies_.emplace_back(target, best);
    return best;
}

const std::vector<std::pair<core::UnitId, double>>& ShootingAim::kills_for(std::optional<core::UnitId> shooter) const {
    for (const auto& [by, values] : kills_) {
        if (by == shooter) return values;
    }
    std::vector<std::pair<core::UnitId, double>> values;
    if (kill_rate_ > 0.0) {
        for (const core::KillValue& k : core::kill_values(*state_, side_, forecast_points(*state_).now, shooter)) {
            if (k.vp != 0) values.emplace_back(k.unit, kill_rate_ * static_cast<double>(k.vp));
        }
    }
    kills_.emplace_back(shooter, std::move(values));
    return kills_.back().second;
}

double ShootingAim::bonus(std::span<const analysis::TargetOutcome> outcomes,
                          std::optional<core::UnitId> shooter) const {
    if (!active_) return 0.0;
    const std::vector<std::pair<core::UnitId, double>>* kills = kill_rate_ > 0.0 ? &kills_for(shooter) : nullptr;
    double b = 0.0;
    for (const analysis::TargetOutcome& o : outcomes) {
        const core::Unit* t = state_->find_unit(o.target);
        if (t == nullptr || t->models.empty()) continue;
        const double models = static_cast<double>(t->models.size());
        b += finish_turns_ * reply(o.target) * o.outcome.models_destroyed / models;
        if (focus(o.target)) b += kFocusWeight * unit_share(*state_, *t, o.outcome.model_equivalents);
        if (deadly_demise_ > 0.0) b += deadly_demise_value(*cache_, *state_, *t, o.outcome.models_destroyed, side_);
        if (kills != nullptr) {
            for (const auto& [unit, value] : *kills) {
                if (unit == o.target) b += value * o.outcome.p_wipe();  // D-293
            }
        }
    }
    return b + objective_bonus(outcomes);
}

double order_value(analysis::OddsCache& cache, std::span<const analysis::VolleyBatch> volley,
                   std::span<const std::size_t> order, const analysis::TargetSnapshot& target) {
    analysis::Volley v;
    for (const std::size_t i : order) v.push_back(volley[i]);
    return analysis::expected_outcome(cache, v, target).model_equivalents;
}

std::vector<std::size_t> best_batch_order(analysis::OddsCache& cache, std::span<const analysis::VolleyBatch> volley,
                                          const analysis::TargetSnapshot& target) {
    std::vector<std::size_t> order(volley.size());
    std::iota(order.begin(), order.end(), std::size_t{0});
    if (volley.size() < 2) return order;
    if (volley.size() > kPermutedBatches) {
        const auto damage = [&](std::size_t i) -> double {
            const core::DiceExpr& d = volley[i].profile.damage;
            // D-069: a random D by its mean (a fixed one sorts as before).
            return d.is_fixed() ? static_cast<double>(d.fixed_value()) : analysis::pmf_mean(cache.value_pmf(d));
        };
        std::stable_sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) { return damage(a) > damage(b); });
        return order;
    }
    std::vector<std::size_t> best = order;
    double best_value = order_value(cache, volley, order, target);
    while (std::next_permutation(order.begin(), order.end())) {
        const double v = order_value(cache, volley, order, target);
        if (v > best_value + kBetter) {
            best_value = v;
            best = order;
        }
    }
    return best;
}

std::size_t choose_attack_batch(analysis::OddsCache& cache, const core::GameState& state,
                                const std::vector<core::GameAction>& legal) {
    std::optional<std::size_t> best;
    double best_value = 0.0;
    const core::AttackFlow* f = state.flow.attack ? &*state.flow.attack : nullptr;
    for (const core::GameAction& a : legal) {
        const auto* pick = std::get_if<core::action::SelectAttackBatch>(&a);
        if (pick == nullptr) continue;
        double value = 0.0;
        if (f != nullptr && pick->batch < f->batches.size()) {
            const core::UnitId t = f->batches[pick->batch].target;
            const core::Unit* target = state.find_unit(t);
            if (target != nullptr && !target->models.empty()) {
                analysis::Volley v{analysis::volley_batch(f->batches[pick->batch])};
                for (std::size_t j = 0; j < f->batches.size(); ++j) {
                    if (j == pick->batch || f->batch_done[j] || f->batches[j].target != t) continue;
                    v.push_back(analysis::volley_batch(f->batches[j]));
                }
                value = unit_share(state, *target,
                                   best_value_starting_with(cache, v, 0, analysis::snapshot_of(*target, cache.records())));
                // M211 (D-241): our own units a [PLASMA WARHEAD] reaches last, the least harm first.
                const core::Unit* attacker = state.find_unit(f->attacker);
                if (cache.reads().warheads && attacker != nullptr && attacker->side == target->side) value = -value;
            }
        }
        if (!best || value > best_value + kBetter) {
            best = pick->batch;
            best_value = value;
        }
    }
    return best.value_or(0);
}

core::action::RetargetAttacks choose_retarget(analysis::OddsCache& cache, const core::GameState& state,
                                             const std::vector<core::GameAction>& legal, double* value) {
    core::action::RetargetAttacks best;
    double best_value = 0.0;
    const core::AttackFlow* f = state.flow.attack ? &*state.flow.attack : nullptr;
    const core::Unit* attacker = f != nullptr ? state.find_unit(f->attacker) : nullptr;
    for (const core::GameAction& a : legal) {
        const auto* r = std::get_if<core::action::RetargetAttacks>(&a);
        if (r == nullptr || r->retargets.empty() || attacker == nullptr) continue;
        // The selections the engine would record now (04.02), gathered as it would (04.03, D-006).
        std::vector<core::WeaponSelection> fresh;
        for (const core::AttackRetarget& t : r->retargets) {
            const core::WeaponSelection& old = f->selections[t.selection];
            if (f->context.type == core::AttackType::Fighting) {
                fresh.push_back(core::select_weapon_target(state, old.attacker, old.weapon_index, old.profile_index,
                                                           t.target, old.declared_attacks));
            } else {
                const core::ShotDeclaration shot{old.attacker, old.weapon_index, old.profile_index, t.target};
                fresh.push_back(core::make_weapon_selections(state, *attacker, f->shooting_type,
                                                             std::span<const core::ShotDeclaration>(&shot, 1))
                                    .front());
            }
        }
        double v = 0.0;
        const std::vector<core::AttackBatch> batches = core::gather_attack_batches(state, fresh, f->context);
        std::vector<core::UnitId> targets;
        for (const core::AttackBatch& b : batches) {
            if (std::find(targets.begin(), targets.end(), b.target) == targets.end()) targets.push_back(b.target);
        }
        for (const core::UnitId id : targets) {
            const core::Unit* target = state.find_unit(id);
            if (target == nullptr || target->models.empty()) continue;
            analysis::Volley volley;
            for (const core::AttackBatch& b : batches) {
                if (b.target == id) volley.push_back(analysis::volley_batch(b));
            }
            for (std::size_t j = 0; j < f->batches.size(); ++j) {
                if (!f->batch_done[j] && f->batches[j].target == id) volley.push_back(analysis::volley_batch(f->batches[j]));
            }
            v += unit_share(state, *target, best_value_starting_with(cache, volley, 0, analysis::snapshot_of(*target, cache.records())));
        }
        if (v > best_value + kBetter) {
            best = *r;
            best_value = v;
        }
    }
    if (value != nullptr) *value = best_value;
    return best;
}

std::string describe_shooting(const core::GameState& state, const ShootingChoice& choice) {
    const core::Unit* u = state.find_unit(choice.unit);
    std::vector<std::pair<std::string, int>> counts;  // "profile at target" -> models, first-appearance order
    for (const core::ShotDeclaration& d : choice.shots) {
        const core::Model* m = u != nullptr ? core::find_model(*u, d.model) : nullptr;
        const core::Unit* t = state.find_unit(d.target);
        if (u != nullptr && is_warhead(*u, d)) {  // M211 (D-241): at every unit within reach of its marker
            counts.emplace_back(profile_of(*m, d).name + " at its marker", 1);
            continue;
        }
        const std::string key = (m != nullptr ? profile_of(*m, d).name : std::string("?")) + " at " +
                                (t != nullptr ? client::unit_display_name(state, t->id) : std::string("?"));
        auto it = std::find_if(counts.begin(), counts.end(), [&](const auto& c) { return c.first == key; });
        if (it == counts.end()) {
            counts.emplace_back(key, 1);
        } else {
            ++it->second;
        }
    }
    std::string text = (u != nullptr ? client::unit_display_name(state, u->id) : std::string("?")) + ": ";
    for (std::size_t i = 0; i < counts.size(); ++i) {
        if (i > 0) text += ", ";
        text += std::to_string(counts[i].second) + "x " + counts[i].first;
    }
    double models = 0.0;
    for (const analysis::TargetOutcome& o : choice.outcomes) models += o.outcome.model_equivalents;
    char buf[64];
    std::snprintf(buf, sizeof buf, " (expected %.2f models)", models);
    text += buf;
    return text + choice.notes;
}

}  // namespace wh40k::ai::normal
