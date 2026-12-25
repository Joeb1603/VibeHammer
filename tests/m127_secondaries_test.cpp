// M127 (D-129): the secondary missions' engine (the Tournament Companion's step 6 and "Achieving Secondary Missions",
// docs/gdmissions/tournament_companion.md; the cards' WHEN DRAWN, docs/gdmissions/missions/secondary.md), on a deck of
// seven test cards (tests/data/missions/secondaries/; M128 adds the 18 real ones). D129_Load: the card files, the deck
// in a mission-pack game and what the data check refuses. D129_Choose: step 6, Fixed or Tactical chosen secretly and
// revealed together. D129_Draw: two cards drawn at the start of a Tactical player's Command phase, each its RollDice.
// D129_WhenDrawn: the redraws and selections. D129_Swap: the once-per-battle 1CP swap. D129_Achieve: achieving at the
// end of each turn (the turn's player first), Fixed cards scored as they stand, the caps. D129_Discard: the turn player's
// discards for 1CP. D129_Action: a card's action only while the card is active. D129_State: JSON. D129_Replay:
// tests/replays/m127_secondaries.json.

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include "core/data/datasheet.hpp"
#include "core/data/load_error.hpp"
#include "core/data/scenario_loader.hpp"
#include "core/data/secondary_cards.hpp"
#include "core/dice/dice.hpp"
#include "core/engine/engine.hpp"
#include "core/engine/replay.hpp"
#include "core/rules/secondaries.hpp"
#include "core/rules/unit_actions.hpp"
#include "core/serialization/json.hpp"
#include "core/state/battlefield_roles.hpp"
#include "core/state/mission_queries.hpp"
#include "core/state/pre_battle.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using wh40k::test::decider;
using wh40k::test::events_of;
using wh40k::test::neutral_action;
using wh40k::test::repo_root;
using Json = nlohmann::json;

namespace {

constexpr const char* kFixture = "tests/data/scenarios/m127_secondaries.json";
constexpr const char* kMission = "tests/data/missions/m127_secondaries.json";
constexpr const char* kCards = "tests/data/missions/secondaries/";

// The deck, in its order.
const std::vector<std::string> kDeck = {"Test Kills", "Test Hold",   "Test Centre", "Test Shuffle",
                                        "Test Pair",  "Test Beacon", "Test Cleanse"};

GameState fixture() { return load_scenario(repo_root() / kFixture, repo_root()); }
Json fixture_json() { return read_json_file(repo_root() / kFixture); }
Json card_json(const std::string& file) { return read_json_file(repo_root() / (std::string(kCards) + file)); }

GameState build(const Json& scenario, const std::vector<std::pair<std::string, Json>>& replace = {}) {
    return build_game_state(
        scenario, [](const std::string& f) { return load_datasheet(repo_root() / f); },
        [&replace](const std::string& f) {
            for (const auto& [path, j] : replace) {
                if (path == f) return j;
            }
            return read_json_file(repo_root() / f);
        });
}

std::string load_problem(const Json& scenario, const std::vector<std::pair<std::string, Json>>& replace = {}) {
    try {
        (void)build(scenario, replace);
    } catch (const DataError& e) {
        return e.what();
    }
    return {};
}

bool pending_roll(const GameState& gs, RollKind kind) {
    if (!gs.pending) return false;
    const auto* d = std::get_if<decision::RollDice>(&gs.pending->kind);
    return d != nullptr && d->roll == kind;
}

const decision::ResolveSecondary* pending_step(const GameState& gs) {
    return gs.pending ? std::get_if<decision::ResolveSecondary>(&gs.pending->kind) : nullptr;
}

std::vector<GameEvent> act(GameState& gs, const GameAction& a, std::vector<int> rolls = {}) {
    const Side side = decider(gs);
    const ValidationResult v = validate_action(gs, side, a);
    EXPECT_TRUE(v.ok()) << (v.ok() ? std::string() : v.reasons.front());
    ScriptedDice dice(std::move(rolls));
    return apply_action_paced(gs, side, a, dice);
}

// The dice that draw the card at `index` from a deck of `n` (D-129: k D6 read as a base-6 number).
std::vector<int> draw_dice(std::size_t index, std::size_t n) {
    std::vector<int> out;
    const int k = secondary_draw_dice(n);
    for (int i = k - 1; i >= 0; --i) {
        std::size_t p = 1;
        for (int j = 0; j < i; ++j) p *= 6;
        out.push_back(static_cast<int>((index / p) % 6) + 1);
    }
    return out;
}

// Draws `name` from the deck of the side whose draw is pending.
std::vector<GameEvent> draw(GameState& gs, const std::string& name) {
    EXPECT_TRUE(pending_roll(gs, RollKind::SecondaryDraw));
    const std::vector<std::string>& deck = secondary_hand(gs, decider(gs))->deck;
    const auto it = std::find(deck.begin(), deck.end(), name);
    EXPECT_NE(it, deck.end()) << name;
    return act(gs, action::RollDice{RollKind::SecondaryDraw, UnitId{0}},
               draw_dice(static_cast<std::size_t>(it - deck.begin()), deck.size()));
}

action::ChooseSecondaryMissions tactical() { return {SecondaryMode::Tactical, {}}; }
action::ChooseSecondaryMissions fixed(std::string a, std::string b) {
    return {SecondaryMode::Fixed, {std::move(a), std::move(b)}};
}

// Step 5 with Side A winning the roll-off and choosing itself as the Attacker: the game waits at step 6.
GameState at_step6() {
    GameState gs = fixture();
    ScriptedDice none({});
    (void)start_game_paced(gs, none);
    for (int i = 0; i < 2; ++i) (void)act(gs, action::RollDice{RollKind::RollOff, UnitId{0}}, {i == 0 ? 6 : 1});
    (void)act(gs, action::ChooseAttacker{Side::A});
    return gs;
}

// Step 6 answered, every unit set up (the first legal answer), Side A taking the first turn and every scout move
// skipped, all paced: battle round 1 waits at its first decision (Side A's first draw when it uses Tactical missions).
GameState at_battle(const action::ChooseSecondaryMissions& a, const action::ChooseSecondaryMissions& b) {
    GameState gs = at_step6();
    (void)act(gs, a);
    (void)act(gs, b);
    for (int guard = 0; guard < 64 && gs.pending && std::holds_alternative<decision::DeployUnits>(gs.pending->kind);
         ++guard) {
        (void)act(gs, legal_actions(gs, decider(gs)).front());
    }
    for (int i = 0; i < 2; ++i) (void)act(gs, action::RollDice{RollKind::RollOff, UnitId{0}}, {i == 0 ? 6 : 1});
    while (const std::optional<GameAction> skip = unrecorded_pre_battle_answer(gs)) (void)act(gs, *skip);
    EXPECT_EQ(gs.flow.battle_round, 1);
    return gs;
}

// Side A Tactical with `first` and `second` drawn, Side B Tactical: the game waits just after the draws.
GameState with_drawn(const std::string& first, const std::string& second) {
    GameState gs = at_battle(tactical(), tactical());
    (void)draw(gs, first);
    (void)draw(gs, second);
    return gs;
}

// Makes `name` an active Tactical card of `side`'s, as a draw would (without its WHEN DRAWN).
void give(GameState& gs, Side side, const std::string& name) {
    gs.mission->cards.push_back(secondary_scoring_card(gs, *find_secondary_card(gs, name), side, SecondaryMode::Tactical));
    std::vector<std::string>& deck = gs.mission->secondaries->hands[side_index(side)].deck;
    deck.erase(std::remove(deck.begin(), deck.end(), name), deck.end());
}

Unit& first_unit(GameState& gs, Side side) {
    return *std::find_if(gs.units.begin(), gs.units.end(), [side](const Unit& u) { return u.side == side; });
}

// Every model of the unit in a tight row around `centre`.
void place_at(Unit& u, Position centre) {
    for (std::size_t i = 0; i < u.models.size(); ++i) {
        u.models[i].position = Position{centre.x + 30.0f * static_cast<float>(i % 5) - 60.0f,
                                        centre.y + 30.0f * static_cast<float>(i / 5), 0.0f};
    }
}

Position board_centre(const GameState& gs) {
    return Position{gs.battlefield.width_mm / 2.0f, gs.battlefield.depth_mm / 2.0f, 0.0f};
}

// Neutral answers until a secondary mission decision, or the stage `until`.
void play_until_secondary(GameState& gs, int guard = 3000) {
    for (int i = 0; i < guard && gs.pending && pending_step(gs) == nullptr && !pending_roll(gs, RollKind::SecondaryDraw);
         ++i) {
        ScriptedDice dice(std::vector<int>(64, 1));
        (void)apply_action_paced(gs, decider(gs), neutral_action(gs), dice);
        while (gs.pending && pending_roll(gs, RollKind::SecondaryDraw) == false &&
               std::holds_alternative<decision::RollDice>(gs.pending->kind)) {
            ScriptedDice more(std::vector<int>(64, 1));
            const auto* d = std::get_if<decision::RollDice>(&gs.pending->kind);
            (void)apply_action_paced(gs, decider(gs), action::RollDice{d->roll, d->unit}, more);
        }
    }
}

int vp_of(const GameState& gs, Side side, const std::string& name) {
    const std::optional<std::size_t> ci = secondary_card_index(gs, side, name);
    if (!ci) return 0;
    int t = 0;
    for (const int v : gs.mission->cards[*ci].vp_by_round) t += v;
    return t;
}

}  // namespace

