// M115 (D-117): 17.02 FRAME and 24.35 Super-Heavy Walker.
// - 17.02: a model without a base (BSData's "Hull") plays on its hull's footprint (Base::hull, from the fetch tool's
//   table); every model is measured to and from its footprint and turns about its centre, so a FRAME model is measured
//   to its closest point.
// - 24.35: a Super-Heavy Walker unit's normal, advance or fall-back move passes every model but TITANIC ones and every
//   terrain feature 4" or less in height; before it, the unit can gain MOBILE (GainMobile: through dense features too),
//   and when such a move ends a D6 (RollDice{Mobile}): on a 1 the unit is battle-shocked.
// No datasheet in data/units/ has FRAME, a hull or Super-Heavy Walker, so the fixture (tests/data/scenarios/
// m115_walker_44x30.json) uses a test-only stand-in walker (tests/data/units/m115_stand_in_walker.json, MONSTER FRAME,
// no base, a 120 x 90 mm hull). Units: 1 the walker and 2 Intercessors (Side A); 3 Termagants (Side B). A dense wall 3"
// tall stands at y 12.75"-13.25", x 3"-19", and one 6" tall at the same y, x 25"-41".

#include <gtest/gtest.h>

#include <algorithm>
#include <cctype>
#include <filesystem>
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
#include "core/geometry/oval.hpp"
#include "core/geometry/units.hpp"
#include "core/model/keywords.hpp"
#include "core/rules/super_heavy_walker.hpp"
#include "core/serialization/engine_json.hpp"
#include "core/serialization/json.hpp"
#include "core/state/queries.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using wh40k::test::at;
using wh40k::test::decider;
using wh40k::test::events_of;
using wh40k::test::in;
using wh40k::test::neutral_action;
using wh40k::test::play_neutral_until;
using wh40k::test::rejection;
using wh40k::test::repo_root;
using Json = nlohmann::json;

namespace {

constexpr const char* kFixture = "tests/data/scenarios/m115_walker_44x30.json";
constexpr UnitId kWalker{1};
constexpr UnitId kMarines{2};
constexpr UnitId kGants{3};
constexpr ModelId kWalkerModel{1};

GameState fixture() { return load_scenario(repo_root() / kFixture, repo_root()); }

bool has(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }
bool any_has(const std::vector<std::string>& texts, const std::string& part) {
    return std::any_of(texts.begin(), texts.end(), [&](const std::string& t) { return has(t, part); });
}

void line_up(GameState& gs, UnitId unit, float x0, float y0, float dx, std::size_t per_row, float dy) {
    Unit& u = *gs.find_unit(unit);
    for (std::size_t i = 0; i < u.models.size(); ++i) {
        u.models[i].position = at(x0 + dx * static_cast<float>(i % per_row), y0 + dy * static_cast<float>(i / per_row));
    }
}

// The walker at (x, y) facing 0, the Intercessors in the south-west corner, the Termagants in the north-east corner.
GameState layout(float x, float y) {
    GameState gs = fixture();
    gs.find_unit(kWalker)->models[0].position = at(x, y);
    line_up(gs, kMarines, 2.0f, 2.0f, 1.4f, 5, 0.0f);
    line_up(gs, kGants, 34.0f, 26.0f, 1.2f, 5, 1.2f);
    return gs;
}

GameState at_move_units(GameState gs) {
    start_game(gs);
    play_neutral_until(gs, [](const GameState& s) {
        return s.pending && std::holds_alternative<decision::MoveUnits>(s.pending->kind);
    });
    return gs;
}

std::vector<GameEvent> act(GameState& gs, const GameAction& a, std::vector<int> faces = {}) {
    ScriptedDice dice{std::move(faces)};
    return apply_action(gs, decider(gs), a, dice);
}

template <typename D>
bool pending_kind(const GameState& gs) {
    return gs.pending && std::holds_alternative<D>(gs.pending->kind);
}

// The walker's normal move started and answered (`mobile`), at its MoveModels decision.
GameState walking(GameState gs, bool mobile, MoveType type = MoveType::Normal) {
    gs = at_move_units(std::move(gs));
    act(gs, action::StartMove{kWalker, type, std::nullopt});
    EXPECT_TRUE(pending_kind<decision::GainMobile>(gs));
    act(gs, action::GainMobile{kWalker, mobile});
    return gs;
}

const BasePose walker_pose(const GameState& gs) { return pose_of(gs.find_unit(kWalker)->models[0]); }

}  // namespace

