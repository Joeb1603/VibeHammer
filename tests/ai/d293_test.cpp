// D-293 (the playtest of 2026-12-26): the bot's secondary cards and charges. What destroying an enemy unit scores on the
// cards (core::kill_values) counts in the shooting aim and the charges (`kill_cards`), and the charge decisions
// weigh our own losses as the move score does (`charge_aggression`), and a mission-pack game is played aggressively (`mission_weights`). Each is a key of MoveWeights; at 0 as before.

#include <gtest/gtest.h>

#include <algorithm>
#include <span>
#include <string>
#include <variant>
#include <vector>

#include "bot_configs.hpp"
#include "core/data/scenario_loader.hpp"
#include "core/data/primary_cards.hpp"
#include "core/data/secondary_cards.hpp"
#include "core/engine/action_forecast.hpp"
#include "core/engine/engine.hpp"
#include "core/rules/characteristics.hpp"
#include "core/rules/scoring_forecast.hpp"
#include "core/rules/secondaries.hpp"
#include "fallback.hpp"
#include "analysis/odds.hpp"
#include "normal/card_picks.hpp"
#include "normal/charge.hpp"
#include "normal/fight.hpp"
#include "normal/mission_values.hpp"
#include "normal/move_score.hpp"
#include "normal/normal_bot.hpp"
#include "normal/shooting.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::ai;
using namespace wh40k::ai::normal;
using wh40k::test::in;
using wh40k::test::repo_root;

namespace {

constexpr const char* kCardFixture = "tests/data/scenarios/m128_cards_44x60.json";

std::vector<UnitId> units_of(const GameState& gs, Side side) {
    std::vector<UnitId> out;
    for (const Unit& u : gs.units) {
        if (u.side == side) out.push_back(u.id);
    }
    return out;
}

// Every model of the unit in rows of five centred on (x", y"), 0.25" apart (as D-182's tests).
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

// The card fixture at Side A's first Shoot step, Side A's units in its deployment zone, Side B's at y 52" and 47"
// (D-182's way), with no secondary card active.
GameState fixture() {
    GameState gs = load_scenario(repo_root() / kCardFixture, repo_root());
    (void)start_game(gs);
    for (int guard = 0; guard < 64 && gs.pending && std::holds_alternative<decision::DeployUnits>(gs.pending->kind);
         ++guard) {
        (void)apply_action(gs, gs.pending->side, legal_actions(gs, gs.pending->side).front());
    }
    (void)wh40k::test::skip_scout_moves(gs);
    wh40k::test::play_neutral_until(gs, [](const GameState& g) {
        return g.flow.stage == Stage::Shoot && turn_side(g) == Side::A;
    });
    EXPECT_EQ(gs.flow.stage, Stage::Shoot);
    std::size_t i = 0;
    for (const UnitId id : units_of(gs, Side::A)) put(gs, id, 6.0f + 8.0f * static_cast<float>(i++), 5.0f);
    i = 0;
    for (const UnitId id : units_of(gs, Side::B)) {
        put(gs, id, 6.0f + 8.0f * static_cast<float>(i % 4), i < 4 ? 52.0f : 47.0f);
        ++i;
    }
    for (ObjectiveArea& o : gs.mission->objectives) o.controller.reset();
    std::erase_if(gs.mission->cards, [](const ScoringCard& c) { return c.kind == CardKind::Secondary; });
    if (!gs.mission->secondaries) gs.mission->secondaries.emplace();
    return gs;
}

std::size_t activate(GameState& gs, const std::string& file, Side side = Side::A) {
    const SecondaryCardFile c = load_secondary_card(repo_root() / "data/missions/secondaries" / file);
    gs.mission->cards.push_back(secondary_scoring_card(gs, c.card, side, SecondaryMode::Tactical));
    return gs.mission->cards.size() - 1;
}

// Side A's End of Turn discard, its answers listed by hand: none, then each active card of Side A's.
// The fixture as the bot reads its cards (D-136): a mission-pack game whose units have points (the VP rate, vp_share).
GameState pack_fixture() {
    GameState gs = fixture();
    if (!gs.mission->pack) gs.mission->pack.emplace();
    for (Unit& u : gs.units) u.points = 100;
    return gs;
}

}  // namespace

