// D-182 (playtest 2: the bot's objective play): a mission card's selection by the scoring forecast of each answer
// (normal/card_picks.hpp), the move score's card term for where a unit stands (CardPositions), the army plan's areas
// valued with the opponent's VP they deny (hold_denial), and a shooting unit's charge (shooter_charge). Each is a key of
// MoveWeights; at 0 the bot plays as before.

#include <gtest/gtest.h>

#include <algorithm>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "bot.hpp"
#include "core/data/scenario_loader.hpp"
#include "core/data/secondary_cards.hpp"
#include "core/engine/engine.hpp"
#include "core/engine/mission_state.hpp"
#include "core/rules/secondaries.hpp"
#include "core/state/battlefield_roles.hpp"
#include "core/state/mission_queries.hpp"
#include "core/state/objectives.hpp"
#include "fallback.hpp"
#include "normal/army_plan.hpp"
#include "normal/card_picks.hpp"
#include "normal/mission_values.hpp"
#include "normal/move_score.hpp"
#include "normal/normal_bot.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::ai;
using namespace wh40k::ai::normal;
using wh40k::test::in;
using wh40k::test::repo_root;

namespace {

constexpr const char* kCardFixture = "tests/data/scenarios/m128_cards_44x60.json";
constexpr std::size_t kCentre = 0;  // central objective at (22", 30"), 12" across
constexpr std::size_t kEast = 4;    // expansion objective at (40.5", 30")

std::vector<UnitId> units_of(const GameState& gs, Side side) {
    std::vector<UnitId> out;
    for (const Unit& u : gs.units) {
        if (u.side == side) out.push_back(u.id);
    }
    return out;
}

// Every model of the unit in rows of five centred on (x", y"), 0.25" apart (as M128's tests).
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

std::vector<Position> placed(const GameState& gs, UnitId id, float x_in, float y_in) {
    GameState copy = gs;
    put(copy, id, x_in, y_in);
    std::vector<Position> out;
    for (const Model& m : copy.find_unit(id)->models) out.push_back(m.position);
    return out;
}

// The card fixture at Side A's first Shoot step, Side A's units along x 22" in its deployment zone (y 4" to 9"), Side
// B's at y 52" and 47", nothing controlled (M128's way).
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
    return gs;
}

std::size_t activate(GameState& gs, const std::string& file, Side side = Side::A) {
    const SecondaryCardFile c = load_secondary_card(repo_root() / "data/missions/secondaries" / file);
    gs.mission->cards.push_back(secondary_scoring_card(gs, c.card, side, SecondaryMode::Tactical));
    return gs.mission->cards.size() - 1;
}

// Side A's selection for card `ci`'s rule `rule` (for `objective`), pending now.
void pending_selection(GameState& gs, std::size_t ci, std::size_t rule, std::optional<std::size_t> objective) {
    gs.pending = PendingDecision{Side::A, decision::SelectCardItems{ci, rule, std::nullopt, objective}};
}

std::vector<std::uint32_t> picked(const GameState& gs) {
    const std::vector<GameAction> legal = legal_actions(gs, Side::A);
    const std::optional<PolicyResult> r = decide_card_items(gs, Side::A, legal, 1);
    EXPECT_TRUE(r.has_value());
    if (!r) return {};
    EXPECT_TRUE(validate_action(gs, Side::A, r->action).ok()) << r->reason;
    return std::get<action::SelectCardItems>(r->action).items;
}

}  // namespace

TEST(D182_CardPicks, BurdenOfTrustGuardsAnObjectiveWithAUnitWithinRangeOfIt) {
    GameState gs = fixture();
    const std::size_t ci = activate(gs, "burden_of_trust.json");
    const std::vector<UnitId> a = units_of(gs, Side::A);
    put(gs, a[2], 22.0f, 30.0f);  // within range of the centre
    gs.mission->objectives[kCentre].controller = Side::A;
    pending_selection(gs, ci, 1, kCentre);
    EXPECT_EQ(picked(gs), std::vector<std::uint32_t>{a[2].v});
    // The first listed answer (D-124) is the first unit, which is nowhere near it.
    EXPECT_EQ(std::get<action::SelectCardItems>(*preferred_answer(gs, legal_actions(gs, Side::A))).items,
              std::vector<std::uint32_t>{a[0].v});
}

