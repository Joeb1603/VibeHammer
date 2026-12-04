// M122 (D-124): the cards' rules beyond scoring (core/state/card_rules.hpp): selections a player makes at the start of
// the battle (Locate and Deny), the start of their turn (Punishment) and the end of their turn (Consecrate: one for each
// of their units with a tag), and "each time" triggers (Consecrate: a friendly unit destroys a unit; Surveil the Foe: a
// friendly unit ends a move). Each makes M119's tags and operation markers; M121's rows score them. The MC_ tests name
// the card (docs/gdmissions/missions/) whose rule they check. The fixture is M121's (Hammer and Anvil, Side B the
// Attacker in the north, typed objectives as terrain areas, mission state) with its mission in
// tests/data/missions/m122_card_rules.json: four test cards, Side A's Test Punishment and Test Consecrate, Side B's Test
// Locate and Test Surveil.

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include "core/data/load_error.hpp"
#include "core/data/scenario_loader.hpp"
#include "core/engine/attack_flow.hpp"
#include "core/engine/engine.hpp"
#include "core/engine/mission_state.hpp"
#include "core/engine/replay.hpp"
#include "core/model/keywords.hpp"
#include "core/rules/card_rules.hpp"
#include "core/rules/scoring.hpp"
#include "core/serialization/engine_json.hpp"
#include "core/serialization/json.hpp"
#include "core/state/battlefield_roles.hpp"
#include "core/state/mission_queries.hpp"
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
using wh40k::test::with_mission_state;
using Json = nlohmann::json;

namespace {

constexpr const char* kFixture = "tests/data/scenarios/m122_card_rules_44x60.json";

// The fixture's objectives and terrain areas (file order), and its cards.
constexpr std::uint32_t kCentre = 0;  // central objective at (22", 30"), 12" across; terrain area 0
constexpr std::uint32_t kAHome = 1;   // Side A's home objective at (22", 6"); terrain area 1
constexpr std::uint32_t kBHome = 2;   // Side B's home objective at (22", 54"); terrain area 2
constexpr std::uint32_t kSwRuin = 3;  // terrain area 3: 4"-14" x 18"-24", in Side A's territory
constexpr std::uint32_t kNeRuin = 4;  // terrain area 4: 30"-40" x 36"-42", in Side B's territory (and zone)
constexpr std::uint32_t kSeBarricades = 5;  // terrain area 5: 30"-38" x 18"-23"
constexpr std::uint32_t kWestCraters = 7;   // terrain area 7: a 5" circle at (3.5", 30")
constexpr std::uint32_t kEastCraters = 8;   // terrain area 8: a 5" circle at (40.5", 30")
constexpr std::size_t kPunishment = 0;
constexpr std::size_t kConsecrate = 1;
constexpr std::size_t kLocate = 2;
constexpr std::size_t kSurveil = 3;

GameState fixture() { return load_scenario(repo_root() / kFixture, repo_root()); }

UnitId unit_named(const GameState& gs, Side side, const std::string& name, int nth = 0) {
    for (const Unit& u : gs.units) {
        if (u.side == side && u.name == name && nth-- == 0) return u.id;
    }
    ADD_FAILURE() << "no unit " << name;
    return UnitId{0};
}

// The fixture with every unit set up at the engine's proposal and the scout moves skipped: the start of the battle,
// where Side B's Test Locate selection waits.
GameState start_of_battle() {
    GameState gs = fixture();
    (void)start_game(gs);
    for (int guard = 0; guard < 64 && gs.pending && std::holds_alternative<decision::DeployUnits>(gs.pending->kind);
         ++guard) {
        (void)apply_action(gs, gs.pending->side, legal_actions(gs, gs.pending->side).front());
    }
    (void)skip_scout_moves(gs);
    return gs;
}

// Moves every model of the unit by hand into rows of five centred on (x", y"), 0.25" apart.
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

// Every unit of `side` by hand in its own half, four to a row (x 6", 14", 30", 38"; Side A's rows at y 10", 14", 18",
// Side B's at 46", 42", 38"): within range of no objective unless the test moves one there.
void park(GameState& gs, Side side) {
    constexpr float kColumns[] = {6.0f, 14.0f, 30.0f, 38.0f};
    std::size_t i = 0;
    for (Unit& u : gs.units) {
        if (u.side != side) continue;
        const float row = static_cast<float>(i / 4) * 4.0f;
        put(gs, u.id, kColumns[i % 4], side == Side::A ? 10.0f + row : 46.0f - row);
        ++i;
    }
}

MissionState& ms(GameState& gs) { return *gs.mission->state; }

const decision::SelectCardItems* selection_pending(const GameState& gs) {
    if (!gs.pending) return nullptr;
    return std::get_if<decision::SelectCardItems>(&gs.pending->kind);
}

// Neutral answers, each card selection answered by `select` (or neutrally when it returns nothing), until `done`.
template <typename Done, typename Select>
std::vector<GameEvent> play(GameState& gs, Done done, Select select, int guard = 3000) {
    std::vector<GameEvent> all;
    for (int i = 0; i < guard && gs.pending && !done(gs); ++i) {
        GameAction a = neutral_action(gs);
        if (const auto* d = selection_pending(gs)) {
            if (std::optional<GameAction> s = select(gs, *d)) a = *s;
        }
        const ValidationResult v = validate_action(gs, decider(gs), a);
        if (!v.ok()) {
            ADD_FAILURE() << v.reasons.front();
            break;
        }
        auto e = apply_action(gs, decider(gs), a);
        all.insert(all.end(), e.begin(), e.end());
    }
    return all;
}

std::optional<GameAction> neutral_selection(const GameState&, const decision::SelectCardItems&) { return std::nullopt; }

template <typename Done>
std::vector<GameEvent> play(GameState& gs, Done done) {
    return play(gs, done, neutral_selection);
}

// Side A's first turn's Start of Turn step with its Test Punishment selection waiting (Side B's Test Locate answered
// neutrally: every area it can select).
GameState punishment_pending() {
    GameState gs = start_of_battle();
    (void)play(gs, [](const GameState& g) {
        const auto* d = selection_pending(g);
        return d != nullptr && d->card == kPunishment;
    });
    return gs;
}

std::vector<event::MissionVpScored> scored(const std::vector<GameEvent>& events, std::size_t card) {
    std::vector<event::MissionVpScored> out;
    for (const event::MissionVpScored& e : events_of<event::MissionVpScored>(events)) {
        if (e.card == card) out.push_back(e);
    }
    return out;
}

std::vector<std::uint32_t> ids(std::initializer_list<UnitId> units) {
    std::vector<std::uint32_t> out;
    for (const UnitId u : units) out.push_back(u.v);
    std::sort(out.begin(), out.end());
    return out;
}

ScoringCard card_from(const std::string& text) { return Json::parse(text).get<ScoringCard>(); }

// The fixture's mission with card `ci`'s rules replaced by `rule_json` (one rule).
void replace_rule(GameState& gs, std::size_t ci, const std::string& rule_json) {
    gs.mission->cards[ci].rules = {Json::parse(rule_json).get<ScoringCard>().rules.at(0)};
}

}  // namespace

