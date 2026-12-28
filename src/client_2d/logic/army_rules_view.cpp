#include "army_rules_view.hpp"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <string>
#include <vector>

#include "action_text.hpp"
#include "core/engine/engine.hpp"
#include "core/geometry/distance.hpp"
#include "core/geometry/units.hpp"
#include "core/rules/characteristics.hpp"
#include "core/rules/orders.hpp"
#include "core/rules/record_effects.hpp"
#include "core/rules/record_stratagems.hpp"
#include "core/state/queries.hpp"
#include "unit_style.hpp"

namespace wh40k::client {

namespace {

using MV = core::ModifiedValue;

bool is_record(const core::Modifier& m) { return m.source.record.has_value(); }

std::string amount_text(const core::Modifier& m) {
    return m.amount.is_fixed() ? std::to_string(m.amount.fixed_value()) : core::to_string(m.amount);
}

// The characteristic's or roll's short name.
std::string value_name(MV v) {
    switch (v) {
        case MV::Move: return "M";
        case MV::Toughness: return "T";
        case MV::Save: return "Sv";
        case MV::InvulnSave: return "InSv";
        case MV::Wounds: return "W";
        case MV::Leadership: return "Ld";
        case MV::ObjectiveControl: return "OC";
        case MV::Range: return "Range";
        case MV::Attacks: return "A";
        case MV::Skill: return "BS/WS";
        case MV::Strength: return "S";
        case MV::ArmourPenetration: return "AP";
        case MV::Damage: return "D";
        case MV::HitRoll: return "to hit";
        case MV::WoundRoll: return "to wound";
        case MV::SaveRoll: return "to the save roll";
        case MV::AdvanceRoll: return "to the Advance roll";
        case MV::ChargeRoll: return "to the Charge roll";
        case MV::BattleShockRoll: return "to the Battle-shock test";
        default: return core::to_string(v);
    }
}

// The lower-is-better values (02.02.01: improved by subtracting).
bool lower_is_better(MV v) {
    return v == MV::Skill || v == MV::Save || v == MV::InvulnSave || v == MV::Leadership ||
           v == MV::ArmourPenetration;
}

void add_lines(std::vector<EffectLine>& out, std::vector<EffectLine> lines) {
    for (EffectLine& l : lines) {
        if (std::find(out.begin(), out.end(), l) == out.end()) out.push_back(std::move(l));
    }
}

std::string roll_rule_words(const core::GameState& state, const core::RuleBlockRef& ref) {
    const core::RecordBlock& b = core::record_block(state, ref);
    if (const auto* r = std::get_if<core::RecordReroll>(&b)) {
        const std::string roll(core::to_string(r->roll));
        if (r->dice == core::RecordDice::Ones) return "re-roll a " + roll + " roll of 1";
        if (r->dice == core::RecordDice::One) return "re-roll one die of a " + roll + " roll";
        return "re-roll the " + roll + " roll";
    }
    if (const auto* x = std::get_if<core::RecordSetRoll>(&b)) {
        return "set one die of a " + std::string(core::to_string(x->roll)) + " roll to " + std::to_string(x->value);
    }
    return "a roll rule";
}

bool roll_rule_is(const core::GameState& state, const core::RuleBlockRef& ref, core::RecordRoll roll) {
    const core::RecordBlock& b = core::record_block(state, ref);
    if (const auto* r = std::get_if<core::RecordReroll>(&b)) return r->roll == roll;
    if (const auto* x = std::get_if<core::RecordSetRoll>(&b)) return x->roll == roll;
    return false;
}

// The records' modifiers of characteristic `v` of the target's first model.
std::vector<EffectLine> target_lines(const core::GameState& state, core::UnitId target, MV v) {
    const core::Unit* u = state.find_unit(target);
    if (u == nullptr || u->models.empty()) return {};
    const core::Model& m = u->models.front();
    core::Modified value;
    if (v == MV::Toughness) value = core::model_toughness(state, *u, m);
    if (v == MV::Save) {
        if (!m.characteristics.save) return {};
        value = core::model_save(state, *u, m);
    }
    if (v == MV::InvulnSave) {
        if (!m.characteristics.invuln_save) return {};
        value = core::model_invuln_save(state, *u, m);
    }
    std::vector<EffectLine> out;
    for (const core::Modifier& mod : value.applied) {
        if (!is_record(mod)) continue;
        out.push_back(EffectLine{modifier_source_name(state, mod.source) + ": the target's " + modifier_words(v, mod),
                                 EffectKind::Active});
    }
    return out;
}

}  // namespace

std::string modifier_source_name(const core::GameState& state, const core::ModifierSource& source) {
    if (source.record) return core::record_name(state, *source.record);
    if (source.core) return core::to_string(*source.core) + " (" + core::rule_number(*source.core) + ")";
    return "a rule";
}

std::string modifier_words(core::ModifiedValue value, const core::Modifier& m) {
    const std::string name = value_name(value);
    const std::string n = amount_text(m);
    const bool roll = core::is_roll(value);
    switch (m.op) {
        case core::ModifierOp::Set: return (roll ? "the roll " + name : name) + " set to " + n;
        case core::ModifierOp::Multiply: return name + " x" + n;
        case core::ModifierOp::Divide: return name + " halved" + (n == "2" ? std::string() : " (/" + n + ")");
        case core::ModifierOp::Add:
        case core::ModifierOp::Subtract: break;
    }
    const bool plus = m.op == core::ModifierOp::Add;
    if (roll) return std::string(plus ? "+" : "-") + n + " " + name;
    if (lower_is_better(value)) {
        return name + (core::improves(value, m) ? " improved by " : " worsened by ") + n;
    }
    return name + (plus ? " +" : " -") + n;
}

std::vector<EffectLine> record_modifier_lines(const core::GameState& state, core::ModifiedValue value,
                                              std::span<const core::Modifier> modifiers) {
    std::vector<EffectLine> out;
    for (const core::Modifier& m : modifiers) {
        if (!is_record(m)) continue;
        out.push_back(EffectLine{modifier_source_name(state, m.source) + ": " + modifier_words(value, m),
                                 EffectKind::Active});
    }
    return out;
}

std::vector<EffectLine> attack_record_lines(const core::GameState& state, const core::AttackValues& v,
                                            core::UnitId target, AttackRoll roll) {
    if (!core::records_in_play(state)) return {};
    std::vector<EffectLine> out;
    const bool all = roll == AttackRoll::All;
    if (all || roll == AttackRoll::Hit) {
        if (v.skill) add_lines(out, record_modifier_lines(state, MV::Skill, v.skill->applied));
        add_lines(out, record_modifier_lines(state, MV::HitRoll, v.hit.applied));
        if (v.critical_hit_on != 6) {
            out.push_back(EffectLine{"An army rule: an unmodified hit roll of " + std::to_string(v.critical_hit_on) +
                                         "+ is a critical hit",
                                     EffectKind::Active});
        }
        if (v.critical_hit_on_success != 6) {
            out.push_back(EffectLine{"An army rule: a successful unmodified hit roll of " +
                                         std::to_string(v.critical_hit_on_success) + "+ is a critical hit",
                                     EffectKind::Active});
        }
        if (v.precision_on_critical_hit) {
            out.push_back(EffectLine{"An army rule: a critical hit against a CHARACTER unit has [PRECISION] (app 05.03.02)",
                                     EffectKind::Active});
        }
    }
    if (all || roll == AttackRoll::Wound) {
        add_lines(out, record_modifier_lines(state, MV::Strength, v.strength.applied));
        add_lines(out, record_modifier_lines(state, MV::WoundRoll, v.wound.applied));
        if (v.critical_wound_on_success != 6) {
            out.push_back(EffectLine{"An army rule: a successful unmodified wound roll of " +
                                         std::to_string(v.critical_wound_on_success) + "+ is a critical wound",
                                     EffectKind::Active});
        }
        add_lines(out, target_lines(state, target, MV::Toughness));
    }
    if (all || roll == AttackRoll::Save) {
        add_lines(out, record_modifier_lines(state, MV::ArmourPenetration, v.armour_penetration.applied));
        add_lines(out, target_lines(state, target, MV::Save));
        add_lines(out, target_lines(state, target, MV::InvulnSave));
    }
    if (all || roll == AttackRoll::Damage) {
        add_lines(out, record_modifier_lines(state, MV::Damage, v.damage.applied));
    }
    // The records' re-rolls and roll changes of these rolls (D-149), by name.
    for (const core::RuleBlockRef& ref : v.roll_rules) {
        const bool shown = all || (roll == AttackRoll::Hit && roll_rule_is(state, ref, core::RecordRoll::Hit)) ||
                           (roll == AttackRoll::Wound && roll_rule_is(state, ref, core::RecordRoll::Wound)) ||
                           (roll == AttackRoll::Damage && roll_rule_is(state, ref, core::RecordRoll::Damage));
        if (!shown) continue;
        const std::string text = core::record_name(state, ref.record) + ": can " + roll_rule_words(state, ref) +
                                 (core::roll_rule_optional(state, ref) ? " (optional)" : "");
        add_lines(out, {EffectLine{text, EffectKind::Active}});
    }
    return out;
}

std::vector<EffectLine> selection_record_lines(const core::GameState& state, const core::WeaponSelection& selection,
                                               const core::AttackContext& context, AttackRoll roll,
                                               const core::AttackProfile* expected) {
    if (!core::records_in_play(state)) return {};
    const core::Model* m = core::find_model(state, selection.attacker);
    if (m == nullptr || state.find_unit(selection.target) == nullptr) return {};
    if (selection.weapon_index >= m->weapons.size() ||
        selection.profile_index >= m->weapons[selection.weapon_index].profiles.size()) {
        return {};
    }
    const core::AttackValues values = core::selection_attack_values(state, selection, context);
    if (expected != nullptr && !(core::to_attack_profile(values) == *expected)) return {};
    return attack_record_lines(state, values, selection.target, roll);
}

std::vector<EffectLine> charge_record_lines(const core::GameState& state, core::UnitId unit,
                                            const std::vector<core::UnitId>& targets) {
    if (!core::records_in_play(state)) return {};
    const core::Unit* u = state.find_unit(unit);
    if (u == nullptr) return {};
    std::vector<EffectLine> out;
    for (const core::Modifier& m : core::record_charge_modifiers(state, *u, targets)) {
        add_lines(out, {EffectLine{modifier_source_name(state, m.source) + ": " + modifier_words(MV::ChargeRoll, m) +
                                       " for these charge targets (11.04)",
                                   EffectKind::Active}});
    }
    return out;
}

std::vector<EffectLine> battle_shock_record_lines(const core::GameState& state, core::UnitId unit, bool battle_shock) {
    if (!core::records_in_play(state)) return {};
    const core::Unit* u = state.find_unit(unit);
    if (u == nullptr) return {};
    std::vector<EffectLine> out;
    for (const std::uint32_t r : battle_shock ? core::battle_shock_dice_records(state, *u) : std::vector<std::uint32_t>{}) {
        out.push_back(EffectLine{core::record_name(state, r) + ": the test rolls 3D6", EffectKind::Active});
    }
    for (const core::Model& m : u->models) {
        if (!m.characteristics.leadership) continue;
        add_lines(out, record_modifier_lines(state, MV::Leadership, core::model_leadership(state, *u, m).applied));
    }
    return out;
}

// ---- Combat Doctrines and psychic levels (M182a, D-201) ----

std::string doctrine_title(const std::string& name) {
    std::string t = name;
    if (!t.empty()) t[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(t[0])));
    return t + " Doctrine";
}