TEST(D182_CardPicks, BurdenOfTrustNamesNoGuardWhenNoUnitCanReachTheObjective) {
    GameState gs = fixture();
    const std::size_t ci = activate(gs, "burden_of_trust.json");
    // Every unit of Side A is in its deployment zone, more than a move and an advance from the east expansion.
    pending_selection(gs, ci, 1, kEast);
    EXPECT_TRUE(picked(gs).empty());
    // A unit within its Move of it (not yet within range: nothing scores either way) is the guard.
    const std::vector<UnitId> a = units_of(gs, Side::A);
    put(gs, a[1], 40.5f, 24.0f);
    EXPECT_EQ(picked(gs), std::vector<std::uint32_t>{a[1].v});
}

TEST(D182_CardPicks, BurdenOfTrustPrefersAUnitNotYetNamedForAnotherObjective) {
    GameState gs = fixture();
    const std::size_t ci = activate(gs, "burden_of_trust.json");
    const std::vector<UnitId> a = units_of(gs, Side::A);
    put(gs, a[2], 40.5f, 30.0f);  // within range of the east expansion
    put(gs, a[3], 40.5f, 24.0f);  // within its reach
    // a[2] was named the centre's guard this turn (the selections go in objective order).
    (void)add_tag(gs, MissionTag{"guarded", objective_subject(kCentre), Side::A, TagLifetime::StartOfOwnersNextTurn,
                                 battle_turn(gs), unit_subject(a[2])});
    pending_selection(gs, ci, 1, kEast);
    EXPECT_EQ(picked(gs), std::vector<std::uint32_t>{a[3].v});
}

TEST(D182_CardPicks, BeaconIsTheUnitThatWouldScoreIt) {
    GameState gs = fixture();
    const std::size_t ci = activate(gs, "beacon.json");
    const std::vector<UnitId> a = units_of(gs, Side::A);
    put(gs, a[3], 22.0f, 36.0f);  // beyond Side A's territory
    pending_selection(gs, ci, 0, std::nullopt);
    EXPECT_EQ(picked(gs), std::vector<std::uint32_t>{a[3].v});
}

TEST(D182_CardPositions, ABeaconUnitIsWorthMoreOutOfItsDeploymentZoneAndMoreStillOutOfItsTerritory) {
    GameState gs = fixture();
    EXPECT_FALSE(cards_read_positions(gs));
    (void)activate(gs, "beacon.json");
    const UnitId beacon = units_of(gs, Side::A)[0];
    (void)add_tag(gs, MissionTag{"beacon", unit_subject(beacon), Side::A, TagLifetime::Battle, battle_turn(gs),
                                 std::nullopt});
    EXPECT_TRUE(cards_read_positions(gs));
    CardPositions c(gs, *gs.find_unit(beacon));
    const Unit& u = *gs.find_unit(beacon);
    std::vector<Position> here;
    for (const Model& m : u.models) here.push_back(m.position);
    EXPECT_DOUBLE_EQ(c.vp(here, 1.0), 0.0);  // where it stands: in its deployment zone
    const double out_of_zone = c.vp(placed(gs, beacon, 22.0f, 20.0f), 1.0);
    const double out_of_territory = c.vp(placed(gs, beacon, 22.0f, 36.0f), 1.0);
    EXPECT_GT(out_of_zone, 0.0);
    EXPECT_GT(out_of_territory, out_of_zone);
    // Scored at the end of the opponent's turn: a unit not left then scores nothing.
    EXPECT_DOUBLE_EQ(c.vp(placed(gs, beacon, 22.0f, 36.0f), 0.0), 0.0);
    // The scratch copy is left as it was: the same end again gives the same value.
    EXPECT_DOUBLE_EQ(c.vp(placed(gs, beacon, 22.0f, 20.0f), 1.0), out_of_zone);
}

TEST(D182_Keys, EveryKeyAtZeroIsTheBotBeforeD181) {
    MoveWeights w;
    EXPECT_EQ(w.card_picks, 1.0);
    w.card_picks = 0.0;
    GameState gs = fixture();
    const std::size_t ci = activate(gs, "burden_of_trust.json");
    const std::vector<UnitId> a = units_of(gs, Side::A);
    put(gs, a[2], 22.0f, 30.0f);
    pending_selection(gs, ci, 1, kCentre);
    const std::vector<GameAction> legal = legal_actions(gs, Side::A);
    const PolicyResult off = normal_policy(gs, Side::A, legal, 1, w);
    EXPECT_EQ(off.action, *preferred_answer(gs, legal));
}