TEST(D293_KillValues, NoPrisonersScoresForEveryEnemyUnit) {
    GameState gs = fixture();
    ASSERT_TRUE(gs.mission->state.has_value());
    const ForecastPoints p = forecast_points(gs);
    for (const KillValue& k : kill_values(gs, Side::A, p.now)) EXPECT_EQ(k.vp, 0) << k.unit.v;  // no card reads kills
    (void)activate(gs, "no_prisoners.json");
    const std::vector<KillValue> kills = kill_values(gs, Side::A, p.now);
    ASSERT_EQ(kills.size(), units_of(gs, Side::B).size());
    for (const KillValue& k : kills) EXPECT_EQ(k.vp, 2) << k.unit.v;
    // The opponent's view: the card is Side A's and counts Side B's units destroyed, so destroying Side A's units scores
    // neither side anything.
    for (const KillValue& k : kill_values(gs, Side::B, p.now)) EXPECT_EQ(k.vp, 0) << k.unit.v;
    // The scratch history is left as it was.
    EXPECT_TRUE(gs.mission->state->history.destroyed_units.empty());
}

TEST(D293_KillValues, BringItDownScoresOnlyForAModelOfTenWoundsOrMore) {
    GameState gs = fixture();
    (void)activate(gs, "bring_it_down.json");
    for (const KillValue& k : kill_values(gs, Side::A, forecast_points(gs).now)) {
        const Unit& u = *gs.find_unit(k.unit);
        bool big = false;
        for (const Model& m : u.models) big = big || wounds_characteristic(u, m) >= 10;
        EXPECT_EQ(k.vp, big ? 5 : 0) << u.name;
    }
}

// Surveil the Foe scores at the end of the turn for a surveilled enemy unit still on the battlefield: destroying it costs
// us that.
TEST(D293_KillValues, AUnitOurCardsScoreForWhileItStandsIsWorthLessThanNothing) {
    GameState gs = pack_fixture();
    gs.mission->cards.clear();
    const PrimaryCardFile card =
        load_primary_card(repo_root() / "data/missions/primaries/reconnaissance/surveil_the_foe.json", Side::A);
    const std::size_t first = gs.actions.size();
    attach_primary_card(gs, card);
    ASSERT_GT(gs.actions.size(), first);
    gs.flow.battle_round = 2;
    const UnitId a = units_of(gs, Side::A)[0];
    const UnitId b = units_of(gs, Side::B)[0];
    const auto worth = [&](UnitId id) {
        for (const KillValue& k : kill_values(gs, Side::A, forecast_points(gs).now, a)) {
            if (k.unit == id) return k.vp;
        }
        return 0;
    };
    const int before = worth(b);
    (void)complete_action_on_scratch(gs, a, first, MissionSubject{SubjectKind::Unit, b.v});
    EXPECT_LT(worth(b), before);
    EXPECT_LT(worth(b), 0);
}

TEST(D293_KillValues, NothingOutsideAMissionWithItsState) {
    GameState gs = fixture();
    (void)activate(gs, "no_prisoners.json");
    gs.mission->state.reset();
    for (const KillValue& k : kill_values(gs, Side::A, forecast_points(gs).now)) EXPECT_EQ(k.vp, 0);
}