// ==== D129_Load: the card files and the deck ====

TEST(D129_Load, ACardFileGivesItsFixedAndTacticalBlocksWhenDrawnRulesAndActions) {
    const SecondaryCardFile kills = parse_secondary_card(card_json("test_kills.json"), "kills");
    EXPECT_EQ(kills.card.name, "Test Kills");
    ASSERT_TRUE(kills.card.fixed.has_value());
    ASSERT_EQ(kills.card.fixed->size(), 1u);
    EXPECT_TRUE(kills.card.fixed->front().rows.front().test.per);
    EXPECT_EQ(kills.card.tactical.front().rows.front().vp, 5);
    EXPECT_EQ(kills.card.when_drawn.redraw, WhenDrawnRedraw::Discard);
    EXPECT_TRUE(kills.card.when_drawn.optional);
    ASSERT_TRUE(kills.card.when_drawn.if_test.has_value());
    EXPECT_EQ(kills.card.when_drawn.if_test->at_most, 0);
    const SecondaryCardFile beacon = parse_secondary_card(card_json("test_beacon.json"), "beacon");
    EXPECT_FALSE(beacon.card.fixed.has_value());
    ASSERT_EQ(beacon.card.rules.size(), 1u);
    EXPECT_EQ(beacon.card.rules.front().when, CardRuleWhen::WhenDrawn);
    const SecondaryCardFile cleanse = parse_secondary_card(card_json("test_cleanse.json"), "cleanse");
    ASSERT_EQ(cleanse.actions.size(), 1u);
    EXPECT_EQ(cleanse.actions.front().secondary, "Test Cleanse");
    EXPECT_FALSE(cleanse.actions.front().side.has_value());
    // Strict: an unknown key, the wrong kind, an action with its own side.
    Json j = card_json("test_hold.json");
    j["extra"] = 1;
    EXPECT_THROW((void)parse_secondary_card(j, "x"), DataError);
    j = card_json("test_hold.json");
    j["kind"] = "vibehammer-primary-card";
    EXPECT_THROW((void)parse_secondary_card(j, "x"), DataError);
    j = card_json("test_cleanse.json");
    j["actions"][0]["side"] = "A";
    EXPECT_THROW((void)parse_secondary_card(j, "x"), DataError);
    j = card_json("test_kills.json");
    j["when_drawn"]["redraw"] = "burn";
    EXPECT_THROW((void)parse_secondary_card(j, "x"), DataError);
}

