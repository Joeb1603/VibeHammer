#include "core/data/army_list.hpp"

#include "core/data/attachment.hpp"

#include <algorithm>
#include <cctype>
#include <map>
#include <memory>
#include <set>
#include <span>
#include <utility>

#include "core/data/army_rules.hpp"
#include "core/data/rule_records.hpp"
#include "core/data/catalogue.hpp"
#include "core/data/load_error.hpp"
#include "core/data/muster.hpp"
#include "core/data/random_unit.hpp"
#include "core/data/rules_inventory.hpp"
#include "core/data/text_file.hpp"
#include "core/data/unit_files.hpp"
#include "core/data/zone_layout.hpp"
#include "core/geometry/units.hpp"
#include "core/model/transport_rules.hpp"
#include "core/rules/attacks.hpp"

namespace wh40k::core {

using Json = nlohmann::json;
using OrderedJson = nlohmann::ordered_json;

namespace {

constexpr int kArmyFormat = 1;
constexpr int kArmyFormatRoster = 2;  // M139 (D-141): with the roster (25.01-25.04)
constexpr const char* kArmyKind = "vibehammer-army";
constexpr const char* kFactionsKind = "vibehammer-factions";

using detail::SplitMix64;  // M142 (D-144): core/data/random_unit.hpp

bool iequals(std::string_view a, std::string_view b) {
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) {
               return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y));
           });
}

bool has_sheet_keyword(const Datasheet& ds, std::string_view keyword) {
    const auto match = [&](const std::string& k) { return iequals(k, keyword); };
    return std::any_of(ds.keywords.begin(), ds.keywords.end(), match) ||
           std::any_of(ds.faction_keywords.begin(), ds.faction_keywords.end(), match);
}

// M116 (D-118): the list's points limit: `points_limit` when given (> 0), else its battle size's (25.03).
int limit_of(const ArmyList& list, int points_limit) {
    return points_limit > 0 ? points_limit : battle_size_points(list.battle_size);
}

std::string quoted_list(const std::vector<std::string>& names) {
    std::string out;
    for (std::size_t i = 0; i < names.size(); ++i) {
        out += (i == 0 ? "" : i + 1 == names.size() ? " and " : ", ") + ("'" + names[i] + "'");
    }
    return out;
}

std::string ordinal(int n) {
    const int tens = n % 100;
    const char* suffix = (tens >= 11 && tens <= 13) ? "th" : n % 10 == 1 ? "st" : n % 10 == 2 ? "nd" : n % 10 == 3 ? "rd" : "th";
    return std::to_string(n) + suffix;
}

// ---- Loadouts: one choice per slot of a model type ----

struct Loadout {
    std::vector<std::size_t> options;  // per slot
    std::vector<std::string> weapons;  // fixed weapons, then the options' weapons in slot order
    std::vector<std::string> option_names;
};

Loadout make_loadout(const ModelWargear& w, const std::vector<std::size_t>& options) {
    Loadout l;
    l.options = options;
    l.weapons = loadout_weapons(w, options);
    for (std::size_t s = 0; s < options.size(); ++s) l.option_names.push_back(w.slots[s].options[options[s]].name);
    return l;
}

// Every combination of slot options, the first slot varying slowest.
std::vector<Loadout> all_loadouts(const ModelWargear& w) {
    std::vector<Loadout> out;
    std::vector<std::size_t> idx(w.slots.size(), 0);
    if (std::any_of(w.slots.begin(), w.slots.end(), [](const WargearSlot& s) { return s.options.empty(); })) {
        return out;
    }
    while (true) {
        out.push_back(make_loadout(w, idx));
        std::size_t s = idx.size();
        while (s > 0) {
            --s;
            if (++idx[s] < w.slots[s].options.size()) break;
            idx[s] = 0;
            if (s == 0) return out;
        }
        if (idx.empty()) return out;
    }
}

// How many of the limit's things one model with these weapons / options counts (a model-type limit counts no
// models: it is a unit limit).
int count_in_model(const WargearLimit& l, const std::vector<std::string>& weapons,
                   const std::vector<std::string>& option_names) {
    int n = 0;
    if (l.counts == LimitCounts::Weapons) {
        for (const std::string& w : weapons) n += std::find(l.names.begin(), l.names.end(), w) != l.names.end() ? 1 : 0;
    } else if (l.counts == LimitCounts::Option) {
        for (const std::string& o : option_names) n += o == l.names.front() ? 1 : 0;
    }
    return n;
}

std::string limit_what(const WargearLimit& l) {
    switch (l.counts) {
        case LimitCounts::Weapons:
            return l.names.size() == 1 ? "'" + l.names.front() + "'" : quoted_list(l.names) + " in all";
        case LimitCounts::Option:
            return "model(s) with the option '" + l.names.front() + "'";
        case LimitCounts::ModelType:
            return l.names.size() == 1 ? "'" + l.names.front() + "' model(s)" : quoted_list(l.names) + " models in all";
    }
    return "";
}

// D-079: a model's own limits.
std::optional<std::string> model_limit_problem(const ModelWargear& w, const std::vector<std::string>& weapons,
                                               const std::vector<std::string>& option_names) {
    for (const WargearLimit& l : w.limits) {
        const int n = count_in_model(l, weapons, option_names);
        if (n > l.max) {
            return "D-079: each '" + w.model_type + "' may carry at most " + std::to_string(l.max) + " " +
                   limit_what(l) + " (it carries " + std::to_string(n) + ")";
        }
    }
    return std::nullopt;
}

bool loadout_pickable(const Datasheet& ds, const ModelWargear& w, const Loadout& l) {
    for (const std::string& weapon : l.weapons) {
        if (weapon_refusal(ds, weapon)) return false;
    }
    return !model_limit_problem(w, l.weapons, l.option_names);
}

// The playable loadouts of a model type, in all_loadouts order.
std::vector<Loadout> playable_loadouts(const Datasheet& ds, const ModelWargear& w) {
    std::vector<Loadout> out;
    for (Loadout& l : all_loadouts(w)) {
        if (loadout_pickable(ds, w, l)) out.push_back(std::move(l));
    }
    return out;
}

// D-079: per slot the BSData default if pickable, else the first pickable option; if that breaks a per-model limit,
// the first playable loadout. nullopt: the model type is unavailable.
std::optional<Loadout> default_loadout(const Datasheet& ds, const ModelWargear& w) {
    std::vector<std::size_t> choice;
    bool ok = true;
    for (const WargearSlot& s : w.slots) {
        std::optional<std::size_t> pick;
        for (std::size_t i = 0; i < s.options.size(); ++i) {
            if (s.default_option && s.options[i].name == *s.default_option && !option_refusal(ds, s.options[i])) pick = i;
        }
        for (std::size_t i = 0; i < s.options.size() && !pick; ++i) {
            if (!option_refusal(ds, s.options[i])) pick = i;
        }
        if (!pick) {
            ok = false;
            break;
        }
        choice.push_back(*pick);
    }
    if (ok) {
        Loadout l = make_loadout(w, choice);
        if (loadout_pickable(ds, w, l)) return l;
    }
    std::vector<Loadout> playable = playable_loadouts(ds, w);
    if (playable.empty()) return std::nullopt;
    return playable.front();
}

// The unit limits' counts over models given as (model type wargear, loadout weapons, option names, count).
struct CountedModels {
    const ModelWargear* wargear;
    const std::vector<std::string>* weapons;
    const std::vector<std::string>* option_names;
    int count;
};

int count_in_unit(const WargearLimit& l, const std::vector<CountedModels>& models) {
    int n = 0;
    for (const CountedModels& m : models) {
        const int per_model = l.counts == LimitCounts::ModelType
                                  ? (std::find(l.names.begin(), l.names.end(), m.wargear->model_type) != l.names.end()
                                         ? 1
                                         : 0)
                                  : count_in_model(l, *m.weapons, *m.option_names);
        n += per_model * m.count;
    }
    return n;
}

std::optional<std::string> unit_limit_problem(const ListBuilding& lb, const std::vector<CountedModels>& models,
                                              int unit_size) {
    for (const WargearLimit& l : lb.unit_limits) {
        const int n = count_in_unit(l, models);
        const int max = limit_max(l, unit_size);
        if (n > max) {
            return "D-079: a unit of " + std::to_string(unit_size) + " models may have at most " + std::to_string(max) +
                   " " + limit_what(l) + " (it has " + std::to_string(n) + ")";
        }
    }
    return std::nullopt;
}

std::vector<Base> unit_bases(const Datasheet& ds, const ArmyUnit& unit) {
    std::vector<Base> bases;
    for (const ArmyModelGroup& g : unit.models) {
        const ModelTypeSheet* mt = ds.find_model_type(g.type);
        if (mt == nullptr) continue;
        for (int i = 0; i < g.count; ++i) bases.push_back(mt->base);
    }
    return bases;
}

Battlefield custom_field() {
    return Battlefield{inches_to_mm(kCustomBattleWidthIn), inches_to_mm(kCustomBattleDepthIn)};
}

DeploymentZone custom_zone(Side side) {
    return DeploymentZone{side == Side::A ? BattlefieldEdge::South : BattlefieldEdge::North,
                          inches_to_mm(kCustomBattleZoneDepthIn)};
}

// ---- Random units ----

// M185 (D-211): the names of the slots marked "identical" by any model type of the datasheet.
std::set<std::string> identical_slot_names(const ListBuilding& lb) {
    std::set<std::string> out;
    for (const ModelWargear& w : lb.wargear) {
        for (const WargearSlot& slot : w.slots) {
            if (slot.identical) out.insert(slot.name);
        }
    }
    return out;
}

struct TypeChoices {
    const ModelTypeSheet* sheet = nullptr;
    const ModelWargear* wargear = nullptr;
    std::vector<Loadout> loadouts;  // playable
};

std::optional<ArmyUnit> random_unit_once(const Datasheet& ds, const std::string& file, SplitMix64& rng) {
    const ListBuilding& lb = *ds.list_building;
    std::vector<TypeChoices> types;
    for (const ModelTypeSheet& mt : ds.model_types) {
        const ModelWargear* w = lb.find_wargear(mt.name);
        if (w == nullptr) return std::nullopt;
        types.push_back(TypeChoices{&mt, w, playable_loadouts(ds, *w)});
    }
    const int n = ds.min_models + static_cast<int>(rng.below(static_cast<std::size_t>(ds.max_models - ds.min_models + 1)));
    std::vector<std::pair<std::size_t, std::size_t>> picks;  // (type, loadout)
    std::vector<int> counts(types.size(), 0);
    const auto limits_ok = [&] {
        std::vector<CountedModels> models;
        for (const auto& [t, l] : picks) {
            models.push_back(CountedModels{types[t].wargear, &types[t].loadouts[l].weapons,
                                           &types[t].loadouts[l].option_names, 1});
        }
        return !unit_limit_problem(lb, models, n);
    };
    // M185 (D-211): a slot "identical" binds every model of the unit with a slot of that name (another model type's
    // too, the Aggressor Sergeant's with the Aggressors'): each takes the option of the same name as the first one drawn.
    const std::set<std::string> same = identical_slot_names(lb);
    const auto same_as_first = [&](std::size_t t, std::size_t l) {
        const ModelWargear& w = *types[t].wargear;
        for (std::size_t s = 0; s < w.slots.size(); ++s) {
            if (same.count(w.slots[s].name) == 0) continue;
            const std::string& option = w.slots[s].options[types[t].loadouts[l].options[s]].name;
            for (const auto& [t2, l2] : picks) {
                const ModelWargear& w2 = *types[t2].wargear;
                for (std::size_t s2 = 0; s2 < w2.slots.size(); ++s2) {
                    if (w2.slots[s2].name == w.slots[s].name &&
                        w2.slots[s2].options[types[t2].loadouts[l2].options[s2]].name != option) {
                        return false;
                    }
                }
            }
        }
        return true;
    };
    const auto try_add = [&](std::size_t t) {
        if (types[t].loadouts.empty() || counts[t] >= types[t].sheet->max) return false;
        const bool identical = std::any_of(types[t].wargear->slots.begin(), types[t].wargear->slots.end(),
                                           [&](const WargearSlot& s) { return same.count(s.name) != 0; });
        if (identical) {
            std::vector<std::size_t> fitting;
            for (std::size_t l = 0; l < types[t].loadouts.size(); ++l) {
                if (same_as_first(t, l)) fitting.push_back(l);
            }
            if (fitting.empty()) return false;
            picks.emplace_back(t, fitting[rng.below(fitting.size())]);
        } else {
            picks.emplace_back(t, rng.below(types[t].loadouts.size()));
        }
        if (!limits_ok()) {
            picks.pop_back();
            return false;
        }
        ++counts[t];
        return true;
    };
    for (std::size_t t = 0; t < types.size(); ++t) {
        for (int k = 0; k < types[t].sheet->min; ++k) {
            bool added = false;
            for (int tries = 0; tries < 12 && !added; ++tries) added = try_add(t);
            if (!added) return std::nullopt;
        }
    }
    while (static_cast<int>(picks.size()) < n) {
        bool added = false;
        for (int tries = 0; tries < 16 && !added; ++tries) added = try_add(rng.below(types.size()));
        if (!added) break;
    }
    // Groups: by model type in model_types order, then by loadout.
    std::map<std::pair<std::size_t, std::size_t>, int> grouped;
    for (const auto& p : picks) ++grouped[p];
    ArmyUnit unit;
    unit.unit_file = file;
    for (const auto& [key, count] : grouped) {
        unit.models.push_back(ArmyModelGroup{types[key.first].sheet->name, count, types[key.first].loadouts[key.second].weapons});
    }
    if (!unit_problems(ds, unit).empty()) return std::nullopt;
    return unit;
}

