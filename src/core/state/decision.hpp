#pragma once

// PendingDecision: the single source of "who must act now, and how". Decisions are small; the
// options are computed by legal_actions (engine/engine.hpp).

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <variant>

#include "core/rules/move_types.hpp"
#include "core/state/secondary.hpp"
#include "core/types/compiled_once.hpp"
#include "core/types/ids.hpp"

namespace wh40k::core {

// D-095 (M94): the dice roll a RollDice decision waits for, one per roll point (05: "if there is more than one dice to
// roll, make all of those rolls simultaneously"). Appended at the end only (JSON names, the bots' state_hash).
enum class RollKind : std::uint8_t {
    Advance,        // 09.06 Advance roll (D6)
    Charge,         // 11.02 Make Charge Roll (2D6)
    BattleShock,    // 01.07 battle-shock roll (2D6): the 08.03 step, or after a Desperate Escape (09.07)
    Hazard,         // 06.03 hazard rolls: Desperate Escape (09.07) or [HAZARDOUS] (24.15)
    RandomAttacks,  // 04.03 Gather Attack Dice: an attack batch's random A (D-069)
    Hit,            // 05.01 Hit Rolls
    Wound,          // 05.02 Wound Rolls
    Save,           // 05.03 Make Save Rolls (the opposing player)
    Damage,         // 05.04 Resolve Damage: an attack batch's random D, one per attack that inflicts damage (D-069)
    Explosives,     // D-099 (M97): 15.05 Explosives' six D6 (a mortal wound on the enemy unit per 4+)
    CrushingImpact, // D-099: 15.06 Crushing Impact's D6 per T of the model (each 5+ and each 1 a mortal wound)
    SustainedHits,  // M102 (D-104): 24.36 with a random X: one roll of X per critical hit, once the hit rolls stand
    MeleeAttacks,   // M102 (D-104): a melee weapon's random A, after Select Weapons and before Select Targets (04.02)
    FeelNoPain,     // M104 (D-106): 24.12, one D6 per wound a model with the ability would lose (its player's)
    DeadlyDemise,   // M104 (D-106): 24.08's D6 for a model destroyed (on a 6 it suffers a deadly demise)
    DeadlyDemiseWounds,  // M104 (D-106): 24.08's random X, rolled separately for each unit within 6"
    Surge,          // M113 (D-115): 21.02 a surge move's distance (the rule's "up to D6"", rolled after its target)
    Mobile,         // M115 (D-117): 24.35's D6 when a move with MOBILE gained ends (on a 1 the unit is battle-shocked)
    RollOff,        // M126 (D-128): app 01.05.05 a roll-off's D6, each player's own (FlowState::roll_off; unit 0)
    SecondaryDraw,  // M127 (D-129): a Tactical player draws a secondary mission card (Secondaries::due; unit 0)
    Reroll,         // M147 (D-149): the records' mandatory re-rolls of the roll in the window (its 1s, 01.05.02)
    RuleTest,       // M148 (D-150): a triggered rule's Leadership or battle-shock test (01.06.01, 01.07.02), the unit's player's
    RuleMortalWounds,  // M148 (D-150): the dice of a triggered rule's mortal wounds (06.02), the rule's player's
    RuleRoll,       // M148 (D-150): a triggered rule's D6 (Eye of Abaddon's 4+), the rule's player's
    FightOnDeath,   // M151 (D-153): app 05.04.05's D6 for a model destroyed under a fight-on-death rule (Death Frenzy)
    SetBackUp,      // M168b (D-175): a set_back_up rule's D6 at the end of the phase (Chirurgeon), the model's player's
    FightMove,      // M181 (D-198): a pile-in or consolidation move's random distance a record sets ("up to D3+3\"")
};

[[nodiscard]] std::string_view roll_kind_name(RollKind roll);  // "Hit"; also the JSON name
[[nodiscard]] std::optional<RollKind> roll_kind_from_name(std::string_view name);
[[nodiscard]] std::string_view roll_rule(RollKind roll);  // the roll's own rule, e.g. "05.01"

// D-096 (M95): when a reaction window comes (01.03.02, core/state/stratagems.hpp). Appended at the end only.
enum class WindowTiming : std::uint8_t {
    AfterRoll,     // just after a player makes a roll (15.02 Command Re-roll)
    BeforeRoll,    // just before a player makes a roll (15.04 Insane Bravery)
    EndOfPhase,    // D-097 (M96): the end of the opponent's Movement (15.08) or Charge (15.11) phase
    AfterAttacks,  // D-097: just after an enemy unit has resolved its attacks in the Fight step (15.12)
    AfterChargeMove,  // D-099 (M97): just after a friendly unit ends a charge move in its own Charge phase (15.06)
    AfterSelectedToFight,  // D-114 (M112): just after a friendly unit is selected to fight in the Fight phase (15.03)
    StartOfPhase,          // D-114: the start of the opponent's Shooting phase (15.10 Smokescreen); M148: any phase's
    // M148 (D-150): the moments of the records' triggers (their optional rules: UseRule).
    AfterSelectedToShoot,  // just after a unit is selected to shoot (10.02), its attacks not yet made
    CommandAbilities,      // 08.04: the rules triggered in the Command phase
    AttackAllocated,       // 05.04: an attack is allocated to a model (Resilient Organism)
    StartOfBattleRound,    // 07.01
    StartOfTurn,           // 07.02
    EndOfTurn,             // 07.02 End of Turn step
    AfterShooting,         // a unit's ranged attacks are resolved
    AfterDestroyed,        // a unit was destroyed (once the attacks are resolved, 05.04.04)
    // M149 (D-151): just after a unit has selected its targets (10.02 with its Shoot action; 12.04 once its melee
    // attacks are declared), its attacks not yet made (Contemptuous Disregard, Rapid Regeneration).
    AfterTargetsSelected,
    // M150 (D-152): just after an enemy unit ends a move in the Movement phase (Skulking Horrors, Millennia of
    // Experience).
    AfterMoveEnded,
    // M159 (D-165): the moments of M159's triggers.
    AfterFighting,        // a unit's melee attacks are resolved (12.05's Fight step, before it consolidates)
    AfterDestroys,        // a unit destroyed an enemy unit (once the attacks are resolved, 05.04.04)
    AfterDestroysModel,   // a unit's model destroyed an enemy model (the same)
    AfterModelDestroyed,  // a model of a unit was destroyed (the same)
    AfterSetUp,           // a unit was set up on the battlefield from strategic reserves or disembarking (20.02, 18.02)
    AfterChargeDeclared,  // a unit declared a charge, before its Charge roll (11.02)
    AfterSelectedToMove,  // a unit's move type was selected (09.02), before its Advance roll
    StartOfMoveUnits,     // the start of the Move Units step (app 09.02.03: its Reinforcements step)
    AfterTest,            // a unit took a Battle-shock or Leadership test (08.03, 01.06, 01.07)
    AfterTargeted,        // a unit was selected as a target of an enemy unit's attacks (10.02, 12.04)
    // M164 (D-170): a unit used a rule (a Dark Pact), for an optional rule triggered by it ("once per battle, when this
    // unit makes a Dark Pact, ...": Unholy Bloodshed).
    AfterRuleUsed,
    // M168 (D-174): a model with Deadly Demise was just destroyed, before its D6 (24.08: Detonator).
    BeforeDeadlyDemise,
    // M168b (D-175): a unit is about to suffer mortal wounds outside an attack, before its Feel No Pain rolls (06.02:
    // Catalytic Biofortification); a unit is about to make a surge move, before its distance roll (21.02: Synaptic
    // Goading).
    BeforeMortalWounds,
    BeforeSurge,
    // M174 (D-187, TG1): a unit has selected its charge targets (11.04), before its charge move (Dread Crusaders).
    AfterChargeTargetsSelected,
};

[[nodiscard]] std::string_view window_timing_name(WindowTiming t);  // "AfterRoll"; also the JSON name
[[nodiscard]] std::optional<WindowTiming> window_timing_from_name(std::string_view name);

// 15: a stratagem (core/state/stratagems.hpp defines its values). Declared here for decision::SelectModelAndEnemy.
enum class Stratagem : std::uint16_t;  // M149 (D-151): an id (core/state/stratagems.hpp)

namespace decision {
// 09.02 Move Units: select a friendly unit that has not been selected to move, and its move type.
struct MoveUnits {
    friend bool operator==(const MoveUnits&, const MoveUnits&) = default;
};
// 03.01 / 09.05-09.07: move the selected unit's models one at a time, then commit or reset the move.
struct MoveModels {
    UnitId unit;
    friend bool operator==(const MoveModels&, const MoveModels&) = default;
};
// 10.02 Shoot: select a unit to shoot, or end the Shoot step.
struct Shoot {
    friend bool operator==(const Shoot&, const Shoot&) = default;
};
// 11.02 Charge: declare a charge, or end the Charge step.
struct Charge {
    friend bool operator==(const Charge&, const Charge&) = default;
};
// 11.04 Before Moving / 11.02 Attempt Charge: after the charge roll, select the charge targets and
// start the charge move, or make no charge move.
struct SelectChargeTargets {
    UnitId unit;
    friend bool operator==(const SelectChargeTargets&, const SelectChargeTargets&) = default;
};
// 12.02 Pile In: make a pile-in move with an eligible unit, or end this player's pile-in moves.
struct PileIn {
    friend bool operator==(const PileIn&, const PileIn&) = default;
};
// 12.06 Overrun Fight: make the additional pile-in move, or skip it.
struct OverrunPileIn {
    UnitId unit;
    friend bool operator==(const OverrunPileIn&, const OverrunPileIn&) = default;
};
// 12.04 Fight: select a friendly unit to fight and its fight type, or pass (Appendix).
struct SelectUnitToFight {
    friend bool operator==(const SelectUnitToFight&, const SelectUnitToFight&) = default;
};
// 04.01 / 04.02 While Fighting: each model's melee weapon and targets (D-021).
struct DeclareMeleeAttacks {
    UnitId unit;
    friend bool operator==(const DeclareMeleeAttacks&, const DeclareMeleeAttacks&) = default;
};
// 12.07 Consolidate: make a consolidation move with an eligible unit, or end this player's moves.
struct Consolidate {
    friend bool operator==(const Consolidate&, const Consolidate&) = default;
};
// 12.08 Engaging Consolidation After Moving: select each enemy-engaged unit that hasn't fought.
struct ForcedFight {
    friend bool operator==(const ForcedFight&, const ForcedFight&) = default;
};
// 03.03 Regaining Coherency (End of Turn step): remove one model from an incoherent unit.
struct RestoreCoherency {
    UnitId unit;
    friend bool operator==(const RestoreCoherency&, const RestoreCoherency&) = default;
};
// 04.03 Select Enemy Unit / Gather Attack Dice: the attacker picks the next batch to resolve.
struct SelectAttackBatch {
    UnitId attacker;
    friend bool operator==(const SelectAttackBatch&, const SelectAttackBatch&) = default;
};
// 05.03 Allocation Order: the opposing player orders the target's allocation groups.
struct DeclareAllocationOrder {
    UnitId target;
    friend bool operator==(const DeclareAllocationOrder&, const DeclareAllocationOrder&) = default;
};
// 05.04 Select Model (attacks) or 06.02 Select Model (mortal wounds), answered once with a casualty
// priority (D-013). Owned by the controlling player of the unit losing models.
struct OrderCasualties {
    UnitId target;
    friend bool operator==(const OrderCasualties&, const OrderCasualties&) = default;
};
// 24.38 [TWIN-LINKED]: the attacking unit's player chooses which of a batch's wound rolls to re-roll, asked only when
// at least one of them failed (D-072).
struct RerollWoundRolls {
    UnitId attacker;
    friend bool operator==(const RerollWoundRolls&, const RerollWoundRolls&) = default;
};
// 24.28 [PRECISION] (M101, D-103): at the start of the Allocation Order step (05.03) the attacking unit's player can
// select the allocation group of a CHARACTER model of the target that one of the attacking models can see, or none.
struct SelectPrecisionGroup {
    UnitId attacker;
    UnitId target;
    friend bool operator==(const SelectPrecisionGroup&, const SelectPrecisionGroup&) = default;
};
// 24.23 [LETHAL HITS] with [DEVASTATING WOUNDS] (M102, D-104): once a batch's hit rolls stand, the attacking unit's
// player chooses how many of its critical hits wound automatically (the rest roll to wound).
struct ChooseAutomaticWounds {
    UnitId attacker;
    friend bool operator==(const ChooseAutomaticWounds&, const ChooseAutomaticWounds&) = default;
};
// 03.02 / D-081 (M74): set up one of your units (a deployment by hand, the sides alternating). The deciding side is
// the one that sets up next (side_to_deploy, core/state/deployment.hpp); it may be the opposing player (01.03).
struct DeployUnits {
    friend bool operator==(const DeployUnits&, const DeployUnits&) = default;
};
// 04.03.03 Target No Longer Eligible or Viable (app-only, D-093, M92; replaces D-012's "lost"): one or more batches'
// target is no longer an eligible target and at least one of their weapons has another eligible target, so the
// attacking unit's player can select new targets for them. Weapons not given one are lost.
struct RetargetAttacks {
    UnitId attacker;
    friend bool operator==(const RetargetAttacks&, const RetargetAttacks&) = default;
};
// D-095 (M94): make a dice roll (RollKind). `unit` is the unit the roll is for, and its controlling player rolls: the
// moving, charging, tested or attacking unit, but for a Save the target unit (05.03: the opposing player makes the save
// rolls). A Damage roll is the attacking unit's (D-069). Its one answer is action::RollDice with the same roll and unit.
struct RollDice {
    RollKind roll = RollKind::Hit;
    UnitId unit;
    friend bool operator==(const RollDice&, const RollDice&) = default;
};
// D-096 (M95): a reaction window (01.03.02): the deciding side can use one of its stratagems that this timing allows
// (15.01), or decline. `unit` is the unit the window's roll is for; the roll itself and its dice are in
// FlowState::window. Its answers are action::DeclineStratagems (listed first) and action::UseStratagem. D-097 (M96): an
// EndOfPhase window has no unit; an AfterAttacks window's unit is the enemy unit that has just fought.
struct UseStratagems {
    WindowTiming timing = WindowTiming::AfterRoll;
    std::optional<UnitId> unit;
    friend bool operator==(const UseStratagems&, const UseStratagems&) = default;
};
// D-097 (M96): 15.08 Fire Overwatch's unit shoots using snap shooting (15.09). Its one answer is action::Shoot of type
// Snap for that unit (a template, D-016).
struct SnapShoot {
    UnitId unit;
    friend bool operator==(const SnapShoot&, const SnapShoot&) = default;
};
// D-099 (M97): the EFFECT's first two steps of 15.05 Explosives and 15.06 Crushing Impact, once the stratagem is used on
// `unit` and its CP are paid (15.01): one model of the unit and one enemy unit, selected together. Its answers are
// action::SelectModelAndEnemy, one per legal pair (core/rules/stratagem_effects.hpp).
struct SelectModelAndEnemy {
    Stratagem stratagem{};  // Explosives or CrushingImpact
    UnitId unit;
    friend bool operator==(const SelectModelAndEnemy&, const SelectModelAndEnemy&) = default;
};
// M104 (D-106): 24.02 Duplicated Abilities for 24.08: a model with more than one Deadly Demise instance has suffered a
// deadly demise, and its controlling player selects the instance that applies. Its answers are
// action::SelectDeadlyDemise, one per distinct instance.
struct SelectDeadlyDemise {
    UnitId unit;
    friend bool operator==(const SelectDeadlyDemise&, const SelectDeadlyDemise&) = default;
};
// M106 (D-108): the Resolve Pre-battle Abilities step (24.31): resolve one of your units' pre-battle abilities, a scout
// move (24.32) made or not. The players alternate one unit at a time, starting with the player who takes the first turn
// (FAQ Q54; side_to_resolve, core/state/pre_battle.hpp). Answered by action::SkipScoutMove (listed first) and
// action::StartScoutMove.
struct PreBattleAbilities {
    friend bool operator==(const PreBattleAbilities&, const PreBattleAbilities&) = default;
};
// M110 (D-112): 15.07 Rapid Ingress's EFFECT: this unit, in strategic reserves, makes an ingress move (20.04): it is set
// up (03.02). Answered by action::DeployUnit (the engine's proposal, then the template).
struct IngressMove {
    UnitId unit;
    friend bool operator==(const IngressMove&, const IngressMove&) = default;
};
// M111 (D-113): 18.02: just after a normal, advance or fall-back move, the unit can embark within a friendly TRANSPORT
// it is able to embark within (app 18.02.01). Answered by action::DeclineEmbark (listed first) and action::Embark.
struct Embark {
    UnitId unit;
    friend bool operator==(const Embark&, const Embark&) = default;
};
// M111 (D-113): 18.04 While Moving: the disembarking unit is set up wholly within the set-up distance of its TRANSPORT
// (03.02). Answered by action::DeployUnit (the engine's proposal, then the template) or action::CancelDisembark (app
// 03.02 / 03.02.01: it returns to its TRANSPORT, not selected to move).
struct DisembarkSetUp {
    UnitId unit;
    friend bool operator==(const DisembarkSetUp&, const DisembarkSetUp&) = default;
};
// M111 (D-113): 18.04 Tactical Disembark After Moving: "Select your unit to make a normal or advance move". Answered by
// action::StartMove with Normal or Advance.
struct DisembarkedMove {
    UnitId unit;
    friend bool operator==(const DisembarkedMove&, const DisembarkedMove&) = default;
};
// M111 (D-113): 18.05 While Moving: the unit whose TRANSPORT was just destroyed is set up wholly within 6" of it.
// Answered by action::DeployUnit (the proposal, then the template), or action::CannotSetUp when the engine can place no
// model (every model is destroyed).
struct EmergencyDisembark {
    UnitId unit;
    friend bool operator==(const EmergencyDisembark&, const EmergencyDisembark&) = default;
};
// M113 (D-115): 21.03 / FAQ Q57: the FLYING unit just selected to make a normal, advance or fall-back move (or that just
// declared a charge) declares, before its roll and before any model moves, whether it takes to the skies. Answered by
// action::TakeToTheSkies (take false listed first: the rule says "can").
struct TakeToTheSkies {
    UnitId unit;
    MoveType move_type = MoveType::Normal;
    friend bool operator==(const TakeToTheSkies&, const TakeToTheSkies&) = default;
};
// M113 (D-115): 21.01 / 21.02: a rule allowing this unit a surge move has been triggered: make it (BEFORE MOVING: select
// the closest enemy unit as the surge target) or not. Answered by action::DeclineSurgeMove (listed first) and
// action::StartSurgeMove (one per enemy unit tied for closest, D-010).
struct SurgeMove {
    UnitId unit;
    friend bool operator==(const SurgeMove&, const SurgeMove&) = default;
};
// M115 (D-117): 24.35 Super-Heavy Walker: before the unit just selected to make a normal, advance or fall-back move
// moves, its player can select for all its models to have the MOBILE keyword until that move ends. Answered by
// action::GainMobile (gain false listed first: "you can").
struct GainMobile {
    UnitId unit;
    MoveType move_type = MoveType::Normal;
    friend bool operator==(const GainMobile&, const GainMobile&) = default;
};
// M120 (D-122): in the End of Turn step, the unit completes its action (16.01) and the action's EFFECT removes one
// operation marker from the battlefield (Sensor Sweep): its player selects which. Answered by
// action::RemoveOperationMarker, one per operation marker on the battlefield, in store order.
struct RemoveOperationMarker {
    UnitId unit;
    std::size_t action = 0;
    friend bool operator==(const RemoveOperationMarker&, const RemoveOperationMarker&) = default;
};
// M122 (D-124): a mission card's rule asks its player to select objectives, terrain areas or units (Punishment's
// condemned units, Locate and Deny's terrain areas, Consecrate's objective for `unit`): card `card`'s rule `rule`. The
// candidates and how many: card_selection (core/rules/card_rules.hpp). Answered by action::SelectCardItems.
struct SelectCardItems {
    std::size_t card = 0;
    std::size_t rule = 0;
    std::optional<UnitId> unit;
    std::optional<std::size_t> objective;  // M128 (D-130): the objective a selection for each objective is for
    friend bool operator==(const SelectCardItems&, const SelectCardItems&) = default;
};
// M126 (D-128): the Companion's step 5: the winner of the roll-off decides who will be the Attacker and who will be the
// Defender. Answered by action::ChooseAttacker.
struct ChooseAttacker {
    friend bool operator==(const ChooseAttacker&, const ChooseAttacker&) = default;
};
// M127 (D-129): the Companion's step 6: the player notes down secretly whether they use Tactical or Fixed secondary
// missions (and which two Fixed ones). Answered by action::ChooseSecondaryMissions.
struct ChooseSecondaryMissions {
    friend bool operator==(const ChooseSecondaryMissions&, const ChooseSecondaryMissions&) = default;
};
// M127 (D-129): a secondary mission step (core/state/secondary.hpp): WHEN DRAWN's "you can" redraw of `card`, the
// once-per-battle swap, achieving `card` at the end of a turn, or the turn player's discards. Answered by
// action::ResolveSecondary.
struct ResolveSecondary {
    SecondaryStep step = SecondaryStep::Achieve;
    std::string card;
    friend bool operator==(const ResolveSecondary&, const ResolveSecondary&) = default;
};
// M148 (D-150): a triggered rule's "choose" step (D-147 section 4): its player picks one of the rule's `options` (Dark
// Pacts' ability). The rule is effect `effect` of record `record` (ArmyRulesState::records), for `unit` (its subject;
// none: the army's). Answered by action::ChooseRuleOption.
struct ChooseRuleOption {
    std::uint32_t record = 0;
    std::uint32_t effect = 0;
    std::optional<UnitId> unit;
    std::uint32_t options = 0;
    friend bool operator==(const ChooseRuleOption&, const ChooseRuleOption&) = default;
};
// M148 (D-150): a triggered rule's "select" step (D-147 section 4): its player selects `count` of the `candidates`, in
// unit order (Focus of Hatred's focus, Death Scream's unit hit). Answered by action::SelectRuleTargets.
struct SelectRuleTargets {
    std::uint32_t record = 0;
    std::uint32_t effect = 0;
    std::optional<UnitId> unit;
    std::vector<UnitId> candidates;
    int count = 1;
    // M163 (D-169): one to `count` of them ("up to"), not exactly `count`.
    bool up_to = false;
    // M202 (D-232, OR3): none of them may be selected too ("you can select up to two other PLATOON units": an Order's
    // other units). JSON "or_none", omitted when false.
    bool or_none = false;
    friend bool operator==(const SelectRuleTargets&, const SelectRuleTargets&) = default;
};
// M149 (D-151): app 02.02.04: a unit heals a wound and more than one of its models has lost wounds: its player selects
// the model (`models`, in model order) that regains one lost wound. Answered by action::HealWound.
struct HealWound {
    UnitId unit;
    std::vector<ModelId> models;
    friend bool operator==(const HealWound&, const HealWound&) = default;
};
// M149 (D-151): app 01.02.03: a destroyed model of `unit` (one of `models`, in model order) is returned (or, `revive`,
// revived with one wound remaining by app 02.02.04) and its player sets it up. `optional`: "up to" a number of models
// (answered by action::ReturnModel or action::StopReturningModels); otherwise only by action::ReturnModel.
struct ReturnModel {
    UnitId unit;
    std::vector<ModelId> models;
    bool optional = false;
    bool revive = false;
    friend bool operator==(const ReturnModel&, const ReturnModel&) = default;
};
// M150 (D-152): app 03.02.03: a redeploy rule's player selects the next unit to redeploy (one of `candidates`, in unit
// order; `reserves`: or to set up in strategic reserves) or redeploys no more (`left`: how many more it may).
// Answered by action::Redeploy.
struct Redeploy {
    std::uint32_t record = 0;
    std::vector<UnitId> candidates;
    int left = 0;
    bool reserves = false;
    friend bool operator==(const Redeploy&, const Redeploy&) = default;
};
// M168b (D-175): a rule's place_unit step sets `unit` up on the battlefield (a unit it added to the army, or its own unit
// from Reserves or set up again), in the area its step gives. Answered by action::DeployUnit (the engine's proposal, then
// the template) or action::CannotSetUp (no legal set-up: a unit added is not added, a unit from Reserves stays there, a
// unit set up again goes back where it was).
struct SetUpByRule {
    std::uint32_t record = 0;
    UnitId unit;
    friend bool operator==(const SetUpByRule&, const SetUpByRule&) = default;
};
// M168b (D-175): a rule's place_marker step: its player places a marker for `unit` (Surprise Assault's Tunnel Marker).
// Answered by action::PlaceMarker (the engine's proposal first).
struct PlaceMarker {
    std::uint32_t record = 0;
    UnitId unit;
    friend bool operator==(const PlaceMarker&, const PlaceMarker&) = default;
};
// M168b (D-175): a rule's shoot step: `unit` shoots as if it were its Shooting phase, every attack at `target` (Guns
// Blazing). Answered by action::Shoot (its selections all at `target`) or action::DeclineRuleShooting (listed first).
struct RuleShoot {
    std::uint32_t record = 0;
    UnitId unit;
    UnitId target;
    friend bool operator==(const RuleShoot&, const RuleShoot&) = default;
};
}  // namespace decision

// Appended at the end only: the bots' state_hash hashes the index (D-054).
using DecisionKindVariant = std::variant<decision::MoveUnits, decision::MoveModels, decision::Shoot, decision::Charge,
                                  decision::SelectChargeTargets, decision::PileIn, decision::OverrunPileIn,
                                  decision::SelectUnitToFight, decision::DeclareMeleeAttacks,
                                  decision::Consolidate, decision::ForcedFight, decision::RestoreCoherency,
                                  decision::SelectAttackBatch, decision::DeclareAllocationOrder,
                                  decision::OrderCasualties, decision::RerollWoundRolls, decision::DeployUnits,
                                  decision::RetargetAttacks, decision::RollDice, decision::UseStratagems,
                                  decision::SnapShoot, decision::SelectModelAndEnemy,
                                  decision::SelectPrecisionGroup, decision::ChooseAutomaticWounds,
                                  decision::SelectDeadlyDemise, decision::PreBattleAbilities,
                                  decision::IngressMove, decision::Embark, decision::DisembarkSetUp,
                                  decision::DisembarkedMove, decision::EmergencyDisembark,
                                  decision::TakeToTheSkies, decision::SurgeMove, decision::GainMobile,
                                  decision::RemoveOperationMarker, decision::SelectCardItems,
                                  decision::ChooseAttacker, decision::ChooseSecondaryMissions,
                                  decision::ResolveSecondary, decision::ChooseRuleOption,
                                  decision::SelectRuleTargets, decision::HealWound, decision::ReturnModel,
                                  decision::Redeploy, decision::SetUpByRule, decision::PlaceMarker,
                                  decision::RuleShoot>;

WH40K_VARIANT_COMPILED_ONCE(DecisionKind, DecisionKindVariant);

struct PendingDecision {
    Side side = Side::A;  // the player who must act (not necessarily the active player, 01.03)
    DecisionKind kind;
    friend bool operator==(const PendingDecision&, const PendingDecision&) = default;
};

// The rule the decision comes from, e.g. "09.02". OrderCasualties gives 05.04 here; the state-aware form below
// tells 06.02's mortal wounds apart.
[[nodiscard]] std::string_view decision_rule(const PendingDecision& d);
// The decision kind's name, e.g. "MoveUnits"; also its JSON name.
[[nodiscard]] std::string_view decision_name(const DecisionKind& kind);
// Human-readable, e.g. "Side A: select a unit to move (09.02)".
[[nodiscard]] std::string describe(const PendingDecision& d);

struct GameState;
// M61: the rule as it applies in `state`. OrderCasualties is 06.02 when the attack in progress has mortal wounds to
// inflict ([HAZARDOUS], 24.15) or no attack is in progress (Desperate Escape, 09.07; D-099: a stratagem's effect),
// else 05.04 (D-071, D-072).
// D-095 (M94): a Hazard roll is 24.15 during an attack and 09.07 otherwise; a BattleShock roll is 08.03 in the
// Battle-shock step and 09.07 otherwise; every other roll its roll_rule.
[[nodiscard]] std::string_view decision_rule(const GameState& state, const PendingDecision& d);
// describe() with that rule.
[[nodiscard]] std::string describe(const GameState& state, const PendingDecision& d);

}  // namespace wh40k::core
