// JSON round-trips for every new M5 state field, action and event (CLAUDE.md: mandatory).

#include <gtest/gtest.h>

#include <variant>
#include <vector>

#include "core/data/load_error.hpp"
#include "core/dice/dice.hpp"
#include "core/engine/attack_flow.hpp"
#include "core/engine/engine.hpp"
#include "core/serialization/engine_json.hpp"
#include "core/serialization/json.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using wh40k::test::decider;
using wh40k::test::select;
using wh40k::test::shoot_step_state;

namespace {

template <typename T>
T round_trip(const T& value) {
    return Json::parse(Json(value).dump()).get<T>();
}

GameAction round_trip_action(const GameAction& a) {
    Json j;
    action::to_json(j, a);
    GameAction out;
    action::from_json(Json::parse(j.dump()), out);
    return out;
}

GameEvent round_trip_event(const GameEvent& e) {
    Json j;
    event::to_json(j, e);
    GameEvent out;
    event::from_json(Json::parse(j.dump()), out);
    return out;
}

}  // namespace

TEST(Serialization, EveryStageRoundTrips) {
    for (std::size_t i = 0; i < kStageCount; ++i) {
        FlowState f;
        f.stage = static_cast<Stage>(i);
        f.battle_round = 3;
        f.turn_in_round = 1;
        // M106 (D-108): the Resolve Pre-battle Abilities step's state is given exactly while the stage is PreBattle.
        if (f.stage == Stage::PreBattle) f.pre_battle = PreBattleStep{{UnitId{2}, UnitId{5}}, {1, 0}};
        EXPECT_EQ(round_trip(f), f) << stage_name(f.stage);
    }
    for (const Phase p : {Phase::None, Phase::Command, Phase::Movement, Phase::Shooting, Phase::Charge, Phase::Fight}) {
        EXPECT_EQ(round_trip(p), p);
    }
}

