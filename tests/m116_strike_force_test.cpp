// M116 (D-118): 25.03 Select Battle Size: Strike Force (2000 points, a unit limit of 3; double for BATTLELINE, 1 for an
// EPIC HERO) beside Incursion (1000, 2). An army list is built for one battle size (ArmyList::battle_size, JSON
// "battle_size" omitted at Incursion); army_problems checks its points total and unit limits; both lists of a custom
// battle share one battle size; random armies and the stock lists come at either size (data/armies/*_strike_force.json).

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <variant>
#include <vector>

#include "core/data/army_list.hpp"
#include "core/data/datasheet.hpp"
#include "core/data/load_error.hpp"
#include "core/data/scenario_loader.hpp"
#include "core/engine/engine.hpp"
#include "core/engine/replay.hpp"
#include "core/state/queries.hpp"
#include "core/state/reserves.hpp"
#include "support/army_fixtures.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using wh40k::test::army_resolver;
using wh40k::test::csm;
using wh40k::test::decider;
using wh40k::test::events_of;
using wh40k::test::neutral_action;
using wh40k::test::repo_root;
using wh40k::test::tyranids;
using Json = nlohmann::json;

namespace {

bool has(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }
bool any_has(const std::vector<ArmyProblem>& problems, const std::string& part) {
    return std::any_of(problems.begin(), problems.end(), [&](const ArmyProblem& p) { return has(p.reason, part); });
}

std::string text_of(const std::filesystem::path& p) {
    std::ifstream in(p, std::ios::binary);
    std::stringstream s;
    s << in.rdbuf();
    return s.str();
}

ArmyList stock_sf(const Faction& f) { return load_army(repo_root() / f.strike_force_army); }

ArmyUnit havocs() {
    return ArmyUnit{"data/units/chaos_chaos_space_marines/havocs.json",
                    {ArmyModelGroup{"Havoc Champion", 1, {"Plasma gun", "Astartes chainsword"}},
                     ArmyModelGroup{"Havoc w/ lascannon", 4, {"Havoc lascannon", "Close combat weapon"}}}};
}

ArmyUnit lord() {
    return ArmyUnit{"data/units/chaos_chaos_space_marines/chaos_lord.json",
                    {ArmyModelGroup{"Chaos Lord", 1, {"Plasma pistol", "Astartes chainblade"}}}};
}

}  // namespace

TEST(R25_03_SelectBattleSize, PointsTotalsAndUnitLimits) {
    EXPECT_EQ(battle_size_points(BattleSize::Incursion), 1000);
    EXPECT_EQ(battle_size_points(BattleSize::StrikeForce), 2000);
    EXPECT_EQ(battle_size_name(BattleSize::StrikeForce), "Strike Force");
    const Datasheet gants = load_datasheet(repo_root() / "data/units/tyranids/termagants.json");
    const Datasheet havoc = load_datasheet(repo_root() / "data/units/chaos_chaos_space_marines/havocs.json");
    EXPECT_EQ(unit_limit(havoc, BattleSize::Incursion), 2);
    EXPECT_EQ(unit_limit(havoc, BattleSize::StrikeForce), 3);
    EXPECT_EQ(unit_limit(gants, BattleSize::Incursion), 4);   // BATTLELINE: double
    EXPECT_EQ(unit_limit(gants, BattleSize::StrikeForce), 6);
    // Every EPIC HERO has a unit limit of 1, regardless of the battle size.
    Json j = read_json_file(repo_root() / "data/units/chaos_chaos_space_marines/chaos_lord.json");
    j["keywords"].push_back("Epic Hero");
    const Datasheet hero = parse_datasheet(j);
    EXPECT_EQ(unit_limit(hero, BattleSize::Incursion), 1);
    EXPECT_EQ(unit_limit(hero, BattleSize::StrikeForce), 1);
}