TEST(D129_Load, AMissionPackGamesMissionNamesTheDeckAndItsActionsBelongToTheirCard) {
    const GameState gs = fixture();
    ASSERT_TRUE(has_secondaries(gs));
    const Secondaries& s = *gs.mission->secondaries;
    ASSERT_EQ(s.deck.size(), kDeck.size());
    for (std::size_t i = 0; i < kDeck.size(); ++i) EXPECT_EQ(s.deck[i].name, kDeck[i]);
    for (const SecondaryHand& h : s.hands) EXPECT_EQ(h, SecondaryHand{});
    EXPECT_EQ(gs.mission->vp_caps.fixed_card, 20);
    const auto a = std::find_if(gs.actions.begin(), gs.actions.end(),
                                [](const ActionDefinition& d) { return d.name == "Test Cleanse"; });
    ASSERT_NE(a, gs.actions.end());
    EXPECT_EQ(a->secondary, "Test Cleanse");
    EXPECT_EQ(fixed_cards(gs), (std::vector<std::string>{"Test Kills", "Test Hold", "Test Centre"}));
    EXPECT_EQ(fixed_pairs(gs).size(), 3u);
    const Json j = gs;
    EXPECT_EQ(j.get<GameState>(), gs);
    // The M126 fixture's mission names no deck: no secondary missions.
    EXPECT_FALSE(has_secondaries(load_scenario(repo_root() / "tests/data/scenarios/m126_mission_pack.json", repo_root())));
}

TEST(D129_Load, TheDataCheckRefusesADeckTheGameCannotPlay) {
    const Json scenario = fixture_json();
    const Json mission = read_json_file(repo_root() / kMission);
    const auto with_card = [&](const std::string& file, const Json& card) {
        return load_problem(scenario, {{std::string(kCards) + file, card}});
    };
    // A block scored at a moment other than the end of a turn.
    Json bad = card_json("test_hold.json");
    bad["tactical"][0]["when"] = "end_of_your_command_phase";
    EXPECT_NE(with_card("test_hold.json", bad).find("D-129"), std::string::npos);
    // WHEN DRAWN conditions without a redraw.
    bad = card_json("test_shuffle.json");
    bad["when_drawn"].erase("redraw");
    EXPECT_NE(with_card("test_shuffle.json", bad).find("D-129"), std::string::npos);
    // A WHEN DRAWN naming a card not in the deck.
    bad = card_json("test_pair.json");
    bad["when_drawn"]["if_active"] = "Nothing";
    EXPECT_NE(with_card("test_pair.json", bad).find("not in the deck"), std::string::npos);
    // The same card twice.
    Json m = mission;
    m["secondary_deck"].push_back(m["secondary_deck"][0]);
    EXPECT_NE(load_problem(scenario, {{kMission, m}}).find("twice"), std::string::npos);
    // A Fixed mission without blocks; a card without Tactical blocks.
    bad = card_json("test_hold.json");
    bad["fixed"] = Json::array();
    EXPECT_NE(with_card("test_hold.json", bad).find("D-129"), std::string::npos);
    bad = card_json("test_hold.json");
    bad["tactical"] = Json::array();
    EXPECT_NE(with_card("test_hold.json", bad).find("D-129"), std::string::npos);
    // A deck outside a mission-pack game: a scenario naming the mission file directly.
    Json plain = read_json_file(repo_root() / "tests/data/scenarios/m118_search_and_destroy_44x60.json");
    plain["mission"] = kMission;
    EXPECT_NE(load_problem(plain).find("D-129"), std::string::npos);
    // A saved hand naming a card not in the deck.
    GameState gs = fixture();
    gs.mission->secondaries->hands[0].deck = {"Nothing"};
    Json saved = gs;
    EXPECT_THROW((void)saved.get<GameState>(), DataError);
}

// ==== D129_Choose: step 6 ====

TEST(D129_Choose, StepSixFollowsStepFiveEachPlayerChoosingSecretlyThenBothRevealed) {
    GameState gs = at_step6();
    EXPECT_EQ(gs.flow.stage, Stage::SelectSecondaries);
    ASSERT_TRUE(gs.pending.has_value());
    EXPECT_EQ(gs.pending->side, Side::A);
    ASSERT_TRUE(std::holds_alternative<decision::ChooseSecondaryMissions>(gs.pending->kind));
    const std::vector<GameAction> legal = legal_actions(gs, Side::A);
    ASSERT_EQ(legal.size(), 4u);  // Tactical (listed first), then each pair of the three Fixed cards
    EXPECT_EQ(std::get<action::ChooseSecondaryMissions>(legal[0]), tactical());
    EXPECT_EQ(std::get<action::ChooseSecondaryMissions>(legal[1]), fixed("Test Kills", "Test Hold"));
    // Side A's choice is noted down: nothing reveals it yet.
    const std::vector<GameEvent> first = act(gs, fixed("Test Hold", "Test Centre"));
    ASSERT_EQ(events_of<event::SecondaryMissionsChosen>(first).size(), 1u);
    EXPECT_TRUE(events_of<event::SecondaryMissionsRevealed>(first).empty());
    EXPECT_TRUE(active_secondaries(gs, Side::A).empty());
    EXPECT_EQ(gs.pending->side, Side::B);
    const std::vector<GameEvent> second = act(gs, tactical());
    const auto revealed = events_of<event::SecondaryMissionsRevealed>(second);
    ASSERT_EQ(revealed.size(), 1u);
    EXPECT_EQ(revealed[0].modes, (std::array<SecondaryMode, 2>{SecondaryMode::Fixed, SecondaryMode::Tactical}));
    EXPECT_EQ(revealed[0].fixed[0], (std::vector<std::string>{"Test Hold", "Test Centre"}));
    // Side A's two Fixed cards are active (the per-card cap), Side B's deck is every card.
    const std::vector<std::size_t> a = active_secondaries(gs, Side::A);
    ASSERT_EQ(a.size(), 2u);
    EXPECT_EQ(gs.mission->cards[a[0]].name, "Test Hold");
    EXPECT_EQ(gs.mission->cards[a[0]].kind, CardKind::Secondary);
    EXPECT_EQ(gs.mission->cards[a[0]].cap, 20);
    EXPECT_EQ(gs.mission->cards[a[0]].blocks, *find_secondary_card(gs, "Test Hold")->fixed);
    EXPECT_EQ(secondary_hand(gs, Side::B)->deck, kDeck);
    EXPECT_TRUE(secondary_hand(gs, Side::A)->deck.empty());
    // Then step 8: the Defender (Side B) sets up first.
    EXPECT_EQ(gs.flow.stage, Stage::Deploy);
    EXPECT_EQ(gs.pending->side, Side::B);
}

