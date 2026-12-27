// D-190 part 28: the stratagem drawer's groups (stratagem_drawer) and what they rest on, core's stratagem_still_to_come
// (15.01's WHEN and once per phase or battle), over the games of saved replays.

#include <gtest/gtest.h>

#include <algorithm>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <variant>
#include <vector>

#include "core/engine/engine.hpp"
#include "core/engine/replay.hpp"
#include "core/rules/record_stratagems.hpp"
#include "dice_cards.hpp"
#include "reaction_card.hpp"
#include "stratagem_drawer.hpp"
#include "test_helpers.hpp"
#include "timeline.hpp"

namespace {

using namespace wh40k::core;
using namespace wh40k::client;

Timeline game(const std::string& name) {
    return Timeline::from_replay(load_replay(wh40k::test::repo_root() / "tests/replays" / (name + ".json")),
                                 wh40k::test::repo_root(), name);
}

std::vector<const DrawerCard*> all_cards(const StratagemDrawer& d) {
    std::vector<const DrawerCard*> out;
    for (const auto* group : {&d.now, &d.later, &d.not_now, &d.core_rest}) {
        for (const DrawerCard& c : *group) out.push_back(&c);
    }
    return out;
}

}  // namespace

// A stratagem said to be gone for the turn is never legal later in it.
TEST(D190_StratagemDrawer, OneThatCantComeAgainThisTurnNeverDoes_1501) {
    int uses = 0;
    for (const char* name : {"m151_army_rules", "m163_chaos_cult", "m165_swarming_masses", "m181_devout_push",
                             "m112_epic_challenge_smokescreen", "m97_stratagems", "m110_reserves", "m96_reactions"}) {
        const Timeline t = game(name);
        ASSERT_TRUE(t.error().empty()) << t.error();
        std::set<std::pair<Side, Stratagem>> gone;
        std::pair<int, int> turn{-1, -1};
        for (std::size_t f = 0; f < t.size(); ++f) {
            const GameState& gs = t.frame(f).state;
            const std::pair<int, int> now{gs.flow.battle_round, gs.flow.turn_in_round};
            if (now != turn) gone.clear();
            turn = now;
            if (gs.pending) {
                for (const GameAction& a : legal_actions(gs, gs.pending->side)) {
                    const auto* use = std::get_if<action::UseStratagem>(&a);
                    if (use == nullptr) continue;
                    ++uses;
                    EXPECT_FALSE(gone.contains({gs.pending->side, use->stratagem}))
                        << name << " frame " << f << ": " << stratagem_label(gs, use->stratagem);
                }
            }
            if (gs.flow.stage < Stage::StartOfBattleRound || gs.flow.stage > Stage::EndOfFightPhase) continue;
            for (const Side side : {Side::A, Side::B}) {
                std::vector<Stratagem> all(kAllStratagems.begin(), kAllStratagems.end());
                for (const Stratagem s : faction_stratagems(gs, side)) all.push_back(s);
                for (const Stratagem s : all) {
                    if (!stratagem_still_to_come(gs, side, s)) gone.insert({side, s});
                }
            }
        }
    }
    EXPECT_GT(uses, 0);
}

