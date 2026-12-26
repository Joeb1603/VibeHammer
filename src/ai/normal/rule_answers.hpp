#pragma once

// M182b (D-202): the bot's answers to batch 4.3's positional decisions and choices (D-187, D-189, D-192, D-199), with its
// `rule_answers` key on (MoveWeights): at 0 it answers each as M181b did (the first listed answer, or the engine's
// proposal), so every game plays as before. Each answer reads the decision's own forms (a shooting type, a disembark
// mode, a marker's step, a surge offer, a rule step's candidates), never a rule's name; legality only from the engine
// (D-054); deterministic.
// - A rule's shooting (decision::RuleShoot) that may be snap or normal shooting (D-189's ST2, RuleShooting::snap with
//   `normal`): normal shooting, every weapon at the rule's target (15.09's snap shooting hits only on 6s).
// - A TRANSPORT's assault disembark (app 18.06, D-189's TP1): in place of the Rapid Disembark it would make, the same
//   set-up and the unit still eligible to declare a charge (18.04's Rapid is not); also where it must disembark.
// - A token set up anywhere for its unit (D-187's TK1: Teleport Homer): the spot where its unit would want to arrive: by
//   an objective worth the most to its side, far enough from every enemy model that a set-up by it stays possible, else
//   the engine's spot nearest the centre; with nothing that far, the spot farthest from the enemy.
// - A surge move to the closest objective instead of at the surge target (D-189's MV1): taken when the unit is within
//   range of no objective and that objective is worth VP to its side and not controlled by it; its models then move
//   straight towards the objective (each ending closer to it, 21.02 / D-175).
// - A rule's choice of an objective marker alone (D-192), of an objective to secure (D-187's OB1) and of a terrain
//   feature (D-187's TR3): the objective worth the most to the side (nearer the rule's unit first, for a choice of
//   markers), the feature holding the most units its step names (then nearest the rule's unit). The chooser
//   (normal/rule_chooser.hpp, `rule_choices`) still weighs these against the answer when its key is on.

#include <cstdint>
#include <optional>
#include <vector>

#include "bot.hpp"
#include "core/engine/actions.hpp"
#include "core/state/game_state.hpp"
#include "normal/move_score.hpp"

namespace wh40k::ai::normal {

// The RuleShoot decision: normal shooting where the engine offers it beside snap shooting; nullopt otherwise (the
// defaults' first shooting type).
[[nodiscard]] std::optional<PolicyResult> decide_rule_shoot(const core::GameState& state, core::Side side,
                                                            const std::vector<core::GameAction>& legal);

// The embarked unit's assault disembark (app 18.06) in place of `base` (decide_disembark's answer: a Rapid Disembark,
// or none where the unit must disembark), where the engine offers it and finds a set-up; nullopt: `base` stands.
[[nodiscard]] std::optional<PolicyResult> assault_disembark(const core::GameState& state,
                                                            const std::vector<core::GameAction>& legal,
                                                            const std::optional<PolicyResult>& base);

// The PlaceMarker decision of a token set up anywhere (RecordPlaceMarker::anywhere); nullopt for any other marker.
[[nodiscard]] std::optional<PolicyResult> decide_anywhere_marker(const core::GameState& state, core::Side side,
                                                                 const std::vector<core::GameAction>& legal,
                                                                 const MoveWeights& weights);

// The SurgeMove decision's answer "the closest objective instead of a surge target" (StartSurgeMove::instead) when it
// is worth taking (see the file comment); nullopt otherwise.
[[nodiscard]] std::optional<PolicyResult> surge_objective_instead(const core::GameState& state,
                                                                  const std::vector<core::GameAction>& legal,
                                                                  const MoveWeights& weights);

// The MoveModels decision of a surge move with no surge target, towards an objective (MoveInProgress::toward_objective):
// each model straight towards the objective, the whole move planned at once; nullopt for any other move.
[[nodiscard]] std::optional<PolicyResult> continue_objective_surge(const core::GameState& state, core::Side side,
                                                                   std::uint64_t seed);

// A ChooseRuleOption at a choice of objective markers alone, a secure step's selection or a select_feature step;
// nullopt for any other choice.
[[nodiscard]] std::optional<PolicyResult> decide_rule_option(const core::GameState& state, core::Side side,
                                                             const std::vector<core::GameAction>& legal,
                                                             const MoveWeights& weights);

}  // namespace wh40k::ai::normal
