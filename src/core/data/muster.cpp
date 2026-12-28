#include "core/data/muster.hpp"

#include <algorithm>
#include <cctype>
#include <map>
#include <set>
#include <string_view>

#include "core/data/attachment.hpp"
#include "core/data/load_error.hpp"
#include "core/data/unit_files.hpp"

namespace wh40k::core {

namespace {

bool iequals(std::string_view a, std::string_view b) {
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) {
               return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y));
           });
}

// 02.05: a keyword or faction keyword of the datasheet (case-insensitive).
bool sheet_has(const Datasheet& ds, std::string_view keyword) {
    const auto is = [keyword](const std::string& k) { return iequals(k, keyword); };
    return std::any_of(ds.keywords.begin(), ds.keywords.end(), is) ||
           std::any_of(ds.faction_keywords.begin(), ds.faction_keywords.end(), is);
}

bool chosen(const ArmyRoster& r, std::string_view detachment) {
    return std::find(r.detachments.begin(), r.detachments.end(), detachment) != r.detachments.end();
}

std::string joined(const std::vector<std::string>& names, const char* last = " and ") {
    std::string out;
    for (std::size_t i = 0; i < names.size(); ++i) {
        out += (i == 0 ? "" : i + 1 == names.size() ? last : ", ") + names[i];
    }
    return out;
}

std::string ordinal(int n) {
    static constexpr const char* kSmall[] = {"", "first", "second", "third", "fourth", "fifth", "sixth", "seventh"};
    return n > 0 && n < 8 ? kSmall[n] : std::to_string(n) + "th";
}

bool has_model_type(const ArmyUnit& u, std::string_view type) {
    return std::any_of(u.models.begin(), u.models.end(),
                       [type](const ArmyModelGroup& g) { return g.type == type && g.count > 0; });
}

// M143 (D-145): a frozen copy (an older list after a data swap) is the datasheet it was copied from.
const CatalogueDatasheet* offered_by_path(const Catalogue& c, const std::string& unit_file) {
    const std::string path = unfrozen_path(canonical_unit_file(unit_file));
    const auto it = std::find_if(c.datasheets.begin(), c.datasheets.end(),
                                 [&](const CatalogueDatasheet& d) { return d.path && unfrozen_path(*d.path) == path; });
    return it == c.datasheets.end() ? nullptr : &*it;
}

// The enhancements of that name among the roster's detachments (in the file's order).
std::vector<const Enhancement*> named(const Catalogue& c, const ArmyRoster& r, std::string_view name) {
    std::vector<const Enhancement*> out;
    for (const Enhancement* e : enhancements_of(c, std::span<const std::string>(r.detachments))) {
        if (e->name == name) out.push_back(e);
    }
    return out;
}

// The list indices of each unit the list forms (formed_units), by any of its members.
std::vector<std::size_t> formed_index(const ArmyList& list) {
    std::vector<std::size_t> out(list.units.size(), 0);
    const std::vector<std::vector<std::size_t>> formed = formed_units(list);
    for (std::size_t f = 0; f < formed.size(); ++f) {
        for (const std::size_t i : formed[f]) out[i] = f;
    }
    return out;
}

// ---- 25.01, 25.02 ----

void roster_records(const ArmyList& list, const Catalogue& c, std::vector<ArmyProblem>& out) {
    const ArmyRoster& r = *list.roster;
    const std::vector<std::string>& factions = army_faction_keywords(c);
    if (r.army_faction.empty()) {
        out.push_back({std::nullopt, "25.02: the roster notes no army faction (one faction keyword" +
                                         (factions.empty() ? std::string(")") : ": " + joined(factions, " or ") + ")")});
    } else if (std::none_of(factions.begin(), factions.end(),
                            [&](const std::string& f) { return iequals(f, r.army_faction); })) {
        // 25.02 (D-140): the faction keywords of the CHARACTER datasheets the catalogue offers that may be the Warlord.
        out.push_back({std::nullopt, "25.02 (D-140): '" + r.army_faction + "' is not an army faction of " + c.name +
                                         (factions.empty() ? std::string(" (it has none)")
                                                           : " (" + joined(factions, " or ") + ")")});
    }
    const MusterRule* rule = muster_rule(c, r.army_faction);
    // M144 (D-146): Towering Example: "ignore the Select Detachment Rules step".
    if (r.detachments.empty() && (rule == nullptr || !rule->no_detachments)) {
        out.push_back({std::nullopt, "25.04: the army has no detachment: choose at least one"});
    }
    if (!r.warlord) {
        out.push_back({std::nullopt, rule != nullptr && rule->warlord_without_character
                                         ? "25.04 (D-146): the roster names no Warlord (" + rule->rule + ": one " +
                                               rule->army_faction + " model)"
                                         : std::string("25.04: the roster names no Warlord (one CHARACTER model of a "
                                                       "CHARACTER unit)")});
    } else if (r.warlord->unit >= list.units.size()) {
        out.push_back({std::nullopt, "25.01: the Warlord's unit (" + std::to_string(r.warlord->unit) +
                                         ") is not a unit of the roster"});
    } else if (!has_model_type(list.units[r.warlord->unit], r.warlord->model)) {
        out.push_back({r.warlord->unit, "25.01: the Warlord's model '" + r.warlord->model + "' is not a model of this unit"});
    }
}

// ---- 25.03, 25.04: detachments ----

void detachment_checks(const ArmyList& list, const Catalogue& c, std::vector<ArmyProblem>& out) {
    const ArmyRoster& r = *list.roster;
    // M144 (D-146): "if your Army Faction is <K>, ignore the Select Detachment Rules step" (Towering Example).
    if (const MusterRule* rule = muster_rule(c, r.army_faction); rule != nullptr && rule->no_detachments) {
        if (!r.detachments.empty()) {
            out.push_back({std::nullopt, "25.04 (D-146): " + rule->rule + ": an army whose army faction is " +
                                             rule->army_faction +
                                             " ignores the Select Detachment Rules step, so it selects no detachment"});
        }
        return;
    }
    int dp = 0;
    std::set<std::string> seen;
    std::map<std::string, std::vector<std::string>> by_tag;  // a tag with a maximum: the chosen detachments with it
    std::map<std::string, int> tag_max;
    const Detachment* only = nullptr;
    for (const std::string& name : r.detachments) {
        // 25.04: "You can only select from those available to your army faction ... You cannot select the same detachment
        // more than once".
        const Detachment* d = find_detachment(c, name);
        if (d == nullptr) {
            out.push_back({std::nullopt, "25.04: '" + name + "' is not a detachment available to the army faction (" +
                                             c.name + ")"});
            continue;
        }
        if (!seen.insert(name).second) {
            out.push_back({std::nullopt, "25.04: the " + name + " detachment is selected more than once"});
            continue;
        }
        dp += d->dp;
        only = d;
        for (const DetachmentTag& t : d->tags) {
            if (!t.max) continue;
            by_tag[t.name].push_back(name);
            tag_max[t.name] = *t.max;
        }
    }
    // 25.03 / 25.04: "you cannot select detachments with a combined value of more than" the battle size's DP; "If you are
    // playing an Incursion battle, you can select a 3DP detachment as your only detachment".
    const int limit = battle_size_dp(list.battle_size);
    const bool incursion_3dp = list.battle_size == BattleSize::Incursion && seen.size() == 1 && only != nullptr &&
                               only->three_dp && r.detachments.size() == 1;
    if (dp > limit && !incursion_3dp) {
        out.push_back({std::nullopt, "25.03: the detachments cost " + std::to_string(dp) + " DP, more than the " +
                                         std::string(battle_size_name(list.battle_size)) + " battle's " +
                                         std::to_string(limit) +
                                         (list.battle_size == BattleSize::Incursion
                                              ? " (a 3DP detachment can only be an Incursion army's only detachment)"
                                              : "")});
    }
    // 25.04 (D-139): "cannot be taken with another <tag> detachment".
    for (const auto& [tag, names] : by_tag) {
        if (static_cast<int>(names.size()) > tag_max.at(tag)) {
            out.push_back({std::nullopt, "25.04 (D-139): the " + joined(names) + " detachments are all " + tag +
                                             " detachments; an army can include at most " +
                                             std::to_string(tag_max.at(tag))});
        }
    }
}

