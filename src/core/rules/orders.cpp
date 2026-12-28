#include "core/rules/orders.hpp"

#include <algorithm>
#include <cctype>
#include <utility>

#include "core/geometry/distance.hpp"
#include "core/geometry/oval.hpp"
#include "core/geometry/units.hpp"
#include "core/geometry/within_range.hpp"
#include "core/model/keywords.hpp"
#include "core/rules/record_effects.hpp"
#include "core/state/flow.hpp"
#include "core/state/queries.hpp"
#include "core/state/transports.hpp"

namespace wh40k::core {

namespace {

template <typename T>
bool contains_id(const std::vector<T>& v, const T& x) {
    return std::find(v.begin(), v.end(), x) != v.end();
}

bool listed_order(const std::vector<std::string>& names, std::string_view name) {
    return std::any_of(names.begin(), names.end(), [name](const std::string& n) { return same_order(n, name); });
}

Side turn_of(const GameState& s) { return s.flow.turn_in_round == 0 ? s.first_turn : opponent(s.first_turn); }

// "In your Command phase" (OR3's "command_phase" parts).
bool own_command_phase(const GameState& s, Side side) {
    return phase_of(s.flow.stage) == Phase::Command && turn_of(s) == side;
}

const RecordEffect& effect_at(const ArmyRulesState& ar, const RuleBlockRef& b) { return ar.records[b.record].effects[b.effect]; }

// A block whose effect has a limit (or a "next" block) is spent once used (its RuleUse, by the officer's unit).
bool block_spent(const GameState& s, const OrderBlockRef& b, Side side, UnitId unit) {
    const RecordEffect& e = effect_at(*s.army_rules, b.ref);
    if (!b.block->next && e.limit == RuleLimit::None) return false;
    return std::any_of(s.rule_uses.begin(), s.rule_uses.end(), [&](const RuleUse& u) {
        return u.record == b.ref.record && u.effect == b.ref.effect && u.side == side && u.unit == std::optional<UnitId>(unit);
    });
}

// An OFFICER model's Orders blocks that hold now (none spent; a "command_phase" one in its player's Command phase), and
// where it is: on the battlefield, or (OR3: "embarked") embarked within a TRANSPORT, its Orders measured from that
// TRANSPORT's models.
struct Officer {
    const Unit* unit = nullptr;
    const Model* model = nullptr;
    const Unit* transport = nullptr;  // embarked within it
    std::vector<OrderBlockRef> blocks;
    // Those of `blocks` that are its TRANSPORT's (an "embarked" range): spent by that TRANSPORT's unit.
    std::vector<RuleBlockRef> borrowed;
    // OR3: the Orders its spent once-per additions add this battle round: each use of an addition of N adds N (Codex on
    // PR 196: what one Order did not need is left for the next), those of "command_phase" ones apart.
    int funded = 0;
    int funded_command = 0;
};

std::vector<OrderBlockRef> live_blocks(const GameState& s, const Unit& u, const Model* m) {
    std::vector<OrderBlockRef> out = order_blocks(s, u, m);
    std::erase_if(out, [&](const OrderBlockRef& b) {
        return block_spent(s, b, u.side, u.id) || (b.block->command_phase && !own_command_phase(s, u.side));
    });
    return out;
}

// M209 (D-239, F4): another OFFICER model issued Orders through this TRANSPORT's "one_officer" range this Command phase.
bool other_officer_aboard_issued(const GameState& s, const Unit& transport, UnitId unit, ModelId model) {
    return std::any_of(s.orders_issued.begin(), s.orders_issued.end(), [&](const IssuedOrder& x) {
        return x.round == s.flow.battle_round && x.command_phase && x.through == std::optional<UnitId>(transport.id) &&
               !(x.unit == unit && x.model == std::optional<ModelId>(model));
    });
}

std::optional<Officer> officer_of(const GameState& s, UnitId unit_id, const Model& m) {
    Officer o;
    o.model = &m;
    o.unit = s.find_unit(unit_id);
    if (o.unit == nullptr) {
        const EmbarkedUnit* in = find_embarked(s, unit_id);
        if (in == nullptr) return std::nullopt;
        o.unit = &in->unit;
        o.transport = s.find_unit(in->transport);
        if (o.transport == nullptr) return std::nullopt;  // its TRANSPORT not on the battlefield
    }
    if (is_destroyed(*o.unit) || m.wounds_remaining <= 0) return std::nullopt;
    o.blocks = live_blocks(s, *o.unit, &m);
    for (const OrderBlockRef& b : order_blocks(s, *o.unit, &m)) {
        if (b.block->kind != OrderBlockKind::Count || effect_at(*s.army_rules, b.ref).limit == RuleLimit::None) continue;
        const int uses = static_cast<int>(std::count_if(s.orders_issued.begin(), s.orders_issued.end(), [&](const IssuedOrder& x) {
            return x.funded_by == std::optional<RuleBlockRef>(b.ref) && x.side == o.unit->side && x.unit == o.unit->id &&
                   x.model == std::optional<ModelId>(m.id) && x.round == s.flow.battle_round;
        }));
        const int added = uses * b.block->count;
        (b.block->command_phase ? o.funded_command : o.funded) += added;
    }
    if (o.transport != nullptr) {
        // An embarked OFFICER issues Orders only where a range block says so: its own ("embarked": VOX-RELAY) or its
        // TRANSPORT's (a TRANSPORT's "embarked" range: Mobile Command Vehicle).
        for (const OrderBlockRef& b : live_blocks(s, *o.transport, nullptr)) {
            if (b.block->kind != OrderBlockKind::Range || !b.block->embarked) continue;
            if (b.block->one_officer && other_officer_aboard_issued(s, *o.transport, unit_id, m.id)) continue;
            o.blocks.push_back(b);
            o.borrowed.push_back(b.ref);
        }
        const bool may = std::any_of(o.blocks.begin(), o.blocks.end(), [](const OrderBlockRef& b) {
            return b.block->kind == OrderBlockKind::Range && b.block->embarked;
        });
        if (!may) return std::nullopt;
    }
    return o;
}

std::vector<const OrderBlockRef*> blocks_of(const Officer& o, OrderBlockKind kind) {
    std::vector<const OrderBlockRef*> out;
    for (const OrderBlockRef& b : o.blocks) {
        if (b.block->kind == kind) out.push_back(&b);
    }
    return out;
}

// OR2: the Orders the officer has issued this battle round counted against allowance `a`.
int issued_against(const GameState& s, const Officer& o, const RuleBlockRef& a) {
    return static_cast<int>(std::count_if(s.orders_issued.begin(), s.orders_issued.end(), [&](const IssuedOrder& x) {
        return x.side == o.unit->side && x.unit == o.unit->id && x.model == std::optional<ModelId>(o.model->id) &&
               x.round == s.flow.battle_round && x.counted && x.allowance == a;
    }));
}

// OR2/OR3: the Orders counted against the officer's counted allowance `a` this battle round that use up its count and
// the "order_count"s that hold now: outside its player's Command phase not those that took a "command_phase"
// addition's Order there (IssuedOrder::command_only, decided as each was issued: OR3's "additional Order").
int issued_against_count(const GameState& s, const Officer& o, const RuleBlockRef& a) {
    const int issued = issued_against(s, o, a);
    if (own_command_phase(s, o.unit->side)) return issued;
    return issued - static_cast<int>(std::count_if(s.orders_issued.begin(), s.orders_issued.end(), [&](const IssuedOrder& x) {
               return x.command_only && x.side == o.unit->side && x.unit == o.unit->id &&
                      x.model == std::optional<ModelId>(o.model->id) && x.round == s.flow.battle_round && x.counted &&
                      x.allowance == a;
           }));
}

// OR3: the Orders the officer's spent once-per additions add now (in its player's Command phase, the "command_phase"
// ones' too).
int funded_now(const GameState& s, const Officer& o) {
    return o.funded + (own_command_phase(s, o.unit->side) ? o.funded_command : 0);
}

// OR3: the allowance the officer's "order_count"s add to: the number of Orders its datasheet gives ("as stated on their
// datasheet"), whatever allowance a detachment rule adds beside it (M207, D-237: Absolutist Principles' for an ABHUMAN
// unit, whose record comes first); without one, its first.
std::size_t counted_allowance(const GameState& s, const std::vector<const OrderBlockRef*>& allowances) {
    const auto own = std::find_if(allowances.begin(), allowances.end(), [&s](const OrderBlockRef* a) {
        return s.army_rules->records[a->ref.record].key.kind == RuleKind::DatasheetAbility;
    });
    return own == allowances.end() ? 0 : static_cast<std::size_t>(own - allowances.begin());
}

// OR3: the Orders the officer's "order_count"s add to that allowance: those that hold now, unspent, and the spent
// once-per ones' Orders this battle round.
int added_orders(const GameState& s, const Officer& o) {
    int n = funded_now(s, o);
    for (const OrderBlockRef* b : blocks_of(o, OrderBlockKind::Count)) n += b->block->count;
    return n;
}

int allowance_left(const GameState& s, const Officer& o, std::size_t index) {
    const std::vector<const OrderBlockRef*> as = blocks_of(o, OrderBlockKind::Allowance);
    const OrderBlockRef& a = *as.at(index);
    return a.block->count + (index == counted_allowance(s, as) ? added_orders(s, o) - issued_against_count(s, o, a.ref)
                                                                : -issued_against(s, o, a.ref));
}

// OR2/OR3: allowance `a` (with the officer's "order_eligible" blocks) lets it issue `order` to `u`.
bool allows(const GameState& s, const Officer& o, const RecordOrders& a, std::string_view order, const Unit& u) {
    const Side side = o.unit->side;
    bool order_ok = a.orders.empty() || listed_order(a.orders, order);
    bool unit_ok = a.units && record_unit_matches(s, *a.units, side, u);
    const std::vector<const OrderBlockRef*> es = blocks_of(o, OrderBlockKind::Eligible);
    // More units for every allowed Order and more Orders for every allowed unit, each widening the other's (Codex on
    // PR 196); those Orders to those units only as a pair.
    for (const OrderBlockRef* x : es) {
        const RecordOrders& e = *x->block;
        if (e.units && e.orders.empty() && record_unit_matches(s, *e.units, side, u)) unit_ok = true;
        if (!e.units && !e.orders.empty() && listed_order(e.orders, order)) order_ok = true;
    }
    if (order_ok && unit_ok) return true;
    return std::any_of(es.begin(), es.end(), [&](const OrderBlockRef* x) {
        const RecordOrders& e = *x->block;
        return e.units && !e.orders.empty() && record_unit_matches(s, *e.units, side, u) && listed_order(e.orders, order);
    });
}

// The officer can issue `order` to `u` now: an allowance allows it with Orders left (any, uncounted).
bool eligible(const GameState& s, const Officer& o, std::string_view order, const Unit& u, bool uncounted) {
    const std::vector<const OrderBlockRef*> as = blocks_of(o, OrderBlockKind::Allowance);
    for (std::size_t i = 0; i < as.size(); ++i) {
        if (allows(s, o, *as[i]->block, order, u) && (uncounted || allowance_left(s, o, i) > 0)) return true;
    }
    return false;
}

bool unit_within_of(const Unit& from, const Unit& u, float mm) {
    return std::any_of(from.models.begin(), from.models.end(), [&](const Model& f) {
        return std::any_of(u.models.begin(), u.models.end(),
                           [&](const Model& t) { return bases_within(pose_of(f), pose_of(t), mm); });
    });
}

// OR3: `u` is within a marker range's distance of one of the side's markers of its name.
bool near_order_marker(const GameState& s, const RecordOrders& r, Side side, const Unit& u) {
    if (r.marker.empty()) return false;
    const float near = inches_to_mm(static_cast<float>(r.range_in));
    return std::any_of(s.markers.begin(), s.markers.end(), [&](const RuleMarker& mk) {
        if (mk.side != side || !same_order(mk.name, r.marker)) return false;
        const BasePose pose{mk.position, Base{BaseShape::Round, mk.diameter_mm, 0.0f}, 0.0f};
        return std::any_of(u.models.begin(), u.models.end(),
                           [&](const Model& t) { return bases_within(pose, pose_of(t), near); });
    });
}

// OR2/OR3: `u` is within range of the officer: within 6" (or the longest "order_range"'s "in") of the officer model (an
// embarked one's TRANSPORT's models), or of a unit of a marker's or regardless range.
// M207 (D-237): `order`: a range of some Orders alone ("orders") counts only for those. A marker's range is every
// OFFICER's of its side, wherever the unit that set the marker up is ("While a friendly ... unit is within 6\" of that
// token, OFFICER units from your army can issue Orders to that ... unit as if ...": Vox-relay beacon).
bool in_range(const GameState& s, const Officer& o, const Unit& u, std::string_view order) {
    int in = 6;
    std::vector<const OrderBlockRef*> ranges = blocks_of(o, OrderBlockKind::Range);
    std::erase_if(ranges, [&](const OrderBlockRef* b) {
        return !b->block->orders.empty() && !listed_order(b->block->orders, order);
    });
    for (const OrderBlockRef* b : ranges) {
        if (b->block->marker.empty() && !b->block->regardless && !b->block->embarked) in = std::max(in, b->block->range_in);
    }
    const float mm = inches_to_mm(static_cast<float>(in));
    if (o.transport != nullptr) {
        if (unit_within_of(*o.transport, u, mm)) return true;
    } else if (std::any_of(u.models.begin(), u.models.end(),
                           [&](const Model& t) { return bases_within(pose_of(*o.model), pose_of(t), mm); })) {
        return true;
    }
    for (const OrderBlockRef* b : ranges) {
        const RecordOrders& r = *b->block;
        if (!r.units || !record_unit_matches(s, *r.units, o.unit->side, u)) continue;
        if (r.regardless || near_order_marker(s, r, o.unit->side, u)) return true;
    }
    if (s.markers.empty()) return false;
    const ArmyRulesState& ar = *s.army_rules;
    for (std::uint32_t ri = 0; ri < ar.records.size(); ++ri) {
        if (!ar.records[ri].orders || ar.records[ri].stratagem) continue;
        if (std::none_of(ar.attachments.begin(), ar.attachments.end(), [&](const RecordAttachment& a) {
                return a.record == ri && a.side == o.unit->side;
            })) {
            continue;
        }
        for (const RecordEffect& e : ar.records[ri].effects) {
            if (e.trigger || e.while_unit || e.when != RecordWhen::Always) continue;
            for (const RecordBlock& b : e.blocks) {
                const auto* r = std::get_if<RecordOrders>(&b);
                if (r != nullptr && r->kind == OrderBlockKind::Range && r->units &&
                    (r->orders.empty() || listed_order(r->orders, order)) &&
                    record_unit_matches(s, *r->units, o.unit->side, u) && near_order_marker(s, *r, o.unit->side, u)) {
                    return true;
                }
            }
        }
    }
    return false;
}

// OR1: the Order can be issued to `u` ("This Order can only be issued to ARMOURED SKIRMISHER units").
bool to_matches(const GameState& s, const OrderRef& d, Side side, const Unit& u) {
    const RecordEffect& e = s.army_rules->records[d.record].effects[d.effect];
    return !e.order_to || record_unit_matches(s, *e.order_to, side, u);
}

// OR1: a definition in a record attached to a unit (an enhancement's: Target Weak Spot) is issued only by that
// attachment's models; an army's (a detachment rule's) by every OFFICER of its side.
// side_orders keeps one definition per name, so another record of the side that defines the same Order (a copy of a
// shared rule on another datasheet) lets its own attachment's models issue it too.
bool defines_order(const ArmyRulesState& ar, std::uint32_t record, const OrderRef& d) {
    if (record == d.record) return true;
    if (record >= ar.records.size() || ar.records[record].stratagem) return false;
    const std::vector<RecordEffect>& fx = ar.records[record].effects;
    return std::any_of(fx.begin(), fx.end(), [&](const RecordEffect& e) { return !e.order.empty() && same_order(e.order, d.name); });
}

bool issuable_by(const ArmyRulesState& ar, const OrderRef& d, Side side, UnitId unit, ModelId model) {
    return std::any_of(ar.attachments.begin(), ar.attachments.end(), [&](const RecordAttachment& a) {
        return a.side == side && defines_order(ar, a.record, d) &&
               (!a.unit || (*a.unit == unit && (a.models.empty() || contains_id(a.models, model))));
    });
}

// A unit an Order can be issued to at all: its side's, on the battlefield, not destroyed or battle-shocked.
bool receives(const Unit& u, Side side) { return u.side == side && !is_destroyed(u) && !u.battle_shocked; }

// A unit on the battlefield or embarked (an OFFICER issues Orders from a TRANSPORT where a range block says so).
const Unit* unit_here(const GameState& s, UnitId id) {
    if (const Unit* u = s.find_unit(id)) return u;
    const EmbarkedUnit* in = find_embarked(s, id);
    return in != nullptr ? &in->unit : nullptr;
}

const Unit* issuing_unit(const GameState& s, const RuleResolution& res) {
    return res.rule.unit ? unit_here(s, *res.rule.unit) : nullptr;
}

const Model* model_in(const GameState& s, UnitId unit, ModelId id) {
    const Unit* u = unit_here(s, unit);
    return u != nullptr ? find_model(*u, id) : nullptr;
}

}  // namespace

bool same_order(std::string_view a, std::string_view b) {
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) {
               return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y));
           });
}

