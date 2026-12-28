#pragma once

// D-054: the bot's scratch game. A bare GameState copy (never a GameSession, for speed) stepped through the
// engine with the bot's own dice, so a simulation never uses (or advances) the game's real rolls. The
// matching .cpp is the only ai file that applies actions; every other ai file only reads states.

#include <cstdint>
#include <vector>

#include "core/dice/dice.hpp"
#include "core/engine/actions.hpp"
#include "core/engine/events.hpp"
#include "core/engine/validation.hpp"
#include "core/state/game_state.hpp"

namespace wh40k::ai {

class Simulator {
public:
    // `dice_seed` seeds the bot's own dice (normally from state_hash, so it is a function of the state alone).
    Simulator(core::GameState state, std::uint64_t dice_seed);

    [[nodiscard]] const core::GameState& state() const noexcept { return state_; }

    // M54: the same as a new Simulator(state, dice_seed), reusing this one's copies (copy assignment keeps their
    // allocations), for callers that simulate many short lines from one state.
    void reset(const core::GameState& state, std::uint64_t dice_seed);

    // validate_action for `side`, then (if valid) the engine step with the bot's dice. The events of an
    // accepted step are appended to `events` when given. Nothing changes when the action is invalid.
    core::ValidationResult step(core::Side side, const core::GameAction& action,
                                std::vector<core::GameEvent>* events = nullptr);
    // The same with dice the caller supplies (M40: a ScriptedDice face or 2D6 pair, to enumerate a roll's
    // outcomes exactly). The bot's own dice are not advanced.
    core::ValidationResult step(core::Side side, const core::GameAction& action, core::DiceSource& dice,
                                std::vector<core::GameEvent>* events = nullptr);
    // The same for the side that owns the pending decision (a failure when nothing is pending).
    core::ValidationResult step(const core::GameAction& action, std::vector<core::GameEvent>* events = nullptr);

    // M154 (D-156): the same as step(side, action, dice), paced (core::apply_action_paced): the engine stops at the next
    // roll or window instead of answering it, so a caller can change the bot's dice there (reseed).
    core::ValidationResult step_paced(core::Side side, const core::GameAction& action, core::DiceSource& dice);
    // M154 (D-156): the bot's own dice from `dice_seed` on (as a new Simulator's), the state kept.
    void reseed(std::uint64_t dice_seed) noexcept { dice_ = core::DiceState{dice_seed, 0}; }

    // M211 (D-241): whether the bot's own dice have been rolled since the Simulator was made, reset or reseeded.
    [[nodiscard]] bool rolled() const noexcept { return dice_.position != 0; }

    // Simulated actions so far (the work budget counts these, never wall-clock time; D-054).
    [[nodiscard]] std::size_t steps() const noexcept { return steps_; }

private:
    core::GameState state_;
    core::DiceState dice_;  // the bot's own dice, not state_.dice
    std::size_t steps_ = 0;
    core::GameState backup_;  // M54: apply_action's rollback copy, reused from step to step
};

// M113 (D-115): after a simulated StartMove or DeclareCharge, a FLYING unit's 21.03 declaration (TakeToTheSkies) is
// answered (`take`), and (M115, D-117) then a Super-Heavy Walker unit's 24.35 GainMobile with "no". Whatever
// pending before its move or roll: answer it with `take` (the roll that follows made with `dice`, or the bot's own dice
// when null). True when no declaration waits, or the answer is accepted.
bool answer_take_to_the_skies(Simulator& sim, core::Side side, bool take, core::DiceSource* dice = nullptr);

// M113 (D-115): the bot's take on a FLYING unit's declaration where it has no choice to weigh: with Hover (24.17) taking
// to the skies costs nothing and only adds ways to move, so it always does; without, never (the move planner weighs it
// for a normal or fall-back move with the take_to_the_skies key on: normal/movement.cpp).
[[nodiscard]] bool takes_to_the_skies_by_default(const core::GameState& state, core::UnitId unit);

}  // namespace wh40k::ai