// ==== D124_Json: the rules in a card file and the selections owed in the state ====

TEST(D124_Json, TheFixtureMissionFileHoldsFourCardsWithRules) {
    const GameState gs = fixture();
    ASSERT_TRUE(gs.mission);
    ASSERT_EQ(gs.mission->cards.size(), 4u);
    const CardRule& punish = gs.mission->cards[kPunishment].rules.at(0);
    EXPECT_EQ(punish.when, CardRuleWhen::StartOfYourTurn);
    EXPECT_EQ(punish.select.size(), 2u);
    EXPECT_EQ(punish.select[1].destroyed_units_of, std::optional<Whose>{Whose::You});
    EXPECT_TRUE(punish.select[1].previous_turn);
    EXPECT_EQ(punish.min, 1);
    EXPECT_EQ(punish.max, 3);
    EXPECT_EQ(punish.otherwise.size(), 1u);
    EXPECT_EQ(punish.tag, "condemned");
    EXPECT_EQ(punish.lifetime, TagLifetime::StartOfOwnersNextTurn);
    const ScoringCard& consecrate = gs.mission->cards[kConsecrate];
    ASSERT_EQ(consecrate.rules.size(), 2u);
    EXPECT_EQ(consecrate.rules[0].when, CardRuleWhen::EachTimeYourUnitDestroysAUnit);
    EXPECT_EQ(consecrate.rules[1].for_each_unit_tagged, "consecration");
    EXPECT_EQ(consecrate.rules[1].select[0].objective.not_tag.name, "consecrated");
    EXPECT_TRUE(consecrate.rules[1].place_marker);
    EXPECT_TRUE(consecrate.rules[1].remove_unit_tag);
    EXPECT_EQ(gs.mission->cards[kLocate].rules[0].select[0].area.not_within, ScoringRegion::YourZone);
    EXPECT_TRUE(gs.mission->cards[kSurveil].rules[0].remove_opponents_markers);
    EXPECT_TRUE(gs.mission->selections_due.empty());
}

TEST(D124_Json, EveryRuleFieldRoundTripsAndOnlyWhatDiffersIsWritten) {
    const ScoringCard card = card_from(R"({"name": "r", "side": "B", "blocks": [{"when": "end_of_your_turn",
        "rows": [{"vp": 1, "count": {"set": "objectives", "tag": {"name": "x"}}}]}], "rules": [
          {"when": "start_of_the_battle", "select": [{"set": "terrain_areas", "not_within": "your_deployment_zone",
            "tag": {"name": "y", "by": "any"}}], "min": 5, "max": 5, "place_marker": true},
          {"when": "start_of_your_turn", "select": [{"set": "units", "side": "opponent", "destroyed_units_of": "you",
            "previous_turn": true}], "min": 1, "max": 3, "otherwise": [{"set": "units", "side": "opponent"}],
            "otherwise_count": 2, "tag": "condemned", "lifetime": "start_of_owners_next_turn"},
          {"when": "end_of_your_turn", "for_each_unit_tagged": "consecration", "select": [{"set": "objectives",
            "of_those": true, "not_tag": {"name": "consecrated", "by": "any"}}], "tag": "consecrated",
            "lifetime": "end_of_turn", "place_marker": true, "remove_unit_tag": true},
          {"when": "each_time_your_unit_destroys_a_unit", "tag": "consecration"},
          {"when": "each_time_your_unit_ends_a_move", "remove_opponents_markers": true}]})");
    ASSERT_EQ(card.rules.size(), 5u);
    EXPECT_EQ(card.rules[0].select[0].area.not_within, ScoringRegion::YourZone);
    EXPECT_EQ(card.rules[0].select[0].area.tag.by, Whose::Any);
    EXPECT_EQ(card.rules[1].otherwise_count, 2);
    EXPECT_EQ(card.rules[2].select[0].objective.not_tag.by, Whose::Any);
    EXPECT_EQ(card.rules[2].lifetime, TagLifetime::EndOfTurn);
    EXPECT_EQ(card.rules[4].when, CardRuleWhen::EachTimeYourUnitEndsAMove);
    const Json written = card;
    EXPECT_EQ(written.get<ScoringCard>(), card);
    // The defaults (min 0, max 1, otherwise_count 1, lifetime battle, the flags false) are not written.
    EXPECT_EQ(written.at("rules")[3].dump(), R"({"tag":"consecration","when":"each_time_your_unit_destroys_a_unit"})");
    EXPECT_FALSE(written.at("rules")[2].contains("min"));
    EXPECT_FALSE(written.at("rules")[2].contains("max"));
    // A card without rules writes none.
    ScoringCard plain = card;
    plain.rules.clear();
    EXPECT_FALSE(Json(plain).contains("rules"));
}

TEST(D124_Json, AnUnknownKeyMomentOrLifetimeIsRefusedCitingD124) {
    const std::string head = R"({"name": "r", "side": "A", "blocks": [{"when": "end_of_your_turn", "rows": [{"vp": 1,
        "count": {"set": "objectives"}}]}], "rules": [)";
    for (const std::string rule : {R"({"when": "start_of_your_turn", "selcet": []})",
                                   R"({"when": "start_of_the_game"})",
                                   R"({"when": "start_of_your_turn", "lifetime": "forever"})",
                                   R"({"when": "start_of_your_turn", "tag": ""})",
                                   R"({"when": "start_of_your_turn", "select": {"set": "units"}})",
                                   R"({"select": []})"}) {
        try {
            (void)card_from(head + rule + "]}");
            ADD_FAILURE() << "accepted " << rule;
        } catch (const DataError& e) {
            EXPECT_NE(std::string(e.what()).find("D-124"), std::string::npos) << e.what();
        }
    }
    // A terrain area count's not_within names a region; an objective count's not_tag is a tag.
    EXPECT_THROW((void)card_from(head + R"({"when": "start_of_the_battle", "select": [{"set": "terrain_areas",
        "not_within": "none"}], "place_marker": true}]})"), DataError);
    EXPECT_THROW((void)card_from(head + R"({"when": "end_of_your_turn", "select": [{"set": "objectives",
        "not_tag": {"by": "any"}}], "tag": "t"}]})"), DataError);
}

