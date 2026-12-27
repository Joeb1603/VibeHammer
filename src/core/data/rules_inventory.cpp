#include "core/data/rules_inventory.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <map>

#include "core/data/army_rules.hpp"
#include "core/data/load_error.hpp"
#include "core/data/muster.hpp"
#include "core/data/record_attachments.hpp"
#include "core/data/rule_records.hpp"
#include "core/data/unit_files.hpp"
#include "core/serialization/json.hpp"
#include "core/model/weapon.hpp"

namespace wh40k::core {

namespace {

using Json = nlohmann::json;

constexpr std::array<std::string_view, 5> kStatuses{"engine", "record", "hand_written", "not_applied", "not_in_play"};

constexpr std::string_view kNoRecord = "D-147: no record yet";
constexpr std::string_view kStale = "D-146/D-147: stale record (its source text changed)";
constexpr std::string_view kCrucible = "D-178: out: Crucible content (D-163 section 4)";  // M171
constexpr std::string_view kByRecord = "D-148: by its record";
// M151 (D-153): a record that names a hand-written rule (D-147's long tail) is applied by both.
constexpr std::string_view kHandWritten = "D-153: by its record and a hand-written rule";

bool iequals(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
        const auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; };
        if (lower(a[i]) != lower(b[i])) return false;
    }
    return true;
}

bool has_faction_keyword(const Datasheet& ds, std::string_view keyword) {
    return std::any_of(ds.faction_keywords.begin(), ds.faction_keywords.end(),
                       [keyword](const std::string& k) { return iequals(k, keyword); });
}

// A shared rule linked from datasheets (22.02's faction abilities). BSData also links each datasheet's own damaged
// profile ("Damaged: 1-5 Wounds Remaining": its own thresholds and effect, not app 24.39, D-119): that one is the
// datasheet's ability (own decision, D-147 section 14).
bool is_rule_link(const Datasheet& ds, const std::string& name) {
    if (name.rfind("Damaged:", 0) == 0) return false;
    return std::find(ds.rule_links.begin(), ds.rule_links.end(), name) != ds.rule_links.end();
}

// A detachment entry that only repeats a core weapon ability's text (Invasion Fleet's "Lethal Hits"): its name is one.
bool repeats_core_weapon_ability(const std::string& name) {
    if (!std::holds_alternative<ability::Unknown>(parse_weapon_ability(name))) return true;
    // M151 (D-153): or one that "always takes the form [X Y]" named bare ("Sustained Hits": [SUSTAINED HITS X]).
    return !std::holds_alternative<ability::Unknown>(parse_weapon_ability(name + " 1"));
}

std::string datasheet_id(const Catalogue* c, const std::string& unit_file) {
    if (c == nullptr) return {};
    const CatalogueDatasheet* d = offered_at(*c, unit_file);  // D-145: a frozen copy is the datasheet it was copied from
    return d != nullptr ? d->id : std::string();
}

// The inventory being built: one entry per key, the datasheets that have it added in order.
class Builder {
public:
    InventoryRule& add(RuleKey key, std::string name, std::string_view text, RuleStatus status, std::string reason,
                       const std::string& unit) {
        for (InventoryRule& r : rules) {
            if (r.key == key) {
                if (!unit.empty() && std::find(r.units.begin(), r.units.end(), unit) == r.units.end()) {
                    r.units.push_back(unit);
                }
                return r;
            }
        }
        InventoryRule r;
        r.key = std::move(key);
        r.name = std::move(name);
        r.hash = fnv1a64(text);
        r.status = status;
        r.reason = std::move(reason);
        if (!unit.empty()) r.units.push_back(unit);
        rules.push_back(std::move(r));
        return rules.back();
    }
    std::vector<InventoryRule> rules;
};