TEST(D190_StratagemDrawer, EachStratagemIsInOneGroupAndEachUseIsLegal_1501) {
    int offered = 0;
    int later = 0;
    for (const char* name : {"m151_army_rules", "m165_swarming_masses"}) {
        const Timeline t = game(name);
        ASSERT_TRUE(t.error().empty()) << t.error();
        for (std::size_t f = 0; f < t.size(); f += 3) {
            const GameState& gs = t.frame(f).state;
            for (const Side side : {Side::A, Side::B}) {
                const StratagemDrawer d = stratagem_drawer(gs, side);
                EXPECT_EQ(d.command_points, gs.command_points[side_index(side)]);
                const std::vector<const DrawerCard*> cards = all_cards(d);
                ASSERT_EQ(cards.size(), stratagem_list(gs, side).size());
                std::set<Stratagem> once;
                for (const DrawerCard* c : cards) {
                    EXPECT_TRUE(once.insert(c->row.stratagem).second) << c->name;
                    EXPECT_FALSE(c->note.empty()) << c->name;
                    EXPECT_NE(c->name, "");
                }
                later += static_cast<int>(d.later.size());
                for (const DrawerCard& c : d.now) {
                    EXPECT_TRUE(c.row.usable);
                    std::set<std::string> labels;
                    for (const DrawerUse& u : c.uses) {
                        ++offered;
                        EXPECT_TRUE(validate_action(gs, side, u.action).ok()) << c.name << ": " << u.label;
                        EXPECT_FALSE(u.label.empty());
                        EXPECT_TRUE(labels.insert(u.label).second) << c.name << ": " << u.label;
                    }
                }
                for (const DrawerCard& c : d.core_rest) EXPECT_FALSE(c.row.faction);
            }
        }
    }
    EXPECT_GT(offered, 0);
    EXPECT_GT(later, 0);
}

// 08.04: a Command phase stratagem's record names no phase of its own: its trigger does.
TEST(D190_StratagemDrawer, ACommandPhaseStratagemIsGoneOnceThePhaseIs_0804) {
    int command = 0;
    int gone = 0;
    const Timeline t = game("m151_army_rules");
    ASSERT_TRUE(t.error().empty()) << t.error();
    for (std::size_t f = 0; f < t.size(); ++f) {
        const GameState& gs = t.frame(f).state;
        if (gs.flow.stage < Stage::StartOfBattleRound || gs.flow.stage > Stage::EndOfFightPhase) continue;
        for (const Side side : {Side::A, Side::B}) {
            for (const Stratagem s : faction_stratagems(gs, side)) {
                const RuleRecord* r = faction_stratagem_record(gs, s);
                ASSERT_NE(r, nullptr);
                if (r->stratagem->when.on != std::vector<RecordTrigger>{RecordTrigger::CommandPhase}) continue;
                ++command;
                if (gs.flow.stage < Stage::StartOfMovementPhase) continue;
                ++gone;
                EXPECT_FALSE(stratagem_still_to_come(gs, side, s)) << "frame " << f << ": " << stratagem_label(gs, s);
            }
        }
    }
    EXPECT_GT(command, 0);
    EXPECT_GT(gone, 0);
}

// 15.01: why a used stratagem can't be used again is said on its card.
TEST(D190_StratagemDrawer, AUsedOneSaysSo_1501) {
    const Timeline t = game("m151_army_rules");
    ASSERT_TRUE(t.error().empty()) << t.error();
    int used = 0;
    for (std::size_t f = 0; f < t.size(); ++f) {
        const GameState& gs = t.frame(f).state;
        for (const Side side : {Side::A, Side::B}) {
            const std::vector<Stratagem>& phase = gs.stratagems[side_index(side)].used_this_phase;
            if (phase.empty()) continue;
            const StratagemDrawer d = stratagem_drawer(gs, side);
            for (const DrawerCard* c : all_cards(d)) {
                if (std::find(phase.begin(), phase.end(), c->row.stratagem) == phase.end() || c->row.usable) continue;
                ++used;
                EXPECT_TRUE(c->note.starts_with("Already used this ")) << c->name << ": " << c->note;
            }
        }
    }
    EXPECT_GT(used, 0);
}