namespace {

// The rule_effects entry that makes the doctrine `name` active for `unit` (D-180: an entry of a definition of that name
// with the unit as its subject); nullptr where none does (a doctrine always active for it, "doctrine_active").
const core::ActiveRuleEffect* doctrine_entry(const core::GameState& state, const core::Unit& unit,
                                             const std::string& name) {
    const core::ArmyRulesState& ar = *state.army_rules;
    for (const core::ActiveRuleEffect& x : state.rule_effects) {
        if (x.side != unit.side || x.unit != std::optional(unit.id) || x.record >= ar.records.size() ||
            x.effect >= ar.records[x.record].effects.size()) {
            continue;
        }
        if (ar.records[x.record].effects[x.effect].doctrine == name) return &x;
    }
    return nullptr;
}

// A psychic ability's name without BSData's wrapping: "[Psychic Abilities] - Veil of Time (Psychic Level 1)" ->
// "Veil of Time" (the level is shown beside it).
std::string psychic_ability_name(std::string name) {
    if (!name.empty() && name.front() == '[') {
        if (const std::size_t dash = name.find("] - "); dash != std::string::npos) name = name.substr(dash + 4);
    }
    if (const std::size_t lvl = name.rfind(" (Psychic Level"); lvl != std::string::npos && name.back() == ')') {
        name.erase(lvl);
    }
    return name;
}

bool is_doctrine_definition(const core::GameState& state, std::uint32_t record, std::uint32_t effect) {
    return state.army_rules && record < state.army_rules->records.size() &&
           effect < state.army_rules->records[record].effects.size() &&
           !state.army_rules->records[record].effects[effect].doctrine.empty();
}

// M211b (D-244): an Order's definition (D-232, OR1).
bool is_order_definition(const core::GameState& state, std::uint32_t record, std::uint32_t effect) {
    return state.army_rules && record < state.army_rules->records.size() &&
           effect < state.army_rules->records[record].effects.size() &&
           !state.army_rules->records[record].effects[effect].order.empty();
}

std::string orders_left_words(int n) { return std::to_string(n) + (n == 1 ? " Order left" : " Orders left"); }

}  // namespace