// 25.04 (D-139): BSData's errors that name a detachment: on the detachment itself, while it is chosen (M144, D-146: one
// whose condition names the Warlord's datasheets, `warlord_in`, is met when the Warlord's unit is one of them, by BSData
// id: Devoted of Ynnead's "You must select Yvraine or the Yncarne as Warlord"); on a datasheet, that datasheet only with
// the detachment.
void detachment_errors(const ArmyList& list, const Catalogue& c, std::span<const Datasheet* const> sheets,
                       std::vector<ArmyProblem>& out) {
    const ArmyRoster& r = *list.roster;
    for (const Detachment& d : c.detachments) {
        for (const DetachmentError& e : d.errors) {
            if (e.on == d.name) {
                if (!chosen(r, d.name)) continue;
                if (!e.warlord_in.empty()) {
                    if (!r.warlord || r.warlord->unit >= list.units.size()) continue;  // no Warlord yet: 25.01 says so
                    const CatalogueDatasheet* w = offered_by_path(c, list.units[r.warlord->unit].unit_file);
                    if (w != nullptr &&
                        std::find(e.warlord_in.begin(), e.warlord_in.end(), w->id) != e.warlord_in.end()) {
                        continue;
                    }
                }
                out.push_back({std::nullopt, "25.04 (D-139): the " + d.name + " detachment: " + e.text});
                continue;
            }
            if (chosen(r, d.name)) continue;
            for (std::size_t i = 0; i < sheets.size(); ++i) {
                if (sheets[i] != nullptr && sheets[i]->name == e.on) {
                    out.push_back({i, "25.04 (D-139): " + e.text});
                }
            }
        }
    }
}

// M152 (D-154): each unit's datasheet name, for the conditional caps ("" when unresolved).
std::vector<std::string> army_names(const ArmyList& list, std::span<const Datasheet* const> sheets) {
    std::vector<std::string> out;
    for (std::size_t i = 0; i < list.units.size(); ++i) {
        out.push_back(i < sheets.size() && sheets[i] != nullptr ? sheets[i]->name : std::string());
    }
    return out;
}

// ---- 25.03, 25.04: units ----

void unit_checks(const ArmyList& list, const Catalogue& c, std::span<const Datasheet* const> sheets,
                 std::span<const int> points, std::vector<ArmyProblem>& out) {
    const ArmyRoster& r = *list.roster;
    std::map<std::string, int> copies;
    for (std::size_t i = 0; i < list.units.size(); ++i) {
        const ArmyUnit& u = list.units[i];
        // 25.04 "You can only select units with your faction keyword and units available to your army faction" (D-140:
        // what the catalogue offers, with the detachments' restrictions, D-139; D-146: the offer covers both halves,
        // less the restrictions 25.04's "all restrictions" places, such as another chapter's datasheets).
        const CatalogueDatasheet* offered = offered_by_path(c, u.unit_file);
        if (offered == nullptr) {
            out.push_back({i, "25.04 (D-146): '" + u.unit_file + "' is not a datasheet " + c.name +
                                  " offers (units with the army's faction keyword and units available to its army "
                                  "faction, less the restrictions on them)"});
        } else if (const auto p = unit_availability_problem(c, std::span<const std::string>(r.detachments), *offered)) {
            out.push_back({i, *p});
        }
        if (sheets[i] == nullptr) continue;
        // 25.03: the unit limit (D-141: computed from the keywords, BSData's lower force limit kept), on "the number of
        // units with the same datasheet name": counted by name, not by file, since a catalogue can offer two files of one
        // name (Black Templars' own Gladiator Lancer and the Space Marines one).
        const int copy = ++copies[sheets[i]->name];
        const int limit = roster_unit_limit(*sheets[i], list.battle_size);
        if (copy > limit) {
            out.push_back({i, "25.03: at " + std::string(battle_size_name(list.battle_size)) + " an army may include at most " +
                                  std::to_string(limit) + " '" + sheets[i]->name + "' units (this is the " +
                                  ordinal(copy) + ")"});
        }
    }
    // 25.04 "all restrictions placed on it by the rules and units" (D-139 section 8): the category limits per battle
    // size. A limit whose cap depends on the army's other units (`unknown`) is not checked: unverified_limits notes it
    // (D-146). M152 (D-154): one BSData's conditions give is checked on the army's units.
    const std::vector<std::string> army = army_names(list, sheets);
    for (const CategoryLimit& limit : c.category_limits) {
        if (limit.unknown) continue;
        const std::optional<int> cap = category_limit_cap(limit, list.battle_size,
                                                          std::span<const std::string>(r.detachments), army);
        if (!cap) continue;
        int count = 0;
        std::optional<std::size_t> last;
        for (std::size_t i = 0; i < list.units.size(); ++i) {
            if (sheets[i] == nullptr ||
                std::find(limit.datasheets.begin(), limit.datasheets.end(), sheets[i]->name) == limit.datasheets.end()) {
                continue;
            }
            count += limit.per == LimitPer::Points ? points[i] : 1;
            last = i;
        }
        if (count > *cap) {
            out.push_back({last, std::string(limit.conditional ? "25.04 (D-154): " : "25.04 (D-139): ") + "the army's '" +
                                     limit.category + "' units " +
                                     (limit.per == LimitPer::Points ? "cost " + std::to_string(count) + " points"
                                                                    : "number " + std::to_string(count)) +
                                     ", more than the " + std::string(battle_size_name(list.battle_size)) + " limit of " +
                                     std::to_string(*cap) + (limit.per == LimitPer::Points ? " points" : "") +
                                     (limit.conditional ? " with the army's other units" : "")});
        }
    }
}

// ---- 25.04 (M152, D-154): the allies rules ----

std::string rule_label(const MusterRule& rule) {
    return rule.swap ? rule.rule + " (" + rule.swap->rule + ")" : rule.rule;
}

std::string option_text(const AllyOption& o, const std::string& faction) {
    std::string kws;
    for (const std::string& k : o.keywords) kws += k + " ";
    return std::to_string(o.models) + " " + kws + faction + " model" + (o.models == 1 ? "" : "s");
}

void ally_checks(const ArmyList& list, const Catalogue& c, std::span<const Datasheet* const> sheets,
                 std::vector<ArmyProblem>& out) {
    const ArmyRoster& r = *list.roster;
    for (const MusterRule* rule : ally_rules(c)) {
        const AllyAllowance& a = *rule->allies;
        const std::vector<std::size_t> allied = ally_units(list, c, sheets, *rule);
        if (allied.empty()) continue;
        const std::string label = rule_label(*rule);
        // "If every model in your army has the <K> keyword".
        for (std::size_t i = 0; i < list.units.size() && i < sheets.size(); ++i) {
            if (sheets[i] == nullptr) continue;
            const std::vector<std::string> kws = offered_keywords(c, list.units[i].unit_file, *sheets[i]);
            if (std::none_of(kws.begin(), kws.end(), [&](const std::string& k) { return iequals(k, a.every_model); })) {
                out.push_back({i, "25.04 (D-154): " + label + ": an army can include " + a.faction +
                                      " models only if every model in it has the " + a.every_model + " keyword; " +
                                      sheets[i]->name + " does not"});
            }
        }
        // "you can include [either] <option> [or <option>]".
        int models = 0;
        std::vector<std::string> names;
        for (const std::size_t i : allied) {
            for (const ArmyModelGroup& g : list.units[i].models) models += g.count;
            if (std::find(names.begin(), names.end(), sheets[i]->name) == names.end()) names.push_back(sheets[i]->name);
        }
        const bool fits = std::any_of(a.options.begin(), a.options.end(), [&](const AllyOption& o) {
            if (models > o.models) return false;
            return std::all_of(allied.begin(), allied.end(), [&](std::size_t i) {
                const std::vector<std::string> kws = offered_keywords(c, list.units[i].unit_file, *sheets[i]);
                return std::all_of(o.keywords.begin(), o.keywords.end(), [&](const std::string& k) {
                    return std::any_of(kws.begin(), kws.end(), [&](const std::string& x) { return iequals(x, k); });
                });
            });
        });
        if (!fits) {
            std::vector<std::string> options;
            for (const AllyOption& o : a.options) options.push_back(option_text(o, a.faction));
            out.push_back({allied.back(), "25.04 (D-154): " + label + ": an army can include " +
                                              (options.size() > 1 ? "either " : "") + joined(options, " or ") +
                                              "; it has " + std::to_string(models) + " " + a.faction + " model" +
                                              (models == 1 ? "" : "s") + " (" + joined(names) + ")"});
        }
        // "None of these models can be your WARLORD, and they cannot be given Enhancements."
        for (const std::size_t i : allied) {
            if (a.not_warlord && r.warlord && r.warlord->unit == i) {
                out.push_back({i, "25.04 (D-154): " + label + ": none of the " + a.faction +
                                      " models it allows can be your WARLORD (" + sheets[i]->name + ")"});
            }
            if (a.no_enhancements && list.units[i].enhancement) {
                out.push_back({i, "25.04 (D-154): " + label + ": the " + a.faction +
                                      " models it allows cannot be given enhancements (" + sheets[i]->name + ")"});
            }
        }
    }
}

