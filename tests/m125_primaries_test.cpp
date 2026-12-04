// M125 (D-127): the Disruption deck: five primary mission cards as data files (data/missions/primaries/disruption/),
// with their actions, read by their rows in the scoring language (D-123), Locate and Deny's start-of-battle rule (D-124)
// and their actions (D-122): with M123's and M124's, every primary card is in. Each MC_ test names its card
// (docs/gdmissions/missions/primary_disruption.md) and checks each of a block's rows against a game set up for it, as
// M124's: the fixture at Side A's first Shoot step, every unit parked by hand, the markers and tags of the start of the
// battle cleared, with control, the turn history, tags, markers and units set as the row reads them. D127_Matrix loads
// every pair of the matrix as a mission's primaries. D127_Engine plays the fixture's pair (Extract Relic for Side A
// against Locate and Deny for Side B, which share Sensor Sweep) from Locate and Deny's markers to Side A's sensor sweep.

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <map>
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
#include "core/engine/engine.hpp"
#include "core/engine/mission_state.hpp"
#include "core/engine/replay.hpp"
#include "core/rules/scoring.hpp"
#include "core/rules/unit_actions.hpp"
#include "core/serialization/json.hpp"
#include "core/state/mission_queries.hpp"
#include "core/state/objectives.hpp"
#include "core/state/queries.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using wh40k::test::decider;
using wh40k::test::events_of;
using wh40k::test::in;
using wh40k::test::neutral_action;
using wh40k::test::repo_root;
using wh40k::test::skip_scout_moves;
using Json = nlohmann::json;