bool orders_in_play(const ArmyRulesState& rules) {
    return std::any_of(rules.records.begin(), rules.records.end(), [](const RuleRecord& r) { return r.orders; });
}

std::vector<OrderRef> side_orders(const ArmyRulesState& rules, Side side) {
    std::vector<OrderRef> out;
    for (std::uint32_t ri = 0; ri < rules.records.size(); ++ri) {
        const RuleRecord& r = rules.records[ri];
        if (!r.orders || r.stratagem) continue;
        const bool attached = std::any_of(rules.attachments.begin(), rules.attachments.end(),
                                          [&](const RecordAttachment& a) { return a.record == ri && a.side == side; });
        if (!attached) continue;
        for (std::uint32_t ei = 0; ei < r.effects.size(); ++ei) {
            const std::string& n = r.effects[ei].order;
            if (n.empty()) continue;
            if (std::none_of(out.begin(), out.end(), [&n](const OrderRef& x) { return same_order(x.name, n); })) {
                out.push_back(OrderRef{ri, ei, n});
            }
        }
    }
    return out;
}

std::optional<OrderRef> find_order(const ArmyRulesState& rules, Side side, std::string_view name) {
    for (OrderRef& d : side_orders(rules, side)) {
        if (same_order(d.name, name)) return d;
    }
    return std::nullopt;
}

