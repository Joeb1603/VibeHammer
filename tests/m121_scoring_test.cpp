// M121 (D-123): the scoring language. A mission card is data (core/state/scoring.hpp): blocks of rows, each block
// scored in some battle rounds at a trigger (07.02's End of Turn step, 08.05's end of the Command phase, 07.03's end of
// the battle round, the end of the battle; D-084's start of the Command phase, 08.01), each row a count from a fixed
// vocabulary with a test, its VP and how it combines with the rows above (the Tournament Companion's "cumulative",
// "or" and "up to"); the caps per source of VP. D-084's house mission is one such card per side (house_scoring_card).
// The fixture is M120's (Hammer and Anvil, Side B the Attacker in the north, typed objectives as terrain areas, mission
// state, the twelve card actions) with the mission in tests/data/missions/m121_cards.json (two test cards).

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
#include "core/engine/engine.hpp"
#include "core/engine/mission_state.hpp"
#include "core/engine/replay.hpp"
#include "core/model/keywords.hpp"
#include "core/rules/scoring.hpp"
#include "core/serialization/engine_json.hpp"
#include "core/serialization/json.hpp"
#include "core/state/battlefield_roles.hpp"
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

constexpr const char* kFixture = "tests/data/scenarios/m121_scoring_44x60.json";

// The fixture's objectives and terrain areas (file order).
constexpr std::uint32_t kCentre = 0;    // central objective at (22", 30"), 12" across; terrain area 0
constexpr std::uint32_t kAHome = 1;     // Side A's home objective at (22", 6"); terrain area 1
constexpr std::uint32_t kBHome = 2;     // Side B's home objective at (22", 54"); terrain area 2
constexpr std::uint32_t kSwRuin = 3;    // terrain area 3: 4"-14" x 18"-24", in Side A's territory
constexpr std::uint32_t kNeRuin = 4;    // terrain area 4: 30"-40" x 36"-42", in Side B's territory

GameState fixture() { return load_scenario(repo_root() / kFixture, repo_root()); }

UnitId unit_named(const GameState& gs, Side side, const std::string& name, int nth = 0) {
    for (const Unit& u : gs.units) {
        if (u.side == side && u.name == name && nth-- == 0) return u.id;
    }
    ADD_FAILURE() << "no unit " << name;
    return UnitId{0};
}

// Sets every unit up at the engine's proposal, skips the scout moves, and plays neutral answers to `side`'s Shoot step
// in battle round 1.
GameState shoot_step(Side side = Side::A) {
    GameState gs = fixture();
    (void)start_game(gs);
    for (int guard = 0; guard < 64 && gs.pending && std::holds_alternative<decision::DeployUnits>(gs.pending->kind);
         ++guard) {
        (void)apply_action(gs, gs.pending->side, legal_actions(gs, gs.pending->side).front());
    }
    (void)skip_scout_moves(gs);
    wh40k::test::play_neutral_until(gs, [side](const GameState& g) {
        return g.flow.stage == Stage::Shoot && turn_side(g) == side;
    });
    EXPECT_EQ(gs.flow.stage, Stage::Shoot);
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

void control(GameState& gs, std::uint32_t objective, std::optional<Side> side) {
    gs.mission->objectives[objective].controller = side;
}

void control_none(GameState& gs) {
    for (ObjectiveArea& o : gs.mission->objectives) o.controller.reset();
}

// A count from its JSON (as a card file writes it).
ScoringCount parse_count(const std::string& count_json) {
    const Json card = Json::parse(R"({"name": "t", "side": "A", "blocks": [{"when": "end_of_your_turn", "rows": [{"vp": 1,
        "count": )" + count_json + "}]}]}");
    return card.get<ScoringCard>().blocks.at(0).rows.at(0).test.count;
}

std::vector<std::uint32_t> items(const GameState& gs, Side side, const std::string& count_json,
                                 const std::vector<std::uint32_t>& those = {}) {
    return count_items(gs, side, parse_count(count_json), those);
}

std::size_t n(const GameState& gs, Side side, const std::string& count_json,
              const std::vector<std::uint32_t>& those = {}) {
    return items(gs, side, count_json, those).size();
}

ScoringBlock parse_block(const std::string& block_json) {
    const Json card = Json::parse(R"({"name": "t", "side": "A", "blocks": [)" + block_json + "]}");
    return card.get<ScoringCard>().blocks.at(0);
}

// The VP of each row of the block, scored now for `side`.
std::vector<int> row_vp(const GameState& gs, Side side, const std::string& block_json) {
    std::vector<int> out;
    for (const RowOutcome& r : evaluate_block(gs, side, parse_block(block_json))) out.push_back(r.vp);
    return out;
}

MissionState& ms(GameState& gs) { return *gs.mission->state; }

std::size_t action_index(const GameState& gs, const std::string& name) {
    for (std::size_t i = 0; i < gs.actions.size(); ++i) {
        if (gs.actions[i].name == name) return i;
    }
    ADD_FAILURE() << "no action " << name;
    return 0;
}

// Neutral answers to the end of the current turn (the next turn's first decision); the events on the way.
std::vector<GameEvent> to_next_turn(GameState& gs) {
    std::vector<GameEvent> all;
    const int turn = battle_turn(gs);
    for (int guard = 0; guard < 400 && gs.pending && battle_turn(gs) == turn; ++guard) {
        auto e = apply_action(gs, decider(gs), neutral_action(gs));
        all.insert(all.end(), e.begin(), e.end());
    }
    return all;
}

std::vector<event::MissionVpScored> scored(const std::vector<GameEvent>& events) {
    return events_of<event::MissionVpScored>(events);
}

// Neutral answers until battle turn `turn` has started (or the battle ends); the events on the way.
std::vector<GameEvent> play_to_battle_turn(GameState& gs, int turn) {
    std::vector<GameEvent> all;
    for (int guard = 0; guard < 4000 && gs.pending && battle_turn(gs) < turn; ++guard) {
        auto e = apply_action(gs, decider(gs), neutral_action(gs));
        all.insert(all.end(), e.begin(), e.end());
    }
    return all;
}

// The events of `side`'s turn in battle round `round`: from its TurnStarted to its TurnEnded.
std::vector<GameEvent> turn_events(const std::vector<GameEvent>& events, int round, Side side) {
    std::vector<GameEvent> out;
    bool in_turn = false;
    for (const GameEvent& e : events) {
        if (const auto* t = std::get_if<event::TurnStarted>(&e); t && t->round == round && t->side == side) in_turn = true;
        if (in_turn) out.push_back(e);
        if (const auto* t = std::get_if<event::TurnEnded>(&e); t && t->round == round && t->side == side) break;
    }
    return out;
}

// A turn's events up to its Command phase's PhaseEnded, and the rest.
std::pair<std::vector<GameEvent>, std::vector<GameEvent>> split_at_command_phase_end(const std::vector<GameEvent>& turn,
                                                                                     Side side) {
    for (std::size_t i = 0; i < turn.size(); ++i) {
        if (const auto* p = std::get_if<event::PhaseEnded>(&turn[i]); p && p->phase == Phase::Command && p->side == side) {
            return {std::vector<GameEvent>(turn.begin(), turn.begin() + static_cast<std::ptrdiff_t>(i) + 1),
                    std::vector<GameEvent>(turn.begin() + static_cast<std::ptrdiff_t>(i) + 1, turn.end())};
        }
    }
    ADD_FAILURE() << "no end of the Command phase";
    return {};
}

}  // namespace

// ==== The language's data ====

TEST(D123_Json, TheFixtureMissionFileHoldsTwoCardsAndTheCaps) {
    const GameState gs = fixture();
    ASSERT_TRUE(gs.mission);
    ASSERT_EQ(gs.mission->cards.size(), 2u);
    EXPECT_EQ(gs.mission->cards[0].name, "Test Dominance");
    EXPECT_EQ(gs.mission->cards[0].side, Side::A);
    EXPECT_EQ(gs.mission->cards[1].side, Side::B);
    EXPECT_EQ(gs.mission->cards[0].blocks.size(), 3u);
    EXPECT_EQ(gs.mission->cards[0].blocks[1].trigger, ScoringTrigger::EndOfYourCommandPhase);
    EXPECT_TRUE(gs.mission->cards[0].blocks[1].last_round_at_end_of_your_turn);
    EXPECT_EQ(gs.mission->cards[0].blocks[1].rows[1].link, RowLink::Cumulative);
    EXPECT_EQ(gs.mission->vp_caps.primary.battle, std::optional<int>{45});
    EXPECT_EQ(gs.mission->vp_caps.primary.round, std::optional<int>{15});
}