TEST(D124_Json, TheSelectionsOwedRoundTripInTheStateAndAreOmittedWhenNone) {
    GameState gs = punishment_pending();
    ASSERT_EQ(gs.mission->selections_due.size(), 1u);
    const Json j = gs;
    ASSERT_TRUE(j.at("mission").contains("selections_due"));
    EXPECT_EQ(j.at("mission").at("selections_due").dump(), R"([{"card":0,"rule":0}])");
    EXPECT_EQ(j.get<GameState>(), gs);
    gs.mission->selections_due.push_back(SelectionDue{kConsecrate, 1, unit_named(gs, Side::A, "Chaos Lord")});
    const Json j2 = gs;
    EXPECT_EQ(j2.get<GameState>(), gs);
    gs.mission->selections_due.clear();
    const Json j3 = gs;
    EXPECT_FALSE(j3.at("mission").contains("selections_due"));
    // A selection owed that names no selection rule is refused on load.
    Json bad = j;
    bad["mission"]["selections_due"] = Json::parse(R"([{"card": 3, "rule": 0}])");  // Test Surveil's "each time" rule
    EXPECT_THROW((void)bad.get<GameState>(), DataError);
    bad["mission"]["selections_due"] = Json::parse(R"([{"card": 1, "rule": 1}])");  // for each tagged unit: no unit
    EXPECT_THROW((void)bad.get<GameState>(), DataError);
}

// ==== D124_Data: the data check (check_scoring_data, citing D-124) ====

TEST(D124_Data, ARuleThatCannotWorkIsRefused) {
    const std::vector<std::pair<std::size_t, std::string>> bad = {
        {kSurveil, R"({"rules": [{"when": "each_time_your_unit_ends_a_move", "remove_opponents_markers": true,
            "select": [{"set": "objectives"}]}]})"},                                       // "each time" selects nothing
        {kConsecrate, R"({"rules": [{"when": "each_time_your_unit_destroys_a_unit"}]})"},   // tags that unit
        {kSurveil, R"({"rules": [{"when": "each_time_your_unit_ends_a_move"}]})"},          // removes markers
        {kPunishment, R"({"rules": [{"when": "start_of_your_turn", "tag": "t"}]})"},        // selects from nothing
        {kPunishment, R"({"rules": [{"when": "start_of_your_turn", "select": [{"set": "units"}], "min": 3, "max": 2,
            "tag": "t"}]})"},                                                                // min > max
        {kPunishment, R"({"rules": [{"when": "start_of_your_turn", "select": [{"set": "units"}], "max": 0,
            "tag": "t"}]})"},                                                                // selects none
        {kPunishment, R"({"rules": [{"when": "start_of_your_turn", "select": [{"set": "destroyed_units"}],
            "tag": "t"}]})"},                                                                // not on the battlefield
        {kPunishment, R"({"rules": [{"when": "start_of_your_turn", "select": [{"set": "units"},
            {"set": "objectives"}], "tag": "t"}]})"},                                        // two kinds of item
        {kConsecrate, R"({"rules": [{"when": "end_of_your_turn", "for_each_unit_tagged": "c",
            "select": [{"set": "terrain_areas"}], "tag": "t"}]})"},                          // per unit: objectives
        {kConsecrate, R"({"rules": [{"when": "end_of_your_turn", "select": [{"set": "objectives"}], "tag": "t",
            "remove_unit_tag": true}]})"},                                                   // no unit to untag
        {kPunishment, R"({"rules": [{"when": "start_of_your_turn", "select": [{"set": "units"}],
            "place_marker": true}]})"},                                                      // a marker on a unit
        {kPunishment, R"({"rules": [{"when": "start_of_your_turn", "select": [{"set": "units"}]}]})"},  // no effect
        {kLocate, R"({"rules": [{"when": "start_of_the_battle", "select": [{"set": "terrain_areas"}],
            "place_marker": true, "remove_opponents_markers": true}]})"},                    // markers on a selection
        {kPunishment, R"({"rules": [{"when": "start_of_your_turn", "select": [{"set": "units"}],
            "otherwise": [{"set": "units"}], "otherwise_count": 0, "tag": "t"}]})"},         // otherwise selects none
        {kPunishment, R"({"rules": [{"when": "start_of_your_turn", "select": [{"set": "objectives", "index": 9}],
            "tag": "t"}]})"},                                                                // no objective 9
    };
    for (const auto& [ci, rules] : bad) {
        GameState gs = fixture();
        Json card = Json(gs.mission->cards[ci]);
        card["rules"] = Json::parse(rules).at("rules");
        gs.mission->cards[ci] = card.get<ScoringCard>();
        try {
            check_scoring_data(gs, "test");
            ADD_FAILURE() << "accepted " << rules;
        } catch (const DataError& e) {
            EXPECT_NE(std::string(e.what()).find("D-12"), std::string::npos) << e.what();
        }
    }
    // A card with rules needs the mission state (D-121).
    GameState gs = fixture();
    gs.mission->state.reset();
    EXPECT_THROW(check_scoring_data(gs, "test"), DataError);
    // The fixture's rules pass.
    EXPECT_NO_THROW(check_scoring_data(fixture(), "test"));
}

// ==== D124_Selection: a selection's candidates and how many (card_selection) ====

TEST(D124_Selection, TheCandidatesAreTheUnionOfTheCountsInUnitOrder) {
    GameState gs = punishment_pending();
    park(gs, Side::B);
    const UnitId gants = unit_named(gs, Side::B, "Termagants");
    const UnitId tyrant = unit_named(gs, Side::B, "Hive Tyrant");
    put(gs, tyrant, 22, 30);  // within range of the Centre
    // The Termagants destroyed a friendly unit in the previous turn (Side B's: battle turn 0 has none, so by hand).
    DestroyedUnit d;
    d.unit = unit_named(gs, Side::A, "Havocs");
    d.side = Side::A;
    d.turn = battle_turn(gs) - 1;
    d.by = gants;
    ms(gs).history.destroyed_units.push_back(d);
    const std::optional<CardSelection> s = card_selection(gs, SelectionDue{kPunishment, 0, std::nullopt});
    ASSERT_TRUE(s);
    EXPECT_EQ(s->side, Side::A);
    EXPECT_EQ(s->kind, ItemKind::Unit);
    EXPECT_EQ(s->candidates, ids({gants, tyrant}));
    EXPECT_EQ(s->min, 1);
    EXPECT_EQ(s->max, 2);  // "one to three", of two
    // This turn's destruction is not "the previous turn".
    ms(gs).history.destroyed_units.back().turn = battle_turn(gs);
    EXPECT_EQ(card_selection(gs, SelectionDue{kPunishment, 0, std::nullopt})->candidates, ids({tyrant}));
}

