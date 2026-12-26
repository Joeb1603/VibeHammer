#include "core/engine/actions.hpp"

#include <type_traits>

namespace wh40k::core {

std::string_view action_name(const GameAction& a) {
    return std::visit(
        [](const auto& x) -> std::string_view {
            using T = std::decay_t<decltype(x)>;
            if constexpr (std::is_same_v<T, action::StartMove>) return "StartMove";
            else if constexpr (std::is_same_v<T, action::ProposeModelMove>) return "ProposeModelMove";
            else if constexpr (std::is_same_v<T, action::CommitUnitMove>) return "CommitUnitMove";
            else if constexpr (std::is_same_v<T, action::ResetUnitMove>) return "ResetUnitMove";
            else if constexpr (std::is_same_v<T, action::Shoot>) return "Shoot";
            else if constexpr (std::is_same_v<T, action::EndShootStep>) return "EndShootStep";
            else if constexpr (std::is_same_v<T, action::DeclareCharge>) return "DeclareCharge";
            else if constexpr (std::is_same_v<T, action::StartChargeMove>) return "StartChargeMove";
            else if constexpr (std::is_same_v<T, action::SkipChargeMove>) return "SkipChargeMove";
            else if constexpr (std::is_same_v<T, action::EndChargeStep>) return "EndChargeStep";
            else if constexpr (std::is_same_v<T, action::StartPileIn>) return "StartPileIn";
            else if constexpr (std::is_same_v<T, action::SkipPileIn>) return "SkipPileIn";
            else if constexpr (std::is_same_v<T, action::EndPileIns>) return "EndPileIns";
            else if constexpr (std::is_same_v<T, action::SelectToFight>) return "SelectToFight";
            else if constexpr (std::is_same_v<T, action::PassFight>) return "PassFight";
            else if constexpr (std::is_same_v<T, action::Fight>) return "Fight";
            else if constexpr (std::is_same_v<T, action::StartConsolidation>) return "StartConsolidation";
            else if constexpr (std::is_same_v<T, action::EndConsolidations>) return "EndConsolidations";
            else if constexpr (std::is_same_v<T, action::RemoveModelForCoherency>) return "RemoveModelForCoherency";
            else if constexpr (std::is_same_v<T, action::SelectAttackBatch>) return "SelectAttackBatch";
            else if constexpr (std::is_same_v<T, action::DeclareAllocationOrder>) return "DeclareAllocationOrder";
            else if constexpr (std::is_same_v<T, action::OrderCasualties>) return "OrderCasualties";
            else if constexpr (std::is_same_v<T, action::RerollWoundRolls>) return "RerollWoundRolls";
            else if constexpr (std::is_same_v<T, action::DeployUnit>) return "DeployUnit";
            else if constexpr (std::is_same_v<T, action::CannotSetUp>) return "CannotSetUp";
            else if constexpr (std::is_same_v<T, action::RetargetAttacks>) return "RetargetAttacks";
            else if constexpr (std::is_same_v<T, action::RollDice>) return "RollDice";
            else if constexpr (std::is_same_v<T, action::UseStratagem>) return "UseStratagem";
            else if constexpr (std::is_same_v<T, action::DeclineStratagems>) return "DeclineStratagems";
            else if constexpr (std::is_same_v<T, action::SelectModelAndEnemy>) return "SelectModelAndEnemy";
            else if constexpr (std::is_same_v<T, action::SelectPrecisionGroup>) return "SelectPrecisionGroup";
            else if constexpr (std::is_same_v<T, action::ChooseAutomaticWounds>) return "ChooseAutomaticWounds";
            else if constexpr (std::is_same_v<T, action::SelectRandomAttackWeapons>) return "SelectRandomAttackWeapons";
            else if constexpr (std::is_same_v<T, action::SelectDeadlyDemise>) return "SelectDeadlyDemise";
            else if constexpr (std::is_same_v<T, action::StartScoutMove>) return "StartScoutMove";
            else if constexpr (std::is_same_v<T, action::SkipScoutMove>) return "SkipScoutMove";
            else if constexpr (std::is_same_v<T, action::StartAction>) return "StartAction";
            else if constexpr (std::is_same_v<T, action::Embark>) return "Embark";  // D-113
            else if constexpr (std::is_same_v<T, action::DeclineEmbark>) return "DeclineEmbark";
            else if constexpr (std::is_same_v<T, action::StartDisembark>) return "StartDisembark";
            else if constexpr (std::is_same_v<T, action::CancelDisembark>) return "CancelDisembark";
            else if constexpr (std::is_same_v<T, action::TakeToTheSkies>) return "TakeToTheSkies";      // D-115
            else if constexpr (std::is_same_v<T, action::GainMobile>) return "GainMobile";              // D-117
            else if constexpr (std::is_same_v<T, action::RemoveOperationMarker>) return "RemoveOperationMarker";  // D-122
            else if constexpr (std::is_same_v<T, action::SelectCardItems>) return "SelectCardItems";  // D-124
            else if constexpr (std::is_same_v<T, action::ChooseAttacker>) return "ChooseAttacker";    // D-128
            else if constexpr (std::is_same_v<T, action::ChooseSecondaryMissions>) return "ChooseSecondaryMissions";  // D-129
            else if constexpr (std::is_same_v<T, action::ResolveSecondary>) return "ResolveSecondary";  // D-129
            else if constexpr (std::is_same_v<T, action::StartSurgeMove>) return "StartSurgeMove";      // D-115
            else if constexpr (std::is_same_v<T, action::DeclineSurgeMove>) return "DeclineSurgeMove";  // D-115
            else if constexpr (std::is_same_v<T, action::UseRule>) return "UseRule";                    // D-149
            else if constexpr (std::is_same_v<T, action::ChooseRuleOption>) return "ChooseRuleOption";  // D-150
            else if constexpr (std::is_same_v<T, action::SelectRuleTargets>) return "SelectRuleTargets";  // D-150
            else if constexpr (std::is_same_v<T, action::HealWound>) return "HealWound";                  // D-151
            else if constexpr (std::is_same_v<T, action::ReturnModel>) return "ReturnModel";              // D-151
            else if constexpr (std::is_same_v<T, action::StopReturningModels>) return "StopReturningModels";  // D-151
            else if constexpr (std::is_same_v<T, action::Redeploy>) return "Redeploy";                        // D-152
            else if constexpr (std::is_same_v<T, action::PlaceMarker>) return "PlaceMarker";                  // D-175
            else if constexpr (std::is_same_v<T, action::DeclineRuleShooting>) return "DeclineRuleShooting";  // D-175
            else static_assert(sizeof(T) == 0, "unhandled action");
        },
        a);
}

std::string_view action_rule(const GameAction& a) {
    return std::visit(
        [](const auto& x) -> std::string_view {
            using T = std::decay_t<decltype(x)>;
            if constexpr (std::is_same_v<T, action::StartMove>) return "09.02";
            else if constexpr (std::is_same_v<T, action::ProposeModelMove>) return "03.01";
            else if constexpr (std::is_same_v<T, action::CommitUnitMove>) return "03.01";
            else if constexpr (std::is_same_v<T, action::ResetUnitMove>) return "03.01";
            else if constexpr (std::is_same_v<T, action::Shoot>) return "10.02";
            else if constexpr (std::is_same_v<T, action::EndShootStep>) return "10.02";
            else if constexpr (std::is_same_v<T, action::DeclareCharge>) return "11.02";
            else if constexpr (std::is_same_v<T, action::StartChargeMove>) return "11.04";
            else if constexpr (std::is_same_v<T, action::SkipChargeMove>) return "11.02";
            else if constexpr (std::is_same_v<T, action::EndChargeStep>) return "11.02";
            else if constexpr (std::is_same_v<T, action::StartPileIn>) return "12.03";
            else if constexpr (std::is_same_v<T, action::SkipPileIn>) return "12.06";
            else if constexpr (std::is_same_v<T, action::EndPileIns>) return "12.02";
            else if constexpr (std::is_same_v<T, action::SelectToFight>) return "12.04";
            else if constexpr (std::is_same_v<T, action::PassFight>) return "12.04";  // Appendix: Eligible to Fight, but Unable
            else if constexpr (std::is_same_v<T, action::Fight>) return "04.02";
            else if constexpr (std::is_same_v<T, action::StartConsolidation>) return "12.08";
            else if constexpr (std::is_same_v<T, action::EndConsolidations>) return "12.07";
            else if constexpr (std::is_same_v<T, action::RemoveModelForCoherency>) return "03.03";
            else if constexpr (std::is_same_v<T, action::SelectAttackBatch>) return "04.03";
            else if constexpr (std::is_same_v<T, action::DeclareAllocationOrder>) return "05.03";
            else if constexpr (std::is_same_v<T, action::OrderCasualties>) return "05.04";
            else if constexpr (std::is_same_v<T, action::RerollWoundRolls>) return "24.38";
            else if constexpr (std::is_same_v<T, action::DeployUnit>) return "03.02";
            else if constexpr (std::is_same_v<T, action::CannotSetUp>) return "D-081";
            else if constexpr (std::is_same_v<T, action::RetargetAttacks>) return "D-093";
            else if constexpr (std::is_same_v<T, action::RollDice>) return roll_rule(x.roll);  // D-095
            else if constexpr (std::is_same_v<T, action::UseStratagem>) return stratagem_rule(x.stratagem);  // D-096
            else if constexpr (std::is_same_v<T, action::DeclineStratagems>) return "15.01";  // D-096
            else if constexpr (std::is_same_v<T, action::SelectModelAndEnemy>) return "15.01";  // D-099 (15.05, 15.06)
            else if constexpr (std::is_same_v<T, action::SelectPrecisionGroup>) return "24.28";  // D-103
            else if constexpr (std::is_same_v<T, action::ChooseAutomaticWounds>) return "24.23";  // D-104
            else if constexpr (std::is_same_v<T, action::SelectRandomAttackWeapons>) return "04.01";  // D-104
            else if constexpr (std::is_same_v<T, action::SelectDeadlyDemise>) return "24.02";  // D-106 (24.08)
            else if constexpr (std::is_same_v<T, action::StartScoutMove>) return "24.32";  // D-108
            else if constexpr (std::is_same_v<T, action::SkipScoutMove>) return "24.31";   // D-108
            else if constexpr (std::is_same_v<T, action::StartAction>) return "16.01";     // D-110
            else if constexpr (std::is_same_v<T, action::Embark>) return "18.02";          // D-113
            else if constexpr (std::is_same_v<T, action::DeclineEmbark>) return "18.02";
            else if constexpr (std::is_same_v<T, action::StartDisembark>) return "18.04";
            else if constexpr (std::is_same_v<T, action::CancelDisembark>) return "03.02";
            else if constexpr (std::is_same_v<T, action::TakeToTheSkies>) return "21.03";  // D-115
            else if constexpr (std::is_same_v<T, action::GainMobile>) return "24.35";      // D-117
            else if constexpr (std::is_same_v<T, action::RemoveOperationMarker>) return "16.01";  // D-122
            else if constexpr (std::is_same_v<T, action::SelectCardItems>) return "D-124";
            else if constexpr (std::is_same_v<T, action::ChooseAttacker>) return "D-128";
            else if constexpr (std::is_same_v<T, action::ChooseSecondaryMissions> ||
                               std::is_same_v<T, action::ResolveSecondary>)
                return "D-129";
            else if constexpr (std::is_same_v<T, action::StartSurgeMove> || std::is_same_v<T, action::DeclineSurgeMove>)
                return "21.02";  // D-115
            else if constexpr (std::is_same_v<T, action::UseRule>) return "01.05.02";  // D-149: app 01.05.02 / 01.05.08
            else if constexpr (std::is_same_v<T, action::ChooseRuleOption> ||
                               std::is_same_v<T, action::SelectRuleTargets>)
                return "D-150";
            else if constexpr (std::is_same_v<T, action::HealWound>) return "02.02.04";  // D-151 (app)
            else if constexpr (std::is_same_v<T, action::ReturnModel> || std::is_same_v<T, action::StopReturningModels>)
                return "01.02.03";  // D-151 (app)
            else if constexpr (std::is_same_v<T, action::Redeploy>) return "03.02.03";  // D-152 (app)
            else if constexpr (std::is_same_v<T, action::PlaceMarker> ||
                               std::is_same_v<T, action::DeclineRuleShooting>)
                return "D-175";
            else static_assert(sizeof(T) == 0, "unhandled action");
        },
        a);
}

bool is_template(const GameAction& a) {
    if (const auto* c = std::get_if<action::OrderCasualties>(&a)) {
        return c->priority.empty();  // D-013: the priority is the open parameter
    }
    if (const auto* f = std::get_if<action::Fight>(&a)) {
        return f->declarations.empty();  // D-021: the declarations are the open parameter
    }
    if (const auto* s = std::get_if<action::Shoot>(&a)) {
        return s->shots.empty();  // D-016: the declarations are the open parameter
    }
    if (const auto* m = std::get_if<action::ProposeModelMove>(&a)) {
        return m->path.empty();  // D-004: the path is the open parameter
    }
    if (const auto* d = std::get_if<action::DeployUnit>(&a)) {
        return d->models.empty();  // D-081: every model's place is the open parameter
    }
    return false;
}

WH40K_DEFINE_VARIANT_COMPILED_ONCE(GameAction, GameActionVariant)

}  // namespace wh40k::core