// ---- the fixture and our data ----

TEST(D117_Fixture, NoShippedDatasheetHasFrameAHullOrSuperHeavyWalker) {
    for (const auto& entry : std::filesystem::directory_iterator(repo_root() / "data/units")) {
        if (entry.path().extension() != ".json") continue;
        const Datasheet ds = load_datasheet(entry.path());
        for (const std::string& k : ds.keywords) {
            std::string s = k;
            std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            EXPECT_NE(s, "frame") << entry.path();
        }
        for (const ModelTypeSheet& mt : ds.model_types) EXPECT_FALSE(mt.base.hull) << entry.path();
        for (const AbilityText& a : ds.abilities) {
            EXPECT_FALSE(a.ability && std::holds_alternative<unit_ability::SuperHeavyWalker>(*a.ability)) << entry.path();
        }
    }
}

// ---- 17.02 Frame ----

TEST(R17_02_Frame, AModelWithoutABaseLoadsWithItsHullsFootprint) {
    const GameState gs = fixture();
    const Unit& w = *gs.find_unit(kWalker);
    const Model& m = w.models[0];
    EXPECT_TRUE(m.base.hull);
    EXPECT_EQ(m.base.shape, BaseShape::Oval);
    EXPECT_EQ(m.base.diameter_mm, 90.0f);
    EXPECT_EQ(m.base.length_mm, 120.0f);
    EXPECT_TRUE(is_frame_model(w, m));
    const Unit& marines = *gs.find_unit(kMarines);
    EXPECT_FALSE(is_frame_model(marines, marines.models[0]));
    EXPECT_FALSE(marines.models[0].base.hull);
}

TEST(R17_02_Frame, ItIsMeasuredToTheClosestPointOfItsFootprint) {
    // A Termagant 4" from the walker's centre along x and along y: the gaps differ by the footprint's half
    // length less its half width (60 - 45 = 15 mm), whichever way the footprint lies.
    GameState gs = layout(20.0f, 10.0f);
    Unit& g = *gs.find_unit(kGants);
    const Model probe = g.models[0];
    Model along_x = probe;
    along_x.position = at(24.0f, 10.0f);
    Model along_y = probe;
    along_y.position = at(20.0f, 14.0f);
    const float dx = base_distance(walker_pose(gs), pose_of(along_x));
    const float dy = base_distance(walker_pose(gs), pose_of(along_y));
    EXPECT_NEAR(std::abs(dx - dy), 15.0f, 0.01f);
    EXPECT_NEAR(std::min(dx, dy), in(4.0f) - 60.0f - probe.base.diameter_mm / 2.0f, 0.01f);
    // App 01.04: wholly within a distance means all of it: a rectangle 4.8" wide round its centre holds its 90 mm width
    // and its 120 mm length only one way.
    const Rect tight{in(20.0f) - 61.0f, in(10.0f) - 61.0f, in(20.0f) + 61.0f, in(10.0f) + 61.0f};
    EXPECT_TRUE(wholly_within(tight, walker_pose(gs)));
    const Rect narrow{in(20.0f) - 50.0f, in(10.0f) - 61.0f, in(20.0f) + 50.0f, in(10.0f) + 61.0f};
    const Rect flat{in(20.0f) - 61.0f, in(10.0f) - 50.0f, in(20.0f) + 61.0f, in(10.0f) + 50.0f};
    EXPECT_NE(wholly_within(narrow, walker_pose(gs)), wholly_within(flat, walker_pose(gs)));
}

