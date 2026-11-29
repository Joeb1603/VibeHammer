#pragma once

// M109 (D-111): 14.03 Secured Objectives as pure queries over GameState: which rule secures which objective at the end
// of a phase. The rules are data (core/state/securing.hpp); the engine applies them in engine/objectives.cpp, just
// after the end-of-phase control check (14.02.01), and a secured objective is lost in that check (determine_control,
// core/state/objectives.hpp).

#include <cstddef>
#include <optional>
#include <string_view>
#include <vector>

#include "core/state/game_state.hpp"

namespace wh40k::core {

// Whether rule `rule` (an index into GameState::secure_rules) is one of `unit`'s rules: the rule's side (if any) is the
// unit's, and the unit has one of its keywords (app 02.05.01; any unit when it lists none). Timing aside.
[[nodiscard]] bool unit_has_secure_rule(const GameState& state, const Unit& unit, std::size_t rule);

// The rules of `unit` (indices into GameState::secure_rules, in order).
[[nodiscard]] std::vector<std::size_t> unit_secure_rules(const GameState& state, const Unit& unit);

// One objective a rule secures: "if this unit is controlling an objective, that objective is secured".
struct SecureCandidate {
    std::size_t objective = 0;  // into Mission::objectives
    UnitId unit;                // the unit controlling it (14.02) whose rule secures it
    std::size_t rule = 0;       // into GameState::secure_rules
    friend bool operator==(const SecureCandidate&, const SecureCandidate&) = default;
};

// At the end of `phase` of `side`'s turn (after that phase's control check, 14.02.01; FAQ Q19: an objective the unit
// took control of then counts): each objective that `side` controls and has not already secured, with the first of its
// controlling units (14.02, controlling_units: in unit order) that has a rule timed "at the end of your <phase> phase",
// and the first such rule of that unit. In objective order. Empty without a mission or without rules.
[[nodiscard]] std::vector<SecureCandidate> objectives_to_secure(const GameState& state, Phase phase, Side side);

// M109 (D-111): the rules' data, checked by the scenario loader and the state JSON (DataError, prefixed with `where`):
// rules only with a mission, each named, the names distinct, timed at the end of a phase (Command to Fight), no empty
// keyword.
void check_secure_rules_data(const GameState& state, std::string_view where);

}  // namespace wh40k::core
