// M126 (D-128): force disposition, the matrix and the mission sequence (the Tournament Companion's steps 1-14,
// docs/gdmissions/tournament_companion.md). D128_Load: a mission-pack scenario built from the matrix
// (data/missions/matrix.json), its mission file and a layout file, and what it refuses. D128_Roles: step 5's roll-off
// and the winner's choice of the Attacker. D128_Deploy: step 8, the Defender first and the TITANIC skip. D128_FirstTurn:
// step 10's roll-off, then step 11. D128_Battle: steps 13 and 14 (five battle rounds played out, most VP wins, equal VP
// a draw). D128_Format: saves and replays in format 8. D128_Replay: tests/replays/m126_mission_pack.json.

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include "core/data/datasheet.hpp"
#include "core/data/load_error.hpp"
#include "core/data/primary_cards.hpp"
#include "core/data/scenario_loader.hpp"
#include "core/dice/dice.hpp"
#include "core/engine/engine.hpp"
#include "core/engine/replay.hpp"
#include "core/serialization/json.hpp"
#include "core/state/deployment.hpp"
#include "core/state/mission_pack.hpp"
#include "core/state/objectives.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using wh40k::test::decider;
using wh40k::test::events_of;
using wh40k::test::neutral_action;
using wh40k::test::repo_root;
using Json = nlohmann::json;

namespace {

constexpr const char* kFixture = "tests/data/scenarios/m126_mission_pack.json";
// M128 (D-130): the fixture plays frozen copies of the matrix and the mission as M126 left them (no secondary deck).
constexpr const char* kMatrix = "tests/data/missions/m126_matrix.json";
constexpr const char* kMissionFile = "tests/data/missions/m126_mission_pack.json";
constexpr const char* kRealMatrix = "data/missions/matrix.json";
constexpr const char* kLayout = "tests/data/layouts/m126_hammer_and_anvil.json";

GameState fixture() { return load_scenario(repo_root() / kFixture, repo_root()); }

Json fixture_json() { return read_json_file(repo_root() / kFixture); }

// Builds `scenario` with every file read from disk except those `replace` gives.
GameState build(const Json& scenario, const std::vector<std::pair<std::string, Json>>& replace = {}) {
    return build_game_state(
        scenario, [](const std::string& f) { return load_datasheet(repo_root() / f); },
        [&replace](const std::string& f) {
            for (const auto& [path, j] : replace) {
                if (path == f) return j;
            }
            return read_json_file(repo_root() / f);
        });
}

std::string load_problem(const Json& scenario, const std::vector<std::pair<std::string, Json>>& replace = {}) {
    try {
        (void)build(scenario, replace);
    } catch (const DataError& e) {
        return e.what();
    }
    return {};
}

bool roll_off_pending(const GameState& gs, Side side) {
    if (!gs.pending || gs.pending->side != side) return false;
    const auto* d = std::get_if<decision::RollDice>(&gs.pending->kind);
    return d != nullptr && d->roll == RollKind::RollOff;
}

std::vector<GameEvent> roll(GameState& gs, ScriptedDice& dice) {
    const Side side = decider(gs);
    EXPECT_TRUE(roll_off_pending(gs, side));
    const action::RollDice a{RollKind::RollOff, UnitId{0}};
    EXPECT_TRUE(validate_action(gs, side, a).ok());
    return apply_action_paced(gs, side, a, dice);
}

// Step 5 with Side A winning the roll-off and choosing itself as the Attacker; the game waits at step 8.
GameState at_deployment(Side attacker = Side::A) {
    GameState gs = fixture();
    ScriptedDice none({});
    (void)start_game_paced(gs, none);
    ScriptedDice dice({6, 1});
    (void)roll(gs, dice);
    (void)roll(gs, dice);
    (void)apply_action_paced(gs, Side::A, action::ChooseAttacker{attacker});
    return gs;
}

std::optional<action::DeployUnit> deploy_action(const GameState& gs, UnitId unit) {
    for (const GameAction& a : legal_actions(gs, decider(gs))) {
        if (const auto* d = std::get_if<action::DeployUnit>(&a); d != nullptr && d->unit == unit) return *d;
    }
    return std::nullopt;
}

// Every unit set up with the first legal answer (paced: inline play would make step 10's rolls too); the game waits
// at step 10.
GameState at_first_turn_roll_off() {
    GameState gs = at_deployment();
    for (int guard = 0; guard < 64 && gs.pending && std::holds_alternative<decision::DeployUnits>(gs.pending->kind);
         ++guard) {
        (void)apply_action_paced(gs, decider(gs), legal_actions(gs, decider(gs)).front());
    }
    return gs;
}

}  // namespace