[[noreturn]] void bad_army(const std::string& what) { throw DataError("army: " + what); }

}  // namespace

std::optional<ArmyUnit> detail::random_unit(const Datasheet& ds, const std::string& file, SplitMix64& rng) {
    for (int tries = 0; tries < 20; ++tries) {
        if (auto u = random_unit_once(ds, file, rng)) return u;
    }
    return default_unit(ds, file);
}

// ---- JSON ----

void to_json(Json& j, const ArmyModelGroup& v) {
    j = Json{{"type", v.type}, {"count", v.count}, {"weapons", v.weapons}};
}
void from_json(const Json& j, ArmyModelGroup& v) {
    v.type = j.at("type").get<std::string>();
    v.count = j.at("count").get<int>();
    v.weapons = j.at("weapons").get<std::vector<std::string>>();
}
void to_json(Json& j, const ArmyEnhancement& v) {
    j = Json{{"name", v.name}};
    if (v.detachment) j["detachment"] = *v.detachment;
    if (v.model) j["model"] = *v.model;
}
void from_json(const Json& j, ArmyEnhancement& v) {
    // M139 (D-141): 25.04.
    if (!j.is_object()) bad_army("25.04 (D-141): an 'enhancement' must be an object {\"name\", \"detachment\", \"model\"}");
    for (const auto& [key, value] : j.items()) {
        if (key != "name" && key != "detachment" && key != "model") {
            bad_army("25.04 (D-141): an 'enhancement' has no field '" + key + "'");
        }
    }
    if (!j.contains("name") || !j.at("name").is_string() || j.at("name").get<std::string>().empty()) {
        bad_army("25.04 (D-141): an 'enhancement' needs a 'name'");
    }
    v.name = j.at("name").get<std::string>();
    v.detachment.reset();
    if (j.contains("detachment")) {
        if (!j.at("detachment").is_string()) bad_army("25.04 (D-141): an enhancement's 'detachment' must be a name");
        v.detachment = j.at("detachment").get<std::string>();
    }
    v.model.reset();
    if (j.contains("model")) {
        if (!j.at("model").is_string()) bad_army("25.04 (D-141): an enhancement's 'model' must be a model type");
        v.model = j.at("model").get<std::string>();
    }
}
void to_json(Json& j, const ArmyWarlord& v) { j = Json{{"unit", v.unit}, {"model", v.model}}; }
void from_json(const Json& j, ArmyWarlord& v) {
    // M139 (D-141): 25.04.
    if (!j.is_object() || !j.contains("unit") || !j.contains("model") || j.size() != 2 ||
        !j.at("unit").is_number_integer() || j.at("unit").get<std::int64_t>() < 0 || !j.at("model").is_string()) {
        bad_army("25.04 (D-141): 'warlord' must be {\"unit\": a unit's index, \"model\": its model type}");
    }
    v.unit = static_cast<std::size_t>(j.at("unit").get<std::int64_t>());
    v.model = j.at("model").get<std::string>();
}
void to_json(Json& j, const ArmyUnit& v) {
    j = Json{{"unit_file", v.unit_file}, {"models", v.models}};
    if (v.attached_to) j["attached_to"] = *v.attached_to;  // D-109: omitted when not attached
    if (v.reserves) j["reserves"] = true;                  // D-112: omitted when false
    if (v.embarked_in) j["embarked_in"] = *v.embarked_in;  // D-113: omitted when not embarked
    if (v.enhancement) j["enhancement"] = *v.enhancement;  // D-141: omitted when none
    if (v.mark) j["mark"] = *v.mark;                       // D-168: omitted when none
    if (!v.selected.empty()) j["selected"] = v.selected;   // D-174: omitted when none
    if (v.split) j["split"] = true;                        // D-199: omitted when false
}
void from_json(const Json& j, ArmyUnit& v) {
    v.unit_file = canonical_unit_file(j.at("unit_file").get<std::string>());  // D-137: an old flat path reads as new
    v.attached_to.reset();
    if (j.contains("attached_to")) {
        const Json& a = j.at("attached_to");
        if (!a.is_number_integer() || a.get<std::int64_t>() < 0) bad_army("19.01 (D-109): 'attached_to' must be a unit's index");
        v.attached_to = static_cast<std::size_t>(a.get<std::int64_t>());
    }
    v.reserves = false;
    if (j.contains("reserves")) {
        const Json& r = j.at("reserves");
        if (!r.is_boolean()) bad_army("20.01 (D-112): 'reserves' must be true or false");
        v.reserves = r.get<bool>();
    }
    v.embarked_in.reset();
    if (j.contains("embarked_in")) {
        const Json& e = j.at("embarked_in");
        if (!e.is_number_integer() || e.get<std::int64_t>() < 0) bad_army("18.01 (D-113): 'embarked_in' must be a unit's index");
        v.embarked_in = static_cast<std::size_t>(e.get<std::int64_t>());
    }
    v.enhancement.reset();
    if (j.contains("enhancement")) v.enhancement = j.at("enhancement").get<ArmyEnhancement>();  // D-141 (format 2 only)
    v.mark.reset();
    if (j.contains("mark")) {  // D-168 (format 2 only)
        const Json& m = j.at("mark");
        if (!m.is_string() || m.get<std::string>().empty()) bad_army("25.04 (D-168): 'mark' must be a keyword");
        v.mark = m.get<std::string>();
    }
    v.selected.clear();
    if (j.contains("selected")) {  // D-174 (format 2 only)
        const Json& sel = j.at("selected");
        if (!sel.is_array() || sel.empty() ||
            std::any_of(sel.begin(), sel.end(), [](const Json& x) { return !x.is_string() || x.get<std::string>().empty(); })) {
            bad_army("25.04 (D-174): 'selected' must list the detachment rules that selected the unit");
        }
        v.selected = sel.get<std::vector<std::string>>();
    }
    v.split = false;
    if (j.contains("split")) {  // D-199 (format 2 only)
        if (j.at("split") != true) bad_army("25.04 (D-199): 'split' must be true or omitted");
        v.split = true;
    }
    v.models = j.at("models").get<std::vector<ArmyModelGroup>>();
}
void to_json(Json& j, const ArmyList& v) {
    j = Json{{"format", v.roster ? kArmyFormatRoster : kArmyFormat},
             {"kind", kArmyKind},
             {"name", v.name},
             {"faction", v.faction},
             {"units", v.units}};
    if (v.battle_size != BattleSize::Incursion) j["battle_size"] = battle_size_json_name(v.battle_size);  // D-118
    if (v.roster) {
        // M139 (D-141): format 2's roster.
        if (!v.roster->army_faction.empty()) j["army_faction"] = v.roster->army_faction;
        j["detachments"] = v.roster->detachments;
        if (v.roster->disposition) j["disposition"] = force_disposition_name(*v.roster->disposition);
        if (v.roster->warlord) j["warlord"] = *v.roster->warlord;
    }
}
void from_json(const Json& j, ArmyList& v) {
    if (!j.is_object() || !j.contains("kind") || !j.at("kind").is_string() || j.at("kind").get<std::string>() != kArmyKind) {
        bad_army("D-079: not an army list (\"kind\" must be \"" + std::string(kArmyKind) + "\")");
    }
    const bool format_ok = j.contains("format") && j.at("format").is_number_integer() &&
                           (j.at("format").get<int>() == kArmyFormat || j.at("format").get<int>() == kArmyFormatRoster);
    if (!format_ok) {
        bad_army("D-079: unsupported army list format " + (j.contains("format") ? j.at("format").dump() : "(none)"));
    }
    const bool roster = j.at("format").get<int>() == kArmyFormatRoster;
    static constexpr const char* kRosterKeys[] = {"army_faction", "detachments", "disposition", "warlord"};
    if (!roster) {
        // M139 (D-141): a format-1 list keeps D-079's form: the roster's fields are format 2's.
        for (const char* key : kRosterKeys) {
            if (j.contains(key)) bad_army(std::string("25.01 (D-141): '") + key + "' is a format-2 field (\"format\": 2)");
        }
    } else {
        // M139 (D-141): format 2 is strict, so a field the engine doesn't read is never ignored.
        static constexpr const char* kKeys[] = {"format", "kind",         "name",        "faction",     "battle_size",
                                                "units",  "army_faction", "detachments", "disposition", "warlord"};
        for (const auto& [key, value] : j.items()) {
            if (std::find(std::begin(kKeys), std::end(kKeys), key) == std::end(kKeys)) {
                bad_army("25.01 (D-141): a format-2 army list has no field '" + key + "'");
            }
        }
        if (j.contains("units") && j.at("units").is_array()) {
            static constexpr const char* kUnitKeys[] = {"unit_file", "attached_to", "reserves",
                                                        "embarked_in", "enhancement", "mark", "selected", "split",
                                                        "models"};
            for (const Json& u : j.at("units")) {
                if (!u.is_object()) continue;
                for (const auto& [key, value] : u.items()) {
                    if (std::find(std::begin(kUnitKeys), std::end(kUnitKeys), key) == std::end(kUnitKeys)) {
                        bad_army("25.01 (D-141): a format-2 army list's unit has no field '" + key + "'");
                    }
                }
            }
        }
    }
    v.name = j.at("name").get<std::string>();
    v.faction = j.at("faction").get<std::string>();
    v.units = j.at("units").get<std::vector<ArmyUnit>>();
    v.battle_size = BattleSize::Incursion;
    if (j.contains("battle_size")) {
        // M116 (D-118): 25.03.
        const Json& b = j.at("battle_size");
        const std::optional<BattleSize> size = b.is_string() ? battle_size_from_json_name(b.get<std::string>()) : std::nullopt;
        if (!size) bad_army("25.03 (D-118): 'battle_size' must be \"incursion\" or \"strike_force\", not " + b.dump());
        v.battle_size = *size;
    }
    v.roster.reset();
    if (!roster) {
        for (const ArmyUnit& u : v.units) {
            if (u.enhancement) bad_army("25.04 (D-141): 'enhancement' is a format-2 field (\"format\": 2)");
            if (u.mark) bad_army("25.04 (D-168): 'mark' is a format-2 field (\"format\": 2)");
            if (!u.selected.empty()) bad_army("25.04 (D-174): 'selected' is a format-2 field (\"format\": 2)");
            if (u.split) bad_army("25.04 (D-199): 'split' is a format-2 field (\"format\": 2)");
        }
        return;
    }
    ArmyRoster r;
    if (j.contains("army_faction")) {
        // 25.02.
        if (!j.at("army_faction").is_string()) bad_army("25.02 (D-141): 'army_faction' must be a faction keyword");
        r.army_faction = j.at("army_faction").get<std::string>();
    }
    // 25.04: "Record your selected detachments on your army roster".
    if (!j.contains("detachments") || !j.at("detachments").is_array()) {
        bad_army("25.04 (D-141): a format-2 army list records its 'detachments' (a list of names)");
    }
    for (const Json& d : j.at("detachments")) {
        if (!d.is_string()) bad_army("25.04 (D-141): a detachment is named by a string, not " + d.dump());
        r.detachments.push_back(d.get<std::string>());
    }
    if (j.contains("disposition")) {
        // The Companion's step 1.
        const Json& d = j.at("disposition");
        r.disposition = d.is_string() ? force_disposition_from_name(d.get<std::string>()) : std::nullopt;
        if (!r.disposition) bad_army("D-141: 'disposition' must be a force disposition (the Companion's step 1), not " + d.dump());
    }
    if (j.contains("warlord")) r.warlord = j.at("warlord").get<ArmyWarlord>();  // 25.04
    v.roster = std::move(r);
}
void to_json(Json& j, const Faction& v) {
    j = Json{{"id", v.id},
             {"name", v.name},
             {"faction_keyword", v.faction_keyword},
             {"unit_files", v.unit_files},
             {"default_army", v.default_army}};
    if (!v.strike_force_army.empty()) j["strike_force_army"] = v.strike_force_army;  // D-118
    if (!v.starting_army.empty()) j["starting_army"] = v.starting_army;              // D-297
    if (!v.catalogue.empty()) j["catalogue"] = v.catalogue;                          // D-141
}
void from_json(const Json& j, Faction& v) {
    v.id = j.at("id").get<std::string>();
    v.name = j.at("name").get<std::string>();
    v.faction_keyword = j.at("faction_keyword").get<std::string>();
    v.unit_files = j.at("unit_files").get<std::vector<std::string>>();
    for (std::string& f : v.unit_files) f = canonical_unit_file(f);  // D-137
    v.default_army = j.at("default_army").get<std::string>();
    v.strike_force_army = j.contains("strike_force_army") ? j.at("strike_force_army").get<std::string>() : "";  // D-118
    v.starting_army = j.contains("starting_army") ? j.at("starting_army").get<std::string>() : "";  // D-297
    v.catalogue = j.contains("catalogue") ? j.at("catalogue").get<std::string>() : "";  // D-141
    v.loaded = {};
}