TEST(D124_Selection, WithFewerThanTheMinimumTheOtherwiseCandidatesAreSelected) {
    GameState gs = punishment_pending();
    park(gs, Side::B);  // no enemy unit within range of an objective, none destroyed a friendly unit
    std::vector<std::uint32_t> all;
    for (const Unit& u : gs.units) {
        if (u.side == Side::B && !is_destroyed(u)) {
            ASSERT_TRUE(objectives_in_range(gs, u).empty()) << u.name;
            all.push_back(u.id.v);
        }
    }
    std::sort(all.begin(), all.end());
    const std::optional<CardSelection> s = card_selection(gs, SelectionDue{kPunishment, 0, std::nullopt});
    ASSERT_TRUE(s);
    EXPECT_EQ(s->candidates, all);  // "If you cannot, select one enemy unit that is on the battlefield."
    EXPECT_EQ(s->min, 1);
    EXPECT_EQ(s->max, 1);
}

TEST(D124_Selection, WithFewerThanTheMinimumAndNoOtherwiseEveryCandidateIsSelected) {
    GameState gs = start_of_battle();
    std::optional<CardSelection> s = card_selection(gs, SelectionDue{kLocate, 0, std::nullopt});
    ASSERT_TRUE(s);
    EXPECT_EQ(s->side, Side::B);
    EXPECT_EQ(s->kind, ItemKind::TerrainArea);
    // The areas with no part within Side B's deployment zone: not Side B's home objective's, the north-east ruin or
    // the north-west barricades.
    EXPECT_EQ(s->candidates,
              (std::vector<std::uint32_t>{kCentre, kAHome, kSwRuin, kSeBarricades, kWestCraters, kEastCraters}));
    EXPECT_EQ(s->min, 5);  // "Select five terrain areas"
    EXPECT_EQ(s->max, 5);
    // Without the two craters: four. "If you cannot, do so for each terrain area that is not within your deployment
    // zone."
    gs.terrain.resize(7);
    s = card_selection(gs, SelectionDue{kLocate, 0, std::nullopt});
    ASSERT_TRUE(s);
    EXPECT_EQ(s->candidates, (std::vector<std::uint32_t>{kCentre, kAHome, kSwRuin, kSeBarricades}));
    EXPECT_EQ(s->min, 4);
    EXPECT_EQ(s->max, 4);
    const std::vector<GameAction> legal = legal_actions(gs, Side::B);
    ASSERT_EQ(legal.size(), 1u);
    EXPECT_EQ(std::get<action::SelectCardItems>(legal[0]).items, s->candidates);
}

TEST(D124_Selection, ForEachTaggedUnitTheCandidatesAreAmongTheObjectivesItIsWithinRangeOf) {
    GameState gs = punishment_pending();
    const UnitId lord = unit_named(gs, Side::A, "Chaos Lord");
    const SelectionDue due{kConsecrate, 1, lord};
    put(gs, lord, 22, 30);
    EXPECT_FALSE(card_selection(gs, due));  // not a consecration unit
    (void)add_tag(gs, MissionTag{"consecration", unit_subject(lord), Side::A, TagLifetime::Battle, 0, std::nullopt});
    std::optional<CardSelection> s = card_selection(gs, due);
    ASSERT_TRUE(s);
    EXPECT_EQ(s->candidates, (std::vector<std::uint32_t>{kCentre}));
    EXPECT_EQ(s->min, 0);  // "you can select"
    EXPECT_EQ(s->max, 1);
    // Excluding your home objective: on Side A's home objective there is nothing to select.
    put(gs, lord, 22, 6);
    EXPECT_FALSE(card_selection(gs, due));
    // On Side B's home objective, it can.
    put(gs, lord, 22, 54);
    EXPECT_EQ(card_selection(gs, due)->candidates, (std::vector<std::uint32_t>{kBHome}));
    // "That has not been consecrated".
    (void)add_tag(gs, MissionTag{"consecrated", objective_subject(kBHome), Side::A, TagLifetime::Battle, 0, std::nullopt});
    EXPECT_FALSE(card_selection(gs, due));
    // A unit no longer on the battlefield selects nothing.
    put(gs, lord, 22, 30);
    EXPECT_TRUE(card_selection(gs, due));
    gs.find_unit(lord)->models.clear();
    EXPECT_FALSE(card_selection(gs, due));
}

// ==== D124_Legal: the SelectCardItems answers and their validation ====

TEST(D124_Legal, EverySubsetIsListedLargestFirstAndEachIsValid) {
    const GameState gs = start_of_battle();
    // Test Locate with "select two to three" of its four areas: C(4,3) + C(4,2) answers, the threes first.
    GameState two = gs;
    replace_rule(two, kLocate, R"({"name": "x", "side": "B", "blocks": [], "rules": [{"when": "start_of_the_battle",
        "select": [{"set": "terrain_areas", "not_within": "your_deployment_zone"}], "min": 2, "max": 3,
        "place_marker": true}]})");
    const std::vector<GameAction> legal = legal_actions(two, Side::B);
    ASSERT_EQ(legal.size(), 35u);  // C(6,3) + C(6,2)
    const auto& first = std::get<action::SelectCardItems>(legal.front());
    EXPECT_EQ(first.items, (std::vector<std::uint32_t>{kCentre, kAHome, kSwRuin}));
    EXPECT_EQ(std::get<action::SelectCardItems>(legal[19]).items.size(), 3u);
    EXPECT_EQ(std::get<action::SelectCardItems>(legal[20]).items, (std::vector<std::uint32_t>{kCentre, kAHome}));
    for (const GameAction& a : legal) EXPECT_TRUE(validate_action(two, Side::B, a).ok());
    // The fixture's own rule: five of the six, C(6,5) answers.
    const std::vector<GameAction> own = legal_actions(gs, Side::B);
    ASSERT_EQ(own.size(), 6u);
    for (const GameAction& a : own) EXPECT_EQ(std::get<action::SelectCardItems>(a).items.size(), 5u);
}

TEST(D124_Legal, PastTwoHundredAndFiftySixSubsetsTheAnswersAreTemplates) {
    GameState gs = punishment_pending();
    // Every Side B unit a candidate (nine), "select one to five": 381 subsets, so templates: the first k for each size,
    // then each candidate alone.
    replace_rule(gs, kPunishment, R"({"name": "x", "side": "A", "blocks": [], "rules": [{"when": "start_of_your_turn",
        "select": [{"set": "units", "side": "opponent"}], "min": 1, "max": 5, "tag": "condemned"}]})");
    const std::optional<CardSelection> s = card_selection(gs, SelectionDue{kPunishment, 0, std::nullopt});
    ASSERT_TRUE(s);
    ASSERT_EQ(s->candidates.size(), 9u);
    const std::vector<GameAction> legal = legal_actions(gs, Side::A);
    ASSERT_EQ(legal.size(), 5u + 8u);
    EXPECT_EQ(std::get<action::SelectCardItems>(legal[0]).items.size(), 5u);
    EXPECT_EQ(std::get<action::SelectCardItems>(legal[4]).items, (std::vector<std::uint32_t>{s->candidates[0]}));
    EXPECT_EQ(std::get<action::SelectCardItems>(legal[5]).items, (std::vector<std::uint32_t>{s->candidates[1]}));
    // Any other subset is still valid.
    EXPECT_TRUE(validate_action(gs, Side::A,
                                action::SelectCardItems{kPunishment, 0, std::nullopt,
                                                        {s->candidates[8], s->candidates[2], s->candidates[5]}})
                    .ok());
}

