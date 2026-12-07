// M142 (D-144): the bot musters any army. A sample of the soak (the full run is wh40k_bot_arena --soak 1, recorded in
// D-144): random rosters of factions nobody played before M142, built, written, read back and played bot against bot to
// the end with every action accepted, on the house mission and on the mission pack; and the arena's random rosters of
// any pair of factions.

#include <gtest/gtest.h>

#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "arena.hpp"
#include "bot.hpp"
#include "core/data/army_list.hpp"
#include "core/data/random_roster.hpp"
#include "core/data/scenario_loader.hpp"
#include "soak.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::ai;

namespace {

std::string report_problems(const SoakReport& r) {
    std::string out;
    for (const SoakFaction& f : r.factions) {
        for (const std::string& p : f.problems) out += "\n" + f.id + ": " + p;
    }
    for (const SoakGame& g : r.games) {
        if (g.clean) continue;
        out += "\n" + g.side_a + " vs " + g.side_b + " " + g.mission + ":";
        for (const std::string& p : g.problems) out += " " + p;
    }
    return out;
}

}  // namespace

TEST(D144_Soak, ASampleOfFactionsMustersAndPlaysCleanOnTheHouseMissionAndThePack) {
    ArmySource source = load_army_source(wh40k::test::repo_root());
    SoakOptions options;
    options.seed = 3;
    options.size = BattleSize::Incursion;  // the sample at Incursion (Debug); the full run is at Strike Force
    options.dir = std::filesystem::temp_directory_path() / "vibehammer_d144_soak_test";
    options.only = {"leagues_of_votann"};  // against the next faction in the index: Necrons
    const SoakReport r = run_soak(source, wh40k::test::repo_root(), options);
    EXPECT_TRUE(r.clean()) << r.text << report_problems(r);
    ASSERT_EQ(r.factions.size(), 1u);
    EXPECT_FALSE(r.factions[0].unmusterable.has_value());
    ASSERT_EQ(r.games.size(), 2u);
    EXPECT_EQ(r.games[0].mission, "house");
    EXPECT_EQ(r.games[1].mission, "pack");
    for (const SoakGame& g : r.games) {
        EXPECT_EQ(g.side_a, "leagues_of_votann");
        EXPECT_EQ(g.side_b, "necrons");
        EXPECT_GT(g.end_round, 0);
    }
    std::filesystem::remove_all(options.dir);
}

// M144 (D-146): replaces "the Titanicus catalogues are reported as not musterable": Towering Example musters them, and
// no Titan fits Incursion's 1,000 points, so at Incursion they are reported as not drawn at this battle size.
TEST(D146_Soak, TheTitanicusCataloguesAreNotDrawnAtIncursion) {
    ArmySource source = load_army_source(wh40k::test::repo_root());
    SoakOptions options;
    options.size = BattleSize::Incursion;
    options.dir = std::filesystem::temp_directory_path() / "vibehammer_d146_soak_test_titans";
    options.only = {"imperium_adeptus_titanicus", "chaos_titanicus_traitoris"};
    const SoakReport r = run_soak(source, wh40k::test::repo_root(), options);
    EXPECT_TRUE(r.clean()) << r.text;
    ASSERT_EQ(r.factions.size(), 2u);
    for (const SoakFaction& f : r.factions) {
        EXPECT_TRUE(f.battle_size) << f.id;
        EXPECT_FALSE(f.phase4) << f.id;
        ASSERT_TRUE(f.unmusterable.has_value()) << f.id;
        EXPECT_EQ(f.unmusterable->rfind("25.03 (D-146)", 0), 0u) << *f.unmusterable;
    }
    EXPECT_NE(r.text.find("not drawn (battle size)"), std::string::npos) << r.text;
    EXPECT_TRUE(r.games.empty());
    std::filesystem::remove_all(options.dir);
}

TEST(D146_Soak, ATitanicusRosterIsPlayedAtStrikeForce) {
    ArmySource source = load_army_source(wh40k::test::repo_root());
    SoakOptions options;
    options.dir = std::filesystem::temp_directory_path() / "vibehammer_d146_soak_test_warhound";
    options.only = {"imperium_adeptus_titanicus"};
    options.pack = false;
    const SoakReport r = run_soak(source, wh40k::test::repo_root(), options);
    EXPECT_TRUE(r.clean()) << r.text << report_problems(r);
    ASSERT_EQ(r.factions.size(), 1u);
    EXPECT_FALSE(r.factions[0].unmusterable.has_value());
    EXPECT_NE(r.factions[0].list.find("Warhound Titan"), std::string::npos) << r.factions[0].list;
    ASSERT_EQ(r.games.size(), 1u);
    EXPECT_EQ(r.games[0].side_a, "imperium_adeptus_titanicus");
    EXPECT_GT(r.games[0].end_round, 0);
    std::filesystem::remove_all(options.dir);
}

