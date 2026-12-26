// M119 (D-121): the mission state: the cards' tags and operation markers (the mutators) and the turn history, recorded
// at the start of each turn, as models and units are destroyed or leave the battlefield, and as actions complete.

#include "core/engine/mission_state.hpp"

#include <algorithm>
#include <stdexcept>
#include <string>

#include "core/engine/internal.hpp"
#include "core/model/keywords.hpp"
#include "core/state/mission_queries.hpp"
#include "core/state/queries.hpp"
#include "core/state/transports.hpp"
#include "core/rules/characteristics.hpp"
#include "core/rules/record_effects.hpp"

namespace wh40k::core {

namespace {

MissionState& state_of(GameState& state) {
    MissionState* ms = mission_state_mut(state);
    if (ms == nullptr) throw std::logic_error("D-121: this game keeps no mission state");
    return *ms;
}

void check_subject(const GameState& state, const MissionSubject& s) {
    const bool ok = (s.kind == SubjectKind::Objective && s.index < state.mission->objectives.size()) ||
                    (s.kind == SubjectKind::TerrainArea && s.index < state.terrain.size()) ||
                    (s.kind == SubjectKind::Unit && find_unit_anywhere(state, UnitId{s.index}) != nullptr);
    if (!ok) {
        throw std::logic_error("D-121: no " + std::string(subject_kind_name(s.kind)) + " " + std::to_string(s.index));
    }
}

}  // namespace

GameEvent add_tag(GameState& state, MissionTag tag) {
    MissionState& ms = state_of(state);
    if (tag.name.empty()) throw std::logic_error("D-121: a tag needs a name");
    check_subject(state, tag.subject);
    if (tag.about) check_subject(state, *tag.about);
    tag.turn = battle_turn(state);
    const auto it = std::find_if(ms.tags.begin(), ms.tags.end(), [&](const MissionTag& t) {
        return t.name == tag.name && t.subject == tag.subject && t.owner == tag.owner;
    });
    if (it != ms.tags.end()) {
        *it = tag;  // own decision: re-dated (and its lifetime and `about` replaced)
    } else {
        ms.tags.push_back(tag);
    }
    return event::TagAdded{std::move(tag)};
}

std::optional<GameEvent> remove_tag(GameState& state, std::string_view name, const MissionSubject& subject, Side owner) {
    MissionState& ms = state_of(state);
    const auto it = std::find_if(ms.tags.begin(), ms.tags.end(), [&](const MissionTag& t) {
        return t.name == name && t.subject == subject && t.owner == owner;
    });
    if (it == ms.tags.end()) return std::nullopt;
    MissionTag tag = *it;
    ms.tags.erase(it);
    return event::TagRemoved{std::move(tag), false};
}

GameEvent place_operation_marker(GameState& state, Side owner, const MissionSubject& place) {
    MissionState& ms = state_of(state);
    if (place.kind == SubjectKind::Unit) {
        throw std::logic_error("D-121: an operation marker is placed on an objective or a terrain area, not a unit");
    }
    check_subject(state, place);
    OperationMarker marker{owner, place, battle_turn(state)};
    ms.markers.push_back(marker);
    return event::OperationMarkerPlaced{marker};
}

GameEvent remove_operation_marker(GameState& state, std::size_t index) {
    MissionState& ms = state_of(state);
    if (index >= ms.markers.size()) throw std::logic_error("D-121: no operation marker " + std::to_string(index));
    const OperationMarker marker = ms.markers[index];
    ms.markers.erase(ms.markers.begin() + static_cast<std::ptrdiff_t>(index));
    return event::OperationMarkerRemoved{marker};
}

namespace detail {

namespace {

// Recording is for the battle: nothing before the first turn (a unit not set up, D-081, is not recorded).
MissionState* recording(GameState& state) {
    MissionState* ms = mission_state_mut(state);
    return ms != nullptr && battle_turn(state) > 0 ? ms : nullptr;
}

template <typename Record>
void drop_before(std::vector<Record>& records, int turn) {
    std::erase_if(records, [turn](const Record& r) { return r.turn < turn; });
}

}  // namespace

void record_turn_start(GameState& state, Events& events) {
    MissionState* ms = recording(state);
    if (ms == nullptr) return;
    const int now = battle_turn(state);
    TurnHistory& h = ms->history;
    // Own decision (D-121): only this turn's and the previous turn's records are kept.
    drop_before(h.destroyed_units, now - 1);
    drop_before(h.destroyed_models, now - 1);
    drop_before(h.left_battlefield, now - 1);
    drop_before(h.actions_completed, now - 1);
    // "Until the start of your next turn": the turn player's tags end.
    const Side side = turn_side(state);
    for (auto it = ms->tags.begin(); it != ms->tags.end();) {
        if (it->lifetime == TagLifetime::StartOfOwnersNextTurn && it->owner == side) {
            events.push_back(event::TagRemoved{*it, true});
            it = ms->tags.erase(it);
        } else {
            ++it;
        }
    }
    // 14.02: control at the start of the turn (as determined at the end of the previous turn); the units' places.
    h.turn = now;
    h.start = TurnStart{};
    for (const ObjectiveArea& o : state.mission->objectives) h.start.control.push_back(o.controller);
    for (const Unit& u : state.units) {
        if (is_destroyed(u)) continue;
        UnitTurnStart start{u.id, objectives_in_range(state, u), terrain_areas_within(state, u)};
        if (!start.objectives.empty() || !start.terrain_areas.empty()) h.start.units.push_back(std::move(start));
    }
}

void record_model_destroyed(GameState& state, const Unit& before, ModelId model) {
    keep_destroyed_model(state, before, model);  // M149 (D-151): app 01.02.03, 02.02.04
    MissionState* ms = recording(state);
    if (ms == nullptr) return;
    const Model* m = find_model(before, model);
    if (m == nullptr) return;
    const bool character = is_character(before, *m);
    ms->history.destroyed_models.push_back(
        DestroyedModel{before.id, model, before.side, battle_turn(state), character, wounds_characteristic(before, *m)});
    if (character) ++ms->history.character_models_destroyed[side_index(before.side)];
}

void unit_destroyed(GameState& state, UnitId unit, std::optional<UnitId> by, bool on_battlefield, Events& events,
                    const Model* last) {
    events.push_back(event::UnitDestroyed{unit});
    if (records_in_play(state)) {
        // M148 (D-150): "each time ... is destroyed" (Eye of Abaddon), resolved once the attacks are (05.04.04).
        Trigger destroyed;
        destroyed.kind = RecordTrigger::Destroyed;
        destroyed.unit = unit;
        if (last != nullptr) destroyed.victim = *last;  // M159 (D-165): measured to its last model (05.04.06)
        destroyed.other = by;  // M168 (D-174): the unit that destroyed it (a stratagem's "destroyer")
        fire_trigger(state, destroyed, events);
        unit_destroyed_triggers(state, unit, by, events, last);  // M159 (D-165): "each time this unit destroys ..."
    }
    if (!state.rule_effects.empty()) {
        // M222 (D-252, KO1): Reap a Great Tally's "enemy units destroyed this battle round".
        if (const Unit* d = find_unit_anywhere(state, unit); d != nullptr) count_oath_tally(state, d->side);
    }
    MissionState* ms = recording(state);
    if (ms == nullptr) return;
    const Unit* u = find_unit_anywhere(state, unit);
    if (u == nullptr) return;
    if (by == unit) by.reset();  // a unit never destroys itself (D-121)
    DestroyedUnit record;
    record.unit = unit;
    record.side = u->side;
    record.turn = battle_turn(state);
    record.by = by;
    if (by) {
        // Own decision (D-121): where the destroying unit is when the unit is destroyed.
        if (const Unit* b = state.find_unit(*by); b != nullptr) record.by_within_range_of = objectives_in_range(state, *b);
    }
    if (const UnitTurnStart* start = turn_start_of(state, unit); start != nullptr) {
        record.started_within_range_of = start->objectives;
        record.started_within_areas = start->terrain_areas;
    }
    record.starting_strength = u->starting_strength;
    record.on_battlefield = on_battlefield;
    ms->history.destroyed_units.push_back(std::move(record));
    if (on_battlefield) {
        ms->history.left_battlefield.push_back(LeftBattlefield{unit, u->side, battle_turn(state), LeftHow::Destroyed});
    }
    if (by) card_rules_unit_destroyed(state, *by, events);  // M122 (D-124): "each time a friendly unit destroys a unit"
}

std::optional<UnitId> mortal_wounds_cause(const GameState& state, UnitId victim) {
    std::optional<UnitId> by;
    if (const DisembarkInProgress* d = current_disembark(state); d != nullptr && d->unit == victim) {
        by.reset();  // 18.04 Combat / 18.05: the unit's own hazards
    } else if (deadly_demise_in_progress(state)) {
        by = state.flow.deadly_demises.front().unit;  // 24.08 (own decision: the exploding model's unit)
    } else if (state.flow.effect) {
        by = state.flow.effect->unit;  // 15.05 Explosives, 15.06 Crushing Impact
    } else if (state.flow.rule_running) {
        by = state.flow.rule_running->rule.unit;  // M148 (D-150): a triggered rule's mortal wounds: its subject's
    } else if (state.flow.attack) {
        by = state.flow.attack->attacker;  // the attacking unit ([HAZARDOUS]: itself, below)
    }
    if (by == victim) by.reset();
    return by;
}

void record_left_battlefield(GameState& state, const Unit& unit, LeftHow how) {
    MissionState* ms = recording(state);
    if (ms == nullptr) return;
    ms->history.left_battlefield.push_back(LeftBattlefield{unit.id, unit.side, battle_turn(state), how});
}

void record_action_completed(GameState& state, UnitId unit, Side side, std::size_t action) {
    MissionState* ms = recording(state);
    if (ms == nullptr) return;
    ms->history.actions_completed.push_back(CompletedAction{unit, side, action, battle_turn(state)});
}

void expire_end_of_turn_tags(GameState& state, Events& events) {
    MissionState* ms = mission_state_mut(state);
    if (ms == nullptr) return;
    for (auto it = ms->tags.begin(); it != ms->tags.end();) {
        if (it->lifetime == TagLifetime::EndOfTurn) {
            events.push_back(event::TagRemoved{*it, true});
            it = ms->tags.erase(it);
        } else {
            ++it;
        }
    }
}

}  // namespace detail

}  // namespace wh40k::core
