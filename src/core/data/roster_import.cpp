#include "core/data/roster_import.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <map>
#include <span>
#include <string>
#include <utility>

#include "core/data/army_rules.hpp"
#include "core/data/catalogue.hpp"
#include "core/data/load_error.hpp"

namespace wh40k::core {

namespace {

std::string lower(std::string_view s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t')) s.remove_suffix(1);
    std::string out(s);
    for (char& c : out) c = static_cast<char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
    return out;
}

bool has_keyword(const Datasheet& sheet, std::string_view keyword) {
    const std::string k = lower(keyword);
    return std::any_of(sheet.keywords.begin(), sheet.keywords.end(), [&](const std::string& x) { return lower(x) == k; });
}

bool is_warlord(const RosterSelection& s) {
    if (s.type == "model" || s.type == "unit") return false;
    if (lower(s.name) == "warlord") return true;
    return std::any_of(s.categories.begin(), s.categories.end(),
                       [](const RosterCategory& c) { return c.entry_id == kBsdataWarlordCategory; });
}

bool has_model_below(const RosterSelection& s) {
    return std::any_of(s.selections.begin(), s.selections.end(),
                       [](const RosterSelection& c) { return c.type == "model" || has_model_below(c); });
}

std::string join(const std::string& path, const std::string& name) { return path.empty() ? name : path + " > " + name; }

// One model of a unit being imported.
struct Model {
    std::size_t type = 0;  // index into the datasheet's model types
    std::vector<std::string> weapons;
};

class Importer {
public:
    Importer(const RosterExport& e, const Faction& faction, const DatasheetResolver& resolve)
        : export_(e), faction_(faction), resolve_(resolve), c_(*faction.loaded.data) {
        for (const CatalogueDatasheet& d : c_.datasheets) sheets_.emplace(d.id, &d);
        for (const Detachment& d : c_.detachments) detachments_.emplace(d.id, &d);
        for (const Enhancement& x : c_.enhancements) enhancements_.emplace(x.id, &x);
    }

    RosterImport run() {
        out_.format = export_.format;
        out_.list.name = export_.name.empty() ? faction_.name : export_.name;
        out_.list.faction = faction_.id;
        out_.list.roster = ArmyRoster{};
        const RosterForce& army = export_.forces.front();
        for (const RosterSelection& s : army.selections) force_level(s, "");
        for (const RosterForce& f : army.forces) other_force(f);
        for (std::size_t k = 1; k < export_.forces.size(); ++k) other_force(export_.forces[k]);
        if (!battle_size_) {
            miss("Battle Size", "", "D-143: the roster selects no battle size the engine plays; the list is Incursion");
        }
        out_.list.battle_size = battle_size_.value_or(BattleSize::Incursion);
        ArmyRoster& r = *out_.list.roster;
        r.detachments = detachment_names_;
        r.disposition = disposition_;
        for (auto& [index, pending] : pending_enhancements_) {
            // The record names its detachment: the first selected one that offers it (D-142 writes it in every record).
            std::string det = pending.e->detachments.empty() ? std::string() : pending.e->detachments.front();
            for (const std::string& name : r.detachments) {
                if (std::find(pending.e->detachments.begin(), pending.e->detachments.end(), name) !=
                    pending.e->detachments.end()) {
                    det = name;
                    break;
                }
            }
            ArmyEnhancement rec;
            rec.name = pending.e->name;
            if (!det.empty()) rec.detachment = det;
            rec.model = pending.model;
            out_.list.units[index].enhancement = rec;
        }
        if (warlord_) r.warlord = ArmyWarlord{warlord_->first, warlord_->second};
        r.army_faction = army_faction();
        for (const RosterCost& cost : export_.costs) {
            if (cost.type_id == kBsdataPointsCost || lower(cost.name) == "pts") {
                out_.export_points = static_cast<int>(std::lround(cost.value));
            }
        }
        return std::move(out_);
    }

private:
    struct PendingEnhancement {
        const Enhancement* e = nullptr;
        std::optional<std::string> model;
    };

    void miss(const std::string& entry, const std::string& entry_id, const std::string& reason) {
        out_.unmatched.push_back(RosterUnmatched{entry, entry_id, reason});
    }

