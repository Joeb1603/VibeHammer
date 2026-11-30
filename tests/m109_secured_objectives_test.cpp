// M109 (D-111): 14.03 Secured Objectives beyond state: what secures an objective (a rule "at the end of your <phase>
// phase, if this unit is controlling an objective, that objective is secured", as data: GameState::secure_rules) and
// what loses it (the opponent's level of control greater at the end of a phase), with 14.02.01 (control first at the
// end of a phase) and the FAQ's Q19 (an objective taken in that check can be secured). None of our datasheets has such
// a rule, so the tests use test-only ones (the fixture tests/data/scenarios/m109_secure_24x24.json).

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "core/data/datasheet.hpp"
#include "core/data/load_error.hpp"
#include "core/data/scenario_loader.hpp"
#include "core/dice/dice.hpp"
#include "core/engine/engine.hpp"
#include "core/engine/replay.hpp"
#include "core/rules/securing.hpp"
#include "core/serialization/engine_json.hpp"
#include "core/serialization/json.hpp"
#include "core/state/objectives.hpp"
#include "core/state/queries.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using wh40k::test::at;
using wh40k::test::decider;
using wh40k::test::events_of;
using wh40k::test::in;
using wh40k::test::neutral_action;
using wh40k::test::repo_root;
using Json = nlohmann::json;

namespace {

constexpr const char* kFixture = "tests/data/scenarios/m109_secure_24x24.json";
constexpr std::size_t kSouth = 0;
constexpr std::size_t kCentre = 1;
constexpr std::size_t kHold = 0;    // Test Hold: BATTLELINE, the end of your Movement phase
constexpr std::size_t kMuster = 1;  // Test Muster: Side B's army, the end of your Command phase
constexpr UnitId kMarines{1};
constexpr UnitId kGants{2};

GameState fixture() { return load_scenario(repo_root() / kFixture, repo_root()); }

Unit& unit(GameState& gs, UnitId id) { return *gs.find_unit(id); }
ObjectiveArea& area(GameState& gs, std::size_t i) { return gs.mission->objectives.at(i); }

// Every model of the unit in a row 1.4" apart, centred on (x, y).
void place(Unit& u, float x_in, float y_in) {
    for (std::size_t k = 0; k < u.models.size(); ++k) {
        const float col = static_cast<float>(k) - static_cast<float>(u.models.size() - 1) * 0.5f;
        u.models[k].position = at(x_in + col * 1.4f, y_in);
    }
}

// Keeps the first `n` models of the unit (the others leave the battlefield, as a test set-up).
void keep_models(Unit& u, std::size_t n) { u.models.resize(n); }

// Neutral answers until `done`, collecting the events.
template <typename Done>
std::vector<GameEvent> play_until(GameState& gs, Done done, int guard = 2000) {
    std::vector<GameEvent> events;
    for (int i = 0; i < guard && gs.pending && !done(gs); ++i) {
        auto e = apply_action(gs, decider(gs), neutral_action(gs));
        events.insert(events.end(), e.begin(), e.end());
    }
    EXPECT_TRUE(done(gs)) << (gs.pending ? describe(gs, *gs.pending) : std::string("no decision"));
    return events;
}

// `stage` of the turn of `side` in battle round `round`.
auto reached(Stage stage, Side side, int round = 1) {
    return [stage, side, round](const GameState& gs) {
        return gs.flow.stage == stage && turn_side(gs) == side && gs.flow.battle_round == round;
    };
}

std::vector<GameEvent> start_and_play_until(GameState& gs, Stage stage, Side side, int round = 1) {
    std::vector<GameEvent> events = start_game(gs);
    const std::vector<GameEvent> rest = play_until(gs, reached(stage, side, round));
    events.insert(events.end(), rest.begin(), rest.end());
    return events;
}

std::vector<GameEvent> append(std::vector<GameEvent> a, const std::vector<GameEvent>& b) {
    a.insert(a.end(), b.begin(), b.end());
    return a;
}

template <typename Pred>
std::ptrdiff_t index_of(const std::vector<GameEvent>& events, Pred pred) {
    const auto it = std::find_if(events.begin(), events.end(), pred);
    return it == events.end() ? -1 : it - events.begin();
}

std::ptrdiff_t secured_index(const std::vector<GameEvent>& events, std::size_t objective) {
    return index_of(events, [objective](const GameEvent& e) {
        const auto* s = std::get_if<event::ObjectiveSecured>(&e);
        return s != nullptr && s->objective == objective;
    });
}

std::ptrdiff_t phase_ended_index(const std::vector<GameEvent>& events, Phase phase) {
    return index_of(events, [phase](const GameEvent& e) {
        const auto* p = std::get_if<event::PhaseEnded>(&e);
        return p != nullptr && p->phase == phase;
    });
}

// The fixture played to the start of Side A's Shooting phase in battle round 1: the Intercessors (BATTLELINE, within
// range of South from the start) secured South at the end of the Movement phase.
GameState secured_south() {
    GameState gs = fixture();
    (void)start_and_play_until(gs, Stage::Shoot, Side::A);
    EXPECT_EQ(area(gs, kSouth).secured_by, Side::A);
    return gs;
}

}  // namespace