// An entry ability is in play when list building can select its entry (D-147 6.3): a model type's own (no wargear)
// when the model type is in the unit, or a weapon entry a model of the unit carries. `types` and `weapons` empty: any
// (the catalogue's view: a datasheet's weapon entries). M181d (D-203): or non-weapon wargear, carried by every model
// of a model type in the unit (EntryAbility::carried) or given by an option a model of the unit took
// (WargearOption::wargear: the Thunderhawk Gunship's cluster bombs).
bool entry_in_play(const EntryAbility& e, const Datasheet& ds, const std::vector<ArmyModelGroup>* models) {
    if (e.wargear.empty()) {
        if (models == nullptr) return true;
        return std::any_of(models->begin(), models->end(), [&e](const ArmyModelGroup& g) {
            return std::find(e.model_types.begin(), e.model_types.end(), g.type) != e.model_types.end();
        });
    }
    const ListBuilding* lb = ds.list_building ? &*ds.list_building : nullptr;
    if (models == nullptr) {
        return ds.find_weapon(e.wargear) != nullptr || !e.carried.empty() ||
               (lb != nullptr && offers_wargear(*lb, e.wargear));
    }
    return std::any_of(models->begin(), models->end(), [&e, lb](const ArmyModelGroup& g) {
        if (std::find(g.weapons.begin(), g.weapons.end(), e.wargear) != g.weapons.end()) return true;
        if (std::find(e.carried.begin(), e.carried.end(), g.type) != e.carried.end()) return true;
        const ModelWargear* mw = lb != nullptr ? lb->find_wargear(g.type) : nullptr;
        return mw != nullptr && loadout_gives_wargear(*mw, g.weapons, e.wargear);
    });
}

// A datasheet's abilities. `army_faction` nullopt: judged as if it were on the datasheet (the catalogue's view).
void add_datasheet(Builder& b, const Datasheet& ds, const std::string& id, const std::optional<std::string>& army_faction,
                   bool judge_faction, const std::vector<ArmyModelGroup>* models, int* not_selectable,
                   int* empty_links) {
    for (const AbilityText& a : ds.abilities) {
        if (a.ability) {
            if (const auto* u = std::get_if<unit_ability::Unknown>(&*a.ability)) {
                b.add(RuleKey{RuleKind::CoreAbility, {}, u->text, {}}, a.name, a.text, RuleStatus::NotApplied,
                      "24.02 (D-105): an unreadable core ability", ds.name);
            } else {
                b.add(RuleKey{RuleKind::CoreAbility, {}, a.name, {}}, a.name, a.text, RuleStatus::Engine,
                      "core ability (" + std::string(rule_number(*a.ability)) + ")", ds.name);
            }
            continue;
        }
        if (is_rule_link(ds, a.name)) {
            if (a.text.empty()) {
                if (empty_links != nullptr) ++*empty_links;
                continue;  // an empty link (Necron datasheets' "Detachment Rules")
            }
            std::string reason(kNoRecord);
            if (judge_faction) {
                if (!army_faction) {
                    reason = "22.02: no army faction";
                } else if (!has_faction_keyword(ds, *army_faction)) {
                    reason = "22.02: the army faction is not on the datasheet";
                }
            }
            b.add(RuleKey{RuleKind::ArmyRule, {}, a.name, {}}, a.name, a.text, RuleStatus::NotApplied, reason, ds.name);
            continue;
        }
        b.add(RuleKey{RuleKind::DatasheetAbility, id, a.name, {}}, a.name, a.text, RuleStatus::NotApplied,
              std::string(kNoRecord), ds.name);
    }
    for (const EntryAbility& e : ds.entry_abilities) {
        if (!entry_in_play(e, ds, models)) {
            if (not_selectable != nullptr) ++*not_selectable;
            continue;
        }
        b.add(RuleKey{RuleKind::WargearAbility, id, e.name, e.wargear}, e.name, e.text, RuleStatus::NotApplied,
              std::string(kNoRecord), ds.name);
    }
}

void add_detachment(Builder& b, const Detachment& d) {
    for (const NamedText& r : d.rules) {
        if (repeats_core_weapon_ability(r.name)) {
            b.add(RuleKey{RuleKind::DetachmentRule, r.id, r.name, {}}, r.name, r.text, RuleStatus::Engine,
                  "a core weapon ability's text (24)", {});
        } else {
            b.add(RuleKey{RuleKind::DetachmentRule, r.id, r.name, {}}, r.name, r.text, RuleStatus::NotApplied,
                  std::string(kNoRecord), {});
        }
    }
    for (const StratagemStub& s : d.stratagems) {
        InventoryRule& r = b.add(RuleKey{RuleKind::Stratagem, s.wahapedia, s.name, {}}, s.name, {},
                                 RuleStatus::NotApplied, std::string(kNoRecord), {});
        r.hash = s.hash;  // the stub's (the text stays in docs/wahapedia/)
    }
}