TEST(D123_Json, EveryFieldRoundTripsAndOnlyWhatDiffersIsWritten) {
    const char* text = R"({"name": "Everything", "side": "B", "kind": "secondary", "cap": 20, "blocks": [
        {"first_round": 2, "last_round": 4, "when": "end_of_your_command_phase", "last_round_at_end_of_your_turn": true,
         "cap": 5, "rows": [
           {"vp": 3, "per": true, "count": {"set": "objectives", "controlled_by": "you", "kind": "central",
             "home": "not_yours", "territory": "opponent", "no_mans_land": true, "not_controlled_at_turn_start": true,
             "tag": {"name": "consecrated", "by": "any", "this_turn": true}, "with_markers": "opponent"}},
           {"link": "cumulative", "vp": 2, "count": {"set": "objectives", "of_those": true, "index": 1},
             "exactly": 1, "if": [{"count": {"set": "units", "side": "opponent", "wholly_within": "your_territory"},
             "at_most": 0}]},
           {"link": "or", "vp": 4, "count": {"set": "units", "side": "you", "not_aircraft_or_battle_shocked": true,
             "within": "no_mans_land", "not_within": "your_deployment_zone", "within_centre_in": 3,
             "not_within_centre_in": 6, "within_range": {"kind": "expansion"}, "not_within_range": {"with_markers": "any"},
             "tag": {"name": "beacon"}}, "at_least": 2},
           {"vp": 1, "count": {"set": "terrain_areas", "tag": {"name": "trapped"}, "is_objective": true}},
           {"vp": 1, "count": {"set": "destroyed_units", "side": "opponent", "previous_turn": true,
             "by_unit_within_range": {}, "started_within_range": {"kind": "central"},
             "started_within_area": {"tag": {"name": "trapped"}}, "starting_strength_at_least": 13,
             "tag": {"name": "condemned"}}, "more_than": {"set": "destroyed_units", "side": "you"}},
           {"vp": 1, "count": {"set": "left_battlefield", "side": "opponent", "tag": {"name": "condemned"}}},
           {"vp": 7, "per": true, "count": {"set": "completed_actions", "side": "you", "action": "Sabotage"}},
           {"vp": 1, "count": {"set": "destroyed_models", "side": "opponent", "character": true, "wounds_at_least": 4}},
           {"vp": 1, "count": {"set": "operation_markers", "owner": "you", "within_range": {"home": "opponents"}}},
           {"vp": 1, "count": {"set": "table_quarters", "side": "you", "not_aircraft_or_battle_shocked": true,
             "not_within_centre_in": 6}, "at_least": 3}]},
        {"when": "end_of_battle", "rows": [{"vp": 5, "count": {"set": "operation_markers", "owner": "opponent"},
          "exactly": 1, "if": [{"count": {"set": "units", "side": "you", "within_area_of_those_markers": true}}]}]}],
        "vp_by_round": [0, 3, 0, 0, 0]})";
    const ScoringCard card = Json::parse(text).get<ScoringCard>();
    EXPECT_EQ(card.kind, CardKind::Secondary);
    EXPECT_EQ(card.blocks[0].rows[1].test.at_least, std::optional<int>{1});  // "exactly"
    EXPECT_EQ(card.blocks[0].rows[1].test.at_most, std::optional<int>{1});
    EXPECT_EQ(card.blocks[0].rows[8].test.count.marker_within_range->home, HomeFilter::Opponents);
    EXPECT_FALSE(card.blocks[0].rows[8].test.count.within_range);
    EXPECT_EQ(card.blocks[0].rows[4].test.count.unit_tag.name, "condemned");
    const Json written = card;
    EXPECT_EQ(written.get<ScoringCard>(), card);
    // Defaults are not written: a plain block has no rounds, cap or flags; a plain row no link or thresholds.
    const ScoringCard plain = Json::parse(R"({"name": "p", "side": "A", "blocks": [{"when": "end_of_your_turn",
        "rows": [{"vp": 2, "count": {"set": "objectives", "controlled_by": "you"}}]}]})").get<ScoringCard>();
    const Json pj = plain;
    EXPECT_EQ(pj.dump(), R"({"blocks":[{"rows":[{"count":{"controlled_by":"you","set":"objectives"},"vp":2}],)"
                         R"("when":"end_of_your_turn"}],"name":"p","side":"A"})");
}

TEST(D123_Json, CardsAreReadStrictly) {
    const auto refuses = [](const std::string& text, const std::string& part) {
        try {
            (void)Json::parse(text).get<ScoringCard>();
        } catch (const DataError& e) {
            EXPECT_NE(std::string(e.what()).find(part), std::string::npos) << e.what();
            EXPECT_NE(std::string(e.what()).find("D-123"), std::string::npos) << e.what();
            return;
        }
        ADD_FAILURE() << "accepted: " << text;
    };
    const std::string head = R"({"name": "c", "side": "A", "blocks": [{"when": "end_of_your_turn", "rows": [)";
    refuses(head + R"({"vp": 1, "count": {"set": "objectives", "side": "you"}}]}]})", "unknown key \"side\"");
    refuses(head + R"({"vp": 1, "count": {"set": "units", "controlled_by": "you"}}]}]})", "unknown key");
    refuses(head + R"({"vp": 1, "count": {"set": "planets"}}]}]})", "unknown set");
    refuses(head + R"({"vp": 1, "colour": 2, "count": {"set": "objectives"}}]}]})", "unknown key \"colour\"");
    refuses(head + R"({"count": {"set": "objectives"}}]}]})", "has its VP");
    refuses(head + R"({"vp": 1, "count": {"set": "objectives"}, "exactly": 1, "at_least": 1}]}]})", "exactly");
    refuses(R"({"name": "c", "side": "A", "blocks": [{"rows": []}]})", "says when");
    refuses(R"({"name": "c", "side": "C", "blocks": []})", "names its player's side");
    refuses(R"({"name": "c", "side": "A", "blocks": [{"when": "teatime", "rows": []}]})", "unknown trigger");
    refuses(head + R"({"vp": 1, "count": {"set": "objectives", "tag": {"by": "you"}}}]}]})", "a tag has a name");
}

TEST(D123_Json, AStateWithoutCardsWritesNoKeyAndAStateWithThemRoundTrips) {
    GameState gs = shoot_step();
    gs.mission->cards[0].vp_by_round = {2, 0, 0, 0, 0};
    const Json j = gs;
    EXPECT_TRUE(j.at("mission").contains("cards"));
    EXPECT_TRUE(j.at("mission").contains("vp_caps"));
    EXPECT_EQ(j.get<GameState>(), gs);
    gs.mission->cards.clear();
    gs.mission->vp_caps = VpCaps{};
    const Json k = gs;
    EXPECT_FALSE(k.at("mission").contains("cards"));
    EXPECT_FALSE(k.at("mission").contains("vp_caps"));
    // The tally's card VP: written only when one side has some.
    VpTally t;
    t.objectives = {1, 2};
    t.kills = {3, 4};
    t.total = {4, 6};
    const Json tj = t;
    EXPECT_FALSE(tj.contains("cards"));
    t.cards = {5, 0};
    t.total = {9, 6};
    EXPECT_EQ(Json(t).get<VpTally>(), t);
    Json bad = Json(t);
    bad["total"] = std::array<int, 2>{4, 6};
    EXPECT_THROW((void)bad.get<VpTally>(), DataError);
}

