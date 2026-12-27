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
#include "dice_cards.hpp"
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

// 21.03 / FAQ Q59: a charge that takes to the skies goes 2" less, so each target needs 2 more; [HARPOONED] (D-172) adds
// 2 to the roll, so each needs 2 less and the move goes 2" further.
TEST(D190_ChargeCard, TheSkiesAndTheHarpoonChangeWhatIsNeeded_2103) {
    const Timeline& t = game("m134_mission_pack_bot_game");
    ASSERT_TRUE(t.error().empty()) << t.error();
    int checked = 0;
    for (std::size_t f = 0; f < t.size(); ++f) {
        GameState gs = t.frame(f).state;
        const std::optional<UnitId> unit = picking_charge_targets(gs);
        if (!unit || !gs.flow.charge) continue;
        const ChargeCard plain = *charge_card(gs, *unit);
        const auto reach = [&] {
            std::vector<std::optional<int>> out;
            for (const ChargeOption& o : plain.options) out.push_back(charge_set(gs, *unit, {o.target})->max_in);
            return out;
        };
        const std::vector<std::optional<int>> reaches = reach();
        gs.flow.charge->take_to_the_skies = true;
        const ChargeCard skies = *charge_card(gs, *unit);
        gs.flow.charge->take_to_the_skies.reset();
        gs.flow.charge->harpooned = plain.options.front().target;
        const ChargeCard harpoon = *charge_card(gs, *unit);
        const std::vector<std::optional<int>> harpooned = reach();
        ASSERT_EQ(plain.options.size(), skies.options.size());
        ASSERT_EQ(plain.options.size(), harpoon.options.size());
        for (std::size_t i = 0; i < plain.options.size(); ++i) {
            if (plain.options[i].needed < 5) continue;  // never below 2
            EXPECT_EQ(skies.options[i].needed, plain.options[i].needed + 2);
            EXPECT_EQ(harpoon.options[i].needed, plain.options[i].needed - 2);
            EXPECT_EQ(harpooned[i], std::min(12, *reaches[i] + 2));
            ++checked;
        }
    }
    EXPECT_GT(checked, 0);
}

// The dice card before a Charge roll names who it can reach, with what and how likely, the closest first.
TEST(D190_ChargeCard, TheNeedBeforeTheRollNamesTheTargets_1102) {
    const Timeline& t = game("m134_mission_pack_bot_game");
    int seen = 0;
    for (std::size_t f = 0; f < t.size(); ++f) {
        const GameState& gs = t.frame(f).state;
        const std::optional<RollDiceInfo> info = roll_dice_info(gs);
        if (!info || info->roll != RollKind::Charge) continue;
        const std::optional<DiceCard> card = roll_prompt(gs, {});
        ASSERT_TRUE(card.has_value());
        const std::vector<std::string> lines = charge_need_lines(gs, info->unit);
        if (lines.empty()) continue;
        ++seen;
        EXPECT_NE(card->need.find(lines.front()), std::string::npos) << card->need;
        EXPECT_NE(lines.front().find("+ reaches "), std::string::npos);
        EXPECT_EQ(lines.front().back(), ')');
    }
    EXPECT_GT(seen, 0);
}

// 15.02: a Charge roll re-rolled is read as it stands: the card's dice and the failed charge's line.
TEST(D190_ChargeCard, AReRolledChargeRollReadsAsItStands_1502) {
    const GameState& gs = game("m151_army_rules").frame(0).state;
    ASSERT_FALSE(gs.units.empty());
    const UnitId unit = gs.units.front().id;
    const event::ChargeRolled first{unit, TwoD6{{1, 2}}, {}};
    const event::ChargeRolled second{unit, TwoD6{{4, 5}}, {}};
    std::vector<LogEntry> log(3);
    log[0].events = {event::TurnStarted{}, first};
    EXPECT_EQ(last_charge_dice(log, unit), first.roll);
    log[1].events = {event::DiceRerolled{RollKind::Charge, unit, std::nullopt, {1, 2}, {4, 5}, second}};
    log[2].events = {event::ChargeResolved{unit, false, ""}};
    EXPECT_EQ(last_charge_dice(log, unit), second.roll);
    EXPECT_FALSE(last_charge_dice(log, UnitId{9999}).has_value());
    const std::vector<StoryLine> story = turn_story(gs, log, log.size());
    ASSERT_EQ(story.size(), 1u);
    EXPECT_NE(story.front().text.find("rolled 9"), std::string::npos) << story.front().text;
}