std::vector<std::string> unit_doctrine_lines(const core::GameState& state, const core::Unit& unit) {
    std::vector<std::string> out;
    if (!core::records_in_play(state)) return out;
    for (const std::string& name : core::active_doctrines(state, unit)) {
        std::string line = doctrine_title(name) + " active";
        std::string effect;
        if (const core::ActiveRuleEffect* entry = doctrine_entry(state, unit, name); entry != nullptr) {
            line += " " + lifetime_text(entry->until);
            if (entry->in_addition) line += ", in addition to any other";
            effect = rule_card(state, entry->record, entry->effect).effect;
        } else {
            line += " (always, by its rules)";
            if (const std::optional<core::DoctrineRef> d = core::find_doctrine(*state.army_rules, unit.side, name)) {
                effect = rule_card(state, d->record, d->effect).effect;
            }
        }
        out.push_back(line + (effect.empty() ? std::string() : ": " + effect));
    }
    return out;
}

std::vector<std::string> unit_psychic_lines(const core::GameState& state, const core::Unit& unit) {
    std::vector<std::string> out;
    if (!core::records_in_play(state)) return out;
    const core::PsykerLevel level = core::psyker_level(state, unit);
    if (level.level > 0) {
        std::string line = "Psyker level " + std::to_string(level.level);
        if (level.limited) {
            line += ": " + std::to_string(unit.psychic_levels) + " of " + std::to_string(level.level) +
                    " psychic levels used this battle round";
        }
        out.push_back(line);
    }
    // Its psychic abilities: the records attached to its models whose effects are psychic abilities (D-187, PS1), while
    // one of those models is still in the unit (19.04: a destroyed Leader's abilities end; core's any_source_in).
    std::vector<std::string> abilities;
    const core::ArmyRulesState& ar = *state.army_rules;
    for (const core::RecordAttachment& a : ar.attachments) {
        if (a.side != unit.side || a.unit != std::optional(unit.id) || a.record >= ar.records.size()) continue;
        const bool source_in = a.models.empty() || std::any_of(unit.models.begin(), unit.models.end(), [&a](const core::Model& m) {
                                   return std::find(a.models.begin(), a.models.end(), m.id) != a.models.end();
                               });
        if (!source_in) continue;
        for (const core::RecordEffect& e : ar.records[a.record].effects) {
            if (e.psychic_level <= 0) continue;
            const std::string item =
                psychic_ability_name(core::record_name(state, a.record)) + " (level " + std::to_string(e.psychic_level) + ")";
            if (std::find(abilities.begin(), abilities.end(), item) == abilities.end()) abilities.push_back(item);
        }
    }
    if (!abilities.empty()) {
        std::string line = "Psychic abilities: ";
        for (std::size_t i = 0; i < abilities.size(); ++i) line += (i == 0 ? "" : ", ") + abilities[i];
        out.push_back(line);
    }
    return out;
}