TEST(Serialization, EveryDecisionKindRoundTrips) {
    const std::vector<PendingDecision> all{
        {Side::A, decision::MoveUnits{}},
        {Side::A, decision::MoveModels{UnitId{1}}},
        {Side::B, decision::Shoot{}},
        {Side::A, decision::Charge{}},
        {Side::B, decision::SelectChargeTargets{UnitId{2}}},
        {Side::A, decision::PileIn{}},
        {Side::B, decision::OverrunPileIn{UnitId{2}}},
        {Side::A, decision::SelectUnitToFight{}},
        {Side::B, decision::DeclareMeleeAttacks{UnitId{2}}},
        {Side::A, decision::Consolidate{}},
        {Side::B, decision::ForcedFight{}},
        {Side::A, decision::RestoreCoherency{UnitId{1}}},
        {Side::A, decision::SelectAttackBatch{UnitId{1}}},
        {Side::B, decision::DeclareAllocationOrder{UnitId{2}}},
        {Side::B, decision::OrderCasualties{UnitId{2}}},
        {Side::B, decision::RerollWoundRolls{UnitId{2}}},  // M61 (24.38)
        {Side::B, decision::DeployUnits{}},                // M74 (D-081)
        {Side::A, decision::RetargetAttacks{UnitId{1}}},   // M92 (D-093)
        {Side::B, decision::RollDice{RollKind::Save, UnitId{2}}},  // M94 (D-095)
        {Side::B, decision::UseStratagems{WindowTiming::AfterRoll, UnitId{2}}},  // M95 (D-096)
        {Side::B, decision::SnapShoot{UnitId{2}}},                               // M96 (D-097)
        {Side::A, decision::SelectModelAndEnemy{Stratagem::Explosives, UnitId{1}}},  // M97 (D-099)
        {Side::B, decision::SelectPrecisionGroup{UnitId{2}, UnitId{1}}},              // M101 (D-103)
        {Side::A, decision::ChooseAutomaticWounds{UnitId{1}}},                         // M102 (D-104)
        {Side::B, decision::SelectDeadlyDemise{UnitId{2}}},                            // M104 (D-106)
        {Side::A, decision::PreBattleAbilities{}},                                     // M106 (D-108)
        {Side::B, decision::IngressMove{UnitId{5}}},                                   // M110 (D-112)
        {Side::A, decision::Embark{UnitId{3}}},                                        // M111 (D-113)
        {Side::A, decision::DisembarkSetUp{UnitId{2}}},
        {Side::A, decision::DisembarkedMove{UnitId{2}}},
        {Side::A, decision::EmergencyDisembark{UnitId{2}}},
        {Side::B, decision::TakeToTheSkies{UnitId{1}, MoveType::Charge}},              // M113 (D-115)
        {Side::B, decision::SurgeMove{UnitId{3}}},                                     // M113 (D-115)
        {Side::A, decision::GainMobile{UnitId{1}, MoveType::Advance}},                 // M115 (D-117)
        {Side::B, decision::RemoveOperationMarker{UnitId{4}, 2}},                      // M120 (D-122)
        {Side::A, decision::SelectCardItems{0, 1, UnitId{7}}},                         // M122 (D-124)
        {Side::B, decision::ChooseAttacker{}},                                         // M126 (D-128)
        {Side::A, decision::ChooseSecondaryMissions{}},                                // M127 (D-129)
        {Side::B, decision::ResolveSecondary{SecondaryStep::Achieve, "Test Kills"}},   // M127 (D-129)
        {Side::A, decision::ChooseRuleOption{3, 0, UnitId{2}, 2}},                     // M148 (D-150)
        {Side::B, decision::SelectRuleTargets{4, 0, std::nullopt, {UnitId{5}, UnitId{6}}, 1}},  // M148 (D-150)
        {Side::A, decision::HealWound{UnitId{2}, {ModelId{3}, ModelId{4}}}},                       // M149 (D-151)
        {Side::B, decision::ReturnModel{UnitId{2}, {ModelId{9}}, true, false}},                    // M149 (D-151)
        {Side::B, decision::Redeploy{3, {UnitId{1}, UnitId{2}}, 2, true}},                          // M150 (D-152)
        {Side::A, decision::SetUpByRule{19, UnitId{8}}},                                            // M168b (D-175)
        {Side::B, decision::PlaceMarker{21, UnitId{4}}},                                            // M168b (D-175)
        {Side::A, decision::RuleShoot{7, UnitId{6}, UnitId{3}}},                                    // M168b (D-175)
    };
    ASSERT_EQ(all.size(), std::variant_size_v<DecisionKind::Variant>);
    for (const auto& d : all) {
        EXPECT_EQ(round_trip(d), d) << describe(d);
    }
    // M94 (D-095): every roll kind, by its JSON name.
    // M97 (D-099): Explosives and CrushingImpact too. M102 (D-104): SustainedHits and MeleeAttacks.
    for (const RollKind r : {RollKind::Advance, RollKind::Charge, RollKind::BattleShock, RollKind::Hazard,
                             RollKind::RandomAttacks, RollKind::Hit, RollKind::Wound, RollKind::Save, RollKind::Damage,
                             RollKind::Explosives, RollKind::CrushingImpact, RollKind::SustainedHits,
                             RollKind::MeleeAttacks, RollKind::FeelNoPain, RollKind::DeadlyDemise,
                             RollKind::DeadlyDemiseWounds,      // M104 (D-106)
                             RollKind::Surge,                   // M113 (D-115)
                             RollKind::Mobile,                  // M115 (D-117)
                             RollKind::RollOff,                 // M126 (D-128)
                             RollKind::SecondaryDraw,           // M127 (D-129)
                             RollKind::Reroll,                  // M147 (D-149)
                             RollKind::RuleTest, RollKind::RuleMortalWounds, RollKind::RuleRoll,     // M148 (D-150)
                             RollKind::FightOnDeath}) {                                              // M151 (D-153)
        const PendingDecision d{Side::A, decision::RollDice{r, UnitId{3}}};
        EXPECT_EQ(round_trip(d), d) << describe(d);
        EXPECT_EQ(Json(d).at("roll").get<std::string>(), roll_kind_name(r));
        EXPECT_EQ(roll_kind_from_name(roll_kind_name(r)), r);
    }
    EXPECT_EQ(roll_kind_from_name("Sixes"), std::nullopt);
    // M95 (D-096): every window timing, by its JSON name (M96, D-097: EndOfPhase and AfterAttacks too; M97, D-099:
    // AfterChargeMove).
    for (const WindowTiming t : {WindowTiming::AfterRoll, WindowTiming::BeforeRoll, WindowTiming::EndOfPhase,
                                 WindowTiming::AfterAttacks, WindowTiming::AfterChargeMove}) {
        const PendingDecision d{Side::A, decision::UseStratagems{t, UnitId{3}}};
        EXPECT_EQ(round_trip(d), d) << describe(d);
        EXPECT_EQ(Json(d).at("timing").get<std::string>(), window_timing_name(t));
        EXPECT_EQ(window_timing_from_name(window_timing_name(t)), t);
    }
    EXPECT_EQ(window_timing_from_name("Whenever"), std::nullopt);
    // M96 (D-097): an end-of-phase window has no unit, and its decision no "unit" field.
    const PendingDecision no_unit{Side::B, decision::UseStratagems{WindowTiming::EndOfPhase, std::nullopt}};
    EXPECT_EQ(round_trip(no_unit), no_unit) << describe(no_unit);
    EXPECT_FALSE(Json(no_unit).contains("unit"));
    // M97 (D-099): the selection names its stratagem by its JSON name.
    const PendingDecision crush{Side::B, decision::SelectModelAndEnemy{Stratagem::CrushingImpact, UnitId{4}}};
    EXPECT_EQ(round_trip(crush), crush) << describe(crush);
    EXPECT_EQ(Json(crush).at("stratagem").get<std::string>(), "CrushingImpact");
    EXPECT_EQ(decision_rule(crush), "15.06");
}

TEST(Serialization, StateMidAttackRoundTrips) {
    GameState gs = shoot_step_state();
    ScriptedDice dice{3, 3, 3, 3, 3, 3, 1, 1, 1};
    begin_attacks(gs, dice, gs.units[0].id, AttackContext{AttackType::Shooting, true},
                  {select(gs, 0, 0, 0, 1, gs.units[1].id)});
    ASSERT_TRUE(gs.flow.attack.has_value());
    ASSERT_TRUE(gs.flow.attack->current.has_value());
    ASSERT_TRUE(gs.flow.activation.has_value());
    gs.units[0].phase_flags.selected_to_move = true;
    EXPECT_EQ(round_trip(gs), gs);
    EXPECT_EQ(round_trip(*gs.flow.attack), *gs.flow.attack);
    // Every stage of a batch: order and save rolls not yet made (null), then each one set.
    BatchInProgress& b = *gs.flow.attack->current;
    b.order.reset();
    b.save_rolls.reset();
    EXPECT_EQ(round_trip(gs), gs);
    b.order = std::vector<std::size_t>{0};
    EXPECT_EQ(round_trip(gs), gs);
    b.save_rolls = std::vector<int>{1, 6};
    EXPECT_EQ(round_trip(gs), gs);
}

