// M113 (D-115): 21 Flying and Surging in 2D, and 24.17 Hover.
// - 21.03: a FLYING unit selected to make a normal, advance or fall-back move, or that declares a charge, first declares
//   whether it takes to the skies (decision::TakeToTheSkies, before its roll: FAQ Q57); if it does, the move's maximum
//   distance is 2" less (24.17 Hover: not), and each FLY model passes every model and terrain feature (still not ending
//   on one).
// - 21.01 / 21.02: a rule that allows a surge move is data (GameState::surge_rules); once an enemy unit's shooting is
//   resolved, each unit it triggered is offered a surge move (decision::SurgeMove) at the closest enemy unit, its distance
//   rolled (RollKind::Surge), each moved model ending closer to the surge target, the unit engaged with no other.
// No datasheet in data/units/ has FLY, Hover or a surge ability, so the fixture (tests/data/scenarios/m113_flying_44x30.json)
// uses a test-only stand-in (tests/data/units/m113_stand_in_fly.json, a MOUNTED FLY squad) and a test-only surge rule
// ("Test Surge": ENDLESS MULTITUDE units, a model destroyed, D6"). Units: 1 the stand-in jetbikes and 2 Legionaries
// (Side A); 3 Termagants and 4 a Hive Tyrant (Side B). A dense wall 5" tall stands at y 12.75"-13.25", x 3"-19".

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "core/data/datasheet.hpp"
#include "core/data/load_error.hpp"
#include "core/data/scenario_loader.hpp"
#include "core/engine/engine.hpp"
#include "core/engine/movement.hpp"
#include "core/engine/replay.hpp"
#include "core/geometry/distance.hpp"
#include "core/model/keywords.hpp"
#include "core/rules/core_abilities.hpp"
#include "core/rules/flying.hpp"
#include "core/rules/shooting.hpp"
#include "core/rules/surging.hpp"
#include "core/serialization/engine_json.hpp"
#include "core/serialization/json.hpp"
#include "core/state/queries.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using wh40k::test::answer_casualties;
using wh40k::test::at;
using wh40k::test::decider;
using wh40k::test::events_of;
using wh40k::test::in;
using wh40k::test::is_rule_cited;
using wh40k::test::neutral_action;
using wh40k::test::play_neutral_until;
using wh40k::test::rejection;
using wh40k::test::repo_root;
using Json = nlohmann::json;

namespace {

constexpr const char* kFixture = "tests/data/scenarios/m113_flying_44x30.json";
constexpr UnitId kJets{1};    // the stand-in FLY jetbikes (Side A)
constexpr UnitId kLegion{2};  // Legionaries (Side A)
constexpr UnitId kGants{3};   // Termagants, with the test-only surge rule (Side B)
constexpr UnitId kTyrant{4};  // a Hive Tyrant, a MONSTER (Side B)

GameState fixture() { return load_scenario(repo_root() / kFixture, repo_root()); }

bool has(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }
bool any_has(const std::vector<std::string>& texts, const std::string& part) {
    return std::any_of(texts.begin(), texts.end(), [&](const std::string& t) { return has(t, part); });
}

// Places a unit's models in rows of `per_row` from (x0, y0), `dx` apart, each next row `dy` further (inches).
void line_up(GameState& gs, UnitId unit, float x0, float y0, float dx, std::size_t per_row, float dy) {
    Unit& u = *gs.find_unit(unit);
    for (std::size_t i = 0; i < u.models.size(); ++i) {
        u.models[i].position = at(x0 + dx * static_cast<float>(i % per_row), y0 + dy * static_cast<float>(i / per_row));
    }
}

// The flying layout: the jetbikes south of the wall at x 9", 11", 13"; everything else far away.
GameState flying_layout() {
    GameState gs = fixture();
    line_up(gs, kJets, 9.0f, 6.0f, 2.0f, 3, 0.0f);
    line_up(gs, kLegion, 28.0f, 2.0f, 1.4f, 5, 1.4f);
    line_up(gs, kGants, 27.0f, 26.0f, 1.3f, 5, 1.3f);
    gs.find_unit(kTyrant)->models[0].position = at(11.0f, 26.0f);
    return gs;
}

// Started, at Side A's Move Units step.
GameState at_move_units(GameState gs) {
    start_game(gs);
    play_neutral_until(gs, [](const GameState& s) {
        return s.pending && std::holds_alternative<decision::MoveUnits>(s.pending->kind);
    });
    return gs;
}

// Side A's Charge step (every unit stationary, nothing shot).
GameState at_charge_step(GameState gs) {
    gs = at_move_units(std::move(gs));
    play_neutral_until(gs, [](const GameState& s) {
        return s.pending && std::holds_alternative<decision::Charge>(s.pending->kind);
    });
    return gs;
}

std::vector<GameEvent> act(GameState& gs, const GameAction& a, std::vector<int> faces = {}) {
    ScriptedDice dice{std::move(faces)};
    return apply_action(gs, decider(gs), a, dice);
}

ModelId model_at(const GameState& gs, UnitId unit, std::size_t i) { return gs.find_unit(unit)->models.at(i).id; }

action::ProposeModelMove propose(ModelId m, float x_in, float y_in) { return action::ProposeModelMove{m, {at(x_in, y_in)}}; }

// The reasons an action is refused, empty when it is accepted (rejection() expects a refusal).
std::vector<std::string> refused(const GameState& gs, Side side, const GameAction& a) {
    return validate_action(gs, side, a).reasons;
}

bool pending_is(const GameState& gs, Side side, const DecisionKind& kind) {
    return gs.pending && gs.pending->side == side && gs.pending->kind == kind;
}

// ---- the surge layout: the Legionaries' front rank (the Aspiring Champion first) facing the Termagants ----

GameState surge_layout() {
    GameState gs = fixture();
    line_up(gs, kLegion, 28.0f, 7.4f, 1.4f, 5, -1.4f);  // front rank at y 7.4", the second at y 6"
    line_up(gs, kGants, 28.0f, 16.0f, 1.3f, 5, 1.3f);    // front rank at y 16"
    line_up(gs, kJets, 3.0f, 3.0f, 2.0f, 3, 0.0f);
    gs.find_unit(kTyrant)->models[0].position = at(6.0f, 27.0f);
    return gs;
}

// Started, at Side A's Shoot step.
GameState at_shoot_step(GameState gs) {
    gs = at_move_units(std::move(gs));
    play_neutral_until(gs, [](const GameState& s) {
        return s.pending && std::holds_alternative<decision::Shoot>(s.pending->kind);
    });
    return gs;
}

// One ranged weapon of the unit's model `index` at `target` (its first valid declaration).
action::Shoot one_shot(const GameState& gs, UnitId unit, std::size_t index, UnitId target) {
    const Unit& u = *gs.find_unit(unit);
    for (const ShotDeclaration& s : shot_options(gs, u, ShootingType::Normal)) {
        if (s.model == u.models.at(index).id && s.target == target) return action::Shoot{unit, ShootingType::Normal, {s}};
    }
    ADD_FAILURE() << "no shot for model " << index << " of unit " << unit.v << " at unit " << target.v;
    return action::Shoot{unit, ShootingType::Normal, {}};
}

// The Legionaries' Aspiring Champion's bolt pistol at the Termagants, rolled from `faces` (hit, wound, save, ...), the
// casualties answered: the events up to the next decision that isn't a casualty order.
std::vector<GameEvent> shoot_gants(GameState& gs, std::vector<int> faces) {
    std::vector<GameEvent> events = act(gs, one_shot(gs, kLegion, 0, kGants), std::move(faces));
    while (gs.pending && std::holds_alternative<decision::OrderCasualties>(gs.pending->kind)) {
        const std::vector<GameEvent> more = answer_casualties(gs);
        events.insert(events.end(), more.begin(), more.end());
    }
    return events;
}

// Each model of the moving unit straight towards +dy (inches), the models furthest along first (D-027).
void shift_move(GameState& gs, UnitId unit, float dy_in) {
    std::vector<Model> models = gs.find_unit(unit)->models;
    std::sort(models.begin(), models.end(), [dy_in](const Model& a, const Model& b) {
        return dy_in < 0.0f ? a.position.y < b.position.y : a.position.y > b.position.y;
    });
    for (const Model& m : models) {
        const ValidationResult v = validate_action(gs, decider(gs), action::ProposeModelMove{m.id, {Position{
                                                                             m.position.x, m.position.y + in(dy_in), 0.0f}}});
        ASSERT_TRUE(v.ok()) << v.reasons.front();
        act(gs, action::ProposeModelMove{m.id, {Position{m.position.x, m.position.y + in(dy_in), 0.0f}}});
    }
}

}  // namespace