TEST(D129_Choose, AFixedChoiceIsTwoDifferentCardsThatCanBeFixedMissions) {
    GameState gs = at_step6();
    const auto refused = [&gs](const action::ChooseSecondaryMissions& a) {
        const ValidationResult v = validate_action(gs, Side::A, a);
        return !v.ok() && v.reasons.front().find("D-129") != std::string::npos;
    };
    EXPECT_TRUE(refused({SecondaryMode::Fixed, {"Test Hold"}}));
    EXPECT_TRUE(refused(fixed("Test Hold", "Test Hold")));
    EXPECT_TRUE(refused(fixed("Test Hold", "Test Shuffle")));  // Tactical only
    EXPECT_TRUE(refused({SecondaryMode::Tactical, {"Test Hold"}}));
    EXPECT_TRUE(refused({SecondaryMode::Undecided, {}}));
    EXPECT_FALSE(validate_action(gs, Side::B, tactical()).ok());  // Side A chooses first
}

TEST(D129_Choose, WithoutADeckStepFiveIsFollowedByStepEight) {
    GameState gs = load_scenario(repo_root() / "tests/data/scenarios/m126_mission_pack.json", repo_root());
    ScriptedDice none({});
    (void)start_game_paced(gs, none);
    for (int i = 0; i < 2; ++i) (void)act(gs, action::RollDice{RollKind::RollOff, UnitId{0}}, {i == 0 ? 6 : 1});
    (void)act(gs, action::ChooseAttacker{Side::A});
    EXPECT_EQ(gs.flow.stage, Stage::Deploy);
}

// ==== D129_Draw: the start of a Tactical player's Command phase ====

TEST(D129_Draw, ATacticalPlayerDrawsTwoCardsAtTheStartOfTheirCommandPhaseEachItsOwnRoll) {
    GameState gs = at_battle(tactical(), fixed("Test Kills", "Test Hold"));
    EXPECT_EQ(gs.flow.stage, Stage::StartOfCommandPhase);
    ASSERT_TRUE(pending_roll(gs, RollKind::SecondaryDraw));
    EXPECT_EQ(gs.pending->side, Side::A);
    ASSERT_TRUE(roll_dice_info(gs).has_value());
    EXPECT_EQ(roll_dice_info(gs)->dice, 2);  // seven cards: two D6 at a time
    const std::vector<GameEvent> e = draw(gs, "Test Hold");
    ASSERT_EQ(events_of<event::SecondaryMissionDrawn>(e).size(), 1u);
    EXPECT_EQ(events_of<event::SecondaryMissionDrawn>(e)[0].card, "Test Hold");
    ASSERT_TRUE(pending_roll(gs, RollKind::SecondaryDraw));
    (void)draw(gs, "Test Centre");
    EXPECT_FALSE(pending_roll(gs, RollKind::SecondaryDraw));
    EXPECT_EQ(secondary_hand(gs, Side::A)->deck.size(), kDeck.size() - 2);
    std::vector<std::string> active;
    for (const std::size_t ci : active_secondaries(gs, Side::A)) active.push_back(gs.mission->cards[ci].name);
    EXPECT_EQ(active, (std::vector<std::string>{"Test Hold", "Test Centre"}));
    // A Tactical card plays its Tactical blocks.
    EXPECT_EQ(gs.mission->cards[active_secondaries(gs, Side::A)[0]].blocks, find_secondary_card(gs, "Test Hold")->tactical);
    EXPECT_FALSE(gs.mission->cards[active_secondaries(gs, Side::A)[0]].cap.has_value());
}

TEST(D129_Draw, TheDrawIsAUniformPickFromTheDiceAValuePastTheLastFullRoundIsRolledAgain) {
    GameState gs = at_battle(tactical(), tactical());
    // Seven cards: 6,6 is 35, past 7 x 5 = 35 values: rolled again; 1,2 is 1: the second card.
    (void)act(gs, action::RollDice{RollKind::SecondaryDraw, UnitId{0}}, {6, 6, 1, 2});
    std::vector<std::string> deck = kDeck;
    deck.erase(deck.begin() + 1);
    EXPECT_EQ(secondary_hand(gs, Side::A)->deck, deck);
    // Six cards left: one D6 (6^1 is at least 6); a 5 is 4: the fifth card left ("Test Beacon").
    ASSERT_EQ(roll_dice_info(gs)->dice, 1);
    (void)act(gs, action::RollDice{RollKind::SecondaryDraw, UnitId{0}}, {5});
    EXPECT_TRUE(secondary_active(gs, Side::A, "Test Beacon"));
}

