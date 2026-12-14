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

// The grants of core abilities and keywords, written into the models (D-148).
void write_grants(GameState& state, const ArmyRulesState& rules, const RecordAttachment& a) {
    const RuleRecord& rec = rules.records[a.record];
    if (rec.stratagem) return;  // M149 (D-151): a stratagem's grants are written when it is used
    for (const RecordEffect& e : rec.effects) {
        if (e.when == RecordWhen::Aura || e.trigger) continue;  // D-150: a triggered grant is written when it resolves
        for (const RecordBlock& b : e.blocks) {
            const auto* g = std::get_if<RecordGrant>(&b);
            if (g == nullptr || (!g->core_ability && g->keyword.empty())) continue;
            GrantedRule grant;
            grant.record = a.record;
            grant.ability = g->core_ability;
            grant.keyword = g->keyword;
            const auto give = [&](Unit& u, const Model& m, std::vector<ModelId> sources) {
                if (e.models && !record_model_matches(*e.models, u, m)) return;  // M158 (D-164, W3)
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
                }
            }
        }
    }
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
                        if (r.key.kind == RuleKind::ArmyRule) {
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
                case RuleKind::WargearAbility:
                    for (const BuiltPart& p : parts) {
                        if (p.side != side || !listed(r.units, p.datasheet)) continue;
                        std::vector<ModelId> b = bearers(state, p, r);
                        if (!b.empty()) attach(p.unit, std::move(b));
                    }
                    break;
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
    for (const RecordAttachment& a : rules.attachments) write_grants(state, rules, a);
}

}  // namespace wh40k::core
