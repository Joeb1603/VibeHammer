// Look A (D-190 part 25): the logic behind the action panel's cards: who can be charged and how likely it is, the Fight
// phase's order, a reaction's situation and forecast, and the opponent's turn told in lines.
// Read over recorded games, so every value is checked against the engine's own state.

#include <gtest/gtest.h>

#include <algorithm>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "charge_card.hpp"
#include "core/engine/engine.hpp"
#include "core/engine/replay.hpp"
#include "core/state/queries.hpp"
#include "fight_order.hpp"
#include "reaction_card.hpp"
#include "session.hpp"
#include "stratagem_picks.hpp"
#include "test_helpers.hpp"
#include "timeline.hpp"
#include "turn_story.hpp"

namespace {

using namespace wh40k::core;
using namespace wh40k::client;

const Timeline& game(const std::string& name) {
    static std::vector<std::pair<std::string, Timeline>> loaded;
    for (const auto& [n, t] : loaded) {
        if (n == name) return t;
    }
    const Replay r = load_replay(wh40k::test::repo_root() / ("tests/replays/" + name + ".json"));
    loaded.reserve(8);
    loaded.emplace_back(name, Timeline::from_replay(r, wh40k::test::repo_root(), name));
    return loaded.back().second;
}

std::vector<LogEntry> log_of(const Timeline& t, std::size_t frames) {
    std::vector<LogEntry> log;
    for (std::size_t i = 0; i < frames; ++i) log.push_back(LogEntry{t.frame(i).label, t.frame(i).events, t.frame(i).heading});
    return log;
}

}  // namespace

TEST(D190_ChargeCard, TheChanceOnTwoDice) {
    EXPECT_EQ(two_d6_percent(2), 100);
    EXPECT_EQ(two_d6_percent(7), 58);   // 21 of 36
    EXPECT_EQ(two_d6_percent(9), 28);   // 10 of 36
    EXPECT_EQ(two_d6_percent(12), 3);   // 1 of 36
    EXPECT_EQ(two_d6_percent(13), 0);
}

// 11.04: what the card says is reached is what the engine offers, within the roll, and never needs more than the roll.
TEST(D190_ChargeCard, TheReachedTargetsAreTheEnginesAndWithinTheRoll_1104) {
    const Timeline& t = game("m134_mission_pack_bot_game");
    ASSERT_TRUE(t.error().empty()) << t.error();
    int seen = 0;
    int reached = 0;
    for (std::size_t f = 0; f < t.size(); ++f) {
        const GameState& gs = t.frame(f).state;
        const std::optional<UnitId> unit = picking_charge_targets(gs);
        if (!unit) continue;
        const std::optional<ChargeCard> card = charge_card(gs, *unit);
        ASSERT_TRUE(card.has_value());
        ASSERT_TRUE(card->max_in.has_value());
        ++seen;
        for (const ChargeOption& o : card->options) {
            EXPECT_EQ(o.percent, two_d6_percent(o.needed));
            if (!o.reached) continue;
            ++reached;
            EXPECT_LE(o.needed, *card->max_in) << "frame " << f;
        }
        for (const GameAction& a : legal_actions(gs, gs.pending->side)) {
            const auto* s = std::get_if<action::StartChargeMove>(&a);
            if (s == nullptr) continue;
            for (const UnitId target : s->targets) {
                const auto o = std::find_if(card->options.begin(), card->options.end(),
                                            [&](const ChargeOption& c) { return c.target == target; });
                ASSERT_NE(o, card->options.end());
                EXPECT_TRUE(o->reached);
            }
        }
    }
    EXPECT_GT(seen, 0);
    EXPECT_GT(reached, 0);
}

// 12.04: the unit fighting now is the engine's, those that fought are the ones the engine has selected, and the units
// the pending pick offers are the ones the list says are picked now.
TEST(D190_FightOrder, TheRowsFollowTheEnginesFightSequence_1204) {
    const Timeline& t = game("m134_mission_pack_bot_game");
    ASSERT_TRUE(t.error().empty()) << t.error();
    int picks = 0;
    int fights = 0;
    for (std::size_t f = 0; f < t.size(); ++f) {
        const GameState& gs = t.frame(f).state;
        const std::optional<FightOrder> order = fight_order(gs, std::nullopt, nullptr);
        EXPECT_EQ(order.has_value(), gs.flow.fight_sequence.has_value() && gs.flow.stage == Stage::Fight);
        if (!order) continue;
        for (const FightOrderRow& r : order->rows) {
            if (r.turn == FightTurn::Fought) {
                EXPECT_TRUE(gs.find_unit(r.unit)->phase_flags.selected_to_fight);
            }
            if (r.turn == FightTurn::Now) {
                ASSERT_TRUE(gs.flow.fight.has_value());
                EXPECT_EQ(r.unit, gs.flow.fight->unit);
                ++fights;
            }
        }
        if (!gs.pending || gs.flow.fight) continue;
        for (const GameAction& a : legal_actions(gs, gs.pending->side)) {
            const auto* s = std::get_if<action::SelectToFight>(&a);
            if (s == nullptr) continue;
            const auto row = std::find_if(order->rows.begin(), order->rows.end(),
                                          [&](const FightOrderRow& r) { return r.unit == s->unit; });
            ASSERT_NE(row, order->rows.end()) << "frame " << f;
            EXPECT_EQ(row->turn, FightTurn::Next) << "frame " << f;
            ++picks;
        }
    }
    EXPECT_GT(picks, 0);
    EXPECT_GT(fights, 0);
}

