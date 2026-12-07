// M117 (D-119): the coverage check. Every one of the 156 rule numbers of docs/rules/00_index.md ends with tests named
// after it or a decision saying why it has none (D119_Coverage reads the index and the test sources). This file holds
// the tests of the rule numbers that had behaviour but no test named after them (01.01, 02.01, 02.03, 02.05, the
// phases' start and end steps 08.01-12.09, 12.05, 12.07, the terrain categories 13.02-13.05, 13.07, 20.02, 24.04), and
// the app's 24.39 Damaged, the one core ability the check found not applied (applied since M117). Every attack uses
// ScriptedDice.

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <map>
#include <optional>
#include <regex>
#include <set>
#include <sstream>
#include <string>
#include <variant>
#include <vector>

#include "core/data/army_list.hpp"
#include "core/data/datasheet.hpp"
#include "core/data/scenario_loader.hpp"
#include "core/dice/dice.hpp"
#include "core/dice/modifiers.hpp"
#include "core/engine/engine.hpp"
#include "core/engine/replay.hpp"
#include "core/model/attached.hpp"
#include "core/model/keywords.hpp"
#include "core/model/unit_ability.hpp"
#include "core/rules/attacks.hpp"
#include "core/rules/core_abilities.hpp"
#include "core/rules/fight.hpp"
#include "core/rules/shooting.hpp"
#include "core/rules/terrain.hpp"
#include "core/serialization/engine_json.hpp"
#include "core/serialization/json.hpp"
#include "core/state/queries.hpp"
#include "core/state/reserves.hpp"
#include "core/state/terrain.hpp"
#include "support/army_fixtures.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using wh40k::test::after_successful_charge;
using wh40k::test::army_resolver;
using wh40k::test::at;
using wh40k::test::consolidate_step_state;
using wh40k::test::csm;
using wh40k::test::decider;
using wh40k::test::events_of;
using wh40k::test::expect_valid;
using wh40k::test::first_melee_options;
using wh40k::test::in;
using wh40k::test::load_v1_scenario;
using wh40k::test::neutral_action;
using wh40k::test::play_neutral_until;
using wh40k::test::rejection;
using wh40k::test::repo_root;
using wh40k::test::shoot_step_state;
using wh40k::test::starts_with;
using Json = nlohmann::json;

