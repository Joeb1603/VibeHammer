#pragma once

// Where the game is in the battle round -> turn -> phase -> step sequence (07-12), and the
// sub-sequences in progress (a unit selected to move/shoot/fight, an attack being resolved).

#include <algorithm>
#include <cstddef>
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/geometry/primitives.hpp"
#include "core/model/dice_expr.hpp"
#include "core/model/unit.hpp"
#include "core/rules/attack_types.hpp"
#include "core/rules/fight_types.hpp"
#include "core/rules/move_types.hpp"
#include "core/rules/shooting_types.hpp"
#include "core/state/mission_pack.hpp"
#include "core/state/stratagems.hpp"
#include "core/state/surging.hpp"
#include "core/state/triggered_rules.hpp"
#include "core/types/ids.hpp"

namespace wh40k::core {

enum class Phase : std::uint8_t { None, Command, Movement, Shooting, Charge, Fight };

// One value per position in the sequence, in order of play.
enum class Stage : std::uint8_t {
    NotStarted,
    StartOfBattleRound,    // 07.01
    StartOfTurn,           // 07.02 Start of Turn step
    StartOfCommandPhase,   // 08.01
    GainCoreCP,            // 08.02
    BattleShock,           // 08.03
    CommandAbilities,      // 08.04
    EndOfCommandPhase,     // 08.05
    StartOfMovementPhase,  // 09.01
    MoveUnits,             // 09.02
    EndOfMovementPhase,    // 09.03
    StartOfShootingPhase,  // 10.01
    Shoot,                 // 10.02
    EndOfShootingPhase,    // 10.03
    StartOfChargePhase,    // 11.01
    Charge,                // 11.02
    EndOfChargePhase,      // 11.03
    StartOfFightPhase,     // 12.01
    PileIn,                // 12.02
    Fight,                 // 12.04
    Consolidate,           // 12.07
    EndOfFightPhase,       // 12.09
    EndOfTurn,             // 07.02 End of Turn step
    EndOfBattleRound,      // 07.03
    GameOver,              // D-007
    // 03.02 / D-081 (M74): the armies are set up by hand, before battle round 1. Appended after GameOver (the bots'
    // state_hash hashes the integer), so it is not "the next stage" of anything: start_game enters it and next_stage
    // leaves it for battle round 1.
    Deploy,
    // M106 (D-108): the Resolve Pre-battle Abilities step (24.31 Scouts' scout moves, 24.32), after deployment and before
    // battle round 1. Appended after Deploy (state_hash hashes the integer): entered after the last set-up, or by
    // start_game, when a unit can make a scout move; next_stage leaves it for battle round 1.
    PreBattle,
    // M126 (D-128): a mission-pack game's steps before the battle (the Tournament Companion's mission sequence, step 5
    // Determine Attacker and Defender and step 10 Determine First Turn), each a roll-off (FlowState::roll_off). Appended
    // after PreBattle (state_hash hashes the integer): start_game enters DetermineRoles; next_stage leaves it for
    // Deploy, then DetermineFirstTurn, then PreBattle or battle round 1.
    DetermineRoles,
    DetermineFirstTurn,
    // M127 (D-129): step 6 Select Secondary Missions (each player's ChooseSecondaryMissions), between DetermineRoles and
    // Deploy in a mission-pack game whose mission has a secondary deck. Appended (state_hash hashes the integer).
    SelectSecondaries,
    // M150 (D-152): the Tournament Companion's step 9 Redeploy Units ("after both players have deployed their armies",
    // app 03.02.03), entered after Deploy only while a side has a rule that triggers then; its rules run through the
    // rule queue (D-150). Appended (state_hash hashes the integer).
    Redeploy,
};

inline constexpr std::size_t kStageCount = static_cast<std::size_t>(Stage::Redeploy) + 1;

// D-081, D-108: before the battle: not started, the armies being set up (Deploy, Redeploy) or the Resolve Pre-battle Abilities
// step (PreBattle). No battle round has started.
[[nodiscard]] constexpr bool is_before_battle(Stage stage) noexcept {
    return stage == Stage::NotStarted || stage == Stage::Deploy || stage == Stage::PreBattle ||
           stage == Stage::DetermineRoles || stage == Stage::DetermineFirstTurn ||  // M126 (D-128)
           stage == Stage::SelectSecondaries ||                                      // M127 (D-129)
           stage == Stage::Redeploy;                                                 // M150 (D-152), D-183
}

[[nodiscard]] Phase phase_of(Stage stage);
[[nodiscard]] std::string_view stage_name(Stage stage);  // "MoveUnits"; also the JSON name
[[nodiscard]] std::string_view stage_rule(Stage stage);  // "09.02"
[[nodiscard]] std::optional<Stage> stage_from_name(std::string_view name);
[[nodiscard]] std::string_view phase_name(Phase phase);  // "Movement"; also the JSON name
[[nodiscard]] std::string_view phase_rule(Phase phase);  // "09"
[[nodiscard]] std::optional<Phase> phase_from_name(std::string_view name);

// 01.03: a unit selected to move, shoot or fight; its controlling player is the active player until
// that move ends or those attacks are resolved.
enum class ActivationKind : std::uint8_t { Move, Shoot, Fight };

struct Activation {
    UnitId unit;
    ActivationKind kind = ActivationKind::Move;
    friend bool operator==(const Activation&, const Activation&) = default;
};

// M168 (D-174, Codex on PR 125): an allocation-time grant made during a batch (Null Nodules' Feel No Pain): the record
// whose grant it is, and the save step (05.04's order, AllocationGate's index) it was made at.
struct AllocatedGrant {
    std::uint32_t record = 0;
    std::size_t step = 0;
    friend bool operator==(const AllocatedGrant&, const AllocatedGrant&) = default;
};

// The attack batch currently being resolved (05.01-05.04), after its hit and wound rolls.
struct BatchInProgress {
    std::size_t batch = 0;                // index into AttackFlow::batches
    int wounds = 0;                       // 05.02: the attacks that make a save roll (0 with only 24.10's critical wounds)
    std::vector<AllocationGroup> groups;  // 05.03 Create Groups, in unit order
    std::optional<std::vector<std::size_t>> order;  // 05.03 Allocation Order (indices into groups), once declared
    std::optional<std::vector<int>> save_rolls;     // 05.03 Make Save Rolls (unmodified), once made
    // D-095 (M94): the defender's casualty order (D-013), given while the batch's random D waits for the attacker's
    // Damage roll (05.04, D-069); a fixed D is resolved with the order at once. Omitted from JSON when absent.
    std::optional<std::vector<ModelId>> priority{};
    // D-096 (M95): a random D is rolled per attack that inflicts damage (D-069), each its own Damage roll: the rolls made
    // so far, in 05.04's order, while the batch's damage is resolved. Omitted from JSON when empty.
    std::vector<CharacteristicRoll> damage_rolls{};
    // M99 (D-101): 24.10 [DEVASTATING WOUNDS]: the batch's critical wounds, which made no save roll: each inflicts the
    // weapon's D in mortal wounds on one model, after the batch's normal damage (06.02). Omitted from JSON when 0.
    int devastating = 0;
    // M99 (D-101): the normal damage is resolved (or there was none: `wounds` is then 0 and `groups` unused) and the
    // mortal wounds are being inflicted; `priority` and `damage_rolls` are theirs from here. Omitted from JSON when
    // false.
    bool mortal = false;
    // M101 (D-103): 24.28 [PRECISION]: the attacking unit's player has answered (or had nothing to select), and the
    // CHARACTER model whose allocation group they selected as the current one. Both omitted from JSON when unset.
    bool precision_decided = false;
    std::optional<ModelId> precision{};
    // M104 (D-106): 24.12 Feel No Pain: the target's D6s made so far, one per wound of each attack (or critical wound)
    // that reached a model with the ability, in 05.04's order, while the batch's damage is resolved. Omitted from JSON
    // when empty.
    std::vector<int> feel_no_pain{};
    // M148 (D-150): a record's "attack allocated" rule (Resilient Organism): the attacks that inflict damage (in 05.04's
    // order) whose allocation the target's player has answered, and the one whose D they set to 0 (app 02.02.01: a set
    // to 0 is final). Kept only while such a rule can be used; omitted from JSON when 0 / absent.
    std::size_t allocations_answered = 0;
    std::optional<std::size_t> zero_damage{};
    // M168 (D-174, Codex on PR 125): the allocation-time grants made during this batch: each holds from its save step
    // on, never for the attacks allocated before it (the batch's damage is replayed from its start). Omitted from JSON
    // when empty.
    std::vector<AllocatedGrant> allocated_grants{};
    friend bool operator==(const BatchInProgress&, const BatchInProgress&) = default;
};

// D-095 (M94): a batch selected to be resolved (04.03 Select Enemy Unit), from then until its wound rolls (05.02) are
// made: its random A (D-069), its hit rolls (05.01) and its wound rolls each wait for a RollDice answer.
struct BatchRolls {
    std::size_t batch = 0;         // index into AttackFlow::batches
    std::optional<HitRolls> hits;  // 05.01, once made
    // M102 (D-104): 24.23 with [DEVASTATING WOUNDS]: the attacker has chosen how many critical hits wound automatically
    // (AttackFlow::automatic_wounds). Omitted from JSON when false.
    bool lethal_chosen = false;
    friend bool operator==(const BatchRolls&, const BatchRolls&) = default;
};

// 24.38 [TWIN-LINKED]: a batch's wound rolls, made, while the attacking unit's player chooses which to re-roll
// (D-072). Only set when at least one of them failed; the batch goes on (05.03) once the re-rolls are made.
struct PendingWoundRerolls {
    std::size_t batch = 0;  // index into AttackFlow::batches
    WoundRolls rolls;       // 05.02, as rolled
    // M147 (D-149): the wound rolls a record's mandatory re-roll has already re-rolled (01.05.02: never again), ascending.
    // Omitted from JSON when empty.
    std::vector<std::size_t> rerolled{};
    friend bool operator==(const PendingWoundRerolls&, const PendingWoundRerolls&) = default;
};

// M151 (D-153): app 05.03.02: an attack pool of a batch split by its hit and wound rolls (Hive Predators' [PRECISION]
// on the attacks that scored a critical hit), waiting for 05.03 and 05.04 once the pool before it is resolved: its
// batch, its attacks that make a save roll and its critical wounds' mortal wounds (24.10).
struct AttackPool {
    std::size_t batch = 0;
    int saves = 0;
    int devastating = 0;
    friend bool operator==(const AttackPool&, const AttackPool&) = default;
};

// 04.03 Resolve Attacks in progress for one attacking unit.
// M159 (D-165): an enemy model the attacks destroyed (a has_shot or has_fought trigger's "destroyed"), with its unit.
struct AttackVictim {
    UnitId unit;
    Model model;
    friend bool operator==(const AttackVictim&, const AttackVictim&) = default;
};

struct AttackFlow {
    UnitId attacker;
    AttackContext context;
    std::vector<WeaponSelection> selections;
    std::vector<AttackBatch> batches;
    std::vector<bool> batch_done;          // resolved, lost or re-targeted (D-093)
    std::optional<UnitId> current_target;  // 04.03 Select Enemy Unit
    std::optional<BatchInProgress> current;
    // 24.15 [HAZARDOUS]: hazard rolls (06.03) to make for the attacking unit once all of its attacks are
    // resolved, one per [HAZARDOUS] weapon selected (D-071); 0 once they are made. Omitted from JSON when 0.
    int hazard_rolls = 0;
    // M174b (D-189, RR1): each of those hazard rolls' modifier (a record's "+1 to hazard rolls made for its X weapons",
    // per [HAZARDOUS] weapon selected), in the same order; empty when none is modified. Omitted from JSON when empty.
    std::vector<int> hazard_modifiers{};
    // 06.02: mortal wounds from failed hazard rolls not yet inflicted on the attacking unit; its player
    // answers OrderCasualties for it (D-013, D-051). Omitted from JSON when 0.
    int pending_mortal_wounds = 0;
    // 24.38 (D-072): the wound rolls waiting for the attacker's RerollWoundRolls answer. Omitted from JSON when absent.
    std::optional<PendingWoundRerolls> wound_rerolls;
    // D-093 (M92): the shooting type the unit was selected with (10.02), which new targets (04.03.03) must also fit.
    // Normal for a fight. Omitted from JSON when Normal.
    ShootingType shooting_type = ShootingType::Normal;
    // D-095 (M94): the batch whose dice are being rolled, until its wound rolls are made. Omitted from JSON when
    // absent; never set at a decision other than a RollDice.
    std::optional<BatchRolls> rolling{};
    // M100 (D-102): 24.23 [LETHAL HITS]: the hits of the batch being rolled that wound automatically, from when its hit
    // rolls stand until its wound rolls do. Omitted from JSON when 0.
    int automatic_wounds = 0;
    // M113 (D-115): 21.01 "as a result of those attacks": each enemy unit with a surge rule, as it was when a unit's
    // shooting in its Shooting phase started, and whether a batch at it scored a hit. Kept only in a game with surge
    // rules (GameState::surge_rules), so every other state reads and writes as before. JSON omitted when empty.
    std::vector<SurgeWatch> surge_watch{};
    // M148 (D-150): the batches that scored one or more hits (a "has_shot" trigger's units hit, Death Scream), in the
    // order their wound rolls were made. Kept only with the records in play; JSON omitted when empty.
    std::vector<std::size_t> hit_batches{};
    // M151 (D-153): Hive Predators: the hits of the batch being rolled that the attacks which scored a critical hit
    // scored (its critical hits and their [SUSTAINED HITS]), from its wound rolls until its pools are made; and the
    // pools waiting (app 05.03.02). JSON omitted when 0 / empty.
    int precision_hits = 0;
    std::vector<AttackPool> pools{};
    // M159 (D-165): the enemy models these attacks destroyed, kept only while a record reads them (a has_shot or
    // has_fought trigger's "destroyed"); JSON omitted when empty.
    std::vector<AttackVictim> destroyed{};
    // M168 (D-174): the units that lost one or more wounds to these attacks, in that order, kept only while a stratagem
    // in play reads them (a has_shot TARGET's "wounded"); JSON omitted when empty.
    std::vector<UnitId> wounded{};
    // M168b (D-175): the units these ranged attacks target, as they were when targeted, kept only while a has_shot rule
    // in play reads its attacks' targets (Guns Blazing: "targeted a friendly unit within 3\""); JSON omitted when empty.
    std::vector<Unit> targeted{};
    // M203 (D-233, AT3; Codex on PR 204): each selection's profile abilities, taken as its batch scores a hit (its model
    // can be gone by the time the unit has shot: a hazard roll), indexed by selection; kept only while a record reads
    // them (RuleRecord::reads_hit_abilities). JSON omitted when empty.
    std::vector<std::vector<WeaponAbility>> hit_abilities{};
    friend bool operator==(const AttackFlow&, const AttackFlow&) = default;
};

// A model's position at the start of the move (03.01: models return here if the move fails).
struct ModelStart {
    ModelId model;
    Position position;
    float facing_deg = 0.0f;  // D-074: its facing then (returned to with the position); omitted from JSON when 0
    friend bool operator==(const ModelStart&, const ModelStart&) = default;
};

// A model's proposed path for the move in progress: start position first, then each straight line.
struct ModelPath {
    ModelId model;
    std::vector<Position> points;
    // D-074 (M65): empty when the path turns the model nowhere (it keeps its start facing); otherwise one facing per
    // point, the start's first, each normalised modulo 180 (03.01: it turns at points[i] to facings[i + 1], then moves
    // to points[i + 1]). Omitted from JSON when empty.
    std::vector<float> facings{};
    friend bool operator==(const ModelPath&, const ModelPath&) = default;
};

// 09.02 / 03.01: a unit selected to make a move (other than Remain Stationary), moving model by model.
struct MoveInProgress {
    UnitId unit;
    MoveType type = MoveType::Normal;
    std::optional<FallBackMode> mode;  // 09.07 fall-back moves only
    std::vector<ModelStart> starts;    // every model's position when the move started
    std::vector<ModelPath> paths;      // proposed paths, one per moved model
    int pending_mortal_wounds = 0;     // 09.07 Desperate Escape hazard rolls (06.03) not yet allocated
    // 11.04 charge targets, 12.03 pile-in targets or 12.08 selected enemy units (Before Moving).
    std::vector<UnitId> targets;
    std::optional<ConsolidationMode> consolidation_mode;  // 12.08 consolidation moves only
    // M90 (D-091): Objective Consolidation's selected objective, an index into GameState::mission->objectives.
    // JSON omits it when empty, so older files load and save byte for byte.
    std::optional<std::size_t> objective{};
    // M113 (D-115): 21.03: whether the FLYING unit takes to the skies in this normal, advance, fall-back or charge move
    // (its player's TakeToTheSkies answer; a charge move's is the charge's). Absent until declared, and for every other
    // unit and move type. JSON omitted when absent.
    std::optional<bool> take_to_the_skies{};
    // M115 (D-117): 24.35: whether the Super-Heavy Walker unit's models have MOBILE until this normal, advance or
    // fall-back move ends (its player's GainMobile answer). Absent until declared, and for every other unit and move
    // type. JSON omitted when absent.
    std::optional<bool> mobile{};
    // M150 (D-152): a Normal move a rule makes outside the unit's own Movement phase (a reactive move, or Overrun's move
    // instead of a consolidation): its maximum distance in inches (app 03.01.04: "up to X\"", not M), and whether it is
    // made instead of a consolidation move (12.07: the unit has then consolidated). Out of phase (app 07.02.01): no other
    // phase-locked rule is used for it. Each omitted from JSON when absent or false.
    std::optional<int> rule_move_in{};
    bool instead_of_consolidation = false;
    // M160 (D-166, M4): a rule's Fall Back move (of up to M: "Otherwise, your unit can make a Fall Back move"), out of its
    // Movement phase as a rule's Normal move; and the unit each moved model of a rule's move ends closer to ("must end
    // that move as close as possible to that enemy unit"). Each omitted from JSON when false or absent.
    bool rule_fall_back = false;
    std::optional<UnitId> toward{};
    // M175 (D-191, F1): a rule's Normal move of up to M ("your unit can make a normal move": Wind-swift Evasion), out of
    // its Movement phase as a rule's Normal move of up to X" (09.05: M is its maximum distance). JSON "rule_normal",
    // omitted when false.
    bool rule_normal = false;
    // M176 (D-192, F6): a Fall Back move's: the enemy units its unit was engaged with as the move began (03.04, before any
    // Desperate Escape test), in unit order; recorded only with a stratagem in play whose TARGET reads them
    // ("fell_back_from"). JSON "left", omitted when empty.
    std::vector<UnitId> left{};
    // M168b (D-175): a surge move that ends as close as possible to this objective marker instead of the surge target
    // (Synaptic Goading's surge_options): each moved model ends closer to it. JSON omitted when absent.
    std::optional<std::size_t> toward_objective{};
    // M168b (D-175): a Desperate Escape whose tests the Fortification rule spares, and the models its StartMove declared
    // will move over enemy models: only they take their tests and move through enemy models. JSON "spared" and
    // "crossing", omitted when false or empty.
    bool spared = false;
    std::vector<ModelId> crossing{};
    // M174b (D-189, MV2): a rule's move that must end within range of an objective ("end": "objective_range": Purgation
    // Push); M174b (MV4): an objective consolidation selected regardless of 12.08's Before Moving restrictions, which
    // ends unengaged (Establish Supremacy). JSON "end_in_objective_range" / "objective_regardless", omitted when false.
    bool end_in_objective_range = false;
    bool objective_regardless = false;
    // M181 (D-198, F1): a pile-in or consolidation move's random distance in inches, rolled as the move starts when a
    // record sets one ("can move up to D3+3\"": RollDice{FightMove}); absent until rolled. JSON "fight_move_in", omitted
    // when absent.
    std::optional<int> fight_move_in{};
    // Whether `model` may be moved through enemy models as a Desperate Escape (09.07; D-175's Fortification).
    [[nodiscard]] bool escapes_through(ModelId model) const {
        return mode == FallBackMode::DesperateEscape &&
               (!spared || std::find(crossing.begin(), crossing.end(), model) != crossing.end());
    }
    [[nodiscard]] bool rule_move() const { return rule_move_in.has_value() || rule_fall_back || rule_normal; }
    friend bool operator==(const MoveInProgress&, const MoveInProgress&) = default;
};

// M150 (D-152): a move that ended in the Movement phase, waiting for its After Moving decisions (24.35's D6, 09.07's
// battle-shock roll, 18.02's Embark) before the rules it triggers ("ends_move") are found. `type` is absent for an
// ingress or disembark move (a set-up). Kept only while a record with an ends_move trigger is in play.
struct EndedMove {
    UnitId unit;
    std::optional<MoveType> type;
    // M168b (D-175): the enemy units the move passed over (a FLY model's path across one of their models' bases: Flying
    // Horror, Slashing Dive), in unit order; recorded only with a record that reads them. JSON omitted when empty.
    std::vector<UnitId> moved_over{};
    // M176 (D-192, F6): a Fall Back move's: its MoveInProgress::left (the enemy units its unit was engaged with as the
    // move began), copied as the move ends. JSON omitted when empty.
    std::vector<UnitId> left{};
    friend bool operator==(const EndedMove&, const EndedMove&) = default;
};

// 11.02: a unit that has declared a charge, until the charge is resolved. D-095 (M94): first its charge roll waits for
// its player (a RollDice); then, while no charge move is in progress, the player selects charge targets (or makes no
// charge move).
struct ChargeInProgress {
    UnitId unit;
    // D-097 (M96): a charge resolved by 15.11 Heroic Intervention, in this mode (its roll cap and its charge targets).
    std::optional<StratagemMode> heroic{};
    // M113 (D-115): 21.03 / FAQ Q57: a FLYING unit declares whether it takes to the skies before its charge roll; it
    // stands with the roll (D-018). Absent until declared, and for a unit that can't FLY. JSON omitted when absent.
    std::optional<bool> take_to_the_skies{};
    // M166 (D-172): the unit [HARPOONED] was used on when the charge was declared. JSON omitted when absent.
    std::optional<UnitId> harpooned{};
    // M168 (D-174): a re-roll used on the Charge roll "that targets one or more units" of its block's filter (Raider's
    // Due): every target set includes one. JSON omitted when absent.
    std::optional<RuleBlockRef> target_rule{};
    // M168b (D-175): a rule's charge step (Merciless Pursuit): its only possible charge target, and no Charge bonus.
    // JSON "only_target" / "no_bonus", omitted when absent or false.
    std::optional<UnitId> only_target{};
    bool no_bonus = false;
    friend bool operator==(const ChargeInProgress&, const ChargeInProgress&) = default;
};

// 12.04 Fight step: which sub-step the sequence is in and who selects next (D-020).
enum class FightSubStep : std::uint8_t {
    FightsFirst,  // Resolve Fights First Combats
    Remaining,    // Resolve Remaining Combats
};

struct FightSequence {
    FightSubStep sub_step = FightSubStep::FightsFirst;
    Side selecting = Side::A;      // the player who selects the next unit to fight
    std::optional<Side> last_pass;  // Appendix: the player who just passed, if the last action was a pass
    // D-097 (M96): 15.12 Counteroffensive: this unit must be the next unit its player selects to fight (lapses on a pass,
    // or when it can't be selected).
    std::optional<UnitId> next_to_fight{};
    friend bool operator==(const FightSequence&, const FightSequence&) = default;
};

// 12.04: a unit selected to fight, until its attacks are resolved.
struct FightInProgress {
    UnitId unit;
    FightType type = FightType::Normal;
    bool overrun_pile_in_pending = false;  // 12.06: the additional pile-in move not yet made or skipped
    bool attacks_started = false;          // 04.03: its attacks are being (or have been) resolved
    bool forced = false;                   // 12.08 Engaging Consolidation: selected by the opponent's move
    // M102 (D-104): the melee weapons with a random A its models selected (04.01), each with its A once rolled, before
    // the Fight declaration (04.02). Omitted from JSON when empty.
    std::vector<MeleeRandomAttacks> random_attacks{};
    friend bool operator==(const FightInProgress&, const FightInProgress&) = default;
};

// M104 (D-106): 24.12 Feel No Pain for a set of mortal wounds outside an attack batch (06.02: a hazard roll's, a
// stratagem's, a deadly demise's): the casualty order is given and the unit's player rolls one D6 per mortal wound, in
// order, before they are inflicted.
struct PendingFeelNoPain {
    UnitId unit;
    int mortal_wounds = 0;
    std::vector<ModelId> priority;  // the casualty order (D-013)
    bool psychic = false;  // M148 (D-150): a psychic ability's mortal wounds (22.03): JSON omitted when false
    std::optional<ModelId> only{};  // M168 (D-174): on that model alone (JSON omitted when absent)
    // M168b (D-175): the stratagems of a suffers_mortal_wounds moment have been offered (only with one in play), before
    // the Feel No Pain rolls (Catalytic Biofortification). JSON omitted when false.
    bool offered = false;
    friend bool operator==(const PendingFeelNoPain&, const PendingFeelNoPain&) = default;
};

// M168 (D-174): a "retaliate" block's dice counted for an attacking unit while its attacks are made (Brutal Attrition).
struct RetaliationCount {
    std::uint32_t record = 0;
    Side side = Side::A;
    UnitId unit;      // the unit the block holds for
    UnitId attacker;  // the attacking unit
    int dice = 0;
    std::string as{};  // the block's name ("as"), none for an unnamed one
    friend bool operator==(const RetaliationCount&, const RetaliationCount&) = default;
};

// M104 (D-106): 24.08 Deadly Demise X for a model just destroyed, until it is resolved: its D6, and on a 6 the mortal
// wounds on each unit within 6" of it (05.04.06: measured to where its base was).
struct DeadlyDemiseInProgress {
    UnitId unit;                     // the model's unit (its controlling player resolves the ability)
    Model model;                     // the model as it was when destroyed (its position, base and facing)
    std::optional<DiceExpr> x{};     // the instance that applies (24.02), once selected; set at once when only one
    std::optional<int> roll{};       // the D6, once rolled
    std::vector<UnitId> units{};     // on a 6: each unit within 6" of the model, in unit order
    std::vector<int> mortal_wounds{};  // each unit's mortal wounds, once X is known (rolled per unit when random)
    std::size_t next = 0;            // the next unit to suffer its mortal wounds (06.02)
    // M168 (D-174): the stratagems of a deadly_demise moment have been offered (only with one in play), and one made it
    // automatic (no D6: as on a 6). JSON "offered" / "automatic", omitted when false.
    bool offered = false;
    bool automatic = false;
    // M204 (D-234, DD1): the D6's success (24.08's 6, or a rule's "on a N+ instead"). JSON "need", omitted when 6.
    int need = 6;
    friend bool operator==(const DeadlyDemiseInProgress&, const DeadlyDemiseInProgress&) = default;
};

// M151 (D-153): app 05.04.05 Fight On Death: a model destroyed while a fight-on-death rule held for its unit (Death
// Frenzy), not removed from play: its D6 (on `on`+ it stays to fight, otherwise it is removed), and while it stays, the
// model itself (back in its unit until the unit has fought or the phase ends; then removed, and the rules its
// destruction triggers resolved: 24.08, 18.03).
// M168b (D-175): a rule's set_back_up for a model just destroyed (Chirurgeon, Delightful Agonies): at the end of the
// phase its player rolls a D6 (RollDice{SetBackUp}); on `on`+ the model is set back up, with its full wounds, as close
// as possible to where it was destroyed and not within Engagement Range of an enemy model.
struct SetBackUpEntry {
    std::uint32_t record = 0;
    UnitId unit;
    Model model;  // as it was when destroyed
    int on = 2;
    int wounds = 0;  // M176 (D-192, F4): "with N wounds remaining" (0: its full wounds); JSON omitted when 0
    // M204 (D-234): "with D3 wounds remaining": rolled once the D6 succeeds (Tough to Kill). JSON omitted when unset.
    std::optional<DiceExpr> wounds_dice{};
    friend bool operator==(const SetBackUpEntry&, const SetBackUpEntry&) = default;
};

// M168b (D-175): a rule's shoot step (Guns Blazing): its unit shoots as if it were its Shooting phase, every attack at
// `target` (decision::RuleShoot).
// M174b (D-189, ST2): `snap`: snap shooting only (15.09), with normal shooting too where `normal` ("or, if your unit is
// at half-strength or below, normal shooting"); `normal_only`: normal shooting alone. JSON omitted when false.
struct RuleShooting {
    std::uint32_t record = 0;
    UnitId unit;
    UnitId target;
    bool snap = false;
    bool normal = false;
    bool normal_only = false;
    // M203 (D-233, ST3): any target (`target` not read: Servo-sentry), and only these models, with these weapons (by name
    // or stem; empty: any). M204 (D-234, SD1): a shoot on death's `models` are the destroyed ones back in their unit
    // (without `any_target`, at the destroyer alone). JSON "any_target", "models", "weapons", omitted when false / empty.
    bool any_target = false;
    std::vector<ModelId> models{};
    std::vector<std::string> weapons{};
    // M207 (D-237): only an unmodified 6 hits (RecordShootStep::hits_on_sixes). JSON omitted when false.
    bool hits_on_sixes = false;
    friend bool operator==(const RuleShooting&, const RuleShooting&) = default;
};

struct FightOnDeathEntry {
    UnitId unit;
    Model model;               // the model as it was when destroyed
    int on = 4;                // the D6's success
    std::optional<int> roll{};  // the D6, once rolled
    // M175 (D-191, F2): the model stays with its unit, which is not made to fight next: it is removed once its unit has
    // fought or at the end of the phase (RecordFightOnDeath::with_unit).
    bool with_unit = false;
    // M204 (D-234, SD1): a shoot on death (Final Duty, Death Befitting An Officer): the model stays to shoot, once the
    // attacking unit (`destroyer`) has finished making its attacks, with `record`'s RuleShoot (only at the destroyer with
    // `at_destroyer`; normal shooting only with `normal_only`), then it is removed. JSON omitted when false.
    bool shoot = false;
    std::uint32_t record = 0;
    UnitId destroyer{};
    bool at_destroyer = false;
    bool normal_only = false;
    // Whether its unit had been selected to shoot this phase before it was kept in play (UnitPhaseFlags::selected_to_shoot,
    // put back once the model is removed: only the model shot). JSON omitted when false.
    bool had_shot = false;
    // M204 (D-234, DD1): the success of its Deadly Demise's D6 as it was destroyed (the destroying weapon's "on a N+
    // instead"), read once it is removed from play. JSON omitted when 6.
    int demise_need = 6;
    friend bool operator==(const FightOnDeathEntry&, const FightOnDeathEntry&) = default;
};

// M106 (D-108): the Resolve Pre-battle Abilities step in progress: the units still to resolve their pre-battle ability
// (24.31 Scouts' scout move, made or not), in id order, and how many each side has resolved (the players alternate from
// the first-turn player, FAQ Q54). Set only while the stage is PreBattle.
struct PreBattleStep {
    std::vector<UnitId> units;
    std::array<int, 2> resolved{};  // indexed by side_index
    friend bool operator==(const PreBattleStep&, const PreBattleStep&) = default;
};

// M111 (D-113): a disembark move (18.04) or an emergency disembark move (18.05) in progress: its unit (embarked until it
// is set up), its TRANSPORT and mode; for an emergency disembark the TRANSPORT model as it was when destroyed (18.03:
// "before removing it from the battlefield": its base blocks the set-up and the 6" is measured to it). The hazard rolls
// of Combat and Emergency (06.03) are made first, then their mortal wounds (06.02) by the unit's player.
struct DisembarkInProgress {
    UnitId unit;
    UnitId transport;
    DisembarkMode mode = DisembarkMode::Tactical;
    std::optional<Model> transport_model{};  // Emergency only. Omitted from JSON when absent.
    bool hazards_made = false;               // Omitted from JSON when false.
    int pending_mortal_wounds = 0;           // Omitted from JSON when 0.
    // M168b (D-175): a Rapid Disembark owed as its TRANSPORT arrives outside its player's Move Units step (Aerial
    // Seeding's "must immediately disembark", after a Rapid Ingress): queued with the emergency disembarks, following
    // the rules of the TRANSPORT's ingress move. Omitted from JSON when false.
    bool arrival = false;
    // M174b (D-189, TP1): a disembark move a rule's step allows out of the Move Units step (Burning Vengeance): queued with
    // the emergency disembarks, its player's to make or cancel; no normal or advance move follows it. Omitted from JSON
    // when false.
    bool by_rule = false;
    // M174b (D-189, Codex on PR 150): its selection triggered rules (Aggressive Disembarkation): they are resolved before
    // its hazard rolls and set-up, also where its hazard rolls stand from earlier in the phase (D-005); cleared once its
    // hazard rolls are made (the rules their results trigger follow its set-up, as before M174b). Omitted from JSON when
    // false.
    bool selection_rules = false;
    friend bool operator==(const DisembarkInProgress&, const DisembarkInProgress&) = default;
};

// M111 (D-113): 24.14 step 3: the TRANSPORT model has the Firing Deck weapons appended to its own `own_weapons` until it
// has resolved all of its attacks (they are removed then).
struct FiringDeckInProgress {
    UnitId transport;
    ModelId model;
    std::size_t own_weapons = 0;
    friend bool operator==(const FiringDeckInProgress&, const FiringDeckInProgress&) = default;
};

struct FlowState {
    Stage stage = Stage::NotStarted;
    int battle_round = 0;   // 1-based once started
    int turn_in_round = 0;  // 0: the first turn of the battle round, 1: the second
    std::optional<Activation> activation;
    std::optional<AttackFlow> attack;
    std::optional<MoveInProgress> move;
    std::optional<ChargeInProgress> charge;
    // 12.02 / 12.07: the player whose turn it is resolves all of their moves first, then their
    // opponent. Indexed by side_index; reset when the step starts.
    std::array<bool, 2> step_done{};
    std::optional<FightSequence> fight_sequence;  // 12.04, while the Fight step runs
    std::optional<FightInProgress> fight;
    std::vector<UnitId> forced_fights;  // 12.08: units the opponent must still select to fight
    // D-095 (M94): the battle-shock rolls owed (01.07), in order: the units to test in the Battle-shock step (08.03),
    // or the unit that has just made a Desperate Escape (09.07). Each waits for a RollDice answer. Omitted from JSON
    // when empty; never set at a decision other than a RollDice.
    std::vector<UnitId> battle_shock_tests{};
    // D-096 (M95): the open reaction window (01.03.02), with the roll it waits on. Omitted from JSON when absent; never
    // set at a decision other than its UseStratagems.
    std::optional<StratagemWindow> window{};
    // D-097 (M96): 15.08 Fire Overwatch's unit, until it shoots using snap shooting (the SnapShoot decision). Omitted
    // from JSON when absent.
    std::optional<UnitId> snap_shooter{};
    // D-099 (M97): the effect of 15.05 Explosives or 15.06 Crushing Impact in progress, from the stratagem's use until its
    // mortal wounds are inflicted. Omitted from JSON when absent.
    std::optional<StratagemEffect> effect{};
    // M104 (D-106): a set of mortal wounds waiting for its unit's Feel No Pain roll (24.12). Omitted from JSON when absent;
    // never set at a decision other than its RollDice.
    std::optional<PendingFeelNoPain> feel_no_pain{};
    // M104 (D-106): the deadly demises to resolve (24.08), in the order their models were destroyed; those of models
    // destroyed by an attack wait until the attacking unit's attacks are resolved (app 05.04.04). Omitted from JSON when
    // empty.
    std::vector<DeadlyDemiseInProgress> deadly_demises{};
    // M168 (D-174): the retaliations counted during the attacks in progress. Omitted from JSON when empty.
    std::vector<RetaliationCount> retaliations{};
    // M151 (D-153): app 05.04.05: the destroyed models waiting for their fight-on-death D6 (after the attacks, as 24.08),
    // and those that stay to fight (back in their units). Omitted from JSON when empty.
    std::vector<FightOnDeathEntry> fights_on_death{};
    std::vector<FightOnDeathEntry> fighting_dead{};
    // M106 (D-108): the Resolve Pre-battle Abilities step, while the stage is PreBattle. Omitted from JSON when absent.
    std::optional<PreBattleStep> pre_battle{};
    // M110 (D-112): 15.07 Rapid Ingress's unit (in strategic reserves), until it makes its ingress move (20.04: the
    // IngressMove decision). Omitted from JSON when absent.
    std::optional<UnitId> ingress{};
    // M174 (D-187, TK1): the cost change with a "marker" that use of Rapid Ingress took (Teleport Homer): the unit is set
    // up within its distance of its own marker and the marker is then removed. Omitted from JSON when absent.
    std::optional<RuleBlockRef> ingress_marker{};
    // M111 (D-113): 18.02: the unit that has just made a normal, advance or fall-back move and can embark (the Embark
    // decision). Omitted from JSON when absent.
    std::optional<UnitId> embark{};
    // M174b (D-189, TP1): with `embark`, a rule's embark step: the unit embarks within a TRANSPORT it is wholly within
    // this many inches of, instead of 18.02's 3", and can't decline while one can take it. Omitted from JSON when 0.
    int embark_rule_in = 0;
    // M204 (D-234, EM1): with `embark`, a rule's embark step of 18.02's form ("every model within 3\" of an ASTRA
    // MILITARUM TRANSPORT ... it can embark within it"): the step (its record, effect and step index as `block`), read for
    // its distance and its TRANSPORTs' filter; the unit can decline. With `embark_clears_charge`, the charging enemy unit
    // whose charge targets are cleared once it embarks (HASTY EXTRACTION). JSON omitted when absent.
    std::optional<RuleBlockRef> embark_rule{};
    std::optional<UnitId> embark_clears_charge{};
    // M115 (D-117): 24.35: the unit whose move with MOBILE gained has just ended, owing its D6 (RollDice{Mobile}), before
    // 18.02's Embark decision. JSON omitted when absent.
    std::optional<UnitId> mobile_roll{};
    // M160 (D-166, M2): the record whose "move_through" let that unit's move pass a terrain feature taller than its N"
    // (the same D6, RollDice{Mobile}); absent for 24.35's. JSON omitted when absent.
    std::optional<std::uint32_t> mobile_rule{};
    // M111 (D-113): the disembark move in progress (18.04), from StartDisembark until its set-up or cancel. Omitted from
    // JSON when absent.
    std::optional<DisembarkInProgress> disembark{};
    // M111 (D-113): 18.04 Tactical Disembark's "Select your unit to make a normal or advance move" (the DisembarkedMove
    // decision). Omitted from JSON when absent.
    std::optional<UnitId> disembarked_move{};
    // M111 (D-113): 18.05: the emergency disembark moves owed, in the order their TRANSPORTs were destroyed (each
    // TRANSPORT's units in id order); resolved once no attack is in progress (24.08's example), before any deadly demise.
    // Omitted from JSON when empty.
    std::vector<DisembarkInProgress> emergency_disembarks{};
    // M111 (D-113): 24.14 Firing Deck's weapons on the TRANSPORT model until its attacks are resolved. Omitted from JSON
    // when absent.
    std::optional<FiringDeckInProgress> firing_deck{};
    // M113 (D-115): 21.01 / 21.02: the surge moves offered once an enemy unit has shot, in unit order; the first is being
    // resolved (its SurgeMove decision, its roll and its move). Omitted from JSON when empty.
    std::vector<SurgeOffer> surges{};
    // M126 (D-128): the roll-off in progress in Stage::DetermineRoles or DetermineFirstTurn (app 01.05.05), until its
    // winner is known and acts. JSON "roll_off", omitted when absent (never outside those two stages).
    std::optional<RollOff> roll_off{};
    // M127 (D-129): in the End of Turn step of a game with a secondary deck, the step's rules (16.01's completions, the
    // turn's flags, 23.02, the mission scoring) have run, before the secondary missions' decisions; reset as the step
    // ends. JSON "end_of_turn_rules_done", omitted when false.
    bool end_of_turn_rules_done = false;
    // M148 (D-150): the triggered rules waiting (01.03.02's order), the one being resolved, and a unit's shooting waiting
    // for the rules its selection triggered. Each omitted from JSON when empty or absent.
    std::vector<QueuedRule> rule_queue{};
    std::optional<RuleResolution> rule_running{};
    std::optional<DeferredShooting> deferred_shooting{};
    // M150 (D-152): a move that ended, its ends_move rules not yet found. Omitted from JSON when absent.
    std::optional<EndedMove> ended_move{};
    // M168b (D-175): the models waiting for the end of the phase to be set back up, in the order destroyed; a rule's
    // shooting out of phase, until its unit shoots. Each omitted from JSON when empty or absent.
    std::vector<SetBackUpEntry> set_back_ups{};
    std::optional<RuleShooting> rule_shooter{};
    // M204 (D-234, SD1): the other units a rule lets shoot at the same moment (two units' models kept in play by a shoot on
    // death, or one beside Guns Blazing), each in turn once the one before has shot. JSON omitted when empty.
    std::vector<RuleShooting> rule_shooters_next{};
    // M168b (D-175, Codex review): the end of the phase's other rules (its records' rules and its window) wait for the
    // set back up rolls of the models destroyed before it. JSON "phase_end_rules_waiting", omitted when false.
    bool phase_end_rules_waiting = false;
    // M181b (D-199, W1): a window closed by a core stratagem whose effect follows (15.08's snap shooting, 15.11's charge,
    // 15.07's ingress move, 15.06's mortal wounds), opened again for its sides once that effect is resolved (D-192's
    // known limit: a second use at that moment). JSON "reopen_window", omitted when absent.
    std::optional<StratagemWindow> reopen_window{};
    friend bool operator==(const FlowState&, const FlowState&) = default;
};

// D-076 (M67): the points each side has destroyed, exactly: side s destroyed destroyed[side_index(s)] / denominator
// points (core/state/points_destroyed.hpp). `denominator` is the same for both sides, so the totals compare as
// integers; `display` holds their decimal forms, at a precision that never shows two unequal totals alike.
struct PointsTally {
    std::array<std::int64_t, 2> destroyed{};  // numerators, indexed by side_index of the side that destroyed them
    std::int64_t denominator = 1;             // the lcm of every unit's starting wounds (D-076)
    std::array<std::string, 2> display{};     // e.g. "412.5" and "380"
    int battle_round = 0;                     // the battle round they were counted in
    friend bool operator==(const PointsTally&, const PointsTally&) = default;
};

// D-084 (M86): both sides' victory points: objective VP scored in the Command phases, kill VP from the points
// destroyed (D-076), and their sum. Indexed by side_index.
struct VpTally {
    std::array<int, 2> objectives{};
    std::array<int, 2> kills{};
    std::array<int, 2> total{};
    std::array<int, 2> cards{};  // M121 (D-123): the mission cards' VP (JSON "cards", omitted when both are 0)
    friend bool operator==(const VpTally&, const VpTally&) = default;
};

// D-007: the end of the game.
struct GameResult {
    std::optional<Side> winner;  // nullopt: a draw
    std::string reason;          // rule-cited
    // D-076: both sides' points destroyed, when the scenario decides the game on them (JSON omitted otherwise).
    std::optional<PointsTally> points{};
    // D-084 (M86): both sides' victory points, when the scenario plays the mission (JSON omitted otherwise).
    std::optional<VpTally> vp{};
    friend bool operator==(const GameResult&, const GameResult&) = default;
};

}  // namespace wh40k::core
