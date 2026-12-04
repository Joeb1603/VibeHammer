// M123 (D-125): the Take and Hold and Purge the Foe decks: ten primary mission cards as data files
// (data/missions/primaries/), each read by its rows in the scoring language (D-123) and its rules (D-124). Each MC_ test
// names its card (docs/gdmissions/missions/) and checks each of a block's rows against a game set up for it: the
// fixture (Hammer and Anvil, Side B the Attacker in the north, typed objectives as terrain areas, mission state) at
// Side A's first Shoot step, with control, the turn history and tags set as the row reads them. D125_Engine plays the
// fixture's own pair (Immovable Object for Side A against Unstoppable Force for Side B) and checks each block scores at
// its moment.

#include <algorithm>
#include <cstdio>
#include <cctype>
#include <filesystem>
#include <map>
#include <optional>
#include <set>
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
#include "core/rules/card_rules.hpp"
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

constexpr const char* kFixture = "tests/data/scenarios/m123_primaries_44x60.json";

constexpr std::uint32_t kCentre = 0;  // central objective at (22", 30"), 12" across, in both territories
constexpr std::uint32_t kAHome = 1;   // Side A's home objective at (22", 6")
constexpr std::uint32_t kBHome = 2;   // Side B's home objective at (22", 54")

GameState fixture() { return load_scenario(repo_root() / kFixture, repo_root()); }

std::filesystem::path card_path(const std::string& deck, const std::string& card) {
    return repo_root() / "data/missions/primaries" / deck / (card + ".json");
}

PrimaryCardFile card(const std::string& deck, const std::string& name, Side side = Side::A) {
    return load_primary_card(card_path(deck, name), side);
}

UnitId unit_named(const GameState& gs, Side side, const std::string& name) {
    for (const Unit& u : gs.units) {
        if (u.side == side && u.name == name) return u.id;
    }
    ADD_FAILURE() << "no unit " << name;
    return UnitId{0};
}

// The fixture at Side A's first Shoot step (every unit set up at the engine's proposal, the scout moves skipped, the
// card selections answered neutrally), with no objective controlled.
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
    for (ObjectiveArea& o : gs.mission->objectives) o.controller.reset();
    return gs;
}

// Objective control now, and (optionally) at the start of the turn (the history's).
void control(GameState& gs, std::initializer_list<std::pair<std::uint32_t, Side>> now,
             std::initializer_list<std::pair<std::uint32_t, Side>> at_start = {}) {
    for (ObjectiveArea& o : gs.mission->objectives) o.controller.reset();
    for (const auto& [o, s] : now) gs.mission->objectives[o].controller = s;
    std::vector<std::optional<Side>>& start = gs.mission->state->history.start.control;
    start.assign(gs.mission->objectives.size(), std::nullopt);
    for (const auto& [o, s] : at_start) start[o] = s;
}

// Another unit of `side` recorded as destroyed in battle turn `turn` (this one by default), by `by`, the destroying unit
// within range of `by_range` and the destroyed one having started the turn within range of `started`.
void destroyed(GameState& gs, Side side, std::optional<UnitId> by = std::nullopt,
               std::vector<std::size_t> by_range = {}, std::vector<std::size_t> started = {},
               std::optional<int> turn = std::nullopt) {
    DestroyedUnit d;
    const std::vector<DestroyedUnit>& done = gs.mission->state->history.destroyed_units;
    for (const Unit& u : gs.units) {  // a unit of the side not recorded yet
        if (u.side == side && std::none_of(done.begin(), done.end(), [&u](const DestroyedUnit& x) { return x.unit == u.id; })) {
            d.unit = u.id;
            break;
        }
    }
    d.side = side;
    d.turn = turn.value_or(battle_turn(gs));
    d.by = by;
    d.by_within_range_of = std::move(by_range);
    d.started_within_range_of = std::move(started);
    gs.mission->state->history.destroyed_units.push_back(d);
}

void tag_objective(GameState& gs, const std::string& name, std::uint32_t objective, Side owner = Side::A) {
    (void)add_tag(gs, MissionTag{name, objective_subject(objective), owner, TagLifetime::Battle, 0, std::nullopt});
}

