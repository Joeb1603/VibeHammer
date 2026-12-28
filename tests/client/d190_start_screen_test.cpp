// D-190 part 32: the start screen's "New battle" page (logic/new_battle.hpp): the armies as cards, the mission's lines and
// map, and a saved game in a few words. The page itself is drawing code, checked by screenshots.

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <numeric>
#include <string>

#include <nlohmann/json.hpp>

#include "army_builder.hpp"
#include "core/data/datasheet.hpp"
#include "new_battle.hpp"
#include "test_helpers.hpp"

using namespace wh40k::client;
using wh40k::core::Side;
namespace core = wh40k::core;

namespace {

ArmyBuilder rosters() { return ArmyBuilder(wh40k::test::repo_root(), true); }

std::string line(const std::vector<std::pair<std::string, std::string>>& lines, const std::string& label) {
    for (const auto& [name, value] : lines) {
        if (name == label) return value;
    }
    return "(none)";
}

}  // namespace

TEST(D190_StartScreen, AnArmyCardHasTheRosterAndTheWarlordFirst) {
    ArmyBuilder b = rosters();
    b.set_play_mode(GameMode::VsBot);
    const ArmyCard card = army_card(b, Side::A, Side::A);
    EXPECT_EQ(card.owner, "YOU \u00b7 SIDE A");
    EXPECT_EQ(card.title, "Chaos Space Marines");
    EXPECT_EQ(card.subtitle, "Veterans of the Long War \u00b7 Take and Hold");
    EXPECT_EQ(card.limit, 1000);
    ASSERT_EQ(card.rows.size(), b.list(Side::A).units.size());
    EXPECT_EQ(card.rows.front().text, "Chaos Lord \u00b7 Warlord");
    EXPECT_EQ(card.rows[1].text, "Legionaries \u00d710");
    const int units = std::accumulate(card.rows.begin(), card.rows.end(), 0,
                                      [](int sum, const ArmyCardRow& r) { return sum + r.points; });
    EXPECT_EQ(units, card.points);  // no enhancement in the stock list
}

TEST(D190_StartScreen, TheCardsSayWhoPlaysEachSide) {
    ArmyBuilder b = rosters();
    b.set_play_mode(GameMode::VsBot);
    EXPECT_EQ(army_card(b, Side::A, Side::B).owner, "BOT \u00b7 SIDE A");
    EXPECT_EQ(army_card(b, Side::B, Side::B).owner, "YOU \u00b7 SIDE B");
    b.set_play_mode(GameMode::Hotseat);
    EXPECT_EQ(army_card(b, Side::B, Side::A).owner, "PLAYER 2 \u00b7 SIDE B");
    b.set_play_mode(GameMode::BotVsBot);
    EXPECT_EQ(army_card(b, Side::A, Side::A).owner, "BOT \u00b7 SIDE A");
}

TEST(D190_StartScreen, AListWithoutARosterShowsItsName) {
    const ArmyBuilder b(wh40k::test::repo_root());  // the stock lists without their rosters (format 1)
    const ArmyCard card = army_card(b, Side::B, Side::A);
    EXPECT_EQ(card.subtitle, b.list(Side::B).name);
    EXPECT_EQ(card.rows.size(), b.list(Side::B).units.size());
}

TEST(D190_StartScreen, TheObjectiveMissionsLinesAndMap) {
    ArmyBuilder b = rosters();
    b.set_first_turn(Side::B);
    b.set_deployment(core::DeploymentMode::Hand);
    const auto map = mission_map(b);
    ASSERT_TRUE(map.has_value());
    EXPECT_TRUE(map->units.empty());
    EXPECT_FALSE(map->terrain.empty());
    const auto lines = mission_lines(b, &*map);
    EXPECT_EQ(line(lines, "Set-up"), "By hand");
    EXPECT_EQ(line(lines, "First turn"), "Side B");
    EXPECT_EQ(line(lines, "Roles"), "(none)");
}