std::vector<std::string> unit_rule_state_lines(const core::GameState& state, const core::Unit& unit) {
    std::vector<std::string> out = unit_doctrine_lines(state, unit);
    for (std::string& line : unit_order_lines(state, unit)) out.push_back(std::move(line));  // M211b (D-244)
    for (std::string& line : unit_psychic_lines(state, unit)) out.push_back(std::move(line));
    return out;
}

std::vector<std::string> unit_rule_tags(const core::GameState& state, const core::Unit& unit) {
    std::vector<std::string> out;
    if (!core::records_in_play(state)) return out;
    for (const std::string& name : core::active_doctrines(state, unit)) out.push_back(doctrine_title(name));
    for (const std::string& name : core::unit_orders(state, unit)) out.push_back("Order: " + name);  // M211b (D-244)
    if (core::orders_in_play(*state.army_rules)) {
        int left = 0;
        for (const core::Model& m : unit.models) {
            if (core::can_issue_orders(state, unit, m)) left += core::orders_left(state, unit, m);
        }
        if (left > 0) out.push_back(orders_left_words(left));
    }
    if (const core::PsykerLevel level = core::psyker_level(state, unit); level.level > 0) {
        out.push_back(level.limited ? "psyker " + std::to_string(unit.psychic_levels) + "/" + std::to_string(level.level)
                                    : "psyker " + std::to_string(level.level));
    }
    return out;
}