TEST(D124_Legal, AWrongCountItemDuplicateOrRuleIsRefused) {
    const GameState gs = punishment_pending();
    const std::optional<CardSelection> s = card_selection(gs, SelectionDue{kPunishment, 0, std::nullopt});
    ASSERT_TRUE(s);
    ASSERT_GE(s->candidates.size(), 1u);
    const std::uint32_t c = s->candidates[0];
    const auto reason = [&gs](const action::SelectCardItems& a) {
        const ValidationResult v = validate_action(gs, Side::A, a);
        return v.ok() ? std::string("ok") : v.reasons.front();
    };
    EXPECT_NE(reason({kPunishment, 0, std::nullopt, {}}).find("D-124"), std::string::npos);  // at least one
    EXPECT_NE(reason({kPunishment, 0, std::nullopt, {c, c}}).find("D-124"), std::string::npos);
    EXPECT_NE(reason({kPunishment, 0, std::nullopt, {9999}}).find("not one of the items"), std::string::npos);
    EXPECT_NE(reason({kConsecrate, 1, std::nullopt, {c}}).find("another card rule"), std::string::npos);
    EXPECT_EQ(reason({kPunishment, 0, std::nullopt, {c}}), "ok");
    EXPECT_FALSE(validate_action(gs, Side::B, action::SelectCardItems{kPunishment, 0, std::nullopt, {c}}).ok());
}

// ==== MC_Punishment ====

TEST(MC_Punishment, AtTheStartOfYourTurnYouSelectOneToThreeEnemyUnitsTheyAreCondemned) {
    GameState gs = punishment_pending();
    EXPECT_EQ(gs.flow.stage, Stage::StartOfTurn);
    EXPECT_EQ(turn_side(gs), Side::A);
    EXPECT_EQ(gs.pending->side, Side::A);
    const GameAction pick = legal_actions(gs, Side::A).front();
    const auto& items = std::get<action::SelectCardItems>(pick).items;
    ASSERT_FALSE(items.empty());
    ASSERT_LE(items.size(), 3u);
    const std::vector<GameEvent> events = apply_action(gs, Side::A, pick);
    const auto sel = events_of<event::CardItemsSelected>(events);
    ASSERT_EQ(sel.size(), 1u);
    EXPECT_EQ(sel[0].card_name, "Test Punishment");
    EXPECT_EQ(sel[0].items, items);
    EXPECT_EQ(events_of<event::TagAdded>(events).size(), items.size());
    for (const std::uint32_t u : items) {
        EXPECT_TRUE(has_tag(gs, "condemned", unit_subject(UnitId{u}), Side::A));
    }
    EXPECT_TRUE(gs.mission->selections_due.empty());
    EXPECT_NE(gs.flow.stage, Stage::StartOfTurn);  // the step goes on
}

TEST(MC_Punishment, CondemnedLastsUntilTheStartOfYourNextTurnThenYouSelectAgain) {
    GameState gs = punishment_pending();
    const auto pick = std::get<action::SelectCardItems>(legal_actions(gs, Side::A).back());  // one unit
    ASSERT_EQ(pick.items.size(), 1u);
    const MissionSubject condemned = unit_subject(UnitId{pick.items[0]});
    (void)apply_action(gs, Side::A, pick);
    // Through Side B's turn it stays condemned.
    (void)play(gs, [](const GameState& g) { return turn_side(g) == Side::B && g.flow.stage == Stage::Charge; });
    EXPECT_EQ(gs.flow.battle_round, 1);
    EXPECT_TRUE(has_tag(gs, "condemned", condemned, Side::A));
    // At the start of Side A's next turn the tag ends, then the next selection waits.
    const std::vector<GameEvent> events = play(gs, [](const GameState& g) {
        const auto* d = selection_pending(g);
        return d != nullptr && d->card == kPunishment;
    });
    EXPECT_EQ(gs.flow.battle_round, 2);
    EXPECT_FALSE(has_tag(gs, "condemned", condemned, Side::A));
    EXPECT_FALSE(events_of<event::TagRemoved>(events).empty());
}

TEST(MC_Punishment, ACondemnedEnemyUnitThatLeftTheBattlefieldThisTurnScoresAtTheEndOfATurn) {
    GameState gs = punishment_pending();
    const UnitId gants = unit_named(gs, Side::B, "Termagants");
    const auto pick = action::SelectCardItems{kPunishment, 0, std::nullopt, {gants.v}};
    if (!validate_action(gs, Side::A, pick).ok()) {
        // The neutral deployment may leave the Termagants off every objective: put them on the Centre.
        put(gs, gants, 22, 34);
    }
    ASSERT_TRUE(validate_action(gs, Side::A, pick).ok());
    (void)apply_action(gs, Side::A, pick);
    // The Termagants leave the battlefield in Side A's turn (recorded by hand: neutral play destroys nothing).
    ms(gs).history.left_battlefield.push_back(LeftBattlefield{gants, Side::B, battle_turn(gs), LeftHow::Destroyed});
    std::vector<GameEvent> events = play(gs, [](const GameState& g) { return turn_side(g) == Side::B; });
    std::vector<event::MissionVpScored> s = scored(events, kPunishment);
    ASSERT_EQ(s.size(), 1u);
    EXPECT_EQ(s[0].vp, 5);
    // Not at the end of the next turn: it left in the previous one.
    events = play(gs, [](const GameState& g) { return turn_side(g) == Side::A; });
    EXPECT_TRUE(scored(events, kPunishment).empty());
}

// ==== MC_Consecrate ====