namespace {

constexpr const char* kFixture = "tests/data/scenarios/m125_primaries_44x60.json";
constexpr const char* kMission = "tests/data/missions/m125_primaries.json";

constexpr std::uint32_t kCentre = 0;  // central objective at (22", 30"), 12" across, in both territories
constexpr std::uint32_t kAHome = 1;   // Side A's home objective at (22", 6")
constexpr std::uint32_t kBHome = 2;   // Side B's home objective at (22", 54")
constexpr std::uint32_t kSwRuin = 3;  // the South-west ruin's terrain area, (4"-14", 18"-24"), in Side A's territory
constexpr std::uint32_t kNeRuin = 4;  // the North-east ruin's terrain area, in Side B's deployment zone

GameState fixture() { return load_scenario(repo_root() / kFixture, repo_root()); }

PrimaryCardFile card(const std::string& name, Side side = Side::A) {
    return load_primary_card(repo_root() / "data/missions/primaries/disruption" / (name + ".json"), side);
}

std::vector<UnitId> units_of(const GameState& gs, Side side) {
    std::vector<UnitId> out;
    for (const Unit& u : gs.units) {
        if (u.side == side) out.push_back(u.id);
    }
    return out;
}

UnitId unit_named(const GameState& gs, Side side, const std::string& name) {
    for (const Unit& u : gs.units) {
        if (u.side == side && u.name == name) return u.id;
    }
    ADD_FAILURE() << "no unit " << name;
    return UnitId{0};
}

// Moves every model of the unit by hand into rows of five centred on (x", y"), 0.25" apart (as M122's).
void put(GameState& gs, UnitId id, float x_in, float y_in) {
    Unit* u = gs.find_unit(id);
    ASSERT_NE(u, nullptr);
    float size = 0.0f;
    for (const Model& m : u->models) size = std::max({size, m.base.diameter_mm, m.base.length_mm});
    const float step = size + in(0.25f);
    const std::size_t n = u->models.size();
    const std::size_t cols = std::min<std::size_t>(n, 5);
    const std::size_t rows = (n + 4) / 5;
    for (std::size_t i = 0; i < n; ++i) {
        const float dx = (static_cast<float>(i % 5) - static_cast<float>(cols - 1) / 2.0f) * step;
        const float dy = (static_cast<float>(i / 5) - static_cast<float>(rows - 1) / 2.0f) * step;
        u->models[i].position = Position{in(x_in) + dx, in(y_in) + dy, 0.0f};
    }
}

// Every unit by hand in its own half, clear of every terrain feature, as M124's: Side A's along the long centre line
// (x 22", y 10" to 21"), Side B's in rows at y 52" and 47" (x 6", 14", 30", 38") and the ninth at (22", 43"). None is
// within range of an objective or within a terrain area unless the test moves it.
void park(GameState& gs, Side side) {
    constexpr float kAY[] = {10.0f, 12.6f, 15.2f, 18.0f, 21.0f};
    constexpr float kBX[] = {6.0f, 14.0f, 30.0f, 38.0f};
    std::size_t i = 0;
    for (const UnitId id : units_of(gs, side)) {
        if (side == Side::A) put(gs, id, 22.0f, kAY[i % 5]);
        else if (i < 8) put(gs, id, kBX[i % 4], i < 4 ? 52.0f : 47.0f);
        else put(gs, id, 22.0f, 43.0f);
        ++i;
    }
}

// The fixture at Side A's first Shoot step (every unit set up at the engine's proposal, the scout moves skipped, Locate
// and Deny's selection answered neutrally), every unit parked, no objective controlled.
GameState play_to_shoot_step() {
    GameState gs = fixture();
    (void)start_game(gs);
    for (int guard = 0; guard < 64 && gs.pending && std::holds_alternative<decision::DeployUnits>(gs.pending->kind);
         ++guard) {
        (void)apply_action(gs, gs.pending->side, legal_actions(gs, gs.pending->side).front());
    }
    (void)skip_scout_moves(gs);
    wh40k::test::play_neutral_until(gs, [](const GameState& g) {
        return g.flow.stage == Stage::Shoot && turn_side(g) == Side::A;
    });
    EXPECT_EQ(gs.flow.stage, Stage::Shoot);
    park(gs, Side::A);
    park(gs, Side::B);
    for (ObjectiveArea& o : gs.mission->objectives) o.controller.reset();
    return gs;
}

// As play_to_shoot_step, with Locate and Deny's markers removed: the row tests set every marker themselves.
GameState shoot_step() {
    GameState gs = play_to_shoot_step();
    gs.mission->state->markers.clear();
    gs.mission->state->tags.clear();
    return gs;
}

void control(GameState& gs, std::initializer_list<std::pair<std::uint32_t, Side>> now) {
    for (ObjectiveArea& o : gs.mission->objectives) o.controller.reset();
    for (const auto& [o, s] : now) gs.mission->objectives[o].controller = s;
}

// Another unit of `side` recorded as destroyed in battle turn `turn` (this one by default), having started the turn
// within range of `started` and within the terrain areas `areas`.
void destroyed(GameState& gs, Side side, std::vector<std::size_t> started = {}, std::vector<std::size_t> areas = {},
               std::optional<int> turn = std::nullopt) {
    DestroyedUnit d;
    const std::vector<DestroyedUnit>& done = gs.mission->state->history.destroyed_units;
    for (const Unit& u : gs.units) {
        if (u.side == side &&
            std::none_of(done.begin(), done.end(), [&u](const DestroyedUnit& x) { return x.unit == u.id; })) {
            d.unit = u.id;
            break;
        }
    }
    d.side = side;
    d.turn = turn.value_or(battle_turn(gs));
    d.started_within_range_of = std::move(started);
    d.started_within_areas = std::move(areas);
    gs.mission->state->history.destroyed_units.push_back(d);
}

std::size_t action_index(const GameState& gs, const std::string& name) {
    for (std::size_t i = 0; i < gs.actions.size(); ++i) {
        if (gs.actions[i].name == name) return i;
    }
    ADD_FAILURE() << "no action " << name;
    return 0;
}

void marker(GameState& gs, Side owner, const MissionSubject& place) { (void)place_operation_marker(gs, owner, place); }

// A tag of Side A's for the battle, made now (add_tag dates it) or re-dated by hand to battle turn `turn`.
void tag(GameState& gs, const std::string& name, const MissionSubject& subject, std::optional<int> turn = std::nullopt) {
    (void)add_tag(gs, MissionTag{name, subject, Side::A, TagLifetime::Battle, 0, std::nullopt});
    if (!turn) return;
    for (MissionTag& t : gs.mission->state->tags) {
        if (t.name == name && t.subject == subject) t.turn = *turn;
    }
}

// A fourth objective by hand at (8", 30") (west of the Centre, straddling the territory line), of kind `kind`.
std::uint32_t fourth_objective(GameState& gs, ObjectiveKind kind) {
    ObjectiveArea o = gs.mission->objectives[kCentre];
    o.name = "Fourth";
    o.centre = Position{in(8), in(30), 0.0f};
    o.kind = kind;
    gs.mission->objectives.push_back(o);
    return static_cast<std::uint32_t>(gs.mission->objectives.size() - 1);
}

// Each row's VP of block `b` of the card, for Side A now.
std::vector<int> vp(const GameState& gs, const PrimaryCardFile& c, std::size_t b) {
    std::vector<int> out;
    for (const RowOutcome& r : evaluate_block(gs, Side::A, c.card.blocks.at(b))) out.push_back(r.vp);
    return out;
}

using V = std::vector<int>;

}  // namespace