TEST(R17_02_Frame, AModelWithoutABaseTurnsAboutItsCentre) {
    GameState gs = walking(layout(20.0f, 6.0f), false);
    const Position start = gs.find_unit(kWalker)->models[0].position;
    // A turn in place (03.01 Rotating a Model; 17.02: about its central axis): no distance moved.
    action::ProposeModelMove turn{kWalkerModel, {start}, {90.0f}};
    ASSERT_TRUE(validate_action(gs, Side::A, turn).ok()) << validate_action(gs, Side::A, turn).reasons.front();
    act(gs, turn);
    EXPECT_EQ(gs.find_unit(kWalker)->models[0].position, start);
    EXPECT_FLOAT_EQ(gs.find_unit(kWalker)->models[0].facing_deg, 90.0f);
}

TEST(R17_02_Frame, AHullWithoutAFootprintIsRefusedNamingTheTable) {
    Json j = read_json_file(repo_root() / "tests/data/units/m115_stand_in_walker.json");
    j["model_types"][0]["base"] = nullptr;
    try {
        (void)parse_datasheet(j);
        FAIL() << "a null base was accepted";
    } catch (const DataError& e) {
        EXPECT_TRUE(has(e.what(), "tools/hull_footprints.json")) << e.what();
    }
    j["model_types"][0]["base"] = Json{{"shape", "oval"}, {"diameter_mm", 90}, {"length_mm", 120}, {"hull", 1}};
    EXPECT_THROW((void)parse_datasheet(j), DataError);
}

// ---- 24.35 Super-Heavy Walker ----

TEST(R24_35_SuperHeavyWalker, TheUnitCanGainMobileBeforeANormalAdvanceOrFallBackMove) {
    GameState gs = at_move_units(layout(33.0f, 10.0f));
    EXPECT_TRUE(has_super_heavy_walker(*gs.find_unit(kWalker)));
    EXPECT_FALSE(has_super_heavy_walker(*gs.find_unit(kMarines)));
    for (const MoveType type : {MoveType::Normal, MoveType::Advance}) {
        GameState s = gs;
        act(s, action::StartMove{kWalker, type, std::nullopt});
        ASSERT_TRUE(pending_kind<decision::GainMobile>(s)) << move_type_name(type);
        EXPECT_EQ(std::get<decision::GainMobile>(s.pending->kind), (decision::GainMobile{kWalker, type}));
        EXPECT_EQ(legal_actions(s, Side::A),
                  (std::vector<GameAction>{action::GainMobile{kWalker, false}, action::GainMobile{kWalker, true}}));
        // Before the advance roll: answered now, then the roll waits.
        const auto events = act(s, action::GainMobile{kWalker, true}, {3});  // inline: an advance roll follows
        ASSERT_EQ(events_of<event::MobileDeclared>(events).size(), 1u);
        EXPECT_EQ(events_of<event::MobileDeclared>(events)[0], (event::MobileDeclared{kWalker, type, true}));
        EXPECT_TRUE(s.flow.move->mobile.value_or(false));
    }
    // The wrong unit is refused; the Intercessors are never asked.
    GameState s = gs;
    act(s, action::StartMove{kWalker, MoveType::Normal, std::nullopt});
    const auto r = rejection(s, Side::A, action::GainMobile{kMarines, true});
    EXPECT_TRUE(any_has(r, "24.35: unit 1 is the Super-Heavy Walker unit")) << r.front();
    GameState m = gs;
    act(m, action::StartMove{kMarines, MoveType::Normal, std::nullopt});
    EXPECT_TRUE(pending_kind<decision::MoveModels>(m));
}