int battle_size_points(BattleSize size) noexcept {
    return size == BattleSize::StrikeForce ? kStrikeForcePointsLimit : kIncursionPointsLimit;
}

int battle_size_dp(BattleSize size) noexcept { return size == BattleSize::StrikeForce ? 3 : 2; }

int battle_size_enhancement_limit(BattleSize size) noexcept { return size == BattleSize::StrikeForce ? 4 : 2; }

std::string_view battle_size_name(BattleSize size) noexcept {
    return size == BattleSize::StrikeForce ? "Strike Force" : "Incursion";
}

std::string_view battle_size_json_name(BattleSize size) noexcept {
    return size == BattleSize::StrikeForce ? "strike_force" : "incursion";
}

std::optional<BattleSize> battle_size_from_json_name(std::string_view name) noexcept {
    if (name == "incursion") return BattleSize::Incursion;
    if (name == "strike_force") return BattleSize::StrikeForce;
    return std::nullopt;
}

int unit_limit(const Datasheet& sheet, BattleSize size) noexcept {
    if (!sheet.list_building) return 0;
    const int limit = size == BattleSize::StrikeForce ? sheet.list_building->max_copies_default
                                                      : sheet.list_building->max_copies_incursion;
    // 25.03: "every EPIC HERO has a unit limit of 1, regardless of the battle size".
    return has_sheet_keyword(sheet, "Epic Hero") ? std::min(limit, 1) : limit;
}

int roster_unit_limit(const Datasheet& sheet, BattleSize size) noexcept {
    // 25.03: the table's Unit Limit; "The unit limit for BATTLELINE and DEDICATED TRANSPORT units is double the relevant
    // amount shown above, and every EPIC HERO has a unit limit of 1, regardless of the battle size".
    int limit = size == BattleSize::StrikeForce ? 3 : 2;
    if (has_sheet_keyword(sheet, "Battleline") || has_sheet_keyword(sheet, "Dedicated Transport")) limit *= 2;
    if (has_sheet_keyword(sheet, "Epic Hero")) limit = 1;
    // D-141 (own decision): BSData's force limit where it is lower is the datasheet's own restriction (25.04).
    if (sheet.list_building) {
        const int bsdata = size == BattleSize::StrikeForce ? sheet.list_building->max_copies_default
                                                           : sheet.list_building->max_copies_incursion;
        if (bsdata > 0) limit = std::min(limit, bsdata);
    }
    return limit;
}

std::string army_file_text(const ArmyList& list) {
    OrderedJson j;
    j["format"] = list.roster ? kArmyFormatRoster : kArmyFormat;  // D-141
    j["kind"] = kArmyKind;
    j["name"] = list.name;
    j["faction"] = list.faction;
    if (list.battle_size != BattleSize::Incursion) j["battle_size"] = battle_size_json_name(list.battle_size);  // D-118
    if (list.roster) {
        // M139 (D-141): format 2's roster, after the battle size.
        if (!list.roster->army_faction.empty()) j["army_faction"] = list.roster->army_faction;
        j["detachments"] = list.roster->detachments;
        if (list.roster->disposition) j["disposition"] = force_disposition_name(*list.roster->disposition);
        if (list.roster->warlord) {
            OrderedJson w;
            w["unit"] = list.roster->warlord->unit;
            w["model"] = list.roster->warlord->model;
            j["warlord"] = std::move(w);
        }
    }
    j["units"] = OrderedJson::array();
    for (const ArmyUnit& u : list.units) {
        OrderedJson uj;
        uj["unit_file"] = u.unit_file;
        if (u.attached_to) uj["attached_to"] = *u.attached_to;  // D-109 (M107)
        if (u.reserves) uj["reserves"] = true;                  // D-112 (M110)
        if (u.embarked_in) uj["embarked_in"] = *u.embarked_in;  // D-113 (M111)
        if (u.enhancement) {                                    // D-141 (M139)
            OrderedJson ej;
            ej["name"] = u.enhancement->name;
            if (u.enhancement->detachment) ej["detachment"] = *u.enhancement->detachment;
            if (u.enhancement->model) ej["model"] = *u.enhancement->model;
            uj["enhancement"] = std::move(ej);
        }
        if (u.mark) uj["mark"] = *u.mark;  // D-168 (M162)
        if (!u.selected.empty()) uj["selected"] = u.selected;  // D-174 (M168)
        if (u.split) uj["split"] = true;                        // D-199 (M181b)
        uj["models"] = OrderedJson::array();
        for (const ArmyModelGroup& g : u.models) {
            OrderedJson gj;
            gj["type"] = g.type;
            gj["count"] = g.count;
            gj["weapons"] = g.weapons;
            uj["models"].push_back(std::move(gj));
        }
        j["units"].push_back(std::move(uj));
    }
    return j.dump(2) + "\n";
}

ArmyList load_army(const std::filesystem::path& path) {
    const Json j = read_json_file(path);
    try {
        return j.get<ArmyList>();
    } catch (const Json::exception& e) {
        bad_army(path.string() + ": " + e.what());
    }
}

void save_army(const ArmyList& list, const std::filesystem::path& path) {
    write_text_file(path, army_file_text(list));  // D-183: whole or not at all
}

std::vector<Faction> load_factions(const std::filesystem::path& repo_root) {
    const std::filesystem::path path = repo_root / "data" / "factions.json";
    const Json j = read_json_file(path);
    try {
        if (!j.is_object() || j.value("kind", std::string()) != kFactionsKind || j.value("format", 0) != 1) {
            throw DataError("factions: " + path.string() + " is not a format 1 \"" + kFactionsKind + "\" file");
        }
        std::vector<Faction> out = j.at("factions").get<std::vector<Faction>>();
        std::set<std::string> ids;
        for (const Faction& f : out) {
            if (f.id.empty() || !ids.insert(f.id).second) {
                throw DataError("factions: D-079: faction ids must be unique and not empty ('" + f.id + "')");
            }
            if (f.unit_files.empty()) throw DataError("factions: D-079: faction '" + f.id + "' has no datasheets");
        }
        std::shared_ptr<const RuleRecords> records;  // M146 (D-148): one copy for every faction
        for (Faction& f : out) {
            // M139 (D-141): the catalogue a format-2 list of the faction is checked against (25.02-25.04).
            if (!f.catalogue.empty()) {
                f.loaded.data = std::make_shared<const Catalogue>(load_catalogue(repo_root, f.catalogue));
                if (!records) records = shared_rule_records(repo_root);
                f.loaded.records = records;
                if (f.loaded.data->library) throw DataError("factions: D-141: '" + f.catalogue + "' is a library");
            }
        }
        return out;
    } catch (const Json::exception& e) {
        throw DataError("factions: " + path.string() + ": " + e.what());
    }
}

const Faction* find_faction(const std::vector<Faction>& factions, std::string_view id) {
    for (const Faction& f : factions) {
        if (f.id == id) return &f;
    }
    return nullptr;
}

DatasheetResolver caching_datasheet_resolver(const std::filesystem::path& repo_root) {
    auto cache = std::make_shared<std::map<std::string, Datasheet>>();
    return [cache, repo_root](const std::string& file) {
        const std::string unit_file = canonical_unit_file(file);  // D-137
        auto it = cache->find(unit_file);
        if (it == cache->end()) it = cache->emplace(unit_file, load_datasheet(repo_root / unit_file)).first;
        return it->second;
    };
}

// ---- Points ----

int unit_points(const Datasheet& sheet, const ArmyUnit& unit, int earlier_copies, std::string_view army_catalogue) {
    if (!sheet.list_building) throw DataError("D-079: '" + sheet.name + "' has no list-building data");
    const ListBuilding& lb = *sheet.list_building;
    int models = 0;
    int options = 0;
    for (const ArmyModelGroup& g : unit.models) {
        models += std::max(g.count, 0);
        const ModelWargear* w = lb.find_wargear(g.type);
        if (w == nullptr || g.count < 1) continue;
        options += g.count * fit_option_points(*w, loadout_fits_slots(*w, g.weapons));
    }
    int points = bracket_points(lb, models);
    if (lb.allied && army_catalogue != lb.allied->catalogue) {
        // M181c (D-200): the points in another catalogue's army; the more of the two when the army's is not known
        ListBuilding allied;
        allied.points = lb.allied->points;
        const int other = bracket_points(allied, models);
        points = army_catalogue.empty() ? std::max(points, other) : other;
    }
    points += options;
    if (lb.surcharge && earlier_copies >= lb.surcharge->earlier_copies) points += lb.surcharge->points;
    return points;
}

int CopyCounter::earlier(const Datasheet* sheet, const std::string& unit_file) const {
    if (sheet != nullptr && sheet->list_building && sheet->list_building->surcharge &&
        sheet->list_building->surcharge->keyword) {
        const auto it = keywords_.find(*sheet->list_building->surcharge->keyword);
        return it == keywords_.end() ? 0 : it->second;
    }
    const auto it = files_.find(unit_file);
    return it == files_.end() ? 0 : it->second;
}

void CopyCounter::add(const Datasheet* sheet, const std::string& unit_file) {
    ++files_[unit_file];
    if (sheet == nullptr) return;
    for (const std::string& k : sheet->keywords) ++keywords_[k];
}

std::string_view army_catalogue(const Faction& faction) {
    return faction.loaded.data ? std::string_view(faction.loaded.data->name) : std::string_view();
}

namespace {

int units_points(const ArmyList& list, const DatasheetResolver& resolve, std::string_view catalogue) {
    int total = 0;
    CopyCounter copies;  // M181d (D-203)
    for (const ArmyUnit& u : list.units) {
        try {
            const Datasheet sheet = resolve(u.unit_file);
            if (sheet.list_building) total += unit_points(sheet, u, copies.earlier(&sheet, u.unit_file), catalogue);
            copies.add(&sheet, u.unit_file);
        } catch (const DataError&) {
            // army_problems reports a datasheet that can't be loaded.
            copies.add(nullptr, u.unit_file);
        }
    }
    return total;
}

}  // namespace

int army_points(const ArmyList& list, const DatasheetResolver& resolve) { return units_points(list, resolve, {}); }

int enhancement_points(const ArmyList& list, std::size_t i, const Faction& faction) {
    if (!list.roster || faction.loaded.data == nullptr) return 0;
    const Enhancement* e = roster_enhancement(*faction.loaded.data, list, i);
    return e == nullptr ? 0 : e->points;
}

int army_points(const ArmyList& list, const Faction& faction, const DatasheetResolver& resolve) {
    int total = units_points(list, resolve, army_catalogue(faction));  // M181c (D-200)
    for (std::size_t i = 0; i < list.units.size(); ++i) total += enhancement_points(list, i, faction);  // D-141
    return total;
}