bool is_order_entry(const ArmyRulesState& rules, const ActiveRuleEffect& x) {
    return x.record < rules.records.size() && x.effect < rules.records[x.record].effects.size() &&
           !rules.records[x.record].effects[x.effect].order.empty();
}

bool shares_orders(const GameState& state, UnitId unit) {
    if (!state.army_rules) return false;
    const ArmyRulesState& ar = *state.army_rules;
    return std::any_of(state.rule_effects.begin(), state.rule_effects.end(), [&](const ActiveRuleEffect& x) {
        if (x.unit != std::optional<UnitId>(unit) || x.record >= ar.records.size() ||
            x.effect >= ar.records[x.record].effects.size()) {
            return false;
        }
        const std::vector<RecordBlock>& bs = ar.records[x.record].effects[x.effect].blocks;
        return std::any_of(bs.begin(), bs.end(), [](const RecordBlock& b) {
            const auto* o = std::get_if<RecordOrders>(&b);
            return o != nullptr && o->kind == OrderBlockKind::Share;
        });
    });
}

namespace {

// A "share_orders" entry's record and effect for `unit` (a use of the stratagem that makes its units share their Orders).
std::vector<std::pair<std::uint32_t, std::uint32_t>> share_entries(const GameState& state, UnitId unit) {
    std::vector<std::pair<std::uint32_t, std::uint32_t>> out;
    const ArmyRulesState& ar = *state.army_rules;
    for (const ActiveRuleEffect& x : state.rule_effects) {
        if (x.unit != std::optional<UnitId>(unit) || x.record >= ar.records.size() ||
            x.effect >= ar.records[x.record].effects.size()) {
            continue;
        }
        const std::vector<RecordBlock>& bs = ar.records[x.record].effects[x.effect].blocks;
        if (std::any_of(bs.begin(), bs.end(), [](const RecordBlock& b) {
                const auto* o = std::get_if<RecordOrders>(&b);
                return o != nullptr && o->kind == OrderBlockKind::Share;
            })) {
            out.emplace_back(x.record, x.effect);
        }
    }
    return out;
}

}  // namespace

