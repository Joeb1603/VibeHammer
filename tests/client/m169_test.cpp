// M169 (D-176): the client for batch 4.2: every record shipped (data/rules/**) and every test-only record
// (tests/data/rules/) worded on its card without raw JSON or a raw key; the new positional decisions answered by a human
// (a rule's shooting at its one target on the board and in the panel); the two slips of the user's answer 9 (a window
// offering only a rule declines with a plain label; a loaded save's melee pre-roll card says "fighting", with army
// rules off too).

#include <gtest/gtest.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <optional>
#include <regex>
#include <string>
#include <variant>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/engine/engine.hpp"
#include "core/rules/record_effects.hpp"
#include "core/state/stratagems.hpp"
#include "action_text.hpp"
#include "board_interaction.hpp"
#include "dice_cards.hpp"
#include "session.hpp"
#include "shot_plan.hpp"
#include "stratagem_picks.hpp"
#include "support/army_rules_helpers.hpp"
#include "support/engine_helpers.hpp"
#include "support/long_tail_fixtures.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::client;
using namespace wh40k::test;
using Json = nlohmann::json;

namespace {

// Every record file: the shipped ones under data/rules/ (every catalogue) and the test-only ones, in path order.
std::vector<std::filesystem::path> every_record_file() {
    std::vector<std::filesystem::path> out;
    for (const auto& e : std::filesystem::recursive_directory_iterator(repo_root() / "data/rules")) {
        if (e.is_regular_file() && e.path().extension() == ".json") out.push_back(e.path());
    }
    for (const auto& e : std::filesystem::directory_iterator(repo_root() / "tests/data/rules")) {
        if (e.is_regular_file() && e.path().extension() == ".json") out.push_back(e.path());
    }
    std::sort(out.begin(), out.end());
    return out;
}

// What a card's words must not show: raw JSON (braces, a quote that is no inch mark: one not just after a digit), a
// placeholder (a "?" the words put for a value they didn't find) or a raw key (a snake_case word, e.g.
// "until_your_next_turn").
std::optional<std::string> raw_part(const std::string& text) {
    for (const char* bad : {"{", "}", "?"}) {
        if (text.find(bad) != std::string::npos) return std::string("'") + bad + "'";
    }
    for (std::size_t i = text.find('"'); i != std::string::npos; i = text.find('"', i + 1)) {
        if (i == 0 || std::isdigit(static_cast<unsigned char>(text[i - 1])) == 0) return std::string("'\"' at ") + std::to_string(i);
    }
    static const std::regex snake("[a-z0-9]+_[a-z0-9_]+");
    std::smatch m;
    if (std::regex_search(text, m, snake)) return "'" + m.str() + "'";
    return std::nullopt;
}

}  // namespace

TEST(M169_Cards, EveryRecordShippedAndEveryTestRecordIsWordedWithoutRawJsonOrARawKey) {
    const Json base = with_stock_rules(small_battle(
        {unit_json("chaos_chaos_space_marines/legionaries.json",
                   {{"Aspiring Champion", 1, {"Close combat weapon", "Bolt pistol", "Boltgun"}},
                    {"Legionary w/ boltgun", 4, {"Boltgun", "Bolt pistol", "Close combat weapon"}}},
                   30.0f)},
        {unit_json("tyranids/termagants.json", {{"Termagants", 10, {"Fleshborer", "Chitinous claws and teeth"}}}, 20.0f)}));
    // One game for the shipped records, one for each milestone's test-only records (d148_*, d149_*, ...: written to
    // be read together, some with a stock rule's key); the deliberately stale Synapse is the shipped one's copy.
    std::vector<std::pair<std::string, Json>> games;
    const auto game_for = [&games, &base](const std::string& group) -> Json& {
        for (auto& [g, scenario] : games) {
            if (g == group) return scenario;
        }
        games.emplace_back(group, base);
        return games.back().second;
    };
    std::vector<std::string> names;
    std::size_t files = 0;
    for (const std::filesystem::path& f : every_record_file()) {
        ++files;
        const std::string rel = std::filesystem::relative(f, repo_root()).generic_string();
        if (f.stem() == "d148_stale_synapse") continue;
        const RuleRecord r = parse_rule_record(read_json_file(f), f.string());
        const bool test_only = rel.rfind("tests/", 0) == 0;
        Json& scenario = game_for(test_only ? f.stem().string().substr(0, 4) : std::string("shipped"));
        const std::string name = "m169:" + rel;
        names.push_back(name);
        InventoryRule rule{r.key, name, r.hash, {}, RuleStatus::Record, "D-148: by its record"};
        scenario["army_rules"]["A"]["rules"].push_back(Json(rule));
        scenario["army_rules"]["records"].push_back(r.json);
    }
    ASSERT_GT(files, 700u);
    std::size_t worded = 0;
    std::string all;
    std::string bad;
    const auto check = [&bad](const std::string& name, const std::string& part, const std::string& text) {
        if (const std::optional<std::string> raw = raw_part(text)) bad += name + " (" + part + ", " + *raw + "): " + text + "\n";
    };
    for (const auto& [group, scenario] : games) {
        const GameState gs = build(scenario);
        for (std::uint32_t r = 0; r < gs.army_rules->records.size(); ++r) {
            const RuleRecord& record = gs.army_rules->records[r];
            const std::string name = record_name(gs, r);
            if (name.rfind("m169:", 0) != 0) continue;
            ++worded;
            if (record.stratagem) {
                const std::optional<StratagemCard> sc = stratagem_card(gs, record_stratagem(r));
                ASSERT_TRUE(sc.has_value()) << name;
                check(name, "when", sc->when);
                check(name, "target", sc->target);
                check(name, "effect", sc->effect);
                EXPECT_FALSE(sc->effect.empty()) << name;
                all += name + " | WHEN " + sc->when + " | TARGET " + sc->target + " | " + sc->effect + "\n";
                continue;
            }
            for (std::uint32_t e = 0; e < record.effects.size(); ++e) {
                const RuleCard card = rule_card(gs, r, e);
                EXPECT_FALSE(card.when.empty()) << name;
                check(name, "when", card.when);
                check(name, "who", card.who);
                check(name, "effect", card.effect);
                check(name, "limit", card.limit);
                all += name + " | " + card.when + " | " + card.who + " | " + card.effect + " | " + card.limit + "\n";
            }
        }
    }
    EXPECT_EQ(worded, names.size());
    EXPECT_TRUE(bad.empty()) << bad;
    if (std::getenv("M169_PRINT") != nullptr) std::printf("%s", all.c_str());
}

