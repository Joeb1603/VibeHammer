// M124 (D-126): the Reconnaissance and Priority Assets decks: ten primary mission cards as data files
// (data/missions/primaries/), with their actions, each read by its rows in the scoring language (D-123), its rules
// (D-124) and its actions (D-122). Each MC_ test names its card (docs/gdmissions/missions/) and checks each of a block's
// rows against a game set up for it: the fixture (Hammer and Anvil, Side B the Attacker in the north, typed objectives
// as terrain areas, mission state, no scenario actions) at Side A's first Shoot step, every unit parked by hand away
// from the objectives, with control, the turn history, tags, markers and units set as the row reads them. D126_Actions
// checks each card's action against M120's tested definition; D126_Engine plays the fixture's own pair (Search and
// Scour for Side A against Vanguard Operation for Side B) with Side B's action started and completed in the engine.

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

constexpr const char* kFixture = "tests/data/scenarios/m124_primaries_44x60.json";

constexpr std::uint32_t kCentre = 0;  // central objective at (22", 30"), 12" across, in both territories
constexpr std::uint32_t kAHome = 1;   // Side A's home objective at (22", 6")
constexpr std::uint32_t kBHome = 2;   // Side B's home objective at (22", 54")
constexpr std::uint32_t kSwRuin = 3;  // the South-west ruin's terrain area, (4"-14", 18"-24"), in Side A's territory

GameState fixture() { return load_scenario(repo_root() / kFixture, repo_root()); }