TEST(R25_03_SelectBattleSize, AListIsCheckedAtItsBattleSize) {
    // Three Havocs: over Incursion's limit of 2, within Strike Force's 3; a fourth over that.
    ArmyList l{"Havocs", "chaos_space_marines", {lord(), havocs(), havocs(), havocs()}};
    const auto incursion = army_problems(l, csm(), army_resolver());
    EXPECT_TRUE(any_has(incursion, "D-079: an Incursion army may include at most 2 'Havocs' units (this is the 3rd)"));
    l.battle_size = BattleSize::StrikeForce;
    EXPECT_TRUE(army_problems(l, csm(), army_resolver()).empty());
    l.units.push_back(havocs());
    const auto four = army_problems(l, csm(), army_resolver());
    EXPECT_TRUE(any_has(four, "25.03 (D-118): a Strike Force army may include at most 3 'Havocs' units (this is the "
                              "4th)"));
    // The points total: a 2000-point list is over Incursion's 1000.
    for (const Faction* f : {&csm(), &tyranids()}) {
        ArmyList sf = stock_sf(*f);
        EXPECT_EQ(sf.battle_size, BattleSize::StrikeForce);
        EXPECT_TRUE(army_problems(sf, *f, army_resolver()).empty()) << f->id;
        const int points = army_points(sf, army_resolver());
        EXPECT_GT(points, 1000);
        EXPECT_LE(points, 2000);
        sf.battle_size = BattleSize::Incursion;
        EXPECT_TRUE(any_has(army_problems(sf, *f, army_resolver()), "over the limit of 1000")) << f->id;
    }
}

TEST(R25_03_SelectBattleSize, TheStockStrikeForceListsAndTheirFiles) {
    for (const Faction* f : {&csm(), &tyranids()}) {
        ASSERT_FALSE(f->strike_force_army.empty()) << f->id;
        EXPECT_EQ(text_of(repo_root() / f->strike_force_army), army_file_text(stock_sf(*f))) << f->strike_force_army;
    }
}

TEST(R25_03_SelectBattleSize, BothArmiesAreBuiltForOneBattleSize) {
    const ArmyList a = load_army(repo_root() / csm().default_army);
    const ArmyList b = stock_sf(tyranids());
    const std::vector<std::string> p = battle_problems(a, b);
    ASSERT_EQ(p.size(), 1u);
    EXPECT_TRUE(has(p.front(), "25.03 (D-118): the armies are built for different battle sizes (Incursion and Strike "
                               "Force)"));
    EXPECT_THROW((void)custom_battle_scenario(a, b, Side::A, wh40k::test::factions(), army_resolver()), DataError);
}

TEST(R25_03_SelectBattleSize, AStrikeForceCustomBattle) {
    const ArmyList a = stock_sf(csm());
    const ArmyList b = stock_sf(tyranids());
    const Json scenario = custom_battle_scenario(a, b, Side::A, wh40k::test::factions(), army_resolver());
    EXPECT_TRUE(has(scenario.at("notes").get<std::string>(), "Strike Force, 2000 points"));
    EXPECT_FALSE(scenario.contains("points_limit"));  // written only with reserves (D-112)
    const GameState gs = build_game_state(scenario, army_resolver());
    EXPECT_EQ(gs.units.size(), a.units.size() + b.units.size());
    // With reserves: the points limit is the battle size's, so 20.01's 50% is 1000 points.
    ArmyList r = a;
    r.units[2].reserves = true;  // the ten Terminators, 370 points
    r.units[3].reserves = true;  // Havocs, 135
    const Json with = custom_battle_scenario(r, b, Side::A, wh40k::test::factions(), army_resolver());
    EXPECT_EQ(with.at("points_limit").get<int>(), 2000);
    for (const std::size_t i : {std::size_t{0}, std::size_t{4}, std::size_t{9}}) r.units[i].reserves = true;  // +540
    EXPECT_FALSE(army_problems(r, csm(), army_resolver()).empty());  // 1045 points: over 50% of 2000
    // An Incursion battle's scenario is written as before.
    const Json incursion = custom_battle_scenario(load_army(repo_root() / csm().default_army),
                                                  load_army(repo_root() / tyranids().default_army), Side::A,
                                                  wh40k::test::factions(), army_resolver());
    EXPECT_TRUE(has(incursion.at("notes").get<std::string>(), "Incursion, 1000 points; agreed with the user"));
}

