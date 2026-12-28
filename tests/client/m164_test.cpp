// M164 (D-170): the client's words for the Chaos Space Marines' datasheet abilities of M164: every record is worded on
// its card without raw JSON, and the new forms (led, a choice of the rule's, a unit that destroyed a unit this phase, a
// trigger's unit condition, the attacking unit, the rule's own move, each unit once, a Leadership re-roll, a step for
// one option, an allocated attack's D halved, an optional rule after another, armed models, bodyguard lists) have their
// words.

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "army_builder.hpp"
#include "core/data/datasheet.hpp"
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

// The M164 records in data/rules/chaos_chaos_space_marines/ (D-170).
std::vector<std::filesystem::path> m164_files() {
    const std::vector<std::string> stems{
        "agent_of_discord", "airborne_predator", "architect_of_ruin", "ascended_daemon", "attached_unit_nemesis_claw",
        "attached_unit_red_corsairs_raiders", "bestial_raiders", "blood_surge", "bringers_of_change", "brutal_raider",
        "choice_samples", "chosen_marauders", "corrupt_machine_spirits", "cruel_hunter", "crushing_charge",
        "cursed_flames", "daemonforge", "daemonic_destruction", "daemonic_ordnance", "daemonkin",
        "damaged_1_4_wounds_remaining", "damaged_1_6_wounds_remaining", "dark_ascension", "dark_blessing",
        "dark_destiny", "dark_ritual", "dark_zealotry", "death_hex", "demagogue", "devoted_to_destruction",
        "enhanced_warriors", "enrage_machine_spirits", "faithful_flock", "fearsome", "fiery_faith", "fleet_command",
        "for_the_dark_gods", "formidably_resilient", "gift_of_chaos", "gift_of_chaos_crucible", "hamadryas_knowledge",
        "head_taker", "headlong_destruction", "herald_of_the_apocalypse", "howling_horde",
        "indentured_daemon_engines", "infused_with_the_blessings_of_nurgle", "leader_fabius_bile", "lord_of_badab",
        "lord_of_chaos_daemon_prince", "marked_by_the_dark_gods", "master_of_mechanisms", "mind_breaking_mutations",
        "murderous_charge", "pack_leader", "plunder", "prescience", "rapid_assault", "reorder_reality",
        "sacrificial_dagger", "scuttling_walker", "self_repair", "siege_crawler", "skulking_nightmare", "soul_eater",
        "spirit_thief", "surgeon_acolyte", "terrifying_assault", "terrifying_crescendo", "the_warmaster",
        "trophy_taker", "trophy_takers", "twisted_defence_force", "unholy_bloodshed", "unholy_mechanisms",
        "visions_of_suffering", "warp_rift_firepower", "warp_sighted_butcher", "warp_strike", "warpsmith", "warptime",
        "assault_ramp", "annihilator", "destructor", "malevolent_locus"};  // the hull datasheets' (D-170 section 4)
    std::vector<std::filesystem::path> out;
    for (const std::string& s : stems) out.push_back(repo_root() / "data/rules/chaos_chaos_space_marines" / (s + ".json"));
    return out;
}

}  // namespace

TEST(M164_Cards, EveryRecordOfM164IsWordedWithoutRawJson) {
    Json scenario = with_stock_rules(small_battle(
        {unit_json("chaos_chaos_space_marines/legionaries.json",
                   {{"Aspiring Champion", 1, {"Close combat weapon", "Bolt pistol", "Boltgun"}},
                    {"Legionary w/ boltgun", 4, {"Boltgun", "Bolt pistol", "Close combat weapon"}}},
                   30.0f)},
        {unit_json("tyranids/termagants.json", {{"Termagants", 10, {"Fleshborer", "Chitinous claws and teeth"}}}, 20.0f)}));
    const std::vector<std::filesystem::path> files = m164_files();
    ASSERT_EQ(files.size(), 85u);
    std::vector<std::string> names;
    for (const std::filesystem::path& f : files) {
        const RuleRecord r = parse_rule_record(read_json_file(f), f.string());
        const std::string name = "m164_" + f.stem().string();
        names.push_back(name);
        InventoryRule rule{r.key, name, r.hash, {}, RuleStatus::Record, "D-148: by its record"};
        scenario["army_rules"]["A"]["rules"].push_back(Json(rule));
        scenario["army_rules"]["records"].push_back(r.json);
    }
    const GameState gs = build(scenario);
    std::size_t worded = 0;
    std::string all;
    for (std::uint32_t r = 0; r < gs.army_rules->records.size(); ++r) {
        const RuleRecord& record = gs.army_rules->records[r];
        const std::string name = record_name(gs, r);
        if (std::find(names.begin(), names.end(), name) == names.end()) continue;
        ++worded;
        if (record.stratagem) {
            const std::optional<StratagemCard> sc = stratagem_card(gs, record_stratagem(r));
            ASSERT_TRUE(sc.has_value()) << name;
            EXPECT_FALSE(has(sc->when, "{")) << name << ": " << sc->when;
            EXPECT_FALSE(has(sc->target, "{")) << name << ": " << sc->target;
            EXPECT_FALSE(has(sc->effect, "{")) << name << ": " << sc->effect;
            all += name + " | WHEN " + sc->when + " | TARGET " + sc->target + " | " + sc->effect + "\n";
            continue;
        }
        for (std::uint32_t e = 0; e < record.effects.size(); ++e) {
            const RuleCard card = rule_card(gs, r, e);
            EXPECT_FALSE(card.name.empty()) << name;
            EXPECT_FALSE(has(card.effect, "{")) << name << ": " << card.effect;
            EXPECT_FALSE(has(card.when, "{")) << name << ": " << card.when;
            EXPECT_FALSE(card.when.empty()) << name;
            EXPECT_FALSE(card.effect.empty()) << name;
            all += name + " | " + card.when + " | " + card.effect + " | " + card.limit + "\n";
        }
    }
    EXPECT_EQ(worded, names.size());
    if (std::getenv("M164_PRINT") != nullptr) std::printf("%s", all.c_str());
    for (const std::string& words :
         {"is being led by a CHARACTER model", "if the rule's choice was option", "destroyed an enemy unit this phase",
          "targets this unit", "this unit ends", "that no earlier selection of this rule still holds", "leadership roll", "by 2, rounding up",
          "Just after", "equipped with 2 or more of", "can also lead", "has selected Paragon of Hatred",
          "bodyguard models", "contains a Dark Apostle model", "if it is a unit that is within 3\"",
          // Codex on PR 121: Death Hex's limit for the army, Soul Eater's cumulative +1 A, Fleet Command's condition.
          "once per phase for the army", "cumulative", "or a TRANSPORT it is embarked within is"}) {
        EXPECT_TRUE(has(all, words)) << words << "\n" << all;
    }
}