// ==== D128_Load: the matrix, the layout and a mission-pack scenario ====

TEST(D128_Load, TheMatrixGivesEachDispositionsCardAgainstEachOpposingDisposition) {
    const MissionMatrix m = parse_mission_matrix(read_json_file(repo_root() / kRealMatrix), kRealMatrix);
    EXPECT_EQ(m.mission, "data/missions/mission_pack.json");
    // The frozen copy (D-130) is the same matrix playing M126's mission.
    const MissionMatrix frozen = parse_mission_matrix(read_json_file(repo_root() / kMatrix), kMatrix);
    EXPECT_EQ(frozen.mission, kMissionFile);
    EXPECT_EQ(frozen.primaries, m.primaries);
    EXPECT_EQ(m.battle_rounds, 5);  // step 13
    for (const ForceDisposition own : kForceDispositions) {
        for (const ForceDisposition opp : kForceDispositions) {
            const std::string& path = m.primaries[static_cast<std::size_t>(own)][static_cast<std::size_t>(opp)];
            SCOPED_TRACE(path);
            const PrimaryCardFile c = load_primary_card(repo_root() / path, Side::A);
            EXPECT_EQ(c.deck, own);
            EXPECT_EQ(c.opponent_deck, opp);
        }
    }
    // M130-M132 (D-132) list each matchup's three layouts (D128_Matrix in tests/m130_layouts_test.cpp); the
    // frozen copy lists none.
    EXPECT_TRUE(frozen.layouts.empty());
    EXPECT_EQ(matchup_layouts(frozen, ForceDisposition::TakeAndHold, ForceDisposition::PurgeTheFoe), nullptr);
}

TEST(D128_Load, AMissionPackScenarioIsBuiltFromTheMatrixItsMissionAndTheLayout) {
    const GameState gs = fixture();
    ASSERT_TRUE(is_mission_pack(gs));
    const MissionPack& pack = *gs.mission->pack;
    EXPECT_EQ(pack.dispositions[0], ForceDisposition::TakeAndHold);
    EXPECT_EQ(pack.dispositions[1], ForceDisposition::PurgeTheFoe);
    EXPECT_EQ(pack.layout, "M126 test layout (Hammer and Anvil)");
    // Step 4: a 44" by 60" battlefield, the layout's map and terrain; step 13: five battle rounds.
    EXPECT_NEAR(gs.battlefield.width_mm, 44.0f * MM_PER_INCH, 0.01f);
    EXPECT_NEAR(gs.battlefield.depth_mm, 60.0f * MM_PER_INCH, 0.01f);
    EXPECT_EQ(gs.battle_rounds, 5);
    ASSERT_TRUE(gs.deployment_map.has_value());
    EXPECT_EQ(gs.deployment_map->name, "Hammer and Anvil");
    EXPECT_EQ(gs.terrain.size(), 9u);
    EXPECT_EQ(gs.result_rule, ResultRule::Mission);
    // Step 2: each player's primary, the card of their disposition against the opponent's.
    ASSERT_EQ(gs.mission->cards.size(), 2u);
    EXPECT_EQ(gs.mission->cards[0].name, "Immovable Object");
    EXPECT_EQ(gs.mission->cards[0].side, Side::A);
    EXPECT_EQ(gs.mission->cards[1].name, "Unstoppable Force");
    EXPECT_EQ(gs.mission->cards[1].side, Side::B);
    // The layout's typed objectives, scoring nothing of their own; no kill VP; step 14's caps.
    ASSERT_EQ(gs.mission->objectives.size(), 3u);
    EXPECT_EQ(gs.mission->objectives[0].kind, ObjectiveKind::Central);
    EXPECT_EQ(gs.mission->objectives[1].name, "South home");
    EXPECT_EQ(gs.mission->objectives[1].kind, ObjectiveKind::Home);
    for (const ObjectiveArea& o : gs.mission->objectives) EXPECT_EQ(o.vp, (std::array<int, 2>{0, 0}));
    EXPECT_EQ(gs.mission->kill_vp, 0);
    EXPECT_EQ(gs.mission->vp_caps.primary.battle, 45);
    EXPECT_EQ(gs.mission->vp_caps.primary.round, 15);
    EXPECT_EQ(gs.mission->vp_caps.secondary.battle, 45);
    EXPECT_EQ(gs.mission->vp_caps.secondary.round, 15);
    EXPECT_TRUE(gs.mission->state.has_value());
    // Every unit waits to be set up (step 8); the roll-offs decide the Attacker and the first turn.
    EXPECT_TRUE(gs.units.empty());
    EXPECT_EQ(gs.undeployed.size(), 14u);
    EXPECT_EQ(gs.flow.stage, Stage::NotStarted);
}

