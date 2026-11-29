#include "core/rules/securing.hpp"

#include <string>

#include "core/data/load_error.hpp"
#include "core/model/keywords.hpp"
#include "core/state/objectives.hpp"

namespace wh40k::core {

bool unit_has_secure_rule(const GameState& state, const Unit& unit, std::size_t rule) {
    if (rule >= state.secure_rules.size()) return false;
    const SecureRule& r = state.secure_rules[rule];
    if (r.side && *r.side != unit.side) return false;
    if (r.keywords.empty()) return true;
    for (const std::string& k : r.keywords) {
        if (has_keyword(unit, k)) return true;  // app 02.05.01 (D-109: an attached unit through its models)
    }
    return false;
}

std::vector<std::size_t> unit_secure_rules(const GameState& state, const Unit& unit) {
    std::vector<std::size_t> out;
    for (std::size_t r = 0; r < state.secure_rules.size(); ++r) {
        if (unit_has_secure_rule(state, unit, r)) out.push_back(r);
    }
    return out;
}

std::vector<SecureCandidate> objectives_to_secure(const GameState& state, Phase phase, Side side) {
    std::vector<SecureCandidate> out;
    if (!state.mission || state.secure_rules.empty()) return out;
    for (std::size_t i = 0; i < state.mission->objectives.size(); ++i) {
        const ObjectiveArea& area = state.mission->objectives[i];
        if (area.controller != side || area.secured_by == side) continue;
        // 14.02: "that unit is said to be controlling that objective" (within range, a model with OC 1 or more, its
        // player controlling the objective). A battle-shocked unit's OC is '-' (01.07), so it controls none.
        bool found = false;
        for (const UnitId id : controlling_units(state, i)) {
            const Unit* u = state.find_unit(id);
            if (u == nullptr) continue;
            for (std::size_t r = 0; r < state.secure_rules.size(); ++r) {
                if (state.secure_rules[r].at_end_of != phase || !unit_has_secure_rule(state, *u, r)) continue;
                out.push_back(SecureCandidate{i, id, r});
                found = true;
                break;
            }
            if (found) break;
        }
    }
    return out;
}

void check_secure_rules_data(const GameState& state, std::string_view where) {
    const auto fail = [where](const std::string& what) { throw DataError(std::string(where) + ": D-111: " + what); };
    if (!state.secure_rules.empty() && !state.mission) {
        fail("a rule that secures objectives (14.03) needs a mission's objectives, and there is no mission");
    }
    for (std::size_t i = 0; i < state.secure_rules.size(); ++i) {
        const SecureRule& r = state.secure_rules[i];
        const std::string which = "secure rule " + std::to_string(i);
        if (r.name.empty()) fail(which + " has no name");
        for (std::size_t k = 0; k < i; ++k) {
            if (state.secure_rules[k].name == r.name) fail(which + " repeats the name '" + r.name + "'");
        }
        if (r.at_end_of == Phase::None) fail(which + " ('" + r.name + "') is not timed at the end of a phase");
        for (const std::string& k : r.keywords) {
            if (k.empty()) fail(which + " ('" + r.name + "') has an empty keyword");
        }
    }
}

}  // namespace wh40k::core