    void other_force(const RosterForce& f) {
        miss(f.name.empty() ? std::string("force") : f.name, f.entry_id,
             "D-143: a second force (" + f.catalogue_name + "); an army list is the export's first force");
    }

    template <typename Map>
    auto find_part(const Map& map, const RosterSelection& s) const -> typename Map::mapped_type {
        const std::vector<std::string> parts = entry_id_parts(s.entry_id);
        for (auto it = parts.rbegin(); it != parts.rend(); ++it) {
            const auto found = map.find(*it);
            if (found != map.end()) return found->second;
        }
        return nullptr;
    }

    std::optional<ForceDisposition> disposition_of(const RosterSelection& s) const {
        const std::vector<std::string> parts = entry_id_parts(s.entry_id);
        for (auto it = parts.rbegin(); it != parts.rend(); ++it) {
            if (auto d = bsdata_disposition(*it)) return d;
        }
        return std::nullopt;
    }

    // 0: not a battle size; 1 Incursion, 2 Strike Force, 3 Onslaught.
    int battle_size_of(const RosterSelection& s) const {
        for (const std::string& p : entry_id_parts(s.entry_id)) {
            if (p == kBsdataIncursion) return 1;
            if (p == kBsdataStrikeForce) return 2;
            if (p == kBsdataOnslaught) return 3;
        }
        return 0;
    }

    void force_level(const RosterSelection& s, const std::string& parent) {
        const std::string path = join(parent, s.name);
        if (const CatalogueDatasheet* d = find_part(sheets_, s)) {
            unit(s, *d, path);
        } else if (const Detachment* det = find_part(detachments_, s)) {
            if (std::find(detachment_names_.begin(), detachment_names_.end(), det->name) != detachment_names_.end()) {
                miss(path, s.entry_id, "D-143: the detachment is selected twice (25.04: each once); kept once");
            } else {
                detachment_names_.push_back(det->name);
            }
            for (const RosterSelection& c : s.selections) force_level(c, path);
        } else if (const auto disposition = disposition_of(s)) {
            if (disposition_) {
                miss(path, s.entry_id, "D-143: a second force disposition (the Companion's step 1: one); the first kept");
            } else {
                disposition_ = disposition;
            }
        } else if (const int size = battle_size_of(s); size != 0) {
            if (size == 3) {
                miss(path, s.entry_id, "D-143: Onslaught is not a battle size the engine plays (25.03: M116, D-118)");
            } else if (battle_size_) {
                miss(path, s.entry_id, "D-143: a second battle size; the first kept");
            } else {
                battle_size_ = size == 1 ? BattleSize::Incursion : BattleSize::StrikeForce;
            }
        } else if (s.type == "unit" || s.type == "model") {
            miss(path, s.entry_id, "D-143: no datasheet of " + c_.name + " has this id");
        } else if (find_part(enhancements_, s) != nullptr) {
            miss(path, s.entry_id, "D-143: an enhancement outside a unit (25.04: given to a unit)");
        } else if (!s.selections.empty()) {
            for (const RosterSelection& c : s.selections) force_level(c, path);  // a container: "Detachment", ...
        } else if (std::any_of(s.categories.begin(), s.categories.end(), [](const RosterCategory& cat) {
                       return cat.entry_id == kBsdataConfigurationCategory;
                   })) {
            // A configuration toggle ("Show Legends"): no part of an army list (D-143).
        } else {
            miss(path, s.entry_id,
                 "D-143: no datasheet, detachment or enhancement of " + c_.name +
                     ", and no battle size or force disposition of the game system, has this id");
        }
    }

