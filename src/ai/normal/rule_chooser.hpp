#pragma once

// M154 (D-156): the bot's one chooser for army rules. It answers a record's optional use (UseRule) in a window, a
// faction stratagem (UseStratagem with a record stratagem: a window's, or at the Shoot or the Consolidate decision),
// 15.01.01's cost change (a use's `discount`), and a triggered rule's ChooseRuleOption and SelectRuleTargets: each legal
// answer is simulated on a scratch copy (Simulator, the bot's own dice, D-054) a few times, the answer first, then the
// rest of the phase played out with the fallback's preferred answers (a unit selected to fight fights; every roll made,
// every window declined), and the answer with the best mean value is taken when it beats the policy's own answer by
// kChooserMinGain. No answer is valued by its rule's name: one mechanism for every record (D-147).
//
// The value of a playout's end for the deciding side (playout_value): every unit's wounds left as unit shares
// (value.hpp's currency, model equivalents over the starting strength, weighted by points), ours less theirs; the VP
// margin the mission scored, kills excepted (vp_share's rate); and our CP at kCpShare each. A use limited to once per
// battle costs kOncePerBattleShare more (own decision: the myopic value can't see a later, better use).
//
// Positional answers (a heal's model, a returned model's set-up, a redeploy, Overrun's Normal move instead, a rule's
// move) are not weighed: the playouts' material value can't tell them apart (D-156). Each class of answer reaches the
// chooser only with its key on (Bot::decide's filter: rule_uses, faction_stratagems, stratagem_discounts; and
// rule_choices here).
//
// M169 (D-176): with the `chooser_turn` key on the playouts last to the end of the turn (the phase's end with it off),
// so a rule whose payoff comes later in the turn shows it: in them every unit that can shoots (the first shooting type
// offered, every model's own weapons at the enemy unit most of the unit's weapons reach: PlayoutPolicy), a unit selected
// to fight fights, and (with `rule_positions` on) a rule's surge move is made by the charge's auto move; moves and
// charges are not made (positional: Remain Stationary, no charge).
//
// M182b (D-202): with `pile_in_chooser` on the Pile In decision is weighed like the Consolidate decision (a pile_in_step
// stratagem on the unit the policy piles in, the policy's StartPileIn following it); with `playout_moves` on a pile-in or
// consolidation started in a playout is made by D-050's auto move (a rolled distance too, D-198); with
// `playout_offboard` a playout's value counts the units in Strategic Reserves and embarked; and with `chooser_budget`
// the answers are played out sample by sample, no further round started once the budget (in unit-steps: the playouts'
// steps times the units on the battlefield) would be spent (the PLAN's ruling 6; a decision within it is taken exactly
// as unbounded).

// M211 (D-241): with `unlock_targets` on, a stratagem that lets units engaged with its unit be selected as targets
// (D-240's targets_unengaged) is weighed with the shot it unlocks (RuleLine), whichever unit fires it and whatever the
// policy's own answer is, ending the shooting included.

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "core/engine/actions.hpp"
#include "core/state/game_state.hpp"
#include "normal/move_score.hpp"

