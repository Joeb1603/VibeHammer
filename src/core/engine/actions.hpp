#pragma once

// GameAction: every input to the engine answers the current PendingDecision.

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "core/geometry/primitives.hpp"
#include "core/rules/attack_types.hpp"
#include "core/rules/fight_types.hpp"
#include "core/rules/move_types.hpp"
#include "core/rules/shooting_types.hpp"
#include "core/state/decision.hpp"
#include "core/state/mission_state.hpp"
#include "core/state/stratagems.hpp"
#include "core/types/compiled_once.hpp"
#include "core/types/ids.hpp"

namespace wh40k::core {

// 03.02 / D-081 (M74): where one model of a unit being set up is placed. `facing_deg`: any finite number of degrees;
// an oval's is stored modulo 180 when the unit is set up (D-074), a round base's must be 0. JSON "facing_deg" is
// omitted when 0.
struct ModelPlacement {
    ModelId model;
    Position position;
    float facing_deg = 0.0f;
    friend bool operator==(const ModelPlacement&, const ModelPlacement&) = default;
};

// M111 (D-113): 24.14 Firing Deck steps 1-2: a model embarked within the shooting TRANSPORT and one of its ranged
// weapons (an index into its Model::weapons), excluding [ONE SHOT] weapons.
struct FiringDeckWeapon {
    ModelId model;
    std::size_t weapon_index = 0;
    friend bool operator==(const FiringDeckWeapon&, const FiringDeckWeapon&) = default;
};

namespace action {
// 09.02: select a friendly unit that has not been selected to move this phase, and its move type
// (with the fall-back mode for a Fall-back move, 09.07).
struct StartMove {
    UnitId unit;
    MoveType move_type = MoveType::RemainStationary;
    std::optional<FallBackMode> fall_back_mode;
    // M168b (D-175): a Desperate Escape whose tests the Fortification rule spares: the models that will move over enemy
    // models ("except for those that will move over enemy models"): each takes its test and only they move through
    // enemy models. JSON omitted when empty.
    std::vector<ModelId> crossing{};
    friend bool operator==(const StartMove&, const StartMove&) = default;
};
// 03.01: move one model of the moving unit. `path` is the end of each straight line, starting from the
// model's position at the start of the move; proposing again replaces the model's earlier path.
// An empty path is the template legal_actions returns (D-004).
// D-074 (M65): `facings` is empty (the model is not turned: it keeps its facing from the start of the move), or one
// facing per `path` vertex (degrees, any finite value; an oval's is taken modulo 180). facings[k] is the model's facing
// on the straight line to path[k] and at path[k]: it first turns in place, the shorter way between the footprints
// (03.01 Rotating a Model), then moves. A turn without moving is path {its start position} with one facing; a round
// base has no facing (only 0s). Omitted from JSON when empty.
struct ProposeModelMove {
    ModelId model;
    std::vector<Position> path;
    std::vector<float> facings{};
    friend bool operator==(const ProposeModelMove&, const ProposeModelMove&) = default;
};
// 03.01 Ending a Move: finish the move. If an end condition fails, every model returns to its start
// position and the unit has not been selected to make that move (03 sidebar; D-005 for dice).
struct CommitUnitMove {
    friend bool operator==(const CommitUnitMove&, const CommitUnitMove&) = default;
};
// Abandon the move: models return to their start positions; the unit can be selected again (D-005).
struct ResetUnitMove {
    friend bool operator==(const ResetUnitMove&, const ResetUnitMove&) = default;
};
// 10.02 Select Unit + Select Shooting Type, then 04.01/04.02 for every model: the weapons each model
// fires, with their profiles (D-001) and targets, and the attacks are resolved (04.03). An empty
// `shots` list is the template legal_actions returns (D-004, D-016).
// M111 (D-113): 24.14 Firing Deck: `firing_deck` lists up to X embarked models' weapons the TRANSPORT has for its
// attacks, appended to its model's own weapons in this order (a shot names one by its index after the model's own).
// Omitted from JSON when empty.
struct Shoot {
    UnitId unit;
    ShootingType type = ShootingType::Normal;
    std::vector<ShotDeclaration> shots;
    std::vector<FiringDeckWeapon> firing_deck{};
    friend bool operator==(const Shoot&, const Shoot&) = default;
};
// 10.02: no more units will be selected to shoot this phase.
struct EndShootStep {
    friend bool operator==(const EndShootStep&, const EndShootStep&) = default;
};
// 11.02 Declare Charge: the unit declares a charge; the engine makes its charge roll (2D6).
struct DeclareCharge {
    UnitId unit;
    // M166 (D-172): the enemy MONSTER or VEHICLE unit the unit uses [HARPOONED] on (+2 to its charge rolls this phase;
    // its charge move must end engaged with that unit). JSON omitted when absent.
    std::optional<UnitId> harpooned{};
    friend bool operator==(const DeclareCharge&, const DeclareCharge&) = default;
};
// 11.04 Before Moving: select the charge targets (one or more enemy units within 12" and within the
// charge roll), then move the models (03.01: ProposeModelMove, CommitUnitMove / ResetUnitMove).
struct StartChargeMove {
    UnitId unit;
    std::vector<UnitId> targets;
    friend bool operator==(const StartChargeMove&, const StartChargeMove&) = default;
};
// 11.02 Attempt Charge: the unit does not make a charge move; the charge is resolved (it fails).
struct SkipChargeMove {
    UnitId unit;
    friend bool operator==(const SkipChargeMove&, const SkipChargeMove&) = default;
};
// 11.02: no more units will declare a charge this phase.
struct EndChargeStep {
    friend bool operator==(const EndChargeStep&, const EndChargeStep&) = default;
};
// 12.03 Before Moving: the pile-in targets (every engaged enemy unit if the unit is engaged; otherwise
// one or more enemy units within 5"), then the models move (03.01). Answers PileIn and OverrunPileIn.
struct StartPileIn {
    UnitId unit;
    std::vector<UnitId> targets;
    friend bool operator==(const StartPileIn&, const StartPileIn&) = default;
};
// 12.06: the overrunning unit does not make its additional pile-in move.
struct SkipPileIn {
    UnitId unit;
    friend bool operator==(const SkipPileIn&, const SkipPileIn&) = default;
};
// 12.02: this player makes no more pile-in moves this step.
struct EndPileIns {
    friend bool operator==(const EndPileIns&, const EndPileIns&) = default;
};
// 12.04: select a unit to fight and its fight type (12.05 / 12.06). Answers SelectUnitToFight and
// ForcedFight.
struct SelectToFight {
    UnitId unit;
    FightType type = FightType::Normal;
    friend bool operator==(const SelectToFight&, const SelectToFight&) = default;
};
// Appendix, Eligible to Fight but Unable to Fight: return the sequence to the opponent.
struct PassFight {
    friend bool operator==(const PassFight&, const PassFight&) = default;
};
// 04.01 / 04.02 While Fighting: every model's melee weapon and targets (D-021), then the attacks are
// resolved (04.03). An empty list is the template legal_actions returns.
struct Fight {
    UnitId unit;
    std::vector<MeleeDeclaration> declarations;
    friend bool operator==(const Fight&, const Fight&) = default;
};
// 12.08 Before Moving: the selected enemy units (the mode is the first that applies), then the models
// move (03.01). Objective Consolidation (M90, D-091) selects one objective instead: `objective` is its index into
// GameState::mission->objectives and `targets` is empty. JSON omits `objective` when it is empty.
struct StartConsolidation {
    UnitId unit;
    std::vector<UnitId> targets;
    std::optional<std::size_t> objective{};
    // M150 (D-152): instead of the consolidation move, a Normal move a rule allows (Overrun); no targets or objective.
    // JSON "normal_move", omitted when false.
    bool normal_move = false;
    friend bool operator==(const StartConsolidation&, const StartConsolidation&) = default;
};
// 12.07: this player makes no more consolidation moves this step.
struct EndConsolidations {
    friend bool operator==(const EndConsolidations&, const EndConsolidations&) = default;
};
// 03.03 Regaining Coherency: remove this model (destroyed, with no on-death rules).
struct RemoveModelForCoherency {
    UnitId unit;
    ModelId model;
    friend bool operator==(const RemoveModelForCoherency&, const RemoveModelForCoherency&) = default;
};
// 04.03: resolve this batch of attacks next (index into the gathered batches).
struct SelectAttackBatch {
    std::size_t batch = 0;
    friend bool operator==(const SelectAttackBatch&, const SelectAttackBatch&) = default;
};
// 05.03 Allocation Order: indices into the target's allocation groups.
struct DeclareAllocationOrder {
    UnitId target;
    std::vector<std::size_t> order;
    friend bool operator==(const DeclareAllocationOrder&, const DeclareAllocationOrder&) = default;
};
// 05.04 Select Model, answered once for the whole batch (D-013): every model in the target unit,
// most-preferred casualty first. An empty priority is the template legal_actions returns.
struct OrderCasualties {
    UnitId target;
    std::vector<ModelId> priority;
    friend bool operator==(const OrderCasualties&, const OrderCasualties&) = default;
};
// 24.38 [TWIN-LINKED] (D-072): re-roll these wound rolls of the batch (indices into its wound rolls, distinct, any
// order; successful rolls too). Empty: keep them all ("re-roll none"). Never a template.
struct RerollWoundRolls {
    std::vector<std::size_t> indices;
    friend bool operator==(const RerollWoundRolls&, const RerollWoundRolls&) = default;
};
// 24.28 [PRECISION] (M101, D-103): select the allocation group of this CHARACTER model of the target as the current
// one for the batch's attacks; nullopt: select none. Never a template.
struct SelectPrecisionGroup {
    std::optional<ModelId> character;
    friend bool operator==(const SelectPrecisionGroup&, const SelectPrecisionGroup&) = default;
};
// 24.23 (M102, D-104): this many of the batch's critical hits wound automatically (0 to all of them); the other hits
// roll to wound. Never a template.
struct ChooseAutomaticWounds {
    UnitId attacker;
    int automatic = 0;
    friend bool operator==(const ChooseAutomaticWounds&, const ChooseAutomaticWounds&) = default;
};
// 04.01 Select Weapons (M102, D-104): answers DeclareMeleeAttacks first: these models select these melee weapons with a
// random A (at most one per weapon), whose A is then rolled (RollDice MeleeAttacks) before the Fight declaration selects
// their targets (04.02). Never a template (legal_actions offers every model's random-A weapons filled in).
struct SelectRandomAttackWeapons {
    UnitId unit;
    std::vector<MeleeWeaponChoice> weapons;
    friend bool operator==(const SelectRandomAttackWeapons&, const SelectRandomAttackWeapons&) = default;
};
// M104 (D-106): 24.02 for 24.08: the Deadly Demise instance that applies (an index into the unit's instances,
// deadly_demise in core_abilities.hpp). Never a template.
struct SelectDeadlyDemise {
    std::size_t instance = 0;
    friend bool operator==(const SelectDeadlyDemise&, const SelectDeadlyDemise&) = default;
};
// 03.02 / D-081 (M74): set up this unit, every one of its models placed exactly once (any order). An empty `models`
// is the template legal_actions returns (D-004); legal_actions also gives the unit's proposal (propose_set_up) filled.
struct DeployUnit {
    UnitId unit;
    std::vector<ModelPlacement> models;
    friend bool operator==(const DeployUnit&, const DeployUnit&) = default;
};
// D-081 (M74): the unit has no legal spot left (the engine finds none: propose_set_up), so it is not set up and counts
// as destroyed; the opponent scores its points (D-076). Valid only when propose_set_up finds nothing.
struct CannotSetUp {
    UnitId unit;
    friend bool operator==(const CannotSetUp&, const CannotSetUp&) = default;
};
// 04.03.03 (D-093, M92): the new targets for weapons whose target is no longer eligible: each listed selection (an
// index into the attack's WeaponSelections, in a batch whose target is gone) attacks its new target; every other such
// selection is lost. Empty: select no new targets (all of them are lost). Never a template.
struct RetargetAttacks {
    std::vector<AttackRetarget> retargets;
    friend bool operator==(const RetargetAttacks&, const RetargetAttacks&) = default;
};
// D-095 (M94): make the roll the pending RollDice decision waits for (the same roll and unit). Never a template.
struct RollDice {
    RollKind roll = RollKind::Hit;
    UnitId unit;
    friend bool operator==(const RollDice&, const RollDice&) = default;
};
// D-096 (M95): use this stratagem in the open window (15.01), targeting `unit` (the unit the window's roll is for).
// `die`: for Command Re-roll (15.02), the die to re-roll (an index into the window's dice); absent for a charge roll,
// which is re-rolled in full, and for Insane Bravery. Never a template.
struct UseStratagem {
    Stratagem stratagem = Stratagem::CommandReroll;
    UnitId unit;
    std::optional<std::size_t> die;
    // D-097 (M96): 15.11 Heroic Intervention's mode (Leap to Defend or Into the Fray), chosen with the stratagem before
    // the charge roll; absent for every other stratagem. For the windows that follow no roll (15.08, 15.11, 15.12),
    // `unit` is the friendly unit the player targets. D-099 (M97): 15.05 Explosives also answers the Shoot decision
    // (10.02), its `unit` the EXPLOSIVES/GRENADES unit; 15.06 Crushing Impact's is the window's unit.
    std::optional<StratagemMode> mode{};
    // D-114 (M112): 15.03 Epic Challenge's CHARACTER model of `unit` (EFFECT: "Select one CHARACTER model in your
    // unit"), selected with the stratagem; absent for every other stratagem.
    std::optional<ModelId> model{};
    // M149 (D-151): a faction stratagem's further targets ("up to two units": Adrenal Surge, Endless Swarm), `unit`
    // first; empty for every other use. JSON "also", omitted when empty.
    std::vector<UnitId> also{};
    // M149 (D-151): 15.01.01: the rule that changes this use's CP cost (Lord of Chaos, Will of the Hive Mind: the
    // record's effect, its block 0), used with the stratagem; absent: none. JSON "discount", omitted when absent.
    std::optional<RuleBlockRef> discount{};
    friend bool operator==(const UseStratagem&, const UseStratagem&) = default;
};
// D-096 (M95): use no stratagem in the open window (the rules there are optional, 01.03.02). Changes nothing else.
struct DeclineStratagems {
    friend bool operator==(const DeclineStratagems&, const DeclineStratagems&) = default;
};
// D-099 (M97): 15.05 / 15.06 EFFECT steps 1-2: this model of the stratagem's unit, and this enemy unit (one legal pair,
// core/rules/stratagem_effects.hpp). Never a template.
struct SelectModelAndEnemy {
    ModelId model;
    UnitId enemy;
    friend bool operator==(const SelectModelAndEnemy&, const SelectModelAndEnemy&) = default;
};
// M106 (D-108): 24.32: this unit makes its scout move (MoveType::Scout, up to its Scouts X"); then its models move
// (03.01: ProposeModelMove, CommitUnitMove / ResetUnitMove). Answers PreBattleAbilities.
struct StartScoutMove {
    UnitId unit;
    friend bool operator==(const StartScoutMove&, const StartScoutMove&) = default;
};
// M106 (D-108): 24.31 "you can": this unit makes no scout move (its pre-battle ability is resolved). Answers
// PreBattleAbilities.
struct SkipScoutMove {
    UnitId unit;
    friend bool operator==(const SkipScoutMove&, const SkipScoutMove&) = default;
};
// M108 (D-110): 16.01 Starting an Action: this unit starts this action (an index into GameState::actions). Answers the
// Shoot decision (10.02), listed after its Shoot templates and 15.05 Explosives. Never a template.
struct StartAction {
    UnitId unit;
    std::size_t action = 0;
    // M120 (D-122): the card's "that objective" / "that terrain area" / the selected enemy unit, for an action with a
    // subject (ActionDefinition::subject); absent for one without. JSON "subject", omitted when absent.
    std::optional<MissionSubject> subject;
    friend bool operator==(const StartAction&, const StartAction&) = default;
};
// M111 (D-113): 18.02: this unit embarks within this friendly TRANSPORT. Answers Embark. Never a template.
struct Embark {
    UnitId unit;
    UnitId transport;
    friend bool operator==(const Embark&, const Embark&) = default;
};
// M111 (D-113): 18.02 "can": this unit doesn't embark. Answers Embark.
struct DeclineEmbark {
    UnitId unit;
    friend bool operator==(const DeclineEmbark&, const DeclineEmbark&) = default;
};
// M111 (D-113): 09.02 / 18.04: select this embarked unit to make a disembark move in this mode (BEFORE MOVING). Answers
// MoveUnits; then its Combat hazard rolls, and its set-up (DisembarkSetUp). Never a template.
struct StartDisembark {
    UnitId unit;
    DisembarkMode mode = DisembarkMode::Tactical;
    friend bool operator==(const StartDisembark&, const StartDisembark&) = default;
};
// M111 (D-113): app 03.02 / 03.02.01: the disembarking unit can't be set up: it returns to its TRANSPORT and has not been
// selected to move. Answers DisembarkSetUp.
struct CancelDisembark {
    UnitId unit;
    friend bool operator==(const CancelDisembark&, const CancelDisembark&) = default;
};
// M113 (D-115): 21.03: the FLYING unit takes to the skies (`take`) for the move it was selected to make, or not. Answers
// TakeToTheSkies.
struct TakeToTheSkies {
    UnitId unit;
    bool take = false;
    friend bool operator==(const TakeToTheSkies&, const TakeToTheSkies&) = default;
};
// M113 (D-115): 21.02 BEFORE MOVING: this unit makes the surge move offered to it, at `target`, the closest enemy unit
// (D-010: its player selects among units tied for closest); then its distance is rolled and its models move. Answers
// SurgeMove.
struct StartSurgeMove {
    UnitId unit;
    UnitId target;
    // M168b (D-175): with a surge_options block holding for the unit (Synaptic Goading), the closest objective marker
    // its models end closer to instead of the surge target. JSON omitted when absent.
    std::optional<std::size_t> objective{};
    // M174b (D-189, MV1): with a surge_options block's "objective": "instead", that objective is selected instead of a
    // surge target (`target` still names the closest enemy unit): the move has none. JSON omitted when false.
    bool instead = false;
    friend bool operator==(const StartSurgeMove&, const StartSurgeMove&) = default;
};
// M113 (D-115): 21.01 "can": this unit makes no surge move (the offer ends). Answers SurgeMove.
struct DeclineSurgeMove {
    UnitId unit;
    friend bool operator==(const DeclineSurgeMove&, const DeclineSurgeMove&) = default;
};
// M115 (D-117): 24.35: the Super-Heavy Walker unit's models have the MOBILE keyword until the move ends (`gain`), or not.
// Answers GainMobile.
struct GainMobile {
    UnitId unit;
    bool gain = false;
    friend bool operator==(const GainMobile&, const GainMobile&) = default;
};
// M120 (D-122): the completing action's EFFECT removes this operation marker (an index into MissionState::markers) from
// the battlefield (Sensor Sweep). Answers RemoveOperationMarker.
struct RemoveOperationMarker {
    UnitId unit;
    std::size_t marker = 0;
    friend bool operator==(const RemoveOperationMarker&, const RemoveOperationMarker&) = default;
};
// M122 (D-124): the items selected for card `card`'s rule `rule` (for `unit`): objective or terrain area indices, or
// unit ids, between the selection's minimum and maximum. Answers SelectCardItems.
struct SelectCardItems {
    std::size_t card = 0;
    std::size_t rule = 0;
    std::optional<UnitId> unit;
    std::vector<std::uint32_t> items;
    std::optional<std::size_t> objective;  // M128 (D-130): the objective a selection for each objective is for
    friend bool operator==(const SelectCardItems&, const SelectCardItems&) = default;
};
// M126 (D-128): the roll-off's winner decides who will be the Attacker (the Companion's step 5). Answers ChooseAttacker.
struct ChooseAttacker {
    Side attacker = Side::A;
    friend bool operator==(const ChooseAttacker&, const ChooseAttacker&) = default;
};
// M127 (D-129): step 6: Tactical (no cards), or Fixed with the two Fixed missions. Answers ChooseSecondaryMissions.
struct ChooseSecondaryMissions {
    SecondaryMode mode = SecondaryMode::Tactical;
    std::vector<std::string> fixed;
    friend bool operator==(const ChooseSecondaryMissions&, const ChooseSecondaryMissions&) = default;
};
// M127 (D-129): answers ResolveSecondary (`step` is the decision's). WhenDrawn: the card to redraw it, none to keep it;
// Swap: the active card to discard for 1CP, none for no swap; Achieve: the card to gain its VP (achieved), none to keep
// it; Discard: an active card to discard, none to stop.
struct ResolveSecondary {
    SecondaryStep step = SecondaryStep::Achieve;
    std::optional<std::string> card;
    friend bool operator==(const ResolveSecondary&, const ResolveSecondary&) = default;
};
// M147 (D-149): use a record's optional re-roll or roll change (D-147 section 4's UseRule) in the open AfterRoll window:
// block `block` of effect `effect` of record `record` (ArmyRulesState::records), on `dice` (indices into the window's
// dice: the dice to re-roll; for "one" the roll's first die, a roll of several dice added together re-rolled whole; for
// a die set to a value, that die). The roller's answer, as DeclineStratagems is. Never a template.
struct UseRule {
    std::uint32_t record = 0;
    std::uint32_t effect = 0;
    std::uint32_t block = 0;
    std::vector<std::size_t> dice;
    // M148 (D-150): in a trigger's window, the triggered rule's subject (its unit; none: the army's), `block` and `dice`
    // unused (0, empty). JSON omitted when absent.
    std::optional<UnitId> unit{};
    friend bool operator==(const UseRule&, const UseRule&) = default;
};
// M148 (D-150): answers ChooseRuleOption: the option picked (0-based; Dark Pacts' first is [LETHAL HITS]).
struct ChooseRuleOption {
    std::uint32_t option = 0;
    friend bool operator==(const ChooseRuleOption&, const ChooseRuleOption&) = default;
};
// M148 (D-150): answers SelectRuleTargets: the units selected, in unit order.
struct SelectRuleTargets {
    std::vector<UnitId> units;
    friend bool operator==(const SelectRuleTargets&, const SelectRuleTargets&) = default;
};
// M149 (D-151): answers HealWound: the model that regains one lost wound (app 02.02.04).
struct HealWound {
    ModelId model;
    friend bool operator==(const HealWound&, const HealWound&) = default;
};
// M149 (D-151): answers ReturnModel: the destroyed model set up at `position` (and `facing_deg`, an oval base's), app
// 01.02.03.
struct ReturnModel {
    ModelId model;
    Position position;
    float facing_deg = 0.0f;
    friend bool operator==(const ReturnModel&, const ReturnModel&) = default;
};
// M149 (D-151): answers an optional ReturnModel: no more models are returned to the unit ("up to").
struct StopReturningModels {
    friend bool operator==(const StopReturningModels&, const StopReturningModels&) = default;
};
// M150 (D-152): answers Redeploy: the unit removed from the battlefield and deployed again (a DeployUnits decision
// follows), or set up in strategic reserves (`reserves`); no unit: no more units are redeployed.
struct Redeploy {
    std::optional<UnitId> unit;
    bool reserves = false;
    friend bool operator==(const Redeploy&, const Redeploy&) = default;
};
// M168b (D-175): answers decision::PlaceMarker: the marker's centre.
struct PlaceMarker {
    Position position;
    friend bool operator==(const PlaceMarker&, const PlaceMarker&) = default;
};
// M168b (D-175): answers decision::RuleShoot: the unit does not shoot after all (the rule's "can").
struct DeclineRuleShooting {
    UnitId unit;
    friend bool operator==(const DeclineRuleShooting&, const DeclineRuleShooting&) = default;
};
}  // namespace action

// New alternatives are appended at the end, so every existing index stays the same.
using GameActionVariant = std::variant<action::StartMove, action::ProposeModelMove, action::CommitUnitMove,
                                action::ResetUnitMove, action::Shoot, action::EndShootStep, action::DeclareCharge,
                                action::StartChargeMove, action::SkipChargeMove, action::EndChargeStep,
                                action::StartPileIn, action::SkipPileIn, action::EndPileIns, action::SelectToFight,
                                action::PassFight, action::Fight, action::StartConsolidation,
                                action::EndConsolidations, action::RemoveModelForCoherency,
                                action::SelectAttackBatch, action::DeclareAllocationOrder,
                                action::OrderCasualties, action::RerollWoundRolls, action::DeployUnit,
                                action::CannotSetUp, action::RetargetAttacks, action::RollDice,
                                action::UseStratagem, action::DeclineStratagems, action::SelectModelAndEnemy,
                                action::SelectPrecisionGroup, action::ChooseAutomaticWounds,
                                action::SelectRandomAttackWeapons, action::SelectDeadlyDemise,
                                action::StartScoutMove, action::SkipScoutMove, action::StartAction,
                                action::Embark, action::DeclineEmbark, action::StartDisembark,
                                action::CancelDisembark, action::TakeToTheSkies, action::StartSurgeMove,
                                action::DeclineSurgeMove, action::GainMobile, action::RemoveOperationMarker,
                                action::SelectCardItems, action::ChooseAttacker, action::ChooseSecondaryMissions,
                                action::ResolveSecondary, action::UseRule, action::ChooseRuleOption,
                                action::SelectRuleTargets, action::HealWound, action::ReturnModel,
                                action::StopReturningModels, action::Redeploy, action::PlaceMarker,
                                action::DeclineRuleShooting>;

WH40K_VARIANT_COMPILED_ONCE(GameAction, GameActionVariant);

[[nodiscard]] std::string_view action_name(const GameAction& a);  // also the JSON "kind"
[[nodiscard]] std::string_view action_rule(const GameAction& a);  // e.g. "09.02"

// D-004 / D-013: an action template returned by legal_actions, with its open parameter still empty.
// Templates must be filled in before they can be valid.
[[nodiscard]] bool is_template(const GameAction& a);

}  // namespace wh40k::core