TEST(D128_Load, TheKeysTheMatrixAndLayoutGiveAreRefusedBesideAMissionPack) {
    for (const auto& [key, value] :
         std::vector<std::pair<std::string, Json>>{{"battlefield", Json{{"width_in", 44}, {"depth_in", 60}}},
                                                   {"battle_rounds", 5},
                                                   {"first_turn", "A"},
                                                   {"deployment", "alternating"},
                                                   {"deployment_map", "data/deployments/hammer_and_anvil.json"},
                                                   {"attacker", "A"},
                                                   {"result", "mission"},
                                                   {"mission", "tests/data/missions/m125_primaries.json"},
                                                   {"terrain", Json{{"areas", Json::array()}}}}) {
        SCOPED_TRACE(key);
        Json s = fixture_json();
        s[key] = value;
        EXPECT_NE(load_problem(s).find("D-128: a mission-pack scenario takes '" + key + "'"), std::string::npos)
            << load_problem(s);
    }
}

TEST(D128_Load, ABadDispositionLayoutOrMatrixIsRefused) {
    {
        Json s = fixture_json();
        s["mission_pack"]["dispositions"]["B"] = "hold_the_line";
        EXPECT_NE(load_problem(s).find("unknown force disposition"), std::string::npos) << load_problem(s);
    }
    {
        Json s = fixture_json();
        s["mission_pack"]["colour"] = "red";
        EXPECT_NE(load_problem(s).find("unknown field 'colour'"), std::string::npos) << load_problem(s);
    }
    {
        Json layout = read_json_file(repo_root() / kLayout);
        layout["kind"] = "vibehammer-mission";
        EXPECT_NE(load_problem(fixture_json(), {{kLayout, layout}}).find("a layout's kind"), std::string::npos);
    }
    {
        Json layout = read_json_file(repo_root() / kLayout);
        layout["objectives"][0].erase("kind");
        EXPECT_NE(load_problem(fixture_json(), {{kLayout, layout}}).find("a layout's objective is typed"),
                  std::string::npos);
    }
    {
        Json layout = read_json_file(repo_root() / kLayout);
        layout["objectives"][0]["vp"] = Json{{"A", 3}, {"B", 3}};
        EXPECT_NE(load_problem(fixture_json(), {{kLayout, layout}}).find("unknown field 'vp'"), std::string::npos);
    }
    {
        // A card that is not its disposition's against the opponent's.
        Json matrix = read_json_file(repo_root() / kMatrix);
        matrix["primaries"]["take_and_hold"]["purge_the_foe"] =
            "data/missions/primaries/take_and_hold/battlefield_dominance.json";
        EXPECT_NE(load_problem(fixture_json(), {{kMatrix, matrix}}).find("is not Take and Hold's card against Purge the Foe"),
                  std::string::npos)
            << load_problem(fixture_json(), {{kMatrix, matrix}});
    }
    {
        // Once the matrix lists a matchup's layouts, the scenario's must be one of them.
        Json matrix = read_json_file(repo_root() / kMatrix);
        matrix["layouts"]["take_and_hold+purge_the_foe"] = Json::array({"tests/data/layouts/elsewhere.json"});
        EXPECT_NE(load_problem(fixture_json(), {{kMatrix, matrix}}).find("is not one of the matrix's layouts"),
                  std::string::npos);
        matrix["layouts"] = Json{{"take_and_hold+purge_the_foe", Json::array({kLayout})}};
        EXPECT_EQ(load_problem(fixture_json(), {{kMatrix, matrix}}), "");
        // A matchup is named in the dispositions' order.
        matrix["layouts"] = Json{{"purge_the_foe+take_and_hold", Json::array({kLayout})}};
        EXPECT_NE(load_problem(fixture_json(), {{kMatrix, matrix}}).find("is not a matchup"), std::string::npos);
    }
    {
        // The pack's mission takes its objectives from the layout.
        Json mission = read_json_file(repo_root() / kMissionFile);
        mission["objectives"] = read_json_file(repo_root() / "tests/data/missions/m125_primaries.json")["objectives"];
        EXPECT_NE(load_problem(fixture_json(), {{kMissionFile, mission}})
                      .find("objectives come from its layout"),
                  std::string::npos);
    }
}