TEST(D190_StartScreen, TheMissionPacksLinesAndMap) {
    ArmyBuilder b = rosters();
    ASSERT_EQ(b.use_mission_pack(), std::nullopt);
    ASSERT_EQ(b.set_pack_layout(1), std::nullopt);
    const auto map = mission_map(b);
    ASSERT_TRUE(map.has_value());
    ASSERT_TRUE(map->deployment_map.has_value());
    ASSERT_TRUE(map->mission.has_value());
    EXPECT_FALSE(map->mission->objectives.empty());
    const auto lines = mission_lines(b, &*map);
    EXPECT_EQ(line(lines, "Pairing"), "Take and Hold vs Take and Hold");
    EXPECT_EQ(line(lines, "Deployment"), map->deployment_map->name);
    EXPECT_EQ(line(lines, "Layout"), "2 of 3");
    EXPECT_EQ(line(lines, "Roles"), "Decided by a roll-off");
}

TEST(D190_StartScreen, ASavedGameInAFewWords) {
    const auto legacy = wh40k::test::repo_root() / "tests/data/legacy";
    EXPECT_EQ(save_summary(legacy / "m95_save_at_shoot_step_format3.json"), "Round 1 \u00b7 hotseat");  // no players block
    nlohmann::json save = core::read_json_file(legacy / "m95_save_at_shoot_step_format3.json");
    const auto path = std::filesystem::temp_directory_path() / "vibehammer_d190_save_summary.json";
    const auto summary = [&] {
        std::ofstream(path) << save;
        return save_summary(path);
    };
    save["players"] = {{"A", "human"}, {"B", "bot"}};
    EXPECT_EQ(summary(), "Round 1 \u00b7 vs bot");
    save["state"]["flow"]["stage"] = "Deploy";
    EXPECT_EQ(summary(), "Deployment \u00b7 vs bot");
    save["players"]["A"] = "bot";
    save["state"]["flow"]["stage"] = "GameOver";
    EXPECT_EQ(summary(), "Finished \u00b7 bot vs bot");
    std::filesystem::remove(path);
    EXPECT_EQ(save_summary(legacy / "no_such_file.json"), "");
    EXPECT_EQ(save_summary(wh40k::test::repo_root() / "data/factions.json"), "");  // JSON, but no save
}

// ---- Part 35: the recheck of the start screen ----

TEST(D190_StartScreen, ARandomArmyOfAFactionWithoutAListCanBePlayed) {
    ArmyBuilder b = rosters();
    ASSERT_EQ(b.use_mission_pack(), std::nullopt);
    ASSERT_EQ(b.set_faction(Side::A, "imperium_adepta_sororitas"), std::nullopt);
    EXPECT_TRUE(b.list(Side::A).units.empty());
    EXPECT_TRUE(b.start_problem().has_value());
    ASSERT_EQ(b.random_list(Side::A, 1), std::nullopt);
    EXPECT_FALSE(b.list(Side::A).units.empty());
    EXPECT_EQ(b.list(Side::A).battle_size, b.battle_size());
    EXPECT_TRUE(b.edited(Side::A));
    EXPECT_EQ(b.start_problem(), std::nullopt);
    // The pack follows the drawn roster's disposition (the Companion's step 1).
    ASSERT_TRUE(b.list(Side::A).roster.has_value());
    EXPECT_EQ(b.mission_pack()->dispositions[0], b.list(Side::A).roster->disposition);
    // Another seed, another army.
    const core::ArmyList first = b.list(Side::A);
    ASSERT_EQ(b.random_list(Side::A, 2), std::nullopt);
    EXPECT_NE(b.list(Side::A).units, first.units);
}

TEST(D190_StartScreen, AnArmyKeptFromTheLastStartSurvivesAnotherBattleSize) {
    ArmyBuilder b = rosters();
    ASSERT_EQ(b.set_faction(Side::A, "imperium_adepta_sororitas"), std::nullopt);
    ASSERT_EQ(b.random_list(Side::A, 1), std::nullopt);
    const std::vector<core::ArmyUnit> units = b.list(Side::A).units;
    // The next start of the game: the army comes from the settings, of a faction that has no stock list.
    ArmyBuilder next = rosters();
    next.apply(b.settings());
    ASSERT_EQ(next.list(Side::A).units, units);
    next.set_battle_size(core::BattleSize::StrikeForce);
    EXPECT_EQ(next.list(Side::A).units, units);
    EXPECT_EQ(next.list(Side::A).battle_size, core::BattleSize::StrikeForce);
}