// ---- the fixture ----

TEST(D115_Fixture, TheStandInFlyUnitAndTheSurgeRuleLoad) {
    const GameState gs = fixture();
    const Unit& jets = *gs.find_unit(kJets);
    EXPECT_EQ(jets.name, "Stand-in Jetbike Squad");
    EXPECT_TRUE(can_fly(jets));  // 21.03: a unit with a FLY model
    EXPECT_TRUE(model_can_fly(jets, jets.models.front()));
    EXPECT_FALSE(has_hover(jets));
    EXPECT_FALSE(can_fly(*gs.find_unit(kLegion)));
    EXPECT_FALSE(can_fly(*gs.find_unit(kTyrant)));
    ASSERT_EQ(gs.surge_rules.size(), 1u);
    EXPECT_EQ(gs.surge_rules[0].name, "Test Surge");
    EXPECT_EQ(gs.surge_rules[0].condition, SurgeCondition::ModelDestroyed);
    EXPECT_EQ(gs.surge_rules[0].distance, parse_dice_expr("D6"));
    EXPECT_TRUE(unit_has_surge_rule(gs, *gs.find_unit(kGants), 0));   // ENDLESS MULTITUDE
    EXPECT_FALSE(unit_has_surge_rule(gs, *gs.find_unit(kTyrant), 0));
    EXPECT_FALSE(unit_has_surge_rule(gs, *gs.find_unit(kLegion), 0));
    ASSERT_EQ(gs.terrain.size(), 1u);
}

TEST(D115_Fixture, NoShippedDatasheetHasFlyHoverOrASurgeAbility) {
    // Why the stand-ins: no unit in data/units/ meets any of M113's rules, so shipped play is unchanged.
    std::size_t sheets = 0;
    for (const auto& entry : std::filesystem::directory_iterator(repo_root() / "data/units")) {
        if (entry.path().extension() != ".json") continue;
        const Datasheet d = load_datasheet(entry.path());
        ++sheets;
        for (std::string k : d.keywords) {
            std::transform(k.begin(), k.end(), k.begin(), [](unsigned char c) { return std::toupper(c); });
            EXPECT_NE(k, "FLY") << d.name;
        }
        EXPECT_FALSE(has_core_ability<unit_ability::Hover>(d.abilities)) << d.name;
        for (const AbilityText& a : d.abilities) {
            std::string name = a.name;
            std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return std::tolower(c); });
            std::string text = a.text;
            std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return std::tolower(c); });
            EXPECT_FALSE(has(text, "surge move")) << d.name << ": " << a.name;
        }
    }
    EXPECT_GE(sheets, 11u);
}

// ---- 21.03 Flying Models ----

TEST(R21_03_FlyingModels, AFlyingUnitDeclaresJustAfterItIsSelectedForANormalMove) {
    GameState gs = at_move_units(flying_layout());
    act(gs, action::StartMove{kJets, MoveType::Normal, std::nullopt});
    ASSERT_TRUE(pending_is(gs, Side::A, decision::TakeToTheSkies{kJets, MoveType::Normal}));
    EXPECT_EQ(decision_rule(*gs.pending), "21.03");
    // "can declare": staying on the ground is listed first.
    const std::vector<GameAction> legal = legal_actions(gs, Side::A);
    ASSERT_EQ(legal.size(), 2u);
    EXPECT_EQ(legal[0], (GameAction{action::TakeToTheSkies{kJets, false}}));
    EXPECT_EQ(legal[1], (GameAction{action::TakeToTheSkies{kJets, true}}));
    // Before any model moves: the maximum distance isn't known yet.
    EXPECT_EQ(max_move_distance_mm(gs, model_at(gs, kJets, 0)), std::nullopt);
    const std::vector<GameEvent> events = act(gs, action::TakeToTheSkies{kJets, true});
    const auto declared = events_of<event::TakeToTheSkiesDeclared>(events);
    ASSERT_EQ(declared.size(), 1u);
    EXPECT_EQ(declared[0], (event::TakeToTheSkiesDeclared{kJets, MoveType::Normal, true, false}));
    EXPECT_TRUE(pending_is(gs, Side::A, decision::MoveModels{kJets}));
    EXPECT_EQ(gs.flow.move->take_to_the_skies, true);
}

TEST(R21_03_FlyingModels, AUnitThatCannotFlyIsNotAsked) {
    GameState gs = at_move_units(flying_layout());
    act(gs, action::StartMove{kLegion, MoveType::Normal, std::nullopt});
    EXPECT_TRUE(pending_is(gs, Side::A, decision::MoveModels{kLegion}));
    EXPECT_EQ(gs.flow.move->take_to_the_skies, std::nullopt);
}

TEST(R21_03_FlyingModels, TakingToTheSkiesSubtracts2InchesFromTheMaximumDistance) {
    for (const bool take : {false, true}) {
        GameState gs = at_move_units(flying_layout());
        act(gs, action::StartMove{kJets, MoveType::Normal, std::nullopt});
        act(gs, action::TakeToTheSkies{kJets, take});
        for (const Model& m : gs.find_unit(kJets)->models) {
            EXPECT_FLOAT_EQ(max_move_distance_mm(gs, m.id).value(), in(take ? 10.0f : 12.0f)) << take;
        }
    }
}