// Each row's VP of block `b` of the card, for Side A now.
std::vector<int> vp(const GameState& gs, const PrimaryCardFile& c, std::size_t b) {
    std::vector<int> out;
    for (const RowOutcome& r : evaluate_block(gs, Side::A, c.card.blocks.at(b))) out.push_back(r.vp);
    return out;
}

using V = std::vector<int>;

}  // namespace

// ==== D125_Files: the card files ====

TEST(D125_Files, EveryCardFileLoadsAndNamesItsDeckAndOpponent) {
    std::map<std::pair<ForceDisposition, ForceDisposition>, std::string> seen;
    for (const auto& dir : std::filesystem::directory_iterator(repo_root() / "data/missions/primaries")) {
        ASSERT_TRUE(dir.is_directory());
        const std::optional<ForceDisposition> deck = force_disposition_from_name(dir.path().filename().string());
        ASSERT_TRUE(deck) << dir.path();
        for (const auto& f : std::filesystem::directory_iterator(dir.path())) {
            SCOPED_TRACE(f.path().string());
            const PrimaryCardFile c = load_primary_card(f.path(), Side::B);
            EXPECT_EQ(c.deck, *deck);
            EXPECT_EQ(c.card.side, Side::B);
            EXPECT_EQ(c.card.kind, CardKind::Primary);
            for (const ActionDefinition& a : c.actions) EXPECT_EQ(a.side, std::optional<Side>{Side::B});
            // One card per pair of dispositions.
            const auto [it, fresh] = seen.emplace(std::pair{c.deck, c.opponent_deck}, c.card.name);
            EXPECT_TRUE(fresh) << c.card.name << " and " << it->second;
            // Its file name is its name's.
            std::string slug;
            for (const char ch : c.card.name) {
                if (ch == ' ') slug += '_';
                else if (std::isalpha(static_cast<unsigned char>(ch))) slug += static_cast<char>(std::tolower(ch));
            }
            EXPECT_EQ(f.path().stem().string(), slug);
            // It checks on the fixture's game for either player.
            GameState gs = fixture();
            gs.mission->cards.clear();
            gs.actions.clear();
            attach_primary_card(gs, c);
            EXPECT_NO_THROW(check_actions_data(gs, "test"));
            EXPECT_NO_THROW(check_scoring_data(gs, "test"));
        }
    }
    // M123's two decks: each against every disposition.
    for (const ForceDisposition deck : {ForceDisposition::TakeAndHold, ForceDisposition::PurgeTheFoe}) {
        for (const ForceDisposition opp : kForceDispositions) EXPECT_TRUE(seen.count({deck, opp}));
    }
}

TEST(D125_Files, TheMissionFilesPrimariesAreAttachedForEachSide) {
    const GameState gs = fixture();
    ASSERT_EQ(gs.mission->cards.size(), 2u);
    EXPECT_EQ(gs.mission->cards[0].name, "Immovable Object");
    EXPECT_EQ(gs.mission->cards[0].side, Side::A);
    EXPECT_EQ(gs.mission->cards[1].name, "Unstoppable Force");
    EXPECT_EQ(gs.mission->cards[1].side, Side::B);
}