// ==== D127_Files: the five card files and the whole matrix ====

TEST(D127_Files, TheDisruptionDeckHasACardAgainstEveryDisposition) {
    std::vector<ForceDisposition> opponents;
    for (const auto& f : std::filesystem::directory_iterator(repo_root() / "data/missions/primaries/disruption")) {
        const PrimaryCardFile c = load_primary_card(f.path(), Side::A);
        EXPECT_EQ(c.deck, ForceDisposition::Disruption);
        opponents.push_back(c.opponent_deck);
    }
    std::sort(opponents.begin(), opponents.end());
    EXPECT_EQ(opponents, std::vector<ForceDisposition>(kForceDispositions.begin(), kForceDispositions.end()));
}

TEST(D127_Matrix, EveryPairOfTheMatrixLoadsAsAMissionsPrimaries) {
    // Each card file, by its deck and opponent: all 25 of the matrix.
    std::map<std::pair<ForceDisposition, ForceDisposition>, std::string> files;
    for (const auto& dir : std::filesystem::directory_iterator(repo_root() / "data/missions/primaries")) {
        for (const auto& f : std::filesystem::directory_iterator(dir.path())) {
            const PrimaryCardFile c = load_primary_card(f.path(), Side::A);
            files[{c.deck, c.opponent_deck}] =
                std::filesystem::relative(f.path(), repo_root()).generic_string();
        }
    }
    ASSERT_EQ(files.size(), 25u);
    const Json scenario = read_json_file(repo_root() / kFixture);
    for (const ForceDisposition a : kForceDispositions) {
        for (const ForceDisposition b : kForceDispositions) {
            SCOPED_TRACE(std::string(force_disposition_name(a)) + " against " + std::string(force_disposition_name(b)));
            Json mission = read_json_file(repo_root() / kMission);
            mission["primaries"] = Json{{"A", files.at({a, b})}, {"B", files.at({b, a})}};
            const GameState gs = build_game_state(
                scenario, [](const std::string& f) { return load_datasheet(repo_root() / f); },
                [&mission](const std::string& f) {
                    return f == kMission ? mission : read_json_file(repo_root() / f);
                });
            ASSERT_EQ(gs.mission->cards.size(), 2u);
            EXPECT_EQ(gs.mission->cards[0].side, Side::A);
            EXPECT_EQ(gs.mission->cards[1].side, Side::B);
            // Each action name once: a mirror match's, and an action both cards have, is one both players perform.
            std::vector<std::string> names;
            for (const ActionDefinition& d : gs.actions) names.push_back(d.name);
            std::sort(names.begin(), names.end());
            EXPECT_EQ(std::adjacent_find(names.begin(), names.end()), names.end());
        }
    }
}

TEST(D127_Files, TheFixturesPairSharesSensorSweep) {
    const GameState gs = fixture();
    ASSERT_EQ(gs.mission->cards.size(), 2u);
    EXPECT_EQ(gs.mission->cards[0].name, "Extract Relic");
    EXPECT_EQ(gs.mission->cards[1].name, "Locate and Deny");
    ASSERT_EQ(gs.actions.size(), 1u);
    EXPECT_EQ(gs.actions[0].name, "Sensor Sweep");
    EXPECT_FALSE(gs.actions[0].side);  // both players'
}

