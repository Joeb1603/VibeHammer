// M166 (D-172): the client's words for the Tyranids' datasheet abilities and shared rules of M166: every record is
// worded on its card without raw JSON, and the new forms (a rider on every use of a rule by the army, always within a
// rule's aura range, a copy of an army rule, the Warlord rule the catalogue lists) have their words; a [HARPOONED]
// charge declaration is worded with its unit.

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "action_text.hpp"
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

// The M166 records in data/rules/tyranids/ (D-172).
std::vector<std::filesystem::path> m166_files() {
    const std::vector<std::string> stems{
        "adaptable_predators", "adaptive_instincts", "aggressive_leader_beast", "airborne_predator", "alpha_invader",
        "alpha_leader", "alpha_warrior_tyranid_prime_with_lash_whip", "alpha_warrior_winged_tyranid_prime",
        "apex_beast", "bio_minefield", "bio_stimulus", "blistering_assault", "bounding_leap", "brood_progenitor",
        "burning_spray", "chitinous_horrors", "damaged_1_10_wounds_remaining_harridan",
        "damaged_1_10_wounds_remaining_hierophant", "damaged_1_4_wounds_remaining", "damaged_1_5_wounds_remaining",
        "death_blow", "death_from_below", "defensive_stance", "disruption_bombardment",
        "domination_of_the_hive_mind", "encephalic_diffusion", "fear_of_the_unseen", "feeder_tendrils",
        "feeder_tendrils_neurolictor", "feeding_frenzy", "foul_spores", "frenzied_metabolism", "grasping_tendrils",
        "grisly_spectacle", "harpoon_barbs", "hive_commander", "hive_defences", "hunter_organism",
        "hypersensory_array", "hypertoxic_miasma", "hypnotic_gaze", "it_itches", "malign_presence",
        "neural_disruption", "neuroloids", "node_lash", "pheromone_trail", "pouncing_leap", "psychic_terror",
        "psychological_saboteur", "shadow_in_the_warp_hyperadapted_raveners", "spawn_termagants", "spirit_leech",
        "stalking_forward", "subterranean_hunter", "subterranean_tunnels", "sustained_hits", "symbiotic_targeting",
        "unstoppable_monster", "vicious_insight", "warp_field", "winged_swarm"};
    std::vector<std::filesystem::path> out;
    for (const std::string& s : stems) out.push_back(repo_root() / "data/rules/tyranids" / (s + ".json"));
    return out;
}

}  // namespace

TEST(M166_Cards, EveryRecordOfM166IsWordedWithoutRawJson) {
    Json scenario = with_stock_rules(small_battle(
        {unit_json("chaos_chaos_space_marines/legionaries.json",
                   {{"Aspiring Champion", 1, {"Close combat weapon", "Bolt pistol", "Boltgun"}},
                    {"Legionary w/ boltgun", 4, {"Boltgun", "Bolt pistol", "Close combat weapon"}}},
                   30.0f)},
        {unit_json("tyranids/termagants.json", {{"Termagants", 10, {"Fleshborer", "Chitinous claws and teeth"}}}, 20.0f)}));
    const std::vector<std::filesystem::path> files = m166_files();
    ASSERT_EQ(files.size(), 62u);
    std::vector<std::string> names;
    for (const std::filesystem::path& f : files) {
        const RuleRecord r = parse_rule_record(read_json_file(f), f.string());
        const std::string name = "m166_" + f.stem().string();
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
    if (std::getenv("M166_PRINT") != nullptr) std::printf("%s", all.c_str());
    for (const std::string& words :
         {"Each time your army uses Shadow in the Warp, subtract 1 from each test it makes",
          "it is always within Synapse Range of your army", "Its unit has the army rule of the same name",
          "This model's Warlord rule (must or cannot be your Warlord)"}) {
        EXPECT_TRUE(has(all, words)) << words << "\n" << all;
    }
}

TEST(M166_Harpooned, TheChargeDeclarationNamesTheHarpoonedUnit) {
    const GameState gs = build(small_battle(
        {unit_json("tyranids/norn_assimilator.json", {{"Norn Assimilator", 1, {"Monstrous scything talons", "Toxinjecter harpoon"}}},
                   30.0f)},
        {unit_json("tyranids/carnifexes.json",
                   {{"Carnifex", 1, {"Chitinous claws and teeth", "Carnifex scything talons", "Carnifex extra scything talons"}}},
                   20.0f)}));
    const UnitId norn = gs.units.at(0).id;
    const UnitId carnifex = gs.units.at(1).id;
    const std::string with = action_label(gs, GameAction{action::DeclareCharge{norn, carnifex}});
    EXPECT_TRUE(has(with, "[HARPOONED]")) << with;
    EXPECT_TRUE(has(with, "+2 to its charge roll")) << with;
    const std::string without = action_label(gs, GameAction{action::DeclareCharge{norn}});
    EXPECT_FALSE(has(without, "[HARPOONED]")) << without;
}
