// Look A (D-190): the client's logic behind the new layout. The Mission panel's forecast per card: what each active
// card would score were the turn in progress to end now, read from core's forecast (D-136).

#include <gtest/gtest.h>

#include <cstddef>
#include <span>
#include <vector>

#include "core/data/scenario_loader.hpp"
#include "core/engine/engine.hpp"
#include "core/geometry/units.hpp"
#include "core/state/queries.hpp"
#include "core/engine/replay.hpp"
#include "core/rules/scoring_forecast.hpp"
#include "mission_view.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"
#include "timeline.hpp"
#include "datasheet_view.hpp"
#include "head_to_head.hpp"
#include "unit_status.hpp"
#include "wound_table.hpp"
#include "core/rules/attack_sequence.hpp"
#include "unit_style.hpp"

namespace {

using namespace wh40k::core;
using namespace wh40k::client;

Timeline m134_timeline() {
    const Replay r = load_replay(wh40k::test::repo_root() / "tests/replays/m134_mission_pack_bot_game.json");
    return Timeline::from_replay(r, wh40k::test::repo_root(), "m134");
}

// The forecast of card `i` alone, as core makes it with every other card set aside.
int alone(const GameState& gs, std::size_t i) {
    GameState g = gs;
    for (std::size_t j = 0; j < g.mission->cards.size(); ++j) g.mission->cards[j].active = j == i;
    const std::vector<ScoringPoint> points = scorings_after_turn(g, turn_side(g), g.flow.battle_round);
    return forecast_vp(g, g.mission->cards[i].side, points);
}

}  // namespace

TEST(D190_CardForecasts, NoneBeforeTheFirstBattleRound) {
    const Timeline t = m134_timeline();
    ASSERT_TRUE(t.error().empty()) << t.error();
    EXPECT_TRUE(card_forecasts(t.frame(0).state).empty());
}

TEST(D190_CardForecasts, EachActiveCardOnceWithCoresForecastOfItAlone) {
    const Timeline t = m134_timeline();
    ASSERT_TRUE(t.error().empty()) << t.error();
    bool some_vp = false;
    std::size_t checked = 0;
    for (std::size_t f = 0; f < t.size(); f += 25) {
        const GameState& gs = t.frame(f).state;
        if (gs.flow.battle_round < 1 || gs.result) continue;
        const std::vector<CardForecast> forecasts = card_forecasts(gs);
        std::vector<std::size_t> expected;
        for (std::size_t i = 0; i < gs.mission->cards.size(); ++i) {
            if (gs.mission->cards[i].active) expected.push_back(i);
        }
        ASSERT_EQ(forecasts.size(), expected.size()) << "frame " << f;
        for (std::size_t k = 0; k < forecasts.size(); ++k) {
            EXPECT_EQ(forecasts[k].card, expected[k]) << "frame " << f;
            EXPECT_EQ(forecasts[k].vp, alone(gs, forecasts[k].card)) << "frame " << f;
            EXPECT_GE(forecasts[k].vp, 0);
            if (forecasts[k].vp > 0) some_vp = true;
        }
        ++checked;
    }
    EXPECT_GT(checked, 10u);
    EXPECT_TRUE(some_vp);  // the bot game holds objectives: some card scores at some point
}

TEST(D190_CardForecasts, TheGameStateIsNotChanged) {
    const Timeline t = m134_timeline();
    ASSERT_TRUE(t.error().empty()) << t.error();
    const GameState gs = t.frame(t.size() / 2).state;
    const GameState before = gs;
    (void)card_forecasts(gs);
    EXPECT_EQ(gs, before);
}

namespace {

// V1's two units, the Termagants moved so their closest model is `gap_in` inches (edge to edge) from the closest
// Intercessor, straight north of it.
GameState v1_with_gap(float gap_in) {
    GameState gs = load_scenario(wh40k::test::repo_root() / "data/scenarios/v1_skirmish.json", wh40k::test::repo_root());
    (void)start_game(gs);
    Unit& a = gs.units[0];
    Unit& b = gs.units[1];
    const std::optional<float> now = unit_distance(a, b);
    EXPECT_TRUE(now.has_value());
    const float shift = *now - gap_in * MM_PER_INCH;
    const bool b_north = b.models.front().position.y < a.models.front().position.y;
    for (Model& m : b.models) m.position.y += b_north ? shift : -shift;
    return gs;
}

}  // namespace

TEST(D190_UnitStatus, NotInCombatGivesTheNearestEnemyRoundedDown) {
    const GameState gs = v1_with_gap(5.06f);
    const std::optional<UnitStatus> s = unit_status(gs, gs.units[0].id);
    ASSERT_TRUE(s.has_value());
    EXPECT_FALSE(s->engaged());
    ASSERT_TRUE(s->nearest_enemy.has_value());
    EXPECT_EQ(*s->nearest_enemy, gs.units[1].id);
    EXPECT_NEAR(*s->nearest_mm / MM_PER_INCH, 5.06f, 0.01f);
    EXPECT_EQ(unit_status_text(gs, *s),
              "Not in combat: the nearest enemy, " + unit_display_name(gs, gs.units[1].id) + ", is 5.06\" away");
}

TEST(D190_UnitStatus, AJustOutOfReachUnitReadsItsHundredths) {
    const GameState gs = v1_with_gap(2.08f);  // more than 2": not engaged (03.04)
    const std::optional<UnitStatus> s = unit_status(gs, gs.units[0].id);
    ASSERT_TRUE(s.has_value());
    EXPECT_FALSE(s->engaged());
    EXPECT_NE(unit_status_text(gs, *s).find("2.08\" away"), std::string::npos);
}

