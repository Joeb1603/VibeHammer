// M160 (D-166): the client's words for the new blocks and steps (reserves, set-up and moves): every test-only record of
// M160 (tests/data/rules/d166_*.json) is worded on its card without raw JSON.

#include <gtest/gtest.h>

#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/engine/engine.hpp"
#include "core/rules/record_effects.hpp"
#include "deploy_plan.hpp"
#include "stratagem_picks.hpp"
#include "support/army_rules_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::client;
using namespace wh40k::test;
using Json = nlohmann::json;

namespace {

bool has(const std::string& s, const std::string& part) { return s.find(part) != std::string::npos; }

}  // namespace

TEST(M160_Cards, EveryTestRecordOfM160IsWordedWithoutRawJson) {
    const std::vector<std::string> names{
        "d166_portal",    "d166_raiders",   "d166_runes",       "d166_tunnels",  "d166_binding",   "d166_flank_speed",
        "d166_daemonkin", "d166_aflame",    "d166_crawler",     "d166_walker",   "d166_climber",   "d166_blood_surge",
        "d166_howl",      "d166_pounce",    "d166_pursuit",     "d166_stalk",    "d166_cruel_hunter", "d166_onslaught",
        "d166_cowards",   "d166_bounding",  "d166_tendrils",    "d166_withdraw", "d166_bloodlust",
        "d166_leaper",    "d166_deep_haste", "d166_mired"};
    Json scenario = with_stock_rules(small_battle(
        {unit_json("chaos_chaos_space_marines/legionaries.json",
                   {{"Aspiring Champion", 1, {"Close combat weapon", "Bolt pistol", "Boltgun"}},
                    {"Legionary w/ boltgun", 4, {"Boltgun", "Bolt pistol", "Close combat weapon"}}},
                   30.0f)},
        {unit_json("tyranids/termagants.json", {{"Termagants", 10, {"Fleshborer", "Chitinous claws and teeth"}}}, 20.0f)}));
    for (const std::string& n : names) add_test_record(scenario, Side::A, n, {"Legionaries"});
    const GameState gs = build(scenario);
    std::size_t worded = 0;
    std::string all;
    for (std::uint32_t r = 0; r < gs.army_rules->records.size(); ++r) {
        const std::string name = record_name(gs, r);
        if (name.rfind("d166_", 0) != 0) continue;
        ++worded;
        const RuleRecord& record = gs.army_rules->records[r];
        for (std::uint32_t e = 0; e < record.effects.size(); ++e) {
            const RuleCard card = rule_card(gs, r, e);
            EXPECT_FALSE(card.name.empty()) << name;
            EXPECT_FALSE(has(card.effect, "{")) << name << ": " << card.effect;
            EXPECT_FALSE(has(card.when, "{")) << name << ": " << card.when;
            EXPECT_FALSE(card.when.empty()) << name;
            EXPECT_FALSE(card.effect.empty()) << name;
            all += card.effect + "\n";
        }
    }
    EXPECT_EQ(worded, names.size());
    // The forms' own words (a few of each).
    for (const std::string& words :
         {"Strategic Reserves", "Deep Strike", "more than 6\"", "within 12\"", "Advance roll", "Charge roll",
          "move through", "Desperate Escape", "surge move of up to D6\"", "D6+2\"", "D3+3\"", "instead of up to 3\"",
          "Remain Stationary", "cannot start or end an Advance move", "Fall Back", "as close as possible",
          "ivide its M by 2, rounding up"}) {
        EXPECT_TRUE(has(all, words)) << words << "\n" << all;
    }
}

// D-190 part 38: a unit a rule may bring in from battle round 1 isn't headed as in reserves until round 2.
TEST(M160_Panel, AUnitThatCanArriveInTheFirstRoundIsNotInReservesUntilRoundTwo) {
    Json reserve = unit_json("chaos_chaos_space_marines/legionaries.json",
                             {{"Aspiring Champion", 1, {"Close combat weapon", "Bolt pistol", "Boltgun"}},
                              {"Legionary w/ boltgun", 4, {"Boltgun", "Bolt pistol", "Close combat weapon"}}},
                             0.0f);
    reserve.erase("formation");
    reserve["reserves"] = true;
    reserve["points"] = 90;
    Json scenario = with_stock_rules(small_battle(
        {unit_json("chaos_chaos_space_marines/chaos_terminator_squad.json",
                   {{"Terminator Champion", 1, {"Accursed weapon", "Combi-bolter"}},
                    {"Accursed weapon and combi-bolter", 4, {"Combi-bolter", "Accursed weapon"}}},
                   30.0f),
         reserve},
        {unit_json("tyranids/termagants.json", {{"Termagants", 10, {"Fleshborer", "Chitinous claws and teeth"}}}, 20.0f)}));
    scenario["points_limit"] = 2000;
    EXPECT_EQ(reserves_heading(build(scenario), Side::A), "IN RESERVES UNTIL ROUND 2");
    add_test_record(scenario, Side::A, "d166_raiders", {"Legionaries"});
    EXPECT_EQ(reserves_heading(build(scenario), Side::A), "IN RESERVES");
}