bool orders_shared(const GameState& state, UnitId a, UnitId b) {
    if (!state.army_rules || a == b) return false;
    const auto as = share_entries(state, a);
    if (as.empty()) return false;
    const auto bs = share_entries(state, b);
    return std::any_of(as.begin(), as.end(), [&bs](const auto& x) { return std::find(bs.begin(), bs.end(), x) != bs.end(); });
}

std::vector<std::string> unit_orders(const GameState& state, const Unit& unit) {
    std::vector<std::string> out;
    if (!state.army_rules) return out;
    const ArmyRulesState& ar = *state.army_rules;
    const auto add = [&](const ActiveRuleEffect& x) {
        const std::string& n = ar.records[x.record].effects[x.effect].order;
        if (!listed_order(out, n)) out.push_back(n);
    };
    for (const ActiveRuleEffect& x : state.rule_effects) {
        if (is_order_entry(ar, x) && x.unit == std::optional<UnitId>(unit.id) && x.side == unit.side) add(x);
    }
    // OR1: a Battle-shocked unit is affected by no Order another unit shares with it (as for_each_plain_effect).
    if (!unit.battle_shocked && shares_orders(state, unit.id)) {
        for (const ActiveRuleEffect& x : state.rule_effects) {
            if (is_order_entry(ar, x) && x.unit && *x.unit != unit.id && x.side == unit.side &&
                orders_shared(state, unit.id, *x.unit)) {
                add(x);
            }
        }
    }
    return out;
}

