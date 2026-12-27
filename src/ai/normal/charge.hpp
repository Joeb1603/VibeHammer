#pragma once

// M42 (D-054, D-056): the Normal level's charge decisions (11.02, 11.04).
//
// - Placement: a charge move is the client's Auto move for charges (auto_charge_move, D-056) simulated in full on a
//   scratch state: StartChargeMove, every placement, move_end_problems, the commit, and no UnitMoveReverted. A roll
//   with no such move is a failed charge.
// - Odds: exact over the 2D6 totals, with charge_odds (M40) and that placement as its PlacementCheck, on scratch
//   states with ScriptedDice: the real roll is never looked at before the charge is declared (D-054).
// - Value (unit shares, value.hpp) over a short horizon: this Fight phase, the enemy's next turn and our next turn,
//   cut at the game's end (D-007). Each volley is the M40 expected outcome of a whole unit's attacks (melee,
//   [CLOSE-QUARTERS] shooting while engaged, shooting across the gap), scaled by the attacker's surviving fraction
//   and capped at what is left of the target.
//   - Holding (or a failed charge: the unit doesn't move, 11.02): the enemy shoots us, then charges us with
//     P(charge after a Normal move) if that is worth more to it than not charging (it strikes first, we reply, then
//     our turn engaged: close-quarters shooting and the fight), otherwise our next turn's shooting. An enemy that
//     is engaged already neither shoots us nor charges us.
//   - A successful charge: the fight now with Fights First (our models engaged or within pile-in reach strike
//     first, then theirs reply), the enemy's turn engaged (its close-quarters shooting, it fights first, we reply)
//     and ours (our close-quarters shooting, we fight first, it replies). So an engaged Termagant can't shoot, an
//     engaged Intercessor still fires its pistol.
//   Declaring costs nothing (a failed charge doesn't move; after the roll the bot may still make no charge move),
//   so a unit declares when some roll gives a charge move worth more than holding; the expected gain is
//   E[max(charge, hold)] - hold over the roll, and the unit with the largest gain declares first.
// - After the roll (SelectChargeTargets, the real roll is known): each offered target set's planned move; the best
//   one if it beats holding, otherwise SkipChargeMove (also when no legal move exists).
// - The charge move itself replays the plan (memoized); from a mid-move state it replans from the move's start.
// - D-083 part 3 (M81), joint charges (nothing changes for a unit with no partner, so
//   one unit a side charges as before): a charge at one target credits the partners in that fight. Our units already
//   engaged with the target fight it too, and a partner in the army plan (the charger's group on that target) that may
//   still declare a charge this phase is counted at its charge odds (P(2D6 covers the gap)). The charge's value is the
//   fight of the charger and its partners against the target, the target's fight back split among the units it is
//   engaged with, less the partners' fight without the charger (the engaged ones, and a plan partner whose lone charge
//   pays): what the charge adds. The Charge step declares the
//   best-odds charger of the group whose target the most valuable charge is at, so the others follow it in.

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "analysis/odds.hpp"
#include "auto_charge_move.hpp"
#include "bot.hpp"
#include "core/engine/actions.hpp"
#include "core/state/game_state.hpp"
#include "normal/army_plan.hpp"