TEST(D123_Data, CardsTheGameCannotScoreAreRefused) {
    const auto refused = [](GameState gs, const std::string& card, const std::string& part) {
        gs.mission->cards = {Json::parse(card).get<ScoringCard>()};
        try {
            check_scoring_data(gs, "test");
        } catch (const DataError& e) {
            EXPECT_NE(std::string(e.what()).find(part), std::string::npos) << e.what();
            return;
        }
        ADD_FAILURE() << "accepted: " << card;
    };
    const GameState gs = fixture();
    EXPECT_NO_THROW(check_scoring_data(gs, "test"));
    const std::string head = R"({"name": "c", "side": "A", "blocks": [{"when": "end_of_your_turn", "rows": [)";
    const std::string tail = "]}]}";
    refused(gs, head + R"({"link": "or", "vp": 1, "count": {"set": "objectives"}})" + tail, "first row");
    refused(gs, head + R"({"vp": 1, "count": {"set": "objectives", "of_those": true}})" + tail, "\"those\"");
    refused(gs, head + R"({"vp": 1, "count": {"set": "objectives"}}, {"link": "cumulative", "vp": 1,
        "count": {"set": "units", "of_those": true}})" + tail, "\"those\" units");
    refused(gs, head + R"({"vp": 1, "count": {"set": "objectives", "index": 9}})" + tail, "objective 9");
    refused(gs, head + R"({"vp": 1, "count": {"set": "completed_actions", "action": "Dance"}})" + tail, "no action");
    refused(gs, head + R"({"vp": 1, "per": true, "at_least": 2, "count": {"set": "objectives"}})" + tail, "\"per\"");
    refused(gs, head + R"({"vp": 1001, "count": {"set": "objectives"}})" + tail, "VP must be");
    refused(gs, head + R"({"vp": 1, "at_least": -1, "count": {"set": "objectives"}})" + tail, "negative");
    refused(gs, head + R"({"vp": 1, "count": {"set": "units", "within_centre_in": 120}})" + tail, "centre");
    refused(gs, head + R"({"vp": 1, "count": {"set": "units", "within_area_of_those_markers": true}})" + tail,
            "markers follow");
    refused(gs, R"({"name": "c", "side": "A", "blocks": [{"first_round": 6, "when": "end_of_your_turn", "rows": [
        {"vp": 1, "count": {"set": "objectives"}}]}]})", "first round 6");
    refused(gs, R"({"name": "c", "side": "A", "blocks": [{"first_round": 3, "last_round": 2, "when": "end_of_your_turn",
        "rows": [{"vp": 1, "count": {"set": "objectives"}}]}]})", "last round 2");
    refused(gs, R"({"name": "c", "side": "A", "blocks": [{"first_round": 2, "when": "end_of_battle", "rows": [
        {"vp": 1, "count": {"set": "objectives"}}]}]})", "end-of-battle block");
    refused(gs, R"({"name": "c", "side": "A", "blocks": [{"when": "end_of_your_turn", "last_round_at_end_of_your_turn":
        true, "rows": [{"vp": 1, "count": {"set": "objectives"}}]}]})", "only an end-of-your-Command-phase block");
    refused(gs, R"({"name": "c", "side": "A", "blocks": [{"when": "end_of_your_turn", "rows": []}]})", "has rows");
    refused(gs, R"({"name": "c", "side": "A", "vp_by_round": [1, 2], "blocks": [{"when": "end_of_your_turn",
        "rows": [{"vp": 1, "count": {"set": "objectives"}}]}]})", "one per battle round");
    // What a card reads must exist: mission state, a deployment map for territories, terrain for terrain areas.
    GameState no_state = gs;
    no_state.mission->state.reset();
    refused(no_state, head + R"({"vp": 1, "count": {"set": "destroyed_units", "side": "opponent"}})" + tail,
            "mission state");
    refused(no_state, head + R"({"vp": 1, "count": {"set": "objectives", "tag": {"name": "x"}}})" + tail,
            "mission state");
    GameState no_map = gs;
    no_map.deployment_map.reset();
    no_map.attacker.reset();
    refused(no_map, head + R"({"vp": 1, "count": {"set": "objectives", "territory": "you"}})" + tail, "deployment map");
    GameState no_terrain = gs;
    no_terrain.terrain.clear();
    refused(no_terrain, head + R"({"vp": 1, "count": {"set": "terrain_areas"}})" + tail, "terrain areas");
    // The caps are bounded too.
    GameState caps = gs;
    caps.mission->vp_caps.primary.round = -1;
    EXPECT_THROW(check_scoring_data(caps, "test"), DataError);
}

// ==== The vocabulary: objectives ====

TEST(D123_Objectives, ControlKindHomeAndTheMoreThanTest) {
    GameState gs = shoot_step();
    control_none(gs);
    control(gs, kCentre, Side::A);
    control(gs, kAHome, Side::A);
    control(gs, kBHome, Side::B);
    EXPECT_EQ(items(gs, Side::A, R"({"set": "objectives", "controlled_by": "you"})"),
              (std::vector<std::uint32_t>{kCentre, kAHome}));
    EXPECT_EQ(n(gs, Side::A, R"({"set": "objectives", "controlled_by": "opponent"})"), 1u);
    EXPECT_EQ(n(gs, Side::B, R"({"set": "objectives", "controlled_by": "you"})"), 1u);
    EXPECT_EQ(n(gs, Side::A, R"({"set": "objectives"})"), 3u);
    EXPECT_EQ(items(gs, Side::A, R"({"set": "objectives", "kind": "central"})"), std::vector<std::uint32_t>{kCentre});
    EXPECT_EQ(items(gs, Side::A, R"({"set": "objectives", "home": "yours"})"), std::vector<std::uint32_t>{kAHome});
    EXPECT_EQ(items(gs, Side::B, R"({"set": "objectives", "home": "yours"})"), std::vector<std::uint32_t>{kBHome});
    EXPECT_EQ(items(gs, Side::A, R"({"set": "objectives", "home": "opponents"})"), std::vector<std::uint32_t>{kBHome});
    EXPECT_EQ(items(gs, Side::A, R"({"set": "objectives", "home": "not_yours"})"),
              (std::vector<std::uint32_t>{kCentre, kBHome}));
    EXPECT_EQ(items(gs, Side::A, R"({"set": "objectives", "home": "not_home"})"), std::vector<std::uint32_t>{kCentre});
    // Battlefield Dominance: "You control more objectives than your opponent."
    const std::string more = R"({"when": "end_of_your_turn", "rows": [{"vp": 2, "count": {"set": "objectives",
        "controlled_by": "you"}, "more_than": {"set": "objectives", "controlled_by": "opponent"}}]})";
    EXPECT_EQ(row_vp(gs, Side::A, more), std::vector<int>{2});
    EXPECT_EQ(row_vp(gs, Side::B, more), std::vector<int>{0});
    control(gs, kCentre, Side::B);
    EXPECT_EQ(row_vp(gs, Side::A, more), std::vector<int>{0});  // 1 against 2
    EXPECT_EQ(row_vp(gs, Side::B, more), std::vector<int>{2});
    control(gs, kCentre, std::nullopt);
    EXPECT_EQ(row_vp(gs, Side::A, more), std::vector<int>{0});  // equal is not more
}

TEST(D123_Objectives, TerritoryNoMansLandAndControlAtTheStartOfTheTurn) {
    GameState gs = shoot_step();
    // Hammer and Anvil: the territory line at y = 30"; Side A (the Defender) south. The Centre straddles the line.
    EXPECT_EQ(items(gs, Side::A, R"({"set": "objectives", "territory": "you"})"),
              (std::vector<std::uint32_t>{kCentre, kAHome}));
    EXPECT_EQ(items(gs, Side::A, R"({"set": "objectives", "territory": "opponent"})"),
              (std::vector<std::uint32_t>{kCentre, kBHome}));
    EXPECT_EQ(items(gs, Side::A, R"({"set": "objectives", "no_mans_land": true})"), std::vector<std::uint32_t>{kCentre});
    // "that you did not control at the start of the turn" (the history's control at the start of this turn).
    control_none(gs);
    control(gs, kCentre, Side::A);
    control(gs, kBHome, Side::A);
    ms(gs).history.start.control = {Side::A, std::nullopt, Side::B};
    EXPECT_EQ(items(gs, Side::A, R"({"set": "objectives", "controlled_by": "you", "not_controlled_at_turn_start": true})"),
              std::vector<std::uint32_t>{kBHome});
}

TEST(D123_Objectives, TagsByWhomAndThisTurnAndOperationMarkersWithinRange) {
    GameState gs = shoot_step();
    add_tag(gs, MissionTag{"consecrated", objective_subject(kCentre), Side::A, TagLifetime::Battle, 0, std::nullopt});
    add_tag(gs, MissionTag{"consecrated", objective_subject(kBHome), Side::B, TagLifetime::Battle, 0, std::nullopt});
    EXPECT_EQ(items(gs, Side::A, R"({"set": "objectives", "tag": {"name": "consecrated"}})"),
              std::vector<std::uint32_t>{kCentre});
    EXPECT_EQ(items(gs, Side::A, R"({"set": "objectives", "tag": {"name": "consecrated", "by": "opponent"}})"),
              std::vector<std::uint32_t>{kBHome});
    EXPECT_EQ(n(gs, Side::A, R"({"set": "objectives", "tag": {"name": "consecrated", "by": "any"}})"), 2u);
    EXPECT_EQ(n(gs, Side::A, R"({"set": "objectives", "tag": {"name": "consecrated", "this_turn": true}})"), 1u);
    ms(gs).tags[0].turn = battle_turn(gs) - 1;  // made in an earlier turn
    EXPECT_EQ(n(gs, Side::A, R"({"set": "objectives", "tag": {"name": "consecrated", "this_turn": true}})"), 0u);
    // Markers within range of an objective: on it, or on the terrain area that is it (D-121).
    place_operation_marker(gs, Side::B, area_subject(kCentre));
    EXPECT_EQ(items(gs, Side::A, R"({"set": "objectives", "with_markers": "opponent"})"),
              std::vector<std::uint32_t>{kCentre});
    EXPECT_EQ(n(gs, Side::A, R"({"set": "objectives", "with_markers": "you"})"), 0u);
    EXPECT_EQ(n(gs, Side::A, R"({"set": "objectives", "with_markers": "any"})"), 1u);
}