TEST(D127_Files, EachActionIsM120sDefinitionWithAnEffectLabelOfOurOwn) {
    const Json m120 = read_json_file(repo_root() / "tests/data/scenarios/m120_card_actions_44x60.json");
    for (const char* name : {"death_trap", "locate_and_deny", "smoke_and_mirrors"}) {
        SCOPED_TRACE(name);
        const Json file = read_json_file(repo_root() / "data/missions/primaries/disruption" / (std::string(name) + ".json"));
        ASSERT_EQ(file.at("actions").size(), 1u);
        Json mine = file.at("actions")[0];
        const auto it = std::find_if(m120.at("actions").begin(), m120.at("actions").end(),
                                     [&mine](const Json& a) { return a.at("name") == mine.at("name"); });
        ASSERT_NE(it, m120.at("actions").end());
        Json tested = *it;
        EXPECT_NE(mine.at("effect"), tested.at("effect"));
        mine.erase("effect");
        tested.erase("effect");
        tested.erase("side");
        EXPECT_EQ(mine, tested);
    }
    EXPECT_TRUE(card("delaying_action").actions.empty());
    EXPECT_TRUE(card("outmanoeuvre").actions.empty());
}

// ==== Disruption ====

TEST(MC_DeathTrap, TwoPerTerrainAreaTrappedThisTurnAndThreeMoreForEachObjective) {
    GameState gs = shoot_step();
    const PrimaryCardFile c = card("death_trap");
    EXPECT_EQ(c.card.blocks[0].trigger, ScoringTrigger::EndOfYourTurn);
    EXPECT_EQ(vp(gs, c, 0), (V{0, 0}));
    tag(gs, "trapped", area_subject(kSwRuin));
    EXPECT_EQ(vp(gs, c, 0), (V{2, 0}));
    tag(gs, "trapped", area_subject(kCentre));  // the Centre's terrain area is an objective
    EXPECT_EQ(vp(gs, c, 0), (V{4, 3}));
    tag(gs, "trapped", area_subject(kNeRuin), battle_turn(gs) - 1);  // trapped in the previous turn: not this turn
    EXPECT_EQ(vp(gs, c, 0), (V{4, 3}));
}

TEST(MC_DeathTrap, AnEnemyUnitThatStartedTheTurnInATrappedTerrainAreaDestroyed) {
    GameState gs = shoot_step();
    const PrimaryCardFile c = card("death_trap");
    destroyed(gs, Side::B, {}, {kSwRuin});
    EXPECT_EQ(vp(gs, c, 1), V{0});  // not trapped
    tag(gs, "trapped", area_subject(kNeRuin));
    EXPECT_EQ(vp(gs, c, 1), V{0});  // another area trapped
    tag(gs, "trapped", area_subject(kSwRuin), battle_turn(gs) - 1);  // trapped in an earlier turn: still trapped
    EXPECT_EQ(vp(gs, c, 1), V{3});
    gs.mission->state->history.destroyed_units.back().side = Side::A;  // a friendly unit: not counted
    EXPECT_EQ(vp(gs, c, 1), V{0});
}

TEST(MC_DeathTrap, SecondRoundOnwardsAnObjectiveExcludingYourHome) {
    GameState gs = shoot_step();
    const PrimaryCardFile c = card("death_trap");
    EXPECT_EQ(c.card.blocks[2].first_round, 2);
    EXPECT_EQ(c.card.blocks[2].trigger, ScoringTrigger::EndOfYourCommandPhase);
    EXPECT_TRUE(c.card.blocks[2].last_round_at_end_of_your_turn);
    control(gs, {{kAHome, Side::A}});
    EXPECT_EQ(vp(gs, c, 2), V{0});
    control(gs, {{kCentre, Side::A}});
    EXPECT_EQ(vp(gs, c, 2), V{4});
}

TEST(MC_DelayingAction, TwoPerEnemyUnitDestroyedThisTurn) {
    GameState gs = shoot_step();
    const PrimaryCardFile c = card("delaying_action");
    destroyed(gs, Side::B);
    destroyed(gs, Side::B);
    destroyed(gs, Side::B, {}, {}, battle_turn(gs) - 1);
    destroyed(gs, Side::A);
    EXPECT_EQ(vp(gs, c, 0), V{4});
}

TEST(MC_DelayingAction, SecondRoundOnwardsAnObjectiveExcludingBothHomeObjectives) {
    GameState gs = shoot_step();
    const PrimaryCardFile c = card("delaying_action");
    EXPECT_EQ(c.card.blocks[1].first_round, 2);
    EXPECT_EQ(c.card.blocks[1].trigger, ScoringTrigger::EndOfYourCommandPhase);
    control(gs, {{kAHome, Side::A}, {kBHome, Side::A}});
    EXPECT_EQ(vp(gs, c, 1), V{0});  // "excluding home objectives": your opponent's too
    control(gs, {{kCentre, Side::A}});
    EXPECT_EQ(vp(gs, c, 1), V{4});
}