// ---- 25.04: the Warlord ----

void warlord_checks(const ArmyList& list, const Catalogue& c, std::span<const Datasheet* const> sheets,
                    std::span<const RecordMuster* const> muster, std::vector<ArmyProblem>& out) {
    const ArmyRoster& r = *list.roster;
    const Datasheet* w = nullptr;
    if (r.warlord && r.warlord->unit < list.units.size()) {
        const std::size_t i = r.warlord->unit;
        w = sheets[i];
        if (w != nullptr) {
            // "Select one CHARACTER unit to be your Warlord's unit. This must be a unit that has the faction keyword you
            // chose as your army faction." M144 (D-146): Towering Example: "select one <K> model from your army to be
            // your WARLORD, even though that model does not have the CHARACTER keyword".
            const MusterRule* rule = muster_rule(c, r.army_faction);
            if (!sheet_has(*w, "Character") && (rule == nullptr || !rule->warlord_without_character)) {
                out.push_back({i, "25.04: the Warlord's unit must be a CHARACTER unit; " + w->name + " is not"});
            }
            const std::vector<std::string> factions = offered_faction_keywords(c, list.units[i].unit_file, *w);
            if (!r.army_faction.empty() && std::none_of(factions.begin(), factions.end(), [&](const std::string& f) {
                    return iequals(f, r.army_faction);
                })) {
                out.push_back({i, "25.04: the Warlord's unit must have the army faction keyword '" + r.army_faction +
                                      "'; " + w->name + " does not"});
            }
            // "Rules that state that a model cannot be your WARLORD take precedence over ones that require it".
            // M168 (D-174): unless a detachment rule says it can be (Vanguard Prime: "DEATHLEAPER ... can be your
            // WARLORD").
            if (warlord_rule(c, list.units[i].unit_file) == WarlordRule::Cannot && !muster_warlord_allowed(muster, *w)) {
                out.push_back({i, "25.04 (D-139): " + w->name + " cannot be your WARLORD"});
            }
        }
    }
    // "Some units have a rule on their datasheet stating that they must be your WARLORD. If you want to include one or
    // more of these units in your army, you must select one of them to be your WARLORD."
    std::vector<std::string> musts;
    for (std::size_t i = 0; i < list.units.size(); ++i) {
        if (sheets[i] == nullptr || warlord_rule(c, list.units[i].unit_file) != WarlordRule::Must) continue;
        if (std::find(musts.begin(), musts.end(), sheets[i]->name) == musts.end()) musts.push_back(sheets[i]->name);
    }
    const bool warlord_is_must = r.warlord && r.warlord->unit < list.units.size() &&
                                 warlord_rule(c, list.units[r.warlord->unit].unit_file) == WarlordRule::Must;
    if (!musts.empty() && !warlord_is_must) {
        out.push_back({std::nullopt, "25.04 (D-139): the army includes " + joined(musts, " or ") +
                                         ", so one of them must be your WARLORD"});
    }
}

// ---- 25.03, 25.04: enhancements ----

void enhancement_checks(const ArmyList& list, const Catalogue& c, std::span<const Datasheet* const> sheets,
                        std::vector<ArmyProblem>& out) {
    std::map<std::string, std::vector<std::size_t>> by_name;  // each enhancement's units, in list order
    std::map<std::string, const Enhancement*> found;
    const std::vector<std::size_t> formed_with = formed_index(list);
    std::map<std::size_t, std::size_t> first_in_formed;  // formed unit -> the first of its units with an enhancement
    for (std::size_t i = 0; i < list.units.size(); ++i) {
        const ArmyUnit& u = list.units[i];
        if (!u.enhancement) continue;
        // "No unit (including attached units) can have more than one enhancement."
        if (!first_in_formed.emplace(formed_with[i], i).second) {
            out.push_back({i, "25.04: no unit (including attached units) can have more than one enhancement; this "
                              "unit's attached unit already has one"});
        }
        const Enhancement* e = roster_enhancement(c, list, i);
        if (e == nullptr) {
            if (const auto p = enhancement_record_problem(c, list, i)) out.push_back({i, *p});
            continue;
        }
        by_name[e->name].push_back(i);
        found.emplace(e->name, e);
        const Datasheet* sheet = sheets[i];
        if (sheet == nullptr) continue;
        const bool character = sheet_has(*sheet, "Character");
        // "Only CHARACTER units can be given enhancements" (Upgrades: "These can be given to non-Character units").
        if (!character && !e->upgrade) {
            out.push_back({i, "25.04: only CHARACTER units can be given enhancements; " + sheet->name + " is not one (" +
                                  e->name + " is not an Upgrade)"});
        }
        // "EPIC HEROES models cannot be given enhancements."
        if (sheet_has(*sheet, "Epic Hero")) {
            out.push_back({i, "25.04: EPIC HERO models cannot be given enhancements (" + sheet->name + ")"});
        }
        if (character) {
            // "If such a unit contains more than one model, select one CHARACTER model in that unit to have that
            // enhancement" (D-141: a CHARACTER unit's record always names the model).
            if (!u.enhancement->model) {
                out.push_back({i, "25.04: select the CHARACTER model of " + sheet->name + " to have " + e->name});
            } else if (!has_model_type(u, *u.enhancement->model)) {
                out.push_back({i, "25.01: " + e->name + "'s model '" + *u.enhancement->model +
                                      "' is not a model of this unit"});
            } else if (const auto p = enhancement_bearer_problem(*e, *sheet, *u.enhancement->model)) {
                out.push_back({i, *p});
            }
        } else if (u.enhancement->model) {
            out.push_back({i, "25.04 (D-141): an Upgrade given to a non-CHARACTER unit is the whole unit's: name no model"});
        } else {
            // The enhancement's own restriction, on every model of the unit (D-141).
            for (const ArmyModelGroup& g : u.models) {
                if (const auto p = enhancement_bearer_problem(*e, *sheet, g.type)) {
                    out.push_back({i, *p});
                    break;
                }
            }
        }
    }
    // "Your army cannot include more than one of the same enhancement"; Upgrades: "You can include up to three of the
    // same Upgrade" (D-141: one name is one enhancement; BSData's roster maximum where it is lower).
    int counted = 0;
    for (const auto& [name, units] : by_name) {
        const Enhancement* e = found.at(name);
        int most = e->upgrade ? 3 : 1;
        if (e->max) most = std::min(most, *e->max);
        for (std::size_t k = static_cast<std::size_t>(std::max(most, 0)); k < units.size(); ++k) {
            out.push_back({units[k], "25.04: the army can include " + name + " at most " +
                                         (most == 1 ? std::string("once") : std::to_string(most) + " times") +
                                         (e->upgrade ? " (an Upgrade)" : "") + "; this is the " +
                                         ordinal(static_cast<int>(k) + 1)});
        }
        // 25.04: "the second and third instances of the same Upgrade do not count towards the total number of
        // enhancements in your army".
        counted += e->upgrade ? 1 : static_cast<int>(units.size());
    }
    const int limit = battle_size_enhancement_limit(list.battle_size);
    if (counted > limit) {
        out.push_back({std::nullopt, "25.03: the army includes " + std::to_string(counted) +
                                         " enhancements, more than the " + std::string(battle_size_name(list.battle_size)) +
                                         " limit of " + std::to_string(limit) +
                                         " (the second and third of an Upgrade don't count)"});
    }
}

}  // namespace