// ==== Terrain areas, markers ====

TEST(D123_Areas, TaggedAreasAndAreasThatAreObjectives) {
    GameState gs = shoot_step();
    add_tag(gs, MissionTag{"trapped", area_subject(kNeRuin), Side::A, TagLifetime::Battle, battle_turn(gs), std::nullopt});
    add_tag(gs, MissionTag{"trapped", area_subject(kCentre), Side::A, TagLifetime::Battle, battle_turn(gs), std::nullopt});
    // Death Trap: "For each terrain area trapped this turn" (2 each), "For each of those that is an objective" (+3).
    const std::string block = R"({"when": "end_of_your_turn", "rows": [
        {"vp": 2, "per": true, "count": {"set": "terrain_areas", "tag": {"name": "trapped", "this_turn": true}}},
        {"link": "cumulative", "vp": 3, "per": true, "count": {"set": "terrain_areas", "of_those": true,
          "is_objective": true}}]})";
    EXPECT_EQ(row_vp(gs, Side::A, block), (std::vector<int>{4, 3}));
    EXPECT_EQ(row_vp(gs, Side::B, block), (std::vector<int>{0, 0}));  // B trapped none: the cumulative row needs it
}

TEST(D123_Markers, OwnerObjectivesAndThoseObjectivesAndTheTerrainAreaOfThoseMarkers) {
    GameState gs = shoot_step();
    place_operation_marker(gs, Side::A, objective_subject(kCentre));
    place_operation_marker(gs, Side::A, area_subject(kBHome));
    place_operation_marker(gs, Side::B, area_subject(kNeRuin));
    EXPECT_EQ(n(gs, Side::A, R"({"set": "operation_markers", "owner": "you"})"), 2u);
    EXPECT_EQ(n(gs, Side::A, R"({"set": "operation_markers", "owner": "opponent"})"), 1u);
    EXPECT_EQ(n(gs, Side::A, R"({"set": "operation_markers"})"), 3u);
    // Gather Intel: "One of your operation markers is within range of your opponent's home objective."
    EXPECT_EQ(items(gs, Side::A, R"({"set": "operation_markers", "owner": "you", "within_range": {"home": "opponents"}})"),
              std::vector<std::uint32_t>{1});
    // Vital Link: "For each of your operation markers within range of one of those objectives" (the row above's).
    EXPECT_EQ(items(gs, Side::A, R"({"set": "operation_markers", "owner": "you", "within_range_of_those": true})",
                    {kCentre}),
              std::vector<std::uint32_t>{0});
    // Extract Relic / Locate and Deny: only one of the opponent's markers, your units within its terrain area, no enemy.
    const std::string only_one = R"({"when": "end_of_your_turn", "rows": [{"vp": 4, "count": {"set":
        "operation_markers", "owner": "opponent"}, "exactly": 1, "if": [
        {"count": {"set": "units", "side": "you", "within_area_of_those_markers": true}},
        {"count": {"set": "units", "side": "opponent", "within_area_of_those_markers": true}, "at_most": 0}]}]})";
    for (const Unit& u : gs.units) {
        if (u.side == Side::B) put(gs, u.id, 22, 54);  // every enemy unit out of the north-east ruin
    }
    EXPECT_EQ(row_vp(gs, Side::A, only_one), std::vector<int>{0});  // no unit of A's in the north-east ruin
    const UnitId lord = unit_named(gs, Side::A, "Chaos Lord");
    put(gs, lord, 33, 38.6f);
    EXPECT_EQ(row_vp(gs, Side::A, only_one), std::vector<int>{4});
    const UnitId tyrant = unit_named(gs, Side::B, "Hive Tyrant");
    put(gs, tyrant, 37, 39.5f);
    EXPECT_EQ(row_vp(gs, Side::A, only_one), std::vector<int>{0});  // an enemy unit within that terrain area
    put(gs, tyrant, 22, 54);
    place_operation_marker(gs, Side::B, objective_subject(kCentre));
    EXPECT_EQ(row_vp(gs, Side::A, only_one), std::vector<int>{0});  // two of the opponent's markers
}

// ==== The turn history ====

TEST(D123_History, UnitsDestroyedByWhomWhereTheyStartedAndTheirStartingStrength) {
    GameState gs = shoot_step();
    const int now = battle_turn(gs);
    const UnitId gaunts = unit_named(gs, Side::B, "Termagants");
    const UnitId tyrant = unit_named(gs, Side::B, "Hive Tyrant");
    const UnitId legion = unit_named(gs, Side::A, "Legionaries");
    ms(gs).history.destroyed_units = {
        DestroyedUnit{gaunts, Side::B, now, legion, {kCentre}, {kCentre}, {kCentre}, 10, true},
        DestroyedUnit{tyrant, Side::B, now, std::nullopt, {}, {}, {kNeRuin}, 1, true},
        DestroyedUnit{legion, Side::A, now - 1, tyrant, {}, {kAHome}, {}, 10, true},
    };
    EXPECT_EQ(n(gs, Side::A, R"({"set": "destroyed_units", "side": "opponent"})"), 2u);
    EXPECT_EQ(n(gs, Side::A, R"({"set": "destroyed_units", "side": "you"})"), 0u);
    EXPECT_EQ(n(gs, Side::A, R"({"set": "destroyed_units", "side": "you", "previous_turn": true})"), 1u);
    // Purge and Secure: "destroyed this turn by a friendly unit that was within range of one or more objectives".
    EXPECT_EQ(items(gs, Side::A, R"({"set": "destroyed_units", "side": "opponent", "by_unit_within_range": {}})"),
              std::vector<std::uint32_t>{gaunts.v});
    // Secure Asset: "that started the turn within range of one or more central objectives".
    EXPECT_EQ(n(gs, Side::A, R"({"set": "destroyed_units", "side": "opponent", "started_within_range":
        {"kind": "central"}})"), 1u);
    EXPECT_EQ(n(gs, Side::A, R"({"set": "destroyed_units", "side": "opponent", "started_within_range":
        {"kind": "home"}})"), 0u);
    // Search and Scour: "started the turn within a terrain area"; Death Trap: "if that terrain area is trapped".
    EXPECT_EQ(n(gs, Side::A, R"({"set": "destroyed_units", "side": "opponent", "started_within_area": {}})"), 2u);
    const std::string trapped = R"({"set": "destroyed_units", "side": "opponent", "started_within_area":
        {"tag": {"name": "trapped"}}})";
    EXPECT_EQ(n(gs, Side::A, trapped), 0u);
    add_tag(gs, MissionTag{"trapped", area_subject(kNeRuin), Side::A, TagLifetime::Battle, now, std::nullopt});
    EXPECT_EQ(items(gs, Side::A, trapped), std::vector<std::uint32_t>{tyrant.v});
    EXPECT_EQ(n(gs, Side::B, trapped), 0u);  // trapped by A's army, not B's
    // A Grievous Blow: "with a starting strength of 13 or more".
    EXPECT_EQ(n(gs, Side::A, R"({"set": "destroyed_units", "side": "opponent", "starting_strength_at_least": 10})"), 1u);
    // Destroyer's Wrath: "More enemy units were destroyed this turn than friendly units in the previous turn."
    const std::string wrath = R"({"when": "end_of_your_turn", "rows": [{"vp": 4, "count": {"set": "destroyed_units",
        "side": "opponent"}, "more_than": {"set": "destroyed_units", "side": "you", "previous_turn": true}}]})";
    EXPECT_EQ(row_vp(gs, Side::A, wrath), std::vector<int>{4});  // 2 against 1
    ms(gs).history.destroyed_units.pop_back();
    ms(gs).history.destroyed_units.pop_back();
    EXPECT_EQ(row_vp(gs, Side::A, wrath), std::vector<int>{4});  // 1 against 0
    ms(gs).history.destroyed_units.pop_back();
    EXPECT_EQ(row_vp(gs, Side::A, wrath), std::vector<int>{0});  // 0 against 0
}

