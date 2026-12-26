#include "normal/doctrines.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <map>
#include <string>
#include <utility>
#include <variant>

#include "analysis/charge_odds.hpp"
#include "analysis/odds.hpp"
#include "analysis/threat.hpp"
#include "core/engine/engine.hpp"
#include "core/geometry/engagement.hpp"
#include "core/geometry/distance.hpp"
#include "core/geometry/units.hpp"
#include "core/model/keywords.hpp"
#include "core/rules/record_effects.hpp"
#include "core/state/objectives.hpp"
#include "core/state/queries.hpp"
#include "core/state/rule_uses.hpp"
#include "core/state/transports.hpp"
#include "core/state/triggered_rules.hpp"
#include "normal/mission_values.hpp"
#include "normal/value.hpp"

namespace wh40k::ai::normal {

namespace {

using core::GameAction;
using core::GameState;
using core::Side;
using core::Unit;
using core::UnitId;

PolicyResult single(GameAction a, std::string reason) { return PolicyResult{std::move(a), std::move(reason), {}}; }

const core::RecordEffect* effect_at(const GameState& state, std::uint32_t record, std::uint32_t effect) {
    if (!state.army_rules || record >= state.army_rules->records.size()) return nullptr;
    const core::RuleRecord& r = state.army_rules->records[record];
    return effect < r.effects.size() ? &r.effects[effect] : nullptr;
}

// The effect's doctrine step (D-180: one an effect) and the last select step before it.
struct StepAt {
    std::size_t index = 0;
    const core::RecordDoctrineStep* doctrine = nullptr;
    const core::RecordSelect* select = nullptr;
};
std::optional<StepAt> doctrine_step(const core::RecordEffect& e) {
    StepAt out;
    for (std::size_t i = 0; i < e.steps.size(); ++i) {
        if (const auto* s = std::get_if<core::RecordSelect>(&e.steps[i])) out.select = s;
        if (const auto* d = std::get_if<core::RecordDoctrineStep>(&e.steps[i])) {
            out.index = i;
            out.doctrine = d;
            return out;
        }
    }
    return std::nullopt;
}

// The window's use of a rule whose effect has a doctrine step: that effect and step; nullopt for any other answer.
struct DoctrineUse {
    const core::action::UseRule* use = nullptr;
    const core::RecordEffect* effect = nullptr;
    StepAt at;
};
std::optional<DoctrineUse> doctrine_use(const GameState& state, const GameAction& a) {
    const auto* u = std::get_if<core::action::UseRule>(&a);
    if (u == nullptr) return std::nullopt;
    const core::RecordEffect* e = effect_at(state, u->record, u->effect);
    if (e == nullptr) return std::nullopt;
    const std::optional<StepAt> at = doctrine_step(*e);
    if (!at) return std::nullopt;
    // Only a use whose steps are its selection and the doctrine: a psychic ability (its psychic roll, battle-shocked on
    // a 1, and the levels it spends: Mephiston's Chief Librarian) or any other step has a cost the doctrines' worth
    // doesn't see, so its use stays the chooser's, which plays it out.
    if (e->psychic_level != 0) return std::nullopt;
    for (const core::RecordStep& s : e->steps) {
        if (!std::holds_alternative<core::RecordSelect>(s) && !std::holds_alternative<core::RecordDoctrineStep>(s)) {
            return std::nullopt;
        }
    }
    return DoctrineUse{u, e, *at};
}

// The running rule's effect, when its current step is `T`.
template <typename T>
const T* running_step(const GameState& state) {
    if (!state.flow.rule_running) return nullptr;
    const core::RuleResolution& res = *state.flow.rule_running;
    const core::RecordEffect* e = effect_at(state, res.rule.record, res.rule.effect);
    if (e == nullptr || res.step >= e->steps.size()) return nullptr;
    return std::get_if<T>(&e->steps[res.step]);
}

// A SelectRuleTargets whose selection a later doctrine step makes doctrines active for ("units": "selected"): that step.
const core::RecordDoctrineStep* selection_doctrine(const GameState& state) {
    if (!state.pending || !std::holds_alternative<core::decision::SelectRuleTargets>(state.pending->kind)) return nullptr;
    if (running_step<core::RecordSelect>(state) == nullptr) return nullptr;
    const core::RuleResolution& res = *state.flow.rule_running;
    const core::RecordEffect* e = effect_at(state, res.rule.record, res.rule.effect);
    const std::optional<StepAt> at = e != nullptr ? doctrine_step(*e) : std::nullopt;
    if (!at || at->index <= res.step || at->doctrine->units != core::RecordUnits::Selected) return nullptr;
    return at->doctrine;
}

// A doctrine step's options: its doctrines, else every doctrine its side defines (as the engine lists them).
std::vector<std::string> step_options(const GameState& state, Side side, const core::RecordDoctrineStep& d) {
    if (!d.doctrines.empty()) return d.doctrines;
    std::vector<std::string> out;
    for (const core::DoctrineRef& x : core::side_doctrines(*state.army_rules, side)) out.push_back(x.name);
    return out;
}

// The options a selection can still take (CD2: each doctrine once per battle, and its extra selections).
std::vector<std::string> available(const GameState& state, Side side, const core::RecordDoctrineStep& d) {
    std::vector<std::string> out = step_options(state, side, d);
    if (d.select) std::erase_if(out, [&](const std::string& n) { return !core::doctrine_selectable(state, side, n); });
    return out;
}

// The doctrines one answer makes active together: every option at once ("all"), the used rule's ("copy"), or each
// option left on its own.
std::vector<std::vector<std::string>> doctrine_sets(const GameState& state, Side side, const core::RecordDoctrineStep& d,
                                                    const std::vector<std::string>& copied) {
    if (d.copy) return copied.empty() ? std::vector<std::vector<std::string>>{} : std::vector<std::vector<std::string>>{copied};
    if (d.all) return {step_options(state, side, d)};
    std::vector<std::vector<std::string>> out;
    for (const std::string& n : available(state, side, d)) out.push_back({n});
    return out;
}

// The side's units on the battlefield of a doctrine step's filter (D-180: those in Strategic Reserves or embarked are
// made active too, but have no prospects this turn).
std::vector<UnitId> filter_units(const GameState& state, Side side, const core::RecordUnitFilter& f,
                                 std::optional<UnitId> owner) {
    std::vector<UnitId> out;
    for (const Unit& u : state.units) {
        if (u.side == side && !core::is_destroyed(u) && core::record_unit_matches(state, f, side, u, owner)) out.push_back(u.id);
    }
    return out;
}

// The units a select step would offer, estimated before the rule is used (its filter, and its "within_in" measured
// from the rule's unit or its TRANSPORT; own decision, D-202: "visible" and the step's other measures are left to the
// engine's list).
std::vector<UnitId> select_estimate(const GameState& state, Side side, const core::RecordSelect& sel,
                                    std::optional<UnitId> owner) {
    std::vector<UnitId> out = filter_units(state, side, sel.units, owner);
    // Measured as the engine measures it (measured_unit): the TRANSPORT the rule's unit is embarked within for "from":
    // "transport" (Damocles Command Vehicle), else the rule's unit; none on the battlefield, no unit is within range.
    const Unit* from = nullptr;
    if (sel.from == core::RecordFrom::Transport) {
        const core::EmbarkedUnit* in = owner ? core::find_embarked(state, *owner) : nullptr;
        from = in != nullptr ? state.find_unit(in->transport) : nullptr;
    } else {
        from = owner ? state.find_unit(*owner) : nullptr;
    }
    if (from != nullptr && core::is_destroyed(*from)) from = nullptr;
    if (sel.units.within_in > 0 && from == nullptr) return {};
    if (sel.units.within_in > 0) {
        const float range = core::inches_to_mm(static_cast<float>(sel.units.within_in));
        std::erase_if(out, [&](UnitId id) {
            const Unit* u = state.find_unit(id);
            const std::optional<float> gap = u != nullptr ? core::unit_distance(*from, *u) : std::nullopt;
            return !gap || !core::within(*gap, range);
        });
    }
    return out;
}

std::string names_text(const std::vector<std::string>& names) {
    std::string s;
    for (std::size_t i = 0; i < names.size(); ++i) s += (i == 0 ? "the " : i + 1 == names.size() ? " and " : ", ") + names[i];
    return s + (names.size() == 1 ? " doctrine" : " doctrines");
}

std::string share_text(double v) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%+.2f", v);
    return buf;
}

// ---- the doctrines' worth ----

class Valuer {
public:
    Valuer(const GameState& state, Side side, const MoveWeights& weights) : state_(state), side_(side), weights_(weights) {
        base_cache_.set_records(&state_);
    }