    void unit(const RosterSelection& s, const CatalogueDatasheet& d, const std::string& path) {
        if (!d.path) {
            const std::string why = d.excluded ? "left out of the data (" + *d.excluded + ", D-137)"
                                    : d.error  ? "not converted (" + *d.error + ", D-137)"
                                               : std::string("not converted (D-137)");
            miss(path, s.entry_id, "D-143: datasheet '" + d.name + "' is " + why);
            return;
        }
        try {
            sheet_ = resolve_(*d.path);
        } catch (const std::exception& e) {
            miss(path, s.entry_id, "D-143: the engine doesn't load datasheet '" + d.name + "': " + e.what());
            return;
        }
        file_ = *d.path;
        models_.clear();
        unit_level_.clear();
        unit_warlord_.reset();
        unit_enhancement_.reset();
        unit_mark_.reset();
        warlord_here_ = false;
        enhancement_here_ = false;
        if (s.type == "model" || !has_model_below(s)) {
            model_selection(s, path, true);
        } else {
            for (const RosterSelection& c : s.selections) unit_child(c, path);
        }
        for (const auto& [sel, p] : unit_level_) unit_wargear(*sel, p);
        if (models_.empty()) {
            miss(path, s.entry_id, "D-143: the unit has no model the import could place");
            return;
        }
        ArmyUnit u;
        u.unit_file = file_;
        u.models = groups();
        u.mark = unit_mark_;  // M162 (D-168): army_problems checks it (the Marks of Chaos)
        const std::size_t index = out_.list.units.size();
        const std::string first_type = u.models.front().type;
        const bool character = has_keyword(sheet_, "Character");
        if (warlord_here_) {
            if (warlord_) {
                miss(path, s.entry_id, "D-143: a second Warlord (25.04: one); the first kept");
            } else {
                warlord_ = std::make_pair(index, unit_warlord_.value_or(first_type));
            }
        }
        if (enhancement_here_) {
            // 25.04: a CHARACTER unit's enhancement is one model's; an Upgrade on another unit is the whole unit's
            // (D-141).
            PendingEnhancement p = *unit_enhancement_;
            if (!character && p.e->upgrade) {
                p.model.reset();
            } else {
                p.model = p.model.value_or(first_type);
            }
            pending_enhancements_.emplace_back(index, p);
        }
        out_.list.units.push_back(std::move(u));
    }

    bool mark(const RosterSelection& c, const std::string& path, const std::optional<std::string>& model) {
        if (is_warlord(c)) {
            if (warlord_here_) {
                miss(path, c.entry_id, "D-143: the unit is marked Warlord twice; once kept");
            } else {
                warlord_here_ = true;
                unit_warlord_ = model;
            }
            return true;
        }
        // M162 (D-168): a Mark of Chaos selected for the unit (BSData's group's entries, by id).
        for (const std::string& p : entry_id_parts(c.entry_id)) {
            for (const auto& [id, keyword] : kBsdataMarks) {
                if (p != id) continue;
                if (unit_mark_) {
                    miss(path, c.entry_id, "D-168: a second mark on the unit (one); the first kept");
                } else {
                    unit_mark_ = std::string(keyword);
                }
                return true;
            }
        }
        if (const Enhancement* e = find_part(enhancements_, c)) {
            if (enhancement_here_) {
                miss(path, c.entry_id, "D-143: a second enhancement on the unit (25.04: one per unit); the first kept");
            } else {
                enhancement_here_ = true;
                unit_enhancement_ = PendingEnhancement{e, model};
            }
            return true;
        }
        return false;
    }

    void unit_child(const RosterSelection& c, const std::string& parent) {
        const std::string path = join(parent, c.name);
        if (c.type == "model") {
            model_selection(c, path, false);
        } else if (mark(c, path, std::nullopt)) {
            return;
        } else if (has_model_below(c)) {
            for (const RosterSelection& g : c.selections) unit_child(g, path);
        } else {
            unit_level_.emplace_back(&c, path);
        }
    }

    std::optional<std::size_t> model_type_named(const std::string& name) const {
        const std::string n = lower(name);
        for (std::size_t k = 0; k < sheet_.model_types.size(); ++k) {
            if (lower(sheet_.model_types[k].name) == n) return k;
        }
        return std::nullopt;
    }

    void model_selection(const RosterSelection& s, const std::string& path, bool unit_root) {
        std::optional<std::size_t> type = model_type_named(s.name);
        if (!type && sheet_.model_types.size() == 1) type = 0;  // a one-model-type datasheet (D-143)
        if (!type) {
            miss(path, s.entry_id, "D-143: datasheet '" + sheet_.name + "' has no model type named '" + s.name + "'");
            return;
        }
        // A unit selection without model selections below it is one model.
        const int n = unit_root && s.type != "model" ? 1 : s.number;
        const std::size_t first = models_.size();
        for (int k = 0; k < n; ++k) models_.push_back(Model{*type, {}});
        for (const RosterSelection& c : s.selections) wear(c, first, static_cast<std::size_t>(n), *type, path);
    }

