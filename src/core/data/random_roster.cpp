#include "core/data/random_roster.hpp"

#include <algorithm>
#include <cctype>
#include <map>
#include <set>
#include <span>
#include <utility>

#include "core/data/attachment.hpp"
#include "core/data/catalogue.hpp"
#include "core/data/load_error.hpp"
#include "core/data/muster.hpp"
#include "core/data/random_unit.hpp"
#include "core/data/scenario_loader.hpp"

namespace wh40k::core {

namespace {

using detail::SplitMix64;

std::string lower(std::string_view s) {
    std::string out(s);
    for (char& ch : out) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    return out;
}

bool sheet_has(const Datasheet& ds, std::string_view keyword) {
    const std::string k = lower(keyword);
    const auto match = [&](const std::string& x) { return lower(x) == k; };
    return std::any_of(ds.keywords.begin(), ds.keywords.end(), match) ||
           std::any_of(ds.faction_keywords.begin(), ds.faction_keywords.end(), match);
}

template <class T>
void shuffle(std::vector<T>& v, SplitMix64& rng) {
    for (std::size_t i = v.size(); i > 1; --i) std::swap(v[i - 1], v[rng.below(i)]);
}

const RosterExclusion* excluded(std::string_view unit_file) {
    for (const RosterExclusion& e : random_roster_exclusions()) {
        if (e.unit_file == unit_file) return &e;
    }
    return nullptr;
}

// The faction's drawable datasheets (random_roster_pool's without a reason), each resolved once.
struct Pool {
    std::map<std::string, Datasheet> sheets;  // by path
    std::vector<std::pair<std::string, std::string>> left_out;  // name or path, reason
};

Pool load_pool(const Catalogue& c, const DatasheetResolver& resolve) {
    Pool pool;
    std::set<std::string> seen;
    for (const CatalogueDatasheet& d : c.datasheets) {
        if (!d.path) {
            pool.left_out.emplace_back(d.name, d.excluded ? "D-137: left out (" + *d.excluded + ")"
                                               : d.error ? "D-137: not converted (" + *d.error + ")"
                                                         : std::string("D-137: not converted"));
            continue;
        }
        if (!seen.insert(*d.path).second) continue;
        if (const RosterExclusion* e = excluded(*d.path)) {
            pool.left_out.emplace_back(*d.path, std::string(e->reason));
            continue;
        }
        Datasheet ds;
        try {
            ds = resolve(*d.path);
        } catch (const DataError& e) {
            pool.left_out.emplace_back(*d.path, std::string("D-137: the engine doesn't load it (") + e.what() + ")");
            continue;
        }
        if (!ds.list_building) {
            pool.left_out.emplace_back(*d.path, "D-138: no list data (list_building)");
            continue;
        }
        if (const auto p = refused_ability_problem(ds.abilities, ds.name)) {
            // D-144: the engine refuses the unit (build_game_state); reading the ability is Phase 4's.
            pool.left_out.emplace_back(*d.path, "D-144 (Phase 4): " + *p);
            continue;
        }
        if (!default_unit(ds, *d.path)) {
            pool.left_out.emplace_back(*d.path, "D-079: no legal unit can be made (every loadout refused or limited)");
            continue;
        }
        pool.sheets.emplace(*d.path, std::move(ds));
    }
    return pool;
}

// Removes the list's unit `k`, keeping every index that points past it (attached_to, embarked_in, the Warlord); a
// reference to `k` itself is dropped.
void remove_unit(ArmyList& list, std::size_t k) {
    list.units.erase(list.units.begin() + static_cast<std::ptrdiff_t>(k));
    const auto fix = [k](std::optional<std::size_t>& ref) {
        if (!ref) return;
        if (*ref == k) {
            ref.reset();
        } else if (*ref > k) {
            --*ref;
        }
    };
    for (ArmyUnit& u : list.units) {
        fix(u.attached_to);
        fix(u.embarked_in);
    }
    if (list.roster && list.roster->warlord) {
        if (list.roster->warlord->unit > k) --list.roster->warlord->unit;
    }
}

// 25.03 / 25.04 (D-139): the detachments of one attempt: in a random order, each taken when it fits the DP left (an
// Incursion army's 3DP detachment only alone) and no tag it has is at its maximum; after the first, each with an even
// chance, so armies with one detachment and with several are both drawn.
std::vector<std::string> draw_detachments(const Catalogue& c, BattleSize size, SplitMix64& rng) {
    std::vector<const Detachment*> order;
    for (const Detachment& d : c.detachments) order.push_back(&d);
    shuffle(order, rng);
    const int budget = battle_size_dp(size);
    std::vector<std::string> out;
    int dp = 0;
    std::map<std::string, int> tags;
    bool alone = false;
    for (const Detachment* d : order) {
        if (alone) break;
        if (!out.empty() && rng.below(2) == 0) continue;
        const bool incursion_three = size == BattleSize::Incursion && d->three_dp;
        if (incursion_three) {
            if (!out.empty()) continue;
            alone = true;  // 25.03: "a 3DP detachment ... the only detachment in an Incursion army"
        } else if (dp + d->dp > budget) {
            continue;
        }
        bool tag_full = false;
        for (const DetachmentTag& t : d->tags) {
            if (t.max && tags[t.name] >= *t.max) tag_full = true;
        }
        if (tag_full) continue;
        for (const DetachmentTag& t : d->tags) ++tags[t.name];
        dp += d->dp;
        out.push_back(d->name);
    }
    return out;
}

// 25.04 (D-146): the detachments' errors that name the Warlord's datasheets (`warlord_in`: Devoted of Ynnead's): the
// Warlord's datasheet id must be in each list.
std::vector<std::vector<std::string>> warlord_lists(const Catalogue& c, std::span<const std::string> detachments) {
    std::vector<std::vector<std::string>> out;
    for (const std::string& name : detachments) {
        const Detachment* d = find_detachment(c, name);
        if (d == nullptr) continue;
        for (const DetachmentError& e : d->errors) {
            if (e.on == d->name && !e.warlord_in.empty()) out.push_back(e.warlord_in);
        }
    }
    return out;
}

bool has_faction(const Catalogue& c, const std::string& path, const Datasheet& ds, std::string_view keyword) {
    const std::vector<std::string> factions = offered_faction_keywords(c, path, ds);  // D-146: the link's too
    return std::any_of(factions.begin(), factions.end(), [&](const std::string& f) { return lower(f) == lower(keyword); });
}

// 25.04 (D-146): may the datasheet's unit be the Warlord's with this army faction: a CHARACTER (or any model under a muster
// rule that waives it, Towering Example) with the faction keyword, not one that cannot be the Warlord.
bool may_lead(const Catalogue& c, const std::string& path, const Datasheet& ds, std::string_view army_faction) {
    if (warlord_rule(c, path) == WarlordRule::Cannot) return false;
    const MusterRule* rule = muster_rule(c, army_faction);
    if (!sheet_has(ds, "Character") && (rule == nullptr || !rule->warlord_without_character)) return false;
    return has_faction(c, path, ds, army_faction);
}

// The bodyguards' check of 19.01 with the roster's pairings (army_problems' own), for one trial attachment: no problem
// names `unit`.
bool attachment_ok(const Catalogue& c, const ArmyList& list, const std::vector<const Datasheet*>& sheets,
                   std::size_t unit, const RecordMarks* marks, const RuleRecords* records) {
    // M181b (D-199, LS2): each unit in the role the army gives it (a Leader made Support: roster_role_sheets).
    std::vector<Datasheet> leading = roster_role_sheets(c, records, list, sheets);
    std::vector<const Datasheet*> ptrs;
    std::vector<std::optional<std::size_t>> attached_to;
    for (std::size_t i = 0; i < sheets.size(); ++i) {
        if (leader_role(*sheets[i])) leading[i].bodyguards = roster_bodyguards(c, list, i, *sheets[i], marks, records);
    }
    for (std::size_t i = 0; i < sheets.size(); ++i) {
        ptrs.push_back(&leading[i]);
        attached_to.push_back(list.units[i].attached_to);
    }
    for (const AttachmentProblem& p : attachment_problems(ptrs, attached_to)) {
        if (p.unit == unit || (list.units[unit].attached_to && p.unit == *list.units[unit].attached_to)) return false;
    }
    // M162 (D-168): and the marks shared.
    for (const ArmyProblem& p : mark_problems(list, marks, sheets)) {
        if (p.unit == unit) return false;
    }
    return true;
}

}  // namespace

const std::vector<RosterExclusion>& random_roster_exclusions() {
    // D-144: none so far; the soak (ai/soak.hpp) lists what it finds here with its reason, for Phase 4.
    static const std::vector<RosterExclusion> kExclusions{};
    return kExclusions;
}

std::optional<std::string> unmusterable_reason(const Faction& faction) {
    if (faction.loaded.data == nullptr) return "D-144: faction '" + faction.id + "' has no catalogue";
    const Catalogue& c = *faction.loaded.data;
    const bool rule_waives = std::any_of(c.muster_rules.begin(), c.muster_rules.end(),
                                         [](const MusterRule& r) { return r.no_detachments; });  // D-146
    if (c.detachments.empty() && !rule_waives) {
        return "25.04 (D-140): " + c.name + " has no detachment, so it can't be mustered as an army of its own";
    }
    if (army_faction_keywords(c).empty()) {
        return "25.02 (D-140): " + c.name + " has no CHARACTER datasheet that may be the Warlord, so it gives no army "
               "faction keyword";
    }
    return std::nullopt;
}

std::optional<std::string> undrawable_reason(const Faction& faction, const DatasheetResolver& resolve,
                                             std::optional<BattleSize> size) {
    if (auto why = unmusterable_reason(faction)) return why;
    const Catalogue& c = *faction.loaded.data;
    const Pool pool = load_pool(c, resolve);
    const std::vector<std::string>& keywords = army_faction_keywords(c);
    std::optional<std::pair<std::string, int>> cheapest;  // the cheapest Warlord's unit: its name and least points
    for (const auto& [path, ds] : pool.sheets) {
        for (const std::string& k : keywords) {
            if (!may_lead(c, path, ds, k)) continue;
            if (!size) return std::nullopt;
            // 25.03 (D-146): the Warlord's unit fits the battle size's points (the Titans: none fits Incursion).
            const std::optional<ArmyUnit> unit = default_unit(ds, path);
            const int cost = unit ? unit_points(ds, *unit, 0, c.name) : battle_size_points(*size) + 1;
            if (cost <= battle_size_points(*size)) return std::nullopt;
            if (!cheapest || cost < cheapest->second) cheapest = std::make_pair(ds.name, cost);
        }
    }
    if (cheapest) {
        return "25.03 (D-146): no datasheet that may be the Warlord of " + c.name + " fits a " +
               std::string(battle_size_name(*size)) + " army's " + std::to_string(battle_size_points(*size)) +
               " points (the cheapest: " + cheapest->first + ", " + std::to_string(cheapest->second) + ")";
    }
    // Why the datasheets that could be the Warlord are left out (the first one's reason).
    std::string why;
    for (const auto& [what, reason] : pool.left_out) {
        if (!why.empty() || reason.rfind("D-144", 0) != 0) continue;
        try {
            const Datasheet ds = resolve(what);
            if (sheet_has(ds, "Character") && warlord_rule(c, what) != WarlordRule::Cannot) why = reason;
        } catch (const DataError&) {
        }
    }
    return "D-144 (Phase 4): every datasheet that may be the Warlord of " + c.name +
           " is left out of random rosters" + (why.empty() ? std::string() : " (e.g. " + why + ")");
}

std::vector<RosterPoolEntry> random_roster_pool(const Faction& faction, const DatasheetResolver& resolve) {
    if (faction.loaded.data == nullptr) throw DataError("D-144: faction '" + faction.id + "' has no catalogue");
    const Catalogue& c = *faction.loaded.data;
    const Pool pool = load_pool(c, resolve);
    std::vector<RosterPoolEntry> out;
    std::set<std::string> seen;
    for (const CatalogueDatasheet& d : c.datasheets) {
        RosterPoolEntry e{d.name, d.path, std::nullopt};
        if (d.path && !seen.insert(*d.path).second) continue;
        const std::string key = d.path ? *d.path : d.name;
        for (const auto& [what, why] : pool.left_out) {
            if (what == key) e.left_out = why;
        }
        out.push_back(std::move(e));
    }
    return out;
}

ArmyList random_roster_army(const Faction& faction, const DatasheetResolver& resolve, std::uint64_t seed,
                            BattleSize size, RandomArmyStats* stats) {
    if (const auto why = unmusterable_reason(faction)) throw DataError(*why);
    const Catalogue& c = *faction.loaded.data;
    const std::vector<std::string>& army_factions = army_faction_keywords(c);
    const Pool pool = load_pool(c, resolve);
    const int points_limit = battle_size_points(size);
    SplitMix64 rng(seed);
    std::string last_problem = "no attempt drew a Warlord";
    // M179 (D-196, F6): whether a record of the faction limits a datasheet per army ("at_most").
    const RuleRecords* records = faction.loaded.records.get();
    const bool any_at_most = records != nullptr && std::any_of(records->records.begin(), records->records.end(),
                                                               [](const RuleRecord& r) {
                                                                   return r.muster && !r.muster->at_most.empty();
                                                               });
    constexpr int kAttempts = 64;
    for (int attempt = 0; attempt < kAttempts; ++attempt) {
        if (stats != nullptr) ++stats->attempts;
        ArmyRoster roster;
        if (std::any_of(c.muster_rules.begin(), c.muster_rules.end(), [](const MusterRule& r) { return !r.allies; })) {
            // M144 (D-146): a catalogue with a muster rule (Towering Example): the army faction first; with the rule's
            // faction no detachment (the Select Detachment Rules step is ignored) and the rule's disposition.
            roster.army_faction = rng.below(4) == 0 ? army_factions[rng.below(army_factions.size())] : army_factions.front();
            if (const MusterRule* rule = muster_rule(c, roster.army_faction); rule != nullptr && rule->no_detachments) {
                roster.disposition = rule->disposition;
            } else {
                roster.detachments = draw_detachments(c, size, rng);
                const std::vector<ForceDisposition> given =
                    available_dispositions(c, std::span<const std::string>(roster.detachments));
                if (roster.detachments.empty() || given.empty()) continue;
                roster.disposition = given[rng.below(given.size())];
            }
        } else {
            roster.detachments = draw_detachments(c, size, rng);
            const std::vector<ForceDisposition> given =
                available_dispositions(c, std::span<const std::string>(roster.detachments));
            if (roster.detachments.empty() || given.empty()) continue;
            roster.disposition = given[rng.below(given.size())];
            // 25.02: the catalogue's main army faction keyword, now and then another it gives (own decision).
            roster.army_faction =
                rng.below(4) == 0 ? army_factions[rng.below(army_factions.size())] : army_factions.front();
        }
        const std::span<const std::string> chosen(roster.detachments);
        // The units available (25.04) that the pool can draw, in the catalogue's order.
        std::vector<std::string> files;
        for (const CatalogueDatasheet* d : available_units(c, chosen)) {
            if (d->path && pool.sheets.count(*d->path) != 0 &&
                std::find(files.begin(), files.end(), *d->path) == files.end()) {
                files.push_back(*d->path);
            }
        }
        // The Warlord's unit: a CHARACTER datasheet with the army faction keyword that may be the Warlord (any such
        // model under Towering Example, D-146), and one of the datasheets each detachment error about the Warlord names
        // (D-146: by id).
        const std::vector<std::vector<std::string>> named_lists = warlord_lists(c, chosen);
        std::vector<std::string> warlords;
        // The rest: no datasheet that must be the Warlord (25.04), none whose unit limit is 0 (25.03); those with the
        // army faction keyword apart (D-144, own decision: three draws in four are of them, so an army is mostly its
        // own faction's and not its allies').
        std::vector<std::string> others;
        std::vector<std::string> own;
        for (const std::string& f : files) {
            const Datasheet& ds = pool.sheets.at(f);
            const WarlordRule rule = warlord_rule(c, f);
            if (rule != WarlordRule::Must && roster_unit_limit(ds, size) > 0) {
                others.push_back(f);
                if (has_faction(c, f, ds, roster.army_faction)) own.push_back(f);
            }
            if (!may_lead(c, f, ds, roster.army_faction)) continue;
            const CatalogueDatasheet* offered = offered_at(c, f);
            if (std::any_of(named_lists.begin(), named_lists.end(), [&](const std::vector<std::string>& ids) {
                    return offered == nullptr || std::find(ids.begin(), ids.end(), offered->id) == ids.end();
                })) {
                continue;
            }
            warlords.push_back(f);
        }
        {
            // D-144 (own decision): a support unit (24.34) is the Warlord's unit only when no other can be: it must be
            // attached (25.04), and a Warlord's unit is never left out.
            std::vector<std::string> leading;
            for (const std::string& f : warlords) {
                if (leader_role(pool.sheets.at(f)) != AttachedRole::Support) leading.push_back(f);
            }
            if (!leading.empty()) warlords = std::move(leading);
        }
        if (warlords.empty()) {
            last_problem = "25.04: no datasheet can be the Warlord with " + roster.army_faction;
            continue;
        }
        ArmyList list{faction.name, faction.id, {}, size, std::nullopt};
        const std::vector<const MusterRule*> allies = ally_rules(c);  // M152 (D-154)
        // M173 (D-180, AS1, AS2): the detachments' "cannot_include" and "allies" parts.
        const std::vector<MusterPart> parts = [&] {
            ArmyList with = list;
            with.roster = roster;
            return roster_muster_parts(faction, with);
        }();
        std::map<const RecordMuster*, int> allied_points;  // each "allies" part's units' points so far
        CopyCounter copies;  // the points of later copies (unit_points; M181d, D-203: by a surcharge's keyword)
        std::map<std::string, int> named;   // by datasheet name: 25.03's unit limit
        int points = 0;
        const auto category_ok = [&](const Datasheet& ds, int cost) {
            std::vector<std::string> army;  // M152 (D-154): the units' datasheets with the candidate, for a conditional cap
            for (const ArmyUnit& u : list.units) army.push_back(pool.sheets.at(u.unit_file).name);
            army.push_back(ds.name);
            for (const CategoryLimit& limit : c.category_limits) {
                if (limit.unknown) continue;
                if (std::find(limit.datasheets.begin(), limit.datasheets.end(), ds.name) == limit.datasheets.end()) continue;
                const std::optional<int> cap = category_limit_cap(limit, size, chosen, army);
                if (!cap) continue;
                int count = limit.per == LimitPer::Points ? cost : 1;
                CopyCounter earlier;  // M181d (D-203)
                for (const ArmyUnit& u : list.units) {
                    const Datasheet& us = pool.sheets.at(u.unit_file);
                    const int e = earlier.earlier(&us, u.unit_file);
                    earlier.add(&us, u.unit_file);
                    if (std::find(limit.datasheets.begin(), limit.datasheets.end(), us.name) == limit.datasheets.end()) {
                        continue;
                    }
                    count += limit.per == LimitPer::Points ? unit_points(us, u, e, c.name) : 1;
                }
                if (count > *cap) return false;
            }
            return true;
        };
        // M179 (D-196, F6): a datasheet's limit per army ("at_most", Chosen of the Emperor), as selection_problems
        // checks it, with the unit added.
        const auto at_most_ok = [&](const ArmyUnit& added) {
            if (!any_at_most) return true;
            ArmyList trial = list;
            trial.roster = roster;
            trial.units.push_back(added);
            for (const RecordMuster* m : roster_muster(faction, trial)) {
                for (const RecordMusterAtMost& a : m->at_most) {
                    const int count = static_cast<int>(
                        std::count_if(trial.units.begin(), trial.units.end(), [&](const ArmyUnit& u) {
                            return muster_filter_matches(a.units, pool.sheets.at(u.unit_file));
                        }));
                    if (count > a.count) return false;
                }
            }
            return true;
        };
        const auto try_add = [&](const std::string& file) {
            const Datasheet& ds = pool.sheets.at(file);
            if (named[ds.name] >= roster_unit_limit(ds, size)) return false;  // 25.03: units with the same datasheet name
            const std::optional<ArmyUnit> unit = detail::random_unit(ds, file, rng);
            if (!unit) return false;
            const int cost = unit_points(ds, *unit, copies.earlier(&ds, file), c.name);
            if (points + cost > points_limit || !category_ok(ds, cost)) return false;
            if (inclusion_problem(parts, ds)) return false;  // M173 (D-180, AS1)
            if (!at_most_ok(*unit)) return false;            // M179 (D-196, F6)
            for (const MusterPart& p : parts) {
                // AS2: within the allies' points (enhancements are drawn later, within them too), and the Warlord's unit
                // (the first drawn) none of theirs with "not_warlord".
                const RecordMusterAllies* a = p.muster->allies ? &*p.muster->allies : nullptr;
                if (a == nullptr || !muster_filter_matches(a->units, ds)) continue;
                if (a->not_warlord && list.units.empty()) return false;
                if (a->points > 0 && allied_points[p.muster] + cost > a->points) return false;
            }
            if (!allies.empty()) {
                // M152 (D-154): the allies rules hold with the unit added (every model's keyword, the options).
                ArmyList trial = list;
                trial.roster = roster;
                trial.units.push_back(*unit);
                std::vector<const Datasheet*> ptrs;
                for (const ArmyUnit& u : trial.units) ptrs.push_back(&pool.sheets.at(u.unit_file));
                if (!ally_problems(trial, c, ptrs).empty()) return false;
            }
            list.units.push_back(*unit);
            points += cost;
            copies.add(&ds, file);
            ++named[ds.name];
            for (const MusterPart& p : parts) {
                if (p.muster->allies && muster_filter_matches(p.muster->allies->units, ds)) allied_points[p.muster] += cost;
            }
            return true;
        };
        if (!try_add(warlords[rng.below(warlords.size())])) continue;
        // "Select one CHARACTER model in that unit" (D-141: every model of a CHARACTER unit is one).
        roster.warlord = ArmyWarlord{0, list.units.front().models.front().type};
        int failures = 0;
        while (failures < 20 && !others.empty()) {
            // Armies of every size, not only full ones (D-079; D-144: a stop one draw in twenty).
            if (list.units.size() >= 2 && rng.below(20) == 0) break;
            const std::vector<std::string>& from = !own.empty() && rng.below(4) != 0 ? own : others;
            if (try_add(from[rng.below(from.size())])) {
                failures = 0;
            } else {
                ++failures;
            }
        }
        list.roster = roster;
        // M162 (D-168): the Marks of Chaos: each unit that must gain a mark gains one it can (own decision: at random).
        const RecordMarks* marks = roster_marks(faction, list);
        if (marks != nullptr) {
            for (ArmyUnit& u : list.units) {
                const std::vector<std::string> options = mark_options(*marks, pool.sheets.at(u.unit_file));
                if (!options.empty()) u.mark = options[rng.below(options.size())];
            }
        }
        {
            // Fisher-Yates (D-079): the Warlord isn't always first.
            std::vector<std::size_t> order(list.units.size());
            for (std::size_t i = 0; i < order.size(); ++i) order[i] = i;
            shuffle(order, rng);
            std::vector<ArmyUnit> units;
            for (const std::size_t i : order) units.push_back(list.units[i]);
            list.units = std::move(units);
            list.roster->warlord->unit = static_cast<std::size_t>(std::find(order.begin(), order.end(), 0) - order.begin());
        }
        const auto sheets_of = [&] {
            std::vector<const Datasheet*> out;
            for (const ArmyUnit& u : list.units) out.push_back(&pool.sheets.at(u.unit_file));
            return out;
        };
        // M210 (D-240): a unit's datasheet with the roster's own Declare Battle Formations rules (Loyal Protector).
        const auto with_rules = [&](std::size_t i) {
            Datasheet ds = pool.sheets.at(list.units[i].unit_file);
            set_unit_rules(c, faction.loaded.records.get(), list.units[i].unit_file, ds);
            return ds;
        };
        // 18.01 (app): a unit embarked within each DEDICATED TRANSPORT, else the transport is left out.
        for (std::size_t t = 0; t < list.units.size();) {
            const Datasheet& ts = pool.sheets.at(list.units[t].unit_file);
            if (!sheet_has(ts, "Dedicated Transport")) {
                ++t;
                continue;
            }
            const std::size_t before = transport_problems(list, resolve, &faction).size();  // D-196: records' spaces
            std::vector<std::size_t> candidates;
            for (std::size_t i = 0; i < list.units.size(); ++i) {
                const ArmyUnit& u = list.units[i];
                if (i == t || u.attached_to || u.embarked_in || u.reserves) continue;
                const Datasheet& us = pool.sheets.at(u.unit_file);
                if (us.transport || sheet_has(us, "Transport")) continue;
                if (leader_role(us) == AttachedRole::Support) continue;  // attached below (25.04): goes with its bodyguard
                if (takes_no_part(with_rules(i), false)) continue;       // joined below (M210, D-240)
                candidates.push_back(i);
            }
            shuffle(candidates, rng);
            bool carried = false;
            for (const std::size_t i : candidates) {
                list.units[i].embarked_in = t;
                if (transport_problems(list, resolve, &faction).size() < before &&
                    (marks == nullptr || mark_problems(list, marks, sheets_of()).empty())) {  // M162 (D-168)
                    carried = true;
                    break;
                }
                list.units[i].embarked_in.reset();
            }
            if (carried || list.roster->warlord->unit == t) {
                ++t;
            } else {
                remove_unit(list, t);
            }
        }
        // 25.03 / 25.04: enhancements, up to the limit, before the attachments (an enhancement can change whom its
        // bearer can lead, D-139 section 5).
        {
            std::vector<const Enhancement*> offered = enhancements_of(c, chosen);
            shuffle(offered, rng);
            const int wanted = static_cast<int>(rng.below(static_cast<std::size_t>(battle_size_enhancement_limit(size)) + 1));
            int given_count = 0;
            for (const Enhancement* e : offered) {
                if (given_count >= wanted) break;
                if (points + e->points > points_limit) continue;
                std::vector<std::size_t> bearers;
                for (std::size_t i = 0; i < list.units.size(); ++i) bearers.push_back(i);
                shuffle(bearers, rng);
                for (const std::size_t i : bearers) {
                    ArmyUnit& u = list.units[i];
                    const Datasheet ds = marked_sheet(pool.sheets.at(u.unit_file), u);  // M162 (D-168)
                    if (u.enhancement || sheet_has(ds, "Epic Hero")) continue;
                    if (std::any_of(allies.begin(), allies.end(), [&](const MusterRule* a) {
                            return a->allies->no_enhancements && ally_unit(c, *a, roster.army_faction, u.unit_file, ds);
                        })) {
                        continue;  // M152 (D-154): "they cannot be given Enhancements"
                    }
                    if (unit_no_enhancements(c, records, u.unit_file, ds)) continue;  // M185 (D-211, X11)
                    const bool character = sheet_has(ds, "Character");
                    if (!character && !e->upgrade) continue;
                    std::optional<std::string> model;
                    if (character) {
                        for (const ArmyModelGroup& g : u.models) {
                            if (!enhancement_bearer_problem(*e, ds, g.type)) {
                                model = g.type;
                                break;
                            }
                        }
                        if (!model) continue;
                    } else if (std::any_of(u.models.begin(), u.models.end(), [&](const ArmyModelGroup& g) {
                                   return enhancement_bearer_problem(*e, ds, g.type).has_value();
                               })) {
                        continue;
                    }
                    std::optional<std::string> detachment;
                    for (const std::string& d : e->detachments) {
                        if (!detachment && std::find(chosen.begin(), chosen.end(), d) != chosen.end()) detachment = d;
                    }
                    // M173 (D-180, AS2): "Kill Team units can only contain enhancements taken from this detachment", and
                    // the allies' points with the enhancement's.
                    const bool refused = std::any_of(parts.begin(), parts.end(), [&](const MusterPart& p) {
                        const RecordMusterAllies* a = p.muster->allies ? &*p.muster->allies : nullptr;
                        if (a == nullptr) return false;
                        if (a->enhancement_units && muster_filter_matches(*a->enhancement_units, ds) &&
                            detachment != std::optional<std::string>(p.detachment)) {
                            return true;
                        }
                        return a->points > 0 && muster_filter_matches(a->units, ds) && allied_points[p.muster] + e->points > a->points;
                    });
                    if (refused) continue;
                    for (const MusterPart& p : parts) {
                        if (p.muster->allies && muster_filter_matches(p.muster->allies->units, ds)) allied_points[p.muster] += e->points;
                    }
                    u.enhancement = ArmyEnhancement{e->name, detachment, model};
                    points += e->points;
                    ++given_count;
                    break;
                }
            }
        }
        // 25.04, 19.01: every support unit attached to a bodyguard it can lead, else left out. M210 (D-240): so is every
        // unit that must join one (own decision: a random army has no unit that takes no part in the battle).
        for (std::size_t i = 0; i < list.units.size();) {
            const Datasheet ds = with_rules(i);
            // M181b (D-199, LS2): or a Leader the army makes Support (Captain of the Honour Guard).
            const bool joins = takes_no_part(ds, false);
            const bool support = joins || leader_role(ds) == AttachedRole::Support ||
                                 roster_support(c, faction.loaded.records.get(), list, i, ds, sheets_of());
            if (list.units[i].attached_to || !support) {
                ++i;
                continue;
            }
            const std::vector<std::string> can_lead = roster_bodyguards(c, list, i, ds, marks, faction.loaded.records.get());
            std::vector<std::size_t> candidates;
            for (std::size_t b = 0; b < list.units.size(); ++b) {
                const ArmyUnit& bu = list.units[b];
                if (b == i || (bu.attached_to && !joins) || bu.embarked_in) continue;
                const Datasheet& bs = pool.sheets.at(bu.unit_file);
                if (joins ? !cannot_join(ds, bs, {}).has_value()
                          : std::find(can_lead.begin(), can_lead.end(), bs.name) != can_lead.end()) {
                    candidates.push_back(b);
                }
            }
            shuffle(candidates, rng);
            bool attached = false;
            for (const std::size_t b : candidates) {
                list.units[i].attached_to = b;
                if (attachment_ok(c, list, sheets_of(), i, marks, faction.loaded.records.get())) {
                    attached = true;
                    break;
                }
                list.units[i].attached_to.reset();
            }
            if (attached || list.roster->warlord->unit == i) {
                ++i;
            } else {
                remove_unit(list, i);
            }
        }
        // 23.01: "all AIRCRAFT units must be placed in strategic reserves" (20.01's 50% is army_problems').
        for (ArmyUnit& u : list.units) {
            if (!u.attached_to && !u.embarked_in && sheet_has(pool.sheets.at(u.unit_file), "Aircraft")) u.reserves = true;
        }
        const std::vector<ArmyProblem> problems = army_problems(list, faction, resolve);
        if (problems.empty()) return list;
        last_problem = problems.front().reason;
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
    throw DataError("D-144: no legal random roster of " + faction.name + " in " + std::to_string(kAttempts) +
                    " attempts (the last: " + last_problem + ")");
}

}  // namespace wh40k::core
