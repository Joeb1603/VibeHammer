// D-293 (the playtest of 2026-12-26): the bot's secondary cards and charges. A dead Tactical card is discarded for the
// End of Turn step's 1CP (normal/card_picks.hpp, `discard_cards`, off by default), what destroying an enemy unit scores
// on the cards (core::kill_values) counts in the shooting aim and the charges (`kill_cards`), and the charge decisions
// weigh our own losses as the move score does (`charge_aggression`). Each is a key of MoveWeights; at 0 as before.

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
#include "core/engine/engine.hpp"
#include "core/rules/characteristics.hpp"
#include "core/rules/scoring_forecast.hpp"
#include "core/rules/secondaries.hpp"
#include "fallback.hpp"
#include "analysis/odds.hpp"
#include "normal/card_picks.hpp"
#include "normal/charge.hpp"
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
std::vector<GameAction> discard_pending(GameState& gs) {
    gs.pending = PendingDecision{Side::A, decision::ResolveSecondary{SecondaryStep::Discard, ""}};
    std::vector<GameAction> legal{action::ResolveSecondary{SecondaryStep::Discard, ""}};
    for (const ScoringCard& c : gs.mission->cards) {
        if (c.active && c.side == Side::A && c.kind == CardKind::Secondary) {
            legal.emplace_back(action::ResolveSecondary{SecondaryStep::Discard, c.name});
        }
    }
    return legal;
}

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

TEST(D293_Discard, ADeadCardIsDiscardedForTheCpAndAScoringOneKept) {
    GameState gs = fixture();
    const std::vector<UnitId> a = units_of(gs, Side::A);
    put(gs, a[0], 22.0f, 30.0f);  // within 3" of the centre, no enemy unit within 6": Centre Ground scores
    (void)activate(gs, "centre_ground.json");
    (void)activate(gs, "assassination.json");  // no CHARACTER model destroyed: nothing
    const std::vector<GameAction> legal = discard_pending(gs);
    const std::optional<PolicyResult> r = decide_secondary_discard(gs, Side::A, legal);
    ASSERT_TRUE(r.has_value());
    EXPECT_EQ(std::get<action::ResolveSecondary>(r->action).card, gs.mission->cards.back().name) << r->reason;
    // The step's CP already gained: no more is discarded.
    gs.mission->secondaries->hands[side_index(Side::A)].discard_cp_gained = true;
    EXPECT_FALSE(decide_secondary_discard(gs, Side::A, legal).has_value());
}

TEST(D293_Discard, EveryCardScoringIsKept) {
    GameState gs = fixture();
    put(gs, units_of(gs, Side::A)[0], 22.0f, 30.0f);
    (void)activate(gs, "centre_ground.json");
    EXPECT_FALSE(decide_secondary_discard(gs, Side::A, discard_pending(gs)).has_value());
}

TEST(D293_Keys, DiscardOnDiscardsAndAtZeroTheFirstListedAnswer) {
    MoveWeights w;
    EXPECT_EQ(w.discard_cards, 0.0);  // off by default: it measured weaker (D-293 section 7)
    EXPECT_EQ(w.kill_cards, 1.0);
    EXPECT_EQ(w.charge_aggression, 1.0);
    w.discard_cards = 1.0;
    GameState gs = fixture();
    (void)activate(gs, "assassination.json");
    const std::vector<GameAction> legal = discard_pending(gs);
    EXPECT_NE(normal_policy(gs, Side::A, legal, 1, w).action, legal.front());
    const PolicyResult off = normal_policy(gs, Side::A, legal, 1, wh40k::test::without_d293(w));
    EXPECT_EQ(off.action, legal.front());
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
