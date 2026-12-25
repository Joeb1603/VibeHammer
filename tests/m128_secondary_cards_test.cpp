// M128 (D-130): the 18 secondary mission cards (docs/gdmissions/missions/secondary.md) as data files
// (data/missions/secondaries/), the deck of data/missions/mission_pack.json. Each MC_ test names its card and checks a
// block's rows against a game set up for it: the card fixture (tests/data/scenarios/m128_cards_44x60.json: Hammer and
// Anvil, Side B the Attacker in the north, typed objectives as terrain areas with two expansion objectives, mission
// state) at Side A's first Shoot step, every unit parked by hand, with control, the turn history, tags and units set as
// the row reads them; a card that can be a Fixed mission has its Fixed rows and its Tactical rows tested separately, and
// a WHEN DRAWN section its conditions. D130_Files: the card files and the deck. D130_Language: the scoring language's
// additions (units by starting strength, CHARACTER models and W, units embarked or not on the battlefield, within X" of
// a battlefield edge and pairs of opposite edges, objectives not controlled by a player, a tag about a unit within range,
// CHARACTER models lost during the battle; a selection for each objective and one the opponent makes), their JSON and
// the data check. D130_Engine: the deck in a mission-pack game (tests/data/scenarios/m128_secondaries.json), the WHEN
// DRAWN selections made in the engine. D130_Replay: tests/replays/m128_secondaries.json.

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
#include "core/data/scenario_loader.hpp"
#include "core/data/secondary_cards.hpp"
#include "core/dice/dice.hpp"
#include "core/engine/engine.hpp"
#include "core/engine/mission_state.hpp"
#include "core/engine/replay.hpp"
#include "core/model/keywords.hpp"
#include "core/rules/card_rules.hpp"
#include "core/rules/scoring.hpp"
#include "core/rules/secondaries.hpp"
#include "core/serialization/engine_json.hpp"
#include "core/serialization/json.hpp"
#include "core/state/mission_queries.hpp"
#include "core/state/pre_battle.hpp"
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

constexpr const char* kCardFixture = "tests/data/scenarios/m128_cards_44x60.json";
constexpr const char* kPackFixture = "tests/data/scenarios/m128_secondaries.json";
constexpr const char* kMission = "data/missions/mission_pack.json";
constexpr const char* kCards = "data/missions/secondaries/";

constexpr std::uint32_t kCentre = 0;  // central objective at (22", 30"), 12" across, in No Man's Land
constexpr std::uint32_t kAHome = 1;   // Side A's home objective at (22", 6")
constexpr std::uint32_t kBHome = 2;   // Side B's home objective at (22", 54")
constexpr std::uint32_t kWest = 3;    // expansion objective at (3.5", 30"), 5" across, in No Man's Land
constexpr std::uint32_t kEast = 4;    // expansion objective at (40.5", 30")
constexpr std::uint32_t kSwRuin = 3;  // the South-west ruin's terrain area (Side A's territory)
constexpr std::uint32_t kNeRuin = 4;  // the North-east ruin's terrain area (Side B's territory)

// The site's 18 cards, in its order (the deck's).
const std::vector<std::string> kDeck = {
    "A Grievous Blow",    "A Tempting Target", "Assassination",     "Beacon",          "Behind Enemy Lines",
    "Bring It Down",      "Burden of Trust",   "Centre Ground",     "Cleanse",         "Defend Stronghold",
    "Display of Might",   "Engage on All Fronts", "Forward Position", "No Prisoners",  "Outflank",
    "Overwhelming Force", "Plunder",           "Secure No Man's Land"};

