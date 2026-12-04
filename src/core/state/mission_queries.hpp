#pragma once

// M119 (D-121): the read-only queries on the mission state (core/state/mission_state.hpp) that the cards' conditions are
// made of (M121 builds its vocabulary on them), and the state's checks. Without mission state every query answers
// "none".

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

#include "core/state/game_state.hpp"
#include "core/state/mission_state.hpp"

namespace wh40k::core {

// The battle turn: 1 for the first turn of battle round 1 ... 2 x battle_rounds; 0 before the battle (07.01, 07.02).
[[nodiscard]] int battle_turn(const GameState& state);

// The mission state, or nullptr when the game keeps none.
[[nodiscard]] const MissionState* mission_state(const GameState& state);
[[nodiscard]] MissionState* mission_state_mut(GameState& state);

// "This turn" or "the previous turn" (the turn before the current one, the opponent's).
enum class WhichTurn : std::uint8_t { This, Previous };
[[nodiscard]] int turn_number(const GameState& state, WhichTurn which);

// ---- Tags ----

// The tag `name` on `subject` owned by `owner` (any owner when absent), or nullptr.
[[nodiscard]] const MissionTag* find_tag(const GameState& state, std::string_view name, const MissionSubject& subject,
                                         std::optional<Side> owner = std::nullopt);
[[nodiscard]] bool has_tag(const GameState& state, std::string_view name, const MissionSubject& subject,
                           std::optional<Side> owner = std::nullopt);
// Every tag `name` (by `owner` and on subjects of `kind` when given), in store order; `this_turn`: only those made (or
// re-dated) this turn ("cleansed this turn", "trapped this turn").
[[nodiscard]] std::vector<const MissionTag*> tags_named(const GameState& state, std::string_view name,
                                                        std::optional<Side> owner = std::nullopt,
                                                        std::optional<SubjectKind> kind = std::nullopt,
                                                        bool this_turn = false);

// ---- Operation markers ----

// 14.01 with the terrain areas linked to objectives (TerrainArea::objective): the terrain area that is this objective,
// and the objective this terrain area is.
[[nodiscard]] std::optional<std::size_t> area_of_objective(const GameState& state, std::size_t objective);
[[nodiscard]] std::optional<std::size_t> objective_of_area(const GameState& state, std::size_t area);

// The number of operation markers on the battlefield (`owner`'s, or everyone's).
[[nodiscard]] int markers_on_battlefield(const GameState& state, std::optional<Side> owner = std::nullopt);
// The indices of the markers within range of the objective: attached to it, or to the terrain area that is it (own
// decision, D-121).
[[nodiscard]] std::vector<std::size_t> markers_within_range_of(const GameState& state, std::size_t objective,
                                                               std::optional<Side> owner = std::nullopt);
// The indices of the markers within the terrain area: attached to it, or to the objective that is it; a marker on an
// objective that is no terrain area (a 40 mm marker, 14.01.01) is within no area (own decision, D-121).
[[nodiscard]] std::vector<std::size_t> markers_within_area(const GameState& state, std::size_t area,
                                                           std::optional<Side> owner = std::nullopt);

// ---- Where units are ----

// 14.01: the indices of the objectives the unit is within range of (a model of it within range); D-009: of the terrain
// areas it is within (a model of it within). Empty without a mission / terrain.
[[nodiscard]] std::vector<std::size_t> objectives_in_range(const GameState& state, const Unit& unit);
[[nodiscard]] std::vector<std::size_t> terrain_areas_within(const GameState& state, const Unit& unit);

// ---- The turn history ----

// 14.02: the objective's controller at the start of the current turn (none: neither player, or no history).
[[nodiscard]] std::optional<Side> controlled_at_start_of_turn(const GameState& state, std::size_t objective);
// The unit's place at the start of the current turn, or nullptr (not on the battlefield, or within range of no
// objective and within no terrain area).
[[nodiscard]] const UnitTurnStart* turn_start_of(const GameState& state, UnitId unit);
// Whether the unit started the turn within range of the objective (any objective when absent).
[[nodiscard]] bool started_turn_within_range(const GameState& state, UnitId unit,
                                             std::optional<std::size_t> objective = std::nullopt);

// The units of `side` destroyed in that turn, in the order they were destroyed.
[[nodiscard]] std::vector<const DestroyedUnit*> units_destroyed(const GameState& state, Side side, WhichTurn which);
// The models of `side` destroyed in that turn.
[[nodiscard]] std::vector<const DestroyedModel*> models_destroyed(const GameState& state, Side side, WhichTurn which);
// The units of `side` that left the battlefield in that turn (destroyed, embarked or removed).
[[nodiscard]] std::vector<const LeftBattlefield*> units_left_battlefield(const GameState& state, Side side,
                                                                        WhichTurn which);
// The units of `side` that completed the action (an index into GameState::actions) in that turn.
[[nodiscard]] std::vector<UnitId> units_completed_action(const GameState& state, Side side, std::size_t action,
                                                         WhichTurn which);
// The units of `side` that destroyed one or more enemy units in that turn (Consecrate, Punishment), in unit order.
[[nodiscard]] std::vector<UnitId> units_that_destroyed(const GameState& state, Side side, WhichTurn which);
// The CHARACTER models `side` has lost during the battle.
[[nodiscard]] int character_models_destroyed(const GameState& state, Side side);

// D-121: refuses (DataError, naming `where`) a mission state with a bad tag (no name, a subject or `about` out of range
// or naming no unit, a repeated (name, subject, owner)), a bad marker (on a unit, out of range), a bad history (turns
// out of 0 .. 2 x battle rounds, records newer than the current turn, objectives or areas out of range, units that
// don't exist, a control list that isn't one per objective). Called once the units, mission and terrain are read.
void check_mission_state_data(const GameState& state, std::string_view where);

}  // namespace wh40k::core
