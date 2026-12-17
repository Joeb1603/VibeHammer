#include "core/data/record_attachments.hpp"

#include <algorithm>

#include "core/data/load_error.hpp"
#include "core/model/attached.hpp"
#include "core/rules/record_effects.hpp"
#include "core/state/game_state.hpp"

namespace wh40k::core {

namespace {

bool iequals(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
        const auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; };
        if (lower(a[i]) != lower(b[i])) return false;
    }
    return true;
}

bool listed(const std::vector<std::string>& names, const std::string& name) {
    return std::find(names.begin(), names.end(), name) != names.end();
}

// Every unit of the game, wherever it is (on the battlefield, to deploy, in reserves, embarked).
template <typename F>
void for_each_unit(GameState& state, F&& f) {
    for (Unit& u : state.units) f(u);
    for (Unit& u : state.undeployed) f(u);
    for (Unit& u : state.reserves) f(u);
    for (EmbarkedUnit& e : state.embarked) f(e.unit);
}

Unit* unit_by_id(GameState& state, UnitId id) {
    Unit* out = nullptr;
    for_each_unit(state, [&](Unit& u) {
        if (u.id == id) out = &u;
    });
    return out;
}

// The bearers of a wargear ability in a part (22.04, D-147 6.3).
std::vector<ModelId> bearers(GameState& state, const BuiltPart& p, const InventoryRule& r) {
    std::vector<ModelId> out;
    const Unit* u = unit_by_id(state, p.unit);
    if (u == nullptr) return out;
    const auto entry = std::find_if(p.entry_abilities.begin(), p.entry_abilities.end(), [&r](const EntryAbility& e) {
        return e.name == r.key.name && e.wargear == r.key.entry;
    });
    for (const Model& m : u->models) {
        if (std::find(p.models.begin(), p.models.end(), m.id) == p.models.end()) continue;
        bool bears = false;
        if (r.key.entry.empty()) {
            bears = entry != p.entry_abilities.end() && listed(entry->model_types, m.type_name);
        } else {
            bears = std::any_of(m.weapons.begin(), m.weapons.end(), [&r](const Weapon& w) { return w.name == r.key.entry; });
        }
        if (bears) out.push_back(m.id);
    }
    return out;
}

// M168 (D-174): the units an "in_aura"'s "not_from" names (any of its keywords).
RecordUnitFilter not_from_filter(const RecordUnitFilter& w) {
    RecordUnitFilter f;
    f.any_keywords = w.in_aura_not_from;
    return f;
}

