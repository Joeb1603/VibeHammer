// M162 (D-168): the client's words for the Chaos Space Marines' detachments of M162 (Pactbound Zealots, Renegade
// Warband, Renegade Raiders, Dread Talons, Nightmare Hunt, Murdertalon Raiders, Devotees of Destruction): every record
// is worded on its card without raw JSON, and the new forms (a rule used this phase, a Dark Pact's option, the detection
// range, a WHEN's victim, a TARGET hit or eligible to fight this phase, selected to move or set up) have their words.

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

// The M162 records in data/rules/chaos_chaos_space_marines/ (D-168).
std::vector<std::filesystem::path> m162_files() {
    const std::vector<std::string> stems{
        "bloody_example", "corrupted_munitions", "depthless_cruelty", "despots_claim", "dread_reaver",
        "eater_of_dread", "empyric_symbiote", "eternal_hate", "eye_of_oblivion", "eye_of_tzeentch",
        "eyes_of_the_hunter", "festering_miasma", "fratricidal_trophies", "greyveil_hex", "horrific_incursion",
        "intoxicating_elixir", "malicious_surge", "mark_of_the_hound", "marks_of_chaos", "never_outgunned",
        "nights_shroud", "opportunistic_raiders", "orbs_of_unlife", "pact_of_cursed_pinions", "pact_of_destruction",
        "pitiless_hunters", "plunging_talons", "prey_on_the_weak", "prey_on_the_weak_stratagem", "profane_zeal",
        "raiders_and_reavers", "rain_of_ruin", "raking_pass", "reavers_haste", "reavers_reaction",
        "relentless_terror_dread_talons", "relentless_terror_nightmare_hunt", "renegade_claim", "ruinations_bounty",
        "ruinous_raid", "sadistic_display", "scour_and_seize", "shadowcowl_talisman", "skinshift", "slaves_to_none",
        "snare_of_fire", "sorrowscent_vulture", "talisman_of_burning_blood", "talons_sunk_deep", "terror_descends",
        "terror_made_manifest", "terrorglut_parasite", "torpefying_refrain", "twisted_doctrine", "tyrants_lash",
        "undying_hatred_devotees", "undying_hatred_warband", "unfailingly_obdurate", "vendetta",
        "vengeful_destruction", "warp_fuelled_thrusters_dread_talons", "warp_fuelled_thrusters_nightmare_hunt",
        "warp_twisted_terrors", "warpcharged_engines", "weaponised_hatred", "willbreaker"};
    std::vector<std::filesystem::path> out;
    for (const std::string& s : stems) out.push_back(repo_root() / "data/rules/chaos_chaos_space_marines" / (s + ".json"));
    return out;
}

}  // namespace

TEST(M162_Cards, EveryRecordOfM162IsWordedWithoutRawJson) {
    Json scenario = with_stock_rules(small_battle(
        {unit_json("chaos_chaos_space_marines/legionaries.json",
                   {{"Aspiring Champion", 1, {"Close combat weapon", "Bolt pistol", "Boltgun"}},
                    {"Legionary w/ boltgun", 4, {"Boltgun", "Bolt pistol", "Close combat weapon"}}},
                   30.0f)},
        {unit_json("tyranids/termagants.json", {{"Termagants", 10, {"Fleshborer", "Chitinous claws and teeth"}}}, 20.0f)}));
    const std::vector<std::filesystem::path> files = m162_files();
    ASSERT_EQ(files.size(), 66u);
    std::vector<std::string> names;
    for (const std::filesystem::path& f : files) {
        const RuleRecord r = parse_rule_record(read_json_file(f), f.string());
        const std::string name = "m162_" + f.stem().string();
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
    if (std::getenv("M162_PRINT") != nullptr) std::printf("%s", all.c_str());
    for (const std::string& words :
         {"has used Dark Pacts this phase", "detection range", "CHARACTER", "hit by", "eligible to fight this phase",
          "is set up on the battlefield", "[LETHAL HITS]"}) {
        EXPECT_TRUE(has(all, words)) << words << "\n" << all;
    }
}

// Codex's review: removing the detachment that gives the marks takes them away too (the Mark picker is hidden without
// it, so a mark left behind could not be cleared).
TEST(M162_Builder, RemovingPactboundZealotsClearsTheMarks) {
    ArmyBuilder b(repo_root());
    b.set_battle_size(BattleSize::StrikeForce);
    ASSERT_EQ(b.start_roster(Side::A), std::nullopt);
    ASSERT_EQ(b.set_detachment(Side::A, "Pactbound Zealots", true), std::nullopt);
    ASSERT_FALSE(b.mark_options(Side::A, 0).empty());
    ASSERT_EQ(b.set_mark(Side::A, 0, std::string("NURGLE")), std::nullopt);
    EXPECT_EQ(b.list(Side::A).units.at(0).mark, std::optional<std::string>("NURGLE"));
    ASSERT_EQ(b.set_detachment(Side::A, "Pactbound Zealots", false), std::nullopt);
    for (const ArmyUnit& u : b.list(Side::A).units) EXPECT_FALSE(u.mark.has_value());
}