TEST(D125_Files, APairThatIsNotTheMatrixsOrABadFileIsRefusedCitingD125) {
    Json scenario = read_json_file(repo_root() / kFixture);
    Json mission = read_json_file(repo_root() / "tests/data/missions/m123_primaries.json");
    const auto build = [&scenario, &mission]() {
        return build_game_state(
            scenario, [](const std::string& f) { return load_datasheet(repo_root() / f); },
            [&mission](const std::string& f) {
                return f == "tests/data/missions/m123_primaries.json" ? mission : read_json_file(repo_root() / f);
            });
    };
    EXPECT_NO_THROW((void)build());
    const auto refused = [&build](const std::string& why) {
        try {
            (void)build();
            ADD_FAILURE() << "accepted: " << why;
        } catch (const DataError& e) {
            EXPECT_NE(std::string(e.what()).find("D-125"), std::string::npos) << e.what();
        }
    };
    // Immovable Object (Take and Hold against Purge the Foe) with Punishment (Purge the Foe against Disruption).
    mission["primaries"]["B"] = "data/missions/primaries/purge_the_foe/punishment.json";
    refused("not a pair");
    mission["primaries"] = Json::parse(R"({"A": "data/missions/primaries/take_and_hold/immovable_object.json"})");
    refused("one side only");
    mission["primaries"] = "data/missions/primaries/take_and_hold/immovable_object.json";
    refused("not an object");
    // A card file: an unknown key, an unknown deck, an action with a side.
    Json file = read_json_file(card_path("take_and_hold", "immovable_object"));
    for (const auto& [key, value] : std::vector<std::pair<std::string, Json>>{
             {"flavour", "x"}, {"deck", "take_and_seize"}, {"kind", "vibehammer-mission"},
             {"actions", Json::parse(R"([{"name": "X", "side": "A"}])")}}) {
        Json bad = file;
        bad[key] = value;
        try {
            (void)parse_primary_card(bad, Side::A, "test");
            ADD_FAILURE() << "accepted " << key;
        } catch (const DataError& e) {
            EXPECT_NE(std::string(e.what()).find("D-125"), std::string::npos) << e.what();
        }
    }
}

TEST(D125_Files, AMirrorMatchsActionIsOneBothPlayersCanPerform) {
    GameState gs = fixture();
    gs.actions.clear();
    PrimaryCardFile a = card("take_and_hold", "battlefield_dominance", Side::A);
    ActionDefinition act;
    act.name = "Test Mirror";
    a.actions.push_back(act);
    a.actions.back().side = Side::A;
    PrimaryCardFile b = a;
    b.card.side = Side::B;
    b.actions.back().side = Side::B;
    attach_primary_card(gs, a);
    attach_primary_card(gs, b);
    ASSERT_EQ(gs.actions.size(), 1u);
    EXPECT_FALSE(gs.actions[0].side);
}

// ==== Take and Hold ====

TEST(MC_BattlefieldDominance, FirstAndSecondRoundMoreObjectivesThanYourOpponent) {
    GameState gs = shoot_step();
    const PrimaryCardFile c = card("take_and_hold", "battlefield_dominance");
    EXPECT_EQ(c.card.blocks[0].last_round, 2);
    control(gs, {{kCentre, Side::A}});
    EXPECT_EQ(vp(gs, c, 0), V{2});
    control(gs, {{kCentre, Side::A}, {kBHome, Side::B}});
    EXPECT_EQ(vp(gs, c, 0), V{0});
}

TEST(MC_BattlefieldDominance, ThreePerObjectiveAndTwoMoreForEachOtherIfYouControlYourHome) {
    GameState gs = shoot_step();
    const PrimaryCardFile c = card("take_and_hold", "battlefield_dominance");
    EXPECT_EQ(c.card.blocks[1].first_round, 2);
    EXPECT_TRUE(c.card.blocks[1].last_round_at_end_of_your_turn);
    control(gs, {{kCentre, Side::A}, {kAHome, Side::A}, {kBHome, Side::A}});
    EXPECT_EQ(vp(gs, c, 1), (V{9, 4}));
    control(gs, {{kCentre, Side::A}, {kBHome, Side::A}});
    EXPECT_EQ(vp(gs, c, 1), (V{6, 0}));
    control(gs, {{kAHome, Side::A}});
    EXPECT_EQ(vp(gs, c, 1), (V{3, 0}));
}

TEST(MC_DeterminedAcquisition, TwoPerObjectiveTakenThisTurnExcludingYourHome) {
    GameState gs = shoot_step();
    const PrimaryCardFile c = card("take_and_hold", "determined_acquisition");
    control(gs, {{kCentre, Side::A}, {kAHome, Side::A}, {kBHome, Side::A}});
    EXPECT_EQ(vp(gs, c, 0), V{4});
    control(gs, {{kCentre, Side::A}, {kAHome, Side::A}, {kBHome, Side::A}}, {{kCentre, Side::A}});
    EXPECT_EQ(vp(gs, c, 0), V{2});
}