// The grants of core abilities and keywords, written into the models (D-148).
void write_grants(GameState& state, const ArmyRulesState& rules, const RecordAttachment& a) {
    const RuleRecord& rec = rules.records[a.record];
    if (rec.stratagem) return;  // M149 (D-151): a stratagem's grants are written when it is used
    for (std::uint32_t ei = 0; ei < rec.effects.size(); ++ei) {
        const RecordEffect& e = rec.effects[ei];
        if (e.when == RecordWhen::Aura || e.trigger) continue;  // D-150: a triggered grant is written when it resolves
        // M161 (D-167, G1): a "while" of keywords alone is read now (the units it is written into); one that reads the
        // unit's state makes a conditional grant (GrantedRule::effect), read where the state is.
        const bool conditional = e.while_on_battlefield || (e.while_unit && !static_filter(*e.while_unit));
        for (const RecordBlock& b : e.blocks) {
            const auto* g = std::get_if<RecordGrant>(&b);
            if (g == nullptr || (!g->core_ability && g->keyword.empty())) continue;
            GrantedRule grant;
            grant.record = a.record;
            grant.ability = g->core_ability;
            grant.keyword = g->keyword;
            if (conditional) grant.effect = ei;
            const auto give = [&](Unit& u, const Model& m, std::vector<ModelId> sources) {
                if (e.models && !record_model_matches(*e.models, u, m)) return;  // M158 (D-164, W3)
                if (!conditional && e.while_unit && !record_unit_matches(state, *e.while_unit, a.side, u)) return;
                // M168 (D-174): a keyword granted within an aura (Neurocytes) is never from the unit itself, or reading
                // it would read itself: "not_from" names one of its keywords (the datasheet name's, app 02.01.01).
                if (!g->keyword.empty() && e.while_unit && !e.while_unit->in_aura.empty() &&
                    !record_unit_matches(state, not_from_filter(*e.while_unit), a.side, u)) {
                    throw DataError("D-174: '" + rec.key.name + "' grants " + g->keyword + " within " +
                                    e.while_unit->in_aura + " to '" + u.name +
                                    "', which its \"not_from\" doesn't name (the unit would be a source of its own aura)");
                }
                Model& target = *std::find_if(u.models.begin(), u.models.end(), [&m](const Model& x) { return x.id == m.id; });
                GrantedRule r = grant;
                r.sources = std::move(sources);
                if (std::find(target.granted.begin(), target.granted.end(), r) == target.granted.end()) {
                    target.granted.push_back(std::move(r));
                }
            };
            if (!a.unit) {  // the army's: every unit of the side (who "unit")
                if (e.who != RecordWho::Unit) continue;
                for_each_unit(state, [&](Unit& u) {
                    if (u.side != a.side) return;
                    for (const Model& m : u.models) give(u, m, {});
                });
                continue;
            }
            Unit* u = unit_by_id(state, *a.unit);
            if (u == nullptr) continue;
            // M167 (D-173): a grant while led is written only into a unit led when the game is built (19.01), and holds
            // while the rule's own models are in it (its sources).
            if (e.when == RecordWhen::Led && u->attached.empty()) continue;
            const std::vector<Model> models = u->models;
            for (const Model& m : models) {
                switch (e.who) {
                    case RecordWho::Unit: give(*u, m, a.models); break;
                    case RecordWho::Models:
                        if (std::find(a.models.begin(), a.models.end(), m.id) != a.models.end()) give(*u, m, {});
                        break;
                    case RecordWho::Leaders: {
                        const AttachedUnit* part = attached_part_of(*u, m.id);
                        if (part != nullptr && part->role == AttachedRole::Leader) give(*u, m, a.models);
                        break;
                    }
                    case RecordWho::Army: break;      // D-150: only on a triggered effect
                    case RecordWho::Selected: break;  // M158 (D-164): only on a triggered effect or a stratagem
                    case RecordWho::Trigger: break;   // M164 (D-170): only on a triggered effect
                }
            }
        }
    }
}

// M161 (D-167, G5): an unconditional effect's W added to (the wounds its models start with, and so their unit's
// starting wounds, D-076), when the game is built.
void add_wounds(GameState& state, const ArmyRulesState& rules, const RecordAttachment& a) {
    const RuleRecord& rec = rules.records[a.record];
    if (rec.stratagem) return;
    for (const RecordEffect& e : rec.effects) {
        if (e.trigger || e.when != RecordWhen::Always) continue;
        for (const RecordBlock& b : e.blocks) {
            const auto* m = std::get_if<RecordModify>(&b);
            if (m == nullptr || m->value != ModifiedValue::Wounds) continue;
            const int n = m->modifier.amount.fixed_value();
            const auto add = [&](Unit& u, Model& model) {
                if (e.models && !record_model_matches(*e.models, u, model)) return;
                if (e.while_unit && !record_unit_matches(state, *e.while_unit, a.side, u)) return;
                model.characteristics.wounds += n;
                model.wounds_remaining += n;
                if (u.starting_wounds != 0) u.starting_wounds += n;
                for (AttachedUnit& part : u.attached) {
                    if (part.starting_wounds != 0 && std::find(part.models.begin(), part.models.end(), model.id) != part.models.end()) part.starting_wounds += n;
                }
            };
            const auto each = [&](Unit& u) {
                for (Model& model : u.models) {
                    if (e.who == RecordWho::Models && !a.models.empty() &&
                        std::find(a.models.begin(), a.models.end(), model.id) == a.models.end()) {
                        continue;
                    }
                    add(u, model);
                }
            };
            if (!a.unit) {
                for_each_unit(state, [&](Unit& u) {
                    if (u.side == a.side) each(u);
                });
            } else if (Unit* u = unit_by_id(state, *a.unit)) {
                each(*u);
            }
        }
    }
}

