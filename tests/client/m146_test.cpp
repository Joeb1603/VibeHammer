// M146 (D-148): the client with records: the builder's inventory and coverage line count the rules a record applies,
// a battle-shock roll on 3D6 (Synapse) shows its three dice on its card and in the log, and a battle with army rules on
// saves and reloads identically.

#include <gtest/gtest.h>

#include <algorithm>
#include <string>
#include <vector>

#include "army_builder.hpp"
#include "core/engine/engine.hpp"
#include "core/rules/leadership.hpp"
#include "dice_cards.hpp"
#include "event_text.hpp"
#include "session.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::client;
using wh40k::test::repo_root;

TEST(M146_Builder, TheInventoryCountsTheRulesARecordApplies) {
    ArmyBuilder b(repo_root());
    b.set_battle_size(BattleSize::StrikeForce);
    ASSERT_EQ(b.start_roster(Side::B), std::nullopt);
    const SideInventory inv = b.inventory(Side::B);
    for (const std::string name : {"Synapse", "Onslaught (Aura, Psychic)", "Guardian Organism"}) {
        const auto it = std::find_if(inv.rules.begin(), inv.rules.end(),
                                     [&name](const InventoryRule& r) { return r.name == name; });
        ASSERT_NE(it, inv.rules.end()) << name;
        EXPECT_EQ(it->status, RuleStatus::Record) << name;
        EXPECT_EQ(it->reason, "D-148: by its record") << name;
    }
    EXPECT_EQ(inv.army_faction, "Tyranids");
    const CoverageView c = b.coverage(Side::B);
    EXPECT_EQ(c.applied, inv.applied());
    EXPECT_EQ(std::find(c.abilities.begin(), c.abilities.end(), "Guardian Organism"), c.abilities.end());
}

TEST(M146_DiceCards, ABattleShockRollOn3D6ShowsItsThreeDice) {
    const GameState gs = wh40k::test::load_v1_scenario();
    const UnitId gants = gs.units[1].id;
    BattleShockRoll shock;
    shock.leadership = LeadershipRoll{TwoD6{{3, 2}}, 8, true, 3};
    const std::vector<LogEntry> log{LogEntry{"roll", {event::BattleShockRolled{gants, shock}}}};
    const std::vector<DiceCard> cards = dice_cards(gs, log, 0);
    ASSERT_EQ(cards.size(), 1u);
    EXPECT_EQ(cards[0].need, "3D6: need 8+ to pass");
    EXPECT_EQ(cards[0].dice, (std::vector<DieFace>{{3, true, false, false}, {2, true, false, false}, {3, true, false, false}}));
    EXPECT_EQ(cards[0].result, "8: passed");
    EXPECT_NE(format_event(event::BattleShockRolled{gants, shock}).find(": 8 vs 8+ -> passed"), std::string::npos)
        << format_event(event::BattleShockRolled{gants, shock});
}

TEST(M146_Session, ABattleWithArmyRulesOnSavesAndReloadsIdentically) {
    ArmyBuilder b(repo_root());
    b.set_battle_size(BattleSize::StrikeForce);
    ASSERT_EQ(b.start_roster(Side::A), std::nullopt);
    ASSERT_EQ(b.start_roster(Side::B), std::nullopt);
    b.set_army_rules(true);
    const GameState initial = b.battle_state();
    ASSERT_TRUE(initial.army_rules);
    ASSERT_FALSE(initial.army_rules->attachments.empty());  // Synapse, Onslaught, Guardian Organism, ...
    GameSession session = GameSession::new_game(initial, 146);
    // Play on with each decision's first legal answer for a while (every roll made, every window declined).
    for (int i = 0; i < 300 && session.pending(); ++i) {
        const Side who = session.state().pending->side;
        const std::vector<GameAction> legal = legal_actions(session.state(), who);
        if (legal.empty() || !session.submit(legal.front()).ok()) break;
    }
    EXPECT_GT(session.history().size(), 10u);
    const GameSession reloaded = GameSession::from_save_json(session.to_save_json());
    EXPECT_EQ(reloaded.state(), session.state());
    EXPECT_EQ(reloaded.to_save_json(), session.to_save_json());
}