// Purge and Secure scores 3 VP for a unit destroyed by a unit within range of an objective: the shooting aim reads where
// the shooter stands.
TEST(D293_KillCards, TheShootingAimReadsWhereTheShooterStands) {
    GameState gs = pack_fixture();
    const std::vector<UnitId> a = units_of(gs, Side::A);
    put(gs, a[0], 22.0f, 30.0f);  // within range of the centre; a[1] stays in its zone, off every objective
    put(gs, a[1], 14.0f, 14.0f);
    const PrimaryCardFile card =
        load_primary_card(repo_root() / "data/missions/primaries/take_and_hold/purge_and_secure.json", Side::A);
    gs.mission->cards.push_back(card.card);
    UnitId target{};
    for (const KillValue& k : kill_values(gs, Side::A, forecast_points(gs).now, a[0])) {
        if (k.vp > 0) target = k.unit;
    }
    ASSERT_NE(gs.find_unit(target), nullptr);
    analysis::OddsCache cache;
    const ShootingAim aim(cache, gs, Side::A, 0.0, nullptr, 0.0, 1.0);
    ASSERT_TRUE(aim.active());
    analysis::TargetOutcome wiped{target, {}};
    wiped.outcome.models_destroyed_pmf = {0.0, 1.0};
    const std::vector<analysis::TargetOutcome> outs{wiped};
    EXPECT_GT(aim.bonus(outs, a[0]), aim.bonus(outs, a[1]));
    EXPECT_DOUBLE_EQ(aim.bonus(outs, a[1]), aim.bonus(outs));
}

// The charger's attacks are spent once: a charge at two units counts the better one's card VP, not both.
TEST(D293_KillCards, AChargeAtTwoUnitsCountsTheBetterOneOnly) {
    GameState gs = pack_fixture();
    (void)activate(gs, "no_prisoners.json");
    const UnitId a = units_of(gs, Side::A)[0];
    put(gs, a, 22.0f, 30.0f);
    analysis::OddsCache cache;
    // Two units it can wipe out, one on each side of it.
    std::vector<UnitId> bs;
    for (const UnitId b : units_of(gs, Side::B)) {
        const GameState before = gs;
        put(gs, b, 22.0f, bs.empty() ? 33.0f : 27.0f);
        if (bs.size() < 2 && charge_kill_card_value(cache, gs, a, std::span<const UnitId>(&b, 1), 1.0) > 0.0) {
            bs.push_back(b);
        } else {
            gs = before;
        }
    }
    ASSERT_EQ(bs.size(), 2u);
    double best = 0.0;
    double sum = 0.0;
    for (const UnitId b : bs) {
        const double one = charge_kill_card_value(cache, gs, a, std::span<const UnitId>(&b, 1), 1.0);
        best = std::max(best, one);
        sum += one;
    }
    EXPECT_GT(sum, best);  // more than one of them is worth something
    EXPECT_DOUBLE_EQ(charge_kill_card_value(cache, gs, a, bs, 1.0), best);
}

TEST(D293_MissionWeights, AMissionPackGameIsPlayedAggressivelyAndAnyOtherAsBefore) {
    MoveWeights w;
    EXPECT_EQ(w.kill_cards, 1.0);
    EXPECT_EQ(w.charge_aggression, 1.0);
    const GameState pack = pack_fixture();
    EXPECT_EQ(mission_weights(pack, w).aggression, 1.0);
    EXPECT_EQ(mission_weights(pack, w).objective_charge, 1.0);
    GameState other = pack;
    other.mission->pack.reset();
    EXPECT_EQ(mission_weights(other, w).aggression, w.aggression);
    EXPECT_EQ(mission_weights(other, w).objective_charge, w.objective_charge);
    const MoveWeights older = wh40k::test::without_d293(w);
    EXPECT_EQ(mission_weights(pack, older).aggression, older.aggression);
    EXPECT_EQ(mission_weights(pack, older).objective_charge, 0.0);
}

// D-296: its pile-ins and consolidations count the objectives (D-092's objective_fight), in a mission-pack game only.
TEST(D296_MissionFight, AMissionPackGamesFightMovesCountTheObjectives) {
    const MoveWeights w;
    EXPECT_EQ(w.objective_fight, 0.0);
    const GameState pack = pack_fixture();
    EXPECT_TRUE(objective_fight_on(pack, mission_weights(pack, w)));
    EXPECT_FALSE(objective_fight_on(pack, mission_weights(pack, wh40k::test::without_d296(w))));
    GameState other = pack;
    other.mission->pack.reset();
    EXPECT_FALSE(objective_fight_on(other, mission_weights(other, w)));
    MoveWeights more = w;
    more.objective_fight = 3.0;
    EXPECT_EQ(mission_weights(pack, more).objective_fight, 3.0);
}