const Enhancement* roster_enhancement(const Catalogue& c, const ArmyList& list, std::size_t i) {
    if (!list.roster || i >= list.units.size() || !list.units[i].enhancement) return nullptr;
    const ArmyEnhancement& rec = *list.units[i].enhancement;
    const ArmyRoster& r = *list.roster;
    if (rec.detachment) {
        if (!chosen(r, *rec.detachment)) return nullptr;
        return find_enhancement(c, rec.name, *rec.detachment);
    }
    const std::vector<const Enhancement*> candidates = named(c, r, rec.name);
    return candidates.size() == 1 ? candidates.front() : nullptr;
}

std::optional<std::string> enhancement_record_problem(const Catalogue& c, const ArmyList& list, std::size_t i) {
    if (!list.roster || i >= list.units.size() || !list.units[i].enhancement) return std::nullopt;
    if (roster_enhancement(c, list, i) != nullptr) return std::nullopt;
    const ArmyEnhancement& rec = *list.units[i].enhancement;
    const ArmyRoster& r = *list.roster;
    // 25.04: "Select all of the enhancements you want to include from the detachments you selected".
    if (rec.detachment) {
        if (!chosen(r, *rec.detachment)) {
            return "25.04: " + rec.name + " is an enhancement of the " + *rec.detachment +
                   " detachment, which is not selected";
        }
        return "25.04: " + rec.name + " is not an enhancement of the " + *rec.detachment + " detachment";
    }
    const std::vector<const Enhancement*> candidates = named(c, r, rec.name);
    if (candidates.empty()) return "25.04: " + rec.name + " is not an enhancement of the selected detachments";
    std::vector<std::string> of;
    for (const Enhancement* e : candidates) {
        for (const std::string& d : e->detachments) {
            if (chosen(r, d) && std::find(of.begin(), of.end(), d) == of.end()) of.push_back(d);
        }
    }
    return "25.04 (D-141): " + rec.name + " is an enhancement of the " + joined(of) +
           " detachments: the roster names which (\"detachment\")";
}

namespace {

bool sheet_matches(const RecordUnitFilter& f, const Datasheet& sheet);

// M174b (D-189, AT1): the datasheets whose ability lets a leader that can be attached to one of `out` be attached to
// them instead, added to `out` (in the records' order, each once).
void widen_bodyguards(const Catalogue& c, const RuleRecords& records, const Datasheet& sheet,
                      std::vector<std::string>& out) {
    const std::vector<std::string> before = out;
    for (const RuleRecord& r : records.records) {
        if (r.key.kind != RuleKind::DatasheetAbility || !r.muster || r.muster->bodyguards.empty()) continue;
        const bool widens = std::any_of(r.muster->bodyguards.begin(), r.muster->bodyguards.end(),
                                        [&](const RecordMusterBodyguard& b) {
                                            return std::find(before.begin(), before.end(), b.as) != before.end() &&
                                                   sheet_matches(b.leaders, sheet);
                                        });
        if (!widens) continue;
        for (const CatalogueDatasheet& d : c.datasheets) {
            if (!record_is_for(r, RuleKey{RuleKind::DatasheetAbility, d.id, r.key.name, {}})) continue;
            if (d.name != sheet.name && std::find(out.begin(), out.end(), d.name) == out.end()) out.push_back(d.name);
        }
    }
}

}  // namespace

std::vector<std::string> roster_bodyguards(const Catalogue& c, const ArmyList& list, std::size_t i,
                                           const Datasheet& sheet, const RecordMarks* marks, const RuleRecords* records) {
    const std::vector<std::string> none;
    const std::span<const std::string> detachments =
        list.roster ? std::span<const std::string>(list.roster->detachments) : std::span<const std::string>(none);
    std::vector<std::string> out = bodyguards_with(c, detachments, roster_enhancement(c, list, i), sheet);
    if (records != nullptr) widen_bodyguards(c, *records, sheet, out);
    if (marks == nullptr || !marks->same_attached) return out;
    // M162 (D-168): "A CHARACTER/EPIC HERO unit can only be attached to a unit if both units share the same keyword":
    // the detachment's pairings that BSData conditions on that keyword (unread by the fetch tool), the mark checked by
    // mark_problems.
    for (const std::string& name : detachments) {
        const Detachment* d = find_detachment(c, name);
        if (d == nullptr) continue;
        for (const AttachmentOverride& a : d->attachments) {
            if (a.leader != sheet.name) continue;
            for (const std::string& b : a.unread) {
                if (std::find(out.begin(), out.end(), b) == out.end()) out.push_back(b);
            }
        }
    }
    return out;
}

// ---- M162 (D-168): the Marks of Chaos ----

namespace {

bool same_keyword(std::string_view a, std::string_view b) {
    return std::equal(a.begin(), a.end(), b.begin(), b.end(), [](char x, char y) {
        return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y));
    });
}

// App 02.01.01: the datasheet's name is a keyword too.
bool sheet_has_keyword(const Datasheet& sheet, std::string_view k) {
    const auto is = [k](const std::string& x) { return same_keyword(x, k); };
    return is(sheet.name) || std::any_of(sheet.keywords.begin(), sheet.keywords.end(), is) ||
           std::any_of(sheet.faction_keywords.begin(), sheet.faction_keywords.end(), is);
}

// A muster filter is of keywords alone (the reader refuses the rest).
bool sheet_matches(const RecordUnitFilter& f, const Datasheet& sheet) {
    const auto has = [&sheet](const std::string& k) { return sheet_has_keyword(sheet, k); };
    return std::all_of(f.keywords.begin(), f.keywords.end(), has) &&
           std::none_of(f.not_keywords.begin(), f.not_keywords.end(), has) &&
           (f.any_keywords.empty() || std::any_of(f.any_keywords.begin(), f.any_keywords.end(), has));
}

std::string mark_label(const ArmyList& list, std::size_t i, const Datasheet* sheet) {
    return (sheet != nullptr ? sheet->name : list.units[i].unit_file) + " (unit " + std::to_string(i + 1) + ")";
}

}  // namespace

const RecordMarks* roster_marks(const Catalogue& c, const RuleRecords* records, const ArmyList& list) {
    if (records == nullptr || !list.roster) return nullptr;
    for (const std::string& name : list.roster->detachments) {
        const Detachment* d = find_detachment(c, name);
        if (d == nullptr) continue;
        for (const NamedText& rule : d->rules) {
            RuleKey key;
            key.kind = RuleKind::DetachmentRule;
            key.id = rule.id;
            const RuleRecord* r = records->find(key);
            if (r != nullptr && r->marks) return &*r->marks;
        }
    }
    return nullptr;
}

const RecordMarks* roster_marks(const Faction& faction, const ArmyList& list) {
    if (faction.loaded.data == nullptr) return nullptr;
    return roster_marks(*faction.loaded.data, faction.loaded.records.get(), list);
}

bool needs_mark(const RecordMarks& marks, const Datasheet& sheet) {
    if (!sheet_matches(marks.units, sheet)) return false;
    return std::none_of(marks.keywords.begin(), marks.keywords.end(),
                        [&sheet](const std::string& m) { return sheet_has_keyword(sheet, m); });
}

