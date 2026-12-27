#pragma once

// GameEvent: what happened, for the UI's animation and the dice/combat log. Each event type has a
// rule number (event_rule). Events are returned by apply_action/start_game; they are not part of
// GameState (D-014).

#include <array>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "core/geometry/primitives.hpp"
#include "core/rules/attack_sequence.hpp"
#include "core/rules/attack_types.hpp"
#include "core/rules/fight_types.hpp"
#include "core/rules/leadership.hpp"
#include "core/rules/mortal_wounds.hpp"
#include "core/rules/move_types.hpp"
#include "core/state/mission_state.hpp"
#include "core/rules/shooting_types.hpp"
#include "core/state/flow.hpp"
#include "core/state/secondary.hpp"
#include "core/types/compiled_once.hpp"
#include "core/types/ids.hpp"

namespace wh40k::core {

namespace event {
struct BattleRoundStarted {  // 07.01
    int round = 0;
    friend bool operator==(const BattleRoundStarted&, const BattleRoundStarted&) = default;
};
struct BattleRoundEnded {  // 07.03
    int round = 0;
    friend bool operator==(const BattleRoundEnded&, const BattleRoundEnded&) = default;
};
struct TurnStarted {  // 07.02
    int round = 0;
    Side side = Side::A;
    friend bool operator==(const TurnStarted&, const TurnStarted&) = default;
};
struct TurnEnded {  // 07.02
    int round = 0;
    Side side = Side::A;
    friend bool operator==(const TurnEnded&, const TurnEnded&) = default;
};
struct PhaseStarted {  // 08-12
    Phase phase = Phase::None;
    Side side = Side::A;  // whose turn
    friend bool operator==(const PhaseStarted&, const PhaseStarted&) = default;
};
struct PhaseEnded {
    Phase phase = Phase::None;
    Side side = Side::A;
    friend bool operator==(const PhaseEnded&, const PhaseEnded&) = default;
};
struct UnitRemainedStationary {  // 09.04
    UnitId unit;
    // M110 (D-112): the unit is in strategic reserves and stays there (app 09.02.01). JSON omitted when false.
    bool in_reserves = false;
    // M111 (D-113): the unit is embarked within a TRANSPORT and stays embarked (09.02). JSON omitted when false.
    bool embarked = false;
    friend bool operator==(const UnitRemainedStationary&, const UnitRemainedStationary&) = default;
};
struct MoveStarted {  // 09.02: the unit is selected to make this move
    UnitId unit;
    MoveType move_type = MoveType::Normal;
    std::optional<FallBackMode> mode;
    friend bool operator==(const MoveStarted&, const MoveStarted&) = default;
};
struct AdvanceRolled {  // 09.06 Before Moving (D-005: reused if the unit advances again this phase)
    UnitId unit;
    int roll = 0;
    bool reused = false;
    friend bool operator==(const AdvanceRolled&, const AdvanceRolled&) = default;
};
struct HazardRollsMade {  // 09.07 Desperate Escape, 06.03
    UnitId unit;
    HazardRolls rolls;
    friend bool operator==(const HazardRollsMade&, const HazardRollsMade&) = default;
};
struct MortalWoundsInflicted {  // 06.02
    UnitId unit;
    MortalWoundsResult result;
    friend bool operator==(const MortalWoundsInflicted&, const MortalWoundsInflicted&) = default;
};
struct ModelMoveProposed {  // 03.01: a model's path (start position first)
    UnitId unit;
    ModelId model;
    std::vector<Position> path;
    float distance_mm = 0.0f;
    // D-074 (M65): as ModelPath::facings: empty when the path turns the model nowhere, otherwise one per path point
    // (the start's first). Omitted from JSON when empty.
    std::vector<float> facings{};
    friend bool operator==(const ModelMoveProposed&, const ModelMoveProposed&) = default;
};
struct UnitMoveCommitted {  // 03.01 Ending a Move: the move ended
    UnitId unit;
    MoveType move_type = MoveType::Normal;
    friend bool operator==(const UnitMoveCommitted&, const UnitMoveCommitted&) = default;
};
struct UnitMoveReverted {  // 03.01: models returned to their start positions; not selected to make that move
    UnitId unit;
    std::vector<std::string> reasons;  // rule-cited; empty when the player reset the move
    friend bool operator==(const UnitMoveReverted&, const UnitMoveReverted&) = default;
};
struct BattleShockRolled {  // 01.07 (e.g. after a Desperate Escape, 09.07)
    UnitId unit;
    BattleShockRoll roll;
    friend bool operator==(const BattleShockRolled&, const BattleShockRolled&) = default;
};
struct ShootingStarted {  // 10.02: the unit is selected to shoot, with its weapons and targets (04.01, 04.02)
    UnitId unit;
    ShootingType type = ShootingType::Normal;
    std::vector<WeaponSelection> selections;
    friend bool operator==(const ShootingStarted&, const ShootingStarted&) = default;
};
struct ChargeDeclared {  // 11.02 Declare Charge
    UnitId unit;
    friend bool operator==(const ChargeDeclared&, const ChargeDeclared&) = default;
};
struct ChargeRolled {  // 11.02 Make Charge Roll; the enemy units that can be charge targets (11.04)
    UnitId unit;
    TwoD6 roll;
    std::vector<UnitId> eligible_targets;
    // D-097 (M96): 15.11 Into the Fray changed a result above 6 to this (6), the charge move's maximum distance.
    std::optional<int> capped{};
    // M113 (D-115): 21.03 / FAQ Q59: the FLYING unit takes to the skies, so the charge move's maximum distance is this
    // (2" less than the roll, or Into the Fray's 6). Omitted from JSON when absent.
    std::optional<int> skies_distance{};
    friend bool operator==(const ChargeRolled&, const ChargeRolled&) = default;
};
struct ChargeTargetsSelected {  // 11.04 Before Moving
    UnitId unit;
    std::vector<UnitId> targets;
    friend bool operator==(const ChargeTargetsSelected&, const ChargeTargetsSelected&) = default;
};
struct ChargeResolved {  // 11.02 Attempt Charge: the charge is resolved
    UnitId unit;
    bool charge_move_made = false;  // true: the unit made its charge move (Fights First, 11.04)
    std::string reason;             // rule-cited when no charge move was made; empty otherwise
    friend bool operator==(const ChargeResolved&, const ChargeResolved&) = default;
};
struct PileInStarted {  // 12.03 Before Moving: the pile-in targets
    UnitId unit;
    std::vector<UnitId> targets;
    friend bool operator==(const PileInStarted&, const PileInStarted&) = default;
};
struct UnitSelectedToFight {  // 12.04: the unit is selected to fight, with its fight type
    UnitId unit;
    FightType type = FightType::Normal;
    bool forced = false;  // 12.08 Engaging Consolidation
    friend bool operator==(const UnitSelectedToFight&, const UnitSelectedToFight&) = default;
};
struct FightPassed {  // Appendix: Eligible to Fight, but Unable to Fight
    Side side = Side::A;
    friend bool operator==(const FightPassed&, const FightPassed&) = default;
};
struct MeleeAttacksDeclared {  // 04.01 / 04.02 While Fighting: weapons and targets (empty: no attacks)
    UnitId unit;
    std::vector<WeaponSelection> selections;
    friend bool operator==(const MeleeAttacksDeclared&, const MeleeAttacksDeclared&) = default;
};
struct FightStepEnded {  // 12.04 / Appendix: why the Fight step ended
    std::string reason;
    friend bool operator==(const FightStepEnded&, const FightStepEnded&) = default;
};
struct ConsolidationStarted {  // 12.08 Before Moving: the mode and the selected enemy units or objective
    UnitId unit;
    ConsolidationMode mode = ConsolidationMode::Ongoing;
    std::vector<UnitId> targets;
    std::optional<std::size_t> objective{};  // M90 (D-091): Objective Consolidation's area; JSON omits it when empty
    std::string objective_name{};             // its name, for the log (as ObjectiveControlChanged); omitted when empty
    friend bool operator==(const ConsolidationStarted&, const ConsolidationStarted&) = default;
};
struct UnitsForcedToFight {  // 12.08 Engaging Consolidation After Moving
    std::vector<UnitId> units;
    friend bool operator==(const UnitsForcedToFight&, const UnitsForcedToFight&) = default;
};
struct CommandPointGained {  // 08.02 Gain Core CP
    Side side = Side::A;
    int total = 0;  // the side's CP after gaining
    friend bool operator==(const CommandPointGained&, const CommandPointGained&) = default;
};
struct BattleShockEnded {  // 08.03: the unit was battle-shocked and passed its battle-shock roll
    UnitId unit;
    friend bool operator==(const BattleShockEnded&, const BattleShockEnded&) = default;
};
struct ModelRemovedForCoherency {  // 03.03 Regaining Coherency: destroyed, with no on-death rules
    UnitId unit;
    ModelId model;
    friend bool operator==(const ModelRemovedForCoherency&, const ModelRemovedForCoherency&) = default;
};
struct AttackBatchesGathered {  // 04.03: the attacking unit's attacks, grouped (D-006)
    UnitId attacker;
    std::vector<AttackBatch> batches;
    // M145 (D-147): the context the batches were made with (AttackFlow::context), so a reader needn't re-derive
    // [HEAVY] or the charge from the batches' totals.
    AttackContext context;
    friend bool operator==(const AttackBatchesGathered&, const AttackBatchesGathered&) = default;
};
struct AttackBatchSelected {  // 04.03 Gather Attack Dice
    UnitId attacker;
    std::size_t batch = 0;
    UnitId target;
    int attack_dice = 0;
    friend bool operator==(const AttackBatchSelected&, const AttackBatchSelected&) = default;
};
struct HitRollsMade {  // 05.01
    std::size_t batch = 0;
    HitRolls rolls;
    friend bool operator==(const HitRollsMade&, const HitRollsMade&) = default;
};
struct WoundRollsMade {  // 05.02
    std::size_t batch = 0;
    WoundRolls rolls;
    friend bool operator==(const WoundRollsMade&, const WoundRollsMade&) = default;
};
struct AllocationOrderDeclared {  // 05.03: groups in allocation order
    UnitId target;
    std::vector<AllocationGroup> groups;
    friend bool operator==(const AllocationOrderDeclared&, const AllocationOrderDeclared&) = default;
};
struct SaveRollsMade {  // 05.03 Make Save Rolls (unmodified, roll order)
    UnitId target;
    std::vector<int> rolls;
    friend bool operator==(const SaveRollsMade&, const SaveRollsMade&) = default;
};
struct SavesResolved {  // 05.04: one step per save roll, lowest first; excess attacks lost
    UnitId target;
    InflictDamageResult result;
    friend bool operator==(const SavesResolved&, const SavesResolved&) = default;
};
// M99 (D-101): 24.10 [DEVASTATING WOUNDS]: a batch's critical wounds inflicted their mortal wounds on the target (06.02),
// after its normal damage; each step is one critical wound's D on one model. With no step and every critical wound
// lost, the normal damage had already destroyed the unit.
struct DevastatingWoundsInflicted {
    UnitId attacker;
    UnitId target;
    DevastatingWoundsResult result;
    friend bool operator==(const DevastatingWoundsInflicted&, const DevastatingWoundsInflicted&) = default;
};
// M101 (D-103): 24.28 [PRECISION]: at the start of the Allocation Order step the attacking unit's player selected the
// allocation group of this CHARACTER model of the target as the current one, or none.
struct PrecisionGroupSelected {
    UnitId attacker;
    UnitId target;
    std::optional<ModelId> character;
    friend bool operator==(const PrecisionGroupSelected&, const PrecisionGroupSelected&) = default;
};
struct ModelDestroyed {  // Rules Appendix: Destroyed
    UnitId unit;
    ModelId model;
    friend bool operator==(const ModelDestroyed&, const ModelDestroyed&) = default;
};
struct UnitDestroyed {  // Rules Appendix: Destroyed
    UnitId unit;
    friend bool operator==(const UnitDestroyed&, const UnitDestroyed&) = default;
};
struct AttacksLost {  // D-093 (04.03.03): the target is gone and no new one was selected; those attacks are lost
    UnitId target;
    std::size_t batch = 0;
    int attack_dice = 0;
    std::vector<RandomAttackDice> random_attacks{};  // D-069: its random A, lost unrolled (JSON omitted when empty)
    friend bool operator==(const AttacksLost&, const AttacksLost&) = default;
};
struct GameOver {  // D-007
    std::optional<Side> winner;  // nullopt: a draw
    std::string reason;
    // D-076 (M67): both sides' points destroyed, when the scenario decides the game on them (JSON omitted otherwise).
    std::optional<PointsTally> points{};
    // D-084 (M86): both sides' victory points, when the scenario plays the mission (JSON omitted otherwise).
    std::optional<VpTally> vp{};
    friend bool operator==(const GameOver&, const GameOver&) = default;
};
struct WoundRollsRerolled {  // 24.38 [TWIN-LINKED], D-011 (D-072): the attacker's re-rolls of a batch's wound rolls
    std::size_t batch = 0;
    std::vector<WoundReroll> rerolls;  // each re-rolled die (index, before, after), in index order; empty: kept
    WoundRolls rolls;                  // every wound roll of the batch after the re-rolls
    friend bool operator==(const WoundRollsRerolled&, const WoundRollsRerolled&) = default;
};
struct AttackDiceRolled {  // 04.03 Gather Attack Dice, D-069: a batch's random A, one per model and weapon
    std::size_t batch = 0;
    std::vector<AttackDiceRoll> rolls;  // in selection order; each roll's bonus dice added after it
    int attack_dice = 0;                // the batch's attack dice once gathered (fixed ones included)
    friend bool operator==(const AttackDiceRolled&, const AttackDiceRolled&) = default;
};
struct DeploymentStarted {  // D-081 (M74): the armies are set up by hand, the sides alternating
    Side first = Side::A;   // the side that sets up first (the one taking the second turn, if it has units)
    friend bool operator==(const DeploymentStarted&, const DeploymentStarted&) = default;
};
struct UnitSetUp {  // 03.02 (D-081): the unit is set up on the battlefield
    UnitId unit;
    Side side = Side::A;
    friend bool operator==(const UnitSetUp&, const UnitSetUp&) = default;
};
struct UnitNotSetUp {  // D-081: no legal spot was left; the unit counts as destroyed (UnitDestroyed follows)
    UnitId unit;
    Side side = Side::A;
    friend bool operator==(const UnitNotSetUp&, const UnitNotSetUp&) = default;
};
struct ObjectiveControlChanged {  // 14.02 (D-084, M86): an objective's controller changed at the end of a phase or turn
    std::size_t objective = 0;        // index into GameState::mission->objectives
    std::string name;
    std::optional<Side> controller;   // nullopt: neither player controls it now
    std::array<int, 2> levels{};      // both players' levels of control, indexed by side_index
    friend bool operator==(const ObjectiveControlChanged&, const ObjectiveControlChanged&) = default;
};
struct AttacksRetargeted {  // 04.03.03 (D-093, M92): weapons whose target was gone select new targets
    UnitId attacker;
    std::vector<AttackRetarget> retargets;  // each selection and its new target, in selection order
    std::vector<WeaponSelection> selections;  // those selections as recorded now (04.02), in the same order
    std::size_t first_batch = 0;            // index of the first new batch in the attack's batches
    std::vector<AttackBatch> batches;       // the new batches (04.03, D-006), gathered from those selections
    friend bool operator==(const AttacksRetargeted&, const AttacksRetargeted&) = default;
};
struct VictoryPointsScored {  // D-084 (M86): a player scores an objective they control in their Command phase
    Side side = Side::A;
    std::size_t objective = 0;
    std::string name;
    int vp = 0;
    int total = 0;  // the side's objective VP after scoring
    friend bool operator==(const VictoryPointsScored&, const VictoryPointsScored&) = default;
};
// D-096 (M95): one attack's random D, rolled once its model is selected (05.04 Resolve Damage, D-069): the attacking
// unit's player makes it (a Damage roll per attack that inflicts damage). The damage is resolved with the batch, at
// its end (SavesResolved).
struct DamageRolled {
    UnitId attacker;
    UnitId target;
    ModelId model;  // the model selected for the attack (05.04 Select Model)
    DiceExpr damage;  // the weapon's D
    CharacteristicRoll roll;
    friend bool operator==(const DamageRolled&, const DamageRolled&) = default;
};
// D-096 (M95): a stratagem is used (15.01): its target is selected and its CP are paid; its effect follows.
struct StratagemUsed {
    Side side = Side::A;
    Stratagem stratagem = Stratagem::CommandReroll;
    UnitId unit;
    int cost = 0;
    int cp_left = 0;  // the side's CP after paying
    std::optional<StratagemMode> mode{};  // D-097: Heroic Intervention's mode
    // M149 (D-151): a faction stratagem's name (its inventory's), its further targets, and the rule that changed its
    // cost (15.01.01); each omitted from JSON when empty.
    std::string name{};
    std::vector<UnitId> also{};
    std::string discount{};
    friend bool operator==(const StratagemUsed&, const StratagemUsed&) = default;
};
// M102 (D-104): 24.36 with a random X: one roll of X per critical hit of the batch, made once its hit rolls stand.
struct SustainedHitsRolled {
    std::size_t batch = 0;
    DiceExpr x;
    std::vector<CharacteristicRoll> rolls;  // one per critical hit
    int sustained_hits = 0;                 // their sum: the additional hits
    friend bool operator==(const SustainedHitsRolled&, const SustainedHitsRolled&) = default;
};
// M102 (D-104): 24.23 with [DEVASTATING WOUNDS]: the attacker's choice of how many critical hits wound automatically.
struct AutomaticWoundsChosen {
    UnitId attacker;
    std::size_t batch = 0;
    int automatic = 0;
    int critical_hits = 0;
    friend bool operator==(const AutomaticWoundsChosen&, const AutomaticWoundsChosen&) = default;
};
// M102 (D-104): the random A of the melee weapons selected (04.01), rolled before Select Targets (04.02), per model and
// weapon in order.
struct MeleeAttacksRolled {
    UnitId unit;
    std::vector<MeleeRandomAttacks> rolls;  // each with its roll
    friend bool operator==(const MeleeAttacksRolled&, const MeleeAttacksRolled&) = default;
};
// D-096 (M95): what a re-rolled roll is now: the roll's own event, rebuilt from its dice after the re-roll.
// M147 (D-149): a battle-shock roll too (a record re-rolls it; 15.02 never does). Appended at the end only.
// M113 (D-115): 21.02 MAXIMUM DISTANCE: the surge move's distance roll (its dice `faces`, `expression` such as "D6+2"),
// `distance_in` the move's maximum distance; or `reused` (D-005: the roll made for this offer stands, no dice rolled).
struct SurgeRolled {
    UnitId unit;
    std::string expression;
    std::vector<int> faces;
    int distance_in = 0;
    bool reused = false;
    friend bool operator==(const SurgeRolled&, const SurgeRolled&) = default;
};
// M168b (D-175): a surge distance re-rolled by a record (Synaptic Goading) is one too.
using RerolledRoll = std::variant<AdvanceRolled, ChargeRolled, HazardRollsMade, AttackDiceRolled, HitRollsMade,
                                  WoundRollsMade, SaveRollsMade, DamageRolled, MeleeAttacksRolled, BattleShockRolled,
                                  SurgeRolled>;
// D-096 (M95): 15.02 Command Re-roll: the roll's dice before and after (01.05.02: a die is re-rolled once, before
// modifiers), and the roll as it now stands.
struct DiceRerolled {
    RollKind roll = RollKind::Hit;
    UnitId unit;
    std::optional<std::size_t> die;  // the die picked; absent for a roll re-rolled in full (a charge roll, 15.02)
    std::vector<int> before;
    std::vector<int> after;
    RerolledRoll result;
    friend bool operator==(const DiceRerolled&, const DiceRerolled&) = default;
};
// D-096 (M95): 15.04 Insane Bravery: the unit's battle-shock roll is automatically successful (01.05.01): no dice are
// rolled, and the unit does not become battle-shocked.
struct BattleShockPassedAutomatically {
    UnitId unit;
    friend bool operator==(const BattleShockPassedAutomatically&, const BattleShockPassedAutomatically&) = default;
};
// D-099 (M97): 15.05 Explosives / 15.06 Crushing Impact EFFECT steps 1-2: the model of the stratagem's unit and the enemy
// unit are selected. Its rule is the stratagem's.
struct ModelAndEnemySelected {
    Stratagem stratagem = Stratagem::Explosives;
    UnitId unit;
    ModelId model;
    UnitId enemy;
    friend bool operator==(const ModelAndEnemySelected&, const ModelAndEnemySelected&) = default;
};
// D-099: EFFECT step 3: the stratagem's dice (Explosives: six D6; Crushing Impact: as many as the model's T), and the
// mortal wounds they inflict once capped (06.02 follows): each 4+ (Explosives) or 5+ (Crushing Impact) on the enemy
// unit, and each 1 on the unit (Crushing Impact), each at most 6 (Crushing Impact; the user's ruling). Its rule is the
// stratagem's.
struct StratagemDiceRolled {
    Stratagem stratagem = Stratagem::Explosives;
    UnitId unit;
    ModelId model;
    UnitId enemy;
    std::vector<int> dice;
    int enemy_mortal_wounds = 0;
    int unit_mortal_wounds = 0;
    friend bool operator==(const StratagemDiceRolled&, const StratagemDiceRolled&) = default;
};
// M104 (D-106): 24.12 Feel No Pain X+: the D6s for the wounds a model would lose, each X+ not lost. For an attack (05.04)
// or a critical wound (24.10) they are one model's (`model`); for a set of mortal wounds (06.02) one per mortal wound,
// in order, for the models the casualty order selects (`model` absent). Who lost what is in the damage that follows.
struct FeelNoPainRolled {
    UnitId unit;
    std::optional<ModelId> model;
    int x = 0;
    std::vector<int> dice;
    friend bool operator==(const FeelNoPainRolled&, const FeelNoPainRolled&) = default;
};
// M104 (D-106): 24.08 Deadly Demise: the D6 for a destroyed model; on a 6 it suffers a deadly demise, and `units` are the
// units within 6" of it (empty on anything else, or when none is within 6").
struct DeadlyDemiseRolled {
    UnitId unit;
    ModelId model;
    int roll = 0;
    std::vector<UnitId> units;
    int need = 6;  // M204 (D-234): the D6's success (a rule's "on a N+ instead"); JSON omitted when 6
    friend bool operator==(const DeadlyDemiseRolled&, const DeadlyDemiseRolled&) = default;
};
// M104 (D-106): 24.02 for 24.08: the controlling player selected the instance that applies (or it was the only one).
struct DeadlyDemiseSelected {
    UnitId unit;
    ModelId model;
    DiceExpr x;
    friend bool operator==(const DeadlyDemiseSelected&, const DeadlyDemiseSelected&) = default;
};
// M104 (D-106): 24.08 with a random X: "roll separately for each unit within 6"" (one roll per unit, in order).
struct DeadlyDemiseWoundsRolled {
    UnitId unit;
    ModelId model;
    DiceExpr x;
    std::vector<UnitId> units;
    std::vector<CharacteristicRoll> rolls;  // one per unit
    friend bool operator==(const DeadlyDemiseWoundsRolled&, const DeadlyDemiseWoundsRolled&) = default;
};
// M104 (D-106): a deadly demise not resolved, because a side has no models left on the battlefield and the game ends
// (D-007, as D-071 and D-099 section 6). `units`: those whose mortal wounds lapse (empty before its D6).
struct DeadlyDemiseNotResolved {
    UnitId unit;
    ModelId model;
    std::vector<UnitId> units;
    friend bool operator==(const DeadlyDemiseNotResolved&, const DeadlyDemiseNotResolved&) = default;
};
// M104 (D-106): a core ability the engine needs here and can't read (unit_ability::Unknown: "Deadly Demise" without its
// X in a state saved before M103), so nothing of it is applied. `rule` is the ability's ("24.08", "24.12").
struct UnreadableAbility {
    UnitId unit;
    std::string text;
    std::string rule;
    friend bool operator==(const UnreadableAbility&, const UnreadableAbility&) = default;
};
// M106 (D-108): the Resolve Pre-battle Abilities step starts (24.31): one or more units can make a scout move; the
// players alternate, starting with `first`, the player who takes the first turn (FAQ Q54), or the only one with units.
struct PreBattleStarted {
    Side first = Side::A;
    friend bool operator==(const PreBattleStarted&, const PreBattleStarted&) = default;
};
// M106 (D-108): 24.31 "you can": the unit makes no scout move; its pre-battle ability is resolved.
struct ScoutMoveSkipped {
    UnitId unit;
    Side side = Side::A;
    friend bool operator==(const ScoutMoveSkipped&, const ScoutMoveSkipped&) = default;
};
// M107 (D-109): the last model of one part of an attached unit is destroyed while the unit has models left (19.04:
// its abilities no longer apply; D-076: its points count in full). `name` is the part's datasheet name (the bodyguard
// unit's for its own part); `bodyguard` says which part it was. A destroyed unit has UnitDestroyed instead.
struct AttachedPartDestroyed {
    UnitId unit;
    std::string name;
    bool bodyguard = false;
    friend bool operator==(const AttachedPartDestroyed&, const AttachedPartDestroyed&) = default;
};
// M108 (D-110): 16.01 Starting an Action: the unit starts the action (an index into GameState::actions) and performs it.
struct ActionStarted {
    UnitId unit;
    std::size_t action = 0;
    std::string name;  // the action's name (ActionDefinition::name), for the log
    friend bool operator==(const ActionStarted&, const ActionStarted&) = default;
};
// M108 (D-110): 16.01 Completing an Action: the unit completes the action; its EFFECT is triggered (the side's record).
struct ActionCompleted {
    UnitId unit;
    std::size_t action = 0;
    std::string name;  // the action's name (ActionDefinition::name), for the log
    friend bool operator==(const ActionCompleted&, const ActionCompleted&) = default;
};
// M108 (D-110): 16.01 / 01.07: the unit does not complete the action it was performing: `reason` says why, rule-cited
// (it made a move, left the battlefield or became battle-shocked).
struct ActionNotCompleted {
    UnitId unit;
    std::size_t action = 0;
    std::string name;  // the action's name (ActionDefinition::name), for the log
    std::string reason;
    friend bool operator==(const ActionNotCompleted&, const ActionNotCompleted&) = default;
};
// M109 (D-111): 14.03: `side`'s army secures the objective: a rule of `unit` (an index into GameState::secure_rules),
// which is controlling it (14.02), at the end of a phase of its player's turn.
struct ObjectiveSecured {
    std::size_t objective = 0;  // index into GameState::mission->objectives
    std::string name;           // the objective's name, for the log
    Side side = Side::A;
    UnitId unit;
    std::size_t rule = 0;
    std::string rule_name;      // the rule's name (SecureRule::name), for the log
    friend bool operator==(const ObjectiveSecured&, const ObjectiveSecured&) = default;
};
// M109 (D-111): 14.03: the objective `side` had secured is no longer secured: at the end of a phase its opponent's level
// of control was greater than its own (`levels`, indexed by side_index). ObjectiveControlChanged follows.
struct SecuredObjectiveLost {
    std::size_t objective = 0;  // index into GameState::mission->objectives
    std::string name;           // the objective's name, for the log
    Side side = Side::A;        // the player that had secured it
    std::array<int, 2> levels{};
    friend bool operator==(const SecuredObjectiveLost&, const SecuredObjectiveLost&) = default;
};
// M110 (D-112): 20.04: the unit has made an ingress move: it is set up on the battlefield from strategic reserves (in its
// Movement phase's Move Units step, or by 15.07 Rapid Ingress). `deep_strike`: the set-up was legal only by 24.09 Deep
// Strike (a model is outside the 6" of the battlefield edges, or within the opponent's zone before battle round 3).
struct UnitArrived {
    UnitId unit;
    Side side = Side::A;
    bool deep_strike = false;
    friend bool operator==(const UnitArrived&, const UnitArrived&) = default;
};
// M110 (D-112): 24.31: in the Resolve Pre-battle Abilities step, the Scouts unit is set up from strategic reserves wholly
// within its deployment zone.
struct ScoutsSetUp {
    UnitId unit;
    Side side = Side::A;
    friend bool operator==(const ScoutsSetUp&, const ScoutsSetUp&) = default;
};
// M110 (D-112): 20.03 (app 20.01.02): the unit was still in strategic reserves at the end of battle round 3 (or of the
// battle's last round), so it is destroyed, with no rule "when destroyed" triggered. UnitDestroyed follows.
struct ReservesDestroyed {
    UnitId unit;
    Side side = Side::A;
    // M114 (D-116): destroyed by app 20.01.02 at the end of the final turn of a battle, not by 20.03 at the end of battle
    // round 3 (a repositioned unit, or a battle shorter than three rounds). JSON omitted when false.
    bool final_turn = false;
    friend bool operator==(const ReservesDestroyed&, const ReservesDestroyed&) = default;
};
// M111 (D-113): 18.02: the unit embarks within the TRANSPORT (it is removed from the battlefield).
struct UnitEmbarked {
    UnitId unit;
    UnitId transport;
    Side side = Side::A;
    friend bool operator==(const UnitEmbarked&, const UnitEmbarked&) = default;
};
// M111 (D-113): 18.04 Before Moving: the embarked unit starts a disembark move in this mode; or 18.05: its TRANSPORT was
// just destroyed, so it owes an emergency disembark move (mode Emergency).
struct DisembarkStarted {
    UnitId unit;
    UnitId transport;
    DisembarkMode mode = DisembarkMode::Tactical;
    friend bool operator==(const DisembarkStarted&, const DisembarkStarted&) = default;
};
// M111 (D-113): 18.04 / 18.05: the unit is set up on the battlefield from its TRANSPORT. `destroyed`: the models an
// emergency disembark could not set up (18.05: destroyed); `battle_shocked`: Combat and Emergency's After Moving.
struct UnitDisembarked {
    UnitId unit;
    UnitId transport;
    DisembarkMode mode = DisembarkMode::Tactical;
    Side side = Side::A;
    std::vector<ModelId> destroyed{};
    bool battle_shocked = false;
    friend bool operator==(const UnitDisembarked&, const UnitDisembarked&) = default;
};
// M111 (D-113): app 03.02 / 03.02.01: the disembarking unit could not be set up: it returns to its TRANSPORT and has not
// been selected to move.
struct DisembarkCancelled {
    UnitId unit;
    UnitId transport;
    friend bool operator==(const DisembarkCancelled&, const DisembarkCancelled&) = default;
};
// M111 (D-113): 24.14 Firing Deck: the TRANSPORT has these embarked models' weapons for its attacks (weapon indices into
// the transport model's weapons from `first_index`), and `units` (embarked within it) are not eligible to shoot until the
// end of the turn.
struct FiringDeckWeapons {
    UnitId transport;
    std::vector<ModelId> models;
    std::vector<std::string> weapons;  // their names, for the log
    std::size_t first_index = 0;
    std::vector<UnitId> units;
    friend bool operator==(const FiringDeckWeapons&, const FiringDeckWeapons&) = default;
};
// M112 (D-114): 15.03 Epic Challenge's EFFECT: "Until the end of the phase, that model's melee weapons have the
// [PRECISION] ability" (`model`, a CHARACTER model of `unit`).
struct EpicChallengeAccepted {
    UnitId unit;
    ModelId model;
    friend bool operator==(const EpicChallengeAccepted&, const EpicChallengeAccepted&) = default;
};
// M112 (D-114): 15.10 Smokescreen's EFFECT: until the end of the phase, the target of an attack at `unit` (a SMOKE
// unit) or at a unit not fully visible to the attacking model because of its models has the benefit of cover (13.08).
struct SmokescreenDeployed {
    UnitId unit;
    friend bool operator==(const SmokescreenDeployed&, const SmokescreenDeployed&) = default;
};
// M113 (D-115): 21.03: the FLYING unit declared (`take`) or didn't that it takes to the skies for its `move_type` move;
// `hover`: 24.17, its maximum distance is not 2" less.
struct TakeToTheSkiesDeclared {
    UnitId unit;
    MoveType move_type = MoveType::Normal;
    bool take = false;
    bool hover = false;
    friend bool operator==(const TakeToTheSkiesDeclared&, const TakeToTheSkiesDeclared&) = default;
};
// M113 (D-115): 21.01: `attacker` has shot, and GameState::surge_rules[surge_rule] of `unit` was triggered by those
// attacks: the unit is offered a surge move (FlowState::surges).
struct SurgeMoveTriggered {
    UnitId unit;
    std::size_t surge_rule = 0;
    std::string rule_name;
    UnitId attacker;
    friend bool operator==(const SurgeMoveTriggered&, const SurgeMoveTriggered&) = default;
};
// M113 (D-115): 21.02 ELIGIBLE IF: the unit's surge move offer lapses (rule-cited `reason`: battle-shocked, engaged,
// moved this phase, no longer on the battlefield, no enemy unit).
struct SurgeMoveNotAllowed {
    UnitId unit;
    std::string reason;
    friend bool operator==(const SurgeMoveNotAllowed&, const SurgeMoveNotAllowed&) = default;
};
// M113 (D-115): 21.01 "can": the unit makes no surge move.
struct SurgeMoveDeclined {
    UnitId unit;
    friend bool operator==(const SurgeMoveDeclined&, const SurgeMoveDeclined&) = default;
};
// M113 (D-115): 21.02 BEFORE MOVING: the unit makes its surge move with `target` as the surge target.
struct SurgeMoveStarted {
    UnitId unit;
    UnitId target;
    bool instead = false;  // M174b (D-189, MV1): toward an objective instead: no surge target. JSON omitted when false.
    friend bool operator==(const SurgeMoveStarted&, const SurgeMoveStarted&) = default;
};
// M114 (D-116): 23.02: at the end of its opponent's turn, the AIRCRAFT unit on the battlefield is placed in strategic
// reserves (a repositioned unit, 20.02).
struct AircraftPlacedInReserves {
    UnitId unit;
    Side side = Side::A;
    friend bool operator==(const AircraftPlacedInReserves&, const AircraftPlacedInReserves&) = default;
};
// M115 (D-117): 24.35: the Super-Heavy Walker unit gains MOBILE for this move (`gain`), or not.
struct MobileDeclared {
    UnitId unit;
    MoveType move_type = MoveType::Normal;
    bool gain = false;
    friend bool operator==(const MobileDeclared&, const MobileDeclared&) = default;
};
// M115 (D-117): 24.35: the D6 when its move with MOBILE gained ended; on a 1 the unit is battle-shocked.
struct MobileRolled {
    UnitId unit;
    int roll = 0;
    bool battle_shocked = false;
    // M160 (D-166, M2): the record whose move passed a terrain feature taller than its N" (the same D6: on a 1 the unit
    // is battle-shocked); empty for 24.35's. JSON "name", omitted when empty.
    std::string rule{};
    friend bool operator==(const MobileRolled&, const MobileRolled&) = default;
};
// M119 (D-121): a card's tag added to the mission state (or re-dated: one tag per name, subject and owner).
struct TagAdded {
    MissionTag tag;
    friend bool operator==(const TagAdded&, const TagAdded&) = default;
};
// M119 (D-121): a tag removed, by a card (`expired` false) or as its lifetime ended (the end of the turn, the start of
// its owner's next turn).
struct TagRemoved {
    MissionTag tag;
    bool expired = false;
    friend bool operator==(const TagRemoved&, const TagRemoved&) = default;
};
// M119 (D-121): an operation marker placed on (attached to) an objective or a terrain area.
struct OperationMarkerPlaced {
    OperationMarker marker;
    friend bool operator==(const OperationMarkerPlaced&, const OperationMarkerPlaced&) = default;
};
// M119 (D-121): an operation marker removed from the battlefield.
struct OperationMarkerRemoved {
    OperationMarker marker;
    friend bool operator==(const OperationMarkerRemoved&, const OperationMarkerRemoved&) = default;
};
// M121 (D-123): a player scores a row of one of their mission cards (07.02, 07.03, 08.05): the card (an index into
// Mission::cards), the block and row, how many items its test counted, the VP gained after the caps and the VP over
// them (ignored), and the side's card VP after it.
struct MissionVpScored {
    Side side = Side::A;
    std::size_t card = 0;
    std::string card_name;
    std::size_t block = 0;
    std::size_t row = 0;
    int count = 0;
    int vp = 0;
    int ignored = 0;
    int total = 0;
    friend bool operator==(const MissionVpScored&, const MissionVpScored&) = default;
};
// M122 (D-124): a player makes a mission card rule's selection (card and rule indices; `unit` for a selection made for
// each tagged unit): the items selected (objective or terrain area indices, or unit ids; none: they select nothing).
struct CardItemsSelected {
    Side side = Side::A;
    std::size_t card = 0;
    std::string card_name;
    std::size_t rule = 0;
    std::optional<UnitId> unit;
    std::vector<std::uint32_t> items;
    friend bool operator==(const CardItemsSelected&, const CardItemsSelected&) = default;
};
// M126 (D-128): a player rolls their D6 in a roll-off (app 01.05.05): the Companion's step 5 (roles) or 10 (first turn).
struct RollOffRolled {
    RollOffPurpose purpose = RollOffPurpose::Roles;
    Side side = Side::A;
    int roll = 0;
    friend bool operator==(const RollOffRolled&, const RollOffRolled&) = default;
};
// M126 (D-128): both have rolled: the winner (the highest), or none on a tie (both roll again). For the first turn the
// winner takes the first turn (step 10).
struct RollOffResolved {
    RollOffPurpose purpose = RollOffPurpose::Roles;
    std::array<int, 2> rolls{};  // by side_index
    std::optional<Side> winner;
    friend bool operator==(const RollOffResolved&, const RollOffResolved&) = default;
};
// M126 (D-128): the roll-off's winner (`chooser`) decided who is the Attacker (step 5); the other is the Defender.
struct AttackerChosen {
    Side chooser = Side::A;
    Side attacker = Side::A;
    friend bool operator==(const AttackerChosen&, const AttackerChosen&) = default;
};
// M127 (D-129): step 6: the player has noted down their choice (secretly: the choice is not in the event).
struct SecondaryMissionsChosen {
    Side side = Side::A;
    friend bool operator==(const SecondaryMissionsChosen&, const SecondaryMissionsChosen&) = default;
};
// M127 (D-129): both have chosen: each player's mode and Fixed cards (by side_index), revealed.
struct SecondaryMissionsRevealed {
    std::array<SecondaryMode, 2> modes{};
    std::array<std::vector<std::string>, 2> fixed{};
    friend bool operator==(const SecondaryMissionsRevealed&, const SecondaryMissionsRevealed&) = default;
};
// M127 (D-129): a Tactical player drew a card; it is active for them.
struct SecondaryMissionDrawn {
    Side side = Side::A;
    std::string card;
    friend bool operator==(const SecondaryMissionDrawn&, const SecondaryMissionDrawn&) = default;
};
// M127 (D-129): an active card is no longer active: discarded (WHEN DRAWN, the swap, the end of the turn) or set aside
// to be shuffled back into the deck (WHEN DRAWN). `cp`: the player's CP afterwards (the swap's 1CP spent, the end of
// turn's 1CP gained).
struct SecondaryMissionDiscarded {
    Side side = Side::A;
    std::string card;
    SecondaryDiscard why = SecondaryDiscard::EndOfTurn;
    int cp = 0;
    friend bool operator==(const SecondaryMissionDiscarded&, const SecondaryMissionDiscarded&) = default;
};
// M127 (D-129): a Tactical card's conditions were met: its VP gained (after the caps; MissionVpScored per row) and it is
// discarded, achieved.
struct SecondaryMissionAchieved {
    Side side = Side::A;
    std::string card;
    int vp = 0;
    friend bool operator==(const SecondaryMissionAchieved&, const SecondaryMissionAchieved&) = default;
};
// M147 (D-149): the records' re-rolls (app 01.05.02: before modifiers, a die once; a roll of several dice added together
// in full) or a die set to a value (`set_to`, app 01.05.08) of the roll in the window: the rules (by name), the dice
// changed (indices into the roll's dice), the dice before and after, and the roll as it now stands.
struct RollChangedByRule {
    RollKind roll = RollKind::Hit;
    UnitId unit;
    std::vector<std::string> rules;
    std::vector<std::size_t> dice;
    std::vector<int> before;
    std::vector<int> after;
    std::optional<int> set_to;
    RerolledRoll result;
    friend bool operator==(const RollChangedByRule&, const RollChangedByRule&) = default;
};
// M148 (D-150): a triggered rule resolved (an optional one used, or a mandatory one): the rule (by name), whose rule it
// is, and its subject (none: the army's).
struct RuleUsed {
    std::string rule;
    Side side = Side::A;
    std::optional<UnitId> unit;
    friend bool operator==(const RuleUsed&, const RuleUsed&) = default;
};
// M148 (D-150): a triggered rule's option chosen (0-based; ChooseRuleOption).
struct RuleOptionChosen {
    std::string rule;
    Side side = Side::A;
    std::optional<UnitId> unit;
    std::uint32_t option = 0;
    std::string label;  // the option in words ("[LETHAL HITS]"; rule_option_label)
    friend bool operator==(const RuleOptionChosen&, const RuleOptionChosen&) = default;
};
// M148 (D-150): a triggered rule's selection (SelectRuleTargets), under its name ("focus") if it has one.
struct RuleUnitsSelected {
    std::string rule;
    Side side = Side::A;
    std::string as;
    std::vector<UnitId> units;
    friend bool operator==(const RuleUnitsSelected&, const RuleUnitsSelected&) = default;
};
// M149 (D-151): app 02.02.04: a model of `unit` regained one lost wound (`rule`'s heal).
struct ModelHealed {
    std::string rule;
    UnitId unit;
    ModelId model;
    int wounds_remaining = 0;
    friend bool operator==(const ModelHealed&, const ModelHealed&) = default;
};
// M150 (D-152): app 03.02.03: `unit` is removed from the battlefield to be deployed again (or, `reserves`, set up in
// strategic reserves); `returned`: no legal spot was found, so it is back where it was (app 03.02.01).
struct UnitRedeployed {
    UnitId unit;
    Side side = Side::A;
    bool reserves = false;
    bool returned = false;
    friend bool operator==(const UnitRedeployed&, const UnitRedeployed&) = default;
};
// M151 (D-153): app 05.04.05: the D6 for `model` of `unit`, destroyed under `rule` (Death Frenzy): on `on`+ (`stays`)
// it is not removed from play and fights with its unit.
struct FightOnDeathRolled {
    std::string rule;
    UnitId unit;
    ModelId model;
    int roll = 0;
    int on = 4;
    bool stays = false;
    bool shoots = false;  // M204 (D-234): a shoot on death: it stays to shoot; JSON omitted when false
    friend bool operator==(const FightOnDeathRolled&, const FightOnDeathRolled&) = default;
};
// M151 (D-153): app 05.04.05: a destroyed model that stayed to fight is removed from play (its unit has fought, or the
// phase ended); the rules its destruction triggers are resolved now.
struct FightingDeadRemoved {
    UnitId unit;
    ModelId model;
    bool shot = false;  // M204 (D-234): a shoot on death's model; JSON omitted when false
    friend bool operator==(const FightingDeadRemoved&, const FightingDeadRemoved&) = default;
};
// M160 (D-166, R1): a rule (`rule`, a record's name) removes `unit` from the battlefield and places it into strategic
// reserves: a repositioned unit (20.02).
struct UnitPlacedInReserves {
    UnitId unit;
    Side side = Side::A;
    std::string rule;
    friend bool operator==(const UnitPlacedInReserves&, const UnitPlacedInReserves&) = default;
};
// ---- M168b (D-175): the long tail's events ----

// A rule (`rule`) added `unit` to `side`'s army (a new unit, or an identical copy of a destroyed one), set up next or
// (`reserves`) in Strategic Reserves.
struct UnitAddedToArmy {
    std::string rule;
    UnitId unit;
    Side side = Side::A;
    bool reserves = false;
    friend bool operator==(const UnitAddedToArmy&, const UnitAddedToArmy&) = default;
};
// A rule set `unit` up on the battlefield (from Reserves, again, or a unit it added).
struct UnitSetUpByRule {
    std::string rule;
    UnitId unit;
    Side side = Side::A;
    friend bool operator==(const UnitSetUpByRule&, const UnitSetUpByRule&) = default;
};
// M181b (D-199, F1): a rule embarked one of `unit`'s charge targets, so `unit` selects new charge targets for its charge
// move (11.04; Combat Embarkation).
struct ChargeTargetsCleared {
    std::string rule;
    UnitId unit;
    Side side = Side::A;  // the rule's side
    friend bool operator==(const ChargeTargetsCleared&, const ChargeTargetsCleared&) = default;
};
// A rule placed (`removed` false) or removed one of `side`'s markers named `name` at `position`; removed by `by`'s move.
struct MarkerChanged {
    std::string rule;
    Side side = Side::A;
    std::string name;
    Position position;
    bool removed = false;
    std::optional<UnitId> by{};
    friend bool operator==(const MarkerChanged&, const MarkerChanged&) = default;
};
// A rule (Split) added `model` of `type` to `unit`, set up at `position`.
struct ModelAdded {
    std::string rule;
    UnitId unit;
    ModelId model;
    std::string type;
    Position position;
    friend bool operator==(const ModelAdded&, const ModelAdded&) = default;
};
// A set_back_up rule's D6 for `model` of `unit` (`roll`, on `on`+): set back up at `position` (`set_up`), or not.
struct ModelSetBackUp {
    std::string rule;
    UnitId unit;
    ModelId model;
    int roll = 0;
    int on = 2;
    bool set_up = false;
    Position position;
    friend bool operator==(const ModelSetBackUp&, const ModelSetBackUp&) = default;
};
// `unit` now uses the `to` datasheet (Horrors are Pink).
struct DatasheetChanged {
    std::string rule;
    UnitId unit;
    std::string from;
    std::string to;
    friend bool operator==(const DatasheetChanged&, const DatasheetChanged&) = default;
};
// A rule sent `unit`, just set up from Strategic Reserves, back into them: it cannot arrive this turn.
struct ArrivalDenied {
    std::string rule;
    UnitId unit;
    Side side = Side::A;
    friend bool operator==(const ArrivalDenied&, const ArrivalDenied&) = default;
};
// A rule stopped `attacker`'s attacks at `target` (they are not made; it cannot target it this phase).
struct AttacksDropped {
    std::string rule;
    UnitId attacker;
    UnitId target;
    friend bool operator==(const AttacksDropped&, const AttacksDropped&) = default;
};
// `model` of `unit` has `from`'s datasheet abilities instead of its own (`restored`: its own again).
struct AbilitiesCopied {
    std::string rule;
    UnitId unit;
    ModelId model;
    std::optional<ModelId> from{};
    bool restored = false;
    friend bool operator==(const AbilitiesCopied&, const AbilitiesCopied&) = default;
};
// `leader` (a unit set up by a rule) attached to `bodyguard` as its Leader (19.01: Falsehood).
struct LeaderAttached {
    std::string rule;
    UnitId leader;
    UnitId bodyguard;
    friend bool operator==(const LeaderAttached&, const LeaderAttached&) = default;
};
// M173 (D-180): a Combat Doctrine made active for `unit` by `rule` ("the assault doctrine is active for this unit"), in
// addition to any other or not.
struct DoctrineActive {
    std::string rule;
    Side side = Side::A;
    UnitId unit;
    std::string doctrine;
    bool in_addition = false;
    friend bool operator==(const DoctrineActive&, const DoctrineActive&) = default;
};
// M202 (D-232, OR2): `rule`'s officer model (`model` of `unit`; none: the unit selected it for itself) issued Order
// `order` to `units` (the first, then the others it was also issued to), in addition to their other Orders or not.
struct OrderIssued {
    std::string rule;
    Side side = Side::A;
    UnitId unit;
    std::optional<ModelId> model;
    std::string order;
    std::vector<UnitId> units;
    bool in_addition = false;
    friend bool operator==(const OrderIssued&, const OrderIssued&) = default;
};
// M202 (D-232, OR1): Order `order` ceases to affect `unit`: it became battle-shocked ("if a unit being affected by an
// Order becomes Battle-shocked, that Order ceases to affect that unit"), or a new Order replaced it (`replaced`).
struct OrderEnded {
    Side side = Side::A;
    UnitId unit;
    std::string order;
    bool replaced = false;
    friend bool operator==(const OrderEnded&, const OrderEnded&) = default;
};
// M174 (D-187, OB1): `rule` put objective `objective` (its name `name`) in state `state` for `side` ("that objective is
// snared"), or (`ended`) it is no longer in that state.
struct ObjectiveStateChanged {
    std::string rule;
    Side side = Side::A;
    std::size_t objective = 0;
    std::string name;
    std::string state;
    bool ended = false;
    friend bool operator==(const ObjectiveStateChanged&, const ObjectiveStateChanged&) = default;
};

// M149 (D-151): app 01.02.03: a destroyed model returned to `unit` and set up (`revived`: by a heal, app 02.02.04, with
// one wound remaining).
struct ModelReturned {
    std::string rule;
    UnitId unit;
    ModelId model;
    Position position;
    float facing_deg = 0.0f;
    int wounds_remaining = 0;
    bool revived = false;
    friend bool operator==(const ModelReturned&, const ModelReturned&) = default;
};
// M148 (D-150): a Leadership test (app 01.06.01) or Battle-shock test (app 01.07.02) a triggered rule makes a unit take;
// `roll.modifier` is the net modifier (a record's -1), `becomes_battle_shocked` a failed battle-shock test's.
struct RuleTestTaken {
    std::string rule;
    UnitId unit;
    bool battle_shock = false;
    LeadershipRoll roll;
    bool becomes_battle_shocked = false;
    friend bool operator==(const RuleTestTaken&, const RuleTestTaken&) = default;
};
// M148 (D-150): a triggered rule's dice: its mortal wounds' (06.02, `mortal_wounds` the result, for `unit`) or a D6 that
// succeeds on `on`+ (Eye of Abaddon's).
struct RuleDiceRolled {
    std::string rule;
    Side side = Side::A;
    std::optional<UnitId> unit;
    std::vector<int> dice;
    int mortal_wounds = 0;
    int on = 0;
    bool success = false;
    // M149 (D-151): a table's D6 (its row, 0-based: Fleshy Curse), or a heal step's roll (`heal`: the wounds to heal, or
    // with `return_models` the models that can return, app 02.02.04 / 01.02.03); each omitted from JSON when unset.
    std::optional<std::uint32_t> row{};
    int heal = 0;
    bool return_models = false;
    // M150 (D-152): a move step's D6, its "up to" distance in inches; omitted from JSON when 0.
    int move_in = 0;
    // M158 (D-164): a CP roll's net modifier (the roll step's "modifiers"); omitted from JSON when 0.
    int modifier = 0;
    friend bool operator==(const RuleDiceRolled&, const RuleDiceRolled&) = default;
};
}  // namespace event

// New alternatives are appended at the end, so every existing index stays the same.
using GameEventVariant =
    std::variant<event::BattleRoundStarted, event::BattleRoundEnded, event::TurnStarted, event::TurnEnded,
                 event::PhaseStarted, event::PhaseEnded, event::UnitRemainedStationary, event::MoveStarted,
                 event::AdvanceRolled, event::HazardRollsMade, event::MortalWoundsInflicted,
                 event::ModelMoveProposed, event::UnitMoveCommitted, event::UnitMoveReverted,
                 event::BattleShockRolled, event::ShootingStarted, event::ChargeDeclared, event::ChargeRolled,
                 event::ChargeTargetsSelected, event::ChargeResolved, event::PileInStarted,
                 event::UnitSelectedToFight, event::FightPassed, event::MeleeAttacksDeclared, event::FightStepEnded,
                 event::ConsolidationStarted, event::UnitsForcedToFight, event::CommandPointGained,
                 event::BattleShockEnded, event::ModelRemovedForCoherency, event::AttackBatchesGathered, event::AttackBatchSelected, event::HitRollsMade,
                 event::WoundRollsMade, event::AllocationOrderDeclared, event::SaveRollsMade,
                 event::SavesResolved, event::ModelDestroyed, event::UnitDestroyed, event::AttacksLost,
                 event::GameOver, event::WoundRollsRerolled, event::AttackDiceRolled, event::DeploymentStarted,
                 event::UnitSetUp, event::UnitNotSetUp, event::ObjectiveControlChanged,
                 event::VictoryPointsScored, event::AttacksRetargeted, event::DamageRolled,
                 event::StratagemUsed, event::DiceRerolled, event::BattleShockPassedAutomatically,
                 event::ModelAndEnemySelected, event::StratagemDiceRolled, event::DevastatingWoundsInflicted,
                 event::PrecisionGroupSelected, event::SustainedHitsRolled, event::AutomaticWoundsChosen,
                 event::MeleeAttacksRolled, event::FeelNoPainRolled, event::DeadlyDemiseRolled,
                 event::DeadlyDemiseSelected, event::DeadlyDemiseWoundsRolled, event::DeadlyDemiseNotResolved,
                 event::UnreadableAbility, event::PreBattleStarted, event::ScoutMoveSkipped,
                 event::AttachedPartDestroyed, event::ActionStarted, event::ActionCompleted,
                 event::ActionNotCompleted, event::ObjectiveSecured, event::SecuredObjectiveLost,
                 event::UnitArrived, event::ScoutsSetUp, event::ReservesDestroyed, event::UnitEmbarked,
                 event::DisembarkStarted, event::UnitDisembarked, event::DisembarkCancelled,
                 event::FiringDeckWeapons, event::EpicChallengeAccepted, event::SmokescreenDeployed,
                 event::TakeToTheSkiesDeclared, event::SurgeMoveTriggered, event::SurgeMoveNotAllowed,
                 event::SurgeMoveDeclined, event::SurgeMoveStarted, event::SurgeRolled,
                 event::AircraftPlacedInReserves, event::MobileDeclared, event::MobileRolled, event::TagAdded,
                 event::TagRemoved, event::OperationMarkerPlaced, event::OperationMarkerRemoved,
                 event::MissionVpScored, event::CardItemsSelected, event::RollOffRolled,
                 event::RollOffResolved, event::AttackerChosen, event::SecondaryMissionsChosen,
                 event::SecondaryMissionsRevealed, event::SecondaryMissionDrawn, event::SecondaryMissionDiscarded,
                 event::SecondaryMissionAchieved, event::RollChangedByRule, event::RuleUsed,
                 event::RuleOptionChosen, event::RuleUnitsSelected, event::RuleTestTaken, event::RuleDiceRolled,
                 event::ModelHealed, event::ModelReturned, event::UnitRedeployed, event::FightOnDeathRolled,
                 event::FightingDeadRemoved, event::UnitPlacedInReserves, event::UnitAddedToArmy,
                 event::UnitSetUpByRule, event::MarkerChanged, event::ModelAdded, event::ModelSetBackUp,
                 event::DatasheetChanged, event::ArrivalDenied, event::AttacksDropped, event::AbilitiesCopied,
                 event::LeaderAttached, event::DoctrineActive, event::ObjectiveStateChanged,
                 event::ChargeTargetsCleared, event::OrderIssued, event::OrderEnded>;

WH40K_VARIANT_COMPILED_ONCE(GameEvent, GameEventVariant);

[[nodiscard]] std::string_view event_name(const GameEvent& e);  // also the JSON "kind"
[[nodiscard]] std::string_view event_rule(const GameEvent& e);  // e.g. "05.01"

}  // namespace wh40k::core
