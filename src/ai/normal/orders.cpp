#include "normal/orders.hpp"

#include <algorithm>
#include <cstddef>
#include <string>
#include <vector>

#include "analysis/threat.hpp"
#include "core/engine/engine.hpp"
#include "core/model/keywords.hpp"
#include "core/rules/orders.hpp"
#include "core/rules/record_effects.hpp"
#include "core/state/flow.hpp"
#include "core/state/objectives.hpp"
#include "core/state/queries.hpp"
#include "core/state/triggered_rules.hpp"

namespace wh40k::ai::normal {

namespace {

using core::GameAction;
using core::GameState;

// What an Order's definition is for, by its blocks (D-232 section 5): each block adds to one aim.
struct Aims {
    double move = 0.0;
    double shoot = 0.0;
    double fight = 0.0;
    double defend = 0.0;
    double hold = 0.0;
};

void add_attacks(Aims& a, const core::RecordAttackFilter& f, double w) {
    if (f.against) {
        a.defend += w;
    } else if (f.type == core::WeaponKind::Ranged) {
        a.shoot += w;
    } else if (f.type == core::WeaponKind::Melee) {
        a.fight += w;
    } else {
        a.shoot += w / 2.0;
        a.fight += w / 2.0;
    }
}

Aims aims_of(const core::RecordEffect& d) {
    using V = core::ModifiedValue;
    Aims a;
    for (const core::RecordBlock& b : d.blocks) {
        if (const auto* m = std::get_if<core::RecordModify>(&b)) {
            switch (m->value) {
                case V::Move:
                case V::AdvanceRoll:
                case V::ChargeRoll: a.move += 1.0; break;
                case V::Toughness:
                case V::Save:
                case V::InvulnSave:
                case V::Wounds:
                case V::SaveRoll: a.defend += 1.0; break;
                case V::Leadership:
                case V::ObjectiveControl: a.hold += 1.0; break;
                case V::Skill:
                    if (m->skill == core::WeaponKind::Ranged) a.shoot += 1.0;
                    else if (m->skill == core::WeaponKind::Melee) a.fight += 1.0;
                    else add_attacks(a, m->attacks, 1.0);
                    break;
                default: add_attacks(a, m->attacks, 1.0); break;
            }
        } else if (const auto* g = std::get_if<core::RecordGrant>(&b)) {
            if (g->weapons == core::WeaponKind::Ranged) a.shoot += 1.0;
            else if (g->weapons == core::WeaponKind::Melee) a.fight += 1.0;
            else if (g->weapon_ability) add_attacks(a, g->attacks, 1.0);
            else a.defend += 0.5;  // a core ability (Stealth, Feel No Pain, ...)
        } else if (const auto* r = std::get_if<core::RecordReroll>(&b)) {
            if (r->roll == core::RecordRoll::Advance || r->roll == core::RecordRoll::Charge) a.move += 1.0;
            else if (r->roll == core::RecordRoll::Save) a.defend += 1.0;
            else if (r->roll == core::RecordRoll::BattleShock || r->roll == core::RecordRoll::Leadership) a.hold += 0.5;
            else add_attacks(a, r->attacks, 1.0);
        } else if (std::holds_alternative<core::RecordCover>(b)) {
            a.defend += 1.0;
        } else {
            a.shoot += 0.25;
            a.fight += 0.25;
            a.defend += 0.25;
        }
    }
    return a;
}

core::Side turn_of(const GameState& s) { return s.flow.turn_in_round == 0 ? s.first_turn : core::opponent(s.first_turn); }

// What the unit is about to do until the Order ends (D-232 section 5): its weights for each aim.
Aims needs_of(const GameState& s, const core::Unit& u) {
    Aims n;
    const bool own_turn = turn_of(s) == u.side;
    const core::Phase phase = core::phase_of(s.flow.stage);
    const bool before_moving = own_turn && (phase == core::Phase::Command || phase == core::Phase::Movement);
    n.defend = own_turn ? 0.3 : 1.0;
    if (core::is_engaged(s, u)) {
        n.fight = 1.0;
        n.defend = std::max(n.defend, 0.5);
    } else if (own_turn && phase != core::Phase::Fight) {
        const analysis::ThreatRanges t = analysis::threat_ranges(u, &s);
        float closest = -1.0f;
        for (const core::Unit& e : s.units) {
            if (e.side == u.side || core::is_destroyed(e)) continue;
            if (const std::optional<float> d = core::unit_distance(u, e); d && (closest < 0.0f || *d < closest)) closest = *d;
        }
        const bool phase_left_to_shoot = phase != core::Phase::Charge;
        const float reach = before_moving ? t.shooting_reach_mm() : t.max_range_mm;
        if (closest >= 0.0f && t.max_range_mm > 0.0f && closest <= reach && phase_left_to_shoot) {
            n.shoot = 1.0;
            if (before_moving && closest > t.max_range_mm) n.move = 0.5;
        } else if (before_moving) {
            n.move = 1.0;
            n.fight = 0.3;  // a charge after the move
        }
    }
    if (core::unit_within_range_of_objective(s, u)) n.hold = 0.5;
    return n;
}

double dot(const Aims& a, const Aims& n) {
    return a.move * n.move + a.shoot * n.shoot + a.fight * n.fight + a.defend * n.defend + a.hold * n.hold;
}

// The share of the unit's models an Order's definition benefits ("Only ASTRA MILITARUM models gain the benefit").
double benefiting(const core::RecordEffect& d, const core::Unit& u) {
    if (!d.models) return 1.0;
    int all = 0;
    int some = 0;
    for (const core::Model& m : u.models) {
        if (m.wounds_remaining <= 0) continue;
        ++all;
        if (core::record_model_matches(*d.models, u, m)) ++some;
    }
    return all == 0 ? 0.0 : static_cast<double>(some) / all;
}

// What the unit is worth: its points (or 10 a model where none are counted), as the move score's scale.
double worth_of(const core::Unit& u) {
    const double models = static_cast<double>(std::count_if(u.models.begin(), u.models.end(),
                                                            [](const core::Model& m) { return m.wounds_remaining > 0; }));
    return std::max(static_cast<double>(u.points), 10.0 * models);
}

double order_value(const GameState& s, const core::OrderRef& d, const core::Unit& u) {
    const core::RecordEffect& def = s.army_rules->records[d.record].effects[d.effect];
    return dot(aims_of(def), needs_of(s, u)) * benefiting(def, u) * worth_of(u);
}

const core::RecordIssueOrder* running_issue(const GameState& s) {
    if (!s.flow.rule_running || !s.army_rules) return nullptr;
    const core::RuleResolution& res = *s.flow.rule_running;
    const core::RecordEffect& e = s.army_rules->records[res.rule.record].effects[res.rule.effect];
    return res.step < e.steps.size() ? std::get_if<core::RecordIssueOrder>(&e.steps[res.step]) : nullptr;
}

bool issues_orders(const GameState& s, std::uint32_t record, std::uint32_t effect) {
    if (!s.army_rules || record >= s.army_rules->records.size()) return false;
    const core::RuleRecord& r = s.army_rules->records[record];
    if (!r.orders || effect >= r.effects.size()) return false;
    const auto& steps = r.effects[effect].steps;
    return std::any_of(steps.begin(), steps.end(),
                       [](const core::RecordStep& st) { return std::holds_alternative<core::RecordIssueOrder>(st); });
}

PolicyResult single(GameAction a, std::string reason) { return PolicyResult{std::move(a), std::move(reason), {}}; }

}  // namespace

double order_option_value(const GameState& state, std::uint32_t option) {
    const core::RecordIssueOrder* step = running_issue(state);
    if (step == nullptr) return 0.0;
    const core::RuleResolution& res = *state.flow.rule_running;
    const std::vector<core::OrderIssue> issues = core::order_issues(state, res, *step);
    if (option >= issues.size()) return 0.0;
    const core::OrderIssue& is = issues[option];
    const core::Unit* u = state.find_unit(is.unit);
    if (u == nullptr) return 0.0;
    const double gain = order_value(state, is.order, *u);
    // Renewing an Order that affects it already gains nothing.
    for (const std::string& name : core::unit_orders(state, *u)) {
        if (core::same_order(name, is.order.name)) return 0.0;
    }
    // The Orders it would end, unless in addition: with the unit's own Orders at the most it can have at once (OR1;
    // OR4's "orders_at_once"), the oldest beyond it, as the engine replaces them (Orders in addition never count).
    double lost = 0.0;
    if (!step->in_addition) {
        const core::ArmyRulesState& ar = *state.army_rules;
        std::vector<core::OrderRef> own;
        for (const core::ActiveRuleEffect& x : state.rule_effects) {
            if (core::is_order_entry(ar, x) && x.unit == std::optional<core::UnitId>(u->id) && x.side == u->side &&
                !x.in_addition) {
                own.push_back(core::OrderRef{x.record, x.effect, ar.records[x.record].effects[x.effect].order});
            }
        }
        int at_once = 1;
        for (const core::OrderBlockRef& b : core::order_blocks(state, *u, nullptr)) {
            if (b.block->kind == core::OrderBlockKind::AtOnce) at_once = std::max(at_once, b.block->count);
        }
        const auto ending = static_cast<std::ptrdiff_t>(own.size()) - at_once + 1;
        for (std::ptrdiff_t i = 0; i < ending; ++i) lost += order_value(state, own[static_cast<std::size_t>(i)], *u);
    }
    return gain - lost;
}

bool is_free_orders_answer(const GameState& state, const GameAction& answer) {
    if (!state.pending || !std::holds_alternative<core::decision::UseStratagems>(state.pending->kind)) return false;
    const auto* u = std::get_if<core::action::UseRule>(&answer);
    return u != nullptr && issues_orders(state, u->record, u->effect) &&
           state.army_rules->records[u->record].effects[u->effect].limit == core::RuleLimit::None;
}

std::optional<PolicyResult> decide_orders(const GameState& state, core::Side /*side*/, const std::vector<GameAction>& legal,
                                          const MoveWeights& weights) {
    if (weights.orders <= 0.0 || !state.pending || !state.army_rules || !core::orders_in_play(*state.army_rules)) {
        return std::nullopt;
    }
    const core::DecisionKind& kind = state.pending->kind;
    if (std::holds_alternative<core::decision::UseStratagems>(kind)) {
        // Every rule that issues Orders is used (an Order only helps; the chooser weighs one with a
        // use limit: is_free_orders_answer).
        for (const GameAction& a : legal) {
            const auto* u = std::get_if<core::action::UseRule>(&a);
            if (u != nullptr && issues_orders(state, u->record, u->effect)) {
                return single(a, core::record_name(state, u->record) + ": issue Orders (D-232)");
            }
        }
        return std::nullopt;
    }
    if (const auto* c = std::get_if<core::decision::ChooseRuleOption>(&kind); c != nullptr && running_issue(state) != nullptr) {
        // The Order that gains the most now; none when no Order gains anything (the last option).
        std::uint32_t best = c->options == 0 ? 0 : c->options - 1;
        double value = 0.0;
        for (std::uint32_t i = 0; i + 1 < c->options; ++i) {
            const double v = order_option_value(state, i);
            if (v > value + 1e-9) {
                value = v;
                best = i;
            }
        }
        const GameAction a = core::action::ChooseRuleOption{best};
        if (std::find(legal.begin(), legal.end(), a) == legal.end()) return std::nullopt;
        return single(a, core::record_name(state, c->record) + ": " +
                             core::rule_option_label(state, c->record, c->effect, best) + " (D-232)");
    }
    if (const auto* t = std::get_if<core::decision::SelectRuleTargets>(&kind);
        t != nullptr && t->or_none && running_issue(state) != nullptr) {
        // OR3: the Order is also issued to as many other units as it can be.
        const GameAction* most = nullptr;
        for (const GameAction& a : legal) {
            const auto* s = std::get_if<core::action::SelectRuleTargets>(&a);
            if (s != nullptr && (most == nullptr || s->units.size() > std::get<core::action::SelectRuleTargets>(*most).units.size())) {
                most = &a;
            }
        }
        if (most != nullptr) return single(*most, core::record_name(state, t->record) + ": the Order to every unit it can (D-232)");
    }
    return std::nullopt;
}

}  // namespace wh40k::ai::normal