std::string file_of(std::string name) {
    std::string out;
    for (const char c : name) {
        if (c == ' ') out += '_';
        else if (c != '\'') out += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return out + ".json";
}

SecondaryCardFile card_file(const std::string& name) { return load_secondary_card(repo_root() / kCards / file_of(name)); }
SecondaryCard card(const std::string& name) { return card_file(name).card; }

std::vector<UnitId> units_of(const GameState& gs, Side side) {
    std::vector<UnitId> out;
    for (const Unit& u : gs.units) {
        if (u.side == side) out.push_back(u.id);
    }
    return out;
}

// Moves every model of the unit by hand into rows of five centred on (x", y"), 0.25" apart (as M124's).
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

// M124's parking: Side A's units along x 22" (y 10" to 21"), Side B's in rows at y 52" and 47" and the ninth at
// (22", 43"); none within range of an objective or within a terrain area.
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

// The card fixture at Side A's first Shoot step (battle turn 1), every unit parked, nothing controlled.
GameState make_shoot_step() {
    GameState gs = load_scenario(repo_root() / kCardFixture, repo_root());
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

GameState shoot_step() {
    static const GameState base = make_shoot_step();
    return base;
}

void control(GameState& gs, std::initializer_list<std::pair<std::uint32_t, Side>> now) {
    for (ObjectiveArea& o : gs.mission->objectives) o.controller.reset();
    for (const auto& [o, s] : now) gs.mission->objectives[o].controller = s;
}

// A unit of `side` (the next not yet recorded) recorded as destroyed in battle turn `turn` (this one by default), with
// its starting strength and the objectives it started the turn within range of.
void destroyed(GameState& gs, Side side, int starting_strength = 5, std::vector<std::size_t> started = {},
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
    d.starting_strength = starting_strength;
    gs.mission->state->history.destroyed_units.push_back(d);
}

// A model of `side` recorded as destroyed in battle turn `turn` (this one by default).
void model_destroyed(GameState& gs, Side side, bool character, int wounds, std::optional<int> turn = std::nullopt) {
    const UnitId unit = units_of(gs, side).front();
    const auto n = static_cast<std::uint32_t>(gs.mission->state->history.destroyed_models.size());
    gs.mission->state->history.destroyed_models.push_back(
        DestroyedModel{unit, ModelId{900 + n}, side, turn.value_or(battle_turn(gs)), character, wounds});
    if (character) ++gs.mission->state->history.character_models_destroyed[side_index(side)];
}

void tag(GameState& gs, const std::string& name, const MissionSubject& subject, Side owner = Side::A,
         std::optional<MissionSubject> about = std::nullopt) {
    (void)add_tag(gs, MissionTag{name, subject, owner, TagLifetime::Battle, battle_turn(gs), about});
}

// Each row's VP of the block, for Side A now.
std::vector<int> vp(const GameState& gs, const ScoringBlock& b) {
    std::vector<int> out;
    for (const RowOutcome& r : evaluate_block(gs, Side::A, b)) out.push_back(r.vp);
    return out;
}
std::vector<int> fixed_vp(const GameState& gs, const SecondaryCard& c) { return vp(gs, c.fixed->at(0)); }
std::vector<int> tactical_vp(const GameState& gs, const SecondaryCard& c, std::size_t b = 0) {
    return vp(gs, c.tactical.at(b));
}

// The deck attached to the card fixture with a card left in Side A's deck, so WHEN DRAWN can redraw.
GameState with_deck(GameState gs) {
    std::vector<SecondaryCardFile> files;
    for (const std::string& n : kDeck) files.push_back(card_file(n));
    attach_secondary_deck(gs, files);
    gs.mission->secondaries->hands[0].deck = {"No Prisoners"};
    return gs;
}

bool redraws(const GameState& gs, const std::string& name) {
    return when_drawn_redraw_applies(gs, Side::A, *find_secondary_card(gs, name));
}

// `name` an active Tactical card of `side`'s (in Mission::cards), returning its index.
std::size_t activate(GameState& gs, const std::string& name, Side side = Side::A) {
    gs.mission->cards.push_back(secondary_scoring_card(gs, card(name), side, SecondaryMode::Tactical));
    return gs.mission->cards.size() - 1;
}

bool any_character(const Unit& u) {
    return std::any_of(u.models.begin(), u.models.end(), [&u](const Model& m) { return is_character(u, m); });
}

using V = std::vector<int>;

}  // namespace

// ==== D130_Files: the 18 card files and the deck ====

TEST(D130_Files, TheMissionsDeckIsTheEighteenCardsInTheSitesOrder) {
    const Json mission = read_json_file(repo_root() / kMission);
    ASSERT_TRUE(mission.contains("secondary_deck"));
    std::vector<std::string> names;
    for (const Json& f : mission.at("secondary_deck")) {
        SCOPED_TRACE(f.get<std::string>());
        const SecondaryCardFile c = load_secondary_card(repo_root() / f.get<std::string>());
        EXPECT_EQ(f.get<std::string>(), std::string(kCards) + file_of(c.card.name));
        names.push_back(c.card.name);
    }
    EXPECT_EQ(names, kDeck);
    // The Companion's step 14: 20 VP at most per Fixed card.
    EXPECT_EQ(mission.at("vp_caps").at("fixed_card"), 20);
}

TEST(D130_Files, FourCardsCanBeFixedMissions) {
    std::vector<std::string> fixed;
    for (const std::string& n : kDeck) {
        if (card(n).fixed) fixed.push_back(n);
    }
    EXPECT_EQ(fixed, (std::vector<std::string>{"A Grievous Blow", "Assassination", "Bring It Down", "Engage on All Fronts"}));
}

TEST(D130_Files, TheDeckLoadsInAMissionPackGameAndPassesTheDataCheck) {
    const GameState gs = load_scenario(repo_root() / kPackFixture, repo_root());
    ASSERT_TRUE(has_secondaries(gs));
    EXPECT_EQ(gs.mission->secondaries->deck.size(), 18u);
    EXPECT_EQ(fixed_pairs(gs).size(), 6u);  // step 6: two of the four
    EXPECT_NO_THROW(check_secondary_data(gs, "m128"));
    // The M126 fixture keeps M126's mission, without a deck (D-130: frozen in tests/data/missions/).
    EXPECT_FALSE(has_secondaries(load_scenario(repo_root() / "tests/data/scenarios/m126_mission_pack.json", repo_root())));
}

TEST(D130_Files, CleanseAndPlunderAreM120sDefinitionsWithAnEffectLabelOfOurOwn) {
    const Json m120 = read_json_file(repo_root() / "tests/data/scenarios/m120_card_actions_44x60.json");
    for (const std::string name : {"Cleanse", "Plunder"}) {
        SCOPED_TRACE(name);
        const Json file = read_json_file(repo_root() / kCards / file_of(name));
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
        // A secondary card's action belongs to the card (D-129: startable only while it is active).
        const SecondaryCardFile c = card_file(name);
        ASSERT_EQ(c.actions.size(), 1u);
        EXPECT_EQ(c.actions[0].secondary, name);
    }
    for (const std::string& n : kDeck) {
        if (n != "Cleanse" && n != "Plunder") EXPECT_TRUE(card_file(n).actions.empty()) << n;
    }
}

// ==== MC_: each card's rows ====

TEST(MC_AGrievousBlow, FixedFourPerEnemyUnitOfStartingStrengthThirteenOrMoreDestroyedThisTurn) {
    GameState gs = shoot_step();
    const SecondaryCard c = card("A Grievous Blow");
    EXPECT_EQ(fixed_vp(gs, c), V{0});
    destroyed(gs, Side::B, 20);
    destroyed(gs, Side::B, 13);
    destroyed(gs, Side::B, 12);                        // too small
    destroyed(gs, Side::A, 20);                        // friendly
    destroyed(gs, Side::B, 20, {}, battle_turn(gs) - 1);  // the previous turn
    EXPECT_EQ(fixed_vp(gs, c), V{8});
}

TEST(MC_AGrievousBlow, TacticalFiveIfOneOrMoreWereDestroyedThisTurn) {
    GameState gs = shoot_step();
    const SecondaryCard c = card("A Grievous Blow");
    destroyed(gs, Side::B, 12);
    EXPECT_EQ(tactical_vp(gs, c), V{0});
    destroyed(gs, Side::B, 13);
    destroyed(gs, Side::B, 20);
    EXPECT_EQ(tactical_vp(gs, c), V{5});
}

TEST(MC_AGrievousBlow, WhenDrawnDiscardIfNoEnemyUnitOfStartingStrengthThirteenOrMore) {
    GameState gs = with_deck(shoot_step());
    for (Unit& u : gs.units) u.starting_strength = std::min(u.starting_strength, 12);
    EXPECT_TRUE(redraws(gs, "A Grievous Blow"));
    EXPECT_EQ(find_secondary_card(gs, "A Grievous Blow")->when_drawn.redraw, WhenDrawnRedraw::Discard);
    EXPECT_TRUE(find_secondary_card(gs, "A Grievous Blow")->when_drawn.optional);
    gs.find_unit(units_of(gs, Side::A).front())->starting_strength = 20;  // friendly: still none
    EXPECT_TRUE(redraws(gs, "A Grievous Blow"));
    gs.find_unit(units_of(gs, Side::B).front())->starting_strength = 13;
    EXPECT_FALSE(redraws(gs, "A Grievous Blow"));
}

TEST(MC_ATemptingTarget, FiveIfYouControlYourTemptingTarget) {
    GameState gs = shoot_step();
    const SecondaryCard c = card("A Tempting Target");
    control(gs, {{kCentre, Side::A}});
    EXPECT_EQ(tactical_vp(gs, c), V{0});
    tag(gs, "tempting_target", objective_subject(kWest), Side::A);
    EXPECT_EQ(tactical_vp(gs, c), V{0});
    control(gs, {{kWest, Side::A}});
    EXPECT_EQ(tactical_vp(gs, c), V{5});
    control(gs, {{kWest, Side::B}});
    EXPECT_EQ(tactical_vp(gs, c), V{0});
    EXPECT_EQ(c.tactical.at(0).trigger, ScoringTrigger::EndOfYourTurn);
}

TEST(MC_ATemptingTarget, WhenDrawnYourOpponentSelectsAnObjectiveInNoMansLandExcludingHomeObjectives) {
    GameState gs = shoot_step();
    const std::size_t ci = activate(gs, "A Tempting Target");
    const std::optional<CardSelection> s = card_selection(gs, SelectionDue{ci, 0, std::nullopt, std::nullopt});
    ASSERT_TRUE(s);
    EXPECT_EQ(s->side, Side::B);  // the opponent selects
    EXPECT_EQ(s->candidates, (std::vector<std::uint32_t>{kCentre, kWest, kEast}));
    EXPECT_EQ(s->min, 1);
    EXPECT_EQ(s->max, 1);
    EXPECT_EQ(gs.mission->cards[ci].rules.at(0).when, CardRuleWhen::WhenDrawn);
}

TEST(MC_Assassination, FixedThreePerEnemyCharacterModelDestroyedThisTurnPlusOneForWFourOrMore) {
    GameState gs = shoot_step();
    const SecondaryCard c = card("Assassination");
    EXPECT_EQ(fixed_vp(gs, c), (V{0, 0}));
    model_destroyed(gs, Side::B, true, 6);
    model_destroyed(gs, Side::B, true, 3);
    model_destroyed(gs, Side::B, false, 10);                       // not a CHARACTER
    model_destroyed(gs, Side::A, true, 5);                         // friendly
    model_destroyed(gs, Side::B, true, 6, battle_turn(gs) - 1);    // the previous turn
    EXPECT_EQ(fixed_vp(gs, c), (V{6, 1}));
    // "While this card is active": at the end of each turn (D-130), as A Grievous Blow's.
    EXPECT_EQ(c.fixed->at(0).trigger, ScoringTrigger::EndOfATurn);
}

TEST(MC_Assassination, TacticalFiveIfOneOrMoreEnemyCharacterModelsWereDestroyedThisTurn) {
    GameState gs = shoot_step();
    const SecondaryCard c = card("Assassination");
    model_destroyed(gs, Side::B, false, 3);
    EXPECT_EQ(tactical_vp(gs, c), (V{0, 0}));
    model_destroyed(gs, Side::B, true, 3);
    EXPECT_EQ(tactical_vp(gs, c), (V{5, 0}));
    EXPECT_EQ(c.tactical.at(0).trigger, ScoringTrigger::EndOfATurn);
}

TEST(MC_Assassination, TacticalOrFiveIfAllEnemyCharacterModelsHaveBeenDestroyedDuringTheBattle) {
    GameState gs = shoot_step();
    const SecondaryCard c = card("Assassination");
    std::vector<UnitId> characters;
    for (const Unit& u : gs.units) {
        if (u.side == Side::B && any_character(u)) characters.push_back(u.id);
    }
    ASSERT_FALSE(characters.empty());
    model_destroyed(gs, Side::B, true, 6, 0);  // before this turn
    EXPECT_EQ(tactical_vp(gs, c), (V{0, 0}));  // enemy CHARACTER models are left
    for (const UnitId id : characters) {
        Unit* u = gs.find_unit(id);
        u->models.erase(std::remove_if(u->models.begin(), u->models.end(), [u](const Model& m) { return is_character(*u, m); }),
                        u->models.end());
    }
    EXPECT_EQ(tactical_vp(gs, c), (V{0, 5}));
    // One in strategic reserves has not been destroyed.
    GameState held = gs;
    const GameState start = shoot_step();
    held.units.erase(std::remove_if(held.units.begin(), held.units.end(),
                                    [&characters](const Unit& u) { return u.id == characters.front(); }),
                     held.units.end());
    held.reserves.push_back(*start.find_unit(characters.front()));
    EXPECT_EQ(tactical_vp(held, c), (V{0, 0}));
    // Own decision (D-130): an army that never lost a CHARACTER model has not had them all destroyed.
    gs.mission->state->history.character_models_destroyed = {0, 0};
    EXPECT_EQ(tactical_vp(gs, c), (V{0, 0}));
}

TEST(MC_Beacon, ThreeOutsideYourDeploymentZoneOrFiveOutsideYourTerritory) {
    GameState gs = shoot_step();
    const SecondaryCard c = card("Beacon");
    const UnitId beacon = units_of(gs, Side::A).front();  // parked at y 10": Side A's deployment zone
    EXPECT_EQ(tactical_vp(gs, c), (V{0, 0}));
    tag(gs, "beacon", unit_subject(beacon));
    EXPECT_EQ(tactical_vp(gs, c), (V{0, 0}));
    put(gs, beacon, 30.0f, 24.0f);  // No Man's Land, Side A's territory
    EXPECT_EQ(tactical_vp(gs, c), (V{3, 0}));
    put(gs, beacon, 30.0f, 36.0f);  // Side B's territory
    EXPECT_EQ(tactical_vp(gs, c), (V{0, 5}));
    EXPECT_EQ(c.tactical.at(0).trigger, ScoringTrigger::EndOfOpponentsTurnOrLastRound);
}

TEST(MC_Beacon, WhenDrawnSelectOneFriendlyUnitOnTheBattlefieldOrEmbarked) {
    GameState gs = shoot_step();
    const std::size_t ci = activate(gs, "Beacon");
    const std::optional<CardSelection> s = card_selection(gs, SelectionDue{ci, 0, std::nullopt, std::nullopt});
    ASSERT_TRUE(s);
    EXPECT_EQ(s->side, Side::A);
    EXPECT_EQ(s->kind, ItemKind::Unit);
    std::vector<std::uint32_t> mine;
    for (const UnitId id : units_of(gs, Side::A)) mine.push_back(id.v);
    std::sort(mine.begin(), mine.end());
    EXPECT_EQ(s->candidates, mine);
    EXPECT_EQ(s->min, 1);
    EXPECT_EQ(s->max, 1);
    // A unit embarked within a TRANSPORT on the battlefield is a candidate too (D130_Language checks the count).
    EXPECT_EQ(card("Beacon").rules.at(0).select.at(0).also, AlsoUnits::Embarked);
}

TEST(MC_BehindEnemyLines, ThreePerFriendlyUnitWhollyWithinYourOpponentsDeploymentZoneUpToFive) {
    GameState gs = shoot_step();
    const SecondaryCard c = card("Behind Enemy Lines");
    const std::vector<UnitId> a = units_of(gs, Side::A);
    put(gs, a[0], 10.0f, 50.0f);
    EXPECT_EQ(tactical_vp(gs, c), V{3});
    put(gs, a[1], 34.0f, 50.0f);
    EXPECT_EQ(tactical_vp(gs, c), V{6});
    EXPECT_EQ(c.tactical.at(0).cap, std::optional<int>{5});  // MAX 5VP
    gs.find_unit(a[1])->battle_shocked = true;
    EXPECT_EQ(tactical_vp(gs, c), V{3});
    put(gs, a[0], 10.0f, 42.5f);  // partly outside
    EXPECT_EQ(tactical_vp(gs, c), V{0});
}

TEST(MC_BehindEnemyLines, WhenDrawnInTheFirstBattleRoundYouCanShuffleItBack) {
    GameState gs = with_deck(shoot_step());
    EXPECT_TRUE(redraws(gs, "Behind Enemy Lines"));
    const WhenDrawn& w = find_secondary_card(gs, "Behind Enemy Lines")->when_drawn;
    EXPECT_EQ(w.redraw, WhenDrawnRedraw::ShuffleBack);
    EXPECT_TRUE(w.optional);
    gs.flow.battle_round = 2;
    EXPECT_FALSE(redraws(gs, "Behind Enemy Lines"));
}

TEST(MC_BringItDown, FixedFourPerEnemyModelOfWTenOrMoreDestroyedThisTurn) {
    GameState gs = shoot_step();
    const SecondaryCard c = card("Bring It Down");
    model_destroyed(gs, Side::B, false, 9);
    EXPECT_EQ(fixed_vp(gs, c), V{0});
    model_destroyed(gs, Side::B, false, 10);
    model_destroyed(gs, Side::B, true, 14);
    model_destroyed(gs, Side::A, false, 12);                      // friendly
    model_destroyed(gs, Side::B, false, 12, battle_turn(gs) - 1);  // the previous turn
    EXPECT_EQ(fixed_vp(gs, c), V{8});
}

TEST(MC_BringItDown, TacticalFiveIfOneOrMoreWereDestroyedThisTurn) {
    GameState gs = shoot_step();
    const SecondaryCard c = card("Bring It Down");
    model_destroyed(gs, Side::B, false, 9);
    EXPECT_EQ(tactical_vp(gs, c), V{0});
    model_destroyed(gs, Side::B, false, 10);
    EXPECT_EQ(tactical_vp(gs, c), V{5});
}

TEST(MC_BringItDown, WhenDrawnDiscardIfNoEnemyModelOfWTenOrMoreIsOnTheBattlefield) {
    GameState gs = with_deck(shoot_step());
    for (Unit& u : gs.units) {
        for (Model& m : u.models) m.characteristics.wounds = std::min(m.characteristics.wounds, 9);
    }
    EXPECT_TRUE(redraws(gs, "Bring It Down"));
    gs.find_unit(units_of(gs, Side::A).front())->models.front().characteristics.wounds = 12;  // friendly
    EXPECT_TRUE(redraws(gs, "Bring It Down"));
    gs.find_unit(units_of(gs, Side::B).back())->models.back().characteristics.wounds = 10;
    EXPECT_FALSE(redraws(gs, "Bring It Down"));
}

TEST(MC_BurdenOfTrust, TwoPerObjectiveGuardedByYourArmyUpToFive) {
    GameState gs = shoot_step();
    const SecondaryCard c = card("Burden of Trust");
    const std::vector<UnitId> a = units_of(gs, Side::A);
    tag(gs, "guarded", objective_subject(kWest), Side::A, unit_subject(a[0]));
    control(gs, {{kWest, Side::A}});
    EXPECT_EQ(tactical_vp(gs, c), V{0});  // the guard is not within range
    put(gs, a[0], 3.5f, 30.0f);
    EXPECT_EQ(tactical_vp(gs, c), V{2});
    control(gs, {{kWest, Side::B}});
    EXPECT_EQ(tactical_vp(gs, c), V{0});  // nor while you don't control it
    control(gs, {{kWest, Side::A}, {kEast, Side::A}, {kCentre, Side::A}});
    tag(gs, "guarded", objective_subject(kEast), Side::A, unit_subject(a[1]));
    put(gs, a[1], 40.5f, 30.0f);
    tag(gs, "guarded", objective_subject(kCentre), Side::A, unit_subject(a[2]));
    put(gs, a[2], 22.0f, 26.0f);
    EXPECT_EQ(tactical_vp(gs, c), V{6});
    EXPECT_EQ(c.tactical.at(0).cap, std::optional<int>{5});
    // A unit within range guards only the objective it was selected for.
    put(gs, a[1], 22.0f, 34.0f);
    EXPECT_EQ(tactical_vp(gs, c), V{4});
    EXPECT_EQ(c.tactical.at(0).trigger, ScoringTrigger::EndOfOpponentsTurnOrLastRound);
}

TEST(MC_BurdenOfTrust, WhenDrawnAndAtTheStartOfYourTurnYouCanSelectAGuardForEachObjective) {
    GameState gs = shoot_step();
    const std::size_t ci = activate(gs, "Burden of Trust");
    const std::vector<CardRule>& rules = gs.mission->cards[ci].rules;
    ASSERT_EQ(rules.size(), 2u);
    EXPECT_EQ(rules[0].when, CardRuleWhen::WhenDrawn);
    EXPECT_EQ(rules[1].when, CardRuleWhen::StartOfYourTurn);
    for (const CardRule& r : rules) {
        EXPECT_TRUE(r.for_each_objective);
        EXPECT_EQ(r.lifetime, TagLifetime::StartOfOwnersNextTurn);  // "Until the start of your next turn"
    }
    const std::optional<CardSelection> s = card_selection(gs, SelectionDue{ci, 1, std::nullopt, std::size_t{kEast}});
    ASSERT_TRUE(s);
    EXPECT_EQ(s->side, Side::A);
    EXPECT_EQ(s->kind, ItemKind::Unit);
    EXPECT_EQ(s->candidates.size(), units_of(gs, Side::A).size());
    EXPECT_EQ(s->min, 0);  // "you can"
    EXPECT_EQ(s->max, 1);
    EXPECT_FALSE(card_selection(gs, SelectionDue{ci, 1, std::nullopt, std::nullopt}));  // names its objective
}

TEST(MC_CentreGround, ThreeWithNoEnemyWithinThreeOrFiveWithNoEnemyWithinSix) {
    GameState gs = shoot_step();
    const SecondaryCard c = card("Centre Ground");
    const UnitId mine = units_of(gs, Side::A)[1];
    const UnitId theirs = units_of(gs, Side::B)[0];
    EXPECT_EQ(tactical_vp(gs, c), (V{0, 0}));
    put(gs, mine, 22.0f, 29.0f);
    EXPECT_EQ(tactical_vp(gs, c), (V{0, 5}));
    put(gs, theirs, 22.0f, 35.5f);  // within 6" of the centre, not 3"
    EXPECT_EQ(tactical_vp(gs, c), (V{3, 0}));
    put(gs, theirs, 22.0f, 32.0f);  // within 3"
    EXPECT_EQ(tactical_vp(gs, c), (V{0, 0}));
    put(gs, theirs, 6.0f, 52.0f);
    gs.find_unit(mine)->battle_shocked = true;
    EXPECT_EQ(tactical_vp(gs, c), (V{0, 0}));
}

TEST(MC_Cleanse, TwoForOneObjectiveCleansedThisTurnOrFiveForTwoOrMore) {
    GameState gs = shoot_step();
    const SecondaryCard c = card("Cleanse");
    gs.mission->state->tags.push_back(MissionTag{"cleansed", objective_subject(kEast), Side::A, TagLifetime::Battle,
                                                 battle_turn(gs) - 1, std::nullopt});  // a previous turn's
    EXPECT_EQ(tactical_vp(gs, c), (V{0, 0}));
    tag(gs, "cleansed", objective_subject(kWest));
    EXPECT_EQ(tactical_vp(gs, c), (V{2, 0}));
    tag(gs, "cleansed", objective_subject(kCentre), Side::B);  // the opponent's
    EXPECT_EQ(tactical_vp(gs, c), (V{2, 0}));
    tag(gs, "cleansed", objective_subject(kCentre));
    EXPECT_EQ(tactical_vp(gs, c), (V{0, 5}));
}

TEST(MC_Cleanse, WhenDrawnYouCanShuffleItBackIfPlunderIsActiveForYou) {
    GameState gs = with_deck(shoot_step());
    EXPECT_FALSE(redraws(gs, "Cleanse"));
    (void)activate(gs, "Plunder", Side::B);
    EXPECT_FALSE(redraws(gs, "Cleanse"));
    const std::size_t ci = activate(gs, "Plunder");
    EXPECT_TRUE(redraws(gs, "Cleanse"));
    EXPECT_TRUE(find_secondary_card(gs, "Cleanse")->when_drawn.optional);
    gs.mission->cards[ci].active = false;
    EXPECT_FALSE(redraws(gs, "Cleanse"));
}

TEST(MC_DefendStronghold, ThreeForYourHomeObjectivePlusTwoWithNoEnemyInYourDeploymentZone) {
    GameState gs = shoot_step();
    const SecondaryCard c = card("Defend Stronghold");
    EXPECT_EQ(c.tactical.at(0).first_round, 2);  // SECOND BATTLE ROUND ONWARDS
    EXPECT_EQ(c.tactical.at(0).trigger, ScoringTrigger::EndOfOpponentsTurnOrLastRound);
    EXPECT_EQ(tactical_vp(gs, c), (V{0, 0}));  // cumulative: only with the row above
    control(gs, {{kAHome, Side::A}});
    EXPECT_EQ(tactical_vp(gs, c), (V{3, 2}));
    put(gs, units_of(gs, Side::B)[0], 34.0f, 16.0f);
    EXPECT_EQ(tactical_vp(gs, c), (V{3, 0}));
    control(gs, {{kBHome, Side::A}});
    EXPECT_EQ(tactical_vp(gs, c), (V{0, 0}));
}

TEST(MC_DefendStronghold, WhenDrawnInTheFirstBattleRoundItIsShuffledBack) {
    GameState gs = with_deck(shoot_step());
    EXPECT_TRUE(redraws(gs, "Defend Stronghold"));
    EXPECT_FALSE(find_secondary_card(gs, "Defend Stronghold")->when_drawn.optional);
    gs.flow.battle_round = 2;
    EXPECT_FALSE(redraws(gs, "Defend Stronghold"));
}

TEST(MC_DisplayOfMight, TwoAtTheEndOfYourTurnAndFiveAtTheEndOfYourOpponentsWithMoreUnitsInNoMansLand) {
    GameState gs = shoot_step();
    const SecondaryCard c = card("Display of Might");
    ASSERT_EQ(c.tactical.size(), 2u);
    EXPECT_EQ(c.tactical[0].trigger, ScoringTrigger::EndOfYourTurn);
    EXPECT_EQ(c.tactical[1].trigger, ScoringTrigger::EndOfOpponentsTurn);
    const std::vector<UnitId> a = units_of(gs, Side::A);
    const std::vector<UnitId> b = units_of(gs, Side::B);
    // M124's parking leaves Side A's last two units at the north edge of its 18" zone or past it, in No Man's Land:
    // back into the zone first.
    put(gs, a[3], 8.0f, 6.0f);
    put(gs, a[4], 36.0f, 6.0f);
    EXPECT_EQ(tactical_vp(gs, c, 0), V{0});
    put(gs, a[0], 10.0f, 26.0f);
    put(gs, b[0], 34.0f, 34.0f);
    EXPECT_EQ(tactical_vp(gs, c, 0), V{0});  // one each
    put(gs, a[1], 34.0f, 26.0f);
    EXPECT_EQ(tactical_vp(gs, c, 0), V{2});
    EXPECT_EQ(tactical_vp(gs, c, 1), V{5});
    gs.find_unit(a[1])->battle_shocked = true;
    EXPECT_EQ(tactical_vp(gs, c, 0), V{0});
    gs.find_unit(a[1])->battle_shocked = false;
    gs.find_unit(b[0])->battle_shocked = true;  // excluded on both sides
    put(gs, a[1], 6.0f, 52.0f);
    EXPECT_EQ(tactical_vp(gs, c, 0), V{2});
}

TEST(MC_EngageOnAllFronts, FixedTwoForThreeTableQuartersOrFourForFour) {
    GameState gs = shoot_step();
    const SecondaryCard c = card("Engage on All Fronts");
    const std::vector<UnitId> a = units_of(gs, Side::A);
    put(gs, a[0], 8.0f, 8.0f);
    put(gs, a[1], 36.0f, 8.0f);
    EXPECT_EQ(fixed_vp(gs, c), (V{0, 0}));
    put(gs, a[2], 10.0f, 57.0f);
    EXPECT_EQ(fixed_vp(gs, c), (V{2, 0}));
    put(gs, a[3], 34.0f, 57.0f);
    EXPECT_EQ(fixed_vp(gs, c), (V{0, 4}));
    // Within 6" of the centre is no presence.
    put(gs, a[3], 25.0f, 33.0f);
    EXPECT_EQ(fixed_vp(gs, c), (V{2, 0}));
}

TEST(MC_EngageOnAllFronts, TacticalThreeForThreeTableQuartersOrFiveForFour) {
    GameState gs = shoot_step();
    const SecondaryCard c = card("Engage on All Fronts");
    const std::vector<UnitId> a = units_of(gs, Side::A);
    put(gs, a[0], 8.0f, 8.0f);
    put(gs, a[1], 36.0f, 8.0f);
    put(gs, a[2], 10.0f, 57.0f);
    EXPECT_EQ(tactical_vp(gs, c), (V{3, 0}));
    put(gs, a[3], 34.0f, 57.0f);
    EXPECT_EQ(tactical_vp(gs, c), (V{0, 5}));
    gs.find_unit(a[3])->battle_shocked = true;
    EXPECT_EQ(tactical_vp(gs, c), (V{3, 0}));
}

TEST(MC_ForwardPosition, FiveForYourOpponentsHomeObjectiveOrEachExpansionObjective) {
    GameState gs = shoot_step();
    const SecondaryCard c = card("Forward Position");
    EXPECT_EQ(tactical_vp(gs, c), (V{0, 0}));
    control(gs, {{kBHome, Side::A}});
    EXPECT_EQ(tactical_vp(gs, c), (V{5, 0}));
    control(gs, {{kWest, Side::A}});
    EXPECT_EQ(tactical_vp(gs, c), (V{0, 0}));
    control(gs, {{kWest, Side::A}, {kEast, Side::A}});
    EXPECT_EQ(tactical_vp(gs, c), (V{0, 5}));
    control(gs, {{kWest, Side::A}, {kEast, Side::A}, {kBHome, Side::A}});
    EXPECT_EQ(tactical_vp(gs, c), (V{5, 0}));  // one of the two (the first, at equal VP)
    // Own decision (D-130): on a layout without expansion objectives, "each expansion objective" is never met.
    for (ObjectiveArea& o : gs.mission->objectives) {
        if (o.kind == ObjectiveKind::Expansion) o.kind = ObjectiveKind::Central;
    }
    control(gs, {});
    EXPECT_EQ(tactical_vp(gs, c), (V{0, 0}));
}

TEST(MC_ForwardPosition, WhenDrawnInTheFirstBattleRoundYouCanShuffleItBack) {
    GameState gs = with_deck(shoot_step());
    EXPECT_TRUE(redraws(gs, "Forward Position"));
    EXPECT_TRUE(find_secondary_card(gs, "Forward Position")->when_drawn.optional);
    gs.flow.battle_round = 3;
    EXPECT_FALSE(redraws(gs, "Forward Position"));
}

TEST(MC_NoPrisoners, TwoPerEnemyUnitDestroyedThisTurnUpToFive) {
    GameState gs = shoot_step();
    const SecondaryCard c = card("No Prisoners");
    EXPECT_EQ(tactical_vp(gs, c), V{0});
    destroyed(gs, Side::B);
    destroyed(gs, Side::A);
    EXPECT_EQ(tactical_vp(gs, c), V{2});
    destroyed(gs, Side::B);
    destroyed(gs, Side::B);
    EXPECT_EQ(tactical_vp(gs, c), V{6});
    EXPECT_EQ(c.tactical.at(0).cap, std::optional<int>{5});
    EXPECT_EQ(c.tactical.at(0).trigger, ScoringTrigger::EndOfATurn);
}

TEST(MC_Outflank, ThreeForAUnitWithinSixOfAnEdgeNotWithinYourTerritory) {
    GameState gs = shoot_step();
    const SecondaryCard c = card("Outflank");
    const std::vector<UnitId> a = units_of(gs, Side::A);
    put(gs, a[0], 4.5f, 10.0f);  // near the west edge, in your territory
    EXPECT_EQ(tactical_vp(gs, c), (V{0, 0}));
    put(gs, a[0], 4.5f, 40.0f);  // near the west edge, Side B's territory
    EXPECT_EQ(tactical_vp(gs, c), (V{3, 0}));
    gs.find_unit(a[0])->battle_shocked = true;
    EXPECT_EQ(tactical_vp(gs, c), (V{0, 0}));
}

TEST(MC_Outflank, OrFiveForTwoUnitsWithinSixOfOppositeEdgesOneNotWithinYourTerritory) {
    GameState gs = shoot_step();
    const SecondaryCard c = card("Outflank");
    const std::vector<UnitId> a = units_of(gs, Side::A);
    put(gs, a[0], 4.5f, 10.0f);   // west edge, your territory
    put(gs, a[1], 41.0f, 10.0f);  // east edge, your territory (the Chaos Lord, one model)
    EXPECT_EQ(tactical_vp(gs, c), (V{0, 0}));
    put(gs, a[1], 41.0f, 40.0f);  // east edge, Side B's territory
    EXPECT_EQ(tactical_vp(gs, c), (V{0, 5}));
    // The south and north edges (the Designer's Note: those parallel to each other).
    put(gs, a[0], 22.0f, 3.0f);
    put(gs, a[1], 10.0f, 57.0f);
    EXPECT_EQ(tactical_vp(gs, c), (V{0, 5}));
    // Two adjacent edges are not opposite: the west and north edges.
    put(gs, a[0], 4.5f, 24.0f);  // west edge, your territory
    put(gs, a[1], 22.0f, 57.0f);
    EXPECT_EQ(tactical_vp(gs, c), (V{3, 0}));
}

TEST(MC_OverwhelmingForce, ThreePerEnemyUnitDestroyedThatStartedTheTurnWithinRangeOfAnObjectiveUpToFive) {
    GameState gs = shoot_step();
    const SecondaryCard c = card("Overwhelming Force");
    destroyed(gs, Side::B, 5, {});
    destroyed(gs, Side::A, 5, {kCentre});
    EXPECT_EQ(tactical_vp(gs, c), V{0});
    destroyed(gs, Side::B, 5, {kWest});
    EXPECT_EQ(tactical_vp(gs, c), V{3});
    destroyed(gs, Side::B, 5, {kBHome});
    EXPECT_EQ(tactical_vp(gs, c), V{6});
    EXPECT_EQ(c.tactical.at(0).cap, std::optional<int>{5});
}

TEST(MC_Plunder, FiveIfATerrainAreaWasPlunderedThisTurn) {
    GameState gs = shoot_step();
    const SecondaryCard c = card("Plunder");
    gs.mission->state->tags.push_back(MissionTag{"plundered", area_subject(kNeRuin), Side::A, TagLifetime::Battle,
                                                 battle_turn(gs) - 1, std::nullopt});
    EXPECT_EQ(tactical_vp(gs, c), V{0});
    tag(gs, "plundered", area_subject(kSwRuin), Side::B);
    EXPECT_EQ(tactical_vp(gs, c), V{0});
    tag(gs, "plundered", area_subject(kNeRuin));
    EXPECT_EQ(tactical_vp(gs, c), V{5});
}

TEST(MC_Plunder, WhenDrawnYouCanShuffleItBackIfCleanseIsActiveForYou) {
    GameState gs = with_deck(shoot_step());
    EXPECT_FALSE(redraws(gs, "Plunder"));
    (void)activate(gs, "Cleanse");
    EXPECT_TRUE(redraws(gs, "Plunder"));
    gs.mission->secondaries->hands[0].deck.clear();  // nothing left to draw (D-129)
    EXPECT_FALSE(redraws(gs, "Plunder"));
}

TEST(MC_SecureNoMansLand, FiveForTwoOrMoreObjectivesInNoMansLandExcludingYourHome) {
    GameState gs = shoot_step();
    const SecondaryCard c = card("Secure No Man's Land");
    control(gs, {{kCentre, Side::A}, {kAHome, Side::A}});
    EXPECT_EQ(tactical_vp(gs, c), V{0});
    control(gs, {{kCentre, Side::A}, {kWest, Side::B}, {kEast, Side::A}});
    EXPECT_EQ(tactical_vp(gs, c), V{5});
    control(gs, {{kWest, Side::A}});
    EXPECT_EQ(tactical_vp(gs, c), V{0});
}

// ==== D130_Language: the additions to the scoring language ====

namespace {

// A count read the way a card file's is (in a row of a card).
Json card_around(const Json& count, const Json& rule = Json()) {
    Json c{{"name", "C"}, {"side", "A"}, {"kind", "secondary"},
           {"blocks", Json::array({Json{{"when", "end_of_your_turn"}, {"rows", Json::array({Json{{"vp", 1}, {"count", count}}})}}})}};
    if (!rule.is_null()) c["rules"] = Json::array({rule});
    return c;
}

ScoringCount units_count(const std::string& json) {
    return card_around(Json::parse(json)).get<ScoringCard>().blocks.at(0).rows.at(0).test.count;
}

std::vector<std::uint32_t> items(const GameState& gs, const std::string& json, Side side = Side::A) {
    return count_items(gs, side, units_count(json), {});
}

}  // namespace

TEST(D130_Language, UnitsByStartingStrengthCharacterModelsAndW) {
    GameState gs = shoot_step();
    const std::vector<UnitId> b = units_of(gs, Side::B);
    for (Unit& u : gs.units) u.starting_strength = 5;
    gs.find_unit(b[2])->starting_strength = 13;
    EXPECT_EQ(items(gs, R"({"set": "units", "side": "opponent", "starting_strength_at_least": 13})"),
              std::vector<std::uint32_t>{b[2].v});
    std::vector<std::uint32_t> characters;
    for (const Unit& u : gs.units) {
        if (u.side == Side::B && any_character(u)) characters.push_back(u.id.v);
    }
    EXPECT_EQ(items(gs, R"({"set": "units", "side": "opponent", "character": true})"), characters);
    for (Unit& u : gs.units) {
        for (Model& m : u.models) m.characteristics.wounds = 1;
    }
    gs.find_unit(b[4])->models.back().characteristics.wounds = 10;
    EXPECT_EQ(items(gs, R"({"set": "units", "side": "opponent", "model_wounds_at_least": 10})"),
              std::vector<std::uint32_t>{b[4].v});
}

TEST(D130_Language, UnitsEmbarkedWithinATransportOnTheBattlefieldOrNotDestroyed) {
    GameState gs = shoot_step();
    const std::vector<UnitId> a = units_of(gs, Side::A);
    // a[1] embarked within a[0] (on the battlefield), a[3] in strategic reserves.
    const auto take = [&gs](UnitId id) {
        const auto it = std::find_if(gs.units.begin(), gs.units.end(), [id](const Unit& u) { return u.id == id; });
        Unit u = *it;
        gs.units.erase(it);
        return u;
    };
    gs.embarked.push_back(EmbarkedUnit{a[0], take(a[1])});
    gs.reserves.push_back(take(a[3]));
    const auto ids = [](std::vector<UnitId> v) {
        std::vector<std::uint32_t> out;
        for (const UnitId u : v) out.push_back(u.v);
        std::sort(out.begin(), out.end());
        return out;
    };
    EXPECT_EQ(items(gs, R"({"set": "units", "side": "you"})"), ids({a[0], a[2], a[4]}));
    EXPECT_EQ(items(gs, R"({"set": "units", "side": "you", "also": "embarked"})"), ids({a[0], a[1], a[2], a[4]}));
    EXPECT_EQ(items(gs, R"({"set": "units", "side": "you", "also": "not_destroyed"})"), ids(a));
    // A transport not on the battlefield: its units are not "embarked within a TRANSPORT on the battlefield".
    gs.reserves.push_back(take(a[0]));
    EXPECT_EQ(items(gs, R"({"set": "units", "side": "you", "also": "embarked"})"), ids({a[2], a[4]}));
    EXPECT_EQ(items(gs, R"({"set": "units", "side": "you", "also": "not_destroyed"})"), ids(a));
}

TEST(D130_Language, UnitsWithinXOfABattlefieldEdgeAndPairsOfOppositeEdges) {
    GameState gs = shoot_step();
    const std::vector<UnitId> a = units_of(gs, Side::A);
    EXPECT_TRUE(items(gs, R"({"set": "units", "side": "you", "within_edge_in": 6})").empty());
    put(gs, a[0], 8.0f, 24.0f);  // five abreast: the westmost base 2"-5" from the west edge
    EXPECT_EQ(items(gs, R"({"set": "units", "side": "you", "within_edge_in": 6})"), std::vector<std::uint32_t>{a[0].v});
    EXPECT_TRUE(items(gs, R"({"set": "units", "side": "you", "within_edge_in": 2})").empty());
    const std::string pairs = R"({"set": "opposite_edges", "side": "you", "within_edge_in": 6})";
    EXPECT_TRUE(items(gs, pairs).empty());
    put(gs, a[1], 41.0f, 10.0f);
    EXPECT_EQ(items(gs, pairs), std::vector<std::uint32_t>{0});  // west and east
    put(gs, a[2], 22.0f, 3.0f);
    put(gs, a[3], 22.0f, 57.0f);
    EXPECT_EQ(items(gs, pairs), (std::vector<std::uint32_t>{0, 1}));
    // With one of the two not within your territory: a[3] is in Side B's, a[0] and a[1] are in Side A's.
    const std::string not_territory =
        R"({"set": "opposite_edges", "side": "you", "within_edge_in": 6, "one_not_within": "your_territory"})";
    EXPECT_EQ(items(gs, not_territory), std::vector<std::uint32_t>{1});
}

TEST(D130_Language, ObjectivesNotControlledByAPlayer) {
    GameState gs = shoot_step();
    control(gs, {{kCentre, Side::A}, {kWest, Side::B}});
    const ScoringCount c = units_count(R"({"set": "objectives", "not_controlled_by": "you"})");
    EXPECT_EQ(count_items(gs, Side::A, c, {}), (std::vector<std::uint32_t>{kAHome, kBHome, kWest, kEast}));
    EXPECT_EQ(count_items(gs, Side::B, c, {}), (std::vector<std::uint32_t>{kCentre, kAHome, kBHome, kEast}));
}

TEST(D130_Language, ATagAboutAUnitWithinRangeOfTheTaggedObjective) {
    GameState gs = shoot_step();
    const std::vector<UnitId> a = units_of(gs, Side::A);
    const ScoringCount c = units_count(R"({"set": "objectives", "tag": {"name": "guarded", "about_within_range": true}})");
    tag(gs, "guarded", objective_subject(kWest), Side::A, unit_subject(a[0]));
    tag(gs, "guarded", objective_subject(kEast), Side::A);  // about nothing
    EXPECT_TRUE(count_items(gs, Side::A, c, {}).empty());
    put(gs, a[0], 3.5f, 30.0f);
    put(gs, a[1], 40.5f, 30.0f);
    EXPECT_EQ(count_items(gs, Side::A, c, {}), std::vector<std::uint32_t>{kWest});
    EXPECT_TRUE(count_items(gs, Side::B, c, {}).empty());  // Side A's tag
    gs.find_unit(a[0])->models.clear();                      // destroyed
    EXPECT_TRUE(count_items(gs, Side::A, c, {}).empty());
}

TEST(D130_Language, CharacterModelsLostDuringTheBattle) {
    GameState gs = shoot_step();
    const std::string json = R"({"set": "destroyed_models", "side": "opponent", "character": true, "during_battle": true})";
    EXPECT_TRUE(items(gs, json).empty());
    gs.mission->state->history.character_models_destroyed = {1, 2};
    EXPECT_EQ(items(gs, json), (std::vector<std::uint32_t>{0, 1}));
    EXPECT_EQ(items(gs, json, Side::B), std::vector<std::uint32_t>{0});
}

TEST(D130_Language, TheNewKeysReadAndWriteAsThemselves) {
    for (const std::string json : {
             R"({"set": "units", "side": "opponent", "starting_strength_at_least": 13, "character": true, "model_wounds_at_least": 10, "also": "not_destroyed"})",
             R"({"set": "units", "side": "you", "within_edge_in": 6.0, "not_aircraft_or_battle_shocked": true})",
             R"({"set": "opposite_edges", "side": "you", "within_edge_in": 6.0, "one_not_within": "your_territory"})",
             R"({"set": "objectives", "kind": "expansion", "not_controlled_by": "you"})",
             R"({"set": "objectives", "tag": {"name": "guarded", "about_within_range": true}})",
             R"({"set": "destroyed_models", "side": "opponent", "character": true, "during_battle": true})"}) {
        SCOPED_TRACE(json);
        const Json card = card_around(Json::parse(json));
        const ScoringCard c = card.get<ScoringCard>();
        EXPECT_EQ(Json(c), card);
        EXPECT_EQ(Json(c).get<ScoringCard>(), c);
    }
    const auto refused = [](const std::string& json) {
        return [json] { (void)card_around(Json::parse(json)).get<ScoringCard>(); };
    };
    EXPECT_THROW(refused(R"({"set": "units", "also": "somewhere"})")(), DataError);
    EXPECT_THROW(refused(R"({"set": "opposite_edges", "within_edge_in": 6, "one_not_within": "none"})")(), DataError);
    EXPECT_THROW(refused(R"({"set": "table_quarters", "within_edge_in": 6})")(), DataError);
    // A card rule's two new keys.
    for (const std::string rule : {
             R"({"when": "when_drawn", "select": [{"set": "units", "side": "you"}], "tag": "guarded", "for_each_objective": true})",
             R"({"when": "when_drawn", "select": [{"set": "objectives"}], "min": 1, "tag": "t", "opponent_selects": true})"}) {
        SCOPED_TRACE(rule);
        const Json card = card_around(Json::parse(R"({"set": "objectives"})"), Json::parse(rule));
        EXPECT_EQ(Json(card.get<ScoringCard>()), card);
    }
}

TEST(D130_Language, TheDataCheckRefusesWhatTheAdditionsCannotRead) {
    const GameState base = shoot_step();
    const auto problem = [&base](const std::string& row, const std::string& rules = "[]") {
        GameState gs = base;
        Json card = Json::parse(R"({"name": "Check", "side": "A", "kind": "secondary", "blocks": [{"when": "end_of_your_turn", "rows": [)" +
                                row + R"(]}], "rules": )" + rules + "}");
        if (rules == "[]") card.erase("rules");
        try {
            gs.mission->cards.push_back(card.get<ScoringCard>());
            check_scoring_data(gs, "m128");
        } catch (const DataError& e) {
            return std::string(e.what());
        }
        return std::string();
    };
    EXPECT_EQ(problem(R"({"vp": 1, "count": {"set": "units", "also": "embarked"}})"), "");
    EXPECT_NE(problem(R"({"vp": 1, "count": {"set": "units", "also": "embarked", "within_centre_in": 3}})")
                  .find("no filter on where they are"),
              std::string::npos);
    EXPECT_NE(problem(R"({"vp": 1, "count": {"set": "opposite_edges", "side": "you"}})").find("within_edge_in"),
              std::string::npos);
    EXPECT_NE(problem(R"({"vp": 1, "count": {"set": "destroyed_models", "side": "opponent", "during_battle": true}})")
                  .find("during_battle"),
              std::string::npos);
    EXPECT_NE(problem(R"({"vp": 1, "count": {"set": "destroyed_models", "character": true, "during_battle": true}})")
                  .find("during_battle"),
              std::string::npos);
    EXPECT_NE(problem(R"({"vp": 1, "count": {"set": "units", "tag": {"name": "x", "about_within_range": true}}})")
                  .find("only an objective's tag"),
              std::string::npos);
    const std::string row = R"({"vp": 1, "count": {"set": "objectives"}})";
    EXPECT_EQ(problem(row, R"([{"when": "when_drawn", "select": [{"set": "units", "side": "you"}], "for_each_objective": true, "tag": "g"}])"),
              "");
    EXPECT_NE(problem(row, R"([{"when": "when_drawn", "select": [{"set": "objectives"}], "for_each_objective": true, "tag": "g"}])")
                  .find("for each objective"),
              std::string::npos);
    EXPECT_NE(problem(row, R"([{"when": "when_drawn", "select": [{"set": "units"}], "for_each_objective": true, "opponent_selects": true, "tag": "g"}])")
                  .find("one selection"),
              std::string::npos);
    EXPECT_NE(problem(row, R"([{"when": "each_time_your_unit_destroys_a_unit", "for_each_objective": true, "tag": "g"}])")
                  .find("selects nothing"),
              std::string::npos);
}

TEST(D130_Language, ASelectionForEachObjectiveAndItsAnswerKeepTheirObjectiveInJson) {
    GameState gs = shoot_step();
    // A selection owed names a card rule that selects for each objective (the data check): Burden of Trust's.
    const std::size_t ci = activate(gs, "Burden of Trust");
    SelectionDue due{ci, 0, std::nullopt, std::size_t{3}};
    gs.mission->selections_due.push_back(due);
    EXPECT_EQ(Json(gs).get<GameState>().mission->selections_due.back(), due);
    const GameAction a = action::SelectCardItems{1, 0, std::nullopt, {7}, std::size_t{3}};
    EXPECT_EQ(Json(a).get<GameAction>(), a);
    EXPECT_EQ(Json(a).at("objective"), 3);
    const GameAction plain = action::SelectCardItems{1, 0, std::nullopt, {7}, std::nullopt};
    EXPECT_FALSE(Json(plain).contains("objective"));
    PendingDecision d{Side::A, decision::SelectCardItems{1, 0, std::nullopt, std::size_t{3}}};
    EXPECT_EQ(Json(d).get<PendingDecision>(), d);
}

// ==== D130_Engine: the deck in a mission-pack game ====

namespace {

bool pending_roll(const GameState& gs, RollKind kind) {
    if (!gs.pending) return false;
    const auto* d = std::get_if<decision::RollDice>(&gs.pending->kind);
    return d != nullptr && d->roll == kind;
}

std::vector<GameEvent> act(GameState& gs, const GameAction& a, std::vector<int> rolls = {}) {
    const Side side = decider(gs);
    const ValidationResult v = validate_action(gs, side, a);
    EXPECT_TRUE(v.ok()) << (v.ok() ? std::string() : v.reasons.front());
    ScriptedDice dice(std::move(rolls));
    return apply_action_paced(gs, side, a, dice);
}

// The dice that draw the card at `index` from a deck of `n` (D-129: k D6 read as a base-6 number).
std::vector<int> draw_dice(std::size_t index, std::size_t n) {
    std::vector<int> out;
    const int k = secondary_draw_dice(n);
    for (int i = k - 1; i >= 0; --i) {
        std::size_t p = 1;
        for (int j = 0; j < i; ++j) p *= 6;
        out.push_back(static_cast<int>((index / p) % 6) + 1);
    }
    return out;
}

std::vector<GameEvent> draw(GameState& gs, const std::string& name) {
    EXPECT_TRUE(pending_roll(gs, RollKind::SecondaryDraw));
    const std::vector<std::string>& deck = secondary_hand(gs, decider(gs))->deck;
    const auto it = std::find(deck.begin(), deck.end(), name);
    EXPECT_NE(it, deck.end()) << name;
    return act(gs, action::RollDice{RollKind::SecondaryDraw, UnitId{0}},
               draw_dice(static_cast<std::size_t>(it - deck.begin()), deck.size()));
}

// Steps 5 and 6 (Side A the Attacker, both Tactical), the armies set up, Side A the first turn: battle round 1 waits at
// Side A's first draw.
GameState at_first_draw() {
    GameState gs = load_scenario(repo_root() / kPackFixture, repo_root());
    ScriptedDice none({});
    (void)start_game_paced(gs, none);
    for (int i = 0; i < 2; ++i) (void)act(gs, action::RollDice{RollKind::RollOff, UnitId{0}}, {i == 0 ? 6 : 1});
    (void)act(gs, action::ChooseAttacker{Side::A});
    (void)act(gs, action::ChooseSecondaryMissions{SecondaryMode::Tactical, {}});
    (void)act(gs, action::ChooseSecondaryMissions{SecondaryMode::Tactical, {}});
    for (int guard = 0; guard < 64 && gs.pending && std::holds_alternative<decision::DeployUnits>(gs.pending->kind);
         ++guard) {
        (void)act(gs, legal_actions(gs, decider(gs)).front());
    }
    for (int i = 0; i < 2; ++i) (void)act(gs, action::RollDice{RollKind::RollOff, UnitId{0}}, {i == 0 ? 6 : 1});
    while (const std::optional<GameAction> skip = unrecorded_pre_battle_answer(gs)) (void)act(gs, *skip);
    EXPECT_EQ(gs.flow.battle_round, 1);
    EXPECT_TRUE(pending_roll(gs, RollKind::SecondaryDraw));
    return gs;
}

const decision::SelectCardItems* pending_selection(const GameState& gs) {
    return gs.pending ? std::get_if<decision::SelectCardItems>(&gs.pending->kind) : nullptr;
}

}  // namespace

TEST(D130_Engine, ATemptingTargetIsSelectedByTheOpponentWhenDrawn) {
    GameState gs = at_first_draw();
    (void)draw(gs, "A Tempting Target");
    const decision::SelectCardItems* d = pending_selection(gs);
    ASSERT_NE(d, nullptr);
    EXPECT_EQ(gs.pending->side, Side::B);
    const std::vector<GameAction> legal = legal_actions(gs, Side::B);
    ASSERT_EQ(legal.size(), 1u);  // the Centre: the layout's only objective in No Man's Land that is not a home
    EXPECT_EQ(std::get<action::SelectCardItems>(legal.front()).items, std::vector<std::uint32_t>{0});
    EXPECT_TRUE(legal_actions(gs, Side::A).empty());
    (void)act(gs, legal.front());
    EXPECT_TRUE(has_tag(gs, "tempting_target", objective_subject(0), Side::A));  // Side A's target
    EXPECT_TRUE(pending_roll(gs, RollKind::SecondaryDraw));                      // Side A's second draw
}

TEST(D130_Engine, BurdenOfTrustAsksForAGuardForEachObjectiveWhenDrawnAndAtTheStartOfYourTurn) {
    GameState gs = at_first_draw();
    (void)draw(gs, "Burden of Trust");
    const std::size_t objectives = gs.mission->objectives.size();
    std::vector<std::size_t> asked;
    UnitId guard{0};
    for (int i = 0; i < 16 && pending_selection(gs) != nullptr; ++i) {
        const decision::SelectCardItems d = *pending_selection(gs);
        ASSERT_TRUE(d.objective);
        asked.push_back(*d.objective);
        const std::vector<GameAction> legal = legal_actions(gs, Side::A);
        // A unit for objective 0, none for the others ("you can").
        const auto none = std::find_if(legal.begin(), legal.end(), [](const GameAction& a) {
            return std::get<action::SelectCardItems>(a).items.empty();
        });
        ASSERT_NE(none, legal.end());
        if (*d.objective == 0) {
            const action::SelectCardItems& pick = std::get<action::SelectCardItems>(legal.front());
            ASSERT_EQ(pick.items.size(), 1u);
            guard = UnitId{pick.items.front()};
            EXPECT_EQ(pick.objective, std::optional<std::size_t>{0});
            (void)act(gs, legal.front());
        } else {
            (void)act(gs, *none);
        }
    }
    std::vector<std::size_t> all(objectives);
    for (std::size_t o = 0; o < objectives; ++o) all[o] = o;
    EXPECT_EQ(asked, all);
    const std::vector<const MissionTag*> tags = tags_named(gs, "guarded");
    ASSERT_EQ(tags.size(), 1u);
    EXPECT_EQ(tags[0]->subject, objective_subject(0));
    EXPECT_EQ(tags[0]->about, std::optional<MissionSubject>{unit_subject(guard)});
    EXPECT_EQ(tags[0]->lifetime, TagLifetime::StartOfOwnersNextTurn);
}

TEST(D130_Engine, BeaconSelectsOneOfYourUnitsWhenDrawn) {
    GameState gs = at_first_draw();
    (void)draw(gs, "Beacon");
    ASSERT_NE(pending_selection(gs), nullptr);
    EXPECT_EQ(gs.pending->side, Side::A);
    const std::vector<GameAction> legal = legal_actions(gs, Side::A);
    EXPECT_EQ(legal.size(), units_of(gs, Side::A).size());
    (void)act(gs, legal.back());
    const UnitId beacon{std::get<action::SelectCardItems>(legal.back()).items.front()};
    EXPECT_TRUE(has_tag(gs, "beacon", unit_subject(beacon), Side::A));
}

TEST(D130_Engine, DefendStrongholdDrawnInTheFirstBattleRoundIsShuffledBackAtOnce) {
    GameState gs = at_first_draw();
    const std::vector<GameEvent> ev = draw(gs, "Defend Stronghold");
    EXPECT_FALSE(secondary_active(gs, Side::A, "Defend Stronghold"));
    EXPECT_EQ(events_of<event::SecondaryMissionDiscarded>(ev).size(), 1u);
    // D-129: "draw one new Secondary Mission card and shuffle this card back": back once the new card is drawn.
    const std::vector<std::string>* deck = &secondary_hand(gs, Side::A)->deck;
    EXPECT_EQ(std::find(deck->begin(), deck->end(), "Defend Stronghold"), deck->end());
    EXPECT_TRUE(pending_roll(gs, RollKind::SecondaryDraw));  // its replacement
    (void)draw(gs, "No Prisoners");
    EXPECT_TRUE(secondary_active(gs, Side::A, "No Prisoners"));
    deck = &secondary_hand(gs, Side::A)->deck;
    EXPECT_NE(std::find(deck->begin(), deck->end(), "Defend Stronghold"), deck->end());
}

// ==== D130_Replay: tests/replays/m128_secondaries.json ====

namespace {

std::filesystem::path m128_path() { return repo_root() / "tests/replays/m128_secondaries.json"; }

// From the scenario (seed 128): steps 5 and 6 (both players Tactical), the armies set up, the first turn (Side B's, by the
// roll-off), Side B's draws
// from the 18-card deck at the start of battle round 1's Command phase with their WHEN DRAWN, every answer the first
// listed. Stops once Side A's Movement phase starts.
Match m128_match() {
    Match match(load_scenario(repo_root() / kPackFixture, repo_root()), RollMode::Paced);
    for (int guard = 0; guard < 400 && match.state().pending; ++guard) {
        const GameState& gs = match.state();
        if (gs.flow.stage == Stage::MoveUnits) break;
        const ValidationResult v = match.submit(decider(gs), neutral_action(gs));
        EXPECT_TRUE(v.ok()) << (v.ok() ? std::string() : v.reasons.front());
    }
    return match;
}

}  // namespace

TEST(D130_Replay, TheM128ReplayDrawsFromTheEighteenCardDeck) {
    const Replay saved = load_replay(m128_path());
    EXPECT_EQ(saved.format, kReplayFormatMissionSequence);  // written before format 9 (D-199)
    const ReplayResult r = run_replay(saved, repo_root());
    ASSERT_TRUE(r.ok()) << *r.failed_step << ": " << r.reasons.front();
    EXPECT_EQ(replay_expectation(r.final_state), saved.expect);
    EXPECT_EQ(r.final_state.flow.stage, Stage::MoveUnits);
    EXPECT_EQ(events_of<event::SecondaryMissionsRevealed>(r.events).size(), 1u);
    EXPECT_GE(events_of<event::SecondaryMissionDrawn>(r.events).size(), 2u);
    // Seed 128's roll-off gives Side B the first turn.
    EXPECT_EQ(turn_side(r.final_state), Side::B);
    EXPECT_EQ(active_secondaries(r.final_state, Side::B).size(), 2u);
    EXPECT_TRUE(active_secondaries(r.final_state, Side::A).empty());
    for (const std::size_t ci : active_secondaries(r.final_state, Side::B)) {
        const std::string& name = r.final_state.mission->cards[ci].name;
        EXPECT_NE(std::find(kDeck.begin(), kDeck.end(), name), kDeck.end()) << name;
    }
    const Match match = m128_match();
    EXPECT_EQ(match.steps(), saved.steps);
    EXPECT_EQ(match.state(), r.final_state);
}

// Writes tests/replays/m128_secondaries.json. Run on purpose only:
//   wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D130_Replay.DISABLED_RegenerateM128Replay
TEST(D130_Replay, DISABLED_RegenerateM128Replay) {
    const Match match = m128_match();
    Replay replay = match.to_replay(
        "M128 (D-130): a mission-pack game on tests/data/scenarios/m128_secondaries.json (seed 128; the 18 secondary "
        "cards of data/missions/mission_pack.json): steps 5 and 6 (both players Tactical), the armies set up, the first "
        "turn (Side B's, by the roll-off), Side B's two draws at the start of battle round 1's Command phase with their "
        "WHEN DRAWN and the end of its Command phase. Stops as Side B's Movement phase starts.");
    replay.initial = ReplayInitial{kPackFixture, 128, std::nullopt};
    const ReplayResult r = run_replay(replay, repo_root());
    ASSERT_TRUE(r.ok()) << *r.failed_step << ": " << r.reasons.front();
    replay.expect = replay_expectation(r.final_state);
    std::printf("steps %zu\n", replay.steps.size());
    save_replay(replay, m128_path());
}
