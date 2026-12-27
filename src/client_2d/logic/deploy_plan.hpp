#pragma once

// M76 (D-082 part 2): placing a unit by hand in the deployment step (D-081). A DeployPlan is the placement in progress
// for one unit of the deploying side: where each of its models would stand and which way an oval faces. It changes
// nothing in the game: the board drags it, and "Place" submits its action() through GameSession, which validates it
// (D-024). There is no rules logic here: whether it can be set up, and which models are at fault, come from core
// (set_up_problem_details, the same check as the engine's validation); the starting spot is core's proposal.
// Deterministic value types; no raylib or ImGui.

#include <optional>
#include <string>
#include <vector>

#include "core/engine/actions.hpp"
#include "core/geometry/pose.hpp"
#include "core/state/deployment.hpp"
#include "core/state/game_state.hpp"
#include "overlay_plan.hpp"

namespace wh40k::client {

class DeployPlan {
public:
    struct Placed {
        core::ModelId model;
        core::Base base;
        core::Position position;
        float facing_deg = 0.0f;  // an oval's footprint facing, in (-90, 90] (D-074); always 0 for a round base
        [[nodiscard]] core::BasePose pose() const { return core::BasePose{position, base, facing_deg}; }
        friend bool operator==(const Placed&, const Placed&) = default;
    };

    // Starts placing `unit`, which must be waiting to be set up or (M110, D-112) in strategic reserves (nullopt otherwise):
    // at core's proposal
    // (propose_set_up, Auto-place's spot), or, when core finds no legal spot (CannotSetUp is offered), the unit's
    // formation at the middle of its zone's front line (the fewest coherent ranks, gap 0, facing 0, as the auto-layout
    // measures it), which core refuses: the player may still find a spot by hand (D-081).
    [[nodiscard]] static std::optional<DeployPlan> start(const core::GameState& state, core::UnitId unit);
    // A placement given as an action (one Undo took back): nullopt unless the unit is waiting to be set up and the
    // action places each of its models exactly once.
    [[nodiscard]] static std::optional<DeployPlan> from_action(const core::GameState& state,
                                                               const core::action::DeployUnit& action);

    [[nodiscard]] core::UnitId unit() const noexcept { return unit_; }
    [[nodiscard]] core::Side side() const noexcept { return side_; }
    // Whether it started at core's proposal (false: core found no legal spot for the unit).
    [[nodiscard]] bool from_proposal() const noexcept { return from_proposal_; }
    // The unit's models, in its model order.
    [[nodiscard]] const std::vector<Placed>& models() const noexcept { return models_; }
    [[nodiscard]] const Placed* find(core::ModelId model) const;
    // The mean of the models' positions: the "Move unit" handle, and the centre rotate_block turns round.
    [[nodiscard]] core::Position centre() const;

    // The whole block moves by (dx, dy) mm; its shape and facings are unchanged.
    void translate(float dx_mm, float dy_mm);
    // One model to `to` (z 0). False (nothing changes) if it isn't one of the unit's models.
    bool move_model(core::ModelId model, core::Position to);
    // Turns an oval by `deg` (counter-clockwise positive, D-074), its facing kept as the footprint's, modulo 180
    // (footprint_facing_deg). False (nothing changes) for a round base, which has no facing, or another unit's model.
    bool turn_model(core::ModelId model, float deg);
    // The whole block turns by `deg` round centre(): each position turns with it, and each oval's facing by `deg`
    // (round bases stay at 0).
    void rotate_block(float deg);
    // D-181 (item 2): the models set out again in `ranks` rows (1 or more; at most one per model) round centre(), in
    // model order, the front rank first (towards the battlefield's middle across the zone: +y for a zone in the south
    // half, -y in the north), each model a base's width plus `gap_mm` from the next in its rank and a base's depth plus
    // `gap_mm` from the next rank, ovals at facing 0. Nothing is checked: core judges the spot as for any drag.
    void arrange_in_ranks(int ranks, float gap_mm, bool front_is_north);
    // The same with the front facing away from the side's own battlefield edge (`home`): north or south as above, or east
    // or west (a zone on a short edge), ovals then at facing 90. The edge, not the way to the battlefield's centre: a unit
    // off to one side of its zone is as far from the centre sideways as forwards (D-190 part 37).
    void arrange_in_ranks(int ranks, float gap_mm, core::BattlefieldEdge home);
    // The `home` the ranks turn their back on (D-190 part 37): before the battle the side's own battlefield edge; in the
    // battle (an ingress move, 20.04; a disembark; a rule's set-up) the edge closest to the unit, which may be any of the
    // four, so that a unit arriving from the east or west edge stands along it.
    [[nodiscard]] core::BattlefieldEdge ranks_home(const core::GameState& state) const;

    // The model whose base (at its facing) holds `p`, if any; the last in model order when bases overlap.
    [[nodiscard]] std::optional<core::ModelId> model_at(const core::Position& p) const;

    // The DeployUnit that sets the unit up here (every model, in model order).
    [[nodiscard]] core::action::DeployUnit action() const;
    // Core's reasons it can't be set up here, with the models at fault; empty when it can (D-024: the engine's own
    // check, set_up_problem_details).
    [[nodiscard]] std::vector<core::SetUpProblem> problems(const core::GameState& state) const;

    friend bool operator==(const DeployPlan&, const DeployPlan&) = default;

private:
    // arrange_in_ranks: the front along x (east or west) or y, towards +x / +y or away from it.
    void arrange(int ranks, float gap_mm, bool along_x, bool front_positive);

