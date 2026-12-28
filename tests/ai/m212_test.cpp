// M212 (D-242): the bot uses a rule that issues Orders at no cost (Voice of Command) without weighing the window's other
// rules first: the window opens again after each OFFICER's Orders, and the chooser (D-156) weighs the others then.

#include "support/astra_fixtures.hpp"

#include <algorithm>
#include <variant>

#include "bot.hpp"
#include "core/engine/engine.hpp"
#include "normal/orders.hpp"

using namespace astra;
namespace ai = wh40k::ai;
namespace normal = wh40k::ai::normal;

namespace {

// Commissar Yarrick with the Shock Troops and the Kasrkin near, in the Command phase's window that offers both his Orders
// (Voice of Command) and the choice of one of his three abilities (Hero of Hades Hive).
GameState yarrick_window() {
    GameState gs = battle({am("commissar_yarrick", 30.0f), am("cadian_shock_troops", 20.0f), am("kasrkin", 10.0f)});
    place(gs, "Commissar Yarrick", 30, 12);
    place(gs, "Shock Trooper Sergeant", 30, 9);
    place(gs, "Kasrkin Trooper", 22, 12);
    place(gs, "Termagants", 20, 40, Side::B);
    start_game_paced(gs);
    drive(gs, [](const GameState& g) { return command_rules(g); });
    return gs;
}

}  // namespace

TEST(D242_Orders, OrdersAreIssuedBeforeTheWindowsOtherRulesAreWeighed) {
    const GameState gs = yarrick_window();
    const auto orders = offered(gs, "Voice Of Command");
    const auto hero = offered(gs, "Hero of Hades Hive");
    ASSERT_TRUE(orders.has_value());
    ASSERT_TRUE(hero.has_value());
    EXPECT_TRUE(normal::is_free_orders_answer(gs, *orders));
    EXPECT_FALSE(normal::is_free_orders_answer(gs, *hero));
    EXPECT_FALSE(normal::is_free_orders_answer(gs, action::DeclineStratagems{}));
    ai::Bot bot;
    const ai::BotChoice first = bot.decide(gs, Side::A);
    EXPECT_EQ(first.action, GameAction{*orders}) << first.reason;
    // The other rule is still offered once the Orders are issued.
    GameState after = gs;
    paced(after, *orders);
    drive(after, [](const GameState& g) { return command_rules(g); });
    EXPECT_TRUE(offered(after, "Hero of Hades Hive").has_value());
    EXPECT_FALSE(offered(after, "Voice Of Command").has_value());
}

TEST(D242_Orders, ARuleWithAUseLimitIsStillWeighed) {
    GameState gs = yarrick_window();
    const auto orders = offered(gs, "Voice Of Command");
    ASSERT_TRUE(orders.has_value());
    ArmyRulesState rules = *gs.army_rules;
    rules.records[orders->record].effects[orders->effect].limit = RuleLimit::OncePerBattleRound;
    gs.army_rules = std::move(rules);
    EXPECT_FALSE(normal::is_free_orders_answer(gs, *orders));
}
