#pragma once

// D-084 (M86): the objective mission's state. Objective areas (14.01, 14.02) with their controller and the victory
// points scored so far. Plain value types, held in GameState::mission (JSON "mission", omitted when there is none).
// The rules that use them are in core/state/objectives.hpp.

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/geometry/primitives.hpp"
#include "core/geometry/terrain_shape.hpp"
#include "core/state/mission_pack.hpp"
#include "core/state/mission_state.hpp"
#include "core/state/scoring.hpp"
#include "core/state/secondary.hpp"
#include "core/types/ids.hpp"

namespace wh40k::core {

// 14.01.01 (app-only, D-094, M93): an objective not within a terrain area is a flat circular marker, 40 mm across, and
// a model is within range of it while within 3" of it (measured to its closest part).
inline constexpr float kObjectiveMarkerDiameterMm = 40.0f;
inline constexpr float kObjectiveMarkerRangeMm = 3.0f * 25.4f;

// M118 (D-120): the mission pack's objective types (docs/gdmissions/layouts.md: "Home", "Centre" and "Expansion"
// icons). A home objective is the one within its player's deployment zone (home_objective,
// core/state/battlefield_roles.hpp). Unspecified for a mission that doesn't type them (D-084's inline blocks).
enum class ObjectiveKind : std::uint8_t { Unspecified, Home, Central, Expansion };

[[nodiscard]] std::string_view objective_kind_name(ObjectiveKind kind);  // also the JSON name: "home", ...
[[nodiscard]] std::optional<ObjectiveKind> objective_kind_from_name(std::string_view name);

// 14.01: a terrain objective with no terrain effects (no terrain yet, D-084): a circular area on the battlefield. D-094:
// or an objective marker (14.01.01), held as its range: a circle 40 mm + 2 x 3" across, so "within range" is the same
// test for both (any part of the base within the circle).
struct ObjectiveArea {
    std::string name;           // e.g. "Centre", "A home"
    Position centre;            // mm
    float diameter_mm = 0.0f;   // > 0; for a marker, its range circle (kObjectiveMarkerDiameterMm + 2 x 3")
    std::array<int, 2> vp{};    // D-084: the VP each side scores for controlling it, indexed by side_index
    // 14.02: the player controlling it (nullopt: neither). Determined at the end of each phase and turn.
    std::optional<Side> controller;
    // 14.03: the player whose army has secured it (nullopt: none). Nothing secures an objective yet (state only).
    std::optional<Side> secured_by;
    // D-094 (14.01.01): an objective marker, not a terrain or mission area. JSON "marker": true, omitted when false.
    bool marker = false;
    // M118 (D-120): home, central or expansion. JSON "kind", omitted when Unspecified.
    ObjectiveKind kind = ObjectiveKind::Unspecified;
    // M129 (D-131, 14.01): a terrain objective of any convex shape: its terrain area's polygon (a mission pack layout's
    // baseplate). Every rule measures the polygon; `centre` is its vertex mean and `diameter_mm` the circle round its
    // vertices about that centre (objective_from_polygon), for the labels and the bot's estimates. JSON "shape",
    // omitted for a circle, so every older file reads and writes as before.
    std::optional<TerrainShape> shape;
    friend bool operator==(const ObjectiveArea&, const ObjectiveArea&) = default;
};

// M129 (D-131): an objective whose area is the convex polygon `vertices` (mm, counter-clockwise): `shape` set, `centre`
// the vertex mean, `diameter_mm` twice the furthest vertex's distance from it.
[[nodiscard]] ObjectiveArea objective_from_polygon(std::string name, std::vector<Position> vertices);

// D-084: the mission. Every number comes from the scenario file's "mission" block.
struct Mission {
    // Each player scores in their own Command phase in battle rounds first_scoring_round .. battle_rounds.
    int first_scoring_round = 2;
    // Kill VP at the end of the battle: kill_vp per full kill_points points destroyed (D-076's exact tally).
    int kill_points = 50;
    int kill_vp = 1;
    std::vector<ObjectiveArea> objectives;
    std::array<int, 2> objective_vp{};  // the objective VP scored so far, indexed by side_index
    // M118 (D-120): the mission's name ("House mission"), from a mission file. JSON "name", omitted when empty.
    std::string name;
    // M119 (D-121): the cards' tags, operation markers and the turn history, kept only when the mission asks for it
    // ("mission_state": true). JSON "state", omitted when absent, so every older file reads and writes as before.
    std::optional<MissionState> state;
    // M121 (D-123): the mission cards each player scores (core/state/scoring.hpp), and the Tournament Companion's caps
    // per source of VP. JSON "cards" and "vp_caps", omitted when empty, so every older file reads and writes as before.
    std::vector<ScoringCard> cards;
    VpCaps vp_caps;
    // M122 (D-124): the card rules' selections owed in the current step, in order (JSON "selections_due", omitted when
    // empty; dropped when the step ends).
    std::vector<SelectionDue> selections_due;
    // M126 (D-128): a mission-pack game's force dispositions and layout (core/state/mission_pack.hpp). JSON "pack",
    // omitted when absent, so every older file reads and writes as before.
    std::optional<MissionPack> pack;
    // M127 (D-129): a mission-pack game's secondary missions: the deck, each player's hand and the dues of the current
    // step (core/state/secondary.hpp). JSON "secondaries", omitted when absent, so every older file is unchanged.
    std::optional<Secondaries> secondaries;
    friend bool operator==(const Mission&, const Mission&) = default;
};

}  // namespace wh40k::core