TEST(D190_StartScreen, ARandomArmyThatFitsNoIncursionSaysSo) {
    ArmyBuilder b = rosters();
    ASSERT_EQ(b.set_faction(Side::A, "imperium_adeptus_titanicus"), std::nullopt);
    const auto refused = b.random_list(Side::A, 1);
    ASSERT_TRUE(refused.has_value());
    EXPECT_EQ(problem_line(*refused).rfind("No datasheet that may be the Warlord of ", 0), 0u) << *refused;
    EXPECT_NE(refused->find("fits a Incursion army's 1000 points"), std::string::npos) << *refused;
    EXPECT_TRUE(b.list(Side::A).units.empty());
    b.set_battle_size(core::BattleSize::StrikeForce);
    EXPECT_EQ(b.random_list(Side::A, 1), std::nullopt);
}

TEST(D190_StartScreen, ListsOfOneNameAreToldApartBySizeAndPoints) {
    ArmyBuilder b = rosters();
    std::vector<std::string> names;
    std::vector<std::string> notes;
    for (const ArmyFile& f : b.army_files(Side::B)) {
        if (!f.stock) continue;
        names.push_back(f.name);
        notes.push_back(b.file_note(f));
    }
    ASSERT_EQ(notes.size(), 3u);
    EXPECT_EQ(notes[0].rfind("Incursion \u00b7 ", 0), 0u) << notes[0];
    EXPECT_EQ(notes[1].rfind("Incursion \u00b7 ", 0), 0u) << notes[1];
    EXPECT_EQ(notes[2].rfind("Strike Force \u00b7 ", 0), 0u) << notes[2];
    // D-297: the matched pair's list has a name of its own beside the other Incursion list.
    EXPECT_EQ(names, (std::vector<std::string>{"Tyranids", "Tyranids (matched)", "Tyranids"}));
}

TEST(D190_StartScreen, LoadingAListOfAnotherSizeSaysWhatElseChanged) {
    ArmyBuilder b = rosters();
    b.set_battle_size(core::BattleSize::StrikeForce);
    core::ArmyList other = b.list(Side::A);
    const std::filesystem::path incursion = wh40k::test::repo_root() / "data/armies/tyranids_incursion.json";
    ASSERT_EQ(b.load(Side::B, incursion), std::nullopt);
    EXPECT_EQ(size_change_note(b, core::BattleSize::StrikeForce, Side::B, other),
              "Now an Incursion battle (1000 points). Chaos Space Marines changed to their Incursion list.");
    EXPECT_EQ(size_change_note(b, core::BattleSize::Incursion, Side::B, other), "");  // no change of size
    // A list the player edited is kept.
    b.set_battle_size(core::BattleSize::StrikeForce);
    ASSERT_EQ(b.rename(Side::A, "Mine"), std::nullopt);
    other = b.list(Side::A);
    ASSERT_EQ(b.load(Side::B, incursion), std::nullopt);
    EXPECT_EQ(size_change_note(b, core::BattleSize::StrikeForce, Side::B, other),
              "Now an Incursion battle (1000 points). Chaos Space Marines kept their list.");
}

TEST(D190_StartScreen, AReplayIsNamedByItsArmiesAndWhereItEnds) {
    const std::filesystem::path root = wh40k::test::repo_root();
    const ReplayCard a = replay_card(root, "tests/replays/m59_rosters_fixture_round1.json");
    EXPECT_EQ(a.title, "Chaos Space Marines vs Tyranids");
    EXPECT_EQ(a.state, "Round 2");
    EXPECT_EQ(a.topic, "Rosters fixture round1");
    EXPECT_FALSE(a.about.empty());
    // From a scenario's file, finished.
    const ReplayCard c = replay_card(root, "tests/replays/m89_cover_bot_game.json");
    EXPECT_EQ(c.title, "Chaos Space Marines vs Tyranids");
    EXPECT_EQ(c.state, "Finished, Tyranids won");
    EXPECT_EQ(c.topic, "Cover bot game");
    EXPECT_EQ(replay_card(root, "tests/replays/m7_movement.json").state, "Finished, a draw");
    EXPECT_EQ(replay_card(root, "tests/replays/m126_mission_pack.json").state, "Deployment");
    // No replay: the file's name.
    const ReplayCard none = replay_card(root, "replays/my_game.json");
    EXPECT_EQ(none.title, "my_game");
    EXPECT_EQ(none.topic, "My game");
    EXPECT_EQ(none.state, "");
}