TEST(R21_03_FlyingModels, AnAdvanceDeclaresBeforeItsRoll) {
    // FAQ Q57: "you must declare that a unit will take to the skies before rolling for that advance ... move".
    GameState gs = at_move_units(flying_layout());
    act(gs, action::StartMove{kJets, MoveType::Advance, std::nullopt});
    ASSERT_TRUE(pending_is(gs, Side::A, decision::TakeToTheSkies{kJets, MoveType::Advance}));
    EXPECT_FALSE(gs.find_unit(kJets)->phase_flags.advance_roll.has_value());
    act(gs, action::TakeToTheSkies{kJets, true}, {4});  // then the advance roll: 4
    ASSERT_TRUE(pending_is(gs, Side::A, decision::MoveModels{kJets}));
    EXPECT_EQ(gs.find_unit(kJets)->phase_flags.advance_roll, 4);
    EXPECT_FLOAT_EQ(max_move_distance_mm(gs, model_at(gs, kJets, 0)).value(), in(12.0f + 4.0f - 2.0f));
}

TEST(R21_03_FlyingModels, AFlyModelTakingToTheSkiesMovesThroughTerrainAndEnemyModels) {
    // The Hive Tyrant (a MONSTER) stands in the middle jetbike's way north, and the tall wall too.
    GameState flying = flying_layout();
    flying.find_unit(kTyrant)->models[0].position = at(11.0f, 10.5f);
    for (const bool take : {false, true}) {
        GameState gs = at_move_units(flying);
        act(gs, action::StartMove{kJets, MoveType::Normal, std::nullopt});
        act(gs, action::TakeToTheSkies{kJets, take});
        // 10" north, over the wall and through the Hive Tyrant, ending more than 2" from it.
        const GameAction north = propose(model_at(gs, kJets, 1), 11.0f, 16.0f);
        const std::vector<std::string> why = refused(gs, Side::A, north);
        if (take) {
            EXPECT_TRUE(why.empty()) << why.front();
        } else {
            EXPECT_TRUE(any_has(why, "13.06")) << "the wall stops it on the ground";
            EXPECT_TRUE(any_has(why, "cannot be moved through enemy")) << "and so does the Hive Tyrant (03.01)";
            for (const std::string& r : why) EXPECT_TRUE(is_rule_cited(r)) << r;
        }
    }
}

TEST(R21_03_FlyingModels, ItStillCannotEndOnAModelOrPartwayThroughATerrainFeatureNorEngaged) {
    GameState flying = flying_layout();
    flying.find_unit(kTyrant)->models[0].position = at(11.0f, 17.0f);
    GameState gs = at_move_units(flying);
    act(gs, action::StartMove{kJets, MoveType::Normal, std::nullopt});
    act(gs, action::TakeToTheSkies{kJets, true});
    const ModelId mid = model_at(gs, kJets, 1);
    EXPECT_TRUE(any_has(rejection(gs, Side::A, propose(mid, 11.0f, 13.0f)), "partway through terrain feature"));
    EXPECT_TRUE(any_has(rejection(gs, Side::A, propose(mid, 11.0f, 16.0f)), "cannot end its move on"));
    // 09.05 After Moving: a normal move still ends unengaged.
    act(gs, propose(mid, 11.0f, 14.6f));
    EXPECT_TRUE(any_has(move_end_problems(gs), "must be unengaged"));
}

TEST(R21_03_FlyingModels, TheMovementReachHasNoBlockingAreasWhileFlying) {
    GameState flying = flying_layout();
    flying.find_unit(kTyrant)->models[0].position = at(11.0f, 10.5f);
    for (const bool take : {false, true}) {
        GameState gs = at_move_units(flying);
        act(gs, action::StartMove{kJets, MoveType::Normal, std::nullopt});
        act(gs, action::TakeToTheSkies{kJets, take});
        const std::optional<MoveReach> reach = move_reach(gs, model_at(gs, kJets, 1));
        ASSERT_TRUE(reach.has_value());
        EXPECT_EQ(reach->blocking.empty(), take) << "the Hive Tyrant blocks only on the ground";
        EXPECT_EQ(reach->blocking_terrain.empty(), take) << "the tall wall blocks only on the ground";
        EXPECT_FALSE(reach->forbidden_terrain.empty()) << "no move ends on the wall either way";
        EXPECT_FLOAT_EQ(reach->max_mm, in(take ? 10.0f : 12.0f));
    }
}

TEST(R21_03_FlyingModels, AModelWithoutFlyInAFlyingUnitMovesOnTheGround) {
    // 21.03 "Each time a FLYING model moves": an attached unit's model without FLY (here a test-only leader part) loses
    // the 2" with the unit but doesn't fly through the wall.
    GameState flying = flying_layout();
    Unit& u = *flying.find_unit(kJets);
    AttachedUnit part;
    part.name = "Stand-in Leader";
    part.keywords = {"Mounted"};  // not INFANTRY: 13.06's tall dense wall stops it on the ground
    part.models = {u.models[2].id};
    u.attached.push_back(part);
    ASSERT_TRUE(can_fly(u));
    ASSERT_FALSE(model_can_fly(u, u.models[2]));
    GameState gs = at_move_units(flying);
    act(gs, action::StartMove{kJets, MoveType::Normal, std::nullopt});
    act(gs, action::TakeToTheSkies{kJets, true});
    EXPECT_FLOAT_EQ(max_move_distance_mm(gs, model_at(gs, kJets, 2)).value(), in(10.0f));
    EXPECT_TRUE(refused(gs, Side::A, propose(model_at(gs, kJets, 0), 9.0f, 16.0f)).empty());
    EXPECT_TRUE(any_has(rejection(gs, Side::A, propose(model_at(gs, kJets, 2), 13.0f, 16.0f)), "13.06"));
}

TEST(R21_03_FlyingModels, AnOrderedRetreatTakingToTheSkiesPassesTheEnemyItIsEngagedWith) {
    // The Termagants engage the jetbikes from the north; flying, a jetbike falls back straight through them.
    GameState flying = flying_layout();
    line_up(flying, kGants, 6.5f, 7.7f, 1.2f, 10, 0.0f);  // a row just north of the jetbikes (within 2")
    GameState gs = at_move_units(flying);
    act(gs, action::StartMove{kJets, MoveType::FallBack, FallBackMode::OrderedRetreat});
    ASSERT_TRUE(pending_is(gs, Side::A, decision::TakeToTheSkies{kJets, MoveType::FallBack}));
    act(gs, action::TakeToTheSkies{kJets, true});
    const std::vector<std::string> why = refused(gs, Side::A, propose(model_at(gs, kJets, 1), 11.0f, 11.5f));
    EXPECT_TRUE(why.empty()) << why.front();
}

TEST(R21_03_FlyingModels, ARevertedMoveDeclaresAgainWhenSelectedAgain) {
    GameState gs = at_move_units(flying_layout());
    act(gs, action::StartMove{kJets, MoveType::Normal, std::nullopt});
    act(gs, action::TakeToTheSkies{kJets, true});
    act(gs, propose(model_at(gs, kJets, 1), 11.0f, 16.0f));
    act(gs, action::ResetUnitMove{});  // 03 sidebar: not selected to make that move
    ASSERT_TRUE(gs.pending && std::holds_alternative<decision::MoveUnits>(gs.pending->kind));
    act(gs, action::StartMove{kJets, MoveType::Normal, std::nullopt});
    EXPECT_TRUE(pending_is(gs, Side::A, decision::TakeToTheSkies{kJets, MoveType::Normal}));
}