// ---- The two slips (the user's answer 9 of 2026-12-14) ----

TEST(M169_Slips, AWindowDeclinesWithALabelForWhatItOffers) {
    WindowInfo info;
    info.roll.reset();
    EXPECT_EQ(window_decline_label(info), "No stratagem");  // stratagems only, as before
    info.rule_options.push_back(RuleOption{});
    EXPECT_EQ(window_decline_label(info), "Decline");  // a rule's use only
    info.options.push_back(StratagemOption{});
    EXPECT_EQ(window_decline_label(info), "Use none");  // both
}

TEST(M169_Slips, SeedSporeMinesWindowOfferingOnlyTheRuleDeclinesWithAPlainLabel) {
    const GameState gs = long_tail::seed_spore_mines_window();
    ASSERT_TRUE(window_pending(gs));
    const WindowInfo info = window_info(gs).value();
    ASSERT_TRUE(info.options.empty());
    ASSERT_FALSE(info.rule_options.empty());
    EXPECT_EQ(action_label(gs, GameAction{action::DeclineStratagems{}}), "Decline");
    const StratagemPicks picks(gs);
    ASSERT_TRUE(picks.reaction_window());
    EXPECT_EQ(picks.decline_label(), "Decline");
}

TEST(M169_Slips, ALoadedSavesMeleePreRollCardSaysFightingWithArmyRulesOff) {
    // A game loaded mid-fight has no log: the pre-roll card reads the flow (AttackFlow::context), not "shooting".
    GameState gs = after_successful_charge();
    ASSERT_FALSE(records_in_play(gs));
    for (int i = 0; i < 400 && gs.pending; ++i) {
        if (gs.flow.stage == Stage::Fight && roll_pending(gs) && roll_dice_info(gs)->roll == RollKind::Hit) break;
        (void)apply_action_paced(gs, decider(gs), long_tail::neutral(gs));
    }
    ASSERT_EQ(gs.flow.stage, Stage::Fight);
    ASSERT_TRUE(roll_pending(gs) && roll_dice_info(gs)->roll == RollKind::Hit);
    const std::optional<DiceCard> card = roll_prompt(gs, {});  // no log: a loaded save
    ASSERT_TRUE(card.has_value());
    EXPECT_NE(card->purpose.find(" fighting "), std::string::npos) << card->purpose;
    EXPECT_EQ(card->purpose.find(" shooting "), std::string::npos) << card->purpose;
}

// ---- The new positional decisions, by hand ----