namespace {

constexpr std::size_t kMarines = 0;
constexpr std::size_t kGants = 1;
constexpr std::size_t kBoltRifle = 0;
constexpr std::size_t kSaturation = 1;

// V1 at Side A's Shoot step with mission state, an objective under each unit and Test Consecrate as Side A's card.
GameState v1_consecrate() {
    GameState gs = wh40k::test::load_v1_scenario_closer();
    with_mission_state(gs);
    gs.mission->objectives.push_back(wh40k::test::objective_area("Gants", gs.units[kGants].models[0].position, 3.0f));
    gs.mission->objectives.push_back(
        wh40k::test::objective_area("Marines", gs.units[kMarines].models[0].position, 3.0f));
    gs.result_rule = ResultRule::Mission;
    for (Unit& u : gs.units) {
        u.points = u.side == Side::A ? 80 : 55;
        u.starting_wounds = 0;
        for (const Model& m : u.models) u.starting_wounds += m.characteristics.wounds;
    }
    ScoringCard card = fixture().mission->cards[kConsecrate];
    gs.mission->cards.push_back(card);
    (void)start_game(gs);
    for (int i = 0; i < 400 && gs.pending && !(gs.flow.stage == Stage::Shoot && turn_side(gs) == Side::A); ++i) {
        (void)apply_action(gs, decider(gs), neutral_action(gs));
    }
    return gs;
}

// One Intercessor's saturation volley (A 3) at a one-model Termagant unit: the Termagant is destroyed (M119's).
std::vector<GameEvent> marine_kills_a_gant(GameState& gs) {
    gs.units[kGants].models.resize(1);
    const std::vector<WeaponSelection> sel{
        wh40k::test::select(gs, kMarines, 0, kBoltRifle, kSaturation, gs.units[kGants].id)};
    ScriptedDice dice{3, 3, 3, 3, 3, 3, 1, 1, 1};
    std::vector<GameEvent> events =
        begin_attacks(gs, dice, gs.units[kMarines].id, AttackContext{AttackType::Shooting, true}, sel);
    const auto more = wh40k::test::answer_casualties(gs);
    events.insert(events.end(), more.begin(), more.end());
    while (gs.pending && std::holds_alternative<decision::RetargetAttacks>(gs.pending->kind)) {
        const auto e = apply_action(gs, decider(gs), action::RetargetAttacks{}, dice);
        events.insert(events.end(), e.begin(), e.end());
    }
    return events;
}

}  // namespace

TEST(MC_Consecrate, EachTimeAFriendlyUnitDestroysAUnitItBecomesAConsecrationUnit) {
    GameState gs = v1_consecrate();
    ASSERT_EQ(gs.flow.stage, Stage::Shoot);
    const UnitId marines = gs.units[kMarines].id;
    EXPECT_FALSE(has_tag(gs, "consecration", unit_subject(marines), Side::A));
    const std::vector<GameEvent> events = marine_kills_a_gant(gs);
    ASSERT_FALSE(events_of<event::UnitDestroyed>(events).empty());
    EXPECT_TRUE(has_tag(gs, "consecration", unit_subject(marines), Side::A));
    const auto added = events_of<event::TagAdded>(events);
    EXPECT_TRUE(std::any_of(added.begin(), added.end(), [](const event::TagAdded& t) {
        return t.tag.name == "consecration";
    }));
}

TEST(MC_Consecrate, AnEnemyUnitDestroyingAUnitDoesNotMakeAConsecrationUnit) {
    GameState gs = v1_consecrate();
    // The card is Side A's: as Side B's card, the marines' kill would tag nothing.
    gs.mission->cards[0].side = Side::B;
    (void)marine_kills_a_gant(gs);
    EXPECT_FALSE(has_tag(gs, "consecration", unit_subject(gs.units[kMarines].id), Side::A));
    EXPECT_FALSE(has_tag(gs, "consecration", unit_subject(gs.units[kMarines].id), Side::B));
}

TEST(MC_Consecrate, AtTheEndOfYourTurnAConsecrationUnitConsecratesAnObjectiveItIsWithinRangeOf) {
    GameState gs = punishment_pending();
    (void)apply_action(gs, Side::A, legal_actions(gs, Side::A).back());
    const UnitId lord = unit_named(gs, Side::A, "Chaos Lord");
    park(gs, Side::B);
    put(gs, lord, 22, 30);
    (void)add_tag(gs, MissionTag{"consecration", unit_subject(lord), Side::A, TagLifetime::Battle, 0, std::nullopt});
    (void)play(gs, [](const GameState& g) { return selection_pending(g) != nullptr; });
    ASSERT_EQ(gs.flow.stage, Stage::EndOfTurn);
    const auto& d = *selection_pending(gs);
    EXPECT_EQ(d.card, kConsecrate);
    EXPECT_EQ(d.rule, 1u);
    EXPECT_EQ(d.unit, std::optional<UnitId>{lord});
    const std::vector<GameAction> legal = legal_actions(gs, Side::A);
    ASSERT_EQ(legal.size(), 2u);  // the Centre, or nothing ("you can")
    EXPECT_TRUE(std::get<action::SelectCardItems>(legal[1]).items.empty());
    const std::vector<GameEvent> events = apply_action(gs, Side::A, legal[0]);
    EXPECT_TRUE(has_tag(gs, "consecrated", objective_subject(kCentre), Side::A));
    EXPECT_FALSE(has_tag(gs, "consecration", unit_subject(lord), Side::A));  // no longer a consecration unit
    ASSERT_EQ(events_of<event::OperationMarkerPlaced>(events).size(), 1u);
    EXPECT_EQ(markers_within_range_of(gs, kCentre, Side::A).size(), 1u);
    // The card scores its consecrated objective at the end of this turn, after the selection.
    const auto s = scored(events, kConsecrate);
    ASSERT_EQ(s.size(), 1u);
    EXPECT_EQ(s[0].vp, 3);
}

TEST(MC_Consecrate, SelectingNothingKeepsTheUnitAConsecrationUnit) {
    GameState gs = punishment_pending();
    (void)apply_action(gs, Side::A, legal_actions(gs, Side::A).back());
    const UnitId lord = unit_named(gs, Side::A, "Chaos Lord");
    park(gs, Side::B);
    put(gs, lord, 22, 30);
    (void)add_tag(gs, MissionTag{"consecration", unit_subject(lord), Side::A, TagLifetime::Battle, 0, std::nullopt});
    (void)play(gs, [](const GameState& g) { return selection_pending(g) != nullptr; });
    ASSERT_TRUE(selection_pending(gs));
    const std::vector<GameEvent> events =
        apply_action(gs, Side::A, action::SelectCardItems{kConsecrate, 1, lord, {}});
    EXPECT_TRUE(has_tag(gs, "consecration", unit_subject(lord), Side::A));
    EXPECT_FALSE(has_tag(gs, "consecrated", objective_subject(kCentre), Side::A));
    EXPECT_TRUE(scored(events, kConsecrate).empty());
    EXPECT_TRUE(gs.mission->selections_due.empty());
}