// A window that follows no roll has a card with every answer the window offers, in the names the engine gives them; one
// that follows a roll keeps the dice card (nullopt).
TEST(D190_ReactionCard, EachOfferOfAWindowOnce) {
    int cards = 0;
    int attacks = 0;
    for (const std::string name : {"m151_army_rules", "m163_chaos_cult", "m97_stratagems", "m112_epic_challenge_smokescreen"}) {
        const Timeline& t = game(name);
        ASSERT_TRUE(t.error().empty()) << t.error();
        for (std::size_t f = 0; f < t.size(); ++f) {
            const GameState& gs = t.frame(f).state;
            const StratagemPicks picks(gs);
            const std::optional<ReactionCard> card = reaction_card(gs, picks);
            if (!card) continue;
            ++cards;
            EXPECT_TRUE(window_pending(gs));
            EXPECT_FALSE(card->moment.empty());
            ASSERT_FALSE(card->offers.empty()) << name << " " << f;
            std::vector<std::string> names;
            for (const ReactionOffer& o : card->offers) {
                EXPECT_FALSE(o.name.empty());
                EXPECT_EQ(o.name.rfind("Use ", 0), std::string::npos) << o.name;
                EXPECT_EQ(o.choices.size(), o.choice_names.size());
                EXPECT_EQ(std::find(names.begin(), names.end(), o.name), names.end()) << o.name;
                names.push_back(o.name);
                for (const ReactionChoice& c : o.choices) {
                    EXPECT_TRUE(validate_action(gs, gs.pending->side, c.action).ok()) << name << " " << f;
                }
                if (o.choices.size() == 1 && gs.find_unit(o.choices.front().unit) != nullptr) {
                    EXPECT_FALSE(o.unit.empty());
                }
            }
            if (waiting_attacks(gs)) {
                ++attacks;
                EXPECT_FALSE(card->situation.empty()) << name << " " << f;
            }
        }
    }
    EXPECT_GT(cards, 0);
    EXPECT_GT(attacks, 0);
}

TEST(D190_ReactionCard, TheRowsShowOnlyWhatTheAnswerChanges) {
    const GameState& gs = game("m151_army_rules").frame(0).state;
    ReactionForecast f;
    f.target = gs.units.front().id;
    f.before = ReactionSide{9, -2, 0, 0, 4, 1.8};
    f.after = ReactionSide{9, -1, 0, 0, 3, 1.2};
    const std::vector<ReactionRow> rows = reaction_rows(gs, f);
    const auto row = [&](const std::string& has) {
        return std::find_if(rows.begin(), rows.end(), [&](const ReactionRow& r) { return r.label.find(has) != std::string::npos; });
    };
    ASSERT_NE(row("AP"), rows.end());
    EXPECT_EQ(row("AP")->before, "-2");
    EXPECT_EQ(row("AP")->after, "-1");
    ASSERT_NE(row("save"), rows.end());
    EXPECT_EQ(row("save")->before, "4+");
    EXPECT_EQ(row("save")->after, "3+");
    EXPECT_TRUE(row("save")->better);
    ASSERT_NE(row("lost"), rows.end());
    EXPECT_TRUE(row("lost")->better);
    EXPECT_EQ(rows.size(), 3u);  // S and the modifiers stay as they were
    f.after = f.before;
    for (const ReactionRow& r : reaction_rows(gs, f)) EXPECT_TRUE(r.after.empty()) << r.label;
}

// The story is the current turn's alone, each line about a log entry since that turn started.
TEST(D190_TurnStory, TheLinesAreThisTurnsInOrder) {
    const Timeline& t = game("m134_mission_pack_bot_game");
    ASSERT_TRUE(t.error().empty()) << t.error();
    const std::vector<LogEntry> log = log_of(t, t.size());
    std::size_t turn = 0;
    std::size_t lines = 0;
    for (std::size_t f = 0; f < log.size(); ++f) {
        for (const GameEvent& e : log[f].events) {
            if (std::holds_alternative<event::TurnStarted>(e)) turn = f;
        }
        if (f % 40 != 0) continue;
        std::size_t last = turn;
        for (const StoryLine& l : turn_story(t.frame(f).state, log, f + 1)) {
            EXPECT_FALSE(l.text.empty());
            EXPECT_GE(l.entry, last);
            EXPECT_LE(l.entry, f);
            last = l.entry;
            ++lines;
        }
    }
    EXPECT_GT(lines, 20u);
    EXPECT_GT(turn_story(t.frame(t.size() - 1).state, log, log.size(), true).size(),
              turn_story(t.frame(t.size() - 1).state, log, log.size()).size());
}