TEST(D128_Load, ThePackAndARollOffRoundTripAndARollOffOutsideItsStagesIsRefused) {
    GameState gs = fixture();
    ScriptedDice dice({4});
    (void)start_game_paced(gs, dice);
    (void)roll(gs, dice);  // Side A rolled 4, Side B to roll
    ASSERT_TRUE(gs.flow.roll_off.has_value());
    const Json j = gs;
    EXPECT_EQ(j.at("mission").at("pack").at("dispositions"), Json::array({"take_and_hold", "purge_the_foe"}));
    EXPECT_EQ(j.at("flow").at("roll_off").at("rolls"), Json::array({4, nullptr}));
    EXPECT_EQ(j.get<GameState>(), gs);
    Json bad = j;
    bad["flow"]["stage"] = "Deploy";
    EXPECT_THROW((void)bad.get<GameState>(), DataError);
    // A game without a pack writes neither field.
    const GameState plain = load_scenario(repo_root() / "tests/data/scenarios/m125_primaries_44x60.json", repo_root());
    const Json pj = plain;
    EXPECT_FALSE(pj.at("mission").contains("pack"));
    EXPECT_FALSE(pj.at("flow").contains("roll_off"));
}

// ==== D128_Roles: step 5, Determine Attacker and Defender ====

TEST(D128_Roles, TheGameStartsWithTheRollOffSideARollingFirst) {
    GameState gs = fixture();
    const std::vector<GameEvent> events = start_game_paced(gs);
    EXPECT_EQ(gs.flow.stage, Stage::DetermineRoles);
    EXPECT_TRUE(is_before_battle(gs.flow.stage));
    EXPECT_EQ(stage_rule(gs.flow.stage), "D-128");
    EXPECT_TRUE(roll_off_pending(gs, Side::A));
    EXPECT_TRUE(events_of<event::DeploymentStarted>(events).empty());
    const std::optional<RollDiceInfo> info = roll_dice_info(gs);
    ASSERT_TRUE(info.has_value());
    EXPECT_EQ(info->dice, 1);
    EXPECT_EQ(roll_rule(RollKind::RollOff), "01.05.05");
    // Side B can't roll before Side A.
    EXPECT_FALSE(validate_action(gs, Side::B, action::RollDice{RollKind::RollOff, UnitId{0}}).ok());
}

