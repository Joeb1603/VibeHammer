// M148 (D-150): the records' triggered rules. A trigger (the start or end of a phase, turn or battle round, a unit
// selected to shoot or fight, a unit that has shot, a unit destroyed, an attack allocated, another rule used) finds the
// records' triggered effects it triggers; they are queued in 01.03.02's order (app): the active player's mandatory ones,
// then a window of their optional ones (D-096's UseStratagems with the stratagems of that moment, answered by UseRule or
// DeclineStratagems), then the opposing player's. The queue's head is resolved once no attack is in progress (05.04.04):
// a rule's steps in order (a selection, a choice, a test, mortal wounds, a roll, CP), each a decision of its player's
// or a roll (D-095), and its blocks persist in GameState::rule_effects for its duration (app 01.02.02). Without a record
// in play nothing here runs: every trigger site falls back to what it did before.

#include <algorithm>
#include <cstdlib>
#include <stdexcept>
#include <string>
#include <variant>

#include "core/engine/engine.hpp"
#include "core/engine/internal.hpp"
#include "core/geometry/distance.hpp"
#include "core/geometry/units.hpp"
#include "core/model/keywords.hpp"
#include "core/rules/characteristics.hpp"
#include "core/rules/leadership.hpp"
#include "core/rules/modifier_pipeline.hpp"
#include "core/rules/random_characteristics.hpp"
#include "core/rules/record_effects.hpp"
#include "core/state/queries.hpp"
#include "core/state/transports.hpp"