bool affected_by_order(const GameState& state, const Unit& unit, const std::string* name) {
    const std::vector<std::string> orders = unit_orders(state, unit);
    return name == nullptr ? !orders.empty() : listed_order(orders, *name);
}

std::vector<OrderIssue> order_issues(const GameState& state, const RuleResolution& res, const RecordIssueOrder& step) {
    std::vector<OrderIssue> out;
    if (!state.army_rules || !orders_in_play(*state.army_rules) || res.order_unit) return out;
    if (step.up_to > 0 && res.orders_issued >= step.up_to) return out;
    const ArmyRulesState& ar = *state.army_rules;
    const Side side = res.rule.side;
    const std::vector<OrderRef> defs = side_orders(ar, side);
    const Unit* own = issuing_unit(state, res);
    if (own == nullptr || is_destroyed(*own)) return out;
    if (step.by_unit) {
        // OR4: "you can select one Order to affect this unit" (Warrior Elite): every Order of its side, no officer.
        if (state.find_unit(own->id) == nullptr || !receives(*own, side)) return out;
        for (const OrderRef& d : defs) {
            // M207 (D-237, own decision): not an enhancement's Order, which its bearer alone selects ("Each time you
            // select an Order for the bearer to issue, you can select the Order below").
            if (ar.records[d.record].key.kind == RuleKind::Enhancement) continue;
            if (to_matches(state, d, side, *own)) out.push_back(OrderIssue{std::nullopt, own->id, d, own->id});
        }
        return out;
    }
    for (const Model& m : own->models) {
        if (!res.rule.models.empty() && !contains_id(res.rule.models, m.id)) continue;
        const std::optional<Officer> o = officer_of(state, own->id, m);
        if (!o || blocks_of(*o, OrderBlockKind::Allowance).empty()) continue;
        for (const OrderRef& d : defs) {
            if (!issuable_by(ar, d, side, own->id, m.id)) continue;
            const auto consider = [&](const Unit& u) {
                if (!receives(u, side) || !to_matches(state, d, side, u)) return;
                if (!step.to_trigger && !in_range(state, *o, u, d.name)) return;
                if (!eligible(state, *o, d.name, u, step.uncounted)) return;
                out.push_back(OrderIssue{m.id, own->id, d, u.id});
            };
            if (step.to_trigger) {
                // OR3: "issue 1 Order to that REGIMENT unit" (Mechanised Spearhead): the unit the trigger is about.
                const Unit* u = res.rule.about ? state.find_unit(*res.rule.about) : nullptr;
                if (u != nullptr) consider(*u);
            } else {
                for (const Unit& u : state.units) consider(u);
            }
        }
    }
    return out;
}