// M161 (D-167, G6): "lose_rule": the units of an attachment whose record has it lose the named rule: its attachments to
// them are not made. An army's attachment of the lost rule goes only when every unit of the side loses it.
void lose_rules(GameState& state, ArmyRulesState& rules) {
    struct Loss {
        std::string rule;
        Side side = Side::A;
        std::vector<UnitId> units;  // with every_unit false
        bool every_unit = false;
    };
    std::vector<Loss> losses;
    for (const RecordAttachment& a : rules.attachments) {
        for (const RecordEffect& e : rules.records[a.record].effects) {
            for (const RecordBlock& b : e.blocks) {
                const auto* x = std::get_if<RecordLoseRule>(&b);
                if (x == nullptr) continue;
                Loss l{x->rule, a.side, {}, !a.unit && !e.while_unit};
                if (a.unit) {
                    const Unit* u = unit_by_id(state, *a.unit);
                    if (u != nullptr && (!e.while_unit || record_unit_matches(state, *e.while_unit, a.side, *u))) {
                        l.units.push_back(*a.unit);
                    }
                } else if (!l.every_unit) {
                    for_each_unit(state, [&](Unit& u) {
                        if (u.side == a.side && record_unit_matches(state, *e.while_unit, a.side, u)) l.units.push_back(u.id);
                    });
                }
                losses.push_back(std::move(l));
            }
        }
    }
    if (losses.empty()) return;
    // The units of `side` that lose `rule`, by every loss together (all of them when one loss is the army's own).
    const auto losing = [&](Side side, const std::string& rule) {
        std::vector<UnitId> out;
        for (const Loss& l : losses) {
            if (l.side != side || !iequals(l.rule, rule)) continue;
            if (l.every_unit) {
                out.clear();
                for_each_unit(state, [&](Unit& u) {
                    if (u.side == side) out.push_back(u.id);
                });
                return out;
            }
            for (const UnitId id : l.units) {
                if (std::find(out.begin(), out.end(), id) == out.end()) out.push_back(id);
            }
        }
        return out;
    };
    std::vector<RecordAttachment> kept;
    for (const RecordAttachment& a : rules.attachments) {
        const std::string& name = rules.records[a.record].key.name;
        const std::vector<UnitId> units = losing(a.side, name);
        bool lost = false;
        if (a.unit) {
            lost = std::find(units.begin(), units.end(), *a.unit) != units.end();
        } else if (!units.empty()) {
            // The army's attachment goes only when every unit of its side loses the rule (D-167 section 6).
            bool every = true;
            for_each_unit(state, [&](Unit& u) {
                if (u.side == a.side && std::find(units.begin(), units.end(), u.id) == units.end()) every = false;
            });
            if (!every) {
                throw DataError("scenario: D-167 (own decision): '" + name +
                                "' is the army's, and only some of its units lose it");
            }
            lost = true;
        }
        if (!lost) kept.push_back(a);
    }
    rules.attachments = std::move(kept);
}

}  // namespace