TEST(R21_03_FlyingModels, AChargeDeclaresBeforeItsRollAndItsTargetsAreWithinTheReducedDistance) {
    // FAQ Q59: "rolls a charge roll of 9"; that charge's maximum distance is 7"". The Hive Tyrant is 9.53" away.
    GameState flying = flying_layout();
    flying.find_unit(kTyrant)->models[0].position = at(11.0f, 17.5f);
    for (const bool take : {false, true}) {
        GameState gs = at_charge_step(flying);
        act(gs, action::DeclareCharge{kJets});
        ASSERT_TRUE(pending_is(gs, Side::A, decision::TakeToTheSkies{kJets, MoveType::Charge}));
        EXPECT_FALSE(gs.find_unit(kJets)->phase_flags.charge_roll.has_value());  // before the roll
        const std::vector<GameEvent> events = act(gs, action::TakeToTheSkies{kJets, take}, {5, 5});  // a 10
        const auto rolled = events_of<event::ChargeRolled>(events);
        ASSERT_EQ(rolled.size(), 1u);
        if (take) {
            EXPECT_EQ(gs.find_unit(kJets)->phase_flags.charge_roll, 8);
            EXPECT_EQ(rolled[0].skies_distance, 8);
            EXPECT_EQ(rolled[0].capped, std::nullopt);
            EXPECT_TRUE(rolled[0].eligible_targets.empty());
            ASSERT_EQ(events_of<event::ChargeResolved>(events).size(), 1u);  // 11.02: no target within 8": it fails
            EXPECT_FALSE(events_of<event::ChargeResolved>(events)[0].charge_move_made);
        } else {
            EXPECT_EQ(gs.find_unit(kJets)->phase_flags.charge_roll, 10);
            EXPECT_TRUE(pending_is(gs, Side::A, decision::SelectChargeTargets{kJets}));
        }
    }
}

TEST(R21_03_FlyingModels, AFlyingChargeMoveCrossesTheWallAndKeepsItsDeclarationWhenReverted) {
    GameState flying = flying_layout();
    flying.find_unit(kTyrant)->models[0].position = at(11.0f, 17.5f);
    for (const bool take : {false, true}) {
        GameState gs = at_charge_step(flying);
        act(gs, action::DeclareCharge{kJets});
        act(gs, action::TakeToTheSkies{kJets, take}, {6, 6});  // 12: 10" flying
        ASSERT_TRUE(pending_is(gs, Side::A, decision::SelectChargeTargets{kJets}));
        act(gs, action::StartChargeMove{kJets, {kTyrant}});
        EXPECT_EQ(gs.flow.move->take_to_the_skies, take);
        const ModelId mid = model_at(gs, kJets, 1);
        if (!take) {
            EXPECT_TRUE(any_has(rejection(gs, Side::A, propose(mid, 11.0f, 15.0f)), "13.06"));
            continue;
        }
        act(gs, propose(mid, 11.0f, 15.0f));
        // D-018: a reverted charge move goes back to the charge targets with its roll, and its declaration.
        act(gs, action::ResetUnitMove{});
        ASSERT_TRUE(pending_is(gs, Side::A, decision::SelectChargeTargets{kJets}));
        EXPECT_EQ(gs.flow.charge->take_to_the_skies, true);
        act(gs, action::StartChargeMove{kJets, {kTyrant}});
        act(gs, propose(model_at(gs, kJets, 0), 9.0f, 15.0f));
        act(gs, propose(model_at(gs, kJets, 1), 11.0f, 15.0f));
        act(gs, propose(model_at(gs, kJets, 2), 13.0f, 15.0f));
        EXPECT_TRUE(move_end_problems(gs).empty()) << move_end_problems(gs).front();
        const std::vector<GameEvent> events = act(gs, action::CommitUnitMove{});
        ASSERT_EQ(events_of<event::ChargeResolved>(events).size(), 1u);
        EXPECT_TRUE(events_of<event::ChargeResolved>(events)[0].charge_move_made);
    }
}

TEST(R21_03_FlyingModels, TheRefusals) {
    GameState gs = at_move_units(flying_layout());
    // Not pending: a declaration answers only TakeToTheSkies.
    std::vector<std::string> why = rejection(gs, Side::A, action::TakeToTheSkies{kJets, true});
    ASSERT_FALSE(why.empty());
    EXPECT_TRUE(is_rule_cited(why.front())) << why.front();
    act(gs, action::StartMove{kJets, MoveType::Normal, std::nullopt});
    why = rejection(gs, Side::A, action::TakeToTheSkies{kLegion, true});
    ASSERT_FALSE(why.empty());
    EXPECT_TRUE(has(why.front(), "21.03")) << why.front();
    EXPECT_FALSE(rejection(gs, Side::B, action::TakeToTheSkies{kJets, true}).empty());  // Side A's declaration
    // No model moves before the declaration.
    EXPECT_FALSE(rejection(gs, Side::A, propose(model_at(gs, kJets, 1), 11.0f, 8.0f)).empty());
}

// ---- 24.17 Hover ----

TEST(R24_17_Hover, WithHoverTakingToTheSkiesLosesNoDistance) {
    GameState hover = flying_layout();
    hover.find_unit(kJets)->abilities.push_back(make_ability_text("Hover", "Test-only (M113)"));
    ASSERT_TRUE(has_hover(*hover.find_unit(kJets)));
    GameState gs = at_move_units(hover);
    act(gs, action::StartMove{kJets, MoveType::Normal, std::nullopt});
    const std::vector<GameEvent> events = act(gs, action::TakeToTheSkies{kJets, true});
    ASSERT_EQ(events_of<event::TakeToTheSkiesDeclared>(events).size(), 1u);
    EXPECT_TRUE(events_of<event::TakeToTheSkiesDeclared>(events)[0].hover);
    EXPECT_FLOAT_EQ(max_move_distance_mm(gs, model_at(gs, kJets, 0)).value(), in(12.0f));
    // A charge: the roll is the maximum distance.
    hover.find_unit(kTyrant)->models[0].position = at(11.0f, 17.5f);
    GameState charge = at_charge_step(hover);
    act(charge, action::DeclareCharge{kJets});
    act(charge, action::TakeToTheSkies{kJets, true}, {5, 5});
    EXPECT_EQ(charge.find_unit(kJets)->phase_flags.charge_roll, 10);
    EXPECT_TRUE(pending_is(charge, Side::A, decision::SelectChargeTargets{kJets}));
}

