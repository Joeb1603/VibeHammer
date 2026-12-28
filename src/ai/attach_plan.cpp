#include "attach_plan.hpp"

#include <algorithm>
#include <cctype>
#include <string>
#include <map>
#include <optional>
#include <variant>
#include <vector>

#include "core/data/attachment.hpp"
#include "core/data/load_error.hpp"
#include "core/data/muster.hpp"
#include "core/model/unit_ability.hpp"

namespace wh40k::ai {

namespace {

// The bodyguards unit `i` can lead (19.01: its datasheet's list) that are attached to no unit themselves, the most
// points first (ties: list order). M210 (D-240): or, for a unit that joins one, the units it can join.
std::vector<std::size_t> bodyguard_candidates(const core::ArmyList& list,
                                              const std::vector<std::optional<core::Datasheet>>& sheets,
                                              const std::vector<int>& points, std::size_t i) {
    std::vector<std::size_t> out;
    std::vector<const core::Datasheet*> ptrs;
    std::vector<std::optional<std::size_t>> attached_to;
    for (std::size_t k = 0; k < list.units.size(); ++k) {
        ptrs.push_back(&*sheets[k]);
        attached_to.push_back(list.units[k].attached_to);
    }
    for (std::size_t b = 0; b < list.units.size(); ++b) {
        if (b == i || (list.units[b].attached_to && !sheets[i]->joins) || core::cannot_attach(ptrs, attached_to, i, b)) continue;
        out.push_back(b);
    }
    std::stable_sort(out.begin(), out.end(), [&points](std::size_t x, std::size_t y) { return points[x] > points[y]; });
    return out;
}

// M182b (D-202): the list's free units the army makes Support (D-199's LS2, Captain of the Honour Guard: core's
// roster_support, read from the roster's records, never a datasheet's name), and (M210, D-240) those that must join
// another (Loyal Protector); none for a format-1 list or without the faction's catalogue.
std::vector<std::size_t> free_made_support(const core::ArmyList& list, const core::Faction& faction,
                                           const std::vector<std::optional<core::Datasheet>>& sheets) {
    std::vector<std::size_t> out;
    if (!list.roster || faction.loaded.data == nullptr) return out;
    std::vector<const core::Datasheet*> ptrs;
    for (const std::optional<core::Datasheet>& s : sheets) ptrs.push_back(&*s);
    for (std::size_t i = 0; i < list.units.size(); ++i) {
        if (!list.units[i].attached_to &&
            (core::takes_no_part(*sheets[i], false) ||
             core::roster_support(*faction.loaded.data, faction.loaded.records.get(), list, i, *sheets[i], ptrs))) {
            out.push_back(i);
        }
    }
    return out;
}

// M182b (D-202): 25.04 "Each support unit in your roster must be attached to a bodyguard unit": each of `pending` (from
// `k` on) attached to one of its bodyguard candidates, in candidate order (last, to none: D-240), the first whole whose
// list is legal (core's army_problems, and no more transport problems than `transport`, as attach_leaders' own trials);
// nullopt when none is within `trials` (a bound on the search: the rule's units are few, Cato Sicarius an EPIC HERO).
std::optional<core::ArmyList> attach_pending(const core::ArmyList& list, const std::vector<std::size_t>& pending,
                                             std::size_t k, const core::Faction& faction,
                                             const core::DatasheetResolver& resolve,
                                             const std::vector<std::optional<core::Datasheet>>& sheets,
                                             const std::vector<int>& points, std::size_t transport, int& trials) {
    if (k == pending.size()) {
        if (--trials < 0) return std::nullopt;
        const bool ok = core::army_problems(list, faction, resolve).empty() &&
                        core::transport_problems(list, resolve).size() <= transport;
        return ok ? std::optional<core::ArmyList>(list) : std::nullopt;
    }
    for (const std::size_t b : bodyguard_candidates(list, sheets, points, pending[k])) {
        if (trials < 0) break;
        core::ArmyList trial = list;
        trial.units[pending[k]].attached_to = b;
        if (std::optional<core::ArmyList> out =
                attach_pending(trial, pending, k + 1, faction, resolve, sheets, points, transport, trials)) {
            return out;
        }
    }
    // M210 (D-240): or left free, where that is legal: a Loyal Protector with no COMMAND SQUAD left to join takes no part
    // in the battle (army_problems refuses a free support unit, or one that could still join).
    if (trials < 0) return std::nullopt;
    return attach_pending(list, pending, k + 1, faction, resolve, sheets, points, transport, trials);
}

constexpr int kMaxPendingTrials = 64;

}  // namespace

core::ArmyList attach_leaders(const core::ArmyList& list, const core::Faction& faction,
                              const core::DatasheetResolver& resolve) {
    // Only a legal list is changed, but for M182b (D-202) below: one illegal only for its free units the army makes
    // Support.
    const bool legal = core::army_problems(list, faction, resolve).empty();
    std::vector<std::optional<core::Datasheet>> sheets;
    std::vector<int> points;
    core::CopyCounter copies;  // M181d (D-203)
    for (const core::ArmyUnit& u : list.units) {
        try {
            sheets.push_back(resolve(u.unit_file));
            points.push_back(core::unit_points(*sheets.back(), u, copies.earlier(&*sheets.back(), u.unit_file),
                                               core::army_catalogue(faction)));
            copies.add(&*sheets.back(), u.unit_file);
            if (list.roster && faction.loaded.data != nullptr) {  // M210 (D-240): joins and two leaders
                core::set_unit_rules(*faction.loaded.data, faction.loaded.records.get(), u.unit_file, *sheets.back());
            }
        } catch (const core::DataError&) {
            return list;
        }
    }
    core::ArmyList out = list;
    if (!legal) {
        // M182b (D-202): a Leader the army makes Support (D-199's LS2: Cato Sicarius while the army includes Marneus
        // Calgar) left free makes the list illegal (25.04: a support unit is attached), and the plan attaches it
        // first, as Support (the role is the army's, read by army_problems), to the bodyguard with the most points it
        // can lead, the list then legal; its other leaders follow as for a legal list. Any other illegal list is kept.
        // M210 (D-240): a unit that must join another (Loyal Protector) is joined to one the same way.
        const std::vector<std::size_t> pending = free_made_support(list, faction, sheets);
        if (pending.empty()) return list;
        int trials = kMaxPendingTrials;
        std::optional<core::ArmyList> attached = attach_pending(list, pending, 0, faction, resolve, sheets, points,
                                                                core::transport_problems(list, resolve).size(), trials);
        if (!attached) return list;
        out = std::move(*attached);
    }
    for (std::size_t i = 0; i < out.units.size(); ++i) {
        if (out.units[i].attached_to || !core::leader_role(*sheets[i])) continue;
        // The bodyguards it can lead that lead no unit themselves, the most points first (ties: list order).
        const std::vector<std::size_t> candidates = bodyguard_candidates(out, sheets, points, i);
        // M180 (D-197, own decision): never by Authority of the Inquisition alone (a leader embarked where only its
        // bodyguard is eligible): the datasheets' transport check too, so the list loads with army rules off. Counted
        // against the list as it stands, so a leader the list itself already embarks that way blocks no other.
        const std::size_t datasheet_transport = core::transport_problems(out, resolve).size();
        for (const std::size_t b : candidates) {
            core::ArmyList trial = out;
            trial.units[i].attached_to = b;
            if (core::army_problems(trial, faction, resolve).empty() &&
                core::transport_problems(trial, resolve).size() <= datasheet_transport) {
                out = std::move(trial);
                break;
            }
        }
    }
    return out;
}

namespace {

bool sheet_has_deep_strike(const core::Datasheet& sheet) {
    return std::any_of(sheet.abilities.begin(), sheet.abilities.end(), [](const core::AbilityText& a) {
        return a.ability && std::holds_alternative<core::unit_ability::DeepStrike>(*a.ability);
    });
}

}  // namespace

core::ArmyList place_reserves(const core::ArmyList& list, const core::Faction& faction,
                              const core::DatasheetResolver& resolve) {
    if (!core::army_problems(list, faction, resolve).empty()) return list;  // only a legal list is changed
    std::vector<bool> deep(list.units.size(), false);
    for (std::size_t i = 0; i < list.units.size(); ++i) {
        try {
            deep[i] = sheet_has_deep_strike(resolve(list.units[i].unit_file));
        } catch (const core::DataError&) {
            return list;
        }
    }
    core::ArmyList out = list;
    for (std::size_t i = 0; i < out.units.size(); ++i) {
        if (out.units[i].attached_to || out.units[i].reserves || !deep[i]) continue;
        // 24.09: every model, so every part attached to it too.
        bool all = true;
        for (std::size_t k = 0; k < out.units.size(); ++k) {
            if (k != i && core::attached_root(out, k) == i && !deep[k]) all = false;
        }
        if (!all) continue;
        core::ArmyList trial = out;
        trial.units[i].reserves = true;
        if (core::army_problems(trial, faction, resolve).empty()) out = std::move(trial);
    }
    return out;
}

core::ArmyList place_aircraft(const core::ArmyList& list, const core::DatasheetResolver& resolve) {
    core::ArmyList out = list;
    for (core::ArmyUnit& u : out.units) {
        if (u.attached_to || u.reserves) continue;
        try {
            const core::Datasheet sheet = resolve(u.unit_file);
            const bool aircraft = std::any_of(sheet.keywords.begin(), sheet.keywords.end(), [](const std::string& k) {
                return k.size() == 8 && std::equal(k.begin(), k.end(), "aircraft", [](char x, char y) {
                           return std::tolower(static_cast<unsigned char>(x)) == y;
                       });
            });
            if (aircraft) u.reserves = true;
        } catch (const core::DataError&) {
            return list;
        }
    }
    return out;
}

}  // namespace wh40k::ai