TEST(R24_35_SuperHeavyWalker, ItsModelsMoveThroughModelsButNotTitanicOnes) {
    // A Termagant (made a MONSTER, so 17.01 alone wouldn't let the walker pass it) right in the walker's way north.
    GameState base = layout(22.0f, 6.0f);  // between the two walls
    base.find_unit(kGants)->models[0].position = at(22.0f, 11.0f);
    base.find_unit(kGants)->keywords.push_back("Monster");
    GameState gs = walking(base, false);
    const action::ProposeModelMove through{kWalkerModel, {at(22.0f, 14.0f)}};
    EXPECT_TRUE(validate_action(gs, Side::A, through).ok()) << validate_action(gs, Side::A, through).reasons.front();
    // Not ending on it.
    const auto on = rejection(gs, Side::A, action::ProposeModelMove{kWalkerModel, {at(22.0f, 9.0f)}});
    EXPECT_TRUE(any_has(on, "03.01: model 1 cannot end its move on model")) << on.front();
    // A TITANIC model stops it.
    GameState titanic = gs;
    titanic.find_unit(kGants)->keywords.push_back("Titanic");
    const auto blocked = rejection(titanic, Side::A, through);
    EXPECT_TRUE(any_has(blocked, "03.01: model 1's base cannot be moved through enemy model")) << blocked.front();
    // Without the ability the MONSTER stops it too (17.01 excludes MONSTER/VEHICLE models).
    GameState plain = base;
    plain.find_unit(kWalker)->abilities.clear();
    plain = at_move_units(std::move(plain));
    act(plain, action::StartMove{kWalker, MoveType::Normal, std::nullopt});
    ASSERT_TRUE(pending_kind<decision::MoveModels>(plain));
    const auto r = rejection(plain, Side::A, through);
    EXPECT_TRUE(any_has(r, "cannot be moved through enemy model")) << r.front();
    // The reach area: no blocking circle or shape round the Termagant for the walker.
    const std::optional<MoveReach> reach = move_reach(gs, kWalkerModel);
    ASSERT_TRUE(reach.has_value());
    const ModelId gant = gs.find_unit(kGants)->models[0].id;
    EXPECT_TRUE(std::none_of(reach->blocking.begin(), reach->blocking.end(),
                             [&](const ReachCircle& c) { return c.model == gant; }));
    EXPECT_TRUE(std::none_of(reach->blocking_shapes.begin(), reach->blocking_shapes.end(),
                             [&](const ReachShape& sh) { return sh.model == gant; }));
}

TEST(R24_35_SuperHeavyWalker, ThroughTerrainFourInchesOrLessAndWithMobileThroughAnyDenseFeature) {
    // The low wall (3") south to north at x 11"; the high wall (6") at x 33".
    {
        GameState gs = walking(layout(11.0f, 10.0f), false);
        const action::ProposeModelMove low{kWalkerModel, {at(11.0f, 16.0f)}};
        EXPECT_TRUE(validate_action(gs, Side::A, low).ok()) << validate_action(gs, Side::A, low).reasons.front();
    }
    {
        GameState gs = walking(layout(33.0f, 10.0f), false);
        const action::ProposeModelMove high{kWalkerModel, {at(33.0f, 16.0f)}};
        const auto r = rejection(gs, Side::A, high);
        EXPECT_TRUE(any_has(r, "High wall")) << r.front();
        GameState mobile = walking(layout(33.0f, 10.0f), true);
        EXPECT_TRUE(validate_action(mobile, Side::A, high).ok()) << validate_action(mobile, Side::A, high).reasons.front();
    }
    // Without the ability the low wall (over 2") stops a MONSTER (13.06).
    GameState plain = layout(11.0f, 10.0f);
    plain.find_unit(kWalker)->abilities.clear();
    plain = at_move_units(std::move(plain));
    act(plain, action::StartMove{kWalker, MoveType::Normal, std::nullopt});
    ASSERT_TRUE(pending_kind<decision::MoveModels>(plain));
    const auto r = rejection(plain, Side::A, action::ProposeModelMove{kWalkerModel, {at(11.0f, 16.0f)}});
    EXPECT_TRUE(any_has(r, "Low wall")) << r.front();
}