TEST(D129_Draw, AFixedPlayerDrawsNothingAndInlinePlayMakesTheDrawsAsAnyRoll) {
    GameState gs = at_battle(fixed("Test Kills", "Test Hold"), tactical());
    EXPECT_FALSE(pending_roll(gs, RollKind::SecondaryDraw));
    EXPECT_EQ(active_secondaries(gs, Side::A).size(), 2u);
    // Inline play: Side B's draws are rolled when its Command phase starts.
    GameState t = at_battle(tactical(), tactical());
    ScriptedDice dice({1, 3, 1});  // index 2 of 7 (Test Centre), then index 0 of 6 (Test Kills)
    const std::vector<GameEvent> e = apply_action(t, Side::A, action::RollDice{RollKind::SecondaryDraw, UnitId{0}}, dice);
    EXPECT_EQ(events_of<event::SecondaryMissionDrawn>(e).size(), 2u);
    // Test Kills' WHEN DRAWN is "you can": a decision, which inline play stops at.
    ASSERT_NE(pending_step(t), nullptr);
    EXPECT_EQ(pending_step(t)->step, SecondaryStep::WhenDrawn);
}

// ==== D129_WhenDrawn ====

TEST(D129_WhenDrawn, AMandatoryRedrawInTheFirstBattleRoundDrawsANewCardThenShufflesThisOneBack) {
    GameState gs = at_battle(tactical(), tactical());
    std::vector<GameEvent> e = draw(gs, "Test Shuffle");
    const auto discarded = events_of<event::SecondaryMissionDiscarded>(e);
    ASSERT_EQ(discarded.size(), 1u);
    EXPECT_EQ(discarded[0].why, SecondaryDiscard::ShuffledBack);
    EXPECT_FALSE(secondary_active(gs, Side::A, "Test Shuffle"));
    // The new card is drawn first: Test Shuffle is not in the deck to be drawn again.
    const std::vector<std::string>& deck = secondary_hand(gs, Side::A)->deck;
    EXPECT_EQ(std::find(deck.begin(), deck.end(), "Test Shuffle"), deck.end());
    ASSERT_TRUE(pending_roll(gs, RollKind::SecondaryDraw));
    (void)draw(gs, "Test Hold");
    EXPECT_TRUE(secondary_active(gs, Side::A, "Test Hold"));
    // Then it is shuffled back into the deck (in the deck's order).
    const std::vector<std::string>& after = secondary_hand(gs, Side::A)->deck;
    EXPECT_NE(std::find(after.begin(), after.end(), "Test Shuffle"), after.end());
    EXPECT_EQ(after.size(), kDeck.size() - 1);
    // The second of the two draws still follows.
    EXPECT_TRUE(pending_roll(gs, RollKind::SecondaryDraw));
    // From the second battle round it stays: the condition fails.
    GameState later = at_battle(tactical(), tactical());
    later.flow.battle_round = 2;
    (void)draw(later, "Test Shuffle");
    EXPECT_TRUE(secondary_active(later, Side::A, "Test Shuffle"));
}

TEST(D129_WhenDrawn, AnOptionalRedrawIsThePlayersDecisionOnlyWhenItsConditionsHold) {
    GameState gs = at_battle(tactical(), tactical());
    (void)draw(gs, "Test Kills");  // no enemy unit wholly within No Man's Land: "you can" discard it
    const decision::ResolveSecondary* d = pending_step(gs);
    ASSERT_NE(d, nullptr);
    EXPECT_EQ(d->step, SecondaryStep::WhenDrawn);
    EXPECT_EQ(d->card, "Test Kills");
    const std::vector<GameAction> legal = legal_actions(gs, Side::A);
    ASSERT_EQ(legal.size(), 2u);
    EXPECT_EQ(std::get<action::ResolveSecondary>(legal[0]).card, std::nullopt);  // keep it (listed first)
    // Discarded: a new card is drawn, and Test Kills is not shuffled back.
    const std::vector<GameEvent> e = act(gs, action::ResolveSecondary{SecondaryStep::WhenDrawn, "Test Kills"});
    ASSERT_EQ(events_of<event::SecondaryMissionDiscarded>(e).size(), 1u);
    EXPECT_EQ(events_of<event::SecondaryMissionDiscarded>(e)[0].why, SecondaryDiscard::WhenDrawn);
    EXPECT_EQ(secondary_hand(gs, Side::A)->discarded, (std::vector<std::string>{"Test Kills"}));
    (void)draw(gs, "Test Hold");
    EXPECT_FALSE(secondary_active(gs, Side::A, "Test Kills"));
    // Kept: it stays active.
    GameState kept = at_battle(tactical(), tactical());
    (void)draw(kept, "Test Kills");
    (void)act(kept, action::ResolveSecondary{SecondaryStep::WhenDrawn, std::nullopt});
    EXPECT_TRUE(secondary_active(kept, Side::A, "Test Kills"));
    EXPECT_TRUE(pending_roll(kept, RollKind::SecondaryDraw));
    // An enemy unit wholly within No Man's Land: no redraw is offered.
    GameState held = at_battle(tactical(), tactical());
    place_at(first_unit(held, Side::B), board_centre(held));
    ASSERT_TRUE(held.deployment_map.has_value());
    (void)draw(held, "Test Kills");
    EXPECT_EQ(pending_step(held), nullptr);
    EXPECT_TRUE(pending_roll(held, RollKind::SecondaryDraw));
}

TEST(D129_WhenDrawn, IfAnotherCardIsActiveForYouAndAWhenDrawnSelection) {
    GameState gs = at_battle(tactical(), tactical());
    // Test Pair alone: its condition (Test Beacon active for you) fails.
    (void)draw(gs, "Test Pair");
    EXPECT_EQ(pending_step(gs), nullptr);
    // Test Beacon: WHEN DRAWN, select one friendly unit to be the beacon.
    (void)draw(gs, "Test Beacon");
    ASSERT_TRUE(gs.pending.has_value());
    const auto* sel = std::get_if<decision::SelectCardItems>(&gs.pending->kind);
    ASSERT_NE(sel, nullptr);
    EXPECT_EQ(gs.mission->cards[sel->card].name, "Test Beacon");
    const GameAction pick = legal_actions(gs, Side::A).front();
    const std::vector<GameEvent> e = act(gs, pick);
    EXPECT_EQ(events_of<event::TagAdded>(e).size(), 1u);
    // With Test Beacon active, Test Pair's redraw is offered.
    GameState both = at_battle(tactical(), tactical());
    give(both, Side::A, "Test Beacon");
    (void)draw(both, "Test Pair");
    ASSERT_NE(pending_step(both), nullptr);
    EXPECT_EQ(pending_step(both)->card, "Test Pair");
}