TEST(D128_Roles, ATieRollsAgainAndTheWinnerDecidesWhoIsTheAttacker) {
    GameState gs = fixture();
    ScriptedDice dice({3, 3, 2, 5});
    (void)start_game_paced(gs, dice);
    std::vector<GameEvent> events = roll(gs, dice);
    ASSERT_EQ(events_of<event::RollOffRolled>(events).size(), 1u);
    EXPECT_EQ(events_of<event::RollOffRolled>(events)[0].roll, 3);
    events = roll(gs, dice);
    // App 01.05.05: a tie: both roll again, Side A first.
    ASSERT_EQ(events_of<event::RollOffResolved>(events).size(), 1u);
    EXPECT_EQ(events_of<event::RollOffResolved>(events)[0].rolls, (std::array<int, 2>{3, 3}));
    EXPECT_FALSE(events_of<event::RollOffResolved>(events)[0].winner.has_value());
    EXPECT_TRUE(roll_off_pending(gs, Side::A));
    (void)roll(gs, dice);
    events = roll(gs, dice);
    ASSERT_EQ(events_of<event::RollOffResolved>(events).size(), 1u);
    EXPECT_EQ(events_of<event::RollOffResolved>(events)[0].winner, Side::B);
    EXPECT_EQ(events_of<event::RollOffResolved>(events)[0].purpose, RollOffPurpose::Roles);
    // The winner decides: itself as the Attacker is listed first.
    ASSERT_TRUE(gs.pending.has_value());
    EXPECT_EQ(gs.pending->side, Side::B);
    ASSERT_TRUE(std::holds_alternative<decision::ChooseAttacker>(gs.pending->kind));
    const std::vector<GameAction> legal = legal_actions(gs, Side::B);
    ASSERT_EQ(legal.size(), 2u);
    EXPECT_EQ(std::get<action::ChooseAttacker>(legal[0]).attacker, Side::B);
    EXPECT_EQ(std::get<action::ChooseAttacker>(legal[1]).attacker, Side::A);
    EXPECT_TRUE(legal_actions(gs, Side::A).empty());
    EXPECT_FALSE(validate_action(gs, Side::A, action::ChooseAttacker{Side::A}).ok());
    // Side B makes Side A the Attacker: Side B is the Defender and sets up first (step 8).
    events = apply_action(gs, Side::B, action::ChooseAttacker{Side::A});
    ASSERT_EQ(events_of<event::AttackerChosen>(events).size(), 1u);
    EXPECT_EQ(events_of<event::AttackerChosen>(events)[0].chooser, Side::B);
    EXPECT_EQ(gs.attacker, Side::A);
    EXPECT_FALSE(gs.flow.roll_off.has_value());
    EXPECT_EQ(gs.flow.stage, Stage::Deploy);
    ASSERT_EQ(events_of<event::DeploymentStarted>(events).size(), 1u);
    EXPECT_EQ(events_of<event::DeploymentStarted>(events)[0].first, Side::B);
    EXPECT_EQ(decider(gs), Side::B);
}

TEST(D128_Roles, AnInlineStartRollsBothDiceAndStopsAtTheWinnersChoice) {
    GameState gs = fixture();
    ScriptedDice dice({1, 6});
    const std::vector<GameEvent> events = start_game(gs, dice);
    EXPECT_EQ(events_of<event::RollOffRolled>(events).size(), 2u);
    ASSERT_TRUE(gs.pending.has_value());
    EXPECT_EQ(gs.pending->side, Side::B);
    EXPECT_TRUE(std::holds_alternative<decision::ChooseAttacker>(gs.pending->kind));
}

// ==== D128_Deploy: step 8, Deploy Armies ====