TEST(MC_DelayingAction, SecondRoundOnwardsACentralAndAnExpansionObjective) {
    GameState gs = shoot_step();
    const PrimaryCardFile c = card("delaying_action");
    EXPECT_EQ(c.card.blocks[2].first_round, 2);
    EXPECT_EQ(c.card.blocks[2].trigger, ScoringTrigger::EndOfYourTurn);
    const std::uint32_t expansion = fourth_objective(gs, ObjectiveKind::Expansion);
    control(gs, {{kCentre, Side::A}});
    EXPECT_EQ(vp(gs, c, 2), V{0});
    control(gs, {{expansion, Side::A}});
    EXPECT_EQ(vp(gs, c, 2), V{0});
    control(gs, {{kCentre, Side::A}, {expansion, Side::A}});
    EXPECT_EQ(vp(gs, c, 2), V{3});
    control(gs, {{kCentre, Side::A}, {expansion, Side::B}});
    EXPECT_EQ(vp(gs, c, 2), V{0});
}

TEST(MC_LocateAndDeny, ItsStartOfTheBattleRuleIsM122sTestLocate) {
    const PrimaryCardFile c = card("locate_and_deny");
    ASSERT_EQ(c.card.rules.size(), 1u);
    EXPECT_EQ(c.card.rules[0].when, CardRuleWhen::StartOfBattle);
    EXPECT_EQ(c.card.rules[0].min, 5);
    EXPECT_EQ(c.card.rules[0].max, 5);
    EXPECT_TRUE(c.card.rules[0].place_marker);
    // M122's Test Locate B rule (D-124's tests: five areas, or every one when there are fewer) is the same rule.
    const Json m122 = read_json_file(repo_root() / "tests/data/missions/m122_card_rules.json");
    const Json mine = read_json_file(repo_root() / "data/missions/primaries/disruption/locate_and_deny.json");
    EXPECT_EQ(mine.at("rules"), m122.at("cards")[2].at("rules"));
}

TEST(MC_LocateAndDeny, AnEnemyUnitThatStartedWithinRangeDestroyedAndOnlyOneOfYourMarkersHeldAlone) {
    GameState gs = shoot_step();
    const PrimaryCardFile c = card("locate_and_deny");
    EXPECT_EQ(vp(gs, c, 0), (V{0, 0}));
    destroyed(gs, Side::B, {}, {kSwRuin});
    EXPECT_EQ(vp(gs, c, 0), (V{0, 0}));
    destroyed(gs, Side::B, {kBHome});
    EXPECT_EQ(vp(gs, c, 0), (V{4, 0}));
    // Your marker in the South-west ruin, a unit of yours there, none of the enemy's.
    const UnitId lord = unit_named(gs, Side::A, "Chaos Lord");
    marker(gs, Side::A, area_subject(kSwRuin));
    EXPECT_EQ(vp(gs, c, 0), (V{4, 0}));
    put(gs, lord, 9, 20);
    EXPECT_EQ(vp(gs, c, 0), (V{4, 4}));
    EXPECT_EQ(vp(gs, c, 2), V{5});  // the end of the battle's row
    marker(gs, Side::B, objective_subject(kCentre));  // an opponent's marker changes nothing
    EXPECT_EQ(vp(gs, c, 0), (V{4, 4}));
    const UnitId gant = units_of(gs, Side::B)[0];
    put(gs, gant, 9, 22.5f);  // an enemy unit within that area too
    EXPECT_EQ(vp(gs, c, 0), (V{4, 0}));
    put(gs, gant, 22, 50);
    marker(gs, Side::A, objective_subject(kCentre));  // two of yours: not only one
    EXPECT_EQ(vp(gs, c, 0), (V{4, 0}));
    EXPECT_EQ(vp(gs, c, 2), V{0});
}