// ==== D129_Swap: the end of the Command phase ====

TEST(D129_Swap, OncePerBattleSpend1CPToDiscardAnActiveCardAndDrawANewOne) {
    GameState gs = with_drawn("Test Hold", "Test Centre");
    play_until_secondary(gs);
    EXPECT_EQ(gs.flow.stage, Stage::EndOfCommandPhase);
    const decision::ResolveSecondary* d = pending_step(gs);
    ASSERT_NE(d, nullptr);
    EXPECT_EQ(d->step, SecondaryStep::Swap);
    const std::vector<GameAction> legal = legal_actions(gs, Side::A);
    ASSERT_EQ(legal.size(), 3u);  // none (listed first), then each active card
    EXPECT_EQ(std::get<action::ResolveSecondary>(legal[0]).card, std::nullopt);
    const int cp = gs.command_points[0];
    ASSERT_GE(cp, 1);
    // With no CP the swap is refused.
    GameState poor = gs;
    poor.command_points[0] = 0;
    EXPECT_FALSE(validate_action(poor, Side::A, action::ResolveSecondary{SecondaryStep::Swap, "Test Hold"}).ok());
    const std::vector<GameEvent> e = act(gs, action::ResolveSecondary{SecondaryStep::Swap, "Test Hold"});
    ASSERT_EQ(events_of<event::SecondaryMissionDiscarded>(e).size(), 1u);
    EXPECT_EQ(events_of<event::SecondaryMissionDiscarded>(e)[0].why, SecondaryDiscard::Swap);
    EXPECT_EQ(gs.command_points[0], cp - 1);
    EXPECT_TRUE(secondary_hand(gs, Side::A)->swap_used);
    EXPECT_FALSE(secondary_active(gs, Side::A, "Test Hold"));
    (void)draw(gs, "Test Cleanse");
    EXPECT_TRUE(secondary_active(gs, Side::A, "Test Cleanse"));
    EXPECT_EQ(gs.flow.stage, Stage::MoveUnits);
    // Once used, it is not offered again.
    GameState used = at_battle(tactical(), tactical());
    used.mission->secondaries->hands[0].swap_used = true;
    (void)draw(used, "Test Hold");
    (void)draw(used, "Test Centre");
    EXPECT_EQ(pending_step(used), nullptr);
    EXPECT_EQ(used.flow.stage, Stage::MoveUnits);
}

// ==== D129_Achieve: the end of each turn ====

TEST(D129_Achieve, ATacticalCardsConditionsMetGainItsVPAndItIsAchievedOrTheCardIsKept) {
    GameState gs = with_drawn("Test Hold", "Test Centre");
    place_at(first_unit(gs, Side::A), board_centre(gs));
    (void)act(gs, action::ResolveSecondary{SecondaryStep::Swap, std::nullopt});
    play_until_secondary(gs);
    EXPECT_EQ(gs.flow.stage, Stage::EndOfTurn);
    const decision::ResolveSecondary* d = pending_step(gs);
    ASSERT_NE(d, nullptr);
    EXPECT_EQ(d->step, SecondaryStep::Achieve);
    EXPECT_EQ(d->card, "Test Centre");
    EXPECT_EQ(std::get<action::ResolveSecondary>(legal_actions(gs, Side::A)[0]).card, "Test Centre");  // gain (first)
    GameState kept = gs;
    const std::vector<GameEvent> e = act(gs, action::ResolveSecondary{SecondaryStep::Achieve, "Test Centre"});
    const auto achieved = events_of<event::SecondaryMissionAchieved>(e);
    ASSERT_EQ(achieved.size(), 1u);
    EXPECT_EQ(achieved[0].vp, 3);
    EXPECT_EQ(events_of<event::MissionVpScored>(e).size(), 1u);
    EXPECT_EQ(vp_of(gs, Side::A, "Test Centre"), 3);
    EXPECT_FALSE(secondary_active(gs, Side::A, "Test Centre"));
    EXPECT_EQ(secondary_hand(gs, Side::A)->achieved, (std::vector<std::string>{"Test Centre"}));
    // Kept: no VP, still active.
    (void)act(kept, action::ResolveSecondary{SecondaryStep::Achieve, std::nullopt});
    EXPECT_EQ(vp_of(kept, Side::A, "Test Centre"), 0);
    EXPECT_TRUE(secondary_active(kept, Side::A, "Test Centre"));
    // Then the turn player's discards.
    ASSERT_NE(pending_step(gs), nullptr);
    EXPECT_EQ(pending_step(gs)->step, SecondaryStep::Discard);
}

TEST(D129_Achieve, TheTurnsPlayerAchievesAndDiscardsFirstThenTheirOpponentAchieves) {
    GameState gs = with_drawn("Test Hold", "Test Centre");
    place_at(first_unit(gs, Side::A), board_centre(gs));
    give(gs, Side::B, "Test Kills");  // end of a turn: 5VP if an enemy unit was destroyed this turn
    (void)act(gs, action::ResolveSecondary{SecondaryStep::Swap, std::nullopt});
    // Test Kills's condition, put in place by hand during the turn (the End of Turn step queues each player's decisions
    // as it starts): one of Side A's units destroyed this turn.
    ASSERT_TRUE(gs.mission->state.has_value());
    DestroyedUnit lost;
    lost.unit = first_unit(gs, Side::A).id;
    lost.side = Side::A;
    lost.turn = battle_turn(gs);
    gs.mission->state->history.destroyed_units.push_back(lost);
    play_until_secondary(gs);
    ASSERT_EQ(gs.flow.stage, Stage::EndOfTurn);
    std::vector<std::pair<Side, SecondaryStep>> order;
    for (int guard = 0; guard < 10 && pending_step(gs) != nullptr; ++guard) {
        order.emplace_back(gs.pending->side, pending_step(gs)->step);
        (void)act(gs, legal_actions(gs, decider(gs)).front());
    }
    ASSERT_GE(order.size(), 3u);
    EXPECT_EQ(order[0], (std::pair{Side::A, SecondaryStep::Achieve}));
    EXPECT_EQ(order[1], (std::pair{Side::A, SecondaryStep::Discard}));
    EXPECT_EQ(order[2], (std::pair{Side::B, SecondaryStep::Achieve}));
    EXPECT_EQ(vp_of(gs, Side::B, "Test Kills"), 5);
}