// ==== 14.03: what secures an objective ====

TEST(R14_03_SecuredObjectives, AUnitControllingAnObjectiveSecuresItAtTheEndOfItsPlayersMovementPhase) {
    GameState gs = fixture();
    // Controlled since the end of the Command phase (14.02), not yet secured.
    std::vector<GameEvent> events = start_and_play_until(gs, Stage::MoveUnits, Side::A);
    EXPECT_EQ(area(gs, kSouth).controller, Side::A);
    EXPECT_FALSE(area(gs, kSouth).secured_by.has_value());
    EXPECT_TRUE(events_of<event::ObjectiveSecured>(events).empty());
    events = append(events, play_until(gs, reached(Stage::Shoot, Side::A)));
    EXPECT_EQ(area(gs, kSouth).controller, Side::A);
    EXPECT_EQ(area(gs, kSouth).secured_by, Side::A);
    const auto secured = events_of<event::ObjectiveSecured>(events);
    ASSERT_EQ(secured.size(), 1u);
    EXPECT_EQ(secured.front(), (event::ObjectiveSecured{kSouth, "South", Side::A, kMarines, kHold, "Test Hold"}));
    EXPECT_EQ(event_rule(GameEvent{secured.front()}), "14.03");
    // 14.02.01: at the end of the phase, before the phase ends.
    EXPECT_LT(secured_index(events, kSouth), phase_ended_index(events, Phase::Movement));
    EXPECT_GT(secured_index(events, kSouth), phase_ended_index(events, Phase::Command));
}

TEST(R14_03_SecuredObjectives, AnObjectiveTakenInThatSameCheckCanBeSecuredFaqQ19) {
    GameState gs = fixture();
    (void)start_and_play_until(gs, Stage::MoveUnits, Side::A);
    place(unit(gs, kMarines), 12.0f, 12.0f);  // onto Centre, off South (as if moved)
    const std::vector<GameEvent> events = play_until(gs, reached(Stage::Shoot, Side::A));
    // Control first (14.02.01): A takes Centre and loses South (not secured, nobody in range), then Centre is secured.
    const auto taken = index_of(events, [](const GameEvent& e) {
        const auto* c = std::get_if<event::ObjectiveControlChanged>(&e);
        return c != nullptr && c->objective == kCentre && c->controller == Side::A;
    });
    ASSERT_GE(taken, 0);
    EXPECT_GT(secured_index(events, kCentre), taken);
    EXPECT_EQ(area(gs, kCentre).secured_by, Side::A);
    EXPECT_FALSE(area(gs, kSouth).controller.has_value());
    EXPECT_FALSE(area(gs, kSouth).secured_by.has_value());
    EXPECT_EQ(secured_index(events, kSouth), -1);
}

TEST(R14_03_SecuredObjectives, ARuleSecuresOnlyAtTheEndOfItsPhaseOfItsPlayersTurn) {
    GameState gs = fixture();
    gs.secure_rules.erase(gs.secure_rules.begin() + kMuster);  // Test Hold only
    place(unit(gs, kGants), 12.0f, 13.0f);                     // the Termagants (BATTLELINE) within range of Centre
    std::vector<GameEvent> events = start_and_play_until(gs, Stage::Shoot, Side::A);
    // "Your Movement phase": the end of Side A's Movement phase secures South for A, not Centre for B.
    EXPECT_EQ(area(gs, kCentre).controller, Side::B);
    EXPECT_FALSE(area(gs, kCentre).secured_by.has_value());
    EXPECT_EQ(area(gs, kSouth).secured_by, Side::A);
    // Not at the end of Side B's Command phase (Test Hold is timed at the Movement phase) ...
    events = play_until(gs, reached(Stage::MoveUnits, Side::B));
    EXPECT_FALSE(area(gs, kCentre).secured_by.has_value());
    // ... but at the end of Side B's Movement phase.
    events = play_until(gs, reached(Stage::Shoot, Side::B));
    EXPECT_EQ(area(gs, kCentre).secured_by, Side::B);
    const auto secured = events_of<event::ObjectiveSecured>(events);
    ASSERT_EQ(secured.size(), 1u);
    EXPECT_EQ(secured.front(), (event::ObjectiveSecured{kCentre, "Centre", Side::B, kGants, kHold, "Test Hold"}));
}