    // The weapons a selection of this name gives a model of the type: a wargear option's (its weapons), else a weapon
    // of the type's (by name, any case); nullopt when the type has neither.
    std::optional<std::vector<std::string>> wargear_named(std::size_t type, const std::string& name) const {
        const std::string n = lower(name);
        const ModelTypeSheet& mt = sheet_.model_types[type];
        const ModelWargear* mw = sheet_.list_building ? sheet_.list_building->find_wargear(mt.name) : nullptr;
        if (mw != nullptr) {
            for (const WargearSlot& slot : mw->slots) {
                for (const WargearOption& o : slot.options) {
                    if (lower(o.name) == n) return o.weapons;
                }
            }
            for (const std::string& w : mw->fixed) {
                if (lower(w) == n) return std::vector<std::string>{w};
            }
            for (const WargearSlot& slot : mw->slots) {
                for (const WargearOption& o : slot.options) {
                    for (const std::string& w : o.weapons) {
                        if (lower(w) == n) return std::vector<std::string>{w};
                    }
                }
            }
        }
        for (const auto* list : {&mt.default_weapons, &mt.weapon_options}) {
            for (const std::string& w : *list) {
                if (lower(w) == n) return std::vector<std::string>{w};
            }
        }
        return std::nullopt;
    }

    // BattleScribe's number is the total over the parent's models (D-143): `copies` handed out one per model in turn.
    void distribute(const std::vector<std::size_t>& models, int copies, const std::vector<std::string>& weapons) {
        if (models.empty()) return;
        for (int k = 0; k < copies; ++k) {
            Model& m = models_[models[static_cast<std::size_t>(k) % models.size()]];
            m.weapons.insert(m.weapons.end(), weapons.begin(), weapons.end());
        }
    }

    void wear(const RosterSelection& c, std::size_t first, std::size_t n, std::size_t type, const std::string& parent) {
        const std::string path = join(parent, c.name);
        if (c.type == "model") {
            model_selection(c, path, false);
            return;
        }
        if (mark(c, path, sheet_.model_types[type].name)) return;
        if (const auto weapons = wargear_named(type, c.name)) {
            std::vector<std::size_t> models;
            for (std::size_t k = first; k < first + n; ++k) models.push_back(k);
            distribute(models, c.number, *weapons);
        } else if (!c.selections.empty()) {
            for (const RosterSelection& g : c.selections) wear(g, first, n, type, path);
        } else {
            miss(path, c.entry_id,
                 "D-143: model type '" + sheet_.model_types[type].name + "' of '" + sheet_.name +
                     "' has no weapon or wargear option named '" + c.name + "'");
        }
    }

    // Wargear selected for the unit rather than one of its models: the models whose type can take it, in turn.
    void unit_wargear(const RosterSelection& c, const std::string& path) {
        if (mark(c, path, std::nullopt)) return;
        std::vector<std::size_t> takers;
        std::optional<std::vector<std::string>> weapons;
        for (std::size_t k = 0; k < models_.size(); ++k) {
            if (auto w = wargear_named(models_[k].type, c.name)) {
                takers.push_back(k);
                if (!weapons) weapons = std::move(w);
            }
        }
        if (weapons) {
            distribute(takers, c.number, *weapons);
        } else if (!c.selections.empty()) {
            for (const RosterSelection& g : c.selections) unit_wargear(g, join(path, g.name));
        } else {
            miss(path, c.entry_id, "D-143: no model of '" + sheet_.name + "' has a weapon or wargear option named '" +
                                       c.name + "'");
        }
    }

