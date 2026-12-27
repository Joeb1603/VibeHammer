// D-190 part 27: the client's side of Joe's playtest notes of 2026-12-26: the units an action names (ringed on the board
// while its button is hovered), what a critical hit or wound does on its dice card, and attack lines along a line of
// sight the model has.

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "action_text.hpp"
#include "attack_view.hpp"
#include "core/engine/engine.hpp"
#include "core/geometry/terrain_shape.hpp"
#include "core/rules/terrain.hpp"
#include "dice_cards.hpp"
#include "drop_fix.hpp"
#include "reach_area.hpp"
#include "session.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

namespace {

using namespace wh40k::core;
using namespace wh40k::client;

constexpr std::size_t kMarines = 0;
constexpr std::size_t kGants = 1;

bool contains(const std::string& s, const std::string& part) { return s.find(part) != std::string::npos; }

// The card's notes that say what a critical does.
std::vector<std::string> criticals(const DiceCard& card) {
    std::vector<std::string> out;
    for (const EffectLine& n : card.notes) {
        if (n.text.starts_with("Critical")) out.push_back(n.text);
    }
    return out;
}

// Two Termagants shoot the Intercessors with `abilities` added to their weapon: stopped at the hit roll.
struct Shooting {
    GameState state;
    std::vector<LogEntry> log;
};
Shooting two_shots(const std::vector<WeaponAbility>& abilities) {
    Shooting s{wh40k::test::shoot_step_state(Side::B), {}};
    Unit& gants = s.state.units[kGants];
    for (Model& m : gants.models) {
        for (const WeaponAbility& a : abilities) m.weapons[0].profiles[0].abilities.push_back(a);
    }
    const UnitId target = s.state.units[kMarines].id;
    const action::Shoot shoot{gants.id, ShootingType::Normal,
                              {ShotDeclaration{gants.models[0].id, 0, 0, target},
                               ShotDeclaration{gants.models[1].id, 0, 0, target}}};
    s.log.push_back(LogEntry{"Shoot", apply_action_paced(s.state, Side::B, shoot)});
    return s;
}

// The Tyrannofex's base, and a ruin wall beside its path.
const Base kBigOval{BaseShape::Oval, 92.0f, 120.0f};
ReachTerrain wall(float threshold_mm) {
    return ReachTerrain{kBigOval, 25.0f, polygon_shape({{300.0f, 260.0f}, {480.0f, 300.0f}, {474.0f, 325.0f}, {294.0f, 285.0f}}),
                        {}, threshold_mm, 0, 0};
}

Position on_edge(const wh40k::core::oval_detail::Vec& v) {
    return Position{static_cast<float>(v.x), static_cast<float>(v.y), 0.0f};
}

}  // namespace