TEST(R14_03_SecuredObjectives, AnArmysRuleSecuresOnlyForItsOwnSide) {
    GameState gs = fixture();
    gs.secure_rules.erase(gs.secure_rules.begin() + kHold);  // Test Muster only (Side B, the Command phase)
    place(unit(gs, kGants), 12.0f, 13.0f);
    (void)start_and_play_until(gs, Stage::MoveUnits, Side::A);
    // The end of Side A's Command phase: Side A controls South, but Test Muster is Side B's rule.
    EXPECT_EQ(area(gs, kSouth).controller, Side::A);
    EXPECT_FALSE(area(gs, kSouth).secured_by.has_value());
    const std::vector<GameEvent> events = play_until(gs, reached(Stage::MoveUnits, Side::B));
    EXPECT_FALSE(area(gs, kSouth).secured_by.has_value());
    EXPECT_EQ(area(gs, kCentre).secured_by, Side::B);  // the end of Side B's Command phase
    const auto secured = events_of<event::ObjectiveSecured>(events);
    ASSERT_EQ(secured.size(), 1u);
    EXPECT_EQ(secured.front(), (event::ObjectiveSecured{kCentre, "Centre", Side::B, kGants, 0, "Test Muster"}));
}

TEST(R14_03_SecuredObjectives, AUnitThatIsNotControllingItOrHasNoSuchRuleSecuresNothing) {
    {
        // 01.07: a battle-shocked unit's OC is '-', so it controls nothing (14.02) and secures nothing.
        GameState gs = fixture();
        (void)start_and_play_until(gs, Stage::MoveUnits, Side::A);
        unit(gs, kMarines).battle_shocked = true;
        const std::vector<GameEvent> events = play_until(gs, reached(Stage::Shoot, Side::A));
        EXPECT_TRUE(events_of<event::ObjectiveSecured>(events).empty());
        EXPECT_FALSE(area(gs, kSouth).secured_by.has_value());
        EXPECT_FALSE(area(gs, kSouth).controller.has_value());
    }
    {
        // A rule for units with a keyword the Intercessors don't have.
        GameState gs = fixture();
        gs.secure_rules[kHold].keywords = {"Vehicle"};
        const std::vector<GameEvent> events = start_and_play_until(gs, Stage::Shoot, Side::A);
        EXPECT_TRUE(events_of<event::ObjectiveSecured>(events).empty());
        EXPECT_EQ(area(gs, kSouth).controller, Side::A);
        EXPECT_FALSE(area(gs, kSouth).secured_by.has_value());
    }
    {
        // No rules: nothing is ever secured (every older game).
        GameState gs = fixture();
        gs.secure_rules.clear();
        const std::vector<GameEvent> events = start_and_play_until(gs, Stage::Shoot, Side::A);
        EXPECT_TRUE(events_of<event::ObjectiveSecured>(events).empty());
    }
}

TEST(R14_03_SecuredObjectives, AnObjectiveAlreadySecuredIsNotSecuredAgain) {
    GameState gs = secured_south();
    const std::vector<GameEvent> events = play_until(gs, reached(Stage::Shoot, Side::A, 2));
    EXPECT_EQ(secured_index(events, kSouth), -1);  // the Intercessors still control it at the end of round 2's phase
    EXPECT_EQ(area(gs, kSouth).secured_by, Side::A);
}