TEST(D190_UnitStatus, InCombatNamesTheUnitsAsCoreSees_0304) {
    const GameState gs = v1_with_gap(1.0f);
    const std::optional<UnitStatus> s = unit_status(gs, gs.units[0].id);
    ASSERT_TRUE(s.has_value());
    EXPECT_EQ(s->engaged_with, engaged_enemy_units(gs, gs.units[0]));
    ASSERT_TRUE(s->engaged());
    EXPECT_EQ(unit_status_text(gs, *s), "In combat with " + unit_display_name(gs, gs.units[1].id));
}

TEST(D190_UnitStatus, NoneForAUnitNotOnTheBattlefield) {
    GameState gs = v1_with_gap(5.0f);
    gs.units[0].models.clear();
    EXPECT_FALSE(unit_status(gs, gs.units[0].id).has_value());
    EXPECT_FALSE(unit_status(gs, UnitId{999}).has_value());
}

namespace {

Exchange ex(double models, double value, bool possible = true) {
    Exchange e;
    e.possible = possible;
    e.models_destroyed = models;
    e.damage = models;
    e.target_models = 10;
    e.target_wounds = 10;
    e.value = value;
    return e;
}

}  // namespace

TEST(D190_HeadToHead, TheVerdictFollowsTheBetterTrade) {
    HeadToHead h;
    h.you_shoot = ex(3, 30);
    h.they_shoot = ex(1, 10);
    h.you_charge = ex(2, 20);
    h.they_hit_back = ex(4, 40);
    h.they_charge = ex(4, 40);
    h.you_hit_back = ex(1, 10);
    EXPECT_EQ(head_to_head_verdict(h), "Shoot them, don't charge");
    h.you_charge = ex(8, 80);
    EXPECT_EQ(head_to_head_verdict(h), "Charge them: you come out ahead in melee");
    h.you_charge = ex(5, 45);  // +5 against shooting's +20: shoot, but the charge pays too
    EXPECT_EQ(head_to_head_verdict(h), "Shoot them first; a charge pays too");
    h.you_shoot = ex(0.5, 5);
    h.you_charge = ex(1, 10);
    EXPECT_EQ(head_to_head_verdict(h), "Keep your distance: they come out ahead in every trade");
    EXPECT_EQ(head_to_head_verdict(HeadToHead{}), "Neither can hurt the other from here");
}

TEST(D190_HeadToHead, TheLinesSayOutOfReachAndWoundsOnlyWhenTheyDiffer) {
    HeadToHead h;
    h.you_shoot = ex(3.14, 30);
    h.they_shoot = ex(0, 0, false);
    h.you_charge = ex(2, 20);
    h.you_charge.target_wounds = 20;
    h.you_charge.damage = 4.3;
    const std::vector<std::string> lines = head_to_head_lines(h);
    ASSERT_EQ(lines.size(), 3u);
    EXPECT_EQ(lines[0], "Shooting: you kill 3.1 of 10; they kill nothing in reach");
    EXPECT_EQ(lines[1], "You charge: you kill 2.0 of 10 (4.3 wounds); they can't hit back");
}

TEST(D190_WoundTable, TheRowThatAppliesIsCoresForEachStrengthAndToughness_0502) {
    for (int s = 1; s <= 24; ++s) {
        for (int t = 1; t <= 24; ++t) {
            const std::vector<WoundTableRow> rows = wound_table(s, t);
            ASSERT_EQ(rows.size(), 5u);
            int lit = 0;
            for (const WoundTableRow& r : rows) {
                if (r.applies) {
                    ++lit;
                    EXPECT_EQ(r.need, required_wound_roll(s, t)) << "S" << s << " T" << t;
                }
            }
            EXPECT_EQ(lit, 1) << "S" << s << " T" << t;
        }
    }
}

TEST(D190_WoundTable, TheRowsReadAsTheRulebookOrdersThem_0502) {
    const std::vector<WoundTableRow> rows = wound_table(8, 4);
    EXPECT_EQ(rows[0].when, "S twice T or more");
    EXPECT_TRUE(rows[0].applies);
    EXPECT_EQ(rows[4].when, "S half T or less");
    EXPECT_EQ(rows[2].need, 4);
    EXPECT_TRUE(wound_table(4, 4)[2].applies);
    EXPECT_TRUE(wound_table(3, 7)[4].applies);  // 3 is less than half of 7
    EXPECT_TRUE(wound_table(4, 7)[3].applies);
}

// Look A (D-190), part 2: the base size moved from the hover to the datasheet.
TEST(D190_Datasheet, EachRowNamesItsBase) {
    EXPECT_EQ(base_text(Base{BaseShape::Round, 32.0f, 0.0f}), "32mm");
    EXPECT_EQ(base_text(Base{BaseShape::Oval, 35.0f, 60.0f}), "60 x 35mm oval");
    Base hull{BaseShape::Oval, 92.0f, 120.0f};
    hull.hull = true;
    EXPECT_EQ(base_text(hull), "hull 120 x 92mm");
    const GameState gs = wh40k::test::load_v1_scenario();
    const DatasheetView v = datasheet_view(gs.units[0]);
    ASSERT_FALSE(v.stats.empty());
    EXPECT_EQ(v.stats.front().base, base_text(gs.units[0].models.front().base));
}