PrimaryCardFile card(const std::string& deck, const std::string& name, Side side = Side::A) {
    return load_primary_card(repo_root() / "data/missions/primaries" / deck / (name + ".json"), side);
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

// Every unit by hand in its own half, clear of every terrain feature: Side A's along the battlefield's long centre line
// (x 22", y 10" to 21"), so wholly within no table quarter; Side B's in rows at y 52" and 47" (x 6", 14", 30", 38") and
// the ninth at (22", 43"), wholly within Side B's territory. None is within range of an objective or within a terrain
// area unless the test moves it.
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

// The fixture at Side A's first Shoot step (every unit set up at the engine's proposal, the scout moves skipped), every
// unit parked, no objective controlled.
GameState shoot_step() {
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

// The card attached for Side A (its actions with it), then `unit` recorded as having completed its action `name` in
// battle turn `turn` (this one by default).
void completed(GameState& gs, const std::string& name, UnitId unit, Side side = Side::A,
               std::optional<int> turn = std::nullopt) {
    gs.mission->state->history.actions_completed.push_back(
        CompletedAction{unit, side, action_index(gs, name), turn.value_or(battle_turn(gs))});
}

void marker(GameState& gs, Side owner, const MissionSubject& place) { (void)place_operation_marker(gs, owner, place); }

void tag(GameState& gs, const std::string& name, const MissionSubject& subject, Side owner = Side::A,
         TagLifetime lifetime = TagLifetime::Battle) {
    (void)add_tag(gs, MissionTag{name, subject, owner, lifetime, battle_turn(gs), std::nullopt});
}

// Each row's VP of block `b` of the card, for Side A now.
std::vector<int> vp(const GameState& gs, const PrimaryCardFile& c, std::size_t b) {
    std::vector<int> out;
    for (const RowOutcome& r : evaluate_block(gs, Side::A, c.card.blocks.at(b))) out.push_back(r.vp);
    return out;
}

// Side A's card with its actions in the game.
PrimaryCardFile attached(GameState& gs, const std::string& deck, const std::string& name) {
    PrimaryCardFile c = card(deck, name);
    attach_primary_card(gs, c);
    return c;
}

using V = std::vector<int>;

}  // namespace

// ==== D126_Files: the ten card files ====

TEST(D126_Files, BothDecksHaveACardAgainstEveryDisposition) {
    std::map<ForceDisposition, std::vector<ForceDisposition>> opponents;
    for (const char* deck : {"reconnaissance", "priority_assets"}) {
        for (const auto& f : std::filesystem::directory_iterator(repo_root() / "data/missions/primaries" / deck)) {
            const PrimaryCardFile c = load_primary_card(f.path(), Side::A);
            opponents[c.deck].push_back(c.opponent_deck);
        }
    }
    for (const ForceDisposition deck : {ForceDisposition::Reconnaissance, ForceDisposition::PriorityAssets}) {
        std::vector<ForceDisposition> o = opponents[deck];
        std::sort(o.begin(), o.end());
        EXPECT_EQ(o, std::vector<ForceDisposition>(kForceDispositions.begin(), kForceDispositions.end()))
            << force_disposition_name(deck);
    }
}

TEST(D126_Files, TheFixturesPairIsSearchAndScourAgainstVanguardOperationWithItsAction) {
    const GameState gs = fixture();
    ASSERT_EQ(gs.mission->cards.size(), 2u);
    EXPECT_EQ(gs.mission->cards[0].name, "Search and Scour");
    EXPECT_EQ(gs.mission->cards[1].name, "Vanguard Operation");
    ASSERT_EQ(gs.actions.size(), 1u);  // the scenario has no actions block: only the card's
    EXPECT_EQ(gs.actions[0].name, "Vanguard Operation");
    EXPECT_EQ(gs.actions[0].side, std::optional<Side>{Side::B});
}

// ==== D126_Actions: each card's action is M120's tested definition ====

TEST(D126_Actions, EachCardsActionIsM120sDefinitionWithItsPlayersSideAndAnEffectLabelOfOurOwn) {
    const Json m120 = read_json_file(repo_root() / "tests/data/scenarios/m120_card_actions_44x60.json");
    const std::vector<std::pair<std::string, std::string>> cards = {
        {"reconnaissance", "gather_intel"},  {"reconnaissance", "surveil_the_foe"},
        {"reconnaissance", "triangulation"}, {"priority_assets", "extract_relic"},
        {"priority_assets", "sabotage"},     {"priority_assets", "secure_asset"},
        {"priority_assets", "vanguard_operation"}, {"priority_assets", "vital_link"}};
    std::size_t seen = 0;
    for (const auto& [deck, name] : cards) {
        SCOPED_TRACE(name);
        const Json file = read_json_file(repo_root() / "data/missions/primaries" / deck / (name + ".json"));
        ASSERT_EQ(file.at("actions").size(), 1u);
        Json mine = file.at("actions")[0];
        const auto it = std::find_if(m120.at("actions").begin(), m120.at("actions").end(),
                                     [&mine](const Json& a) { return a.at("name") == mine.at("name"); });
        ASSERT_NE(it, m120.at("actions").end());
        Json tested = *it;
        EXPECT_NE(mine.at("effect"), tested.at("effect"));  // our own label, not the card's text
        mine.erase("effect");
        tested.erase("effect");
        tested.erase("side");
        EXPECT_EQ(mine, tested);
        // Loaded for Side B, it is Side B's action.
        const PrimaryCardFile c = card(deck, name, Side::B);
        ASSERT_EQ(c.actions.size(), 1u);
        EXPECT_EQ(c.actions[0].side, std::optional<Side>{Side::B});
        ++seen;
    }
    EXPECT_EQ(seen, 8u);
    // Reconnaissance Sweep and Search and Scour have none.
    EXPECT_TRUE(card("reconnaissance", "reconnaissance_sweep").actions.empty());
    EXPECT_TRUE(card("reconnaissance", "search_and_scour").actions.empty());
}

TEST(D126_Actions, SabotageIsTheMirrorMatchsCardAndItsActionIsBothPlayers) {
    GameState gs = fixture();
    gs.mission->cards.clear();
    gs.actions.clear();
    const PrimaryCardFile a = card("priority_assets", "sabotage", Side::A);
    const PrimaryCardFile b = card("priority_assets", "sabotage", Side::B);
    EXPECT_EQ(a.deck, a.opponent_deck);
    attach_primary_card(gs, a);
    attach_primary_card(gs, b);
    ASSERT_EQ(gs.mission->cards.size(), 2u);
    ASSERT_EQ(gs.actions.size(), 1u);
    EXPECT_EQ(gs.actions[0].name, "Sabotage");
    EXPECT_FALSE(gs.actions[0].side);
}

// ==== Reconnaissance ====

TEST(MC_GatherIntel, FirstBattleRoundCentralObjective) {
    GameState gs = shoot_step();
    const PrimaryCardFile c = card("reconnaissance", "gather_intel");
    EXPECT_EQ(c.card.blocks[0].first_round, 1);
    EXPECT_EQ(c.card.blocks[0].last_round, 1);
    EXPECT_EQ(c.card.blocks[0].trigger, ScoringTrigger::EndOfYourTurn);
    EXPECT_EQ(vp(gs, c, 0), V{0});
    control(gs, {{kBHome, Side::A}});
    EXPECT_EQ(vp(gs, c, 0), V{0});
    control(gs, {{kCentre, Side::A}});
    EXPECT_EQ(vp(gs, c, 0), V{6});
}

TEST(MC_GatherIntel, SecondRoundOnwardsAnObjectiveExcludingYourHome) {
    GameState gs = shoot_step();
    const PrimaryCardFile c = card("reconnaissance", "gather_intel");
    EXPECT_EQ(c.card.blocks[1].first_round, 2);
    EXPECT_EQ(c.card.blocks[1].trigger, ScoringTrigger::EndOfYourCommandPhase);
    EXPECT_TRUE(c.card.blocks[1].last_round_at_end_of_your_turn);
    control(gs, {{kAHome, Side::A}});
    EXPECT_EQ(vp(gs, c, 1), V{0});
    control(gs, {{kAHome, Side::A}, {kBHome, Side::A}});
    EXPECT_EQ(vp(gs, c, 1), V{4});
}

TEST(MC_GatherIntel, SevenPerUnitThatCompletedExtractIntelligenceThisTurn) {
    GameState gs = shoot_step();
    const PrimaryCardFile c = attached(gs, "reconnaissance", "gather_intel");
    EXPECT_EQ(c.card.blocks[2].first_round, 2);
    EXPECT_EQ(c.card.blocks[2].trigger, ScoringTrigger::EndOfYourTurn);
    const std::vector<UnitId> a = units_of(gs, Side::A);
    EXPECT_EQ(vp(gs, c, 2), V{0});
    completed(gs, "Extract Intelligence", a[0]);
    completed(gs, "Extract Intelligence", a[1]);
    EXPECT_EQ(vp(gs, c, 2), V{14});
    completed(gs, "Extract Intelligence", a[2], Side::A, battle_turn(gs) - 1);  // the previous turn's: not counted
    EXPECT_EQ(vp(gs, c, 2), V{14});
}

TEST(MC_GatherIntel, EndOfBattleThreeMarkersAndOneWithinRangeOfTheOpponentsHome) {
    GameState gs = shoot_step();
    const PrimaryCardFile c = card("reconnaissance", "gather_intel");
    EXPECT_EQ(c.card.blocks[3].trigger, ScoringTrigger::EndOfBattle);
    marker(gs, Side::A, objective_subject(kCentre));
    marker(gs, Side::A, objective_subject(kAHome));
    marker(gs, Side::B, objective_subject(kBHome));  // the opponent's: neither row
    EXPECT_EQ(vp(gs, c, 3), (V{0, 0}));
    marker(gs, Side::A, objective_subject(kBHome));
    EXPECT_EQ(vp(gs, c, 3), (V{5, 5}));
}

TEST(MC_ReconnaissanceSweep, ThreeOrFourTableQuartersNotWithin6OfTheCentre) {
    GameState gs = shoot_step();
    const PrimaryCardFile c = card("reconnaissance", "reconnaissance_sweep");
    const std::vector<UnitId> a = units_of(gs, Side::A);
    EXPECT_EQ(vp(gs, c, 0), (V{0, 0}));
    put(gs, a[0], 8, 8);    // south-west
    put(gs, a[1], 36, 8);   // south-east
    put(gs, a[3], 8, 52);   // north-west
    EXPECT_EQ(vp(gs, c, 0), (V{3, 0}));
    put(gs, a[4], 25, 33);  // north-east, but within 6" of the centre
    EXPECT_EQ(vp(gs, c, 0), (V{3, 0}));
    put(gs, a[4], 36, 52);
    EXPECT_EQ(vp(gs, c, 0), (V{0, 6}));  // or: the best of the two
    put(gs, units_of(gs, Side::B)[0], 36, 8);  // an enemy unit in a quarter changes nothing
    EXPECT_EQ(vp(gs, c, 0), (V{0, 6}));
}

TEST(MC_ReconnaissanceSweep, OnePerEnemyUnitDestroyedThisTurn) {
    GameState gs = shoot_step();
    const PrimaryCardFile c = card("reconnaissance", "reconnaissance_sweep");
    EXPECT_EQ(vp(gs, c, 1), V{0});
    destroyed(gs, Side::B);
    destroyed(gs, Side::B);
    destroyed(gs, Side::A);  // a friendly unit: not counted
    EXPECT_EQ(vp(gs, c, 1), V{2});
    destroyed(gs, Side::B, {}, {}, battle_turn(gs) - 1);  // the previous turn's: not counted
    EXPECT_EQ(vp(gs, c, 1), V{2});
}

TEST(MC_ReconnaissanceSweep, SecondRoundOnwardsAnObjectiveExcludingYourHome) {
    GameState gs = shoot_step();
    const PrimaryCardFile c = card("reconnaissance", "reconnaissance_sweep");
    EXPECT_EQ(c.card.blocks[2].first_round, 2);
    EXPECT_EQ(c.card.blocks[2].trigger, ScoringTrigger::EndOfYourCommandPhase);
    control(gs, {{kAHome, Side::A}});
    EXPECT_EQ(vp(gs, c, 2), V{0});
    control(gs, {{kCentre, Side::A}});
    EXPECT_EQ(vp(gs, c, 2), V{3});
}

TEST(MC_SearchAndScour, CentralObjectiveAndAnEnemyUnitThatStartedInATerrainAreaDestroyed) {
    GameState gs = shoot_step();
    const PrimaryCardFile c = card("reconnaissance", "search_and_scour");
    EXPECT_EQ(vp(gs, c, 0), (V{0, 0}));
    control(gs, {{kCentre, Side::A}});
    destroyed(gs, Side::B);  // started within no terrain area
    EXPECT_EQ(vp(gs, c, 0), (V{3, 0}));
    destroyed(gs, Side::B, {}, {kSwRuin});
    EXPECT_EQ(vp(gs, c, 0), (V{3, 2}));
    control(gs, {});
    EXPECT_EQ(vp(gs, c, 0), (V{0, 2}));
}

TEST(MC_SearchAndScour, SecondRoundOnwardsFourPerObjectiveExcludingYourHome) {
    GameState gs = shoot_step();
    const PrimaryCardFile c = card("reconnaissance", "search_and_scour");
    EXPECT_EQ(c.card.blocks[1].first_round, 2);
    EXPECT_TRUE(c.card.blocks[1].rows[0].test.per);
    control(gs, {{kAHome, Side::A}});
    EXPECT_EQ(vp(gs, c, 1), V{0});
    control(gs, {{kAHome, Side::A}, {kCentre, Side::A}, {kBHome, Side::A}});
    EXPECT_EQ(vp(gs, c, 1), V{8});
}

TEST(MC_SearchAndScour, EndOfBattleNoEnemyUnitWhollyWithinYourTerritory) {
    GameState gs = shoot_step();
    const PrimaryCardFile c = card("reconnaissance", "search_and_scour");
    EXPECT_EQ(c.card.blocks[2].trigger, ScoringTrigger::EndOfBattle);
    EXPECT_EQ(vp(gs, c, 2), V{5});
    const UnitId gant = units_of(gs, Side::B)[0];
    put(gs, gant, 22, 31);  // straddling the territory line: not wholly within
    EXPECT_EQ(vp(gs, c, 2), V{5});
    put(gs, gant, 8, 12);
    EXPECT_EQ(vp(gs, c, 2), V{0});
}

TEST(MC_SurveilTheFoe, ItsRuleRemovesTheOpponentsMarkersEachTimeYourUnitEndsAMove) {
    const PrimaryCardFile c = card("reconnaissance", "surveil_the_foe");
    ASSERT_EQ(c.card.rules.size(), 1u);
    EXPECT_EQ(c.card.rules[0].when, CardRuleWhen::EachTimeYourUnitEndsAMove);
    EXPECT_TRUE(c.card.rules[0].remove_opponents_markers);
    // M122's Test Surveil B rule (D-124's tests) is the same rule.
    const Json m122 = read_json_file(repo_root() / "tests/data/missions/m122_card_rules.json");
    const Json mine = read_json_file(repo_root() / "data/missions/primaries/reconnaissance/surveil_the_foe.json");
    EXPECT_EQ(mine.at("rules"), m122.at("cards")[3].at("rules"));
}

TEST(MC_SurveilTheFoe, SurveilledUnlessEachIsWithinRangeOfAnObjectiveWithMarkers) {
    GameState gs = shoot_step();
    const PrimaryCardFile c = card("reconnaissance", "surveil_the_foe");
    const std::vector<UnitId> b = units_of(gs, Side::B);
    EXPECT_EQ(vp(gs, c, 0), V{0});
    tag(gs, "surveilled", unit_subject(b[0]), Side::A, TagLifetime::EndOfTurn);
    EXPECT_EQ(vp(gs, c, 0), V{4});
    put(gs, b[0], 22, 36);  // within range of the Centre, with no marker
    EXPECT_EQ(vp(gs, c, 0), V{4});
    marker(gs, Side::B, objective_subject(kCentre));
    EXPECT_EQ(vp(gs, c, 0), V{0});  // each of those units is
    tag(gs, "surveilled", unit_subject(b[1]), Side::A, TagLifetime::EndOfTurn);
    EXPECT_EQ(vp(gs, c, 0), V{4});  // the second one is not
}

TEST(MC_SurveilTheFoe, SecondRoundOnwardsAnObjectiveExcludingYourHomeAndMoreThanYourOpponent) {
    GameState gs = shoot_step();
    const PrimaryCardFile c = card("reconnaissance", "surveil_the_foe");
    EXPECT_EQ(c.card.blocks[1].first_round, 2);
    EXPECT_EQ(c.card.blocks[1].trigger, ScoringTrigger::EndOfYourCommandPhase);
    control(gs, {{kCentre, Side::A}});
    EXPECT_EQ(vp(gs, c, 1), (V{4, 4}));
    control(gs, {{kCentre, Side::A}, {kBHome, Side::B}});
    EXPECT_EQ(vp(gs, c, 1), (V{4, 0}));
    control(gs, {{kAHome, Side::A}, {kBHome, Side::B}});
    EXPECT_EQ(vp(gs, c, 1), (V{0, 0}));
}

TEST(MC_SurveilTheFoe, SecondRoundOnwardsNoOpponentsMarkerOnTheBattlefield) {
    GameState gs = shoot_step();
    const PrimaryCardFile c = card("reconnaissance", "surveil_the_foe");
    EXPECT_EQ(c.card.blocks[2].first_round, 2);
    EXPECT_EQ(c.card.blocks[2].trigger, ScoringTrigger::EndOfYourTurn);
    EXPECT_EQ(vp(gs, c, 2), V{5});
    marker(gs, Side::A, area_subject(kSwRuin));  // yours: still none of the opponent's
    EXPECT_EQ(vp(gs, c, 2), V{5});
    marker(gs, Side::B, area_subject(kSwRuin));
    EXPECT_EQ(vp(gs, c, 2), V{0});
}

TEST(MC_Triangulation, SecondRoundOnwardsAnObjectiveExcludingYourHome) {
    GameState gs = shoot_step();
    const PrimaryCardFile c = card("reconnaissance", "triangulation");
    EXPECT_EQ(c.card.blocks[0].first_round, 2);
    control(gs, {{kAHome, Side::A}});
    EXPECT_EQ(vp(gs, c, 0), V{0});
    control(gs, {{kBHome, Side::A}});
    EXPECT_EQ(vp(gs, c, 0), V{4});
}

TEST(MC_Triangulation, OneTwoOrThreeObjectivesTriangulated) {
    GameState gs = shoot_step();
    const PrimaryCardFile c = attached(gs, "reconnaissance", "triangulation");
    EXPECT_EQ(c.card.blocks[1].first_round, 2);
    EXPECT_EQ(c.card.blocks[1].trigger, ScoringTrigger::EndOfYourTurn);
    EXPECT_EQ(vp(gs, c, 1), (V{0, 0, 0}));
    tag(gs, "triangulated", objective_subject(kCentre));
    EXPECT_EQ(vp(gs, c, 1), (V{3, 0, 0}));
    tag(gs, "triangulated", objective_subject(kBHome));
    EXPECT_EQ(vp(gs, c, 1), (V{0, 6, 0}));
    tag(gs, "triangulated", objective_subject(kAHome));
    EXPECT_EQ(vp(gs, c, 1), (V{0, 0, 10}));
    // Triangulate tags its objective "triangulated" for the battle.
    const ActionDefinition& t = gs.actions[action_index(gs, "Triangulate")];
    EXPECT_EQ(t.effect_tag, "triangulated");
    EXPECT_EQ(t.effect_tag_lifetime, TagLifetime::Battle);
    EXPECT_TRUE(t.effect_place_marker);
}

TEST(MC_Triangulation, EndOfBattleFourOrMoreObjectives) {
    GameState gs = shoot_step();
    const PrimaryCardFile c = card("reconnaissance", "triangulation");
    EXPECT_EQ(c.card.blocks[2].trigger, ScoringTrigger::EndOfBattle);
    control(gs, {{kCentre, Side::A}, {kAHome, Side::A}, {kBHome, Side::A}});
    EXPECT_EQ(vp(gs, c, 2), V{0});  // the fixture's three
    ObjectiveArea fourth = gs.mission->objectives[kCentre];
    fourth.name = "Fourth";
    fourth.centre = Position{in(8), in(30), 0.0f};
    fourth.controller = Side::A;
    gs.mission->objectives.push_back(fourth);
    EXPECT_EQ(vp(gs, c, 2), V{10});
}

// ==== Priority Assets ====

TEST(MC_ExtractRelic, SensorSweepAndAnEnemyUnitThatStartedWithinRangeDestroyed) {
    GameState gs = shoot_step();
    const PrimaryCardFile c = attached(gs, "priority_assets", "extract_relic");
    EXPECT_EQ(vp(gs, c, 0), (V{0, 0, 0}));
    completed(gs, "Sensor Sweep", units_of(gs, Side::A)[0]);
    EXPECT_EQ(vp(gs, c, 0), (V{4, 0, 0}));
    destroyed(gs, Side::B, {}, {kSwRuin});  // within a terrain area but within range of no objective
    EXPECT_EQ(vp(gs, c, 0), (V{4, 0, 0}));
    destroyed(gs, Side::B, {kAHome});
    EXPECT_EQ(vp(gs, c, 0), (V{4, 3, 0}));
}

TEST(MC_ExtractRelic, OnlyOneOpponentsMarkerInATerrainAreaYourUnitsHoldAlone) {
    GameState gs = shoot_step();
    const PrimaryCardFile c = card("priority_assets", "extract_relic");
    const UnitId lord = unit_named(gs, Side::A, "Chaos Lord");
    marker(gs, Side::B, area_subject(kSwRuin));
    EXPECT_EQ(vp(gs, c, 0)[2], 0);  // no friendly unit within that area
    put(gs, lord, 9, 20);
    EXPECT_EQ(vp(gs, c, 0)[2], 4);
    EXPECT_EQ(vp(gs, c, 2), V{5});  // the end of the battle's row
    const UnitId gant = units_of(gs, Side::B)[0];
    put(gs, gant, 9, 22.5f);  // an enemy unit within that area too
    EXPECT_EQ(vp(gs, c, 0)[2], 0);
    put(gs, gant, 22, 50);
    marker(gs, Side::A, objective_subject(kCentre));  // a marker of yours changes nothing
    EXPECT_EQ(vp(gs, c, 0)[2], 4);
    marker(gs, Side::B, objective_subject(kCentre));  // two of the opponent's: not only one
    EXPECT_EQ(vp(gs, c, 0)[2], 0);
    EXPECT_EQ(vp(gs, c, 2), V{0});
}

TEST(MC_ExtractRelic, SecondRoundOnwardsAnObjectiveExcludingYourHome) {
    GameState gs = shoot_step();
    const PrimaryCardFile c = card("priority_assets", "extract_relic");
    EXPECT_EQ(c.card.blocks[1].first_round, 2);
    EXPECT_EQ(c.card.blocks[2].trigger, ScoringTrigger::EndOfBattle);
    control(gs, {{kAHome, Side::A}});
    EXPECT_EQ(vp(gs, c, 1), V{0});
    control(gs, {{kCentre, Side::A}});
    EXPECT_EQ(vp(gs, c, 1), V{4});
}

TEST(MC_Sabotage, ThreePerUnitThatCommittedSabotageAndTwoMoreWithinRangeOfAnObjectiveInTheOpponentsTerritory) {
    GameState gs = shoot_step();
    const PrimaryCardFile c = attached(gs, "priority_assets", "sabotage");
    const std::vector<UnitId> a = units_of(gs, Side::A);
    EXPECT_EQ(vp(gs, c, 0), (V{0, 0}));
    completed(gs, "Sabotage", a[0]);
    completed(gs, "Sabotage", a[1]);
    put(gs, a[0], 22, 8);   // within range of your home only
    put(gs, a[1], 22, 52.5f);  // within range of the opponent's home, in its territory
    EXPECT_EQ(vp(gs, c, 0), (V{6, 2}));
    put(gs, a[0], 22, 26);  // within range of the Centre, partly in the opponent's territory (D-120)
    EXPECT_EQ(vp(gs, c, 0), (V{6, 4}));
    put(gs, a[2], 18, 54);  // within range there, but it committed no sabotage
    EXPECT_EQ(vp(gs, c, 0), (V{6, 4}));
}

TEST(MC_Sabotage, SecondRoundOnwardsAnObjectiveExcludingYourHome) {
    GameState gs = shoot_step();
    const PrimaryCardFile c = card("priority_assets", "sabotage");
    EXPECT_EQ(c.card.blocks.size(), 2u);
    EXPECT_EQ(c.card.blocks[1].first_round, 2);
    control(gs, {{kAHome, Side::A}});
    EXPECT_EQ(vp(gs, c, 1), V{0});
    control(gs, {{kBHome, Side::A}});
    EXPECT_EQ(vp(gs, c, 1), V{4});
}

TEST(MC_SecureAsset, SecuredTheAssetAndAnEnemyUnitThatStartedWithinRangeOfACentralObjectiveDestroyed) {
    GameState gs = shoot_step();
    const PrimaryCardFile c = attached(gs, "priority_assets", "secure_asset");
    EXPECT_EQ(vp(gs, c, 0), (V{0, 0}));
    completed(gs, "Secure Asset", units_of(gs, Side::A)[0]);
    destroyed(gs, Side::B, {kBHome});  // not a central objective
    EXPECT_EQ(vp(gs, c, 0), (V{4, 0}));
    destroyed(gs, Side::B, {kCentre});
    EXPECT_EQ(vp(gs, c, 0), (V{4, 2}));
}

TEST(MC_SecureAsset, SecondRoundOnwardsAnObjectiveExcludingYourHomeAndThreeOrMore) {
    GameState gs = shoot_step();
    const PrimaryCardFile c = card("priority_assets", "secure_asset");
    EXPECT_EQ(c.card.blocks[1].first_round, 2);
    control(gs, {{kAHome, Side::A}});
    EXPECT_EQ(vp(gs, c, 1), (V{0, 0}));
    control(gs, {{kAHome, Side::A}, {kCentre, Side::A}});
    EXPECT_EQ(vp(gs, c, 1), (V{4, 0}));
    control(gs, {{kAHome, Side::A}, {kCentre, Side::A}, {kBHome, Side::A}});
    EXPECT_EQ(vp(gs, c, 1), (V{4, 4}));
}

TEST(MC_VanguardOperation, PerformedAVanguardOperationAndAnEnemyUnitDestroyed) {
    GameState gs = shoot_step();
    const PrimaryCardFile c = attached(gs, "priority_assets", "vanguard_operation");
    EXPECT_EQ(vp(gs, c, 0), (V{0, 0}));
    completed(gs, "Vanguard Operation", units_of(gs, Side::A)[0]);
    EXPECT_EQ(vp(gs, c, 0), (V{4, 0}));
    destroyed(gs, Side::B);
    EXPECT_EQ(vp(gs, c, 0), (V{4, 2}));
}

TEST(MC_VanguardOperation, SecondRoundOnwardsAnObjectiveAndAtTheEndYourOpponentsHome) {
    GameState gs = shoot_step();
    const PrimaryCardFile c = card("priority_assets", "vanguard_operation");
    EXPECT_EQ(c.card.blocks[1].first_round, 2);
    EXPECT_EQ(c.card.blocks[2].trigger, ScoringTrigger::EndOfBattle);
    control(gs, {{kAHome, Side::A}});
    EXPECT_EQ(vp(gs, c, 1), V{0});
    EXPECT_EQ(vp(gs, c, 2), V{0});
    control(gs, {{kCentre, Side::A}});
    EXPECT_EQ(vp(gs, c, 1), V{4});
    EXPECT_EQ(vp(gs, c, 2), V{0});
    control(gs, {{kBHome, Side::A}});
    EXPECT_EQ(vp(gs, c, 1), V{4});
    EXPECT_EQ(vp(gs, c, 2), V{10});
}

TEST(MC_VitalLink, CentralObjectiveAndOnePerMarkerWithinRangeOfThem) {
    GameState gs = shoot_step();
    const PrimaryCardFile c = attached(gs, "priority_assets", "vital_link");
    marker(gs, Side::A, objective_subject(kCentre));
    marker(gs, Side::A, objective_subject(kCentre));
    marker(gs, Side::A, objective_subject(kBHome));  // not within range of a central objective
    marker(gs, Side::B, objective_subject(kCentre));  // the opponent's
    EXPECT_EQ(vp(gs, c, 0), (V{0, 0}));  // cumulative: nothing without the first row
    control(gs, {{kCentre, Side::A}});
    EXPECT_EQ(vp(gs, c, 0), (V{2, 2}));
}

TEST(MC_VitalLink, SecondRoundOnwardsAnObjectiveAndFourMoreIfOneIsCentral) {
    GameState gs = shoot_step();
    const PrimaryCardFile c = card("priority_assets", "vital_link");
    EXPECT_EQ(c.card.blocks[1].first_round, 2);
    control(gs, {{kAHome, Side::A}});
    EXPECT_EQ(vp(gs, c, 1), (V{0, 0}));
    control(gs, {{kAHome, Side::A}, {kBHome, Side::A}});
    EXPECT_EQ(vp(gs, c, 1), (V{4, 0}));
    control(gs, {{kAHome, Side::A}, {kBHome, Side::A}, {kCentre, Side::A}});
    EXPECT_EQ(vp(gs, c, 1), (V{4, 4}));
}

TEST(MC_VitalLink, EndOfBattleYourOpponentsHome) {
    GameState gs = shoot_step();
    const PrimaryCardFile c = card("priority_assets", "vital_link");
    EXPECT_EQ(c.card.blocks[2].trigger, ScoringTrigger::EndOfBattle);
    control(gs, {{kCentre, Side::A}});
    EXPECT_EQ(vp(gs, c, 2), V{0});
    control(gs, {{kBHome, Side::A}});
    EXPECT_EQ(vp(gs, c, 2), V{10});
}

// ==== D126_Engine: the fixture's pair played ====

namespace {

std::vector<event::MissionVpScored> scored(const std::vector<GameEvent>& events, Side side) {
    std::vector<event::MissionVpScored> out;
    for (const event::MissionVpScored& e : events_of<event::MissionVpScored>(events)) {
        if (e.side == side) out.push_back(e);
    }
    return out;
}

// The start of play for D126_Engine and the replay: Side A's first Shoot step, the Chaos Lord on the Centre and Side
// B's first Genestealers in the South-west ruin (in Side A's territory), every other unit parked.
GameState engine_start() {
    GameState gs = shoot_step();
    put(gs, unit_named(gs, Side::A, "Chaos Lord"), 22, 30);
    put(gs, unit_named(gs, Side::B, "Genestealers"), 8.8f, 18.8f);
    return gs;
}

}  // namespace

TEST(D126_Engine, SearchAndScourAndVanguardOperationScoreAtTheirMoments) {
    GameState gs = engine_start();
    const UnitId stealers = unit_named(gs, Side::B, "Genestealers");
    // To the end of Side A's turn: Search and Scour's central objective (3).
    std::vector<GameEvent> events;
    for (int i = 0; i < 400 && gs.pending && turn_side(gs) == Side::A; ++i) {
        auto e = apply_action(gs, decider(gs), neutral_action(gs));
        events.insert(events.end(), e.begin(), e.end());
    }
    std::vector<event::MissionVpScored> a = scored(events, Side::A);
    ASSERT_EQ(a.size(), 1u);
    EXPECT_EQ(a[0].card_name, "Search and Scour");
    EXPECT_EQ(a[0].block, 0u);
    EXPECT_EQ(a[0].row, 0u);
    EXPECT_EQ(a[0].vp, 3);
    // Side B's Shoot step: the Genestealers start Vanguard Operation in the South-west ruin.
    wh40k::test::play_neutral_until(gs, [](const GameState& g) {
        return g.flow.stage == Stage::Shoot && turn_side(g) == Side::B;
    });
    ASSERT_EQ(gs.flow.stage, Stage::Shoot);
    const action::StartAction start{stealers, action_index(gs, "Vanguard Operation"), area_subject(kSwRuin)};
    const std::vector<GameAction> legal = legal_actions(gs, Side::B);
    EXPECT_NE(std::find(legal.begin(), legal.end(), GameAction{start}), legal.end());
    // Not in a terrain area of its own territory.
    EXPECT_FALSE(validate_action(gs, Side::B, action::StartAction{stealers, start.action, area_subject(4)}).ok());
    ASSERT_TRUE(validate_action(gs, Side::B, start).ok());
    events = apply_action(gs, Side::B, start);
    // To the end of Side B's turn: no Side A unit within the ruin, so it completes and scores 4.
    for (int i = 0; i < 400 && gs.pending && turn_side(gs) == Side::B; ++i) {
        auto e = apply_action(gs, decider(gs), neutral_action(gs));
        events.insert(events.end(), e.begin(), e.end());
    }
    ASSERT_EQ(gs.mission->state->history.actions_completed.size(), 1u);
    const std::vector<event::MissionVpScored> b = scored(events, Side::B);
    ASSERT_EQ(b.size(), 1u);
    EXPECT_EQ(b[0].card_name, "Vanguard Operation");
    EXPECT_EQ(b[0].block, 0u);
    EXPECT_EQ(b[0].row, 0u);
    EXPECT_EQ(b[0].vp, 4);
    // The action that ends Side B's turn runs on through Side A's battle round 2 Command phase (no decision there),
    // whose end scores Search and Scour's 4 for the Centre.
    a = scored(events, Side::A);
    ASSERT_EQ(a.size(), 1u);
    EXPECT_EQ(a[0].block, 1u);
    EXPECT_EQ(a[0].vp, 4);
    EXPECT_EQ(vp_tally(gs).cards[0], 7);
    EXPECT_EQ(vp_tally(gs).cards[1], 4);
}

TEST(D126_Engine, AVanguardOperationWithAnEnemyUnitInItsTerrainAreaIsNotCompleted) {
    GameState gs = engine_start();
    const UnitId stealers = unit_named(gs, Side::B, "Genestealers");
    wh40k::test::play_neutral_until(gs, [](const GameState& g) {
        return g.flow.stage == Stage::Shoot && turn_side(g) == Side::B;
    });
    ASSERT_EQ(gs.flow.stage, Stage::Shoot);
    const action::StartAction start{stealers, action_index(gs, "Vanguard Operation"), area_subject(kSwRuin)};
    ASSERT_TRUE(validate_action(gs, Side::B, start).ok());
    std::vector<GameEvent> events = apply_action(gs, Side::B, start);
    put(gs, unit_named(gs, Side::A, "Chaos Lord"), 13.4f, 21.9f);  // by hand: a Side A unit within the ruin, not engaged
    for (int i = 0; i < 400 && gs.pending && turn_side(gs) == Side::B; ++i) {
        auto e = apply_action(gs, decider(gs), neutral_action(gs));
        events.insert(events.end(), e.begin(), e.end());
    }
    EXPECT_TRUE(gs.mission->state->history.actions_completed.empty());
    EXPECT_TRUE(scored(events, Side::B).empty());
}

// ==== D126_Replay: tests/replays/m124_primaries.json ====

namespace {

std::filesystem::path m124_path() { return repo_root() / "tests/replays/m124_primaries.json"; }

GameState m124_initial() {
    GameState gs = engine_start();
    gs.dice = DiceState{124, 0};
    return gs;
}

// Neutral answers (every roll made, every window declined), the Genestealers starting Vanguard Operation in the
// South-west ruin at Side B's first Shoot step, to Side A's battle round 2 Movement phase.
Match m124_match() {
    Match match(m124_initial(), RollMode::Paced);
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
        } else if (!started && gs.flow.stage == Stage::Shoot && turn_side(gs) == Side::B &&
                   std::holds_alternative<decision::Shoot>(gs.pending->kind)) {
            a = action::StartAction{unit_named(gs, Side::B, "Genestealers"), action_index(gs, "Vanguard Operation"),
                                    area_subject(kSwRuin)};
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

TEST(D126_Replay, TheM124ReplayScoresSearchAndScourAndVanguardOperation) {
    const Replay saved = load_replay(m124_path());
    EXPECT_EQ(saved.format, kReplayFormatLastCoreStratagems);  // format 7 (8 since M126, D-128)
    const ReplayResult r = run_replay(saved, repo_root());
    ASSERT_TRUE(r.ok()) << *r.failed_step << ": " << r.reasons.front();
    EXPECT_EQ(replay_expectation(r.final_state), saved.expect);
    const auto a = scored(r.events, Side::A);
    const auto b = scored(r.events, Side::B);
    ASSERT_EQ(a.size(), 2u);  // the Centre at the end of turn 1 (3), then 4 for it as round 2's Command phase ends
    EXPECT_EQ(a[0].card_name, "Search and Scour");
    EXPECT_EQ(a[0].vp, 3);
    EXPECT_EQ(a[1].block, 1u);
    EXPECT_EQ(a[1].vp, 4);
    ASSERT_EQ(b.size(), 1u);
    EXPECT_EQ(b[0].card_name, "Vanguard Operation");
    EXPECT_EQ(b[0].vp, 4);
    const Match match = m124_match();
    EXPECT_EQ(match.steps(), saved.steps);
    EXPECT_EQ(match.state(), r.final_state);
}

// Writes tests/replays/m124_primaries.json. Run on purpose only:
//   wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D126_Replay.DISABLED_RegenerateM124Replay
TEST(D126_Replay, DISABLED_RegenerateM124Replay) {
    const Match match = m124_match();
    const Replay replay = match.to_replay(
        "M124 (D-126): the Reconnaissance and Priority Assets decks on tests/data/scenarios/m124_primaries_44x60.json "
        "(seed 124, state form from Side A's first Shoot step with every unit parked by hand, the Chaos Lord on the "
        "Centre and Side B's first Genestealers in the South-west ruin): Search and Scour (Side A) scores its central "
        "objective at the end of Side A's turn 1; the Genestealers start Vanguard Operation (Side B's card's action) at "
        "Side B's first Shoot step, complete it at the end of Side B's turn and score 4; then Search and Scour's 4 for "
        "the Centre as Side A's battle round 2 Command phase ends. Every other answer is neutral.");
    const ReplayResult r = run_replay(replay, repo_root());
    ASSERT_TRUE(r.ok()) << *r.failed_step << ": " << r.reasons.front();
    std::printf("steps %zu\n", replay.steps.size());
    save_replay(replay, m124_path());
}
