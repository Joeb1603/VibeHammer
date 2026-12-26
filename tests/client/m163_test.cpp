// M163 (D-169): the client's words for the Chaos Space Marines' detachments of M163 (Deceptors, Fellhammer Siege-host,
// Chaos Cult, Soulforged Warpack, Creations of Bile, Huron's Marauders, Warpstrike Champions, Cult of the Arkifane): every
// record is worded on its card without raw JSON, and the new forms (a block gated by a passed test, none_of / all_of,
// visible_to, has_ability, a charge modifier per unit or against, up to N units by battle size) have their words.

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

// The M163 records in data/rules/chaos_chaos_space_marines/ (D-169).
std::vector<std::filesystem::path> m163_files() {
    const std::vector<std::string> stems{
        "akshurs_binding_runes", "amulet_of_tainted_vigour", "armour_of_corruption", "at_the_tyrants_command", "autostimulants", "balefire_boon",
        "bastion_plate", "biomechanoid_regeneration", "chosen_for_glory", "coils_of_deception", "crazed_focus", "cultists_brand",
        "cursed_fang", "cybinfernal_font", "daemonic_possession", "debt_to_the_soulforge", "delayed_mutations", "desperate_devotion",
        "desperate_pledge", "diabolic_regeneration", "dread_reputation", "eager_for_bloodshed", "empyric_dislocation", "encircling_surge",
        "eye_of_the_warp", "feeding_frenzy", "forge_fire_surge", "forges_blessing", "from_all_sides", "hardened_killers",
        "helm_of_all_seeing", "incendiary_goad", "infernal_fulgurite", "infernal_sacrifice", "invigorated_mechatendrils", "iron_artifice",
        "iron_fortitude", "ironbound_enmity", "living_carapace", "mark_of_the_soul_forges", "masters_are_watching", "monstrous_visages",
        "persistent_assailants", "pick_them_off", "pitiless_cannonade", "point_blank_destruction", "portal_of_spite", "predatory_pursuit",
        "prime_test_subject", "raid_leader", "reavers_flurry", "reckless_haste", "relentless_pursuit", "scrambled_coordinates",
        "seize_the_prize", "shroud_of_obfuscation", "siegebreaker_strike", "siegecraft", "soul_forge_boons", "soul_harvester",
        "soul_tally_offering", "steadfast_determination", "surgical_precision", "tempting_addendum", "touch_of_the_arkifane", "tyrannical_motivation",
        "tzagulla", "unholy_fortitude", "unstoppable_rampage", "voice_of_the_tyrant", "warp_flicker", "warp_portals",
        "warp_tainted", "warp_tracer", "warped_foresight", "wyredjinn"};
    std::vector<std::filesystem::path> out;
    for (const std::string& s : stems) out.push_back(repo_root() / "data/rules/chaos_chaos_space_marines" / (s + ".json"));
    return out;
}

}  // namespace

TEST(M163_Cards, EveryRecordOfM163IsWordedWithoutRawJson) {
    Json scenario = with_stock_rules(small_battle(
        {unit_json("chaos_chaos_space_marines/legionaries.json",
                   {{"Aspiring Champion", 1, {"Close combat weapon", "Bolt pistol", "Boltgun"}},
                    {"Legionary w/ boltgun", 4, {"Boltgun", "Bolt pistol", "Close combat weapon"}}},
                   30.0f)},
        {unit_json("tyranids/termagants.json", {{"Termagants", 10, {"Fleshborer", "Chitinous claws and teeth"}}}, 20.0f)}));
    const std::vector<std::filesystem::path> files = m163_files();
    ASSERT_EQ(files.size(), 76u);
    std::vector<std::string> names;
    for (const std::filesystem::path& f : files) {
        const RuleRecord r = parse_rule_record(read_json_file(f), f.string());
        const std::string name = "m163_" + f.stem().string();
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
            all += name + " | " + card.when + " | " + card.effect + "\n";
        }
    }
    EXPECT_EQ(worded, names.size());
    if (std::getenv("M163_PRINT") != nullptr) std::printf("%s", all.c_str());
    for (const std::string& words :
         {"if it is passed", "is not a unit that arrived on the battlefield this turn", "is visible to",
          "with the Scouts 6\" ability", "for each other", "selecting this unit as a target of their charge",
          "up to 2 at Strike Force", "Rapid Disembark"}) {
        EXPECT_TRUE(has(all, words)) << words << "\n" << all;
    }
}
