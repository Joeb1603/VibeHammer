#include "attach_plan.hpp"

#include <algorithm>
#include <map>
#include <optional>
#include <vector>

#include "core/data/attachment.hpp"
#include "core/data/load_error.hpp"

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
            points.push_back(core::unit_points(*sheets.back(), u, copies[u.unit_file]++));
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
        for (const std::size_t b : candidates) {
            core::ArmyList trial = out;
            trial.units[i].attached_to = b;
            if (core::army_problems(trial, faction, resolve).empty()) {
                out = std::move(trial);
                break;
            }
        }
    }
    return out;
}

}  // namespace wh40k::ai
