#pragma once

// M110 (D-112): strategic reserves (20). The units in reserves are in GameState::reserves (not on the battlefield, app
// 01.02.04, so not in `units`); an ingress move (20.04) sets one up on the battlefield (action::DeployUnit answering
// the Move Units step from battle round 2, or 15.07 Rapid Ingress's IngressMove), 24.31 Scouts sets one up wholly within
// its zone in the Resolve Pre-battle Abilities step, and at the end of battle round 3 the others are destroyed (20.03).
// Read-only queries for the engine, the client logic and the bots. Deterministic: functions of the state only. The
// set-up's rules themselves are set_up_problem_details' (core/state/deployment.hpp), which reads where the unit is.

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "core/engine/actions.hpp"
#include "core/geometry/pose.hpp"
#include "core/geometry/units.hpp"
#include "core/state/game_state.hpp"
#include "core/types/ids.hpp"

namespace wh40k::core {

// 20.04: "SET-UP DISTANCE: 6"" and "more than 8" horizontally from all enemy units" (24.09's 8" too).
inline constexpr float kIngressEdgeMm = 6.0f * MM_PER_INCH;
inline constexpr float kIngressKeepAwayMm = 8.0f * MM_PER_INCH;
// 20.03: "they can only do so from the second battle round onwards"; "At the end of the third battle round ... are
// destroyed". 20.04: "Before the Third Battle Round: ... no models can be set up within your opponent's deployment zone."
inline constexpr int kFirstIngressRound = 2;
inline constexpr int kReservesDestroyedRound = 3;

// The unit with this id in strategic reserves, or nullptr.
[[nodiscard]] const Unit* find_in_reserves(const GameState& state, UnitId id);

// 20.01: the combined points of `side`'s units in strategic reserves (an attached unit's whole points, D-109).
[[nodiscard]] int reserves_points(const GameState& state, Side side);

// 20.04 Before the Third Battle Round: the opponent's deployment zone is closed to an ingress move now (battle round 0
// to 2: before the battle the rule is not met, but the bound holds for a proposal made then).
[[nodiscard]] bool ingress_bars_enemy_zone(const GameState& state);

// M160 (D-166, R2): how `unit` in strategic reserves can arrive now. 20.03: from the second battle round; a record's
// "set_up" permission: from the first (a unit that started the battle in Reserves), or only by 24.09 Deep Strike, or
// the battle round treated as one higher for its set-up (both 20.03's round and 20.04's "Before the Third Battle
// Round"); and Deep Strike's set-up more than `deep_strike_keep_away_mm` from every enemy unit (24.09's 8", or a
// record's smaller N"). Without records in play: 20.03 and 20.04 as before.
struct ArrivalRules {
    bool open = false;               // it can make an ingress move now
    bool deep_strike_only = false;   // only by a Deep Strike permission (before 20.03's round)
    bool enemy_zone_barred = true;   // 20.04's "Before the Third Battle Round", at the round its set-up reads
    float deep_strike_keep_away_mm = kIngressKeepAwayMm;
    // M204 (D-234, RS1): a permission's ingress area: wholly within `edge_mm` of a battlefield edge (20.04's 6", or a
    // record's larger N") and more than `keep_away_mm` from every enemy unit (20.04's 8", or its "more_than_in").
    float edge_mm = kIngressEdgeMm;
    float keep_away_mm = kIngressKeepAwayMm;
    std::optional<std::uint32_t> record;  // the permission that opened it before 20.03's round
    // M168b (D-175): a marker permission's other area (Surprise Assault's Tunnel Markers, in its player's Movement
    // phase): wholly within `marker_mm` of one of these markers and more than `marker_keep_away_mm` from every enemy
    // model, instead of 20.04's area. Empty without one.
    std::vector<BasePose> markers;
    float marker_mm = 0.0f;
    float marker_keep_away_mm = 0.0f;
    std::optional<std::uint32_t> marker_record;
    // M181b (D-199, F2): a "must" permission in force in its player's Movement phase (Acrobatic Escape): the unit can't
    // stay in Strategic Reserves while it can be set up; the record that says so.
    std::optional<std::uint32_t> must;
};
[[nodiscard]] ArrivalRules arrival_rules(const GameState& state, const Unit& unit);

// The 20.04 set-up of `a` (a unit in reserves) is legal only by 24.09 Deep Strike: with the plain ingress rules a model
// would stand outside the 6" of the battlefield edges or within the opponent's zone before battle round 3. False for a
// set-up that is legal without it (or one that isn't legal at all).
[[nodiscard]] bool ingress_needs_deep_strike(const GameState& state, const action::DeployUnit& a);

// D-112: the engine's set-up for a unit in strategic reserves, or nullopt when it finds no legal spot: its formation
// (D-081's ranks, the fewest coherent first, gap 0, facing 0) at the legal spot closest to `anchor` (the formation's
// centre), on a 1/2" grid. Where it may stand is where the unit is set up now: in the Resolve Pre-battle Abilities step
// wholly within its deployment zone (24.31), otherwise by 20.04's ingress rules (24.09 Deep Strike: anywhere more than
// 8" from the enemy). Always legal (set_up_problems is empty for it). M169 (D-176): also a unit a rule is setting up
// (the SetUpByRule decision, D-175), in the area its rule gives (as propose_set_up's, towards `anchor`).
[[nodiscard]] std::optional<action::DeployUnit> propose_set_up_near(const GameState& state, UnitId unit,
                                                                    const Position& anchor);
// The anchor of the engine's own proposal: the middle of the battlefield edge of the unit's deployment zone.
[[nodiscard]] Position reserves_anchor(const GameState& state, Side side);

// D-112: what an ingress move of `unit` (in strategic reserves) may do, for the client's drawing and the bots
// (set_up_problems is the rule): set up wholly on the battlefield, every model more than `keep_away_mm` from each of
// `enemy_models`; without Deep Strike also wholly within `edge_mm` of the battlefield edges and, while
// `enemy_zone_barred`, not within `enemy_zone`. nullopt for a unit not in reserves.
struct IngressArea {
    Side side = Side::A;
    Rect field;
    float edge_mm = 0.0f;
    float keep_away_mm = 0.0f;
    bool deep_strike = false;
    bool enemy_zone_barred = false;
    Rect enemy_zone;
    std::vector<PosedModel> enemy_models;
    // M118 (D-120): on a deployment map the enemy zone is of any shape and enemy_zone is its bounds.
    bool map = false;
    friend bool operator==(const IngressArea&, const IngressArea&) = default;
};
[[nodiscard]] std::optional<IngressArea> ingress_area(const GameState& state, UnitId unit);

}  // namespace wh40k::core
