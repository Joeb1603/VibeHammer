// D-186 (M156c): D-182's hold_denial and shooter_charge on by default, judged by how the bot plays; the charge step's
// reason names a unit shooter_charge keeps back.

#include <gtest/gtest.h>

#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "analysis/odds.hpp"
#include "core/data/scenario_loader.hpp"
#include "core/engine/engine.hpp"
#include "core/state/mission_pack.hpp"
#include "normal/charge.hpp"
#include "normal/move_score.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::ai;
using namespace wh40k::ai::normal;
using wh40k::test::in;
using wh40k::test::repo_root;

namespace {

void put(GameState& gs, UnitId id, float x_in, float y_in) {
    Unit* u = gs.find_unit(id);
    ASSERT_NE(u, nullptr);
    for (std::size_t i = 0; i < u->models.size(); ++i) {
        const float dx = static_cast<float>(i % 5) * in(1.6f);
        const float dy = static_cast<float>(i / 5) * in(1.6f);
        u->models[i].position = Position{in(x_in) + dx, in(y_in) + dy, 0.0f};
    }
}

// M128's mission-pack fixture (Chaos Space Marines on Side A, Tyranids on Side B) at Side A's Charge step, with the
// Havocs 3" from a unit of Genestealers and every other unit far away.
GameState havocs_at_charge() {
    GameState gs = load_scenario(repo_root() / "tests/data/scenarios/m128_secondaries.json", repo_root());
    (void)start_game(gs);
    wh40k::test::play_neutral_until(
        gs, [](const GameState& g) { return g.flow.stage == Stage::Charge && turn_side(g) == Side::A; }, 2000);
    EXPECT_EQ(gs.flow.stage, Stage::Charge);
    std::vector<UnitId> a;
    std::vector<UnitId> b;
    for (const Unit& u : gs.units) (u.side == Side::A ? a : b).push_back(u.id);
    for (std::size_t i = 0; i < a.size(); ++i) put(gs, a[i], 2.0f + 8.0f * static_cast<float>(i), 3.0f);
    for (std::size_t i = 0; i < b.size(); ++i) put(gs, b[i], 1.0f + 4.6f * static_cast<float>(i), 55.0f);
    put(gs, a[3], 18.0f, 26.0f);  // Havocs
    put(gs, b[1], 18.0f, 30.5f);  // Genestealers, about 3" away
    return gs;
}

}  // namespace

TEST(D186_Defaults, HoldDenialAndShooterChargeAreOn) {
    const MoveWeights w;
    EXPECT_EQ(w.hold_denial, 1.0);
    EXPECT_EQ(w.shooter_charge, 1.0);
    EXPECT_EQ(w.card_picks, 1.0);
    EXPECT_EQ(w.card_positions, 1.0);
}

TEST(D186_ShooterCharge, TheHavocsKeepShootingAndTheReasonSaysSo) {
    const GameState gs = havocs_at_charge();
    ASSERT_TRUE(is_mission_pack(gs));
    const std::vector<GameAction> legal = legal_actions(gs, Side::A);
    const UnitId havocs = gs.units[3].id;
    ASSERT_EQ(gs.units[3].name, "Havocs");
    const GameAction declare = action::DeclareCharge{havocs};
    ASSERT_TRUE(validate_action(gs, Side::A, declare).ok());
    analysis::OddsCache cache;
    const MoveWeights on;
    const std::optional<PolicyResult> r = decide_charge(cache, gs, Side::A, legal, 1, on);
    ASSERT_TRUE(r.has_value());
    EXPECT_TRUE(std::holds_alternative<action::EndChargeStep>(r->action)) << r->reason;
    EXPECT_NE(r->reason.find("keeps shooting"), std::string::npos) << r->reason;
    EXPECT_NE(r->reason.find("Havocs"), std::string::npos) << r->reason;
    EXPECT_EQ(r->reason.find("no unit can declare a charge"), std::string::npos) << r->reason;
}

// D-293: in the last battle round there is no next turn to keep shooting in, so nothing is kept back for it.
TEST(D293_ShooterCharge, NoUnitIsKeptBackToShootInTheLastBattleRound) {
    GameState gs = havocs_at_charge();
    gs.flow.battle_round = gs.battle_rounds;
    analysis::OddsCache cache;
    const std::optional<PolicyResult> r = decide_charge(cache, gs, Side::A, legal_actions(gs, Side::A), 1, MoveWeights{});
    ASSERT_TRUE(r.has_value());
    EXPECT_EQ(r->reason.find("keeps shooting"), std::string::npos) << r->reason;
}
