#pragma once

// JSON round-trip for every GameState type (nlohmann ADL hooks).
// Enums serialise as strings, optionals as null, DiceExpr as an int (fixed) or a dice string.
// Mandatory: every new state field gets to_json/from_json here and a round-trip test.

#include <nlohmann/json.hpp>

#include "core/geometry/primitives.hpp"
#include "core/model/characteristics.hpp"
#include "core/model/dice_expr.hpp"
#include "core/model/unit.hpp"
#include "core/model/weapon.hpp"
#include "core/rules/attack_types.hpp"
#include "core/rules/fight_types.hpp"
#include "core/rules/shooting_types.hpp"
#include "core/state/decision.hpp"
#include "core/state/flow.hpp"
#include "core/state/game_state.hpp"
#include "core/types/ids.hpp"

namespace wh40k::core {

using Json = nlohmann::json;

void to_json(Json& j, Side v);
void from_json(const Json& j, Side& v);
void to_json(Json& j, const UnitId& v);
void from_json(const Json& j, UnitId& v);
void to_json(Json& j, const ModelId& v);
void from_json(const Json& j, ModelId& v);

void to_json(Json& j, const Position& v);
void from_json(const Json& j, Position& v);
void to_json(Json& j, BaseShape v);
void from_json(const Json& j, BaseShape& v);
void to_json(Json& j, const Base& v);
void from_json(const Json& j, Base& v);
void to_json(Json& j, const Rect& v);
void from_json(const Json& j, Rect& v);

void to_json(Json& j, const DiceExpr& v);
void from_json(const Json& j, DiceExpr& v);
void to_json(Json& j, const Characteristics& v);
void from_json(const Json& j, Characteristics& v);
void to_json(Json& j, WeaponKind v);
void from_json(const Json& j, WeaponKind& v);
void to_json(Json& j, const WeaponProfile& v);
void from_json(const Json& j, WeaponProfile& v);
void to_json(Json& j, const Weapon& v);
void from_json(const Json& j, Weapon& v);

void to_json(Json& j, const Model& v);
void from_json(const Json& j, Model& v);
void to_json(Json& j, const AbilityText& v);
void from_json(const Json& j, AbilityText& v);
void to_json(Json& j, const UnitTurnFlags& v);
void from_json(const Json& j, UnitTurnFlags& v);
void to_json(Json& j, const UnitPhaseFlags& v);
void from_json(const Json& j, UnitPhaseFlags& v);
void to_json(Json& j, const AttachedUnit& v);
void from_json(const Json& j, AttachedUnit& v);
void to_json(Json& j, const Unit& v);
void from_json(const Json& j, Unit& v);
void to_json(Json& j, const TransportCost& v);  // M111 (D-113)
void from_json(const Json& j, TransportCost& v);
void to_json(Json& j, const TransportCapacity& v);
void from_json(const Json& j, TransportCapacity& v);
void to_json(Json& j, const EmbarkedUnit& v);
void from_json(const Json& j, EmbarkedUnit& v);

// ---- attack data (rules/attack_types.hpp), stored while an attack is in progress ----
void to_json(Json& j, AttackType v);
void from_json(const Json& j, AttackType& v);
void to_json(Json& j, HitModifierRule v);
void from_json(const Json& j, HitModifierRule& v);
void to_json(Json& j, const AttackContext& v);
void from_json(const Json& j, AttackContext& v);
void to_json(Json& j, const WeaponSelection& v);
void from_json(const Json& j, WeaponSelection& v);
void to_json(Json& j, const AttackProfile& v);
void from_json(const Json& j, AttackProfile& v);
void to_json(Json& j, const CharacteristicRoll& v);  // D-069
void from_json(const Json& j, CharacteristicRoll& v);
void to_json(Json& j, const RandomAttackDice& v);
void from_json(const Json& j, RandomAttackDice& v);
void to_json(Json& j, const AttackDiceRoll& v);
void from_json(const Json& j, AttackDiceRoll& v);
void to_json(Json& j, const AttackRetarget& v);
void from_json(const Json& j, AttackRetarget& v);
void to_json(Json& j, const AttackBatch& v);
void from_json(const Json& j, AttackBatch& v);
void to_json(Json& j, const AllocationGroup& v);
void from_json(const Json& j, AllocationGroup& v);

// ---- flow (state/flow.hpp) and decisions (state/decision.hpp) ----
void to_json(Json& j, Stage v);
void from_json(const Json& j, Stage& v);
void to_json(Json& j, Phase v);
void from_json(const Json& j, Phase& v);
void to_json(Json& j, ActivationKind v);
void from_json(const Json& j, ActivationKind& v);
void to_json(Json& j, const Activation& v);
void from_json(const Json& j, Activation& v);
void to_json(Json& j, MoveType v);
void from_json(const Json& j, MoveType& v);
void to_json(Json& j, FallBackMode v);
void from_json(const Json& j, FallBackMode& v);
void to_json(Json& j, const ModelStart& v);
void from_json(const Json& j, ModelStart& v);
void to_json(Json& j, const ModelPath& v);
void from_json(const Json& j, ModelPath& v);
void to_json(Json& j, const MoveInProgress& v);
void from_json(const Json& j, MoveInProgress& v);
void to_json(Json& j, ConsolidationMode v);
void from_json(const Json& j, ConsolidationMode& v);
void to_json(Json& j, FightType v);
void from_json(const Json& j, FightType& v);
void to_json(Json& j, const MeleeTarget& v);
void from_json(const Json& j, MeleeTarget& v);
void to_json(Json& j, const MeleeDeclaration& v);
void from_json(const Json& j, MeleeDeclaration& v);
void to_json(Json& j, const MeleeWeaponChoice& v);  // D-104
void from_json(const Json& j, MeleeWeaponChoice& v);
void to_json(Json& j, const MeleeRandomAttacks& v);  // D-104
void from_json(const Json& j, MeleeRandomAttacks& v);
void to_json(Json& j, FightSubStep v);
void from_json(const Json& j, FightSubStep& v);
void to_json(Json& j, const FightSequence& v);
void from_json(const Json& j, FightSequence& v);
void to_json(Json& j, const FightInProgress& v);
void from_json(const Json& j, FightInProgress& v);
void to_json(Json& j, const ChargeInProgress& v);
void from_json(const Json& j, ChargeInProgress& v);
void to_json(Json& j, ShootingType v);
void from_json(const Json& j, ShootingType& v);
void to_json(Json& j, const ShotDeclaration& v);
void from_json(const Json& j, ShotDeclaration& v);
void to_json(Json& j, const BatchInProgress& v);
void from_json(const Json& j, BatchInProgress& v);
void to_json(Json& j, const PendingWoundRerolls& v);
void from_json(const Json& j, PendingWoundRerolls& v);
void to_json(Json& j, const AttackPool& v);  // D-153
void from_json(const Json& j, FightOnDeathEntry& v);
void to_json(Json& j, const FightOnDeathEntry& v);
void from_json(const Json& j, SetBackUpEntry& v);  // M168b (D-175)
void to_json(Json& j, const SetBackUpEntry& v);
void from_json(const Json& j, RuleShooting& v);
void to_json(Json& j, const RuleShooting& v);
void from_json(const Json& j, RuleMarker& v);
void to_json(Json& j, const RuleMarker& v);
void from_json(const Json& j, AttackPool& v);
void to_json(Json& j, const AttackVictim& v);  // D-165
void from_json(const Json& j, AttackVictim& v);
void to_json(Json& j, const BatchRolls& v);  // D-095
void from_json(const Json& j, BatchRolls& v);
void to_json(Json& j, const AttackFlow& v);
void from_json(const Json& j, AttackFlow& v);
void to_json(Json& j, const StratagemWindow& v);  // D-096
void from_json(const Json& j, StratagemWindow& v);
void to_json(Json& j, DisembarkMode v);  // D-113
void from_json(const Json& j, DisembarkMode& v);
void to_json(Json& j, const DisembarkInProgress& v);  // D-113
void from_json(const Json& j, DisembarkInProgress& v);
void to_json(Json& j, const FiringDeckInProgress& v);  // D-113
void from_json(const Json& j, FiringDeckInProgress& v);
void to_json(Json& j, const SurgeWatch& v);  // D-115 (M113)
void from_json(const Json& j, SurgeWatch& v);
void to_json(Json& j, const SurgeOffer& v);  // D-115 (M113)
void from_json(const Json& j, SurgeOffer& v);
void to_json(Json& j, const PreBattleStep& v);  // D-108
void from_json(const Json& j, PreBattleStep& v);
void to_json(Json& j, const FlowState& v);
void from_json(const Json& j, FlowState& v);
void to_json(Json& j, const StratagemRecord& v);  // D-096
void from_json(const Json& j, StratagemRecord& v);
void to_json(Json& j, const StratagemEffect& v);  // D-099
void from_json(const Json& j, StratagemEffect& v);
void to_json(Json& j, const PointsTally& v);
void from_json(const Json& j, PointsTally& v);
void to_json(Json& j, const ObjectiveArea& v);
void from_json(const Json& j, ObjectiveArea& v);
void to_json(Json& j, const ScoringCard& v);  // M121 (D-123), scoring_json.cpp
void from_json(const Json& j, ScoringCard& v);
void to_json(Json& j, const VpCaps& v);
void from_json(const Json& j, VpCaps& v);
void to_json(Json& j, const SecondaryCard& v);  // M127 (D-129), scoring_json.cpp
void from_json(const Json& j, SecondaryCard& v);
void to_json(Json& j, const Secondaries& v);
void from_json(const Json& j, Secondaries& v);
void to_json(Json& j, const Mission& v);
void from_json(const Json& j, Mission& v);
void to_json(Json& j, const MissionSubject& v);  // M119 (D-121)
void from_json(const Json& j, MissionSubject& v);
void to_json(Json& j, const MissionTag& v);
void from_json(const Json& j, MissionTag& v);
void to_json(Json& j, const OperationMarker& v);
void from_json(const Json& j, OperationMarker& v);
void to_json(Json& j, const UnitTurnStart& v);
void from_json(const Json& j, UnitTurnStart& v);
void to_json(Json& j, const TurnStart& v);
void from_json(const Json& j, TurnStart& v);
void to_json(Json& j, const DestroyedUnit& v);
void from_json(const Json& j, DestroyedUnit& v);
void to_json(Json& j, const DestroyedModel& v);
void from_json(const Json& j, DestroyedModel& v);
void to_json(Json& j, const LeftBattlefield& v);
void from_json(const Json& j, LeftBattlefield& v);
void to_json(Json& j, const CompletedAction& v);
void from_json(const Json& j, CompletedAction& v);
void to_json(Json& j, const TurnHistory& v);
void from_json(const Json& j, TurnHistory& v);
void to_json(Json& j, const MissionState& v);
void from_json(const Json& j, MissionState& v);
void to_json(Json& j, const TerrainShape& v);  // D-087 (M88)
void from_json(const Json& j, TerrainShape& v);
void to_json(Json& j, TerrainCategory v);
void from_json(const Json& j, TerrainCategory& v);
void to_json(Json& j, const TerrainFeature& v);
void from_json(const Json& j, TerrainFeature& v);
void to_json(Json& j, const TerrainArea& v);
void from_json(const Json& j, TerrainArea& v);
void to_json(Json& j, const ActionDefinition& v);  // D-110 (M108)
void from_json(const Json& j, ActionDefinition& v);
void to_json(Json& j, const SecureRule& v);  // D-111 (M109)
void from_json(const Json& j, SecureRule& v);
void to_json(Json& j, const SurgeRule& v);  // D-115 (M113)
void from_json(const Json& j, SurgeRule& v);
void to_json(Json& j, const PerformingAction& v);
void from_json(const Json& j, PerformingAction& v);
void to_json(Json& j, const ActionStartRecord& v);  // M120 (D-122)
void from_json(const Json& j, ActionStartRecord& v);
void to_json(Json& j, const ActionRecord& v);
void from_json(const Json& j, ActionRecord& v);
void to_json(Json& j, const RangedAttackRecord& v);  // D-088 (M88)
void from_json(const Json& j, RangedAttackRecord& v);
void to_json(Json& j, const VpTally& v);
void from_json(const Json& j, VpTally& v);
void to_json(Json& j, const GameResult& v);
void from_json(const Json& j, GameResult& v);
void to_json(Json& j, const PendingDecision& v);
void from_json(const Json& j, PendingDecision& v);

void to_json(Json& j, const DiceState& v);
void from_json(const Json& j, DiceState& v);

void to_json(Json& j, BattlefieldEdge v);
void from_json(const Json& j, BattlefieldEdge& v);
void to_json(Json& j, const Battlefield& v);
void from_json(const Json& j, Battlefield& v);
void to_json(Json& j, const DeploymentZone& v);
void from_json(const Json& j, DeploymentZone& v);
void to_json(Json& j, const SideInfo& v);
void from_json(const Json& j, SideInfo& v);
void to_json(Json& j, const GameState& v);
void from_json(const Json& j, GameState& v);

namespace ability {
// WeaponAbility is a std::variant of ability:: types, so ADL finds these here.
// Encoded as {"kind": "RapidFire", "x": 1} / {"kind": "Unknown", "text": "..."}.
void to_json(Json& j, const WeaponAbility& v);
void from_json(const Json& j, WeaponAbility& v);
}  // namespace ability

// WeaponAbility is a class of this namespace (core/types/compiled_once.hpp, D-290), so ADL (nlohmann's serializer)
// looks for its JSON functions here.
inline void to_json(Json& j, const WeaponAbility& v) { ability::to_json(j, v); }
inline void from_json(const Json& j, WeaponAbility& v) { ability::from_json(j, v); }

}  // namespace wh40k::core