TEST(MC_DeterminedAcquisition, ThreePerObjectiveAndThreeMoreForEachInYourOpponentsTerritory) {
    GameState gs = shoot_step();
    const PrimaryCardFile c = card("take_and_hold", "determined_acquisition");
    control(gs, {{kCentre, Side::A}, {kBHome, Side::A}});
    EXPECT_EQ(vp(gs, c, 1), (V{6, 6}));  // the Centre straddles the territory line (D-120: any part within)
    control(gs, {{kAHome, Side::A}});
    EXPECT_EQ(vp(gs, c, 1), (V{3, 0}));
    control(gs, {});
    EXPECT_EQ(vp(gs, c, 1), (V{0, 0}));
}

TEST(MC_ImmovableObject, ThreeForACentralObjectiveFivePerOtherObjectiveInRoundsTwoToFourThenAtTheEndOfTheFifth) {
    GameState gs = shoot_step();
    const PrimaryCardFile c = card("take_and_hold", "immovable_object");
    control(gs, {{kCentre, Side::A}});
    EXPECT_EQ(vp(gs, c, 0), V{3});
    control(gs, {{kAHome, Side::A}, {kBHome, Side::A}});
    EXPECT_EQ(vp(gs, c, 0), V{0});
    control(gs, {{kCentre, Side::A}, {kAHome, Side::A}, {kBHome, Side::A}});
    EXPECT_EQ(vp(gs, c, 1), V{10});
    EXPECT_EQ(vp(gs, c, 2), V{10});
    EXPECT_EQ(c.card.blocks[1].first_round, 2);
    EXPECT_EQ(c.card.blocks[1].last_round, 4);
    EXPECT_FALSE(c.card.blocks[1].last_round_at_end_of_your_turn);
    EXPECT_EQ(c.card.blocks[1].trigger, ScoringTrigger::EndOfYourCommandPhase);
    EXPECT_EQ(c.card.blocks[2].first_round, 5);
    EXPECT_EQ(c.card.blocks[2].last_round, 5);
    EXPECT_EQ(c.card.blocks[2].trigger, ScoringTrigger::EndOfYourTurn);
}

TEST(MC_InescapableDominion, EveryRow) {
    GameState gs = shoot_step();
    const PrimaryCardFile c = card("take_and_hold", "inescapable_dominion");
    control(gs, {{kCentre, Side::A}, {kAHome, Side::A}, {kBHome, Side::A}});
    EXPECT_EQ(vp(gs, c, 0), V{4});
    EXPECT_EQ(vp(gs, c, 1), (V{5, 4}));
    EXPECT_EQ(vp(gs, c, 2), V{5});
    control(gs, {{kCentre, Side::A}, {kAHome, Side::A}, {kBHome, Side::B}});
    EXPECT_EQ(vp(gs, c, 0), V{0});
    EXPECT_EQ(vp(gs, c, 1), (V{5, 4}));
    EXPECT_EQ(vp(gs, c, 2), V{0});
    control(gs, {{kAHome, Side::A}, {kBHome, Side::B}});
    EXPECT_EQ(vp(gs, c, 1), (V{0, 0}));
    control(gs, {{kAHome, Side::A}});
    EXPECT_EQ(vp(gs, c, 1), (V{0, 4}));
    EXPECT_EQ(c.card.blocks[2].trigger, ScoringTrigger::EndOfBattle);
}

TEST(MC_PurgeAndSecure, ADestructionByAUnitOnAnObjectiveOrOfAUnitThatStartedOnOneScoresOnce) {
    GameState gs = shoot_step();
    const PrimaryCardFile c = card("take_and_hold", "purge_and_secure");
    const UnitId lord = unit_named(gs, Side::A, "Chaos Lord");
    EXPECT_EQ(vp(gs, c, 0), (V{0, 0}));
    destroyed(gs, Side::B, lord, {kCentre});
    EXPECT_EQ(vp(gs, c, 0), (V{3, 0}));
    gs.mission->state->history.destroyed_units.clear();
    destroyed(gs, Side::B, lord, {}, {kBHome});
    EXPECT_EQ(vp(gs, c, 0), (V{0, 3}));
    destroyed(gs, Side::B, lord, {kCentre});
    EXPECT_EQ(vp(gs, c, 0), (V{3, 0}));  // or: one of them
    // A friendly unit destroyed doesn't count; nor one from the previous turn.
    gs.mission->state->history.destroyed_units.clear();
    destroyed(gs, Side::A, lord, {kCentre}, {kCentre});
    destroyed(gs, Side::B, lord, {kCentre}, {kCentre}, battle_turn(gs) - 1);
    EXPECT_EQ(vp(gs, c, 0), (V{0, 0}));
}