TEST(Serialization, StateMidShootingRoundTrips) {
    GameState gs = shoot_step_state();
    action::Shoot shoot{gs.units[0].id, ShootingType::Normal, {}};
    for (const Model& m : gs.units[0].models) {
        shoot.shots.push_back(ShotDeclaration{m.id, 0, 1, gs.units[1].id});  // Saturation: 3 dice each
    }
    ScriptedDice dice{3, 3, 3, 3, 3, 3, 1, 1, 1, 1, 1, 1, 1, 1, 1,  // hits: 6
                      3, 3, 1, 1, 1, 1,                              // wounds: 2
                      1, 1};                                         // saves: both fail
    apply_action(gs, Side::A, shoot, dice);
    ASSERT_TRUE(gs.flow.attack.has_value());
    ASSERT_TRUE(gs.units[0].phase_flags.selected_to_shoot);
    gs.flow.attack->selections[0].hit_modifier = -1;  // exercise every field (10.06)
    EXPECT_EQ(round_trip(gs), gs);
}

TEST(Serialization, StateMidChargeRoundTrips) {
    GameState gs = wh40k::test::load_v1_scenario();
    start_game(gs);
    while (gs.flow.stage != Stage::Charge) apply_action(gs, decider(gs), legal_actions(gs, decider(gs)).front());
    ScriptedDice dice{6, 6};  // 12": the Termagants, exactly 12" away, can be charge targets
    apply_action(gs, Side::A, action::DeclareCharge{gs.units[0].id}, dice);
    ASSERT_TRUE(gs.flow.charge.has_value());
    EXPECT_EQ(round_trip(gs), gs);  // selecting charge targets
    apply_action(gs, Side::A, action::StartChargeMove{gs.units[0].id, {gs.units[1].id}});
    ASSERT_TRUE(gs.flow.move.has_value());
    ASSERT_EQ(gs.flow.move->targets.size(), 1u);
    gs.units[1].turn_flags.made_charge_move = true;  // exercise every field
    gs.units[1].turn_flags.fights_first = true;
    EXPECT_EQ(round_trip(gs), gs);
}

TEST(Serialization, StateMidFightRoundTrips) {
    GameState gs = wh40k::test::after_successful_charge();
    apply_action(gs, Side::A, action::EndChargeStep{});
    apply_action(gs, Side::A, action::EndPileIns{});
    ASSERT_TRUE(gs.flow.step_done[0]);
    EXPECT_EQ(round_trip(gs), gs);  // Side B's pile-in decision
    apply_action(gs, Side::B, action::StartPileIn{gs.units[1].id, {gs.units[0].id}});
    ASSERT_TRUE(gs.flow.move.has_value());
    EXPECT_EQ(round_trip(gs), gs);  // a pile-in move in progress
    apply_action(gs, Side::B, action::ResetUnitMove{});
    apply_action(gs, Side::B, action::EndPileIns{});
    apply_action(gs, Side::A, action::SelectToFight{gs.units[0].id, FightType::Normal});
    ASSERT_TRUE(gs.flow.fight.has_value());
    ASSERT_TRUE(gs.flow.fight_sequence.has_value());
    // Exercise every field.
    gs.flow.fight->overrun_pile_in_pending = true;
    gs.flow.fight->forced = true;
    gs.flow.fight_sequence->last_pass = Side::B;
    gs.flow.forced_fights = {gs.units[1].id};
    UnitPhaseFlags& f = gs.units[1].phase_flags;
    f.piled_in = f.selected_for_overrun = f.forced_to_fight = f.consolidated = true;
    MoveInProgress mv;
    mv.unit = gs.units[1].id;
    mv.type = MoveType::Consolidation;
    mv.consolidation_mode = ConsolidationMode::Engaging;
    mv.targets = {gs.units[0].id};
    gs.flow.move = mv;
    EXPECT_EQ(round_trip(gs), gs);
}

TEST(Serialization, StateMidMoveRoundTrips) {
    GameState gs = wh40k::test::load_v1_scenario();
    start_game(gs);
    apply_action(gs, Side::A, action::StartMove{gs.units[0].id, MoveType::Advance, std::nullopt});
    const ModelId m = gs.units[0].models[0].id;
    const Position start = gs.units[0].models[0].position;
    apply_action(gs, Side::A, action::ProposeModelMove{m, {Position{start.x, start.y + 20.0f, 0.0f}}});
    ASSERT_TRUE(gs.flow.move.has_value());
    ASSERT_TRUE(gs.units[0].phase_flags.advance_roll.has_value());
    gs.flow.move->mode = FallBackMode::OrderedRetreat;  // exercise every field
    gs.flow.move->pending_mortal_wounds = 2;
    gs.units[0].phase_flags.desperate_escape_hazards_made = true;
    EXPECT_EQ(round_trip(gs), gs);
}

TEST(Serialization, CommandPointsRoundTrip) {
    GameState gs = wh40k::test::load_v1_scenario();
    gs.command_points = {3, 1};
    EXPECT_EQ(round_trip(gs), gs);
}

TEST(Serialization, GameResultWithAndWithoutWinner) {
    const GameResult win{Side::A, "D-007: Side B has no models on the battlefield; Side A wins"};
    const GameResult draw{std::nullopt, "D-007: draw"};
    EXPECT_EQ(round_trip(win), win);
    EXPECT_EQ(round_trip(draw), draw);
    GameState gs = wh40k::test::load_v1_scenario();
    gs.result = win;
    EXPECT_EQ(round_trip(gs), gs);
}

