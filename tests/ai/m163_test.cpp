// M163 (D-169): the bot's hazard and mortal-wound sums for a unit whose models were granted Feel No Pain by a record
// (Fellhammer Siege-host's Steadfast Determination: "Feel No Pain 5+" until the end of the phase). The sums count the
// ability themselves, so the scratch copies they inflict wounds on carry none: a grant left on them made core ask for
// a Feel No Pain roll that none of them gives (the arena's Fellhammer games threw "24.12: ... no roll was given").

#include <gtest/gtest.h>

#include <vector>

#include "analysis/odds.hpp"
#include "core/model/unit.hpp"
#include "core/state/game_state.hpp"

using namespace wh40k::core;

namespace {

Unit granted_feel_no_pain(int models) {
    Unit u;
    u.id = UnitId{1};
    u.side = Side::A;
    u.name = "Granted";
    u.keywords = {"Infantry"};
    for (int i = 0; i < models; ++i) {
        Model m;
        m.id = ModelId{static_cast<std::uint32_t>(i + 1)};
        m.characteristics.wounds = 2;
        m.wounds_remaining = 2;
        m.granted.push_back(GrantedRule{0, make_ability_text("Feel No Pain 5+", ""), {}, {}, std::nullopt});
        u.models.push_back(m);
    }
    return u;
}

}  // namespace

TEST(M163_Odds, AGrantedFeelNoPainIsCountedNotRolledInTheHazardSum) {
    const Unit u = granted_feel_no_pain(3);
    const GameState records;
    double with = 0.0;
    ASSERT_NO_THROW(with = wh40k::ai::analysis::hazard_model_equivalents(u, 2, &records));
    EXPECT_GT(with, 0.0);
    double without = 0.0;
    ASSERT_NO_THROW(without = wh40k::ai::analysis::hazard_model_equivalents(u, 2, nullptr));
    EXPECT_LT(with, without);  // the records' Feel No Pain saves some wounds
}

TEST(M163_Odds, AGrantedFeelNoPainIsCountedNotRolledInTheMortalWoundSum) {
    const Unit u = granted_feel_no_pain(3);
    const GameState records;
    const std::vector<double> pmf{0.0, 0.5, 0.5};
    double with = 0.0;
    ASSERT_NO_THROW(with = wh40k::ai::analysis::mortal_wound_model_equivalents(u, pmf, &records));
    double without = 0.0;
    ASSERT_NO_THROW(without = wh40k::ai::analysis::mortal_wound_model_equivalents(u, pmf, nullptr));
    EXPECT_GT(with, 0.0);
    EXPECT_LT(with, without);
}
