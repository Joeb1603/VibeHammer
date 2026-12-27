// Look A (D-190): the client's logic behind the new layout. The Mission panel's forecast per card: what each active
// card would score were the turn in progress to end now, read from core's forecast (D-136).

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <span>
#include <string>
#include <vector>

#include "core/data/scenario_loader.hpp"
#include "core/engine/engine.hpp"
#include "core/geometry/units.hpp"
#include "core/state/objectives.hpp"
#include "core/state/queries.hpp"
#include "core/engine/replay.hpp"
#include "core/rules/scoring_forecast.hpp"
#include "attack_forecast.hpp"
#include "mission_view.hpp"
#include "support/army_rules_helpers.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"
#include "timeline.hpp"
#include "datasheet_view.hpp"
#include "head_to_head.hpp"
#include "move_card.hpp"
#include "stratagem_picks.hpp"
#include "action_text.hpp"
#include "board_interaction.hpp"
#include "choice_groups.hpp"
#include "dice_cards.hpp"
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

// D-084's house card (objectives with VP of their own) is no card's: a card's forecast leaves its VP out.
TEST(D190_CardForecasts, TheHouseCardsVpIsNoCards) {
    const Timeline t = m134_timeline();
    ASSERT_TRUE(t.error().empty()) << t.error();
    bool house_scores = false;
    for (std::size_t f = 0; f < t.size(); f += 25) {
        GameState gs = t.frame(f).state;
        if (gs.flow.battle_round < 1 || gs.result) continue;
        const std::vector<CardForecast> before = card_forecasts(gs);
        for (ObjectiveArea& o : gs.mission->objectives) o.vp = {5, 5};
        EXPECT_EQ(card_forecasts(gs), before) << "frame " << f;
        GameState none = gs;  // the house card alone
        for (ScoringCard& c : none.mission->cards) c.active = false;
        const std::vector<ScoringPoint> points = scorings_after_turn(none, turn_side(none), none.flow.battle_round);
        if (forecast_vp(none, Side::A, points) + forecast_vp(none, Side::B, points) > 0) house_scores = true;
    }
    EXPECT_TRUE(house_scores);  // the house card scores at some point: the check above is not vacuous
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

// Look A (D-190), part 2: the unit the game is busy with, for the board's amber ring and tag.
TEST(D190_BusyUnit, TheMovingUnitThenNoneBetweenUnits) {
    GameState gs = wh40k::test::load_v1_scenario();
    start_game(gs);
    while (!(gs.flow.stage == Stage::MoveUnits && turn_side(gs) == Side::A)) {
        apply_action(gs, wh40k::test::decider(gs), legal_actions(gs, wh40k::test::decider(gs)).front());
    }
    EXPECT_FALSE(busy_unit(gs).has_value());  // no unit selected yet
    const UnitId marines = gs.units[0].id;
    ASSERT_TRUE(apply_action(gs, Side::A, action::StartMove{marines, MoveType::Normal}).size() > 0);
    const std::optional<BusyUnit> busy = busy_unit(gs);
    ASSERT_TRUE(busy.has_value());
    EXPECT_EQ(busy->unit, marines);
    EXPECT_EQ(busy->doing, "Moving");
}

// Look A (D-190), part 2 (Joe's playtest): once a charge target is picked, the line names it and says to declare, and
// the other units the charge can still take are named.
TEST(D190_ChargePicker, APickedTargetLocksTheLineAndNamesTheUnitsThatCanBeAdded) {
    GameState gs = wh40k::test::load_v1_scenario();
    start_game(gs);
    while (!(gs.flow.stage == Stage::Charge && turn_side(gs) == Side::A)) {
        apply_action(gs, wh40k::test::decider(gs), legal_actions(gs, wh40k::test::decider(gs)).front());
    }
    for (auto& m : gs.units[1].models) m.position.y -= wh40k::test::in(3);
    const UnitId marines = gs.units[0].id;
    const UnitId gants = gs.units[1].id;
    ScriptedDice dice{6, 6};
    apply_action(gs, Side::A, action::DeclareCharge{marines}, dice);
    // A second option with one unit more (the board reads the options only; the marines stand in for a second
    // enemy unit, which this scenario doesn't have).
    std::vector<GameAction> legal = legal_actions(gs, Side::A);
    legal.push_back(action::StartChargeMove{marines, {gants, marines}});
    BoardInteraction board(gs, legal);
    EXPECT_EQ(board.prompt(gs), "Pick the enemy units to charge");
    EXPECT_FALSE(board.target_choice_ready());
    const ClickResult c = board.click(gs, gants);
    EXPECT_FALSE(c.submit.has_value());  // a bigger option is left: wait for the declaration
    EXPECT_TRUE(board.target_choice_ready());
    EXPECT_EQ(board.prompt(gs), unit_display_name(gs, gants) + ": press Charge to declare");
    EXPECT_EQ(board.addable_targets(), (std::vector<UnitId>{marines}));
    EXPECT_NE(board.hint(gs).find("You can also add " + unit_display_name(gs, marines)), std::string::npos)
        << board.hint(gs);
}

// Look A (D-190), part 2: a hovered weapon choice is drawn before it is picked, one line per model and target (the
// review's finding 5), and nothing for an action that makes no attacks.
TEST(D190_FireLines, OneLinePerModelAndTargetWithItsWeapon) {
    const GameState gs = wh40k::test::load_v1_scenario();
    const Unit& marines = gs.units[0];
    ASSERT_GE(marines.models.size(), 2u);
    const UnitId gants = gs.units[1].id;
    const ModelId first = marines.models[0].id;
    const ModelId second = marines.models[1].id;
    action::Shoot shoot{marines.id, ShootingType::Normal, {}};
    shoot.shots.push_back(ShotDeclaration{first, 0, 0, gants});
    shoot.shots.push_back(ShotDeclaration{first, 0, 0, gants});  // a second profile of the same weapon: one line
    shoot.shots.push_back(ShotDeclaration{second, 0, 0, marines.id});
    const std::vector<FireLine> lines = fire_lines(gs, shoot);
    ASSERT_EQ(lines.size(), 2u);
    EXPECT_EQ(lines[0].model, first);
    EXPECT_EQ(lines[0].target, gants);
    EXPECT_EQ(lines[0].weapon, marines.models[0].weapons[0].name);
    EXPECT_EQ(lines[1].target, marines.id);
    EXPECT_TRUE(fire_lines(gs, action::StartMove{marines.id, MoveType::Normal}).empty());
}

// Look A (D-190), part 3: a long list of answers grouped by the part before ": " (the playability review's finding 10).
TEST(D190_ChoiceGroups, ALongListGroupsByHeadingAndKeepsTheRestAsTheyWere) {
    const std::vector<std::string> labels{"Use none",
                                          "STRAT (1 CP): Termagants 1",
                                          "STRAT (1 CP): Genestealers 2",
                                          "STRAT (0 CP, Will): Genestealers 2",
                                          "STRAT (1 CP): Hive Tyrant 5",
                                          "Use Shadow in the Warp",
                                          "OTHER (1 CP): Tyrannofex 6"};
    const std::vector<ChoiceGroup> g = group_choices(labels);
    ASSERT_EQ(g.size(), 5u);
    EXPECT_EQ(g[0].heading, "");
    EXPECT_EQ(g[0].items, (std::vector<std::string>{"Use none"}));
    EXPECT_EQ(g[1].heading, "STRAT (1 CP)");
    EXPECT_EQ(g[1].indices, (std::vector<std::size_t>{1, 2, 4}));
    EXPECT_EQ(g[1].items, (std::vector<std::string>{"Termagants 1", "Genestealers 2", "Hive Tyrant 5"}));
    EXPECT_EQ(g[2].heading, "");  // a heading no other label shares stays whole
    EXPECT_EQ(g[2].items.front(), "STRAT (0 CP, Will): Genestealers 2");
    EXPECT_EQ(g[3].items.front(), "Use Shadow in the Warp");
    EXPECT_EQ(g[4].items.front(), "OTHER (1 CP): Tyrannofex 6");
    // A short list is shown as it was.
    const std::vector<ChoiceGroup> short_list = group_choices({"A: x", "A: y"});
    ASSERT_EQ(short_list.size(), 2u);
    EXPECT_EQ(short_list[0].heading, "");
    EXPECT_EQ(short_list[0].items.front(), "A: x");
}

// Look A (D-190, part 4): no rule codes or Appendix tags in what the player reads, and a reason reads as a sentence.
TEST(D190_PlainText, TheAppendixTagAndARuleCodePrefixGo) {
    EXPECT_EQ(plain_text_codes("[Appendix: Destroyed] the Legionary of Legionaries 1"), "the Legionary of Legionaries 1");
    EXPECT_EQ(plain_text_codes("D-084: battle round 5 has ended"), "battle round 5 has ended");
    EXPECT_EQ(sentence(plain_text_codes("D-084: battle round 5 has ended")), "Battle round 5 has ended");
    EXPECT_EQ(sentence(""), "");
}

// Look A (D-190, part 4): a move type in the player's words, never core's identifier.
TEST(D190_PlainText, MoveTypesReadAsWords) {
    EXPECT_EQ(move_type_words(MoveType::RemainStationary), "Remain stationary");
    EXPECT_EQ(move_type_words(MoveType::FallBack), "Fall back");
    EXPECT_EQ(move_type_words(MoveType::PileIn), "Pile-in");
    EXPECT_EQ(move_type_words(MoveType::Normal), "Normal");
}

// Look A (D-190, part 5): the scores' line.
TEST(D190_UnitScores, TheLineNamesEachScoreOutOfTen) {
    EXPECT_EQ(unit_scores_line(UnitScores{4, std::nullopt, 7}),
              "Shooting 4/10  \u00b7  Melee -  \u00b7  Toughness 7/10");
    EXPECT_NE(unit_scores_explained().find("out of 10"), std::string::npos);
}

// Look A part 8 (D-190): an active card's ways to score this battle round, each with its status. A row "on track"
// gives what core's evaluate_block gives it now; "at risk" scores in its player's turn and gives nothing now; a card no
// longer active has no rows; the brief drops the VP the panel shows beside it.
TEST(D190_MissionRows, EachRowsStatusFollowsWhatItWouldGiveNow) {
    const Timeline t = m134_timeline();
    ASSERT_TRUE(t.error().empty()) << t.error();
    std::size_t rows = 0;
    bool on_track = false;
    bool at_risk = false;
    for (std::size_t f = 0; f < t.size(); f += 25) {
        const GameState& gs = t.frame(f).state;
        const std::optional<MissionPanelView> view = mission_panel_view(gs);
        if (!view) continue;
        for (const SideMissionView& s : view->sides) {
            for (const std::vector<CardVpView>* cards : {&s.primaries, &s.secondaries}) {
                for (const CardVpView& c : *cards) {
                    if (!c.active || gs.flow.battle_round < 1 || gs.result) {
                        EXPECT_TRUE(c.rows.empty()) << c.name << " frame " << f;
                        continue;
                    }
                    for (const MissionRowView& r : c.rows) {
                        ++rows;
                        EXPECT_FALSE(r.text.empty());
                        EXPECT_FALSE(r.brief.empty());
                        EXPECT_EQ(r.brief.find(" VP if "), std::string::npos) << r.brief;
                        if (r.status == RowStatus::OnTrack) {
                            on_track = true;
                            EXPECT_GT(r.vp, 0) << r.text;
                        }
                        if (r.status == RowStatus::AtRisk) {
                            at_risk = true;
                            EXPECT_EQ(r.vp, 0) << r.text;
                            EXPECT_EQ(turn_side(gs), s.side) << r.text;
                        }
                        if (r.status == RowStatus::Later) EXPECT_EQ(r.vp, 0) << r.text;
                    }
                }
            }
        }
    }
    EXPECT_GT(rows, 50u);
    EXPECT_TRUE(on_track);
    EXPECT_TRUE(at_risk);
}

// D-190 part 8 (Codex on PR 201): with the session's log, a scored row shows what it gave (core's MissionVpScored for
// its card, block and row), so a card's rows add up to what the card scored this round; the tally counts every card.
TEST(D190_MissionRows, ScoredRowsShowWhatEachRowGaveFromTheLog) {
    const Timeline t = m134_timeline();
    ASSERT_TRUE(t.error().empty()) << t.error();
    std::vector<LogEntry> log;
    std::size_t scored_rows = 0;
    for (std::size_t f = 0; f < t.size(); ++f) {
        log.push_back(LogEntry{t.frame(f).label, t.frame(f).events});
        const GameState& gs = t.frame(f).state;
        const std::optional<MissionPanelView> view = mission_panel_view(gs, &log);
        if (!view || gs.flow.battle_round < 1 || gs.result) continue;
        const std::size_t r = static_cast<std::size_t>(gs.flow.battle_round - 1);
        for (const SideMissionView& s : view->sides) {
            int round_vp = 0;
            for (const ScoringCard& c : gs.mission->cards) {
                if (c.side == s.side && r < c.vp_by_round.size()) round_vp += c.vp_by_round[r];
            }
            EXPECT_EQ(s.scored_this_round, round_vp) << "frame " << f;
            for (const std::vector<CardVpView>* cards : {&s.primaries, &s.secondaries}) {
                for (const CardVpView& c : *cards) {
                    int rows_vp = 0;
                    bool any_passed = false;
                    for (const MissionRowView& row : c.rows) {
                        if (row.status != RowStatus::Scored) continue;
                        ++scored_rows;
                        any_passed = true;
                        EXPECT_GT(row.vp, 0) << row.text;
                        rows_vp += row.vp;
                    }
                    if (any_passed && r < c.vp_by_round.size()) {
                        EXPECT_LE(rows_vp, c.vp_by_round[r]) << c.name << " frame " << f;
                    }
                }
            }
        }
    }
    EXPECT_GT(scored_rows, 0u);
}

// D-190 part 8 (Codex on PR 201): a side's open VP share the allowances, as score_block applies them: each source's
// battle and battle-round caps across its cards, a card's cap across its blocks. With the caps cut to 2 VP a source,
// no side shows more than 2 VP open from either source, and a row that can gain nothing is never "at risk".
TEST(D190_MissionRows, OpenRowsShareTheSourceAllowanceAcrossCards) {
    const Timeline t = m134_timeline();
    ASSERT_TRUE(t.error().empty()) << t.error();
    std::size_t capped_frames = 0;
    for (std::size_t f = 0; f < t.size(); f += 5) {
        GameState gs = t.frame(f).state;
        if (!gs.mission || gs.flow.battle_round < 1 || gs.result) continue;
        // Room for 2 VP more from each source this battle round, for the side that has scored the most.
        std::array<std::array<int, 2>, 2> used{};  // [side][primary, secondary] scored this round
        const std::size_t r = static_cast<std::size_t>(gs.flow.battle_round - 1);
        for (const ScoringCard& c : gs.mission->cards) {
            if (r < c.vp_by_round.size()) used[side_index(c.side)][c.kind == CardKind::Primary ? 0 : 1] += c.vp_by_round[r];
        }
        const int top = std::max({used[0][0], used[0][1], used[1][0], used[1][1]});
        gs.mission->vp_caps.primary.round = top + 2;
        gs.mission->vp_caps.secondary.round = top + 2;
        const std::optional<MissionPanelView> view = mission_panel_view(gs);
        ASSERT_TRUE(view.has_value());
        for (const SideMissionView& s : view->sides) {
            const std::size_t si = side_index(s.side);
            int open_primary = 0;
            int open_secondary = 0;
            for (const CardVpView& c : s.primaries) {
                for (const MissionRowView& row : c.rows) open_primary += row.status == RowStatus::OnTrack ? row.vp : 0;
            }
            for (const CardVpView& c : s.secondaries) {
                for (const MissionRowView& row : c.rows) open_secondary += row.status == RowStatus::OnTrack ? row.vp : 0;
            }
            EXPECT_LE(open_primary, top + 2 - used[si][0]) << "frame " << f;
            EXPECT_LE(open_secondary, top + 2 - used[si][1]) << "frame " << f;
            if (open_primary + open_secondary > 0) ++capped_frames;
        }
    }
    EXPECT_GT(capped_frames, 0u);
}

// D-190 part 10: the "AGAINST" block reads the target's own characteristics and core's destroy_value.
TEST(D190_TargetPanel, ReadsTheTargetAndWhatDestroyingItIsWorth) {
    const Timeline t = m134_timeline();
    ASSERT_TRUE(t.error().empty()) << t.error();
    const GameState& gs = t.frame(t.size() / 2).state;
    std::size_t checked = 0;
    for (const Unit& u : gs.units) {
        if (u.models.empty()) continue;
        const std::optional<TargetPanelView> v = target_panel_view(gs, u.id, std::nullopt);
        ASSERT_TRUE(v.has_value());
        EXPECT_EQ(v->models, static_cast<int>(u.models.size()));
        EXPECT_GT(v->toughness, 0);
        EXPECT_GT(v->wounds, 0);
        EXPECT_GE(v->wounds_left, v->models);
        EXPECT_EQ(v->vp_if_destroyed, destroy_value(gs, opponent(u.side), u.id, std::nullopt));
        ++checked;
    }
    EXPECT_GT(checked, 0u);
    EXPECT_FALSE(target_panel_view(gs, UnitId{999999}, std::nullopt).has_value());
}

// D-190 part 11: the Command phase's plan reads the panel's rows: what scores as the phase ends (on track), the rows to
// do this turn (at risk, with the VP their words state) and to keep (on track at the end of the turn), and the opponent's
// cards that would score.
TEST(D190_CommandPlan, ThePlanIsTheRowsOfThisTurn) {
    const Timeline t = m134_timeline();
    ASSERT_TRUE(t.error().empty()) << t.error();
    std::size_t items = 0;
    for (std::size_t f = 0; f < t.size(); f += 10) {
        const GameState& gs = t.frame(f).state;
        if (phase_of(gs.flow.stage) != Phase::Command || gs.result) continue;
        const std::optional<MissionPanelView> view = mission_panel_view(gs);
        if (!view) continue;
        const Side side = turn_side(gs);
        const std::vector<CardForecast> forecasts = card_forecasts(gs);
        const CommandPlan plan = command_plan(gs, *view, side, forecasts);
        int phase_end = 0;
        for (const std::vector<CardVpView>* cards : {&view->sides[side_index(side)].primaries,
                                                     &view->sides[side_index(side)].secondaries}) {
            for (const CardVpView& c : *cards) {
                for (const MissionRowView& r : c.rows) {
                    if (r.status == RowStatus::OnTrack && r.when.find("Command phase") != std::string::npos) {
                        phase_end += r.vp;
                    }
                }
            }
        }
        EXPECT_EQ(plan.phase_end_vp, phase_end) << "frame " << f;
        bool keeping = false;
        for (const PlanItem& item : plan.plan) {
            ++items;
            EXPECT_FALSE(item.text.empty());
            EXPECT_NE(item.text.rfind("Or: ", 0), 0u) << item.text;  // an item stands alone
            if (item.keep) keeping = true;
            if (!item.keep && !item.warning) EXPECT_FALSE(keeping) << "the rows to do come before the rows to keep";
            if (item.warning) EXPECT_NE(item.text.find("They score"), std::string::npos);
        }
    }
    EXPECT_GT(items, 0u);
}

// Look A (D-190, layout pass 2): a row's brief in the mockups' short words; the whole wording stays its text.
TEST(D190_MissionRows, BriefsUseTheShortWords) {
    EXPECT_EQ(short_words("You control at least one central objective"), "Hold a central objective");
    EXPECT_EQ(short_words("You control at least one expansion objective"), "Hold an expansion objective");
    EXPECT_EQ(short_words("You control two or more objectives in No Man's Land"), "Hold 2+ objectives in No Man's Land");
    EXPECT_EQ(short_words("You control your opponent's home objective"), "Hold their home objective");
    EXPECT_EQ(short_words("There is exactly one objective cleansed this turn"), "Exactly one objective cleansed this turn");
    EXPECT_EQ(short_words("there are no expansion objectives you don't control"), "no expansion objectives you don't control");
    EXPECT_EQ(short_words("there is at least one of your units within 6\" of the centre"),
              "at least one of your units within 6\" of the centre");
}

// Look A (D-190, layout pass 2): a row's brief starts with "Hold", not "You hold".
TEST(D190_MissionRows, ABriefStartsWithHold) {
    EXPECT_EQ(short_words("you control at least one central objective"), "hold a central objective");
}

// ==== D-190 part 23 (the review of 2026-12-26) ====

// The move card: its checks are open before anything moves, then ticked or crossed by core's own reasons.
TEST(D190_MoveCard, TheChecksAreCoresReasonsSortedByWhatTheyAreAbout) {
    const Timeline t = m134_timeline();
    ASSERT_TRUE(t.error().empty()) << t.error();
    std::size_t open = 0;
    std::size_t good = 0;
    std::size_t bad = 0;
    for (std::size_t f = 0; f < t.size(); ++f) {
        const GameState& gs = t.frame(f).state;
        const std::optional<MoveCard> card = move_card(gs);
        const bool moving = gs.pending && std::holds_alternative<decision::MoveModels>(gs.pending->kind);
        EXPECT_EQ(card.has_value(), moving && gs.flow.move.has_value()) << "frame " << f;
        if (!card) continue;
        EXPECT_FALSE(card->heading.empty());
        EXPECT_EQ(card->started, !gs.flow.move->paths.empty());
        EXPECT_EQ(card->problems, move_end_problems(gs));
        std::size_t crossed = 0;
        for (const MoveCheck& c : card->checks) {
            EXPECT_EQ(c.text.find("D-0"), std::string::npos) << c.text;
            if (c.state == CheckState::Open) ++open;
            if (c.state == CheckState::Good) ++good;
            if (c.state == CheckState::Bad && c.text.find("points") == std::string::npos) ++crossed;
            if (!card->started) EXPECT_EQ(c.state, CheckState::Open) << c.text;
        }
        // Once a model has moved, a problem always crosses a check, and only a problem does.
        if (card->started) EXPECT_EQ(crossed > 0, !card->problems.empty()) << "frame " << f;
        bad += crossed;
    }
    EXPECT_GT(open, 0u);
    EXPECT_GT(good, 0u);
    EXPECT_GT(bad, 0u);
}

// D-190 part 30: the card while a model is dragged is the one it has once the model is let go there.
TEST(D190_MoveCard, TheChecksFollowTheDrag) {
    const Timeline t = m134_timeline();
    ASSERT_TRUE(t.error().empty()) << t.error();
    std::size_t compared = 0;
    for (std::size_t f = 1; f < t.size(); ++f) {
        const GameState& before = t.frame(f - 1).state;
        const GameState& after = t.frame(f).state;
        if (!before.flow.move || !after.flow.move || before.flow.move->paths == after.flow.move->paths) continue;
        for (const ModelPath& p : after.flow.move->paths) {
            const auto was = std::find_if(before.flow.move->paths.begin(), before.flow.move->paths.end(),
                                          [&](const ModelPath& x) { return x.model == p.model; });
            const std::size_t points = was != before.flow.move->paths.end() ? was->points.size() : 1;
            if (p.points.size() != points + 1 || !p.facings.empty()) continue;  // moved now, in one straight line
            EXPECT_EQ(move_card(before, {{p.model, p.points.back()}}), move_card(after)) << "frame " << f;
            ++compared;
        }
    }
    EXPECT_GT(compared, 10u);
}

// ... and it says what core would refuse: too far.
TEST(D190_MoveCard, ADragTooFarIsCrossed) {
    const Timeline t = m134_timeline();
    ASSERT_TRUE(t.error().empty()) << t.error();
    for (std::size_t f = 0; f < t.size(); ++f) {
        const GameState& gs = t.frame(f).state;
        if (!gs.flow.move || !gs.flow.move->paths.empty() || !move_card(gs)) continue;
        const Model& m = gs.find_unit(gs.flow.move->unit)->models.front();
        const Position far_off{m.position.x + 700.0f, m.position.y, 0.0f};
        const std::optional<MoveCard> card = move_card(gs, {{m.id, far_off}});
        ASSERT_TRUE(card);
        EXPECT_EQ(card->checks.front().state, CheckState::Bad);
        EXPECT_FALSE(card->checks.front().detail.empty());
        return;
    }
    FAIL() << "no move";
}

// ... for the side that moves, also when it isn't the active one: a scout move of the second player's (24.32).
TEST(D190_MoveCard, ADragOfTheSecondPlayersScoutMoveIsJudgedForItsSide_2432) {
    GameState gs = wh40k::test::load_v1_scenario();
    const auto second = std::find_if(gs.units.begin(), gs.units.end(), [&](const Unit& u) { return u.side != gs.first_turn; });
    ASSERT_NE(second, gs.units.end());
    const UnitId unit = second->id;
    const Side side = second->side;
    second->abilities.push_back(make_ability_text("Scouts 6\"", "stand-in"));
    (void)start_game(gs);
    ASSERT_TRUE(validate_action(gs, side, action::StartScoutMove{unit}).ok());
    (void)apply_action(gs, side, action::StartScoutMove{unit});
    ASSERT_NE(active_side(gs), gs.pending->side);
    std::size_t legal = 0;
    for (const float dx : {-25.4f, 25.4f}) {
        for (const float dy : {-25.4f, 25.4f}) {
            const Model& m = gs.find_unit(unit)->models.front();
            const Position to{m.position.x + dx, m.position.y + dy, 0.0f};
            const action::ProposeModelMove move{m.id, {to}};
            if (!validate_action(gs, side, move).ok()) continue;
            ++legal;
            GameState moved = gs;
            (void)apply_action(moved, side, move);
            EXPECT_EQ(move_card(gs, {{m.id, to}}), move_card(moved));
        }
    }
    EXPECT_GT(legal, 0u);
}

// ... and a charge's model that would end no closer crosses what the move's end has to be, not "No model on another"
// (11.04): the checks are the coherency's, the bases' and the end's, after the distance's.
TEST(D190_MoveCard, ADragAwayFromTheTargetCrossesTheEndNotTheBases_1104) {
    const Timeline t = m134_timeline();
    ASSERT_TRUE(t.error().empty()) << t.error();
    std::size_t seen = 0;
    for (std::size_t f = 0; f < t.size(); ++f) {
        const GameState& gs = t.frame(f).state;
        if (!gs.flow.move || gs.flow.move->type != MoveType::Charge || !gs.flow.move->paths.empty() || !move_card(gs)) continue;
        for (const Model& m : gs.find_unit(gs.flow.move->unit)->models) {
            for (const float d : {-12.7f, 12.7f}) {
                const Position to{m.position.x, m.position.y + d, 0.0f};
                const ValidationResult r = validate_action(gs, gs.pending->side, action::ProposeModelMove{m.id, {to}});
                if (r.reasons.size() != 1 || r.reasons.front().rfind("11.04: model", 0) != 0) continue;
                const std::optional<MoveCard> card = move_card(gs, {{m.id, to}});
                ASSERT_TRUE(card);
                ASSERT_GE(card->checks.size(), 4u);
                EXPECT_NE(card->checks[3].detail.find("closer"), std::string::npos) << card->checks[3].detail;
                EXPECT_EQ(card->checks[2].detail.find("closer"), std::string::npos) << card->checks[2].detail;
                ++seen;
            }
        }
    }
    EXPECT_GT(seen, 0u);
}

// ... and a drag's distance is judged by the M the model has where it stands, as core judges the drop, not by the M it
// would have where it is dropped: an enemy aura (22.01) of -2" to M that it is dragged into or out of.
TEST(D190_MoveCard, ADragIntoOrOutOfAnAuraOnMIsJudgedWhereTheModelStands_2201) {
    using wh40k::test::unit_json;
    for (const bool into : {true, false}) {
        nlohmann::json scenario = wh40k::test::with_stock_rules(wh40k::test::small_battle(
            {unit_json("chaos_chaos_space_marines/legionaries.json",
                       {{"Aspiring Champion", 1, {"Close combat weapon", "Bolt pistol", "Boltgun"}},
                        {"Legionary w/ boltgun", 4, {"Boltgun", "Bolt pistol", "Close combat weapon"}}},
                       30.0f)},
            {unit_json("tyranids/termagants.json", {{"Termagants", 10, {"Fleshborer", "Chitinous claws and teeth"}}}, 20.0f)}));
        wh40k::test::add_test_record(scenario, Side::B, "d190_quagmire", {"Termagants"});
        GameState gs = wh40k::test::build(scenario);
        Unit& gants = wh40k::test::unit_with(gs, Side::B, "Termagants");
        Unit& legion = wh40k::test::unit_with(gs, Side::A, "Aspiring Champion");
        const UnitId mover = legion.id;
        gants.models.resize(1);
        legion.models.resize(1);
        gants.models.front().position = Position{inches_to_mm(20.0f), inches_to_mm(30.0f), 0.0f};
        // About 9" from the Termagant, or 4": outside its aura, or within it.
        legion.models.front().position = Position{inches_to_mm(20.0f), inches_to_mm(into ? 20.0f : 25.0f), 0.0f};
        (void)start_game(gs);
        const GameAction start = action::StartMove{mover, MoveType::Normal, std::nullopt};
        for (int i = 0; i < 50 && !validate_action(gs, Side::A, start).ok(); ++i) {
            const std::vector<GameAction> legal = legal_actions(gs, gs.pending->side);
            ASSERT_FALSE(legal.empty());
            (void)apply_action(gs, gs.pending->side, legal.front());
        }
        ASSERT_TRUE(validate_action(gs, Side::A, start).ok());
        (void)apply_action(gs, Side::A, start);
        const Model& m = gs.find_unit(mover)->models.front();
        const Position to{m.position.x, m.position.y + inches_to_mm(into ? 5.0f : -5.0f), 0.0f};
        ASSERT_EQ(validate_action(gs, Side::A, action::ProposeModelMove{m.id, {to}}).ok(), into);  // M 6", and 4" in it
        const std::optional<MoveCard> card = move_card(gs, {{m.id, to}});
        ASSERT_TRUE(card);
        EXPECT_EQ(card->checks.front().state, into ? CheckState::Good : CheckState::Bad) << card->checks.front().text;
    }
}

// The move's worth reads who would hold each objective where the models stand now, not the control stored as the last
// phase ended (14.02): a unit moved onto an objective its side doesn't hold yet is told it scores.
TEST(D190_MoveCard, MovingOntoAnObjectiveScoresBeforeThePhaseEnds_1402) {
    const Timeline t = m134_timeline();
    ASSERT_TRUE(t.error().empty()) << t.error();
    std::size_t taken = 0;
    for (std::size_t f = 0; f < t.size(); ++f) {
        const GameState& gs = t.frame(f).state;
        const std::optional<MoveCard> card = move_card(gs);
        if (!card || !card->started || !card->problems.empty()) continue;
        const Unit& unit = *gs.find_unit(card->unit);
        if (turn_side(gs) != unit.side) continue;
        const bool scores = std::any_of(card->checks.begin(), card->checks.end(),
                                        [](const MoveCheck& c) { return c.state == CheckState::Points; });
        // The objectives this side would take with the models where they stand, and doesn't control yet.
        const bool takes = std::any_of(
            gs.mission->objectives.begin(), gs.mission->objectives.end(), [&](const ObjectiveArea& area) {
                return area.controller != unit.side &&
                       determine_control(area, level_of_control(gs, area), true).controller == unit.side;
            });
        if (scores && takes) ++taken;
    }
    EXPECT_GT(taken, 0u);
}

// Codex on PR 215: the cards of one source share its cap, so a move is never told more than they can score together.
TEST(D190_MoveCard, TheMovesWorthKeepsTheCapsTheCardsShare) {
    const Timeline t = m134_timeline();
    ASSERT_TRUE(t.error().empty()) << t.error();
    std::size_t capped = 0;
    for (std::size_t f = 0; f < t.size(); ++f) {
        GameState gs = t.frame(f).state;
        const std::optional<MoveCard> plain = move_card(gs);
        if (!plain || !plain->started) continue;
        const Side side = gs.find_unit(plain->unit)->side;
        // Every card of this side twice, and room for 1 VP more this battle round from each source.
        std::array<int, 2> used{};
        const std::size_t r = static_cast<std::size_t>(gs.flow.battle_round - 1);
        const std::vector<ScoringCard> cards = gs.mission->cards;
        for (const ScoringCard& c : cards) {
            if (c.side != side) continue;
            ScoringCard again = c;
            again.vp_by_round.clear();
            gs.mission->cards.push_back(again);
            if (r < c.vp_by_round.size()) used[c.kind == CardKind::Primary ? 0 : 1] += c.vp_by_round[r];
        }
        gs.mission->vp_caps.primary.round = used[0] + 1;
        gs.mission->vp_caps.secondary.round = used[1] + 1;
        const std::optional<MoveCard> card = move_card(gs);
        ASSERT_TRUE(card.has_value());
        for (const MoveCheck& c : card->checks) {
            if (c.state != CheckState::Points) continue;
            const std::size_t arrow = c.detail.find("\u2192 ");
            ASSERT_NE(arrow, std::string::npos) << c.detail;
            EXPECT_LE(std::stoi(c.detail.substr(arrow + std::string("\u2192 ").size())), 2) << "frame " << f << ": " << c.detail;
            ++capped;
        }
    }
    EXPECT_GT(capped, 0u);
}

TEST(D190_PlainText, AnArrowIsDrawnAsOne) {
    EXPECT_EQ(plain_text("Save 3+ -> 4+"), "Save 3+ \u2192 4+");
}

TEST(D190_MissionRows, TheOpenVpIsTheBestOfEachGroupOfAlternatives) {
    const auto row = [](RowStatus status, const char* text, int vp, const char* offer) {
        MissionRowView r;
        r.status = status;
        r.text = text;
        r.vp = vp;
        r.offer = offer;
        return r;
    };
    // Two alternatives count once, at the better one; what is scored or comes later isn't open; "5 ea" is one item's.
    EXPECT_EQ(open_vp({row(RowStatus::AtRisk, "exactly one", 0, "2"), row(RowStatus::AtRisk, "or instead: two", 0, "5")}), 5);
    EXPECT_EQ(open_vp({row(RowStatus::OnTrack, "a", 4, "3"), row(RowStatus::AtRisk, "b", 0, "5 ea"),
                       row(RowStatus::Scored, "c", 3, "3"), row(RowStatus::Later, "d", 0, "8")}),
              9);
    EXPECT_EQ(open_vp({}), 0);
}

TEST(D190_MissionRows, ARowAtRiskSaysItsVpAndWhoHoldsItsObjectives) {
    const Timeline t = m134_timeline();
    int offers = 0;
    int reasons = 0;
    for (std::size_t f = 0; f < t.size(); f += 40) {
        const GameState& gs = t.frame(f).state;
        const std::optional<MissionPanelView> view = mission_panel_view(gs);
        if (!view) continue;
        for (const SideMissionView& side : view->sides) {
            for (const CardVpView& c : side.primaries) {
                for (const MissionRowView& r : c.rows) {
                    if (r.status != RowStatus::AtRisk) continue;
                    if (!r.offer.empty()) {
                        ++offers;
                        EXPECT_TRUE(r.offer[0] >= '1' && r.offer[0] <= '9') << r.offer;
                        EXPECT_EQ(r.offer.find("VP"), std::string::npos) << r.offer;
                    }
                    EXPECT_EQ(r.reason.empty(), r.objectives.empty()) << r.reason;
                    if (!r.reason.empty()) ++reasons;
                }
            }
        }
    }
    EXPECT_GT(offers, 0);
    EXPECT_GT(reasons, 0);
}

// The rows at risk share what the source's caps leave, so "open" is never more than the cards can score.
TEST(D190_MissionRows, TheOpenVpStaysWithinTheCaps) {
    const Timeline t = m134_timeline();
    int open_rows = 0;
    for (std::size_t f = 0; f < t.size(); f += 40) {
        GameState gs = t.frame(f).state;
        if (!gs.mission || gs.result || gs.flow.battle_round < 1) continue;
        const std::size_t r = static_cast<std::size_t>(gs.flow.battle_round - 1);
        for (const Side side : {Side::A, Side::B}) {
            int used = 0;
            for (const ScoringCard& c : gs.mission->cards) {
                if (c.side == side && c.kind == CardKind::Primary && r < c.vp_by_round.size()) used += c.vp_by_round[r];
            }
            GameState capped = gs;
            capped.mission->vp_caps.primary.round = used + 1;  // room for 1 VP more this battle round
            const std::optional<MissionPanelView> view = mission_panel_view(capped);
            ASSERT_TRUE(view.has_value());
            int open = 0;
            for (const CardVpView& c : view->sides[side_index(side)].primaries) open += open_vp(c.rows);
            EXPECT_LE(open, 1) << "frame " << f;
            open_rows += open;
        }
    }
    EXPECT_GT(open_rows, 0);
}

// A row whose moment has passed this battle round (the end of the Command phase, later in that turn) offers no VP.
TEST(D190_MissionRows, ARowWhoseMomentHasPassedOffersNothing) {
    const Timeline t = m134_timeline();
    int passed = 0;
    for (std::size_t f = 0; f < t.size(); f += 40) {
        const GameState& gs = t.frame(f).state;
        const Phase phase = phase_of(gs.flow.stage);
        if (phase == Phase::None || phase == Phase::Command) continue;
        const std::optional<MissionPanelView> view = mission_panel_view(gs);
        if (!view) continue;
        for (const CardVpView& c : view->sides[side_index(turn_side(gs))].primaries) {
            for (const MissionRowView& r : c.rows) {
                if (r.when != "end of your Command phase") continue;
                EXPECT_TRUE(r.offer.empty()) << "frame " << f << ": " << r.text << " offers " << r.offer;
                ++passed;
            }
        }
    }
    EXPECT_GT(passed, 0);
}

// 14.02: an objective neither player controls may be contested, so its row never says it is empty.
TEST(D190_MissionRows, AnObjectiveNobodyControlsIsHeldByNobody) {
    const Timeline t = m134_timeline();
    int nobody = 0;
    for (std::size_t f = 0; f < t.size(); f += 40) {
        GameState gs = t.frame(f).state;
        if (!gs.mission) continue;
        for (ObjectiveArea& o : gs.mission->objectives) o.controller.reset();
        const std::optional<MissionPanelView> view = mission_panel_view(gs);
        if (!view) continue;
        for (const SideMissionView& side : view->sides) {
            for (const CardVpView& c : side.primaries) {
                for (const MissionRowView& r : c.rows) {
                    if (r.reason.empty()) continue;
                    EXPECT_EQ(r.reason.rfind("Nobody holds ", 0), 0u) << r.reason;
                    ++nobody;
                }
            }
        }
    }
    EXPECT_GT(nobody, 0);
}

TEST(D190_Colours, TheScreensDrawASideInTheMockupsColours) {
    EXPECT_EQ(look_rgb(Side::A), (Rgb{91, 147, 211}));
    EXPECT_EQ(look_rgb(Side::B), (Rgb{208, 88, 60}));
}
