// M165 (D-171): the client's words for the Tyranids' detachments of M165: every record is worded on its card without
// raw JSON, and the new forms (a Command phase rule for each unit of a kind, a TARGET in Strategic Reserves, up to N of
// a kind or one other, the units the attacks target, the hand-written core definition and listed rule) have their
// words.

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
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

// The M165 records in data/rules/tyranids/ (D-171).
std::vector<std::filesystem::path> m165_files() {
    const std::vector<std::string> stems{
        "adaptive_optimisation", "adrenalised_onslaught", "alien_physiology", "assassin_beasts",
        "bounding_advance", "chameleonic", "counterpredation", "cryptophotaic_camouflage",
        "deep_strike_ambush_predators", "destabilising_predation", "elevated_might", "encircling_horrors",
        "enfilading_emergence", "enraged_behemoths", "enraged_reserves", "feed_the_swarm", "higher_imperatives",
        "hypersensory_adaptations", "hypersensory_scillia", "instinctive_defense", "insurmountable_odds",
        "invisible_hunter", "lesser_prey", "massive_impact", "mindhunger", "monstrous_nemesis",
        "naturalised_camoflage", "neuronode", "ocular_adaptation", "ominous_presence", "override_instincts",
        "parasitic_biomorphology", "parasitic_payload", "piercing_talons", "power_of_the_hive_mind",
        "questing_tendrils", "rampaging_monstrosities", "rapacious_hunger", "reinforced_hive_node",
        "relentless_hunger", "retreat_below", "savage_roar", "scanner_gheist", "secure_biomass", "seeded_broods",
        "stalker", "surprise_assault", "swarm_guided_salvoes", "swarming_masses", "synaptic_channelling",
        "synaptic_control", "synaptic_imperatives", "synaptic_micronodes", "synaptic_strategy", "synaptoprescience",
        "tanglestrike_rounds", "teeming_masses", "the_dirgeheart_of_kharis", "the_smothering_shadow",
        "tremor_senses", "trygon_prime", "tyrannoformed", "unseen_lurkers", "untrammelled_ferocity",
        "vanguard_intellect"};
    std::vector<std::filesystem::path> out;
    for (const std::string& s : stems) out.push_back(repo_root() / "data/rules/tyranids" / (s + ".json"));
    return out;
}

}  // namespace

TEST(M165_Cards, EveryRecordOfM165IsWordedWithoutRawJson) {
    Json scenario = with_stock_rules(small_battle(
        {unit_json("chaos_chaos_space_marines/legionaries.json",
                   {{"Aspiring Champion", 1, {"Close combat weapon", "Bolt pistol", "Boltgun"}},
                    {"Legionary w/ boltgun", 4, {"Boltgun", "Bolt pistol", "Close combat weapon"}}},
                   30.0f)},
        {unit_json("tyranids/termagants.json", {{"Termagants", 10, {"Fleshborer", "Chitinous claws and teeth"}}}, 20.0f)}));
    const std::vector<std::filesystem::path> files = m165_files();
    ASSERT_EQ(files.size(), 65u);
    std::vector<std::string> names;
    for (const std::filesystem::path& f : files) {
        const RuleRecord r = parse_rule_record(read_json_file(f), f.string());
        const std::string name = "m165_" + f.stem().string();
        names.push_back(name);
        InventoryRule rule{r.key, name, r.hash, {}, RuleStatus::Record, "D-148: by its record"};
        scenario["army_rules"]["B"]["rules"].push_back(Json(rule));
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
    if (std::getenv("M165_PRINT") != nullptr) std::printf("%s", all.c_str());
    for (const std::string& words :
         {"for each HARVESTER unit", "in Strategic Reserves", "or up to 2 VANGUARD INVADER units",
          "selected as a target of its attacks", "What the ability of that name does", "already list", "if it is failed",
          "The start of the first battle round", "its [PSYCHIC] weapons", "its models' melee attacks is a critical hit",
          "That unit takes a Battle-shock test"}) {
        EXPECT_TRUE(has(all, words)) << words << "\n" << all;
    }
}