TEST(D190_ActionUnits, TheUnitsAnActionNamesOnceEach) {
    const GameState gs = wh40k::test::load_v1_scenario();
    const UnitId a = gs.units[kMarines].id;
    const UnitId b = gs.units[kGants].id;
    EXPECT_EQ(action_units(gs, action::StartMove{a, MoveType::Normal, std::nullopt}), std::vector<UnitId>{a});
    action::DeclareCharge charge;
    charge.unit = a;
    EXPECT_EQ(action_units(gs, charge), std::vector<UnitId>{a});
    EXPECT_EQ(action_units(gs, action::StartChargeMove{{b}}), std::vector<UnitId>{b});
    EXPECT_EQ(action_units(gs, action::SelectRuleTargets{{b, a, b}}), (std::vector<UnitId>{b, a}));
    EXPECT_TRUE(action_units(gs, action::DeclineStratagems{}).empty());
    // The other units a button's label names: a stratagem's further targets, new targets, an action's enemy unit.
    action::UseStratagem use;
    use.unit = a;
    use.also = {b};
    EXPECT_EQ(action_units(gs, use), (std::vector<UnitId>{a, b}));
    EXPECT_EQ(action_units(gs, action::RetargetAttacks{{AttackRetarget{0, b}, AttackRetarget{1, b}}}), std::vector<UnitId>{b});
    EXPECT_EQ(action_units(gs, action::StartAction{a, 0, unit_subject(b)}), (std::vector<UnitId>{a, b}));
    charge.harpooned = b;
    EXPECT_EQ(action_units(gs, charge), (std::vector<UnitId>{a, b}));
    EXPECT_TRUE(action_units(gs, action::StartMove{UnitId{999}, MoveType::Normal, std::nullopt}).empty());
    // D-189: a surge move to an objective instead of a surge target names no enemy unit.
    EXPECT_EQ(action_units(gs, action::StartSurgeMove{a, b}), (std::vector<UnitId>{a, b}));
    EXPECT_EQ(action_units(gs, action::StartSurgeMove{a, b, std::size_t{0}, true}), std::vector<UnitId>{a});
    // "Resolve <weapon> at <unit>": the batch's target; none when there is no such batch.
    EXPECT_TRUE(action_units(gs, action::SelectAttackBatch{0}).empty());
    GameState attacking = gs;
    attacking.flow.attack.emplace();
    attacking.flow.attack->batches.resize(2);
    attacking.flow.attack->batches[0].target = a;
    attacking.flow.attack->batches[1].target = b;
    EXPECT_EQ(action_units(attacking, action::SelectAttackBatch{1}), std::vector<UnitId>{b});
    EXPECT_TRUE(action_units(attacking, action::SelectAttackBatch{2}).empty());
}

// 24.23 and 24.36: the hit card says what a critical hit does, once, and the wound card counts the wounds already made.
TEST(D190_Criticals, TheCardSaysWhatACriticalDoes) {
    const Shooting plain = two_shots({});
    ASSERT_TRUE(roll_prompt(plain.state, plain.log).has_value());
    EXPECT_TRUE(criticals(*roll_prompt(plain.state, plain.log)).empty());

    Shooting s = two_shots({ability::LethalHits{}, ability::SustainedHits{1}});
    const std::optional<DiceCard> hit = roll_prompt(s.state, s.log);
    ASSERT_TRUE(hit.has_value());
    EXPECT_EQ(criticals(*hit), (std::vector<std::string>{"Critical hit (6): +1 hit, [SUSTAINED HITS 1]",
                                                         "Critical hit (6): wounds without a wound roll, [LETHAL HITS]"}));
    for (const EffectLine& n : hit->notes) {
        EXPECT_FALSE(contains(n.text, "each critical hit")) << n.text;  // said by the lines above
    }

    ScriptedDice dice{6, 5};
    const decision::RollDice due = std::get<decision::RollDice>(s.state.pending->kind);
    s.log.push_back(LogEntry{"Roll", apply_action_paced(s.state, Side::B, action::RollDice{due.roll, due.unit}, dice)});
    while (window_pending(s.state)) {  // Command Re-roll, declined
        const Side side = s.state.pending->side;
        s.log.push_back(LogEntry{"Decline", apply_action_paced(s.state, side, action::DeclineStratagems{}, dice)});
    }
    const std::optional<DiceCard> wound = roll_prompt(s.state, s.log);
    ASSERT_TRUE(wound.has_value());
    ASSERT_FALSE(wound->notes.empty());
    EXPECT_TRUE(contains(wound->notes.front().text, "1 automatic wound already")) << wound->notes.front().text;
    EXPECT_TRUE(criticals(*wound).empty());  // a critical wound changes nothing for these attacks

    const Shooting devastating = two_shots({ability::DevastatingWounds{}});
    EXPECT_TRUE(criticals(*roll_prompt(devastating.state, devastating.log)).empty());
}

