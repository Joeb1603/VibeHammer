// M157 (D-163 section 7): the arena's matrix keeps the stock lists' rosters with army rules on (the user's answer 11):
// the pairing's force disposition overrides the roster's; with army rules off the stock lists play without their
// rosters, as before.

#include <gtest/gtest.h>

#include <algorithm>
#include <string>

#include "arena.hpp"
#include "core/data/army_list.hpp"
#include "core/data/datasheet.hpp"
#include "core/data/load_error.hpp"
#include "core/data/scenario_loader.hpp"
#include "core/state/army_rules.hpp"
#include "core/state/mission_pack.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::ai;
using wh40k::test::repo_root;

namespace {

bool has_rule(const SideInventory& side, RuleKind kind) {
    return std::any_of(side.rules.begin(), side.rules.end(), [kind](const InventoryRule& r) { return r.key.kind == kind; });
}

}  // namespace

TEST(D163_Matrix, WithArmyRulesOffAStockListPlaysWithoutItsRoster) {
    const ArmySource source = load_army_source(repo_root());
    const Faction* csm = find_faction(source.factions, "chaos_space_marines");
    ASSERT_NE(csm, nullptr);
    bool free = true;
    const ArmyList l = pack_stock_list(load_army(repo_root() / csm->default_army), false, free);
    EXPECT_FALSE(l.roster.has_value());  // M139 (D-141): format 1, a free disposition
    EXPECT_FALSE(free);
}

TEST(D163_Matrix, WithArmyRulesOnTheStockRostersPlayEveryPairingWithTheirDetachments) {
    ArmySource source = load_army_source(repo_root());
    source.army_rules = true;
    const MissionMatrix matrix =
        parse_mission_matrix(read_json_file(repo_root() / "data/missions/matrix.json"), "data/missions/matrix.json");
    // Disruption against Priority Assets: the Chaos Space Marines' stock detachment (Veterans of the Long War) gives
    // only Take and Hold.
    MissionPackChoice pack = matrix_choice(matrix, 23);
    ASSERT_EQ(pack.dispositions[0], ForceDisposition::Disruption);
    ASSERT_EQ(pack.dispositions[1], ForceDisposition::PriorityAssets);
    const Faction* csm = find_faction(source.factions, "chaos_space_marines");
    const Faction* tyr = find_faction(source.factions, "tyranids");
    ASSERT_TRUE(csm != nullptr && tyr != nullptr);
    bool free_a = false;
    bool free_b = false;
    const ArmyList a = pack_stock_list(load_army(repo_root() / csm->default_army), true, free_a);
    const ArmyList b = pack_stock_list(load_army(repo_root() / tyr->default_army), true, free_b);
    ASSERT_TRUE(a.roster.has_value() && b.roster.has_value());
    EXPECT_FALSE(a.roster->detachments.empty());
    EXPECT_FALSE(a.roster->disposition.has_value());  // the pairing's overrides it
    EXPECT_TRUE(free_a && free_b);
    // Without the arena's flag the roster can't play a disposition its detachments don't give (D-141).
    EXPECT_THROW((void)mission_pack_battle_state(source, repo_root(), a, b, pack), DataError);
    pack.disposition_free = {free_a, free_b};
    const GameState gs = mission_pack_battle_state(source, repo_root(), a, b, pack);
    ASSERT_TRUE(is_mission_pack(gs));
    ASSERT_TRUE(gs.army_rules.has_value());
    for (const SideInventory& side : gs.army_rules->sides) {
        EXPECT_FALSE(side.army_faction.empty());
        EXPECT_TRUE(has_rule(side, RuleKind::DetachmentRule));
        EXPECT_TRUE(has_rule(side, RuleKind::Stratagem));
    }
    // The game plays the pairing's dispositions.
    ASSERT_TRUE(gs.mission.has_value() && gs.mission->pack.has_value());
}