TEST(MC_PurgeAndSecure, FourPerObjectiveExcludingYourHomeAndThreeForTakingOne) {
    GameState gs = shoot_step();
    const PrimaryCardFile c = card("take_and_hold", "purge_and_secure");
    control(gs, {{kCentre, Side::A}, {kAHome, Side::A}, {kBHome, Side::A}}, {{kCentre, Side::A}});
    EXPECT_EQ(vp(gs, c, 1), V{8});
    EXPECT_EQ(vp(gs, c, 2), V{3});  // the B home, not controlled at the start of the turn
    control(gs, {{kCentre, Side::A}, {kAHome, Side::A}}, {{kCentre, Side::A}});
    EXPECT_EQ(vp(gs, c, 2), V{0});  // the A home is excluded
    EXPECT_EQ(c.card.blocks[2].first_round, 2);
}

// ==== Purge the Foe ====

TEST(MC_Consecrate, OneOrTwoConsecratedThreeThreeOrMoreSix) {
    GameState gs = shoot_step();
    const PrimaryCardFile c = card("purge_the_foe", "consecrate");
    EXPECT_EQ(vp(gs, c, 0), (V{0, 0}));
    tag_objective(gs, "consecrated", kCentre);
    EXPECT_EQ(vp(gs, c, 0), (V{3, 0}));
    tag_objective(gs, "consecrated", kBHome);
    EXPECT_EQ(vp(gs, c, 0), (V{3, 0}));
    tag_objective(gs, "consecrated", kAHome);
    EXPECT_EQ(vp(gs, c, 0), (V{0, 6}));
    EXPECT_EQ(vp(gs, c, 2), V{5});  // the opponent's home objective is consecrated
}

TEST(MC_Consecrate, TheOpponentsConsecrationsAreNotYours) {
    GameState gs = shoot_step();
    const PrimaryCardFile c = card("purge_the_foe", "consecrate");
    tag_objective(gs, "consecrated", kBHome, Side::B);
    EXPECT_EQ(vp(gs, c, 0), (V{0, 0}));
    EXPECT_EQ(vp(gs, c, 2), V{0});
}

TEST(MC_Consecrate, FourForAnObjectiveExcludingHomeFourForMoreThanYourOpponent) {
    GameState gs = shoot_step();
    const PrimaryCardFile c = card("purge_the_foe", "consecrate");
    control(gs, {{kCentre, Side::A}});
    EXPECT_EQ(vp(gs, c, 1), (V{4, 4}));
    control(gs, {{kAHome, Side::A}, {kCentre, Side::B}});
    EXPECT_EQ(vp(gs, c, 1), (V{0, 0}));
}

TEST(MC_Consecrate, TheCardsRulesMakeAndUseConsecrationUnits) {
    GameState gs = shoot_step();
    gs.mission->cards.clear();
    attach_primary_card(gs, card("purge_the_foe", "consecrate"));
    const CardRule& tagging = gs.mission->cards[0].rules.at(0);
    EXPECT_EQ(tagging.when, CardRuleWhen::EachTimeYourUnitDestroysAUnit);
    EXPECT_EQ(tagging.tag, "consecration");
    const UnitId lord = unit_named(gs, Side::A, "Chaos Lord");
    (void)add_tag(gs, MissionTag{"consecration", unit_subject(lord), Side::A, TagLifetime::Battle, 0, std::nullopt});
    Unit& u = *gs.find_unit(lord);
    for (Model& m : u.models) m.position = Position{in(22), in(54), 0.0f};  // on Side B's home objective
    std::optional<CardSelection> s = card_selection(gs, SelectionDue{0, 1, lord});
    ASSERT_TRUE(s);
    EXPECT_EQ(s->candidates, (std::vector<std::uint32_t>{kBHome}));
    for (Model& m : u.models) m.position = Position{in(22), in(6), 0.0f};  // on its own: excluded
    EXPECT_FALSE(card_selection(gs, SelectionDue{0, 1, lord}));
}

