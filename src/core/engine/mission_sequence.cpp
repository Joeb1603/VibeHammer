// M126 (D-128): the Tournament Companion's mission sequence (docs/gdmissions/tournament_companion.md) in a mission-pack
// game (Mission::pack). Step 5 Determine Attacker and Defender (Stage::DetermineRoles): a roll-off, the winner decides
// who is the Attacker (ChooseAttacker); step 8 Deploy Armies (Stage::Deploy, the Defender first: side_to_deploy);
// step 10 Determine First Turn (Stage::DetermineFirstTurn): a roll-off, the winner takes the first turn; then step 11
// (Stage::PreBattle) and the battle. A roll-off is app 01.05.05's: each player rolls one D6 as their own RollDice
// decision (Side A first, own decision), the highest wins, and on a tie both roll again.

#include <stdexcept>
#include <string>
#include <variant>

#include "core/engine/engine.hpp"
#include "core/engine/internal.hpp"
#include "core/state/mission_pack.hpp"

namespace wh40k::core::detail {

void start_roll_off(GameState& state) { state.flow.roll_off = RollOff{}; }

std::optional<PendingDecision> roll_off_decision(const GameState& state) {
    if (!state.flow.roll_off) return std::nullopt;  // the step is done
    const RollOff& r = *state.flow.roll_off;
    for (const Side side : {Side::A, Side::B}) {
        if (!r.rolls[side_index(side)]) return PendingDecision{side, decision::RollDice{RollKind::RollOff, UnitId{0}}};
    }
    const std::optional<Side> winner = roll_off_winner(r);
    if (winner && state.flow.stage == Stage::DetermineRoles) return PendingDecision{*winner, decision::ChooseAttacker{}};
    return std::nullopt;
}

void make_roll_off_roll(GameState& state, Side side, DiceSource& dice, Events& events) {
    const std::optional<RollOffPurpose> purpose = roll_off_purpose(state);
    if (!purpose || !state.flow.roll_off) throw std::logic_error("D-128: no roll-off in progress");
    RollOff& r = *state.flow.roll_off;
    const int roll = dice.roll_d6();
    r.rolls[side_index(side)] = roll;
    events.push_back(event::RollOffRolled{*purpose, side, roll});
    if (!r.rolls[0] || !r.rolls[1]) return;
    const std::optional<Side> winner = roll_off_winner(r);
    events.push_back(event::RollOffResolved{*purpose, {*r.rolls[0], *r.rolls[1]}, winner});
    if (!winner) {
        r = RollOff{};  // app 01.05.05: a tie: both roll again
        return;
    }
    if (*purpose == RollOffPurpose::FirstTurn) {
        state.first_turn = *winner;  // step 10: the winner takes the first turn
        state.flow.roll_off.reset();  // the step is done
    }
}

std::vector<GameAction> legal_for(const GameState& state, const decision::ChooseAttacker&) {
    // The winner as the Attacker first, then as the Defender.
    const Side winner = state.flow.roll_off ? roll_off_winner(*state.flow.roll_off).value_or(Side::A) : Side::A;
    return {action::ChooseAttacker{winner}, action::ChooseAttacker{opponent(winner)}};
}

ValidationResult validate_details(const GameState& state, Side side, const action::ChooseAttacker&) {
    if (!state.flow.roll_off || roll_off_winner(*state.flow.roll_off) != side) {
        return ValidationResult::failure("D-128: only the roll-off's winner decides who will be the Attacker");
    }
    return ValidationResult::success();
}

void apply_details(GameState& state, Side side, const action::ChooseAttacker& a, DiceSource&, Events& events) {
    state.attacker = a.attacker;  // step 5: the other player is the Defender
    state.flow.roll_off.reset();  // the step is done
    events.push_back(event::AttackerChosen{side, a.attacker});
}

}  // namespace wh40k::core::detail