std::size_t attached_root(const ArmyList& list, std::size_t i) {
    std::size_t at = i;
    for (std::size_t steps = 0; steps < list.units.size(); ++steps) {
        const std::optional<std::size_t>& to = list.units[at].attached_to;
        if (!to || *to >= list.units.size() || *to == i) break;
        at = *to;
    }
    return at;
}

namespace {

// M110 (D-112): whether unit i of the list goes into strategic reserves (its own flag, or its bodyguard's).
// The list index of the unit `i` is set up with: its bodyguard (D-109), then that unit's TRANSPORT (M111, D-113).
std::size_t carrier_of(const ArmyList& list, std::size_t i) {
    i = attached_root(list, i);
    const ArmyUnit& b = list.units[i];
    if (b.embarked_in && *b.embarked_in < list.units.size() && *b.embarked_in != i) i = *b.embarked_in;
    return i;
}

bool in_reserves(const ArmyList& list, std::size_t i) {
    // D-109: an attached unit goes with its bodyguard's flag; M111 (D-113): an embarked unit with its TRANSPORT's.
    return list.units[carrier_of(list, i)].reserves;
}

}  // namespace

namespace {

// M168b (D-175, Codex review): whether a format-2 list's unit of `unit_file` holds a datasheet ability whose record
// starts it in Strategic Reserves (the faction's records, as the inventory reads them: the datasheet's BSData id, the
// ability's name, its text's hash): true uncounted (Aerial Seeding), false counted (M181d, D-203: Drop Pod Assault),
// nullopt when none does.
std::optional<bool> record_reserves(const std::string& unit_file, const DatasheetResolver& resolve,
                                    const Faction& faction) {
    if (!faction.loaded.data || !faction.loaded.records) return std::nullopt;
    const CatalogueDatasheet* offered = offered_at(*faction.loaded.data, unit_file);  // D-145: a frozen copy too
    if (offered == nullptr) return std::nullopt;
    const std::string& id = offered->id;
    std::optional<bool> out;
    try {
        const Datasheet sheet = resolve(unit_file);
        for (const AbilityText& a : sheet.abilities) {
            const RuleRecord* r = faction.loaded.records->find(RuleKey{RuleKind::DatasheetAbility, id, a.name, {}});
            if (r == nullptr || !r->hash_matches(fnv1a64(a.text))) continue;
            for (const RecordEffect& e : r->effects) {
                for (const RecordBlock& b : e.blocks) {
                    const auto* x = std::get_if<RecordStartInReserves>(&b);
                    if (x == nullptr) continue;
                    if (x->uncounted) return true;
                    out = false;
                }
            }
        }
    } catch (const DataError&) {
        // army_problems reports a datasheet that can't be loaded.
    }
    return out;
}

bool uncounted_in_reserves(const std::string& unit_file, const DatasheetResolver& resolve, const Faction& faction) {
    return record_reserves(unit_file, resolve, faction) == std::optional<bool>(true);
}

// M181d (D-203): whether a format-2 list's unit i starts the battle in Strategic Reserves counted toward 20.01's limit
// by a record of its carrier's datasheet (Drop Pod Assault), whatever its own flag: attach_records puts it there when the
// game is built, so the list's check and the scenario's points limit count it as a unit placed there.
bool counted_in_reserves_by_record(const ArmyList& list, std::size_t i, const DatasheetResolver& resolve,
                                   const Faction* faction) {
    return faction != nullptr && list.roster &&
           record_reserves(list.units[carrier_of(list, i)].unit_file, resolve, *faction) == std::optional<bool>(false);
}

// M181d (D-203): the list with the reserves flag set on each unit a counted record starts in Strategic Reserves (Drop Pod
// Assault), so the auto-layout keeps no room for it and the scenario places it there; its passengers go with it (D-113).
ArmyList with_record_reserves(ArmyList list, const DatasheetResolver& resolve, const Faction& faction) {
    for (std::size_t i = 0; i < list.units.size(); ++i) {
        if (carrier_of(list, i) == i && counted_in_reserves_by_record(list, i, resolve, &faction)) {
            list.units[i].reserves = true;
        }
    }
    return list;
}

// M110 (D-112) / M139 (D-141): the points of the units in strategic reserves, each with its enhancement's when `faction`
// is given (a format-2 list's, D-076). M168b (D-175): a format-2 list's unit that starts in Strategic Reserves
// uncounted (Aerial Seeding), with the units embarked within it, is not counted.
int reserves_points_of(const ArmyList& list, const DatasheetResolver& resolve, const Faction* faction) {
    int total = 0;
    CopyCounter copies;  // M181d (D-203)
    for (std::size_t i = 0; i < list.units.size(); ++i) {
        const ArmyUnit& u = list.units[i];
        std::optional<Datasheet> sheet;
        try {
            sheet = resolve(u.unit_file);
        } catch (const DataError&) {
        }
        const int earlier = copies.earlier(sheet ? &*sheet : nullptr, u.unit_file);
        copies.add(sheet ? &*sheet : nullptr, u.unit_file);
        if (!in_reserves(list, i) && !counted_in_reserves_by_record(list, i, resolve, faction)) continue;
        if (faction != nullptr && list.roster &&
            uncounted_in_reserves(list.units[carrier_of(list, i)].unit_file, resolve, *faction)) {
            continue;
        }
        // M181c (D-200): at the army's price, as army_points counts it
        if (sheet && sheet->list_building) {
            total += unit_points(*sheet, u, earlier, faction != nullptr ? army_catalogue(*faction) : std::string_view());
        }
        if (faction != nullptr) total += enhancement_points(list, i, *faction);
    }
    return total;
}

}  // namespace

int reserves_points(const ArmyList& list, const DatasheetResolver& resolve) {
    return reserves_points_of(list, resolve, nullptr);
}

bool starts_embarked(const ArmyList& list, std::size_t i) {
    if (i >= list.units.size()) return false;
    return list.units[attached_root(list, i)].embarked_in.has_value();
}

std::vector<ArmyProblem> transport_problems(const ArmyList& list, const DatasheetResolver& resolve) {
    return transport_problems(list, resolve, nullptr);
}

std::vector<ArmyProblem> transport_problems(const ArmyList& list, const DatasheetResolver& resolve,
                                            const Faction* faction) {
    std::vector<ArmyProblem> out;
    const std::size_t n = list.units.size();
    std::vector<std::optional<Datasheet>> sheets(n);
    for (std::size_t i = 0; i < n; ++i) {
        try {
            sheets[i] = resolve(list.units[i].unit_file);
        } catch (const DataError&) {
            // army_problems reports a datasheet that can't be loaded.
        }
    }
    std::vector<TransportLoad> used(n);
    std::vector<bool> carries(n, false);
    const std::vector<std::vector<std::size_t>> formed = formed_units(list);
    for (std::size_t i = 0; i < n; ++i) {
        const ArmyUnit& u = list.units[i];
        if (!u.embarked_in) continue;
        if (u.attached_to) {
            out.push_back({i, "18.01 (D-113): an attached unit starts embarked with its bodyguard unit: give the bodyguard "
                              "\"embarked in\" instead"});
            continue;
        }
        const std::size_t t = *u.embarked_in;
        if (t >= n || t == i) {
            out.push_back({i, "18.01 (D-113): 'embarked_in' must name another unit of the list"});
            continue;
        }
        if (list.units[t].attached_to || list.units[t].embarked_in) {
            out.push_back({i, "18.01 (D-113): its TRANSPORT (unit " + std::to_string(t + 1) + " of the list) is " +
                              std::string(list.units[t].attached_to ? "attached to another unit" : "itself embarked")});
            continue;
        }
        if (u.reserves) {
            out.push_back({i, "20.01 (D-113): an embarked unit goes into strategic reserves with its TRANSPORT: mark the "
                              "TRANSPORT instead"});
        }
        if (!sheets[i] || !sheets[t]) continue;
        const Datasheet& ts = *sheets[t];
        if (!has_sheet_keyword(ts, "Transport")) {
            out.push_back({i, "18.01: '" + ts.name + "' is not a TRANSPORT"});
            continue;
        }
        if (!ts.transport) {
            out.push_back({i, "18.01 (D-113): '" + ts.name + "''s transport capacity is not in its datasheet, so no unit "
                              "can embark within it"});
            continue;
        }
        const TransportCapacity& cap = *ts.transport;
        // M185 (D-211): a capacity's keyword, the datasheet's name too (app 02.01.01: "10 NECRON WARRIOR models").
        const auto cap_keyword = [](const Datasheet& d, const std::string& k) {
            return has_sheet_keyword(d, k) || iequals(d.name, k);
        };
        // The unit and its leader / support parts, each model by its own datasheet's keywords (D-109).
        std::vector<std::size_t> parts{i};
        for (const std::vector<std::size_t>& f : formed) {
            if (f.front() == i) parts = f;
        }
        TransportLoad need;
        bool eligible = true;
        const Catalogue* data = faction != nullptr ? faction->loaded.data.get() : nullptr;
        const RuleRecords* records = faction != nullptr ? faction->loaded.records.get() : nullptr;
        // M180 (D-197; D-189, TP2): "While this model is leading a unit, it can embark within any TRANSPORT that its
        // Bodyguard unit can embark within" (Authority of the Inquisition), as the engine's embark_problem; M210 (D-240,
        // LA1): "While this model is joined to a unit, it can embark within any TRANSPORT that unit can" (Loyal
        // Protector): a part with the record is eligible where the unit it is attached to is (parts.front() is unit i,
        // eligible by its own keywords).
        const auto as_its_unit = [&](std::size_t p) {
            std::size_t at = p;
            for (std::size_t steps = 0; steps < n && at != i; ++steps) {
                if (!sheets[at] || data == nullptr ||
                    !roster_embarks_as_bodyguard(*data, records, list.units[at], *sheets[at])) {
                    break;
                }
                at = *list.units[at].attached_to;
            }
            if (at == p) return false;
            return !sheets[at] || transport_refusals(cap, [&](const std::string& k) { return cap_keyword(*sheets[at], k); }).empty();
        };
        for (const std::size_t p : parts) {
            if (!sheets[p]) continue;
            const Datasheet& ps = *sheets[p];
            if (ps.transport || has_sheet_keyword(ps, "Transport")) {
                out.push_back({i, "18.01 (D-113): '" + ps.name + "' is a TRANSPORT and can't embark within another"});
                eligible = false;
                break;
            }
            const auto has = [&](const std::string& k) { return cap_keyword(ps, k); };
            const std::vector<std::string> refusals = transport_refusals(cap, has);
            const bool as_bodyguard = as_its_unit(p);
            // Each model by its own W (M213, D-243), in the pool it is eligible for: a second one (M185, D-211: the Ghost
            // Ark's CHARACTER) or the TRANSPORT's other load (M213, D-243), each one space per model.
            const auto wounds_of = [&ps](const std::string& type) {
                for (const ModelTypeSheet& m : ps.model_types) {
                    if (m.name == type) return m.characteristics.wounds;
                }
                return 1;  // army_problems reports a model type the datasheet doesn't have
            };
            // M179 (D-196, F7): a record's "transport_spaces" for its models (D-189, TP2), counted where it takes
            // more space than the datasheet's own count (own decision): the list then fits whether the battle is
            // played with army rules (the loader's check_embarked_capacity) or without (capacity_problem).
            for (const ArmyModelGroup& g : list.units[p].models) {
                const int wounds = wounds_of(g.type);
                const TransportPlace place = transport_place(cap, has, wounds);
                if (place == TransportPlace::Also) {
                    need.also += g.count;
                    continue;
                }
                if (place == TransportPlace::Other) {
                    need.other += g.count;
                    continue;
                }
                if (place == TransportPlace::None && !as_bodyguard) {
                    for (const std::string& why : refusals) {
                        out.push_back({i, "18.01: '" + ps.name + "' is not eligible to embark within '" + ts.name + "' (" +
                                          why + ")"});
                    }
                    eligible = false;
                    break;  // once per part
                }
                const int each = transport_cost(cap, has, wounds);
                const std::optional<int> own =
                    data != nullptr ? roster_transport_spaces(*data, records, list.units[p], ps, g.type) : std::nullopt;
                need.main += std::max(own.value_or(each), each) * g.count;
            }
        }
        if (!eligible) continue;
        carries[t] = true;
        if (cap.units) need = TransportLoad{1, 0, 0};  // M185 (D-211): "a transport capacity of 1 NECRONS INFANTRY unit"
        if (auto problem = transport_load_problem(cap, used[t], need, "it", "'" + ts.name + "'")) {
            out.push_back({i, *problem});
            continue;
        }
        used[t] += need;
    }
    for (std::size_t t = 0; t < n; ++t) {
        if (sheets[t] && has_sheet_keyword(*sheets[t], "Dedicated Transport") && !carries[t]) {
            out.push_back({t, "18.01 (D-113): a unit must be embarked within each DEDICATED TRANSPORT ('" + sheets[t]->name +
                              "' carries none)"});
        }
    }
    return out;
}

