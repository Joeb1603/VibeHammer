// D-181 (the clarity batch, playtest 2026-12-20): the roll box. Where it goes beside the board (item 4), the matchup of
// an attack roll with its working (item 12), re-rolled dice on their own (item 13), the attack dice in words (item 18),
// a test's verdict (item 21), the empty wound and save steps dropped (item 6), and player-facing text without rule
// codes.

#include <gtest/gtest.h>

#include <algorithm>
#include <string>
#include <vector>

#include "core/engine/engine.hpp"
#include "dice_cards.hpp"
#include "session.hpp"
#include "support/engine_helpers.hpp"
#include "support/monster_fixtures.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::client;
namespace mf = wh40k::test::monsters;

namespace {

const DiceCard* find_card(const std::vector<DiceCard>& cards, const std::string& title) {
    for (const DiceCard& c : cards) {
        if (c.title == title) return &c;
    }
    return nullptr;
}

std::vector<ShotDeclaration> lascannons_at(const GameState& gs, std::size_t target) {
    std::vector<ShotDeclaration> out;
    for (std::size_t i = 1; i < gs.units[mf::kHavocs].models.size(); ++i) {
        out.push_back(ShotDeclaration{gs.units[mf::kHavocs].models[i].id, 0, 0, gs.units[target].id});
    }
    return out;
}

const StatCell* cell(const StatBlock& b, const std::string& label) {
    for (const StatCell& c : b.stats) {
        if (c.label == label) return &c;
    }
    return nullptr;
}

bool contains(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

}  // namespace

TEST(D181_PlainText, RuleCodesAreLeftOut) {
    EXPECT_EQ(plain_text("Need 3+ to hit (modifier -1, capped from -2, D-011)"), "Need 3+ to hit (modifier -1, capped from -2)");
    EXPECT_EQ(plain_text("Need 6 to hit (snap shooting, 15.09): an unmodified 6"), "Need 6 to hit (snap shooting): an unmodified 6");
    EXPECT_EQ(plain_text("Random D (D6): rolled once (D-069); lost"), "Random D (D6): rolled once; lost");
    EXPECT_EQ(plain_text("[24.38] Wound re-rolls"), "Wound re-rolls");
    EXPECT_EQ(plain_text("Benefit of cover (24.33, 13.08)"), "Benefit of cover");
    EXPECT_EQ(plain_text("1: 1 mortal wound (psychic, 22.03)"), "1: 1 mortal wound (psychic)");
    EXPECT_EQ(plain_text("app 05.04.05 (05.04.05)"), "app 05.04.05");
    EXPECT_EQ(plain_text("10.02: it has already shot"), "it has already shot");
    EXPECT_EQ(plain_text("25.04 (D-154): too many"), "too many");
    EXPECT_EQ(plain_text("10.02 is a rule"), "10.02 is a rule");
    // Not codes: dice, distances, numbers.
    EXPECT_EQ(plain_text("D6+3: rolled a 3 (2.5\" away), so 6"), "D6+3: rolled a 3 (2.5\" away), so 6");
    EXPECT_EQ(plain_text("(10 models)"), "(10 models)");
}

TEST(D181_RollBox, ItGoesInTheWiderStripBesideTheBoard) {
    // A 1600 px area with the board in the middle third: 500 px each side.
    const RollBoxSpot left = roll_box_spot(0.0f, 50.0f, 1600.0f, 600.0f, 400.0f, 300.0f, 450.0f, 8.0f);
    EXPECT_TRUE(left.beside_board);
    EXPECT_FLOAT_EQ(left.width, 450.0f);
    EXPECT_FLOAT_EQ(left.x, 600.0f - 8.0f - 450.0f);
    EXPECT_FLOAT_EQ(left.y, 58.0f);
    // More room on the right.
    const RollBoxSpot right = roll_box_spot(0.0f, 0.0f, 1600.0f, 200.0f, 400.0f, 300.0f, 450.0f, 8.0f);
    EXPECT_TRUE(right.beside_board);
    EXPECT_FLOAT_EQ(right.x, 608.0f);
    // No strip wide enough: the area's top-left corner, at its least width.
    const RollBoxSpot corner = roll_box_spot(0.0f, 0.0f, 1000.0f, 100.0f, 800.0f, 300.0f, 450.0f, 8.0f);
    EXPECT_FALSE(corner.beside_board);
    EXPECT_FLOAT_EQ(corner.x, 8.0f);
    EXPECT_FLOAT_EQ(corner.width, 300.0f);
    // Codex's review of PR 133: a board panned off to the left leaves no strip there; the box stays on screen.
    const RollBoxSpot panned = roll_box_spot(0.0f, 0.0f, 1000.0f, -900.0f, 400.0f, 276.0f, 476.0f, 8.0f);
    EXPECT_TRUE(panned.beside_board);
    EXPECT_GE(panned.x, 0.0f);
    EXPECT_LE(panned.x + panned.width, 1000.0f);
    // A board panned off to the right: the box is to its left, still on screen.
    const RollBoxSpot off_right = roll_box_spot(0.0f, 0.0f, 1000.0f, 1500.0f, 400.0f, 276.0f, 476.0f, 8.0f);
    EXPECT_GE(off_right.x, 0.0f);
    EXPECT_LE(off_right.x + off_right.width, 1000.0f);
}

// Codex's review of PR 133: in Indirect shooting (10.07) an unmodified roll of 1-5 fails whatever the BS, so the working
// says only a 6+ hits, not the BS's own number.
TEST(D181_Matchup, TheHitWorkingCountsIndirectShootingsFailures) {
    GameState gs = mf::at_side_a_shooting();
    const action::Shoot shoot{gs.units[mf::kHavocs].id, ShootingType::Normal, lascannons_at(gs, mf::kTyrant)};
    std::vector<LogEntry> log{LogEntry{"Shoot", apply_action_paced(gs, Side::A, shoot)}};
    ASSERT_TRUE(roll_pending(gs));
    ASSERT_TRUE(gs.flow.attack.has_value());
    for (AttackBatch& b : gs.flow.attack->batches) b.profile.unmodified_hit_fails_to = 5;
    const std::optional<DiceCard> prompt = roll_prompt(gs, log);
    ASSERT_TRUE(prompt.has_value());
    ASSERT_TRUE(prompt->matchup.has_value());
    EXPECT_TRUE(contains(prompt->matchup->working, "only a 6+ hits")) << prompt->matchup->working;
    EXPECT_FALSE(contains(prompt->matchup->working, "A 1 always fails")) << prompt->matchup->working;
}

// M207 (D-237): in a rule's shooting that needs an unmodified 6 (Counterstrategist) the card asks for a 6, not the BS's
// own number, before the roll and after it.
TEST(D237_HitCard, ARulesShootingThatHitsOnSixesAsksForASix) {
    GameState gs = mf::at_side_a_shooting();
    RuleShooting r;
    r.unit = gs.units[mf::kHavocs].id;
    r.target = gs.units[mf::kTyrant].id;
    r.hits_on_sixes = true;
    gs.flow.rule_shooter = r;
    const action::Shoot shoot{gs.units[mf::kHavocs].id, ShootingType::Normal, lascannons_at(gs, mf::kTyrant)};
    std::vector<LogEntry> log{LogEntry{"Shoot", apply_action_paced(gs, Side::A, shoot)}};
    ASSERT_TRUE(gs.flow.attack.has_value());
    ASSERT_TRUE(gs.flow.attack->context.hits_on_sixes);
    const std::optional<DiceCard> prompt = roll_prompt(gs, log);
    ASSERT_TRUE(prompt.has_value());
    EXPECT_EQ(prompt->need, "Need 6 to hit: an unmodified 6");
    ASSERT_TRUE(prompt->matchup.has_value());
    EXPECT_TRUE(contains(prompt->matchup->working, "only a 6+ hits")) << prompt->matchup->working;

    ScriptedDice dice{6, 5, 5, 5};
    log.push_back(LogEntry{"Roll", apply_action_paced(gs, Side::A, legal_actions(gs, Side::A).at(0), dice)});
    const std::vector<DiceCard> cards = dice_cards(gs, log, 0);
    const DiceCard* hit = find_card(cards, "Hit rolls");
    ASSERT_NE(hit, nullptr);
    EXPECT_EQ(hit->need, "Need 6 to hit: an unmodified 6");
}

TEST(D181_Matchup, HitWoundAndSaveCardsShowBothLinesAndTheWorking) {
    GameState gs = mf::at_side_a_shooting();
    ScriptedDice dice{4, 4, 4, 4, 6, 6, 6, 6, 1, 1, 1, 1};
    const action::Shoot shoot{gs.units[mf::kHavocs].id, ShootingType::Normal, lascannons_at(gs, mf::kTyrant)};
    const std::vector<LogEntry> log{LogEntry{"Shoot", apply_action(gs, Side::A, shoot, dice)}};
    const std::vector<DiceCard> cards = dice_cards(gs, log, 0);

    const DiceCard* hit = find_card(cards, "Hit rolls");
    ASSERT_NE(hit, nullptr);
    ASSERT_TRUE(hit->matchup);
    EXPECT_TRUE(contains(hit->matchup->attacker.title, "lascannon")) << hit->matchup->attacker.title;
    ASSERT_NE(cell(hit->matchup->attacker, "BS"), nullptr);
    EXPECT_TRUE(cell(hit->matchup->attacker, "BS")->key);
    EXPECT_FALSE(cell(hit->matchup->attacker, "S")->key);
    EXPECT_FALSE(cell(hit->matchup->target, "T")->key);
    EXPECT_TRUE(contains(hit->matchup->working, "hits")) << hit->matchup->working;

    const DiceCard* wound = find_card(cards, "Wound rolls");
    ASSERT_NE(wound, nullptr);
    ASSERT_TRUE(wound->matchup);
    EXPECT_TRUE(cell(wound->matchup->attacker, "S")->key);
    EXPECT_TRUE(cell(wound->matchup->target, "T")->key);
    EXPECT_FALSE(cell(wound->matchup->attacker, "BS")->key);
    const std::string s = cell(wound->matchup->attacker, "S")->value;
    const std::string t = cell(wound->matchup->target, "T")->value;
    EXPECT_TRUE(contains(wound->matchup->working, "S" + s)) << wound->matchup->working;
    EXPECT_TRUE(contains(wound->matchup->working, "T" + t)) << wound->matchup->working;
    // The working names the same number the card needs.
    const std::string need = wound->need.substr(5, wound->need.find('+') - 5);  // "Need 3+ to wound"
    EXPECT_TRUE(contains(wound->matchup->working, "needs a " + need + "+")) << wound->matchup->working << " / " << wound->need;

    const DiceCard* save = find_card(cards, "Save rolls");
    ASSERT_NE(save, nullptr);
    ASSERT_TRUE(save->matchup);
    EXPECT_TRUE(cell(save->matchup->attacker, "AP")->key);
    EXPECT_TRUE(cell(save->matchup->target, "Sv")->key);
    EXPECT_TRUE(contains(save->matchup->working, "save")) << save->matchup->working;
    // D-181 (item 5): why the defender rolls.
    EXPECT_TRUE(contains(save->purpose, "is shooting")) << save->purpose;
    EXPECT_TRUE(contains(save->purpose, "roll the saves for")) << save->purpose;
}

TEST(D181_EmptySteps, NoHitsMeansNoWoundOrSaveCard) {
    GameState gs = mf::at_side_a_shooting();
    ScriptedDice dice{1, 1, 1, 1};
    const action::Shoot shoot{gs.units[mf::kHavocs].id, ShootingType::Normal, lascannons_at(gs, mf::kTyrant)};
    const std::vector<LogEntry> log{LogEntry{"Shoot", apply_action(gs, Side::A, shoot, dice)}};
    const std::vector<DiceCard> all = dice_cards(gs, log, 0);
    ASSERT_NE(find_card(all, "Wound rolls"), nullptr);  // the log's cards keep it ...
    const std::vector<DiceCard> shown = drop_empty_steps(all);
    EXPECT_EQ(find_card(shown, "Wound rolls"), nullptr);  // ... the shown ones don't
    EXPECT_EQ(find_card(shown, "Save rolls"), nullptr);
    const DiceCard* hit = find_card(shown, "Hit rolls");
    ASSERT_NE(hit, nullptr);
    EXPECT_EQ(hit->result, "0 hits, so there is nothing to wound or save");
}

// Look A (D-190): the wound roll's card carries 05.02's table with the row for its S and T lit; the other cards don't.
TEST(D190_WoundTable, OnTheWoundCardOnlyWithItsRowLit) {
    GameState gs = mf::at_side_a_shooting();
    ScriptedDice dice{4, 4, 4, 4, 6, 6, 6, 6, 1, 1, 1, 1};
    const action::Shoot shoot{gs.units[mf::kHavocs].id, ShootingType::Normal, lascannons_at(gs, mf::kTyrant)};
    const std::vector<LogEntry> log{LogEntry{"Shoot", apply_action(gs, Side::A, shoot, dice)}};
    const std::vector<DiceCard> cards = dice_cards(gs, log, 0);

    const DiceCard* wound = find_card(cards, "Wound rolls");
    ASSERT_NE(wound, nullptr);
    ASSERT_TRUE(wound->matchup);
    ASSERT_EQ(wound->matchup->wound_table.size(), 5u);
    const auto lit = std::count_if(wound->matchup->wound_table.begin(), wound->matchup->wound_table.end(),
                                   [](const WoundTableRow& r) { return r.applies; });
    EXPECT_EQ(lit, 1);
    const std::string need = wound->need.substr(5, wound->need.find('+') - 5);  // "Need 3+ to wound"
    for (const WoundTableRow& r : wound->matchup->wound_table) {
        if (r.applies) EXPECT_EQ(std::to_string(r.need), need) << r.when << " / " << wound->need;
    }
    for (const char* title : {"Hit rolls", "Save rolls"}) {
        const DiceCard* other = find_card(cards, title);
        ASSERT_NE(other, nullptr) << title;
        ASSERT_TRUE(other->matchup) << title;
        EXPECT_TRUE(other->matchup->wound_table.empty()) << title;
    }
}

// Look A (D-190, Joe's playtest of 2026-12-26): each attack roll's working as a table, base | modifier | needs, whose
// "needs" is the number the card's need line gives; a save's invulnerable save on its own line.
TEST(D190_WorkingTable, HitWoundAndSaveCardsCarryTheTableTheirNeedReads) {
    GameState gs = mf::at_side_a_shooting();
    ScriptedDice dice{4, 4, 4, 4, 6, 6, 6, 6, 1, 1, 1, 1};
    const action::Shoot shoot{gs.units[mf::kHavocs].id, ShootingType::Normal, lascannons_at(gs, mf::kTyrant)};
    const std::vector<LogEntry> log{LogEntry{"Shoot", apply_action(gs, Side::A, shoot, dice)}};
    const std::vector<DiceCard> cards = dice_cards(gs, log, 0);
    for (const char* title : {"Hit rolls", "Wound rolls"}) {
        const DiceCard* card = find_card(cards, title);
        ASSERT_NE(card, nullptr) << title;
        ASSERT_TRUE(card->matchup && card->matchup->table) << title;
        // "Need 3+ to ..." -> "3+", or the roll its modifier makes it ("..., so a 4+ hits").
        const std::size_t so = card->need.find(", so a ");
        const std::size_t at = so == std::string::npos ? 5 : so + 7;
        const std::string need = card->need.substr(at, card->need.find('+', at) - at + 1);
        EXPECT_EQ(card->matchup->table->result, need) << title;
        EXPECT_FALSE(card->matchup->table->invuln) << title;
    }
    const DiceCard* hit = find_card(cards, "Hit rolls");
    EXPECT_EQ(hit->matchup->table->base, cell(hit->matchup->attacker, "BS")->value);
    const DiceCard* save = find_card(cards, "Save rolls");
    ASSERT_NE(save, nullptr);
    ASSERT_TRUE(save->matchup && save->matchup->table);
    EXPECT_EQ(save->matchup->table->base, cell(save->matchup->target, "Sv")->value);
    EXPECT_EQ(save->matchup->table->modifier, "AP " + cell(save->matchup->attacker, "AP")->value);
    if (const StatCell* inv = cell(save->matchup->target, "InSv")) {
        ASSERT_TRUE(save->matchup->table->invuln);
        EXPECT_EQ(*save->matchup->table->invuln, inv->value);
    }
}
