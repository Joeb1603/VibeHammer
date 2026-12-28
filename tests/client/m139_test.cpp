// M139 (D-141): the builder with a format-2 roster. It keeps a roster loaded from a file as it is (M140 edits it): the
// Warlord follows its unit, a duplicated unit's enhancement isn't copied, the points include enhancements (D-076) and
// the problems are 25's, the Companion's step 1 in a mission-pack battle among them. Its starting lists are the stock
// lists' units without their rosters (D-141 section 5).

#include <gtest/gtest.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <vector>

#include "army_builder.hpp"
#include "core/data/army_list.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::client;
using wh40k::test::repo_root;

namespace {

bool any_problem(const ArmyBuilder& b, Side side, const std::string& part) {
    const std::vector<BuilderProblem> p = b.problems(side);
    return std::any_of(p.begin(), p.end(), [&](const BuilderProblem& q) { return q.text.find(part) != std::string::npos; });
}

// The stock Incursion list of the Chaos Space Marines with Eye of Abaddon (15 points) on its Chaos Lord, the Warlord's
// unit (1), written to a file of its own.
std::filesystem::path roster_file() {
    ArmyList l = load_army(repo_root() / "data/armies/chaos_space_marines_incursion.json");
    l.units[1].enhancement = ArmyEnhancement{"Eye of Abaddon", std::nullopt, "Chaos Lord"};
    const std::filesystem::path file = std::filesystem::temp_directory_path() / "vibehammer_m139_roster.json";
    std::ofstream(file, std::ios::binary | std::ios::trunc) << army_file_text(l);
    return file;
}

}  // namespace

TEST(M139_Builder, TheStartingListsHaveNoRoster) {
    const ArmyBuilder b(repo_root());
    EXPECT_FALSE(b.list(Side::A).roster.has_value());
    EXPECT_FALSE(b.list(Side::B).roster.has_value());
    EXPECT_TRUE(b.problems(Side::A).empty());
}

TEST(M139_Builder, ALoadedRosterKeepsItsWarlordAndEnhancementsThroughEdits) {
    ArmyBuilder b(repo_root());
    const std::filesystem::path file = roster_file();
    ASSERT_EQ(b.load(Side::A, file), std::nullopt);
    std::filesystem::remove(file);
    ASSERT_TRUE(b.list(Side::A).roster.has_value());
    EXPECT_TRUE(b.problems(Side::A).empty());
    EXPECT_EQ(b.points(Side::A), 960 + 15);  // 25.04: the enhancement's points (D-076)
    EXPECT_EQ(b.unit_points(Side::A, 1), 95 + 15);
    // A duplicated Chaos Lord has no enhancement (25.04: no duplicates); the Warlord stays on unit 1.
    ASSERT_EQ(b.duplicate_unit(Side::A, 1), std::nullopt);
    EXPECT_FALSE(b.list(Side::A).units[2].enhancement.has_value());
    EXPECT_EQ(b.list(Side::A).roster->warlord->unit, 1u);
    // A unit before it removed: the Warlord follows its unit.
    ASSERT_EQ(b.remove_unit(Side::A, 0), std::nullopt);
    ASSERT_TRUE(b.list(Side::A).roster->warlord.has_value());
    EXPECT_EQ(b.list(Side::A).roster->warlord->unit, 0u);
    EXPECT_EQ(b.list(Side::A).units[0].enhancement->name, "Eye of Abaddon");
    // A unit after it duplicated: the Warlord stays.
    ASSERT_EQ(b.duplicate_unit(Side::A, 2), std::nullopt);
    EXPECT_EQ(b.list(Side::A).roster->warlord->unit, 0u);
    // The Warlord's unit removed: the roster names no Warlord (25.04).
    ASSERT_EQ(b.remove_unit(Side::A, 0), std::nullopt);
    EXPECT_FALSE(b.list(Side::A).roster->warlord.has_value());
    EXPECT_TRUE(any_problem(b, Side::A, "25.04: the roster names no Warlord"));
}

TEST(M139_Builder, AMissionPackBattlesDispositionIsTheRosters) {
    ArmyBuilder b(repo_root());
    ASSERT_EQ(b.use_mission_pack(), std::nullopt);
    ASSERT_EQ(b.load(Side::A, "data/armies/chaos_space_marines_incursion.json"), std::nullopt);
    EXPECT_TRUE(b.problems(Side::A).empty());  // Take and Hold, as recorded
    // D-185: picking the pack's disposition records it in the roster, so the two never disagree; a roster file with
    // another disposition still has D-141's problem (core's check, tests/m139_muster_test.cpp).
    ASSERT_EQ(b.set_disposition(Side::A, ForceDisposition::Disruption), std::nullopt);
    EXPECT_EQ(b.list(Side::A).roster->disposition, ForceDisposition::Disruption);
    EXPECT_FALSE(any_problem(b, Side::A, "D-141: the roster's force disposition is Take and Hold, not Disruption"));
    // The starting list (no roster) keeps a free disposition.
    ASSERT_FALSE(b.list(Side::B).roster.has_value());
    ASSERT_EQ(b.set_disposition(Side::B, ForceDisposition::Reconnaissance), std::nullopt);
    EXPECT_TRUE(b.problems(Side::B).empty());
}