namespace {

std::vector<ArmyProblem> reserves_problems_of(const ArmyList& list, const DatasheetResolver& resolve, int points_limit,
                                              const Faction* faction) {
    points_limit = limit_of(list, points_limit);  // M116 (D-118)
    std::vector<ArmyProblem> out;
    for (std::size_t i = 0; i < list.units.size(); ++i) {
        const ArmyUnit& u = list.units[i];
        if (u.reserves && u.attached_to) {
            out.push_back({i, "20.01 (D-112): an attached unit goes into strategic reserves with its bodyguard unit: mark "
                              "the bodyguard instead"});
        }
        if (!in_reserves(list, i)) {
            // M114 (D-116): 23.01: "all AIRCRAFT units must be placed in strategic reserves".
            if (u.attached_to) continue;
            try {
                const Datasheet sheet = resolve(u.unit_file);
                if (has_sheet_keyword(sheet, "Aircraft")) {
                    out.push_back({i, "23.01 (D-116): '" + sheet.name + "' is an AIRCRAFT unit, which must be placed in "
                                      "strategic reserves"});
                }
            } catch (const DataError&) {
                // army_problems reports a datasheet that can't be loaded.
            }
            continue;
        }
        try {
            const Datasheet sheet = resolve(u.unit_file);
            if (has_sheet_keyword(sheet, "Fortifications") || has_sheet_keyword(sheet, "Fortification")) {
                out.push_back({i, "20.01 (D-112): '" + sheet.name + "' is a FORTIFICATIONS unit, which can't be placed in "
                                  "strategic reserves"});
            }
        } catch (const DataError&) {
            // army_problems reports a datasheet that can't be loaded.
        }
    }
    const int points = reserves_points_of(list, resolve, faction);
    if (2 * points > points_limit) {
        out.push_back({std::nullopt, "20.01 (D-112): the units in strategic reserves cost " + std::to_string(points) +
                                         " points, more than 50% of the points limit of " + std::to_string(points_limit)});
    }
    return out;
}

}  // namespace

std::vector<ArmyProblem> reserves_problems(const ArmyList& list, const DatasheetResolver& resolve, int points_limit) {
    return reserves_problems_of(list, resolve, points_limit, nullptr);
}

// ---- Problems ----

std::optional<std::string> weapon_refusal(const Datasheet& sheet, std::string_view weapon) {
    const Weapon* w = sheet.find_weapon(weapon);
    if (w == nullptr) return "D-079: '" + sheet.name + "' has no weapon '" + std::string(weapon) + "'";
    for (const WeaponProfile& p : w->profiles) {
        if (auto problem = unimplemented_ability_problem(p)) return problem;
    }
    return std::nullopt;
}

std::optional<std::string> option_refusal(const Datasheet& sheet, const WargearOption& option) {
    for (const std::string& w : option.weapons) {
        if (auto r = weapon_refusal(sheet, w)) return r;
    }
    return std::nullopt;
}

std::vector<std::string> unavailable_model_types(const Datasheet& sheet) {
    std::vector<std::string> out;
    if (!sheet.list_building) return out;
    for (const ModelWargear& w : sheet.list_building->wargear) {
        if (!default_loadout(sheet, w)) out.push_back(w.model_type);
    }
    return out;
}

std::optional<std::vector<std::string>> default_model_weapons(const Datasheet& sheet, std::string_view model_type) {
    if (!sheet.list_building) return std::nullopt;
    const ModelWargear* w = sheet.list_building->find_wargear(model_type);
    if (w == nullptr) return std::nullopt;
    std::optional<Loadout> l = default_loadout(sheet, *w);
    if (!l) return std::nullopt;
    return std::move(l->weapons);
}

std::optional<std::string> unavailable_reason(const Datasheet& sheet, std::string_view model_type) {
    if (!sheet.list_building) return std::nullopt;
    const ModelWargear* w = sheet.list_building->find_wargear(model_type);
    if (w == nullptr || default_loadout(sheet, *w)) return std::nullopt;
    const std::string type(model_type);
    for (const std::string& weapon : w->fixed) {
        if (auto r = weapon_refusal(sheet, weapon)) {
            return "D-079: every '" + type + "' carries '" + weapon + "', which can't be picked: " + *r;
        }
    }
    for (const WargearSlot& slot : w->slots) {
        std::optional<std::string> first;
        bool any = false;
        for (const WargearOption& o : slot.options) {
            const std::optional<std::string> r = option_refusal(sheet, o);
            if (!r) any = true;
            if (r && !first) first = r;
        }
        if (!any) {
            return "D-079: no option of the '" + type + "' slot '" + slot.name + "' can be picked" +
                   (first ? ": " + *first : std::string());
        }
    }
    return "D-079: every pickable loadout of '" + type + "' breaks a per-model wargear limit";
}

std::vector<std::string> unit_problems(const Datasheet& ds, const ArmyUnit& unit) {
    std::vector<std::string> out;
    // D-144 follow-up: build_game_state's own refusal of the unit (an unreadable instance of a core ability the engine
    // applies), so a list the game would refuse is never legal. An attached unit's parts are each their own list unit.
    if (auto p = refused_ability_problem(ds.abilities, ds.name)) out.push_back(*p);
    if (!ds.list_building) {
        out.push_back("D-079: '" + ds.name + "' has no list-building data, so it can't be taken in a custom army");
        return out;
    }
    const ListBuilding& lb = *ds.list_building;
    std::map<std::string, int> per_type;
    int total = 0;
    std::vector<SlotFit> fits(unit.models.size());
    std::vector<std::vector<std::string>> option_names(unit.models.size());
    std::vector<CountedModels> counted;
    for (std::size_t i = 0; i < unit.models.size(); ++i) {
        const ArmyModelGroup& g = unit.models[i];
        const ModelWargear* w = lb.find_wargear(g.type);
        if (ds.find_model_type(g.type) == nullptr || w == nullptr) {
            out.push_back("02.06: '" + ds.name + "' has no model type '" + g.type + "'");
            continue;
        }
        if (g.count < 1) {
            out.push_back("02.06: model group '" + g.type + "' count must be at least 1, not " + std::to_string(g.count));
            continue;
        }
        per_type[g.type] += g.count;
        total += g.count;
        std::set<std::string> seen;
        for (const std::string& weapon : g.weapons) {
            if (!seen.insert(weapon).second) continue;
            if (auto r = weapon_refusal(ds, weapon)) {
                out.push_back("D-079: '" + g.type + "' carries '" + weapon + "', which can't be picked: " + *r);
            }
        }
        fits[i] = loadout_fits_slots(*w, g.weapons);
        if (!fits[i].fits()) {
            out.push_back(fits[i].problem);
            continue;
        }
        for (std::size_t s = 0; s < fits[i].options.size(); ++s) {
            option_names[i].push_back(w->slots[s].options[fits[i].options[s]].name);
        }
        if (auto p = model_limit_problem(*w, g.weapons, option_names[i])) out.push_back(*p);
        counted.push_back(CountedModels{w, &g.weapons, &option_names[i], g.count});
    }
    // 02.06 unit composition (the scenario loader's check, same wording).
    for (const ModelTypeSheet& mt : ds.model_types) {
        const auto it = per_type.find(mt.name);
        const int n = it == per_type.end() ? 0 : it->second;
        if (n < mt.min || n > mt.max) {
            out.push_back("02.06: '" + mt.name + "' count " + std::to_string(n) + " outside " + std::to_string(mt.min) +
                          "-" + std::to_string(mt.max));
        }
    }
    if (total < ds.min_models || total > ds.max_models) {
        out.push_back("02.06: unit size " + std::to_string(total) + " outside " + std::to_string(ds.min_models) + "-" +
                      std::to_string(ds.max_models));
    }
    if (auto p = unit_limit_problem(lb, counted, total)) out.push_back(*p);
    // M185 (D-211): a slot "identical": every model of the unit with a slot of that name takes the option of the same
    // name ("all models in this unit must be equipped identically"; the Aggressor Sergeant's slot with the Aggressors').
    for (const std::string& name : identical_slot_names(lb)) {
        std::set<std::string> taken;
        for (std::size_t i = 0; i < unit.models.size(); ++i) {
            const ModelWargear* w = lb.find_wargear(unit.models[i].type);
            // A group skipped above (no such model type, a count below 1, a loadout that doesn't fit) has no options.
            if (w == nullptr) continue;
            for (std::size_t s = 0; s < w->slots.size() && s < option_names[i].size(); ++s) {
                if (w->slots[s].name == name) taken.insert(option_names[i][s]);
            }
        }
        if (taken.size() > 1) {
            out.push_back("D-211: every model takes the same option of slot '" + name +
                          "' (the unit's models must be equipped identically)");
        }
    }
    return out;
}

std::vector<std::vector<std::size_t>> formed_units(const ArmyList& list) {
    std::vector<std::vector<std::size_t>> out;
    std::vector<std::size_t> at(list.units.size(), list.units.size());  // each bodyguard's entry in `out`
    for (std::size_t i = 0; i < list.units.size(); ++i) {
        if (list.units[i].attached_to && *list.units[i].attached_to < list.units.size()) continue;
        at[i] = out.size();
        out.push_back({i});
    }
    for (std::size_t i = 0; i < list.units.size(); ++i) {
        const std::size_t b = attached_root(list, i);  // M210 (D-240): a unit joined to a leader's with that leader
        if (b != i && at[b] < out.size()) out[at[b]].push_back(i);
    }
    return out;
}

namespace {

// D-109: the bases of each unit the list forms, an attached unit's leader (then support, then the units joined to it,
// D-240) after its bodyguard, as build_game_state places them (leader before support, each in list order).
// M110 (D-112): only the units set up during deployment (a unit in strategic reserves has no slot).
std::vector<std::vector<Base>> formed_footprints(const ArmyList& list, const std::vector<Datasheet>& sheets) {
    std::vector<std::vector<Base>> out;
    for (const std::vector<std::size_t>& formed : formed_units(list)) {
        if (list.units[formed.front()].reserves) continue;
        if (list.units[formed.front()].embarked_in) continue;  // M111 (D-113): embarked, not set up
        if (takes_no_part(sheets[formed.front()], false)) continue;  // M210 (D-240)
        std::vector<Base> bases = unit_bases(sheets[formed.front()], list.units[formed.front()]);
        for (const AttachedRole role : {AttachedRole::Leader, AttachedRole::Support, AttachedRole::Joined}) {
            for (std::size_t k = 1; k < formed.size(); ++k) {
                if (leader_role(sheets[formed[k]]) != role) continue;
                const std::vector<Base> more = unit_bases(sheets[formed[k]], list.units[formed[k]]);
                bases.insert(bases.end(), more.begin(), more.end());
            }
        }
        out.push_back(std::move(bases));
    }
    return out;
}

}  // namespace

