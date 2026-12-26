#include "core/engine/events.hpp"

#include <type_traits>

namespace wh40k::core {

namespace {

struct NameRule {
    std::string_view name;
    std::string_view rule;
};

template <typename T>
constexpr NameRule name_rule() {
    if constexpr (std::is_same_v<T, event::BattleRoundStarted>) return {"BattleRoundStarted", "07.01"};
    else if constexpr (std::is_same_v<T, event::BattleRoundEnded>) return {"BattleRoundEnded", "07.03"};
    else if constexpr (std::is_same_v<T, event::TurnStarted>) return {"TurnStarted", "07.02"};
    else if constexpr (std::is_same_v<T, event::TurnEnded>) return {"TurnEnded", "07.02"};
    else if constexpr (std::is_same_v<T, event::PhaseStarted>) return {"PhaseStarted", "07.02"};
    else if constexpr (std::is_same_v<T, event::PhaseEnded>) return {"PhaseEnded", "07.02"};
    else if constexpr (std::is_same_v<T, event::UnitRemainedStationary>) return {"UnitRemainedStationary", "09.04"};
    else if constexpr (std::is_same_v<T, event::MoveStarted>) return {"MoveStarted", "09.02"};
    else if constexpr (std::is_same_v<T, event::AdvanceRolled>) return {"AdvanceRolled", "09.06"};
    else if constexpr (std::is_same_v<T, event::HazardRollsMade>) return {"HazardRollsMade", "06.03"};
    else if constexpr (std::is_same_v<T, event::MortalWoundsInflicted>) return {"MortalWoundsInflicted", "06.02"};
    else if constexpr (std::is_same_v<T, event::ModelMoveProposed>) return {"ModelMoveProposed", "03.01"};
    else if constexpr (std::is_same_v<T, event::UnitMoveCommitted>) return {"UnitMoveCommitted", "03.01"};
    else if constexpr (std::is_same_v<T, event::UnitMoveReverted>) return {"UnitMoveReverted", "03.01"};
    else if constexpr (std::is_same_v<T, event::BattleShockRolled>) return {"BattleShockRolled", "01.07"};
    else if constexpr (std::is_same_v<T, event::ShootingStarted>) return {"ShootingStarted", "10.02"};
    else if constexpr (std::is_same_v<T, event::ChargeDeclared>) return {"ChargeDeclared", "11.02"};
    else if constexpr (std::is_same_v<T, event::ChargeRolled>) return {"ChargeRolled", "11.02"};
    else if constexpr (std::is_same_v<T, event::ChargeTargetsSelected>) return {"ChargeTargetsSelected", "11.04"};
    else if constexpr (std::is_same_v<T, event::ChargeResolved>) return {"ChargeResolved", "11.02"};
    else if constexpr (std::is_same_v<T, event::PileInStarted>) return {"PileInStarted", "12.03"};
    else if constexpr (std::is_same_v<T, event::UnitSelectedToFight>) return {"UnitSelectedToFight", "12.04"};
    else if constexpr (std::is_same_v<T, event::FightPassed>) return {"FightPassed", "Appendix: Eligible to Fight, but Unable to Fight"};
    else if constexpr (std::is_same_v<T, event::MeleeAttacksDeclared>) return {"MeleeAttacksDeclared", "04.02"};
    else if constexpr (std::is_same_v<T, event::FightStepEnded>) return {"FightStepEnded", "12.04"};
    else if constexpr (std::is_same_v<T, event::ConsolidationStarted>) return {"ConsolidationStarted", "12.08"};
    else if constexpr (std::is_same_v<T, event::UnitsForcedToFight>) return {"UnitsForcedToFight", "12.08"};
    else if constexpr (std::is_same_v<T, event::CommandPointGained>) return {"CommandPointGained", "08.02"};
    else if constexpr (std::is_same_v<T, event::BattleShockEnded>) return {"BattleShockEnded", "08.03"};
    else if constexpr (std::is_same_v<T, event::ModelRemovedForCoherency>) return {"ModelRemovedForCoherency", "03.03"};
    else if constexpr (std::is_same_v<T, event::AttackBatchesGathered>) return {"AttackBatchesGathered", "04.03"};
    else if constexpr (std::is_same_v<T, event::AttackBatchSelected>) return {"AttackBatchSelected", "04.03"};
    else if constexpr (std::is_same_v<T, event::HitRollsMade>) return {"HitRollsMade", "05.01"};
    else if constexpr (std::is_same_v<T, event::WoundRollsMade>) return {"WoundRollsMade", "05.02"};
    else if constexpr (std::is_same_v<T, event::AllocationOrderDeclared>) return {"AllocationOrderDeclared", "05.03"};
    else if constexpr (std::is_same_v<T, event::SaveRollsMade>) return {"SaveRollsMade", "05.03"};
    else if constexpr (std::is_same_v<T, event::SavesResolved>) return {"SavesResolved", "05.04"};
    else if constexpr (std::is_same_v<T, event::ModelDestroyed>) return {"ModelDestroyed", "Appendix: Destroyed"};
    else if constexpr (std::is_same_v<T, event::UnitDestroyed>) return {"UnitDestroyed", "Appendix: Destroyed"};
    else if constexpr (std::is_same_v<T, event::AttacksLost>) return {"AttacksLost", "D-093"};
    else if constexpr (std::is_same_v<T, event::GameOver>) return {"GameOver", "D-007"};
    else if constexpr (std::is_same_v<T, event::WoundRollsRerolled>) return {"WoundRollsRerolled", "24.38"};
    else if constexpr (std::is_same_v<T, event::AttackDiceRolled>) return {"AttackDiceRolled", "04.03"};
    else if constexpr (std::is_same_v<T, event::DeploymentStarted>) return {"DeploymentStarted", "D-081"};
    else if constexpr (std::is_same_v<T, event::UnitSetUp>) return {"UnitSetUp", "03.02"};
    else if constexpr (std::is_same_v<T, event::UnitNotSetUp>) return {"UnitNotSetUp", "D-081"};
    else if constexpr (std::is_same_v<T, event::ObjectiveControlChanged>) return {"ObjectiveControlChanged", "14.02"};
    else if constexpr (std::is_same_v<T, event::VictoryPointsScored>) return {"VictoryPointsScored", "D-084"};
    else if constexpr (std::is_same_v<T, event::AttacksRetargeted>) return {"AttacksRetargeted", "D-093"};
    else if constexpr (std::is_same_v<T, event::DamageRolled>) return {"DamageRolled", "05.04"};  // D-096
    else if constexpr (std::is_same_v<T, event::StratagemUsed>) return {"StratagemUsed", "15.01"};
    else if constexpr (std::is_same_v<T, event::DiceRerolled>) return {"DiceRerolled", "15.02"};
    else if constexpr (std::is_same_v<T, event::BattleShockPassedAutomatically>) {
        return {"BattleShockPassedAutomatically", "15.04"};
    }
    // D-099 (M97): their rule is their stratagem's (event_rule); 15.05 here.
    else if constexpr (std::is_same_v<T, event::ModelAndEnemySelected>) return {"ModelAndEnemySelected", "15.05"};
    else if constexpr (std::is_same_v<T, event::StratagemDiceRolled>) return {"StratagemDiceRolled", "15.05"};
    else if constexpr (std::is_same_v<T, event::DevastatingWoundsInflicted>) return {"DevastatingWoundsInflicted", "24.10"};
    else if constexpr (std::is_same_v<T, event::PrecisionGroupSelected>) return {"PrecisionGroupSelected", "24.28"};
    else if constexpr (std::is_same_v<T, event::SustainedHitsRolled>) return {"SustainedHitsRolled", "24.36"};  // D-104
    else if constexpr (std::is_same_v<T, event::AutomaticWoundsChosen>) return {"AutomaticWoundsChosen", "24.23"};
    else if constexpr (std::is_same_v<T, event::MeleeAttacksRolled>) return {"MeleeAttacksRolled", "04.02"};
    else if constexpr (std::is_same_v<T, event::FeelNoPainRolled>) return {"FeelNoPainRolled", "24.12"};  // D-106
    else if constexpr (std::is_same_v<T, event::DeadlyDemiseRolled>) return {"DeadlyDemiseRolled", "24.08"};
    else if constexpr (std::is_same_v<T, event::DeadlyDemiseSelected>) return {"DeadlyDemiseSelected", "24.02"};
    else if constexpr (std::is_same_v<T, event::DeadlyDemiseWoundsRolled>) return {"DeadlyDemiseWoundsRolled", "24.08"};
    else if constexpr (std::is_same_v<T, event::DeadlyDemiseNotResolved>) return {"DeadlyDemiseNotResolved", "D-106"};
    else if constexpr (std::is_same_v<T, event::UnreadableAbility>) return {"UnreadableAbility", "24.01"};
    else if constexpr (std::is_same_v<T, event::PreBattleStarted>) return {"PreBattleStarted", "24.31"};  // D-108
    else if constexpr (std::is_same_v<T, event::ScoutMoveSkipped>) return {"ScoutMoveSkipped", "24.31"};  // D-108
    else if constexpr (std::is_same_v<T, event::AttachedPartDestroyed>) return {"AttachedPartDestroyed", "19.04"};  // D-109
    else if constexpr (std::is_same_v<T, event::ActionStarted>) return {"ActionStarted", "16.01"};  // D-110
    else if constexpr (std::is_same_v<T, event::ActionCompleted>) return {"ActionCompleted", "16.01"};
    else if constexpr (std::is_same_v<T, event::ActionNotCompleted>) return {"ActionNotCompleted", "16.01"};
    else if constexpr (std::is_same_v<T, event::ObjectiveSecured>) return {"ObjectiveSecured", "14.03"};  // D-111
    else if constexpr (std::is_same_v<T, event::SecuredObjectiveLost>) return {"SecuredObjectiveLost", "14.03"};
    else if constexpr (std::is_same_v<T, event::UnitArrived>) return {"UnitArrived", "20.04"};  // D-112
    else if constexpr (std::is_same_v<T, event::ScoutsSetUp>) return {"ScoutsSetUp", "24.31"};  // D-112
    else if constexpr (std::is_same_v<T, event::ReservesDestroyed>) return {"ReservesDestroyed", "20.03"};  // D-112
    else if constexpr (std::is_same_v<T, event::UnitEmbarked>) return {"UnitEmbarked", "18.02"};  // D-113
    else if constexpr (std::is_same_v<T, event::DisembarkStarted>) return {"DisembarkStarted", "18.04"};
    else if constexpr (std::is_same_v<T, event::UnitDisembarked>) return {"UnitDisembarked", "18.04"};
    else if constexpr (std::is_same_v<T, event::DisembarkCancelled>) return {"DisembarkCancelled", "03.02"};
    else if constexpr (std::is_same_v<T, event::FiringDeckWeapons>) return {"FiringDeckWeapons", "24.14"};
    else if constexpr (std::is_same_v<T, event::EpicChallengeAccepted>) return {"EpicChallengeAccepted", "15.03"};  // D-114
    else if constexpr (std::is_same_v<T, event::SmokescreenDeployed>) return {"SmokescreenDeployed", "15.10"};  // D-114
    else if constexpr (std::is_same_v<T, event::TakeToTheSkiesDeclared>) return {"TakeToTheSkiesDeclared", "21.03"};  // D-115
    else if constexpr (std::is_same_v<T, event::SurgeMoveTriggered>) return {"SurgeMoveTriggered", "21.01"};  // D-115
    else if constexpr (std::is_same_v<T, event::SurgeMoveNotAllowed>) return {"SurgeMoveNotAllowed", "21.02"};
    else if constexpr (std::is_same_v<T, event::SurgeMoveDeclined>) return {"SurgeMoveDeclined", "21.01"};
    else if constexpr (std::is_same_v<T, event::SurgeMoveStarted>) return {"SurgeMoveStarted", "21.02"};
    else if constexpr (std::is_same_v<T, event::SurgeRolled>) return {"SurgeRolled", "21.02"};
    else if constexpr (std::is_same_v<T, event::AircraftPlacedInReserves>) return {"AircraftPlacedInReserves", "23.02"};  // D-116
    else if constexpr (std::is_same_v<T, event::MobileDeclared>) return {"MobileDeclared", "24.35"};  // D-117
    else if constexpr (std::is_same_v<T, event::MobileRolled>) return {"MobileRolled", "24.35"};  // D-117
    else if constexpr (std::is_same_v<T, event::TagAdded>) return {"TagAdded", "D-121"};  // M119
    else if constexpr (std::is_same_v<T, event::TagRemoved>) return {"TagRemoved", "D-121"};
    else if constexpr (std::is_same_v<T, event::OperationMarkerPlaced>) return {"OperationMarkerPlaced", "D-121"};
    else if constexpr (std::is_same_v<T, event::OperationMarkerRemoved>) return {"OperationMarkerRemoved", "D-121"};
    else if constexpr (std::is_same_v<T, event::MissionVpScored>) return {"MissionVpScored", "D-123"};
    else if constexpr (std::is_same_v<T, event::CardItemsSelected>) return {"CardItemsSelected", "D-124"};
    else if constexpr (std::is_same_v<T, event::RollOffRolled>) return {"RollOffRolled", "01.05.05"};  // D-128
    else if constexpr (std::is_same_v<T, event::RollOffResolved>) return {"RollOffResolved", "01.05.05"};
    else if constexpr (std::is_same_v<T, event::AttackerChosen>) return {"AttackerChosen", "D-128"};
    else if constexpr (std::is_same_v<T, event::SecondaryMissionsChosen>) return {"SecondaryMissionsChosen", "D-129"};
    else if constexpr (std::is_same_v<T, event::SecondaryMissionsRevealed>) return {"SecondaryMissionsRevealed", "D-129"};
    else if constexpr (std::is_same_v<T, event::SecondaryMissionDrawn>) return {"SecondaryMissionDrawn", "D-129"};
    else if constexpr (std::is_same_v<T, event::SecondaryMissionDiscarded>) return {"SecondaryMissionDiscarded", "D-129"};
    else if constexpr (std::is_same_v<T, event::SecondaryMissionAchieved>) return {"SecondaryMissionAchieved", "D-129"};
    else if constexpr (std::is_same_v<T, event::RollChangedByRule>) return {"RollChangedByRule", "01.05.02"};  // D-149
    else if constexpr (std::is_same_v<T, event::RuleUsed>) return {"RuleUsed", "D-150"};
    else if constexpr (std::is_same_v<T, event::RuleOptionChosen>) return {"RuleOptionChosen", "D-150"};
    else if constexpr (std::is_same_v<T, event::RuleUnitsSelected>) return {"RuleUnitsSelected", "D-150"};
    else if constexpr (std::is_same_v<T, event::RuleTestTaken>) return {"RuleTestTaken", "01.06"};  // app 01.06.01
    else if constexpr (std::is_same_v<T, event::RuleDiceRolled>) return {"RuleDiceRolled", "D-150"};
    else if constexpr (std::is_same_v<T, event::ModelHealed>) return {"ModelHealed", "02.02.04"};  // D-151 (app)
    else if constexpr (std::is_same_v<T, event::ModelReturned>) return {"ModelReturned", "01.02.03"};  // D-151 (app)
    else if constexpr (std::is_same_v<T, event::UnitRedeployed>) return {"UnitRedeployed", "03.02.03"};  // D-152 (app)
    else if constexpr (std::is_same_v<T, event::FightOnDeathRolled>) return {"FightOnDeathRolled", "05.04.05"};  // D-153
    else if constexpr (std::is_same_v<T, event::FightingDeadRemoved>) return {"FightingDeadRemoved", "05.04.05"};
    else if constexpr (std::is_same_v<T, event::UnitPlacedInReserves>) return {"UnitPlacedInReserves", "20.02"};  // D-166
    else if constexpr (std::is_same_v<T, event::UnitAddedToArmy>) return {"UnitAddedToArmy", "D-175"};
    else if constexpr (std::is_same_v<T, event::UnitSetUpByRule>) return {"UnitSetUpByRule", "D-175"};
    else if constexpr (std::is_same_v<T, event::MarkerChanged>) return {"MarkerChanged", "D-175"};
    else if constexpr (std::is_same_v<T, event::ModelAdded>) return {"ModelAdded", "D-175"};
    else if constexpr (std::is_same_v<T, event::ModelSetBackUp>) return {"ModelSetBackUp", "D-175"};
    else if constexpr (std::is_same_v<T, event::DatasheetChanged>) return {"DatasheetChanged", "D-175"};
    else if constexpr (std::is_same_v<T, event::ArrivalDenied>) return {"ArrivalDenied", "D-175"};
    else if constexpr (std::is_same_v<T, event::AttacksDropped>) return {"AttacksDropped", "D-175"};
    else if constexpr (std::is_same_v<T, event::AbilitiesCopied>) return {"AbilitiesCopied", "D-175"};
    else if constexpr (std::is_same_v<T, event::LeaderAttached>) return {"LeaderAttached", "19.01"};  // D-175
    else if constexpr (std::is_same_v<T, event::DoctrineActive>) return {"DoctrineActive", "D-180"};
    else if constexpr (std::is_same_v<T, event::ObjectiveStateChanged>) return {"ObjectiveStateChanged", "D-187"};
    else if constexpr (std::is_same_v<T, event::ChargeTargetsCleared>) return {"ChargeTargetsCleared", "11.04"};  // D-199
    else if constexpr (std::is_same_v<T, event::OathDetermined>) return {"OathDetermined", "D-252"};
    else if constexpr (std::is_same_v<T, event::OathTargetSelected>) return {"OathTargetSelected", "D-252"};
    else if constexpr (std::is_same_v<T, event::OathFulfilled>) return {"OathFulfilled", "D-252"};
    else static_assert(sizeof(T) == 0, "unhandled event");
}

}  // namespace

std::string_view event_name(const GameEvent& e) {
    return std::visit([](const auto& x) { return name_rule<std::decay_t<decltype(x)>>().name; }, e);
}

std::string_view event_rule(const GameEvent& e) {
    return std::visit(
        [](const auto& x) -> std::string_view {
            using T = std::decay_t<decltype(x)>;
            // D-076 (M67): a game decided on points destroyed cites D-076 (it amends D-007).
            // D-084 (M86): a game decided on the mission's victory points cites D-084 (it amends D-076 there).
            if constexpr (std::is_same_v<T, event::GameOver>) {
                if (x.vp) return "D-084";
                if (x.points) return "D-076";
                return name_rule<T>().rule;
            }
            // D-099 (M97): 15.05 Explosives or 15.06 Crushing Impact.
            else if constexpr (std::is_same_v<T, event::ModelAndEnemySelected> ||
                               std::is_same_v<T, event::StratagemDiceRolled>) {
                return stratagem_rule(x.stratagem);
            }
            else if constexpr (std::is_same_v<T, event::UnreadableAbility>) return x.rule;  // D-106: the ability's rule
            // M111 (D-113): 18.04's disembark move, or 18.05's emergency disembark move.
            else if constexpr (std::is_same_v<T, event::DisembarkStarted> ||
                               std::is_same_v<T, event::UnitDisembarked>) {
                return disembark_mode_rule(x.mode);
            }
            else return name_rule<T>().rule;
        },
        e);
}

WH40K_DEFINE_VARIANT_COMPILED_ONCE(GameEvent, GameEventVariant)

}  // namespace wh40k::core