TEST(MC_DestroyersWrath, EveryRow) {
    GameState gs = shoot_step();
    const PrimaryCardFile c = card("purge_the_foe", "destroyers_wrath");
    EXPECT_EQ(vp(gs, c, 0), V{0});
    EXPECT_EQ(vp(gs, c, 2), V{0});
    destroyed(gs, Side::B);
    EXPECT_EQ(vp(gs, c, 0), V{3});
    EXPECT_EQ(vp(gs, c, 2), V{4});  // one this turn, none of yours in the previous turn
    destroyed(gs, Side::A, std::nullopt, {}, {}, battle_turn(gs) - 1);
    EXPECT_EQ(vp(gs, c, 2), V{0});  // one against one
    destroyed(gs, Side::B);
    EXPECT_EQ(vp(gs, c, 2), V{4});  // two against one
    destroyed(gs, Side::A);         // yours destroyed this turn don't count
    EXPECT_EQ(vp(gs, c, 2), V{4});
    control(gs, {{kCentre, Side::A}});
    EXPECT_EQ(vp(gs, c, 1), (V{4, 6}));
    control(gs, {{kAHome, Side::A}, {kCentre, Side::B}});
    EXPECT_EQ(vp(gs, c, 1), (V{0, 0}));
}

TEST(MC_Meatgrinder, EveryRow) {
    GameState gs = shoot_step();
    const PrimaryCardFile c = card("purge_the_foe", "meatgrinder");
    destroyed(gs, Side::B);
    EXPECT_EQ(vp(gs, c, 0), V{3});
    control(gs, {{kCentre, Side::A}, {kAHome, Side::A}});
    EXPECT_EQ(vp(gs, c, 1), V{4});
    EXPECT_EQ(vp(gs, c, 2), (V{5, 0}));
    control(gs, {{kBHome, Side::A}});
    EXPECT_EQ(vp(gs, c, 2), (V{5, 5}));
    destroyed(gs, Side::A, std::nullopt, {}, {}, battle_turn(gs) - 1);
    EXPECT_EQ(vp(gs, c, 2), (V{0, 5}));
    control(gs, {{kAHome, Side::A}});
    EXPECT_EQ(vp(gs, c, 1), V{0});
}

TEST(MC_Punishment, ACondemnedUnitThatLeftTheBattlefieldThisTurnScoresFive) {
    GameState gs = shoot_step();
    const PrimaryCardFile c = card("purge_the_foe", "punishment");
    EXPECT_EQ(c.card.blocks[0].trigger, ScoringTrigger::EndOfATurn);
    const UnitId gants = unit_named(gs, Side::B, "Termagants");
    gs.mission->state->history.left_battlefield.push_back(
        LeftBattlefield{gants, Side::B, battle_turn(gs), LeftHow::Destroyed});
    EXPECT_EQ(vp(gs, c, 0), V{0});  // not condemned
    (void)add_tag(gs, MissionTag{"condemned", unit_subject(gants), Side::A, TagLifetime::StartOfOwnersNextTurn, 0,
                                 std::nullopt});
    EXPECT_EQ(vp(gs, c, 0), V{5});
    gs.mission->state->history.left_battlefield.back().turn = battle_turn(gs) - 1;
    EXPECT_EQ(vp(gs, c, 0), V{0});  // not this turn
}

TEST(MC_Punishment, FourForAnObjectiveFiveForMoreThanYourOpponentEightForTheirHomeAtTheEnd) {
    GameState gs = shoot_step();
    const PrimaryCardFile c = card("purge_the_foe", "punishment");
    control(gs, {{kCentre, Side::A}, {kBHome, Side::A}});
    EXPECT_EQ(vp(gs, c, 1), (V{4, 5}));
    EXPECT_EQ(vp(gs, c, 2), V{8});
    control(gs, {{kAHome, Side::A}, {kBHome, Side::B}});
    EXPECT_EQ(vp(gs, c, 1), (V{0, 0}));
    EXPECT_EQ(vp(gs, c, 2), V{0});
}

