// M183 (D-209): the batch 4.3 review's card words. Each card read against its source text in the review: the words
// that dropped or inverted a condition the record holds, each checked on its record's card.

#include <gtest/gtest.h>

#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/rules/record_effects.hpp"
#include "core/state/stratagems.hpp"
#include "stratagem_picks.hpp"
#include "support/army_rules_helpers.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::client;
using namespace wh40k::test;
using Json = nlohmann::json;

namespace {

// Every card of the named record files (paths under data/rules/), one game for all, keyed by the file's path: a
// stratagem's WHEN, TARGET and EFFECT, a rule's cards each as WHEN | WHO | EFFECT.
std::map<std::string, std::string> cards_of(const std::vector<std::string>& files) {
    Json scenario = with_stock_rules(small_battle(
        {unit_json("chaos_chaos_space_marines/legionaries.json",
                   {{"Aspiring Champion", 1, {"Close combat weapon", "Bolt pistol", "Boltgun"}},
                    {"Legionary w/ boltgun", 4, {"Boltgun", "Bolt pistol", "Close combat weapon"}}},
                   30.0f)},
        {unit_json("tyranids/termagants.json", {{"Termagants", 10, {"Fleshborer", "Chitinous claws and teeth"}}}, 20.0f)}));
    for (const std::string& file : files) {
        const std::filesystem::path f = repo_root() / "data/rules" / file;
        const RuleRecord r = parse_rule_record(read_json_file(f), f.string());
        InventoryRule rule{r.key, "m183:" + file, r.hash, {}, RuleStatus::Record, "D-148: by its record"};
        scenario["army_rules"]["A"]["rules"].push_back(Json(rule));
        scenario["army_rules"]["records"].push_back(r.json);
    }
    const GameState gs = build(scenario);
    std::map<std::string, std::string> out;
    for (std::uint32_t r = 0; r < gs.army_rules->records.size(); ++r) {
        const std::string name = record_name(gs, r);
        if (name.rfind("m183:", 0) != 0) continue;
        const RuleRecord& record = gs.army_rules->records[r];
        std::string& all = out[name.substr(5)];
        if (record.stratagem) {
            const std::optional<StratagemCard> sc = stratagem_card(gs, record_stratagem(r));
            if (sc) all += sc->when + " | " + sc->target + " | " + sc->effect + "\n";
            continue;
        }
        if (!record.json.contains("effects")) continue;
        for (std::uint32_t e = 0; e < record.json.at("effects").size(); ++e) {
            const RuleCard card = rule_card(gs, r, e);
            all += card.when + " | " + card.who + " | " + card.effect + "\n";
        }
    }
    return out;
}

bool has(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

}  // namespace

TEST(D209_Cards, EachConditionTheRecordHoldsIsWorded) {
    const std::vector<std::pair<std::string, std::vector<std::string>>> expected = {
        // G1: "none" and "not_controlled" (D-164) read as they hold, never "within range".
        {"imperium_agents_of_the_imperium/breaching_team.json", {"against a unit that is not within range of any objective marker"}},
        {"chaos_chaos_space_marines/bringers_of_change.json", {"within range of an objective marker you do not control"}},
        // G2: a step's "engaged" measured from the rule's unit (D-165).
        {"imperium_space_marines/adamantine_terror.json", {"Enemy unit within Engagement Range of this unit takes"}},
        {"imperium_space_marines/hammer_of_wrath.json", {"Select 1 enemy unit within Engagement Range of this unit"}},
        // G9: the attack's closest eligible target (D-164).
        {"imperium_space_marines/indomitor_doctrines.json", {"ranged weapons against the closest eligible target"}},
        // G10: a stratagem effect's own condition on its unit.
        {"imperium_space_marines/gene_wrought_might.json", {"If it is a unit that has the Assault Doctrine active, improve"}},
        {"imperium_iron_hands/methodical_brutality.json", {"If it is a VEHICLE unit, add 1 to its wound rolls"}},
        {"imperium_imperial_fists/stand_to_the_end.json", {"If it is a unit that is not entrenched, subtract 1"}},
        // G12: another unit targeted with a Stratagem, or the opponent's.
        {"imperium_space_marines/laurels_of_vigilance.json",
         {"Each time you target an ADEPTUS ASTARTES BATTLELINE unit from your army within 12\" of this model"}},
        {"imperium_agents_of_the_imperium/reign_of_confusion.json",
         {"Each time your opponent targets an enemy unit within 12\" of this model with a Stratagem"}},
        // M206 (D-236): another friendly unit's model destroyed, measured from the rule's model.
        {"imperium_astra_militarum/vengeance_for_the_omnissiah.json",
         {"Each time a model in an ASTRA MILITARUM VEHICLE unit from your army within 12\" of this model is destroyed"}},
        // G13: a stratagem effect's own trigger.
        {"imperium_space_marines/mortis_snares.json",
         {"Each time an enemy unit that is within range of a snared objective marker ends a move: roll one D6"}},
        // G14: a WHEN's condition of keywords.
        {"imperium_space_marines/transhuman_strategist.json", {"if this unit is a WARLORD unit"}},
        // G15: a test modifier for some units only.
        {"imperium_agents_of_the_imperium/soulless_horror.json",
         {"subtracting 1 if it is a unit (not PSYKER), subtracting 2 if it is a PSYKER unit"}},
        // G16: a summed roll's "one die" re-rolls it whole (app 01.05.02, D-149).
        {"imperium_space_marines/linebreaker_onslaught.json", {"(all of its dice)"}},
        // G17: a step done for one option only, whatever the step.
        {"imperium_space_marines/shadow_masters.json", {"if the rule's choice was option 1, those attacks don't stop"}},
        // G24, G27: a branch keeps its keywords; a list inside a list is bracketed.
        {"imperium_blood_angels/unto_the_burning_skies.json",
         {"is a THE SANGUINOR unit or is an ADEPTUS ASTARTES JUMP PACK unit that is not within Engagement Range"}},
        {"imperium_space_wolves/master_of_wolves.json",
         {"has the Assault Doctrine active and ((is none of: is a MONSTER unit or is a VEHICLE unit) or has selected"}},
        // G26: a has_shot trigger's destroyed condition.
        {"imperium_dark_angels/storm_of_vengeance.json",
         {"just after an enemy unit has shot, if those attacks destroyed one or more DARK ANGELS units"}},
        // G28: a selection of the units hit keeps its keywords.
        {"imperium_space_wolves/hammer_blow.json", {"Select 1 enemy MONSTER or VEHICLE unit hit by those attacks"}},
        {"imperium_imperial_knights_library/suppression_protocols.json",
         {"Select 1 enemy unit (not MONSTER or VEHICLE) hit by those attacks"}},
        // G29: a Warlord rule the catalogue gives, "must" as well as "cannot".
        {"imperium_ultramarines/supreme_commander.json", {"Warlord rule (must or cannot be your Warlord)"}},
        // G30: a save against some attacks, never the unit's own weapons.
        {"imperium_agents_of_the_imperium/malefic_wardings.json",
         {"the InSv of its models against Psychic Attacks is 4",
          "the InSv of its models against attacks made by a DAEMON unit is 4"}},
        // G31: a led unit's rule, a bodyguard's as well as a leader's.
        {"imperium_agents_of_the_imperium/loyal_henchmen.json", {"While this unit is an Attached unit (19.04)"}},
        // G32: an aura measured to some models only.
        {"imperium_imperial_knights_library/ion_aegis.json", {"(for each of their ARMIGER models within range)"}},
    };
    std::vector<std::string> files;
    for (const auto& [file, words] : expected) files.push_back(file);
    const std::map<std::string, std::string> cards = cards_of(files);
    for (const auto& [file, words] : expected) {
        ASSERT_TRUE(cards.count(file) == 1) << file;
        for (const std::string& w : words) EXPECT_TRUE(has(cards.at(file), w)) << file << ": " << w << "\n" << cards.at(file);
    }
}

TEST(D209_Cards, NoCardReadsAConditionAsItsOpposite) {
    const std::map<std::string, std::string> cards =
        cards_of({"imperium_agents_of_the_imperium/breaching_team.json", "imperium_space_wolves/master_of_wolves.json",
                  "imperium_agents_of_the_imperium/malefic_wardings.json"});
    EXPECT_FALSE(has(cards.at("imperium_agents_of_the_imperium/breaching_team.json"), "of 1 for its weapons against a unit that is within"));
    // Before M183 Howling Onslaught read inside the "none of" list: the opposite of the rule.
    EXPECT_FALSE(has(cards.at("imperium_space_wolves/master_of_wolves.json"), "or is a VEHICLE unit or has selected"));
    EXPECT_FALSE(has(cards.at("imperium_agents_of_the_imperium/malefic_wardings.json"), "[PSYCHIC] weapons"));
}