    core::UnitId unit_;
    core::Side side_ = core::Side::A;
    bool from_proposal_ = false;
    std::vector<Placed> models_;
};

// The models named by any of `problems`, in first-mention order (each once): the ones drawn in red.
[[nodiscard]] std::vector<core::ModelId> models_at_fault(const std::vector<core::SetUpProblem>& problems);

// What the engine offers for one waiting unit in this decision (legal_actions, D-004): its proposal ("Auto-place this
// unit"), or, only when core finds no legal spot for it, CannotSetUp ("Can't be set up").
struct DeployChoices {
    std::optional<core::action::DeployUnit> auto_place;
    std::optional<core::action::CannotSetUp> cannot_set_up;
};
[[nodiscard]] DeployChoices deploy_choices(const std::vector<core::GameAction>& legal, core::UnitId unit);

// The lowest-id unit of `side` waiting to be set up (the default selection, as the bots pick, D-081), if any.
[[nodiscard]] std::optional<core::UnitId> first_undeployed(const core::GameState& state, core::Side side);

// M106 (D-108): what the board draws while a unit with 24.20 Infiltrators is placed by hand, from core's
// infiltrators_area (D-024: the rule is core's set_up_problems): `open`, the part of the battlefield more than 8" from
// the enemy's deployment zone (nullopt when that zone doesn't span the battlefield's width, as a north or south zone
// does), and a KeepAway ring of 8" round every enemy model on the battlefield. nullopt for a unit without the ability.
struct InfiltratorsView {
    std::optional<core::Rect> open;
    std::vector<Ring> rings;
    friend bool operator==(const InfiltratorsView&, const InfiltratorsView&) = default;
};
[[nodiscard]] std::optional<InfiltratorsView> infiltrators_view(const core::GameState& state, core::UnitId unit);

// M110 (D-112): what the board draws while a unit from strategic reserves is set up by hand by an ingress move, from
// core's ingress_area (D-024: the rule is core's set_up_problems): `open`, where its models may stand as far as the
// battlefield's edges and the opponent's zone go (the 6" strips along the edges, cut at the opponent's zone before
// battle round 3; the whole battlefield with 24.09 Deep Strike), and a KeepAway ring of 8" round every enemy model.
// nullopt for a unit not in reserves, and in the Resolve Pre-battle Abilities step (24.31: its own zone, as deployment).
struct IngressView {
    std::vector<core::Rect> open;
    std::vector<Ring> rings;
    bool deep_strike = false;
    friend bool operator==(const IngressView&, const IngressView&) = default;
};
[[nodiscard]] std::optional<IngressView> ingress_view(const core::GameState& state, core::UnitId unit);

// D-190 part 38: where that unit's models may stand, for the board to light up: every quarter inch of the battlefield
// ingress_view's `open` part holds that is not in the opponent's deployment zone while that is barred (of any shape) nor
// within 8" of an enemy model, as disjoint strips (a drawing only: core's check is the rule). Empty where ingress_view is
// nullopt.
[[nodiscard]] std::vector<core::Rect> arrival_area(const core::GameState& state, core::UnitId unit);

// M110 (D-112): `side`'s units in strategic reserves, in id order, each with its line: "Chaos Terminator Squad 3: 5
// models, 180 pts, Deep Strike". Empty when it has none.
struct ReserveLine {
    core::UnitId unit;
    std::string text;
    friend bool operator==(const ReserveLine&, const ReserveLine&) = default;
};
[[nodiscard]] std::vector<ReserveLine> reserves_lines(const core::GameState& state, core::Side side);
// D-190 part 38: the heading over those rows: "IN RESERVES UNTIL ROUND 2" while 20.03 keeps every one of them there, plain
// "IN RESERVES" from then on, or when a rule may bring one in sooner (a record's set-up permission, D-166).
[[nodiscard]] std::string reserves_heading(const core::GameState& state, core::Side side);
// M110 (D-112): when they arrive, for the panel: "Units in strategic reserves arrive by an ingress move from battle round
// 2 (20.03, 20.04); those not arrived by the end of battle round 3 are destroyed." with the battle round's part.
[[nodiscard]] std::string reserves_note(const core::GameState& state);

// M111 (D-113): what the board draws while a disembarking unit is set up by hand (core's disembark_area; the rule is
// set_up_problems): the circle its models must stay wholly within (the TRANSPORT model's, as it was for an emergency
// disembark, grown by 3" or 6"), whether some engagement is allowed (Combat, or an emergency with no unengaged set-up),
// and, after the TRANSPORT's ingress move, 8" round every enemy model. nullopt unless the unit is disembarking now.
struct DisembarkView {
    core::Position centre;
    float radius_mm = 0.0f;
    core::DisembarkMode mode = core::DisembarkMode::Tactical;
    bool engage = false;
    std::vector<Ring> rings;
    friend bool operator==(const DisembarkView&, const DisembarkView&) = default;
};
[[nodiscard]] std::optional<DisembarkView> disembark_view(const core::GameState& state, core::UnitId unit);

// M111 (D-113): the Game panel's lines for `side`'s units embarked within a TRANSPORT, in id order: "Intercessor Squad 2
// (2): 5 models, 90 pts, embarked within Stand-in Transport (1)". Empty when it has none.
[[nodiscard]] std::vector<std::string> embarked_lines(const core::GameState& state, core::Side side);

// "Can't be set up" with its consequence (D-081, D-076): "No legal spot is left for Termagants 2: it counts as
// destroyed and Side A scores its 60 points (D-081, D-076)."
[[nodiscard]] std::string cannot_set_up_text(const core::GameState& state, core::UnitId unit);

// A unit's size and points, as the sidebar lists a unit not set up yet: "10 models, 60 pts" ("1 model"; the points left
// out when it has none).
[[nodiscard]] std::string models_and_points_text(const core::Unit& unit);

}  // namespace wh40k::client