TEST(D123_History, UnitsThatLeftTheBattlefieldModelsDestroyedAndActionsCompleted) {
    GameState gs = shoot_step();
    const int now = battle_turn(gs);
    const UnitId gaunts = unit_named(gs, Side::B, "Termagants");
    const UnitId tyrant = unit_named(gs, Side::B, "Hive Tyrant");
    const UnitId lord = unit_named(gs, Side::A, "Chaos Lord");
    ms(gs).history.left_battlefield = {LeftBattlefield{gaunts, Side::B, now, LeftHow::Destroyed},
                                       LeftBattlefield{tyrant, Side::B, now, LeftHow::Embarked}};
    // Punishment: "One or more condemned enemy units left the battlefield this turn."
    const std::string condemned = R"({"set": "left_battlefield", "side": "opponent", "tag": {"name": "condemned"}})";
    EXPECT_EQ(n(gs, Side::A, condemned), 0u);
    add_tag(gs, MissionTag{"condemned", unit_subject(tyrant), Side::A, TagLifetime::StartOfOwnersNextTurn, now,
                           std::nullopt});
    EXPECT_EQ(items(gs, Side::A, condemned), std::vector<std::uint32_t>{tyrant.v});
    EXPECT_EQ(n(gs, Side::A, R"({"set": "left_battlefield", "side": "opponent"})"), 2u);
    // Assassination, Bring It Down: CHARACTER models destroyed, W of 4 or more, 10 or more.
    ms(gs).history.destroyed_models = {DestroyedModel{tyrant, ModelId{1}, Side::B, now, true, 10},
                                       DestroyedModel{gaunts, ModelId{2}, Side::B, now, false, 1},
                                       DestroyedModel{lord, ModelId{1}, Side::A, now, true, 5}};
    EXPECT_EQ(n(gs, Side::A, R"({"set": "destroyed_models", "side": "opponent"})"), 2u);
    EXPECT_EQ(n(gs, Side::A, R"({"set": "destroyed_models", "side": "opponent", "character": true})"), 1u);
    EXPECT_EQ(n(gs, Side::B, R"({"set": "destroyed_models", "side": "opponent", "character": true,
        "wounds_at_least": 4})"), 1u);
    EXPECT_EQ(n(gs, Side::A, R"({"set": "destroyed_models", "side": "opponent", "wounds_at_least": 11})"), 0u);
    // Gather Intel, Sabotage: "For each friendly unit that completed <the action> this turn."
    ms(gs).history.actions_completed = {CompletedAction{lord, Side::A, action_index(gs, "Sabotage"), now},
                                        CompletedAction{gaunts, Side::B, action_index(gs, "Sabotage"), now}};
    EXPECT_EQ(items(gs, Side::A, R"({"set": "completed_actions", "side": "you", "action": "Sabotage"})"),
              std::vector<std::uint32_t>{lord.v});
    EXPECT_EQ(n(gs, Side::A, R"({"set": "completed_actions", "side": "you", "action": "Cleanse"})"), 0u);
    EXPECT_EQ(n(gs, Side::A, R"({"set": "completed_actions", "side": "you", "action": "Sabotage",
        "previous_turn": true})"), 0u);
}

// ==== Units on the battlefield ====

TEST(D123_Units, RegionsTheCentreObjectivesAndExclusions) {
    GameState gs = shoot_step();
    const UnitId lord = unit_named(gs, Side::A, "Chaos Lord");
    const UnitId tyrant = unit_named(gs, Side::B, "Hive Tyrant");
    put(gs, lord, 22, 33);  // in B's territory, No Man's Land, within range of the Centre, within 3" of its centre
    const auto has = [&](Side side, const std::string& count, UnitId id) {
        const std::vector<std::uint32_t> v = items(gs, side, count);
        return std::find(v.begin(), v.end(), id.v) != v.end();
    };
    EXPECT_TRUE(has(Side::A, R"({"set": "units", "side": "you", "wholly_within": "opponents_territory"})", lord));
    EXPECT_FALSE(has(Side::A, R"({"set": "units", "side": "you", "wholly_within": "your_territory"})", lord));
    EXPECT_TRUE(has(Side::A, R"({"set": "units", "side": "you", "wholly_within": "no_mans_land"})", lord));
    EXPECT_TRUE(has(Side::A, R"({"set": "units", "side": "you", "within_centre_in": 3})", lord));
    EXPECT_FALSE(has(Side::A, R"({"set": "units", "side": "you", "not_within_centre_in": 6})", lord));
    EXPECT_TRUE(has(Side::A, R"({"set": "units", "side": "you", "within_range": {"kind": "central"}})", lord));
    EXPECT_FALSE(has(Side::A, R"({"set": "units", "side": "you", "not_within_range": {}})", lord));
    EXPECT_FALSE(has(Side::A, R"({"set": "units", "side": "opponent"})", lord));
    put(gs, lord, 22, 45);  // in B's deployment zone
    EXPECT_TRUE(has(Side::A, R"({"set": "units", "side": "you", "wholly_within": "opponents_deployment_zone"})", lord));
    EXPECT_TRUE(has(Side::A, R"({"set": "units", "side": "you", "within": "opponents_deployment_zone"})", lord));
    EXPECT_TRUE(has(Side::A, R"({"set": "units", "side": "you", "not_within": "your_deployment_zone"})", lord));
    EXPECT_FALSE(has(Side::A, R"({"set": "units", "side": "you", "wholly_within": "no_mans_land"})", lord));
    // Excluding AIRCRAFT and battle-shocked units.
    gs.find_unit(lord)->battle_shocked = true;
    EXPECT_FALSE(has(Side::A, R"({"set": "units", "side": "you", "not_aircraft_or_battle_shocked": true})", lord));
    EXPECT_TRUE(has(Side::A, R"({"set": "units", "side": "you"})", lord));
    // Surveil the Foe: "unless each of those units is within range of one or more objectives that have one or more
    // operation markers within range of them": a surveilled unit not within range of a marked objective scores.
    put(gs, tyrant, 22, 30);
    add_tag(gs, MissionTag{"surveilled", unit_subject(tyrant), Side::A, TagLifetime::EndOfTurn, battle_turn(gs),
                           std::nullopt});
    const std::string surveilled = R"({"set": "units", "side": "opponent", "tag": {"name": "surveilled",
        "this_turn": true}, "not_within_range": {"with_markers": "any"}})";
    EXPECT_EQ(items(gs, Side::A, surveilled), std::vector<std::uint32_t>{tyrant.v});
    place_operation_marker(gs, Side::B, objective_subject(kCentre));
    EXPECT_EQ(n(gs, Side::A, surveilled), 0u);
}

TEST(D123_Units, APresenceInTableQuarters) {
    GameState gs = shoot_step();
    // Move every unit off the board's middle: Side A's units into the two southern quarters only.
    for (Unit& u : gs.units) {
        if (u.side == Side::B) put(gs, u.id, 22, 54);
    }
    const std::string quarters = R"({"set": "table_quarters", "side": "you", "not_within_centre_in": 6})";
    std::size_t before = n(gs, Side::A, quarters);
    EXPECT_LE(before, 2u);
    const UnitId lord = unit_named(gs, Side::A, "Chaos Lord");
    const UnitId havocs = unit_named(gs, Side::A, "Havocs");
    put(gs, lord, 6, 50);     // north-west quarter
    put(gs, havocs, 38, 50);  // north-east quarter
    const std::vector<std::uint32_t> q = items(gs, Side::A, quarters);
    EXPECT_NE(std::find(q.begin(), q.end(), 2u), q.end());
    EXPECT_NE(std::find(q.begin(), q.end(), 3u), q.end());
    // Reconnaissance Sweep: three quarters 3 VP, or four quarters 6 VP.
    const std::string sweep = R"({"when": "end_of_your_turn", "rows": [
        {"vp": 3, "count": )" + quarters + R"(, "at_least": 3},
        {"link": "or", "vp": 6, "count": )" + quarters + R"(, "at_least": 4}]})";
    const std::vector<int> vp = row_vp(gs, Side::A, sweep);
    if (q.size() == 4) {
        EXPECT_EQ(vp, (std::vector<int>{0, 6}));  // only the best of an "or" chain scores
    } else {
        EXPECT_EQ(vp, (std::vector<int>{3, 0}));
    }
    put(gs, lord, 22, 33);  // within 6" of the centre: no presence there
    const std::vector<std::uint32_t> after = items(gs, Side::A, quarters);
    EXPECT_EQ(std::count(after.begin(), after.end(), 2u), 0);
}

// ==== Combining rows ====