// D-149: a battle-shock roll a rule re-rolled counts once, as it ended.
TEST(D190_TurnStory, AReRolledBattleShockCountsAsItEnded) {
    const GameState& gs = game("m151_army_rules").frame(0).state;
    ASSERT_FALSE(gs.units.empty());
    const Unit& unit = gs.units.front();
    event::BattleShockRolled failed{unit.id, {}};
    failed.roll.becomes_battle_shocked = true;
    event::BattleShockRolled passed{unit.id, {}};
    passed.roll.becomes_battle_shocked = false;
    std::vector<LogEntry> log(2);
    log[0].events = {event::TurnStarted{}, failed};
    EXPECT_EQ(turn_story(gs, log, 1).size(), 1u);
    EXPECT_NE(command_start(gs, log, 1, unit.side).battle_shock.find("failed"), std::string::npos);
    log[1].events = {event::RollChangedByRule{RollKind::BattleShock, unit.id, {"Stand-in"}, {0}, {1, 2}, {6, 6}, std::nullopt, passed}};
    EXPECT_TRUE(turn_story(gs, log, 2).empty());
    const std::string text = command_start(gs, log, 2, unit.side).battle_shock;
    EXPECT_EQ(text.find("failed"), std::string::npos) << text;
    EXPECT_NE(text.find("passed"), std::string::npos) << text;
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

// A forced fight (app 05.04.05) isn't a pick of the alternation: the player the sequence names picks after it.
TEST(D190_FightOrder, AForcedFightDoesNotTakeATurn_1204) {
    const Timeline& t = game("m134_mission_pack_bot_game");
    int checked = 0;
    for (std::size_t f = 0; f < t.size(); ++f) {
        GameState gs = t.frame(f).state;
        if (!gs.flow.fight || gs.flow.stage != Stage::Fight || !gs.flow.fight_sequence) continue;
        const Side own = gs.find_unit(gs.flow.fight->unit)->side;
        gs.flow.fight->forced = true;
        gs.flow.fight_sequence->selecting = own;
        const std::optional<FightOrder> order = fight_order(gs, std::nullopt, nullptr);
        ASSERT_TRUE(order.has_value());
        const auto next = [&](Side s) {
            return std::any_of(order->rows.begin(), order->rows.end(),
                               [&](const FightOrderRow& r) { return r.side == s && r.turn == FightTurn::Next; });
        };
        if (next(own)) ++checked;
        // Its opponent is next only when the unit's own player has nobody left in the step.
        if (next(opponent(own))) {
            EXPECT_FALSE(next(own));
            for (const FightOrderRow& r : order->rows) {
                if (r.side == own && r.turn == FightTurn::Waiting) EXPECT_EQ(r.note.find("picks after"), std::string::npos);
            }
        }
    }
    EXPECT_GT(checked, 0);
}

// D-020: after a pass in the Fights First step whose opponent has no such unit, the opponent picks among all the units
// eligible, though the passer's Fights First unit still is one.
TEST(D190_FightOrder, APassInTheFightsFirstStepGivesTheOpponentThePick_D020) {
    GameState gs = wh40k::test::load_v1_scenario();
    start_game(gs);
    const auto act = [&](const GameAction& a) { apply_action(gs, gs.pending.value().side, a); };
    while (gs.flow.stage != Stage::Charge) act(legal_actions(gs, gs.pending.value().side).front());
    for (Unit& u : gs.units) {
        u.turn_flags.made_charge_move = true;
        u.turn_flags.fights_first = u.side == Side::A;
    }
    act(action::EndChargeStep{});
    while (gs.flow.stage == Stage::PileIn) act(action::EndPileIns{});
    act(action::PassFight{});
    ASSERT_EQ(gs.flow.fight_sequence.value().sub_step, FightSubStep::Remaining);
    ASSERT_EQ(gs.pending.value().side, Side::B);
    const std::optional<FightOrder> order = fight_order(gs, Side::B, nullptr);
    ASSERT_TRUE(order.has_value());
    ASSERT_EQ(order->rows.size(), 2u);
    EXPECT_EQ(order->rows[0].side, Side::B);
    EXPECT_EQ(order->rows[0].turn, FightTurn::Next);
    EXPECT_EQ(order->rows[1].side, Side::A);
    EXPECT_EQ(order->rows[1].turn, FightTurn::Waiting);
    EXPECT_NE(order->rows[1].note.find("they pick after"), std::string::npos) << order->rows[1].note;
}

// 15.12 (D-097): the unit Counteroffensive names is the only one its player can pick next.
TEST(D190_FightOrder, CounteroffensivesUnitIsTheNextPick_1512) {
    const Timeline& t = game("m134_mission_pack_bot_game");
    int checked = 0;
    for (std::size_t f = 0; f < t.size(); ++f) {
        GameState gs = t.frame(f).state;
        if (!gs.pending || !std::holds_alternative<decision::SelectUnitToFight>(gs.pending->kind)) continue;
        std::vector<UnitId> units;
        for (const GameAction& a : legal_actions(gs, gs.pending->side)) {
            const auto* s = std::get_if<action::SelectToFight>(&a);
            if (s != nullptr && std::find(units.begin(), units.end(), s->unit) == units.end()) units.push_back(s->unit);
        }
        if (units.size() < 2) continue;
        gs.flow.fight_sequence->next_to_fight = units.back();
        const std::optional<FightOrder> order = fight_order(gs, std::nullopt, nullptr);
        ASSERT_TRUE(order.has_value());
        for (const FightOrderRow& r : order->rows) EXPECT_EQ(r.turn == FightTurn::Next, r.unit == units.back());
        ++checked;
    }
    EXPECT_GT(checked, 0);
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

// A mirror match names a unit with its side in brackets: a rule's offer keeps its own name and the whole unit's.
TEST(D190_ReactionCard, ARulesOfferInAMirrorMatch) {
    int rules = 0;
    int mirrored = 0;
    for (const std::string name : {"m151_army_rules", "m163_chaos_cult"}) {
        const Timeline& t = game(name);
        for (std::size_t f = 0; f < t.size(); ++f) {
            GameState gs = t.frame(f).state;
            for (Unit& u : gs.units) u.name = "Legionaries";
            const std::optional<ReactionCard> card = reaction_card(gs, StratagemPicks(gs));
            if (!card) continue;
            for (const ReactionOffer& o : card->offers) {
                for (std::size_t i = 0; i < o.choices.size(); ++i) {
                    const auto* use = std::get_if<action::UseRule>(&o.choices[i].action);
                    if (use == nullptr || !use->unit) continue;
                    ++rules;
                    EXPECT_EQ(o.name.find("Legionaries"), std::string::npos) << o.name;
                    EXPECT_EQ(o.choice_names[i].rfind("Legionaries", 0), 0u) << o.choice_names[i];
                    if (o.choice_names[i].find("(Side ") != std::string::npos) {
                        ++mirrored;
                        EXPECT_EQ(o.choice_names[i].back(), ')');
                    }
                }
            }
        }
    }
    EXPECT_GT(rules, 0);
    EXPECT_GT(mirrored, 0);
}

// The attacks wait while a reaction to their targets is answered: the story says they are being made, not their losses.
TEST(D190_TurnStory, AttacksThatWaitForAReactionAreStillBeingMade) {
    int waiting = 0;
    for (const std::string name : {"m151_army_rules", "m163_chaos_cult"}) {
        const Timeline& t = game(name);
        const std::vector<LogEntry> log = log_of(t, t.size());
        for (std::size_t f = 0; f < t.size(); ++f) {
            const GameState& gs = t.frame(f).state;
            if (!gs.flow.deferred_shooting) continue;
            const std::vector<StoryLine> story = turn_story(gs, log, f + 1);
            if (story.empty()) continue;
            ++waiting;
            EXPECT_TRUE(std::any_of(story.begin(), story.end(), [](const StoryLine& l) { return l.open; })) << name << " " << f;
        }
    }
    EXPECT_GT(waiting, 0);
}

// The same offer at two prices (15.01.01: a rule can waive it) comes cheapest first; one unit's Fire Overwatch keeps the
// hits to expect.
TEST(D190_ReactionCard, TheCheaperPriceFirstAndTheHitsToExpect) {
    int two_prices = 0;
    int estimates = 0;
    for (const std::string name : {"m151_army_rules", "m163_chaos_cult", "m97_stratagems", "m96_reactions"}) {
        const Timeline& t = game(name);
        ASSERT_TRUE(t.error().empty()) << t.error();
        for (std::size_t f = 0; f < t.size(); ++f) {
            const std::optional<ReactionCard> card = reaction_card(t.frame(f).state, StratagemPicks(t.frame(f).state));
            if (!card) continue;
            for (std::size_t i = 1; i < card->offers.size(); ++i) {
                if (card->offers[i].name != card->offers[i - 1].name) continue;
                ++two_prices;
                EXPECT_LE(std::stoi(card->offers[i - 1].price), std::stoi(card->offers[i].price));
            }
            for (const ReactionOffer& o : card->offers) {
                if (o.name != "Fire Overwatch" || o.choices.size() != 1) continue;
                ++estimates;
                EXPECT_FALSE(o.note.empty());
            }
        }
    }
    EXPECT_GT(two_prices + estimates, 0);
}

// A unit of yours about to fight in their turn is your choice, not a reaction; their attacks at you are.
TEST(D190_ReactionCard, YourOwnFightInTheirTurnIsNoReaction) {
    int own = 0;
    int theirs = 0;
    for (const std::string name : {"m151_army_rules", "m163_chaos_cult", "m112_epic_challenge_smokescreen"}) {
        const Timeline& t = game(name);
        for (std::size_t f = 0; f < t.size(); ++f) {
            const GameState& gs = t.frame(f).state;
            const std::optional<ReactionCard> card = reaction_card(gs, StratagemPicks(gs));
            if (!card) continue;
            const WindowInfo info = *window_info(gs);
            if (const std::optional<WaitingAttacks> w = waiting_attacks(gs)) {
                const bool mine = gs.find_unit(w->attacker)->side == info.side;
                if (mine) EXPECT_FALSE(card->reaction);
                if (!mine && turn_side(gs) != info.side) {
                    ++theirs;
                    EXPECT_TRUE(card->reaction);
                }
            } else if (info.timing == WindowTiming::AfterSelectedToFight && info.unit &&
                       gs.find_unit(*info.unit)->side == info.side) {
                ++own;
                EXPECT_FALSE(card->reaction);
            }
        }
    }
    EXPECT_GT(own, 0);
    EXPECT_GT(theirs, 0);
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