std::vector<std::string> mark_options(const RecordMarks& marks, const Datasheet& sheet) {
    std::vector<std::string> out;
    if (!needs_mark(marks, sheet)) return out;
    for (const std::string& m : marks.keywords) {
        const bool forbidden = std::any_of(marks.forbidden.begin(), marks.forbidden.end(), [&](const RecordMarkForbidden& f) {
            return f.mark == m && sheet_matches(f.units, sheet);
        });
        if (!forbidden) out.push_back(m);
    }
    return out;
}

Datasheet marked_sheet(const Datasheet& sheet, const ArmyUnit& unit) {
    Datasheet out = sheet;
    if (unit.mark && !sheet_has_keyword(sheet, *unit.mark)) out.keywords.push_back(*unit.mark);
    return out;
}

std::vector<std::string> unit_marks(const RecordMarks& marks, const Datasheet& sheet, const ArmyUnit& unit) {
    std::vector<std::string> out;
    for (const std::string& m : marks.keywords) {
        if (sheet_has_keyword(sheet, m) || (unit.mark && same_keyword(*unit.mark, m))) out.push_back(m);
    }
    return out;
}

std::vector<MusterPart> roster_muster_parts(const Catalogue& c, const RuleRecords* records, const ArmyList& list) {
    std::vector<MusterPart> out;
    if (records == nullptr || !list.roster) return out;
    for (const std::string& name : list.roster->detachments) {
        const Detachment* d = find_detachment(c, name);
        if (d == nullptr) continue;
        for (const NamedText& rule : d->rules) {
            RuleKey key;
            key.kind = RuleKind::DetachmentRule;
            key.id = rule.id;
            const RuleRecord* r = records->find(key);
            if (r != nullptr && r->muster) out.push_back(MusterPart{&*r->muster, d->name});
        }
    }
    return out;
}

std::vector<MusterPart> roster_muster_parts(const Faction& faction, const ArmyList& list) {
    if (faction.loaded.data == nullptr) return {};
    return roster_muster_parts(*faction.loaded.data, faction.loaded.records.get(), list);
}

std::vector<const RecordMuster*> roster_muster(const Catalogue& c, const RuleRecords* records, const ArmyList& list) {
    std::vector<const RecordMuster*> out;
    for (const MusterPart& p : roster_muster_parts(c, records, list)) out.push_back(p.muster);
    if (records == nullptr || !list.roster) return out;
    // M173 (D-180, AS4): the datasheet abilities' selections of the list's units.
    std::vector<std::string> ids;
    for (const ArmyUnit& u : list.units) {
        const CatalogueDatasheet* d = offered_by_path(c, u.unit_file);  // D-145: a frozen copy too
        if (d != nullptr && std::find(ids.begin(), ids.end(), d->id) == ids.end()) ids.push_back(d->id);
    }
    for (const RuleRecord& r : records->records) {
        if (r.key.kind != RuleKind::DatasheetAbility || !r.muster) continue;
        const bool listed = std::any_of(ids.begin(), ids.end(), [&r](const std::string& id) {
            return record_is_for(r, RuleKey{RuleKind::DatasheetAbility, id, r.key.name, {}});
        });
        if (listed) out.push_back(&*r.muster);
    }
    return out;
}

std::vector<const RecordMuster*> roster_muster(const Faction& faction, const ArmyList& list) {
    if (faction.loaded.data == nullptr) return {};
    return roster_muster(*faction.loaded.data, faction.loaded.records.get(), list);
}

MusterGains muster_gains(std::span<const RecordMuster* const> muster, const ArmyList& list, std::size_t i,
                         std::span<const Datasheet* const> sheets) {
    MusterGains out;
    const Datasheet* sheet = i < sheets.size() ? sheets[i] : nullptr;
    if (sheet == nullptr || i >= list.units.size()) return out;
    const auto add = [](std::vector<std::string>& to, const std::string& k) {
        if (std::none_of(to.begin(), to.end(), [&k](const std::string& x) { return same_keyword(x, k); })) to.push_back(k);
    };
    const auto from = [&](const std::string& rule) {
        if (!rule.empty()) add(out.rules, rule);
    };
    const auto selected_by = [&list](std::size_t u, const std::string& rule) {
        const std::vector<std::string>& sel = list.units[u].selected;
        return std::find(sel.begin(), sel.end(), rule) != sel.end();
    };
    for (const RecordMuster* m : muster) {
        for (const RecordMusterKeywords& k : m->keywords) {
            if (!sheet_matches(k.units, *sheet)) continue;
            if (k.if_warlord) {  // M208 (D-238): only while the WARLORD's datasheet is of the filter
                const std::size_t w = list.roster && list.roster->warlord ? list.roster->warlord->unit : sheets.size();
                if (w >= sheets.size() || sheets[w] == nullptr || !sheet_matches(*k.if_warlord, *sheets[w])) continue;
            }
            for (const std::string& kw : k.keywords) {
                if (!sheet_has_keyword(*sheet, kw)) add(out.keywords, kw);
            }
            from(m->rule);
        }
        for (const RecordMusterSelect& s : m->select) {
            if (s.leads) {
                // M173 (D-180, AS4): the selected unit while it leads a unit (attached to it), and that unit, every
                // part of it (19.01: a bodyguard with a leader and a support unit is one unit, so the other attached
                // part too).
                const std::optional<std::size_t> b = list.units[i].attached_to;
                const bool leading = selected_by(i, m->rule) && sheet_matches(s.units, *sheet) && b && *b < list.units.size();
                // the bodyguard unit whose parts gain it: i's own bodyguard, or i itself (M210, D-240: a joined unit's
                // is the one it is part of)
                const std::size_t body = attached_root(list, i);
                bool led = false;
                for (std::size_t j = 0; j < list.units.size() && j < sheets.size(); ++j) {
                    led = led || (j != i && list.units[j].attached_to == std::optional<std::size_t>(body) &&
                                  sheets[j] != nullptr && selected_by(j, m->rule) &&
                                  sheet_matches(s.units, *sheets[j]));
                }
                if (leading || led) {
                    for (const std::string& a : s.abilities) add(out.abilities, a);
                    from(m->rule);
                }
                continue;
            }
            if (selected_by(i, m->rule) && sheet_matches(s.units, *sheet)) {
                for (const std::string& kw : s.keywords) {
                    if (!sheet_has_keyword(*sheet, kw)) add(out.keywords, kw);
                }
                for (const std::string& a : s.abilities) add(out.abilities, a);
                from(m->rule);
            }
            // "and any CHARACTER units attached to them (excluding EPIC HEROES)"
            const std::size_t b = attached_root(list, i);
            if (s.attached && b != i && b < sheets.size() && sheets[b] != nullptr && selected_by(b, m->rule) &&
                sheet_matches(s.units, *sheets[b]) && sheet_has_keyword(*sheet, "Character") &&
                !sheet_has_keyword(*sheet, "Epic Hero")) {
                for (const std::string& a : s.abilities) add(out.abilities, a);
                from(m->rule);
            }
        }
    }
    return out;
}

Datasheet muster_sheet(const Datasheet& sheet, const ArmyUnit& unit, const MusterGains& gains) {
    Datasheet out = marked_sheet(sheet, unit);
    for (const std::string& k : gains.keywords) {
        if (sheet_has_keyword(out, k)) continue;
        out.keywords.push_back(k);
        // 25.03: "The unit limit for BATTLELINE ... units is double the relevant amount". Own decision (D-174): BSData's
        // force limit of a unit that gains BATTLELINE is doubled too (the Tyranid Warriors' 3 and 2 are 6 and 4 in
        // Warrior Bioform Onslaught, BSData's own values with that detachment, which the fetch tool leaves to this rule).
        if (same_keyword(k, "Battleline") && out.list_building) {
            out.list_building->max_copies_default *= 2;
            out.list_building->max_copies_incursion *= 2;
        }
    }
    return out;
}

bool muster_warlord_allowed(std::span<const RecordMuster* const> muster, const Datasheet& sheet) {
    return std::any_of(muster.begin(), muster.end(),
                       [&sheet](const RecordMuster* m) { return m->warlord && sheet_matches(*m->warlord, sheet); });
}

