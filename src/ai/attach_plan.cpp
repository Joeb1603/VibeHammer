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
#include "core/model/unit_ability.hpp"

namespace wh40k::ai {

core::ArmyList attach_leaders(const core::ArmyList& list, const core::Faction& faction,
                              const core::DatasheetResolver& resolve) {
    if (!core::army_problems(list, faction, resolve).empty()) return list;  // only a legal list is changed
    std::vector<std::optional<core::Datasheet>> sheets;
    std::vector<int> points;
    std::map<std::string, int> copies;
    for (const core::ArmyUnit& u : list.units) {
        try {
            sheets.push_back(resolve(u.unit_file));
            points.push_back(core::unit_points(*sheets.back(), u, copies[u.unit_file]++, core::army_catalogue(faction)));
        } catch (const core::DataError&) {
            return list;
        }
    }
    core::ArmyList out = list;
    for (std::size_t i = 0; i < out.units.size(); ++i) {
        if (out.units[i].attached_to || !core::leader_role(*sheets[i])) continue;
        // The bodyguards it can lead that lead no unit themselves, the most points first (ties: list order).
        std::vector<std::size_t> candidates;
        for (std::size_t b = 0; b < out.units.size(); ++b) {
            if (b == i || out.units[b].attached_to || core::cannot_lead(*sheets[i], *sheets[b])) continue;
            candidates.push_back(b);
        }
        std::stable_sort(candidates.begin(), candidates.end(),
                         [&points](std::size_t x, std::size_t y) { return points[x] > points[y]; });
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
            if (out.units[k].attached_to == i && !deep[k]) all = false;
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
