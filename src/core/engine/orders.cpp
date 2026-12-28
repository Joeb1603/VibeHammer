// M202 (D-232): Astra Militarum's Orders (Voice of Command): an Order made to affect a unit (OR1, OR4), an Order counted
// against its OFFICER's allowance (OR2, OR3), and the Orders a battle-shocked unit loses (OR1). The issue_order step's
// decisions are in triggered_rules.cpp; the queries are core/rules/orders.hpp.

#include <algorithm>
#include <string>
#include <utility>

#include "core/engine/internal.hpp"
#include "core/rules/orders.hpp"
#include "core/rules/record_effects.hpp"

namespace wh40k::core::detail {

namespace {

// OR4's blocks that hold for the unit an Order affects: the most Orders at once (Command Rod: 2), whether its Orders
// last for the battle (Independent Operatives) or past a battle-shock (Grim Determination), and the Orders that come
// with each one issued to it (Stalwart's Honours).
struct Lasting {
    int at_once = 1;
    bool battle = false;
    bool keep_on_battle_shock = false;
    std::vector<std::string> with;
};

Lasting lasting_of(const GameState& state, const Unit& unit) {
    Lasting out;
    for (const OrderBlockRef& b : order_blocks(state, unit, nullptr)) {
        switch (b.block->kind) {
            case OrderBlockKind::AtOnce: out.at_once = std::max(out.at_once, b.block->count); break;
            case OrderBlockKind::Lasting:
                out.battle = out.battle || b.block->battle;
                out.keep_on_battle_shock = out.keep_on_battle_shock || b.block->keep_on_battle_shock;
                break;
            case OrderBlockKind::With:
                if (std::none_of(out.with.begin(), out.with.end(),
                                 [&](const std::string& n) { return same_order(n, b.block->with); })) {
                    out.with.push_back(b.block->with);
                }
                break;
            default: break;
        }
    }
    return out;
}

bool entry_of_unit(const ArmyRulesState& ar, const ActiveRuleEffect& x, Side side, UnitId unit) {
    return is_order_entry(ar, x) && x.unit == std::optional<UnitId>(unit) && x.side == side;
}

const std::string& order_name(const ArmyRulesState& ar, const ActiveRuleEffect& x) {
    return ar.records[x.record].effects[x.effect].order;
}

// One Order made to affect `unit` (its entry): it renews the same Order; otherwise, unless `in_addition`, it replaces
// the unit's oldest Orders beyond its limit at once (OR1: "any Order subsequently issued to that unit replaces the
// current one"; OR4: "up to two different Orders at the same time").
void affect(GameState& state, Side side, const OrderRef& d, const Unit& unit, bool in_addition, const Lasting& l,
            Events& events) {
    const ArmyRulesState& ar = *state.army_rules;
    std::vector<ActiveRuleEffect>& fx = state.rule_effects;
    std::erase_if(fx, [&](const ActiveRuleEffect& x) {
        return entry_of_unit(ar, x, side, unit.id) && x.record == d.record && x.effect == d.effect;
    });
    if (!in_addition) {
        const auto counted = [&]() {
            return std::count_if(fx.begin(), fx.end(), [&](const ActiveRuleEffect& x) {
                return entry_of_unit(ar, x, side, unit.id) && !x.in_addition;
            });
        };
        while (counted() >= l.at_once) {
            const auto oldest = std::find_if(fx.begin(), fx.end(), [&](const ActiveRuleEffect& x) {
                return entry_of_unit(ar, x, side, unit.id) && !x.in_addition;
            });
            events.push_back(event::OrderEnded{side, unit.id, order_name(ar, *oldest), true});
            fx.erase(oldest);
        }
    }
    // OR1: "Until the start of your next Command phase"; OR4: "until the battle ends" (Independent Operatives).
    ActiveRuleEffect entry{d.record, d.effect, side, unit.id, {}, std::nullopt, {}, {},
                           l.battle ? RuleLifetime::Battle : RuleLifetime::UntilYourNextCommandPhase};
    entry.in_addition = in_addition;
    fx.push_back(std::move(entry));
}

}  // namespace

void make_order_active(GameState& state, Side side, const OrderRef& d, const std::vector<UnitId>& units, bool in_addition,
                       const std::string& rule, std::optional<UnitId> issuer, std::optional<ModelId> officer,
                       Events& events) {
    std::vector<UnitId> affected;
    for (const UnitId id : units) {
        const Unit* u = state.find_unit(id);
        if (u == nullptr) continue;
        const Lasting l = lasting_of(state, *u);
        affect(state, side, d, *u, in_addition, l, events);
        affected.push_back(id);
        // OR4: "when that unit is issued an Order, it is also affected by the Take Cover! Order" (in addition).
        for (const std::string& w : l.with) {
            if (same_order(w, d.name)) continue;
            if (const std::optional<OrderRef> x = find_order(*state.army_rules, side, w)) {
                affect(state, side, *x, *u, true, l, events);
                events.push_back(event::OrderIssued{rule, side, id, std::nullopt, x->name, {id}, true});
            }
        }
    }
    if (affected.empty()) return;
    events.push_back(event::OrderIssued{rule, side, issuer.value_or(affected.front()), officer, d.name, affected,
                                        in_addition});
}

void record_issued_order(GameState& state, Side side, const OrderIssue& issue, bool uncounted) {
    if (!issue.officer) return;  // a unit's own Order (Warrior Elite): no officer, no allowance
    const OrderCount c = order_count(state, issue, uncounted);
    // Each battle round's Orders count from none (OR2: "N Orders each battle round").
    std::erase_if(state.orders_issued, [&](const IssuedOrder& x) { return x.round != state.flow.battle_round; });
    IssuedOrder x;
    x.side = side;
    x.unit = issue.issuer;
    x.model = issue.officer;
    x.round = state.flow.battle_round;
    x.counted = c.allowance.has_value();
    if (c.allowance) x.allowance = *c.allowance;
    const Side turn = state.flow.turn_in_round == 0 ? state.first_turn : opponent(state.first_turn);
    x.command_phase = phase_of(state.flow.stage) == Phase::Command && turn == side;
    if (!c.spent.empty()) x.funded_by = c.spent.front();
    x.command_only = c.command_only;
    x.through = order_through(state, issue);  // M209 (D-239, F4)
    state.orders_issued.push_back(x);
    spend_order_blocks(state, side, issue.issuer, c.spent, false);
}

void spend_order_blocks(GameState& state, Side side, UnitId unit, const std::vector<RuleBlockRef>& blocks, bool next) {
    for (const RuleBlockRef& b : blocks) {
        const RecordEffect& e = state.army_rules->records[b.record].effects[b.effect];
        const RuleLimit limit = next ? RuleLimit::OncePerBattle : e.limit;
        if (limit == RuleLimit::None) continue;
        const RuleUse use{b.record, b.effect, side, unit, limit};
        if (std::find(state.rule_uses.begin(), state.rule_uses.end(), use) == state.rule_uses.end()) {
            state.rule_uses.push_back(use);
        }
    }
}

void renew_next_orders(GameState& state, const TriggeredRule& rule, const std::string& as) {
    const ArmyRulesState& ar = *state.army_rules;
    std::erase_if(state.rule_uses, [&](const RuleUse& u) {
        if (u.side != rule.side || u.unit != rule.unit || u.record >= ar.records.size() ||
            u.effect >= ar.records[u.record].effects.size()) {
            return false;
        }
        const RecordEffect& e = ar.records[u.record].effects[u.effect];
        return e.while_unit && e.while_unit->chosen_as == as &&
               std::any_of(e.blocks.begin(), e.blocks.end(), [](const RecordBlock& b) {
                   const auto* o = std::get_if<RecordOrders>(&b);
                   return o != nullptr && o->next;
               });
    });
}

void orders_after_battle_shock(GameState& state, const Unit& unit, Events& events) {
    if (!unit.battle_shocked || !state.army_rules || !orders_in_play(*state.army_rules)) return;
    const ArmyRulesState& ar = *state.army_rules;
    const bool any = std::any_of(state.rule_effects.begin(), state.rule_effects.end(), [&](const ActiveRuleEffect& x) {
        return entry_of_unit(ar, x, unit.side, unit.id);
    });
    // OR4: "Orders issued to this unit do not cease to affect this unit if it becomes Battle-shocked".
    if (!any || lasting_of(state, unit).keep_on_battle_shock) return;
    // OR1: "if a unit being affected by an Order becomes Battle-shocked, that Order ceases to affect that unit".
    for (const ActiveRuleEffect& x : state.rule_effects) {
        if (entry_of_unit(ar, x, unit.side, unit.id)) {
            events.push_back(event::OrderEnded{unit.side, unit.id, order_name(ar, x), false});
        }
    }
    std::erase_if(state.rule_effects, [&](const ActiveRuleEffect& x) { return entry_of_unit(ar, x, unit.side, unit.id); });
}

}  // namespace wh40k::core::detail