std::vector<std::string> selection_options(std::span<const RecordMuster* const> muster, const Datasheet& sheet) {
    std::vector<std::string> out;
    for (const RecordMuster* m : muster) {
        if (std::any_of(m->select.begin(), m->select.end(),
                        [&sheet](const RecordMusterSelect& s) { return sheet_matches(s.units, sheet); })) {
            out.push_back(m->rule);
        }
    }
    return out;
}

std::vector<ArmyProblem> selection_problems(const ArmyList& list, std::span<const RecordMuster* const> muster,
                                            std::span<const Datasheet* const> sheets) {
    std::vector<ArmyProblem> out;
    if (!list.roster) return out;
    for (std::size_t i = 0; i < list.units.size(); ++i) {
        const Datasheet* sheet = i < sheets.size() ? sheets[i] : nullptr;
        if (sheet == nullptr) continue;
        for (const std::string& rule : list.units[i].selected) {
            const auto it = std::find_if(muster.begin(), muster.end(),
                                         [&rule](const RecordMuster* m) { return m->rule == rule; });
            if (it == muster.end()) {
                out.push_back({i, "25.04 (D-174): " + mark_label(list, i, sheet) + " is selected by '" + rule +
                                      "', which no detachment of the roster has"});
            } else if (std::none_of((*it)->select.begin(), (*it)->select.end(),
                                    [sheet](const RecordMusterSelect& s) { return sheet_matches(s.units, *sheet); })) {
                out.push_back({i, "25.04 (D-174): " + mark_label(list, i, sheet) + " is not a unit '" + rule +
                                      "' can select"});
            }
        }
    }
    for (const RecordMuster* m : muster) {
        for (const RecordMusterSelect& s : m->select) {
            int taken = 0;
            for (std::size_t i = 0; i < list.units.size(); ++i) {
                const Datasheet* sheet = i < sheets.size() ? sheets[i] : nullptr;
                const std::vector<std::string>& sel = list.units[i].selected;
                if (sheet == nullptr || std::find(sel.begin(), sel.end(), m->rule) == sel.end() ||
                    !sheet_matches(s.units, *sheet)) {
                    continue;
                }
                if (!s.models) {
                    ++taken;
                    continue;
                }
                for (const ArmyModelGroup& g : list.units[i].models) taken += g.count;
            }
            // M203 (D-233, MU1): "any": no cap; "exactly": N units, neither fewer nor more.
            if (s.exactly > 0 && taken != s.exactly) {
                out.push_back({std::nullopt, "25.04 (D-233): " + m->rule + " selects exactly " + std::to_string(s.exactly) +
                                                 (s.models ? " models" : " units") + " of its kind, not " +
                                                 std::to_string(taken)});
                continue;
            }
            if (s.any) continue;
            const int cap = list.battle_size == BattleSize::StrikeForce ? s.up_to_strike_force : s.up_to_incursion;
            if (taken > cap) {
                out.push_back({std::nullopt, "25.04 (D-174): " + m->rule + " selects up to " + std::to_string(cap) +
                                                 (s.models ? " models" : " units") + " of its kind at this battle size, not " +
                                                 std::to_string(taken)});
            }
        }
        // M179 (D-196, F6): "You cannot include more than one EMPEROR'S CHAMPION unit in your army".
        for (const RecordMusterAtMost& a : m->at_most) {
            int count = 0;
            for (std::size_t i = 0; i < list.units.size(); ++i) {
                const Datasheet* sheet = i < sheets.size() ? sheets[i] : nullptr;
                if (sheet != nullptr && sheet_matches(a.units, *sheet)) ++count;
            }
            if (count > a.count) {
                out.push_back({std::nullopt, "25.04 (D-196): " + m->rule + ": the army can include at most " +
                                                 std::to_string(a.count) + " of these units, not " + std::to_string(count)});
            }
        }
    }
    return out;
}

bool muster_filter_matches(const RecordUnitFilter& filter, const Datasheet& sheet) { return sheet_matches(filter, sheet); }

std::optional<int> roster_transport_spaces(const Catalogue& c, const RuleRecords* records, const ArmyUnit& unit,
                                           const Datasheet& sheet, const std::string& model_type) {
    std::optional<int> out;
    if (records == nullptr) return out;
    const CatalogueDatasheet* d = offered_by_path(c, unit.unit_file);  // D-145: a frozen copy too
    for (const RuleRecord& r : records->records) {
        const bool own = d != nullptr && r.key.kind == RuleKind::DatasheetAbility &&
                         record_is_for(r, RuleKey{RuleKind::DatasheetAbility, d->id, r.key.name, {}});
        // An army rule its datasheet lists (22.02: the faction's units, Curse of the Wulfen).
        const bool army = r.key.kind == RuleKind::ArmyRule &&
                          std::any_of(sheet.abilities.begin(), sheet.abilities.end(),
                                      [&r](const AbilityText& a) { return a.name == r.key.name; });
        if (!own && !army) continue;
        for (const RecordEffect& e : r.effects) {
            if (e.trigger || e.when != RecordWhen::Always) continue;
            for (const RecordBlock& b : e.blocks) {
                const auto* x = std::get_if<RecordTransportSpaces>(&b);
                if (x == nullptr || !sheet_matches(x->models, sheet)) continue;
                if (!x->models.types.empty() &&
                    std::none_of(x->models.types.begin(), x->models.types.end(),
                                 [&model_type](const std::string& t) { return same_keyword(t, model_type); })) {
                    continue;
                }
                out = std::max(out.value_or(x->spaces), x->spaces);
            }
        }
    }
    return out;
}

bool roster_embarks_as_bodyguard(const Catalogue& c, const RuleRecords* records, const ArmyUnit& unit,
                                 const Datasheet& sheet) {
    if (records == nullptr) return false;
    const CatalogueDatasheet* d = offered_by_path(c, unit.unit_file);  // D-145: a frozen copy too
    for (const RuleRecord& r : records->records) {
        const bool own = d != nullptr && r.key.kind == RuleKind::DatasheetAbility &&
                         record_is_for(r, RuleKey{RuleKind::DatasheetAbility, d->id, r.key.name, {}});
        const bool army = r.key.kind == RuleKind::ArmyRule &&
                          std::any_of(sheet.abilities.begin(), sheet.abilities.end(),
                                      [&r](const AbilityText& a) { return a.name == r.key.name; });
        if (!own && !army) continue;
        for (const RecordEffect& e : r.effects) {
            if (e.trigger || e.when != RecordWhen::Always) continue;
            for (const RecordBlock& b : e.blocks) {
                if (std::holds_alternative<RecordEmbarkAsBodyguard>(b)) return true;
            }
        }
    }
    return false;
}

namespace {

// M181b (D-199): the records whose muster part is for a unit of datasheet `sheet` at `unit_file`: its own datasheet
// abilities' and the army rules its datasheet lists (as roster_transport_spaces reads them).
template <typename F>
void for_unit_muster(const Catalogue& c, const RuleRecords* records, const std::string& unit_file, const Datasheet& sheet,
                     F&& f) {
    if (records == nullptr) return;
    const CatalogueDatasheet* d = offered_by_path(c, unit_file);  // D-145: a frozen copy too
    for (const RuleRecord& r : records->records) {
        if (!r.muster) continue;
        const bool own = d != nullptr && r.key.kind == RuleKind::DatasheetAbility &&
                         record_is_for(r, RuleKey{RuleKind::DatasheetAbility, d->id, r.key.name, {}});
        const bool army = r.key.kind == RuleKind::ArmyRule &&
                          std::any_of(sheet.abilities.begin(), sheet.abilities.end(),
                                      [&r](const AbilityText& a) { return a.name == r.key.name; });
        if (own || army) f(*r.muster);
    }
}

}  // namespace

const RecordMusterSplit* unit_split_rule(const Catalogue& c, const RuleRecords* records, const std::string& unit_file,
                                         const Datasheet& sheet) {
    const RecordMusterSplit* out = nullptr;
    for_unit_muster(c, records, unit_file, sheet, [&out](const RecordMuster& m) {
        if (m.split && out == nullptr) out = &*m.split;
    });
    return out;
}