// M146 (D-148): a rule with a fresh record is applied by it; a stale one is not (D-146). `army_faction` nullopt: the
// catalogue's view (judged as if the army faction were the record's; a rule not in play judged by the army factions
// the catalogue offers, `offered`). An army rule already refused by 22.02 stays so.
void apply_records(std::vector<InventoryRule>& rules, const RuleRecords* records,
                   const std::optional<std::string>& army_faction, const std::vector<std::string>& offered = {}) {
    if (records == nullptr) return;
    for (InventoryRule& r : rules) {
        if (r.status != RuleStatus::NotApplied || r.key.kind == RuleKind::CoreAbility) continue;
        const RuleRecord* rec = records->find(r.key);
        if (rec == nullptr) continue;
        if (!rec->hash_matches(r.hash)) {  // M168b (D-175): or one of its other texts'
            // M180 (D-197): a shared rule that is each datasheet's own (BSData's "Invulnerable Save (4+*)") is named
            // alike by other factions with their own text: such a rule is theirs, still to be written, not stale.
            if (rec->any_army_faction && r.key.kind == RuleKind::ArmyRule) continue;
            r.reason = std::string(kStale);
            continue;
        }
        if (rec->crucible) {
            // M171 (D-178): Crucible content is out (D-163 section 4, batch 4.3's ruling 4), whatever the army.
            r.status = RuleStatus::NotInPlay;
            r.reason = std::string(kCrucible);
            continue;
        }
        if (!rec->not_in_play.empty()) {
            // M167 (D-173): a rule that acts only in an army of another faction (D-163 section 4). In an army of that
            // faction it is a rule still to be written (its faction's batch).
            if (army_faction && iequals(rec->not_in_play, *army_faction)) continue;
            if (!army_faction && std::any_of(offered.begin(), offered.end(),
                                             [&](const std::string& f) { return iequals(rec->not_in_play, f); })) {
                continue;
            }
            r.status = RuleStatus::NotInPlay;
            r.reason = "D-173: not in play: needs the army faction " + rec->not_in_play;
            continue;
        }
        // M167 (D-173): a shared rule that is each datasheet's own ability holds whatever the army faction.
        if (r.reason.rfind("22.02", 0) == 0 && !rec->any_army_faction) continue;
        if (!rec->army_faction.empty() && army_faction && !iequals(rec->army_faction, *army_faction)) {
            r.reason = "22.02 (D-148): the rule needs the army faction " + rec->army_faction;
            continue;
        }
        const bool hand = has_hand_written(*rec);
        r.status = hand ? RuleStatus::HandWritten : RuleStatus::Record;
        r.reason = std::string(hand ? kHandWritten : kByRecord);
    }
}

// Army rules first, then detachment rules and stratagems, then each unit's rules (kind order within the unit's).
void order_rules(std::vector<InventoryRule>& rules) {
    std::stable_sort(rules.begin(), rules.end(), [](const InventoryRule& x, const InventoryRule& y) {
        const auto rank = [](const InventoryRule& r) {
            switch (r.key.kind) {
                case RuleKind::ArmyRule: return 0;
                case RuleKind::DetachmentRule: return 1;
                case RuleKind::Stratagem: return 2;
                default: return 3;
            }
        };
        return rank(x) < rank(y);
    });
}

}  // namespace

std::string fnv1a64(std::string_view text) {
    std::uint64_t h = 0xcbf29ce484222325ULL;
    for (const char c : text) {
        h ^= static_cast<std::uint64_t>(static_cast<unsigned char>(c));
        h *= 0x100000001b3ULL;
    }
    char buf[17];
    std::snprintf(buf, sizeof buf, "%016llx", static_cast<unsigned long long>(h));
    return std::string("fnv1a64:") + buf;
}

std::string_view to_string(RuleStatus s) { return kStatuses[static_cast<std::size_t>(s)]; }

std::optional<RuleStatus> rule_status_from_string(std::string_view s) {
    for (std::size_t i = 0; i < kStatuses.size(); ++i) {
        if (kStatuses[i] == s) return static_cast<RuleStatus>(i);
    }
    return std::nullopt;
}