std::optional<OrderAlso> order_also(const GameState& state, const RuleResolution& res) {
    if (!state.army_rules || !res.order_unit || !res.order_officer || !res.rule.unit) return std::nullopt;
    const Unit* first = state.find_unit(*res.order_unit);
    const Unit* own = issuing_unit(state, res);
    const Model* m = own != nullptr ? find_model(*own, *res.order_officer) : nullptr;
    if (first == nullptr || m == nullptr || own == nullptr) return std::nullopt;
    const std::optional<Officer> o = officer_of(state, own->id, *m);
    if (!o) return std::nullopt;
    const Side side = res.rule.side;
    const std::optional<OrderRef> d = find_order(*state.army_rules, side, res.order);
    if (!d) return std::nullopt;
    for (const OrderBlockRef* b : blocks_of(*o, OrderBlockKind::Also)) {
        const RecordOrderAlso& a = b->block->also;
        if (contains_id(res.order_also_done, b->ref)) continue;  // resolved for this Order already
        if (a.own_unit && first->id != own->id) continue;
        if (a.if_to && !record_unit_matches(state, *a.if_to, side, *first)) continue;
        if (!a.orders.empty() && !listed_order(a.orders, res.order)) continue;
        if (a.first_in_phase) {
            // "if this is the first Order issued by a unit from your army this Command phase": only the one just issued.
            const auto here = std::count_if(state.orders_issued.begin(), state.orders_issued.end(), [&](const IssuedOrder& x) {
                return x.side == side && x.round == state.flow.battle_round && x.command_phase;
            });
            if (!own_command_phase(state, side) || here != 1) continue;
        }
        RecordUnitFilter keywords = a.units;
        keywords.within_in = 0;
        const float near = inches_to_mm(static_cast<float>(a.units.within_in));
        OrderAlso out;
        out.block = b->ref;
        out.every = a.every;
        for (const Unit& u : state.units) {
            if (u.id == first->id || contains_id(res.order_also_units, u.id) || !receives(u, side) ||
                !to_matches(state, *d, side, u)) {
                continue;
            }
            if (!record_unit_matches(state, keywords, side, u)) continue;
            if (a.units.within_in != 0 && !unit_within_of(*first, u, near)) continue;
            if (!a.regardless && !in_range(state, *o, u, res.order)) continue;
            // "eligible": one its allowances name (an also unit is not counted: it is the same Order)
            // (M207, D-237: or every unit the rule names: Exemplary Officer).
            if (!a.any_unit && !eligible(state, *o, res.order, u, true)) continue;
            out.candidates.push_back(u.id);
        }
        if (out.candidates.empty()) continue;
        out.up_to = a.any || a.every ? static_cast<int>(out.candidates.size())
                                     : std::min(a.up_to, static_cast<int>(out.candidates.size()));
        return out;
    }
    return std::nullopt;
}

