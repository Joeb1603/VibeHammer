#pragma once

// Engine internals shared between engine/*.cpp. Not part of the public API.

#include <optional>
#include <utility>
#include <string>
#include <vector>

#include "core/dice/dice.hpp"
#include "core/engine/actions.hpp"
#include "core/engine/engine.hpp"
#include "core/engine/events.hpp"
#include "core/engine/validation.hpp"
#include "core/rules/attack_sequence.hpp"
#include "core/rules/orders.hpp"
#include "core/rules/scoring.hpp"
#include "core/state/game_state.hpp"
#include "core/state/rule_record.hpp"

namespace wh40k::core::detail {

using Events = std::vector<GameEvent>;

// ---- advance.cpp: the stage machine ----

// Runs automatic work until a decision is needed or the game is over; sets state.pending.
void advance(GameState& state, DiceSource& dice, Events& events);
// Leaves the current stage and enters the next one (with its entry work and events).
void next_stage(GameState& state, DiceSource& dice, Events& events);
// Enters `stage` (sets it and runs its entry work).
void enter_stage(GameState& state, Stage stage, DiceSource& dice, Events& events);

// ---- turn_phases.cpp: stage decisions and the turn-structure actions ----

// The decision the current stage needs (pure), or nullopt if the stage has nothing to ask.
[[nodiscard]] std::optional<PendingDecision> stage_decision(const GameState& state);
// Entry work for a stage, after state.flow.stage is set to it.
void on_enter_stage(GameState& state, DiceSource& dice, Events& events);
// The end of the phase's records' rules "at the end of the phase" and its window (D-150, D-097); M168b (D-175): run when
// the phase end stage is entered, or once its set back up rolls are made.
void end_of_phase_rules(GameState& state, Events& events);
// Exit work for the current stage, before the next stage is set.
void on_leave_stage(GameState& state, Events& events);
// The End of Turn step's rules once its decisions are made (16.01's completions, the turn's flags, 23.02, the mission
// scoring), before its tags end (M127, D-129: run early, before the secondary missions' decisions, with a deck).
void end_of_turn_rules(GameState& state, Events& events);

// 14.02 (D-084, M86; objectives.cpp): determine control of every objective, at the end of a phase (`end_of_phase`)
// or of a turn; an ObjectiveControlChanged event for each change. No-op without a mission.
void update_objective_control(GameState& state, bool end_of_phase, Events& events);
// M174 (D-187, OB1): the end of phase check's Unit::controlling_objectives become controlled_objectives as the phase
// end step is left.
void publish_controlled_objectives(GameState& state);
// M174 (D-187; shooting.cpp): with a record in play that reads "hidden" and terrain, the unit makes ranged attacks this
// turn (13.09), recorded as its attacks start rather than as it is selected to shoot (Codex on PR 141).
void note_ranged_attacks(GameState& state, UnitId unit);
// M121 (D-123; scoring.cpp): the mission's scoring at `moment` (07.02, 07.03, 08.01, 08.05): D-084's house card (each
// objective the turn's player controls at the start of their Command phase, VictoryPointsScored, as since M86) and
// every mission card whose block is due (MissionVpScored), the turn's player first. No-op without a mission.
void score_mission(GameState& state, ScoringMoment moment, Events& events);
// M127 (D-129): a Tactical secondary card achieved: its blocks due at `moment` are scored (the caps applied); returns
// the VP gained.
int score_card_due_blocks(GameState& state, std::size_t card, ScoringMoment moment, Events& events);
// M109 (D-111): 14.03: at the end of `phase` of the turn's player, just after that phase's control check (14.02.01;
// FAQ Q19), each objective a rule of a unit controlling it secures (objectives_to_secure) is secured by its army
// (ObjectiveSecured). Nothing without secure rules.
void secure_objectives(GameState& state, Phase phase, Events& events);

[[nodiscard]] std::vector<GameAction> legal_for(const GameState& state, const decision::MoveUnits& d);
[[nodiscard]] ValidationResult validate_details(const GameState& state, Side side, const action::StartMove& a);
void apply_details(GameState& state, Side side, const action::StartMove& a, DiceSource& dice, Events& events);

// ---- shooting.cpp: 10.02 Shoot ----

[[nodiscard]] std::vector<GameAction> legal_for(const GameState& state, const decision::Shoot& d);
[[nodiscard]] std::vector<GameAction> legal_for(const GameState& state, const decision::SnapShoot& d);  // D-097
// D-097 (M96): 15.08 Fire Overwatch's unit shoots using snap shooting: its player's SnapShoot decision.
[[nodiscard]] std::optional<PendingDecision> snap_shoot_decision(const GameState& state);
// D-097: opens a reaction window that follows no roll (the end of a phase, just after a unit has fought), if a side can
// use a stratagem there (never once the battle is over). `unit` is the unit that has just fought (AfterAttacks).
void open_window(GameState& state, WindowTiming timing, std::optional<UnitId> unit);
// M148 (D-150): opens a triggered rules' window `w` (its side's optional rules with the stratagems of its moment), if
// its side can use one of them (never once the battle is over); otherwise nothing.
void open_offer_window(GameState& state, StratagemWindow w);
// M181b (D-199, W1): closes the open window as a core stratagem's effect begins (Fire Overwatch, Heroic Intervention,
// Rapid Ingress, Crushing Impact), keeping it to open again once the effect is resolved (FlowState::reopen_window).
void close_window_for_effect(GameState& state, Events& events);
// M207 (D-237): `unit` was set up by 15.07 in an End of Phase window: the optional end_of_phase rules of its own that read
// a set-up this phase (Voice of Command) are offered as that window opens again (D-199).
void offer_set_up_rules(GameState& state, UnitId unit);
// charge.cpp: 11.02 Declare Charge for `unit` (D-097: also by 15.11 Heroic Intervention, in its mode).
void declare_charge(GameState& state, UnitId unit, std::optional<StratagemMode> heroic, Events& events,
                    std::optional<UnitId> harpooned = std::nullopt);  // M166 (D-172): [HARPOONED]'s unit
[[nodiscard]] ValidationResult validate_details(const GameState& state, Side side, const action::Shoot& a);
[[nodiscard]] ValidationResult validate_details(const GameState& state, Side side, const action::EndShootStep& a);
void apply_details(GameState& state, Side side, const action::Shoot& a, DiceSource& dice, Events& events);
void apply_details(GameState& state, Side side, const action::EndShootStep& a, DiceSource& dice, Events& events);

// ---- charge.cpp: 11.02 Charge and 11.04 Before Moving ----

// The decision a declared charge needs while no charge move is in progress (select targets or skip).
[[nodiscard]] std::optional<PendingDecision> charge_decision(const GameState& state);
// 11.02 Attempt Charge: the charge in progress is resolved; clears it and the activation.
void resolve_charge(GameState& state, bool charge_move_made, std::string reason, Events& events);

[[nodiscard]] std::vector<GameAction> legal_for(const GameState& state, const decision::Charge& d);
[[nodiscard]] std::vector<GameAction> legal_for(const GameState& state, const decision::SelectChargeTargets& d);
[[nodiscard]] ValidationResult validate_details(const GameState& state, Side side, const action::DeclareCharge& a);
[[nodiscard]] ValidationResult validate_details(const GameState& state, Side side, const action::StartChargeMove& a);
[[nodiscard]] ValidationResult validate_details(const GameState& state, Side side, const action::SkipChargeMove& a);
[[nodiscard]] ValidationResult validate_details(const GameState& state, Side side, const action::EndChargeStep& a);
void apply_details(GameState& state, Side side, const action::DeclareCharge& a, DiceSource& dice, Events& events);
void apply_details(GameState& state, Side side, const action::StartChargeMove& a, DiceSource& dice, Events& events);
void apply_details(GameState& state, Side side, const action::SkipChargeMove& a, DiceSource& dice, Events& events);
void apply_details(GameState& state, Side side, const action::EndChargeStep& a, DiceSource& dice, Events& events);

// ---- command.cpp: 08 Command phase, 03.03 Regaining Coherency ----

void gain_core_cp(GameState& state, Events& events);  // 08.02
// 08.03: the battle-shock rolls the step owes, one per unit that must make one (FlowState::battle_shock_tests, D-095).
void battle_shock_step(GameState& state);
// D-095 (M94): the battle-shock roll owed first (08.03, or 09.07 after a Desperate Escape), for its unit's player.
[[nodiscard]] std::optional<PendingDecision> battle_shock_decision(const GameState& state);
// 03.03: the End of Turn step's decision while a unit on the battlefield is not in coherency.
[[nodiscard]] std::optional<PendingDecision> coherency_decision(const GameState& state);
[[nodiscard]] std::vector<GameAction> legal_for(const GameState& state, const decision::RestoreCoherency& d);
[[nodiscard]] ValidationResult validate_details(const GameState& state, Side side,
                                                const action::RemoveModelForCoherency& a);
void apply_details(GameState& state, Side side, const action::RemoveModelForCoherency& a, DiceSource& dice,
                   Events& events);

// ---- fight.cpp: 12 Fight phase ----

// Entry work for StartOfFightPhase, PileIn, Fight and Consolidate.
void on_enter_fight_stage(GameState& state, Events& events);
// The decision the PileIn / Fight / Consolidate stage needs (pure), or nullopt.
[[nodiscard]] std::optional<PendingDecision> fight_stage_decision(const GameState& state);
// 12.04 "if this is not possible" branches and the end of the Fight step (D-020). True if it did
// something; false if the stage has nothing more to do.
bool fight_stage_progress(GameState& state, Events& events);
// A unit selected to fight: its overrun pile-in or melee declaration (pure), or nullopt.
[[nodiscard]] std::optional<PendingDecision> fight_decision(const GameState& state);
void fight_progress(GameState& state, Events& events);
// 12.08: the player who must select the next forced unit to fight.
[[nodiscard]] std::optional<PendingDecision> forced_fight_decision(const GameState& state);
// D-183: drops the units of FlowState::forced_fights that can't be selected to fight any more (destroyed since they were
// engaged, by a Deadly Demise say): whether it dropped any.
bool drop_impossible_forced_fights(GameState& state, Events& events);
// Called by the movement sub-machine when a pile-in or consolidation move ends (After Moving).
void fight_move_committed(GameState& state, const MoveInProgress& mv, Events& events);
// M181 (D-198, F1): a pile-in or consolidation of a rolled random distance committed with no model moved that still
// can't stand is not made: the unit has had that move this step (its roll is not made again), with no After Moving.
void fight_move_not_made(GameState& state, const MoveInProgress& mv);

[[nodiscard]] std::vector<GameAction> legal_for(const GameState& state, const decision::PileIn& d);
[[nodiscard]] std::vector<GameAction> legal_for(const GameState& state, const decision::OverrunPileIn& d);
[[nodiscard]] std::vector<GameAction> legal_for(const GameState& state, const decision::SelectUnitToFight& d);
[[nodiscard]] std::vector<GameAction> legal_for(const GameState& state, const decision::DeclareMeleeAttacks& d);
[[nodiscard]] std::vector<GameAction> legal_for(const GameState& state, const decision::Consolidate& d);
[[nodiscard]] std::vector<GameAction> legal_for(const GameState& state, const decision::ForcedFight& d);
[[nodiscard]] ValidationResult validate_details(const GameState& state, Side side, const action::StartPileIn& a);
[[nodiscard]] ValidationResult validate_details(const GameState& state, Side side, const action::SkipPileIn& a);
[[nodiscard]] ValidationResult validate_details(const GameState& state, Side side, const action::EndPileIns& a);
[[nodiscard]] ValidationResult validate_details(const GameState& state, Side side, const action::SelectToFight& a);
[[nodiscard]] ValidationResult validate_details(const GameState& state, Side side, const action::PassFight& a);
[[nodiscard]] ValidationResult validate_details(const GameState& state, Side side, const action::Fight& a);
[[nodiscard]] ValidationResult validate_details(const GameState& state, Side side,
                                                const action::StartConsolidation& a);
[[nodiscard]] ValidationResult validate_details(const GameState& state, Side side,
                                                const action::EndConsolidations& a);
void apply_details(GameState& state, Side side, const action::StartPileIn& a, DiceSource& dice, Events& events);
void apply_details(GameState& state, Side side, const action::SkipPileIn& a, DiceSource& dice, Events& events);
void apply_details(GameState& state, Side side, const action::EndPileIns& a, DiceSource& dice, Events& events);
void apply_details(GameState& state, Side side, const action::SelectToFight& a, DiceSource& dice, Events& events);
void apply_details(GameState& state, Side side, const action::PassFight& a, DiceSource& dice, Events& events);
void apply_details(GameState& state, Side side, const action::Fight& a, DiceSource& dice, Events& events);
// M102 (D-104): 04.01 for melee weapons with a random A, then their roll (RollDice MeleeAttacks, with 15.02's window),
// before the Fight declaration (04.02).
[[nodiscard]] ValidationResult validate_details(const GameState& state, Side side,
                                                const action::SelectRandomAttackWeapons& a);
void apply_details(GameState& state, Side side, const action::SelectRandomAttackWeapons& a, DiceSource& dice,
                   Events& events);
[[nodiscard]] int melee_attacks_dice(const GameState& state);
void make_melee_attacks_roll(GameState& state, DiceSource& dice, Events& events);
void apply_melee_attacks_roll(GameState& state, const std::vector<int>& faces);
[[nodiscard]] event::MeleeAttacksRolled melee_attacks_roll_result(const GameState& state, const std::vector<int>& faces);
void apply_details(GameState& state, Side side, const action::StartConsolidation& a, DiceSource& dice,
                   Events& events);
void apply_details(GameState& state, Side side, const action::EndConsolidations& a, DiceSource& dice,
                   Events& events);

// ---- movement.cpp: 09.04-09.07 / 03.01 as a sub-machine ----

// The StartMove actions `unit` may take now (Remain Stationary first).
[[nodiscard]] std::vector<GameAction> legal_moves_for_unit(const GameState& state, const Unit& unit);
// 09.04-09.07 eligibility and fall-back mode for a StartMove.
[[nodiscard]] ValidationResult validate_move_type(const GameState& state, const Unit& unit, const action::StartMove& a);
// Starts a Normal/Advance/Fall-back move (Before Moving rolls, start positions, activation).
void begin_move(GameState& state, const action::StartMove& a, DiceSource& dice, Events& events);
// The decision the move in progress needs (pure), or nullopt if it can progress automatically.
[[nodiscard]] std::optional<PendingDecision> move_decision(const GameState& state);
// One step of automatic move work. Precondition: a move is in progress and move_decision is nullopt.
void move_progress(GameState& state, DiceSource& dice, Events& events);
// 06.02 for the moving unit's pending Desperate Escape mortal wounds, with a casualty priority (D-013).
void resolve_move_mortal_wounds(GameState& state, const std::vector<ModelId>& priority, Events& events);
// 06.02: `count` mortal wounds on `unit`, each Select Model step taking the first legal model in `priority`
// (D-013), with the MortalWoundsInflicted / ModelDestroyed / UnitDestroyed events. Shared by Desperate Escape
// (09.07), [HAZARDOUS] (24.15), the stratagems' effects (D-099) and deadly demises (24.08). M104 (D-106): for a unit
// with Feel No Pain the set waits for its roll first (FlowState::feel_no_pain); unit_abilities.cpp.
// M148 (D-150): `psychic` when a psychic ability inflicts them (22.03: psychic attacks).
// M168 (D-174): with `only`, on that model alone (the excess lost once it is destroyed).
void inflict_mortal_wounds_by_priority(GameState& state, Unit& unit, int count, const std::vector<ModelId>& priority,
                                       Events& events, bool psychic = false, std::optional<ModelId> only = {});

[[nodiscard]] std::vector<GameAction> legal_for(const GameState& state, const decision::MoveModels& d);
[[nodiscard]] ValidationResult validate_details(const GameState& state, Side side, const action::ProposeModelMove& a);
[[nodiscard]] ValidationResult validate_details(const GameState& state, Side side, const action::CommitUnitMove& a);
[[nodiscard]] ValidationResult validate_details(const GameState& state, Side side, const action::ResetUnitMove& a);
void apply_details(GameState& state, Side side, const action::ProposeModelMove& a, DiceSource& dice, Events& events);
void apply_details(GameState& state, Side side, const action::CommitUnitMove& a, DiceSource& dice, Events& events);
void apply_details(GameState& state, Side side, const action::ResetUnitMove& a, DiceSource& dice, Events& events);

// ---- attack_flow.cpp: 04.03 / 05 as a sub-machine ----

// The decision the attack in progress needs (pure), or nullopt if it can progress automatically.
[[nodiscard]] std::optional<PendingDecision> attack_decision(const GameState& state);
// One step of automatic attack work (the rolls that need no dice, a batch selected when it is the only one, damage
// that needs no roll, lost attacks (04.03.03, D-093), finishing; D-095: every roll with dice is a RollDice decision).
// Precondition: an attack is in progress and attack_decision(state) is nullopt.
void attack_progress(GameState& state, DiceSource& dice, Events& events);
// 04.03: gathers the attack batches and makes `attacker` the selected unit (01.03); the caller then
// advances. Throws std::logic_error on the begin_attacks preconditions.
void start_attacks(GameState& state, UnitId attacker, const AttackContext& context,
                   std::vector<WeaponSelection> selections, Events& events,
                   ShootingType shooting_type = ShootingType::Normal);

[[nodiscard]] std::vector<GameAction> legal_for(const GameState& state, const decision::SelectAttackBatch& d);
[[nodiscard]] std::vector<GameAction> legal_for(const GameState& state, const decision::DeclareAllocationOrder& d);
[[nodiscard]] std::vector<GameAction> legal_for(const GameState& state, const decision::OrderCasualties& d);
[[nodiscard]] std::vector<GameAction> legal_for(const GameState& state, const decision::RerollWoundRolls& d);
[[nodiscard]] std::vector<GameAction> legal_for(const GameState& state, const decision::RetargetAttacks& d);
[[nodiscard]] std::vector<GameAction> legal_for(const GameState& state, const decision::SelectPrecisionGroup& d);
[[nodiscard]] std::vector<GameAction> legal_for(const GameState& state, const decision::ChooseAutomaticWounds& d);

[[nodiscard]] ValidationResult validate_details(const GameState& state, Side side, const action::SelectAttackBatch& a);
[[nodiscard]] ValidationResult validate_details(const GameState& state, Side side,
                                                const action::DeclareAllocationOrder& a);
[[nodiscard]] ValidationResult validate_details(const GameState& state, Side side, const action::OrderCasualties& a);
[[nodiscard]] ValidationResult validate_details(const GameState& state, Side side, const action::RerollWoundRolls& a);
[[nodiscard]] ValidationResult validate_details(const GameState& state, Side side, const action::RetargetAttacks& a);
[[nodiscard]] ValidationResult validate_details(const GameState& state, Side side,
                                                const action::SelectPrecisionGroup& a);
[[nodiscard]] ValidationResult validate_details(const GameState& state, Side side,
                                                const action::ChooseAutomaticWounds& a);

void apply_details(GameState& state, Side side, const action::SelectAttackBatch& a, DiceSource& dice, Events& events);
void apply_details(GameState& state, Side side, const action::DeclareAllocationOrder& a, DiceSource& dice,
                   Events& events);
void apply_details(GameState& state, Side side, const action::OrderCasualties& a, DiceSource& dice, Events& events);
void apply_details(GameState& state, Side side, const action::RerollWoundRolls& a, DiceSource& dice, Events& events);
void apply_details(GameState& state, Side side, const action::RetargetAttacks& a, DiceSource& dice, Events& events);
void apply_details(GameState& state, Side side, const action::SelectPrecisionGroup& a, DiceSource& dice,
                   Events& events);
void apply_details(GameState& state, Side side, const action::ChooseAutomaticWounds& a, DiceSource& dice,
                   Events& events);

// ---- deployment.cpp: D-081 deployment by hand (03.02) ----

// Starts battle round 1: battle round 1, its first turn, StartOfBattleRound (D-003's start; also the end of the
// deployment step, D-081). The caller then advances.
void start_first_battle_round(GameState& state, DiceSource& dice, Events& events);
// The decision the Deploy stage needs (pure): the next side's DeployUnits, or nullopt once every unit is handled.
[[nodiscard]] std::optional<PendingDecision> deploy_decision(const GameState& state);

[[nodiscard]] std::vector<GameAction> legal_for(const GameState& state, const decision::DeployUnits& d);
[[nodiscard]] ValidationResult validate_details(const GameState& state, Side side, const action::DeployUnit& a);
[[nodiscard]] ValidationResult validate_details(const GameState& state, Side side, const action::CannotSetUp& a);
void apply_details(GameState& state, Side side, const action::DeployUnit& a, DiceSource& dice, Events& events);
void apply_details(GameState& state, Side side, const action::CannotSetUp& a, DiceSource& dice, Events& events);

// ---- rolls.cpp: D-095 (M94) engine-paced dice rolls ----

[[nodiscard]] std::vector<GameAction> legal_for(const GameState& state, const decision::RollDice& d);
[[nodiscard]] ValidationResult validate_details(const GameState& state, Side side, const action::RollDice& a);
void apply_details(GameState& state, Side side, const action::RollDice& a, DiceSource& dice, Events& events);
// Answers every pending RollDice for its roller from `dice`, advancing after each (the roll closure): what
// apply_action does after the action itself.
void roll_through(GameState& state, DiceSource& dice, Events& events);

// The rolls, each made where the action that led to it made it before M94 (with the same dice and events):
void make_advance_roll(GameState& state, DiceSource& dice, Events& events);                  // 09.06, movement.cpp
void make_desperate_escape_hazard_rolls(GameState& state, DiceSource& dice, Events& events);  // 09.07, movement.cpp
void make_charge_roll(GameState& state, DiceSource& dice, Events& events);                   // 11.02, charge.cpp
void make_owed_battle_shock_roll(GameState& state, DiceSource& dice, Events& events);        // 01.07, command.cpp
// Random A (D-069), hit, wound, save and damage rolls, and [HAZARDOUS] hazard rolls (24.15); attack_flow.cpp.
void make_attack_roll(GameState& state, RollKind roll, DiceSource& dice, Events& events);
// The dice of the attack in progress's pending roll (RollDiceInfo::dice, ::expression, ::target); attack_flow.cpp.
void describe_attack_roll(const GameState& state, RollKind roll, RollDiceInfo& info);
// rolls.cpp: what roll `d` by `roller` rolls (roll_dice_info for a pending RollDice; D-096: window_info's next roll).
[[nodiscard]] RollDiceInfo describe_roll(const GameState& state, const decision::RollDice& d, Side roller);
// stratagems.cpp (D-096): the open AfterRoll window's roll as its event, judged from its dice now.
[[nodiscard]] event::RerolledRoll window_roll_result(const GameState& state);

// ---- stratagems.cpp: D-096 (M95) reaction windows (01.03.02) and stratagems (15) ----

// Called by each roll point once its dice are rolled and its event emitted: opens a window just after the roll if a
// side can use a stratagem there (the roll then waits in FlowState::window, `faces` parked in it), or applies the roll
// at once (as in M94). `batch`: the attack batch of an attack roll. `rerolled`: dice already re-rolled (Twin-linked's,
// 01.05.02).
// M147 (D-149): first the records' mandatory re-rolls (RollDice{Reroll} for the roller, while any is due), then a wound
// roll's [TWIN-LINKED] choice (24.38, D-072), then the window (open_roll_window).
void after_roll(GameState& state, RollKind roll, UnitId unit, std::size_t batch, std::vector<int> faces,
                std::vector<std::size_t> rerolled, Events& events);
// M147 (D-149): the window just after the roll, with no mandatory re-roll or Twin-linked choice before it (after
// Twin-linked's answer): opened if a side can use a stratagem or a record's optional re-roll there, else the roll is
// applied at once.
void open_roll_window(GameState& state, RollKind roll, UnitId unit, std::size_t batch, std::vector<int> faces,
                      std::vector<std::size_t> rerolled, Events& events);
// M147 (D-149): the RollDice{Reroll} answer: the records' mandatory re-rolls of the window's roll (its 1s).
void make_mandatory_rerolls(GameState& state, DiceSource& dice, Events& events);
// M147 (D-149): the window's RollDice{Reroll} (the dice due, the rules) for describe_roll.
void describe_mandatory_rerolls(const GameState& state, RollDiceInfo& info);
// M147 (D-149): the end of a phase, turn or battle round ends the record uses limited to it (01.03.01).
void end_rule_uses(GameState& state, RuleLimit scope);
// 08.03: opens the window just before the front battle-shock test's roll if Insane Bravery can be used there (15.04).
void offer_battle_shock_window(GameState& state);
// The open window's decision (the side whose turn it is in the window, 01.03.02), or nullopt.
[[nodiscard]] std::optional<PendingDecision> window_decision(const GameState& state);
// 15.01: the end of a phase ends both sides' per-phase records.
void end_phase_stratagems(GameState& state);

[[nodiscard]] std::vector<GameAction> legal_for(const GameState& state, const decision::UseStratagems& d);
[[nodiscard]] ValidationResult validate_details(const GameState& state, Side side, const action::UseStratagem& a);
[[nodiscard]] ValidationResult validate_details(const GameState& state, Side side,
                                                const action::DeclineStratagems& a);
void apply_details(GameState& state, Side side, const action::UseStratagem& a, DiceSource& dice, Events& events);
void apply_details(GameState& state, Side side, const action::DeclineStratagems& a, DiceSource& dice,
                   Events& events);
[[nodiscard]] ValidationResult validate_details(const GameState& state, Side side, const action::UseRule& a);
void apply_details(GameState& state, Side side, const action::UseRule& a, DiceSource& dice, Events& events);

// Each roll module: a roll's consequence (M94's code) once its window closes, or at once; and its event rebuilt from its
// dice after a re-roll.
void apply_move_roll(GameState& state, RollKind roll, const std::vector<int>& faces);  // Advance, Hazard (09.07)
void apply_charge_roll(GameState& state, const std::vector<int>& faces, Events& events);  // 11.02, charge.cpp
// M150 (D-152): `u`'s charge roll for the charge targets `targets`, with the records' modifiers for them (Eager for
// Vengeance); the roll as it stands without one.
// M163 (D-169): `widest`: the bound of every set drawn from `targets` (record_charge_bonus's).
[[nodiscard]] int charge_roll_for(const GameState& state, const Unit& u, const std::vector<UnitId>& targets,
                                  bool widest = false);
[[nodiscard]] event::ChargeRolled charge_roll_result(const GameState& state, UnitId unit,
                                                     const std::vector<int>& faces);
// RandomAttacks, Hit, Wound, Save, Damage and [HAZARDOUS]'s Hazard rolls; attack_flow.cpp.
void apply_attack_roll(GameState& state, RollKind roll, std::size_t batch, const std::vector<int>& faces,
                       Events& events);
[[nodiscard]] event::RerolledRoll attack_roll_result(const GameState& state, RollKind roll, std::size_t batch,
                                                     const std::vector<int>& faces);
// M147 (D-149): a wound roll's 24.38 choice after the records' mandatory re-rolls: parks the batch's wound rolls for
// the attacker (PendingWoundRerolls) when its profile has [TWIN-LINKED] and a failed wound roll not yet re-rolled;
// false otherwise. attack_flow.cpp.
[[nodiscard]] bool park_twin_linked_rerolls(GameState& state, std::size_t batch, const std::vector<int>& faces,
                                            const std::vector<std::size_t>& rerolled);
// M147 (D-149): the batch's hit or wound rolls judged from `faces`: the indices of those that failed (the "any" re-roll's
// convenience answer); attack_flow.cpp.
[[nodiscard]] std::vector<std::size_t> failed_attack_dice(const GameState& state, RollKind roll, std::size_t batch,
                                                          const std::vector<int>& faces);
// M147 (D-149): the model the current batch's save rolls are made for when the current allocation group (05.04) is one
// model on the battlefield, else nullopt (the roll is the unit's); attack_flow.cpp.
[[nodiscard]] std::optional<ModelId> save_roll_model(const GameState& state);
// M147 (D-149): the battle-shock roll in the window, applied (01.07, 08.03) or rebuilt from its dice; command.cpp.
void apply_battle_shock_faces(GameState& state, UnitId unit, const std::vector<int>& faces, Events& events);
[[nodiscard]] event::BattleShockRolled battle_shock_roll_result(const GameState& state, UnitId unit,
                                                                const std::vector<int>& faces);
// 15.04: the front battle-shock test (08.03) passes automatically (01.05.01): no dice; command.cpp.
void pass_battle_shock_automatically(GameState& state, UnitId unit, Events& events);
// D-099 (M97): 15.05 Explosives at the Shoot decision (10.02): why `side` can't use it on `target`, or nullopt; and the
// units it can target, in unit order (legal_for(Shoot) lists them after the Shoot templates).
// M149 (D-151): `cost`: the use's CP after 15.01.01's changes (absent: its own).
[[nodiscard]] std::optional<std::string> explosives_problem(const GameState& state, Side side, UnitId target,
                                                            std::optional<int> cost = std::nullopt);
[[nodiscard]] std::vector<UnitId> explosives_targets(const GameState& state, Side side);
// M149 (D-151): the Shoot decision's moment (10.02: your Shooting phase, no unit selected, no attack, window or effect).
[[nodiscard]] bool at_shoot_step(const GameState& state, Side side);
// The stratagem answers of the Shoot decision, after the Shoot templates: Explosives (each target, then with each
// 15.01.01 rule that can change its cost), then the faction stratagems used in your Shooting phase.
void append_shoot_step_stratagems(const GameState& state, Side side, std::vector<GameAction>& out);
// M150 (D-152): the Consolidate decision of `side` (12.07), where a stratagem used "just before a unit Consolidates"
// (Overrun) answers it; and those answers, appended to its legal actions.
[[nodiscard]] bool at_consolidate_step(const GameState& state, Side side);
void append_consolidate_step_stratagems(const GameState& state, Side side, std::vector<GameAction>& out);
// M181 (D-198, F1): the Pile In decision, as the Consolidate decision ("when a unit is selected to make a pile-in move").
[[nodiscard]] bool at_pile_in_step(const GameState& state, Side side);
// The review of M181 (D-198, F1): the unit whose Overrun's additional pile-in move (12.06) is `side`'s decision now.
[[nodiscard]] std::optional<UnitId> at_overrun_pile_in(const GameState& state, Side side);
void append_pile_in_step_stratagems(const GameState& state, Side side, std::vector<GameAction>& out);
// M150 (D-152): a Normal move instead of a consolidation move (Overrun): why `u` can't make one now, and its end.
[[nodiscard]] std::optional<std::string> normal_move_instead_problem(const GameState& state, const Unit& u);
void rule_move_instead_of_consolidation(GameState& state, UnitId unit, Events& events);
// M150 (D-152): a rule's Normal move of up to `inches` for `unit` (the movement sub-machine's MoveModels decisions),
// outside its Movement phase or instead of a consolidation move.
void begin_rule_move(GameState& state, UnitId unit, int inches, bool instead_of_consolidation, Events& events,
                     std::optional<UnitId> toward = std::nullopt);
// M160 (D-166, M4): a rule's Fall Back move of up to M (09.07) by the engaged `unit`, out of its Movement phase as a
// rule's Normal move (MoveInProgress::rule_fall_back): Ordered Retreat, or Desperate Escape where it must.
void begin_rule_fall_back(GameState& state, UnitId unit, Events& events);
// 15.12's EFFECT (D-097): Fights First until the end of the phase, and the next unit its player selects to fight. M175
// (D-191, F5): a record's "fight_next" step too.
void counteroffensive(GameState& state, UnitId unit);
// M160 (D-166, M6): a record's roll succeeded: `unit`, selected to Fall Back, must Remain Stationary instead (09.04).
void remain_stationary_instead(GameState& state, UnitId unit, Events& events);
// M150 (D-152): `unit` ended a move in the Movement phase (`type`: none for a set-up): ends_move fires once the move's
// After Moving decisions are made (with a record that has the trigger).
void note_move_ended(GameState& state, UnitId unit, std::optional<MoveType> type,
                     const MoveInProgress* move = nullptr);
// M150 (D-152): a record in play has trigger `t` (an effect's or a stratagem's WHEN).
[[nodiscard]] bool trigger_in_play(const GameState& state, RecordTrigger t);
// M168b (D-175): a has_shot rule in play reads its attacks' targets ("targets": Guns Blazing).
[[nodiscard]] bool shot_targets_read(const GameState& state);
// M162 (D-168): records the unit's use of a rule this phase (UnitPhaseFlags::rules_used), with a record reading it.
void note_rule_used(GameState& state, const RuleResolution& res);
// M150 (D-152): fires the move that ended (FlowState::ended_move) as ends_move.
void fire_move_ended(GameState& state, Events& events);
// M150 (D-152): a decision that follows a move's end first (24.35's D6, a battle-shock roll, 18.02's Embark).
[[nodiscard]] bool move_end_decision_pending(const GameState& state);

// ---- effects.cpp: D-099 (M97) the EFFECT of 15.05 Explosives and 15.06 Crushing Impact (FlowState::effect) ----

// 15.01 step 3: the stratagem's effect starts once its CP are paid (the selection, the roll, the mortal wounds follow).
void start_effect(GameState& state, Stratagem stratagem, UnitId unit);
// The decision the effect in progress needs (pure): the selection, the roll, then the enemy unit's and the unit's
// casualties (06.02); nullopt once there is nothing left to do (effect_progress then ends it).
[[nodiscard]] std::optional<PendingDecision> effect_decision(const GameState& state);
// Ends the effect in progress (its decisions are all answered, or the 1s are not inflicted: D-099 section 6).
void effect_progress(GameState& state, Events& events);
// 15.05 / 15.06 step 3: the effect's dice (RollDice{Explosives} or RollDice{CrushingImpact}): no window follows.
void make_effect_roll(GameState& state, DiceSource& dice, Events& events);
// The effect's roll for roll_dice_info (the dice, their number and the result each needs).
void describe_effect_roll(const GameState& state, RollDiceInfo& info);
// 06.02 for the effect's mortal wounds on `target` (the enemy unit or the stratagem's unit), with its player's
// casualty priority (D-013).
void resolve_effect_casualties(GameState& state, UnitId target, const std::vector<ModelId>& priority, Events& events);

[[nodiscard]] std::vector<GameAction> legal_for(const GameState& state, const decision::SelectModelAndEnemy& d);
[[nodiscard]] ValidationResult validate_details(const GameState& state, Side side,
                                                const action::SelectModelAndEnemy& a);
void apply_details(GameState& state, Side side, const action::SelectModelAndEnemy& a, DiceSource& dice,
                   Events& events);

// ---- unit_abilities.cpp: M104 (D-106) 24.12 Feel No Pain and 24.08 Deadly Demise ----

// A model of `before` (the unit as it was before the damage) is destroyed: ModelDestroyed, and its deadly demise queued
// (FlowState::deadly_demises) if the unit has the ability (an unreadable one is reported: UnreadableAbility).
void model_destroyed(GameState& state, const Unit& before, ModelId model, Events& events);
// M168 (D-174): 24.12's X with the records' conditional grants read (model_feel_no_pain's state form), for the damage
// functions; empty without a record in play (they then read the unit's own form, as before).
[[nodiscard]] FeelNoPainOf feel_no_pain_of(const GameState& state);
// UnreadableAbility for a unit whose only Feel No Pain can't be read, once it has had wounds to lose.
void report_unreadable_feel_no_pain(const Unit& unit, Events& events);
// M105 (D-107): UnreadableAbility for each target of `selections` whose only Stealth (24.33) or Lone Operative (24.24)
// can't be read (once per unit and ability), as the attacks are declared; nothing of it is applied.
void report_unreadable_target_abilities(const GameState& state, const std::vector<WeaponSelection>& selections,
                                        Events& events);
// M117 (D-119): UnreadableAbility for an attacking unit whose only Damaged (the app's 24.39) can't be read, as its
// attacks are declared; no -1 to hit comes from it.
void report_unreadable_damaged(const Unit& unit, Events& events);
// M105 (D-107): UnreadableAbility for each unit on the battlefield whose only Fights First (24.13) can't be read, as the
// Fight step begins; it is no Fights First unit by it.
void report_unreadable_fights_first(const GameState& state, Events& events);
// 06.02 with 24.12: a set of mortal wounds outside an attack batch waits for its Feel No Pain roll first.
[[nodiscard]] std::optional<PendingDecision> feel_no_pain_decision(const GameState& state);
void make_mortal_wounds_feel_no_pain_roll(GameState& state, DiceSource& dice, Events& events);
// M151 (D-153): app 05.04.05 Fight On Death (Death Frenzy): a model destroyed in the Fight step while a fight-on-death
// rule holds for its unit, which has not fought this phase, waits for its D6 (queue_fight_on_death: true when queued, and
// its removal's rules wait too); on a success it is back in its unit (FlowState::fighting_dead), which is forced to fight
// next, and removed once the unit's attacks are resolved, its fight ends or the phase ends.
[[nodiscard]] bool queue_fight_on_death(GameState& state, const Unit& before, const Model& model);
// M204 (D-234, DD1): `need`: its Deadly Demise's success kept when it was destroyed (a model kept in play first).
void model_removed(GameState& state, const Unit& before, const Model& model, Events& events, int need = 6);
// M204 (D-234, DD1): that success as `model` is destroyed now (its own rules', or the attacking weapon's).
[[nodiscard]] int destroyed_demise_need(const GameState& state, const Unit& before, const Model& model);
// M204 (D-234, SD1): a shoot on death queued for `model` (true when queued; read by queue_fight_on_death first).
[[nodiscard]] bool queue_shoot_on_death(GameState& state, const Unit& before, const Model& model);
// M167 (D-173): the name of the profile a selection made its attacks with (empty if its model is gone).
[[nodiscard]] std::string selected_profile_name(const GameState& state, UnitId attacker, const WeaponSelection& sel);
[[nodiscard]] bool fight_on_death_in_progress(const GameState& state);
[[nodiscard]] std::optional<PendingDecision> fight_on_death_decision(const GameState& state);
void describe_fight_on_death_roll(const GameState& state, RollDiceInfo& info);
void make_fight_on_death_roll(GameState& state, DiceSource& dice, Events& events);
// M159 (D-165, T13): a fight-on-death rule with no roll: the model is not removed (as a success, unrolled).
void fight_on_death_without_roll(GameState& state, Events& events);
void settle_fight_on_death(GameState& state, std::optional<int> roll, Events& events);
void remove_fighting_dead(GameState& state, UnitId unit, Events& events);
void remove_all_fighting_dead(GameState& state, Events& events);
// 24.08: whether the front deadly demise is being resolved now (none waits for an attack in progress: app 05.04.04).
[[nodiscard]] bool deadly_demise_in_progress(const GameState& state);
[[nodiscard]] std::optional<PendingDecision> deadly_demise_decision(const GameState& state);
// Ends the front deadly demise (or every one, once a side has no models: D-007).
void deadly_demise_progress(GameState& state, Events& events);
// M168 (D-174): fires the deadly_demise moment for the front deadly demise once (before its D6), with a stratagem of it
// in play: true if it did. Then its window and rules resolve before the D6 (deadly_demise_waits_for_rules).
// M168 (D-174): a faction stratagem in play reads the units that lost wounds to an attacking unit's attacks (a has_shot
// TARGET's "wounded"): the attack flow keeps them (AttackFlow::wounded).
bool stratagem_reads_wounded(const GameState& state);
bool offer_deadly_demise(GameState& state, Events& events);
// M168 (D-174): a "retaliate" block's dice for `attacker` (n attacks allocated to, or models destroyed of, `target`),
// and the retaliations queued once `attacker`'s attacks are resolved.
void note_retaliation(GameState& state, UnitId attacker, const Unit& target, RetaliatePer per, WeaponKind kind, int n,
                      const Unit* victim_unit = nullptr, const Model* victim = nullptr);
void queue_retaliations(GameState& state, UnitId attacker);
// M210 (D-240, LA3): the wounds the models of a unit just lost (`before`: the unit as it stood; `steps`: the damage of each
// attack or mortal wound, in order), counted for the opposing "enemy_wound_lost" retaliations of the units it was engaged
// with as each was inflicted (CALLOUS SACRIFICE).
void note_wounds_lost(GameState& state, const Unit& before, const std::vector<DamageResult>& steps);
[[nodiscard]] bool deadly_demise_waits_for_rules(const GameState& state);
void make_deadly_demise_roll(GameState& state, RollKind roll, DiceSource& dice, Events& events);
void describe_deadly_demise_roll(const GameState& state, RollKind roll, RollDiceInfo& info);
// The mortal wounds the front deadly demise owes `target` now (for the casualty preview), 0 if none.
[[nodiscard]] int deadly_demise_mortal_wounds_owed(const GameState& state, UnitId target);
void resolve_deadly_demise_casualties(GameState& state, UnitId target, const std::vector<ModelId>& priority,
                                      Events& events);
[[nodiscard]] std::vector<GameAction> legal_for(const GameState& state, const decision::SelectDeadlyDemise& d);
[[nodiscard]] ValidationResult validate_details(const GameState& state, Side side, const action::SelectDeadlyDemise& a);
void apply_details(GameState& state, Side side, const action::SelectDeadlyDemise& a, DiceSource& dice, Events& events);

// ---- pre_battle.cpp: M106 (D-108) the Resolve Pre-battle Abilities step (24.31, 24.32) ----

// After deployment (the last set-up, or start_game with nothing to set up): the PreBattle stage when a unit can make a
// scout move (FlowState::pre_battle), else battle round 1 as before (start_first_battle_round). The caller then
// advances.
void start_pre_battle_or_first_round(GameState& state, DiceSource& dice, Events& events);
// The decision the PreBattle stage needs (pure) while no scout move is in progress: the next side's
// PreBattleAbilities, or nullopt once every unit is resolved.
[[nodiscard]] std::optional<PendingDecision> pre_battle_decision(const GameState& state);
// A scout move was committed and stands: the unit's pre-battle ability is resolved.
void scout_move_committed(GameState& state, UnitId unit);
[[nodiscard]] std::vector<GameAction> legal_for(const GameState& state, const decision::PreBattleAbilities& d);
[[nodiscard]] ValidationResult validate_details(const GameState& state, Side side, const action::StartScoutMove& a);
[[nodiscard]] ValidationResult validate_details(const GameState& state, Side side, const action::SkipScoutMove& a);
void apply_details(GameState& state, Side side, const action::StartScoutMove& a, DiceSource& dice, Events& events);
void apply_details(GameState& state, Side side, const action::SkipScoutMove& a, DiceSource& dice, Events& events);
// D-108: an older state's Scouts (24.31) or Infiltrators (24.20) instance that can't be read (UnreadableAbility).
void report_unreadable_scouts(const GameState& state, Events& events);
void report_unreadable_infiltrators(const Unit& unit, Events& events);

// ---- reserves.cpp: M110 (D-112) strategic reserves (20, 24.09, 15.07, 24.31) ----

// Takes unit `id` out of `from` (GameState::undeployed or GameState::reserves) and puts it into `units` at its id
// position (`units` stays in id order).
Unit& move_onto_battlefield(GameState& state, std::vector<Unit>& from, UnitId id);
// 09.02.01 / 20.03: from battle round 2 the Move Units step also waits for `side`'s units in strategic reserves that
// have not been selected to move this phase.
[[nodiscard]] bool reserves_to_select(const GameState& state, Side side);
// 09.02 / 20.04: the Move Units answers for `side`'s units in strategic reserves (from battle round 2, each not selected
// to move this phase): StartMove RemainStationary (it stays in reserves), its proposal DeployUnit, the template.
void append_reserves_moves(const GameState& state, Side side, std::vector<GameAction>& out);
// 09.02 / 20.03: StartMove for a unit in strategic reserves (only Remain Stationary, from battle round 2).
[[nodiscard]] ValidationResult validate_reserves_move(const GameState& state, Side side, const Unit& unit,
                                                      const action::StartMove& a);
void apply_reserves_move(GameState& state, UnitId unit, Events& events);
// D-112: a DeployUnit answering a decision other than DeployUnits (an ingress move in Move Units, 15.07's IngressMove,
// 24.31's set-up in PreBattleAbilities), or DeployUnits for a unit in reserves (refused: 20.01).
[[nodiscard]] ValidationResult validate_reserves_set_up(const GameState& state, Side side, const action::DeployUnit& a);
void apply_reserves_set_up(GameState& state, Side side, const action::DeployUnit& a, Events& events);
// 15.07 Rapid Ingress's EFFECT: its unit's IngressMove decision while FlowState::ingress is set.
[[nodiscard]] std::optional<PendingDecision> ingress_decision(const GameState& state);
[[nodiscard]] std::vector<GameAction> legal_for(const GameState& state, const decision::IngressMove& d);
// 20.03 / app 20.01.02: on entering the End of Battle Round step of battle round 3 (or of the battle's last round), each
// unit still in strategic reserves is destroyed (ReservesDestroyed, UnitDestroyed).
void destroy_reserves_at_end_of_round(GameState& state, Events& events);
// M114 (D-116): 23.02: on leaving the End of Turn step, the opponent's AIRCRAFT units on the battlefield are placed in
// strategic reserves as repositioned units (20.02; AircraftPlacedInReserves), except at the end of the final turn.
void place_aircraft_in_reserves(GameState& state, Events& events);
// 20.02: removes unit `id` (on the battlefield) into strategic reserves as a repositioned unit; its side. M160 (D-166):
// `end_turn_flags` false keeps its turn flags (a rule's removal).
Side place_into_reserves(GameState& state, UnitId id, bool end_turn_flags);
// M160 (D-166, R1): a record's "to_reserves" step: unit `id` is removed from the battlefield and placed into strategic
// reserves (UnitPlacedInReserves, naming `rule`); nothing for a unit no longer on the battlefield.
void remove_into_reserves(GameState& state, UnitId id, const std::string& rule, Events& events);

// ---- transports.cpp: M111 (D-113) Transports (18) and Firing Deck (24.14) ----

// The unit with this id wherever it is (on the battlefield, waiting to be set up, in reserves, embarked), or nullptr.
[[nodiscard]] Unit* find_any_unit(GameState& state, UnitId id);
// 09.02.01: the Move Units step also waits for `side`'s embarked units not yet selected to move whose TRANSPORT is on
// the battlefield.
[[nodiscard]] bool embarked_to_select(const GameState& state, Side side);
// 09.02 / 18.04: their answers: StartMove RemainStationary (it stays embarked), StartDisembark in the mode 18.04 gives
// (and Combat when no Tactical set-up is found).
void append_embarked_moves(const GameState& state, Side side, std::vector<GameAction>& out);
[[nodiscard]] ValidationResult validate_embarked_move(const GameState& state, Side side, const EmbarkedUnit& e,
                                                      const action::StartMove& a);
void apply_embarked_move(GameState& state, UnitId unit, Events& events);
// 18.04 Tactical: the normal or advance move that follows the set-up (FlowState::disembarked_move).
[[nodiscard]] std::optional<PendingDecision> disembarked_move_decision(const GameState& state);
[[nodiscard]] std::vector<GameAction> legal_for(const GameState& state, const decision::DisembarkedMove& d);
[[nodiscard]] ValidationResult validate_disembarked_move(const GameState& state, Side side, const action::StartMove& a);
void apply_disembarked_move(GameState& state, const action::StartMove& a, DiceSource& dice, Events& events);
// 18.02: after a committed normal, advance or fall-back move, the Embark decision if a TRANSPORT can take the unit.
void offer_embark(GameState& state, UnitId unit);
// M174b (D-189, TP1): a rule's embark and disembark steps.
void offer_rule_embark(GameState& state, UnitId unit, int within_in);
// M204 (D-234, EM1): a rule's embark step of 18.02's form (declinable; its TRANSPORTs' filter and distance by `step`).
void offer_rule_embark_within(GameState& state, UnitId unit, RuleBlockRef step, std::optional<UnitId> charging);
// M181b (D-199, F1): `unit` embarks within `transport` now (18.02's removal: its action ends, it leaves the battlefield):
// the Embark decision's answer, and a rule's embark of the unit it selected (Combat Embarkation).
void embark_unit(GameState& state, Side side, UnitId unit, UnitId transport, Events& events);
bool queue_rule_disembark(GameState& state, UnitId unit, Events& events);
// M174b (D-189, TP1): a disembark move just selected waits for the rules its selection triggered (Aggressive
// Disembarkation's window) before its first step.
[[nodiscard]] bool disembark_waits_for_rules(const GameState& state);
[[nodiscard]] std::optional<PendingDecision> embark_decision(const GameState& state);
[[nodiscard]] std::vector<GameAction> legal_for(const GameState& state, const decision::Embark& d);
[[nodiscard]] ValidationResult validate_details(const GameState& state, Side side, const action::Embark& a);
void apply_details(GameState& state, Side side, const action::Embark& a, DiceSource& dice, Events& events);
[[nodiscard]] ValidationResult validate_details(const GameState& state, Side side, const action::DeclineEmbark& a);
void apply_details(GameState& state, Side side, const action::DeclineEmbark& a, DiceSource& dice, Events& events);
[[nodiscard]] ValidationResult validate_details(const GameState& state, Side side, const action::StartDisembark& a);
void apply_details(GameState& state, Side side, const action::StartDisembark& a, DiceSource& dice, Events& events);
[[nodiscard]] ValidationResult validate_details(const GameState& state, Side side, const action::CancelDisembark& a);
void apply_details(GameState& state, Side side, const action::CancelDisembark& a, DiceSource& dice, Events& events);
// The disembark in progress (18.04, or the front emergency disembark, 18.05): its hazard rolls, their casualties, its
// set-up; nullopt when it needs progress (its unit destroyed, or the game ending: D-007).
[[nodiscard]] std::optional<PendingDecision> disembark_decision(const GameState& state);
void disembark_progress(GameState& state, Events& events);
void make_disembark_hazard_rolls(GameState& state, DiceSource& dice, Events& events);
void apply_disembark_hazard_roll(GameState& state, const std::vector<int>& faces);
[[nodiscard]] int disembark_mortal_wounds_owed(const GameState& state, UnitId unit);
void resolve_disembark_casualties(GameState& state, const std::vector<ModelId>& priority, Events& events);
[[nodiscard]] std::vector<GameAction> legal_for(const GameState& state, const decision::DisembarkSetUp& d);
[[nodiscard]] std::vector<GameAction> legal_for(const GameState& state, const decision::EmergencyDisembark& d);
[[nodiscard]] ValidationResult validate_disembark_set_up(const GameState& state, Side side, const action::DeployUnit& a);
void apply_disembark_set_up(GameState& state, Side side, const action::DeployUnit& a, Events& events);
[[nodiscard]] ValidationResult validate_emergency_cannot(const GameState& state, Side side, const action::CannotSetUp& a);
void apply_emergency_cannot(GameState& state, Side side, const action::CannotSetUp& a, Events& events);
// 18.03 / 18.05: a TRANSPORT model of `before` was destroyed: an emergency disembark owed by each unit embarked within it.
void queue_emergency_disembarks(GameState& state, const Unit& before, const Model& transport_model, Events& events);
// M168b (D-175): the Rapid Disembarks a TRANSPORT's arrival_disembark rule (Aerial Seeding) owes as it arrives outside its
// player's Move Units step (a Rapid Ingress): queued with the emergency disembarks.
void queue_arrival_disembarks(GameState& state, const Unit& transport, Events& events);
// 20.03: the units embarked within a TRANSPORT destroyed in strategic reserves are destroyed with it.
void destroy_embarked_within(GameState& state, UnitId transport, Events& events);
// 24.14: a Shoot of a TRANSPORT with units embarked: step 3's weapons appended to its model (FlowState::firing_deck),
// step 4's flag on the embarked units; and the weapons removed once its attacks are resolved.
void begin_firing_deck(GameState& state, const action::Shoot& a, Events& events);
void end_firing_deck(GameState& state);

// ---- unit_actions.cpp: 16.01 Performing Actions (M108, D-110) ----

// The StartAction answers of the Shoot decision (10.02) for `side`, after its Shoot templates and 15.05 Explosives.
void append_start_actions(const GameState& state, Side side, std::vector<GameAction>& out);
[[nodiscard]] ValidationResult validate_details(const GameState& state, Side side, const action::StartAction& a);
void apply_details(GameState& state, Side side, const action::StartAction& a, DiceSource& dice, Events& events);
// 16.01: the unit stops performing its action without completing it (no-op when it performs none).
void end_action(GameState& state, Unit& unit, std::string reason, Events& events);
// 16.01 Completing an Action: a committed move of `type` by `unit` (excluding pile-in and consolidation moves).
void action_after_move(GameState& state, UnitId unit, MoveType type, Events& events);
// 01.07 / FAQ Q16: the unit has just made a battle-shock roll; battle-shocked, it stops performing its action.
// M202 (D-232, OR1): and the Orders affecting it cease (orders_after_battle_shock).
void action_after_battle_shock(GameState& state, Unit& unit, Events& events);
// M202 (D-232): engine/orders.cpp. The Order `d` made to affect `units` (OR1, OR4: renewed, replacing the oldest beyond
// the unit's limit unless `in_addition`, with the Orders that come with it), with its OrderIssued event; an Order
// counted against its OFFICER's allowance (OR2, OR3: GameState::orders_issued, the once-per blocks it spends); limited
// Orders blocks spent (their effect's limit, or once per battle for "next" ones); a battle-shocked unit's Orders ended
// (OR1, unless OR4's "order_lasting" keeps them).
void make_order_active(GameState& state, Side side, const OrderRef& d, const std::vector<UnitId>& units, bool in_addition,
                       const std::string& rule, std::optional<UnitId> issuer, std::optional<ModelId> officer,
                       Events& events);
void record_issued_order(GameState& state, Side side, const OrderIssue& issue, bool uncounted);
void spend_order_blocks(GameState& state, Side side, UnitId unit, const std::vector<RuleBlockRef>& blocks, bool next);
void orders_after_battle_shock(GameState& state, const Unit& unit, Events& events);
// M207 (D-237): a choice kept as `as` made anew by `rule`'s unit: the "next" Orders blocks held while it is chosen are
// about the next Order from now (their earlier uses are forgotten: Decisive Command, chosen each Command phase).
void renew_next_orders(GameState& state, const TriggeredRule& rule, const std::string& as);
// 16.01: the End of Turn step's completions (COMPLETES "end of the turn"), then the turn's USE LIMIT counts end.
void complete_actions_at_end_of_turn(GameState& state, Events& events);
// M120 (D-122): in the End of Turn step, after 03.03, the first unit (in unit order) whose completing action's EFFECT
// removes an operation marker while there is one on the battlefield: its player selects it.
[[nodiscard]] std::optional<PendingDecision> remove_marker_decision(const GameState& state);
[[nodiscard]] std::vector<GameAction> legal_for(const GameState& state, const decision::RemoveOperationMarker& d);
[[nodiscard]] ValidationResult validate_details(const GameState& state, Side side, const action::RemoveOperationMarker& a);
void apply_details(GameState& state, Side side, const action::RemoveOperationMarker& a, DiceSource& dice, Events& events);
// M120 (D-122): a phase ends: the USE LIMIT's "this phase" subjects are cleared.
void end_phase_actions(GameState& state);

// ---- card_rules.cpp: M122 (D-124) the cards' rules beyond scoring; each a no-op without a card rule ----

// The moment `when` comes for `side`: their cards' rules of that moment are owed (Mission::selections_due), in card and
// rule order, one per tagged friendly unit for a rule that selects for each.
void queue_card_selections(GameState& state, CardRuleWhen when, Side side);
// M127 (D-129): the same for one card, Mission::cards[card] (a secondary card's WHEN DRAWN selections).
void queue_card_rule_selections(GameState& state, std::size_t card, CardRuleWhen when);
// The step ends: the selections still owed are dropped.
void clear_card_selections(GameState& state);
// The first owed selection with something to select, as its player's decision (SelectCardItems).
[[nodiscard]] std::optional<PendingDecision> card_selection_decision(const GameState& state);
[[nodiscard]] std::vector<GameAction> legal_for(const GameState& state, const decision::SelectCardItems& d);
[[nodiscard]] ValidationResult validate_details(const GameState& state, Side side, const action::SelectCardItems& a);
void apply_details(GameState& state, Side side, const action::SelectCardItems& a, DiceSource& dice, Events& events);
// "Each time a friendly unit destroys a unit": `by` (still on the battlefield) gets its card rules' tag.
void card_rules_unit_destroyed(GameState& state, UnitId by, Events& events);
// "Each time a friendly unit ends a move": its card rules' effects (Surveil the Foe: the opponent's markers removed).
void card_rules_move_ended(GameState& state, UnitId unit, Events& events);

// ---- secondaries.cpp: M127 (D-129) the secondary missions; each a no-op without a secondary deck ----

// Step 6 (Stage::SelectSecondaries): the next player to choose (Side A first), or nullopt once both have.
[[nodiscard]] std::optional<PendingDecision> secondary_choice_decision(const GameState& state);
[[nodiscard]] std::vector<GameAction> legal_for(const GameState& state, const decision::ChooseSecondaryMissions& d);
[[nodiscard]] ValidationResult validate_details(const GameState& state, Side side, const action::ChooseSecondaryMissions& a);
void apply_details(GameState& state, Side side, const action::ChooseSecondaryMissions& a, DiceSource& dice, Events& events);
// What a player owes in the current step (Secondaries::due): the start of their Command phase's two draws, the end of
// it's swap, an achieved card at the end of a turn or of the last battle round, the turn player's discards.
void queue_secondary_draws(GameState& state, Side side);
void queue_secondary_swap(GameState& state, Side side);
void queue_secondary_achieve(GameState& state, std::size_t card, ScoringMoment moment);
void queue_secondary_discard(GameState& state, Side side);
// The step ends: what is still owed is dropped.
void clear_secondary_dues(GameState& state);
// The first due that applies, as its player's decision (RollDice{SecondaryDraw} or ResolveSecondary).
[[nodiscard]] std::optional<PendingDecision> secondary_decision(const GameState& state);
// The answer to RollDice{SecondaryDraw}: the card drawn, then its WHEN DRAWN.
void make_secondary_draw(GameState& state, Side side, DiceSource& dice, Events& events);
[[nodiscard]] std::vector<GameAction> legal_for(const GameState& state, const decision::ResolveSecondary& d);
[[nodiscard]] ValidationResult validate_details(const GameState& state, Side side, const action::ResolveSecondary& a);
void apply_details(GameState& state, Side side, const action::ResolveSecondary& a, DiceSource& dice, Events& events);
// WHEN DRAWN's redraw of `side`'s card `name`: discarded or (once the new card is drawn) shuffled back.
void secondary_redraw(GameState& state, Side side, const std::string& name, Events& events);
// In the End of Turn step of a game with a secondary deck, once the step's decisions are made: its rules run (once),
// queuing the secondary missions' decisions. Returns true when it did something.
[[nodiscard]] bool secondary_progress(GameState& state, Events& events);

// ---- mission_sequence.cpp: M126 (D-128) the Companion's mission sequence (Stage::DetermineRoles, DetermineFirstTurn) ----

// Entering DetermineRoles or DetermineFirstTurn: a roll-off starts (FlowState::roll_off).
void start_roll_off(GameState& state);
// The decision the stage needs (pure): each player's roll-off D6 (Side A first), then step 5's ChooseAttacker for the
// winner; nullopt once the step is done (the stage then ends).
[[nodiscard]] std::optional<PendingDecision> roll_off_decision(const GameState& state);
// The answer to RollDice{RollOff}: `side`'s D6. Once both have rolled: the winner, or on a tie both roll again; step
// 10's winner takes the first turn.
void make_roll_off_roll(GameState& state, Side side, DiceSource& dice, Events& events);
[[nodiscard]] std::vector<GameAction> legal_for(const GameState& state, const decision::ChooseAttacker& d);
[[nodiscard]] ValidationResult validate_details(const GameState& state, Side side, const action::ChooseAttacker& a);
void apply_details(GameState& state, Side side, const action::ChooseAttacker& a, DiceSource& dice, Events& events);

// ---- mission_state.cpp: M119 (D-121) the turn history; each a no-op in a game without mission state ----

// 07.02 Start of Turn: drops the records older than the previous turn, ends the turn player's tags that last "until the
// start of your next turn" (TagRemoved), and records control and the units' places at the start of the turn.
void record_turn_start(GameState& state, Events& events);
// A model of `before` (the unit as it was, the model still in it) is destroyed (03.03's removals too).
void record_model_destroyed(GameState& state, const Unit& before, ModelId model);
// Every unit destroyed goes through here: UnitDestroyed, and the record: `by` the unit that destroyed it (none when it
// is the unit itself), `on_battlefield` false for a unit destroyed in strategic reserves, embarked or not set up.
// M159 (D-165): `last`, the unit's last model destroyed (05.04.06: a destroyed trigger's distances are measured to it).
void unit_destroyed(GameState& state, UnitId unit, std::optional<UnitId> by, bool on_battlefield, Events& events,
                    const Model* last = nullptr);
// Who inflicts the mortal wounds now resolved on `victim` (06.02), read from the flow in OrderCasualties' order: a
// disembark's hazards (none), a deadly demise (its model's unit, own decision), a stratagem's effect (its unit), an
// attack (the attacking unit); none for the victim itself (hazards, Crushing Impact's 1s) or a move (Desperate Escape).
[[nodiscard]] std::optional<UnitId> mortal_wounds_cause(const GameState& state, UnitId victim);
// The Companion's "Leaves the Battlefield": the unit embarked (18.02) or was removed (23.02).
void record_left_battlefield(GameState& state, const Unit& unit, LeftHow how);
// 16.01: the unit completed the action.
void record_action_completed(GameState& state, UnitId unit, Side side, std::size_t action);
// The End of Turn step's last rule: the tags that last "until the end of the turn" end (TagRemoved).
void expire_end_of_turn_tags(GameState& state, Events& events);

// ---- surging.cpp: 21.01 / 21.02 surge moves (M113, D-115) ----

// 21.01: at the start of a unit's attacks: in the Shoot step of its Shooting phase, in a game with surge rules, each
// enemy unit with a rule (its models and wounds now) into AttackFlow::surge_watch.
void watch_surges(const GameState& state, AttackFlow& f);
// A batch at `target` scored a hit (its hit rolls stand).
void mark_surge_hit(AttackFlow& f, UnitId target);
// The attacks are resolved: each watched unit whose rule's condition holds is offered a surge move (FlowState::surges).
void queue_surges(GameState& state, const AttackFlow& f, Events& events);
// An offer waits and no attack or move is in progress.
[[nodiscard]] bool surge_offer_pending(const GameState& state);
// The first offer's decision (SurgeMove, or its distance roll), or nullopt when it lapses (surge_progress).
[[nodiscard]] std::optional<PendingDecision> surge_decision(const GameState& state);
void surge_progress(GameState& state, Events& events);
[[nodiscard]] std::vector<GameAction> legal_for(const GameState& state, const decision::SurgeMove& d);
[[nodiscard]] ValidationResult validate_details(const GameState& state, Side side, const action::StartSurgeMove& a);
[[nodiscard]] ValidationResult validate_details(const GameState& state, Side side, const action::DeclineSurgeMove& a);
void apply_details(GameState& state, Side side, const action::StartSurgeMove& a, DiceSource& dice, Events& events);
void apply_details(GameState& state, Side side, const action::DeclineSurgeMove& a, DiceSource& dice, Events& events);
// 21.02 MAXIMUM DISTANCE: the distance roll (RollDice Surge), then the move starts.
void make_surge_roll(GameState& state, DiceSource& dice, Events& events);
void describe_surge_roll(const GameState& state, RollDiceInfo& info);
// M168b (D-175): the surge distance as it stands once its window closes (a record's re-roll), and its event rebuilt.
void apply_surge_roll(GameState& state, const std::vector<int>& faces, Events& events);
[[nodiscard]] event::RerolledRoll surge_roll_result(const GameState& state, const std::vector<int>& faces);
// The surge move ended (the offer is resolved), or was reverted (back to the offer, D-005).
void surge_move_committed(GameState& state);
void surge_move_reverted(GameState& state);
// 21.02 "has not moved this phase": a move's set-up (ingress, disembark) in a game with surge rules.
void mark_moved(GameState& state, Unit& unit);

// ---- movement.cpp: 21.03 taking to the skies (M113, D-115) ----
[[nodiscard]] std::vector<GameAction> legal_for(const GameState& state, const decision::TakeToTheSkies& d);
[[nodiscard]] ValidationResult validate_details(const GameState& state, Side side, const action::TakeToTheSkies& a);
void apply_details(GameState& state, Side side, const action::TakeToTheSkies& a, DiceSource& dice, Events& events);
// M115 (D-117): 24.35 Super-Heavy Walker: the GainMobile declaration (movement.cpp), and the D6 when the move ends.
[[nodiscard]] std::vector<GameAction> legal_for(const GameState& state, const decision::GainMobile& d);
[[nodiscard]] ValidationResult validate_details(const GameState& state, Side side, const action::GainMobile& a);
void apply_details(GameState& state, Side side, const action::GainMobile& a, DiceSource& dice, Events& events);
[[nodiscard]] std::optional<PendingDecision> mobile_roll_decision(const GameState& state);
void make_mobile_roll(GameState& state, DiceSource& dice, Events& events);
// M181 (D-198, F1): a pile-in or consolidation move's random distance a record sets (movement.cpp).
void make_fight_move_roll(GameState& state, DiceSource& dice, Events& events);
void describe_fight_move_roll(const GameState& state, RollDiceInfo& info);

// ---- triggered_rules.cpp: M148 (D-150) the records' triggered rules ----

// What happened: the trigger's kind, its unit (selected, that has shot, destroyed, that used the rule, attacked), the
// rule used (by name), the model an attack is allocated to, and each attacking model with a unit its attacks hit.
struct Trigger {
    RecordTrigger kind = RecordTrigger::StartOfTurn;
    std::optional<UnitId> unit;
    std::string rule;
    std::optional<ModelId> model;                     // attack_allocated: the model the attack is allocated to
    std::vector<std::pair<ModelId, UnitId>> hits;     // has_shot: each attacking model and a unit its batch hit
    std::vector<ModelId> shooters;                    // has_shot: the models that made the attacks
    std::optional<MoveType> move;                     // M150 (D-152) ends_move: the move (none: a set-up)
    // M159 (D-165): the other unit a trigger is about (destroys_unit / destroys_model: the victim's; model_destroyed:
    // the destroyer's; targeted: the attacker's), the model destroyed (destroys_model, model_destroyed; destroyed: the
    // unit's last model, 05.04.06), a set-up's kind, a test's outcome (test_taken; rule_used: the rule's own last test),
    // and the enemy units and models those attacks destroyed (has_shot, has_fought).
    std::optional<UnitId> other;
    std::optional<Model> victim;
    std::optional<RecordSetUp> how;
    bool tested = false;
    bool battle_shock = false;
    bool passed = false;
    int result = 0;
    std::vector<AttackVictim> destroyed;
    std::vector<std::pair<ModelId, UnitId>> psychic_hits;  // has_shot / has_fought: the hits of [PSYCHIC] attacks
    std::vector<std::string> hit_profiles;  // M167 (D-173): the profile's name of each of `hits`, in its order
    std::vector<std::vector<WeaponAbility>> hit_abilities;  // M203 (D-233, AT3): the profile's own abilities, likewise
    std::vector<UnitId> wounded;            // M168 (D-174): has_shot: the units that lost wounds to the attacks
    std::string weapon;                     // M168 (D-174) destroys_model: the destroying attack's weapon (profile name)
    std::vector<UnitId> moved_over;         // M168b (D-175) ends_move: the enemy units the move passed over
    std::vector<UnitId> left;               // M176 (D-192, F6) ends_move: a fall back's engaged enemy units as it began
    std::vector<UnitId> targets;            // M168b (D-175) has_shot: the units the attacks targeted (Select Targets)
    std::vector<Unit> targeted;             // M168b (D-175) has_shot: those units as they were when targeted
    // M162 (D-168): rule_used: the used rule's choice (0-based; kEveryOption: every option), none without one.
    std::optional<std::uint32_t> option;
    // M173 (D-180): rule_used: the Combat Doctrines the used rule made active (TriggeredRule::doctrines).
    std::vector<std::string> doctrines;
    // M181 (D-198, F6): opponent_gains_cp: the side that gained CP (the rules of its opponent hear it).
    std::optional<Side> gained_by;
    // M181 (D-198), M209 (D-239): has_shot, targets_selected: each attacking model, a unit it targeted, its profile.
    std::vector<std::pair<ModelId, UnitId>> aimed;
    std::vector<std::string> aimed_profiles;
};
// M209 (D-239, F2): `t`'s aimed models, targets and profiles from the unit's selected attacks (has_shot, targets_selected).
void note_aimed(const GameState& state, UnitId attacker, const std::vector<WeaponSelection>& selections, Trigger& t);
// The window a trigger's optional rules are offered in.
[[nodiscard]] WindowTiming trigger_window(RecordTrigger kind);
// The rules `t` triggers, in attachment order (each its side's).
[[nodiscard]] std::vector<TriggeredRule> triggered_rules(const GameState& state, const Trigger& t);
// Fires `t`: queues the rules it triggers in 01.03.02's order (the active player's mandatory ones, a window of their
// optional ones and stratagems, then the opposing player's), at the queue's front with `front`. False (and nothing
// queued) when it triggers none, or no record is in play: the caller then opens its D-096 window as before.
bool fire_trigger(GameState& state, const Trigger& t, Events& events, bool front = false);
// M159 (D-165, T12): "each time an enemy unit targets this unit": a targeted trigger for each unit `attacker`'s
// `selections` target, in unit order (10.02, 12.04). False when nothing triggers.
// `front`: queued ahead of the rules already waiting (M168b, D-175: new targets selected while the attacks go on).
bool fire_targeted(GameState& state, UnitId attacker, const std::vector<WeaponSelection>& selections, Events& events,
                   bool front = false);
// 04.03.03: `attacker`'s weapons whose targets were gone have selected new ones (`selections`), before their attacks: the
// attacking unit's own mandatory targets_selected rules (M209, D-239 F2: Tremor Quake), then the new targets' targeted
// ones (fire_targeted), ahead of the rules already waiting. No stratagem window: 15's "has selected its targets" is the
// Select Targets step's.
bool fire_retargeted(GameState& state, UnitId attacker, const std::vector<WeaponSelection>& selections, Events& events);
// M159 (D-165): the triggers of a model destroyed (model_destroyed, destroys_model) and the attacks' victims, called by
// model_destroyed while the model's unit is on the battlefield.
void model_destroyed_triggers(GameState& state, const Unit& before, const Model& model, Events& events);
// M159 (D-165, T2): "each time this unit destroys an enemy unit": a destroys_unit trigger for `by`.
void unit_destroyed_triggers(GameState& state, UnitId unit, std::optional<UnitId> by, Events& events,
                             const Model* last = nullptr);
// M159 (D-165, T10): "each time a unit takes a Battle-shock / Leadership test": a test_taken trigger.
void test_taken(GameState& state, UnitId unit, bool battle_shock, bool passed, Events& events);
// As fire_trigger, falling back to open_window(timing, unit) when nothing triggers (the sites D-097/D-114 opened).
void fire_or_open_window(GameState& state, const Trigger& t, WindowTiming timing, Events& events);
// Whether the triggered rules (or a shooting deferred for them) have work now.
[[nodiscard]] bool triggered_rules_pending(const GameState& state);
// The decision the triggered rule being resolved needs (pure), or nullopt if progress can move on.
[[nodiscard]] std::optional<PendingDecision> triggered_rule_decision(const GameState& state);
// One step of automatic work: the queue's head opened or started, a step resolved, a deferred shooting started.
void triggered_rule_progress(GameState& state, Events& events);
// 01.02.02: the persisting effects that last until `lifetime` ends (UntilYourNextCommandPhase: `side`'s).
void end_rule_effects(GameState& state, RuleLifetime lifetime, Side side, std::optional<UnitId> only = std::nullopt);
// M158 (D-164): the end-of lifetimes' turn or phase has started (UntilEndOfYourNextFightPhase: `side`'s Fight phase;
// UntilEndOfOpponentsNextTurn: `side`'s turn, for the other player's effects).
void arm_rule_effects(GameState& state, RuleLifetime lifetime, Side side);
// M158 (D-164): each unit the selections target was selected as the target of attacks this phase (records in play).
void mark_targeted(GameState& state, const std::vector<WeaponSelection>& selections);
// M158 (D-164): `unit`'s effects of that lifetime end ("until this unit has shot").
void end_unit_rule_effects(GameState& state, RuleLifetime lifetime, UnitId unit);
// The window's optional triggered rules `side` can use now (stratagems.cpp's offers).
[[nodiscard]] std::vector<TriggeredRule> triggered_options(const GameState& state, Side side, const StratagemWindow& w);
[[nodiscard]] std::optional<std::string> triggered_use_problem(const GameState& state, Side side,
                                                               const StratagemWindow& w, const action::UseRule& a);
// UseRule in a trigger's window: the window is set aside (queued at the front) while the rule is resolved; in an
// AttackAllocated window the attack's D is set to 0 (the window carries the attack's index in `batch`).
void use_triggered_rule(GameState& state, Side side, const action::UseRule& a, Events& events);
// The RollDice answers of RuleTest, RuleMortalWounds and RuleRoll.
void make_rule_roll(GameState& state, RollKind roll, DiceSource& dice, Events& events);
void describe_rule_roll(const GameState& state, RollDiceInfo& info);
// OrderCasualties for the rule's mortal wounds (06.02).
[[nodiscard]] bool rule_casualties_pending(const GameState& state);
void resolve_rule_casualties(GameState& state, const std::vector<ModelId>& priority, Events& events);
[[nodiscard]] int rule_mortal_wounds_owed(const GameState& state);
// Resilient Organism: the "attack allocated" rule `target`'s player can use for an attack allocated to `model`.
[[nodiscard]] std::optional<TriggeredRule> allocation_rule(const GameState& state, const Unit& target, ModelId model);
[[nodiscard]] bool allocation_rule_possible(const GameState& state, const Unit& target);
void open_allocation_window(GameState& state, UnitId target, ModelId model, std::size_t step);
[[nodiscard]] std::vector<GameAction> legal_for(const GameState& state, const decision::ChooseRuleOption& d);
[[nodiscard]] std::vector<GameAction> legal_for(const GameState& state, const decision::SelectRuleTargets& d);
[[nodiscard]] ValidationResult validate_details(const GameState& state, Side side, const action::ChooseRuleOption& a);
[[nodiscard]] ValidationResult validate_details(const GameState& state, Side side, const action::SelectRuleTargets& a);
void apply_details(GameState& state, Side side, const action::ChooseRuleOption& a, DiceSource& dice, Events& events);
void apply_details(GameState& state, Side side, const action::SelectRuleTargets& a, DiceSource& dice, Events& events);
// M149 (D-151): a faction stratagem's EFFECT once its CP are paid (15.01 step 3): for each target, each effect (an
// "if" in its aura only where it holds): its blocks persist (GameState::rule_effects, with its core abilities granted
// to the models), its steps are resolved as a triggered rule's (queued at the front, before `set_aside`, the window it
// was used in, which opens again after them). Returns whether steps were queued. M168 (D-174, Codex on PR 125): with
// `model` (a TARGET model, UseStratagem::model), the effect is that model's.
bool start_faction_stratagem(GameState& state, Side side, Stratagem s, const std::vector<UnitId>& targets,
                             std::optional<StratagemWindow> set_aside, Events& events,
                             std::optional<ModelId> model = std::nullopt);

// ---- healing.cpp: M149 (D-151) app 02.02.04 healing, app 01.02.03 returned models ----
// Whether `side` has a record that heals or returns models (its destroyed models are then kept).
[[nodiscard]] bool keeps_destroyed_models(const GameState& state, Side side);
// A model destroyed (`before`: its unit before): kept in Unit::destroyed_models while its side heals or returns models.
void keep_destroyed_model(GameState& state, const Unit& before, ModelId model);
// The running rule's heal step: its decision (RollDice RuleRoll for a random amount, HealWound, ReturnModel), or
// nullopt; and its progress when there is none (false: the running step is not a heal step).
[[nodiscard]] std::optional<PendingDecision> heal_decision(const GameState& state);
bool heal_progress(GameState& state, Events& events);
[[nodiscard]] bool heal_roll_running(const GameState& state);
void roll_heal_amount(GameState& state, DiceSource& dice, Events& events);
void describe_heal_roll(const GameState& state, RollDiceInfo& info);
// M188 (D-214, RP2): an activation's heal, rolled, whose dice its player can re-roll (the ChooseRuleOption: 0 keep them,
// 1 re-roll them); and the answer to its ChooseRuleOptions: an optional change's use before the roll (0 not, 1 use it),
// or that re-roll.
[[nodiscard]] bool heal_reroll_offered(const GameState& state);
void choose_heal_option(GameState& state, std::uint32_t option, Events& events);
[[nodiscard]] std::vector<GameAction> legal_for(const GameState& state, const decision::HealWound& d);
[[nodiscard]] std::vector<GameAction> legal_for(const GameState& state, const decision::ReturnModel& d);
[[nodiscard]] ValidationResult validate_details(const GameState& state, Side side, const action::HealWound& a);
[[nodiscard]] ValidationResult validate_details(const GameState& state, Side side, const action::ReturnModel& a);
[[nodiscard]] ValidationResult validate_details(const GameState& state, Side side, const action::StopReturningModels& a);
void apply_details(GameState& state, Side side, const action::HealWound& a, DiceSource& dice, Events& events);
void apply_details(GameState& state, Side side, const action::ReturnModel& a, DiceSource& dice, Events& events);
void apply_details(GameState& state, Side side, const action::StopReturningModels& a, DiceSource& dice, Events& events);

// ---- redeploy.cpp: M150 (D-152) app 03.02.03, the Companion's step 9 ----
// The Redeploy stage's rules (deployed), queued the Attacker's first (else the side taking the first turn).
void queue_deployed_rules(GameState& state);
// "After both players have deployed their armies": the Redeploy stage while a side has a record that triggers then,
// else what follows deployment (after_redeploy).
void after_deployment(GameState& state, DiceSource& dice, Events& events);
void after_redeploy(GameState& state, DiceSource& dice, Events& events);
// The running rule's redeploy step: its decision (Redeploy, or DeployUnits for the unit removed), or nullopt; and its
// progress when there is none (false: the running step is not a redeploy step).
[[nodiscard]] bool redeploy_running(const GameState& state);
[[nodiscard]] std::optional<UnitId> redeploying_unit(const GameState& state);
[[nodiscard]] std::optional<PendingDecision> redeploy_decision(const GameState& state);
bool redeploy_progress(GameState& state);
// Own decision (D-152): CannotSetUp for the unit being redeployed puts it back where it was.
void return_redeployed_unit(GameState& state, Side side, UnitId unit, Events& events);
[[nodiscard]] std::vector<GameAction> legal_for(const GameState& state, const decision::Redeploy& d);
[[nodiscard]] ValidationResult validate_details(const GameState& state, Side side, const action::Redeploy& a);
void apply_details(GameState& state, Side side, const action::Redeploy& a, DiceSource& dice, Events& events);

// ---- long_tail.cpp: M168b (D-175) the long tail's forms in play ----
// place_unit: the dice of a random number of models, then the rule's set-up (SetUpByRule, answered by DeployUnit or
// CannotSetUp); progress adds the unit (a template's) or takes the subject out of Reserves or off the battlefield.
[[nodiscard]] std::optional<PendingDecision> place_unit_decision(const GameState& state);
void roll_place_unit_models(GameState& state, DiceSource& dice, Events& events);
bool place_unit_progress(GameState& state, Events& events);
void rule_set_up(GameState& state, Side side, const action::DeployUnit& a, Events& events);
void rule_not_set_up(GameState& state, Side side, UnitId unit, Events& events);
[[nodiscard]] bool rule_set_up_running(const GameState& state, UnitId unit);
[[nodiscard]] std::vector<GameAction> legal_for(const GameState& state, const decision::SetUpByRule& d);
// place_marker, and a marker_removal block after any move of an enemy unit.
[[nodiscard]] std::optional<PendingDecision> place_marker_decision(const GameState& state);
bool place_marker_progress(GameState& state);
[[nodiscard]] std::vector<GameAction> legal_for(const GameState& state, const decision::PlaceMarker& d);
[[nodiscard]] ValidationResult validate_details(const GameState& state, Side side, const action::PlaceMarker& a);
void apply_details(GameState& state, Side side, const action::PlaceMarker& a, DiceSource& dice, Events& events);
void remove_markers_after_move(GameState& state, UnitId mover, Events& events);
// M207 (D-237): "at the end of every phase, if an enemy unit is within 1\" of ...": as the End of Phase step is left.
void remove_markers_at_end_of_phase(GameState& state, Events& events);
// "each time this unit or an enemy unit ends a move" (EndsAnyMove: Floating Death) and the markers a move removes, after
// any move of `unit` ends (every move type, an ingress and a disembark). Nothing without records in play.
// M203 (D-233, CN5): `move`: the move's type (none: a set-up), for an ends_any_move trigger's "moves".
void any_move_ended(GameState& state, UnitId unit, Events& events, std::optional<MoveType> move = std::nullopt);
// M168b (D-175): a moment's optional rules and stratagems offered at once in one window for both sides in 01.03.02's
// order (a moment that can't wait for the queue: "just before ... makes a surge move", "when ... suffers a mortal
// wound"). False when nobody can use anything there.
bool open_moment_window(GameState& state, const Trigger& t);
// "just before ... makes a surge move" (Synaptic Goading): the front surge offer's moment, once. True: a window opened.
bool offer_surge_moment(GameState& state, Events& events);
// M168b (D-175): the gap from `pose` to objective `area` as an objective marker: a marker's own 40 mm footprint (14.01.01),
// not its range circle; another objective's area (Synaptic Goading's "closest objective marker"). surging.cpp.
float objective_marker_gap_mm(const BasePose& pose, const ObjectiveArea& area);
// "when ... suffers a mortal wound" (Catalytic Biofortification): the pending mortal wounds' moment, once, before their
// Feel No Pain rolls; then, without Feel No Pain, the wounds at once. True: progress was made (call again).
bool mortal_wounds_moment(GameState& state, Events& events);
// The enemy units `move`'s paths passed over (a moving model's base across one of their models' bases), in unit order;
// empty unless a record reads them ("moved_over").
[[nodiscard]] std::vector<UnitId> moved_over_units(const GameState& state, const MoveInProgress& move);
// detonate (Floating Death): each model's target (SelectRuleTargets), the model destroyed, its D6 and mortal wounds.
[[nodiscard]] std::optional<PendingDecision> detonate_decision(const GameState& state);
[[nodiscard]] bool detonate_running(const GameState& state);
void detonate_selected(GameState& state, UnitId target);
void roll_detonation(GameState& state, DiceSource& dice, Events& events);
bool detonate_progress(GameState& state, Events& events);
[[nodiscard]] const RecordMortalWounds* detonation_mortal_wounds(const GameState& state);
// add_models (Split): the destroyed model's D6, then the models added (set up by the engine).
[[nodiscard]] std::optional<PendingDecision> add_models_decision(const GameState& state);
[[nodiscard]] bool add_models_running(const GameState& state);
void roll_add_models(GameState& state, DiceSource& dice, Events& events);
bool add_models_progress(GameState& state, Events& events);
// set_back_up (Chirurgeon): a destroyed model queued, its D6 at the end of the phase (RollDice{SetBackUp}).
void queue_set_back_up(GameState& state, const Unit& before, const Model& model);
[[nodiscard]] std::optional<PendingDecision> set_back_up_decision(const GameState& state);
[[nodiscard]] bool set_back_up_pending(const GameState& state);
void set_back_up_lapses(GameState& state);
void make_set_back_up_roll(GameState& state, DiceSource& dice, Events& events);
void describe_set_back_up_roll(const GameState& state, RollDiceInfo& info);
// A rule's shooting (FlowState::rule_shooter, decision::RuleShoot) and charge out of phase.
[[nodiscard]] std::optional<PendingDecision> rule_shoot_decision(const GameState& state);
// M204 (D-234, SD1): lets a rule's unit shoot now, or once the units already allowed to have shot.
void allow_rule_shooting(GameState& state, RuleShooting shooting);
[[nodiscard]] std::vector<GameAction> legal_for(const GameState& state, const decision::RuleShoot& d);
[[nodiscard]] std::optional<std::string> rule_shot_problem(const GameState& state, const action::Shoot& a);
[[nodiscard]] ValidationResult validate_details(const GameState& state, Side side, const action::DeclineRuleShooting& a);
void apply_details(GameState& state, Side side, const action::DeclineRuleShooting& a, DiceSource& dice, Events& events);
void rule_charge(GameState& state, UnitId unit, UnitId target, Events& events);
// use_datasheet (Horrors are Pink): checked once a model of `unit` is destroyed.
void check_datasheet_switch(GameState& state, UnitId unit, Events& events);
// copy_abilities (Soul Link), restored when its entry ends.
void copy_abilities(GameState& state, std::uint32_t record, Side side, UnitId unit, ModelId bearer, UnitId from,
                    Events& events);
void restore_abilities(GameState& state, std::uint32_t record, std::optional<UnitId> unit, Events* events);
// cancel_attacks, drop_attacks, deny_arrival.
void cancel_rule_unit_attacks(GameState& state, UnitId unit);
void drop_attacks_at(GameState& state, UnitId attacker, UnitId target, const std::string& rule, Events& events);
void deny_arrival(GameState& state, UnitId unit, const std::string& rule, Events& events);
[[nodiscard]] std::vector<UnitId> engaged_with_model(const GameState& state, const Model& m, Side side);

// ---- helpers ----
// Every non-empty subset of `ids` in bit order (with more than 10, D-183: of the first 10, then each further one alone
// and in a pair with each one before it): the target sets legal_actions lists
// for charges (11.04), pile-ins (12.03) and consolidations (12.08). Defined in fight.cpp.
[[nodiscard]] std::vector<std::vector<UnitId>> nonempty_subsets(const std::vector<UnitId>& ids);
[[nodiscard]] std::string side_label(Side side);  // "Side A"
[[nodiscard]] std::string unit_label(UnitId id);  // "unit 3"

}  // namespace wh40k::core::detail