TEST(MC_LocateAndDeny, SecondRoundOnwardsAnObjectiveExcludingYourHome) {
    GameState gs = shoot_step();
    const PrimaryCardFile c = card("locate_and_deny");
    EXPECT_EQ(c.card.blocks[1].first_round, 2);
    EXPECT_EQ(c.card.blocks[2].trigger, ScoringTrigger::EndOfBattle);
    control(gs, {{kAHome, Side::A}});
    EXPECT_EQ(vp(gs, c, 1), V{0});
    control(gs, {{kBHome, Side::A}});
    EXPECT_EQ(vp(gs, c, 1), V{4});
}

TEST(MC_Outmanoeuvre, AnyRoundYourOpponentsHome) {
    GameState gs = shoot_step();
    const PrimaryCardFile c = card("outmanoeuvre");
    EXPECT_EQ(c.card.blocks[0].first_round, 1);
    EXPECT_EQ(c.card.blocks[0].last_round, 0);
    EXPECT_EQ(c.card.blocks[0].trigger, ScoringTrigger::EndOfYourTurn);
    control(gs, {{kCentre, Side::A}});
    EXPECT_EQ(vp(gs, c, 0), V{0});
    control(gs, {{kBHome, Side::A}});
    EXPECT_EQ(vp(gs, c, 0), V{10});
}

TEST(MC_Outmanoeuvre, FourFiveAndSixPerObjectiveExcludingYourHomeByBattleRound) {
    GameState gs = shoot_step();
    const PrimaryCardFile c = card("outmanoeuvre");
    // First battle round, at the end of your turn.
    EXPECT_EQ(c.card.blocks[1].first_round, 1);
    EXPECT_EQ(c.card.blocks[1].last_round, 1);
    EXPECT_EQ(c.card.blocks[1].trigger, ScoringTrigger::EndOfYourTurn);
    // Second and third, at the end of your Command phase (no fifth-round clause).
    EXPECT_EQ(c.card.blocks[2].first_round, 2);
    EXPECT_EQ(c.card.blocks[2].last_round, 3);
    EXPECT_EQ(c.card.blocks[2].trigger, ScoringTrigger::EndOfYourCommandPhase);
    EXPECT_FALSE(c.card.blocks[2].last_round_at_end_of_your_turn);
    // Fourth onwards, at the end of your turn.
    EXPECT_EQ(c.card.blocks[3].first_round, 4);
    EXPECT_EQ(c.card.blocks[3].last_round, 0);
    EXPECT_EQ(c.card.blocks[3].trigger, ScoringTrigger::EndOfYourTurn);
    control(gs, {{kAHome, Side::A}});
    EXPECT_EQ(vp(gs, c, 1), V{0});
    EXPECT_EQ(vp(gs, c, 2), V{0});
    EXPECT_EQ(vp(gs, c, 3), V{0});
    control(gs, {{kAHome, Side::A}, {kCentre, Side::A}, {kBHome, Side::A}});
    EXPECT_EQ(vp(gs, c, 1), V{8});
    EXPECT_EQ(vp(gs, c, 2), V{10});
    EXPECT_EQ(vp(gs, c, 3), V{12});
}

TEST(MC_Outmanoeuvre, IsTheMirrorMatchsCardWithNoAction) {
    const PrimaryCardFile c = card("outmanoeuvre");
    EXPECT_EQ(c.deck, ForceDisposition::Disruption);
    EXPECT_EQ(c.opponent_deck, ForceDisposition::Disruption);
    EXPECT_TRUE(c.actions.empty());
    EXPECT_TRUE(c.card.rules.empty());
}

TEST(MC_SmokeAndMirrors, TwoPerObjectiveDecoyedAndTwoMoreInTheOpponentsTerritory) {
    GameState gs = shoot_step();
    const PrimaryCardFile c = card("smoke_and_mirrors");
    EXPECT_EQ(vp(gs, c, 0), (V{0, 0}));
    tag(gs, "decoyed", objective_subject(kAHome));  // in your territory
    EXPECT_EQ(vp(gs, c, 0), (V{2, 0}));
    tag(gs, "decoyed", objective_subject(kCentre), battle_turn(gs) - 1);  // decoyed earlier, partly in theirs (D-120)
    EXPECT_EQ(vp(gs, c, 0), (V{4, 2}));
    tag(gs, "decoyed", objective_subject(kBHome));
    EXPECT_EQ(vp(gs, c, 0), (V{6, 4}));
}