    // What making `names` active for `units` (on the battlefield; in addition to their doctrines or replacing them, as
    // the step does) gains this turn, in unit shares: their prospects with it less without (see the header).
    double gain(const std::vector<UnitId>& units, const std::vector<std::string>& names, bool in_addition,
                core::RuleLifetime until) {
        GameState st = state_;  // a scratch copy: the doctrine's entries made as make_doctrines_active makes them
        const core::ArmyRulesState& ar = *st.army_rules;
        std::vector<UnitId> made;
        for (const UnitId id : units) {
            const Unit* u = st.find_unit(id);
            if (u == nullptr || core::is_destroyed(*u)) continue;
            std::vector<core::DoctrineRef> defs;
            for (const std::string& n : names) {
                const std::optional<core::DoctrineRef> x = core::find_doctrine(ar, side_, n);
                if (x && !core::doctrine_never(st, *u, n)) defs.push_back(*x);
            }
            if (defs.empty()) continue;
            std::erase_if(st.rule_effects, [&](const core::ActiveRuleEffect& x) {
                if (x.unit != std::optional<UnitId>(id) || x.side != side_) return false;
                const core::RecordEffect* e = effect_at(st, x.record, x.effect);
                if (e == nullptr || e->doctrine.empty()) return false;
                if (!in_addition) return !x.in_addition;
                return x.in_addition && std::any_of(defs.begin(), defs.end(), [&x](const core::DoctrineRef& d) {
                           return d.record == x.record && d.effect == x.effect;
                       });
            });
            for (const core::DoctrineRef& d : defs) {
                core::ActiveRuleEffect entry;
                entry.record = d.record;
                entry.effect = d.effect;
                entry.side = side_;
                entry.unit = id;
                entry.until = until;
                entry.in_addition = in_addition;
                st.rule_effects.push_back(std::move(entry));
            }
            made.push_back(id);
        }
        if (made.empty()) return 0.0;
        analysis::OddsCache cache;
        cache.set_records(&st);
        double total = 0.0;
        for (const UnitId id : made) {
            const std::optional<Situation>& sit = situation(id);
            if (!sit) continue;
            total += prospect(cache, st, id, *sit) - base(id);
        }
        return total;
    }

private:
    // Where a unit stands as its turn starts: the enemy unit it deals with (the first it is engaged with, else the
    // closest), the gap to it, and how likely it is to Advance to reach an objective.
    struct Situation {
        UnitId enemy;
        float gap_mm = 0.0f;
        bool engaged = false;
        double p_objective_advance = 0.0;
    };

