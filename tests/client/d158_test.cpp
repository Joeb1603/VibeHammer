// D-158 (the playtest feedback of 2026-12-12, items 1 and 2): a secondary mission card drawn is shown as a draw (a
// Draw button and no dice, then the card drawn face up), and against one bot its dice cards wait for Continue ("Wait
// for me on the bot's dice", on by default), also with the dice pop-ups off.

#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "core/data/scenario_loader.hpp"
#include "core/engine/engine.hpp"
#include "core/engine/events.hpp"
#include "core/rules/secondaries.hpp"
#include "dice_cards.hpp"
#include "settings.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"
#include "watch_controls.hpp"

using namespace wh40k::core;
using namespace wh40k::client;
using wh40k::test::repo_root;

namespace {

bool contains(const std::string& s, const std::string& part) { return s.find(part) != std::string::npos; }

// The M128 fixture (the 18 secondary cards), both players Tactical, at the first player's first draw.
GameState at_first_draw() {
    GameState gs = load_scenario(repo_root() / "tests/data/scenarios/m128_secondaries.json", repo_root());
    start_game(gs);
    wh40k::test::play_neutral_until(gs, [](const GameState& g) {
        return std::holds_alternative<decision::ChooseSecondaryMissions>(g.pending->kind);
    });
    EXPECT_TRUE(gs.pending && std::holds_alternative<decision::ChooseSecondaryMissions>(gs.pending->kind));
    // Paced from here (D-095), so the draw waits as its RollDice instead of being made inline.
    apply_action_paced(gs, Side::A, action::ChooseSecondaryMissions{SecondaryMode::Tactical, {}});
    apply_action_paced(gs, Side::B, action::ChooseSecondaryMissions{SecondaryMode::Tactical, {}});
    for (int i = 0; i < 800 && gs.pending; ++i) {
        const auto* r = std::get_if<decision::RollDice>(&gs.pending->kind);
        if (r != nullptr && r->roll == RollKind::SecondaryDraw) break;
        apply_action_paced(gs, wh40k::test::decider(gs), wh40k::test::neutral_action(gs));
    }
    return gs;
}

}  // namespace

// ==== Item 2: the draw is a draw ====

TEST(D158_SecondaryDraw, ThePreRollCardIsADrawWithNoDice) {
    const GameState gs = at_first_draw();
    ASSERT_TRUE(roll_pending(gs));
    const std::optional<DiceCard> card = roll_prompt(gs, {});
    ASSERT_TRUE(card);
    EXPECT_TRUE(card->card_draw);
    EXPECT_TRUE(card->dice.empty());  // no D6s face down
    EXPECT_EQ(card->roll, RollKind::SecondaryDraw);
    EXPECT_EQ(card->roller, gs.pending->side);
    const std::size_t left = secondary_hand(gs, gs.pending->side)->deck.size();
    EXPECT_TRUE(contains(card->purpose, std::to_string(left) + " cards left")) << card->purpose;
    EXPECT_FALSE(contains(card->need, "multiple")) << card->need;  // the D6s' arithmetic isn't shown
}

TEST(D158_SecondaryDraw, TheCardDrawnIsShownFaceUpWithItsWords) {
    GameState gs = at_first_draw();
    const Side side = gs.pending->side;
    const std::vector<GameEvent> events =
        apply_action_paced(gs, side, action::RollDice{RollKind::SecondaryDraw, UnitId{0}});
    std::string drawn;
    for (const GameEvent& e : events) {
        if (const auto* d = std::get_if<event::SecondaryMissionDrawn>(&e)) drawn = d->card;
    }
    ASSERT_FALSE(drawn.empty());
    const std::vector<LogEntry> log{LogEntry{"Step 1", events}};
    const std::vector<DiceCard> cards = dice_cards(gs, log, 0);
    ASSERT_FALSE(cards.empty());
    const DiceCard& card = cards.front();
    EXPECT_TRUE(card.card_draw);
    EXPECT_FALSE(needs_roll(card));  // shown at once, with OK / Continue
    EXPECT_EQ(card.result, drawn);
    EXPECT_EQ(card.roller, side);
    EXPECT_FALSE(card.notes.empty());  // the card in words
    // Before the draw is in the log there is no card.
    EXPECT_TRUE(dice_cards(gs, log, 1).empty());
}

// ==== Item 1: waiting on the bot's dice ====

TEST(D158_Settings, WaitOnBotDiceIsOnByDefaultAndKept) {
    EXPECT_TRUE(AppSettings{}.wait_on_bot_dice);
    AppSettings off;
    off.wait_on_bot_dice = false;
    EXPECT_EQ(settings_from_json(settings_to_json(off)), off);
    // A file written before D-158 has no such key: on, also for someone who turned the dice pop-ups off.
    nlohmann::json old = settings_to_json(AppSettings{});
    old.erase("wait_on_bot_dice");
    old["show_dice"] = false;
    const AppSettings read = settings_from_json(old);
    EXPECT_TRUE(read.wait_on_bot_dice);
    EXPECT_FALSE(read.show_dice);
}

TEST(D158_Watch, ABotsCardWaitsForContinueOnlyAgainstAHuman) {
    EXPECT_TRUE(bot_dice_wait_for_continue(true, false));
    EXPECT_FALSE(bot_dice_wait_for_continue(true, true));  // watching bot vs bot: paced as before
    EXPECT_FALSE(bot_dice_wait_for_continue(false, false));
}

TEST(D158_Watch, ABotsCardShowsWithThePopUpsOffWhileWaitedOn) {
    EXPECT_TRUE(dice_card_shown(true, false, false));
    EXPECT_TRUE(dice_card_shown(true, true, false));
    EXPECT_TRUE(dice_card_shown(false, true, true));    // the bot's roll, waited on
    EXPECT_FALSE(dice_card_shown(false, false, true));  // the human's own rolls stay off
    EXPECT_FALSE(dice_card_shown(false, true, false));
}