int SideInventory::applied() const {
    return static_cast<int>(
        std::count_if(rules.begin(), rules.end(), [](const InventoryRule& r) { return is_applied(r.status); }));
}

int SideInventory::not_applied() const {
    return static_cast<int>(std::count_if(rules.begin(), rules.end(),
                                          [](const InventoryRule& r) { return r.status == RuleStatus::NotApplied; }));
}

int SideInventory::not_in_play() const {
    return static_cast<int>(std::count_if(rules.begin(), rules.end(),
                                          [](const InventoryRule& r) { return r.status == RuleStatus::NotInPlay; }));
}

SideInventory side_inventory(const InventorySide& side, const DatasheetResolver& resolve) {
    if (side.list == nullptr) throw DataError("D-147: the inventory needs a list");
    const ArmyList& list = *side.list;
    Builder b;
    std::optional<std::string> army_faction;
    if (list.roster && !list.roster->army_faction.empty()) army_faction = list.roster->army_faction;
    if (list.roster && side.catalogue != nullptr) {
        for (const std::string& name : list.roster->detachments) {
            for (const Detachment& d : side.catalogue->detachments) {
                if (d.name == name) add_detachment(b, d);
            }
        }
    }
    for (std::size_t i = 0; i < list.units.size(); ++i) {
        const ArmyUnit& u = list.units[i];
        const Datasheet ds = resolve(u.unit_file);
        add_datasheet(b, ds, datasheet_id(side.catalogue, u.unit_file), army_faction, true, &u.models, nullptr,
                      nullptr);
        if (u.enhancement && side.catalogue != nullptr) {
            if (const Enhancement* e = roster_enhancement(*side.catalogue, list, i)) {
                b.add(RuleKey{RuleKind::Enhancement, e->id, e->name, {}}, e->name, e->text, RuleStatus::NotApplied,
                      std::string(kNoRecord), ds.name);
            }
        }
    }
    order_rules(b.rules);
    apply_records(b.rules, side.records, army_faction);
    SideInventory out{std::move(b.rules), {}};
    if (army_faction) out.army_faction = *army_faction;
    return out;
}

CatalogueInventory catalogue_inventory(const Catalogue& catalogue, const DatasheetResolver& resolve,
                                       const RuleRecords* records) {
    Builder b;
    CatalogueInventory out;
    for (const Detachment& d : catalogue.detachments) add_detachment(b, d);
    for (const CatalogueDatasheet& d : catalogue.datasheets) {
        if (!d.path) continue;
        Datasheet ds;
        try {
            ds = resolve(*d.path);
        } catch (const DataError&) {
            continue;  // a datasheet the engine can't load (docs/dev/coverage/datasheets.md says why)
        }
        add_datasheet(b, ds, d.id, std::nullopt, false, nullptr, &out.not_selectable, &out.empty_links);
    }
    for (const Enhancement& e : catalogue.enhancements) {
        b.add(RuleKey{RuleKind::Enhancement, e.id, e.name, {}}, e.name, e.text, RuleStatus::NotApplied,
              std::string(kNoRecord), {});
    }
    order_rules(b.rules);
    apply_records(b.rules, records, std::nullopt, army_faction_keywords(catalogue));
    out.rules = std::move(b.rules);
    return out;
}

std::vector<InventoryRule> datasheet_inventory(const Catalogue& catalogue, const Datasheet& datasheet,
                                              const std::string& unit_file, const RuleRecords* records) {
    Builder b;
    add_datasheet(b, datasheet, datasheet_id(&catalogue, unit_file), std::nullopt, false, nullptr, nullptr, nullptr);
    order_rules(b.rules);
    apply_records(b.rules, records, std::nullopt, army_faction_keywords(catalogue));
    return std::move(b.rules);
}

std::vector<InventoryRule> roster_inventory(const Catalogue& catalogue, const RuleRecords* records) {
    Builder b;
    for (const Detachment& d : catalogue.detachments) add_detachment(b, d);
    for (const Enhancement& e : catalogue.enhancements) {
        b.add(RuleKey{RuleKind::Enhancement, e.id, e.name, {}}, e.name, e.text, RuleStatus::NotApplied,
              std::string(kNoRecord), {});
    }
    order_rules(b.rules);
    apply_records(b.rules, records, std::nullopt, army_faction_keywords(catalogue));
    return std::move(b.rules);
}