OrderCount order_count(const GameState& state, const OrderIssue& issue, bool uncounted) {
    OrderCount out;
    if (uncounted || !issue.officer || !state.army_rules) return out;
    const Model* m = model_in(state, issue.issuer, *issue.officer);
    const Unit* u = state.find_unit(issue.unit);
    if (m == nullptr || u == nullptr) return out;
    const std::optional<Officer> o = officer_of(state, issue.issuer, *m);
    if (!o) return out;
    const std::vector<const OrderBlockRef*> as = blocks_of(*o, OrderBlockKind::Allowance);
    for (std::size_t i = 0; i < as.size(); ++i) {
        if (!allows(state, *o, *as[i]->block, issue.order.name, *u) || allowance_left(state, *o, i) <= 0) continue;
        out.allowance = as[i]->ref;
        if (i == counted_allowance(state, as)) {
            // The count without the unspent once-per additions (with what the spent ones add this battle round): none
            // left there, so one of them is spent, a "command_phase" one first (it adds nothing later).
            const int used = issued_against_count(state, *o, as[i]->ref);
            int base = as[i]->block->count + funded_now(state, *o) - used;
            int every_phase = as[i]->block->count + o->funded;  // what holds outside the Command phase too
            std::vector<const OrderBlockRef*> limited;
            for (const OrderBlockRef* b : blocks_of(*o, OrderBlockKind::Count)) {
                if (effect_at(*state.army_rules, b->ref).limit == RuleLimit::None) {
                    base += b->block->count;
                    if (!b->block->command_phase) every_phase += b->block->count;
                } else {
                    limited.push_back(b);
                }
            }
            std::stable_partition(limited.begin(), limited.end(),
                                  [](const OrderBlockRef* b) { return b->block->command_phase; });
            if (base <= 0 && !limited.empty()) {
                out.spent.push_back(limited.front()->ref);
                if (!limited.front()->block->command_phase) every_phase += limited.front()->block->count;
            }
            if (own_command_phase(state, o->unit->side)) {
                // OR3: issued in its player's Command phase beyond what holds in every phase: it takes a
                // "command_phase" addition's Order, so it no longer counts once that phase is over (Codex on PR 196).
                const int other = used - static_cast<int>(std::count_if(state.orders_issued.begin(), state.orders_issued.end(), [&](const IssuedOrder& x) {
                                      return x.command_only && x.side == o->unit->side && x.unit == o->unit->id &&
                                             x.model == std::optional<ModelId>(o->model->id) &&
                                             x.round == state.flow.battle_round && x.counted && x.allowance == as[i]->ref;
                                  }));
                out.command_only = other >= every_phase;
            }
        }
        return out;
    }
    return out;
}