TEST(D128_Deploy, TheDefenderSetsUpFirstAndThePlayersAlternate) {
    GameState gs = at_deployment(Side::A);  // Side B is the Defender
    EXPECT_EQ(side_to_deploy(gs), Side::B);
    std::vector<Side> order;
    for (int guard = 0; guard < 64 && gs.pending && std::holds_alternative<decision::DeployUnits>(gs.pending->kind);
         ++guard) {
        order.push_back(decider(gs));
        (void)apply_action_paced(gs, decider(gs), legal_actions(gs, decider(gs)).front());
    }
    // Side B (9 units) and Side A (5 units) alternate, Side B first; then Side B sets up the rest.
    const std::vector<Side> expected{Side::B, Side::A, Side::B, Side::A, Side::B, Side::A, Side::B, Side::A, Side::B,
                                     Side::A, Side::B, Side::B, Side::B, Side::B};
    EXPECT_EQ(order, expected);
    EXPECT_EQ(gs.flow.stage, Stage::DetermineFirstTurn);  // step 9 has no rule of ours to resolve
}

TEST(D128_Deploy, APlayerWhoSetsUpATitanicUnitSkipsTheirNextTurnToSetUp) {
    GameState gs = at_deployment(Side::A);  // Side B is the Defender
    // No datasheet of ours is TITANIC: Side B's first unit is given the keyword here.
    auto first_b = std::find_if(gs.undeployed.begin(), gs.undeployed.end(), [](const Unit& u) { return u.side == Side::B; });
    ASSERT_NE(first_b, gs.undeployed.end());
    first_b->keywords.push_back("TITANIC");
    const UnitId titanic = first_b->id;
    const std::optional<action::DeployUnit> a = deploy_action(gs, titanic);
    ASSERT_TRUE(a.has_value());
    (void)apply_action(gs, Side::B, *a);
    // Side B skips its next turn: Side A sets up twice, then Side B again.
    EXPECT_EQ(side_to_deploy(gs), Side::A);
    (void)apply_action(gs, Side::A, legal_actions(gs, Side::A).front());
    EXPECT_EQ(side_to_deploy(gs), Side::A);
    (void)apply_action(gs, Side::A, legal_actions(gs, Side::A).front());
    EXPECT_EQ(side_to_deploy(gs), Side::B);
    // The same unit without the keyword: the players alternate.
    GameState plain = at_deployment(Side::A);
    (void)apply_action(plain, Side::B, *deploy_action(plain, titanic));
    EXPECT_EQ(side_to_deploy(plain), Side::A);
    (void)apply_action(plain, Side::A, legal_actions(plain, Side::A).front());
    EXPECT_EQ(side_to_deploy(plain), Side::B);
}

TEST(D128_Deploy, OutsideAMissionPackTheSideTakingTheSecondTurnStillSetsUpFirst) {
    // D-081 unchanged: the M125 fixture (Side A first turn, Side B the Attacker) sets up Side B's unit first.
    GameState gs = load_scenario(repo_root() / "tests/data/scenarios/m125_primaries_44x60.json", repo_root());
    (void)start_game(gs);
    EXPECT_EQ(gs.flow.stage, Stage::Deploy);
    EXPECT_EQ(side_to_deploy(gs), Side::B);
}

// ==== D128_FirstTurn: step 10, Determine First Turn; step 11 ====

TEST(D128_FirstTurn, TheWinnerOfTheRollOffTakesTheFirstTurn) {
    GameState gs = at_first_turn_roll_off();
    ASSERT_EQ(gs.flow.stage, Stage::DetermineFirstTurn);
    EXPECT_TRUE(gs.undeployed.empty());
    ScriptedDice dice({2, 6});
    (void)roll(gs, dice);
    const std::vector<GameEvent> events = roll(gs, dice);
    ASSERT_EQ(events_of<event::RollOffResolved>(events).size(), 1u);
    EXPECT_EQ(events_of<event::RollOffResolved>(events)[0].purpose, RollOffPurpose::FirstTurn);
    EXPECT_EQ(events_of<event::RollOffResolved>(events)[0].winner, Side::B);
    EXPECT_EQ(gs.first_turn, Side::B);
    EXPECT_FALSE(gs.flow.roll_off.has_value());
    // Step 11: the Genestealers' Scouts: the Resolve Pre-battle Rules step, the first-turn player first.
    EXPECT_EQ(gs.flow.stage, Stage::PreBattle);
    ASSERT_EQ(events_of<event::PreBattleStarted>(events).size(), 1u);
    EXPECT_EQ(events_of<event::PreBattleStarted>(events)[0].first, Side::B);
    (void)wh40k::test::skip_scout_moves(gs);
    EXPECT_EQ(gs.flow.battle_round, 1);
    EXPECT_EQ(turn_side(gs), Side::B);
}