TEST(R24_17_Hover, AnAttachedUnitHasHoverWhileAModelWithItIsInIt) {
    // 19.04: a rule that affects a unit applies to every model while its source is in the unit.
    GameState gs = fixture();
    Unit& u = *gs.find_unit(kJets);
    AttachedUnit part;
    part.name = "Stand-in Leader";
    part.keywords = {"Fly"};
    part.abilities = {make_ability_text("Hover", "Test-only (M113)")};
    part.models = {u.models[2].id};
    u.attached.push_back(part);
    EXPECT_TRUE(has_hover(u));
    EXPECT_FLOAT_EQ(skies_reduction_mm(u), 0.0f);
    u.models.pop_back();  // the leader's model destroyed
    EXPECT_FALSE(has_hover(u));
    EXPECT_FLOAT_EQ(skies_reduction_mm(u), in(2.0f));
}

// ---- 21.01 Surge moves: the trigger ----

TEST(R21_01_SurgeMoves, AModelDestroyedByAnEnemyUnitsShootingOffersASurgeMove) {
    GameState gs = at_shoot_step(surge_layout());
    const std::vector<GameEvent> events = shoot_gants(gs, {6, 6, 1});  // hit, wound, failed save: one Termagant destroyed
    EXPECT_EQ(gs.find_unit(kGants)->models.size(), 9u);
    const auto triggered = events_of<event::SurgeMoveTriggered>(events);
    ASSERT_EQ(triggered.size(), 1u);
    EXPECT_EQ(triggered[0], (event::SurgeMoveTriggered{kGants, 0, "Test Surge", kLegion}));
    ASSERT_TRUE(pending_is(gs, Side::B, decision::SurgeMove{kGants}));
    EXPECT_EQ(decision_rule(*gs.pending), "21.02");
    const std::vector<GameAction> legal = legal_actions(gs, Side::B);
    ASSERT_EQ(legal.size(), 2u);
    EXPECT_EQ(legal[0], GameAction{action::DeclineSurgeMove{kGants}});  // "can": listed first
    EXPECT_EQ(legal[1], GameAction{(action::StartSurgeMove{kGants, kLegion})});
}

TEST(R21_01_SurgeMoves, NoOfferWhenTheConditionDoesNotHold) {
    GameState gs = at_shoot_step(surge_layout());
    const std::vector<GameEvent> events = shoot_gants(gs, {6, 6, 6});  // the save is made
    EXPECT_EQ(gs.find_unit(kGants)->models.size(), 10u);
    EXPECT_TRUE(events_of<event::SurgeMoveTriggered>(events).empty());
    EXPECT_TRUE(gs.pending && std::holds_alternative<decision::Shoot>(gs.pending->kind));
    EXPECT_TRUE(gs.flow.surges.empty());
}

TEST(R21_01_SurgeMoves, AWoundLostOrAHitTriggersThoseConditions) {
    // "lost a wound": the Hive Tyrant (a MONSTER) loses one wound of many; "hit": a hit that fails to wound.
    for (const SurgeCondition c : {SurgeCondition::LostWound, SurgeCondition::Hit}) {
        GameState layout = surge_layout();
        layout.surge_rules = {SurgeRule{"Test Rage", c, parse_dice_expr("D6+1"), {"Monster"}, std::nullopt, ""}};
        layout.find_unit(kTyrant)->models[0].position = at(30.0f, 15.0f);
        line_up(layout, kGants, 28.0f, 26.0f, 1.3f, 5, 1.3f);
        GameState gs = at_shoot_step(layout);
        const std::vector<int> faces = c == SurgeCondition::LostWound ? std::vector<int>{6, 6, 1} : std::vector<int>{6, 1};
        std::vector<GameEvent> events = act(gs, one_shot(gs, kLegion, 0, kTyrant), faces);
        while (gs.pending && std::holds_alternative<decision::OrderCasualties>(gs.pending->kind)) {
            const std::vector<GameEvent> more = answer_casualties(gs);
            events.insert(events.end(), more.begin(), more.end());
        }
        const Model& tyrant = gs.find_unit(kTyrant)->models[0];
        EXPECT_EQ(tyrant.wounds_remaining < tyrant.characteristics.wounds, c == SurgeCondition::LostWound);
        const auto triggered = events_of<event::SurgeMoveTriggered>(events);
        ASSERT_EQ(triggered.size(), 1u) << surge_condition_name(c);
        EXPECT_EQ(triggered[0].unit, kTyrant);
        EXPECT_TRUE(pending_is(gs, Side::B, decision::SurgeMove{kTyrant}));
    }
}

TEST(R21_01_SurgeMoves, ARuleForTheOtherArmyOrOtherKeywordsDoesNotApply) {
    GameState layout = surge_layout();
    layout.surge_rules[0].side = Side::A;  // an army's rule: Side A's ENDLESS MULTITUDE units only (none)
    GameState gs = at_shoot_step(layout);
    EXPECT_FALSE(unit_has_surge_rule(gs, *gs.find_unit(kGants), 0));
    EXPECT_TRUE(events_of<event::SurgeMoveTriggered>(shoot_gants(gs, {6, 6, 1})).empty());
    layout = surge_layout();
    layout.surge_rules[0].keywords = {"Vehicle"};
    gs = at_shoot_step(layout);
    EXPECT_TRUE(events_of<event::SurgeMoveTriggered>(shoot_gants(gs, {6, 6, 1})).empty());
}

TEST(R21_01_SurgeMoves, WithoutSurgeRulesTheAttacksAndMovesRecordNothing) {
    // Every other game reads and writes as before: no watch while a unit shoots, no "moved" flag.
    GameState layout = surge_layout();
    layout.surge_rules.clear();
    GameState gs = at_move_units(layout);
    act(gs, action::StartMove{kLegion, MoveType::Normal, std::nullopt});
    act(gs, action::CommitUnitMove{});
    EXPECT_FALSE(gs.find_unit(kLegion)->phase_flags.moved);
    play_neutral_until(gs, [](const GameState& s) {
        return s.pending && std::holds_alternative<decision::Shoot>(s.pending->kind);
    });
    ScriptedDice none{std::vector<int>{}};
    apply_action_paced(gs, Side::A, one_shot(gs, kLegion, 0, kGants), none);  // stops at its first roll
    ASSERT_TRUE(gs.flow.attack.has_value());
    EXPECT_TRUE(gs.flow.attack->surge_watch.empty());
    EXPECT_FALSE(Json(gs).contains("surge_rules"));
    // With them, a committed move records it (21.02 "has not moved this phase").
    gs = at_move_units(surge_layout());
    act(gs, action::StartMove{kLegion, MoveType::Normal, std::nullopt});
    act(gs, action::CommitUnitMove{});
    EXPECT_TRUE(gs.find_unit(kLegion)->phase_flags.moved);
}

// ---- 21.02 Surge Move ----