namespace {

// M168b (D-175): the datasheet files the applied records of an inventory add in play (place_unit's new units,
// use_datasheet's switch) that `list` has no unit of, each once, in the records' order.
std::vector<std::string> added_datasheets(const SideInventory& inventory, const RuleRecords& records, const ArmyList& list) {
    std::vector<std::string> out;
    const auto add = [&](const std::string& path) {
        const bool listed = std::any_of(list.units.begin(), list.units.end(), [&path](const ArmyUnit& u) {
            return unfrozen_path(canonical_unit_file(u.unit_file)) == unfrozen_path(path);  // D-145
        });
        if (!listed && std::find(out.begin(), out.end(), path) == out.end()) out.push_back(path);
    };
    for (const InventoryRule& r : inventory.rules) {
        if (r.status != RuleStatus::Record && r.status != RuleStatus::HandWritten) continue;
        const RuleRecord* rec = records.find(r.key);
        if (rec == nullptr) continue;
        for (const RecordEffect& e : rec->effects) {
            for (const RecordStep& st : e.steps) {
                const auto* p = std::get_if<RecordPlaceUnit>(&st);
                if (p != nullptr && p->what == PlaceWhat::Datasheet) add(p->datasheet);
            }
            for (const RecordBlock& b : e.blocks) {
                if (const auto* u = std::get_if<RecordUseDatasheet>(&b)) add(u->datasheet);
            }
        }
    }
    return out;
}

}  // namespace

void add_army_rules(Json& scenario, const ArmyList& a, const ArmyList& b, const std::vector<Faction>& factions,
                    const DatasheetResolver& resolve) {
    ArmyRulesState state;
    for (const Side side : {Side::A, Side::B}) {
        const ArmyList& list = side == Side::A ? a : b;
        const Faction* f = find_faction(factions, list.faction);
        const Catalogue* c = f != nullptr && f->loaded.data ? f->loaded.data.get() : nullptr;
        const RuleRecords* records = f != nullptr ? f->loaded.records.get() : nullptr;
        // M168b (D-175): the datasheets the side's records add in play (a new unit's, a datasheet switched to) join the
        // list the inventory reads, until none is new, so their rules are in the game too (the Blue Horrors' Split, the
        // Spore Mines' Floating Death).
        ArmyList grown = list;
        state.sides[side_index(side)] = side_inventory(InventorySide{&grown, c, records}, resolve);
        for (int round = 0; round < 3 && records != nullptr; ++round) {
            const std::vector<std::string> more = added_datasheets(state.sides[side_index(side)], *records, grown);
            if (more.empty()) break;
            for (const std::string& path : more) {
                ArmyUnit u;
                u.unit_file = path;
                grown.units.push_back(std::move(u));
            }
            state.sides[side_index(side)] = side_inventory(InventorySide{&grown, c, records}, resolve);
        }
        // M146 (D-148): the records of the rules a record applies, copied in (each once), so the game is self-contained.
        if (records == nullptr) continue;
        for (const InventoryRule& r : state.sides[side_index(side)].rules) {
            if (r.status != RuleStatus::Record && r.status != RuleStatus::HandWritten) continue;  // D-153
            const RuleRecord* rec = records->find(r.key);
            if (rec != nullptr && std::find(state.records.begin(), state.records.end(), *rec) == state.records.end()) {
                state.records.push_back(*rec);
            }
            // M203 (D-233, GR1): a rule granted by another rule brings the granted rule's record (attach_records
            // attaches it to the units the grant holds for).
            if (rec != nullptr) {
                for (const RecordEffect& e : rec->effects) {
                    for (const RecordBlock& blk : e.blocks) {
                        const auto* g = std::get_if<RecordGrant>(&blk);
                        if (g == nullptr || g->rule.empty()) continue;
                        const std::optional<std::size_t> gi = granted_rule_index(records->records, g->rule);
                        if (gi && std::find(state.records.begin(), state.records.end(), records->records[*gi]) ==
                                      state.records.end()) {
                            state.records.push_back(records->records[*gi]);
                        }
                    }
                }
            }
            // M166 (D-172): a wargear copy of an army rule brings the army rule's record (attach_records attaches it).
            std::string hand;
            if (rec != nullptr && has_hand_written(*rec, &hand) && hand == kArmyRuleCopy) {
                const RuleRecord* army = records->find(RuleKey{RuleKind::ArmyRule, {}, rec->key.name, {}});
                if (army != nullptr && std::find(state.records.begin(), state.records.end(), *army) == state.records.end()) {
                    state.records.push_back(*army);
                }
            }
        }
    }
    // M163 (D-169): the battle size, kept only when a record reads it (25.03: both lists share it, D-118).
    const auto reads_size = [](const RuleRecord& r) {
        return std::any_of(r.effects.begin(), r.effects.end(), [](const RecordEffect& e) {
            return std::any_of(e.steps.begin(), e.steps.end(), [](const RecordStep& st) {
                const auto* sel = std::get_if<RecordSelect>(&st);
                const auto* roll = std::get_if<RecordRollStep>(&st);  // M204 (D-234, AR1): a roll's maximum successes
                return (sel != nullptr && sel->count_strike_force != 0) ||
                       (roll != nullptr && roll->max_successes_strike_force != 0);
            });
        });
    };
    state.strike_force = a.battle_size == BattleSize::StrikeForce &&
                         std::any_of(state.records.begin(), state.records.end(), reads_size);
    scenario["army_rules"] = state;
}