// 24.02: of two [SUSTAINED HITS X] only the one applied is said; D-169: a threshold for successful rolls is the card's;
// 10.07: an indirect hit roll that always fails is no critical.
TEST(D190_Criticals, TheCardSaysTheAbilityAppliedAndTheThreshold) {
    Shooting s = two_shots({ability::SustainedHits{1}, ability::SustainedHits{2}});
    EXPECT_EQ(criticals(*roll_prompt(s.state, s.log)),
              std::vector<std::string>{"Critical hit (6): +2 hits, [SUSTAINED HITS 2]"});

    const auto with_profile = [&s](const auto& change) {
        for (AttackBatch& b : s.state.flow.attack->batches) change(b.profile);
        return criticals(*roll_prompt(s.state, s.log));
    };
    EXPECT_EQ(with_profile([](AttackProfile& p) { p.critical_hit_on_success = 5; }),
              std::vector<std::string>{"Critical hit (a successful 5+): +2 hits, [SUSTAINED HITS 2]"});
    EXPECT_EQ(with_profile([](AttackProfile& p) {
                  p.critical_hit_on = 5;
                  p.critical_hit_on_success = 6;
                  p.unmodified_hit_fails_to = 5;
              }),
              std::vector<std::string>{"Critical hit (6): +2 hits, [SUSTAINED HITS 2]"});
}

// The line is kept while nobody moves, and found again once they do.
TEST(D190_SightLines, AreKeptWhileTheModelsStandStill) {
    GameState gs = wh40k::test::shoot_step_state(Side::B);
    const ModelId from = gs.units[kGants].models[0].id;
    const UnitId target = gs.units[kMarines].id;
    SightLines lines;
    const std::optional<SightLine> first = lines.between(gs, from, target);
    ASSERT_TRUE(first.has_value());
    EXPECT_EQ(lines.between(gs, from, target), first);
    gs.units[kGants].models[0].position.x += 1.0f;
    EXPECT_EQ(lines.between(gs, from, target), clear_sight_line(gs, gs.units[kGants].models[0], gs.units[kMarines]));
    EXPECT_FALSE(lines.between(gs, ModelId{999}, target).has_value());
}

// The visible model is a casualty and the rest of its unit stands behind a wall: the shots keep the line they had.
TEST(D190_SightLines, KeepTheirLineWhenTheVisibleModelIsLost) {
    GameState gs = wh40k::test::shoot_step_state(Side::B);
    Unit& gants = gs.units[kGants];
    Unit& marines = gs.units[kMarines];
    gants.models.resize(1);
    marines.models.resize(2);
    gants.models[0].position = Position{300.0f, 100.0f, 0.0f};
    marines.models[0].position = Position{200.0f, 400.0f, 0.0f};  // in the open
    marines.models[1].position = Position{400.0f, 400.0f, 0.0f};  // behind the wall
    TerrainArea ruin;
    ruin.shape = polygon_shape({{310.0f, 300.0f}, {550.0f, 300.0f}, {550.0f, 308.0f}, {310.0f, 308.0f}});
    ruin.features.push_back(TerrainFeature{});
    ruin.features.back().category = TerrainCategory::Dense;
    ruin.features.back().shape = ruin.shape;
    gs.terrain = {ruin};
    SightLines lines;
    const std::optional<SightLine> first = lines.between(gs, gants.models[0].id, marines.id);
    ASSERT_TRUE(first.has_value());
    marines.models.erase(marines.models.begin());
    ASSERT_FALSE(clear_sight_line(gs, gants.models[0], marines).has_value());
    EXPECT_EQ(lines.between(gs, gants.models[0].id, marines.id), first);
    marines.models[0].position.x += 5.0f;  // it moved: another target to look at
    EXPECT_FALSE(lines.between(gs, gants.models[0].id, marines.id).has_value());
}

