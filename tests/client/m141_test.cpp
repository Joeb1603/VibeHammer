// M141 (D-143): the army builder's Import of a roster exported by New Recruit or BattleScribe (and load() of one), the
// client's --army-a with an export, and the arena's reader (roster_file.hpp): the export's faction found by its catalogue
// id (data/factions.json's two by their ids, any other catalogue a faction as M140's), the list a format-2 list checked
// by core as a hand-built one, the entries not matched reported. The fixtures are tests/data/rosters/ (synthetic rosters
// built from our catalogues: no real export was in docs/datasheets/).

#include <gtest/gtest.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "army_builder.hpp"
#include "core/data/army_list.hpp"
#include "core/data/load_error.hpp"
#include "core/data/roster_import.hpp"
#include "launch_options.hpp"
#include "roster_file.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::client;
using wh40k::test::repo_root;
namespace fs = std::filesystem;

namespace {

const std::string kLegal = "tests/data/rosters/m141_legal_strike_force.rosz";
const std::string kOrks = "tests/data/rosters/m141_orks_incursion.rosz";

std::string problems_text(const ArmyBuilder& b, Side side) {
    std::string out;
    for (const BuilderProblem& p : b.problems(side)) out += p.text + "\n";
    return out;
}

fs::path temp_file(const std::string& name, const std::string& text) {
    const fs::path p = fs::temp_directory_path() / name;
    std::ofstream(p, std::ios::binary) << text;
    return p;
}

}  // namespace

TEST(M141_Builder, ImportsALegalStrikeForceRosterIntoASide) {
    ArmyBuilder b(repo_root());
    ASSERT_EQ(b.import_roster(Side::A, kLegal), std::nullopt);
    const ArmyList& l = b.list(Side::A);
    EXPECT_EQ(l.faction, "chaos_space_marines");
    ASSERT_TRUE(l.roster.has_value());
    EXPECT_EQ(l.roster->detachments, (std::vector<std::string>{"Veterans of the Long War", "Cabal of Chaos"}));
    EXPECT_EQ(b.battle_size(), BattleSize::StrikeForce);  // 25.03: the export's, both lists
    EXPECT_EQ(b.list(Side::B).battle_size, BattleSize::StrikeForce);
    EXPECT_TRUE(b.problems(Side::A).empty()) << problems_text(b, Side::A);
    EXPECT_EQ(b.points(Side::A), 2000);
    ASSERT_TRUE(b.import_report(Side::A).has_value());
    EXPECT_TRUE(b.import_report(Side::A)->unmatched.empty());
    EXPECT_EQ(b.import_report(Side::A)->format, RosterFormat::Rosz);
    EXPECT_EQ(b.import_report(Side::A)->export_points, 2000);
    EXPECT_EQ(b.source(Side::A), kLegal);
    EXPECT_TRUE(b.edited(Side::A));  // not saved as an army file yet
    EXPECT_TRUE(b.can_start()) << b.start_problem().value_or("");
    // Saved, it is a format-2 army file that loads back to the same list (and the report goes with a load).
    const fs::path saved = fs::temp_directory_path() / "vibehammer_m141_import.json";
    ASSERT_EQ(b.save(Side::A, saved), std::nullopt);
    ArmyBuilder c(repo_root());
    c.set_battle_size(BattleSize::StrikeForce);
    ASSERT_EQ(c.load(Side::A, saved), std::nullopt);
    EXPECT_EQ(c.list(Side::A), l);
    EXPECT_FALSE(c.import_report(Side::A).has_value());
    fs::remove(saved);
}

TEST(M141_Builder, AnyFactionCatalogueAndLoadOfAnExport) {
    ArmyBuilder b(repo_root());
    // load() of an export imports it: an Orks roster (a faction catalogue beside data/factions.json's two), Incursion.
    ASSERT_EQ(b.load(Side::B, kOrks), std::nullopt);
    EXPECT_EQ(b.list(Side::B).faction, "orks");
    EXPECT_EQ(b.faction(Side::B).name, "Orks");
    EXPECT_EQ(b.battle_size(), BattleSize::Incursion);
    ASSERT_TRUE(b.list(Side::B).units.front().enhancement.has_value());
    EXPECT_EQ(b.list(Side::B).units.front().enhancement->name, "Da Boss Is Watchin'");
    EXPECT_TRUE(b.problems(Side::B).empty()) << problems_text(b, Side::B);
    EXPECT_TRUE(b.import_report(Side::B)->unmatched.empty());
    EXPECT_TRUE(b.can_start()) << b.start_problem().value_or("");
    // Reset to the faction's start drops the report.
    b.reset_to_stock(Side::B);
    EXPECT_FALSE(b.import_report(Side::B).has_value());
}