TEST(D129_Achieve, FixedCardsScoreAsTheyStandStayActiveAndAreCappedAt20VPEach) {
    GameState gs = at_battle(fixed("Test Centre", "Test Hold"), tactical());
    place_at(first_unit(gs, Side::A), board_centre(gs));
    const std::size_t centre = *secondary_card_index(gs, Side::A, "Test Centre");
    // 19VP put in place by hand in a later round's slot, so only the card's own cap bites (the round cap counts round 1's).
    gs.mission->cards[centre].vp_by_round = {0, 0, 0, 0, 19};
    std::vector<GameEvent> events;
    for (int i = 0; i < 3000 && gs.pending && gs.flow.stage != Stage::StartOfTurn &&
                    !(gs.flow.stage == Stage::EndOfTurn && pending_step(gs) != nullptr);
         ++i) {
        ScriptedDice dice(std::vector<int>(64, 1));
        const std::vector<GameEvent> e = apply_action_paced(gs, decider(gs), neutral_action(gs), dice);
        events.insert(events.end(), e.begin(), e.end());
        if (gs.flow.turn_in_round == 1) break;
    }
    EXPECT_EQ(vp_of(gs, Side::A, "Test Centre"), 20);  // 2VP, capped at 20 for the card
    EXPECT_TRUE(secondary_active(gs, Side::A, "Test Centre"));
    bool scored = false;
    for (const auto& s : events_of<event::MissionVpScored>(events)) {
        if (s.card_name == "Test Centre") {
            scored = true;
            EXPECT_EQ(s.vp, 1);
            EXPECT_EQ(s.ignored, 1);
        }
    }
    EXPECT_TRUE(scored);
}

TEST(D129_Achieve, TheSecondaryCapsPerBattleRoundApply) {
    GameState gs = with_drawn("Test Hold", "Test Centre");
    place_at(first_unit(gs, Side::A), board_centre(gs));
    gs.mission->vp_caps.secondary.round = 2;
    (void)act(gs, action::ResolveSecondary{SecondaryStep::Swap, std::nullopt});
    play_until_secondary(gs);
    const std::vector<GameEvent> e = act(gs, action::ResolveSecondary{SecondaryStep::Achieve, "Test Centre"});
    ASSERT_EQ(events_of<event::SecondaryMissionAchieved>(e).size(), 1u);
    EXPECT_EQ(events_of<event::SecondaryMissionAchieved>(e)[0].vp, 2);
    EXPECT_EQ(vp_of(gs, Side::A, "Test Centre"), 2);
}

// ==== D129_Discard: the end of your turn ====

TEST(D129_Discard, TheTurnsPlayerCanDiscardOneOrMoreActiveCardsGaining1CP) {
    GameState gs = with_drawn("Test Hold", "Test Pair");
    (void)act(gs, action::ResolveSecondary{SecondaryStep::Swap, std::nullopt});
    play_until_secondary(gs);
    ASSERT_EQ(gs.flow.stage, Stage::EndOfTurn);
    ASSERT_NE(pending_step(gs), nullptr);
    ASSERT_EQ(pending_step(gs)->step, SecondaryStep::Discard);  // nothing achieved: straight to the discards
    const int cp = gs.command_points[0];
    std::vector<GameEvent> e = act(gs, action::ResolveSecondary{SecondaryStep::Discard, "Test Hold"});
    EXPECT_EQ(gs.command_points[0], cp + 1);
    ASSERT_EQ(events_of<event::SecondaryMissionDiscarded>(e).size(), 1u);
    EXPECT_EQ(events_of<event::SecondaryMissionDiscarded>(e)[0].why, SecondaryDiscard::EndOfTurn);
    // Another: no more CP.
    ASSERT_NE(pending_step(gs), nullptr);
    e = act(gs, action::ResolveSecondary{SecondaryStep::Discard, "Test Pair"});
    EXPECT_EQ(gs.command_points[0], cp + 1);
    EXPECT_EQ(secondary_hand(gs, Side::A)->discarded, (std::vector<std::string>{"Test Hold", "Test Pair"}));
    EXPECT_TRUE(active_secondaries(gs, Side::A).empty());
    // Not at the end of the opponent's turn: Side B's turn follows with no discard for Side A.
    EXPECT_EQ(pending_step(gs), nullptr);
    EXPECT_FALSE(secondary_hand(gs, Side::A)->discard_cp_gained);  // the step has ended
    // Refused: a card that is not active.
    GameState other = with_drawn("Test Hold", "Test Pair");
    (void)act(other, action::ResolveSecondary{SecondaryStep::Swap, std::nullopt});
    play_until_secondary(other);
    EXPECT_FALSE(validate_action(other, Side::A, action::ResolveSecondary{SecondaryStep::Discard, "Test Kills"}).ok());
}

// ==== D129_Action: a card's action ====