TEST(MC_Consecrate, EachConsecrationUnitSelectsInUnitOrderAndAnObjectiveIsConsecratedOnce) {
    GameState gs = punishment_pending();
    (void)apply_action(gs, Side::A, legal_actions(gs, Side::A).back());
    const UnitId lord = unit_named(gs, Side::A, "Chaos Lord");
    const UnitId havocs = unit_named(gs, Side::A, "Havocs");
    park(gs, Side::B);
    put(gs, lord, 18, 30);
    put(gs, havocs, 26, 30);
    for (const UnitId u : {lord, havocs}) {
        (void)add_tag(gs, MissionTag{"consecration", unit_subject(u), Side::A, TagLifetime::Battle, 0, std::nullopt});
    }
    (void)play(gs, [](const GameState& g) { return selection_pending(g) != nullptr; });
    ASSERT_EQ(gs.mission->selections_due.size(), 2u);
    const UnitId first = std::min(lord, havocs, [](UnitId a, UnitId b) { return a.v < b.v; });
    const UnitId second = first == lord ? havocs : lord;
    EXPECT_EQ(selection_pending(gs)->unit, std::optional<UnitId>{first});
    (void)apply_action(gs, Side::A, legal_actions(gs, Side::A).front());
    // The second unit's only objective is consecrated now: nothing to select, so no decision; the turn ends.
    EXPECT_FALSE(selection_pending(gs));
    EXPECT_TRUE(has_tag(gs, "consecration", unit_subject(second), Side::A));
    EXPECT_NE(turn_side(gs), Side::A);
}

// ==== MC_LocateAndDeny ====

TEST(MC_LocateAndDeny, AtTheStartOfTheBattleYouPlaceAMarkerInEachAreaNotWithinYourZone) {
    GameState gs = start_of_battle();
    EXPECT_EQ(gs.flow.stage, Stage::StartOfBattleRound);
    EXPECT_EQ(gs.flow.battle_round, 1);
    const auto* d = selection_pending(gs);
    ASSERT_NE(d, nullptr);
    EXPECT_EQ(d->card, kLocate);
    EXPECT_EQ(gs.pending->side, Side::B);
    const std::vector<GameEvent> events = apply_action(gs, Side::B, legal_actions(gs, Side::B).front());
    EXPECT_EQ(events_of<event::OperationMarkerPlaced>(events).size(), 5u);
    ASSERT_EQ(ms(gs).markers.size(), 5u);
    for (const OperationMarker& m : ms(gs).markers) EXPECT_EQ(m.owner, Side::B);
    // Not in Side B's home objective's area (within its deployment zone).
    EXPECT_TRUE(std::none_of(ms(gs).markers.begin(), ms(gs).markers.end(),
                             [](const OperationMarker& m) { return m.place == area_subject(kBHome); }));
    // Then Side A's first turn starts.
    EXPECT_EQ(gs.flow.stage, Stage::StartOfTurn);
}

TEST(MC_LocateAndDeny, WithFiveOrMoreAreasYouSelectExactlyFive) {
    const GameState gs = start_of_battle();
    const std::optional<CardSelection> s = card_selection(gs, SelectionDue{kLocate, 0, std::nullopt});
    ASSERT_TRUE(s);
    EXPECT_EQ(s->candidates.size(), 6u);
    EXPECT_EQ(s->min, 5);
    EXPECT_EQ(s->max, 5);
    EXPECT_FALSE(validate_action(gs, Side::B, action::SelectCardItems{kLocate, 0, std::nullopt, {0, 1, 3, 5}}).ok());
    EXPECT_FALSE(validate_action(gs, Side::B, action::SelectCardItems{kLocate, 0, std::nullopt, {0, 1, 3, 5, 7, 8}}).ok());
    // An area within its deployment zone is not one of them.
    EXPECT_FALSE(validate_action(gs, Side::B, action::SelectCardItems{kLocate, 0, std::nullopt, {0, 1, 3, 5, kNeRuin}}).ok());
    EXPECT_TRUE(validate_action(gs, Side::B, action::SelectCardItems{kLocate, 0, std::nullopt, {8, 7, 5, 1, 0}}).ok());
}

TEST(MC_LocateAndDeny, OnlyTheFirstBattleRoundStartsTheBattle) {
    GameState gs = start_of_battle();
    (void)apply_action(gs, Side::B, legal_actions(gs, Side::B).front());
    (void)play(gs, [](const GameState& g) { return g.flow.battle_round == 2 && g.flow.stage == Stage::StartOfTurn; });
    EXPECT_EQ(ms(gs).markers.size(), 5u);
    const auto* d = selection_pending(gs);
    ASSERT_NE(d, nullptr);
    EXPECT_EQ(d->card, kPunishment);  // not Test Locate again
}

// ==== MC_SurveilTheFoe ====

namespace {

// Side B's Move Units step in battle round 1, Side A's markers on the Centre (two) and Side B's own on the Centre.
GameState surveil_state() {
    GameState gs = punishment_pending();
    (void)apply_action(gs, Side::A, legal_actions(gs, Side::A).back());
    (void)play(gs, [](const GameState& g) { return turn_side(g) == Side::B && g.flow.stage == Stage::MoveUnits; });
    park(gs, Side::A);
    park(gs, Side::B);
    ms(gs).markers.clear();
    (void)place_operation_marker(gs, Side::A, objective_subject(kCentre));
    (void)place_operation_marker(gs, Side::A, area_subject(kCentre));
    (void)place_operation_marker(gs, Side::B, objective_subject(kCentre));
    (void)place_operation_marker(gs, Side::A, objective_subject(kAHome));
    return gs;
}

// The unit's normal move: every model `dx_in` east.
std::vector<GameEvent> move_east(GameState& gs, UnitId id, float dx_in) {
    std::vector<GameEvent> events = apply_action(gs, Side::B, action::StartMove{id, MoveType::Normal, std::nullopt});
    const std::vector<Model> models = gs.find_unit(id)->models;
    for (auto it = models.rbegin(); it != models.rend(); ++it) {  // the easternmost first, so none ends on another
        const Model& m = *it;
        Position to = m.position;
        to.x += in(dx_in);
        const auto e = apply_action(gs, Side::B, action::ProposeModelMove{m.id, {to}});
        events.insert(events.end(), e.begin(), e.end());
    }
    const auto e = apply_action(gs, Side::B, action::CommitUnitMove{});
    events.insert(events.end(), e.begin(), e.end());
    return events;
}

}  // namespace

TEST(MC_SurveilTheFoe, AUnitEndingAMoveWithinRangeOfAnObjectiveRemovesTheOpponentsMarkersThere) {
    GameState gs = surveil_state();
    ASSERT_EQ(gs.flow.stage, Stage::MoveUnits);
    ASSERT_EQ(markers_within_range_of(gs, kCentre, Side::A).size(), 2u);
    const UnitId gants = unit_named(gs, Side::B, "Termagants");
    put(gs, gants, 21, 34.8);  // north of the ruin's north wall, within range of the Centre
    const std::vector<GameEvent> events = move_east(gs, gants, 1.0f);
    ASSERT_FALSE(events_of<event::UnitMoveCommitted>(events).empty());
    EXPECT_EQ(events_of<event::OperationMarkerRemoved>(events).size(), 2u);
    EXPECT_TRUE(markers_within_range_of(gs, kCentre, Side::A).empty());
    EXPECT_EQ(markers_within_range_of(gs, kCentre, Side::B).size(), 1u);  // its own stays
    EXPECT_EQ(markers_within_range_of(gs, kAHome, Side::A).size(), 1u);   // another objective's stays
}