// Every point of a closed-form outline is at the threshold by core's own distance (D-190 part 27).
TEST(D190_ReachOutline, ItsPointsAreAtTheThreshold) {
    for (const float threshold : {-EPS_MM, 0.045f, 60.0f}) {
        const ReachTerrain t = wall(threshold);
        const auto outline = reach_outline(t, threshold);
        ASSERT_EQ(outline.size(), static_cast<std::size_t>(kOutlineSteps));
        for (const auto& v : outline) {
            EXPECT_NEAR(shape_signed_distance(BasePose{on_edge(v), kBigOval, 25.0f}, t.shape), threshold, 1e-3f);
        }
        const ReachShape shape{kBigOval, 25.0f, BasePose{{400.0f, 400.0f}, Base{BaseShape::Oval, 42.0f, 75.0f}, 70.0f},
                               threshold, false, ModelId{1}};
        for (const auto& v : reach_outline(shape, threshold)) {
            EXPECT_NEAR(signed_base_distance(BasePose{on_edge(v), kBigOval, 25.0f}, shape.obstacle), threshold, 1e-3f);
        }
    }
    EXPECT_TRUE(reach_outline(wall(-40.0f), -40.0).empty()) << "shrunk past its curvature: no closed form";
}

// The shaded rows are the region's own test, but for a band at the boundary, with a wall and its shadow.
TEST(D190_ReachOutline, TheShadedRowsAreTheRegion) {
    const Position from{380.0f, 120.0f};
    ReachRegion region;
    region.bounds = Rect{50.0f, 50.0f, 900.0f, 700.0f};
    region.inside_all.push_back(ReachCircle{from, 400.0f, false, {}});
    region.outside_terrain.push_back(wall(-EPS_MM));
    region.outside_terrain_shadows.push_back(TerrainShadow{from, wall(-EPS_MM)});
    region.outside_shapes.push_back(ReachShape{
        kBigOval, 25.0f, BasePose{{620.0f, 160.0f}, Base{BaseShape::Oval, 42.0f, 75.0f}, 70.0f}, -EPS_MM, false, ModelId{1}});
    region.outside_shape_shadows.push_back(ShapeShadow{from, region.outside_shapes.front()});
    const std::vector<ReachSpan> spans = reach_spans(region, 7.0f);
    ASSERT_FALSE(spans.empty());
    std::size_t shaded = 0;
    std::size_t clear = 0;
    std::size_t next = 0;
    while (next < spans.size()) {
        const float y = spans[next].y;
        std::size_t end = next;
        while (end < spans.size() && spans[end].y == y) ++end;
        for (float x = 0.0f; x <= 950.0f; x += 3.0f) {
            bool in = false;
            bool near_an_end = false;
            for (std::size_t i = next; i < end; ++i) {
                in = in || (x > spans[i].x0 && x < spans[i].x1);
                near_an_end = near_an_end || std::fabs(x - spans[i].x0) < 0.5f || std::fabs(x - spans[i].x1) < 0.5f;
            }
            if (near_an_end) continue;
            EXPECT_EQ(in, in_region(region, Position{x, y, 0.0f})) << x << ", " << y;
            ++(in ? shaded : clear);
        }
        next = end;
    }
    EXPECT_GT(shaded, 1000u);
    EXPECT_GT(clear, 1000u);
}

// A big oval dropped on the wall, beyond it or too far goes to a spot in the region.
TEST(D190_ReachOutline, ARefusedDropOfABigOvalGoesToALegalSpot) {
    const Position from{380.0f, 120.0f};
    ReachRegion region;
    region.bounds = Rect{50.0f, 50.0f, 900.0f, 700.0f};
    region.inside_all.push_back(ReachCircle{from, 400.0f, false, {}});
    region.outside_terrain.push_back(wall(-EPS_MM));
    region.outside_terrain_shadows.push_back(TerrainShadow{from, wall(-EPS_MM)});
    int fixed_drops = 0;
    for (float x = 100.0f; x <= 850.0f; x += 50.0f) {
        for (float y = 100.0f; y <= 650.0f; y += 50.0f) {
            const Position drop{x, y, 0.0f};
            const auto fixed = fix_drop(region, from, drop);
            EXPECT_EQ(fixed.has_value(), !in_region(region, drop)) << x << ", " << y;
            if (!fixed) continue;
            EXPECT_TRUE(in_region(region, fixed->to)) << x << ", " << y;
            ++fixed_drops;
        }
    }
    EXPECT_GT(fixed_drops, 50);
}