TEST(D190_StartScreen, AStartProblemIsShownWithoutItsDecision) {
    EXPECT_EQ(problem_line("Side A: The list has no units (D-079)"), "Side A: The list has no units");
    EXPECT_EQ(problem_line("25.03: too many points"), "Too many points");
    EXPECT_EQ(problem_line("Side A: Too many units (25.04 (D-141))"), "Side A: Too many units");  // a rule and its decision
    EXPECT_EQ(problem_line("25.04 (D-168): no Mark of Chaos"), "No Mark of Chaos");
    EXPECT_EQ(problem_line(""), "");
    EXPECT_EQ(problem_line("(D-079)"), "(D-079)");
    EXPECT_EQ(problem_line("Side A: Legionaries (10 models)"), "Side A: Legionaries (10 models)");
    EXPECT_EQ(problem_line("Side A: Legionaries (10)"), "Side A: Legionaries (10)");
    // Part 36: nor a number inside its brackets.
    EXPECT_EQ(problem_line("D-143: selected twice (25.04: each once); kept once"), "Selected twice (each once); kept once");
    EXPECT_EQ(problem_line("25.04 (D-146): on the other units (D-139); not checked"), "On the other units; not checked");
    EXPECT_EQ(problem_line("(D-139) a (D-140) b"), "(D-139) a b");
}

TEST(D190_StartScreen, TheFirstBattlesFlagIsKept) {
    AppSettings s;
    EXPECT_FALSE(settings_from_json(settings_to_json(s)).first_battle_set);
    EXPECT_FALSE(settings_to_json(s).contains("first_battle_set"));  // an older file saves unchanged
    s.first_battle_set = true;
    EXPECT_EQ(settings_from_json(settings_to_json(s)), s);
}

// ==== Part 41: only a force disposition the army can take (Joe's playtest) ====

namespace {

std::optional<std::string> option_refusal(const ArmyBuilder& b, Side side, core::ForceDisposition d) {
    for (const DispositionOptionView& o : b.disposition_options(side)) {
        if (o.disposition == d) return o.refusal;
    }
    return "(not listed)";
}

core::ForceDisposition pack_disposition(const ArmyBuilder& b, Side side) {
    return b.mission_pack()->dispositions[core::side_index(side)];
}

}  // namespace

TEST(D190_Dispositions, TheOnesTheArmyCantTakeSayWhy) {
    ArmyBuilder b = rosters();
    ASSERT_EQ(b.use_mission_pack(), std::nullopt);
    ASSERT_EQ(b.set_detachment(Side::A, "Veterans of the Long War", false), std::nullopt);
    EXPECT_EQ(option_refusal(b, Side::A, core::ForceDisposition::TakeAndHold), "needs a detachment");
    ASSERT_EQ(b.set_detachment(Side::A, "Renegade Warband", true), std::nullopt);  // Priority Assets only
    EXPECT_EQ(b.disposition_options(Side::A).size(), core::kForceDispositions.size());
    EXPECT_EQ(option_refusal(b, Side::A, core::ForceDisposition::PriorityAssets), std::nullopt);
    EXPECT_EQ(option_refusal(b, Side::A, core::ForceDisposition::PurgeTheFoe), "needs a different detachment");
    // The pack moved with the detachment, so the battle isn't refused for it.
    EXPECT_EQ(pack_disposition(b, Side::A), core::ForceDisposition::PriorityAssets);
    EXPECT_EQ(b.list(Side::A).roster->disposition, core::ForceDisposition::PriorityAssets);
    // One it can't take is said once, in plain words.
    ASSERT_EQ(b.set_disposition(Side::A, core::ForceDisposition::PurgeTheFoe), std::nullopt);
    int said = 0;
    for (const BuilderProblem& p : b.problems(Side::A)) {
        if (p.text.find("Purge the Foe") == std::string::npos) continue;
        ++said;
        EXPECT_EQ(problem_line(p.text), "Purge the Foe needs a different detachment: this army's force disposition can be "
                                        "Priority Assets");
    }
    EXPECT_EQ(said, 1);
    // A list without a roster can take any (D-141).
    const ArmyBuilder plain(wh40k::test::repo_root());
    for (const DispositionOptionView& o : plain.disposition_options(Side::A)) EXPECT_EQ(o.refusal, std::nullopt);
}