std::vector<ArmyProblem> split_problems(const ArmyList& list, const Catalogue& c, const RuleRecords* records,
                                        std::span<const Datasheet* const> sheets) {
    std::vector<ArmyProblem> out;
    if (!list.roster) return out;
    for (std::size_t i = 0; i < list.units.size() && i < sheets.size(); ++i) {
        const ArmyUnit& u = list.units[i];
        if (!u.split || sheets[i] == nullptr) continue;
        const RecordMusterSplit* split = unit_split_rule(c, records, u.unit_file, *sheets[i]);
        if (split == nullptr) {
            out.push_back({i, "25.04 (D-199): " + sheets[i]->name + " has no rule that splits it into two units"});
            continue;
        }
        if (u.attached_to) {
            out.push_back({i, "25.04 (D-199): " + sheets[i]->name + " is split, so it is no leader or support unit"});
            continue;
        }
        int all = 0;
        int second = 0;
        for (const ArmyModelGroup& g : u.models) {
            all += g.count;
            if (std::any_of(split->types.begin(), split->types.end(),
                            [&g](const std::string& t) { return same_keyword(t, g.type); })) {
                second += g.count;
            }
        }
        if (split->equal) second = all / 2;
        if (second < 1 || second >= all) {
            out.push_back({i, "25.04 (D-199): " + sheets[i]->name + " can't be split into two units of one or more "
                              "models each"});
        }
    }
    return out;
}

bool unit_no_enhancements(const Catalogue& c, const RuleRecords* records, const std::string& unit_file,
                          const Datasheet& sheet) {
    bool out = false;
    for_unit_muster(c, records, unit_file, sheet, [&out](const RecordMuster& m) { out = out || m.no_enhancements; });
    return out;
}

std::vector<ArmyProblem> no_enhancement_problems(const ArmyList& list, const Catalogue& c, const RuleRecords* records,
                                                 std::span<const Datasheet* const> sheets) {
    std::vector<ArmyProblem> out;
    for (std::size_t i = 0; i < list.units.size() && i < sheets.size(); ++i) {
        if (!list.units[i].enhancement || sheets[i] == nullptr) continue;
        if (unit_no_enhancements(c, records, list.units[i].unit_file, *sheets[i])) {
            out.push_back({i, "25.04 (D-211): " + sheets[i]->name + " cannot be given Enhancements (its datasheet)"});
        }
    }
    return out;
}

bool roster_support(const Catalogue& c, const RuleRecords* records, const ArmyList& list, std::size_t i,
                    const Datasheet& sheet, std::span<const Datasheet* const> sheets) {
    if (!list.roster || i >= list.units.size() || leader_role(sheet) != AttachedRole::Leader) return false;
    bool out = false;
    for_unit_muster(c, records, list.units[i].unit_file, sheet, [&](const RecordMuster& m) {
        if (!m.support_with || out) return;
        out = std::any_of(sheets.begin(), sheets.end(), [&m](const Datasheet* s) {
            return s != nullptr && sheet_matches(*m.support_with, *s);
        });
    });
    return out;
}

void set_unit_rules(const Catalogue& c, const RuleRecords* records, const std::string& unit_file, Datasheet& sheet) {
    for_unit_muster(c, records, unit_file, sheet, [&sheet](const RecordMuster& m) {
        if (m.join) sheet.joins = m.join;
        if (m.leaders) sheet.leaders = m.leaders;
    });
}

std::vector<Datasheet> roster_role_sheets(const Catalogue& c, const RuleRecords* records, const ArmyList& list,
                                          std::span<const Datasheet* const> sheets) {
    std::vector<Datasheet> out;
    for (std::size_t i = 0; i < sheets.size(); ++i) {
        if (sheets[i] == nullptr) {
            out.emplace_back();
        } else {
            out.push_back(roster_support(c, records, list, i, *sheets[i], sheets) ? as_support(*sheets[i]) : *sheets[i]);
            if (list.roster && i < list.units.size()) set_unit_rules(c, records, list.units[i].unit_file, out.back());
        }
    }
    return out;
}

std::optional<std::string> inclusion_problem(std::span<const MusterPart> parts, const Datasheet& sheet) {
    for (const MusterPart& p : parts) {
        for (const RecordUnitFilter& f : p.muster->cannot_include) {
            if (!sheet_matches(f, sheet)) continue;
            const bool allowed = std::any_of(parts.begin(), parts.end(), [&](const MusterPart& q) {
                return q.muster != p.muster && q.muster->allies && sheet_matches(q.muster->allies->units, sheet);
            });
            if (!allowed) {
                return "25.04 (D-180): the army cannot include " + sheet.name + " (" + p.muster->rule + ", " + p.detachment +
                       ")";
            }
        }
    }
    return std::nullopt;
}

std::vector<ArmyProblem> inclusion_problems(const ArmyList& list, const Catalogue& c, std::span<const MusterPart> parts,
                                            std::span<const Datasheet* const> sheets, std::span<const int> points) {
    std::vector<ArmyProblem> out;
    if (!list.roster) return out;
    for (std::size_t i = 0; i < list.units.size(); ++i) {
        const Datasheet* sheet = i < sheets.size() ? sheets[i] : nullptr;
        if (sheet == nullptr) continue;
        if (std::optional<std::string> why = inclusion_problem(parts, *sheet)) {
            out.push_back({i, *why + ": " + mark_label(list, i, sheet)});
        }
    }
    for (const MusterPart& p : parts) {
        if (!p.muster->allies) continue;
        const RecordMusterAllies& a = *p.muster->allies;
        int total = 0;
        for (std::size_t i = 0; i < list.units.size(); ++i) {
            const Datasheet* sheet = i < sheets.size() ? sheets[i] : nullptr;
            if (sheet == nullptr || !sheet_matches(a.units, *sheet)) continue;
            total += i < points.size() ? points[i] : 0;
            if (a.not_warlord && list.roster->warlord && list.roster->warlord->unit == i) {
                out.push_back({i, "25.04 (D-180): " + mark_label(list, i, sheet) + " can't be the Warlord's unit (" +
                                      p.muster->rule + ", " + p.detachment + ")"});
            }
            const ArmyUnit& u = list.units[i];
            if (a.enhancement_units && u.enhancement && sheet_matches(*a.enhancement_units, *sheet)) {
                const Enhancement* e = roster_enhancement(c, list, i);
                const bool own = e != nullptr ? std::find(e->detachments.begin(), e->detachments.end(), p.detachment) !=
                                                    e->detachments.end() &&
                                                    (!u.enhancement->detachment || *u.enhancement->detachment == p.detachment)
                                              : u.enhancement->detachment == std::optional<std::string>(p.detachment);
                if (!own) {
                    out.push_back({i, "25.04 (D-180): " + mark_label(list, i, sheet) + " can only be given enhancements "
                                          "of " + p.detachment + " (" + p.muster->rule + ")"});
                }
            }
        }
        if (a.points > 0 && total > a.points) {
            out.push_back({std::nullopt, "25.04 (D-180): " + p.muster->rule + "'s units cost " + std::to_string(total) +
                                             " points together, over its " + std::to_string(a.points)});
        }
    }
    return out;
}