namespace wh40k::core::detail {

namespace {

template <typename T>
bool contains(const std::vector<T>& v, const T& x) {
    return std::find(v.begin(), v.end(), x) != v.end();
}

const RecordEffect& effect_of(const GameState& state, const TriggeredRule& r) {
    return state.army_rules->records.at(r.record).effects.at(r.effect);
}

bool on_battlefield(const GameState& state, UnitId id) {
    const Unit* u = state.find_unit(id);
    return u != nullptr && !is_destroyed(*u);
}

bool phase_matches(RecordPhase p, Stage stage) {
    switch (p) {
        case RecordPhase::Any: return true;
        case RecordPhase::Command: return phase_of(stage) == Phase::Command;
        case RecordPhase::Movement: return phase_of(stage) == Phase::Movement;
        case RecordPhase::Shooting: return phase_of(stage) == Phase::Shooting;
        case RecordPhase::Charge: return phase_of(stage) == Phase::Charge;
        case RecordPhase::Fight: return phase_of(stage) == Phase::Fight;
    }
    return false;
}

bool player_matches(RecordPlayer p, Side side, Side turn) {
    switch (p) {
        case RecordPlayer::Any: return true;
        case RecordPlayer::Self: return side == turn;
        case RecordPlayer::Opponent: return side != turn;
    }
    return false;
}

bool is_unit_trigger(RecordTrigger k) {
    return k == RecordTrigger::SelectedToShoot || k == RecordTrigger::SelectedToFight || k == RecordTrigger::HasShot ||
           k == RecordTrigger::RuleUsed || k == RecordTrigger::AttackAllocated;
}

std::vector<ModelId> sources_in(const Unit& u, const std::vector<ModelId>& models) {
    std::vector<ModelId> out;
    for (const Model& m : u.models) {
        if (models.empty() || contains(models, m.id)) out.push_back(m.id);
    }
    return out;
}

// 01.03.01: the use a limited triggered rule counts as (the unit it is attached to; none: the army's).
RuleUse use_of(const GameState& state, const TriggeredRule& r) {
    return RuleUse{r.record, r.effect, r.side,
                   r.unit ? record_use_unit(state, r.record, r.side, *r.unit) : std::optional<UnitId>{},
                   effect_of(state, r).limit};
}

bool limit_spent(const GameState& state, const TriggeredRule& r) {
    const RecordEffect& e = effect_of(state, r);
    if (e.limit == RuleLimit::None) return false;
    const RuleUse use = use_of(state, r);
    return std::any_of(state.rule_uses.begin(), state.rule_uses.end(), [&use](const RuleUse& u) {
        return u.record == use.record && u.effect == use.effect && u.side == use.side && u.unit == use.unit;
    });
}

// The unit a persisting entry holds for: the subject (none: every unit of the side, an army's rule).
std::optional<UnitId> entry_unit(const GameState& state, const TriggeredRule& r) {
    return effect_of(state, r).who == RecordWho::Army ? std::nullopt : r.unit;
}

ActiveRuleEffect* entry_of(GameState& state, const TriggeredRule& r) {
    const std::optional<UnitId> unit = entry_unit(state, r);
    for (ActiveRuleEffect& x : state.rule_effects) {
        if (x.record == r.record && x.effect == r.effect && x.side == r.side && x.unit == unit) return &x;
    }
    return nullptr;
}

bool in_force(const GameState& state, const TriggeredRule& r) {
    const std::optional<UnitId> unit = entry_unit(state, r);
    return std::any_of(state.rule_effects.begin(), state.rule_effects.end(), [&](const ActiveRuleEffect& x) {
        return x.record == r.record && x.effect == r.effect && x.side == r.side && x.unit == unit;
    });
}

// Whether triggered rule `r` can still be used (its subject on the battlefield, its limit not spent).
bool usable(const GameState& state, const TriggeredRule& r) {
    if (r.unit && !on_battlefield(state, *r.unit)) return false;
    return !limit_spent(state, r);
}

RuleResolution& running(GameState& state) {
    if (!state.flow.rule_running) throw std::logic_error("D-150: no triggered rule is being resolved");
    return *state.flow.rule_running;
}

void next_step(RuleResolution& res) {
    res.step += 1;
    res.started = false;
    res.owed.clear();
}

void gain_cp(GameState& state, Side side, int amount, Events& events) {
    int& cp = state.command_points[side_index(side)];
    cp += amount;  // 15.01 / 08.02: CP gained (no cap on other sources in 08.02, 15.01 or the app; D-150)
    events.push_back(event::CommandPointGained{side, cp});
}

// The mortal wounds the current step inflicts: a failed test's, or a mortal_wounds step's.
const RecordMortalWounds& current_mortal_wounds(const RecordEffect& e, const RuleResolution& res) {
    const RecordStep& st = e.steps.at(res.step);
    if (const auto* t = std::get_if<RecordTest>(&st)) return t->fail.value();
    return std::get<RecordMortalWounds>(st);
}

std::vector<UnitId> units_of(const GameState& state, RecordUnits which, const RecordUnitFilter& filter,
                             const RuleResolution& res) {
    std::vector<UnitId> out;
    switch (which) {
        case RecordUnits::Subject:
            if (res.rule.unit && on_battlefield(state, *res.rule.unit)) out.push_back(*res.rule.unit);
            break;
        case RecordUnits::Selected:
            for (const UnitId u : res.selected) {
                if (on_battlefield(state, u)) out.push_back(u);
            }
            break;
        case RecordUnits::Filter:
            for (const Unit& u : state.units) {  // on the battlefield, in unit order
                if (!is_destroyed(u) && record_unit_matches(state, filter, res.rule.side, u)) out.push_back(u.id);
            }
            break;
    }
    return out;
}

// The units a "select" step can select: the units hit by the subject's attacks ("hit"), or the units of the filter's
// side that are not destroyed (own decision: an army's units in strategic reserves or embarked are in it too), in unit
// order.
std::vector<UnitId> select_candidates(const GameState& state, const RuleResolution& res, const RecordSelect& sel) {
    std::vector<UnitId> out;
    if (sel.hit) {
        for (const UnitId u : res.rule.candidates) {
            const Unit* x = state.find_unit(u);
            if (x != nullptr && !is_destroyed(*x) && record_unit_matches(state, sel.units, res.rule.side, *x)) {
                out.push_back(u);
            }
        }
        return out;
    }
    const auto add = [&](const Unit& u) {
        if (!is_destroyed(u) && record_unit_matches(state, sel.units, res.rule.side, u)) out.push_back(u.id);
    };
    for (const Unit& u : state.units) add(u);
    for (const Unit& u : state.reserves) add(u);
    for (const EmbarkedUnit& e : state.embarked) add(e.unit);
    std::sort(out.begin(), out.end(), [](UnitId a, UnitId b) { return a.v < b.v; });
    return out;
}

// The modifiers of a test for `unit` (D-147's pipeline: a record source each).
std::vector<Modifier> test_modifiers(const GameState& state, const RuleResolution& res, const RecordTest& test,
                                     const Unit& unit) {
    std::vector<Modifier> out;
    for (const RecordTestModifier& x : test.modifiers) {
        if (x.of) {
            const float range = inches_to_mm(static_cast<float>(x.within_in));
            const bool near = std::any_of(state.units.begin(), state.units.end(), [&](const Unit& v) {
                if (is_destroyed(v) || !record_unit_matches(state, *x.of, res.rule.side, v)) return false;
                const std::optional<float> d = unit_distance(unit, v);
                return d && within(*d, range);
            });
            if (!near) continue;
        }
        Modifier m;
        m.op = x.add > 0 ? ModifierOp::Add : ModifierOp::Subtract;
        m.amount = DiceExpr::fixed(std::abs(x.add));
        m.source.record = res.rule.record;
        out.push_back(m);
    }
    return out;
}

// Starts resolving `r` (01.03.02: its turn in the queue has come): its use, its persisting entry (app 01.02.02), the
// core abilities it grants for the battle (written into the models, as M146's grants), then its steps.
void start_rule(GameState& state, const TriggeredRule& r, Events& events) {
    if (!usable(state, r)) return;  // its subject left the battlefield while it waited (own decision: not resolved)
    const RecordEffect& e = effect_of(state, r);
    if (e.limit != RuleLimit::None) state.rule_uses.push_back(use_of(state, r));  // 01.03.01
    events.push_back(event::RuleUsed{record_name(state, r.record), r.side, r.unit});
    std::string name;
    for (const RecordStep& st : e.steps) {
        if (const auto* s = std::get_if<RecordSelect>(&st)) name = s->as;
    }
    if (!e.blocks.empty() || !name.empty()) {
        // A new use replaces the entry still in force for the same subject (own decision).
        const std::optional<UnitId> unit = entry_unit(state, r);
        std::erase_if(state.rule_effects, [&](const ActiveRuleEffect& x) {
            return x.record == r.record && x.effect == r.effect && x.side == r.side && x.unit == unit;
        });
        state.rule_effects.push_back(
            ActiveRuleEffect{r.record, r.effect, r.side, unit, r.models, std::nullopt, name, {}, e.lifetime});
    }
    for (const RecordBlock& b : e.blocks) {
        const auto* g = std::get_if<RecordGrant>(&b);
        if (g == nullptr || !g->core_ability || !r.unit) continue;
        Unit* u = find_any_unit(state, *r.unit);
        if (u == nullptr) continue;
        for (Model& m : u->models) {
            if (!r.models.empty() && !contains(r.models, m.id)) continue;
            const GrantedRule grant{r.record, g->core_ability, std::string(), {}};
            if (!contains(m.granted, grant)) m.granted.push_back(grant);
        }
    }
    RuleResolution res;
    res.rule = r;
    state.flow.rule_running = std::move(res);
}

// The rule is resolved: the rules triggered by its use resolve next (Despoilers, Empyric Wellspring: "each time this
// unit makes a Dark Pact"), before the window it was used in opens again.
void finish_rule(GameState& state, Events& events) {
    const RuleResolution res = running(state);
    state.flow.rule_running.reset();
    Trigger t;
    t.kind = RecordTrigger::RuleUsed;
    t.unit = res.rule.unit;
    t.rule = record_name(state, res.rule.record);
    if (t.unit) fire_trigger(state, t, events, true);
}

void resume_shooting(GameState& state, Events& events) {
    DeferredShooting d = std::move(*state.flow.deferred_shooting);
    state.flow.deferred_shooting.reset();
    const Unit* u = state.find_unit(d.unit);
    if (u == nullptr || is_destroyed(*u)) {
        end_firing_deck(state);  // 24.14 step 3: no attacks are left to resolve
        return;
    }
    // The models destroyed meanwhile (a Dark Pact's mortal wounds) make no attacks.
    std::erase_if(d.selections, [u](const WeaponSelection& s) { return find_model(*u, s.attacker) == nullptr; });
    start_attacks(state, d.unit, d.context, std::move(d.selections), events, d.type);  // 04.03
}

}  // namespace

WindowTiming trigger_window(RecordTrigger kind) {
    switch (kind) {
        case RecordTrigger::StartOfBattleRound: return WindowTiming::StartOfBattleRound;
        case RecordTrigger::StartOfTurn: return WindowTiming::StartOfTurn;
        case RecordTrigger::EndOfTurn: return WindowTiming::EndOfTurn;
        case RecordTrigger::StartOfPhase: return WindowTiming::StartOfPhase;
        case RecordTrigger::EndOfPhase: return WindowTiming::EndOfPhase;
        case RecordTrigger::CommandPhase: return WindowTiming::CommandAbilities;
        case RecordTrigger::SelectedToShoot: return WindowTiming::AfterSelectedToShoot;
        case RecordTrigger::SelectedToFight: return WindowTiming::AfterSelectedToFight;
        case RecordTrigger::HasShot: return WindowTiming::AfterShooting;
        case RecordTrigger::Destroyed: return WindowTiming::AfterDestroyed;
        case RecordTrigger::AttackAllocated: return WindowTiming::AttackAllocated;
        case RecordTrigger::RuleUsed: break;  // mandatory only (the record parser's check): no window
    }
    return WindowTiming::AfterDestroyed;
}

std::vector<TriggeredRule> triggered_rules(const GameState& state, const Trigger& t) {
    std::vector<TriggeredRule> out;
    if (!records_in_play(state)) return out;
    const ArmyRulesState& ar = *state.army_rules;
    const Side turn = turn_side(state);
    const auto add = [&out](TriggeredRule r) {
        for (TriggeredRule& x : out) {
            if (x.record == r.record && x.effect == r.effect && x.side == r.side && x.unit == r.unit) {
                for (const ModelId m : r.models) {
                    if (!contains(x.models, m)) x.models.push_back(m);
                }
                return;  // one rule per subject (an attached unit's parts carry the same rule, 19.04)
            }
        }
        out.push_back(std::move(r));
    };
    for (const RecordAttachment& a : ar.attachments) {
        const RuleRecord& rec = ar.records[a.record];
        for (std::uint32_t ei = 0; ei < rec.effects.size(); ++ei) {
            const RecordEffect& e = rec.effects[ei];
            if (!e.trigger || !contains(e.trigger->on, t.kind)) continue;
            const RecordOn& o = *e.trigger;
            if (!phase_matches(o.phase, state.flow.stage) || !player_matches(o.player, a.side, turn)) continue;
            if (o.round != 0 && state.flow.battle_round != o.round) continue;
            if (t.kind == RecordTrigger::RuleUsed && o.rule != t.rule) continue;
            // The attachment's unit on the battlefield with a source model left (none: the army's).
            const Unit* holder = nullptr;
            if (a.unit) {
                holder = state.find_unit(*a.unit);
                if (holder == nullptr || is_destroyed(*holder) || sources_in(*holder, a.models).empty()) continue;
            }
            TriggeredRule r{a.record, ei, a.side, std::nullopt, {}, {}};
            if (e.who == RecordWho::Army) {
                // the army's rule, once (any of its units on the battlefield)
            } else if (is_unit_trigger(t.kind)) {
                if (!t.unit) continue;
                const Unit* u = state.find_unit(*t.unit);
                if (u == nullptr || is_destroyed(*u)) continue;
                if (holder != nullptr ? holder->id != u->id : u->side != a.side) continue;
                if (o.units && !record_unit_matches(state, *o.units, a.side, *u)) continue;
                r.unit = u->id;
                if (e.who == RecordWho::Models) r.models = sources_in(*u, a.models);
                if (t.kind == RecordTrigger::HasShot) {  // the subject made attacks
                    if (e.who == RecordWho::Models) {
                        std::erase_if(r.models, [&t](ModelId m) { return !contains(t.shooters, m); });
                        if (r.models.empty()) continue;
                    } else if (t.shooters.empty()) {
                        continue;
                    }
                }
                if (t.kind == RecordTrigger::AttackAllocated && (!t.model || !contains(r.models, *t.model))) continue;
                if (t.kind == RecordTrigger::AttackAllocated) r.models = {*t.model};
                for (const auto& [model, hit] : t.hits) {
                    if ((r.models.empty() || contains(r.models, model)) && !contains(r.candidates, hit)) {
                        r.candidates.push_back(hit);
                    }
                }
            } else {
                if (t.kind == RecordTrigger::Destroyed) {
                    const Unit* d = t.unit ? find_unit_anywhere(state, *t.unit) : nullptr;
                    if (d == nullptr || !o.units || !record_unit_matches(state, *o.units, a.side, *d)) continue;
                }
                if (holder != nullptr) {
                    r.unit = holder->id;
                    if (e.who == RecordWho::Models) r.models = sources_in(*holder, a.models);
                }
            }
            if (o.wounded) {
                const Unit* u = r.unit ? state.find_unit(*r.unit) : nullptr;
                if (u == nullptr) continue;
                const bool wounded = std::any_of(u->models.begin(), u->models.end(), [&](const Model& m) {
                    return (r.models.empty() || contains(r.models, m.id)) && is_wounded(*u, m);
                });
                if (!wounded) continue;
            }
            if (limit_spent(state, r)) continue;
            // Own decision: an effect for the battle already in force is not made again (Adaptive Biology's).
            if (e.lifetime == RuleLifetime::Battle && e.steps.empty() && in_force(state, r)) continue;
            add(std::move(r));
        }
    }
    return out;
}

bool fire_trigger(GameState& state, const Trigger& t, Events&, bool front) {
    if (!records_in_play(state)) return false;
    const std::vector<TriggeredRule> found = triggered_rules(state, t);
    if (found.empty()) return false;
    const Side active = active_side(state);
    std::vector<QueuedRule> q;
    for (const Side side : {active, opponent(active)}) {  // 01.03.02: the active player's rules first
        StratagemWindow w{trigger_window(t.kind), std::nullopt, t.unit, 0, {}, {}, {}};
        w.sides = {side};
        for (const TriggeredRule& r : found) {
            if (r.side != side) continue;
            if (effect_of(state, r).optional) {
                w.triggered.push_back(r);
            } else {
                q.push_back(QueuedRule{std::nullopt, r});  // own decision: a player's mandatory rules first
            }
        }
        if (t.kind != RecordTrigger::RuleUsed) q.push_back(QueuedRule{std::move(w), {}});
    }
    std::vector<QueuedRule>& queue = state.flow.rule_queue;
    queue.insert(front ? queue.begin() : queue.end(), q.begin(), q.end());
    return true;
}

void fire_or_open_window(GameState& state, const Trigger& t, WindowTiming timing, Events& events) {
    if (!fire_trigger(state, t, events)) open_window(state, timing, t.unit);
}

bool triggered_rules_pending(const GameState& state) {
    if (state.flow.rule_running) return true;
    if (state.flow.attack) return false;  // 05.04.04: the rules wait for the attacking unit's attacks
    return !state.flow.rule_queue.empty() || state.flow.deferred_shooting.has_value();
}

std::optional<PendingDecision> triggered_rule_decision(const GameState& state) {
    if (!state.flow.rule_running) return std::nullopt;
    const RuleResolution& res = *state.flow.rule_running;
    const RecordEffect& e = effect_of(state, res.rule);
    if (res.step >= e.steps.size()) return std::nullopt;
    if (res.wounded) {
        // 06.02: the dice of the mortal wounds (the rule's player's, D-095), then the unit's player's casualty order.
        const Unit* w = state.find_unit(*res.wounded);
        if (w == nullptr || is_destroyed(*w)) return std::nullopt;
        if (!res.mortal_rolled) {
            return PendingDecision{res.rule.side, decision::RollDice{RollKind::RuleMortalWounds, *res.wounded}};
        }
        return PendingDecision{w->side, decision::OrderCasualties{w->id}};
    }
    const RecordStep& st = e.steps[res.step];
    if (const auto* sel = std::get_if<RecordSelect>(&st)) {
        std::vector<UnitId> candidates = select_candidates(state, res, *sel);
        if (candidates.empty()) return std::nullopt;
        const int count = std::min(sel->count, static_cast<int>(candidates.size()));
        return PendingDecision{res.rule.side, decision::SelectRuleTargets{res.rule.record, res.rule.effect, res.rule.unit,
                                                                          std::move(candidates), count}};
    }
    if (const auto* choose = std::get_if<RecordChoose>(&st)) {
        if (res.rule.unit && !on_battlefield(state, *res.rule.unit)) return std::nullopt;
        return PendingDecision{res.rule.side,
                               decision::ChooseRuleOption{res.rule.record, res.rule.effect, res.rule.unit, choose->options}};
    }
    if (std::holds_alternative<RecordTest>(st)) {
        if (!res.started || res.owed.empty()) return std::nullopt;
        const Unit* u = state.find_unit(res.owed.front());
        if (u == nullptr || is_destroyed(*u)) return std::nullopt;
        // 01.06: the unit's controlling player makes its leadership roll (D-095).
        return PendingDecision{u->side, decision::RollDice{RollKind::RuleTest, u->id}};
    }
    if (std::holds_alternative<RecordRollStep>(st)) {
        return PendingDecision{res.rule.side, decision::RollDice{RollKind::RuleRoll, res.rule.unit.value()}};
    }
    return std::nullopt;  // mortal wounds' units and CP: progress
}

void triggered_rule_progress(GameState& state, Events& events) {
    FlowState& f = state.flow;
    if (!f.rule_running) {
        if (!f.rule_queue.empty()) {
            QueuedRule q = std::move(f.rule_queue.front());
            f.rule_queue.erase(f.rule_queue.begin());
            if (q.offer) {
                open_offer_window(state, std::move(*q.offer));
            } else {
                start_rule(state, q.rule, events);
            }
            return;
        }
        if (f.deferred_shooting) resume_shooting(state, events);
        return;
    }
    RuleResolution& res = *f.rule_running;
    const RecordEffect& e = effect_of(state, res.rule);
    if (res.wounded) {  // the unit left the battlefield before its mortal wounds
        res.wounded.reset();
        res.mortal_wounds = 0;
        res.mortal_rolled = false;
        return;
    }
    if (res.step >= e.steps.size()) {
        finish_rule(state, events);
        return;
    }
    const RecordStep& st = e.steps[res.step];
    if (const auto* test = std::get_if<RecordTest>(&st)) {
        if (!res.started) {
            res.owed = units_of(state, test->units, test->filter, res);
            // 01.06: a unit without an Ld characteristic makes no leadership roll (own decision: it is not tested).
            std::erase_if(res.owed, [&state](UnitId u) { return !leadership_target(state, *state.find_unit(u)); });
            res.started = true;
        } else if (res.owed.empty()) {
            next_step(res);
        } else {
            res.owed.erase(res.owed.begin());  // the unit left the battlefield before its test
        }
        return;
    }
    if (const auto* mw = std::get_if<RecordMortalWounds>(&st)) {
        if (!res.started) {
            RecordUnitFilter none;
            res.owed = units_of(state, mw->units, none, res);
            res.started = true;
            return;
        }
        if (res.owed.empty()) {
            next_step(res);
            return;
        }
        const UnitId u = res.owed.front();
        res.owed.erase(res.owed.begin());
        if (!on_battlefield(state, u)) return;
        res.wounded = u;
        res.mortal_rolled = mw->amount.is_fixed();
        res.mortal_wounds = res.mortal_rolled ? mw->amount.fixed_value() : 0;
        return;
    }
    if (const auto* cp = std::get_if<RecordCp>(&st)) {
        gain_cp(state, res.rule.side, cp->amount, events);
        next_step(res);
        return;
    }
    next_step(res);  // a selection with no candidates, or a choice whose subject is gone
}

void end_rule_effects(GameState& state, RuleLifetime lifetime, Side side) {
    if (state.rule_effects.empty()) return;
    std::erase_if(state.rule_effects, [lifetime, side](const ActiveRuleEffect& x) {
        return x.until == lifetime && (lifetime != RuleLifetime::UntilYourNextCommandPhase || x.side == side);
    });
}

std::vector<TriggeredRule> triggered_options(const GameState& state, Side side, const StratagemWindow& w) {
    std::vector<TriggeredRule> out;
    for (const TriggeredRule& r : w.triggered) {
        if (r.side == side && usable(state, r)) out.push_back(r);
    }
    return out;
}

std::optional<std::string> triggered_use_problem(const GameState& state, Side side, const StratagemWindow& w,
                                                 const action::UseRule& a) {
    if (!state.army_rules || a.record >= state.army_rules->records.size() ||
        a.effect >= state.army_rules->records[a.record].effects.size()) {
        return std::string("D-150: no such rule");
    }
    const std::string name = record_name(state, a.record);
    const auto it = std::find_if(w.triggered.begin(), w.triggered.end(), [&a](const TriggeredRule& r) {
        return r.record == a.record && r.effect == a.effect && r.unit == a.unit;
    });
    if (it == w.triggered.end()) {
        return "D-150: " + name + " is not triggered now" +
               (a.unit ? " for " + unit_label(*a.unit) : std::string()) + " (01.03.02: a rule is used when it triggers)";
    }
    if (it->side != side) return "D-150: " + name + " is " + side_label(it->side) + "'s rule (app 01.03.01)";
    if (it->unit && !on_battlefield(state, *it->unit)) {
        return "D-150: " + unit_label(*it->unit) + " is no longer on the battlefield";
    }
    if (limit_spent(state, *it)) {
        return "D-150: " + name + " can be used " + std::string(limit_words(effect_of(state, *it).limit)) +
               " (app 01.03.01), and " + side_label(side) + " has used it";
    }
    if (!a.dice.empty() || a.block != 0) return "D-150: a triggered rule's use names no dice or block";
    return std::nullopt;
}

void use_triggered_rule(GameState& state, Side side, const action::UseRule& a, Events& events) {
    StratagemWindow& w = *state.flow.window;
    const auto it = std::find_if(w.triggered.begin(), w.triggered.end(), [&a](const TriggeredRule& r) {
        return r.record == a.record && r.effect == a.effect && r.unit == a.unit;
    });
    const TriggeredRule r = *it;
    w.triggered.erase(it);
    if (w.timing == WindowTiming::AttackAllocated) {
        // Resilient Organism: the attack's D is 0 (app 02.02.01: set to 0, final); the window goes on.
        if (effect_of(state, r).limit != RuleLimit::None) state.rule_uses.push_back(use_of(state, r));
        events.push_back(event::RuleUsed{record_name(state, r.record), side, r.unit});
        state.flow.attack.value().current.value().zero_damage = w.batch;
        return;
    }
    // The window is set aside while the rule is resolved, then opens again (with what it still offers).
    StratagemWindow set_aside = std::move(w);
    state.flow.window.reset();
    state.flow.rule_queue.insert(state.flow.rule_queue.begin(), QueuedRule{std::move(set_aside), {}});
    start_rule(state, r, events);
}

void make_rule_roll(GameState& state, RollKind roll, DiceSource& dice, Events& events) {
    RuleResolution& res = running(state);
    const RecordEffect& e = effect_of(state, res.rule);
    const std::string name = record_name(state, res.rule.record);
    switch (roll) {
        case RollKind::RuleTest: {
            const RecordTest& test = std::get<RecordTest>(e.steps.at(res.step));
            const UnitId id = res.owed.at(0);
            res.owed.erase(res.owed.begin());
            Unit& u = *find_any_unit(state, id);
            // 01.06 / app 01.06.01 (a Leadership test is a leadership roll), 01.07 / app 01.07.02 (a Battle-shock test
            // is a battle-shock roll: 3D6 where Synapse changes it); the modifiers through D-147's pipeline.
            LeadershipRoll lr;
            lr.roll = roll_2d6(dice);
            if (test.battle_shock && battle_shock_dice(state, u) == 3) lr.third_die = dice.roll_d6();
            const std::vector<Modifier> mods = test_modifiers(state, res, test, u);
            lr.modifier = roll_modifiers(ModifiedValue::BattleShockRoll, mods).applied_net(ModifiedValue::BattleShockRoll);
            lr.target = leadership_target(state, u).value();
            lr.success = lr.total() >= lr.target;
            const bool shocked = test.battle_shock && !lr.success;
            events.push_back(event::RuleTestTaken{name, id, test.battle_shock, lr, shocked});
            if (shocked) {
                u.battle_shocked = true;  // 01.07
                action_after_battle_shock(state, u, events);  // M108 (D-110): 01.07
            }
            if (!test.battle_shock && !lr.success && test.fail) {
                res.wounded = id;  // 06.02: the failed test's mortal wounds
                res.mortal_rolled = test.fail->amount.is_fixed();
                res.mortal_wounds = res.mortal_rolled ? test.fail->amount.fixed_value() : 0;
            }
            return;
        }
        case RollKind::RuleMortalWounds: {
            const RecordMortalWounds& m = current_mortal_wounds(e, res);
            const CharacteristicRoll r = roll_characteristic(dice, m.amount);
            res.mortal_wounds = r.value;
            res.mortal_rolled = true;
            events.push_back(event::RuleDiceRolled{name, res.rule.side, res.wounded, r.dice, r.value, 0, false});
            return;
        }
        case RollKind::RuleRoll: {
            const RecordRollStep& x = std::get<RecordRollStep>(e.steps.at(res.step));
            const int face = dice.roll_d6();
            const bool success = face >= x.on;
            events.push_back(event::RuleDiceRolled{name, res.rule.side, res.rule.unit, {face}, 0, x.on, success});
            if (success) gain_cp(state, res.rule.side, x.cp, events);
            next_step(res);
            return;
        }
        default:
            break;
    }
    throw std::logic_error("D-150: not a triggered rule's roll");
}

void describe_rule_roll(const GameState& state, RollDiceInfo& info) {
    if (!state.flow.rule_running) return;
    const RuleResolution& res = *state.flow.rule_running;
    const RecordEffect& e = effect_of(state, res.rule);
    info.rule = record_name(state, res.rule.record);
    switch (info.roll) {
        case RollKind::RuleTest: {
            const RecordTest& test = std::get<RecordTest>(e.steps.at(res.step));
            info.battle_shock_test = test.battle_shock;
            const Unit* u = find_unit_anywhere(state, info.unit);
            info.dice = test.battle_shock && u != nullptr ? battle_shock_dice(state, *u) : 2;
            info.expression = std::to_string(info.dice) + "D6";
            if (u != nullptr) info.need = leadership_target(state, *u);
            return;
        }
        case RollKind::RuleMortalWounds: {
            const DiceExpr& amount = current_mortal_wounds(e, res).amount;
            info.dice = amount.num_dice;
            info.expression = to_string(amount);
            return;
        }
        case RollKind::RuleRoll:
            info.dice = 1;
            info.expression = "D6";
            info.need = std::get<RecordRollStep>(e.steps.at(res.step)).on;
            return;
        default:
            return;
    }
}

bool rule_casualties_pending(const GameState& state) {
    return state.flow.rule_running && state.flow.rule_running->wounded && state.flow.rule_running->mortal_rolled;
}

int rule_mortal_wounds_owed(const GameState& state) {
    return rule_casualties_pending(state) ? state.flow.rule_running->mortal_wounds : 0;
}

void resolve_rule_casualties(GameState& state, const std::vector<ModelId>& priority, Events& events) {
    RuleResolution& res = running(state);
    const bool psychic = current_mortal_wounds(effect_of(state, res.rule), res).psychic;
    const UnitId id = res.wounded.value();
    const int count = res.mortal_wounds;
    res.wounded.reset();
    res.mortal_wounds = 0;
    res.mortal_rolled = false;
    // 06.02 (D-013's casualty order); 22.03: a psychic ability's are psychic attacks.
    inflict_mortal_wounds_by_priority(state, *find_any_unit(state, id), count, priority, events, psychic);
}

std::optional<TriggeredRule> allocation_rule(const GameState& state, const Unit& target, ModelId model) {
    if (!records_in_play(state)) return std::nullopt;
    Trigger t;
    t.kind = RecordTrigger::AttackAllocated;
    t.unit = target.id;
    t.model = model;
    for (const TriggeredRule& r : triggered_rules(state, t)) {
        if (r.side == target.side && effect_of(state, r).zero_damage) return r;
    }
    return std::nullopt;
}

bool allocation_rule_possible(const GameState& state, const Unit& target) {
    if (!records_in_play(state)) return false;
    return std::any_of(target.models.begin(), target.models.end(),
                       [&](const Model& m) { return allocation_rule(state, target, m.id).has_value(); });
}

void open_allocation_window(GameState& state, UnitId target, ModelId model, std::size_t step) {
    const Unit& u = *state.find_unit(target);
    const std::optional<TriggeredRule> r = allocation_rule(state, u, model);
    if (!r) {
        state.flow.attack.value().current.value().allocations_answered = step + 1;
        return;
    }
    // Resilient Organism's "when an attack is allocated to this model": the target's player's window (05.04 Select
    // Model; own decision: only for an attack that inflicts damage, the only one the D of which matters).
    StratagemWindow w{WindowTiming::AttackAllocated, std::nullopt, target, step, {}, {}, {}};
    w.sides = {u.side};
    w.triggered = {*r};
    state.flow.window = std::move(w);
}

// ---- ChooseRuleOption and SelectRuleTargets (D-147 section 4) ----

std::vector<GameAction> legal_for(const GameState&, const decision::ChooseRuleOption& d) {
    std::vector<GameAction> out;
    for (std::uint32_t o = 0; o < d.options; ++o) out.push_back(action::ChooseRuleOption{o});
    return out;
}

std::vector<GameAction> legal_for(const GameState&, const decision::SelectRuleTargets& d) {
    std::vector<GameAction> out;
    const auto n = static_cast<std::size_t>(d.count);
    if (n == 1) {
        for (const UnitId u : d.candidates) out.push_back(action::SelectRuleTargets{{u}});
        return out;
    }
    if (d.candidates.size() <= 10) {
        for (std::vector<UnitId>& s : nonempty_subsets(d.candidates)) {
            if (s.size() == n) out.push_back(action::SelectRuleTargets{std::move(s)});
        }
        return out;
    }
    out.push_back(action::SelectRuleTargets{std::vector<UnitId>(d.candidates.begin(), d.candidates.begin() +
                                                                                          static_cast<std::ptrdiff_t>(n))});
    return out;
}

ValidationResult validate_details(const GameState& state, Side, const action::ChooseRuleOption& a) {
    const auto& d = std::get<decision::ChooseRuleOption>(state.pending->kind);
    if (a.option >= d.options) {
        return ValidationResult::failure("D-150: " + record_name(state, d.record) + " has " + std::to_string(d.options) +
                                         " options (0-" + std::to_string(d.options - 1) + "), not " +
                                         std::to_string(a.option));
    }
    return ValidationResult::success();
}

ValidationResult validate_details(const GameState& state, Side, const action::SelectRuleTargets& a) {
    const auto& d = std::get<decision::SelectRuleTargets>(state.pending->kind);
    const std::string name = record_name(state, d.record);
    if (a.units.size() != static_cast<std::size_t>(d.count)) {
        return ValidationResult::failure("D-150: " + name + " selects " + std::to_string(d.count) + " unit(s), not " +
                                         std::to_string(a.units.size()));
    }
    std::vector<UnitId> seen;
    for (const UnitId u : a.units) {
        if (!contains(d.candidates, u)) {
            return ValidationResult::failure("D-150: " + unit_label(u) + " can't be selected by " + name);
        }
        if (contains(seen, u)) return ValidationResult::failure("D-150: " + unit_label(u) + " is listed twice");
        seen.push_back(u);
    }
    return ValidationResult::success();
}

void apply_details(GameState& state, Side side, const action::ChooseRuleOption& a, DiceSource&, Events& events) {
    RuleResolution& res = running(state);
    if (ActiveRuleEffect* x = entry_of(state, res.rule)) x->option = a.option;  // its blocks hold from now
    events.push_back(event::RuleOptionChosen{record_name(state, res.rule.record), side, res.rule.unit, a.option,
                                             rule_option_label(state, res.rule.record, res.rule.effect, a.option)});
    next_step(res);
}

void apply_details(GameState& state, Side side, const action::SelectRuleTargets& a, DiceSource&, Events& events) {
    RuleResolution& res = running(state);
    const RecordSelect& sel = std::get<RecordSelect>(effect_of(state, res.rule).steps.at(res.step));
    res.selected = a.units;
    if (ActiveRuleEffect* x = entry_of(state, res.rule); x != nullptr && !sel.as.empty()) x->selected = a.units;
    events.push_back(event::RuleUnitsSelected{record_name(state, res.rule.record), side, sel.as, a.units});
    next_step(res);
}

}  // namespace wh40k::core::detail