std::vector<DoctrineView> side_doctrine_views(const core::GameState& state, core::Side side) {
    std::vector<DoctrineView> out;
    if (!core::records_in_play(state)) return out;
    for (const core::DoctrineRef& d : core::side_doctrines(*state.army_rules, side)) {
        DoctrineView v;
        v.title = doctrine_title(d.name);
        v.effect = rule_card(state, d.record, d.effect).effect;
        v.selections = core::doctrine_selections(state, side, d.name);
        v.selectable = core::doctrine_selectable(state, side, d.name);
        for (const core::Unit& u : state.units) {
            if (u.side != side || u.models.empty()) continue;
            if (core::doctrine_active(state, u, d.name)) v.active_for.push_back(u.id);
        }
        out.push_back(std::move(v));
    }
    return out;
}

std::string doctrine_status_text(const DoctrineView& view) {
    std::string s = view.selections == 0 ? "Not selected yet"
                    : view.selections == 1 ? "Selected once this battle"
                                           : "Selected " + std::to_string(view.selections) + " times this battle";
    if (view.selections > 0) s += view.selectable ? "; can be selected again" : "; can't be selected again";
    return s;
}

// ---- Astra Militarum's Orders (M211b, D-244) ----

namespace {

// The rule_effects entry of the Order `name` affecting `unit`: its own, or one of a unit it shares its Orders with (OR4).
const core::ActiveRuleEffect* order_entry(const core::GameState& state, const core::Unit& unit, const std::string& name) {
    const core::ArmyRulesState& ar = *state.army_rules;
    const core::ActiveRuleEffect* shared = nullptr;
    for (const core::ActiveRuleEffect& x : state.rule_effects) {
        if (!core::is_order_entry(ar, x) || x.side != unit.side || !x.unit ||
            !core::same_order(ar.records[x.record].effects[x.effect].order, name)) {
            continue;
        }
        if (*x.unit == unit.id) return &x;
        if (shared == nullptr && core::orders_shared(state, unit.id, *x.unit)) shared = &x;
    }
    return shared;
}

}  // namespace

std::vector<std::string> unit_order_lines(const core::GameState& state, const core::Unit& unit) {
    std::vector<std::string> out;
    if (!core::records_in_play(state) || !core::orders_in_play(*state.army_rules)) return out;
    for (const std::string& name : core::unit_orders(state, unit)) {
        const core::ActiveRuleEffect* entry = order_entry(state, unit, name);
        if (entry == nullptr) continue;
        std::string line = name + " Order active " + lifetime_text(entry->until);
        if (*entry->unit != unit.id) line += ", shared with it by " + unit_display_name(state, *entry->unit);
        out.push_back(line + ": " + rule_card(state, entry->record, entry->effect).effect);
    }
    for (const core::Model& m : unit.models) {
        if (!core::can_issue_orders(state, unit, m)) continue;
        const int left = core::orders_left(state, unit, m);
        out.push_back(m.type_name + ": " + (left > 0 ? orders_left_words(left) + " to issue" : "no Orders left") +
                      " this battle round");
    }
    return out;
}