// 15.01: at the moment of a stratagem's WHEN, what stops it is said: here its unit was already targeted this phase.
TEST(D190_StratagemDrawer, AtItsMomentARefusedOneSaysWhy_1501) {
    const Timeline t = game("m151_army_rules");
    ASSERT_TRUE(t.error().empty()) << t.error();
    int refused = 0;
    for (std::size_t f = 0; f < t.size(); ++f) {
        GameState gs = t.frame(f).state;
        const std::optional<WindowInfo> w = window_info(gs);
        if (!w || w->timing == WindowTiming::AfterRoll || w->timing == WindowTiming::BeforeRoll) continue;
        const StratagemDrawer before = stratagem_drawer(gs, w->side);
        for (const DrawerCard& c : before.now) {
            if (!c.row.faction) continue;
            GameState stopped = gs;
            for (const Unit& u : stopped.units) {
                stopped.stratagems[side_index(w->side)].targeted_this_phase.push_back(u.id);
            }
            const StratagemDrawer d = stratagem_drawer(stopped, w->side);
            for (const DrawerCard* other : all_cards(d)) {
                if (other->row.stratagem != c.row.stratagem) continue;
                ++refused;
                EXPECT_TRUE(other->uses.empty());
                EXPECT_TRUE(other->row.refused) << other->note;
                EXPECT_FALSE(other->note.starts_with(plain_text(other->row.card.when))) << other->note;
                EXPECT_EQ(other->note.find("15.01"), std::string::npos) << other->note;
            }
        }
    }
    EXPECT_GT(refused, 0);
}

// The same after a roll: Command Re-roll on a unit already targeted this phase, while the window is open for its player.
TEST(D190_StratagemDrawer, AfterARollARefusedCommandRerollSaysWhy_1501) {
    const Timeline t = game("m151_army_rules");
    ASSERT_TRUE(t.error().empty()) << t.error();
    int refused = 0;
    for (std::size_t f = 0; f < t.size(); ++f) {
        GameState gs = t.frame(f).state;
        const std::optional<WindowInfo> w = window_info(gs);
        if (!w || w->timing != WindowTiming::AfterRoll || !w->unit) continue;
        const auto row_of = [&](const GameState& s) {
            for (const StratagemRow& r : stratagem_list(s, w->side)) {
                if (r.stratagem == Stratagem::CommandReroll) return r;
            }
            return StratagemRow{};
        };
        if (!row_of(gs).usable) continue;
        gs.stratagems[side_index(w->side)].targeted_this_phase.push_back(*w->unit);
        const StratagemRow r = row_of(gs);
        ++refused;
        for (const StratagemRow& other : stratagem_list(gs, w->side)) {  // not its moment: its WHEN, never a limit
            if (other.stratagem == Stratagem::InsaneBravery) EXPECT_FALSE(other.refused) << other.why;
        }
        EXPECT_FALSE(r.usable);
        EXPECT_TRUE(r.refused) << r.why;
        EXPECT_NE(r.why.find("already been targeted"), std::string::npos) << r.why;
    }
    EXPECT_GT(refused, 0);
}

TEST(D190_StratagemDrawer, EmptyWithArmyRulesOff) {
    const Timeline t = game("m97_stratagems");
    ASSERT_TRUE(t.error().empty()) << t.error();
    EXPECT_TRUE(all_cards(stratagem_drawer(t.frame(0).state, Side::A)).empty());
}

TEST(D190_StratagemDrawer, ARecordsNameIsWrittenAsTheMockupsWriteIt) {
    EXPECT_EQ(title_case("LET THE GALAXY BURN"), "Let the Galaxy Burn");
    EXPECT_EQ(title_case("Fire Overwatch"), "Fire Overwatch");
}

// D-190 part 30: the price stands beside the name, so the sentence doesn't end with it.
TEST(D190_StratagemDrawer, ASummaryLeavesOutThePrice) {
    EXPECT_EQ(without_cost("Re-roll one of your rolls (1CP)."), "Re-roll one of your rolls.");
    EXPECT_EQ(without_cost("One unit (not CP)."), "One unit (not CP).");
    EXPECT_EQ(without_cost("Its Torrent weapons make 6 attacks."), "Its Torrent weapons make 6 attacks.");
    EXPECT_EQ(without_cost("CP)."), "CP).");
    EXPECT_EQ(without_cost(""), "");
}