TEST(R14_03_SecuredObjectives, TheQueryNamesTheFirstControllingUnitAndItsFirstRule) {
    GameState gs = fixture();
    (void)start_game(gs);  // control at the end of Side A's Command phase: South is Side A's
    ASSERT_EQ(area(gs, kSouth).controller, Side::A);
    EXPECT_EQ(objectives_to_secure(gs, Phase::Movement, Side::A), (std::vector<SecureCandidate>{{kSouth, kMarines, kHold}}));
    EXPECT_TRUE(objectives_to_secure(gs, Phase::Command, Side::A).empty());   // Test Muster is Side B's
    EXPECT_TRUE(objectives_to_secure(gs, Phase::Movement, Side::B).empty());  // Side B controls nothing
    // Two rules at the same timing: the first that the unit has.
    SecureRule any;
    any.name = "Test Any";
    gs.secure_rules.insert(gs.secure_rules.begin(), any);
    EXPECT_EQ(objectives_to_secure(gs, Phase::Movement, Side::A), (std::vector<SecureCandidate>{{kSouth, kMarines, 0}}));
    EXPECT_EQ(unit_secure_rules(gs, unit(gs, kMarines)), (std::vector<std::size_t>{0, 1}));
    EXPECT_EQ(unit_secure_rules(gs, unit(gs, kGants)), (std::vector<std::size_t>{0, 1, 2}));
    // Already secured by Side A: nothing more to secure.
    area(gs, kSouth).secured_by = Side::A;
    EXPECT_TRUE(objectives_to_secure(gs, Phase::Movement, Side::A).empty());
    // Without a mission's objectives, nothing.
    gs.mission.reset();
    EXPECT_TRUE(objectives_to_secure(gs, Phase::Movement, Side::A).empty());
}

// ==== 14.03: what keeps it, and what loses it ====

TEST(R14_03_SecuredObjectives, ItRemainsUnderTheirControlOnceTheyNoLongerHaveUnitsWithinRange) {
    GameState gs = secured_south();
    place(unit(gs, kMarines), 4.0f, 12.0f);  // nobody within range of South now
    const std::vector<GameEvent> events = play_until(gs, reached(Stage::Charge, Side::A));
    EXPECT_EQ(area(gs, kSouth).controller, Side::A);
    EXPECT_EQ(area(gs, kSouth).secured_by, Side::A);
    EXPECT_TRUE(events_of<event::SecuredObjectiveLost>(events).empty());
    EXPECT_TRUE(events_of<event::ObjectiveControlChanged>(events).empty());
}

TEST(R14_03_SecuredObjectives, OnEqualLevelsOfControlItStaysTheirs) {
    GameState gs = secured_south();
    // As many Termagants within range of South as the Intercessors' level: equal levels.
    const int marines_level = level_of_control(gs, area(gs, kSouth))[0];
    ASSERT_GT(marines_level, 0);
    Unit& g = unit(gs, kGants);
    const int each = g.models.front().characteristics.objective_control.value_or(0);
    ASSERT_GT(each, 0);
    ASSERT_EQ(marines_level % each, 0);
    keep_models(g, static_cast<std::size_t>(marines_level / each));
    place(g, 12.0f, 3.0f);
    ASSERT_EQ(level_of_control(gs, area(gs, kSouth)), (std::array<int, 2>{marines_level, marines_level}));
    const std::vector<GameEvent> events = play_until(gs, reached(Stage::Charge, Side::A));
    EXPECT_EQ(area(gs, kSouth).controller, Side::A);
    EXPECT_EQ(area(gs, kSouth).secured_by, Side::A);
    EXPECT_TRUE(events_of<event::SecuredObjectiveLost>(events).empty());
}

TEST(R14_03_SecuredObjectives, InAGameItIsLostWhenTheOpponentsLevelIsGreaterAtTheEndOfAPhase) {
    GameState gs = secured_south();
    place(unit(gs, kMarines), 4.0f, 12.0f);
    Unit& g = unit(gs, kGants);
    keep_models(g, 1);
    place(g, 12.0f, 4.0f);
    const int b = level_of_control(gs, area(gs, kSouth))[1];
    ASSERT_GT(b, 0);
    const std::vector<GameEvent> events = play_until(gs, reached(Stage::Charge, Side::A));
    EXPECT_EQ(area(gs, kSouth).controller, Side::B);
    EXPECT_FALSE(area(gs, kSouth).secured_by.has_value());
    const auto lost = events_of<event::SecuredObjectiveLost>(events);
    ASSERT_EQ(lost.size(), 1u);
    EXPECT_EQ(lost.front(), (event::SecuredObjectiveLost{kSouth, "South", Side::A, {0, b}}));
    EXPECT_EQ(event_rule(GameEvent{lost.front()}), "14.03");
    const auto lost_at = index_of(events, [](const GameEvent& e) { return std::holds_alternative<event::SecuredObjectiveLost>(e); });
    const auto changed_at = index_of(events, [](const GameEvent& e) {
        const auto* c = std::get_if<event::ObjectiveControlChanged>(&e);
        return c != nullptr && c->objective == kSouth;
    });
    ASSERT_GE(changed_at, 0);
    EXPECT_LT(lost_at, changed_at);  // the loss, then the new controller
    EXPECT_LT(changed_at, phase_ended_index(events, Phase::Shooting));
}

