// M159 (D-165): the client's words for the new triggers, steps and blocks: every test-only record of M159
// (tests/data/rules/d165_*.json) is worded on its card without raw JSON.

#include <gtest/gtest.h>

#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/engine/engine.hpp"
#include "core/rules/record_effects.hpp"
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

TEST(M159_Cards, EveryTestRecordOfM159IsWordedWithoutRawJson) {
    const std::vector<std::string> names{
        "d165_bloodied", "d165_blooded",   "d165_trophy",   "d165_headhunter", "d165_vengeance",  "d165_witness",
        "d165_arrival",  "d165_war_cry",   "d165_impact",   "d165_swift",      "d165_terror",     "d165_reinforce",
        "d165_resolve",  "d165_pact",      "d165_pact_rider", "d165_targeted", "d165_last_stand", "d165_frenzy",
        "d165_carnage",  "d165_shockwave", "d165_regrowth", "d165_omen",       "d165_rally",      "d165_echo",
        "d165_resolve_army", "d165_shaken", "d165_last_bearer", "d165_last_rites"};
    Json scenario = with_stock_rules(small_battle(
        {unit_json("chaos_chaos_space_marines/legionaries.json",
                   {{"Aspiring Champion", 1, {"Close combat weapon", "Bolt pistol", "Boltgun"}},
                    {"Legionary w/ boltgun", 4, {"Boltgun", "Bolt pistol", "Close combat weapon"}}},
                   30.0f)},
        {unit_json("tyranids/termagants.json", {{"Termagants", 10, {"Fleshborer", "Chitinous claws and teeth"}}}, 20.0f)}));
    for (const std::string& n : names) add_test_record(scenario, Side::A, n, {"Legionaries"});
    const GameState gs = build(scenario);
    std::size_t worded = 0;
    for (std::uint32_t r = 0; r < gs.army_rules->records.size(); ++r) {
        const std::string name = record_name(gs, r);
        if (name.rfind("d165_", 0) != 0) continue;
        ++worded;
        const RuleRecord& record = gs.army_rules->records[r];
        for (std::uint32_t e = 0; e < record.effects.size(); ++e) {
            const RuleCard card = rule_card(gs, r, e);
            EXPECT_FALSE(card.name.empty()) << name;
            EXPECT_FALSE(has(card.effect, "{")) << name << ": " << card.effect;
            EXPECT_FALSE(has(card.when, "{")) << name << ": " << card.when;
            EXPECT_FALSE(card.when.empty()) << name;
        }
    }
    EXPECT_EQ(worded, names.size());
}