TEST(Serialization, EveryActionKindRoundTrips) {
    const std::vector<GameAction> all{
        action::StartMove{UnitId{1}, MoveType::FallBack, FallBackMode::DesperateEscape},
        action::ProposeModelMove{ModelId{3}, {Position{10.5f, 20.25f, 0.0f}, Position{30.0f, 40.0f, 0.0f}}},
        action::CommitUnitMove{},
        action::ResetUnitMove{},
        action::Shoot{UnitId{1}, ShootingType::CloseQuarters,
                      {ShotDeclaration{ModelId{3}, 1, 0, UnitId{2}}, ShotDeclaration{ModelId{4}, 0, 1, UnitId{2}}}},
        action::EndShootStep{},
        action::DeclareCharge{UnitId{1}},
        action::StartChargeMove{UnitId{1}, {UnitId{2}, UnitId{3}}},
        action::SkipChargeMove{UnitId{1}},
        action::EndChargeStep{},
        action::StartPileIn{UnitId{1}, {UnitId{2}}},
        action::SkipPileIn{UnitId{1}},
        action::EndPileIns{},
        action::SelectToFight{UnitId{2}, FightType::Overrun},
        action::PassFight{},
        action::Fight{UnitId{1}, {MeleeDeclaration{ModelId{3}, 2, 0, {MeleeTarget{UnitId{2}, 2}, MeleeTarget{UnitId{4}, 1}}}}},
        action::StartConsolidation{UnitId{1}, {UnitId{2}, UnitId{4}}},
        action::EndConsolidations{},
        action::RemoveModelForCoherency{UnitId{1}, ModelId{3}},
        action::SelectAttackBatch{3},
        action::DeclareAllocationOrder{UnitId{2}, {1, 0}},
        action::OrderCasualties{UnitId{2}, {ModelId{9}, ModelId{6}}},
        action::RerollWoundRolls{{2, 0}},  // M61 (24.38)
        action::DeployUnit{UnitId{3},
                           {ModelPlacement{ModelId{7}, Position{10.5f, 20.25f, 0.0f}, 0.0f},
                            ModelPlacement{ModelId{8}, Position{40.0f, 20.25f, 0.0f}, 30.0f}}},  // M74 (D-081)
        action::CannotSetUp{UnitId{4}},                                                          // M74 (D-081)
        action::RetargetAttacks{{AttackRetarget{1, UnitId{4}}, AttackRetarget{3, UnitId{5}}}},     // M92 (D-093)
        action::RollDice{RollKind::Damage, UnitId{1}},                                            // M94 (D-095)
        action::UseStratagem{Stratagem::CommandReroll, UnitId{2}, std::size_t{3}},                // M95 (D-096)
        action::DeclineStratagems{},                                                              // M95 (D-096)
        action::SelectModelAndEnemy{ModelId{4}, UnitId{7}},                                       // M97 (D-099)
        action::SelectPrecisionGroup{ModelId{4}},                                                 // M101 (D-103)
        action::ChooseAutomaticWounds{UnitId{1}, 2},                                              // M102 (D-104)
        action::SelectRandomAttackWeapons{UnitId{1}, {MeleeWeaponChoice{ModelId{3}, 2, 0}}},      // M102 (D-104)
        action::SelectDeadlyDemise{1},                                                            // M104 (D-106)
        action::StartScoutMove{UnitId{7}},                                                        // M106 (D-108)
        action::SkipScoutMove{UnitId{8}},                                                         // M106 (D-108)
        action::StartAction{UnitId{1}, 2},                                                        // M108 (D-110)
        action::Embark{UnitId{3}, UnitId{1}},                                                     // M111 (D-113)
        action::DeclineEmbark{UnitId{3}},                                                         // M111 (D-113)
        action::StartDisembark{UnitId{2}, DisembarkMode::Combat},                                 // M111 (D-113)
        action::CancelDisembark{UnitId{2}},                                                       // M111 (D-113)
        action::TakeToTheSkies{UnitId{1}, true},                                                  // M113 (D-115)
        action::StartSurgeMove{UnitId{3}, UnitId{2}},                                             // M113 (D-115)
        action::DeclineSurgeMove{UnitId{3}},                                                      // M113 (D-115)
        action::GainMobile{UnitId{1}, true},                                                      // M115 (D-117)
        action::RemoveOperationMarker{UnitId{2}, 1},                                              // M120 (D-122)
        action::SelectCardItems{1, 0, UnitId{3}, {2, 5, 9}},                                      // M122 (D-124)
        action::ChooseAttacker{Side::B},                                                          // M126 (D-128)
        action::ChooseSecondaryMissions{SecondaryMode::Fixed, {"Test Kills", "Test Hold"}},       // M127 (D-129)
        action::ResolveSecondary{SecondaryStep::Discard, std::nullopt},                           // M127 (D-129)
        action::UseRule{2, 1, 0, {0, 3}},                                                         // M147 (D-149)
        action::ChooseRuleOption{1},                                                              // M148 (D-150)
        action::SelectRuleTargets{{UnitId{3}, UnitId{5}}},                                        // M148 (D-150)
        action::HealWound{ModelId{4}},                                                            // M149 (D-151)
        action::ReturnModel{ModelId{9}, Position{120.0f, 80.5f, 0.0f}, 30.0f},                    // M149 (D-151)
        action::StopReturningModels{},                                                            // M149 (D-151)
        action::Redeploy{UnitId{7}, true},                                                        // M150 (D-152)
        action::PlaceMarker{Position{300.5f, 120.0f, 0.0f}},                                      // M168b (D-175)
        action::DeclineRuleShooting{UnitId{6}},                                                   // M168b (D-175)
    };
    ASSERT_EQ(all.size(), std::variant_size_v<GameAction::Variant>);
    for (const auto& a : all) {
        EXPECT_EQ(round_trip_action(a), a) << action_name(a);
    }
    EXPECT_EQ(round_trip_action(action::StartMove{UnitId{1}, MoveType::Advance, std::nullopt}),
              GameAction{(action::StartMove{UnitId{1}, MoveType::Advance, std::nullopt})});
    // M168b (D-175, Codex review section 16): a spared Desperate Escape's crossing models and a surge move towards an
    // objective marker are kept, and omitted when unset.
    const action::StartMove spared{UnitId{1}, MoveType::FallBack, FallBackMode::DesperateEscape, {ModelId{4}, ModelId{6}}};
    EXPECT_EQ(round_trip_action(spared), GameAction{spared});
    Json plain_move;
    action::to_json(plain_move, GameAction{(action::StartMove{UnitId{1}, MoveType::Advance, std::nullopt})});
    EXPECT_FALSE(plain_move.contains("crossing"));
    const action::StartSurgeMove toward{UnitId{3}, UnitId{2}, std::size_t{1}};
    EXPECT_EQ(round_trip_action(toward), GameAction{toward});
    Json plain_surge;
    action::to_json(plain_surge, GameAction{(action::StartSurgeMove{UnitId{3}, UnitId{2}})});
    EXPECT_FALSE(plain_surge.contains("objective"));
    // M5 replays wrote StartMove without a fall_back_mode field: still readable.
    GameAction old_form;
    action::from_json(Json::parse(R"({"kind":"StartMove","unit":1,"move_type":"RemainStationary"})"), old_form);
    EXPECT_EQ(old_form, GameAction{(action::StartMove{UnitId{1}, MoveType::RemainStationary, std::nullopt})});
    EXPECT_EQ(round_trip_action(action::OrderCasualties{UnitId{2}, {}}),
              GameAction{(action::OrderCasualties{UnitId{2}, {}})});  // a template
    EXPECT_EQ(round_trip_action(action::Shoot{UnitId{1}, ShootingType::Assault, {}}),
              GameAction{(action::Shoot{UnitId{1}, ShootingType::Assault, {}})});  // a template (D-016)
    // M95 (D-096): the die is omitted when absent (a charge roll, Insane Bravery); every stratagem by its JSON name.
    const GameAction whole{action::UseStratagem{Stratagem::InsaneBravery, UnitId{2}, std::nullopt}};
    EXPECT_EQ(round_trip_action(whole), whole);
    Json j;
    action::to_json(j, whole);
    EXPECT_FALSE(j.contains("die"));
    EXPECT_EQ(j.at("stratagem").get<std::string>(), "InsaneBravery");
    for (const Stratagem s : kAllStratagems) {  // M97 (D-099): every implemented stratagem
        EXPECT_EQ(stratagem_from_key(stratagem_key(s)), s);
    }
    EXPECT_EQ(stratagem_key(Stratagem::Explosives), "Explosives");
    EXPECT_EQ(stratagem_key(Stratagem::CrushingImpact), "CrushingImpact");
    EXPECT_EQ(round_trip_action(action::UseStratagem{Stratagem::Explosives, UnitId{1}, std::nullopt}),
              GameAction{(action::UseStratagem{Stratagem::Explosives, UnitId{1}, std::nullopt})});
    EXPECT_EQ(stratagem_key(Stratagem::RapidIngress), "RapidIngress");  // M110 (D-112)
    EXPECT_EQ(stratagem_key(Stratagem::EpicChallenge), "EpicChallenge");  // M112 (D-114)
    EXPECT_EQ(stratagem_key(Stratagem::Smokescreen), "Smokescreen");
    EXPECT_EQ(stratagem_from_key("GrenadesOfTheFuture"), std::nullopt);
}

