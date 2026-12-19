// M167 (D-173): the client's words for the allied units' rules in the Chaos Space Marines catalogue: every record of
// M167 with effects is worded on its card without raw JSON, the new forms (a stated cost multiplied, the units hit by
// attacks made with named weapons, the enemy unit selected to fight) have their words, and the pre-game notice counts
// the rules not in play apart from the rules not applied.

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/data/army_list.hpp"
#include "core/engine/engine.hpp"
#include "core/rules/record_effects.hpp"
#include "core/state/stratagems.hpp"
#include "pregame_notice.hpp"
#include "stratagem_picks.hpp"
#include "support/army_rules_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::client;
using namespace wh40k::test;
using Json = nlohmann::json;

namespace {

bool has(const std::string& s, const std::string& part) { return s.find(part) != std::string::npos; }

// The M167 records in data/rules/chaos_chaos_space_marines/: those whose source text is a row of M167 or an allied rule
// that is no record in the survey (D-173), and the three gap records.
std::vector<std::filesystem::path> m167_files() {
    const Json survey = read_json_file(repo_root() / "docs/dev/coverage/batch42_survey.json");
    std::vector<std::string> hashes;
    for (const Json& row : survey.at("rows")) {
        if (row.at("record") == "M167" || (row.at("record") == "none" && row.at("faction") == "allied")) {
            hashes.push_back(row.at("hash").get<std::string>());
        }
    }
    const std::filesystem::path dir = repo_root() / "data/rules/chaos_chaos_space_marines";
    std::vector<std::filesystem::path> out;
    for (const auto& entry : std::filesystem::directory_iterator(dir)) {
        const Json j = read_json_file(entry.path());
        if (std::find(hashes.begin(), hashes.end(), j.at("source").at("hash").get<std::string>()) != hashes.end()) {
            out.push_back(entry.path());
        }
    }
    for (const char* s : {"damaged_1_5_wounds_remaining_daemon_engines", "murderlust", "xiratps_sorcerous_barrages"}) {
        out.push_back(dir / (std::string(s) + ".json"));
    }
    std::sort(out.begin(), out.end());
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

TEST(M167_Cards, EveryRecordOfM167IsWordedWithoutRawJson) {
    Json scenario = with_stock_rules(small_battle({legionaries()}, {termagants()}));
    const std::vector<std::filesystem::path> files = m167_files();
    // M168 (D-174): with four of the rows that waited (Executioner, Exploding Horrors, Horrible Fascination,
    // Unrestrained Terror). M168b (D-175): and Shadow Form.
    ASSERT_EQ(files.size(), 147u);
    std::vector<std::string> names;
    for (const std::filesystem::path& f : files) {
        const RuleRecord r = parse_rule_record(read_json_file(f), f.string());
        if (!r.not_in_play.empty()) continue;  // no effects: nothing to word
        const std::string name = "m167_" + f.stem().string();
        names.push_back(name);
        InventoryRule rule{r.key, name, r.hash, {}, RuleStatus::Record, "D-148: by its record"};
        scenario["army_rules"]["A"]["rules"].push_back(Json(rule));
        scenario["army_rules"]["records"].push_back(r.json);
    }
    EXPECT_EQ(names.size(), 132u);  // M168 (D-174): 127 and the four; M168b (D-175): and Shadow Form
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
            all += name + " | " + card.when + " | " + card.who + " | " + card.effect + " | " + card.limit + "\n";
        }
    }
    EXPECT_EQ(worded, names.size());
    if (std::getenv("M167_PRINT") != nullptr) std::printf("%s", all.c_str());
    for (const std::string& words :
         {"you must spend 2 times that Stratagem's stated CP cost", "you must spend 4 times that Stratagem's stated CP cost",
          "made with Acheron flame cannon", "that enemy unit"}) {
        EXPECT_TRUE(has(all, words)) << words << "\n" << all;
    }
}

TEST(M167_Notice, ThePregameNoticeCountsTheRulesNotInPlay) {
    ArmyList list = csm_strike_force();
    ArmyUnit belakor;
    belakor.unit_file = "data/units/chaos_chaos_daemons_library/belakor.json";
    belakor.models.push_back(ArmyModelGroup{"Be'lakor", 1, {"Betraying Shades", "The Blade of Shadows"}});
    list.units.push_back(belakor);
    Json scenario = small_battle({legionaries()}, {termagants()});
    scenario["points_limit"] = 2000;
    const GameState gs = build(with_stock_rules(std::move(scenario), list));
    const PregameNotice notice = pregame_notice(gs);
    EXPECT_TRUE(has(notice.sides[0].applied, " not in play")) << notice.sides[0].applied;
    EXPECT_FALSE(has(notice.sides[1].applied, " not in play")) << notice.sides[1].applied;
}
