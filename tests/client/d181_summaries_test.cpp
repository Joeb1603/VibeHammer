// D-181 section 10 (the clarity batch, playtest item 10): one plain sentence on hover for a rule, stratagem, ability or
// card. The sentences are data (data/summaries/), written once by hand and checked here: each is one short sentence
// without rule codes, each rule summary names a record of its catalogue by file and by its text's hash (a changed text
// makes it stale), every army rule, detachment rule, enhancement and stratagem record of the two catalogues has one, and
// every core stratagem has one.

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <set>
#include <string>

#include <nlohmann/json.hpp>

#include "core/state/stratagems.hpp"
#include "dice_cards.hpp"
#include "summaries.hpp"
#include "support/army_rules_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::client;
using wh40k::test::repo_root;
namespace fs = std::filesystem;
using Json = nlohmann::json;

namespace {

Json read(const fs::path& p) {
    std::ifstream in(p);
    return Json::parse(in);
}

// One plain sentence: ends with '.', no sentence break inside, short, ASCII, no rule codes.
void expect_one_sentence(const std::string& s, const std::string& where) {
    EXPECT_FALSE(s.empty()) << where;
    EXPECT_LE(s.size(), 160u) << where << ": " << s;
    EXPECT_EQ(s.back(), '.') << where << ": " << s;
    EXPECT_EQ(s.find(". "), std::string::npos) << where << ": " << s;
    for (const char c : s) EXPECT_TRUE(static_cast<unsigned char>(c) < 128) << where << ": " << s;
    EXPECT_EQ(plain_text(s), s) << where << ": " << s;
}

const std::set<std::string> kSummarised{"army_rule", "detachment_rule", "enhancement", "stratagem"};

}  // namespace

TEST(D181_Summaries, EachRuleSummaryIsOneSentenceForARecordWithTheSameText) {
    for (const fs::directory_entry& e : fs::directory_iterator(repo_root() / "data/summaries/rules")) {
        const std::string catalogue = e.path().stem().string();
        const Json doc = read(e.path());
        EXPECT_EQ(doc.at("kind"), "vibehammer-rule-summaries");
        std::set<std::string> seen;
        for (const Json& s : doc.at("summaries")) {
            const std::string record = s.at("record");
            EXPECT_TRUE(seen.insert(record).second) << catalogue << "/" << record << " twice";
            const fs::path file = repo_root() / "data/rules" / catalogue / (record + ".json");
            ASSERT_TRUE(fs::exists(file)) << file;
            // Stale: the record's text changed since the sentence was written.
            EXPECT_EQ(s.at("hash"), read(file).at("source").at("hash")) << catalogue << "/" << record;
            expect_one_sentence(s.at("summary"), catalogue + "/" + record);
        }
    }
}

TEST(D181_Summaries, EveryArmyRuleDetachmentRuleEnhancementAndStratagemOfTheTwoCataloguesHasOne) {
    for (const std::string catalogue : {"tyranids", "chaos_chaos_space_marines"}) {
        std::set<std::string> summarised;
        const Json doc = read(repo_root() / "data/summaries/rules" / (catalogue + ".json"));
        for (const Json& s : doc.at("summaries")) summarised.insert(s.at("record").get<std::string>());
        for (const fs::directory_entry& e : fs::directory_iterator(repo_root() / "data/rules" / catalogue)) {
            const Json r = read(e.path());
            if (r.contains("not_in_play")) continue;
            if (!kSummarised.contains(r.at("source").at("kind").get<std::string>())) continue;
            EXPECT_TRUE(summarised.contains(e.path().stem().string())) << catalogue << "/" << e.path().stem().string();
        }
    }
}

TEST(D181_Summaries, EveryCoreStratagemHasOne) {
    const Summaries sums = Summaries::load(repo_root());
    const GameState gs;
    for (const Stratagem s : kAllStratagems) {
        const std::string text = sums.stratagem(gs, s);
        expect_one_sentence(text, std::string(stratagem_name(s)));
    }
}

TEST(D181_Summaries, ANameIsFoundAsTheClientShowsIt) {
    EXPECT_EQ(summary_key("[RAPID FIRE 1]"), "rapid fire");
    EXPECT_EQ(summary_key("+ Heavy: +1 to hit (not engaged)"), "heavy");
    EXPECT_EQ(summary_key("Feel No Pain 5+"), "feel no pain");
    EXPECT_EQ(summary_key("Command Re-roll (0 CP, Will of the Hive Mind): re-roll"), "command re-roll");
    EXPECT_EQ(summary_key("Use Dark Pacts? (optional)"), "dark pacts");
    EXPECT_EQ(summary_key("Scouts 6\""), "scouts");

    const Summaries sums = Summaries::load(repo_root());
    using namespace wh40k::test;
    GameState gs = build(with_stock_rules(small_battle(
        {unit_json("chaos_chaos_space_marines/legionaries.json",
                   {{"Aspiring Champion", 1, {"Close combat weapon", "Bolt pistol", "Boltgun"}},
                    {"Legionary w/ boltgun", 4, {"Boltgun", "Bolt pistol", "Close combat weapon"}}},
                   30.0f)},
        {unit_json("tyranids/termagants.json", {{"Termagants", 10, {"Fleshborer", "Chitinous claws and teeth"}}}, 20.0f)})));
    // A core stratagem, a stratagem of the inventory by its upper-case name, an army rule, a weapon ability, a core
    // ability and a mission card.
    EXPECT_EQ(sums.for_name(gs, "Command Re-roll (1 CP)"), sums.core_stratagems().at("Command Re-roll"));
    EXPECT_NE(sums.for_name(gs, "Dark Pacts"), "");
    EXPECT_NE(sums.for_name(gs, "RAPID REGENERATION (1CP): Termagants"), "");
    EXPECT_NE(sums.for_name(gs, "[HEAVY]"), "");
    EXPECT_NE(sums.for_name(gs, "+ Heavy: +1 to hit"), "");
    EXPECT_NE(sums.for_name(gs, "Feel No Pain 5+"), "");
    EXPECT_NE(sums.for_name(gs, "Discard Behind Enemy Lines"), "");
    EXPECT_EQ(sums.for_name(gs, "Nothing of the kind"), "");
}