namespace {

// M181b (D-199, LS2): a format-2 list's datasheets with each Leader the army makes Support (Captain of the Honour Guard:
// roster_role_sheets); `sheets` as they are for a format-1 list or without the faction's catalogue.
std::vector<Datasheet> with_roster_roles(const ArmyList& list, const Faction& faction, std::vector<Datasheet> sheets,
                                         const std::vector<bool>& resolved) {
    if (!list.roster || faction.loaded.data == nullptr) return sheets;
    std::vector<const Datasheet*> ptrs;
    for (std::size_t i = 0; i < sheets.size(); ++i) ptrs.push_back(i < resolved.size() && resolved[i] ? &sheets[i] : nullptr);
    std::vector<Datasheet> roles = roster_role_sheets(*faction.loaded.data, faction.loaded.records.get(), list, ptrs);
    for (std::size_t i = 0; i < sheets.size(); ++i) {
        if (ptrs[i] != nullptr) sheets[i] = std::move(roles[i]);
    }
    return sheets;
}

// M139 (D-141): army_problems for a format-2 list: the units' own problems (02.06, 02.07), 19.01 with the roster's
// pairings, 25.04's support units attached, the points with the enhancements (25.03, D-076), reserves (20.01),
// transports (18.01) and the auto-layout (D-079), then the roster's checks against the faction's catalogue
// (muster_problems: 25.01-25.04, the Companion's step 1). The catalogue's units available replace D-079's faction list.
std::vector<ArmyProblem> roster_army_problems(const ArmyList& list, const Faction& faction,
                                              const DatasheetResolver& resolve, int points_limit) {
    std::vector<ArmyProblem> out;
    if (list.faction != faction.id) {
        out.push_back({std::nullopt, "D-079: the list is for faction '" + list.faction + "', not " + faction.name});
    }
    const Catalogue* catalogue = faction.loaded.data.get();
    if (catalogue == nullptr) {
        out.push_back({std::nullopt, "25.02 (D-141): faction '" + faction.id + "' names no catalogue (data/factions.json), "
                                     "so its format-2 roster can't be checked"});
        return out;
    }
    bool clean_units = true;
    std::vector<Datasheet> sheets(list.units.size());
    std::vector<bool> resolved(list.units.size(), false);
    for (std::size_t i = 0; i < list.units.size(); ++i) {
        try {
            sheets[i] = resolve(list.units[i].unit_file);
        } catch (const DataError& e) {
            out.push_back({i, std::string("D-079: ") + e.what()});
            clean_units = false;
            continue;
        }
        resolved[i] = true;
        const std::vector<std::string> own = unit_problems(sheets[i], list.units[i]);
        for (const std::string& p : own) out.push_back({i, p});
        clean_units = clean_units && own.empty();
    }
    sheets = with_roster_roles(list, faction, std::move(sheets), resolved);  // M181b (D-199, LS2)
    {
        // D-109; 25.04 "ATTACH LEADERS AND SUPPORT UNITS ... following the rules for Forming Attached Units (19.01)": a
        // leader's bodyguards with the roster's detachments and its enhancement (D-139, D-140: bodyguards_with).
        std::vector<Datasheet> leading = sheets;
        std::vector<const Datasheet*> ptrs;
        std::vector<std::optional<std::size_t>> attached_to;
        for (std::size_t i = 0; i < list.units.size(); ++i) {
            if (resolved[i] && leader_role(sheets[i])) {
                leading[i].bodyguards = roster_bodyguards(*catalogue, list, i, sheets[i], roster_marks(faction, list),
                                                          faction.loaded.records.get());  // M174b (D-189, AT1)
            }
            ptrs.push_back(resolved[i] ? &leading[i] : nullptr);
            attached_to.push_back(list.units[i].attached_to);
        }
        for (const AttachmentProblem& p : attachment_problems(ptrs, attached_to)) {
            out.push_back({p.unit, p.reason});
            clean_units = false;
        }
        for (std::size_t i = 0; i < list.units.size(); ++i) {
            const ArmyUnit& u = list.units[i];
            if (resolved[i] && !u.attached_to && leader_role(sheets[i]) == AttachedRole::Support) {
                out.push_back({i, "25.04: " + sheets[i].name + " is a support unit (24.34): every support unit must be "
                                  "attached to a bodyguard unit"});
            }
            if (resolved[i] && takes_no_part(sheets[i], u.attached_to.has_value()) && (u.reserves || u.embarked_in)) {
                out.push_back({i, "19.01 (D-240): " + sheets[i].name + " joins no unit, so it takes no part in the battle: "
                                  "it can't start in strategic reserves or embarked"});
            }
        }
    }
    if (list.units.empty()) out.push_back({std::nullopt, "D-079: an army needs at least one unit"});
    const int points = army_points(list, faction, resolve);
    if (points > points_limit) {
        // 25.03; 25.04 "You cannot exceed any of the values presented in the Select Battle Size table".
        out.push_back({std::nullopt, "25.03: the army costs " + std::to_string(points) +
                                         " points (enhancements included), over the limit of " +
                                         std::to_string(points_limit)});
    }
    for (ArmyProblem& p : reserves_problems_of(list, resolve, points_limit, &faction)) out.push_back(std::move(p));
    for (ArmyProblem& p : transport_problems(list, resolve, &faction)) out.push_back(std::move(p));  // D-113, D-196
    {
        // M162 (D-168): each unit's datasheet with the mark it gained (an enhancement's bearer "TZEENTCH"); M168
        // (D-174): and the keywords a detachment rule gives it (25.03's BATTLELINE, a selected CHARACTER).
        std::vector<const Datasheet*> own;  // the datasheets as they are: the marks' checks read the mark separately
        for (std::size_t i = 0; i < list.units.size(); ++i) own.push_back(resolved[i] ? &sheets[i] : nullptr);
        const std::vector<const RecordMuster*> muster = roster_muster(faction, list);
        std::vector<Datasheet> marked;
        for (std::size_t i = 0; i < list.units.size(); ++i) {
            marked.push_back(resolved[i] ? muster_sheet(sheets[i], list.units[i], muster_gains(muster, list, i, own))
                                         : Datasheet{});
        }
        std::vector<const Datasheet*> ptrs;
        for (std::size_t i = 0; i < list.units.size(); ++i) ptrs.push_back(resolved[i] ? &marked[i] : nullptr);
        for (ArmyProblem& p : muster_problems(list, *catalogue, ptrs, muster)) out.push_back(std::move(p));
        for (ArmyProblem& p : mark_problems(list, roster_marks(faction, list), own)) out.push_back(std::move(p));
        for (ArmyProblem& p : selection_problems(list, muster, own)) out.push_back(std::move(p));
        for (ArmyProblem& p : split_problems(list, *catalogue, faction.loaded.records.get(), own)) {  // M181b (D-199)
            out.push_back(std::move(p));
            clean_units = false;
        }
        for (ArmyProblem& p : no_enhancement_problems(list, *catalogue, faction.loaded.records.get(), own)) {  // D-211
            out.push_back(std::move(p));
        }
        // M173 (D-180, AS1, AS2): the units the army can't include, and the allies' limits (each unit's points as
        // D-076 counts them: its copies earlier in the list and its enhancement).
        std::vector<int> unit_costs;
        CopyCounter earlier;  // M181d (D-203)
        for (std::size_t i = 0; i < list.units.size(); ++i) {
            int cost = 0;
            const Datasheet* sheet = resolved[i] ? &sheets[i] : nullptr;
            if (resolved[i] && sheets[i].list_building) {
                try {
                    cost = unit_points(sheets[i], list.units[i], earlier.earlier(sheet, list.units[i].unit_file),
                                       army_catalogue(faction)) +
                           enhancement_points(list, i, faction);
                } catch (const DataError&) {
                    cost = 0;  // unit_problems reports it
                }
            }
            earlier.add(sheet, list.units[i].unit_file);
            unit_costs.push_back(cost);
        }
        const std::vector<MusterPart> parts = roster_muster_parts(faction, list);
        for (ArmyProblem& p : inclusion_problems(list, *catalogue, parts, own, unit_costs)) out.push_back(std::move(p));
    }
    if (clean_units && !list.units.empty()) {
        const ArmyList placed = with_record_reserves(list, resolve, faction);  // M181d (D-203): a Drop Pod needs no room
        const ZoneLayout layout =
            layout_zone(formed_footprints(placed, sheets), custom_field(), custom_zone(Side::A));
        if (!layout.fits()) out.push_back({std::nullopt, layout.problem});
    }
    return out;
}

}  // namespace

std::vector<ArmyProblem> army_problems(const ArmyList& list, const Faction& faction, const DatasheetResolver& resolve,
                                       int points_limit) {
    points_limit = limit_of(list, points_limit);  // M116 (D-118): 25.03
    if (list.roster) return roster_army_problems(list, faction, resolve, points_limit);  // M139 (D-141): format 2
    std::vector<ArmyProblem> out;
    if (list.faction != faction.id) {
        out.push_back({std::nullopt, "D-079: the list is for faction '" + list.faction + "', not " + faction.name});
    }
    bool clean_units = true;
    bool character = false;
    std::map<std::string, int> copies;
    std::vector<Datasheet> sheets(list.units.size());
    std::vector<bool> resolved(list.units.size(), false);
    for (std::size_t i = 0; i < list.units.size(); ++i) {
        const ArmyUnit& u = list.units[i];
        if (std::find(faction.unit_files.begin(), faction.unit_files.end(), u.unit_file) == faction.unit_files.end()) {
            out.push_back({i, "D-079: '" + u.unit_file + "' is not a " + faction.name + " datasheet"});
            clean_units = false;
            continue;
        }
        Datasheet sheet;
        try {
            sheet = resolve(u.unit_file);
        } catch (const DataError& e) {
            out.push_back({i, std::string("D-079: ") + e.what()});
            clean_units = false;
            continue;
        }
        if (!has_sheet_keyword(sheet, faction.faction_keyword)) {
            out.push_back({i, "02.05 (D-079): '" + sheet.name + "' does not have the faction keyword '" +
                                  faction.faction_keyword + "'"});
            clean_units = false;
        }
        const std::vector<std::string> own = unit_problems(sheet, u);
        for (const std::string& p : own) out.push_back({i, p});
        clean_units = clean_units && own.empty();
        character = character || has_sheet_keyword(sheet, "Character");
        const int copy = ++copies[u.unit_file];
        // D-079; M116 (D-118): 25.03's unit limit at the list's battle size.
        if (sheet.list_building && copy > unit_limit(sheet, list.battle_size)) {
            out.push_back({i, std::string(list.battle_size == BattleSize::Incursion ? "D-079" : "25.03 (D-118)") +
                                  (list.battle_size == BattleSize::Incursion ? ": an Incursion" : ": a Strike Force") +
                                  " army may include at most " + std::to_string(unit_limit(sheet, list.battle_size)) +
                                  " '" + sheet.name + "' units (this is the " + ordinal(copy) + ")"});
        }
        sheets[i] = std::move(sheet);
        resolved[i] = true;
    }
    {
        // D-109 (M107): 19.01, 24.22, 24.34; 25.04 "Each support unit in your roster must be attached to a bodyguard unit".
        std::vector<const Datasheet*> ptrs;
        std::vector<std::optional<std::size_t>> attached_to;
        for (std::size_t i = 0; i < list.units.size(); ++i) {
            ptrs.push_back(resolved[i] ? &sheets[i] : nullptr);
            attached_to.push_back(list.units[i].attached_to);
        }
        for (const AttachmentProblem& p : attachment_problems(ptrs, attached_to)) {
            out.push_back({p.unit, p.reason});
            clean_units = false;
        }
        for (std::size_t i = 0; i < list.units.size(); ++i) {
            if (resolved[i] && !list.units[i].attached_to && leader_role(sheets[i]) == AttachedRole::Support) {
                out.push_back({i, "25.04: " + sheets[i].name + " is a support unit (24.34): every support unit must be "
                                  "attached to a bodyguard unit"});
            }
        }
    }
    if (list.units.empty()) out.push_back({std::nullopt, "D-079: an army needs at least one unit"});
    if (!list.units.empty() && !character) {
        std::vector<std::string> names;
        for (const std::string& file : faction.unit_files) {
            try {
                const Datasheet sheet = resolve(file);
                if (has_sheet_keyword(sheet, "Character")) names.push_back(sheet.name);
            } catch (const DataError&) {
            }
        }
        out.push_back({std::nullopt, "D-079: an army needs at least one CHARACTER unit" +
                                         (names.empty() ? std::string() : " (" + quoted_list(names) + ")")});
    }
    const int points = units_points(list, resolve, army_catalogue(faction));  // M181c (D-200)
    if (points > points_limit) {
        out.push_back({std::nullopt, "D-079: the army costs " + std::to_string(points) + " points, over the limit of " +
                                         std::to_string(points_limit)});
    }
    for (ArmyProblem& p : reserves_problems(list, resolve, points_limit)) out.push_back(std::move(p));  // D-112
    for (ArmyProblem& p : transport_problems(list, resolve)) out.push_back(std::move(p));  // D-113
    if (clean_units && !list.units.empty()) {
        const ZoneLayout layout = layout_zone(formed_footprints(list, sheets), custom_field(), custom_zone(Side::A));
        if (!layout.fits()) out.push_back({std::nullopt, layout.problem});
    }
    return out;
}