TEST(R14_03_SecuredObjectives, TheMissionScoresASecuredObjectiveWithNobodyThere) {
    GameState gs = secured_south();
    place(unit(gs, kMarines), 4.0f, 12.0f);
    const std::vector<GameEvent> events = play_until(gs, reached(Stage::MoveUnits, Side::A, 2));
    const auto scored = events_of<event::VictoryPointsScored>(events);
    ASSERT_EQ(scored.size(), 1u);
    EXPECT_EQ(scored.front().side, Side::A);
    EXPECT_EQ(scored.front().objective, kSouth);
    EXPECT_EQ(scored.front().vp, 2);
}

// ==== D-111: the rules as data ====

TEST(D111_Data, TheFixtureScenarioLoadsItsRules) {
    const GameState gs = fixture();
    ASSERT_EQ(gs.secure_rules.size(), 2u);
    EXPECT_EQ(gs.secure_rules[kHold].name, "Test Hold");
    EXPECT_EQ(gs.secure_rules[kHold].at_end_of, Phase::Movement);
    EXPECT_EQ(gs.secure_rules[kHold].keywords, std::vector<std::string>{"Battleline"});
    EXPECT_FALSE(gs.secure_rules[kHold].side.has_value());
    EXPECT_EQ(gs.secure_rules[kMuster].name, "Test Muster");
    EXPECT_EQ(gs.secure_rules[kMuster].at_end_of, Phase::Command);
    EXPECT_EQ(gs.secure_rules[kMuster].side, Side::B);
    EXPECT_TRUE(gs.secure_rules[kMuster].keywords.empty());
    EXPECT_EQ(secure_rule_timing_text(gs.secure_rules[kHold]), "the end of your Movement phase");
    // Every shipped scenario has none.
    for (const char* file : {"data/scenarios/v1_skirmish.json", "data/scenarios/incursion_objectives_44x60.json",
                             "data/scenarios/incursion_terrain_44x60.json"}) {
        EXPECT_TRUE(load_scenario(repo_root() / file, repo_root()).secure_rules.empty()) << file;
    }
}

TEST(D111_Data, BadRulesAreRefusedAtLoad) {
    const auto refused = [](Json rules, bool mission = true) {
        Json scenario = read_json_file(repo_root() / kFixture);
        scenario["secure_rules"] = std::move(rules);
        if (!mission) {
            scenario.erase("mission");
            scenario.erase("result");
        }
        try {
            (void)build_game_state(scenario,
                                   [](const std::string& f) { return load_datasheet(repo_root() / f); });
        } catch (const DataError& e) {
            return std::string(e.what());
        }
        return std::string();
    };
    const auto one = [](const char* text) { return Json::array({Json::parse(text)}); };
    EXPECT_NE(refused(one(R"({"at_end_of":"Movement"})")), "");  // no name
    EXPECT_NE(refused(one(R"({"name":""})")).find("D-111"), std::string::npos);
    EXPECT_NE(refused(one(R"({"name":"A","at_end_of":"Deployment"})")).find("D-111"), std::string::npos);
    EXPECT_NE(refused(one(R"({"name":"A","at_end_of":"None"})")).find("D-111"), std::string::npos);
    EXPECT_NE(refused(one(R"({"name":"A","side":"C"})")).find("D-111"), std::string::npos);
    EXPECT_NE(refused(one(R"({"name":"A","keywords":[""]})")).find("D-111"), std::string::npos);
    EXPECT_NE(refused(one(R"({"name":"A","extra":1})")).find("D-111"), std::string::npos);
    EXPECT_NE(refused(Json::parse(R"([{"name":"A"},{"name":"A"}])")).find("D-111"), std::string::npos);
    EXPECT_NE(refused(Json::parse(R"({"name":"A"})")).find("D-111"), std::string::npos);  // not a list
    EXPECT_NE(refused(one(R"({"name":"A"})"), false).find("D-111"), std::string::npos);   // no mission
    EXPECT_EQ(refused(one(R"({"name":"A"})")), "");
    EXPECT_EQ(refused(one(R"({"name":"A","at_end_of":"Fight","side":"A","keywords":["Infantry"],"text":"t"})")), "");
}

