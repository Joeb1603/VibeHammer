#pragma once

// M41 (D-054): the Normal level's shooting decisions (10.02, 04.01, 04.02, 04.03).
// - Which unit shoots next and with which shooting type: the one whose best declaration is worth the most;
//   the Shoot step ends when nothing is worth anything.
// - Each model's weapons, profiles and targets: start from each model's best choice valued alone against the
//   fresh target, then improve one model at a time against the whole volley's value (coordinate descent). The
//   volley's exact outcome loses excess damage and attacks after a wipe (M40), so overkill avoidance falls out:
//   a model moves its shots off a unit already likely to be destroyed when another target is worth more.
//   Saturation vs Focused Fire falls out of the same numbers ([HEAVY] after <= 3" of movement, [RAPID FIRE]
//   within half range).
// - The next attack batch (04.03): the order of a target's remaining batches with the most expected value (so
//   D2 attacks go before D1 attacks against W2 models), derived from the exact outcome, not a fixed rule.
// - D-083 part 3 (M81), focus fire (only with several units on a side, so one unit a side shoots as before): a declaration's value adds, for each target, a finishing bonus (its reply in one of its
//   turns, the worst for us as the move score values a reply, x the enemy's turns left (at most kFinishTurns) x the
//   expected share of its models destroyed: a wounded model finished takes its attacks with it, wounds alone don't) and
//   a small bonus for the army plan's group targets (the focus). A unit splits its weapons over several targets only when that beats its best concentrated
//   declaration (every weapon that can at one target) by kSplitMargin, and a unit that shoots at a focus target shoots
//   before one that doesn't.

#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "analysis/odds.hpp"
#include "core/engine/actions.hpp"
#include "core/state/game_state.hpp"
#include "normal/army_plan.hpp"
#include "normal/move_score.hpp"