    // The models as loadout groups, in model type order: each model's weapons with its type's fixed weapons it lacks
    // (they carry no choice, D-143), in core's order when they fit the slots (D-079), equal loadouts merged.
    std::vector<ArmyModelGroup> groups() const {
        std::vector<std::pair<std::size_t, ArmyModelGroup>> out;
        for (const Model& m : models_) {
            const ModelTypeSheet& mt = sheet_.model_types[m.type];
            std::vector<std::string> weapons = m.weapons;
            const ModelWargear* mw = sheet_.list_building ? sheet_.list_building->find_wargear(mt.name) : nullptr;
            if (mw != nullptr) {
                for (const std::string& f : mw->fixed) {
                    if (std::find(weapons.begin(), weapons.end(), f) == weapons.end()) weapons.push_back(f);
                }
                const SlotFit fit = loadout_fits_slots(*mw, weapons);
                if (fit.fits()) weapons = loadout_weapons(*mw, fit.options);
            }
            const auto same = std::find_if(out.begin(), out.end(), [&](const auto& g) {
                return g.first == m.type && g.second.weapons == weapons;
            });
            if (same != out.end()) {
                ++same->second.count;
            } else {
                out.emplace_back(m.type, ArmyModelGroup{mt.name, 1, weapons});
            }
        }
        std::stable_sort(out.begin(), out.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
        std::vector<ArmyModelGroup> result;
        for (auto& g : out) result.push_back(std::move(g.second));
        return result;
    }

    // 25.02: the faction keyword the roster notes: the first of the catalogue's army faction keywords (D-140) that the
    // Warlord's datasheet has; else the first (D-143).
    std::string army_faction() const {
        const std::vector<std::string>& keywords = army_faction_keywords(c_);
        if (keywords.empty()) return {};
        if (warlord_) {
            try {
                const Datasheet w = resolve_(out_.list.units[warlord_->first].unit_file);
                for (const std::string& k : keywords) {
                    for (const std::string& f : w.faction_keywords) {
                        if (lower(f) == lower(k)) return k;
                    }
                }
            } catch (const std::exception&) {
            }
        }
        return keywords.front();
    }

    const RosterExport& export_;
    const Faction& faction_;
    const DatasheetResolver& resolve_;
    const Catalogue& c_;
    std::map<std::string, const CatalogueDatasheet*> sheets_;
    std::map<std::string, const Detachment*> detachments_;
    std::map<std::string, const Enhancement*> enhancements_;

    RosterImport out_;
    std::vector<std::string> detachment_names_;
    std::optional<ForceDisposition> disposition_;
    std::optional<BattleSize> battle_size_;
    std::optional<std::pair<std::size_t, std::string>> warlord_;
    std::vector<std::pair<std::size_t, PendingEnhancement>> pending_enhancements_;

    // The unit being imported.
    Datasheet sheet_;
    std::string file_;
    std::vector<Model> models_;
    std::vector<std::pair<const RosterSelection*, std::string>> unit_level_;
    bool warlord_here_ = false;
    std::optional<std::string> unit_warlord_;
    bool enhancement_here_ = false;
    std::optional<PendingEnhancement> unit_enhancement_;
    std::optional<std::string> unit_mark_;  // M162 (D-168)
};

}  // namespace

std::optional<ForceDisposition> bsdata_disposition(std::string_view entry_id) noexcept {
    if (entry_id == "a271-bfab-1b97-c55d") return ForceDisposition::TakeAndHold;
    if (entry_id == "7da4-f0a6-65ec-da48") return ForceDisposition::PurgeTheFoe;
    if (entry_id == "3b81-de3e-f72c-b208") return ForceDisposition::Reconnaissance;
    if (entry_id == "081d-bc07-5d4e-ab22") return ForceDisposition::PriorityAssets;
    if (entry_id == "31ed-50f0-6571-c4c1") return ForceDisposition::Disruption;
    return std::nullopt;
}

RosterImport import_roster(const RosterExport& e, const Faction& faction, const DatasheetResolver& resolve) {
    if (!faction.loaded.data) throw DataError("D-143: faction '" + faction.id + "' has no catalogue to import into");
    if (e.forces.empty()) throw DataError("D-143: the roster has no force");
    if (e.forces.front().catalogue_id != faction.loaded.data->id) {
        throw DataError("D-143: the roster's force is of catalogue '" + e.forces.front().catalogue_name + "' (" +
                        e.forces.front().catalogue_id + "), not " + faction.loaded.data->name);
    }
    Importer importer(e, faction, resolve);
    return importer.run();
}

}  // namespace wh40k::core