TEST(R21_02_SurgeMove, TheSurgeTargetIsTheClosestEnemyUnitAndTheDistanceIsRolled) {
    GameState gs = at_shoot_step(surge_layout());
    shoot_gants(gs, {6, 6, 1});
    ScriptedDice none{std::vector<int>{}};
    std::vector<GameEvent> events = apply_action_paced(gs, Side::B, action::StartSurgeMove{kGants, kLegion}, none);
    EXPECT_EQ(events_of<event::SurgeMoveStarted>(events).size(), 1u);
    ASSERT_TRUE(pending_is(gs, Side::B, decision::RollDice{RollKind::Surge, kGants}));
    EXPECT_EQ(decision_rule(*gs.pending), "21.02");
    const std::optional<RollDiceInfo> info = roll_dice_info(gs);
    ASSERT_TRUE(info.has_value());
    EXPECT_EQ(info->dice, 1);
    EXPECT_EQ(info->expression, "D6");
    events = act(gs, action::RollDice{RollKind::Surge, kGants}, {4});
    const auto rolled = events_of<event::SurgeRolled>(events);
    ASSERT_EQ(rolled.size(), 1u);
    EXPECT_EQ(rolled[0], (event::SurgeRolled{kGants, "D6", {4}, 4, false}));
    // The move: 01.03, Side B is the active player while its unit moves; up to 4".
    ASSERT_TRUE(pending_is(gs, Side::B, decision::MoveModels{kGants}));
    EXPECT_EQ(gs.flow.move->type, MoveType::Surge);
    EXPECT_EQ(gs.flow.move->targets, std::vector<UnitId>{kLegion});
    EXPECT_EQ(active_side(gs), Side::B);
    EXPECT_FLOAT_EQ(max_move_distance_mm(gs, model_at(gs, kGants, 0)).value(), in(4.0f));
    shift_move(gs, kGants, -3.5f);
    EXPECT_TRUE(move_end_problems(gs).empty()) << move_end_problems(gs).front();
    events = act(gs, action::CommitUnitMove{});
    ASSERT_EQ(events_of<event::UnitMoveCommitted>(events).size(), 1u);
    EXPECT_EQ(events_of<event::UnitMoveCommitted>(events)[0].move_type, MoveType::Surge);
    // 21.02 After Moving: it cannot move again this phase; Side A's Shoot step goes on.
    EXPECT_TRUE(gs.find_unit(kGants)->phase_flags.moved);
    EXPECT_TRUE(gs.flow.surges.empty());
    EXPECT_TRUE(pending_is(gs, Side::A, decision::Shoot{}));
    EXPECT_EQ(active_side(gs), Side::A);
}

TEST(R21_02_SurgeMove, EachModelThatIsMovedMustEndCloserToTheSurgeTarget) {
    GameState gs = at_shoot_step(surge_layout());
    shoot_gants(gs, {6, 6, 1});
    act(gs, action::StartSurgeMove{kGants, kLegion}, {4});
    const Model& back = gs.find_unit(kGants)->models.back();  // in the rear rank
    const std::vector<std::string> why =
        rejection(gs, Side::B, action::ProposeModelMove{back.id, {Position{back.position.x + in(1.0f), back.position.y + in(1.0f), 0.0f}}});
    EXPECT_TRUE(any_has(why, "21.02")) << (why.empty() ? std::string("accepted") : why.front());
    EXPECT_TRUE(any_has(why, "closer to the surge target"));
    // move_reach shades it as a charge (D-046): closer to the target.
    const std::optional<MoveReach> reach = move_reach(gs, back.id);
    ASSERT_TRUE(reach.has_value());
    EXPECT_FALSE(reach->required_any.empty());
}

TEST(R21_02_SurgeMove, TheUnitCannotEndEngagedWithAnotherEnemyUnit) {
    // The jetbikes stand east of the Legionaries' front rank, further from the Termagants than the Legionaries: a
    // Termagant ending within 2" of them would not stand.
    GameState layout = surge_layout();
    line_up(layout, kJets, 36.2f, 7.4f, 2.0f, 3, 0.0f);
    GameState gs = at_shoot_step(layout);
    shoot_gants(gs, {6, 6, 1});
    ASSERT_TRUE(pending_is(gs, Side::B, decision::SurgeMove{kGants}));
    ASSERT_EQ(surge_targets(gs, *gs.find_unit(kGants)), std::vector<UnitId>{kLegion});
    act(gs, action::StartSurgeMove{kGants, kLegion}, {6});
    // The front rank's east Termagant (33.2", 16") to (35", 10.3"): closer to the Legionaries, within 2" of a jetbike.
    const Model* east = nullptr;
    for (const Model& m : gs.find_unit(kGants)->models) {
        if (east == nullptr || m.position.y < east->position.y - 1.0f ||
            (std::abs(m.position.y - east->position.y) <= 1.0f && m.position.x > east->position.x)) {
            east = &m;
        }
    }
    ASSERT_NE(east, nullptr);
    const GameAction to_jets = propose(east->id, 35.0f, 10.3f);
    const std::vector<std::string> why = refused(gs, Side::B, to_jets);
    ASSERT_TRUE(why.empty()) << why.front();
    act(gs, to_jets);
    const std::vector<std::string> problems = move_end_problems(gs);
    EXPECT_TRUE(any_has(problems, "21.02")) << (problems.empty() ? std::string("none") : problems.front());
    EXPECT_TRUE(any_has(problems, "not the surge target"));
}

TEST(R21_02_SurgeMove, ARevertedSurgeMoveGoesBackToTheOfferAndItsRollStands) {
    GameState gs = at_shoot_step(surge_layout());
    shoot_gants(gs, {6, 6, 1});
    act(gs, action::StartSurgeMove{kGants, kLegion}, {3});
    shift_move(gs, kGants, -2.0f);
    act(gs, action::ResetUnitMove{});  // 03 sidebar: not selected to make that move
    ASSERT_TRUE(pending_is(gs, Side::B, decision::SurgeMove{kGants}));
    ASSERT_EQ(gs.flow.surges.size(), 1u);
    EXPECT_EQ(gs.flow.surges[0].distance_in, 3);
    // D-005: started again, no dice are rolled.
    const std::vector<GameEvent> events = act(gs, action::StartSurgeMove{kGants, kLegion});
    const auto rolled = events_of<event::SurgeRolled>(events);
    ASSERT_EQ(rolled.size(), 1u);
    EXPECT_TRUE(rolled[0].reused);
    EXPECT_TRUE(pending_is(gs, Side::B, decision::MoveModels{kGants}));
    EXPECT_FLOAT_EQ(max_move_distance_mm(gs, model_at(gs, kGants, 0)).value(), in(3.0f));
}

TEST(R21_02_SurgeMove, ABattleShockedOrAlreadyMovedUnitLosesTheOffer) {
    for (const bool shocked : {true, false}) {
        GameState gs = at_shoot_step(surge_layout());
        if (shocked) {
            gs.find_unit(kGants)->battle_shocked = true;
        } else {
            gs.find_unit(kGants)->phase_flags.moved = true;  // "has not moved this phase"
        }
        const std::vector<GameEvent> events = shoot_gants(gs, {6, 6, 1});
        EXPECT_EQ(events_of<event::SurgeMoveTriggered>(events).size(), 1u);
        const auto lapsed = events_of<event::SurgeMoveNotAllowed>(events);
        ASSERT_EQ(lapsed.size(), 1u);
        EXPECT_TRUE(has(lapsed[0].reason, shocked ? "battle-shocked" : "has moved this phase")) << lapsed[0].reason;
        EXPECT_TRUE(is_rule_cited(lapsed[0].reason));
        EXPECT_TRUE(pending_is(gs, Side::A, decision::Shoot{}));
        EXPECT_TRUE(gs.flow.surges.empty());
    }
}

