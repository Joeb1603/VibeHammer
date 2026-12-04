#include "core/state/mission_queries.hpp"

#include <algorithm>
#include <set>
#include <string>
#include <tuple>

#include "core/data/load_error.hpp"
#include "core/rules/terrain.hpp"
#include "core/state/objectives.hpp"
#include "core/state/queries.hpp"
#include "core/state/transports.hpp"

namespace wh40k::core {

// ---- Names (also the JSON names) ----

std::string_view subject_kind_name(SubjectKind kind) {
    switch (kind) {
        case SubjectKind::Objective: return "objective";
        case SubjectKind::TerrainArea: return "terrain_area";
        case SubjectKind::Unit: return "unit";
    }
    return "objective";
}
std::optional<SubjectKind> subject_kind_from_name(std::string_view name) {
    for (const SubjectKind k : {SubjectKind::Objective, SubjectKind::TerrainArea, SubjectKind::Unit}) {
        if (subject_kind_name(k) == name) return k;
    }
    return std::nullopt;
}

std::string_view tag_lifetime_name(TagLifetime lifetime) {
    switch (lifetime) {
        case TagLifetime::Battle: return "battle";
        case TagLifetime::EndOfTurn: return "end_of_turn";
        case TagLifetime::StartOfOwnersNextTurn: return "start_of_owners_next_turn";
    }
    return "battle";
}
std::optional<TagLifetime> tag_lifetime_from_name(std::string_view name) {
    for (const TagLifetime l : {TagLifetime::Battle, TagLifetime::EndOfTurn, TagLifetime::StartOfOwnersNextTurn}) {
        if (tag_lifetime_name(l) == name) return l;
    }
    return std::nullopt;
}

std::string_view left_how_name(LeftHow how) {
    switch (how) {
        case LeftHow::Destroyed: return "destroyed";
        case LeftHow::Embarked: return "embarked";
        case LeftHow::Removed: return "removed";
    }
    return "destroyed";
}
std::optional<LeftHow> left_how_from_name(std::string_view name) {
    for (const LeftHow h : {LeftHow::Destroyed, LeftHow::Embarked, LeftHow::Removed}) {
        if (left_how_name(h) == name) return h;
    }
    return std::nullopt;
}

// ---- The turn ----

int battle_turn(const GameState& state) {
    if (state.flow.battle_round <= 0) return 0;
    return (state.flow.battle_round - 1) * 2 + state.flow.turn_in_round + 1;
}

const MissionState* mission_state(const GameState& state) {
    return state.mission && state.mission->state ? &*state.mission->state : nullptr;
}
MissionState* mission_state_mut(GameState& state) {
    return state.mission && state.mission->state ? &*state.mission->state : nullptr;
}

int turn_number(const GameState& state, WhichTurn which) {
    return battle_turn(state) - (which == WhichTurn::Previous ? 1 : 0);
}

// ---- Tags ----

const MissionTag* find_tag(const GameState& state, std::string_view name, const MissionSubject& subject,
                           std::optional<Side> owner) {
    const MissionState* ms = mission_state(state);
    if (ms == nullptr) return nullptr;
    for (const MissionTag& t : ms->tags) {
        if (t.name == name && t.subject == subject && (!owner || t.owner == *owner)) return &t;
    }
    return nullptr;
}

bool has_tag(const GameState& state, std::string_view name, const MissionSubject& subject, std::optional<Side> owner) {
    return find_tag(state, name, subject, owner) != nullptr;
}

std::vector<const MissionTag*> tags_named(const GameState& state, std::string_view name, std::optional<Side> owner,
                                          std::optional<SubjectKind> kind, bool this_turn) {
    std::vector<const MissionTag*> out;
    const MissionState* ms = mission_state(state);
    if (ms == nullptr) return out;
    const int now = battle_turn(state);
    for (const MissionTag& t : ms->tags) {
        if (t.name != name || (owner && t.owner != *owner) || (kind && t.subject.kind != *kind)) continue;
        if (this_turn && t.turn != now) continue;
        out.push_back(&t);
    }
    return out;
}

// ---- Operation markers ----

std::optional<std::size_t> area_of_objective(const GameState& state, std::size_t objective) {
    if (!state.mission || objective >= state.mission->objectives.size()) return std::nullopt;
    const std::string& name = state.mission->objectives[objective].name;
    for (std::size_t i = 0; i < state.terrain.size(); ++i) {
        if (state.terrain[i].objective == name) return i;
    }
    return std::nullopt;
}

std::optional<std::size_t> objective_of_area(const GameState& state, std::size_t area) {
    if (!state.mission || area >= state.terrain.size() || !state.terrain[area].objective) return std::nullopt;
    const auto& objectives = state.mission->objectives;
    for (std::size_t i = 0; i < objectives.size(); ++i) {
        if (objectives[i].name == *state.terrain[area].objective) return i;
    }
    return std::nullopt;
}

int markers_on_battlefield(const GameState& state, std::optional<Side> owner) {
    const MissionState* ms = mission_state(state);
    if (ms == nullptr) return 0;
    return static_cast<int>(std::count_if(ms->markers.begin(), ms->markers.end(),
                                          [&](const OperationMarker& m) { return !owner || m.owner == *owner; }));
}

std::vector<std::size_t> markers_within_range_of(const GameState& state, std::size_t objective,
                                                 std::optional<Side> owner) {
    std::vector<std::size_t> out;
    const MissionState* ms = mission_state(state);
    if (ms == nullptr) return out;
    const std::optional<std::size_t> area = area_of_objective(state, objective);
    for (std::size_t i = 0; i < ms->markers.size(); ++i) {
        const OperationMarker& m = ms->markers[i];
        if (owner && m.owner != *owner) continue;
        if (m.place == objective_subject(objective) || (area && m.place == area_subject(*area))) out.push_back(i);
    }
    return out;
}

std::vector<std::size_t> markers_within_area(const GameState& state, std::size_t area, std::optional<Side> owner) {
    std::vector<std::size_t> out;
    const MissionState* ms = mission_state(state);
    if (ms == nullptr) return out;
    const std::optional<std::size_t> objective = objective_of_area(state, area);
    for (std::size_t i = 0; i < ms->markers.size(); ++i) {
        const OperationMarker& m = ms->markers[i];
        if (owner && m.owner != *owner) continue;
        if (m.place == area_subject(area) || (objective && m.place == objective_subject(*objective))) out.push_back(i);
    }
    return out;
}

// ---- Where units are ----

std::vector<std::size_t> objectives_in_range(const GameState& state, const Unit& unit) {
    return objectives_within(state, unit, 0.0f);  // 14.01: within range is within 0" of the objective (D-091)
}

std::vector<std::size_t> terrain_areas_within(const GameState& state, const Unit& unit) {
    std::vector<std::size_t> out;
    for (std::size_t i = 0; i < state.terrain.size(); ++i) {
        const TerrainArea& area = state.terrain[i];
        if (std::any_of(unit.models.begin(), unit.models.end(),
                        [&](const Model& m) { return model_within_area(pose_of(m), area); })) {
            out.push_back(i);
        }
    }
    return out;
}

// ---- The turn history ----

std::optional<Side> controlled_at_start_of_turn(const GameState& state, std::size_t objective) {
    const MissionState* ms = mission_state(state);
    if (ms == nullptr || objective >= ms->history.start.control.size()) return std::nullopt;
    return ms->history.start.control[objective];
}

const UnitTurnStart* turn_start_of(const GameState& state, UnitId unit) {
    const MissionState* ms = mission_state(state);
    if (ms == nullptr) return nullptr;
    for (const UnitTurnStart& u : ms->history.start.units) {
        if (u.unit == unit) return &u;
    }
    return nullptr;
}

bool started_turn_within_range(const GameState& state, UnitId unit, std::optional<std::size_t> objective) {
    const UnitTurnStart* start = turn_start_of(state, unit);
    if (start == nullptr) return false;
    if (!objective) return !start->objectives.empty();
    return std::find(start->objectives.begin(), start->objectives.end(), *objective) != start->objectives.end();
}

namespace {

template <typename Record>
std::vector<const Record*> of_turn(const std::vector<Record>& records, Side side, int turn) {
    std::vector<const Record*> out;
    for (const Record& r : records) {
        if (r.side == side && r.turn == turn) out.push_back(&r);
    }
    return out;
}

}  // namespace

std::vector<const DestroyedUnit*> units_destroyed(const GameState& state, Side side, WhichTurn which) {
    const MissionState* ms = mission_state(state);
    if (ms == nullptr) return {};
    return of_turn(ms->history.destroyed_units, side, turn_number(state, which));
}

std::vector<const DestroyedModel*> models_destroyed(const GameState& state, Side side, WhichTurn which) {
    const MissionState* ms = mission_state(state);
    if (ms == nullptr) return {};
    return of_turn(ms->history.destroyed_models, side, turn_number(state, which));
}

std::vector<const LeftBattlefield*> units_left_battlefield(const GameState& state, Side side, WhichTurn which) {
    const MissionState* ms = mission_state(state);
    if (ms == nullptr) return {};
    return of_turn(ms->history.left_battlefield, side, turn_number(state, which));
}

std::vector<UnitId> units_completed_action(const GameState& state, Side side, std::size_t action, WhichTurn which) {
    std::vector<UnitId> out;
    const MissionState* ms = mission_state(state);
    if (ms == nullptr) return out;
    for (const CompletedAction* c : of_turn(ms->history.actions_completed, side, turn_number(state, which))) {
        if (c->action == action) out.push_back(c->unit);
    }
    return out;
}

std::vector<UnitId> units_that_destroyed(const GameState& state, Side side, WhichTurn which) {
    std::vector<UnitId> out;
    const MissionState* ms = mission_state(state);
    if (ms == nullptr) return out;
    const int turn = turn_number(state, which);
    for (const DestroyedUnit& d : ms->history.destroyed_units) {
        if (d.turn != turn || !d.by || d.side == side) continue;
        const Unit* by = find_unit_anywhere(state, *d.by);
        if (by != nullptr && by->side == side) out.push_back(*d.by);
    }
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
}

int character_models_destroyed(const GameState& state, Side side) {
    const MissionState* ms = mission_state(state);
    return ms == nullptr ? 0 : ms->history.character_models_destroyed[side_index(side)];
}

// ---- D-121: the checks ----

namespace {

[[noreturn]] void fail(std::string_view where, const std::string& what) {
    throw DataError(std::string(where) + ": D-121: " + what);
}

void check_subject(const GameState& state, const MissionSubject& s, std::string_view where, const std::string& what) {
    const std::size_t i = s.index;
    switch (s.kind) {
        case SubjectKind::Objective:
            if (i >= state.mission->objectives.size()) fail(where, what + " names objective " + std::to_string(i) + ", which the mission doesn't have");
            break;
        case SubjectKind::TerrainArea:
            if (i >= state.terrain.size()) fail(where, what + " names terrain area " + std::to_string(i) + ", which the battlefield doesn't have");
            break;
        case SubjectKind::Unit:
            if (find_unit_anywhere(state, UnitId{s.index}) == nullptr) fail(where, what + " names unit " + std::to_string(i) + ", which doesn't exist");
            break;
    }
}

void check_unit(const GameState& state, UnitId u, std::string_view where, const std::string& what) {
    if (find_unit_anywhere(state, u) == nullptr) fail(where, what + " names unit " + std::to_string(u.v) + ", which doesn't exist");
}

void check_indices(const std::vector<std::size_t>& v, std::size_t size, std::string_view where, const std::string& what) {
    for (const std::size_t i : v) {
        if (i >= size) fail(where, what + " names index " + std::to_string(i) + " of " + std::to_string(size));
    }
}

}  // namespace

void check_mission_state_data(const GameState& state, std::string_view where) {
    const MissionState* ms = mission_state(state);
    if (ms == nullptr) return;
    const std::size_t objectives = state.mission->objectives.size();
    const std::size_t areas = state.terrain.size();
    const int last = 2 * std::max(state.battle_rounds, 0);
    const int now = battle_turn(state);
    const auto check_turn = [&](int turn, const std::string& what) {
        if (turn < 0 || turn > last || turn > now) {
            fail(where, what + " is dated battle turn " + std::to_string(turn) + " (the battle is at turn " +
                            std::to_string(now) + " of " + std::to_string(last) + ")");
        }
    };
    std::set<std::tuple<std::string, SubjectKind, std::uint32_t, Side>> seen;
    for (std::size_t i = 0; i < ms->tags.size(); ++i) {
        const MissionTag& t = ms->tags[i];
        const std::string what = "tag " + std::to_string(i);
        if (t.name.empty()) fail(where, what + " has no name");
        check_subject(state, t.subject, where, what);
        if (t.about) check_subject(state, *t.about, where, what + "'s 'about'");
        check_turn(t.turn, what);
        if (!seen.insert({t.name, t.subject.kind, t.subject.index, t.owner}).second) {
            fail(where, "the tag '" + t.name + "' is on the same subject for the same player twice");
        }
    }
    for (std::size_t i = 0; i < ms->markers.size(); ++i) {
        const OperationMarker& m = ms->markers[i];
        const std::string what = "operation marker " + std::to_string(i);
        if (m.place.kind == SubjectKind::Unit) fail(where, what + " is on a unit (a marker is placed on an objective or a terrain area)");
        check_subject(state, m.place, where, what);
        check_turn(m.turn, what);
    }
    const TurnHistory& h = ms->history;
    check_turn(h.turn, "the turn history");
    if (h.turn != 0 && h.start.control.size() != objectives) {
        fail(where, "the start of the turn lists " + std::to_string(h.start.control.size()) + " controllers for " +
                        std::to_string(objectives) + " objectives");
    }
    if (h.turn == 0 && !(h.start == TurnStart{})) fail(where, "the start of a turn is recorded before the first turn");
    for (const UnitTurnStart& u : h.start.units) {
        check_unit(state, u.unit, where, "the start of the turn");
        check_indices(u.objectives, objectives, where, "the start of the turn (objectives)");
        check_indices(u.terrain_areas, areas, where, "the start of the turn (terrain areas)");
    }
    for (const DestroyedUnit& d : h.destroyed_units) {
        const std::string what = "a destroyed unit record";
        check_unit(state, d.unit, where, what);
        if (d.by) check_unit(state, *d.by, where, what);
        check_turn(d.turn, what);
        check_indices(d.by_within_range_of, objectives, where, what);
        check_indices(d.started_within_range_of, objectives, where, what);
        check_indices(d.started_within_areas, areas, where, what);
        if (d.starting_strength < 0) fail(where, what + " has a negative starting strength");
    }
    for (const DestroyedModel& d : h.destroyed_models) {
        check_unit(state, d.unit, where, "a destroyed model record");
        check_turn(d.turn, "a destroyed model record");
        if (d.wounds < 0) fail(where, "a destroyed model record has a negative W");
    }
    for (const LeftBattlefield& l : h.left_battlefield) {
        check_unit(state, l.unit, where, "a left-the-battlefield record");
        check_turn(l.turn, "a left-the-battlefield record");
    }
    for (const CompletedAction& c : h.actions_completed) {
        check_unit(state, c.unit, where, "a completed-action record");
        check_turn(c.turn, "a completed-action record");
        if (c.action >= state.actions.size()) {
            fail(where, "a completed-action record names action " + std::to_string(c.action) + " of " +
                            std::to_string(state.actions.size()));
        }
    }
    for (const int n : h.character_models_destroyed) {
        if (n < 0) fail(where, "a negative count of CHARACTER models destroyed");
    }
}

}  // namespace wh40k::core
