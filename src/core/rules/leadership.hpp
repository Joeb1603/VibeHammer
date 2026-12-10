#pragma once

#include <optional>
#include <vector>

#include "core/dice/dice.hpp"
#include "core/model/unit.hpp"

namespace wh40k::core {

// 01.06 Leadership roll: 2D6; succeeds if the result is equal to or greater than one or more of the
// Ld characteristics in the unit (i.e. the lowest Ld target number).
// M146 (D-148): a battle-shock test on 3D6 (Synapse's roll change) has its third die in `third_die` (JSON "third_die",
// omitted when absent, so every older file reads and writes as before).
struct LeadershipRoll {
    TwoD6 roll;
    int target = 0;  // the unit's best (lowest) Ld, e.g. 6 for Ld 6+
    bool success = false;
    std::optional<int> third_die;
    int modifier = 0;  // M148 (D-150): a test's net modifier (02.02.01; a record's -1 to a Battle-shock test)
    [[nodiscard]] int total() const { return roll.total() + third_die.value_or(0) + modifier; }
    friend bool operator==(const LeadershipRoll&, const LeadershipRoll&) = default;
};

// Precondition: the unit has at least one model with an Ld characteristic (std::logic_error
// otherwise: Synapse-style roll changes and units without Ld are out of scope).
[[nodiscard]] LeadershipRoll make_leadership_roll(DiceSource& dice, const Unit& unit);

// 01.06: the result a leadership roll for `unit` needs: its best (lowest) Ld; nullopt if no model has one. M94: also
// for showing a battle-shock roll before it is made (D-095).
[[nodiscard]] std::optional<int> leadership_target(const Unit& unit);
struct GameState;
// M146 (D-148): with the records in play (the engine's form).
[[nodiscard]] std::optional<int> leadership_target(const GameState& state, const Unit& unit);

// 01.07 Battle-shock roll: a leadership roll; if it fails, the unit becomes battle-shocked.
struct BattleShockRoll {
    LeadershipRoll leadership;
    bool becomes_battle_shocked = false;
    friend bool operator==(const BattleShockRoll&, const BattleShockRoll&) = default;
};

[[nodiscard]] BattleShockRoll make_battle_shock_roll(DiceSource& dice, const Unit& unit);
// M146 (D-148): the engine's form: the unit's Ld in play, and 3D6 instead of 2D6 where a record changes the roll
// (Synapse; battle_shock_dice).
[[nodiscard]] BattleShockRoll make_battle_shock_roll(DiceSource& dice, const GameState& state, const Unit& unit);
// M147 (D-149): the battle-shock roll judged from its dice as they stand (2 or 3: a re-roll by a record, 01.05.02).
[[nodiscard]] BattleShockRoll battle_shock_roll_from_faces(const GameState& state, const Unit& unit,
                                                           const std::vector<int>& faces);

// 01.07: a failed roll makes the unit (and each model in it) battle-shocked. A successful roll means
// only that the unit "does not become battle-shocked"; clearing an existing battle-shock is the
// Command phase's job (08.03, M11), so a success leaves the flag unchanged here.
void apply_battle_shock_roll(Unit& unit, const BattleShockRoll& roll);

// 01.07: while a unit is battle-shocked, the OC of all of its models is '-' (nullopt). Otherwise the
// model's own OC.
[[nodiscard]] std::optional<int> objective_control(const Unit& unit, const Model& model);
// M146 (D-148): with the records in play (the engine's form).
[[nodiscard]] std::optional<int> objective_control(const GameState& state, const Unit& unit, const Model& model);

}  // namespace wh40k::core