// ---- JSON (strict; structure only) ----

void to_json(Json& j, const InventoryRule& v) {
    Json key{{"kind", std::string(to_string(v.key.kind))}};
    if (!v.key.id.empty()) key["id"] = v.key.id;
    if (!v.key.name.empty()) key["name"] = v.key.name;
    if (!v.key.entry.empty()) key["entry"] = v.key.entry;
    j = Json{{"key", key}, {"name", v.name}, {"hash", v.hash}};
    if (!v.units.empty()) j["units"] = v.units;
    j["status"] = std::string(to_string(v.status));
    j["reason"] = v.reason;
}

void from_json(const Json& j, InventoryRule& v) {
    for (auto it = j.begin(); it != j.end(); ++it) {
        static const std::array<std::string_view, 6> keys{"key", "name", "hash", "units", "status", "reason"};
        if (std::find(keys.begin(), keys.end(), it.key()) == keys.end()) {
            throw DataError("D-147: unknown inventory field '" + it.key() + "'");
        }
    }
    const Json& key = j.at("key");
    const auto kind = rule_kind_from_string(key.at("kind").get<std::string>());
    if (!kind) throw DataError("D-147: unknown rule kind '" + key.at("kind").get<std::string>() + "'");
    v.key.kind = *kind;
    v.key.id = key.value("id", std::string());
    v.key.name = key.value("name", std::string());
    v.key.entry = key.value("entry", std::string());
    v.name = j.at("name").get<std::string>();
    v.hash = j.at("hash").get<std::string>();
    v.units = j.value("units", std::vector<std::string>{});
    const auto status = rule_status_from_string(j.at("status").get<std::string>());
    if (!status) throw DataError("D-147: unknown rule status '" + j.at("status").get<std::string>() + "'");
    v.status = *status;
    v.reason = j.at("reason").get<std::string>();
}

void to_json(Json& j, const SideInventory& v) {
    j = Json{{"rules", v.rules}};
    if (!v.army_faction.empty()) j["army_faction"] = v.army_faction;  // M146 (D-148): omitted when empty
}

void from_json(const Json& j, SideInventory& v) {
    for (auto it = j.begin(); it != j.end(); ++it) {
        if (it.key() != "rules" && it.key() != "army_faction") {
            throw DataError("D-147: unknown inventory field '" + it.key() + "'");
        }
    }
    v.rules = j.at("rules").get<std::vector<InventoryRule>>();
    v.army_faction = j.value("army_faction", std::string());
}

void to_json(Json& j, const RecordAttachment& v) {
    j = Json{{"record", v.record}, {"side", v.side}};
    if (v.unit) j["unit"] = *v.unit;
    if (!v.models.empty()) j["models"] = v.models;
}