TEST(MC_Punishment, TheCardsRuleSelectsOneToThreeEnemyUnitsUntilTheStartOfYourNextTurn) {
    const PrimaryCardFile c = card("purge_the_foe", "punishment");
    ASSERT_EQ(c.card.rules.size(), 1u);
    const CardRule& r = c.card.rules[0];
    EXPECT_EQ(r.when, CardRuleWhen::StartOfYourTurn);
    EXPECT_EQ(r.min, 1);
    EXPECT_EQ(r.max, 3);
    EXPECT_EQ(r.tag, "condemned");
    EXPECT_EQ(r.lifetime, TagLifetime::StartOfOwnersNextTurn);
    EXPECT_EQ(r.otherwise_count, 1);
    GameState gs = shoot_step();
    gs.mission->cards.clear();
    attach_primary_card(gs, c);
    // No enemy unit within range of an objective and none destroyed a friendly unit: one enemy unit, any.
    for (Unit& u : gs.units) {
        if (u.side != Side::B) continue;
        for (Model& m : u.models) m.position.y = in(44);
    }
    for (const Unit& u : gs.units) {
        if (u.side == Side::B) ASSERT_TRUE(objectives_in_range(gs, u).empty()) << u.name;
    }
    const std::optional<CardSelection> s = card_selection(gs, SelectionDue{0, 0, std::nullopt});
    ASSERT_TRUE(s);
    EXPECT_EQ(s->min, 1);
    EXPECT_EQ(s->max, 1);
    EXPECT_EQ(s->candidates.size(), 9u);
}

TEST(MC_UnstoppableForce, EveryRow) {
    GameState gs = shoot_step();
    const PrimaryCardFile c = card("purge_the_foe", "unstoppable_force");
    EXPECT_EQ(vp(gs, c, 0), V{0});
    destroyed(gs, Side::B);
    EXPECT_EQ(vp(gs, c, 0), V{3});
    control(gs, {{kCentre, Side::A}, {kAHome, Side::A}, {kBHome, Side::A}}, {{kCentre, Side::A}});
    EXPECT_EQ(vp(gs, c, 1), V{8});
    EXPECT_EQ(vp(gs, c, 2), V{3});
    EXPECT_EQ(vp(gs, c, 3), V{5});
    control(gs, {{kAHome, Side::A}, {kBHome, Side::A}}, {{kBHome, Side::A}});
    EXPECT_EQ(vp(gs, c, 1), V{4});
    EXPECT_EQ(vp(gs, c, 2), V{0});
    EXPECT_EQ(vp(gs, c, 3), V{0});
    EXPECT_EQ(c.card.blocks[3].trigger, ScoringTrigger::EndOfBattle);
}

// ==== D125_Engine: the fixture's pair played ====

namespace {

std::vector<event::MissionVpScored> scored(const std::vector<GameEvent>& events, Side side) {
    std::vector<event::MissionVpScored> out;
    for (const event::MissionVpScored& e : events_of<event::MissionVpScored>(events)) {
        if (e.side == side) out.push_back(e);
    }
    return out;
}

}  // namespace

TEST(D125_Engine, ImmovableObjectAndUnstoppableForceScoreAtTheirMoments) {
    GameState gs = shoot_step();
    const UnitId lord = unit_named(gs, Side::A, "Chaos Lord");
    Unit& u = *gs.find_unit(lord);
    for (Model& m : u.models) m.position = Position{in(22), in(30), 0.0f};  // on the Centre
    // To the end of Side A's turn: Immovable Object's "one or more central objectives" (3).
    std::vector<GameEvent> events;
    for (int i = 0; i < 400 && gs.pending && turn_side(gs) == Side::A; ++i) {
        auto e = apply_action(gs, decider(gs), neutral_action(gs));
        events.insert(events.end(), e.begin(), e.end());
    }
    ASSERT_EQ(gs.mission->objectives[kCentre].controller, std::optional<Side>{Side::A});
    std::vector<event::MissionVpScored> a = scored(events, Side::A);
    ASSERT_EQ(a.size(), 1u);
    EXPECT_EQ(a[0].card_name, "Immovable Object");
    EXPECT_EQ(a[0].block, 0u);
    EXPECT_EQ(a[0].vp, 3);
    EXPECT_TRUE(scored(events, Side::B).empty());
    // To Side A's battle round 2 Movement phase: its Command phase's end scores block 1 (5 for the Centre).
    events.clear();
    for (int i = 0; i < 2000 && gs.pending &&
                    !(gs.flow.battle_round == 2 && turn_side(gs) == Side::A && gs.flow.stage == Stage::MoveUnits);
         ++i) {
        auto e = apply_action(gs, decider(gs), neutral_action(gs));
        events.insert(events.end(), e.begin(), e.end());
    }
    a = scored(events, Side::A);
    ASSERT_EQ(a.size(), 1u);
    EXPECT_EQ(a[0].block, 1u);
    EXPECT_EQ(a[0].vp, 5);
    EXPECT_EQ(vp_tally(gs).cards[0], 8);
}