TEST(R24_35_SuperHeavyWalker, WhenAMoveWithMobileEndsAD6OnAOneBattleShocks) {
    for (const int face : {1, 4}) {
        GameState gs = walking(layout(33.0f, 10.0f), true);
        act(gs, action::ProposeModelMove{kWalkerModel, {at(33.0f, 16.0f)}});
        // Inline play makes the roll at once (D-095); the paced roll is its own decision.
        GameState paced = gs;
        (void)apply_action_paced(paced, Side::A, action::CommitUnitMove{});
        ASSERT_TRUE(pending_kind<decision::RollDice>(paced));
        EXPECT_EQ(std::get<decision::RollDice>(paced.pending->kind), (decision::RollDice{RollKind::Mobile, kWalker}));
        EXPECT_EQ(paced.flow.mobile_roll, std::optional<UnitId>{kWalker});
        const auto events = act(gs, action::CommitUnitMove{}, {face});
        const auto rolled = events_of<event::MobileRolled>(events);
        ASSERT_EQ(rolled.size(), 1u);
        EXPECT_EQ(rolled[0], (event::MobileRolled{kWalker, face, face == 1}));
        EXPECT_EQ(gs.find_unit(kWalker)->battle_shocked, face == 1);
        EXPECT_FALSE(gs.flow.mobile_roll.has_value());
    }
}

TEST(R24_35_SuperHeavyWalker, NoRollWithoutMobileOrAfterARevertedMove) {
    GameState gs = walking(layout(11.0f, 10.0f), false);
    act(gs, action::ProposeModelMove{kWalkerModel, {at(11.0f, 16.0f)}});
    const auto events = act(gs, action::CommitUnitMove{});
    EXPECT_TRUE(events_of<event::MobileRolled>(events).empty());
    // Reverted: no roll, and its next selection asks again.
    GameState r = walking(layout(33.0f, 10.0f), true);
    const auto reverted = act(r, action::ResetUnitMove{});
    EXPECT_TRUE(events_of<event::MobileRolled>(reverted).empty());
    EXPECT_FALSE(r.flow.mobile_roll.has_value());
    act(r, action::StartMove{kWalker, MoveType::Normal, std::nullopt});
    EXPECT_TRUE(pending_kind<decision::GainMobile>(r));
}

// ---- serialization ----

TEST(D117_Serialization, TheNewFieldsDecisionActionAndEventsRoundTrip) {
    GameState gs = walking(layout(33.0f, 10.0f), true);
    const Json j = gs;
    EXPECT_NE(j.dump().find("\"hull\":true"), std::string::npos);
    EXPECT_NE(j.dump().find("\"mobile\":true"), std::string::npos);
    EXPECT_EQ(j.get<GameState>(), gs);
    GameState rolled = gs;
    rolled.flow.mobile_roll = kWalker;
    EXPECT_EQ(Json(rolled).get<GameState>(), rolled);
    // Omitted otherwise.
    const GameState plain = load_scenario(repo_root() / "data/scenarios/v1_skirmish.json", repo_root());
    const std::string text = Json(plain).dump();
    EXPECT_EQ(text.find("\"hull\""), std::string::npos);
    EXPECT_EQ(text.find("\"mobile\""), std::string::npos);
    EXPECT_EQ(text.find("mobile_roll"), std::string::npos);
    const GameAction a = action::GainMobile{kWalker, true};
    EXPECT_EQ(Json(a).get<GameAction>(), a);
    for (const GameEvent& e : {GameEvent{event::MobileDeclared{kWalker, MoveType::Advance, true}},
                               GameEvent{event::MobileRolled{kWalker, 1, true}}}) {
        EXPECT_EQ(Json(e).get<GameEvent>(), e);
        EXPECT_EQ(event_rule(e), "24.35");
    }
    const PendingDecision d{Side::A, decision::GainMobile{kWalker, MoveType::FallBack}};
    EXPECT_EQ(Json(d).get<PendingDecision>(), d);
    EXPECT_EQ(roll_kind_from_name("Mobile"), std::optional<RollKind>{RollKind::Mobile});
    EXPECT_EQ(roll_rule(RollKind::Mobile), "24.35");
}

