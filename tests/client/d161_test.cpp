// D-161 (the playtest feedback of 2026-12-12, item 3): the mission cards in plain words: each card's aim first, and each
// row as a sentence ("+4 VP for each objective you control, other than your home objective").

#include <gtest/gtest.h>

#include <filesystem>
#include <string>
#include <vector>

#include "card_text.hpp"
#include "core/data/primary_cards.hpp"
#include "core/data/secondary_cards.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::client;
using wh40k::test::repo_root;
namespace fs = std::filesystem;

namespace {

bool contains(const std::string& s, const std::string& part) { return s.find(part) != std::string::npos; }

// Every line of every card, primaries as held and secondaries in both modes.
std::vector<std::pair<std::string, std::vector<std::string>>> every_card() {
    std::vector<std::pair<std::string, std::vector<std::string>>> out;
    for (const auto& e : fs::recursive_directory_iterator(repo_root() / "data/missions/primaries")) {
        if (e.path().extension() != ".json") continue;
        const PrimaryCardFile c = load_primary_card(e.path(), Side::A);
        out.emplace_back(c.card.name, card_lines(c.card, 5));
    }
    for (const auto& e : fs::directory_iterator(repo_root() / "data/missions/secondaries")) {
        const SecondaryCardFile c = load_secondary_card(e.path());
        out.emplace_back(c.card.name, secondary_card_lines(c.card, SecondaryMode::Tactical, 5));
        if (c.card.fixed) out.emplace_back(c.card.name, secondary_card_lines(c.card, SecondaryMode::Fixed, 5));
    }
    return out;
}

}  // namespace

TEST(D161_CardText, EveryCardHasAnAimFirst) {
    std::size_t cards = 0;
    for (const auto& [name, lines] : every_card()) {
        ++cards;
        EXPECT_FALSE(card_summary(name).empty()) << name;
        ASSERT_FALSE(lines.empty()) << name;
        EXPECT_EQ(lines.front(), "Aim: " + card_summary(name)) << name;
    }
    EXPECT_EQ(cards, 25u + 18u + 4u);  // four secondaries can be Fixed too
    EXPECT_EQ(card_summary("No such card"), "");
}

TEST(D161_CardText, NoLineKeepsTheOldMachineWording) {
    // The phrases the playtest found unclear: "per one of", "of of", "1 to 1", "at most 0", raw tags and "(controlled by".
    for (const auto& [name, lines] : every_card()) {
        for (const std::string& l : lines) {
            for (const char* bad : {"per one of", "of of", "1 to 1", "at most 0", "_", "(controlled by", "one or more your"}) {
                EXPECT_FALSE(contains(l, bad)) << name << ": " << l;
            }
        }
    }
}

TEST(D161_CardText, CommonRowsReadAsSentences) {
    const auto lines_of = [](const char* path) {
        return card_lines(load_primary_card(repo_root() / path, Side::A).card, 5);
    };
    const std::vector<std::string> outmanoeuvre = lines_of("data/missions/primaries/disruption/outmanoeuvre.json");
    EXPECT_EQ(outmanoeuvre[2], "  10 VP if you control your opponent's home objective");
    EXPECT_EQ(outmanoeuvre[4], "  +4 VP for each objective you control, other than your home objective");
    const std::vector<std::string> triangulation = lines_of("data/missions/primaries/reconnaissance/triangulation.json");
    bool exactly_one = false;
    for (const std::string& l : triangulation) exactly_one |= l == "  3 VP if there is exactly one triangulated objective";
    EXPECT_TRUE(exactly_one);
    const std::vector<std::string> consecrate = lines_of("data/missions/primaries/purge_the_foe/consecrate.json");
    bool home = false;
    for (const std::string& l : consecrate) home |= l == "  5 VP if your opponent's home objective is consecrated";
    EXPECT_TRUE(home);
}