TEST(M141_Builder, MismatchesAreReportedAndRefusalsChangeNothing) {
    ArmyBuilder b(repo_root());
    ASSERT_EQ(b.import_roster(Side::A, "tests/data/rosters/m141_mismatches.ros"), std::nullopt);
    ASSERT_TRUE(b.import_report(Side::A).has_value());
    EXPECT_EQ(b.import_report(Side::A)->unmatched.size(), 10u);
    const ArmyList before_a = b.list(Side::A);
    const ArmyList before_b = b.list(Side::B);
    // D-079: no mirror match: a Chaos Space Marines roster for Side B while Side A plays them.
    const std::optional<std::string> mirror = b.import_roster(Side::B, kLegal);
    ASSERT_TRUE(mirror.has_value());
    EXPECT_NE(mirror->find("D-079"), std::string::npos) << *mirror;
    // A catalogue data/catalogues doesn't have, a file that isn't a roster, a missing file.
    const std::optional<std::string> unknown = b.import_roster(Side::B, "tests/data/rosters/m141_unknown_catalogue.ros");
    ASSERT_TRUE(unknown.has_value());
    EXPECT_NE(unknown->find("Squats"), std::string::npos) << *unknown;
    const fs::path junk = temp_file("vibehammer_m141_junk.ros", "<roster><forces></roster>");
    EXPECT_TRUE(b.import_roster(Side::B, junk).has_value());
    fs::remove(junk);
    EXPECT_TRUE(b.import_roster(Side::B, "tests/data/rosters/no_such.rosz").has_value());
    EXPECT_EQ(b.list(Side::A), before_a);
    EXPECT_EQ(b.list(Side::B), before_b);
}

TEST(M141_Builder, ArmyAFromTheCommandLineTakesAnExport) {
    ArmyBuilder b(repo_root());
    LaunchOptions o;
    o.builder = true;
    o.army_a = kOrks;
    apply_launch_armies(o, b);
    EXPECT_EQ(b.list(Side::A).faction, "orks");
    EXPECT_TRUE(b.problems(Side::A).empty()) << problems_text(b, Side::A);
    LaunchOptions bad;
    bad.builder = true;
    bad.army_a = "tests/data/rosters/m141_unknown_catalogue.ros";
    ArmyBuilder c(repo_root());
    EXPECT_THROW(apply_launch_armies(bad, c), std::invalid_argument);
}

TEST(M141_RosterFile, TheArenasReaderAddsTheExportsFaction) {
    EXPECT_TRUE(is_roster_export(repo_root() / kLegal));
    EXPECT_TRUE(is_roster_export(repo_root() / "tests/data/rosters/m141_legal_strike_force.json"));
    EXPECT_FALSE(is_roster_export(repo_root() / "data/armies/chaos_space_marines_strike_force.json"));
    std::vector<Faction> factions = load_factions(repo_root());
    const DatasheetResolver resolve = caching_datasheet_resolver(repo_root());
    const RosterImport orks = import_roster_file(repo_root() / kOrks, repo_root(), factions, resolve);
    ASSERT_EQ(factions.size(), 3u);  // data/factions.json's two, and Orks
    EXPECT_EQ(factions.back().id, "orks");
    EXPECT_TRUE(army_problems(orks.list, factions.back(), resolve).empty());
    const RosterImport csm = import_roster_file(repo_root() / kLegal, repo_root(), factions, resolve);
    EXPECT_EQ(factions.size(), 3u);  // data/factions.json's own
    EXPECT_EQ(csm.list.faction, "chaos_space_marines");
    const RosterImport m =
        import_roster_file(repo_root() / "tests/data/rosters/m141_mismatches.ros", repo_root(), factions, resolve);
    const std::vector<std::string> lines = unmatched_lines(m);
    ASSERT_EQ(lines.size(), 10u);
    EXPECT_NE(std::find(lines.begin(), lines.end(),
                        "Unknown Squad (dead-beef-0000-0001): D-143: no datasheet of Chaos - Chaos Space Marines has "
                        "this id"),
              lines.end());
    EXPECT_THROW((void)import_roster_file(repo_root() / "tests/data/rosters/m141_unknown_catalogue.ros", repo_root(),
                                          factions, resolve),
                 DataError);
}
