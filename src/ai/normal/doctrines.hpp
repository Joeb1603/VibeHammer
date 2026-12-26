#pragma once

// M182b (D-202): the bot's answers to Combat Doctrines (D-180, M173; the records since M178, D-195), with its
// `rule_answers` key on (MoveWeights): at 0 each answer is as before (the chooser's, D-156, or the first listed).
//
// A doctrine is valued by what its blocks give the units it would be active for this turn, never by its name: on a
// scratch copy of the state the doctrine's entry is made for each of the step's units as the engine makes it (replacing
// the unit's doctrines unless one is in addition, never one that cannot be active for it), and each unit's prospects
// this turn are read through the engine's and the bot's own queries with and without it (the records in play: the
// doctrine's "eligible", "grant", "modify", "reroll" and the rest, whatever they are):
// - engaged: staying (its fight and close-quarters shooting) or falling back, then shooting and charging only where the
//   engine says it is eligible to (record_eligible_after: the tactical doctrine);
// - unengaged: a Normal move then its shooting and a charge (threat_ranges' p_charge_after_move), or an Advance then
//   [ASSAULT] shooting (p_advance_shoot; the devastator doctrine's grant) and a charge where eligible (the assault
//   doctrine), the better of the two; an Advance it would make to reach an objective worth VP to it is counted as made;
// - and the closest enemy unit's shooting (and its fight, when engaged) at the unit, so a doctrine's save, T or cover
//   counts too.
// The gains are summed in unit shares (value.hpp). A use whose doctrines count against once per battle (a "select"
// step, or a once-per-battle limit) is made only when the best gain is at least kDoctrineMinShare (own decision: each
// doctrine is once per battle, so it is kept for a turn it helps), unless no turn is left to save it for (the battle
// rounds left at most the doctrines left); an uncounted use (Strategic Acumen: no selection) when it gains anything.
// The doctrine chosen is the one worth the most (the first listed on a tie), and a selection a doctrine step makes
// active for ("units": "selected") the candidate it is worth the most to. Legality only from the engine (D-054);
// deterministic.

#include <optional>
#include <vector>

#include "bot.hpp"
#include "core/engine/actions.hpp"
#include "core/state/game_state.hpp"
#include "normal/move_score.hpp"

namespace wh40k::ai::normal {

inline constexpr double kDoctrineMinShare = 0.10;   // a counted doctrine use's least gain (unit shares, own decision)
inline constexpr double kDoctrineAnyShare = 0.005;  // an uncounted one's (anything above noise)

// The bot's answer to a Combat Doctrine's decision: a window's use of a rule whose effect has a doctrine step and no
// other step but its selection, and is no psychic ability (whose roll's cost the chooser weighs): the best use worth
// making (nullopt: none, so the window's other answers are the policy's); the doctrine step's ChooseRuleOption; and the
// SelectRuleTargets of a selection the effect's doctrine step makes doctrines active for. Nullopt for any other decision.
[[nodiscard]] std::optional<PolicyResult> decide_doctrines(const core::GameState& state, core::Side side,
                                                           const std::vector<core::GameAction>& legal,
                                                           const MoveWeights& weights);

// Whether `answer` to the pending decision is one decide_doctrines makes: a UseRule of an effect with a doctrine step,
// a ChooseRuleOption at a doctrine step, or a SelectRuleTargets whose effect's doctrine step reads the selection. With
// the key on the chooser (rule_chooser.hpp) doesn't weigh these: its playouts make no moves or charges, so a doctrine
// shows them nothing.
[[nodiscard]] bool is_doctrine_answer(const core::GameState& state, const core::GameAction& answer);

// `legal` without the window's uses of rules whose effect has a doctrine step (the chooser's answers with the key on);
// nullopt when it has none (`legal` as it is).
[[nodiscard]] std::optional<std::vector<core::GameAction>> without_doctrine_uses(
    const core::GameState& state, const std::vector<core::GameAction>& legal);

}  // namespace wh40k::ai::normal