namespace {

constexpr std::size_t kMarines = 0;
constexpr std::size_t kGants = 1;
constexpr std::size_t kBoltRifle = 0;
constexpr std::size_t kBoltPistol = 1;
constexpr std::size_t kFocused = 0;
constexpr std::size_t kSaturation = 1;

bool has(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

DatasheetResolver resolver() {
    return [](const std::string& f) { return load_datasheet(repo_root() / f); };
}

std::vector<std::filesystem::path> unit_files() {
    std::vector<std::filesystem::path> out;
    for (const auto& e : wh40k::test::shipped_unit_files()) {
        if (e.path().extension() == ".json") out.push_back(e.path());
    }
    std::sort(out.begin(), out.end());
    return out;
}

template <typename Pred>
std::ptrdiff_t index_of(const std::vector<GameEvent>& events, Pred pred, std::ptrdiff_t from = 0) {
    for (std::ptrdiff_t i = from; i < static_cast<std::ptrdiff_t>(events.size()); ++i) {
        if (pred(events[static_cast<std::size_t>(i)])) return i;
    }
    return -1;
}

auto phase_started(Phase phase, Side side) {
    return [phase, side](const GameEvent& e) {
        const auto* p = std::get_if<event::PhaseStarted>(&e);
        return p != nullptr && p->phase == phase && p->side == side;
    };
}

auto phase_ended(Phase phase, Side side) {
    return [phase, side](const GameEvent& e) {
        const auto* p = std::get_if<event::PhaseEnded>(&e);
        return p != nullptr && p->phase == phase && p->side == side;
    };
}

template <typename E>
bool is(const GameEvent& e) {
    return std::holds_alternative<E>(e);
}

// Neutral answers (inline rolls from the state's dice) until `done`, collecting the events (start_game's too when the
// game has not started).
template <typename Done>
std::vector<GameEvent> play_collecting(GameState& gs, Done done, int guard = 4000) {
    std::vector<GameEvent> events;
    if (gs.flow.stage == Stage::NotStarted) events = start_game(gs);
    for (int i = 0; i < guard && gs.pending && !done(gs); ++i) {
        auto e = apply_action(gs, decider(gs), neutral_action(gs));
        events.insert(events.end(), e.begin(), e.end());
    }
    EXPECT_TRUE(done(gs)) << (gs.pending ? describe(gs, *gs.pending) : std::string("no decision"));
    return events;
}

// ---- the M109 fixture: two objective markers, the Intercessors (BATTLELINE) within range of South from the start ----

constexpr const char* kSecureFixture = "tests/data/scenarios/m109_secure_24x24.json";
constexpr std::size_t kSouth = 0;

Json secure_fixture_json() { return read_json_file(repo_root() / kSecureFixture); }

// The fixture with one rule, "at the end of your <phase> phase" for Side A's BATTLELINE units.
GameState secure_at_end_of(const std::string& phase) {
    Json j = secure_fixture_json();
    j["secure_rules"] = Json::array({Json{{"name", "Test End"},
                                          {"at_end_of", phase},
                                          {"keywords", Json::array({"Battleline"})},
                                          {"side", "A"},
                                          {"text", "Test only (M117, D-119): at the end of your " + phase +
                                                       " phase, if this unit is controlling an objective, that "
                                                       "objective is secured."}}});
    return build_game_state(j, resolver());
}

// 08.05 / 09.03 / 10.03 / 11.03 / 12.09: a rule triggered at the end of `phase` (a rule that secures, M109) is resolved
// in that phase's end step, after objective control is determined (14.02.01) and before the phase ends.
void expect_resolved_in_the_end_step(Phase phase, const std::string& name) {
    GameState gs = secure_at_end_of(name);
    const std::vector<GameEvent> events = play_collecting(gs, [](const GameState& s) { return turn_side(s) == Side::B; });
    const std::ptrdiff_t started = index_of(events, phase_started(phase, Side::A));
    const std::ptrdiff_t secured = index_of(events, [](const GameEvent& e) { return is<event::ObjectiveSecured>(e); });
    const std::ptrdiff_t ended = index_of(events, phase_ended(phase, Side::A));
    ASSERT_GE(started, 0);
    ASSERT_GE(secured, 0) << "nothing was secured";
    ASSERT_GE(ended, 0);
    EXPECT_LT(started, secured);
    EXPECT_LT(secured, ended);
    // No other phase started or ended in between: it is this phase's end step.
    for (std::ptrdiff_t i = started + 1; i < secured; ++i) {
        EXPECT_FALSE(is<event::PhaseStarted>(events[static_cast<std::size_t>(i)])) << i;
        EXPECT_FALSE(is<event::PhaseEnded>(events[static_cast<std::size_t>(i)])) << i;
    }
    const auto& s = std::get<event::ObjectiveSecured>(events[static_cast<std::size_t>(secured)]);
    EXPECT_EQ(s.objective, kSouth);
    EXPECT_EQ(s.side, Side::A);
    EXPECT_EQ(s.rule_name, "Test End");
    // 14.02.01: control is determined first at the end of a phase (in the first end step, South changes hands).
    const std::ptrdiff_t control = index_of(events, [](const GameEvent& e) { return is<event::ObjectiveControlChanged>(e); });
    ASSERT_GE(control, 0);
    EXPECT_LT(control, secured);
    EXPECT_EQ(gs.mission->objectives[kSouth].secured_by, Side::A);
}

// ---- terrain (13) on the V1 scenario at Side A's Shoot step ----

TerrainShape rect_in(float x0, float x1, float y0, float y1) {
    return polygon_shape({at(x0, y0), at(x1, y0), at(x1, y1), at(x0, y1)});
}

TerrainFeature feature(const std::string& name, TerrainCategory c, TerrainShape shape,
                       std::optional<float> height_in = std::nullopt) {
    TerrainFeature f;
    f.name = name;
    f.category = c;
    f.shape = std::move(shape);
    if (height_in) f.height_mm = in(*height_in);
    return f;
}

TerrainArea area(const std::string& name, TerrainShape shape, std::vector<TerrainFeature> features) {
    TerrainArea a;
    a.name = name;
    a.shape = std::move(shape);
    a.features = std::move(features);
    return a;
}

void row(Unit& u, float x_in, float y_in, float step_in) {
    for (std::size_t i = 0; i < u.models.size(); ++i) u.models[i].position = at(x_in + step_in * static_cast<float>(i), y_in);
}

// The Intercessors in a row at y = marines_y, the Termagants at y = gants_y, with `terrain`.
GameState v1_terrain(std::vector<TerrainArea> terrain, float marines_y = 6.0f, float gants_y = 17.0f) {
    GameState gs = shoot_step_state();
    row(gs.units[kMarines], 10.0f, marines_y, 1.5f);
    row(gs.units[kGants], 4.0f, gants_y, 1.3f);
    gs.terrain = std::move(terrain);
    return gs;
}

// A Termagant made a MONSTER that is not INFANTRY (13.06 reads the keywords).
Unit monster_gants(const GameState& gs) {
    Unit u = gs.units[kGants];
    u.keywords = {"Monster"};
    return u;
}

// A footprint with one model's base on `shape`'s centre point (x, y).
BasePose pose_at(float x_in, float y_in) { return BasePose{at(x_in, y_in), wh40k::test::kIntercessorBase, 0.0f}; }

bool contains_shape(std::span<const TerrainShape* const> shapes, const TerrainShape& s) {
    return std::any_of(shapes.begin(), shapes.end(), [&s](const TerrainShape* p) { return *p == s; });
}

// ---- 24.39 Damaged ----

// The V1 scenario at Side A's Shoot step with the Intercessors given "Damaged 1" (W2: damaged at 1 wound left) and
// Intercessor 0 at 1 wound.
GameState damaged_marines() {
    GameState gs = shoot_step_state();
    gs.units[kMarines].abilities.push_back(make_ability_text("Damaged 1", "Test only (M117, D-119)."));
    gs.units[kMarines].models[0].wounds_remaining = 1;
    return gs;
}

action::Shoot pistol_shot(const GameState& gs, std::size_t model) {
    return action::Shoot{gs.units[kMarines].id,
                         ShootingType::Normal,
                         {ShotDeclaration{gs.units[kMarines].models[model].id, kBoltPistol, 0, gs.units[kGants].id}}};
}

}  // namespace

// ==== 01 Core concepts ====

TEST(R01_01_Armies, EachPlayerCommandsOneArmyAndControlsAllOfItsModels) {
    const GameState rosters = wh40k::test::load_rosters_scenario();
    std::set<Side> sides;
    for (const Unit& u : rosters.units) sides.insert(u.side);
    EXPECT_EQ(sides, (std::set<Side>{Side::A, Side::B}));  // two armies, every unit in one of them
    // In the Move Units step the player selects only their own units: the opponent's are not theirs to move.
    GameState gs = load_v1_scenario();
    start_game(gs);
    ASSERT_EQ(gs.pending, (PendingDecision{Side::A, decision::MoveUnits{}}));
    for (const GameAction& a : legal_actions(gs, Side::A)) {
        const auto* m = std::get_if<action::StartMove>(&a);
        ASSERT_NE(m, nullptr);
        EXPECT_EQ(gs.find_unit(m->unit)->side, Side::A);
    }
    const auto reasons = rejection(gs, Side::A, action::StartMove{gs.units[kGants].id, MoveType::Normal, std::nullopt});
    EXPECT_EQ(reasons.at(0), "09.02: unit 2 is not a friendly unit");
}

TEST(R01_01_Armies, TheControllingPlayerOfTheModelsAffectedDecidesForThem) {
    // The Intercessors' attack wounds three Termagants: the casualties are the Termagants' controlling player's to order
    // (Side B), not the attacker's.
    GameState gs = shoot_step_state();
    ScriptedDice dice{6, 6, 6, 6, 6, 6, 1, 1, 1};
    apply_action(gs, Side::A,
                 action::Shoot{gs.units[kMarines].id, ShootingType::Normal,
                               {ShotDeclaration{gs.units[kMarines].models[0].id, kBoltRifle, kSaturation, gs.units[kGants].id}}},
                 dice);
    ASSERT_TRUE(gs.pending.has_value());
    EXPECT_EQ(gs.pending->side, Side::B);
    EXPECT_TRUE(std::holds_alternative<decision::OrderCasualties>(gs.pending->kind)) << describe(gs, *gs.pending);
    EXPECT_TRUE(legal_actions(gs, Side::A).empty());
    EXPECT_EQ(active_side(gs), Side::A);  // the active player is still the attacker (01.03)
}

// ==== 02 Datasheets ====

TEST(R02_01_DatasheetName, EveryUnitIsNamedAfterItsDatasheet) {
    for (const auto& path : unit_files()) {
        const Json j = read_json_file(path);
        EXPECT_EQ(load_datasheet(path).name, j.at("name").get<std::string>()) << path;
    }
    const GameState gs = load_v1_scenario();
    EXPECT_EQ(gs.units[kMarines].name, "Intercessor Squad");
    EXPECT_EQ(gs.units[kGants].name, "Termagants");
}

TEST(R02_01_DatasheetName, UnitsWithTheSameDatasheetNameShareOneUnitLimit) {
    const ArmyUnit lord{"data/units/chaos_chaos_space_marines/chaos_lord.json",
                        {ArmyModelGroup{"Chaos Lord", 1, {"Plasma pistol", "Astartes chainblade"}}}};
    const ArmyUnit havocs{"data/units/chaos_chaos_space_marines/havocs.json",
                          {ArmyModelGroup{"Havoc Champion", 1, {"Plasma gun", "Astartes chainsword"}},
                           ArmyModelGroup{"Havoc w/ lascannon", 4, {"Havoc lascannon", "Close combat weapon"}}}};
    ArmyList two{"Two", "chaos_space_marines", {lord, havocs, havocs}};
    EXPECT_TRUE(army_problems(two, csm(), army_resolver()).empty());
    ArmyList three{"Three", "chaos_space_marines", {lord, havocs, havocs, havocs}};
    const auto problems = army_problems(three, csm(), army_resolver());
    ASSERT_FALSE(problems.empty());
    EXPECT_TRUE(has(problems.front().reason, "'Havocs' units (this is the 3rd)")) << problems.front().reason;
}

TEST(R02_03_Abilities, EveryDatasheetsAbilitiesAreLoadedWithTheirText) {
    for (const auto& path : unit_files()) {
        const Json j = read_json_file(path);
        const Datasheet sheet = load_datasheet(path);
        const Json& abilities = j.at("abilities");
        ASSERT_EQ(sheet.abilities.size(), abilities.size()) << path;
        for (std::size_t i = 0; i < abilities.size(); ++i) {
            EXPECT_EQ(sheet.abilities[i].name, abilities[i].at("name").get<std::string>()) << path;
            EXPECT_EQ(sheet.abilities[i].text, abilities[i].at("text").get<std::string>()) << path;
            // A core ability is typed beside its text (24.01, D-105); a datasheet's own ability is text only.
            EXPECT_EQ(sheet.abilities[i].ability, parse_unit_ability(sheet.abilities[i].name)) << path;
        }
    }
    // The units carry their datasheets' abilities; the Intercessors' own Bolter Discipline is text only (unit-specific
    // abilities are out of scope, CLAUDE.md).
    const GameState gs = load_v1_scenario();
    const Datasheet intercessors =
        load_datasheet(repo_root() / "data/units/imperium_space_marines/intercessor_squad.json");
    EXPECT_EQ(gs.units[kMarines].abilities, intercessors.abilities);
    const auto bolter = std::find_if(gs.units[kMarines].abilities.begin(), gs.units[kMarines].abilities.end(),
                                     [](const AbilityText& a) { return a.name == "Bolter Discipline"; });
    ASSERT_NE(bolter, gs.units[kMarines].abilities.end());
    EXPECT_FALSE(bolter->ability.has_value());
}

TEST(R02_05_Keywords, KeywordsAndFactionKeywordsWorkTheSameAnyCase) {
    const GameState gs = load_v1_scenario();
    const Unit& marines = gs.units[kMarines];
    EXPECT_TRUE(has_keyword(marines, "INFANTRY"));
    EXPECT_TRUE(has_keyword(marines, "infantry"));
    EXPECT_TRUE(has_keyword(marines, "Adeptus Astartes"));  // a faction keyword
    EXPECT_FALSE(has_keyword(marines, "Tyranids"));
    EXPECT_FALSE(has_keyword(marines, "Monster"));
    // A rule linked to a keyword applies only to units that have it: 13.08's INFANTRY/BEASTS/SWARM.
    EXPECT_TRUE(takes_cover_and_hides(marines));
    Unit plain = marines;
    plain.keywords = {"Vehicle"};
    EXPECT_FALSE(takes_cover_and_hides(plain));
}

TEST(R02_05_Keywords, SingularAndPluralInstancesFunctionTheSame) {
    const GameState gs = load_v1_scenario();
    const Unit& marines = gs.units[kMarines];  // EXPLOSIVES, BATTLELINE
    const Unit& gants = gs.units[kGants];      // BATTLELINE
    EXPECT_TRUE(has_any_keyword(marines, std::vector<std::string>{"Explosive"}));
    EXPECT_TRUE(has_any_keyword(marines, std::vector<std::string>{"Explosives"}));
    EXPECT_TRUE(has_any_keyword(gants, std::vector<std::string>{"Battlelines"}));
    EXPECT_FALSE(has_any_keyword(gants, std::vector<std::string>{"Vehicles", "Monster"}));
    EXPECT_TRUE(is_explosives_or_grenades(marines, marines.models[0]));
    EXPECT_FALSE(is_explosives_or_grenades(gants, gants.models[0]));
}

// ==== 08-12 The phases' start and end steps ====

TEST(R08_01_StartOfCommandPhase, TheMissionsScoringThenCoreCp) {
    // D-084: a player scores the objectives they control at the start of their Command phase (from the first scoring
    // round, 2 here), before 08.02's CP.
    GameState gs = secure_at_end_of("Movement");
    const std::vector<GameEvent> events = play_collecting(gs, [](const GameState& s) {
        return s.flow.battle_round == 2 && s.flow.stage == Stage::MoveUnits;
    });
    const std::ptrdiff_t round2 = index_of(events, [](const GameEvent& e) {
        const auto* r = std::get_if<event::BattleRoundStarted>(&e);
        return r != nullptr && r->round == 2;
    });
    ASSERT_GE(round2, 0);
    const std::ptrdiff_t started = index_of(events, phase_started(Phase::Command, Side::A), round2);
    const std::ptrdiff_t scored = index_of(events, [](const GameEvent& e) { return is<event::VictoryPointsScored>(e); }, round2);
    const std::ptrdiff_t cp = index_of(events, [](const GameEvent& e) { return is<event::CommandPointGained>(e); }, round2);
    ASSERT_GE(started, 0);
    ASSERT_GE(scored, 0);
    ASSERT_GE(cp, 0);
    EXPECT_LT(started, scored);
    EXPECT_LT(scored, cp);
    EXPECT_EQ(std::get<event::VictoryPointsScored>(events[static_cast<std::size_t>(scored)]).name, "South");
    // In round 1 nothing is scored: the start step resolves nothing then, and 08.02 follows at once.
    const std::ptrdiff_t first = index_of(events, phase_started(Phase::Command, Side::A));
    ASSERT_GE(first, 0);
    EXPECT_TRUE(is<event::CommandPointGained>(events[static_cast<std::size_t>(first + 1)]));
}

TEST(R08_04_CommandAbilities, NoRuleOfOursIsTriggeredThereSoTheStepIsNeverADecision) {
    EXPECT_EQ(phase_of(Stage::CommandAbilities), Phase::Command);
    EXPECT_EQ(stage_name(Stage::CommandAbilities), "CommandAbilities");
    // 08.03's stratagem (15.04 Insane Bravery) is the Battle-shock step's; nothing waits in this step in a whole game.
    GameState gs = secure_at_end_of("Command");
    start_game_paced(gs);
    ScriptedDice dice(std::vector<int>(4000, 4));
    for (int i = 0; i < 4000 && gs.pending; ++i) {
        EXPECT_NE(gs.flow.stage, Stage::CommandAbilities);
        const GameAction a = window_pending(gs) ? GameAction{action::DeclineStratagems{}} : neutral_action(gs);
        apply_action_paced(gs, decider(gs), a, dice);
    }
    EXPECT_EQ(gs.flow.stage, Stage::GameOver);
}

TEST(R08_05_EndOfCommandPhase, RulesTriggeredAtTheEndOfTheCommandPhaseAreResolvedThere) {
    expect_resolved_in_the_end_step(Phase::Command, "Command");
}

TEST(R09_01_StartOfMovementPhase, NothingIsTriggeredThereAndTheMoveUnitsStepFollows) {
    GameState gs = load_v1_scenario();
    std::vector<GameEvent> events = start_game(gs);
    ASSERT_FALSE(events.empty());
    EXPECT_EQ(events.back(), (GameEvent{event::PhaseStarted{Phase::Movement, Side::A}}));
    EXPECT_EQ(gs.flow.stage, Stage::MoveUnits);
    EXPECT_EQ(gs.pending, (PendingDecision{Side::A, decision::MoveUnits{}}));
}

TEST(R09_03_EndOfMovementPhase, ControlASecuringRuleAndTheOpponentsWindowThenThePhaseEnds) {
    GameState gs = build_game_state(secure_fixture_json(), resolver());
    start_game_paced(gs);
    ScriptedDice dice(std::vector<int>(100, 4));
    for (int i = 0; i < 100 && gs.pending && !std::holds_alternative<decision::MoveUnits>(gs.pending->kind); ++i) {
        apply_action_paced(gs, decider(gs), neutral_action(gs), dice);
    }
    ASSERT_EQ(gs.pending, (PendingDecision{Side::A, decision::MoveUnits{}}));
    const auto events = apply_action_paced(gs, Side::A,
                                           action::StartMove{gs.units[kMarines].id, MoveType::RemainStationary, std::nullopt}, dice);
    // Test Hold (M109's fixture) secures South at the end of the Movement phase; then Side B's Fire Overwatch window.
    EXPECT_GE(index_of(events, [](const GameEvent& e) { return is<event::ObjectiveSecured>(e); }), 0);
    EXPECT_EQ(index_of(events, [](const GameEvent& e) { return is<event::PhaseEnded>(e); }), -1);
    EXPECT_EQ(gs.flow.stage, Stage::EndOfMovementPhase);
    EXPECT_EQ(gs.pending, (PendingDecision{Side::B, decision::UseStratagems{WindowTiming::EndOfPhase, std::nullopt}}));
    const auto declined = apply_action_paced(gs, Side::B, action::DeclineStratagems{}, dice);
    const std::ptrdiff_t ended = index_of(declined, phase_ended(Phase::Movement, Side::A));
    ASSERT_GE(ended, 0);
    EXPECT_LT(ended, index_of(declined, phase_started(Phase::Shooting, Side::A)));
    expect_resolved_in_the_end_step(Phase::Movement, "Movement");
}

TEST(R10_01_StartOfShootingPhase, TheOpponentsSmokescreenWindowIsResolvedThere) {
    // M112's fixture: Side A has a SMOKE unit; at the start of Side B's Shooting phase Side A can use 15.10.
    GameState gs = load_scenario(repo_root() / "tests/data/scenarios/m112_stratagems_44x30.json", repo_root());
    start_game_paced(gs);
    ScriptedDice dice(std::vector<int>(2000, 4));
    std::vector<GameEvent> events;
    for (int i = 0; i < 1000 && gs.pending &&
                    !(turn_side(gs) == Side::B && (gs.flow.stage == Stage::StartOfShootingPhase || gs.flow.stage == Stage::Shoot));
         ++i) {
        const GameAction a = window_pending(gs) ? GameAction{action::DeclineStratagems{}} : neutral_action(gs);
        auto e = apply_action_paced(gs, decider(gs), a, dice);
        events.insert(events.end(), e.begin(), e.end());
    }
    ASSERT_GE(gs.command_points[0], 1);
    EXPECT_EQ(gs.flow.stage, Stage::StartOfShootingPhase);
    EXPECT_EQ(gs.pending, (PendingDecision{Side::A, decision::UseStratagems{WindowTiming::StartOfPhase, std::nullopt}}));
    ASSERT_FALSE(events.empty());
    EXPECT_EQ(events.back(), (GameEvent{event::PhaseStarted{Phase::Shooting, Side::B}}));  // the window is in the step
    const auto declined = apply_action_paced(gs, Side::A, action::DeclineStratagems{}, dice);
    EXPECT_TRUE(declined.empty());
    EXPECT_EQ(gs.pending, (PendingDecision{Side::B, decision::Shoot{}}));
}

TEST(R10_03_EndOfShootingPhase, RulesTriggeredAtTheEndOfTheShootingPhaseAreResolvedThere) {
    expect_resolved_in_the_end_step(Phase::Shooting, "Shooting");
}

TEST(R11_01_StartOfChargePhase, NothingIsTriggeredThereAndTheChargeStepFollows) {
    GameState gs = shoot_step_state();
    gs.units[kMarines].phase_flags.declared_charge = true;  // a stale flag: 11.02's "this phase" starts afresh
    const auto events = apply_action(gs, Side::A, action::EndShootStep{});
    const std::ptrdiff_t started = index_of(events, phase_started(Phase::Charge, Side::A));
    ASSERT_GE(started, 0);
    EXPECT_EQ(started, static_cast<std::ptrdiff_t>(events.size()) - 1);
    EXPECT_EQ(gs.pending, (PendingDecision{Side::A, decision::Charge{}}));
    EXPECT_FALSE(gs.units[kMarines].phase_flags.declared_charge);
}

TEST(R11_03_EndOfChargePhase, RulesTriggeredAtTheEndOfTheChargePhaseAreResolvedThere) {
    expect_resolved_in_the_end_step(Phase::Charge, "Charge");
}

TEST(R12_01_StartOfFightPhase, TheFightPhaseStartsAfreshAndThePileInStepFollows) {
    GameState gs = after_successful_charge();
    gs.units[kMarines].phase_flags.consolidated = true;  // stale flags from an earlier Fight phase
    gs.units[kGants].phase_flags.selected_to_fight = true;
    const auto events = apply_action(gs, Side::A, action::EndChargeStep{});
    const std::ptrdiff_t started = index_of(events, phase_started(Phase::Fight, Side::A));
    ASSERT_GE(started, 0);
    EXPECT_EQ(started, static_cast<std::ptrdiff_t>(events.size()) - 1);
    EXPECT_EQ(gs.flow.stage, Stage::PileIn);
    EXPECT_EQ(gs.pending->side, Side::A);  // 12.02: the player whose turn it is first
    EXPECT_FALSE(gs.units[kMarines].phase_flags.consolidated);
    EXPECT_FALSE(gs.units[kGants].phase_flags.selected_to_fight);
}

TEST(R12_09_EndOfFightPhase, RulesTriggeredAtTheEndOfTheFightPhaseAreResolvedThere) {
    expect_resolved_in_the_end_step(Phase::Fight, "Fight");
}

TEST(R12_09_EndOfFightPhase, EffectsUntilTheEndOfThePhaseEndThere) {
    GameState gs = consolidate_step_state();
    gs.units[kGants].phase_flags.fights_first = true;  // 15.12 Counteroffensive's "until the end of the phase"
    std::vector<GameEvent> events = apply_action(gs, Side::A, action::EndConsolidations{});
    if (gs.pending && gs.pending->side == Side::B) {
        const auto more = apply_action(gs, Side::B, action::EndConsolidations{});
        events.insert(events.end(), more.begin(), more.end());
    }
    EXPECT_GE(index_of(events, phase_ended(Phase::Fight, Side::A)), 0);
    EXPECT_FALSE(gs.units[kGants].phase_flags.fights_first);
}

// ==== 12 The Fight phase ====

TEST(R12_05_NormalFight, AnEngagedUnitFightsAsMakingAttacksDescribes) {
    GameState gs = after_successful_charge();
    apply_action(gs, Side::A, action::EndChargeStep{});
    while (gs.flow.stage == Stage::PileIn) apply_action(gs, decider(gs), action::EndPileIns{});
    ASSERT_EQ(gs.flow.stage, Stage::Fight);
    const UnitId marines = gs.units[kMarines].id;
    expect_valid(gs, Side::A, action::SelectToFight{marines, FightType::Normal});
    const auto selected = apply_action(gs, Side::A, action::SelectToFight{marines, FightType::Normal});
    const auto s = events_of<event::UnitSelectedToFight>(selected);
    ASSERT_EQ(s.size(), 1u);
    EXPECT_EQ(s[0].type, FightType::Normal);
    // 04: its weapons and targets are declared, then the attacks are resolved.
    ScriptedDice misses(std::vector<int>(64, 1));
    const auto attacks = apply_action(gs, Side::A, first_melee_options(gs, marines), misses);
    EXPECT_EQ(events_of<event::MeleeAttacksDeclared>(attacks).size(), 1u);
    EXPECT_FALSE(events_of<event::HitRollsMade>(attacks).empty());
}

TEST(R12_05_NormalFight, AnUnengagedUnitCantFightANormalFight) {
    GameState gs = after_successful_charge();
    apply_action(gs, Side::A, action::EndChargeStep{});
    while (gs.flow.stage == Stage::PileIn) apply_action(gs, decider(gs), action::EndPileIns{});
    ASSERT_EQ(gs.flow.stage, Stage::Fight);
    // The Termagants pulled 6" away: the Intercessors made a charge move this turn (eligible, 12.04) but are unengaged.
    for (Model& m : gs.units[kGants].models) m.position.y += in(6.0f);
    gs.pending = compute_decision(gs);
    const Unit& marines = gs.units[kMarines];
    ASSERT_FALSE(is_engaged(gs, marines));
    EXPECT_EQ(fight_type_problem(gs, marines, FightType::Normal),
              std::optional<std::string>("12.05: unit 1 is unengaged; a normal fight needs an engaged unit"));
    const auto reasons = rejection(gs, Side::A, action::SelectToFight{marines.id, FightType::Normal});
    EXPECT_TRUE(starts_with(reasons.at(0), "12.05:")) << reasons.at(0);
    EXPECT_EQ(fight_type_problem(gs, marines, FightType::Overrun), std::nullopt);  // 12.06 instead
}

TEST(R12_07_Consolidate, TheTurnPlayerFirstThenTheOpponentOneMovePerUnit) {
    GameState gs = consolidate_step_state();
    const UnitId marines = gs.units[kMarines].id;
    const UnitId gants = gs.units[kGants].id;
    // Both units can consolidate; the player whose turn it is resolves all of their moves first.
    ASSERT_EQ(gs.pending, (PendingDecision{Side::A, decision::Consolidate{}}));
    EXPECT_TRUE(legal_actions(gs, Side::B).empty());
    apply_action(gs, Side::A, action::StartConsolidation{marines, {gants}});
    apply_action(gs, Side::A, action::CommitUnitMove{});  // no model moved (each is in base contact or stays)
    EXPECT_TRUE(gs.units[kMarines].phase_flags.consolidated);
    // Each unit makes at most one consolidation move in the step (asked as if it were still Side A's decision).
    GameState probe = gs;
    probe.pending = PendingDecision{Side::A, decision::Consolidate{}};
    const auto reasons = rejection(probe, Side::A, action::StartConsolidation{marines, {gants}});
    EXPECT_EQ(reasons.at(0), "12.07: unit 1 has already made a consolidation move this step");
    if (gs.pending && gs.pending->side == Side::A) apply_action(gs, Side::A, action::EndConsolidations{});
    // Then the opponent.
    ASSERT_EQ(gs.pending, (PendingDecision{Side::B, decision::Consolidate{}}));
    const auto b_options = legal_actions(gs, Side::B);
    EXPECT_TRUE(std::any_of(b_options.begin(), b_options.end(), [gants](const GameAction& a) {
        const auto* c = std::get_if<action::StartConsolidation>(&a);
        return c != nullptr && c->unit == gants;
    }));
    EXPECT_FALSE(std::any_of(b_options.begin(), b_options.end(), [marines](const GameAction& a) {
        const auto* c = std::get_if<action::StartConsolidation>(&a);
        return c != nullptr && c->unit == marines;
    }));
    const auto events = apply_action(gs, Side::B, action::EndConsolidations{});
    EXPECT_GE(index_of(events, phase_ended(Phase::Fight, Side::A)), 0);
}

// ==== 13 Terrain ====

TEST(R13_02_TerrainCategories, EachFeatureBelongsToOneOfThreeAndAnAreaCanMixThem) {
    for (const TerrainCategory c : {TerrainCategory::Exposed, TerrainCategory::Light, TerrainCategory::Dense}) {
        EXPECT_EQ(terrain_category_from_name(terrain_category_name(c)), std::optional<TerrainCategory>(c));
    }
    EXPECT_EQ(terrain_category_name(TerrainCategory::Exposed), "exposed");
    EXPECT_EQ(terrain_category_name(TerrainCategory::Light), "light");
    EXPECT_EQ(terrain_category_name(TerrainCategory::Dense), "dense");
    EXPECT_EQ(terrain_category_from_name("rubble"), std::nullopt);
    // One area holding a feature of each category: each keeps its own (a state round trip too).
    GameState gs = v1_terrain({area("Mixed", rect_in(2, 22, 10, 14),
                                    {feature("Crater", TerrainCategory::Exposed, circle_shape(at(5, 12), in(1))),
                                     feature("Barricade", TerrainCategory::Light, rect_in(9, 12, 11.8f, 12.2f)),
                                     feature("Ruin wall", TerrainCategory::Dense, rect_in(15, 19, 11.8f, 12.2f), 5.0f)})});
    const GameState back = Json(gs).get<GameState>();
    ASSERT_EQ(back.terrain.size(), 1u);
    ASSERT_EQ(back.terrain[0].features.size(), 3u);
    EXPECT_EQ(back.terrain[0].features[0].category, TerrainCategory::Exposed);
    EXPECT_EQ(back.terrain[0].features[1].category, TerrainCategory::Light);
    EXPECT_EQ(back.terrain[0].features[2].category, TerrainCategory::Dense);
    EXPECT_FALSE(is_solid(TerrainCategory::Exposed));
    EXPECT_TRUE(is_solid(TerrainCategory::Light));
    EXPECT_TRUE(is_solid(TerrainCategory::Dense));
}

TEST(R13_03_Exposed, TraversedWithoutHindranceScantProtectionNoObscuring) {
    const TerrainFeature crater = feature("Crater", TerrainCategory::Exposed, circle_shape(at(12, 12), in(2)));
    GameState gs = v1_terrain({area("Craters", rect_in(8, 16, 8, 16), {crater})});
    const TerrainArea& a = gs.terrain[0];
    EXPECT_FALSE(is_obscuring(a));  // 13.10: no Light or Dense feature
    EXPECT_FALSE(has_dense(a));     // 13.09: nobody is hidden here
    EXPECT_FALSE(blocks_move(a.features[0], monster_gants(gs)));  // 13.06: even a MONSTER moves through it
    EXPECT_EQ(solid_feature_under(gs, pose_at(12, 12)), std::nullopt);  // 03.01: a model can end on it
    TerrainView view(gs);
    EXPECT_FALSE(contains_shape(view.cover_blockers(1u), a.features[0].shape));
    EXPECT_FALSE(contains_shape(view.sight_blockers(0u), a.shape));
    // "Scant protection": INFANTRY within the area has the benefit of cover (13.08).
    for (std::size_t i = 0; i < gs.units[kGants].models.size(); ++i) {
        gs.units[kGants].models[i].position = at(9.0f + 1.2f * static_cast<float>(i % 5), i < 5 ? 9.5f : 14.5f);
    }
    EXPECT_TRUE(benefit_of_cover(gs, gs.units[kMarines].models[0], gs.units[kGants]));
}

TEST(R13_04_Light, CoverButNoHindranceToMovingThrough) {
    const TerrainFeature barricade = feature("Barricade", TerrainCategory::Light, rect_in(9, 15, 11.8f, 12.2f));
    GameState gs = v1_terrain({area("Barricades", rect_in(8, 16, 11, 13), {barricade})});
    const TerrainArea& a = gs.terrain[0];
    EXPECT_TRUE(is_obscuring(a));  // 13.10
    EXPECT_FALSE(has_dense(a));    // 13.09: it shelters no one from sight
    EXPECT_FALSE(blocks_move(a.features[0], monster_gants(gs)));  // 13.06: no hindrance to moving through
    EXPECT_TRUE(solid_feature_under(gs, pose_at(12, 12)).has_value());  // 03.01 / D-087: no model ends on it
    TerrainView view(gs);
    EXPECT_TRUE(contains_shape(view.cover_blockers(1u), a.features[0].shape));   // it can provide cover (13.08)
    EXPECT_FALSE(contains_shape(view.sight_blockers(1u), a.features[0].shape));  // not Solid (13.11)
}

TEST(R13_05_Dense, AnObstacleThatSheltersFromSight) {
    const TerrainFeature wall = feature("Ruin wall", TerrainCategory::Dense, rect_in(9, 15, 11.8f, 12.2f), 5.0f);
    GameState gs = v1_terrain({area("Ruin", rect_in(8, 16, 11, 13), {wall})});
    const TerrainArea& a = gs.terrain[0];
    EXPECT_TRUE(is_obscuring(a));
    EXPECT_TRUE(has_dense(a));  // 13.09: INFANTRY within it can be hidden
    EXPECT_TRUE(blocks_move(a.features[0], monster_gants(gs)));    // 13.06: over 2" tall, a MONSTER can't pass
    EXPECT_FALSE(blocks_move(a.features[0], gs.units[kGants]));    // INFANTRY moves through it
    EXPECT_TRUE(solid_feature_under(gs, pose_at(12, 12)).has_value());
    TerrainView view(gs);
    EXPECT_TRUE(contains_shape(view.sight_blockers(1u), a.features[0].shape));  // 13.11 Solid
    EXPECT_TRUE(contains_shape(view.cover_blockers(1u), a.features[0].shape));
}

TEST(R13_07_TerrainAndVisibility, CoverHiddenObscuringAndSolidEachAffectWhatIsSeen) {
    const auto problem = [](const GameState& gs) {
        return visibility_problem(gs, gs.units[kMarines].models[0], gs.units[kGants]).kind;
    };
    // No terrain: visible, no cover.
    GameState open = v1_terrain({});
    EXPECT_EQ(problem(open), VisibilityProblemKind::None);
    EXPECT_FALSE(benefit_of_cover(open, open.units[kMarines].models[0], open.units[kGants]));
    // Obscuring (13.10): a light area between the units, neither within it.
    GameState obscured = v1_terrain({area("Barricades", rect_in(0.5f, 23.5f, 10, 13),
                                          {feature("Barricade", TerrainCategory::Light, rect_in(1, 23, 11.4f, 11.6f))})});
    EXPECT_EQ(problem(obscured), VisibilityProblemKind::Terrain);
    // Benefit of cover (13.08): from within that area the barricade still stops them being fully visible.
    GameState cover = obscured;
    cover.units[kMarines].models[0].position = at(12, 10.2f);
    for (Unit& u : cover.units) u.ranged_attacks.this_turn = true;
    cover.units[kGants].keywords.clear();
    EXPECT_EQ(problem(cover), VisibilityProblemKind::None);
    EXPECT_TRUE(benefit_of_cover(cover, cover.units[kMarines].models[0], cover.units[kGants]));
    // Solid (13.11): a dense wall between, both units within one ruin.
    GameState solid = v1_terrain({area("Big ruin", rect_in(0.5f, 23.5f, 4, 20),
                                       {feature("Wall", TerrainCategory::Dense, rect_in(1, 23, 11.4f, 11.6f), 5.0f)})});
    for (Unit& u : solid.units) u.ranged_attacks.this_turn = true;
    EXPECT_EQ(problem(solid), VisibilityProblemKind::Terrain);
    // Hidden (13.09): the Termagants in a ruin with a dense feature, more than 15" away, and they haven't shot.
    GameState hidden = v1_terrain({area("Ruin", rect_in(0.5f, 23.5f, 15.5f, 19.0f),
                                        {feature("Corner wall", TerrainCategory::Dense, rect_in(21, 22, 18.3f, 18.7f), 5.0f)})},
                                  1.0f, 17.5f);
    EXPECT_EQ(problem(hidden), VisibilityProblemKind::Hidden);
}

// ==== 20.02 Repositioned units ====

namespace {

constexpr const char* kAircraftFixture = "tests/data/scenarios/m114_aircraft_44x30.json";
constexpr UnitId kFighterA{1};
constexpr UnitId kAircraftMarines{2};

std::optional<action::DeployUnit> ingress_proposal(const GameState& gs, UnitId unit) {
    for (const GameAction& a : legal_actions(gs, decider(gs))) {
        if (const auto* d = std::get_if<action::DeployUnit>(&a); d != nullptr && d->unit == unit && !d->models.empty()) {
            return *d;
        }
    }
    return std::nullopt;
}

bool at_move_units_of(const GameState& s, int round, Side side) {
    return s.pending && std::holds_alternative<decision::MoveUnits>(s.pending->kind) && s.flow.battle_round == round &&
           turn_side(s) == side;
}

// Neutral answers with every roll from `faces` (inline) until `done`.
template <typename Done>
void play_with_dice_until(GameState& gs, std::vector<int> faces, Done done) {
    ScriptedDice dice(std::move(faces));
    for (int i = 0; i < 4000 && gs.pending && !done(gs); ++i) apply_action(gs, decider(gs), neutral_action(gs), dice);
    ASSERT_TRUE(done(gs));
}

}  // namespace

TEST(R20_02_RepositionedUnits, RulesAffectingItForADurationContinueWhileItIsInReserves) {
    GameState gs = build_game_state(read_json_file(repo_root() / kAircraftFixture), resolver());
    start_game(gs);
    play_neutral_until(gs, [](const GameState& s) { return at_move_units_of(s, 2, Side::A); }, 4000);
    play_neutral_until(gs, [](const GameState& s) { return s.find_unit(kAircraftMarines)->phase_flags.selected_to_move; });
    const std::optional<action::DeployUnit> in = ingress_proposal(gs, kFighterA);
    ASSERT_TRUE(in.has_value());
    apply_action(gs, Side::A, *in);
    ASSERT_NE(gs.find_unit(kFighterA), nullptr);
    // Battle-shocked and wounded when 23.02 removes it at the end of the opponent's turn.
    gs.find_unit(kFighterA)->battle_shocked = true;
    gs.find_unit(kFighterA)->models.front().wounds_remaining = 4;
    play_with_dice_until(gs, std::vector<int>(400, 1), [](const GameState& s) { return s.flow.battle_round == 3; });
    const Unit* r = find_in_reserves(gs, kFighterA);
    ASSERT_NE(r, nullptr);
    EXPECT_TRUE(r->repositioned);
    EXPECT_TRUE(r->battle_shocked);
    EXPECT_EQ(r->models.front().wounds_remaining, 4);
    // Its battle-shock roll in reserves fails (a 2 on 2D6, app 01.02.04): it is still battle-shocked when it arrives.
    play_with_dice_until(gs, std::vector<int>(400, 1), [](const GameState& s) { return at_move_units_of(s, 3, Side::A); });
    play_neutral_until(gs, [](const GameState& s) { return s.find_unit(kAircraftMarines)->phase_flags.selected_to_move; });
    const std::optional<action::DeployUnit> again = ingress_proposal(gs, kFighterA);
    ASSERT_TRUE(again.has_value());
    const auto events = apply_action(gs, Side::A, *again);
    EXPECT_EQ(events_of<event::UnitArrived>(events).size(), 1u);
    const Unit* arrived = gs.find_unit(kFighterA);
    ASSERT_NE(arrived, nullptr);
    EXPECT_TRUE(arrived->battle_shocked);
    EXPECT_EQ(arrived->models.front().wounds_remaining, 4);
}

// ==== 24.04 [ASSAULT] ====

TEST(R24_04_Assault, AUnitWithOneAssaultWeaponCanShootUsingAssaultShooting) {
    EXPECT_TRUE(std::holds_alternative<ability::Assault>(parse_weapon_ability("Assault")));
    GameState gs = shoot_step_state();
    gs.units[kMarines].turn_flags.advanced = true;
    // Only Intercessor 0 keeps the Bolt Rifle's Saturation profile ([ASSAULT]).
    for (std::size_t i = 1; i < gs.units[kMarines].models.size(); ++i) {
        gs.units[kMarines].models[i].weapons[kBoltRifle].profiles.pop_back();
    }
    EXPECT_EQ(eligible_shooting_types(gs, gs.units[kMarines]), (std::vector<ShootingType>{ShootingType::Assault}));
    const UnitId marines = gs.units[kMarines].id;
    const UnitId gants = gs.units[kGants].id;
    expect_valid(gs, Side::A,
                 action::Shoot{marines, ShootingType::Assault,
                               {ShotDeclaration{gs.units[kMarines].models[0].id, kBoltRifle, kSaturation, gants}}});
    const auto reasons = rejection(gs, Side::A,
                                   action::Shoot{marines, ShootingType::Assault,
                                                 {ShotDeclaration{gs.units[kMarines].models[1].id, kBoltRifle, kFocused, gants}}});
    EXPECT_TRUE(starts_with(reasons.at(0), "10.05: 'Bolt Rifle - Focused Fire' is not an [ASSAULT] weapon")) << reasons[0];
}

// ==== 24.39 Damaged (the app's; M117 applies it) ====

TEST(R24_39_Damaged, ADamagedModelsAttacksHaveMinusOneToHit) {
    GameState gs = damaged_marines();
    const Unit& marines = gs.units[kMarines];
    EXPECT_TRUE(is_damaged(marines, marines.models[0]));    // 1 wound left, Damaged 1
    EXPECT_FALSE(is_damaged(marines, marines.models[1]));   // 2 wounds left
    const WeaponSelection hurt = select_weapon_target(gs, marines.models[0].id, kBoltPistol, 0, gs.units[kGants].id);
    EXPECT_EQ(hurt.hit_modifier, -1);
    EXPECT_EQ(hurt.hit_modifier_rules, (std::vector<HitModifierRule>{HitModifierRule::Damaged}));
    const WeaponSelection whole = select_weapon_target(gs, marines.models[1].id, kBoltPistol, 0, gs.units[kGants].id);
    EXPECT_EQ(whole.hit_modifier, 0);
    EXPECT_TRUE(whole.hit_modifier_rules.empty());
    // A hit roll of 3 (BS 3+) misses for the damaged model and hits for the other.
    GameState a = gs;
    ScriptedDice three{3};
    const auto hurt_events = apply_action(a, Side::A, pistol_shot(a, 0), three);
    const auto hurt_hits = events_of<event::HitRollsMade>(hurt_events);
    ASSERT_EQ(hurt_hits.size(), 1u);
    EXPECT_EQ(hurt_hits[0].rolls.hits(), 0);
    GameState b = gs;
    ScriptedDice three_then_miss{3, 1};
    const auto whole_events = apply_action(b, Side::A, pistol_shot(b, 1), three_then_miss);
    const auto whole_hits = events_of<event::HitRollsMade>(whole_events);
    ASSERT_EQ(whole_hits.size(), 1u);
    EXPECT_EQ(whole_hits[0].rolls.hits(), 1);
}

TEST(R24_39_Damaged, MeleeAttacksToo) {
    GameState gs = after_successful_charge();
    gs.units[kMarines].abilities.push_back(make_ability_text("Damaged 1", "Test only (M117, D-119)."));
    gs.units[kMarines].models[0].wounds_remaining = 1;
    const auto declarations = first_melee_options(gs, gs.units[kMarines].id).declarations;
    const std::vector<WeaponSelection> sels = make_melee_selections(gs, declarations);
    ASSERT_FALSE(sels.empty());
    for (const WeaponSelection& s : sels) {
        EXPECT_EQ(s.hit_modifier, s.attacker == gs.units[kMarines].models[0].id ? -1 : 0);
    }
}

TEST(R24_39_Damaged, TheLowestInstanceAndPsychicWeaponsIgnoreIt) {
    GameState gs = damaged_marines();
    gs.units[kMarines].abilities.push_back(make_ability_text("Damaged 2", "Test only."));  // 24.02: the lowest X applies
    EXPECT_TRUE(is_damaged(gs.units[kMarines], gs.units[kMarines].models[0]));
    EXPECT_FALSE(is_damaged(gs.units[kMarines], gs.units[kMarines].models[1]));
    // 24.29 [PSYCHIC]: modifiers that worsen the hit roll are ignored.
    gs.units[kMarines].models[0].weapons[kBoltPistol].profiles[0].abilities.push_back(parse_weapon_ability("Psychic"));
    const WeaponSelection s = select_weapon_target(gs, gs.units[kMarines].models[0].id, kBoltPistol, 0, gs.units[kGants].id);
    EXPECT_EQ(s.hit_modifier, 0);
    // Without the ability a model with few wounds is not damaged.
    GameState plain = shoot_step_state();
    plain.units[kMarines].models[0].wounds_remaining = 1;
    EXPECT_FALSE(is_damaged(plain.units[kMarines], plain.units[kMarines].models[0]));
}

TEST(R24_39_Damaged, NetModifiersAreStillCappedAtMinusOne) {
    // D-011: a damaged attacker against an engaged MONSTER/VEHICLE target: -2 in all, capped at -1 at the hit roll.
    GameState gs = damaged_marines();
    WeaponSelection s = select_weapon_target(gs, gs.units[kMarines].models[0].id, kBoltPistol, 0, gs.units[kGants].id);
    s.hit_modifier -= 1;
    s.hit_modifier_rules.push_back(HitModifierRule::EngagedMonsterTarget);
    EXPECT_EQ(s.hit_modifier, -2);
    EXPECT_EQ(cap_hit_wound_modifier(s.hit_modifier), -1);
}

TEST(R24_39_Damaged, AnUnreadableInstanceIsReportedNotApplied) {
    GameState gs = shoot_step_state();
    gs.units[kMarines].abilities.push_back(make_ability_text("Damaged 1-5", "Test only."));
    gs.units[kMarines].models[0].wounds_remaining = 1;
    EXPECT_FALSE(is_damaged(gs.units[kMarines], gs.units[kMarines].models[0]));
    ScriptedDice three{3, 1};
    const auto events = apply_action(gs, Side::A, pistol_shot(gs, 0), three);
    const auto unreadable = events_of<event::UnreadableAbility>(events);
    ASSERT_EQ(unreadable.size(), 1u);
    EXPECT_EQ(unreadable[0], (event::UnreadableAbility{gs.units[kMarines].id, "Damaged 1-5", "24.39"}));
}

TEST(D119_Data, NoShippedDatasheetHasTheCoreAbilityDamaged) {
    // The Tyrannofex's own "Damaged: 1-5 Wounds Remaining" is its datasheet's ability, not 24.39 (D-105), so the
    // identity set is unchanged.
    for (const auto& path : unit_files()) {
        const Datasheet sheet = load_datasheet(path);
        EXPECT_EQ(damaged(sheet.abilities), std::nullopt) << path;
        for (const AbilityText& a : sheet.abilities) {
            const auto* u = a.ability ? std::get_if<unit_ability::Unknown>(&*a.ability) : nullptr;
            EXPECT_FALSE(u != nullptr && u->ability == "Damaged") << path;
        }
    }
}

TEST(D119_Serialization, TheDamagedHitModifierRoundTrips) {
    GameState gs = damaged_marines();
    const WeaponSelection s = select_weapon_target(gs, gs.units[kMarines].models[0].id, kBoltPistol, 0, gs.units[kGants].id);
    const Json j = s;
    EXPECT_EQ(j.at("hit_modifier_rules"), Json::parse(R"(["24.39"])"));
    EXPECT_EQ(j.get<WeaponSelection>(), s);
    EXPECT_EQ(Json(HitModifierRule::Damaged).get<HitModifierRule>(), HitModifierRule::Damaged);
}

// ==== D-119: the coverage check ====

namespace {

// D-119 part 3: the rule numbers with no test named after them, and why.
const std::map<std::string, std::string>& exemptions() {
    static const std::map<std::string, std::string> e{
        {"22.01", "aura abilities are datasheet abilities: Phase 4's effect layer (D-119 part 3)"},
        {"22.02", "faction abilities (army rules) are Phase 4's effect layer (D-119 part 3)"},
        {"22.03", "psychic abilities are datasheet abilities: Phase 4's effect layer (D-119 part 3)"},
        {"22.04", "wargear abilities are datasheet abilities: Phase 4's effect layer (D-119 part 3)"},
        {"22.05", "Plunging Fire stays out with the z axis: the user's answer of 2026-11-20 (D-119 part 3)"},
        {"23.03", "its only clause is Plunging Fire's (22.05), which stays out (D-119 part 3)"},
    };
    return e;
}

// Rule numbers outside docs/rules/00_index.md that tests are named after: the app's (docs/gdmissions).
const std::set<std::string>& app_numbers() {
    // D-105 / D-119 Damaged, D-118 Select Battle Size, D-140 Select Army Faction and Fill Your Army Roster, D-141 Start
    // Your Army Roster
    static const std::set<std::string> s{"24.39", "25.01", "25.02", "25.03", "25.04"};
    return s;
}

std::string text_of(const std::filesystem::path& p) {
    std::ifstream f(p, std::ios::binary);
    std::stringstream s;
    s << f.rdbuf();
    return s.str();
}

// The 156 rule numbers of the index, in order.
std::vector<std::string> index_rule_numbers() {
    std::vector<std::string> out;
    const std::regex line(R"(^\| (\d\d\.\d\d) \| )");
    std::istringstream in(text_of(repo_root() / "docs/rules/00_index.md"));
    std::string l;
    while (std::getline(in, l)) {
        std::smatch m;
        if (std::regex_search(l, m, line)) out.push_back(m[1].str());
    }
    return out;
}

// Every rule number a test is named after: GoogleTest suites R<NN>_<NN>_... in tests/ and the fetch tool's unittest
// classes in tools/test_*.py.
std::map<std::string, int> tested_rule_numbers() {
    std::map<std::string, int> out;
    std::vector<std::filesystem::path> files;
    for (const auto& e : std::filesystem::recursive_directory_iterator(repo_root() / "tests")) {
        if (e.is_regular_file() && e.path().extension() == ".cpp") files.push_back(e.path());
    }
    for (const auto& e : std::filesystem::directory_iterator(repo_root() / "tools")) {
        const std::string name = e.path().filename().string();
        if (e.is_regular_file() && name.rfind("test_", 0) == 0 && e.path().extension() == ".py") files.push_back(e.path());
    }
    std::sort(files.begin(), files.end());
    const std::regex cpp(R"(\bTEST(?:_F|_P)?\(\s*R(\d\d)_(\d\d)_)");
    const std::regex py(R"(\bclass R(\d\d)_(\d\d)_)");
    for (const auto& f : files) {
        const std::string text = text_of(f);
        const std::regex& re = f.extension() == ".py" ? py : cpp;
        for (auto it = std::sregex_iterator(text.begin(), text.end(), re); it != std::sregex_iterator(); ++it) {
            ++out[(*it)[1].str() + "." + (*it)[2].str()];
        }
    }
    return out;
}

}  // namespace

TEST(D119_Coverage, EveryRuleNumberHasTestsOrADecisionSayingWhyNot) {
    const std::vector<std::string> rules = index_rule_numbers();
    ASSERT_EQ(rules.size(), 156u);
    const std::map<std::string, int> tested = tested_rule_numbers();
    std::vector<std::string> missing;
    for (const std::string& r : rules) {
        const bool has_tests = tested.count(r) > 0;
        const bool exempt = exemptions().count(r) > 0;
        if (!has_tests && !exempt) missing.push_back(r);
        // An exempt rule that gains tests leaves the list (D-119 is updated with it).
        EXPECT_FALSE(has_tests && exempt) << r << " has tests and an exemption: " << exemptions().at(r);
    }
    std::string list;
    for (const std::string& r : missing) list += " " + r;
    EXPECT_TRUE(missing.empty()) << "rule numbers without tests or a decision:" << list;
    // Every exemption is a rule number of the index.
    for (const auto& [r, why] : exemptions()) {
        EXPECT_NE(std::find(rules.begin(), rules.end(), r), rules.end()) << r << ": " << why;
    }
}

TEST(D119_Coverage, EveryTestNamedAfterARuleNamesARealOne) {
    const std::vector<std::string> rules = index_rule_numbers();
    for (const auto& [r, count] : tested_rule_numbers()) {
        const bool known = std::find(rules.begin(), rules.end(), r) != rules.end() || app_numbers().count(r) > 0;
        EXPECT_TRUE(known) << "R" << r << ": " << count << " suite(s) named after a rule number that is neither in "
                           << "docs/rules/00_index.md nor one of the app's listed in D-119";
    }
}

// ==== D119_Replay: tests/replays/m117_phase_steps.json ====

namespace {

std::filesystem::path m117_path() { return repo_root() / "tests/replays/m117_phase_steps.json"; }

// M109's fixture with the Intercessors given "Damaged 1" and their sergeant at 1 wound, seed 117.
GameState m117_initial() {
    GameState gs = build_game_state(secure_fixture_json(), resolver());
    gs.units[kMarines].abilities.push_back(make_ability_text("Damaged 1", "Test only (M117, D-119): the app's 24.39."));
    gs.units[kMarines].models[0].wounds_remaining = 1;
    gs.dice.seed = 117;
    return gs;
}

// Battle round 1 played paced: every roll made, every window declined, every unit stationary; at Side A's Shoot step
// every Intercessor fires its Bolt Rifle (Saturation) at the Termagants. It stops at battle round 2's first decision.
Match m117_match(GameState initial) {
    Match match(std::move(initial), RollMode::Paced);
    bool shot = false;
    for (int guard = 0; guard < 2000; ++guard) {
        const GameState& gs = match.state();
        if (!gs.pending || gs.flow.battle_round == 2) break;
        GameAction a = neutral_action(gs);
        if (window_pending(gs)) {
            a = action::DeclineStratagems{};
        } else if (const auto* d = std::get_if<decision::RollDice>(&gs.pending->kind)) {
            a = action::RollDice{d->roll, d->unit};
        } else if (std::holds_alternative<decision::Shoot>(gs.pending->kind) && turn_side(gs) == Side::A && !shot) {
            action::Shoot s{gs.units[kMarines].id, ShootingType::Normal, {}};
            for (const Model& m : gs.units[kMarines].models) {
                s.shots.push_back(ShotDeclaration{m.id, kBoltRifle, kSaturation, gs.units[kGants].id});
            }
            a = s;
            shot = true;
        }
        const ValidationResult v = match.submit(gs.pending->side, a);
        if (!v.ok()) {
            ADD_FAILURE() << v.reasons.front();
            break;
        }
    }
    return match;
}

}  // namespace

TEST(D119_Replay, TheM117ReplayPlaysEveryPhaseStepWithADamagedSergeant) {
    const Replay saved = load_replay(m117_path());
    EXPECT_EQ(saved.format, kReplayFormatLastCoreStratagems);  // no format bump (D-119)
    const ReplayResult r = run_replay(saved, repo_root());
    ASSERT_TRUE(r.ok()) << *r.failed_step << ": " << r.reasons.front();
    EXPECT_EQ(replay_expectation(r.final_state), saved.expect);
    const Match match = m117_match(m117_initial());
    EXPECT_EQ(match.steps(), saved.steps);
    // Every phase of both turns started and ended, in order.
    std::vector<std::pair<Phase, Side>> started;
    std::vector<std::pair<Phase, Side>> ended;
    bool damaged = false;
    for (const GameEvent& e : match.events()) {
        if (const auto* p = std::get_if<event::PhaseStarted>(&e)) started.emplace_back(p->phase, p->side);
        if (const auto* p = std::get_if<event::PhaseEnded>(&e)) ended.emplace_back(p->phase, p->side);
        if (const auto* s = std::get_if<event::ShootingStarted>(&e)) {
            for (const WeaponSelection& sel : s->selections) {
                const bool rule = std::find(sel.hit_modifier_rules.begin(), sel.hit_modifier_rules.end(),
                                            HitModifierRule::Damaged) != sel.hit_modifier_rules.end();
                EXPECT_EQ(rule, sel.attacker == match.initial_state().units[kMarines].models[0].id);
                damaged = damaged || rule;
            }
        }
    }
    std::vector<std::pair<Phase, Side>> expected;
    for (const Side side : {Side::A, Side::B}) {
        for (const Phase p : {Phase::Command, Phase::Movement, Phase::Shooting, Phase::Charge, Phase::Fight}) {
            expected.emplace_back(p, side);
        }
    }
    // Battle round 2 has begun when the replay stops (its Command phase run, its Movement phase started).
    ASSERT_GE(started.size(), expected.size());
    ASSERT_GE(ended.size(), expected.size());
    using Phases = std::vector<std::pair<Phase, Side>>;
    EXPECT_EQ(Phases(started.begin(), started.begin() + 10), expected);
    EXPECT_EQ(Phases(ended.begin(), ended.begin() + 10), expected);
    EXPECT_EQ(match.state().flow.battle_round, 2);
    EXPECT_TRUE(damaged);
}

// Writes tests/replays/m117_phase_steps.json. Run on purpose only:
//   wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D119_Replay.DISABLED_RegenerateM117Replay
TEST(D119_Replay, DISABLED_RegenerateM117Replay) {
    const Match match = m117_match(m117_initial());
    const Replay replay = match.to_replay(
        "M117 (D-119): battle round 1 of M109's fixture (two objective markers, a rule that secures at the end of the "
        "Movement phase), seed 117, every phase's start and end steps; the Intercessors have the app's 24.39 Damaged 1 "
        "with their sergeant at 1 wound, so its Bolt Rifle shots have -1 to hit. Every other answer neutral (rolls made, "
        "windows declined); it stops at battle round 2's first decision.");
    const ReplayResult r = run_replay(replay, repo_root());
    ASSERT_TRUE(r.ok()) << *r.failed_step << ": " << r.reasons.front();
    save_replay(replay, m117_path());
}