TEST(D123_Rows, PerExactlyAtMostOrChainsAndCumulativeRows) {
    GameState gs = shoot_step();
    control_none(gs);
    control(gs, kCentre, Side::A);
    control(gs, kBHome, Side::A);
    // Battlefield Dominance: 3 per objective, and 2 per one of those (excluding your home) if you control your home.
    const std::string dominance = R"({"when": "end_of_your_command_phase", "rows": [
        {"vp": 3, "per": true, "count": {"set": "objectives", "controlled_by": "you"}},
        {"link": "cumulative", "vp": 2, "per": true, "count": {"set": "objectives", "of_those": true, "home": "not_yours"},
          "if": [{"count": {"set": "objectives", "controlled_by": "you", "home": "yours"}}]}]})";
    EXPECT_EQ(row_vp(gs, Side::A, dominance), (std::vector<int>{6, 0}));  // A's home not controlled
    control(gs, kAHome, Side::A);
    EXPECT_EQ(row_vp(gs, Side::A, dominance), (std::vector<int>{9, 4}));
    EXPECT_EQ(row_vp(gs, Side::B, dominance), (std::vector<int>{0, 0}));  // the cumulative row needs the row above
    // Triangulation: one 3, two 6 (or), three or more 10 (or): "One" is exactly one.
    const std::string tri = R"({"when": "end_of_your_turn", "rows": [
        {"vp": 3, "count": {"set": "objectives", "tag": {"name": "triangulated"}}, "exactly": 1},
        {"link": "or", "vp": 6, "count": {"set": "objectives", "tag": {"name": "triangulated"}}, "exactly": 2},
        {"link": "or", "vp": 10, "count": {"set": "objectives", "tag": {"name": "triangulated"}}, "at_least": 3}]})";
    EXPECT_EQ(row_vp(gs, Side::A, tri), (std::vector<int>{0, 0, 0}));
    for (const std::uint32_t o : {kCentre, kAHome, kBHome}) {
        add_tag(gs, MissionTag{"triangulated", objective_subject(o), Side::A, TagLifetime::Battle, 1, std::nullopt});
        const std::vector<int> vp = row_vp(gs, Side::A, tri);
        EXPECT_EQ(std::count_if(vp.begin(), vp.end(), [](int v) { return v > 0; }), 1);
        EXPECT_EQ(*std::max_element(vp.begin(), vp.end()), o == kCentre ? 3 : o == kAHome ? 6 : 10);
    }
    // "or" with equal VP: the first achieved row (Purge and Secure's two 3 VP rows score 3 once).
    const std::string either = R"({"when": "end_of_your_turn", "rows": [
        {"vp": 3, "count": {"set": "objectives", "controlled_by": "you"}},
        {"link": "or", "vp": 3, "count": {"set": "objectives", "kind": "central"}}]})";
    EXPECT_EQ(row_vp(gs, Side::A, either), (std::vector<int>{3, 0}));
    // "at_most 0": none (Surveil the Foe's "None of your opponent's operation markers are on the battlefield").
    const std::string none = R"({"when": "end_of_your_turn", "rows": [{"vp": 5, "count": {"set": "operation_markers",
        "owner": "opponent"}, "at_most": 0}]})";
    EXPECT_EQ(row_vp(gs, Side::A, none), std::vector<int>{5});
    place_operation_marker(gs, Side::B, objective_subject(kCentre));
    EXPECT_EQ(row_vp(gs, Side::A, none), std::vector<int>{0});
    // Vital Link: "One or more of those objectives is a central objective" (cumulative, not per: 4 once).
    const std::string vital = R"({"when": "end_of_your_command_phase", "rows": [
        {"vp": 4, "count": {"set": "objectives", "controlled_by": "you", "home": "not_yours"}},
        {"link": "cumulative", "vp": 4, "count": {"set": "objectives", "of_those": true, "kind": "central"}}]})";
    EXPECT_EQ(row_vp(gs, Side::A, vital), (std::vector<int>{4, 4}));
    control(gs, kCentre, Side::B);
    EXPECT_EQ(row_vp(gs, Side::A, vital), (std::vector<int>{4, 0}));
}

// ==== When blocks are scored ====

TEST(D123_Triggers, EachTriggerAtItsMomentInItsBattleRounds) {
    GameState gs = shoot_step();
    const auto due = [&](const std::string& block, Side side, ScoringMoment moment, Side turn) {
        return block_due(gs, parse_block(block), side, moment, turn);
    };
    const std::string rows = R"(, "rows": [{"vp": 1, "count": {"set": "objectives"}}]})";
    const std::string your_turn = R"({"when": "end_of_your_turn")" + rows;
    gs.flow.battle_round = 1;
    EXPECT_TRUE(due(your_turn, Side::A, ScoringMoment::EndOfTurn, Side::A));
    EXPECT_FALSE(due(your_turn, Side::A, ScoringMoment::EndOfTurn, Side::B));
    EXPECT_FALSE(due(your_turn, Side::A, ScoringMoment::EndOfCommandPhase, Side::A));
    const std::string a_turn = R"({"when": "end_of_a_turn")" + rows;
    EXPECT_TRUE(due(a_turn, Side::A, ScoringMoment::EndOfTurn, Side::B));
    EXPECT_TRUE(due(a_turn, Side::A, ScoringMoment::EndOfTurn, Side::A));
    const std::string opp = R"({"when": "end_of_opponents_turn")" + rows;
    EXPECT_TRUE(due(opp, Side::A, ScoringMoment::EndOfTurn, Side::B));
    EXPECT_FALSE(due(opp, Side::A, ScoringMoment::EndOfTurn, Side::A));
    // Second battle round onwards: not in the first.
    const std::string second = R"({"first_round": 2, "when": "end_of_your_command_phase",
        "last_round_at_end_of_your_turn": true)" + rows;
    EXPECT_FALSE(due(second, Side::A, ScoringMoment::EndOfCommandPhase, Side::A));
    gs.flow.battle_round = 2;
    EXPECT_TRUE(due(second, Side::A, ScoringMoment::EndOfCommandPhase, Side::A));
    EXPECT_FALSE(due(second, Side::A, ScoringMoment::EndOfTurn, Side::A));
    // "(or the end of your turn in the fifth battle round)": instead, in the last battle round.
    gs.flow.battle_round = 5;
    EXPECT_FALSE(due(second, Side::A, ScoringMoment::EndOfCommandPhase, Side::A));
    EXPECT_TRUE(due(second, Side::A, ScoringMoment::EndOfTurn, Side::A));
    // Second to fourth: not in the fifth.
    const std::string to_fourth = R"({"first_round": 2, "last_round": 4, "when": "end_of_your_command_phase")" + rows;
    EXPECT_FALSE(due(to_fourth, Side::A, ScoringMoment::EndOfCommandPhase, Side::A));
    gs.flow.battle_round = 4;
    EXPECT_TRUE(due(to_fourth, Side::A, ScoringMoment::EndOfCommandPhase, Side::A));
    // "End of your opponent's turn or the end of the fifth battle round (whichever comes first)": Side A takes the
    // first turn, so in the last battle round Side B's opponent's turn came before its own; the end of the round.
    const std::string either = R"({"when": "end_of_opponents_turn_or_last_round")" + rows;
    gs.flow.battle_round = 5;
    EXPECT_TRUE(due(either, Side::B, ScoringMoment::EndOfTurn, Side::A));
    EXPECT_TRUE(due(either, Side::B, ScoringMoment::EndOfLastRound, Side::B));
    EXPECT_FALSE(due(either, Side::A, ScoringMoment::EndOfLastRound, Side::B));
    // End of the battle: only then, whatever the round.
    const std::string eob = R"({"when": "end_of_battle")" + rows;
    EXPECT_TRUE(due(eob, Side::A, ScoringMoment::EndOfBattle, Side::B));
    EXPECT_FALSE(due(eob, Side::A, ScoringMoment::EndOfTurn, Side::A));
    EXPECT_FALSE(due(your_turn, Side::A, ScoringMoment::EndOfBattle, Side::A));
    // D-084: the start of your Command phase.
    const std::string house = R"({"when": "start_of_your_command_phase")" + rows;
    EXPECT_TRUE(due(house, Side::A, ScoringMoment::StartOfCommandPhase, Side::A));
    EXPECT_FALSE(due(house, Side::B, ScoringMoment::StartOfCommandPhase, Side::A));
}

// ==== D-084 in the language ====