namespace wh40k::ai::normal {

// A charge move simulated in full from `after_roll` (SelectChargeTargets pending for `unit`): the steps (start,
// placements, commit), each with the hash of the state it expects, and the state after the commit. nullopt if no
// arrangement stands (`problems`, if given, says why).
struct ChargePlan {
    std::vector<core::UnitId> targets;
    std::vector<PlannedStep> steps;
    core::GameState after;
    client::ChargeArrangementScore score;
};
[[nodiscard]] std::optional<ChargePlan> plan_charge_move(const core::GameState& after_roll, core::Side side,
                                                         core::UnitId unit, const std::vector<core::UnitId>& targets,
                                                         std::uint64_t seed, const std::string& reason,
                                                         std::vector<std::string>* problems = nullptr);

// D-083 part 3 (M81): a partner in a charge's fight: engaged with the target already (weight 1) or a plan partner that may
// still charge it this phase (weight: its charge odds).
struct ChargePartner {
    core::UnitId unit;
    double weight = 1.0;
    bool engaged = true;
    // It fights the target without the charger too: engaged, or a plan partner that charges it alone (its lone exchange
    // with the target in the plan pays in Charge mode). Otherwise it charges only to join the charger.
    bool without = true;
    friend bool operator==(const ChargePartner&, const ChargePartner&) = default;
};
struct ChargeCredit {
    core::UnitId target;
    std::vector<ChargePartner> partners;  // unit order
};
// The partners of `unit`'s charge at `target` in `state` (`unit`'s side at its Charge decision, or with a charge of its
// in progress); `plan`, the army plan of `unit`'s side (nullptr: no potential chargers). nullopt: none.
[[nodiscard]] std::optional<ChargeCredit> charge_credit(const core::GameState& state, core::UnitId unit,
                                                        core::UnitId target, const ArmyPlan* plan);

// How many of the remaining half-turns the value looks at: 2 (the enemy's next turn and ours), 1 in the last
// battle round when the enemy still has its turn, 0 in the game's last turn (D-007).
[[nodiscard]] int turns_left(const core::GameState& state);

// The value of not charging with `unit` (also of a failed charge), for its side (see the file comment). D-066
// (M56): the shooting and charge threat of the other enemy units that have no other target count too (marginal
// exposure, as the move score's).
// M91 (D-092, objective_charge): the objective terms in a charge's values: the army plan of the deciding side and the
// weight (objective x objective_charge). nullptr: as before M91.
struct ChargeObjectives {
    const ArmyPlan* plan = nullptr;
    double weight = 0.0;
};
// M91 (D-092): the objective terms of `unit` where it stands in `state` (its models' positions there): D-086's outlook
// (`left`: enemy units' surviving shares, see objective_outlook) and objective_terms at `survive`. 0 with no scoring.
[[nodiscard]] double charge_objective_value(const core::GameState& state, core::UnitId unit, double survive,
                                            std::span<const UnitShare> left, int turns,
                                            const ChargeObjectives& objectives);
// With `objectives`, the objective terms of the unit where it stands (D-086's, as the move score's: the enemy scoring
// denied at the end of our turn and ours held through its next turn, at the share of the unit left then).
// D-293 (charge_aggression): our own losses count x `our_loss` (charge_loss_weight), as the move score's line counts them
// x (1 - aggression).
[[nodiscard]] double hold_value(analysis::OddsCache& cache, const core::GameState& state, core::UnitId unit,
                                const ChargeObjectives* objectives = nullptr, double our_loss = 1.0);

// The value of the position after `unit`'s charge move against `targets` (`after_commit`: the charge resolved,
// Fights First set), for its side; `turns` as turns_left of the state the charge was planned from. D-066 (M56):
// several targets share our unit's strength (each of our models fights the target closest to it, and our losses
// add up), and the enemy units outside the charge with no other target may charge us next turn; one target with
// no other enemy unit is M42's value.
// D-083 part 3 (M81): `credit`, the partners of a charge at one target (charge_credit): the value is what the charge adds
// to their fight (see the file comment); ignored for several targets.
// M91 (D-092): with `objectives`, the objective terms at the charge move's end positions, the targets' OC scaled by the
// share of them left after this Fight phase (charging a unit that holds an area costs the enemy its control).
[[nodiscard]] double charged_value(analysis::OddsCache& cache, const core::GameState& after_commit, core::UnitId unit,
                                   std::span<const core::UnitId> targets, int turns,
                                   const ChargeCredit* credit = nullptr,
                                   const ChargeObjectives* objectives = nullptr, double our_loss = 1.0);

// M43's seam: what declaring a charge with `unit` is worth from `state`.
// - `state`: `unit`'s side to act, at its Charge decision, or earlier in the same turn (a Shoot or MoveUnits
//   decision): a scratch copy is then taken to the Charge step with no more shooting and every unit not yet moved
//   remaining stationary.
// - `enemy_losses`: models our shooting is expected to destroy first; they are taken from the enemy unit closest
//   to `unit`, front models first (M40's distance_after_casualties assumption, the worst case for a charge).
// nullopt if `unit` can't declare a charge there. Cost: one planned charge move per roll until one engages every
// model, per target set (V1: one set), so M43 should rank its candidates with the quick bound first
// (analysis::ThreatRanges::p_charge_now) and call this for the few best.
struct ChargeProspect {
    core::UnitId unit;
    std::vector<core::UnitId> targets;          // the target set with the largest gain
    double p_success = 0.0;                     // P(some legal charge move stands), exact over 2D6
    double hold = 0.0;                          // hold_value: not charging, or a failed charge
    double expected = 0.0;                      // E[max(charge value, hold)] over the roll
    double gain = 0.0;                          // expected - hold (never negative)
    double success_mean = 0.0;                  // E[charge value | a legal move], of the best set per roll
    std::array<bool, 13> success_by_roll{};     // [n]: a roll of n has a legal charge move
    std::array<double, 13> value_by_roll{};     // [n]: its value (the best set), hold where it fails
    std::array<int, 13> engaged_by_roll{};      // [n]: models it ends engaged
    std::array<double, 13> kill_cards_by_roll{};  // D-293 [n]: the cards' VP for the kill, already in value_by_roll
    std::vector<ChargePartner> partners;        // D-083 part 3 (M81): the best set's partners (one target), if any
};
// D-066 (M56): `losses_from`, the enemy unit our shooting is at (the losses come off its front); nullopt: the
// closest one. D-083 part 3 (M81): `plan`, the army plan of `unit`'s side, for the partners that may still
// charge (nullptr: only the partners already engaged are credited).
// D-100 (M98): `crushing_impact` (the bot's crushing_impact key on): each roll's value gains what 15.06 Crushing Impact
// is expected to gain at its charge move's end (crushing_impact_value, normal/stratagems.hpp).
[[nodiscard]] std::optional<ChargeProspect> charge_prospect(analysis::OddsCache& cache, const core::GameState& state,
                                                            core::UnitId unit, std::uint64_t seed,
                                                            double enemy_losses = 0.0,
                                                            std::optional<core::UnitId> losses_from = std::nullopt,
                                                            const ArmyPlan* plan = nullptr,
                                                            const ChargeObjectives* objectives = nullptr,
                                                            bool crushing_impact = false, bool deadly_demise = false,
                                                            double kill_cards = 0.0, double our_loss = 1.0);
// The Charge decision's pricing, for whoever weighs a charge against something else (D-293: the actions): its army plan
// and its prospect for one unit with every key as decide_charge reads it.
[[nodiscard]] ArmyPlan charge_plan(analysis::OddsCache& cache, const core::GameState& state, core::Side side,
                                   const MoveWeights& weights);
[[nodiscard]] std::optional<ChargeProspect> decided_charge_prospect(analysis::OddsCache& cache, const core::GameState& state,
                                                                    core::UnitId unit, std::uint64_t seed,
                                                                    const MoveWeights& weights, const ArmyPlan& plan);
// D-182 (shooter_charge): why `unit` keeps shooting instead of making that charge, or nullopt.
[[nodiscard]] std::optional<std::string> shooter_stays(analysis::OddsCache& cache, const core::GameState& state,
                                                       const ChargeProspect& prospect, const MoveWeights& weights);
// D-293 (charge_aggression): what one share of our own losses counts in the charge decisions: 1 - charge_aggression x
// aggression (MoveWeights), so a charge is weighed as the move score weighs the unit's line; 1 with the key at 0.
[[nodiscard]] double charge_loss_weight(const MoveWeights& weights);
// D-293 (kill_cards): the key as the shooting aim and the charges read it: MoveWeights::kill_cards while the bot reads
// the cards (mission_forecast above 0, D-136), else 0.
[[nodiscard]] double kill_cards_weight(const MoveWeights& weights);
// D-293 (kill_cards): what the mission's cards score for destroying the charge's targets in the fight that follows
// (core::kill_values at the scorings after this turn, by `unit`): the best one target's, x the chance the charger's
// best melee wipes it out (each chance spends every attack on one target), at the VP rate (vp_share) x `kill_cards`. 0 outside a mission-pack game read from its cards.
[[nodiscard]] double charge_kill_card_value(analysis::OddsCache& cache, const core::GameState& after, core::UnitId unit,
                                            std::span<const core::UnitId> targets, double kill_cards);
// M104 (D-106): with the deadly_demise key on, a charge move's value adds 24.08's value (deadly_demise_value) for each
// charge target with the ability, at the models `unit`'s best melee attacks on it are expected to destroy.
[[nodiscard]] double charge_deadly_demise_value(analysis::OddsCache& cache, const core::GameState& after,
                                                core::UnitId unit, std::span<const core::UnitId> targets);

// The decisions (nullopt: no answer of the Normal level's own; the caller uses the defaults', normal/defaults.hpp).
// M91 (D-092): `weights`, for plan_terrain (their army plan) and objective_charge. D-100 (M98): and crushing_impact
// (each charge move's value gains Crushing Impact's expected net gain at its end).
[[nodiscard]] std::optional<PolicyResult> decide_charge(analysis::OddsCache& cache, const core::GameState& state,
                                                        core::Side side, const std::vector<core::GameAction>& legal,
                                                        std::uint64_t seed, const MoveWeights& weights = MoveWeights{});
[[nodiscard]] std::optional<PolicyResult> decide_charge_targets(analysis::OddsCache& cache,
                                                                const core::GameState& state, core::Side side,
                                                                const std::vector<core::GameAction>& legal,
                                                                std::uint64_t seed,
                                                                const MoveWeights& weights = MoveWeights{});
// A charge move in progress (MoveModels): the rest of the auto_charge_move arrangement planned from the move's
// start, so a replan gives the memo's steps.
[[nodiscard]] std::optional<PolicyResult> continue_charge_move(const core::GameState& state, core::Side side,
                                                               std::uint64_t seed);

}  // namespace wh40k::ai::normal