void attach_records(GameState& state, ArmyRulesState& rules, const std::vector<BuiltPart>& parts) {
    if (!rules.attachments.empty()) throw DataError("scenario: D-148: \"attachments\" are computed by the game");
    for (const Side side : {Side::A, Side::B}) {
        const SideInventory& inv = rules.sides[side_index(side)];
        for (const InventoryRule& r : inv.rules) {
            if (r.status != RuleStatus::Record && r.status != RuleStatus::HandWritten) continue;  // D-153
            std::optional<std::uint32_t> index;
            for (std::uint32_t i = 0; i < rules.records.size(); ++i) {
                if (record_is_for(rules.records[i], r.key)) index = i;
            }
            if (!index) throw DataError("scenario: D-148: '" + r.name + "' is applied by a record the game doesn't carry");
            const RuleRecord& rec = rules.records[*index];
            if (rec.hash != r.hash) throw DataError("scenario: D-146/D-147: the record of '" + r.name + "' is stale");
            const auto attach = [&](std::optional<UnitId> unit, std::vector<ModelId> models) {
                rules.attachments.push_back(RecordAttachment{*index, side, unit, std::move(models)});
            };
            switch (r.key.kind) {
                case RuleKind::ArmyRule:
                case RuleKind::DatasheetAbility:
                    for (const BuiltPart& p : parts) {
                        if (p.side != side || !listed(r.units, p.datasheet) || p.models.empty()) continue;
                        // M167 (D-173): a shared rule that is each datasheet's own ability holds whatever the army
                        // faction.
                        if (r.key.kind == RuleKind::ArmyRule && !rec.any_army_faction) {
                            // 22.02: the army faction is one of the datasheet's faction keywords (and the record's).
                            if (inv.army_faction.empty()) continue;
                            const bool on_sheet = std::any_of(p.faction_keywords.begin(), p.faction_keywords.end(),
                                                              [&inv](const std::string& k) { return iequals(k, inv.army_faction); });
                            if (!on_sheet || (!rec.army_faction.empty() && !iequals(rec.army_faction, inv.army_faction))) {
                                continue;
                            }
                        }
                        attach(p.unit, p.models);
                    }
                    break;
                case RuleKind::WargearAbility: {
                    // M166 (D-172): a wargear copy of an army rule attaches the army rule's record to the bearers' unit
                    // (22.02 read as for the datasheet's own: the army faction on the datasheet and the record's).
                    std::string hand;
                    std::optional<std::uint32_t> copy;
                    if (has_hand_written(rec, &hand) && hand == kArmyRuleCopy) {
                        for (std::uint32_t i = 0; i < rules.records.size(); ++i) {
                            const RuleRecord& x = rules.records[i];
                            if (x.key.kind == RuleKind::ArmyRule && x.key.name == rec.key.name) copy = i;
                        }
                        if (!copy) throw DataError("scenario: D-172: '" + r.name + "' copies an army rule the game doesn't carry");
                    }
                    for (const BuiltPart& p : parts) {
                        if (p.side != side || !listed(r.units, p.datasheet)) continue;
                        std::vector<ModelId> b = bearers(state, p, r);
                        if (b.empty()) continue;
                        if (!copy) {
                            attach(p.unit, std::move(b));
                            continue;
                        }
                        const RuleRecord& army = rules.records[*copy];
                        const bool on_sheet = !inv.army_faction.empty() &&
                                              std::any_of(p.faction_keywords.begin(), p.faction_keywords.end(),
                                                          [&inv](const std::string& k) { return iequals(k, inv.army_faction); });
                        if (!on_sheet || (!army.army_faction.empty() && !iequals(army.army_faction, inv.army_faction))) continue;
                        const bool already = std::any_of(rules.attachments.begin(), rules.attachments.end(),
                                                         [&](const RecordAttachment& a) {
                                                             return a.record == *copy && a.side == side && a.unit == p.unit;
                                                         });
                        // 22.04: the bearers' (the ability applies until the bearer is destroyed).
                        if (!already) rules.attachments.push_back(RecordAttachment{*copy, side, p.unit, std::move(b)});
                    }
                    break;
                }
                case RuleKind::Enhancement:
                    for_each_unit(state, [&](Unit& u) {
                        if (u.side != side) return;
                        for (const Model& m : u.models) {
                            if (m.enhancement && *m.enhancement == r.name) attach(u.id, {m.id});
                        }
                    });
                    break;
                case RuleKind::DetachmentRule: attach(std::nullopt, {}); break;
                case RuleKind::CoreAbility:
                case RuleKind::Stratagem: attach(std::nullopt, {}); break;  // M149 (D-151): the side's (D-147 section 4)
            }
        }
    }
    lose_rules(state, rules);  // M161 (D-167, G6)
    for (const RecordAttachment& a : rules.attachments) add_wounds(state, rules, a);  // M161 (D-167, G5)
    for (const RecordAttachment& a : rules.attachments) write_grants(state, rules, a);
}

}  // namespace wh40k::core