TEST(R21_02_SurgeMove, UnitsTiedForClosestAreItsPlayersChoice) {
    // D-010: one Termagant left, a Legionary and a jetbike exactly as far from it (edge to edge).
    GameState gs = fixture();
    Unit& gants = *gs.find_unit(kGants);
    gants.models.resize(1);
    gants.models[0].position = at(22.0f, 15.0f);
    Unit& legion = *gs.find_unit(kLegion);
    legion.models.resize(1);
    Unit& jets = *gs.find_unit(kJets);
    jets.models.resize(1);
    const float gant_r = base_radius(gants.models[0].base);
    legion.models[0].position = Position{in(22.0f) + in(5.0f) + gant_r + base_radius(legion.models[0].base), in(15.0f), 0.0f};
    jets.models[0].position = Position{in(22.0f) - in(5.0f) - gant_r - base_radius(jets.models[0].base), in(15.0f), 0.0f};
    EXPECT_EQ(surge_targets(gs, gants), (std::vector<UnitId>{kJets, kLegion}));
}

TEST(R21_02_SurgeMove, AFixedDistanceIsNotRolled) {
    GameState layout = surge_layout();
    layout.surge_rules[0].distance = DiceExpr::fixed(3);
    GameState gs = at_shoot_step(layout);
    shoot_gants(gs, {6, 6, 1});
    const std::vector<GameEvent> events = act(gs, action::StartSurgeMove{kGants, kLegion});
    ASSERT_EQ(events_of<event::SurgeRolled>(events).size(), 1u);
    EXPECT_TRUE(events_of<event::SurgeRolled>(events)[0].faces.empty());
    EXPECT_EQ(events_of<event::SurgeRolled>(events)[0].distance_in, 3);
    EXPECT_TRUE(pending_is(gs, Side::B, decision::MoveModels{kGants}));
}

TEST(R21_02_SurgeMove, DecliningEndsTheOffer) {
    GameState gs = at_shoot_step(surge_layout());
    shoot_gants(gs, {6, 6, 1});
    const std::vector<GameEvent> events = act(gs, action::DeclineSurgeMove{kGants});
    EXPECT_EQ(events_of<event::SurgeMoveDeclined>(events).size(), 1u);
    EXPECT_TRUE(gs.flow.surges.empty());
    EXPECT_TRUE(pending_is(gs, Side::A, decision::Shoot{}));
    EXPECT_FALSE(gs.find_unit(kGants)->phase_flags.moved);
}

TEST(R21_02_SurgeMove, TheRefusals) {
    GameState gs = at_shoot_step(surge_layout());
    shoot_gants(gs, {6, 6, 1});
    std::vector<std::string> why = rejection(gs, Side::B, action::StartSurgeMove{kGants, kTyrant});  // its own army
    ASSERT_FALSE(why.empty());
    EXPECT_TRUE(has(why.front(), "21.02") && has(why.front(), "not the closest enemy unit")) << why.front();
    why = rejection(gs, Side::B, action::StartSurgeMove{kGants, kJets});  // an enemy unit, but not the closest
    ASSERT_FALSE(why.empty());
    EXPECT_TRUE(has(why.front(), "not the closest enemy unit")) << why.front();
    why = rejection(gs, Side::B, action::DeclineSurgeMove{kTyrant});
    ASSERT_FALSE(why.empty());
    EXPECT_TRUE(is_rule_cited(why.front())) << why.front();
    EXPECT_FALSE(rejection(gs, Side::A, action::DeclineSurgeMove{kGants}).empty());  // Side B's decision
    EXPECT_FALSE(rejection(gs, Side::B, action::StartMove{kGants, MoveType::Surge, std::nullopt}).empty());
}

// ---- the data ----

TEST(D115_Data, TheScenarioBlockAndItsRefusals) {
    const Json base = wh40k::core::read_json_file(repo_root() / kFixture);
    const auto load_with = [&](const Json& rules) {
        Json j = base;
        j["surge_rules"] = rules;
        const std::filesystem::path p = std::filesystem::temp_directory_path() / "m113_surge_rules_test.json";
        {
            std::ofstream out(p);
            out << j.dump();
        }
        return load_scenario(p, repo_root());
    };
    const GameState gs = load_with(Json::parse(R"([{"name": "A", "condition": "hit", "distance_in": "D6+2",
        "keywords": ["Infantry"], "side": "B", "text": "t"}, {"name": "B", "distance_in": 3}])"));
    ASSERT_EQ(gs.surge_rules.size(), 2u);
    EXPECT_EQ(gs.surge_rules[0], (SurgeRule{"A", SurgeCondition::Hit, parse_dice_expr("D6+2"), {"Infantry"}, Side::B, "t"}));
    EXPECT_EQ(gs.surge_rules[1].distance, DiceExpr::fixed(3));
    EXPECT_EQ(gs.surge_rules[1].condition, SurgeCondition::ModelDestroyed);
    for (const char* bad : {R"({"name": "A"})", R"([{"condition": "hit"}])", R"([{"name": "A", "condition": "shot"}])",
                            R"([{"name": "A", "distance_in": 0}])", R"([{"name": "A", "distance_in": "2D"}])",
                            R"([{"name": "A", "side": "C"}])", R"([{"name": "A", "keywords": [""]}])",
                            R"([{"name": "A", "range": 3}])", R"([{"name": "A"}, {"name": "A"}])"}) {
        EXPECT_THROW((void)load_with(Json::parse(bad)), DataError) << bad;
    }
}

// ---- serialization ----