TEST(D146_Soak, AnAllyUnderAnUnknownLimitIsCountedAsUnverified) {
    // Draw and flag (D-146 section 5): the soak's rows carry each roster's notes; they never make it unclean.
    ArmySource source = load_army_source(wh40k::test::repo_root());
    SoakOptions options;
    options.dir = std::filesystem::temp_directory_path() / "vibehammer_d146_soak_test_unverified";
    options.house = false;
    options.pack = false;
    const SoakReport r = run_soak(source, wh40k::test::repo_root(), options);
    EXPECT_TRUE(r.clean()) << r.text << report_problems(r);
    for (const SoakFaction& f : r.factions) {
        for (const std::string& n : f.unverified) {
            EXPECT_EQ(n.rfind("25.04 (D-146): legality unverified: ", 0), 0u) << n;
        }
        if (!f.unverified.empty()) {
            EXPECT_NE(r.text.find(f.id), std::string::npos);
        }
    }
    EXPECT_NE(r.text.find("rosters with legality unverified (D-146)"), std::string::npos) << r.text;
    std::filesystem::remove_all(options.dir);
}

TEST(D144_Arena, RandomRostersOfAnyPairOfFactionsOnTheHouseMissionAndThePack) {
    const auto root = wh40k::test::repo_root();
    ArmySource source = load_army_source(root);
    source.mission = load_mission_block(root / "data/scenarios/incursion_objectives_44x60.json");
    const std::vector<std::string> ids = add_catalogue_factions(source, root);
    EXPECT_EQ(ids.size(), 36u);
    // A named pair: each side's units are its faction's datasheets, its list a legal roster.
    const GameState house =
        random_rosters_battle(source, ids, {"orks", "aeldari_craftworlds"}, 5, Side::A, DeploymentMode::Auto);
    EXPECT_EQ(house.result_rule, ResultRule::Mission);
    EXPECT_FALSE(house.units.empty());
    // "any": a musterable faction per game, never the same on both sides, and the same for the same seed.
    std::vector<std::string> drawn;
    for (std::uint64_t seed = 1; seed <= 12; ++seed) {
        // At Incursion (M144, D-146: the Titanicus catalogues are drawn at Strike Force only).
        const std::string a = roster_faction_for(source, ids, "any", Side::A, seed, {}, BattleSize::Incursion);
        const std::string b = roster_faction_for(source, ids, "any", Side::B, seed, a, BattleSize::Incursion);
        EXPECT_NE(a, b);
        EXPECT_EQ(a, roster_faction_for(source, ids, "any", Side::A, seed, {}, BattleSize::Incursion));
        for (const std::string& id : {a, b}) {
            EXPECT_NE(id, "imperium_adeptus_titanicus");
            EXPECT_NE(id, "chaos_titanicus_traitoris");
            if (std::find(drawn.begin(), drawn.end(), id) == drawn.end()) drawn.push_back(id);
        }
    }
    EXPECT_GT(drawn.size(), 6u);
    // On the pack: the dispositions the rosters record, a layout of their matchup.
    const MissionMatrix matrix = parse_mission_matrix(read_json_file(root / "data/missions/matrix.json"),
                                                      "data/missions/matrix.json");
    const ArmyList la = random_roster_army(*find_faction(source.factions, "necrons"), source.resolve, 9,
                                           BattleSize::Incursion);
    const ArmyList lb = random_roster_army(*find_faction(source.factions, "tau_empire"), source.resolve, 9,
                                           BattleSize::Incursion);
    const MissionPackChoice choice = roster_pack_choice(matrix, la, lb, 2, 9);
    EXPECT_EQ(choice.dispositions[0], *la.roster->disposition);
    EXPECT_EQ(choice.dispositions[1], *lb.roster->disposition);
    const std::vector<std::string>* layouts = matchup_layouts(matrix, choice.dispositions[0], choice.dispositions[1]);
    ASSERT_NE(layouts, nullptr);
    EXPECT_EQ(choice.layout, (*layouts)[1]);
    const GameState pack =
        random_rosters_pack_battle(source, root, matrix, ids, {"necrons", "tau_empire"}, 9, 2);
    EXPECT_TRUE(pack.mission.has_value());
}