TEST(D123_House, TheHouseMissionIsACardPerSideBuiltFromItsBlock) {
    const GameState gs = load_scenario(repo_root() / "data/scenarios/incursion_objectives_44x60.json", repo_root());
    ASSERT_TRUE(gs.mission);
    const ScoringCard a = house_scoring_card(*gs.mission, Side::A);
    ASSERT_EQ(a.blocks.size(), 1u);
    EXPECT_EQ(a.blocks[0].trigger, ScoringTrigger::StartOfYourCommandPhase);
    EXPECT_EQ(a.blocks[0].first_round, gs.mission->first_scoring_round);
    ASSERT_EQ(a.blocks[0].rows.size(), gs.mission->objectives.size());
    for (std::size_t i = 0; i < a.blocks[0].rows.size(); ++i) {
        EXPECT_EQ(a.blocks[0].rows[i].vp, gs.mission->objectives[i].vp[side_index(Side::A)]);
        EXPECT_EQ(a.blocks[0].rows[i].test.count.objective.index, std::optional<std::size_t>{i});
    }
    // An objective worth 0 VP to the side has no row.
    Mission m = *gs.mission;
    m.objectives[0].vp = {0, 3};
    EXPECT_EQ(house_scoring_card(m, Side::A).blocks[0].rows.size(), m.objectives.size() - 1);
    EXPECT_EQ(house_scoring_card(m, Side::B).blocks[0].rows.size(), m.objectives.size());
}

TEST(D123_House, TheHouseCardWrittenAsDataScoresAsD084) {
    // The house card written in the language, scored as a mission card, gives each objective's VP exactly as D-084's
    // VictoryPointsScored does at the start of the Command phase.
    GameState gs = shoot_step();
    for (ObjectiveArea& o : gs.mission->objectives) o.vp = {1, 1};
    gs.mission->objectives[kAHome].vp = {4, 8};
    gs.mission->objectives[kBHome].vp = {8, 4};
    control_none(gs);
    control(gs, kCentre, Side::A);
    control(gs, kAHome, Side::A);
    const ScoringCard house = house_scoring_card(*gs.mission, Side::A);
    const std::vector<RowOutcome> rows = evaluate_block(gs, Side::A, house.blocks[0]);
    ASSERT_EQ(rows.size(), 3u);
    EXPECT_EQ(rows[0].vp, 1);  // the Centre
    EXPECT_EQ(rows[1].vp, 4);  // A's home
    EXPECT_EQ(rows[2].vp, 0);  // B's home, not controlled
    const Json written = house;
    EXPECT_EQ(written.get<ScoringCard>(), house);
}

// ==== Scoring in play ====

TEST(D123_Engine, AnEndOfYourTurnBlockScoresAfterEveryOtherRuleOfTheStep) {
    GameState gs = shoot_step();
    const UnitId lord = unit_named(gs, Side::A, "Chaos Lord");
    put(gs, lord, 22, 30);  // the Centre: A controls it at the end of the phase
    const std::vector<GameEvent> events = to_next_turn(gs);
    ASSERT_EQ(gs.mission->objectives[kCentre].controller, std::optional<Side>{Side::A});
    int a = 0;
    int b = 0;
    for (const ObjectiveArea& o : gs.mission->objectives) {
        a += o.controller == Side::A ? 1 : 0;
        b += o.controller == Side::B ? 1 : 0;
    }
    ASSERT_GT(a, b);
    const auto s = scored(events);
    ASSERT_EQ(s.size(), 1u);
    EXPECT_EQ(s[0], (event::MissionVpScored{Side::A, 0, "Test Dominance", 0, 0, a, 2, 0, 2}));
    EXPECT_EQ(gs.mission->cards[0].vp_by_round, (std::vector<int>{2, 0, 0, 0, 0}));
    // After the step's other rules and before TurnEnded.
    std::ptrdiff_t at = -1;
    std::ptrdiff_t ended = -1;
    for (std::size_t i = 0; i < events.size(); ++i) {
        if (std::holds_alternative<event::MissionVpScored>(events[i])) at = static_cast<std::ptrdiff_t>(i);
        if (std::holds_alternative<event::TurnEnded>(events[i]) && ended < 0) ended = static_cast<std::ptrdiff_t>(i);
    }
    EXPECT_LT(at, ended);
    EXPECT_EQ(vp_tally(gs).cards, (std::array<int, 2>{2, 0}));
    EXPECT_EQ(vp_tally(gs).total[0], 2);
}

TEST(D123_Engine, AnEndOfYourCommandPhaseBlockScoresAsThePhaseEnds) {
    GameState gs = shoot_step();
    put(gs, unit_named(gs, Side::A, "Chaos Lord"), 22, 30);
    put(gs, unit_named(gs, Side::A, "Havocs"), 22, 6);  // A's home
    const std::vector<GameEvent> all = play_to_battle_turn(gs, 4);  // to Side B's battle round 2 turn
    const std::vector<GameEvent> turn = turn_events(all, 2, Side::A);
    const auto [command, rest] = split_at_command_phase_end(turn, Side::A);
    const auto s = scored(command);
    ASSERT_GE(s.size(), 1u);
    EXPECT_EQ(s[0].block, 1u);
    EXPECT_EQ(s[0].row, 0u);
    EXPECT_GE(s[0].count, 1);
    EXPECT_EQ(s[0].vp, 3 * s[0].count);
    if (s.size() == 2) {  // the cumulative row: only with A's home controlled, 2 per one of those (excluding it)
        EXPECT_EQ(s[1].row, 1u);
        EXPECT_EQ(s[1].vp, 2 * s[1].count);
        EXPECT_EQ(s[1].count, s[0].count - 1);
    }
    // Block 1 is not scored at the end of the turn (that is only in the last battle round).
    for (const event::MissionVpScored& e : scored(rest)) EXPECT_NE(e.block, 1u);
}

TEST(D123_Engine, InTheLastBattleRoundTheBlockScoresAtTheEndOfYourTurnInstead) {
    GameState gs = shoot_step();
    gs.battle_rounds = 2;
    for (ScoringCard& c : gs.mission->cards) c.vp_by_round.clear();
    put(gs, unit_named(gs, Side::A, "Chaos Lord"), 22, 30);
    put(gs, unit_named(gs, Side::A, "Havocs"), 22, 6);
    const std::vector<GameEvent> all = play_to_battle_turn(gs, 99);  // to the end of the battle
    ASSERT_TRUE(gs.result);
    const std::vector<GameEvent> turn = turn_events(all, 2, Side::A);
    const auto [command, rest] = split_at_command_phase_end(turn, Side::A);
    EXPECT_TRUE(scored(command).empty());  // not at the end of the Command phase in the last battle round
    const auto s = scored(rest);
    EXPECT_TRUE(std::any_of(s.begin(), s.end(), [](const event::MissionVpScored& e) { return e.block == 1; }));
    EXPECT_TRUE(std::any_of(s.begin(), s.end(), [](const event::MissionVpScored& e) { return e.block == 0; }));
}

TEST(D123_Engine, EndOfBattleRowsScoreBeforeTheResultAndTheResultCountsCardVp) {
    GameState gs = shoot_step();
    gs.battle_rounds = 1;
    gs.mission->cards[0].blocks.erase(gs.mission->cards[0].blocks.begin() + 1);  // first_round 2 > 1 round
    for (ScoringCard& c : gs.mission->cards) {
        c.vp_by_round.clear();
        c.blocks.push_back(parse_block(R"({"when": "end_of_battle", "rows": [{"vp": 5, "count": {"set": "objectives",
            "controlled_by": "you"}}]})"));
    }
    put(gs, unit_named(gs, Side::A, "Chaos Lord"), 22, 30);
    put(gs, unit_named(gs, Side::B, "Hive Tyrant"), 22, 54);  // B's home
    const std::vector<GameEvent> events = play_to_battle_turn(gs, 99);
    ASSERT_TRUE(gs.result);
    ASSERT_TRUE(gs.result->vp);
    const auto s = scored(events);
    int eob = 0;
    for (const event::MissionVpScored& e : s) eob += e.block == gs.mission->cards[e.card].blocks.size() - 1 ? e.vp : 0;
    EXPECT_EQ(eob, 10);  // both sides control one or more objectives at the end
    // Scored before the result.
    std::ptrdiff_t last = -1;
    std::ptrdiff_t over = -1;
    for (std::size_t i = 0; i < events.size(); ++i) {
        if (std::holds_alternative<event::MissionVpScored>(events[i])) last = static_cast<std::ptrdiff_t>(i);
        if (std::holds_alternative<event::GameOver>(events[i])) over = static_cast<std::ptrdiff_t>(i);
    }
    EXPECT_LT(last, over);
    EXPECT_EQ(gs.result->vp->cards, vp_tally(gs).cards);
    EXPECT_EQ(gs.result->vp->total[0], gs.result->vp->cards[0]);  // no objective or kill VP in this mission
    EXPECT_NE(gs.result->reason.find("from mission cards"), std::string::npos) << gs.result->reason;
    // The end-of-battle VP count in the last battle round.
    ASSERT_EQ(gs.mission->cards[1].vp_by_round.size(), 1u);
    EXPECT_EQ(gs.mission->cards[1].vp_by_round[0], 5);
}