// ---- the replay ----

namespace {

GameState m115_initial() {
    GameState gs = layout(33.0f, 10.0f);
    line_up(gs, kGants, 19.5f, 22.5f, 1.2f, 5, 1.2f);
    gs.dice.seed = 115;
    return gs;
}

// Side A's walker gains MOBILE and walks 8" north through the high wall (6" tall), then its D6; every other answer
// neutral; it stops at Side A's Shoot step.
Match m115_match(GameState initial) {
    Match match(std::move(initial), RollMode::Paced);
    bool walked = false;
    for (int guard = 0; guard < 2000; ++guard) {
        const GameState& gs = match.state();
        if (!gs.pending || pending_kind<decision::Shoot>(gs)) break;
        GameAction a = neutral_action(gs);
        if (window_pending(gs)) {
            a = action::DeclineStratagems{};
        } else if (const auto* d = std::get_if<decision::RollDice>(&gs.pending->kind)) {
            a = action::RollDice{d->roll, d->unit};
        } else if (pending_kind<decision::MoveUnits>(gs) && !walked) {
            a = action::StartMove{kWalker, MoveType::Normal, std::nullopt};
            walked = true;
        } else if (pending_kind<decision::GainMobile>(gs)) {
            a = action::GainMobile{kWalker, true};
        } else if (const auto* m = std::get_if<decision::MoveModels>(&gs.pending->kind); m != nullptr && m->unit == kWalker) {
            a = gs.flow.move->paths.empty() ? GameAction{action::ProposeModelMove{kWalkerModel, {at(33.0f, 18.0f)}}}
                                            : GameAction{action::CommitUnitMove{}};
        }
        const ValidationResult v = match.submit(gs.pending->side, a);
        if (!v.ok()) {
            ADD_FAILURE() << v.reasons.front();
            break;
        }
    }
    return match;
}

std::filesystem::path m115_path() { return repo_root() / "tests/replays/m115_super_heavy_walker.json"; }

}  // namespace

TEST(D117_Replay, TheM115ReplayWalksThroughTheHighWallWithMobile) {
    const Replay saved = load_replay(m115_path());
    EXPECT_EQ(saved.format, kReplayFormatLastCoreStratagems);  // no format bump (D-117 part 5)
    const ReplayResult r = run_replay(saved, repo_root());
    ASSERT_TRUE(r.ok()) << *r.failed_step << ": " << r.reasons.front();
    EXPECT_EQ(replay_expectation(r.final_state), saved.expect);
    ASSERT_EQ(events_of<event::MobileDeclared>(r.events).size(), 1u);
    EXPECT_TRUE(events_of<event::MobileDeclared>(r.events)[0].gain);
    EXPECT_EQ(events_of<event::MobileRolled>(r.events).size(), 1u);
    EXPECT_EQ(r.final_state.find_unit(kWalker)->models[0].position, at(33.0f, 18.0f));
    const Match match = m115_match(m115_initial());
    EXPECT_EQ(match.steps(), saved.steps);
}

// Writes tests/replays/m115_super_heavy_walker.json. Run on purpose only:
//   wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D117_Replay.DISABLED_RegenerateM115Replay
TEST(D117_Replay, DISABLED_RegenerateM115Replay) {
    const Match match = m115_match(m115_initial());
    const Replay replay = match.to_replay(
        "M115 (D-117): the fixture m115_walker_44x30.json with the stand-in Super-Heavy Walker (no base: a 120 x 90 mm "
        "hull footprint) south of the high wall (6\" tall), seed 115. It gains MOBILE (24.35) and walks 8\" north through "
        "the wall, then rolls its D6. Every other answer neutral; it stops at Side A's Shoot step.");
    const ReplayResult r = run_replay(replay, repo_root());
    ASSERT_TRUE(r.ok()) << *r.failed_step << ": " << r.reasons.front();
    ASSERT_EQ(events_of<event::MobileRolled>(r.events).size(), 1u);
    save_replay(replay, m115_path());
}