TEST(R25_03_SelectBattleSize, RandomArmiesAtStrikeForce) {
    int over_incursion = 0;
    for (std::uint64_t seed = 1; seed <= 20; ++seed) {
        for (const Faction* f : {&csm(), &tyranids()}) {
            const ArmyList l = random_army(*f, army_resolver(), seed, BattleSize::StrikeForce);
            EXPECT_EQ(l.battle_size, BattleSize::StrikeForce);
            EXPECT_TRUE(army_problems(l, *f, army_resolver()).empty()) << f->id << " seed " << seed;
            const int points = army_points(l, army_resolver());
            EXPECT_LE(points, 2000);
            if (points > 1000) ++over_incursion;
            EXPECT_EQ(l, random_army(*f, army_resolver(), seed, BattleSize::StrikeForce));  // deterministic
        }
    }
    EXPECT_GT(over_incursion, 20);  // most use more than Incursion's points
    // The default is Incursion, as before.
    EXPECT_EQ(random_army(csm(), army_resolver(), 3), random_army(csm(), army_resolver(), 3, BattleSize::Incursion));
}

TEST(D118_Json, TheBattleSizeRoundTripsAndIsOmittedAtIncursion) {
    ArmyList l = load_army(repo_root() / csm().default_army);
    EXPECT_EQ(army_file_text(l).find("battle_size"), std::string::npos);
    EXPECT_EQ(Json(l).dump().find("battle_size"), std::string::npos);
    l.battle_size = BattleSize::StrikeForce;
    const std::string text = army_file_text(l);
    EXPECT_TRUE(has(text, "\"battle_size\": \"strike_force\""));
    EXPECT_EQ(Json::parse(text).get<ArmyList>(), l);
    Json bad = Json::parse(text);
    bad["battle_size"] = "apocalypse";
    EXPECT_THROW((void)bad.get<ArmyList>(), DataError);
    // The faction's stock Strike Force list.
    Faction f = csm();
    EXPECT_EQ(Json(f).get<Faction>(), f);
    f.strike_force_army.clear();
    EXPECT_FALSE(Json(f).contains("strike_force_army"));
}

// ---- the replay ----

namespace {

GameState m116_initial() {
    GameState gs = build_game_state(
        custom_battle_scenario(stock_sf(csm()), stock_sf(tyranids()), Side::A, wh40k::test::factions(), army_resolver()),
        army_resolver());
    gs.dice.seed = 116;
    return gs;
}

// Every answer neutral (units stationary, every roll made, every window declined) to Side A's Shoot step.
Match m116_match(GameState initial) {
    Match match(std::move(initial), RollMode::Paced);
    for (int guard = 0; guard < 1000; ++guard) {
        const GameState& gs = match.state();
        if (!gs.pending || std::holds_alternative<decision::Shoot>(gs.pending->kind)) break;
        GameAction a = neutral_action(gs);
        if (window_pending(gs)) {
            a = action::DeclineStratagems{};
        } else if (const auto* d = std::get_if<decision::RollDice>(&gs.pending->kind)) {
            a = action::RollDice{d->roll, d->unit};
        }
        const ValidationResult v = match.submit(gs.pending->side, a);
        if (!v.ok()) {
            ADD_FAILURE() << v.reasons.front();
            break;
        }
    }
    return match;
}

std::filesystem::path m116_path() { return repo_root() / "tests/replays/m116_strike_force.json"; }

}  // namespace

TEST(D118_Replay, TheM116ReplayIsAStrikeForceCustomBattle) {
    const Replay saved = load_replay(m116_path());
    EXPECT_EQ(saved.format, kReplayFormatLastCoreStratagems);  // no format bump (D-118)
    const ReplayResult r = run_replay(saved, repo_root());
    ASSERT_TRUE(r.ok()) << *r.failed_step << ": " << r.reasons.front();
    EXPECT_EQ(replay_expectation(r.final_state), saved.expect);
    EXPECT_EQ(r.final_state.units.size(), stock_sf(csm()).units.size() + stock_sf(tyranids()).units.size());
    const Match match = m116_match(m116_initial());
    EXPECT_EQ(match.steps(), saved.steps);
}

// Writes tests/replays/m116_strike_force.json. Run on purpose only:
//   wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D118_Replay.DISABLED_RegenerateM116Replay
TEST(D118_Replay, DISABLED_RegenerateM116Replay) {
    const Match match = m116_match(m116_initial());
    const Replay replay = match.to_replay(
        "M116 (D-118): a Strike Force custom battle (25.03, 2000 points) of the two stock Strike Force lists "
        "(data/armies/*_strike_force.json), seed 116. Every answer neutral; it stops at Side A's Shoot step.");
    const ReplayResult r = run_replay(replay, repo_root());
    ASSERT_TRUE(r.ok()) << *r.failed_step << ": " << r.reasons.front();
    save_replay(replay, m116_path());
}