TEST(D129_Action, ACardsActionCanBeStartedOnlyWhileTheCardIsActiveForTheUnitsPlayer) {
    GameState gs = with_drawn("Test Hold", "Test Pair");
    (void)act(gs, action::ResolveSecondary{SecondaryStep::Swap, std::nullopt});
    for (int i = 0; i < 3000 && gs.pending && gs.flow.stage != Stage::Shoot; ++i) {
        ScriptedDice dice(std::vector<int>(64, 1));
        (void)apply_action_paced(gs, decider(gs), neutral_action(gs), dice);
    }
    ASSERT_EQ(gs.flow.stage, Stage::Shoot);
    const std::size_t action = static_cast<std::size_t>(
        std::find_if(gs.actions.begin(), gs.actions.end(), [](const ActionDefinition& d) { return d.name == "Test Cleanse"; }) -
        gs.actions.begin());
    const Unit& u = first_unit(gs, Side::A);
    const std::optional<std::string> problem = start_action_problem(gs, u, action);
    ASSERT_TRUE(problem.has_value());
    EXPECT_NE(problem->find("D-129"), std::string::npos) << *problem;
    give(gs, Side::A, "Test Cleanse");
    const std::optional<std::string> now = start_action_problem(gs, first_unit(gs, Side::A), action);
    EXPECT_TRUE(!now || now->find("D-129") == std::string::npos) << *now;
}

// ==== D129_State: JSON ====

TEST(D129_State, TheSecondariesRoundTripThroughJSON) {
    GameState gs = at_battle(tactical(), tactical());
    (void)draw(gs, "Test Kills");  // its WHEN DRAWN offered at once (D-129 part 4): dues in the state
    ASSERT_NE(pending_step(gs), nullptr);
    gs.mission->secondaries->hands[1].discarded = {"Test Hold"};
    gs.mission->secondaries->hands[1].achieved = {"Test Pair"};
    gs.mission->secondaries->hands[1].swap_used = true;
    const Json j = gs;
    EXPECT_EQ(j.get<GameState>(), gs);
    ASSERT_TRUE(j.at("mission").contains("secondaries"));
    EXPECT_FALSE(j.at("mission").at("secondaries").at("due").empty());
    // An inactive card writes "active": false.
    GameState off = gs;
    off.mission->cards[*secondary_card_index(off, Side::A, "Test Kills")].active = false;
    const Json k = off;
    EXPECT_EQ(k.get<GameState>(), off);
    // Older files: no "secondaries", no "active".
    const GameState plain = load_scenario(repo_root() / "tests/data/scenarios/m126_mission_pack.json", repo_root());
    const Json p = plain;
    EXPECT_FALSE(p.at("mission").contains("secondaries"));
    // A bad due is refused.
    Json bad = j;
    bad["mission"]["secondaries"]["due"][0]["step"] = "burn";
    EXPECT_THROW((void)bad.get<GameState>(), DataError);
}

// ==== D129_Replay: tests/replays/m127_secondaries.json ====

namespace {

std::filesystem::path m127_path() { return repo_root() / "tests/replays/m127_secondaries.json"; }

// From the scenario (seed 127): steps 5 and 6 (Side A Tactical, Side B Fixed), the armies set up, the first turn, then
// Side A's draws at the start of battle round 1's Command phase and its WHEN DRAWN, every answer the first listed. Stops
// once Side A's Movement phase starts.
Match m127_match() {
    Match match(fixture(), RollMode::Paced);
    for (int guard = 0; guard < 400 && match.state().pending; ++guard) {
        const GameState& gs = match.state();
        if (gs.flow.stage == Stage::MoveUnits) break;
        GameAction a = neutral_action(gs);
        if (std::holds_alternative<decision::ChooseSecondaryMissions>(gs.pending->kind) && decider(gs) == Side::B) {
            a = legal_actions(gs, Side::B)[1];  // the first pair of Fixed cards
        }
        const ValidationResult v = match.submit(decider(gs), a);
        EXPECT_TRUE(v.ok()) << (v.ok() ? std::string() : v.reasons.front());
    }
    return match;
}

}  // namespace

TEST(D129_Replay, TheM127ReplayChoosesAndDrawsSecondaryMissions) {
    const Replay saved = load_replay(m127_path());
    EXPECT_EQ(saved.format, kReplayFormatMissionSequence);  // written before format 9 (D-199)
    const ReplayResult r = run_replay(saved, repo_root());
    ASSERT_TRUE(r.ok()) << *r.failed_step << ": " << r.reasons.front();
    EXPECT_EQ(replay_expectation(r.final_state), saved.expect);
    EXPECT_EQ(r.final_state.flow.stage, Stage::MoveUnits);
    EXPECT_EQ(events_of<event::SecondaryMissionsRevealed>(r.events).size(), 1u);
    EXPECT_GE(events_of<event::SecondaryMissionDrawn>(r.events).size(), 2u);
    EXPECT_EQ(active_secondaries(r.final_state, Side::B).size(), 2u);
    const Match match = m127_match();
    EXPECT_EQ(match.steps(), saved.steps);
    EXPECT_EQ(match.state(), r.final_state);
}

// Writes tests/replays/m127_secondaries.json. Run on purpose only:
//   wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D129_Replay.DISABLED_RegenerateM127Replay
TEST(D129_Replay, DISABLED_RegenerateM127Replay) {
    const Match match = m127_match();
    Replay replay = match.to_replay(
        "M127 (D-129): a mission-pack game on tests/data/scenarios/m127_secondaries.json (seed 127; the M127 test deck): "
        "steps 5 and 6 (Side A Tactical, Side B Fixed), the armies set up, the first turn, Side A's two draws at the "
        "start of battle round 1's Command phase with their WHEN DRAWN and the end of its Command phase. Stops as Side "
        "A's Movement phase starts.");
    replay.initial = ReplayInitial{kFixture, 127, std::nullopt};
    const ReplayResult r = run_replay(replay, repo_root());
    ASSERT_TRUE(r.ok()) << *r.failed_step << ": " << r.reasons.front();
    replay.expect = replay_expectation(r.final_state);
    std::printf("steps %zu\n", replay.steps.size());
    save_replay(replay, m127_path());
}
