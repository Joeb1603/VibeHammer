// M115 (D-117): the client's side of 24.35 Super-Heavy Walker and 17.02 FRAME: the log lines of the MOBILE declaration and
// its D6, the action and roll labels, the declaration's hint, the move note, the roll card, and the help (24.35 in the
// game, the FRAME keyword).

#include <gtest/gtest.h>

#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "action_text.hpp"
#include "core/engine/engine.hpp"
#include "core/engine/replay.hpp"
#include "core/model/unit_ability.hpp"
#include "dice_cards.hpp"
#include "event_text.hpp"
#include "rules_help.hpp"
#include "session.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::client;

namespace {

bool contains(const std::string& s, const std::string& part) { return s.find(part) != std::string::npos; }

Replay m115_replay() { return load_replay(wh40k::test::repo_root() / "tests/replays/m115_super_heavy_walker.json"); }

template <typename Done>
GameSession replayed_until(Done done) {
    const Replay r = m115_replay();
    GameSession s = GameSession::new_game(*r.initial.state, std::nullopt, {false, false}, {false, false});
    for (const ReplayStep& step : r.steps) {
        if (done(s.state())) break;
        EXPECT_TRUE(s.submit(step.action).ok());
    }
    return s;
}

template <typename D>
bool pending_kind(const GameState& gs) {
    return gs.pending && std::holds_alternative<D>(gs.pending->kind);
}

}  // namespace

TEST(M115_EventText, TheLogLines) {
    EXPECT_EQ(format_event(GameEvent{event::MobileDeclared{UnitId{1}, MoveType::Normal, true}}),
              "[24.35] unit 1 gains MOBILE for its Normal move (Super-Heavy Walker)");
    EXPECT_EQ(format_event(GameEvent{event::MobileDeclared{UnitId{1}, MoveType::Advance, false}}),
              "[24.35] unit 1 doesn't gain MOBILE for its Advance move (Super-Heavy Walker)");
    EXPECT_EQ(format_event(GameEvent{event::MobileRolled{UnitId{1}, 1, true}}),
              "[24.35] Super-Heavy Walker roll for unit 1: 1 -> battle-shocked");
    EXPECT_TRUE(contains(format_event(GameEvent{event::MobileRolled{UnitId{1}, 5, false}}), "not battle-shocked"));
}

TEST(M115_Labels, TheActionsAndTheRoll) {
    const GameState gs = *m115_replay().initial.state;
    EXPECT_EQ(roll_label(RollKind::Mobile), "Super-Heavy Walker roll");
    EXPECT_TRUE(contains(action_label(gs, action::GainMobile{UnitId{1}, true}), "Gain MOBILE: "));
    EXPECT_TRUE(contains(action_label(gs, action::GainMobile{UnitId{1}, true}), "on a 1 battle-shocked"));
    EXPECT_TRUE(contains(action_label(gs, action::GainMobile{UnitId{1}, false}), "Don't gain MOBILE: "));
}

TEST(M115_Decision, TheHintTheMoveNoteAndTheRollCard) {
    GameSession s = replayed_until([](const GameState& gs) { return pending_kind<decision::GainMobile>(gs); });
    ASSERT_TRUE(pending_kind<decision::GainMobile>(s.state()));
    const std::optional<std::string> hint = decision_hint(s.state());
    ASSERT_TRUE(hint.has_value());
    EXPECT_TRUE(contains(*hint, "Super-Heavy Walker (24.35)"));
    EXPECT_TRUE(contains(*hint, "TITANIC"));
    ASSERT_TRUE(s.submit(action::GainMobile{UnitId{1}, true}).ok());
    const std::optional<std::string> note = move_note(s.state());
    ASSERT_TRUE(note.has_value());
    EXPECT_TRUE(contains(*note, "(MOBILE) every dense terrain feature"));
    s = replayed_until([](const GameState& gs) {
        return pending_kind<decision::RollDice>(gs) &&
               std::get<decision::RollDice>(gs.pending->kind).roll == RollKind::Mobile;
    });
    const std::optional<DiceCard> card = roll_prompt(s.state(), s.log());
    ASSERT_TRUE(card.has_value());
    EXPECT_TRUE(contains(card->purpose, "gained MOBILE"));
    EXPECT_TRUE(contains(card->need, "On a 1 the unit is battle-shocked"));
}

TEST(M115_Help, SuperHeavyWalkerAndTheFrameKeyword) {
    const HelpEntry walker = unit_ability_help(unit_ability::SuperHeavyWalker{});
    EXPECT_TRUE(walker.in_this_game);
    EXPECT_EQ(walker.rule, "24.35");
    EXPECT_TRUE(contains(walker.summary, "gain MOBILE"));
    const HelpEntry frame = keyword_help("Frame");
    EXPECT_EQ(frame.title, "FRAME");
    EXPECT_EQ(frame.rule, "17.02");
    EXPECT_TRUE(frame.in_this_game);
    EXPECT_TRUE(contains(frame.summary, "closest point"));
}
