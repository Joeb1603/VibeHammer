#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include <optional>

#include "core/dice/dice.hpp"
#include "core/geometry/primitives.hpp"
#include "core/model/unit.hpp"
#include "core/state/battlefield.hpp"
#include "core/state/decision.hpp"
#include "core/state/deployment_map.hpp"
#include "core/state/flow.hpp"
#include "core/state/mission.hpp"
#include "core/state/securing.hpp"
#include "core/state/surging.hpp"
#include "core/state/stratagems.hpp"
#include "core/state/terrain.hpp"
#include "core/state/unit_actions.hpp"
#include "core/types/ids.hpp"
#include "core/state/army_rules.hpp"
#include "core/state/rule_uses.hpp"
#include "core/state/shared.hpp"
#include "core/state/state_memos.hpp"

namespace wh40k::core {

// A deployment zone along one battlefield edge, `depth_mm` deep, spanning the full edge.
struct DeploymentZone {
    BattlefieldEdge edge = BattlefieldEdge::South;
    float depth_mm = 0.0f;
    friend bool operator==(const DeploymentZone&, const DeploymentZone&) = default;
};

[[nodiscard]] Rect zone_rect(const Battlefield& field, const DeploymentZone& zone);

// How the game is decided when no side is wiped out (scenario "result"). D-007: a draw after the last battle round.
// D-076 (M67, amends D-007): the side that destroyed more points wins (core/state/points_destroyed.hpp).
// D-084 (M86, amends D-076): the objective mission: the most victory points wins, then points destroyed
// (core/state/objectives.hpp).
enum class ResultRule : std::uint8_t { D007Draw, PointsDestroyed, Mission };

struct SideInfo {
    std::string name;
    // A full-width strip along one edge (D-008). M118 (D-120): absent on a deployment map (GameState::deployment_map
    // holds the zones then); JSON "deployment_zone", omitted when absent, so every older file is unchanged. Read a
    // side's zone through zone_of (core/state/battlefield_roles.hpp), never this field alone.
    std::optional<DeploymentZone> deployment_zone;
    friend bool operator==(const SideInfo&, const SideInfo&) = default;
};

// M111 (D-113): 18.01 / 18.02: a unit embarked within a TRANSPORT model: not on the battlefield (app 01.02.04), held
// beside its transport's id. The transport is on the battlefield, waiting to be set up (D-081) or in strategic reserves
// (D-112). The unit's models keep the positions they had (meaningless while it is embarked).
struct EmbarkedUnit {
    UnitId transport;
    Unit unit;
    friend bool operator==(const EmbarkedUnit&, const EmbarkedUnit&) = default;
};

// The full game state: a plain, copyable, comparable, JSON-serializable value.
// M168b (D-175): a marker a rule placed (a circle of `diameter_mm` at `position`), its side's.
struct RuleMarker {
    Side side = Side::A;
    std::string name;
    Position position;
    float diameter_mm = 40.0f;
    // M174 (D-187, TK1): the unit whose marker it is (a place_marker step's "own": Teleport Homer). JSON omitted when
    // absent.
    std::optional<UnitId> unit{};
    friend bool operator==(const RuleMarker&, const RuleMarker&) = default;
};

struct GameState {
    std::string scenario_name;
    Battlefield battlefield;
    int battle_rounds = 5;
    Side first_turn = Side::A;
    std::array<SideInfo, 2> sides;  // indexed by side_index(Side)
    std::vector<Unit> units;        // ordered by UnitId
    // D-081 (M74): the units not yet set up (a deployment by hand), ordered by UnitId. They are not on the battlefield
    // and not in `units`, so no query sees them; setting one up moves it into `units` at its id position. Non-empty
    // only in Stage::NotStarted and Stage::Deploy. JSON "undeployed", omitted when empty.
    std::vector<Unit> undeployed;
    // M110 (D-112): the units in strategic reserves (20.01), ordered by UnitId. Not on the battlefield (app 01.02.04)
    // and not in `units`, so no query sees them; an ingress move (20.04) or 24.31's set-up moves one into `units` at its
    // id position, and at the end of battle round 3 (20.03) every one left goes there destroyed. JSON "reserves",
    // omitted when empty, so every older file loads and saves unchanged.
    std::vector<Unit> reserves;
    // M111 (D-113): the units embarked within a TRANSPORT (18.01, 18.02), ordered by UnitId. Not on the battlefield (app
    // 01.02.04) and not in `units`, so no query sees them; a disembark move (18.04) or an emergency disembark (18.05) sets
    // one up and moves it into `units` at its id position. JSON "embarked", omitted when empty, so every older file loads
    // and saves unchanged.
    std::vector<EmbarkedUnit> embarked;
    DiceState dice;                 // production PRNG (SeededDice) seed and position
    std::array<int, 2> command_points{};  // indexed by side_index; 08.02 (D-023: both start at 0)
    // D-096 (M95): each side's record of the stratagems it has used (15.01), indexed by side_index. JSON "stratagems",
    // omitted while both are empty, so every older file loads and saves unchanged.
    std::array<StratagemRecord, 2> stratagems{};
    FlowState flow;                 // where the game is (07-12) and what is in progress
    std::optional<PendingDecision> pending;  // whose input the engine waits for; nullopt when not
                                             // started or over
    std::optional<GameResult> result;        // set when the game ends (D-007)
    // D-076: how the game is decided after the last battle round. JSON "result_rule", omitted at the default (D-007),
    // so every older file loads and saves unchanged. With PointsDestroyed every unit has points (Unit::points).
    ResultRule result_rule = ResultRule::D007Draw;
    // D-084 (M86): the objective mission (objective areas, their control and the VP scored), present exactly when
    // result_rule is Mission. JSON "mission", omitted when absent, so every older file is unchanged.
    std::optional<Mission> mission;
    // D-087 (M88): the terrain areas (13.01) and their features, in file order. JSON "terrain", omitted when empty, so
    // every older file loads and saves unchanged. Fixed for the game.
    std::vector<TerrainArea> terrain;
    // M108 (D-110): the actions (16.01) the players' units can perform, in file order (a scenario's "actions" block; no
    // shipped scenario has one). JSON "actions", omitted when empty, so every older file loads and saves unchanged.
    // Fixed for the game.
    std::vector<ActionDefinition> actions;
    // M108 (D-110): each side's starts and completions of them, indexed by side_index. JSON "action_records", omitted
    // while both are empty.
    std::array<ActionRecord, 2> action_records{};
    // M109 (D-111): the rules that secure objectives (14.03), in file order (a scenario's "secure_rules" block; no
    // shipped scenario has one). JSON "secure_rules", omitted when empty, so every older file loads and saves unchanged.
    // Fixed for the game; only with a mission.
    std::vector<SecureRule> secure_rules;
    // M113 (D-115): the rules that allow a surge move (21.01), in file order (a scenario's "surge_rules" block; no shipped
    // scenario has one). JSON "surge_rules", omitted when empty, so every older file loads and saves unchanged. Fixed for
    // the game.
    std::vector<SurgeRule> surge_rules;
    // M118 (D-120): the deployment map (data/deployments/), whose Attacker's and Defender's zones, edges and territory
    // line replace the sides' strips (SideInfo::deployment_zone is then absent). JSON "deployment_map", omitted when
    // absent, so every older file loads and saves unchanged. Fixed for the game.
    std::optional<DeploymentMap> deployment_map;
    // M118 (D-120): the side that is the Attacker (the Tournament Companion's step 5); the other is the Defender.
    // Present exactly when there is a deployment map. JSON "attacker", omitted when absent.
    std::optional<Side> attacker;
    // M145 (D-147): the game's army rules (each side's rules inventory), present when the game turns army rules on (a
    // scenario's "army_rules"). JSON "army_rules", omitted when absent, so every older file loads and saves unchanged.
    // M146 (D-148): with the records it applies and their attachments; fixed for the game, so Shared: one immutable
    // value for every copy of the state (copying is a reference count), compared by value. A rule's mutable state
    // (M148's uses, selections, durations) goes in a plain field of its own, never here.
    Shared<ArmyRulesState> army_rules;
    // M147 (D-149): the uses of the records' limited effects (01.03.01: once per phase, turn, battle round or battle),
    // each ending with its scope. Mutable, so a plain field, never in `army_rules`. JSON "rule_uses", omitted when empty,
    // so every older file loads and saves unchanged.
    std::vector<RuleUse> rule_uses;
    // M148 (D-150): the triggered rules' persisting effects and selections (app 01.02.02), each until its lifetime ends.
    // Mutable, so a plain field. JSON "rule_effects", omitted when empty, so every older file reads and writes as before.
    std::vector<ActiveRuleEffect> rule_effects;
    // M202 (D-232, OR2): the Orders issued this battle round (Voice of Command's counts). JSON "orders_issued", omitted
    // when empty, so every older file reads and writes as before.
    std::vector<IssuedOrder> orders_issued;
    // M168b (D-175): the markers rules place on the battlefield (Surprise Assault's Tunnel Markers), in the order placed.
    // JSON "markers", omitted when empty, so every older file reads and writes as before.
    std::vector<RuleMarker> markers;
    // M214 (D-245): lines of sight and contact spots already worked out, which the bot attaches to its own copies of a
    // state. Never part of the state: operator== and the JSON ignore them, and the game's own state has none.
    StateMemos memos;

    // Compiled once, in game_state.cpp, instead of in every file that copies or compares a state (2026-12-26, D-290).
    GameState();
    GameState(const GameState&);
    GameState(GameState&&) noexcept;
    GameState& operator=(const GameState&);
    GameState& operator=(GameState&&) noexcept;
    ~GameState();

    [[nodiscard]] const SideInfo& side(Side s) const { return sides[side_index(s)]; }
    [[nodiscard]] const Unit* find_unit(UnitId id) const;
    [[nodiscard]] Unit* find_unit(UnitId id);

    bool operator==(const GameState&) const;  // a member: MSVC defaults no friend out of class (C2610)
};

}  // namespace wh40k::core