// ==== D128_Battle: steps 13 and 14 ====

namespace {

// Battle round 1 started (Side A wins every roll-off and takes the first turn), every scout move skipped.
GameState at_battle() {
    GameState gs = at_first_turn_roll_off();
    ScriptedDice dice({6, 1});
    (void)roll(gs, dice);
    (void)roll(gs, dice);
    (void)wh40k::test::skip_scout_moves(gs);
    EXPECT_EQ(gs.flow.battle_round, 1);
    return gs;
}

void play_out(GameState& gs) {
    wh40k::test::play_neutral_until(gs, [](const GameState& g) { return g.flow.stage == Stage::GameOver; }, 20000);
}

}  // namespace

TEST(D128_Battle, FiveBattleRoundsArePlayedOutEvenWithNoModelsLeft) {
    GameState gs = at_battle();
    // Side B's army is gone (D-007 would end the game at once): the battle goes on to the end of battle round 5.
    std::erase_if(gs.units, [](const Unit& u) { return u.side == Side::B; });
    play_out(gs);
    ASSERT_EQ(gs.flow.stage, Stage::GameOver);
    EXPECT_EQ(gs.flow.battle_round, 5);
    ASSERT_TRUE(gs.result.has_value());
    EXPECT_NE(gs.result->reason.find("D-128: the battle has ended after battle round 5"), std::string::npos)
        << gs.result->reason;
}

TEST(D128_Battle, TheMostVictoryPointsWinsAndEqualVictoryPointsIsADrawWithNoPointsTiebreak) {
    {
        // No card scores (both removed): 0 VP each, a draw, although Side A destroyed Side B's army.
        GameState gs = at_battle();
        gs.mission->cards.clear();
        std::erase_if(gs.units, [](const Unit& u) { return u.side == Side::B; });
        play_out(gs);
        ASSERT_TRUE(gs.result.has_value());
        EXPECT_FALSE(gs.result->winner.has_value());
        EXPECT_NE(gs.result->reason.find("equal victory points (0 each): the battle is a draw"), std::string::npos)
            << gs.result->reason;
        EXPECT_EQ(gs.result->reason.find("points destroyed"), std::string::npos);
    }
    {
        // Side B's card has 5 VP: Side B is the victor.
        GameState gs = at_battle();
        gs.mission->cards[0].blocks.clear();
        gs.mission->cards[1].blocks.clear();
        gs.mission->cards[1].vp_by_round = {5};
        play_out(gs);
        ASSERT_TRUE(gs.result.has_value());
        EXPECT_EQ(gs.result->winner, Side::B);
        ASSERT_TRUE(gs.result->vp.has_value());
        EXPECT_EQ(gs.result->vp->total, (std::array<int, 2>{0, 5}));
        EXPECT_NE(gs.result->reason.find("Side B is the victor (the most VP)"), std::string::npos) << gs.result->reason;
    }
}

// ==== D128_Format: format 8 ====

