#pragma once

// D-081 (M74): deployment by hand. The units not yet set up are in GameState::undeployed (not on the battlefield, so
// not in `units`); during Stage::Deploy the sides alternate setting one up (DeployUnits, answered by DeployUnit or, when
// the engine finds no legal spot, CannotSetUp). Read-only queries for the engine, the client logic (the placement
// editor, M76) and the bots. Deterministic: functions of the state only.

#include <optional>
#include <string>
#include <vector>

#include "core/engine/actions.hpp"
#include "core/geometry/pose.hpp"
#include "core/state/game_state.hpp"
#include "core/types/ids.hpp"

namespace wh40k::core {

// The unit with this id waiting to be set up, or nullptr.
[[nodiscard]] const Unit* find_undeployed(const GameState& state, UnitId id);

// D-081: the side that sets up its next unit. The side taking the second turn first; the sides alternate while both
// have units left (the one that has handled no more units than the other goes, S before F on a tie); then the side with
// units left sets up the rest. A unit handled is one in `units` (set up, or not set up and destroyed), so a unit that
// can't be set up uses its side's turn. nullopt when no unit is waiting to be set up. M126 (D-128): in a mission-pack
// game the Defender first, and a TITANIC unit set up counts as two turns (the Companion's step 8).
[[nodiscard]] std::optional<Side> side_to_deploy(const GameState& state);

// D-081 / 03.02: why `side` can't set up `a.unit` with `a.models`; empty when it can. Every reason is rule-cited, and
// every problem found is listed. In order: the unit is `side`'s and waiting to be set up; each of its models is placed
// exactly once, at a finite position with z 0, with a finite facing (0 for a round base, D-074); each base is wholly on
// the battlefield (03.02) and wholly within its side's deployment zone (D-009); no model is on another, in the unit or
// already on the battlefield (03.01 Ending a Move, D-064); M88 (D-087): no model is on a Light or Dense terrain
// feature; the unit is in coherency (03.03); it is unengaged (03.02, 03.04). Units not yet set up are not on the
// battlefield and are ignored.
[[nodiscard]] std::vector<std::string> set_up_problems(const GameState& state, Side side, const action::DeployUnit& a);

// M76 (D-082 part 2): one of set_up_problems' reasons with the models of the unit being set up that cause it, for the
// client's placement editor, which marks them (D-024: which models are at fault comes from core too). `models` is
// empty for a reason about the unit as a whole (it isn't `side`'s to set up, or a model placed isn't one of its own).
// An engagement reason (03.04) names the first pair found, as before, and lists every placed model within 2" of that
// enemy unit; two models of the unit on each other list both.
struct SetUpProblem {
    std::string reason;
    std::vector<ModelId> models;
    friend bool operator==(const SetUpProblem&, const SetUpProblem&) = default;
};

// set_up_problems with the models at fault: the same reasons, in the same order.
[[nodiscard]] std::vector<SetUpProblem> set_up_problem_details(const GameState& state, Side side,
                                                               const action::DeployUnit& a);

// D-081: why `side` can't declare `unit` as not set up (CannotSetUp); empty when it can: the unit is `side`'s, waiting
// to be set up, and propose_set_up finds no legal spot for it.
[[nodiscard]] std::vector<std::string> cannot_set_up_problems(const GameState& state, Side side, UnitId unit);

// D-081: the engine's placement for a unit waiting to be set up, or nullopt when it finds no legal spot ("no legal spot
// left": then the unit may be declared not set up). Always a legal DeployUnit (set_up_problems is empty for it).
//   1. The unit's slot in the auto-layout (D-079 part 2: layout_zone over the bases of its side's units in id order, set
//      up or not, units destroyed left out), if that is legal now. For a custom battle these are exactly the positions
//      Auto-place gives.
//   2. Otherwise the first legal spot of a scan: ranks from the fewest that make the formation coherent and fit the
//      zone upward (gap 0, facing 0); the depth behind the zone's front line from 0 in 1/4" steps; the formation's
//      centre from the battlefield's middle outward in 1/4" steps, west before east.
// Ovals are proposed at facing 0 only. North and south zones only (no proposal otherwise). M118 (D-120): on a
// deployment map there are no slots; the scan runs in the zone's own frame (ranks parallel to its battlefield edge,
// ovals at facing 90 for an east or west edge), from the front of the zone's box backwards, centre-out along the edge.
// M106 (D-108): for a unit with 24.20 Infiltrators the scan goes on past the zone's front line (the depth from the
// front, towards the opponent, in 1/4" steps while the formation's front is on the battlefield), so "no legal spot"
// means none there either.
[[nodiscard]] std::optional<action::DeployUnit> propose_set_up(const GameState& state, UnitId unit);

// D-081: propose_set_up for every unit of `side` waiting to be set up, in id order, sharing one auto-layout and one
// view of the battlefield (what legal_actions lists).
struct SetUpProposal {
    UnitId unit;
    std::optional<action::DeployUnit> action;  // nullopt: no legal spot (CannotSetUp)
    friend bool operator==(const SetUpProposal&, const SetUpProposal&) = default;
};
[[nodiscard]] std::vector<SetUpProposal> deployment_proposals(const GameState& state, Side side);

// M106 (D-108): 24.20 Infiltrators: for a unit waiting to be set up whose every model has the ability, where it may also
// be set up: anywhere on the battlefield with every model more than `keep_away_mm` (8") from `enemy_zone` and from every
// one of `enemy_models` (those on the battlefield now), as well as wholly within `own_zone` as any unit. For the
// client's drawing and the bots; set_up_problems is the rule. nullopt for any other unit.
struct InfiltratorsArea {
    Side side = Side::A;
    Rect own_zone;
    Rect enemy_zone;
    float keep_away_mm = 0.0f;
    std::vector<PosedModel> enemy_models;
    // M118 (D-120): on a deployment map the zones are of any shape and own_zone / enemy_zone are their bounds.
    bool map = false;
    friend bool operator==(const InfiltratorsArea&, const InfiltratorsArea&) = default;
};
[[nodiscard]] std::optional<InfiltratorsArea> infiltrators_area(const GameState& state, UnitId unit);

// M149 (D-151): app 01.02.03: why destroyed model `model` (at its position and facing) can't be set up as it returns
// to `unit` (or revives, app 02.02.04), or nullopt: wholly on the battlefield, not on another model or a Light or Dense
// feature (03.01, D-087), engaged only with enemy units already engaged with the unit, and in coherency (03.03) with
// `partners` (the unit's models that started the phase on the battlefield).
[[nodiscard]] std::optional<std::string> returned_model_problem(const GameState& state, UnitId unit, const Model& model,
                                                                const std::vector<ModelId>& partners);
// M168b (D-175): the same checks for a model a rule sets back up or adds (Chirurgeon, Split), in coherency with the
// unit's models on the battlefield now; its unit may have none left (a destroyed unit's last model set back up).
[[nodiscard]] std::optional<std::string> set_back_up_problem(const GameState& state, UnitId unit, const Model& model);
// Positions where it can be set up (at most `cap`; a scan around each partner): the answers the engine lists.
[[nodiscard]] std::vector<Position> returned_model_positions(const GameState& state, UnitId unit, const Model& model,
                                                             const std::vector<ModelId>& partners, std::size_t cap);

}  // namespace wh40k::core