namespace wh40k::ai::normal {

inline constexpr double kCpShare = 0.05;             // a CP's worth in unit shares (own decision)
inline constexpr double kOncePerBattleShare = 0.05;  // a once-per-battle use's worth (own decision)
inline constexpr double kChooserMinGain = 0.01;      // how much an answer must beat the policy's own (unit shares)
inline constexpr std::size_t kMaxChooserAnswers = 6;  // answers weighed beside the policy's
inline constexpr std::size_t kPlayoutSteps = 400;     // the engine steps of one playout, at most
inline constexpr std::size_t kTurnPlayoutSteps = 2000;  // M169 (D-176): ... of one to the end of the turn
inline constexpr int kMaxRuleSamples = 32;
inline constexpr int kMinBudgetRounds = 2;  // M182b (D-202): the rounds the chooser's budget always plays


// Whether the decision offers the chooser anything to weigh (cheap: a scan of `legal`, the bot's filtered actions).
[[nodiscard]] bool chooser_applies(const core::GameState& state, const std::vector<core::GameAction>& legal,
                                   const MoveWeights& weights);

// The answers the chooser weighs besides `policy` (the policy's own answer), in `legal`'s order, at most
// kMaxChooserAnswers: per re-roll or roll change the listed answer with the most dice (the lowest face first among
// one-die answers); per faction stratagem its first three target sets; a use with a cost change in place of the same
// use without one (stratagem_discounts on); at the Shoot decision only the uses on the policy's shooting unit.
[[nodiscard]] std::vector<core::GameAction> chooser_answers(const core::GameState& state,
                                                            const std::vector<core::GameAction>& legal,
                                                            const core::GameAction& policy, const MoveWeights& weights);

// The value of a playout's end for `side` (see the file comment); `vp_rate` is vp_share of the decision's state. M182b
// (D-202): with `offboard` the units in Strategic Reserves and embarked count too (the playout_offboard key).
[[nodiscard]] double playout_value(const core::GameState& state, core::Side side, double vp_rate, bool offboard = false);

// M169 (D-176): how the playouts play: to the end of the turn (`turn`, else of the phase), and whether a rule's surge
// move is made in them (`rule_surges`: as the bot's rule_positions key makes it). M182b (D-202): whether a pile-in or
// consolidation started in them is made by D-050's auto move (`fight_moves`: playout_moves), and whether their value
// counts the units off the battlefield (`offboard`: playout_offboard).
struct PlayoutPolicy {
    bool turn = false;
    bool rule_surges = false;
    bool fight_moves = false;
    bool offboard = false;
};
[[nodiscard]] PlayoutPolicy playout_policy(const MoveWeights& weights);

// M169 (D-176): where a playout to the end of the turn (PlayoutPolicy::turn) that started in battle round `round`'s turn
// `turn` stops: once the next turn has reached its Movement phase (or any later turn has begun). Every answer's playout
// then stops at the same point, past the turn's end, the next battle round's start and the next Command phase (its CP,
// Battle-shock tests and scoring), wherever its own next decision falls: stopping at the first decision past the turn
// would value one answer before that Command phase and another after it (a once-per-battle rule used now has no window
// there, so its playout ran on through the scoring).
[[nodiscard]] bool turn_playout_over(const core::GameState& state, int round, int turn);

// M169 (D-176): the playouts' shooting at a Shoot decision (PlayoutPolicy, the turn's): the first unit, in the engine's
// listed order, whose first offered shooting type makes a shot the engine takes: every model's own weapons (24.07 kept)
// at the enemy unit most of its options reach (the lowest id on a tie); nullopt when none shoots (the step ends).
[[nodiscard]] std::optional<core::action::Shoot> playout_shot(const core::GameState& state,
                                                             const std::vector<core::GameAction>& legal);
// M214 (D-245): the same without the listed answers: a playout at a Shoot decision needs only the first unit that shoots, and
// listing them reads every unit's options. The same shot as from core::legal_actions' list.
[[nodiscard]] std::optional<core::action::Shoot> playout_shot(const core::GameState& state);

// The mean playout_value of answering `state`'s decision for `side` with `answer` (then `follow`, when the same
// decision is pending again: the policy's Shoot after a stratagem used at the Shoot step), over `samples` playouts
// seeded from `seed`, played as `policy` says; nullopt when the engine refuses the answer.
[[nodiscard]] std::optional<double> simulated_value(const core::GameState& state, core::Side side,
                                                    const core::GameAction& answer,
                                                    const std::optional<core::GameAction>& follow, std::uint64_t seed,
                                                    int samples, const PlayoutPolicy& policy = {});

// M211 (D-241): an answer weighed with the action that follows it when the same decision is pending again, instead of
// the policy's.
struct RuleLine {
    core::GameAction answer;
    std::optional<core::GameAction> follow;
};

// M211 (D-241): the best shot of a state at its Shoot decision, as the policy chooses it (nullopt: none worth making).
using ShotPlanner = std::function<std::optional<core::action::Shoot>(const core::GameState&)>;

// M211 (D-241): at the Shoot decision, the first kMaxUnlocks listed uses of a stratagem with a targets_unengaged block
// (D-240), each with the shot `plan` makes once it is used (simulated on a scratch copy with the bot's own dice), where
// that shot is at a unit only the use lets it target. Empty with `unlock_targets` off.
inline constexpr std::size_t kMaxUnlocks = 3;
[[nodiscard]] std::vector<RuleLine> unlocked_lines(const core::GameState& state, core::Side side,
                                                   const std::vector<core::GameAction>& legal, std::uint64_t seed,
                                                   const MoveWeights& weights, const ShotPlanner& plan);

struct RuleChoice {
    core::GameAction action;
    std::string reason;
    double gain = 0.0;  // over the policy's answer, unit shares
};

// The answer to take instead of `policy`, or nullopt to keep the policy's (nothing weighed, or nothing beats it).
// M211 (D-241): `lines` are weighed beside chooser_answers', each with its own action to follow.
[[nodiscard]] std::optional<RuleChoice> choose_rule_answer(const core::GameState& state, core::Side side,
                                                           const std::vector<core::GameAction>& legal,
                                                           const core::GameAction& policy, std::uint64_t seed,
                                                           const MoveWeights& weights,
                                                           const std::vector<RuleLine>& lines = {});

}  // namespace wh40k::ai::normal