// ==== D125_Replay: tests/replays/m123_primaries.json ====

namespace {

std::filesystem::path m123_path() { return repo_root() / "tests/replays/m123_primaries.json"; }

// Side A's first Shoot step with the Chaos Lord moved onto the Centre by hand (state form), seed 123.
GameState m123_initial() {
    GameState gs = shoot_step();
    gs.dice = DiceState{123, 0};
    Unit& u = *gs.find_unit(unit_named(gs, Side::A, "Chaos Lord"));
    for (Model& m : u.models) m.position = Position{in(22), in(30), 0.0f};
    return gs;
}

// Neutral answers (every roll made, every window declined) to Side A's Movement phase of battle round 2.
Match m123_match() {
    Match match(m123_initial(), RollMode::Paced);
    for (int guard = 0; guard < 6000; ++guard) {
        const GameState& gs = match.state();
        if (!gs.pending) break;
        if (gs.flow.battle_round == 2 && turn_side(gs) == Side::A && gs.flow.stage == Stage::MoveUnits) break;
        GameAction a = neutral_action(gs);
        if (window_pending(gs)) {
            a = action::DeclineStratagems{};
        } else if (const auto* d = std::get_if<decision::RollDice>(&gs.pending->kind)) {
            a = action::RollDice{d->roll, d->unit};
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

TEST(D125_Replay, TheM123ReplayScoresImmovableObject) {
    const Replay saved = load_replay(m123_path());
    EXPECT_EQ(saved.format, kReplayFormatLastCoreStratagems);  // format 7 (8 since M126, D-128)
    const ReplayResult r = run_replay(saved, repo_root());
    ASSERT_TRUE(r.ok()) << *r.failed_step << ": " << r.reasons.front();
    EXPECT_EQ(replay_expectation(r.final_state), saved.expect);
    const auto a = scored(r.events, Side::A);
    ASSERT_EQ(a.size(), 2u);
    EXPECT_EQ(a[0].card_name, "Immovable Object");
    EXPECT_EQ(vp_tally(r.final_state).cards[0], 8);
    const Match match = m123_match();
    EXPECT_EQ(match.steps(), saved.steps);
    EXPECT_EQ(match.state(), r.final_state);
}

// Writes tests/replays/m123_primaries.json. Run on purpose only:
//   wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D125_Replay.DISABLED_RegenerateM123Replay
TEST(D125_Replay, DISABLED_RegenerateM123Replay) {
    const Match match = m123_match();
    const Replay replay = match.to_replay(
        "M123 (D-125): the Take and Hold and Purge the Foe decks on tests/data/scenarios/m123_primaries_44x60.json "
        "(seed 123, state form from Side A's first Shoot step with the Chaos Lord moved onto the Centre): Immovable "
        "Object (Side A) scores its central objective at the end of Side A's turn 1, then 5 VP for the Centre as its "
        "battle round 2 Command phase ends; Unstoppable Force (Side B) scores nothing. Every answer is neutral, to Side "
        "A's battle round 2 Movement phase.");
    const ReplayResult r = run_replay(replay, repo_root());
    ASSERT_TRUE(r.ok()) << *r.failed_step << ": " << r.reasons.front();
    std::printf("steps %zu\n", replay.steps.size());
    save_replay(replay, m123_path());
}