    const std::optional<Situation>& situation(UnitId id) {
        const auto it = situations_.find(id.v);
        if (it != situations_.end()) return it->second;
        return situations_.emplace(id.v, situation_of(id)).first->second;
    }

    std::optional<Situation> situation_of(UnitId id) {
        const Unit* u = state_.find_unit(id);
        if (u == nullptr || u->models.empty() || core::is_destroyed(*u)) return std::nullopt;
        const std::vector<UnitId> engaged = core::engaged_enemy_units(state_, *u);
        if (!engaged.empty()) return Situation{engaged.front(), 0.0f, true, 0.0};
        const Unit* e = closest_enemy(state_, *u);
        if (e == nullptr) return std::nullopt;
        const std::optional<float> gap = core::unit_distance(*u, *e);
        if (!gap) return std::nullopt;
        return Situation{e->id, *gap, false, objective_advance(*u)};
    }

    // P(the unit Advances this turn to get within range of an objective worth VP to its side that it doesn't control):
    // the closest such objective is beyond a Normal move and within an Advance (the advance roll that covers it).
    double objective_advance(const Unit& u) {
        if (!state_.mission || state_.mission->objectives.empty() || core::unit_within_range_of_objective(state_, u)) {
            return 0.0;
        }
        if (!worth_) worth_ = area_vps(state_, side_, cards_on(state_, weights_), card_reading(weights_));
        float best = std::numeric_limits<float>::infinity();
        for (std::size_t i = 0; i < state_.mission->objectives.size(); ++i) {
            const core::ObjectiveArea& area = state_.mission->objectives[i];
            if (i >= worth_->size() || (*worth_)[i] <= 0 || area.controller == std::optional<Side>(side_)) continue;
            for (const core::Model& m : u.models) best = std::min(best, core::objective_gap_mm(core::pose_of(m), area));
        }
        const float need = best - analysis::threat_ranges(u, &state_).move_mm;
        if (!core::more_than(need, 0.0f)) return 0.0;
        double p = 0.0;
        for (std::size_t f = 1; f <= 6; ++f) {
            if (core::within(need, core::inches_to_mm(static_cast<float>(f)))) p += analysis::d6_pmf()[f];
        }
        return p;
    }