TEST(MC_SmokeAndMirrors, SecondRoundOnwardsAnObjectiveExcludingYourHome) {
    GameState gs = shoot_step();
    const PrimaryCardFile c = card("smoke_and_mirrors");
    EXPECT_EQ(c.card.blocks[1].first_round, 2);
    EXPECT_EQ(c.card.blocks[1].trigger, ScoringTrigger::EndOfYourCommandPhase);
    control(gs, {{kAHome, Side::A}});
    EXPECT_EQ(vp(gs, c, 1), V{0});
    control(gs, {{kCentre, Side::A}});
    EXPECT_EQ(vp(gs, c, 1), V{4});
}

TEST(MC_SmokeAndMirrors, EndOfBattleFourOrMoreObjectivesDecoyed) {
    GameState gs = shoot_step();
    const PrimaryCardFile c = card("smoke_and_mirrors");
    EXPECT_EQ(c.card.blocks[2].trigger, ScoringTrigger::EndOfBattle);
    for (const std::uint32_t o : {kCentre, kAHome, kBHome}) tag(gs, "decoyed", objective_subject(o));
    EXPECT_EQ(vp(gs, c, 2), V{0});
    tag(gs, "decoyed", objective_subject(fourth_objective(gs, ObjectiveKind::Expansion)));
    EXPECT_EQ(vp(gs, c, 2), V{10});
}

// ==== D127_Engine: the fixture's pair played ====

namespace {

std::vector<event::MissionVpScored> scored(const std::vector<GameEvent>& events, Side side) {
    std::vector<event::MissionVpScored> out;
    for (const event::MissionVpScored& e : events_of<event::MissionVpScored>(events)) {
        if (e.side == side) out.push_back(e);
    }
    return out;
}

// D127_Engine's and the replay's start: Side A's first Shoot step with Locate and Deny's five markers placed (each
// selection neutral), every unit parked and the Chaos Lord on the Centre.
GameState engine_start() {
    GameState gs = play_to_shoot_step();
    put(gs, unit_named(gs, Side::A, "Chaos Lord"), 22, 30);
    return gs;
}

}  // namespace

TEST(D127_Engine, LocateAndDenysMarkersThenSideAsSensorSweepRemovesOne) {
    GameState gs = engine_start();
    // Locate and Deny's start of the battle: five of Side B's markers, each in a terrain area not within its zone.
    const std::vector<OperationMarker>& markers = gs.mission->state->markers;
    ASSERT_EQ(markers.size(), 5u);
    for (const OperationMarker& m : markers) {
        EXPECT_EQ(m.owner, Side::B);
        EXPECT_EQ(m.place.kind, SubjectKind::TerrainArea);
        EXPECT_NE(m.place.index, kBHome);
        EXPECT_NE(m.place.index, kNeRuin);
        EXPECT_NE(m.place.index, 6u);  // the North-west barricades, in Side B's zone
    }
    // Side A's Chaos Lord starts Sensor Sweep on the Centre (five markers: the restriction does not stop it).
    const UnitId lord = unit_named(gs, Side::A, "Chaos Lord");
    const std::size_t sweep = action_index(gs, "Sensor Sweep");
    const action::StartAction start{lord, sweep, objective_subject(kCentre)};
    ASSERT_TRUE(validate_action(gs, Side::A, start).ok());
    std::vector<GameEvent> events = apply_action(gs, Side::A, start);
    // To the end of Side A's turn: the Lord controls the Centre, so the sweep completes and removes a marker (Side A
    // selects it), and Extract Relic scores 4 for it.
    bool asked = false;
    for (int i = 0; i < 400 && gs.pending && turn_side(gs) == Side::A; ++i) {
        if (std::holds_alternative<decision::RemoveOperationMarker>(gs.pending->kind)) {
            EXPECT_EQ(gs.pending->side, Side::A);
            asked = true;
        }
        auto e = apply_action(gs, decider(gs), neutral_action(gs));
        events.insert(events.end(), e.begin(), e.end());
    }
    EXPECT_TRUE(asked);
    EXPECT_EQ(gs.mission->state->markers.size(), 4u);
    const std::vector<event::MissionVpScored> a = scored(events, Side::A);
    ASSERT_EQ(a.size(), 1u);
    EXPECT_EQ(a[0].card_name, "Extract Relic");
    EXPECT_EQ(a[0].block, 0u);
    EXPECT_EQ(a[0].row, 0u);
    EXPECT_EQ(a[0].vp, 4);
    // Side B's Shoot step: Sensor Sweep is Side B's action too.
    wh40k::test::play_neutral_until(gs, [](const GameState& g) {
        return g.flow.stage == Stage::Shoot && turn_side(g) == Side::B;
    });
    ASSERT_EQ(gs.flow.stage, Stage::Shoot);
    const UnitId stealers = unit_named(gs, Side::B, "Genestealers");
    put(gs, stealers, 22, 35.5f);  // within range of the Centre
    const ValidationResult v = validate_action(gs, Side::B, action::StartAction{stealers, sweep, objective_subject(kCentre)});
    EXPECT_TRUE(v.ok()) << (v.reasons.empty() ? "" : v.reasons.front());
}