std::vector<ArmyProblem> mark_problems(const ArmyList& list, const RecordMarks* marks,
                                       std::span<const Datasheet* const> sheets) {
    std::vector<ArmyProblem> out;
    if (!list.roster) return out;
    for (std::size_t i = 0; i < list.units.size(); ++i) {
        const ArmyUnit& u = list.units[i];
        const Datasheet* sheet = i < sheets.size() ? sheets[i] : nullptr;
        if (marks == nullptr) {
            if (u.mark) {
                out.push_back({i, "25.04 (D-168): " + mark_label(list, i, sheet) + " gains no mark ('" + *u.mark +
                                      "'): no detachment of the roster has a rule that gives one"});
            }
            continue;
        }
        if (sheet == nullptr) continue;
        const std::vector<std::string> options = mark_options(*marks, *sheet);
        if (!needs_mark(*marks, *sheet)) {
            if (u.mark) {
                out.push_back({i, "25.04 (D-168): " + mark_label(list, i, sheet) + " gains no mark ('" + *u.mark +
                                      "'): it is not a unit that must select one, or it already has one"});
            }
        } else if (!u.mark) {
            out.push_back({i, "25.04 (D-168): " + mark_label(list, i, sheet) + " must gain one of the marks"});
        } else if (std::none_of(options.begin(), options.end(), [&u](const std::string& m) { return m == *u.mark; })) {
            out.push_back({i, "25.04 (D-168): " + mark_label(list, i, sheet) + " cannot gain '" + *u.mark +
                                  "' (the marks it can gain are the rule's, less its restrictions)"});
        }
    }
    if (marks == nullptr) return out;
    const auto share = [&](std::size_t a, std::size_t b) {
        const Datasheet* sa = a < sheets.size() ? sheets[a] : nullptr;
        const Datasheet* sb = b < sheets.size() ? sheets[b] : nullptr;
        if (sa == nullptr || sb == nullptr) return true;  // army_problems reports a datasheet it can't resolve
        const std::vector<std::string> ma = unit_marks(*marks, *sa, list.units[a]);
        const std::vector<std::string> mb = unit_marks(*marks, *sb, list.units[b]);
        return std::any_of(ma.begin(), ma.end(),
                           [&mb](const std::string& m) { return std::find(mb.begin(), mb.end(), m) != mb.end(); });
    };
    for (std::size_t i = 0; i < list.units.size(); ++i) {
        const ArmyUnit& u = list.units[i];
        const Datasheet* sheet = i < sheets.size() ? sheets[i] : nullptr;
        if (marks->same_attached && u.attached_to && *u.attached_to < list.units.size() && sheet != nullptr &&
            (sheet_has_keyword(*sheet, "Character") || sheet_has_keyword(*sheet, "Epic Hero")) &&
            !share(i, *u.attached_to)) {
            out.push_back({i, "25.04 (D-168): " + mark_label(list, i, sheet) + " can only be attached to a unit that "
                                  "shares its mark (19.01)"});
        }
        if (marks->same_embarked && u.embarked_in && *u.embarked_in < list.units.size() && !share(i, *u.embarked_in)) {
            out.push_back({i, "25.04 (D-168): " + mark_label(list, i, sheet) + " can only start the battle embarked "
                                  "within a TRANSPORT that shares its mark (18.01)"});
        }
    }
    return out;
}

bool ally_unit(const Catalogue& c, const MusterRule& rule, std::string_view army_faction, std::string_view unit_file,
               const Datasheet& sheet) {
    if (!rule.allies || iequals(rule.allies->faction, army_faction)) return false;
    const std::vector<std::string> factions = offered_faction_keywords(c, unit_file, sheet);
    return std::any_of(factions.begin(), factions.end(),
                       [&](const std::string& f) { return iequals(f, rule.allies->faction); });
}

std::vector<std::size_t> ally_units(const ArmyList& list, const Catalogue& c, std::span<const Datasheet* const> sheets,
                                    const MusterRule& rule) {
    std::vector<std::size_t> out;
    if (!list.roster) return out;
    for (std::size_t i = 0; i < list.units.size() && i < sheets.size(); ++i) {
        if (sheets[i] != nullptr && ally_unit(c, rule, list.roster->army_faction, list.units[i].unit_file, *sheets[i])) {
            out.push_back(i);
        }
    }
    return out;
}

std::vector<ArmyProblem> ally_problems(const ArmyList& list, const Catalogue& c, std::span<const Datasheet* const> sheets) {
    std::vector<ArmyProblem> out;
    if (list.roster) ally_checks(list, c, sheets, out);
    return out;
}

std::vector<ArmyProblem> unverified_limits(const ArmyList& list, const Catalogue& c,
                                          std::span<const Datasheet* const> sheets) {
    std::vector<ArmyProblem> out;
    if (!list.roster) return out;
    for (const CategoryLimit& limit : c.category_limits) {
        if (!limit.unknown) continue;
        int count = 0;
        std::optional<std::size_t> first;
        for (std::size_t i = 0; i < list.units.size() && i < sheets.size(); ++i) {
            if (sheets[i] == nullptr ||
                std::find(limit.datasheets.begin(), limit.datasheets.end(), sheets[i]->name) == limit.datasheets.end()) {
                continue;
            }
            ++count;
            if (!first) first = i;
        }
        if (count == 0) continue;
        out.push_back({first, "25.04 (D-146): legality unverified: BSData's '" + limit.category +
                                  "' limit depends on the army's other units (D-139); its " + std::to_string(count) +
                                  (count == 1 ? " unit here isn't checked" : " units here aren't checked")});
    }
    return out;
}

std::vector<ArmyProblem> unverified_limits(const ArmyList& list, const Faction& faction,
                                          const DatasheetResolver& resolve) {
    if (!list.roster || faction.loaded.data == nullptr) return {};
    std::vector<Datasheet> sheets(list.units.size());
    std::vector<const Datasheet*> ptrs(list.units.size(), nullptr);
    for (std::size_t i = 0; i < list.units.size(); ++i) {
        try {
            sheets[i] = resolve(list.units[i].unit_file);
            ptrs[i] = &sheets[i];
        } catch (const DataError&) {
        }
    }
    return unverified_limits(list, *faction.loaded.data, ptrs);
}

std::vector<ArmyProblem> muster_problems(const ArmyList& list, const Catalogue& c, std::span<const Datasheet* const> sheets,
                                         std::span<const RecordMuster* const> muster) {
    std::vector<ArmyProblem> out;
    if (!list.roster) return out;
    roster_records(list, c, out);  // 25.01, 25.02
    detachment_checks(list, c, out);  // 25.03, 25.04
    std::vector<int> points(list.units.size(), 0);  // each unit's, its enhancement's included (D-076)
    {
        CopyCounter copies;  // M181d (D-203)
        for (std::size_t i = 0; i < list.units.size(); ++i) {
            const int earlier = copies.earlier(sheets[i], list.units[i].unit_file);
            copies.add(sheets[i], list.units[i].unit_file);
            if (sheets[i] == nullptr || !sheets[i]->list_building) continue;
            points[i] = unit_points(*sheets[i], list.units[i], earlier, c.name);  // M181c (D-200)
            if (const Enhancement* e = roster_enhancement(c, list, i)) points[i] += e->points;
        }
    }
    unit_checks(list, c, sheets, points, out);  // 25.03, 25.04
    ally_checks(list, c, sheets, out);          // 25.04 (M152, D-154)
    detachment_errors(list, c, sheets, out);    // 25.04
    warlord_checks(list, c, sheets, muster, out);  // 25.04
    enhancement_checks(list, c, sheets, out);   // 25.03, 25.04
    // The Companion's step 1: "a player selects one Force Disposition card available to them and records that on their
    // roster".
    if (list.roster->disposition) {
        // M144 (D-146): with Towering Example, "Your army has the Take and Hold force disposition".
        const std::vector<ForceDisposition> given = roster_dispositions(
            c, list.roster->army_faction, std::span<const std::string>(list.roster->detachments));
        if (std::find(given.begin(), given.end(), *list.roster->disposition) == given.end()) {
            out.push_back({std::nullopt, disposition_not_given(muster_rule(c, list.roster->army_faction), given,
                                                               *list.roster->disposition)});
        }
    }
    return out;
}

std::string disposition_not_given(const MusterRule* rule, const std::vector<ForceDisposition>& given,
                                  ForceDisposition disposition) {
    const std::string title(force_disposition_title(disposition));
    if (rule != nullptr) {
        return "D-146: " + rule->rule + ": the army's force disposition is " +
               std::string(force_disposition_title(rule->disposition)) + ", not " + title;
    }
    if (given.empty()) return "D-141: " + title + " needs a detachment that gives it: this army has none that gives a force disposition";
    std::vector<std::string> titles;
    for (const ForceDisposition d : given) titles.emplace_back(force_disposition_title(d));
    return "D-141: " + title + " needs a different detachment: this army's force disposition can be " + joined(titles, " or ");
}

}  // namespace wh40k::core