    double base(UnitId id) {
        const auto it = base_.find(id.v);
        if (it != base_.end()) return it->second;
        const std::optional<Situation>& sit = situation(id);
        const double v = sit ? prospect(base_cache_, state_, id, *sit) : 0.0;
        base_.emplace(id.v, v);
        return v;
    }

    // The unit's shooting of `type` at `enemy` across `gap_mm` after a move (no [HEAVY]), as a share of the enemy.
    static double shot(analysis::OddsCache& cache, const GameState& st, const Unit& u, const Unit& enemy,
                       core::ShootingType type, float gap_mm) {
        analysis::ShotContext ctx;
        ctx.type = type;
        ctx.heavy = false;
        ctx.gap_mm = std::max(gap_mm, 0.0f);
        return ranged_share(cache, st, u, enemy, ctx);
    }

    // The unit's turn as the bot would play it in `st` (the doctrines active there), less the enemy unit's attacks at
    // it in the enemy's turn, in unit shares.
    static double prospect(analysis::OddsCache& cache, const GameState& st, UnitId id, const Situation& sit) {
        const Unit* u = st.find_unit(id);
        const Unit* e = st.find_unit(sit.enemy);
        if (u == nullptr || e == nullptr || u->models.empty() || e->models.empty()) return 0.0;
        const analysis::ThreatRanges t = analysis::threat_ranges(*u, &st);
        const double melee = melee_share(cache, st, *u, *e);
        double offence = 0.0;
        if (sit.engaged) {
            // Stay and fight (with its close-quarters shooting, 10.06), or Fall Back (09.07): then shoot and charge only
            // where the engine says it is eligible to (11.02, 10.02; a record's "eligible").
            const double stay = melee + ranged_share(cache, st, *u, *e, 0.0f, true);
            double back = 0.0;
            if (core::record_eligible_after(st, *u, false, core::MoveType::FallBack)) {
                back += shot(cache, st, *u, *e, core::ShootingType::Normal, t.move_mm);
            }
            if (core::record_eligible_after(st, *u, true, core::MoveType::FallBack)) {
                back += analysis::p_charge_roll_covers(t.move_mm) * melee;
            }
            offence = std::max(stay, back);
        } else {
            // A Normal move (09.05) then its shooting and a charge, or an Advance (09.06) then [ASSAULT] shooting (10.05)
            // and a charge where it is eligible to (11.02).
            const double normal = shot(cache, st, *u, *e, core::ShootingType::Normal, sit.gap_mm - t.move_mm) +
                                  t.p_charge_after_move(sit.gap_mm) * melee;
            double advance = 0.0;
            if (t.max_assault_range_mm > 0.0f) {
                const float mean = (t.advance_mm[3] + t.advance_mm[4]) / 2.0f;  // M + 3.5"
                const float at = std::clamp(sit.gap_mm - mean, 0.0f, t.max_assault_range_mm);
                advance += t.p_advance_shoot(sit.gap_mm) * shot(cache, st, *u, *e, core::ShootingType::Assault, at);
            }
            if (core::record_eligible_after(st, *u, true, core::MoveType::Advance)) {
                double p = 0.0;
                for (std::size_t f = 1; f <= 6; ++f) {
                    const float left = std::max(sit.gap_mm - t.advance_mm[f], core::kEngagementRangeMm);
                    p += analysis::d6_pmf()[f] * analysis::p_charge_roll_covers(left);
                }
                advance += p * melee;
            }
            offence = sit.p_objective_advance * advance + (1.0 - sit.p_objective_advance) * std::max(normal, advance);
        }
        // The enemy unit's attacks at it in the enemy's turn (the doctrine lasts until our next Command phase): its fight
        // when engaged, else its shooting after a Normal move.
        double defence = 0.0;
        if (sit.engaged) {
            defence = melee_share(cache, st, *e, *u);
        } else {
            const float enemy_move = analysis::threat_ranges(*e, &st).move_mm;
            defence = shot(cache, st, *e, *u, core::ShootingType::Normal, sit.gap_mm - enemy_move);
        }
        return offence - defence;
    }