TEST(D190_Dispositions, ARefusedChoiceMovesWhenTheArmyChanges) {
    // Kept by the settings: a pack disposition the army can't take, as the start screen let one pick.
    ArmyBuilder b = rosters();
    ASSERT_EQ(b.use_mission_pack(), std::nullopt);
    ASSERT_EQ(b.set_detachment(Side::A, "Veterans of the Long War", false), std::nullopt);
    ASSERT_EQ(b.set_detachment(Side::A, "Renegade Warband", true), std::nullopt);
    ASSERT_EQ(b.set_disposition(Side::A, core::ForceDisposition::PurgeTheFoe), std::nullopt);
    ArmyBuilder again = rosters();
    again.apply(b.settings());
    EXPECT_EQ(pack_disposition(again, Side::A), core::ForceDisposition::PriorityAssets);
    EXPECT_EQ(again.list(Side::A).roster->disposition, core::ForceDisposition::PriorityAssets);
    // Back to the stock army: the stock roster's own.
    again.reset_to_stock(Side::A);
    EXPECT_EQ(pack_disposition(again, Side::A), core::ForceDisposition::TakeAndHold);
    // The stock Tyranids can take Priority Assets, and keep it at the other battle size.
    ASSERT_EQ(again.set_disposition(Side::B, core::ForceDisposition::PriorityAssets), std::nullopt);
    again.set_battle_size(core::BattleSize::StrikeForce);
    EXPECT_EQ(pack_disposition(again, Side::B), core::ForceDisposition::PriorityAssets);
    EXPECT_EQ(again.list(Side::B).roster->disposition, core::ForceDisposition::PriorityAssets);
    // One they can't take (kept from before) moves to the stock roster's.
    ASSERT_EQ(again.set_disposition(Side::B, core::ForceDisposition::Disruption), std::nullopt);
    again.set_battle_size(core::BattleSize::Incursion);
    EXPECT_EQ(pack_disposition(again, Side::B), core::ForceDisposition::TakeAndHold);
    // The sides swapping armies swap their dispositions too.
    ASSERT_EQ(again.set_disposition(Side::B, core::ForceDisposition::PriorityAssets), std::nullopt);
    ASSERT_EQ(again.set_faction(Side::A, "tyranids"), std::nullopt);
    EXPECT_EQ(pack_disposition(again, Side::A), core::ForceDisposition::PriorityAssets);
    EXPECT_EQ(pack_disposition(again, Side::B), core::ForceDisposition::TakeAndHold);
    EXPECT_TRUE(again.can_start());
}

TEST(D190_Dispositions, APickOnAPlayersOwnListIsNotSaved) {
    ArmyBuilder b = rosters();
    ASSERT_EQ(b.use_mission_pack(), std::nullopt);
    const std::filesystem::path file = std::filesystem::temp_directory_path() / "vibehammer_d190_disposition.json";
    ASSERT_EQ(b.save(Side::B, file), std::nullopt);
    ASSERT_EQ(b.load(Side::B, file), std::nullopt);
    EXPECT_FALSE(b.edited(Side::B));
    // The stock Tyranids can take Priority Assets: the file still says Take and Hold.
    ASSERT_EQ(b.set_disposition(Side::B, core::ForceDisposition::PriorityAssets), std::nullopt);
    EXPECT_TRUE(b.edited(Side::B));
    std::filesystem::remove(file);
    // The stock list stays the stock list.
    b.reset_to_stock(Side::B);
    ASSERT_EQ(b.set_disposition(Side::B, core::ForceDisposition::PriorityAssets), std::nullopt);
    EXPECT_FALSE(b.edited(Side::B));
}