OrdersView side_orders_view(const core::GameState& state, core::Side side) {
    OrdersView out;
    if (!core::records_in_play(state) || !core::orders_in_play(*state.army_rules)) return out;
    const std::vector<core::OrderRef> orders = core::side_orders(*state.army_rules, side);
    if (orders.empty()) return out;
    const auto officers_of = [&](const core::Unit& u, std::optional<core::UnitId> transport) {
        if (u.side != side) return;
        for (const core::Model& m : u.models) {
            if (!core::can_issue_orders(state, u, m)) continue;
            out.officers.push_back(OfficerView{u.id, m.type_name, core::orders_left(state, u, m), transport});
        }
    };
    for (const core::Unit& u : state.units) officers_of(u, std::nullopt);
    for (const core::EmbarkedUnit& e : state.embarked) officers_of(e.unit, e.transport);
    for (const core::OrderRef& d : orders) {
        OrderView v;
        v.title = d.name;
        v.effect = rule_card(state, d.record, d.effect).effect;
        v.to = order_to_words(state, d.record, d.effect);
        for (const core::Unit& u : state.units) {
            if (u.side != side || u.models.empty()) continue;
            if (core::affected_by_order(state, u, &d.name)) v.affects.push_back(u.id);
        }
        out.orders.push_back(std::move(v));
    }
    return out;
}

std::string orders_left_text(const core::GameState& state, const OrdersView& view) {
    if (view.officers.empty()) return "No OFFICER can issue Orders now";
    int left = 0;
    std::vector<std::pair<std::string, int>> with;
    for (const OfficerView& o : view.officers) {
        left += o.left;
        if (o.left <= 0) continue;
        // "Cadian Castellan 1", or the model within its unit: "Cadian Castellan in Kasrkin 3".
        std::string name = unit_display_name(state, o.unit);
        if (name.rfind(o.model, 0) != 0) name = o.model + " in " + name;
        if (o.embarked_in) name += ", embarked in " + unit_display_name(state, *o.embarked_in);
        with.emplace_back(name, o.left);
    }
    if (left == 0) return "No Orders left this battle round";
    std::string who;  // the number beside each name only where there is more than one: "2 with Cadian Castellan 1, 1 with ..."
    for (const auto& [name, n] : with) who += (who.empty() ? "" : ", ") + (with.size() > 1 ? std::to_string(n) + " with " : "") + name;
    return orders_left_words(left) + " this battle round: " + who;
}

std::string order_status_text(const core::GameState& state, const OrderView& view) {
    if (view.affects.empty()) return "Affects no unit now";
    std::string s = "Affects ";
    for (std::size_t i = 0; i < view.affects.size(); ++i) {
        s += (i == 0 ? "" : ", ") + unit_display_name(state, view.affects[i]);
    }
    return s;
}

std::vector<std::string> army_rule_lines(const core::GameState& state, const core::Unit& unit) {
    if (!core::records_in_play(state)) return {};
    std::vector<std::string> out;
    const auto add = [&out](std::string line) {
        if (std::find(out.begin(), out.end(), line) == out.end()) out.push_back(std::move(line));
    };
    // The record effects that hold: the unit's, then each model's own (a bearer's, a leader's).
    std::vector<core::RecordInEffect> effects = core::records_in_effect(state, unit, nullptr);
    for (const core::Model& m : unit.models) {
        for (const core::RecordInEffect& x : core::records_in_effect(state, unit, &m)) {
            if (std::find(effects.begin(), effects.end(), x) == effects.end()) effects.push_back(x);
        }
    }
    for (const core::RecordInEffect& x : effects) {
        // M182a (D-201): a Combat Doctrine's definition is in unit_doctrine_lines (its name, how long, what it does).
        // M211b (D-244): an Order's is in unit_order_lines likewise.
        if (is_doctrine_definition(state, x.record, x.effect) || is_order_definition(state, x.record, x.effect)) continue;
        const RuleCard card = rule_card(state, x.record, x.effect);
        if (card.name.empty()) continue;
        std::string line = card.name + ": " + card.effect;
        // M182a (D-201): the option chosen in words (a set of options and "every option" too, never its bits).
        if (x.option) line += " (chosen: " + rule_option_words(state, x.record, x.effect, *x.option) + ")";
        add(line);
    }
    // The characteristics a record changes, per model type.
    for (const core::Model& m : unit.models) {
        const auto changed = [&](const char* name, const core::Modified& v) {
            std::string sources;
            for (const core::Modifier& mod : v.applied) {
                if (is_record(mod)) sources += (sources.empty() ? "" : ", ") + modifier_source_name(state, mod.source);
            }
            if (sources.empty() || v.none) return;
            const bool plus = std::string(name) != "T" && std::string(name) != "OC";
            add(m.type_name + ": " + name + " " + std::to_string(v.base) + (plus ? "+" : "") + " -> " +
                std::to_string(v.value) + (plus ? "+" : "") + " (" + sources + ")");
        };
        changed("T", core::model_toughness(state, unit, m));
        if (m.characteristics.save) changed("Sv", core::model_save(state, unit, m));
        if (m.characteristics.invuln_save) changed("InSv", core::model_invuln_save(state, unit, m));
        if (m.characteristics.leadership) changed("Ld", core::model_leadership(state, unit, m));
        if (m.characteristics.objective_control) changed("OC", core::model_objective_control(state, unit, m));
        // The abilities and keywords a record grants it (D-148: written into the model).
        for (const core::GrantedRule& g : m.granted) {
            const std::string what = g.ability ? g.ability->name : g.keyword + " keyword";
            add(m.type_name + ": " + what + " (" + core::record_name(state, g.record) + ")");
        }
    }
    return out;
}

