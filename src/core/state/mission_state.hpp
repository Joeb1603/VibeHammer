#pragma once

// M119 (D-121): the mission state the mission pack's cards create and read (docs/gdmissions/missions/): tags with an
// owner and a lifetime on objectives, terrain areas and units; operation markers attached to an objective or a terrain
// area; and the turn history (units and models destroyed, units that left the battlefield, control and positions at the
// start of the turn, actions completed). Plain value types, held in Mission::state (JSON "state", omitted when absent:
// only a mission with "mission_state": true keeps it). The queries are in core/state/mission_queries.hpp; the engine
// records the history and offers the mutators (core/engine/mission_state.hpp).

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/types/ids.hpp"

namespace wh40k::core {

// What a tag is on, or where an operation marker is: an objective or a terrain area (an index into the mission's
// objectives or GameState::terrain), or a unit (its UnitId's value).
enum class SubjectKind : std::uint8_t { Objective, TerrainArea, Unit };

[[nodiscard]] std::string_view subject_kind_name(SubjectKind kind);  // also the JSON name: "objective", ...
[[nodiscard]] std::optional<SubjectKind> subject_kind_from_name(std::string_view name);

struct MissionSubject {
    SubjectKind kind = SubjectKind::Objective;
    std::uint32_t index = 0;
    friend bool operator==(const MissionSubject&, const MissionSubject&) = default;
};

[[nodiscard]] constexpr MissionSubject objective_subject(std::size_t index) noexcept {
    return MissionSubject{SubjectKind::Objective, static_cast<std::uint32_t>(index)};
}
[[nodiscard]] constexpr MissionSubject area_subject(std::size_t index) noexcept {
    return MissionSubject{SubjectKind::TerrainArea, static_cast<std::uint32_t>(index)};
}
[[nodiscard]] constexpr MissionSubject unit_subject(UnitId unit) noexcept {
    return MissionSubject{SubjectKind::Unit, unit.v};
}

// How long a tag lasts (D-121): for the battle (until a rule removes it: consecrated, trapped, ...), "until the end of
// the turn" (surveilled), or "until the start of your next turn" (condemned, guarding: the owner's next turn).
enum class TagLifetime : std::uint8_t { Battle, EndOfTurn, StartOfOwnersNextTurn };

[[nodiscard]] std::string_view tag_lifetime_name(TagLifetime lifetime);  // also the JSON name: "battle", ...
[[nodiscard]] std::optional<TagLifetime> tag_lifetime_from_name(std::string_view name);

// A card's tag ("consecrated", "condemned", ...) on its subject, owned by a player (whose card made it), made in battle
// turn `turn` (core/state/mission_queries.hpp's battle_turn; 0 before the battle). `about` is a second subject when the
// tag names one (Burden of Trust: the unit guarding that objective). One tag per (name, subject, owner): adding it again
// re-dates it (own decision, D-121).
struct MissionTag {
    std::string name;
    MissionSubject subject;
    Side owner = Side::A;
    TagLifetime lifetime = TagLifetime::Battle;
    int turn = 0;
    std::optional<MissionSubject> about;
    friend bool operator==(const MissionTag&, const MissionTag&) = default;
};

// A player's operation marker (the batch's own decision, D-120/D-121: it has no position; it is attached to an
// objective, "within range of that objective", or to a terrain area, "within that terrain area"). Placed in battle turn
// `turn`. The Companion's FAQ: it stays unless a card removes it.
struct OperationMarker {
    Side owner = Side::A;
    MissionSubject place;
    int turn = 0;
    friend bool operator==(const OperationMarker&, const OperationMarker&) = default;
};

// ---- The turn history ----

// A unit on the battlefield at the start of the turn: the objectives it was within range of (14.01) and the terrain
// areas it was within (D-009). Only units within range of an objective or within an area are listed.
struct UnitTurnStart {
    UnitId unit;
    std::vector<std::size_t> objectives;
    std::vector<std::size_t> terrain_areas;
    friend bool operator==(const UnitTurnStart&, const UnitTurnStart&) = default;
};

// The start of the current turn: each objective's controller then (14.02) and the units' positions.
struct TurnStart {
    std::vector<std::optional<Side>> control;
    std::vector<UnitTurnStart> units;
    friend bool operator==(const TurnStart&, const TurnStart&) = default;
};

// A unit destroyed (Rules Appendix; 19.01.01: an attached unit with its last model) in battle turn `turn`: `by` the
// unit whose attack or mortal wounds destroyed it (none for its own hazards, 03.03, reserves, a failed set-up), with the
// objectives that unit was within range of then; the objectives and terrain areas the destroyed unit started the turn
// within; its starting strength (Unit::starting_strength); and whether it was on the battlefield (a unit destroyed in
// strategic reserves or embarked was not).
struct DestroyedUnit {
    UnitId unit;
    Side side = Side::A;
    int turn = 0;
    std::optional<UnitId> by;
    std::vector<std::size_t> by_within_range_of;
    std::vector<std::size_t> started_within_range_of;
    std::vector<std::size_t> started_within_areas;
    int starting_strength = 0;
    bool on_battlefield = true;
    friend bool operator==(const DestroyedUnit&, const DestroyedUnit&) = default;
};

// A model destroyed in battle turn `turn` (a model removed for 03.03 too: "removed models are destroyed"), with what
// the cards read once it is gone: its CHARACTER keyword (app 02.05.01, per model) and its W characteristic.
struct DestroyedModel {
    UnitId unit;
    ModelId model;
    Side side = Side::A;
    int turn = 0;
    bool character = false;
    int wounds = 0;
    friend bool operator==(const DestroyedModel&, const DestroyedModel&) = default;
};

// The Tournament Companion's "Leaves the Battlefield": destroyed, embarked on a TRANSPORT, or removed by a rule (23.02:
// placed in strategic reserves).
enum class LeftHow : std::uint8_t { Destroyed, Embarked, Removed };

[[nodiscard]] std::string_view left_how_name(LeftHow how);  // also the JSON name: "destroyed", ...
[[nodiscard]] std::optional<LeftHow> left_how_from_name(std::string_view name);

struct LeftBattlefield {
    UnitId unit;
    Side side = Side::A;
    int turn = 0;
    LeftHow how = LeftHow::Destroyed;
    friend bool operator==(const LeftBattlefield&, const LeftBattlefield&) = default;
};

// 16.01: a unit completed an action (an index into GameState::actions) in battle turn `turn`.
struct CompletedAction {
    UnitId unit;
    Side side = Side::A;
    std::size_t action = 0;
    int turn = 0;
    friend bool operator==(const CompletedAction&, const CompletedAction&) = default;
};

// The records of the current turn and the previous one (older ones are dropped at the start of each turn: no card reads
// further back, own decision, D-121), the start of the current turn (`turn`: its battle turn, 0 before the first), and
// the CHARACTER models each side has lost during the battle (indexed by side_index of the side that lost them).
struct TurnHistory {
    int turn = 0;
    TurnStart start;
    std::vector<DestroyedUnit> destroyed_units;
    std::vector<DestroyedModel> destroyed_models;
    std::vector<LeftBattlefield> left_battlefield;
    std::vector<CompletedAction> actions_completed;
    std::array<int, 2> character_models_destroyed{};
    friend bool operator==(const TurnHistory&, const TurnHistory&) = default;
};

struct MissionState {
    std::vector<MissionTag> tags;
    std::vector<OperationMarker> markers;
    TurnHistory history;
    friend bool operator==(const MissionState&, const MissionState&) = default;
};

}  // namespace wh40k::core
