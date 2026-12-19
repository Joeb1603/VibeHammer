// M168b (D-175): the client's words for the long tail of batch 4.2, part 2: every record of M168b is worded on its card
// without raw JSON, and the new forms have their words (a unit added to the army, a Tunnel Marker, a charge or shooting
// out of phase, a unit moved over, Split, a datasheet switched, a model set back up, close quarters, a stratagem once per
// battle, the rounds of a WHEN).

#include <gtest/gtest.h>

#include <algorithm>
#include <cctype>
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
std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

// The records M168b wrote (tests/m168b_records_test.cpp lists the same).
std::vector<std::filesystem::path> m168b_files() {
    const std::string csm = "chaos_chaos_space_marines";
    const std::string tyr = "tyranids";
    const std::vector<std::pair<std::string, std::string>> files{
        {csm, "chirurgeon"}, {csm, "delightful_agonies"}, {csm, "falsehood"}, {csm, "flying_horror"},
        {csm, "formless_horror"}, {csm, "fortification"}, {csm, "guns_blazing"}, {csm, "horrors_are_pink"},
        {csm, "malign_cover"}, {csm, "merciless_pursuit"}, {csm, "mortal_thralls"}, {csm, "screaming_descent"},
        {csm, "shadow_form"}, {csm, "siege_shield"}, {csm, "slashing_dive"}, {csm, "soul_link"},
        {csm, "split_blue_horrors"}, {csm, "split_pink_horrors"}, {tyr, "aerial_seeding"},
        {tyr, "catalytic_biofortification"}, {tyr, "floating_death"}, {tyr, "imperative_dominance"},
        {tyr, "parasitic_infection"}, {tyr, "psychostatic_disruption"}, {tyr, "replenishing_swarms"},
        {tyr, "seed_mucolids"}, {tyr, "seed_spore_mines"}, {tyr, "spore_mine_cysts"},
        {tyr, "surprise_assault_detachment"}, {tyr, "synaptic_goading"}, {tyr, "tunnel_network"},
        {tyr, "unending_waves"}};
    std::vector<std::filesystem::path> out;
    for (const auto& [catalogue, file] : files) out.push_back(repo_root() / "data/rules" / catalogue / (file + ".json"));
    return out;
}

Json termagants() {
    return unit_json("tyranids/termagants.json", {{"Termagants", 10, {"Fleshborer", "Chitinous claws and teeth"}}}, 20.0f);
}
Json legionaries() {
    return unit_json("chaos_chaos_space_marines/legionaries.json",
                     {{"Aspiring Champion", 1, {"Close combat weapon", "Bolt pistol", "Boltgun"}},
                      {"Legionary w/ boltgun", 4, {"Boltgun", "Bolt pistol", "Close combat weapon"}}},
                     30.0f);
}

}  // namespace

TEST(M168b_Cards, EveryRecordOfM168bIsWordedWithoutRawJson) {
    Json scenario = with_stock_rules(small_battle({legionaries()}, {termagants()}));
    const std::vector<std::filesystem::path> files = m168b_files();
    ASSERT_EQ(files.size(), 32u);
    std::vector<std::string> names;
    for (const std::filesystem::path& f : files) {
        const RuleRecord r = parse_rule_record(read_json_file(f), f.string());
        const std::string name = "m168b_" + f.stem().string();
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
            EXPECT_FALSE(sc->effect.empty()) << name;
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
            all += name + " | " + card.when + " | " + card.who + " | " + card.effect + " | " + card.limit + "\n";
        }
    }
    EXPECT_EQ(worded, names.size());
    if (std::getenv("M168B_PRINT") != nullptr) std::printf("%s", all.c_str());
    for (const std::string& words :
         {// Units added to the army, and set up again.
          "add a new spore mines biovore unit of 1 model for each model in this unit",
          "add a new unit to your army identical to that destroyed unit", "in strategic reserves",
          "remove it from the battlefield and set it up again", "of another tunnel marker you placed",
          "it attaches to that unit as its leader (19.01)",
          // Tunnel Markers.
          "place a circular 40mm tunnel marker", "that marker is removed from the battlefield",
          // Out of phase.
          "it can shoot as if it were your shooting phase", "it can declare a charge as if it were your charge phase",
          "it makes no attacks with its ranged weapons",
          // Moved over, Split, a datasheet switched, set back up, close quarters.
          "it moved over during that move", "if it was a pink horror, add 2 blue horror models to it",
          "it uses the blue horrors datasheet", "set it back up on the battlefield as close as possible",
          "it can target enemy units within engagement range of it",
          // Once per battle; the rounds of a WHEN.
          "you can only use this stratagem once per battle", "from the second battle round onwards",
          // Floating Death's table, Psychostatic Disruption's denial, Soul Link's abilities.
          "on a 6, that unit suffers d3 mortal wounds", "that enemy unit cannot arrive on the battlefield this turn",
          "replace its datasheet abilities"}) {
        EXPECT_TRUE(has(lower(all), lower(words))) << words << "\n" << all;  // a sentence's first word capitalised
    }
}