std::vector<UsedRule> used_rules(const core::GameState& state, const core::Unit& unit) {
    std::vector<UsedRule> out;
    if (!core::records_in_play(state)) return out;
    for (const core::RuleUse& use : state.rule_uses) {
        if (use.side != unit.side || (use.unit && *use.unit != unit.id) || use.limit == core::RuleLimit::None) continue;
        // A doctrine selected (D-180) or one option of a choice chosen (D-164) spends that one, not the whole rule.
        if (use.option || is_doctrine_definition(state, use.record, use.effect)) continue;
        UsedRule used{core::record_name(state, use.record), std::string(core::limit_words(use.limit))};
        if (std::find(out.begin(), out.end(), used) == out.end()) out.push_back(std::move(used));
    }
    return out;
}

std::vector<RuleMarkerView> rule_marker_views(const core::GameState& state) {
    std::vector<RuleMarkerView> out;
    for (const core::RuleMarker& m : state.markers) {
        out.push_back(RuleMarkerView{m.position, 0.5f * m.diameter_mm, m.side,
                                     m.name + (m.side == core::Side::A ? " (Side A)" : " (Side B)")});
    }
    return out;
}

std::vector<AuraView> aura_views(const core::GameState& state) {
    std::vector<AuraView> out;
    for (const core::AuraInPlay& a : core::auras_in_play(state)) {
        AuraView v;
        v.name = core::record_name(state, a.record);
        v.effect = rule_card(state, a.record, a.effect).effect;
        v.side = a.side;
        v.sources = a.sources;
        v.affected = a.affected;
        out.push_back(std::move(v));
    }
    return out;
}

std::vector<Circle> aura_circles(const core::GameState& state, const std::vector<AuraView>& auras) {
    std::vector<Circle> out;
    for (const AuraView& a : auras) {
        for (const core::AuraSourceModel& s : a.sources) {
            const core::Model* m = core::find_model(state, s.model);
            if (m == nullptr) continue;
            out.push_back(Circle{m->position, core::circumscribed_radius(m->base) + s.range_mm, RingKind::Aura,
                                 std::nullopt});
        }
    }
    return out;
}

std::vector<std::string> aura_tooltip(const core::GameState& state, const std::vector<AuraView>& auras,
                                      const core::Position& at) {
    std::vector<std::string> out;
    for (const AuraView& a : auras) {
        bool inside = false;
        for (const core::AuraSourceModel& s : a.sources) {
            const core::Model* m = core::find_model(state, s.model);
            if (m == nullptr) continue;
            const Circle c{m->position, core::circumscribed_radius(m->base) + s.range_mm, RingKind::Aura, std::nullopt};
            inside = inside || ring_contains(c, at);
        }
        if (!inside) continue;
        out.push_back(a.name + " (" + std::string(a.side == core::Side::A ? "Side A" : "Side B") + " aura, 22.01): " + a.effect);
        std::string units;
        for (const core::UnitId u : a.affected) units += (units.empty() ? "" : ", ") + unit_display_name(state, u);
        out.push_back("  In it now: " + (units.empty() ? std::string("no unit") : units));
    }
    return out;
}

