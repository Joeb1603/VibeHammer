#include "core/rules/unit_actions.hpp"

#include <algorithm>

#include "core/data/load_error.hpp"
#include "core/geometry/units.hpp"
#include "core/model/keywords.hpp"
#include "core/rules/record_effects.hpp"
#include "core/rules/secondaries.hpp"
#include "core/rules/shooting.hpp"
#include "core/state/battlefield_roles.hpp"
#include "core/state/mission_queries.hpp"
#include "core/state/objectives.hpp"
#include "core/state/queries.hpp"
#include "core/state/transports.hpp"
#include "core/rules/characteristics.hpp"

namespace wh40k::core {

namespace {

std::string unit_label(UnitId id) { return "unit " + std::to_string(id.v); }

// 07.02: the player whose turn it is (as the engine's turn_side; rules/ doesn't include the engine).
Side turn_player(const GameState& state) {
    return state.flow.turn_in_round == 0 ? state.first_turn : opponent(state.first_turn);
}

// 16.01 "It has an OC characteristic of 0 or '-'" (own decision, D-110 part 2): no model of the unit has an OC above 0
// (a unit of mixed OC, an attached unit's included, can start one while one of its models could control an objective).
bool has_no_objective_control(const GameState& state, const Unit& unit) {
    return std::none_of(unit.models.begin(), unit.models.end(), [&state, &unit](const Model& m) {
        const std::optional<int> oc = objective_control_characteristic(state, unit, m);
        return oc.has_value() && *oc > 0;
    });
}

}  // namespace

std::optional<std::string> start_action_eligibility_problem(const GameState& state, const Unit& unit) {
    const std::string who = unit_label(unit.id);
    if (is_destroyed(unit)) return "16.01: " + who + " is not on the battlefield";
    if (has_keyword(unit, "AIRCRAFT") || has_keyword(unit, "FORTIFICATION")) {
        return "16.01: " + who + " is an AIRCRAFT/FORTIFICATION unit";
    }
    // M174b (D-189, AC1): "Being engaged/battle-shocked does not prevent this unit from being eligible to start an
    // action" (Tactical Mainstay), "that advance/fall-back move does not prevent ..." (Flexible Asset).
    const RecordEligible el = record_eligibility(state, unit);
    if (unit.battle_shocked && !el.action_battle_shocked) {
        return "01.07: " + who + " is battle-shocked and not eligible to start an action";
    }
    bool no_oc = has_no_objective_control(state, unit);
    if (no_oc && unit.battle_shocked && el.action_battle_shocked) {
        // M174b (D-189, AC1, own decision): the '-' that being battle-shocked sets (01.07) doesn't bar it either, or the
        // rule would do nothing; the unit's OC as if it were not battle-shocked must still be above 0.
        Unit own = unit;
        own.battle_shocked = false;
        no_oc = has_no_objective_control(state, own);
    }
    if (no_oc) return "16.01: " + who + " has an OC characteristic of 0 or '-'";
    if (!has_keyword(unit, "TITANIC") && !el.action_engaged && is_engaged(state, unit)) return "16.01: " + who + " is engaged";
    if (unit.turn_flags.advanced && !el.action_after_advance) {
        return "09.06: " + who + " made an advance move this turn and is not eligible to start an action";
    }
    if (unit.turn_flags.fell_back && !el.action_after_fall_back) {
        return "09.07: " + who + " made a fall-back move this turn and is not eligible to start an action";
    }
    if (unit.turn_flags.started_action) return "16.01: " + who + " started another action this turn";
    if (unit.phase_flags.cannot_start_action) {
        // 10.04-10.07 / 15.09 After Shooting: whichever shooting type it used.
        return "10.04: " + who + " has shot this phase and is not eligible to start an action until the end of the phase";
    }
    return std::nullopt;
}

namespace {

// 16.01: every check but the subject's: eligibility, STARTS, UNITS (keywords, objective range), USE LIMIT; M120: the
// card's player and RESTRICTIONS.
std::optional<std::string> base_start_problem(const GameState& state, const Unit& unit, std::size_t action) {
    if (action >= state.actions.size()) {
        return "16.01: there is no action " + std::to_string(action) + " (the game has " +
               std::to_string(state.actions.size()) + ")";
    }
    const ActionDefinition& def = state.actions[action];
    const std::string who = unit_label(unit.id);
    const std::string what = "'" + def.name + "'";
    // M127 (D-129): a secondary card's action: the card must be active for the unit's player.
    if (!def.secondary.empty() && !secondary_active(state, unit.side, def.secondary)) {
        return "16.01: " + what + " is on the " + def.secondary + " secondary mission, which is not active for " +
               std::string(unit.side == Side::A ? "Side A" : "Side B") + " (D-129)";
    }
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
    // M120 (D-122): UNITS' "friendly unit": the card's player's.
    if (def.side && *def.side != unit.side) {
        return "16.01: " + what + " is on the other player's card (" + who + " is not one of their units)";
    }
    // M120 (D-122): RESTRICTIONS.
    if (def.restriction == ActionRestriction::NotWithOnlyOneMarker && markers_on_battlefield(state) == 1) {
        return "16.01: " + what + " cannot be started while there is only one operation marker on the battlefield";
    }
    return std::nullopt;
}

std::string objective_name(const GameState& state, std::size_t index) {
    const std::string n = state.mission && index < state.mission->objectives.size()
                              ? " (" + state.mission->objectives[index].name + ")"
                              : std::string();
    return "objective " + std::to_string(index + 1) + n;
}

std::string area_name(const GameState& state, std::size_t index) {
    const std::string n = index < state.terrain.size() ? " (" + state.terrain[index].name + ")" : std::string();
    return "terrain area " + std::to_string(index + 1) + n;
}

bool contains_index(const std::vector<std::size_t>& v, std::size_t i) { return std::find(v.begin(), v.end(), i) != v.end(); }

// M120 (D-122): USE LIMIT's "must be within range of a different objective" (or "within a different terrain area").
bool subject_used_this_phase(const GameState& state, Side side, std::size_t action, const MissionSubject& subject) {
    const ActionRecord& rec = state.action_records[side_index(side)];
    return std::any_of(rec.subjects_this_phase.begin(), rec.subjects_this_phase.end(),
                       [&](const ActionStartRecord& r) { return r.action == action && r.subject == subject; });
}

// M120 (D-122): why `subject` is not one `unit` can start `def` (action `action`) with.
std::optional<std::string> subject_problem(const GameState& state, const Unit& unit, std::size_t action,
                                           const MissionSubject& subject) {
    const ActionDefinition& def = state.actions[action];
    const std::string what = "'" + def.name + "'";
    const std::string who = unit_label(unit.id);
    const std::size_t i = subject.index;
    const Side side = unit.side;
    const auto tagged = [&]() { return !def.not_tagged.empty() && has_tag(state, def.not_tagged, subject, side); };
    switch (def.subject) {
        case ActionSubject::None:
            return "16.01: " + what + " has no subject";
        case ActionSubject::Objective: {
            if (subject.kind != SubjectKind::Objective || !state.mission || i >= state.mission->objectives.size()) {
                return "16.01: " + what + " needs one of the mission's objectives";
            }
            const std::string obj = objective_name(state, i);
            if (!contains_index(objectives_in_range(state, unit), i)) {
                return "16.01: " + what + ": " + who + " is not within range of " + obj + " (14.01)";
            }
            if (def.objective_kind != ObjectiveKind::Unspecified &&
                state.mission->objectives[i].kind != def.objective_kind) {
                return "16.01: " + what + " needs a " + std::string(objective_kind_name(def.objective_kind)) +
                       " objective; " + obj + " is not one (D-120)";
            }
            if (def.exclude_home_objective && home_objective(state, side) == i) {
                return "16.01: " + what + " excludes your home objective (" + obj + ")";
            }
            if (def.no_own_markers && !markers_within_range_of(state, i, side).empty()) {
                return "16.01: " + what + ": " + obj + " has one of your operation markers within range of it";
            }
            if (tagged()) return "16.01: " + what + ": " + obj + " is already " + def.not_tagged;
            break;
        }
        case ActionSubject::TerrainArea: {
            if (subject.kind != SubjectKind::TerrainArea || i >= state.terrain.size()) {
                return "16.01: " + what + " needs one of the battlefield's terrain areas";
            }
            const std::string area = area_name(state, i);
            if (!contains_index(terrain_areas_within(state, unit), i)) {
                return "16.01: " + what + ": " + who + " is not within " + area + " (D-009)";
            }
            const TerrainShape& shape = state.terrain[i].shape;
            switch (def.area) {
                case ActionArea::Any:
                    break;
                case ActionArea::NotWithinYourTerritory:
                    if (const auto t = territory_of(state, side); !t || area_within(*t, shape)) {
                        return "16.01: " + what + ": " + area + " is within your territory (D-120)";
                    }
                    break;
                case ActionArea::WithinOpponentsTerritory:
                    if (const auto t = territory_of(state, opponent(side)); !t || !area_within(*t, shape)) {
                        return "16.01: " + what + ": " + area + " is not within your opponent's territory (D-120)";
                    }
                    break;
                case ActionArea::ObjectiveOrNotWithinYourZone: {
                    const std::optional<std::size_t> o = objective_of_area(state, i);
                    const bool objective_ok = o && !(def.exclude_home_objective && home_objective(state, side) == *o);
                    if (!objective_ok && area_within(zone_of(state, side), shape)) {
                        return "16.01: " + what + ": " + area + " is within your deployment zone and is not an objective" +
                               std::string(def.exclude_home_objective ? " (excluding your home objective)" : "");
                    }
                    break;
                }
            }
            if (tagged()) return "16.01: " + what + ": " + area + " is already " + def.not_tagged;
            break;
        }
        case ActionSubject::EnemyUnit: {
            const Unit* enemy = subject.kind == SubjectKind::Unit ? state.find_unit(UnitId{subject.index}) : nullptr;
            const std::string them = unit_label(UnitId{subject.index});
            if (enemy == nullptr || enemy->side == side || is_destroyed(*enemy)) {
                return "16.01: " + what + " needs an enemy unit on the battlefield (" + them + " is not one)";
            }
            const std::optional<float> gap = unit_distance(unit, *enemy);
            if (!gap || *gap > def.enemy_within_in * MM_PER_INCH + EPS_MM) {
                return "16.01: " + what + ": " + them + " is not within " + format_inches(def.enemy_within_in * MM_PER_INCH) +
                       " of " + who;
            }
            const bool seen = std::any_of(unit.models.begin(), unit.models.end(),
                                          [&](const Model& m) { return unit_visible_to_model(state, m, *enemy); });
            if (!seen) return "16.01: " + what + ": " + them + " is not visible to " + who + " (06.01)";
            if (tagged()) return "16.01: " + what + ": " + them + " has already been " + def.not_tagged + " this turn";
            break;
        }
    }
    if (def.different_subject && subject_used_this_phase(state, side, action, subject)) {
        return "16.01: " + what + ": each unit that starts it this phase must have a different " +
               std::string(def.subject == ActionSubject::TerrainArea ? "terrain area" : "objective") + " (" +
               subject_label(state, subject) + " has been used)";
    }
    return std::nullopt;
}

// The subjects to try for `unit` (before their checks).
std::vector<MissionSubject> candidate_subjects(const GameState& state, const Unit& unit, const ActionDefinition& def) {
    std::vector<MissionSubject> out;
    switch (def.subject) {
        case ActionSubject::None:
            break;
        case ActionSubject::Objective:
            for (const std::size_t i : objectives_in_range(state, unit)) {
                out.push_back(MissionSubject{SubjectKind::Objective, static_cast<std::uint32_t>(i)});
            }
            break;
        case ActionSubject::TerrainArea:
            for (const std::size_t i : terrain_areas_within(state, unit)) {
                out.push_back(MissionSubject{SubjectKind::TerrainArea, static_cast<std::uint32_t>(i)});
            }
            break;
        case ActionSubject::EnemyUnit:
            for (const Unit& u : state.units) {
                if (u.side != unit.side && !is_destroyed(u)) out.push_back(MissionSubject{SubjectKind::Unit, u.id.v});
            }
            break;
    }
    return out;
}

}  // namespace

std::optional<std::string> start_action_problem(const GameState& state, const Unit& unit, std::size_t action) {
    if (auto p = base_start_problem(state, unit, action)) return p;
    const ActionDefinition& def = state.actions[action];
    if (def.subject == ActionSubject::None) return std::nullopt;
    std::optional<std::string> first;
    for (const MissionSubject& s : candidate_subjects(state, unit, def)) {
        auto p = subject_problem(state, unit, action, s);
        if (!p) return std::nullopt;
        if (!first) first = std::move(p);
    }
    if (first) return first;
    switch (def.subject) {
        case ActionSubject::Objective:
            return "16.01: '" + def.name + "' needs a unit within range of an objective (14.01); " + unit_label(unit.id) +
                   " is not";
        case ActionSubject::TerrainArea:
            return "16.01: '" + def.name + "' needs a unit within a terrain area (D-009); " + unit_label(unit.id) + " is not";
        default:
            return "16.01: '" + def.name + "': there is no enemy unit on the battlefield";
    }
}

std::optional<std::string> start_action_problem(const GameState& state, const Unit& unit, std::size_t action,
                                                const std::optional<MissionSubject>& subject) {
    if (auto p = base_start_problem(state, unit, action)) return p;
    const ActionDefinition& def = state.actions[action];
    if (def.subject == ActionSubject::None) {
        if (subject) return "16.01: '" + def.name + "' has no subject (" + subject_label(state, *subject) + " was given)";
        return std::nullopt;
    }
    if (!subject) return "16.01: '" + def.name + "' needs its subject (" + std::string(action_subject_name(def.subject)) + ")";
    return subject_problem(state, unit, action, *subject);
}

std::vector<std::optional<MissionSubject>> action_subjects(const GameState& state, const Unit& unit,
                                                           std::size_t action) {
    std::vector<std::optional<MissionSubject>> out;
    if (base_start_problem(state, unit, action)) return out;
    const ActionDefinition& def = state.actions[action];
    if (def.subject == ActionSubject::None) {
        out.emplace_back(std::nullopt);
        return out;
    }
    for (const MissionSubject& s : candidate_subjects(state, unit, def)) {
        if (!subject_problem(state, unit, action, s)) out.emplace_back(s);
    }
    return out;
}

std::optional<std::string> completion_problem(const GameState& state, const Unit& unit) {
    if (!unit.performing || unit.performing->action >= state.actions.size()) return std::nullopt;
    const ActionDefinition& def = state.actions[unit.performing->action];
    const std::optional<MissionSubject>& subject = unit.performing->subject;
    const std::string what = "'" + def.name + "'";
    switch (def.completes_if) {
        case ActionCondition::None:
            return std::nullopt;
        case ActionCondition::UnitControlsSubject: {
            if (!subject || subject->kind != SubjectKind::Objective) return std::nullopt;
            const std::vector<UnitId> controlling = controlling_units(state, subject->index);
            if (std::find(controlling.begin(), controlling.end(), unit.id) == controlling.end()) {
                return "16.01: " + what + " completes only if " + unit_label(unit.id) + " controls " +
                       objective_name(state, subject->index) + " (14.02)";
            }
            return std::nullopt;
        }
        case ActionCondition::NoEnemyWithinSubject: {
            if (!subject || subject->kind != SubjectKind::TerrainArea) return std::nullopt;
            for (const Unit& e : state.units) {
                if (e.side == unit.side || is_destroyed(e)) continue;
                if (contains_index(terrain_areas_within(state, e), subject->index)) {
                    return "16.01: " + what + " completes only if no enemy units are within " +
                           area_name(state, subject->index) + " (" + unit_label(e.id) + " is)";
                }
            }
            return std::nullopt;
        }
    }
    return std::nullopt;
}

std::string subject_label(const GameState& state, const MissionSubject& subject) {
    switch (subject.kind) {
        case SubjectKind::Objective: return objective_name(state, subject.index);
        case SubjectKind::TerrainArea: return area_name(state, subject.index);
        case SubjectKind::Unit: return unit_label(UnitId{subject.index});
    }
    return "?";
}

std::vector<std::pair<UnitId, std::size_t>> startable_actions(const GameState& state, Side side) {
    std::vector<std::pair<UnitId, std::size_t>> out;
    if (state.actions.empty()) return out;
    for (const Unit& u : state.units) {
        if (u.side != side) continue;
        for (std::size_t a = 0; a < state.actions.size(); ++a) {
            if (!action_subjects(state, u, a).empty()) out.emplace_back(u.id, a);
        }
    }
    return out;
}

bool move_ends_action(MoveType type) {
    return type != MoveType::RemainStationary && type != MoveType::PileIn && type != MoveType::Consolidation;
}

bool action_bars_shooting(const Unit& unit) { return unit.turn_flags.started_action && !has_keyword(unit, "TITANIC"); }

bool battle_shock_ends_action(const GameState& state, const Unit& unit) {
    return unit.battle_shocked && !record_eligibility(state, unit).action_battle_shocked;
}

bool action_bars_shooting(const GameState& state, const Unit& unit) {
    // M174b (D-189, AC1): "that action does not prevent this unit from being eligible to shoot" (Tactical Mainstay).
    return action_bars_shooting(unit) && !record_eligibility(state, unit).shoot_after_action;
}

bool action_bars_charge(const Unit& unit) { return unit.turn_flags.started_action; }

namespace {

// M120 (D-122): a recorded subject names an objective, a terrain area or a unit the game has.
bool subject_in_range(const GameState& state, const MissionSubject& s) {
    switch (s.kind) {
        case SubjectKind::Objective: return state.mission && s.index < state.mission->objectives.size();
        case SubjectKind::TerrainArea: return s.index < state.terrain.size();
        case SubjectKind::Unit: return find_unit_anywhere(state, UnitId{s.index}) != nullptr;
    }
    return false;
}

// M120 (D-122): the card fields of one action, each with what it needs.
template <typename Fail>
void check_card_fields(const GameState& state, const ActionDefinition& a, const std::string& which, const Fail& fail) {
    const bool objective = a.subject == ActionSubject::Objective;
    const bool area = a.subject == ActionSubject::TerrainArea;
    const bool enemy = a.subject == ActionSubject::EnemyUnit;
    const bool keeps_state = state.mission && state.mission->state;
    if (objective && !state.mission) fail(which + "'s subject is an objective (14.01) and there is no mission");
    if (area && state.terrain.empty()) fail(which + "'s subject is a terrain area (13.01) and there is no terrain");
    if (a.objective_kind != ObjectiveKind::Unspecified && !objective) fail(which + "'s objective kind needs an objective subject");
    if (a.no_own_markers && !objective) fail(which + "'s no_own_markers needs an objective subject");
    if (a.exclude_home_objective && !objective && !(area && a.area == ActionArea::ObjectiveOrNotWithinYourZone)) {
        fail(which + "'s exclude_home_objective needs an objective subject (or a terrain area that may be one)");
    }
    if (a.area != ActionArea::Any && !area) fail(which + "'s area condition needs a terrain area subject");
    if ((a.area == ActionArea::NotWithinYourTerritory || a.area == ActionArea::WithinOpponentsTerritory) &&
        !state.deployment_map) {
        fail(which + "'s territory condition needs a deployment map (D-120)");
    }
    if (enemy != (a.enemy_within_in > 0.0f)) fail(which + ": an enemy unit subject and enemy_within_in above 0 go together");
    if (a.enemy_within_in > 100.0f) fail(which + "'s enemy_within_in must be at most 100");
    if (a.different_subject && a.subject == ActionSubject::None) fail(which + "'s different_subject needs a subject");
    if (a.completes_if == ActionCondition::UnitControlsSubject && !objective) {
        fail(which + "'s completion if the unit controls that objective needs an objective subject");
    }
    if (a.completes_if == ActionCondition::NoEnemyWithinSubject && !area) {
        fail(which + "'s completion if no enemy units are within that terrain area needs a terrain area subject");
    }
    if (a.completes_if != ActionCondition::None && a.completes != ActionCompletes::EndOfTurn) {
        fail(which + "'s completion condition needs COMPLETES at the end of the turn");
    }
    if (a.effect_remove_marker && a.completes != ActionCompletes::EndOfTurn) {
        fail(which + "'s marker removal needs COMPLETES at the end of the turn");
    }
    if (!a.effect_tag.empty() && a.subject == ActionSubject::None) fail(which + "'s effect tag needs a subject");
    if (a.effect_place_marker && !objective && !area) fail(which + "'s operation marker needs an objective or terrain area");
    const bool needs_state = !a.not_tagged.empty() || !a.effect_tag.empty() || a.effect_place_marker ||
                             a.effect_remove_marker || a.no_own_markers ||
                             a.restriction == ActionRestriction::NotWithOnlyOneMarker;
    if (needs_state && !keeps_state) {
        fail(which + "'s tags and operation markers need mission state (\"mission_state\": true, D-121)");
    }
}

}  // namespace

void check_actions_data(const GameState& state, std::string_view where) {
    const auto fail = [where](const std::string& what) { throw DataError(std::string(where) + ": D-110: " + what); };
    const auto fail122 = [where](const std::string& what) { throw DataError(std::string(where) + ": D-122: " + what); };
    for (std::size_t i = 0; i < state.actions.size(); ++i) {
        const ActionDefinition& a = state.actions[i];
        const std::string which = "action " + std::to_string(i);
        if (a.name.empty()) fail(which + " has no name");
        for (std::size_t k = 0; k < i; ++k) {
            // M120 (D-122): one name per player (two cards' Sensor Sweep, one each).
            const ActionDefinition& b = state.actions[k];
            // M127 (D-129): or two secondary cards' (or a secondary card's and a primary's) of the same name.
            if (b.name == a.name && a.secondary == b.secondary && (!a.side || !b.side || *a.side == *b.side)) {
                fail(which + " repeats the name '" + a.name + "'");
            }
        }
        check_card_fields(state, a, which, fail122);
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
        if (u.performing) {
            // M120 (D-122): the subject its action asks for, in range.
            const ActionDefinition& def = state.actions[u.performing->action];
            const std::optional<MissionSubject>& sub = u.performing->subject;
            const std::string who = "unit " + std::to_string(u.id.v);
            if ((def.subject == ActionSubject::None) != !sub) {
                fail122(who + "'s action " + (sub ? "has no subject, but one is recorded" : "needs its subject"));
            }
            if (sub && !subject_in_range(state, *sub)) fail122(who + "'s action subject is out of range");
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
        for (const ActionStartRecord& rec : r.subjects_this_phase) {
            if (rec.action >= state.actions.size() || !subject_in_range(state, rec.subject)) {
                fail122("an action record names an action or subject the game doesn't have");
            }
        }
    }
}

}  // namespace wh40k::core