// D-296, 12.08: an Objective Consolidation is made although it steps into the enemy's range when the objective scores only
// as the battle ends (the terms read the scorings after this turn and the next); with no such worth it is weighed.
TEST(D296_MissionFight, AnObjectiveScoredAsTheBattleEndsIsStillConsolidatedOnto) {
    GameState gs = wh40k::test::objective_consolidation_state(2.0f);
    gs.battle_rounds = 5;
    gs.flow.battle_round = 4;
    gs.mission->pack.emplace();
    gs.mission->objectives[0].vp = {0, 0};
    // The Termagants just out of range of the Intercessors, and in range of them after the move.
    for (std::size_t i = 0; i < gs.units[1].models.size(); ++i) {
        gs.units[1].models[i].position = wh40k::test::at(1.0f + 2.0f * static_cast<float>(i), 24.0f);
    }
    // Vital Link's row at the end of the battle, of any objective (the board has no homes).
    ScoringCard card =
        load_primary_card(repo_root() / "data/missions/primaries/priority_assets/vital_link.json", Side::A).card;
    std::erase_if(card.blocks, [](const ScoringBlock& b) { return b.rows.empty() || b.rows.front().vp != 10; });
    ASSERT_EQ(card.blocks.size(), 1u);
    card.blocks[0].rows[0].test.count.objective = {};
    card.blocks[0].rows[0].test.count.objective.controlled_by = Whose::You;
    const auto consolidates = [&](const MoveWeights& given) {
        analysis::OddsCache cache;
        const std::vector<GameAction> legal = legal_actions(gs, Side::A);
        const std::optional<PolicyResult> r =
            decide_consolidation(cache, gs, Side::A, legal, 1, mission_weights(gs, given));
        return r && std::holds_alternative<action::StartConsolidation>(r->action);
    };
    const MoveWeights w;
    EXPECT_FALSE(consolidates(w));  // worth nothing at all
    gs.mission->cards.push_back(card);
    EXPECT_TRUE(consolidates(w));
    EXPECT_TRUE(consolidates(wh40k::test::without_d296(w)));
}

TEST(D293_ChargeAggression, OurLossesCountAsTheMoveScoreCountsThem) {
    MoveWeights w;
    EXPECT_DOUBLE_EQ(charge_loss_weight(w), 0.5);  // 1 - 1 x the default aggression 0.5
    w.aggression = 1.0;
    EXPECT_DOUBLE_EQ(charge_loss_weight(w), 0.0);  // the Aggressive preset
    EXPECT_DOUBLE_EQ(charge_loss_weight(wh40k::test::without_d293(w)), 1.0);
}

TEST(D293_ChargeAggression, HoldingIsWorthMoreWhenOurLossesCountLess) {
    GameState gs = fixture();
    const UnitId a = units_of(gs, Side::A)[0];
    const UnitId b = units_of(gs, Side::B)[0];
    put(gs, a, 22.0f, 26.0f);
    put(gs, b, 22.0f, 34.0f);  // 8" apart: it shoots us and may charge us
    analysis::OddsCache cache;
    const double whole = hold_value(cache, gs, a);
    EXPECT_DOUBLE_EQ(hold_value(cache, gs, a, nullptr, 1.0), whole);  // the default is as before
    EXPECT_GE(hold_value(cache, gs, a, nullptr, 0.5), whole);
    EXPECT_GE(hold_value(cache, gs, a, nullptr, 0.0), hold_value(cache, gs, a, nullptr, 0.5));
}

