// M168 (D-174): the client's words for the long tail of batch 4.2: every record of M168 with effects is worded on its
// card without raw JSON, the new forms have their words (a retaliation's dice, a surge move, a model destroyed, a tally,
// an option roll with the Warlord's re-roll), and the builder's muster selection (Masters of Misdirection's units).

#include <gtest/gtest.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "army_builder.hpp"
#include "core/data/army_list.hpp"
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

// The records M168 wrote or corrected (tests/m168_records_test.cpp lists the same).
std::vector<std::filesystem::path> m168_files() {
    const std::vector<std::pair<std::string, std::string>> files{
        {"chaos_chaos_space_marines", "brutal_attrition"}, {"chaos_chaos_space_marines", "brutal_example"},
        {"chaos_chaos_space_marines", "creations_of_bile"}, {"chaos_chaos_space_marines", "crown_of_worms"},
        {"chaos_chaos_space_marines", "detonator"}, {"chaos_chaos_space_marines", "executioner"},
        {"chaos_chaos_space_marines", "exploding_horrors"}, {"chaos_chaos_space_marines", "eye_of_the_gods"},
        {"chaos_chaos_space_marines", "glut_of_souls"}, {"chaos_chaos_space_marines", "horrible_fascination"},
        {"chaos_chaos_space_marines", "malign_sacrifice"}, {"chaos_chaos_space_marines", "masters_of_misdirection"},
        {"chaos_chaos_space_marines", "mutated_bodyguard"}, {"chaos_chaos_space_marines", "raiders_due"},
        {"chaos_chaos_space_marines", "selfless_demise"}, {"chaos_chaos_space_marines", "specimens_for_the_spider"},
        {"chaos_chaos_space_marines", "tally_of_pestilence"}, {"chaos_chaos_space_marines", "to_the_favoured_the_spoils"},
        {"chaos_chaos_space_marines", "unrestrained_terror"}, {"chaos_chaos_space_marines", "head_taker"},
        {"chaos_chaos_space_marines", "terrifying_assault"}, {"tyranids", "ablative_carapace"},
        {"tyranids", "biophagic_flow"}, {"tyranids", "broodguard_impulse"}, {"tyranids", "corrosive_viscera"},
        {"tyranids", "hunting_grounds"}, {"tyranids", "irresistible_will"}, {"tyranids", "keywords_subterranean_assault"},
        {"tyranids", "leader_beasts"}, {"tyranids", "neurocytes"}, {"tyranids", "null_nodules"}, {"tyranids", "paroxysm"},
        {"tyranids", "preservation_imperative"}, {"tyranids", "protean_purpose"}, {"tyranids", "protean_purpose_talons"},
        {"tyranids", "reclaim_biomass"}, {"tyranids", "regenerating_monstrosity"}, {"tyranids", "singular_purpose"},
        {"tyranids", "swallow_whole"}, {"tyranids", "swarming_assault"}, {"tyranids", "terror_from_the_deep"},
        {"tyranids", "vanguard_prime"}, {"tyranids", "feed_the_swarm"}};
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

TEST(M168_Cards, EveryRecordOfM168IsWordedWithoutRawJson) {
    Json scenario = with_stock_rules(small_battle({legionaries()}, {termagants()}));
    const std::vector<std::filesystem::path> files = m168_files();
    ASSERT_EQ(files.size(), 43u);
    std::vector<std::string> names;
    for (const std::filesystem::path& f : files) {
        const RuleRecord r = parse_rule_record(read_json_file(f), f.string());
        const std::string name = "m168_" + f.stem().string();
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
        // A muster rule alone (Masters of Misdirection, Keywords) has no effect to word (and its card is empty).
        if (record.effects.empty()) EXPECT_TRUE(rule_card(gs, r, 0).effect.empty()) << name;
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
    if (std::getenv("M168_PRINT") != nullptr) std::printf("%s", all.c_str());
    for (const std::string& words :
         {"each time a melee attack is allocated to a model in it, roll one D6 for the attacking unit",
          "it can make a surge move of up to D6\" (21.02)", "that model is destroyed",
          "if the tally is 7 or more, you gain 1CP and the tally is reset to 0",
          "if FABIUS BILE is your WARLORD, you can re-roll one or more of them",
          "it is treated as containing fewer than five models for [BLAST] (24.04)",
          "that model's Deadly Demise needs no roll", "lost one or more wounds as a result of those attacks",
          "(instead of Singular Purpose)", "or one objective marker", "add 3\" to its Feed the Swarm range",
          // Codex on PR 125: Corrosive Viscera's WHEN, a listed phase with its own player.
          "your opponent's Shooting phase or the Fight phase",
          // Codex on PR 125: Eye of the Gods' TARGET model.
          "one HERETIC ASTARTES CHARACTER model in that"}) {
        EXPECT_TRUE(has(lower(all), lower(words))) << words << "\n" << all;  // a sentence's first word capitalised
    }
}

TEST(M168_Builder, MastersOfMisdirectionSelectsLegionariesAndGoesWithItsDetachment) {
    ArmyBuilder b(repo_root());
    b.set_battle_size(BattleSize::StrikeForce);
    ASSERT_EQ(b.start_roster(Side::A), std::nullopt);
    EXPECT_TRUE(b.selection_options(Side::A, 0).empty());  // no detachment with a selection yet
    ASSERT_EQ(b.set_detachment(Side::A, "Deceptors", true), std::nullopt);
    const std::vector<SelectionOptionView> options = b.selection_options(Side::A, 0);  // Legionaries
    ASSERT_EQ(options.size(), 1u);
    EXPECT_EQ(options.front().rule, "Masters of Misdirection");
    EXPECT_FALSE(options.front().chosen);
    EXPECT_FALSE(options.front().refusal.has_value());
    ASSERT_EQ(b.set_selected(Side::A, 0, "Masters of Misdirection", true), std::nullopt);
    EXPECT_EQ(b.list(Side::A).units.at(0).selected, std::vector<std::string>{"Masters of Misdirection"});
    EXPECT_TRUE(b.selection_options(Side::A, 0).front().chosen);
    // A Chaos Lord can't be selected (only LEGIONARIES and CULTIST MOB units).
    EXPECT_TRUE(b.selection_options(Side::A, 1).empty());
    ASSERT_EQ(b.set_detachment(Side::A, "Deceptors", false), std::nullopt);
    for (const ArmyUnit& u : b.list(Side::A).units) EXPECT_TRUE(u.selected.empty());
}

TEST(M168_Builder, ATrygonSelectedAsACharacterIsOfferedAsTheWarlordAndAnEnhancementsBearer) {
    // Codex on PR 125 (D-174): the Warlord and enhancement options read CHARACTER with the keywords the roster gives
    // (Subterranean Assault's Keywords), as their refusals do; an unselected Trygon is offered neither.
    ArmyBuilder b(repo_root());
    b.set_battle_size(BattleSize::StrikeForce);
    ASSERT_EQ(b.start_roster(Side::B), std::nullopt);
    ASSERT_EQ(b.set_detachment(Side::B, "Subterranean Assault", true), std::nullopt);
    ASSERT_EQ(b.add_unit(Side::B, "data/units/library_tyranids/trygon.json"), std::nullopt);
    ASSERT_EQ(b.add_unit(Side::B, "data/units/library_tyranids/trygon.json"), std::nullopt);
    const std::size_t selected = b.list(Side::B).units.size() - 2;
    const std::size_t other = selected + 1;
    ASSERT_EQ(b.set_selected(Side::B, selected, "Keywords", true), std::nullopt);
    const auto warlord_option = [&](std::size_t unit) -> std::optional<WarlordOptionView> {
        for (const WarlordOptionView& o : b.warlord_options(Side::B)) {
            if (o.unit == std::optional<std::size_t>(unit)) return o;
        }
        return std::nullopt;
    };
    const std::optional<WarlordOptionView> option = warlord_option(selected);
    ASSERT_TRUE(option.has_value());
    EXPECT_EQ(option->refusal, std::nullopt);
    EXPECT_FALSE(warlord_option(other).has_value());
    const auto bearer_options = [&](std::size_t unit) {
        const std::vector<EnhancementOptionView> options = b.enhancement_options(Side::B, unit);
        return std::count_if(options.begin(), options.end(), [](const EnhancementOptionView& o) {
            return o.record && o.record->model == std::optional<std::string>("Trygon");
        });
    };
    EXPECT_GT(bearer_options(selected), 0);
    EXPECT_EQ(bearer_options(other), 0);
}