namespace wh40k::ai::normal {

// D-083 part 3 (M81): the weights of focus fire (M83 may tune them).
inline constexpr int kFinishTurns = 3;        // a destroyed target's reply is removed for its next turns, at most these
inline constexpr double kFocusWeight = 0.1;   // x the share destroyed of a target of the army plan's groups
inline constexpr double kSplitMargin = 0.02;  // a split declaration must beat the best concentrated one by this

// M91 (D-092): terrain for one Shoot decision, under cover_on: the decision's sight (shared by the aim, its army plan and
// the hold-fire move score) and the bot's weights (plan_terrain, aim_terrain and hold_fire read it). Without one (or
// with those keys at 0) the decision is as before M91.
struct ShootTerrain {
    std::shared_ptr<analysis::TerrainSight> sight;
    MoveWeights weights;
};

// D-083 part 3 (M81): what focus fire knows about the shooting side's targets, for one Shoot decision. Inactive (every
// value as before M81) with one unit a side.
class ShootingAim {
public:
    ShootingAim() = default;
    // The aim of `side` (the side shooting) in `state` (the army plan's group targets are its focus targets). `cache`
    // and `state` must outlive it.
    // M87 (D-086): `objective_fire` (MoveWeights::objective_fire, under a mission; 0: none), the weight of the enemy
    // scorings the shooting helps deny: losses among an enemy unit within range of an area it would score at the end of
    // our turn, as a share of the OC it is ahead by, times that area's VP at the VP rate.
    // M91 (D-092): `terrain` (see ShootTerrain): its army plan with plan_terrain; with aim_terrain, reply() blends in
    // our unit's area cover and whether the target's models see it now (aim_terrain is the weight).
    // M104 (D-106): `deadly_demise` (MoveWeights::deadly_demise): bonus() adds deadly_demise_value for each target.
    // D-293 (`kill_cards`, MoveWeights::kill_cards): bonus() adds, for each target, what the mission's cards score for
    // destroying it (core::kill_values at the scorings after this turn) x the chance the declaration wipes it out, at the
    // VP rate x kill_cards (in a mission-pack game read from its cards only).
    ShootingAim(analysis::OddsCache& cache, const core::GameState& state, core::Side side, double objective_fire = 0.0,
                const ShootTerrain* terrain = nullptr, double deadly_demise = 0.0, double kill_cards = 0.0);
    [[nodiscard]] bool active() const noexcept { return active_; }
    // The bonus of a declaration with these outcomes (unit shares; 0 when inactive).
    // `shooter`: the unit shooting (the cards that score by where the destroying unit stands read it).
    [[nodiscard]] double bonus(std::span<const analysis::TargetOutcome> outcomes,
                               std::optional<core::UnitId> shooter = std::nullopt) const;
    // `target`'s reply in one of its turns on the one of our units it hurts most in its next turn (shares of that unit,
    // at its strength now; 0 if the enemy has no turn left).
    [[nodiscard]] double reply(core::UnitId target) const;
    [[nodiscard]] bool focus(core::UnitId target) const;
    // M87 (D-086): the objective part of bonus() alone, and whether `target` holds an area the enemy is ahead on.
    [[nodiscard]] double objective_bonus(std::span<const analysis::TargetOutcome> outcomes) const;
    [[nodiscard]] std::optional<std::size_t> held_area(core::UnitId target) const;

private:
    analysis::OddsCache* cache_ = nullptr;
    const core::GameState* state_ = nullptr;
    double deadly_demise_ = 0.0;  // M104 (D-106)
    // D-293: per enemy unit, its destruction's card VP in shares, by the shooting unit (computed when first asked).
    [[nodiscard]] const std::vector<std::pair<core::UnitId, double>>& kills_for(std::optional<core::UnitId> shooter) const;
    double kill_rate_ = 0.0;
    mutable std::vector<std::pair<std::optional<core::UnitId>, std::vector<std::pair<core::UnitId, double>>>> kills_;
    core::Side side_ = core::Side::A;
    bool active_ = false;
    double finish_turns_ = 0.0;  // the enemy's turns left after the shooting side's turn, at most kFinishTurns
    std::vector<core::UnitId> focus_;
    mutable std::vector<std::pair<core::UnitId, double>> replies_;  // computed on first use, unit order of first use
    // M87 (D-086): per area the enemy is ahead on with a scoring to come: (index, their lead in OC, its value in shares)
    struct Lead {
        std::size_t area = 0;
        int lead = 0;
        double value = 0.0;
    };
    std::vector<Lead> leads_;
    // M91 (D-092): aim_terrain's sight and weight (nullptr / 0: as before).
    analysis::TerrainSight* sight_ = nullptr;
    double aim_weight_ = 0.0;
};

struct ShootingChoice {
    core::UnitId unit;
    core::ShootingType type = core::ShootingType::Normal;
    std::vector<core::ShotDeclaration> shots;
    std::vector<analysis::TargetOutcome> outcomes;
    double value = 0.0;  // unit shares (value.hpp); D-083 part 3 (M81): with an active aim, its bonus included
    // D-083 part 3: an active aim chose the declaration concentrated on this target over the split one it had found.
    std::optional<core::UnitId> concentrated;
    std::string notes;  // D-083 part 3: choose_shooting's focus-fire notes for the reason (empty without)
};

// The best declaration for `unit` shooting with `type` in `state` (nullopt: no valid shot).
// D-083 part 3 (M81): with an active `aim`, the value adds its bonus and a split must beat concentrating (see the file
// comment); without one (or inactive) exactly as before.
[[nodiscard]] std::optional<ShootingChoice> plan_shooting(analysis::OddsCache& cache, const core::GameState& state,
                                                          core::UnitId unit, core::ShootingType type,
                                                          const ShootingAim* aim = nullptr);

// M96 (D-097): the best snap shot for `unit` (15.09: every shot at one enemy unit): for each target in reach, each
// model's loadouts with every shot at it (a model that can't reach it doesn't fire), improved as plan_shooting does;
// the target with the most value. nullopt: no valid snap shot.
[[nodiscard]] std::optional<ShootingChoice> plan_snap_shooting(analysis::OddsCache& cache, const core::GameState& state,
                                                               core::UnitId unit);

// From the Shoot decision's legal actions: the unit, type and declaration worth the most, or nullopt when no
// offered Shoot is worth anything (end the step). D-083 part 3 (M81): with focus fire active (ShootingAim), the values
// with its bonus, and a unit shooting at a focus target first.
// M87 (D-086): `objective_fire`, the aim's objective weight (0: none).
// M91 (D-092): `terrain` (see ShootTerrain); with hold_fire, a unit hidden now (13.09) that the move score would rather
// keep hidden is left out (`held`: those units, in legal order).
[[nodiscard]] std::optional<ShootingChoice> choose_shooting(analysis::OddsCache& cache, const core::GameState& state,
                                                            const std::vector<core::GameAction>& legal,
                                                            double objective_fire = 0.0,
                                                            const ShootTerrain* terrain = nullptr,
                                                            std::vector<core::UnitId>* held = nullptr,
                                                            double deadly_demise = 0.0,  // M104 (D-106)
                                                            double kill_cards = 0.0);    // D-293

// The value of `volley` resolved in `order` (indices into it) against `target`, in model equivalents.
[[nodiscard]] double order_value(analysis::OddsCache& cache, std::span<const analysis::VolleyBatch> volley,
                                 std::span<const std::size_t> order, const analysis::TargetSnapshot& target);

// The order of `volley` (indices) with the most expected model equivalents against `target`: every permutation
// for up to kPermutedBatches batches, else by damage per attack (highest first). Ties keep the given order.
inline constexpr std::size_t kPermutedBatches = 6;
[[nodiscard]] std::vector<std::size_t> best_batch_order(analysis::OddsCache& cache,
                                                        std::span<const analysis::VolleyBatch> volley,
                                                        const analysis::TargetSnapshot& target);

// 04.03 SelectAttackBatch: the batch to resolve next (an index offered in `legal`).
[[nodiscard]] std::size_t choose_attack_batch(analysis::OddsCache& cache, const core::GameState& state,
                                              const std::vector<core::GameAction>& legal);

// 04.03.03 RetargetAttacks (M92, D-093): the offered answer whose new batches, with the attacks still to come against
// the same unit, have the most expected value (choose_attack_batch's measure); the empty answer only when none is
// worth anything. `value` gets the chosen answer's value.
[[nodiscard]] core::action::RetargetAttacks choose_retarget(analysis::OddsCache& cache, const core::GameState& state,
                                                            const std::vector<core::GameAction>& legal,
                                                            double* value = nullptr);

// The batches grouped by target, each target's batches in their best order (best_batch_order), evaluated against
// the target as it is in `state` (the value of a declaration as the bot will resolve it).
[[nodiscard]] std::vector<analysis::TargetOutcome> evaluate_in_best_order(analysis::OddsCache& cache,
                                                                         const core::GameState& state,
                                                                         std::span<const core::AttackBatch> batches);

// "Intercessor Squad: 5x Bolt Rifle - Focused Fire at Termagants (expected 4.6 models)".
// D-083 part 3 (M81): followed by the choice's notes ("..., on the focus Screamer-killer 3, to finish Screamer-killer 3
// (64% to destroy it)").
[[nodiscard]] std::string describe_shooting(const core::GameState& state, const ShootingChoice& choice);

}  // namespace wh40k::ai::normal