void from_json(const Json& j, RecordAttachment& v) {
    for (auto it = j.begin(); it != j.end(); ++it) {
        static const std::array<std::string_view, 4> keys{"record", "side", "unit", "models"};
        if (std::find(keys.begin(), keys.end(), it.key()) == keys.end()) {
            throw DataError("D-148: unknown attachment field '" + it.key() + "'");
        }
    }
    j.at("record").get_to(v.record);
    j.at("side").get_to(v.side);
    v.unit.reset();
    if (j.contains("unit")) v.unit = j.at("unit").get<UnitId>();
    v.models = j.value("models", std::vector<ModelId>{});
}

void to_json(Json& j, const ArmyRulesState& v) {
    j = Json{{"A", v.sides[0]}, {"B", v.sides[1]}};
    if (!v.records.empty()) j["records"] = v.records;          // M146 (D-148): omitted when empty
    if (!v.attachments.empty()) j["attachments"] = v.attachments;
    if (v.strike_force) j["strike_force"] = true;  // M163 (D-169)
    // M168b (D-175): each omitted when empty or 0.
    if (!v.templates.empty()) j["templates"] = v.templates;
    if (!v.model_templates.empty()) j["model_templates"] = v.model_templates;
    if (!v.swaps.empty()) j["swaps"] = v.swaps;
    if (v.next_unit != 0) j["next_unit"] = v.next_unit;
    if (v.next_model != 0) j["next_model"] = v.next_model;
}

void to_json(Json& j, const UnitTemplate& v) {
    j = Json{{"side", v.side}, {"key", v.key}, {"unit", v.unit}};
    if (!v.attachments.empty()) j["attachments"] = v.attachments;
}
void from_json(const Json& j, UnitTemplate& v) {
    j.at("side").get_to(v.side);
    j.at("key").get_to(v.key);
    j.at("unit").get_to(v.unit);
    v.attachments = j.value("attachments", std::vector<RecordAttachment>{});
}
void to_json(Json& j, const ModelTemplate& v) { j = Json{{"unit", v.unit}, {"model", v.model}}; }
void from_json(const Json& j, ModelTemplate& v) {
    j.at("unit").get_to(v.unit);
    j.at("model").get_to(v.model);
}
void to_json(Json& j, const AbilitySwap& v) {
    j = Json{{"record", v.record}, {"side", v.side}, {"unit", v.unit}, {"model", v.model}, {"removed", v.removed},
             {"added", v.added}};
}
void from_json(const Json& j, AbilitySwap& v) {
    j.at("record").get_to(v.record);
    j.at("side").get_to(v.side);
    j.at("unit").get_to(v.unit);
    j.at("model").get_to(v.model);
    j.at("removed").get_to(v.removed);
    j.at("added").get_to(v.added);
}

void from_json(const Json& j, ArmyRulesState& v) {
    for (auto it = j.begin(); it != j.end(); ++it) {
        static const std::array<std::string_view, 10> keys{"A",         "B",          "records",   "attachments",
                                                           "strike_force", "templates", "model_templates", "swaps",
                                                           "next_unit", "next_model"};
        if (std::find(keys.begin(), keys.end(), it.key()) == keys.end()) {
            throw DataError("D-147: unknown army rules field '" + it.key() + "'");
        }
    }
    v.sides[0] = j.at("A").get<SideInventory>();
    v.sides[1] = j.at("B").get<SideInventory>();
    v.records = j.value("records", std::vector<RuleRecord>{});
    v.attachments = j.value("attachments", std::vector<RecordAttachment>{});
    v.strike_force = j.value("strike_force", false);  // M163 (D-169)
    v.templates = j.value("templates", std::vector<UnitTemplate>{});  // M168b (D-175)
    v.model_templates = j.value("model_templates", std::vector<ModelTemplate>{});
    v.swaps = j.value("swaps", std::vector<AbilitySwap>{});
    v.next_unit = j.value("next_unit", std::uint32_t{0});
    v.next_model = j.value("next_model", std::uint32_t{0});
    for (const RecordAttachment& a : v.attachments) {
        if (a.record >= v.records.size()) throw DataError("D-148: an attachment names a record that isn't there");
    }
}

}  // namespace wh40k::core