TEST(M169_RuleShoot, TheShotPlanOffersOnlyTheRulesTarget) {
    // Guns Blazing's RuleShoot (D-175): the Cypher shoots the Termagants that shot, never the closer unit the Shooting
    // phase's plan would pick; the board opens the plan at once (no unit to click), and its default is legal.
    const GameState gs = long_tail::guns_blazing_decision();
    ASSERT_TRUE(gs.pending && std::holds_alternative<decision::RuleShoot>(gs.pending->kind));
    const auto& d = std::get<decision::RuleShoot>(gs.pending->kind);
    BoardInteraction board(gs, legal_actions(gs, gs.pending->side));
    ASSERT_TRUE(board.active());
    ASSERT_EQ(board.actor(), std::optional<UnitId>(d.unit));
    EXPECT_FALSE(board.can_cancel());
    // The rule's "can": its decline stays a button beside the board's clicks.
    const std::vector<GameAction> steps = board.step_buttons();
    EXPECT_NE(std::find(steps.begin(), steps.end(), GameAction{action::DeclineRuleShooting{d.unit}}), steps.end());
    ShotPlan* plan = board.shot_plan();
    ASSERT_NE(plan, nullptr);
    ASSERT_FALSE(plan->options().empty());
    for (const ShotOption& o : plan->options()) EXPECT_EQ(o.declaration.target, d.target);
    const action::Shoot every = plan->every_weapon_at(d.target);
    ASSERT_FALSE(every.shots.empty());
    EXPECT_TRUE(validate_action(gs, gs.pending->side, every).ok());
    const action::Shoot planned = plan->expand();
    EXPECT_TRUE(validate_action(gs, gs.pending->side, planned).ok());
    for (const ShotDeclaration& s : planned.shots) EXPECT_EQ(s.target, d.target);
}

TEST(M169_Save, AGameSavedAtARulesSetUpLoads) {
    // A save at Seed Spore Mines' SetUpByRule (its new unit waiting to be set up during the battle) loads back to the
    // same decision (D-176: the state JSON takes a unit a rule is setting up).
    const GameState gs = long_tail::seed_spore_mines_set_up();
    const GameSession session(gs, {false, false}, {false, false});
    const GameSession loaded = GameSession::from_save_json(session.to_save_json());
    EXPECT_EQ(loaded.state(), session.state());
    ASSERT_TRUE(loaded.state().pending && std::holds_alternative<decision::SetUpByRule>(loaded.state().pending->kind));
}

// The playtest of 2026-12-26 (D-280): the headline of a rule's set-up, marker and shooting names the rule and the units,
// never "record N" or "unit N".
TEST(D280_Headlines, RuleDecisionsAreNamed) {
    for (const GameState& gs : {long_tail::guns_blazing_decision(), long_tail::seed_spore_mines_set_up(),
                                long_tail::tunnel_marker_decision()}) {
        ASSERT_TRUE(gs.pending.has_value());
        const std::string headline = decision_headline(gs, *gs.pending);
        SCOPED_TRACE(headline);
        EXPECT_EQ(headline.find("record "), std::string::npos);
        EXPECT_FALSE(std::regex_search(headline, std::regex("unit [0-9]")));
    }
}

// Codex on PR 204 (D-233): a shoot step's snap or normal shooting (D-189 section 6) keeps its words beside M203's "at".
TEST(D233_Words, AShootStepsSnapShootingAndWhenItCanShootNormallyAreWorded) {
    Json scenario = with_stock_rules(small_battle(
        {unit_json("chaos_chaos_space_marines/legionaries.json",
                   {{"Aspiring Champion", 1, {"Close combat weapon", "Bolt pistol", "Boltgun"}},
                    {"Legionary w/ boltgun", 4, {"Boltgun", "Bolt pistol", "Close combat weapon"}}},
                   30.0f)},
        {unit_json("tyranids/termagants.json", {{"Termagants", 10, {"Fleshborer", "Chitinous claws and teeth"}}}, 20.0f)}));
    const std::filesystem::path f = repo_root() / "data/rules/imperium_iron_hands/power_of_the_machine_spirit.json";
    const RuleRecord r = parse_rule_record(read_json_file(f), f.string());
    InventoryRule rule{r.key, "d233:machine_spirit", r.hash, {}, RuleStatus::Record, "D-148: by its record"};
    scenario["army_rules"]["A"]["rules"].push_back(Json(rule));
    scenario["army_rules"]["records"].push_back(r.json);
    const GameState gs = build(scenario);
    std::optional<StratagemCard> card;
    for (std::uint32_t i = 0; i < gs.army_rules->records.size(); ++i) {
        if (record_name(gs, i) == "d233:machine_spirit") card = stratagem_card(gs, record_stratagem(i));
    }
    ASSERT_TRUE(card.has_value());
    EXPECT_NE(card->effect.find("snap shooting (or normal shooting if it"), std::string::npos) << card->effect;
    EXPECT_NE(card->effect.find("but only at that enemy unit"), std::string::npos) << card->effect;
}