std::optional<UnitId> order_through(const GameState& state, const OrderIssue& issue) {
    if (!issue.officer || !state.army_rules) return std::nullopt;
    const Model* m = model_in(state, issue.issuer, *issue.officer);
    if (m == nullptr) return std::nullopt;
    const std::optional<Officer> o = officer_of(state, issue.issuer, *m);
    if (!o || o->transport == nullptr) return std::nullopt;
    bool one = false;
    for (const OrderBlockRef* b : blocks_of(*o, OrderBlockKind::Range)) {
        if (!b->block->embarked) continue;
        if (!b->block->one_officer) return std::nullopt;  // it issues Orders from there anyway (VOX-RELAY)
        one = true;
    }
    return one ? std::optional<UnitId>(o->transport->id) : std::nullopt;
}

std::vector<NextOrderBlock> next_order_blocks(const GameState& state, UnitId unit, ModelId officer) {
    std::vector<NextOrderBlock> out;
    const Model* m = model_in(state, unit, officer);
    if (m == nullptr || !state.army_rules) return out;
    const std::optional<Officer> o = officer_of(state, unit, *m);
    if (!o) return out;
    for (const OrderBlockRef& b : o->blocks) {
        if (!b.block->next) continue;
        // A TRANSPORT's block is spent by its own unit, as live_blocks reads it (Codex on PR 196).
        out.push_back(NextOrderBlock{contains_id(o->borrowed, b.ref) ? o->transport->id : unit, b.ref});
    }
    return out;
}

int orders_left(const GameState& state, const Unit& unit, const Model& officer) {
    if (!state.army_rules || !orders_in_play(*state.army_rules)) return 0;
    const std::optional<Officer> o = officer_of(state, unit.id, officer);
    if (!o) return 0;
    int n = 0;
    const std::size_t count = blocks_of(*o, OrderBlockKind::Allowance).size();
    for (std::size_t i = 0; i < count; ++i) n += std::max(0, allowance_left(state, *o, i));
    return n;
}

bool can_issue_orders(const GameState& state, const Unit& unit, const Model& officer) {
    if (!state.army_rules || !orders_in_play(*state.army_rules)) return false;
    const std::optional<Officer> o = officer_of(state, unit.id, officer);
    return o && !blocks_of(*o, OrderBlockKind::Allowance).empty();
}

}  // namespace wh40k::core