TEST(MC_SurveilTheFoe, AMoveEndingOutOfRangeRemovesNothing) {
    GameState gs = surveil_state();
    const UnitId gants = unit_named(gs, Side::B, "Termagants");
    put(gs, gants, 22, 44);
    const std::vector<GameEvent> events = move_east(gs, gants, 1.0f);
    ASSERT_FALSE(events_of<event::UnitMoveCommitted>(events).empty());
    EXPECT_TRUE(events_of<event::OperationMarkerRemoved>(events).empty());
    EXPECT_EQ(markers_within_range_of(gs, kCentre, Side::A).size(), 2u);
}

TEST(MC_SurveilTheFoe, TheOpponentsUnitsMovesRemoveNothing) {
    GameState gs = surveil_state();
    // Test Surveil made Side A's card: Side B's unit ending its move there is not "a friendly unit".
    gs.mission->cards[kSurveil].side = Side::A;
    const UnitId gants = unit_named(gs, Side::B, "Termagants");
    put(gs, gants, 21, 34.8);  // north of the ruin's north wall, within range of the Centre
    const std::vector<GameEvent> events = move_east(gs, gants, 1.0f);
    EXPECT_TRUE(events_of<event::OperationMarkerRemoved>(events).empty());
}

// ==== D124_Engine: where the rules apply ====

TEST(D124_Engine, AMissionWithoutRulesOwesNothingAndPlaysAsBefore) {
    GameState gs = fixture();
    for (ScoringCard& c : gs.mission->cards) c.rules.clear();
    (void)start_game(gs);
    for (int guard = 0; guard < 64 && gs.pending && std::holds_alternative<decision::DeployUnits>(gs.pending->kind);
         ++guard) {
        (void)apply_action(gs, gs.pending->side, legal_actions(gs, gs.pending->side).front());
    }
    (void)skip_scout_moves(gs);
    for (int i = 0; i < 3000 && gs.pending && gs.flow.battle_round < 3; ++i) {
        ASSERT_FALSE(selection_pending(gs));
        (void)apply_action(gs, decider(gs), neutral_action(gs));
        ASSERT_TRUE(gs.mission->selections_due.empty());
    }
}

TEST(D124_Engine, ASelectionWithNothingToSelectIsPassedOverAndDroppedAtTheEndOfTheStep) {
    GameState gs = fixture();
    // Test Locate selecting only Side B's home objective, already tagged: nothing to select at the start of the battle.
    replace_rule(gs, kLocate, R"({"name": "x", "side": "B", "blocks": [], "rules": [{"when": "start_of_the_battle",
        "select": [{"set": "objectives", "index": 2, "not_tag": {"name": "t"}}], "tag": "t"}]})");
    (void)add_tag(gs, MissionTag{"t", objective_subject(kBHome), Side::B, TagLifetime::Battle, 0, std::nullopt});
    (void)start_game(gs);
    for (int guard = 0; guard < 64 && gs.pending && std::holds_alternative<decision::DeployUnits>(gs.pending->kind);
         ++guard) {
        (void)apply_action(gs, gs.pending->side, legal_actions(gs, gs.pending->side).front());
    }
    (void)skip_scout_moves(gs);
    // The battle round started without a decision; Side A's Test Punishment is the first owed.
    const auto* d = selection_pending(gs);
    ASSERT_NE(d, nullptr);
    EXPECT_EQ(d->card, kPunishment);
    ASSERT_EQ(gs.mission->selections_due.size(), 1u);
    EXPECT_EQ(gs.mission->selections_due[0].card, kPunishment);
}

// ==== D124_Replay: tests/replays/m122_card_rules.json ====

namespace {

std::filesystem::path m122_path() { return repo_root() / "tests/replays/m122_card_rules.json"; }

// The start of the battle (Side B's Test Locate selection waiting), seed 122.
GameState m122_initial() {
    GameState gs = start_of_battle();
    gs.dice = DiceState{122, 0};
    return gs;
}

// Neutral answers (every roll made, every window declined, each selection the first listed) to Side A's Movement phase
// of battle round 2: Test Locate's markers, Test Punishment's selections in battle rounds 1 and 2.
Match m122_match() {
    Match match(m122_initial(), RollMode::Paced);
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

Replay m122_replay(const Match& match) {
    return match.to_replay(
        "M122 (D-124): the cards' rules beyond scoring on tests/data/scenarios/m122_card_rules_44x60.json (seed 122, "
        "state form from the start of the battle): Side B's Test Locate places its operation markers in five of the six "
        "areas not within its deployment zone, Side A's Test Punishment condemns enemy units at the start of its turns 1 and 2 "
        "(the first ones' tags ending first). Every answer is neutral, to Side A's battle round 2 Movement phase.");
}

}  // namespace

TEST(D124_Replay, TheM122ReplayMakesTheCardSelections) {
    const Replay saved = load_replay(m122_path());
    EXPECT_EQ(saved.format, kReplayFormatLastCoreStratagems);  // format 7 (8 since M126, D-128)
    const ReplayResult r = run_replay(saved, repo_root());
    ASSERT_TRUE(r.ok()) << *r.failed_step << ": " << r.reasons.front();
    EXPECT_EQ(replay_expectation(r.final_state), saved.expect);
    const auto sel = events_of<event::CardItemsSelected>(r.events);
    ASSERT_EQ(sel.size(), 3u);
    EXPECT_EQ(sel[0].card, kLocate);
    EXPECT_EQ(sel[1].card, kPunishment);
    EXPECT_EQ(sel[2].card, kPunishment);
    EXPECT_EQ(r.final_state.mission->state->markers.size(), 5u);
    const Match match = m122_match();
    EXPECT_EQ(match.steps(), saved.steps);
    EXPECT_EQ(match.state(), r.final_state);
}

// Writes tests/replays/m122_card_rules.json. Run on purpose only:
//   wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D124_Replay.DISABLED_RegenerateM122Replay
TEST(D124_Replay, DISABLED_RegenerateM122Replay) {
    const Match match = m122_match();
    const Replay replay = m122_replay(match);
    const ReplayResult r = run_replay(replay, repo_root());
    ASSERT_TRUE(r.ok()) << *r.failed_step << ": " << r.reasons.front();
    for (const event::CardItemsSelected& e : events_of<event::CardItemsSelected>(r.events)) {
        std::printf("  %s: %zu items\n", e.card_name.c_str(), e.items.size());
    }
    std::printf("steps %zu\n", replay.steps.size());
    save_replay(replay, m122_path());
}
