// The bug hunt of 2026-12-26 (D-270 to D-279): engine bugs found by bot games with army rules on, each from the state a
// game stopped at.

#include <gtest/gtest.h>

#include <algorithm>
#include <filesystem>
#include <numeric>
#include <set>
#include <optional>
#include <variant>

#include <nlohmann/json.hpp>

#include "core/data/datasheet.hpp"
#include "core/engine/casualties.hpp"
#include "core/engine/engine.hpp"
#include "core/rules/attack_sequence.hpp"
#include "core/serialization/json.hpp"
#include "core/state/game_state.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using Json = nlohmann::json;

namespace {

GameState state_file(const char* name) {
    return read_json_file(wh40k::test::repo_root() / "tests/data/states" / name).get<GameState>();
}

}  // namespace

TEST(D272_DeadlyDemiseWaitingForRules, ARulesMortalWoundsAreAllocatedByTheRule) {
    // A Space Marines' rule's mortal wounds on the Haruspex (unit 15) while the Hive Crone's (unit 16) deadly demise,
    // offered, waits for the rules its moment triggered (M168, D-174). The casualty order is the rule's: before D-272 the
    // engine gave it to the deadly demise, which threw ("no deadly demise mortal wounds are owed by unit 15").
    GameState gs = state_file("d272_rule_wounds_beside_a_deadly_demise.json");
    ASSERT_TRUE(gs.pending.has_value());
    ASSERT_EQ(gs.pending->kind, DecisionKind(decision::OrderCasualties{UnitId{15}}));
    ASSERT_FALSE(gs.flow.deadly_demises.empty());
    // The casualty preview (the client's picks, the bot's defence) is the rule's mortal wounds too, not the deadly
    // demise's (none owed by unit 15).
    const std::optional<CasualtyPreview> pv = preview_casualties(gs, {});
    ASSERT_TRUE(pv.has_value());
    EXPECT_GT(pv->damage_left, 0);
    const action::OrderCasualties order{UnitId{15}, {ModelId{53}}};
    ASSERT_TRUE(validate_action(gs, Side::B, order).ok());
    EXPECT_NO_THROW((void)apply_action_paced(gs, Side::B, order));
    // The deadly demise is still owed (its D6 once the rules are resolved).
    EXPECT_FALSE(gs.flow.deadly_demises.empty());
}

// ---- D-273: allocation orders are built from the legal ones, never every permutation ----

namespace {

Unit d273_unit(std::size_t models, std::span<const std::size_t> wounded) {
    Unit u;
    u.id = UnitId{50};
    u.side = Side::B;
    u.name = "D-273 unit";
    for (std::size_t i = 0; i < models; ++i) {
        Model m;
        m.id = ModelId{static_cast<std::uint32_t>(i + 1)};
        m.type_name = "Test";
        m.characteristics.wounds = 3;
        m.characteristics.save = 3;
        m.wounds_remaining = std::find(wounded.begin(), wounded.end(), i) != wounded.end() ? 1 : 3;
        u.models.push_back(m);
    }
    u.starting_strength = static_cast<int>(models);
    return u;
}

// One group per model; `character` says which groups are CHARACTER groups.
std::vector<AllocationGroup> d273_groups(const Unit& u, const std::vector<bool>& character) {
    std::vector<AllocationGroup> groups;
    for (std::size_t i = 0; i < u.models.size(); ++i) {
        groups.push_back(AllocationGroup{{u.models[i].id}, character[i], 3, 3, std::nullopt});
    }
    return groups;
}

std::vector<std::vector<std::size_t>> every_permutation_filtered(const Unit& u,
                                                                 std::span<const AllocationGroup> groups) {
    std::vector<std::size_t> order(groups.size());
    std::iota(order.begin(), order.end(), std::size_t{0});
    std::vector<std::vector<std::size_t>> out;
    do {
        if (!check_allocation_order(u, groups, order)) out.push_back(order);
    } while (std::next_permutation(order.begin(), order.end()));
    return out;
}

}  // namespace

TEST(D273_AllocationOrders, TheListIsTheFilteredPermutationsWhileItFits) {
    // Every mix of CHARACTER and wounded groups up to six groups: the same orders in the same (lexicographic) order as
    // check_allocation_order filtering every permutation, the count and the first order with them.
    for (std::size_t n = 0; n <= 6; ++n) {
        for (unsigned mask = 0; mask < (1u << (2 * n)); ++mask) {
            std::vector<bool> character(n);
            std::vector<std::size_t> wounded;
            for (std::size_t i = 0; i < n; ++i) {
                character[i] = ((mask >> i) & 1u) != 0;
                if (((mask >> (n + i)) & 1u) != 0) wounded.push_back(i);
            }
            const Unit u = d273_unit(n, wounded);
            const auto groups = d273_groups(u, character);
            const auto expected = every_permutation_filtered(u, groups);
            ASSERT_EQ(legal_allocation_orders(u, groups), expected) << "n " << n << " mask " << mask;
            ASSERT_EQ(legal_allocation_order_count(u, groups, 100000), expected.size());
            ASSERT_EQ(legal_allocation_order_count(u, groups, 2), std::min<std::size_t>(expected.size(), 2));
            ASSERT_EQ(first_legal_allocation_order(u, groups), expected.front());
        }
    }
}

TEST(D273_AllocationOrders, SixteenCharacterGroupsAreListedUpToTheCap) {
    // The bot game's Blood Claws with Birth of a Saga (every model a CHARACTER: one group each) and Ragnar: 16 groups,
    // three of them wounded. Every permutation is 16! (the game ran out of memory); the legal orders are 3! * 13!.
    std::vector<std::size_t> wounded{4, 9, 15};
    const Unit u = d273_unit(16, wounded);
    const auto groups = d273_groups(u, std::vector<bool>(16, true));
    EXPECT_EQ(legal_allocation_order_count(u, groups, kMaxListedAllocationOrders + 1), kMaxListedAllocationOrders + 1);
    EXPECT_EQ(legal_allocation_order_count(u, groups, 2), 2u);
    EXPECT_EQ(first_legal_allocation_order(u, groups),
              (std::vector<std::size_t>{4, 9, 15, 0, 1, 2, 3, 5, 6, 7, 8, 10, 11, 12, 13, 14}));

    const auto listed = legal_allocation_orders(u, groups);
    ASSERT_EQ(listed.size(), kMaxListedAllocationOrders);
    const std::set<std::vector<std::size_t>> distinct(listed.begin(), listed.end());
    EXPECT_EQ(distinct.size(), listed.size());
    std::set<std::size_t> firsts;
    std::set<std::size_t> fourths;
    for (const auto& order : listed) {
        ASSERT_FALSE(check_allocation_order(u, groups, order).has_value());
        firsts.insert(order.front());
        fourths.insert(order[3]);
    }
    // The shorter prefixes come first: every legal first group (the wounded ones) and every unwounded fourth.
    EXPECT_EQ(firsts, (std::set<std::size_t>{4, 9, 15}));
    EXPECT_EQ(fourths.size(), 13u);
    EXPECT_EQ(listed.front(), first_legal_allocation_order(u, groups));
}
