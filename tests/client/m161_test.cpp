// M161 (D-167): the client's words for the new blocks, steps and forms (grants, stratagems and objectives): every
// test-only record of M161 (tests/data/rules/d167_*.json) is worded on its card without raw JSON.

#include <gtest/gtest.h>

#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/engine/engine.hpp"
#include "core/rules/record_effects.hpp"
#include "core/state/stratagems.hpp"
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

TEST(M161_Cards, EveryTestRecordOfM161IsWordedWithoutRawJson) {
    const std::vector<std::string> names{
        "d167_bane", "d167_bargain", "d167_both", "d167_exposed", "d167_forsaken",
        "d167_frenzy", "d167_halved", "d167_harsh", "d167_heroic", "d167_hold",
        "d167_hunters", "d167_infiltrate", "d167_mighty", "d167_mortars", "d167_named",
        "d167_null", "d167_pinned", "d167_precise", "d167_rending", "d167_second",
        "d167_shadow", "d167_sidearms", "d167_strike", "d167_sure", "d167_unseen",
        "d167_veiled", "d167_vigilant", "d167_volatile", "d167_warded",
    };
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
        if (name.rfind("d167_", 0) != 0) continue;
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
        // A stratagem record's card: its TARGET too (S3's "more than 6\" away").
        if (record.stratagem) {
            const std::optional<StratagemCard> sc = stratagem_card(gs, record_stratagem(r));
            ASSERT_TRUE(sc.has_value()) << name;
            EXPECT_FALSE(has(sc->target, "{")) << name << ": " << sc->target;
            all += sc->target + "\n";
        }
    }
    EXPECT_EQ(worded, names.size());
    // The forms' own words (a few of each).
    for (const std::string& words :
         {"Lone Operative", "Scouts 6\"", "[PRECISION]", "[HAZARDOUS]", "[INDIRECT FIRE]", "ranged attacks", "Benefit of Cover", "not eligible to shoot", "by 2, rounding up", "Critical Wound", "Bargain", "Fire Overwatch", "remains under your control", "0 CP", "more than 6\""}) {
        EXPECT_TRUE(has(all, words)) << words << "\n" << all;
    }
}