TEST(D123_Engine, BlockCardAndSourceCapsIgnoreTheVpOverThem) {
    GameState gs = shoot_step();
    put(gs, unit_named(gs, Side::A, "Chaos Lord"), 22, 30);
    put(gs, unit_named(gs, Side::A, "Havocs"), 22, 6);
    // A per row worth 10 a controlled objective, capped at 12 a scoring ("up to 12VP"), the card at 15 over the battle.
    gs.mission->cards[0].blocks = {parse_block(R"({"when": "end_of_your_turn", "cap": 12, "rows": [
        {"vp": 10, "per": true, "count": {"set": "objectives", "controlled_by": "you"}},
        {"vp": 5, "count": {"set": "objectives", "controlled_by": "you"}}]})")};
    gs.mission->cards[0].cap = 15;
    gs.mission->vp_caps.primary.round = 100;
    auto s = scored(to_next_turn(gs));
    ASSERT_EQ(s.size(), 2u);
    const int controlled = s[0].count;
    ASSERT_GE(controlled, 2);
    EXPECT_EQ(s[0].vp, 12);
    EXPECT_EQ(s[0].ignored, 10 * controlled - 12);
    EXPECT_EQ(s[1].vp, 0);  // the block's 12 are used
    EXPECT_EQ(s[1].ignored, 5);
    (void)to_next_turn(gs);
    s = scored(to_next_turn(gs));  // A's turn 2: the card's 15 over the battle leave 3
    int total = 0;
    for (const event::MissionVpScored& e : s) total += e.card == 0 ? e.vp : 0;
    EXPECT_EQ(total, 3);
    EXPECT_EQ(vp_tally(gs).cards[0], 15);
    // The source's per-round cap: 15 primary VP a round (the fixture's caps) across a side's primary cards.
    GameState g2 = shoot_step();
    put(g2, unit_named(g2, Side::A, "Chaos Lord"), 22, 30);
    put(g2, unit_named(g2, Side::A, "Havocs"), 22, 6);
    g2.mission->cards[0].blocks = {parse_block(R"({"when": "end_of_your_turn", "rows": [
        {"vp": 10, "per": true, "count": {"set": "objectives", "controlled_by": "you"}}]})")};
    ScoringCard second = g2.mission->cards[0];
    second.name = "Second";
    g2.mission->cards.push_back(second);
    s = scored(to_next_turn(g2));
    ASSERT_EQ(s.size(), 2u);
    EXPECT_EQ(s[0].vp, 15);
    EXPECT_EQ(s[1].vp, 0);
    EXPECT_EQ(s[1].ignored, 10 * s[1].count);
    // ... and 45 over the battle.
    g2.mission->vp_caps.primary.round.reset();
    g2.mission->cards[0].vp_by_round = {44, 0, 0, 0, 0};
    g2.mission->cards[2].vp_by_round = {0, 0, 0, 0, 0};
    (void)to_next_turn(g2);
    s = scored(to_next_turn(g2));
    total = 0;
    for (const event::MissionVpScored& e : s) total += e.side == Side::A ? e.vp : 0;
    EXPECT_EQ(total, 1);
}

TEST(D123_Engine, BothPlayersConsultTheirMissionTheTurnsPlayerFirst) {
    GameState gs = shoot_step();
    put(gs, unit_named(gs, Side::A, "Chaos Lord"), 22, 30);
    put(gs, unit_named(gs, Side::A, "Havocs"), 22, 6);
    put(gs, unit_named(gs, Side::B, "Hive Tyrant"), 22, 54);
    gs.mission->cards[1].blocks = {parse_block(R"({"when": "end_of_opponents_turn", "rows": [{"vp": 1, "count":
        {"set": "objectives", "controlled_by": "you"}}]})")};
    const auto s = scored(to_next_turn(gs));  // A's turn: A's "end of your turn", then B's "end of your opponent's turn"
    ASSERT_EQ(s.size(), 2u);
    EXPECT_EQ(s[0].side, Side::A);
    EXPECT_EQ(s[1].side, Side::B);
}

TEST(D123_Engine, AMissionWithoutCardsScoresAsBefore) {
    // D-084's objective scenario: the house card's events are D-084's (VictoryPointsScored), and no MissionVpScored.
    GameState gs = load_scenario(repo_root() / "data/scenarios/incursion_objectives_44x60.json", repo_root());
    (void)start_game(gs);
    std::vector<GameEvent> events;
    for (int guard = 0; guard < 3000 && gs.pending && gs.flow.battle_round < 3; ++guard) {
        auto e = apply_action(gs, decider(gs), neutral_action(gs));
        events.insert(events.end(), e.begin(), e.end());
    }
    EXPECT_TRUE(scored(events).empty());
    const auto vp = events_of<event::VictoryPointsScored>(events);
    ASSERT_FALSE(vp.empty());
    for (const event::VictoryPointsScored& v : vp) {
        EXPECT_EQ(v.vp, gs.mission->objectives[v.objective].vp[side_index(v.side)]);
    }
    const Json j = gs;
    EXPECT_FALSE(j.at("mission").contains("cards"));
}

// ==== D123_Replay: tests/replays/m121_scoring.json ====

namespace {

std::filesystem::path m121_path() { return repo_root() / "tests/replays/m121_scoring.json"; }

// Side A's Shoot step on the fixture with the Chaos Lord moved onto the Centre by hand (state form), seed 121.
GameState m121_initial() {
    GameState gs = shoot_step();
    gs.dice = DiceState{121, 0};
    put(gs, unit_named(gs, Side::A, "Chaos Lord"), 22, 30);
    return gs;
}

// Neutral answers (every roll made, every window declined) to Side A's Movement phase of battle round 2: Test Dominance
// scores block 0 at the end of Side A's turn 1, then block 1 as its battle round 2 Command phase ends.
Match m121_match() {
    Match match(m121_initial(), RollMode::Paced);
    for (int guard = 0; guard < 6000; ++guard) {
        const GameState& gs = match.state();
        if (!gs.pending) break;
        if (gs.flow.battle_round == 2 && turn_side(gs) == Side::A && gs.flow.stage == Stage::StartOfMovementPhase) break;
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

Replay m121_replay(const Match& match) {
    return match.to_replay(
        "M121 (D-123): the scoring language on tests/data/scenarios/m121_scoring_44x60.json (seed 121, state form from "
        "Side A's first Shoot step with the Chaos Lord moved onto the Centre): Test Dominance scores 'more objectives "
        "than your opponent' at the end of Side A's turn 1, then 3 VP per objective it controls as its battle round 2 "
        "Command phase ends. Every answer is neutral, to Side A's battle round 2 Movement phase.");
}

}  // namespace

TEST(D123_Replay, TheM121ReplayScoresTheTestCards) {
    const Replay saved = load_replay(m121_path());
    EXPECT_EQ(saved.format, kReplayFormatLastCoreStratagems);  // format 7 (8 since M126, D-128)
    const ReplayResult r = run_replay(saved, repo_root());
    ASSERT_TRUE(r.ok()) << *r.failed_step << ": " << r.reasons.front();
    EXPECT_EQ(replay_expectation(r.final_state), saved.expect);
    const auto s = scored(r.events);
    ASSERT_FALSE(s.empty());
    EXPECT_TRUE(std::any_of(s.begin(), s.end(), [](const event::MissionVpScored& e) { return e.block == 0; }));
    EXPECT_TRUE(std::any_of(s.begin(), s.end(), [](const event::MissionVpScored& e) { return e.block == 1; }));
    ASSERT_TRUE(r.final_state.mission);
    EXPECT_GT(vp_tally(r.final_state).cards[0], 0);
    const Match match = m121_match();
    EXPECT_EQ(match.steps(), saved.steps);
    EXPECT_EQ(match.state(), r.final_state);
}

// Writes tests/replays/m121_scoring.json. Run on purpose only:
//   wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D123_Replay.DISABLED_RegenerateM121Replay
TEST(D123_Replay, DISABLED_RegenerateM121Replay) {
    const Match match = m121_match();
    const Replay replay = m121_replay(match);
    const ReplayResult r = run_replay(replay, repo_root());
    ASSERT_TRUE(r.ok()) << *r.failed_step << ": " << r.reasons.front();
    for (const event::MissionVpScored& e : scored(r.events)) {
        std::printf("  %s block %zu row %zu: %d VP (%d counted)\n", e.card_name.c_str(), e.block, e.row, e.vp, e.count);
    }
    std::printf("steps %zu\n", replay.steps.size());
    save_replay(replay, m121_path());
}