// In the battle's last turn no exchange is left, but the objective a unit stands on still scores: leaving it for a charge
// has to cost that much.
TEST(D293_ChargeAggression, InTheLastTurnHoldingAnObjectiveKeepsItsVp) {
    GameState gs = pack_fixture();
    gs.mission->cards.push_back(
        load_primary_card(repo_root() / "data/missions/primaries/take_and_hold/immovable_object.json", Side::A).card);
    gs.flow.battle_round = gs.battle_rounds;
    gs.flow.turn_in_round = 1;
    gs.first_turn = Side::B;  // Side A's turn is the last
    ASSERT_EQ(turns_left(gs), 0);
    const UnitId a = units_of(gs, Side::A)[0];
    analysis::OddsCache cache;
    const MoveWeights w;
    bool scored = false;
    for (std::size_t i = 0; i < gs.mission->objectives.size(); ++i) {
        const Position at = gs.mission->objectives[i].centre;
        put(gs, a, mm_to_inches(at.x), mm_to_inches(at.y));
        for (ObjectiveArea& o : gs.mission->objectives) o.controller.reset();
        gs.mission->objectives[i].controller = Side::A;
        const ArmyPlan plan = charge_plan(cache, gs, Side::A, w);
        const ChargeObjectives objectives{&plan, 1.0};
        EXPECT_DOUBLE_EQ(hold_value(cache, gs, a), 0.0);
        const double there = charge_objective_value(gs, a, 1.0, {}, 0, objectives);
        EXPECT_DOUBLE_EQ(hold_value(cache, gs, a, &objectives), there);
        scored = scored || there > 0.0;
    }
    EXPECT_TRUE(scored);
}

// A run of turns shares the caps: what the first one scores is not there for the next.
TEST(D293_ForecastCaps, WhatATurnScoresCountsAgainstTheCapsOfTheNext) {
    GameState gs = pack_fixture();
    gs.mission->cards.clear();
    gs.mission->cards.push_back(
        load_primary_card(repo_root() / "data/missions/primaries/take_and_hold/immovable_object.json", Side::A).card);
    for (ObjectiveArea& o : gs.mission->objectives) o.controller = Side::A;
    const std::vector<ScoringPoint> end{ScoringPoint{ScoringMoment::EndOfTurn, Side::A, 2},
                                        ScoringPoint{ScoringMoment::EndOfCommandPhase, Side::A, 2}};
    gs.flow.battle_round = 2;
    const int vp = forecast_vp(gs, Side::A, end);
    ASSERT_GT(vp, 1);
    gs.mission->vp_caps.primary.round.reset();
    gs.mission->vp_caps.primary.battle = vp + 1;
    GameState scratch = gs;
    EXPECT_EQ(count_forecast_vp(scratch, Side::A, end), vp);
    EXPECT_EQ(count_forecast_vp(scratch, Side::A, end), 1);
    EXPECT_EQ(count_forecast_vp(scratch, Side::A, end), 0);
    EXPECT_EQ(forecast_vp(gs, Side::A, end), vp);  // the state it was copied from is untouched
}

// D-129: a Tactical card is discarded once achieved, so a run of turns scores it once; a Fixed one scores each time.
TEST(D293_ForecastCaps, ATacticalCardScoresOnce) {
    GameState gs = pack_fixture();
    gs.mission->cards.clear();
    const std::size_t c = activate(gs, "no_prisoners.json");
    // Its blocks are a primary's that always scores with every objective held.
    gs.mission->cards[c].blocks =
        load_primary_card(repo_root() / "data/missions/primaries/take_and_hold/immovable_object.json", Side::A).card.blocks;
    for (ObjectiveArea& o : gs.mission->objectives) o.controller = Side::A;
    gs.flow.battle_round = 2;
    const std::vector<ScoringPoint> end{ScoringPoint{ScoringMoment::EndOfTurn, Side::A, 2},
                                        ScoringPoint{ScoringMoment::EndOfCommandPhase, Side::A, 2}};
    gs.mission->vp_caps.secondary = VpCap{};
    SecondaryMode& mode = gs.mission->secondaries->hands[side_index(Side::A)].mode;
    mode = SecondaryMode::Tactical;
    GameState tactical = gs;
    EXPECT_GT(count_forecast_vp(tactical, Side::A, end), 0);
    EXPECT_EQ(count_forecast_vp(tactical, Side::A, end), 0);
    mode = SecondaryMode::Fixed;
    GameState fixed = gs;
    const int once = count_forecast_vp(fixed, Side::A, end);
    EXPECT_GT(once, 0);
    EXPECT_EQ(count_forecast_vp(fixed, Side::A, end), once);
}