std::vector<std::string> battle_problems(const ArmyList& a, const ArmyList& b) {
    std::vector<std::string> out;
    if (a.faction == b.faction) {
        out.push_back("D-079: both armies are '" + a.faction + "'; a custom battle needs two different factions");
    }
    if (a.battle_size != b.battle_size) {
        // M116 (D-118): 25.03 "With your opponent, select one of the battle sizes".
        out.push_back("25.03 (D-118): the armies are built for different battle sizes (" +
                      std::string(battle_size_name(a.battle_size)) + " and " +
                      std::string(battle_size_name(b.battle_size)) + "); both players select one battle size");
    }
    return out;
}

std::optional<std::string> disposition_problem(const ArmyList& list, const Faction& faction,
                                               ForceDisposition disposition) {
    if (!list.roster) return std::nullopt;  // a format-1 list keeps a free disposition (PLAN.md's own decision)
    const std::string title(force_disposition_title(disposition));
    // The Companion's step 1: "a player selects one Force Disposition card available to them and records that on their
    // roster".
    if (list.roster->disposition && *list.roster->disposition != disposition) {
        return "D-141: the roster records " + std::string(force_disposition_title(*list.roster->disposition)) +
               ", not " + title + " (the Companion's step 1)";
    }
    if (faction.loaded.data == nullptr) {
        return "D-141: faction '" + faction.id + "' names no catalogue to give dispositions (the Companion's step 1)";
    }
    // M144 (D-146): with a muster rule (Towering Example), "Your army has the Take and Hold force disposition".
    const std::vector<ForceDisposition> given = roster_dispositions(
        *faction.loaded.data, list.roster->army_faction, std::span<const std::string>(list.roster->detachments));
    if (std::find(given.begin(), given.end(), disposition) != given.end()) return std::nullopt;
    if (const MusterRule* rule = muster_rule(*faction.loaded.data, list.roster->army_faction)) {
        return "D-146: " + rule->rule + ": the army's force disposition is " +
               std::string(force_disposition_title(rule->disposition)) + ", not " + title + " (the Companion's step 1)";
    }
    std::string names;
    for (std::size_t i = 0; i < given.size(); ++i) {
        names += (i == 0 ? "" : " or ") + std::string(force_disposition_title(given[i]));
    }
    return "D-141: " + title + " is not a force disposition the detachments give (" +
           (names.empty() ? std::string("they give none") : names) + "; the Companion's step 1)";
}

// ---- New units and random armies ----

std::optional<ArmyUnit> default_unit(const Datasheet& sheet, const std::string& unit_file) {
    if (!sheet.list_building) return std::nullopt;
    const ListBuilding& lb = *sheet.list_building;
    struct TypeDefault {
        const ModelTypeSheet* mt;
        const ModelWargear* w;
        std::optional<Loadout> loadout;
        int count = 0;
    };
    std::vector<TypeDefault> types;
    int total = 0;
    for (const ModelTypeSheet& mt : sheet.model_types) {
        const ModelWargear* w = lb.find_wargear(mt.name);
        if (w == nullptr) return std::nullopt;
        TypeDefault t{&mt, w, default_loadout(sheet, *w), 0};
        if (mt.min > 0 && !t.loadout) return std::nullopt;
        t.count = mt.min;
        total += mt.min;
        types.push_back(std::move(t));
    }
    const auto counted = [&] {
        std::vector<CountedModels> out;
        for (const TypeDefault& t : types) {
            if (t.count > 0) out.push_back(CountedModels{t.w, &t.loadout->weapons, &t.loadout->option_names, t.count});
        }
        return out;
    };
    // The rest of the minimum size: one model at a time on the first available type it keeps within the limits.
    while (total < sheet.min_models) {
        bool added = false;
        for (TypeDefault& t : types) {
            if (!t.loadout || t.count >= t.mt->max) continue;
            ++t.count;
            if (!unit_limit_problem(lb, counted(), sheet.min_models)) {
                added = true;
                break;
            }
            --t.count;
        }
        if (!added) return std::nullopt;
        ++total;
    }
    ArmyUnit unit;
    unit.unit_file = unit_file;
    for (const TypeDefault& t : types) {
        if (t.count > 0) unit.models.push_back(ArmyModelGroup{t.mt->name, t.count, t.loadout->weapons});
    }
    if (!unit_problems(sheet, unit).empty()) return std::nullopt;
    return unit;
}

namespace {

ArmyList random_army_within(const Faction& faction, const DatasheetResolver& resolve, std::uint64_t seed,
                            BattleSize size, int points_limit, RandomArmyStats* stats);

}  // namespace

ArmyList random_army(const Faction& faction, const DatasheetResolver& resolve, std::uint64_t seed, BattleSize size,
                     RandomArmyStats* stats) {
    return random_army_within(faction, resolve, seed, size, battle_size_points(size), stats);  // M116 (D-118): 25.03
}

ArmyList random_army(const Faction& faction, const DatasheetResolver& resolve, std::uint64_t seed, int points_limit,
                     RandomArmyStats* stats) {
    return random_army_within(faction, resolve, seed, BattleSize::Incursion, points_limit, stats);
}

namespace {

ArmyList random_army_within(const Faction& faction, const DatasheetResolver& resolve, std::uint64_t seed,
                            BattleSize size, int points_limit, RandomArmyStats* stats) {
    SplitMix64 rng(seed);
    std::map<std::string, Datasheet> sheets;
    std::vector<std::string> files;       // the faction's datasheets with list data
    std::vector<std::string> characters;  // of those, the CHARACTER ones
    for (const std::string& file : faction.unit_files) {
        Datasheet ds = resolve(file);
        if (!ds.list_building) continue;
        files.push_back(file);
        if (has_sheet_keyword(ds, "Character")) characters.push_back(file);
        sheets.emplace(file, std::move(ds));
    }
    if (characters.empty()) throw DataError("D-079: faction '" + faction.id + "' has no CHARACTER datasheet");
    constexpr int kAttempts = 32;
    for (int attempt = 0; attempt < kAttempts; ++attempt) {
        if (stats != nullptr) ++stats->attempts;
        ArmyList list{faction.name, faction.id, {}, size, std::nullopt};
        std::map<std::string, int> copies;
        CopyCounter counted;  // M181d (D-203): the copies a surcharge counts
        int points = 0;
        const auto try_add = [&](const std::string& file) {
            const Datasheet& ds = sheets.at(file);
            if (copies[file] >= unit_limit(ds, size)) return false;  // M116 (D-118): 25.03
            const std::optional<ArmyUnit> unit = detail::random_unit(ds, file, rng);
            if (!unit) return false;
            const int cost = unit_points(ds, *unit, counted.earlier(&ds, file), army_catalogue(faction));
            if (points + cost > points_limit) return false;
            list.units.push_back(*unit);
            points += cost;
            ++copies[file];
            counted.add(&ds, file);
            return true;
        };
        if (!try_add(characters[rng.below(characters.size())])) continue;
        int failures = 0;
        while (failures < 10) {
            if (list.units.size() >= 2 && rng.below(10) == 0) break;  // armies of every size, not only full ones
            if (try_add(files[rng.below(files.size())])) {
                failures = 0;
            } else {
                ++failures;
            }
        }
        for (std::size_t i = list.units.size(); i > 1; --i) {  // Fisher-Yates: the CHARACTER isn't always first
            std::swap(list.units[i - 1], list.units[rng.below(i)]);
        }
        const std::vector<ArmyProblem> problems = army_problems(list, faction, resolve, points_limit);
        if (problems.empty()) return list;
        if (stats != nullptr) {
            ++stats->rejected;
            for (const ArmyProblem& p : problems) {
                if (p.reason.find("does not fit") != std::string::npos) {
                    ++stats->did_not_fit;
                    break;
                }
            }
        }
    }
    ArmyList fallback{faction.name, faction.id, {}, size, std::nullopt};
    if (auto unit = default_unit(sheets.at(characters.front()), characters.front())) fallback.units.push_back(*unit);
    return fallback;
}

}  // namespace

// ---- The battle ----

namespace {

// M139 (D-141): a format-2 list's unit in the scenario: its enhancement's points (D-076), the WARLORD model (25.04), the
// enhancement on its model, and its 19.01 bodyguards where the roster's differ from its datasheet's. A format-1 list's
// unit is unchanged.
void add_roster_fields(Json& unit, const ArmyList& list, std::size_t i, const Faction& faction, const Datasheet& sheet,
                       const Datasheet* bodyguard, const DatasheetResolver& resolve) {
    if (!list.roster) return;
    unit["points"] = unit.at("points").get<int>() + enhancement_points(list, i, faction);
    if (list.roster->warlord && list.roster->warlord->unit == i) unit["warlord"] = list.roster->warlord->model;
    if (const std::optional<ArmyEnhancement>& e = list.units[i].enhancement) {
        Json ej{{"name", e->name}};
        if (e->model) ej["model"] = *e->model;
        unit["enhancement"] = std::move(ej);
    }
    if (list.units[i].mark) unit["mark"] = *list.units[i].mark;  // M162 (D-168)
    // M168 (D-174): the keywords and core abilities the roster's detachment rules give it (muster_gains).
    const std::vector<const RecordMuster*> muster = roster_muster(faction, list);
    if (!muster.empty()) {
        std::vector<const Datasheet*> sheets(list.units.size(), nullptr);
        sheets[i] = &sheet;
        if (const std::optional<std::size_t> b = list.units[i].attached_to; b && *b < sheets.size()) sheets[*b] = bodyguard;
        // M173 (D-180, AS4): the leaders attached to it, whose "leads" selection the bodyguard unit gains too, and the
        // other parts attached to its own bodyguard (19.01: one unit, so a leader's selection is the support unit's
        // too).
        const std::size_t own_body = attached_root(list, i);
        std::vector<Datasheet> leaders;
        leaders.reserve(list.units.size() + 1);  // and the WARLORD's below: `sheets` points into it
        for (std::size_t j = 0; j < list.units.size(); ++j) {
            if (j == i || sheets[j] != nullptr || attached_root(list, j) != own_body) continue;
            leaders.push_back(resolve(list.units[j].unit_file));
            sheets[j] = &leaders.back();
        }
        // M208 (D-238): the WARLORD's datasheet, which an "if_warlord" keyword reads (Fire Zone Purge's BATTLELINE).
        if (list.roster->warlord && list.roster->warlord->unit < sheets.size() &&
            sheets[list.roster->warlord->unit] == nullptr) {
            leaders.push_back(resolve(list.units[list.roster->warlord->unit].unit_file));
            sheets[list.roster->warlord->unit] = &leaders.back();
        }
        const MusterGains g = muster_gains(muster, list, i, sheets);
        if (!g.empty()) {
            Json gj{{"rules", g.rules}};
            if (!g.keywords.empty()) gj["keywords"] = g.keywords;
            if (!g.abilities.empty()) gj["abilities"] = g.abilities;
            unit["gains"] = std::move(gj);
        }
    }
    if (faction.loaded.data != nullptr && leader_role(sheet)) {
        std::vector<std::string> bodyguards =
            roster_bodyguards(*faction.loaded.data, list, i, sheet, roster_marks(faction, list),
                              faction.loaded.records.get());  // M174b (D-189, AT1)
        if (bodyguards != sheet.bodyguards) unit["bodyguards"] = std::move(bodyguards);
    }
    const RuleRecords* records = faction.loaded.records.get();
    if (faction.loaded.data != nullptr && records != nullptr && leader_role(sheet) == AttachedRole::Leader &&
        std::any_of(records->records.begin(), records->records.end(),
                    [](const RuleRecord& r) { return r.muster && r.muster->support_with; })) {
        // M181b (D-199, LS2): a Leader the army makes Support (Captain of the Honour Guard): the scenario's "role".
        std::vector<Datasheet> all;
        std::vector<bool> resolved;
        for (const ArmyUnit& u : list.units) {
            try {
                all.push_back(resolve(u.unit_file));
                resolved.push_back(true);
            } catch (const DataError&) {
                all.emplace_back();
                resolved.push_back(false);
            }
        }
        std::vector<const Datasheet*> ptrs;
        for (std::size_t k = 0; k < all.size(); ++k) ptrs.push_back(resolved[k] ? &all[k] : nullptr);
        if (roster_support(*faction.loaded.data, records, list, i, sheet, ptrs)) unit["role"] = "support";
    }
    if (faction.loaded.data != nullptr) {
        // M210 (D-240): the unit's own Declare Battle Formations rules, where the battle needs them: a unit that joins one
        // or must (Loyal Protector), a unit led by more than one Leader unit (Unit Composition).
        Datasheet rules = sheet;
        set_unit_rules(*faction.loaded.data, records, list.units[i].unit_file, rules);
        if (rules.joins && (list.units[i].attached_to || rules.joins->must)) unit["joins"] = unit_join_json(*rules.joins);
        const auto attached = std::count_if(list.units.begin(), list.units.end(),
                                            [i](const ArmyUnit& u) { return u.attached_to == std::optional<std::size_t>(i); });
        if (rules.leaders && attached > 1) unit["leaders"] = leader_limit_json(*rules.leaders);
    }
    if (list.units[i].split && faction.loaded.data != nullptr) {
        // M181b (D-199, LS1): the unit split in the Declare Battle Formations step, by its rule's form.
        if (const RecordMusterSplit* s = unit_split_rule(*faction.loaded.data, records, list.units[i].unit_file, sheet)) {
            unit["split"] = s->equal ? Json{{"equal", true}} : Json{{"types", s->types}};
        }
    }
}

// D-079 / M116 (D-118): the notes' opening, by battle size (an Incursion battle's exactly as before).
std::string battle_text(BattleSize size) {
    if (size == BattleSize::Incursion) return "D-079: a custom battle (Incursion, 1000 points; agreed with the user)";
    return "D-079: a custom battle (Strike Force, 2000 points, 25.03; D-118: the same battlefield)";
}

}  // namespace

