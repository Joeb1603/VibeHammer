#include "core/rules/unit_actions.hpp"

#include <algorithm>

#include "core/data/load_error.hpp"
#include "core/model/keywords.hpp"
#include "core/state/objectives.hpp"
#include "core/state/queries.hpp"

namespace wh40k::core {

namespace {

std::string unit_label(UnitId id) { return "unit " + std::to_string(id.v); }

// 07.02: the player whose turn it is (as the engine's turn_side; rules/ doesn't include the engine).
Side turn_player(const GameState& state) {
    return state.flow.turn_in_round == 0 ? state.first_turn : opponent(state.first_turn);
}

// 16.01 "It has an OC characteristic of 0 or '-'" (own decision, D-110 part 2): no model of the unit has an OC above 0
// (a unit of mixed OC, an attached unit's included, can start one while one of its models could control an objective).
bool has_no_objective_control(const Unit& unit) {
    return std::none_of(unit.models.begin(), unit.models.end(), [](const Model& m) {
        return m.characteristics.objective_control.has_value() && *m.characteristics.objective_control > 0;
    });
}

}  // namespace

std::optional<std::string> start_action_eligibility_problem(const GameState& state, const Unit& unit) {
    const std::string who = unit_label(unit.id);
    if (is_destroyed(unit)) return "16.01: " + who + " is not on the battlefield";
    if (has_keyword(unit, "AIRCRAFT") || has_keyword(unit, "FORTIFICATION")) {
        return "16.01: " + who + " is an AIRCRAFT/FORTIFICATION unit";
    }
    if (unit.battle_shocked) return "01.07: " + who + " is battle-shocked and not eligible to start an action";
    if (has_no_objective_control(unit)) return "16.01: " + who + " has an OC characteristic of 0 or '-'";
    if (!has_keyword(unit, "TITANIC") && is_engaged(state, unit)) return "16.01: " + who + " is engaged";
    if (unit.turn_flags.advanced) {
        return "09.06: " + who + " made an advance move this turn and is not eligible to start an action";
    }
    if (unit.turn_flags.fell_back) {
        return "09.07: " + who + " made a fall-back move this turn and is not eligible to start an action";
    }
    if (unit.turn_flags.started_action) return "16.01: " + who + " started another action this turn";
    if (unit.phase_flags.cannot_start_action) {
        // 10.04-10.07 / 15.09 After Shooting: whichever shooting type it used.
        return "10.04: " + who + " has shot this phase and is not eligible to start an action until the end of the phase";
    }
    return std::nullopt;
}

std::optional<std::string> start_action_problem(const GameState& state, const Unit& unit, std::size_t action) {
    if (action >= state.actions.size()) {
        return "16.01: there is no action " + std::to_string(action) + " (the game has " +
               std::to_string(state.actions.size()) + ")";
    }
    const ActionDefinition& def = state.actions[action];
    const std::string who = unit_label(unit.id);
    const std::string what = "'" + def.name + "'";
    if (auto p = start_action_eligibility_problem(state, unit)) return p;
    // STARTS: your Shooting phase (the Shoot step: the only point of the phase with a decision, D-110 part 3).
    switch (def.starts) {
        case ActionStarts::YourShootingPhase:
            if (state.flow.stage != Stage::Shoot || turn_player(state) != unit.side) {
                return "16.01: " + what + " starts in its player's Shooting phase (the Shoot step, 10.02)";
            }
            break;
    }
    if (state.flow.battle_round < def.from_battle_round) {
        return "16.01: " + what + " starts from battle round " + std::to_string(def.from_battle_round);
    }
    // UNITS.
    if (!def.keywords.empty() && !has_any_keyword(unit, def.keywords)) {
        std::string list;
        for (const std::string& k : def.keywords) list += (list.empty() ? "" : "/") + k;
        return "16.01: " + what + " can only be performed by a " + list + " unit (" + who + " is not one)";
    }
    if (def.within_objective_range) {
        const bool in_range = state.mission && std::any_of(unit.models.begin(), unit.models.end(), [&](const Model& m) {
                                  return std::any_of(state.mission->objectives.begin(), state.mission->objectives.end(),
                                                     [&m](const ObjectiveArea& o) { return model_within_objective(m, o); });
                              });
        if (!in_range) return "16.01: " + what + " needs a unit within range of an objective (14.01); " + who + " is not";
    }
    // USE LIMIT.
    if (def.use_limit == ActionUseLimit::OncePerTurn) {
        const ActionRecord& rec = state.action_records[side_index(unit.side)];
        if (action < rec.started_this_turn.size() && rec.started_this_turn[action] > 0) {
            return "16.01: " + what + " can be started once per turn, and a friendly unit has started it this turn";
        }
    }
    return std::nullopt;
}

std::vector<std::pair<UnitId, std::size_t>> startable_actions(const GameState& state, Side side) {
    std::vector<std::pair<UnitId, std::size_t>> out;
    if (state.actions.empty()) return out;
    for (const Unit& u : state.units) {
        if (u.side != side) continue;
        for (std::size_t a = 0; a < state.actions.size(); ++a) {
            if (!start_action_problem(state, u, a)) out.emplace_back(u.id, a);
        }
    }
    return out;
}

bool move_ends_action(MoveType type) {
    return type != MoveType::RemainStationary && type != MoveType::PileIn && type != MoveType::Consolidation;
}

bool action_bars_shooting(const Unit& unit) { return unit.turn_flags.started_action && !has_keyword(unit, "TITANIC"); }

bool action_bars_charge(const Unit& unit) { return unit.turn_flags.started_action; }

void check_actions_data(const GameState& state, std::string_view where) {
    const auto fail = [where](const std::string& what) { throw DataError(std::string(where) + ": D-110: " + what); };
    for (std::size_t i = 0; i < state.actions.size(); ++i) {
        const ActionDefinition& a = state.actions[i];
        const std::string which = "action " + std::to_string(i);
        if (a.name.empty()) fail(which + " has no name");
        for (std::size_t k = 0; k < i; ++k) {
            if (state.actions[k].name == a.name) fail(which + " repeats the name '" + a.name + "'");
        }
        if (a.from_battle_round < 1 || a.from_battle_round > 99) {
            fail(which + "'s from_battle_round must be 1 to 99, not " + std::to_string(a.from_battle_round));
        }
        if (a.within_objective_range && !state.mission) fail(which + " needs an objective (14.01) and there is no mission");
        for (const std::string& k : a.keywords) {
            if (k.empty()) fail(which + " has an empty keyword");
        }
    }
    for (const Unit& u : state.units) {
        if (u.performing && u.performing->action >= state.actions.size()) {
            fail("unit " + std::to_string(u.id.v) + " performs action " + std::to_string(u.performing->action) +
                 ", which the game doesn't have");
        }
    }
    for (const ActionRecord& r : state.action_records) {
        if (r.started_this_turn.size() > state.actions.size() || r.completed.size() > state.actions.size()) {
            fail("an action record is longer than the game's " + std::to_string(state.actions.size()) + " actions");
        }
        for (const std::vector<int>* list : {&r.started_this_turn, &r.completed}) {
            for (const int n : *list) {
                if (n < 0) fail("an action record holds a count below 0");
            }
        }
    }
}

}  // namespace wh40k::core