TEST(D128_Format, SavesAndReplaysAreWrittenInFormatEightAndFormatSevenReadsAsTheSameSteps) {
    // M181b (D-199): format 9 since (a window opened again recorded); formats 7 and 8 convert to it.
    EXPECT_EQ(kReplayFormatCurrent, kReplayFormatReopenedWindows);
    EXPECT_EQ(kReplayFormatMissionSequence, 8);
    EXPECT_TRUE(replay_format_paced(7));
    EXPECT_TRUE(replay_format_paced(8));
    EXPECT_TRUE(replay_format_paced(9));
    EXPECT_FALSE(replay_format_paced(6));
    const Replay seven = load_replay(repo_root() / "tests/replays/m125_primaries.json");
    ASSERT_EQ(seven.format, kReplayFormatLastCoreStratagems);
    const Replay eight = with_roll_steps(seven, repo_root());
    EXPECT_EQ(eight.format, kReplayFormatCurrent);  // 8 in M126; 9 since M181b (D-199)
    EXPECT_EQ(eight.steps, seven.steps);
    EXPECT_EQ(with_roll_steps(eight, repo_root()), eight);
    Json j = eight;
    EXPECT_EQ(j.get<Replay>(), eight);
    j["format"] = 10;
    EXPECT_THROW((void)j.get<Replay>(), DataError);
    // A paced Match writes the current format (8 in M126).
    Match match(fixture(), RollMode::Paced);
    EXPECT_EQ(match.to_replay("x").format, kReplayFormatCurrent);
}

// ==== D128_Replay: tests/replays/m126_mission_pack.json ====

namespace {

std::filesystem::path m126_path() { return repo_root() / "tests/replays/m126_mission_pack.json"; }

// From the scenario (seed 126): both roll-offs' dice, the winner making itself the Attacker. Stops just after the
// choice: M127's step 6 (secondary missions) comes next.
Match m126_match() {
    GameState initial = fixture();
    Match match(initial, RollMode::Paced);
    for (int guard = 0; guard < 100 && match.state().pending; ++guard) {
        const GameState& gs = match.state();
        const GameAction a = neutral_action(gs);
        const bool choice = std::holds_alternative<decision::ChooseAttacker>(gs.pending->kind);
        const ValidationResult v = match.submit(decider(gs), a);
        EXPECT_TRUE(v.ok()) << (v.ok() ? std::string() : v.reasons.front());
        if (choice) break;
    }
    return match;
}

}  // namespace

TEST(D128_Replay, TheM126ReplayDeterminesTheAttackerAndDefender) {
    const Replay saved = load_replay(m126_path());
    EXPECT_EQ(saved.format, kReplayFormatMissionSequence);  // written before format 9 (D-199)
    ASSERT_TRUE(saved.initial.scenario.has_value());
    const ReplayResult r = run_replay(saved, repo_root());
    ASSERT_TRUE(r.ok()) << *r.failed_step << ": " << r.reasons.front();
    EXPECT_EQ(replay_expectation(r.final_state), saved.expect);
    EXPECT_EQ(r.final_state.flow.stage, Stage::Deploy);
    ASSERT_EQ(events_of<event::AttackerChosen>(r.events).size(), 1u);
    const event::AttackerChosen chosen = events_of<event::AttackerChosen>(r.events)[0];
    EXPECT_EQ(chosen.attacker, chosen.chooser);  // the winner makes itself the Attacker (listed first)
    EXPECT_EQ(r.final_state.attacker, chosen.attacker);
    const Match match = m126_match();
    EXPECT_EQ(match.steps(), saved.steps);
    EXPECT_EQ(match.state(), r.final_state);
}

// Writes tests/replays/m126_mission_pack.json. Run on purpose only:
//   wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D128_Replay.DISABLED_RegenerateM126Replay
TEST(D128_Replay, DISABLED_RegenerateM126Replay) {
    const Match match = m126_match();
    Replay replay = match.to_replay(
        "M126 (D-128): a mission-pack game on tests/data/scenarios/m126_mission_pack.json (seed 126; Take and Hold "
        "against Purge the Foe from data/missions/matrix.json, the M126 test layout): the Companion's step 5, each "
        "player's roll-off D6 and the winner making itself the Attacker. Stops at step 8's first set-up, before M127's "
        "step 6.");
    replay.initial = ReplayInitial{kFixture, 126, std::nullopt};
    const ReplayResult r = run_replay(replay, repo_root());
    ASSERT_TRUE(r.ok()) << *r.failed_step << ": " << r.reasons.front();
    replay.expect = replay_expectation(r.final_state);
    std::printf("steps %zu\n", replay.steps.size());
    save_replay(replay, m126_path());
}
