// M116 (D-118): the client's side of 25.03 Select Battle Size: the army builder's battle size (both lists; a stock list
// becomes the faction's stock list for the size, an edited one keeps its units), its unit limits and refusals, the
// battle at Strike Force, and the saved settings.

#include <gtest/gtest.h>

#include <optional>
#include <string>
#include <vector>

#include "army_builder.hpp"
#include "core/data/army_list.hpp"
#include "core/engine/engine.hpp"
#include "settings.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::client;

namespace {

bool contains(const std::string& s, const std::string& part) { return s.find(part) != std::string::npos; }

std::optional<AddUnitView> add_view(const ArmyBuilder& b, Side side, const std::string& file) {
    for (const AddUnitView& v : b.add_list(side)) {
        if (v.unit_file == file) return v;
    }
    return std::nullopt;
}

}  // namespace

TEST(M116_ArmyBuilder, TheBattleSizeSwitchesTheStockListsAndTheLimits) {
    ArmyBuilder b(wh40k::test::repo_root());
    EXPECT_EQ(b.battle_size(), BattleSize::Incursion);
    EXPECT_EQ(b.source(Side::A), "data/armies/chaos_space_marines_incursion.json");
    ASSERT_TRUE(add_view(b, Side::A, "data/units/chaos_chaos_space_marines/havocs.json"));
    EXPECT_EQ(add_view(b, Side::A, "data/units/chaos_chaos_space_marines/havocs.json")->limit, 2);
    b.set_battle_size(BattleSize::StrikeForce);
    EXPECT_EQ(b.battle_size(), BattleSize::StrikeForce);
    EXPECT_EQ(b.source(Side::A), "data/armies/chaos_space_marines_strike_force.json");
    EXPECT_EQ(b.source(Side::B), "data/armies/tyranids_strike_force.json");
    EXPECT_EQ(b.list(Side::A).battle_size, BattleSize::StrikeForce);
    EXPECT_TRUE(b.problems(Side::A).empty());
    EXPECT_TRUE(b.problems(Side::B).empty());
    EXPECT_GT(b.points(Side::A), 1000);
    EXPECT_EQ(add_view(b, Side::A, "data/units/chaos_chaos_space_marines/havocs.json")->limit, 3);
    EXPECT_EQ(add_view(b, Side::A, "data/units/chaos_chaos_space_marines/legionaries.json")->limit, 6);
    // The stock list has three Havocs: a fourth is refused.
    const std::optional<std::string> refused = b.add_unit(Side::A, "data/units/chaos_chaos_space_marines/havocs.json");
    ASSERT_TRUE(refused);
    EXPECT_TRUE(contains(*refused, "25.03 (D-118): a Strike Force army may include at most 3 'Havocs' units"));
    // The battle starts at Strike Force.
    const GameState gs = b.battle_state();
    EXPECT_EQ(gs.units.size(), b.list(Side::A).units.size() + b.list(Side::B).units.size());
    // An edited list keeps its units when the size changes back (and shows the problems).
    ASSERT_EQ(b.rename(Side::A, "My list"), std::nullopt);
    b.set_battle_size(BattleSize::Incursion);
    EXPECT_EQ(b.list(Side::A).name, "My list");
    EXPECT_EQ(b.list(Side::A).battle_size, BattleSize::Incursion);
    EXPECT_FALSE(b.problems(Side::A).empty());  // 1965 points, over 1000
    EXPECT_EQ(b.source(Side::B), "data/armies/tyranids_incursion.json");  // still stock: Incursion's again
}

TEST(M116_Settings, TheBattleSizeIsSavedAndApplied) {
    ArmyBuilder b(wh40k::test::repo_root());
    b.set_battle_size(BattleSize::StrikeForce);
    const CustomBattleSettings s = b.settings();
    EXPECT_EQ(s.battle_size, BattleSize::StrikeForce);
    EXPECT_FALSE(s.army_a.has_value());  // still the stock list for the size
    const nlohmann::json j = custom_battle_to_json(s);
    EXPECT_EQ(j.at("battle_size").get<std::string>(), "strike_force");
    EXPECT_EQ(custom_battle_from_json(j), s);
    EXPECT_FALSE(custom_battle_to_json(CustomBattleSettings{}).contains("battle_size"));
    ArmyBuilder fresh(wh40k::test::repo_root());
    fresh.apply(s);
    EXPECT_EQ(fresh.battle_size(), BattleSize::StrikeForce);
    EXPECT_EQ(fresh.list(Side::A), b.list(Side::A));
}