TEST(Serialization, EveryEventKindRoundTrips) {
    HitRolls hits;
    hits.rolls = {HitRoll{std::nullopt, std::nullopt, HitOutcome::AutoHit}, HitRoll{6, 7, HitOutcome::CriticalHit}};
    WoundRolls wounds;
    wounds.required = 3;
    wounds.rolls = {WoundRoll{2, 2, WoundOutcome::Fail}, WoundRoll{6, 6, WoundOutcome::CriticalWound}};
    InflictDamageResult damage;
    damage.steps = {SaveStep{0, SaveCheck{1, 1, false, SaveOutcome::InflictsDamage}, DamageResult{ModelId{7}, 2, 1, true}},
                    SaveStep{std::nullopt, std::nullopt, std::nullopt}};
    damage.models_destroyed = 1;
    damage.attacks_lost = 1;
    AttackBatch batch;
    batch.target = UnitId{2};
    batch.profile.skill = 3;
    batch.profile.strength = 5;
    batch.profile.damage = DiceExpr::fixed(1);
    batch.profile.attack_time_abilities = {ability::Unknown{"Conversion"}};
    batch.selections = {0, 2};
    batch.attack_dice = 7;
    const AllocationGroup group{{ModelId{7}, ModelId{8}}, false, 1, 5, std::nullopt};
    WeaponSelection selection;
    selection.attacker = ModelId{3};
    selection.weapon_index = 1;
    selection.profile_index = 1;
    selection.target = UnitId{2};
    selection.target_within_half_range = true;
    selection.target_models_at_selection = 10;
    selection.hit_modifier = -1;  // 10.06 MONSTER/VEHICLE penalty

    const std::vector<GameEvent> all{
        event::BattleRoundStarted{2},
        event::BattleRoundEnded{2},
        event::TurnStarted{2, Side::B},
        event::TurnEnded{2, Side::B},
        event::PhaseStarted{Phase::Shooting, Side::A},
        event::PhaseEnded{Phase::Fight, Side::B},
        event::UnitRemainedStationary{UnitId{1}},
        event::MoveStarted{UnitId{1}, MoveType::FallBack, FallBackMode::OrderedRetreat},
        event::AdvanceRolled{UnitId{1}, 4, true},
        event::HazardRollsMade{UnitId{1}, HazardRolls{{1, 5}, 1, 1}},
        event::MortalWoundsInflicted{UnitId{1}, MortalWoundsResult{{DamageResult{ModelId{2}, 1, 1, false}}, 0, 0}},
        event::ModelMoveProposed{UnitId{1}, ModelId{2}, {Position{1.0f, 2.0f, 0.0f}, Position{3.0f, 4.0f, 0.0f}},
                                 2.5f},
        event::UnitMoveCommitted{UnitId{1}, MoveType::Advance},
        event::UnitMoveReverted{UnitId{1}, {"03.03: model 2 is more than 2\" from every other model in unit 1"}},
        event::BattleShockRolled{UnitId{1}, BattleShockRoll{LeadershipRoll{TwoD6{{1, 2}}, 6, false}, true}},
        event::ShootingStarted{UnitId{1}, ShootingType::Normal, {selection}},
        event::ChargeDeclared{UnitId{1}},
        event::ChargeRolled{UnitId{1}, TwoD6{{4, 5}}, {UnitId{2}, UnitId{3}}},
        event::ChargeTargetsSelected{UnitId{1}, {UnitId{2}}},
        event::ChargeResolved{UnitId{1}, true, ""},
        event::PileInStarted{UnitId{1}, {UnitId{2}}},
        event::UnitSelectedToFight{UnitId{2}, FightType::Overrun, true},
        event::FightPassed{Side::B},
        event::MeleeAttacksDeclared{UnitId{1}, {selection}},
        event::FightStepEnded{"Appendix: both players passed in succession"},
        event::ConsolidationStarted{UnitId{1}, ConsolidationMode::Engaging, {UnitId{2}}},
        event::UnitsForcedToFight{{UnitId{2}, UnitId{4}}},
        event::CommandPointGained{Side::B, 3},
        event::BattleShockEnded{UnitId{2}},
        event::ModelRemovedForCoherency{UnitId{1}, ModelId{3}},
        event::AttackBatchesGathered{UnitId{1}, {batch}},
        event::AttackBatchSelected{UnitId{1}, 0, UnitId{2}, 7},
        event::HitRollsMade{0, hits},
        event::WoundRollsMade{0, wounds},
        event::AllocationOrderDeclared{UnitId{2}, {group}},
        event::SaveRollsMade{UnitId{2}, {1, 6}},
        event::SavesResolved{UnitId{2}, damage},
        event::ModelDestroyed{UnitId{2}, ModelId{7}},
        event::UnitDestroyed{UnitId{2}},
        event::AttacksLost{UnitId{2}, 1, 2},
        event::GameOver{Side::A, "D-007: Side B has no models on the battlefield; Side A wins"},
        event::WoundRollsRerolled{0, {WoundReroll{0, wounds.rolls[0], WoundRoll{5, 5, WoundOutcome::Wound}}}, wounds},  // M61
        event::AttackDiceRolled{0,
                                {AttackDiceRoll{1, ModelId{3}, DiceExpr{1, 6, 3}, CharacteristicRoll{{4}, 7}, 2}},
                                9},  // M62 (D-069)
        event::DeploymentStarted{Side::B},          // M74 (D-081)
        event::UnitSetUp{UnitId{3}, Side::A},       // M74
        event::UnitNotSetUp{UnitId{4}, Side::B},    // M74
        event::ObjectiveControlChanged{1, "A home", Side::A, {3, 1}},  // M86 (14.02)
        event::VictoryPointsScored{Side::B, 2, "B home", 2, 7},         // M86 (D-084)
        event::AttacksRetargeted{UnitId{1}, {AttackRetarget{0, UnitId{4}}}, {selection}, 2, {batch}},  // M92 (D-093)
        event::DamageRolled{UnitId{1}, UnitId{2}, ModelId{7}, DiceExpr{1, 6, 1}, CharacteristicRoll{{4}, 5}},  // M95
        event::StratagemUsed{Side::B, Stratagem::CommandReroll, UnitId{2}, 1, 2},                             // M95
        event::DiceRerolled{RollKind::Save, UnitId{2}, std::size_t{1}, {1, 2}, {1, 6},
                            event::SaveRollsMade{UnitId{2}, {1, 6}}},                                          // M95
        event::BattleShockPassedAutomatically{UnitId{2}},                                                     // M95
        event::ModelAndEnemySelected{Stratagem::Explosives, UnitId{1}, ModelId{3}, UnitId{2}},                // M97
        event::StratagemDiceRolled{Stratagem::CrushingImpact, UnitId{4}, ModelId{40}, UnitId{1},
                                   {1, 5, 6, 3, 1, 2, 5, 4, 6, 1}, 4, 3},                                      // M97
        event::DevastatingWoundsInflicted{
            UnitId{1}, UnitId{2},
            DevastatingWoundsResult{{DevastatingStep{DamageResult{ModelId{7}, 3, 2, true}, CharacteristicRoll{{2}, 3}},
                                     DevastatingStep{DamageResult{ModelId{8}, 2, 2, false}, std::nullopt}},
                                    1, 1}},                                                                     // M99
        event::PrecisionGroupSelected{UnitId{1}, UnitId{2}, ModelId{7}},                                       // M101
        event::SustainedHitsRolled{0, DiceExpr{1, 3, 0}, {CharacteristicRoll{{6}, 3}}, 3},                      // M102
        event::AutomaticWoundsChosen{UnitId{1}, 0, 1, 2},                                                      // M102
        event::MeleeAttacksRolled{UnitId{1}, {MeleeRandomAttacks{MeleeWeaponChoice{ModelId{3}, 2, 0}, DiceExpr{1, 6, 2},
                                                                 CharacteristicRoll{{4}, 6}}}},                // M102
        event::FeelNoPainRolled{UnitId{1}, ModelId{3}, 5, {5, 2}},                                             // M104
        event::DeadlyDemiseRolled{UnitId{2}, ModelId{7}, 6, {UnitId{1}}},                                      // M104
        event::DeadlyDemiseSelected{UnitId{2}, ModelId{7}, DiceExpr{1, 3, 0}},                                 // M104
        event::DeadlyDemiseWoundsRolled{UnitId{2}, ModelId{7}, DiceExpr{1, 6, 0}, {UnitId{1}},
                                        {CharacteristicRoll{{4}, 4}}},                                         // M104
        event::DeadlyDemiseNotResolved{UnitId{2}, ModelId{7}, {}},                                             // M104
        event::UnreadableAbility{UnitId{2}, "Deadly Demise", "24.08"},                                         // M104
        event::PreBattleStarted{Side::B},                                                                      // M106
        event::ScoutMoveSkipped{UnitId{7}, Side::B},                                                           // M106
        event::AttachedPartDestroyed{UnitId{3}, "Chaos Lord", false},                                          // M107
        event::ActionStarted{UnitId{1}, 0, "Test Beacon"},                                                     // M108
        event::ActionCompleted{UnitId{1}, 0, "Test Beacon"},                                                   // M108
        event::ActionNotCompleted{UnitId{1}, 0, "Test Beacon", "16.01: unit 1 made a move (Normal)"},          // M108
        event::ObjectiveSecured{0, "South", Side::A, UnitId{1}, 0, "Test Hold"},                               // M109
        event::SecuredObjectiveLost{0, "South", Side::A, {0, 2}},                                               // M109
        event::UnitArrived{UnitId{3}, Side::A, true},                                                          // M110
        event::ScoutsSetUp{UnitId{6}, Side::B},                                                                // M110
        event::ReservesDestroyed{UnitId{5}, Side::B},                                                          // M110
        event::UnitEmbarked{UnitId{3}, UnitId{1}, Side::A},                                                    // M111
        event::DisembarkStarted{UnitId{2}, UnitId{1}, DisembarkMode::Combat},                                  // M111
        event::UnitDisembarked{UnitId{2}, UnitId{1}, DisembarkMode::Emergency, Side::A, {ModelId{4}}, true},   // M111
        event::DisembarkCancelled{UnitId{2}, UnitId{1}},                                                       // M111
        event::FiringDeckWeapons{UnitId{1}, {ModelId{2}}, {"Bolt Rifle"}, 2, {UnitId{2}}},                     // M111
        event::EpicChallengeAccepted{UnitId{1}, ModelId{11}},                                                  // M112
        event::SmokescreenDeployed{UnitId{2}},                                                                 // M112
        event::TakeToTheSkiesDeclared{UnitId{1}, MoveType::Advance, true, true},                               // M113
        event::SurgeMoveTriggered{UnitId{3}, 0, "Test Surge", UnitId{2}},                                      // M113
        event::SurgeMoveNotAllowed{UnitId{3}, "21.02: unit 3 is battle-shocked and cannot make a surge move"},  // M113
        event::SurgeMoveDeclined{UnitId{3}},                                                                   // M113
        event::SurgeMoveStarted{UnitId{3}, UnitId{2}},                                                         // M113
        event::SurgeRolled{UnitId{3}, "D6+2", {4}, 6, false},                                                  // M113
        event::AircraftPlacedInReserves{UnitId{1}, Side::A},                                                   // M114
        event::MobileDeclared{UnitId{1}, MoveType::Normal, true},                                              // M115
        event::MobileRolled{UnitId{1}, 1, true},                                                               // M115
        event::TagAdded{MissionTag{"guarding", unit_subject(UnitId{2}), Side::A, TagLifetime::StartOfOwnersNextTurn, 3,
                                   objective_subject(1)}},                                                     // M119
        event::TagRemoved{MissionTag{"trapped", area_subject(4), Side::B, TagLifetime::Battle, 2, std::nullopt},
                          true},                                                                               // M119
        event::OperationMarkerPlaced{OperationMarker{Side::B, objective_subject(2), 1}},                       // M119
        event::OperationMarkerRemoved{OperationMarker{Side::A, area_subject(0), 4}},                           // M119
        event::MissionVpScored{Side::B, 1, "Battlefield Dominance", 1, 0, 2, 6, 1, 13},                        // M121
        event::CardItemsSelected{Side::A, 0, "Punishment", 0, std::nullopt, {4, 7}},                          // M122
        event::RollOffRolled{RollOffPurpose::FirstTurn, Side::B, 5},                                           // M126
        event::RollOffResolved{RollOffPurpose::Roles, {3, 3}, std::nullopt},                                   // M126
        event::AttackerChosen{Side::A, Side::B},                                                               // M126
        event::SecondaryMissionsChosen{Side::B},                                                               // M127
        event::SecondaryMissionsRevealed{{SecondaryMode::Tactical, SecondaryMode::Fixed},                      // M127
                                         {std::vector<std::string>{}, std::vector<std::string>{"A", "B"}}},
        event::SecondaryMissionDrawn{Side::A, "Test Hold"},                                                    // M127
        event::SecondaryMissionDiscarded{Side::A, "Test Pair", SecondaryDiscard::Swap, 2},                     // M127
        event::SecondaryMissionAchieved{Side::B, "Test Kills", 5},                                             // M127
        event::RollChangedByRule{RollKind::Wound, UnitId{1}, {"Veterans of the Long War"}, {0, 2}, {1, 4, 1}, {5, 4, 3},
                                 std::nullopt, event::WoundRollsMade{0, WoundRolls{3, {}}}},                   // M147
        event::RuleUsed{"Dark Pacts", Side::A, UnitId{3}},                                                     // M148
        event::RuleOptionChosen{"Dark Pacts", Side::A, UnitId{3}, 1, "[SUSTAINED HITS 1]"},                    // M148
        event::RuleUnitsSelected{"Focus of Hatred", Side::A, "focus", {UnitId{7}}},                            // M148
        event::RuleTestTaken{"Shadow in the Warp", UnitId{2}, true,
                             LeadershipRoll{TwoD6{{3, 2}}, 7, false, 1, -1}, true},                            // M148
        event::RuleDiceRolled{"Eye of Abaddon", Side::A, std::nullopt, {5}, 0, 4, true},                       // M148
        event::ModelHealed{"INFERNAL VIGOUR", UnitId{2}, ModelId{3}, 4},                                       // M149
        event::ModelReturned{"ENDLESS SWARM", UnitId{2}, ModelId{9}, Position{120.0f, 80.5f, 0.0f}, 0.0f, 1, false},  // M149
        event::UnitRedeployed{UnitId{7}, Side::B, true, false},                                                // M150
        event::FightOnDeathRolled{"DEATH FRENZY", UnitId{3}, ModelId{12}, 5, 4, true},                         // M151
        event::FightingDeadRemoved{UnitId{3}, ModelId{12}},                                                    // M151
        event::UnitPlacedInReserves{UnitId{4}, Side::A, "WARP PORTALS"},                                       // M160
        event::UnitAddedToArmy{"Seed Spore Mines", UnitId{9}, Side::A, false},                                 // M168b
        event::UnitSetUpByRule{"SCREAMING DESCENT", UnitId{4}, Side::B},                                       // M168b
        event::MarkerChanged{"Surprise Assault", Side::A, "Tunnel Marker", Position{300.5f, 120.0f, 0.0f}, true,
                             UnitId{3}},                                                                       // M168b
        event::ModelAdded{"Split", UnitId{5}, ModelId{40}, "Blue Horror", Position{210.0f, 95.5f, 0.0f}},      // M168b
        event::ModelSetBackUp{"Chirurgeon", UnitId{2}, ModelId{7}, 4, 2, true, Position{90.0f, 60.0f, 0.0f}},  // M168b
        event::DatasheetChanged{"Horrors are Pink", UnitId{5}, "Pink Horrors", "Blue Horrors"},                // M168b
        event::ArrivalDenied{"Psychostatic Disruption (Aura)", UnitId{6}, Side::B},                            // M168b
        event::AttacksDropped{"Formless Horror", UnitId{3}, UnitId{8}},                                        // M168b
        event::AbilitiesCopied{"Soul Link", UnitId{2}, ModelId{4}, ModelId{11}, false},                        // M168b
        event::LeaderAttached{"Falsehood", UnitId{12}, UnitId{2}},                                             // M168b
        event::DoctrineActive{"Combat Doctrines", Side::A, UnitId{3}, "assault", true},                       // M173
        event::ObjectiveStateChanged{"MORTIS SNARES", Side::B, 2, "North", "snared", true},                    // M174
        event::ChargeTargetsCleared{"Combat Embarkation", UnitId{7}, Side::B},                                 // M181b
        event::OrderIssued{"Voice of Command", Side::A, UnitId{2}, ModelId{6}, "Take Aim!", {UnitId{1}, UnitId{3}},
                           false},                                                                            // M202
        event::OrderEnded{Side::A, UnitId{1}, "Move! Move! Move!", true},                                      // M202
    };
    ASSERT_EQ(all.size(), std::variant_size_v<GameEvent::Variant>);
    for (const auto& e : all) {
        EXPECT_EQ(round_trip_event(e), e) << event_name(e);
        Json j;
        event::to_json(j, e);
        EXPECT_EQ(j.at("rule").get<std::string>(), std::string(event_rule(e)));
    }
    EXPECT_EQ(round_trip_event(event::GameOver{std::nullopt, "draw"}), GameEvent{(event::GameOver{std::nullopt, "draw"})});
    // M147 (D-149): a roll change's set form (one entry per kind above, so the second form is checked here; M148 moved it
    // out of the list, whose size is the variant's).
    const event::RollChangedByRule set{RollKind::Hit, UnitId{1}, {"Sure Shot"}, {1}, {2, 2}, {2, 6}, 6,
                                       event::SaveRollsMade{UnitId{2}, {2, 6}}};
    EXPECT_EQ(round_trip_event(set), GameEvent{set});
    const event::ChargeResolved failed{UnitId{1}, false, "11.02: unit 1 does not make a charge move; the charge fails"};
    EXPECT_EQ(round_trip_event(failed), GameEvent{failed});
    // M97 (D-099): the two effect events cite their stratagem's rule.
    EXPECT_EQ(event_rule(event::ModelAndEnemySelected{Stratagem::CrushingImpact, UnitId{4}, ModelId{40}, UnitId{1}}),
              "15.06");
    EXPECT_EQ(event_rule(event::StratagemDiceRolled{Stratagem::Explosives, UnitId{1}, ModelId{3}, UnitId{2}, {4}, 1, 0}),
              "15.05");
}

TEST(Serialization, UnknownKindsAreDataErrors) {
    const Json bad_action = Json::parse(R"({"kind": "Teleport"})");
    const Json bad_event = Json::parse(R"({"kind": "Earthquake"})");
    const Json bad_decision = Json::parse(R"({"side": "A", "kind": "Dance"})");
    GameAction a;
    EXPECT_THROW(action::from_json(bad_action, a), DataError);
    GameEvent e;
    EXPECT_THROW(event::from_json(bad_event, e), DataError);
    EXPECT_THROW((void)bad_decision.get<PendingDecision>(), DataError);
    EXPECT_THROW((void)Json("NotAStage").get<Stage>(), DataError);
}
