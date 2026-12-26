#include "core/state/decision.hpp"

#include <type_traits>

#include "core/state/game_state.hpp"
#include "core/state/stratagems.hpp"

namespace wh40k::core {

namespace {

std::string side_label(Side s) { return s == Side::A ? "Side A" : "Side B"; }

// D-095: what the roll is, as "roll ..." reads it.
std::string_view roll_noun(RollKind roll) {
    switch (roll) {
        case RollKind::Advance: return "the advance roll";
        case RollKind::Charge: return "the charge roll";
        case RollKind::BattleShock: return "the battle-shock roll";
        case RollKind::Hazard: return "the hazard rolls";
        case RollKind::RandomAttacks: return "the random attacks";
        case RollKind::Hit: return "the hit rolls";
        case RollKind::Wound: return "the wound rolls";
        case RollKind::Save: return "the save rolls";
        case RollKind::Damage: return "the damage rolls";
        case RollKind::Explosives: return "the Explosives roll";             // D-099 (15.05)
        case RollKind::CrushingImpact: return "the Crushing Impact roll";    // D-099 (15.06)
        case RollKind::SustainedHits: return "the sustained hits rolls";    // D-104 (24.36)
        case RollKind::MeleeAttacks: return "the random attacks";           // D-104 (04.02)
        case RollKind::FeelNoPain: return "the Feel No Pain rolls";          // D-106 (24.12)
        case RollKind::DeadlyDemise: return "the Deadly Demise roll";        // D-106 (24.08)
        case RollKind::DeadlyDemiseWounds: return "the deadly demise's mortal wounds";  // D-106 (24.08)
        case RollKind::Surge: return "the surge move's distance";  // D-115 (21.02)
        case RollKind::Mobile: return "the Super-Heavy Walker roll";  // D-117 (24.35)
        case RollKind::RollOff: return "the roll-off";  // D-128 (app 01.05.05)
        case RollKind::SecondaryDraw: return "the secondary mission draw";  // D-129
        case RollKind::Reroll: return "the re-rolls";  // D-149 (app 01.05.02)
        case RollKind::RuleTest: return "the rule's test";                      // D-150 (app 01.06.01, 01.07.02)
        case RollKind::RuleMortalWounds: return "the rule's mortal wounds";     // D-150 (06.02)
        case RollKind::RuleRoll: return "the rule's roll";                      // D-150
        case RollKind::FightOnDeath: return "the fight on death roll";          // D-153 (app 05.04.05)
        case RollKind::SetBackUp: return "the roll to set a model back up";     // D-175
        case RollKind::FightMove: return "the pile-in or consolidation distance";  // D-198
    }
    return "the roll";
}

}  // namespace

std::string_view roll_kind_name(RollKind roll) {
    switch (roll) {
        case RollKind::Advance: return "Advance";
        case RollKind::Charge: return "Charge";
        case RollKind::BattleShock: return "BattleShock";
        case RollKind::Hazard: return "Hazard";
        case RollKind::RandomAttacks: return "RandomAttacks";
        case RollKind::Hit: return "Hit";
        case RollKind::Wound: return "Wound";
        case RollKind::Save: return "Save";
        case RollKind::Damage: return "Damage";
        case RollKind::Explosives: return "Explosives";          // D-099
        case RollKind::CrushingImpact: return "CrushingImpact";  // D-099
        case RollKind::SustainedHits: return "SustainedHits";    // D-104
        case RollKind::MeleeAttacks: return "MeleeAttacks";      // D-104
        case RollKind::FeelNoPain: return "FeelNoPain";          // D-106
        case RollKind::DeadlyDemise: return "DeadlyDemise";      // D-106
        case RollKind::DeadlyDemiseWounds: return "DeadlyDemiseWounds";  // D-106
        case RollKind::Surge: return "Surge";  // D-115
        case RollKind::Mobile: return "Mobile";  // D-117
        case RollKind::RollOff: return "RollOff";  // D-128
        case RollKind::SecondaryDraw: return "SecondaryDraw";  // D-129
        case RollKind::Reroll: return "Reroll";  // D-149
        case RollKind::RuleTest: return "RuleTest";                  // D-150
        case RollKind::RuleMortalWounds: return "RuleMortalWounds";  // D-150
        case RollKind::RuleRoll: return "RuleRoll";                  // D-150
        case RollKind::FightOnDeath: return "FightOnDeath";          // D-153
        case RollKind::SetBackUp: return "SetBackUp";                // D-175
        case RollKind::FightMove: return "FightMove";                // D-198
    }
    return "?";
}

std::optional<RollKind> roll_kind_from_name(std::string_view name) {
    for (const RollKind r : {RollKind::Advance, RollKind::Charge, RollKind::BattleShock, RollKind::Hazard,
                             RollKind::RandomAttacks, RollKind::Hit, RollKind::Wound, RollKind::Save,
                             RollKind::Damage, RollKind::Explosives, RollKind::CrushingImpact,
                             RollKind::SustainedHits, RollKind::MeleeAttacks, RollKind::FeelNoPain,
                             RollKind::DeadlyDemise, RollKind::DeadlyDemiseWounds, RollKind::Surge,
                             RollKind::Mobile, RollKind::RollOff, RollKind::SecondaryDraw, RollKind::Reroll,
                             RollKind::RuleTest, RollKind::RuleMortalWounds, RollKind::RuleRoll,
                             RollKind::FightOnDeath, RollKind::SetBackUp, RollKind::FightMove}) {
        if (roll_kind_name(r) == name) return r;
    }
    return std::nullopt;
}

std::string_view roll_rule(RollKind roll) {
    switch (roll) {
        case RollKind::Advance: return "09.06";
        case RollKind::Charge: return "11.02";
        case RollKind::BattleShock: return "01.07";
        case RollKind::Hazard: return "06.03";
        case RollKind::RandomAttacks: return "04.03";  // D-069
        case RollKind::Hit: return "05.01";
        case RollKind::Wound: return "05.02";
        case RollKind::Save: return "05.03";
        case RollKind::Damage: return "05.04";  // D-069
        case RollKind::Explosives: return "15.05";      // D-099
        case RollKind::CrushingImpact: return "15.06";  // D-099
        case RollKind::SustainedHits: return "24.36";   // D-104
        case RollKind::MeleeAttacks: return "04.02";    // D-104: rolled before Select Targets
        case RollKind::FeelNoPain: return "24.12";      // D-106
        case RollKind::DeadlyDemise: return "24.08";    // D-106
        case RollKind::DeadlyDemiseWounds: return "24.08";  // D-106
        case RollKind::Surge: return "21.02";  // D-115
        case RollKind::Mobile: return "24.35";  // D-117
        case RollKind::RollOff: return "01.05.05";  // D-128: app-only (D-093)
        case RollKind::SecondaryDraw: return "D-129";  // the Companion's Tactical Missions
        case RollKind::Reroll: return "01.05.02";  // D-149: app-only (D-093)
        case RollKind::RuleTest: return "01.06.01";  // D-150: app-only (D-093); a battle-shock test's 01.07.02
        case RollKind::RuleMortalWounds: return "06.02";  // D-150
        case RollKind::RuleRoll: return "D-150";
        case RollKind::FightOnDeath: return "05.04.05";  // D-153: app-only (D-093)
        case RollKind::SetBackUp: return "D-175";
        case RollKind::FightMove: return "12.03";  // D-198: a pile-in's (12.08: a consolidation's)
    }
    return "?";
}

std::string_view window_timing_name(WindowTiming t) {
    switch (t) {
        case WindowTiming::AfterRoll: return "AfterRoll";
        case WindowTiming::BeforeRoll: return "BeforeRoll";
        case WindowTiming::EndOfPhase: return "EndOfPhase";
        case WindowTiming::AfterAttacks: return "AfterAttacks";
        case WindowTiming::AfterChargeMove: return "AfterChargeMove";  // D-099
        case WindowTiming::AfterSelectedToFight: return "AfterSelectedToFight";  // D-114
        case WindowTiming::StartOfPhase: return "StartOfPhase";                  // D-114
        case WindowTiming::AfterSelectedToShoot: return "AfterSelectedToShoot";  // D-150
        case WindowTiming::CommandAbilities: return "CommandAbilities";          // D-150
        case WindowTiming::AttackAllocated: return "AttackAllocated";            // D-150
        case WindowTiming::StartOfBattleRound: return "StartOfBattleRound";      // D-150
        case WindowTiming::StartOfTurn: return "StartOfTurn";                    // D-150
        case WindowTiming::EndOfTurn: return "EndOfTurn";                        // D-150
        case WindowTiming::AfterShooting: return "AfterShooting";                // D-150
        case WindowTiming::AfterDestroyed: return "AfterDestroyed";              // D-150
        case WindowTiming::AfterTargetsSelected: return "AfterTargetsSelected";  // D-151
        case WindowTiming::AfterMoveEnded: return "AfterMoveEnded";              // D-152
        case WindowTiming::AfterFighting: return "AfterFighting";  // D-165
        case WindowTiming::AfterDestroys: return "AfterDestroys";  // D-165
        case WindowTiming::AfterDestroysModel: return "AfterDestroysModel";  // D-165
        case WindowTiming::AfterModelDestroyed: return "AfterModelDestroyed";  // D-165
        case WindowTiming::AfterSetUp: return "AfterSetUp";  // D-165
        case WindowTiming::AfterChargeDeclared: return "AfterChargeDeclared";  // D-165
        case WindowTiming::AfterSelectedToMove: return "AfterSelectedToMove";  // D-165
        case WindowTiming::StartOfMoveUnits: return "StartOfMoveUnits";  // D-165
        case WindowTiming::AfterTest: return "AfterTest";  // D-165
        case WindowTiming::AfterTargeted: return "AfterTargeted";  // D-165
        case WindowTiming::AfterRuleUsed: return "AfterRuleUsed";  // D-170
        case WindowTiming::BeforeDeadlyDemise: return "BeforeDeadlyDemise";  // D-174
        case WindowTiming::BeforeMortalWounds: return "BeforeMortalWounds";  // D-175
        case WindowTiming::BeforeSurge: return "BeforeSurge";                // D-175
        case WindowTiming::AfterChargeTargetsSelected: return "AfterChargeTargetsSelected";  // D-187
    }
    return "?";
}

std::optional<WindowTiming> window_timing_from_name(std::string_view name) {
    for (const WindowTiming t : {WindowTiming::AfterRoll, WindowTiming::BeforeRoll, WindowTiming::EndOfPhase,
                                 WindowTiming::AfterAttacks, WindowTiming::AfterChargeMove,
                                 WindowTiming::AfterSelectedToFight, WindowTiming::StartOfPhase,
                                 WindowTiming::AfterSelectedToShoot, WindowTiming::CommandAbilities,
                                 WindowTiming::AttackAllocated, WindowTiming::StartOfBattleRound,
                                 WindowTiming::StartOfTurn, WindowTiming::EndOfTurn, WindowTiming::AfterShooting,
                                 WindowTiming::AfterDestroyed, WindowTiming::AfterTargetsSelected,
                                 WindowTiming::AfterMoveEnded, WindowTiming::AfterFighting,
                                 WindowTiming::AfterDestroys, WindowTiming::AfterDestroysModel,
                                 WindowTiming::AfterModelDestroyed, WindowTiming::AfterSetUp,
                                 WindowTiming::AfterChargeDeclared, WindowTiming::AfterSelectedToMove,
                                 WindowTiming::StartOfMoveUnits, WindowTiming::AfterTest,
                                 WindowTiming::AfterTargeted, WindowTiming::AfterRuleUsed,
                                 WindowTiming::BeforeDeadlyDemise, WindowTiming::BeforeMortalWounds,
                                 WindowTiming::BeforeSurge, WindowTiming::AfterChargeTargetsSelected}) {
        if (window_timing_name(t) == name) return t;
    }
    return std::nullopt;
}

std::string_view decision_rule(const PendingDecision& d) {
    return std::visit(
        [](const auto& k) -> std::string_view {
            using T = std::decay_t<decltype(k)>;
            if constexpr (std::is_same_v<T, decision::MoveUnits>) return "09.02";
            else if constexpr (std::is_same_v<T, decision::MoveModels>) return "03.01";
            else if constexpr (std::is_same_v<T, decision::Shoot>) return "10.02";
            else if constexpr (std::is_same_v<T, decision::Charge>) return "11.02";
            else if constexpr (std::is_same_v<T, decision::SelectChargeTargets>) return "11.04";
            else if constexpr (std::is_same_v<T, decision::PileIn>) return "12.02";
            else if constexpr (std::is_same_v<T, decision::OverrunPileIn>) return "12.06";
            else if constexpr (std::is_same_v<T, decision::SelectUnitToFight>) return "12.04";
            else if constexpr (std::is_same_v<T, decision::DeclareMeleeAttacks>) return "04.02";
            else if constexpr (std::is_same_v<T, decision::Consolidate>) return "12.07";
            else if constexpr (std::is_same_v<T, decision::ForcedFight>) return "12.08";
            else if constexpr (std::is_same_v<T, decision::RestoreCoherency>) return "03.03";
            else if constexpr (std::is_same_v<T, decision::SelectAttackBatch>) return "04.03";
            else if constexpr (std::is_same_v<T, decision::DeclareAllocationOrder>) return "05.03";
            else if constexpr (std::is_same_v<T, decision::OrderCasualties>) return "05.04";
            else if constexpr (std::is_same_v<T, decision::RerollWoundRolls>) return "24.38";
            else if constexpr (std::is_same_v<T, decision::DeployUnits>) return "03.02";  // D-081
            else if constexpr (std::is_same_v<T, decision::RetargetAttacks>) return "D-093";  // 04.03.03 (app-only)
            else if constexpr (std::is_same_v<T, decision::RollDice>) return roll_rule(k.roll);  // D-095
            else if constexpr (std::is_same_v<T, decision::UseStratagems>) return "15.01";  // D-096
            else if constexpr (std::is_same_v<T, decision::SnapShoot>) return "15.09";      // D-097
            else if constexpr (std::is_same_v<T, decision::SelectModelAndEnemy>) return stratagem_rule(k.stratagem);
            else if constexpr (std::is_same_v<T, decision::SelectPrecisionGroup>) return "24.28";  // D-103
            else if constexpr (std::is_same_v<T, decision::ChooseAutomaticWounds>) return "24.23";  // D-104
            else if constexpr (std::is_same_v<T, decision::SelectDeadlyDemise>) return "24.02";  // D-106 (24.08)
            else if constexpr (std::is_same_v<T, decision::PreBattleAbilities>) return "24.31";  // D-108
            else if constexpr (std::is_same_v<T, decision::IngressMove>) return "20.04";  // D-112 (15.07)
            else if constexpr (std::is_same_v<T, decision::Embark>) return "18.02";  // D-113
            else if constexpr (std::is_same_v<T, decision::DisembarkSetUp>) return "18.04";
            else if constexpr (std::is_same_v<T, decision::DisembarkedMove>) return "18.04";
            else if constexpr (std::is_same_v<T, decision::EmergencyDisembark>) return "18.05";
            else if constexpr (std::is_same_v<T, decision::TakeToTheSkies>) return "21.03";  // D-115
            else if constexpr (std::is_same_v<T, decision::SurgeMove>) return "21.02";       // D-115
            else if constexpr (std::is_same_v<T, decision::GainMobile>) return "24.35";      // D-117
            else if constexpr (std::is_same_v<T, decision::RemoveOperationMarker>) return "16.01";  // D-122
            else if constexpr (std::is_same_v<T, decision::SelectCardItems>) return "D-124";
            else if constexpr (std::is_same_v<T, decision::ChooseAttacker>) return "D-128";
            else if constexpr (std::is_same_v<T, decision::ChooseSecondaryMissions>) return "D-129";
            else if constexpr (std::is_same_v<T, decision::ResolveSecondary>) return "D-129";
            else if constexpr (std::is_same_v<T, decision::ChooseRuleOption>) return "D-150";
            else if constexpr (std::is_same_v<T, decision::SelectRuleTargets>) return "D-150";
            else if constexpr (std::is_same_v<T, decision::HealWound>) return "02.02.04";  // D-151 (app)
            else if constexpr (std::is_same_v<T, decision::ReturnModel>) return "01.02.03";  // D-151 (app)
            else if constexpr (std::is_same_v<T, decision::Redeploy>) return "03.02.03";     // D-152 (app)
            else if constexpr (std::is_same_v<T, decision::SetUpByRule>) return "D-175";
            else if constexpr (std::is_same_v<T, decision::PlaceMarker>) return "D-175";
            else if constexpr (std::is_same_v<T, decision::RuleShoot>) return "07.02.01";  // D-175: out of phase
            else static_assert(sizeof(T) == 0, "unhandled decision");
        },
        d.kind);
}

std::string_view decision_name(const DecisionKind& kind) {
    return std::visit(
        [](const auto& k) -> std::string_view {
            using T = std::decay_t<decltype(k)>;
            if constexpr (std::is_same_v<T, decision::MoveUnits>) return "MoveUnits";
            else if constexpr (std::is_same_v<T, decision::MoveModels>) return "MoveModels";
            else if constexpr (std::is_same_v<T, decision::Shoot>) return "Shoot";
            else if constexpr (std::is_same_v<T, decision::Charge>) return "Charge";
            else if constexpr (std::is_same_v<T, decision::SelectChargeTargets>) return "SelectChargeTargets";
            else if constexpr (std::is_same_v<T, decision::PileIn>) return "PileIn";
            else if constexpr (std::is_same_v<T, decision::OverrunPileIn>) return "OverrunPileIn";
            else if constexpr (std::is_same_v<T, decision::SelectUnitToFight>) return "SelectUnitToFight";
            else if constexpr (std::is_same_v<T, decision::DeclareMeleeAttacks>) return "DeclareMeleeAttacks";
            else if constexpr (std::is_same_v<T, decision::Consolidate>) return "Consolidate";
            else if constexpr (std::is_same_v<T, decision::ForcedFight>) return "ForcedFight";
            else if constexpr (std::is_same_v<T, decision::RestoreCoherency>) return "RestoreCoherency";
            else if constexpr (std::is_same_v<T, decision::SelectAttackBatch>) return "SelectAttackBatch";
            else if constexpr (std::is_same_v<T, decision::DeclareAllocationOrder>) return "DeclareAllocationOrder";
            else if constexpr (std::is_same_v<T, decision::OrderCasualties>) return "OrderCasualties";
            else if constexpr (std::is_same_v<T, decision::RerollWoundRolls>) return "RerollWoundRolls";
            else if constexpr (std::is_same_v<T, decision::DeployUnits>) return "DeployUnits";
            else if constexpr (std::is_same_v<T, decision::RetargetAttacks>) return "RetargetAttacks";
            else if constexpr (std::is_same_v<T, decision::RollDice>) return "RollDice";
            else if constexpr (std::is_same_v<T, decision::UseStratagems>) return "UseStratagems";
            else if constexpr (std::is_same_v<T, decision::SnapShoot>) return "SnapShoot";
            else if constexpr (std::is_same_v<T, decision::SelectModelAndEnemy>) return "SelectModelAndEnemy";
            else if constexpr (std::is_same_v<T, decision::SelectPrecisionGroup>) return "SelectPrecisionGroup";
            else if constexpr (std::is_same_v<T, decision::ChooseAutomaticWounds>) return "ChooseAutomaticWounds";
            else if constexpr (std::is_same_v<T, decision::SelectDeadlyDemise>) return "SelectDeadlyDemise";
            else if constexpr (std::is_same_v<T, decision::PreBattleAbilities>) return "PreBattleAbilities";
            else if constexpr (std::is_same_v<T, decision::IngressMove>) return "IngressMove";
            else if constexpr (std::is_same_v<T, decision::Embark>) return "Embark";  // D-113
            else if constexpr (std::is_same_v<T, decision::DisembarkSetUp>) return "DisembarkSetUp";
            else if constexpr (std::is_same_v<T, decision::DisembarkedMove>) return "DisembarkedMove";
            else if constexpr (std::is_same_v<T, decision::EmergencyDisembark>) return "EmergencyDisembark";
            else if constexpr (std::is_same_v<T, decision::TakeToTheSkies>) return "TakeToTheSkies";  // D-115
            else if constexpr (std::is_same_v<T, decision::SurgeMove>) return "SurgeMove";            // D-115
            else if constexpr (std::is_same_v<T, decision::GainMobile>) return "GainMobile";          // D-117
            else if constexpr (std::is_same_v<T, decision::RemoveOperationMarker>) return "RemoveOperationMarker";  // D-122
            else if constexpr (std::is_same_v<T, decision::SelectCardItems>) return "SelectCardItems";  // D-124
            else if constexpr (std::is_same_v<T, decision::ChooseAttacker>) return "ChooseAttacker";    // D-128
            else if constexpr (std::is_same_v<T, decision::ChooseSecondaryMissions>) return "ChooseSecondaryMissions";  // D-129
            else if constexpr (std::is_same_v<T, decision::ResolveSecondary>) return "ResolveSecondary";  // D-129
            else if constexpr (std::is_same_v<T, decision::ChooseRuleOption>) return "ChooseRuleOption";    // D-150
            else if constexpr (std::is_same_v<T, decision::SelectRuleTargets>) return "SelectRuleTargets";  // D-150
            else if constexpr (std::is_same_v<T, decision::HealWound>) return "HealWound";                  // D-151
            else if constexpr (std::is_same_v<T, decision::ReturnModel>) return "ReturnModel";              // D-151
            else if constexpr (std::is_same_v<T, decision::Redeploy>) return "Redeploy";                    // D-152
            else if constexpr (std::is_same_v<T, decision::SetUpByRule>) return "SetUpByRule";              // D-175
            else if constexpr (std::is_same_v<T, decision::PlaceMarker>) return "PlaceMarker";              // D-175
            else if constexpr (std::is_same_v<T, decision::RuleShoot>) return "RuleShoot";                  // D-175
            else static_assert(sizeof(T) == 0, "unhandled decision");
        },
        kind);
}

namespace {

std::string what_to_do(const PendingDecision& d) {
    return std::visit(
        [](const auto& k) -> std::string {
            using T = std::decay_t<decltype(k)>;
            if constexpr (std::is_same_v<T, decision::MoveUnits>) {
                return "select a unit to move";
            } else if constexpr (std::is_same_v<T, decision::MoveModels>) {
                return "move the models of unit " + std::to_string(k.unit.v) + ", then commit or reset the move";
            } else if constexpr (std::is_same_v<T, decision::Shoot>) {
                return "select a unit to shoot, or end the Shoot step";
            } else if constexpr (std::is_same_v<T, decision::Charge>) {
                return "declare a charge, or end the Charge step";
            } else if constexpr (std::is_same_v<T, decision::SelectChargeTargets>) {
                return "select charge targets for unit " + std::to_string(k.unit.v) + ", or make no charge move";
            } else if constexpr (std::is_same_v<T, decision::PileIn>) {
                return "make a pile-in move, or end pile-in moves";
            } else if constexpr (std::is_same_v<T, decision::OverrunPileIn>) {
                return "make unit " + std::to_string(k.unit.v) + "'s overrun pile-in move, or skip it";
            } else if constexpr (std::is_same_v<T, decision::SelectUnitToFight>) {
                return "select a unit to fight";
            } else if constexpr (std::is_same_v<T, decision::DeclareMeleeAttacks>) {
                return "select melee weapons and targets for unit " + std::to_string(k.unit.v);
            } else if constexpr (std::is_same_v<T, decision::Consolidate>) {
                return "make a consolidation move, or end consolidation moves";
            } else if constexpr (std::is_same_v<T, decision::ForcedFight>) {
                return "select a unit engaged by an engaging consolidation to fight";
            } else if constexpr (std::is_same_v<T, decision::RestoreCoherency>) {
                return "remove a model from unit " + std::to_string(k.unit.v) + " to restore coherency";
            } else if constexpr (std::is_same_v<T, decision::SelectAttackBatch>) {
                return "select the next attacks to resolve for unit " + std::to_string(k.attacker.v);
            } else if constexpr (std::is_same_v<T, decision::DeclareAllocationOrder>) {
                return "declare the allocation order for unit " + std::to_string(k.target.v);
            } else if constexpr (std::is_same_v<T, decision::OrderCasualties>) {
                return "order the casualties for unit " + std::to_string(k.target.v);
            } else if constexpr (std::is_same_v<T, decision::RerollWoundRolls>) {
                return "choose the wound rolls to re-roll for unit " + std::to_string(k.attacker.v) +
                       " ([TWIN-LINKED])";
            } else if constexpr (std::is_same_v<T, decision::DeployUnits>) {
                return "set up one of your units";  // D-081: the sides alternate
            } else if constexpr (std::is_same_v<T, decision::RetargetAttacks>) {
                return "select new targets for unit " + std::to_string(k.attacker.v) +
                       "'s attacks whose target is gone";  // D-093
            } else if constexpr (std::is_same_v<T, decision::RollDice>) {
                return "make " + std::string(roll_noun(k.roll)) + " for unit " + std::to_string(k.unit.v);  // D-095
            } else if constexpr (std::is_same_v<T, decision::UseStratagems>) {
                // D-096: a reaction window, just after or just before a roll for the unit. D-097: at the end of a
                // phase, or just after an enemy unit has fought.
                const std::string unit = k.unit ? std::to_string(k.unit->v) : std::string("?");
                switch (k.timing) {
                    case WindowTiming::AfterRoll:
                        return "use a stratagem after a roll for unit " + unit + ", or decline";
                    case WindowTiming::BeforeRoll:
                        return "use a stratagem before a roll for unit " + unit + ", or decline";
                    case WindowTiming::EndOfPhase:
                        return std::string("use a stratagem at the end of the phase, or decline");
                    case WindowTiming::AfterAttacks:
                        return "use a stratagem now that unit " + unit + " has fought, or decline";
                    case WindowTiming::AfterChargeMove:  // D-099
                        return "use a stratagem now that unit " + unit + " has ended its charge move, or decline";
                    case WindowTiming::AfterSelectedToFight:  // D-114
                        return "use a stratagem now that unit " + unit + " is selected to fight, or decline";
                    case WindowTiming::StartOfPhase:  // D-114
                        return std::string("use a stratagem at the start of the phase, or decline");
                    case WindowTiming::AfterSelectedToShoot:  // M148 (D-150): the records' triggered rules
                        return "use a rule now that unit " + unit + " is selected to shoot, or decline";
                    case WindowTiming::CommandAbilities:
                        return std::string("use a rule in the Command phase, or decline");
                    case WindowTiming::AttackAllocated:
                        return "use a rule now that an attack is allocated to unit " + unit + ", or decline";
                    case WindowTiming::StartOfBattleRound:
                        return std::string("use a rule at the start of the battle round, or decline");
                    case WindowTiming::StartOfTurn:
                        return std::string("use a rule at the start of the turn, or decline");
                    case WindowTiming::EndOfTurn:
                        return std::string("use a rule at the end of the turn, or decline");
                    case WindowTiming::AfterShooting:
                        return "use a rule now that unit " + unit + " has shot, or decline";
                    case WindowTiming::AfterDestroyed:
                        return "use a rule now that unit " + unit + " is destroyed, or decline";
                    case WindowTiming::AfterTargetsSelected:  // M149 (D-151)
                        return "use a stratagem now that unit " + unit + " has selected its targets, or decline";
                    case WindowTiming::AfterMoveEnded:  // M150 (D-152)
                        return "use a rule now that unit " + unit + " has ended a move, or decline";
                    case WindowTiming::AfterFighting:  // M159 (D-165)
                        return "use a rule now that unit " + unit + " has fought, or decline";
                    case WindowTiming::AfterDestroys:  // M159 (D-165)
                        return "use a rule now that unit " + unit + " has destroyed a unit, or decline";
                    case WindowTiming::AfterDestroysModel:  // M159 (D-165)
                        return "use a rule now that unit " + unit + " has destroyed a model, or decline";
                    case WindowTiming::AfterModelDestroyed:  // M159 (D-165)
                        return "use a rule now that a model of unit " + unit + " is destroyed, or decline";
                    case WindowTiming::AfterSetUp:  // M159 (D-165)
                        return "use a rule now that unit " + unit + " is set up, or decline";
                    case WindowTiming::AfterChargeDeclared:  // M159 (D-165)
                        return "use a rule now that unit " + unit + " has declared a charge, or decline";
                    case WindowTiming::AfterSelectedToMove:  // M159 (D-165)
                        return "use a rule now that unit " + unit + " is selected to move, or decline";
                    case WindowTiming::StartOfMoveUnits:  // M159 (D-165)
                        return std::string("use a rule at the start of the Reinforcements step, or decline");
                    case WindowTiming::AfterTest:  // M159 (D-165)
                        return "use a rule now that unit " + unit + " has taken a test, or decline";
                    case WindowTiming::AfterTargeted:  // M159 (D-165)
                        return "use a rule now that unit " + unit + " is targeted, or decline";
                    case WindowTiming::AfterRuleUsed:  // M164 (D-170)
                        return "use a rule now that unit " + unit + " has used a rule, or decline";
                    case WindowTiming::BeforeDeadlyDemise:  // M168 (D-174)
                        return "use a stratagem before the Deadly Demise roll of a model of unit " + unit + ", or decline";
                    case WindowTiming::BeforeMortalWounds:  // M168b (D-175)
                        return "use a stratagem before unit " + unit + " suffers mortal wounds, or decline";
                    case WindowTiming::BeforeSurge:  // M168b (D-175)
                        return "use a stratagem before unit " + unit + " makes a surge move, or decline";
                    case WindowTiming::AfterChargeTargetsSelected:  // M174 (D-187)
                        return "use a stratagem now that unit " + unit + " has selected its charge targets, or decline";
                }
                return std::string("use a stratagem, or decline");
            } else if constexpr (std::is_same_v<T, decision::SnapShoot>) {
                return "shoot with unit " + std::to_string(k.unit.v) + " using snap shooting";  // D-097
            } else if constexpr (std::is_same_v<T, decision::SelectModelAndEnemy>) {
                // D-099: 15.05 / 15.06 EFFECT steps 1-2.
                return "select a model of unit " + std::to_string(k.unit.v) + " and an enemy unit for " +
                       std::string(stratagem_name(k.stratagem));
            } else if constexpr (std::is_same_v<T, decision::SelectPrecisionGroup>) {
                // D-103: 24.28, at the start of the Allocation Order step.
                return "select a CHARACTER of unit " + std::to_string(k.target.v) + " for unit " +
                       std::to_string(k.attacker.v) + "'s [PRECISION] attacks, or none";
            } else if constexpr (std::is_same_v<T, decision::ChooseAutomaticWounds>) {
                // D-104: 24.23 with [DEVASTATING WOUNDS], once the hit rolls stand.
                return "choose how many critical hits of unit " + std::to_string(k.attacker.v) +
                       " wound automatically ([LETHAL HITS])";
            } else if constexpr (std::is_same_v<T, decision::SelectDeadlyDemise>) {
                // D-106: 24.02 for 24.08, once the model has suffered a deadly demise.
                return "select the Deadly Demise instance that applies for unit " + std::to_string(k.unit.v);
            } else if constexpr (std::is_same_v<T, decision::PreBattleAbilities>) {
                // D-108: one unit at a time, the players alternating.
                return std::string("resolve a pre-battle ability: make a unit's scout move, or not");
            } else if constexpr (std::is_same_v<T, decision::IngressMove>) {
                // D-112: 15.07 Rapid Ingress's EFFECT.
                return "set up unit " + std::to_string(k.unit.v) + " from strategic reserves (its ingress move)";
            } else if constexpr (std::is_same_v<T, decision::Embark>) {
                return "embark unit " + std::to_string(k.unit.v) + " within a TRANSPORT, or not";  // D-113
            } else if constexpr (std::is_same_v<T, decision::DisembarkSetUp>) {
                return "set up disembarking unit " + std::to_string(k.unit.v) + ", or cancel its disembark move";
            } else if constexpr (std::is_same_v<T, decision::DisembarkedMove>) {
                return "make a normal or advance move with unit " + std::to_string(k.unit.v) + " (Tactical Disembark)";
            } else if constexpr (std::is_same_v<T, decision::EmergencyDisembark>) {
                return "set up unit " + std::to_string(k.unit.v) + " from its destroyed TRANSPORT (emergency disembark)";
            } else if constexpr (std::is_same_v<T, decision::TakeToTheSkies>) {
                // D-115: before the move's roll and before any model moves.
                return "declare whether unit " + std::to_string(k.unit.v) + " takes to the skies for its " +
                       std::string(move_type_name(k.move_type)) + " move, or not";
            } else if constexpr (std::is_same_v<T, decision::SurgeMove>) {
                return "make a surge move with unit " + std::to_string(k.unit.v) + ", or not";  // D-115
            } else if constexpr (std::is_same_v<T, decision::GainMobile>) {
                // D-117: before the move's roll and before any model moves.
                return "select whether unit " + std::to_string(k.unit.v) + " gains MOBILE for its " +
                       std::string(move_type_name(k.move_type)) + " move (Super-Heavy Walker), or not";
            } else if constexpr (std::is_same_v<T, decision::RemoveOperationMarker>) {
                // D-122: the completing action's EFFECT (Sensor Sweep).
                return "select the operation marker unit " + std::to_string(k.unit.v) + "'s action removes";
            } else if constexpr (std::is_same_v<T, decision::SelectCardItems>) {
                // D-124: a mission card's rule (Punishment, Locate and Deny, Consecrate).
                return "make mission card " + std::to_string(k.card) + "'s selection (rule " + std::to_string(k.rule) +
                       (k.unit ? ", for unit " + std::to_string(k.unit->v) : std::string()) + ")";
            } else if constexpr (std::is_same_v<T, decision::ChooseAttacker>) {
                return "decide who will be the Attacker and who will be the Defender (the roll-off's winner)";  // D-128
            } else if constexpr (std::is_same_v<T, decision::ChooseSecondaryMissions>) {
                return "note down secretly Tactical or Fixed secondary missions (and which two Fixed ones)";  // D-129
            } else if constexpr (std::is_same_v<T, decision::ResolveSecondary>) {
                switch (k.step) {  // D-129
                    case SecondaryStep::WhenDrawn: return "decide whether to redraw " + k.card + " (WHEN DRAWN)";
                    case SecondaryStep::Swap:
                        return "spend 1CP to discard an active secondary mission and draw a new one (once per battle), or not";
                    case SecondaryStep::Achieve: return "decide whether to gain " + k.card + "'s VP and discard it (achieved)";
                    case SecondaryStep::Discard: return "discard one or more active secondary missions for 1CP, or stop";
                    case SecondaryStep::Draw: break;
                }
                return "draw a secondary mission";
            } else if constexpr (std::is_same_v<T, decision::ChooseRuleOption>) {
                return "choose one of record " + std::to_string(k.record) + "'s " + std::to_string(k.options) +
                       " options";
            } else if constexpr (std::is_same_v<T, decision::SelectRuleTargets>) {
                return "select " + std::to_string(k.count) + " unit(s) for record " + std::to_string(k.record) +
                       "'s rule";
            } else if constexpr (std::is_same_v<T, decision::HealWound>) {
                return "select the model of unit " + std::to_string(k.unit.v) + " that regains one lost wound";
            } else if constexpr (std::is_same_v<T, decision::ReturnModel>) {
                return std::string("set up a destroyed model ") + (k.revive ? "revived" : "returned") + " to unit " +
                       std::to_string(k.unit.v) + (k.optional ? ", or return no more" : "");
            } else if constexpr (std::is_same_v<T, decision::Redeploy>) {
                return "redeploy one more unit (up to " + std::to_string(k.left) + "), or no more";  // D-152
            } else if constexpr (std::is_same_v<T, decision::SetUpByRule>) {
                return "set up unit " + std::to_string(k.unit.v) + " by record " + std::to_string(k.record) + "'s rule";
            } else if constexpr (std::is_same_v<T, decision::PlaceMarker>) {
                return "place record " + std::to_string(k.record) + "'s marker for unit " + std::to_string(k.unit.v);
            } else if constexpr (std::is_same_v<T, decision::RuleShoot>) {
                return "shoot with unit " + std::to_string(k.unit.v) + " at unit " + std::to_string(k.target.v) +
                       " (record " + std::to_string(k.record) + "), or not";
            } else {
                static_assert(sizeof(T) == 0, "unhandled decision");
            }
        },
        d.kind);
}

}  // namespace

std::string describe(const PendingDecision& d) {
    return side_label(d.side) + ": " + what_to_do(d) + " (" + std::string(decision_rule(d)) + ")";
}

std::string_view decision_rule(const GameState& state, const PendingDecision& d) {
    if (std::holds_alternative<decision::OrderCasualties>(d.kind)) {
        // 06.02 Select Model for mortal wounds: [HAZARDOUS] after a unit's attacks (24.15), or Desperate Escape (09.07)
        // or a stratagem's effect (D-099: 15.05, 15.06) outside an attack; otherwise 05.04 for an attack's save rolls.
        if (!state.flow.attack || state.flow.attack->pending_mortal_wounds > 0) return "06.02";
        // M99 (D-101): the mortal wounds of a [DEVASTATING WOUNDS] batch's critical wounds (24.10).
        if (state.flow.attack->current && state.flow.attack->current->mortal) return "06.02";
        return "05.04";
    }
    if (const auto* r = std::get_if<decision::RollDice>(&d.kind)) {
        // D-095: why the roll is made, where its own rule (roll_rule) doesn't say.
        if (r->roll == RollKind::Hazard) {
            // M111 (D-113): a Combat Disembark's (18.04) or an emergency disembark's (18.05) hazard rolls.
            if (state.flow.disembark) return disembark_mode_rule(state.flow.disembark->mode);
            if (!state.flow.attack && !state.flow.emergency_disembarks.empty()) return "18.05";
            return state.flow.attack ? "24.15" : "09.07";
        }
        if (r->roll == RollKind::BattleShock) return state.flow.stage == Stage::BattleShock ? "08.03" : "09.07";
    }
    if (const auto* w = std::get_if<decision::UseStratagems>(&d.kind)) {
        // D-096: the stratagem the window's timing is for: just after a roll, Command Re-roll; just before the 08.03
        // battle-shock roll, Insane Bravery. D-097: at the end of the Movement phase Fire Overwatch, at the end of the
        // Charge phase Heroic Intervention, after an enemy unit's fight Counteroffensive.
        // M148 (D-150): a window with the records' triggered rules.
        if (state.flow.window && !state.flow.window->triggered.empty()) return "D-150";
        switch (w->timing) {
            case WindowTiming::AfterRoll: return "15.02";
            case WindowTiming::BeforeRoll: return "15.04";
            case WindowTiming::EndOfPhase: return state.flow.stage == Stage::EndOfChargePhase ? "15.11" : "15.08";
            case WindowTiming::AfterAttacks: return "15.12";
            case WindowTiming::AfterChargeMove: return "15.06";  // D-099: Crushing Impact
            case WindowTiming::AfterSelectedToFight: return "15.03";  // D-114: Epic Challenge
            case WindowTiming::StartOfPhase: return "15.10";          // D-114: Smokescreen
            case WindowTiming::AfterSelectedToShoot:  // M148 (D-150): only the records' triggered rules
            case WindowTiming::CommandAbilities:
            case WindowTiming::AttackAllocated:
            case WindowTiming::StartOfBattleRound:
            case WindowTiming::StartOfTurn:
            case WindowTiming::EndOfTurn:
            case WindowTiming::AfterShooting:
            case WindowTiming::AfterDestroyed:
                return "D-150";
            case WindowTiming::AfterTargetsSelected:  // M149 (D-151): only faction stratagems
                return "15.01";
            case WindowTiming::AfterMoveEnded:  // M150 (D-152): the records' rules and faction stratagems
                return "D-152";
            case WindowTiming::AfterFighting:
            case WindowTiming::AfterDestroys:
            case WindowTiming::AfterDestroysModel:
            case WindowTiming::AfterModelDestroyed:
            case WindowTiming::AfterSetUp:
            case WindowTiming::AfterChargeDeclared:
            case WindowTiming::AfterSelectedToMove:
            case WindowTiming::StartOfMoveUnits:
            case WindowTiming::AfterTest:
            case WindowTiming::AfterTargeted:
                return "D-165";  // M159: the records' rules and faction stratagems
            case WindowTiming::AfterRuleUsed:
                return "D-170";  // M164: an optional rule triggered by another's use
            case WindowTiming::BeforeDeadlyDemise:
                return "D-174";  // M168: a stratagem just before a Deadly Demise roll
            case WindowTiming::BeforeMortalWounds:
            case WindowTiming::BeforeSurge:
                return "D-175";  // M168b
            case WindowTiming::AfterChargeTargetsSelected:
                return "D-187";  // M174: a stratagem once a unit has selected its charge targets
        }
    }
    return decision_rule(d);
}

std::string describe(const GameState& state, const PendingDecision& d) {
    return side_label(d.side) + ": " + what_to_do(d) + " (" + std::string(decision_rule(state, d)) + ")";
}

WH40K_DEFINE_VARIANT_COMPILED_ONCE(DecisionKind, DecisionKindVariant)

}  // namespace wh40k::core