bool in_an_aura(const std::vector<AuraView>& auras, core::UnitId unit) {
    return std::any_of(auras.begin(), auras.end(), [unit](const AuraView& a) {
        return std::find(a.affected.begin(), a.affected.end(), unit) != a.affected.end();
    });
}

std::vector<StratagemRow> stratagem_list(const core::GameState& state, core::Side side) {
    if (!core::records_in_play(state)) return {};
    std::vector<StratagemRow> out;
    const std::vector<core::GameAction> legal =
        state.pending && state.pending->side == side ? core::legal_actions(state, side) : std::vector<core::GameAction>{};
    const std::optional<core::WindowInfo> window = core::window_info(state);
    const bool window_for_side = window && window->side == side;
    const int cp = state.command_points[core::side_index(side)];
    std::vector<core::Stratagem> all = core::faction_stratagems(state, side);
    for (const core::Stratagem s : core::kAllStratagems) all.push_back(s);
    for (const core::Stratagem s : all) {
        StratagemRow row;
        row.stratagem = s;
        row.faction = !core::is_core_stratagem(s);
        const std::optional<StratagemCard> card = any_stratagem_card(state, s);
        if (!card) continue;
        row.card = *card;
        row.usable = std::any_of(legal.begin(), legal.end(), [s](const core::GameAction& a) {
            const auto* u = std::get_if<core::action::UseStratagem>(&a);
            return u != nullptr && u->stratagem == s;
        });
        const int cost = core::stratagem_base_cost(state, s, std::nullopt);
        if (row.usable) {
            row.why = "Usable now";
        } else if (cp < cost) {
            row.why = "15.01: it costs " + std::to_string(cost) + " CP; you have " + std::to_string(cp) + " CP";
        } else if (window_for_side && row.faction) {
            // The window's own checks (15.01's limits, its WHEN and TARGET), as core words them.
            // M181b (D-199, W3): the window's whole moment (its destroyer, last model, targets, ...), as the engine reads it.
            const core::StratagemMoment moment = core::window_moment(state).value_or(core::StratagemMoment{});
            const std::vector<std::vector<core::UnitId>> sets = core::faction_target_sets(state, side, s, moment);
            const std::optional<std::string> problem =
                sets.empty() ? core::faction_when_problem(state, side, s, moment)
                             : core::faction_stratagem_problem(state, side, s, moment, sets.front(), std::nullopt);
            row.why = problem ? *problem : std::string("Not offered here: no unit can be its target now (15.01)");
            row.refused = !sets.empty() || !problem;
        } else if (window_for_side && window->unit) {
            // The rolls 15.02 and 15.04 name: at any other window their WHEN is what is said.
            const bool on_roll =
                (s == core::Stratagem::CommandReroll && window->timing == core::WindowTiming::AfterRoll &&
                 window->roll != core::RollKind::BattleShock && window->roll != core::RollKind::Surge) ||
                (s == core::Stratagem::InsaneBravery && window->timing == core::WindowTiming::BeforeRoll &&
                 window->roll == core::RollKind::BattleShock);
            std::optional<std::string> problem;
            if (on_roll) {
                // The open roll's own check: a use of it on the roll's unit (its first die), as submitting it would be.
                core::action::UseStratagem use;
                use.stratagem = s;
                use.unit = *window->unit;
                if (s == core::Stratagem::CommandReroll) use.die = std::size_t{0};
                const core::ValidationResult r = core::validate_action(state, side, use);
                if (!r.reasons.empty()) problem = r.reasons.front();
            } else {
                problem = core::forecast_stratagem_problem(state, side, s, window->timing, window->unit, *window->unit);
            }
            row.why = problem ? *problem : std::string("Not offered in this window");
            // A roll's unit is the only one its stratagem can target: 15.01's limits on it, or 01.07's.
            row.refused = on_roll && (row.why.starts_with("15.01: ") || row.why.starts_with("01.07: "));
        } else {
            std::string when = row.card.when;
            if (!when.empty() && when.front() >= 'A' && when.front() <= 'Z') {
                when.front() = static_cast<char>(when.front() - 'A' + 'a');
            }
            row.why = "Not now: its WHEN is " + when;
        }
        out.push_back(std::move(row));
    }
    return out;
}

}  // namespace wh40k::client