Json custom_battle_scenario(const ArmyList& a, const ArmyList& b, Side first_turn, const std::vector<Faction>& factions,
                            const DatasheetResolver& resolve, DeploymentMode mode, const Json* mission,
                            const Json* terrain) {
    if (const auto p = battle_problems(a, b); !p.empty()) throw DataError("custom battle: " + p.front());
    const Battlefield field = custom_field();
    Json sides = Json::object();
    std::vector<std::string> names;
    bool any_reserves_in_battle = false;  // M110 (D-112)
    for (const Side side : {Side::A, Side::B}) {
        const ArmyList& given = side == Side::A ? a : b;
        const std::string sname = side == Side::A ? "A" : "B";
        const Faction* faction = find_faction(factions, given.faction);
        if (faction == nullptr) throw DataError("custom battle: D-079: side " + sname + ": unknown faction '" + given.faction + "'");
        if (const auto p = army_problems(given, *faction, resolve); !p.empty()) {
            throw DataError("custom battle: side " + sname + ": " + p.front().reason);
        }
        const ArmyList list = with_record_reserves(given, resolve, *faction);  // M181d (D-203): Drop Pod Assault
        const DeploymentZone zone = custom_zone(side);
        std::vector<Datasheet> sheets;
        for (const ArmyUnit& u : list.units) sheets.push_back(resolve(u.unit_file));
        // M181b (D-199, LS2): a Leader the army makes Support is placed after the leaders (formed_footprints).
        const std::vector<Datasheet> role_sheets =
            with_roster_roles(list, *faction, sheets, std::vector<bool>(sheets.size(), true));
        // D-109 (M107): one slot per unit the list forms (an attached unit's bases with its bodyguard's).
        const ZoneLayout layout = layout_zone(formed_footprints(list, role_sheets), field, zone);
        if (!layout.fits()) throw DataError("custom battle: side " + sname + ": " + layout.problem);
        std::vector<std::optional<std::size_t>> slot_of(list.units.size());
        bool any_reserves = false;
        {
            // M110 (D-112): the slots are the set-up units' (formed_footprints leaves the units in reserves out).
            std::size_t next = 0;
            for (const std::vector<std::size_t>& f : formed_units(list)) {
                if (list.units[f.front()].reserves) {
                    any_reserves = true;
                    continue;
                }
                if (list.units[f.front()].embarked_in) continue;  // M111 (D-113): embarked, not set up
                if (takes_no_part(role_sheets[f.front()], false)) continue;  // M210 (D-240): it takes no part
                slot_of[f.front()] = next++;
            }
        }
        any_reserves_in_battle = any_reserves_in_battle || any_reserves;
        Json units = Json::array();
        CopyCounter copies;  // M181d (D-203)
        for (std::size_t i = 0; i < list.units.size(); ++i) {
            const ArmyUnit& u = list.units[i];
            const int earlier = copies.earlier(&sheets[i], u.unit_file);
            copies.add(&sheets[i], u.unit_file);
            Json unit{{"unit_file", u.unit_file},
                      {"points", unit_points(sheets[i], u, earlier, army_catalogue(*faction))},
                      {"models", u.models}};
            add_roster_fields(unit, list, i, *faction, sheets[i],
                              u.attached_to && *u.attached_to < sheets.size() ? &sheets[*u.attached_to] : nullptr,
                              resolve);  // M139
            if (u.attached_to) {
                unit["attached_to"] = *u.attached_to;  // D-109: set up with its bodyguard, no formation of its own
            } else if (u.embarked_in) {
                unit["embarked_in"] = *u.embarked_in;  // D-113 (18.01): starts embarked, no formation
            } else if (u.reserves) {
                unit["reserves"] = true;  // D-112 (20.01): placed in strategic reserves, no formation
            } else if (mode == DeploymentMode::Auto && slot_of[i]) {  // D-081: no formation when set up by hand
                const LayoutSlot& slot = layout.slots[slot_of[i].value()];
                Json formation{{"ranks", slot.ranks}, {"gap_in", 0}, {"centre_x_in", slot.centre_x_in}, {"anchor", "zone_front"}};
                if (slot.depth_in != 0.0f) formation["depth_in"] = slot.depth_in;
                unit["formation"] = formation;
            }
            units.push_back(std::move(unit));
        }
        const std::string name = list.name.empty() ? faction->name : list.name;
        names.push_back(name);
        sides[sname] = Json{{"name", name},
                            {"deployment_zone",
                             {{"edge", side == Side::A ? "south" : "north"}, {"depth_in", kCustomBattleZoneDepthIn}}},
                            {"units", units}};
    }
    Json out{{"name", "Custom battle - " + names[0] + " vs " + names[1]},
             {"battlefield", {{"width_in", kCustomBattleWidthIn}, {"depth_in", kCustomBattleDepthIn}}},
             {"battle_rounds", kCustomBattleRounds},
             {"first_turn", first_turn == Side::A ? "A" : "B"},
             {"result", "points_destroyed"},
             {"sides", sides},
             {"notes",
              battle_text(a.battle_size) + ": 44\"x60\" portrait, 12\" zones "
              "on the south (A) and north (B) edges, 5 battle rounds, decided on points destroyed (D-076). Units "
              "are placed by the auto-layout (D-079 part 2) in list order."}};
    if (any_reserves_in_battle) {
        // M110 (D-112): 20.01's 50% needs the battle size's points limit (written only with reserves, so every older
        // custom battle's scenario is the same).
        out["points_limit"] = battle_size_points(a.battle_size);  // M116 (D-118): 25.03
    }
    if (mode == DeploymentMode::Hand) {
        // D-081: set up by hand, the sides alternating (the side taking the second turn first); Auto-place's spots are
        // the engine's proposals.
        out["deployment"] = "alternating";
        out["notes"] =
            battle_text(a.battle_size) + ": 44\"x60\" portrait, 12\" zones on "
            "the south (A) and north (B) edges, 5 battle rounds, decided on points destroyed (D-076). Units are set "
            "up by hand, the sides alternating one unit at a time, starting with the side that takes the second turn "
            "(D-081); the engine proposes the auto-layout's spots (D-079 part 2).";
    }
    if (mission != nullptr) {
        // D-084 (M86): the objective mission, its numbers from the scenario file the block came from.
        out["result"] = "mission";
        out["mission"] = *mission;
        out["notes"] = out["notes"].get<std::string>() +
                       " D-084: played as the objective mission (objective areas, victory points; points destroyed "
                       "settle equal VP) instead of on points destroyed alone.";
    }
    if (terrain != nullptr) {
        // D-087 (M88): the terrain scenario's terrain areas and features (an area may link to one of the mission's
        // objectives, so a block with links needs that mission too; build_game_state checks it).
        out["terrain"] = *terrain;
        out["notes"] = out["notes"].get<std::string>() +
                       " D-087: with terrain (2D areas and features: cover, Hidden, obscuring and solid walls).";
    }
    return out;
}

Json mission_pack_battle_scenario(const ArmyList& a, const ArmyList& b, const std::vector<Faction>& factions,
                                  const DatasheetResolver& resolve, const MissionPackChoice& pack) {
    if (const auto p = battle_problems(a, b); !p.empty()) throw DataError("custom battle: " + p.front());
    Json sides = Json::object();
    std::vector<std::string> names;
    bool any_reserves = false;  // M110 (D-112)
    for (const Side side : {Side::A, Side::B}) {
        const ArmyList& given = side == Side::A ? a : b;
        const std::string sname = side == Side::A ? "A" : "B";
        const Faction* faction = find_faction(factions, given.faction);
        if (faction == nullptr) throw DataError("custom battle: D-079: side " + sname + ": unknown faction '" + given.faction + "'");
        if (const auto p = army_problems(given, *faction, resolve); !p.empty()) {
            throw DataError("custom battle: side " + sname + ": " + p.front().reason);
        }
        const ArmyList list = with_record_reserves(given, resolve, *faction);  // M181d (D-203): Drop Pod Assault
        // M139 (D-141): the Companion's step 1: a format-2 roster plays a disposition its detachments give. M157 (D-163):
        // not for the arena's stock lists on the matrix (the pairing's disposition overrides the roster's).
        if (const auto p = pack.disposition_free[side_index(side)]
                               ? std::nullopt
                               : disposition_problem(list, *faction, pack.dispositions[side_index(side)])) {
            throw DataError("custom battle: side " + sname + ": " + *p);
        }
        Json units = Json::array();
        CopyCounter copies;  // M181d (D-203)
        for (std::size_t i = 0; i < list.units.size(); ++i) {
            const ArmyUnit& u = list.units[i];
            const Datasheet sheet = resolve(u.unit_file);
            const int earlier = copies.earlier(&sheet, u.unit_file);
            copies.add(&sheet, u.unit_file);
            Json unit{{"unit_file", u.unit_file},
                      {"points", unit_points(sheet, u, earlier, army_catalogue(*faction))},
                      {"models", u.models}};
            const Datasheet bodyguard =
                u.attached_to && *u.attached_to < list.units.size() ? resolve(list.units[*u.attached_to].unit_file) : Datasheet{};
            add_roster_fields(unit, list, i, *faction, sheet, u.attached_to ? &bodyguard : nullptr, resolve);  // M139 (D-141)
            // D-128: set up by hand on the layout's map, so no formation; the rest as custom_battle_scenario's.
            if (u.attached_to) {
                unit["attached_to"] = *u.attached_to;  // D-109
            } else if (u.embarked_in) {
                unit["embarked_in"] = *u.embarked_in;  // D-113 (18.01)
            } else if (u.reserves) {
                unit["reserves"] = true;  // D-112 (20.01)
                any_reserves = true;
            }
            units.push_back(std::move(unit));
        }
        const std::string name = list.name.empty() ? faction->name : list.name;
        names.push_back(name);
        sides[sname] = Json{{"name", name}, {"units", std::move(units)}};
    }
    Json dispositions = Json::object();
    for (const Side side : {Side::A, Side::B}) {
        dispositions[side == Side::A ? "A" : "B"] = force_disposition_name(pack.dispositions[side_index(side)]);
    }
    Json out{{"name", "Custom battle - " + names[0] + " vs " + names[1]},
             {"mission_pack", {{"matrix", pack.matrix}, {"dispositions", dispositions}, {"layout", pack.layout}}},
             {"sides", sides},
             {"notes",
              battle_text(a.battle_size) + " as a mission-pack game (D-128, D-135): " +
                  std::string(force_disposition_title(pack.dispositions[0])) + " (Side A) against " +
                  std::string(force_disposition_title(pack.dispositions[1])) + " (Side B) on " + pack.layout +
                  "; roll-offs for the Attacker and the first turn, the armies set up by hand (the Defender first), "
                  "primary and secondary missions, five battle rounds, the most VP wins."}};
    if (any_reserves) out["points_limit"] = battle_size_points(a.battle_size);  // D-112, D-118 (25.03)
    return out;
}

}  // namespace wh40k::core