TEST(D111_Serialization, TheRulesAndASecuredObjectiveRoundTrip) {
    const GameState gs = secured_south();
    const Json j = gs;
    ASSERT_TRUE(j.contains("secure_rules"));
    EXPECT_EQ(j.at("secure_rules").at(1).at("side"), "B");
    EXPECT_EQ(j.at("secure_rules").at(1).at("at_end_of"), "Command");
    EXPECT_FALSE(j.at("secure_rules").at(0).contains("side"));
    EXPECT_EQ(j.at("mission").at("objectives").at(kSouth).at("secured_by"), "A");
    EXPECT_EQ(j.get<GameState>(), gs);
    // A state without rules has no "secure_rules": every older file reads and writes as before.
    GameState plain = fixture();
    plain.secure_rules.clear();
    EXPECT_FALSE(Json(plain).contains("secure_rules"));
    EXPECT_EQ(Json(plain).get<GameState>(), plain);
    // The state JSON checks the rules as the loader does.
    Json bad = j;
    bad.erase("mission");
    bad.erase("result_rule");
    try {
        (void)bad.get<GameState>();
        ADD_FAILURE() << "a state with rules and no mission was accepted";
    } catch (const DataError& e) {
        EXPECT_NE(std::string(e.what()).find("D-111"), std::string::npos) << e.what();
    }
}

TEST(D111_Serialization, TheEventsRoundTrip) {
    const std::vector<GameEvent> events{event::ObjectiveSecured{1, "Centre", Side::B, UnitId{2}, 1, "Test Muster"},
                                        event::SecuredObjectiveLost{0, "South", Side::A, {1, 3}}};
    for (const GameEvent& e : events) {
        EXPECT_EQ(Json(e).get<GameEvent>(), e);
        EXPECT_EQ(event_rule(e), "14.03");
    }
    EXPECT_EQ(event_name(events[0]), "ObjectiveSecured");
    EXPECT_EQ(event_name(events[1]), "SecuredObjectiveLost");
}

// ==== D111_Replay: tests/replays/m109_secure.json ====

namespace {

const std::filesystem::path kM109Replay = std::filesystem::path(WH40K_REPLAY_DIR) / "m109_secure.json";

// The M109 replay: the fixture. Battle round 1, Side A: the Intercessors (within range of South) remain stationary and
// secure South at the end of the Movement phase (Test Hold); every other step ends with nothing done. Side B: the
// Termagants remain stationary. Battle round 2, Side A: South scores in the Command phase; the Intercessors make a
// Normal move 5" north, off South and onto Centre: at the end of the Movement phase South stays secured and Side A's
// with nobody there, and Centre, taken in that check, is secured too (FAQ Q19). Stops at Side A's Shoot step. Built inline (format 1) and saved through with_roll_steps (format 6). `problem`: the first refused
// step.
Replay m109_replay(std::string& problem) {
    Replay r;
    r.description =
        "M109 (D-111): 14.03 Secured Objectives on the fixture tests/data/scenarios/m109_secure_24x24.json (V1's armies "
        "with two objective markers, South and Centre, and two test-only rules that secure objectives: Test Hold, "
        "BATTLELINE units at the end of your Movement phase; Test Muster, Side B's army at the end of your Command "
        "phase). Battle round 1: the Intercessors (unit 1, within range of South) remain stationary and secure South "
        "at the end of the Movement phase; the Termagants (unit 2) remain stationary. Battle round 2: Side A scores "
        "South, the Intercessors move 5\" north, off South (which stays secured and Side A's) and onto Centre, which "
        "they take and secure at the end of the Movement phase (FAQ Q19). Stops at Side A's Shoot step.";
    r.initial.scenario = kFixture;
    r.initial.seed = 109;
    GameState g = fixture();
    g.dice.seed = 109;
    (void)start_game(g);
    bool failed = false;
    const auto act = [&](const GameAction& a) {
        if (failed || !g.pending) {
            failed = true;
            return;
        }
        const Side side = decider(g);
        const ValidationResult v = validate_action(g, side, a);
        if (!v.ok()) {
            if (problem.empty()) problem = v.reasons.front();
            failed = true;
            return;
        }
        r.steps.push_back(ReplayStep{side, a});
        (void)apply_action(g, side, a);
    };
    const auto neutral_until = [&](auto done) {
        for (int i = 0; i < 400 && !failed && g.pending && !done(g); ++i) act(neutral_action(g));
    };
    const auto move_units = [](Side side, int round) {
        return [side, round](const GameState& s) {
            return s.flow.stage == Stage::MoveUnits && turn_side(s) == side && s.flow.battle_round == round;
        };
    };
    neutral_until(move_units(Side::A, 1));
    act(action::StartMove{kMarines, MoveType::RemainStationary, std::nullopt});
    neutral_until(move_units(Side::B, 1));
    act(action::StartMove{kGants, MoveType::RemainStationary, std::nullopt});
    neutral_until(move_units(Side::A, 2));
    act(action::StartMove{kMarines, MoveType::Normal, std::nullopt});
    if (!failed) {
        for (const Model& m : g.find_unit(kMarines)->models) {
            act(action::ProposeModelMove{m.id, {Position{m.position.x, m.position.y + in(5.0f), 0.0f}}});
        }
        act(action::CommitUnitMove{});
    }
    neutral_until([](const GameState& s) { return s.pending && std::holds_alternative<decision::Shoot>(s.pending->kind); });
    r.expect = replay_expectation(g);
    return r;
}

}  // namespace