    const GameState& state_;
    Side side_;
    const MoveWeights& weights_;
    analysis::OddsCache base_cache_;
    std::map<std::uint32_t, std::optional<Situation>> situations_;  // by unit id
    std::map<std::uint32_t, double> base_;                          // the prospects without, by unit id
    std::optional<std::vector<int>> worth_;
};

// The best doctrines of `sets` for `units`: its gain and the set (the first listed on a tie).
struct BestSet {
    double gain = 0.0;
    std::vector<std::string> names;
};
std::optional<BestSet> best_set(Valuer& v, const std::vector<UnitId>& units,
                                const std::vector<std::vector<std::string>>& sets, bool in_addition,
                                core::RuleLifetime until) {
    std::optional<BestSet> best;
    for (const std::vector<std::string>& s : sets) {
        const double g = v.gain(units, s, in_addition, until);
        if (!best || g > best->gain) best = BestSet{g, s};
    }
    return best;
}

// ---- the window's use ----

struct UseValue {
    double gain = 0.0;
    double least = 0.0;  // the gain it must reach
    std::vector<std::string> names;
    std::size_t units = 0;
};

const core::TriggeredRule* window_rule(const GameState& state, const core::action::UseRule& u) {
    if (!state.flow.window) return nullptr;
    for (const core::TriggeredRule& r : state.flow.window->triggered) {
        if (r.record == u.record && r.effect == u.effect && r.unit == u.unit) return &r;
    }
    return nullptr;
}

std::optional<UseValue> use_value(const GameState& state, Side side, Valuer& v, const DoctrineUse& du) {
    const core::RecordDoctrineStep& d = *du.at.doctrine;
    const core::TriggeredRule* tr = window_rule(state, *du.use);
    const std::vector<std::vector<std::string>> sets =
        doctrine_sets(state, side, d, tr != nullptr ? tr->doctrines : std::vector<std::string>{});
    if (sets.empty()) return std::nullopt;
    std::optional<BestSet> best;
    std::size_t units = 0;
    switch (d.units) {
        case core::RecordUnits::Subject:
        case core::RecordUnits::Trigger: {
            const std::optional<UnitId> unit = d.units == core::RecordUnits::Subject ? du.use->unit
                                               : tr != nullptr                      ? tr->about
                                                                                    : std::nullopt;
            if (!unit) return std::nullopt;
            best = best_set(v, {*unit}, sets, d.in_addition, du.effect->lifetime);
            units = 1;
            break;
        }
        case core::RecordUnits::Selected: {
            // The candidate it is worth the most to (the selection is made after the use).
            if (du.at.select == nullptr) return std::nullopt;
            for (const UnitId c : select_estimate(state, side, *du.at.select, du.use->unit)) {
                const std::optional<BestSet> b = best_set(v, {c}, sets, d.in_addition, du.effect->lifetime);
                if (b && (!best || b->gain > best->gain)) best = b;
            }
            units = 1;
            break;
        }
        case core::RecordUnits::Filter: {
            const std::vector<UnitId> all = filter_units(state, side, d.filter, du.use->unit);
            best = best_set(v, all, sets, d.in_addition, du.effect->lifetime);
            units = all.size();
            break;
        }
        case core::RecordUnits::Each: return std::nullopt;
    }
    if (!best) return std::nullopt;
    // A counted use (a selection, CD2, or a once-per-battle rule) is kept for a turn it helps, unless no turn is left
    // to keep it for; an uncounted one is made whenever it gains anything.
    const bool once = du.effect->limit == core::RuleLimit::OncePerBattle;
    double least = kDoctrineAnyShare;
    if (d.select || once) {
        const std::size_t left = d.select && !d.all ? sets.size() : 1;
        const int rounds_left = state.battle_rounds - state.flow.battle_round + 1;
        if (rounds_left > static_cast<int>(left)) least = kDoctrineMinShare;
    }
    return UseValue{best->gain, least, best->names, units};
}

std::optional<PolicyResult> decide_use(const GameState& state, Side side, const std::vector<GameAction>& legal,
                                       const MoveWeights& weights) {
    std::optional<Valuer> v;
    std::optional<std::pair<std::size_t, UseValue>> best;
    for (std::size_t i = 0; i < legal.size(); ++i) {
        const std::optional<DoctrineUse> du = doctrine_use(state, legal[i]);
        if (!du) continue;
        if (!v) v.emplace(state, side, weights);
        const std::optional<UseValue> uv = use_value(state, side, *v, *du);
        if (!uv || uv->gain < uv->least) continue;
        if (!best || uv->gain - uv->least > best->second.gain - best->second.least) best.emplace(i, *uv);
    }
    if (!best) return std::nullopt;
    const auto& u = std::get<core::action::UseRule>(legal[best->first]);
    const UseValue& uv = best->second;
    return single(legal[best->first], core::record_name(state, u.record) + ": " + names_text(uv.names) + " for " +
                                          std::to_string(uv.units) + (uv.units == 1 ? " unit" : " units") + " (" +
                                          share_text(uv.gain) + " this turn; M182b, D-202)");
}

// ---- the choice and the selection ----

std::vector<UnitId> running_units(const GameState& state, const core::RuleResolution& res,
                                  const core::RecordDoctrineStep& d) {
    switch (d.units) {
        case core::RecordUnits::Subject:
            return res.rule.unit ? std::vector<UnitId>{*res.rule.unit} : std::vector<UnitId>{};
        case core::RecordUnits::Trigger:
            return res.rule.about ? std::vector<UnitId>{*res.rule.about} : std::vector<UnitId>{};
        case core::RecordUnits::Selected: return res.selected;
        case core::RecordUnits::Filter: return filter_units(state, res.rule.side, d.filter, res.rule.unit);
        case core::RecordUnits::Each: break;
    }
    return {};
}

std::optional<PolicyResult> decide_choice(const GameState& state, Side side, const std::vector<GameAction>& legal,
                                          const MoveWeights& weights) {
    const core::RecordDoctrineStep* d = running_step<core::RecordDoctrineStep>(state);
    if (d == nullptr) return std::nullopt;
    const core::RuleResolution& res = *state.flow.rule_running;
    const core::RecordEffect* e = effect_at(state, res.rule.record, res.rule.effect);
    const std::vector<std::string> options = step_options(state, res.rule.side, *d);
    const std::vector<UnitId> units = running_units(state, res, *d);
    Valuer v(state, side, weights);
    std::optional<std::pair<std::size_t, double>> best;
    for (std::size_t i = 0; i < legal.size(); ++i) {
        const auto* c = std::get_if<core::action::ChooseRuleOption>(&legal[i]);
        if (c == nullptr || c->option >= options.size()) continue;
        const double g = v.gain(units, {options[c->option]}, d->in_addition, e->lifetime);
        if (!best || g > best->second) best.emplace(i, g);
    }
    if (!best) return std::nullopt;
    const auto& c = std::get<core::action::ChooseRuleOption>(legal[best->first]);
    return single(legal[best->first], core::record_name(state, res.rule.record) + ": " +
                                          names_text({options[c.option]}) + ", worth the most to its " +
                                          std::to_string(units.size()) + (units.size() == 1 ? " unit" : " units") + " (" +
                                          share_text(best->second) + " this turn; M182b, D-202)");
}

std::optional<PolicyResult> decide_selection(const GameState& state, Side side, const MoveWeights& weights) {
    const core::RecordDoctrineStep* d = selection_doctrine(state);
    if (d == nullptr) return std::nullopt;
    const auto& sel = std::get<core::decision::SelectRuleTargets>(state.pending->kind);
    const core::RuleResolution& res = *state.flow.rule_running;
    const core::RecordEffect* e = effect_at(state, res.rule.record, res.rule.effect);
    // A "copy" step has no doctrines to read before the rule is used (none selects).
    const std::vector<std::vector<std::string>> sets = doctrine_sets(state, res.rule.side, *d, res.rule.doctrines);
    if (sets.empty() || sel.candidates.empty() || sel.count < 1) return std::nullopt;
    Valuer v(state, side, weights);
    std::vector<std::pair<double, UnitId>> ranked;  // the candidates by gain, the engine's order on a tie
    for (const UnitId c : sel.candidates) {
        const std::optional<BestSet> b = best_set(v, {c}, sets, d->in_addition, e->lifetime);
        ranked.emplace_back(b ? b->gain : 0.0, c);
    }
    std::stable_sort(ranked.begin(), ranked.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    std::size_t n = std::min(ranked.size(), static_cast<std::size_t>(sel.count));
    if (sel.up_to) {
        const auto positive = static_cast<std::size_t>(
            std::count_if(ranked.begin(), ranked.end(), [](const auto& x) { return x.first > 0.0; }));
        n = std::clamp<std::size_t>(positive, 1, n);
    }
    core::action::SelectRuleTargets pick;
    for (std::size_t i = 0; i < n; ++i) pick.units.push_back(ranked[i].second);
    std::sort(pick.units.begin(), pick.units.end(), [](UnitId a, UnitId b) { return a.v < b.v; });  // in unit order
    const GameAction a = pick;
    if (!core::validate_action(state, side, a).ok()) return std::nullopt;
    return single(a, core::record_name(state, res.rule.record) + ": the unit its doctrine is worth the most to (" +
                         share_text(ranked.front().first) + " this turn; M182b, D-202)");
}

}  // namespace

std::optional<PolicyResult> decide_doctrines(const GameState& state, Side side, const std::vector<GameAction>& legal,
                                             const MoveWeights& weights) {
    if (!state.pending || !state.army_rules || !core::records_in_play(state)) return std::nullopt;
    const core::DecisionKind& kind = state.pending->kind;
    if (std::holds_alternative<core::decision::UseStratagems>(kind)) return decide_use(state, side, legal, weights);
    if (std::holds_alternative<core::decision::ChooseRuleOption>(kind)) return decide_choice(state, side, legal, weights);
    if (std::holds_alternative<core::decision::SelectRuleTargets>(kind)) return decide_selection(state, side, weights);
    return std::nullopt;
}

bool is_doctrine_answer(const GameState& state, const GameAction& answer) {
    if (!state.pending || !state.army_rules) return false;
    const core::DecisionKind& kind = state.pending->kind;
    if (std::holds_alternative<core::decision::UseStratagems>(kind)) return doctrine_use(state, answer).has_value();
    if (std::holds_alternative<core::decision::ChooseRuleOption>(kind)) {
        return running_step<core::RecordDoctrineStep>(state) != nullptr;
    }
    return selection_doctrine(state) != nullptr;
}

std::optional<std::vector<GameAction>> without_doctrine_uses(const GameState& state, const std::vector<GameAction>& legal) {
    if (!state.pending || !state.army_rules || !std::holds_alternative<core::decision::UseStratagems>(state.pending->kind)) {
        return std::nullopt;
    }
    const auto is_use = [&state](const GameAction& a) { return doctrine_use(state, a).has_value(); };
    if (std::none_of(legal.begin(), legal.end(), is_use)) return std::nullopt;
    std::vector<GameAction> out;
    for (const GameAction& a : legal) {
        if (!is_use(a)) out.push_back(a);
    }
    return out;
}

}  // namespace wh40k::ai::normal