// ==== D127_Replay: tests/replays/m125_primaries.json ====

namespace {

std::filesystem::path m125_path() { return repo_root() / "tests/replays/m125_primaries.json"; }

GameState m125_initial() {
    GameState gs = engine_start();
    gs.dice = DiceState{125, 0};
    return gs;
}

// The Chaos Lord starting Sensor Sweep on the Centre at Side A's first Shoot step, then neutral answers (every roll
// made, every window declined, the marker removed the first listed) to Side A's battle round 2 Movement phase.
Match m125_match() {
    Match match(m125_initial(), RollMode::Paced);
    bool started = false;
    for (int guard = 0; guard < 6000; ++guard) {
        const GameState& gs = match.state();
        if (!gs.pending) break;
        if (gs.flow.battle_round == 2 && turn_side(gs) == Side::A && gs.flow.stage == Stage::MoveUnits) break;
        GameAction a = neutral_action(gs);
        if (window_pending(gs)) {
            a = action::DeclineStratagems{};
        } else if (const auto* d = std::get_if<decision::RollDice>(&gs.pending->kind)) {
            a = action::RollDice{d->roll, d->unit};
        } else if (!started && std::holds_alternative<decision::Shoot>(gs.pending->kind)) {
            a = action::StartAction{unit_named(gs, Side::A, "Chaos Lord"), action_index(gs, "Sensor Sweep"),
                                    objective_subject(kCentre)};
            started = true;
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

TEST(D127_Replay, TheM125ReplayScoresExtractRelicsSensorSweep) {
    const Replay saved = load_replay(m125_path());
    EXPECT_EQ(saved.format, kReplayFormatLastCoreStratagems);  // format 7 (8 since M126, D-128)
    const ReplayResult r = run_replay(saved, repo_root());
    ASSERT_TRUE(r.ok()) << *r.failed_step << ": " << r.reasons.front();
    EXPECT_EQ(replay_expectation(r.final_state), saved.expect);
    const auto a = scored(r.events, Side::A);
    ASSERT_GE(a.size(), 1u);
    EXPECT_EQ(a[0].card_name, "Extract Relic");
    EXPECT_EQ(a[0].vp, 4);
    EXPECT_EQ(r.final_state.mission->state->markers.size(), 4u);
    const Match match = m125_match();
    EXPECT_EQ(match.steps(), saved.steps);
    EXPECT_EQ(match.state(), r.final_state);
}

// Writes tests/replays/m125_primaries.json. Run on purpose only:
//   wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D127_Replay.DISABLED_RegenerateM125Replay
TEST(D127_Replay, DISABLED_RegenerateM125Replay) {
    const Match match = m125_match();
    const Replay replay = match.to_replay(
        "M125 (D-127): the Disruption deck on tests/data/scenarios/m125_primaries_44x60.json (seed 125, state form from "
        "Side A's first Shoot step with Locate and Deny's five markers placed by Side B's neutral selection, every unit "
        "parked by hand and the Chaos Lord on the Centre): the Lord starts Sensor Sweep (one action both players can "
        "perform), completes it at the end of Side A's turn, removes the first listed marker and Extract Relic scores 4. "
        "Every other answer is neutral, to Side A's battle round 2 Movement phase.");
    const ReplayResult r = run_replay(replay, repo_root());
    ASSERT_TRUE(r.ok()) << *r.failed_step << ": " << r.reasons.front();
    std::printf("steps %zu\n", replay.steps.size());
    save_replay(replay, m125_path());
}