TEST(D115_Serialization, EveryNewFieldRoundTripsAndIsOmittedOtherwise) {
    GameState gs = at_shoot_step(surge_layout());
    // Unset: nothing new in the JSON.
    {
        const Json j = gs;
        EXPECT_FALSE(j.at("flow").contains("surges"));
        for (const Json& u : j.at("units")) EXPECT_FALSE(u.at("phase_flags").contains("moved"));
    }
    shoot_gants(gs, {6, 6, 1});
    act(gs, action::StartSurgeMove{kGants, kLegion}, {4});
    gs.find_unit(kLegion)->phase_flags.moved = true;
    gs.flow.move->take_to_the_skies = false;
    const Json j = gs;
    EXPECT_TRUE(j.at("flow").contains("surges"));
    EXPECT_TRUE(j.contains("surge_rules"));
    EXPECT_EQ(j.get<GameState>(), gs);
    // A charge's declaration and an attack's watch.
    ChargeInProgress c{kJets, std::nullopt, true};
    EXPECT_EQ(Json(c).get<ChargeInProgress>(), c);
    EXPECT_FALSE(Json(ChargeInProgress{kJets}).contains("take_to_the_skies"));
    AttackFlow f;
    f.attacker = kLegion;
    f.surge_watch = {SurgeWatch{kGants, 10, 10, true}};
    EXPECT_EQ(Json(f).get<AttackFlow>(), f);
    EXPECT_FALSE(Json(AttackFlow{}).contains("surge_watch"));
    MoveInProgress mv;
    EXPECT_FALSE(Json(mv).contains("take_to_the_skies"));
    mv.take_to_the_skies = true;
    EXPECT_EQ(Json(mv).get<MoveInProgress>(), mv);
    // The charge roll's reduced distance (FAQ Q59).
    event::ChargeRolled rolled{kJets, TwoD6{{4, 5}}, {kTyrant}};
    Json e;
    event::to_json(e, GameEvent{rolled});
    EXPECT_FALSE(e.contains("skies_distance"));
    rolled.skies_distance = 7;
    event::to_json(e, GameEvent{rolled});
    EXPECT_EQ(e.at("skies_distance"), 7);
    GameEvent back;
    event::from_json(e, back);
    EXPECT_EQ(back, GameEvent{rolled});
}

// ---- the replay ----

namespace {

GameState m113_initial() {
    GameState gs = surge_layout();
    line_up(gs, kJets, 9.0f, 6.0f, 2.0f, 3, 0.0f);
    gs.find_unit(kTyrant)->models[0].position = at(11.0f, 26.0f);
    gs.dice.seed = 113;
    return gs;
}

// Side A: the jetbikes take to the skies and fly 10" north over the wall; the Legionaries shoot at the Termagants with
// every weapon they can; each surge move offered is made, 3" south (or its roll); every other answer neutral. It stops at
// Side A's Charge step.
Match m113_match(GameState initial) {
    Match match(std::move(initial), RollMode::Paced);
    bool flown = false;
    for (int guard = 0; guard < 3000; ++guard) {
        const GameState& gs = match.state();
        if (!gs.pending || std::holds_alternative<decision::Charge>(gs.pending->kind)) break;
        GameAction a = neutral_action(gs);
        if (window_pending(gs)) {
            a = action::DeclineStratagems{};
        } else if (const auto* d = std::get_if<decision::RollDice>(&gs.pending->kind)) {
            a = action::RollDice{d->roll, d->unit};
        } else if (std::holds_alternative<decision::MoveUnits>(gs.pending->kind) && !flown) {
            a = action::StartMove{kJets, MoveType::Normal, std::nullopt};
        } else if (std::holds_alternative<decision::TakeToTheSkies>(gs.pending->kind)) {
            a = action::TakeToTheSkies{kJets, true};
        } else if (const auto* m = std::get_if<decision::MoveModels>(&gs.pending->kind)) {
            const Unit& u = *gs.find_unit(m->unit);
            const auto moved = [&](ModelId id) {
                return std::any_of(gs.flow.move->paths.begin(), gs.flow.move->paths.end(),
                                   [id](const ModelPath& p) { return p.model == id; });
            };
            const float dy = m->unit == kJets ? in(10.0f)
                                              : -std::min(in(3.0f), max_move_distance_mm(gs, u.models[0].id).value());
            std::vector<Model> models = u.models;
            std::sort(models.begin(), models.end(),
                      [dy](const Model& x, const Model& y) { return dy < 0 ? x.position.y < y.position.y : x.position.y > y.position.y; });
            a = action::CommitUnitMove{};
            for (const Model& md : models) {
                if (!moved(md.id)) {
                    a = action::ProposeModelMove{md.id, {Position{md.position.x, md.position.y + dy, 0.0f}}};
                    break;
                }
            }
            if (m->unit == kJets && std::holds_alternative<action::CommitUnitMove>(a)) flown = true;
        } else if (std::holds_alternative<decision::Shoot>(gs.pending->kind) && !gs.find_unit(kLegion)->phase_flags.selected_to_shoot) {
            action::Shoot shoot{kLegion, ShootingType::Normal, {}};
            std::vector<ModelId> done;
            for (const ShotDeclaration& s : shot_options(gs, *gs.find_unit(kLegion), ShootingType::Normal)) {
                if (s.target != kGants || std::find(done.begin(), done.end(), s.model) != done.end()) continue;
                shoot.shots.push_back(s);
                done.push_back(s.model);
            }
            a = shoot;
        } else if (const auto* s = std::get_if<decision::SurgeMove>(&gs.pending->kind)) {
            a = legal_actions(gs, gs.pending->side).back();  // a StartSurgeMove
            (void)s;
        }
        const ValidationResult v = match.submit(gs.pending->side, a);
        if (!v.ok()) {
            ADD_FAILURE() << v.reasons.front();
            break;
        }
    }
    return match;
}

std::filesystem::path m113_path() { return repo_root() / "tests/replays/m113_flying_surging.json"; }

}  // namespace

TEST(D115_Replay, TheM113ReplayFliesAndSurges) {
    const Replay saved = load_replay(m113_path());
    EXPECT_EQ(saved.format, kReplayFormatLastCoreStratagems);  // no format bump (D-115 part 8)
    const ReplayResult r = run_replay(saved, repo_root());
    ASSERT_TRUE(r.ok()) << *r.failed_step << ": " << r.reasons.front();
    EXPECT_EQ(replay_expectation(r.final_state), saved.expect);
    const auto declared = events_of<event::TakeToTheSkiesDeclared>(r.events);
    ASSERT_EQ(declared.size(), 1u);
    EXPECT_TRUE(declared[0].take);
    EXPECT_GE(events_of<event::SurgeMoveTriggered>(r.events).size(), 1u);
    EXPECT_GE(events_of<event::SurgeRolled>(r.events).size(), 1u);
    // It is what the answers above play now.
    const Match match = m113_match(m113_initial());
    EXPECT_EQ(match.steps(), saved.steps);
}

// Writes tests/replays/m113_flying_surging.json. Run on purpose only:
//   wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D115_Replay.DISABLED_RegenerateM113Replay
TEST(D115_Replay, DISABLED_RegenerateM113Replay) {
    const Match match = m113_match(m113_initial());
    const Replay replay = match.to_replay(
        "M113 (D-115): the fixture m113_flying_44x30.json with the stand-in FLY jetbikes south of the tall wall and the "
        "Legionaries opposite the Termagants, seed 113. Side A's jetbikes take to the skies and fly 10\" north over the "
        "wall; the Legionaries shoot at the Termagants, whose test-only surge rule offers them a surge move, made 3\" "
        "towards the Legionaries. Every other answer neutral; it stops at Side A's Charge step.");
    const ReplayResult r = run_replay(replay, repo_root());
    ASSERT_TRUE(r.ok()) << *r.failed_step << ": " << r.reasons.front();
    ASSERT_EQ(events_of<event::TakeToTheSkiesDeclared>(r.events).size(), 1u);
    ASSERT_GE(events_of<event::SurgeRolled>(r.events).size(), 1u);
    save_replay(replay, m113_path());
}