TEST(D111_Replay, SouthIsSecuredScoredAndHeldWithNobodyThereAndCentreIsSecured) {
    const Replay saved = load_replay(kM109Replay);
    EXPECT_EQ(saved.format, kReplayFormatPreBattle);  // no format bump (D-111 part 6)
    const ReplayResult run = run_replay(saved, repo_root());
    ASSERT_TRUE(run.ok()) << "step " << *run.failed_step << ": " << run.reasons.front();
    EXPECT_EQ(replay_expectation(run.final_state), saved.expect);
    const auto secured = events_of<event::ObjectiveSecured>(run.events);
    ASSERT_EQ(secured.size(), 2u);
    EXPECT_EQ(secured[0], (event::ObjectiveSecured{kSouth, "South", Side::A, kMarines, kHold, "Test Hold"}));
    EXPECT_EQ(secured[1], (event::ObjectiveSecured{kCentre, "Centre", Side::A, kMarines, kHold, "Test Hold"}));
    EXPECT_TRUE(events_of<event::SecuredObjectiveLost>(run.events).empty());
    const auto scored = events_of<event::VictoryPointsScored>(run.events);
    ASSERT_EQ(scored.size(), 1u);
    EXPECT_EQ(scored.front().objective, kSouth);
    const GameState& end = run.final_state;
    EXPECT_EQ(end.flow.battle_round, 2);
    EXPECT_EQ(end.pending, (PendingDecision{Side::A, decision::Shoot{}}));
    EXPECT_EQ(end.mission->objectives[kSouth].controller, Side::A);
    EXPECT_EQ(end.mission->objectives[kSouth].secured_by, Side::A);
    EXPECT_EQ(level_of_control(end, end.mission->objectives[kSouth])[0], 0);  // nobody there
    EXPECT_EQ(end.mission->objectives[kCentre].secured_by, Side::A);
    std::string problem;
    const Replay again = m109_replay(problem);
    EXPECT_TRUE(problem.empty()) << problem;
    // M112 (D-114): both as format 7 (the file stays format 6, converted at load).
    EXPECT_EQ(Json(with_roll_steps(again, repo_root())).dump(2), Json(with_roll_steps(saved, repo_root())).dump(2));
}

// Writes tests/replays/m109_secure.json. Run on purpose only:
//   wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D111_Replay.DISABLED_RegenerateM109Replay
TEST(D111_Replay, DISABLED_RegenerateM109Replay) {
    std::string problem;
    const Replay r = m109_replay(problem);
    ASSERT_TRUE(problem.empty()) << problem << " (after " << r.steps.size() << " steps)";
    const Replay paced = with_roll_steps(r, repo_root());
    const ReplayResult run = run_replay(paced, repo_root());
    ASSERT_TRUE(run.ok()) << "step " << *run.failed_step << ": " << run.reasons.front();
    save_replay(paced, kM109Replay);
}
