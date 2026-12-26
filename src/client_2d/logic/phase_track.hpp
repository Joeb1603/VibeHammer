#pragma once

// What the phase bar shows (D-028): the battle round, whose turn it is, where the turn is in the phase
// sequence, the current step, and who the game is waiting for. Display only (D-024).

#include <array>
#include <optional>
#include <string>
#include <vector>

#include "core/geometry/terrain_shape.hpp"
#include "core/state/game_state.hpp"

namespace wh40k::client {

// The five phases of a turn, in order (07.02).
inline constexpr std::array<core::Phase, 5> kTurnPhases{core::Phase::Command, core::Phase::Movement,
                                                        core::Phase::Shooting, core::Phase::Charge,
                                                        core::Phase::Fight};

struct PhaseTrack {
    int round = 0;
    int rounds = 0;
    std::optional<core::Side> turn;           // none before the battle and after it ends
    std::optional<std::size_t> phase_index;   // into kTurnPhases; none between turns
    std::string step;                         // e.g. "Move Units (09.02)"
    std::optional<core::Side> waiting_for;    // the deciding side, when it is not the turn side
    std::optional<std::string> result;        // the game is over
    bool deploying = false;                   // D-081: the armies are being set up, before battle round 1
    bool pre_battle = false;                  // D-108: the Resolve Pre-battle Abilities step, before battle round 1
    bool before_battle = false;               // D-281: the mission pack's roll-offs and secondaries, before deployment
};

// The phase bar's first words: "Battle round 2 of 5", "Deployment (before battle round 1 of 5)" (D-081), "Resolve
// Pre-battle Abilities (before battle round 1 of 5)" (D-108).
[[nodiscard]] std::string round_text(const PhaseTrack& t);

[[nodiscard]] PhaseTrack phase_track(const core::GameState& state);

// D-038: the victory pop-up: "Side A (Space Marines) wins!" or "Draw", and the engine's rule-cited reason.
// D-076 (M67): with the points tiebreak, also both sides' points destroyed (the result's totals, or for a wipe-out the
// totals at the end): "Points destroyed: Side A (Chaos Space Marines) 412.5, Side B (Tyranids) 380".
struct GameOverText {
    std::string title;
    std::string reason;
    std::optional<core::Side> winner;  // nullopt: a draw
    std::optional<std::string> points;  // D-076 (and D-084); nullopt when the scenario doesn't decide on points
    // D-084 (M86): with the objective mission, both sides' VP: "Victory points: Side A (Chaos Space Marines) 23 (18
    // objectives + 5 kills), Side B (Tyranids) 19 (15 objectives + 4 kills)".
    std::optional<std::string> vp;
};
[[nodiscard]] std::optional<GameOverText> game_over_text(const core::GameState& state);

// D-076 (M67): the points each side has destroyed so far, for the Game panel ("Points destroyed: Side A 120, Side B
// 55.5"); nullopt when the scenario doesn't use the points tiebreak (nothing is shown then).
[[nodiscard]] std::optional<std::string> points_destroyed_text(const core::GameState& state);

// D-084 (M86): with the objective mission, both sides' VP so far, with the kill VP the points destroyed would give if
// the battle ended now: "Victory points: Side A 9 (7 + 2 kills), Side B 2 (2 + 0 kills)". nullopt without a mission.
[[nodiscard]] std::optional<std::string> victory_points_text(const core::GameState& state);

// Look A's top bar (D-190): both sides' VP so far (Side A's first), as victory_points_text counts them; nullopt
// without a mission.
[[nodiscard]] std::optional<std::array<int, 2>> victory_point_totals(const core::GameState& state);

// D-084 (M86): an objective area as the board draws it: where, how big, its controller's colour (none: neutral), and
// its label, "Centre 5/5" (the VP for Side A / Side B).
struct ObjectiveMark {
    core::Position centre;               // mm
    float radius_mm = 0.0f;
    std::optional<core::Side> controller;
    bool secured = false;                // 14.03
    bool consolidating = false;          // M90 (D-091): the objective of the Objective Consolidation in progress
    float marker_radius_mm = 0.0f;       // M93 (D-094): an objective marker's own radius (20 mm); 0 for an area
    std::string label;                   // M109 (D-111): "Centre 1/1 secured" while secured
    // Look A (D-190): the parts the board's plate draws ("CENTRE · HELD 10 : 0"): the objective's name, and each side's
    // level of control on it (14.02, Side A's first) on the mission pack, or its VP for each side elsewhere.
    std::string name;
    std::array<int, 2> numbers{0, 0};
    core::ObjectiveKind kind = core::ObjectiveKind::Unspecified;  // M118 (D-120): home, central or expansion
    std::optional<core::Side> home_of;   // M118 (D-120): the side whose home objective it is (core::home_objective)
    // M129 (D-131): a terrain objective's polygon (mm), drawn in place of the circle (`centre` and `radius_mm` stay the
    // circle round it, for the label).
    std::optional<core::TerrainShape> shape;
};
[[nodiscard]] std::vector<ObjectiveMark> objective_marks(const core::GameState& state);

// M109 (D-111): the hover text over `p` (mm): one line per objective `p` is within range of, "Centre: Side A controls
// it, secured (14.03)" / "Centre: not controlled". Empty without a mission or when `p` is near no objective.
[[nodiscard]] std::vector<std::string> objective_tooltip(const core::GameState& state, const core::Position& p);

// M109 (D-111): the Game panel's line naming the secured objectives, "Secured: Centre (Side A), B home (Side B)";
// nullopt while none is.
[[nodiscard]] std::optional<std::string> secured_objectives_text(const core::GameState& state);

// M109 (D-111): the unit's rules that secure objectives, for its hover box: "Secures objectives: Test Hold (at the end
// of your Movement phase, 14.03)"; nullopt when it has none.
[[nodiscard]] std::optional<std::string> secure_rules_text(const core::GameState& state, const core::Unit& unit);

// "MoveUnits" -> "Move Units".
[[nodiscard]] std::string spaced(std::string_view camel_case);

// D-181 (item 5): the notice at the start of one of the opponent's phases: what happens in it and what the player may
// be asked to roll or decide. `opponent` is the side whose turn it is (the bot). nullopt outside a battle round's
// phases.
struct PhaseNotice {
    std::string title;  // "Chaos Space Marines: Shooting phase"
    std::string body;
    friend bool operator==(const PhaseNotice&, const PhaseNotice&) = default;
};
[[nodiscard]] std::optional<PhaseNotice> phase_notice(const core::GameState& state, core::Side opponent);

// D-181 (item 9): the end-of-battle-round summary. A snapshot at the start of a battle round (its VP and its units by
// side), and what changed by its end: VP scored, units lost (by name) and objectives controlled now, per side.
struct RoundSnapshot {
    int battle_round = 0;
    std::array<int, 2> vp{};
    std::array<std::vector<std::pair<core::UnitId, std::string>>, 2> units{};  // every unit of the side not destroyed
    friend bool operator==(const RoundSnapshot&, const RoundSnapshot&) = default;
};
[[nodiscard]] RoundSnapshot round_snapshot(const core::GameState& state);

struct RoundSummary {
    int battle_round = 0;
    std::array<int, 2> vp_scored{};
    std::array<int, 2> vp_total{};
    std::array<std::vector<std::string>, 2> units_lost{};
    std::array<std::vector<std::string>, 2> objectives_held{};
    bool has_vp = false;  // the game keeps VP (a mission)
    friend bool operator==(const RoundSummary&, const RoundSummary&) = default;
};
// `next_round_vp`: VP already scored in the battle round after start's (the action that ended the round can go on
// into the next round's Command phase, which scores), kept out of this summary: vp_since_round_started.
[[nodiscard]] RoundSummary round_summary(const RoundSnapshot& start, const core::GameState& now,
                                         std::array<int, 2> next_round_vp = {});

struct LogEntry;
// The VP each side scored after battle round `round` started, read from the session's log (VictoryPointsScored and
// MissionVpScored after that round's BattleRoundStarted); zero when the log doesn't show the round starting.
[[nodiscard]] std::array<int, 2> vp_since_round_started(const std::vector<LogEntry>& log, int round);

}  // namespace wh40k::client
