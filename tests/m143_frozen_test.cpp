// M143 (D-145): a data swap (tools/fetch_bsdata.py --swap) keeps what older files name at the old pin through frozen
// copies, data/frozen/<commit>/units/... and .../catalogues/..., and rewrites the older files to name them. Core reads a
// frozen copy as the datasheet or catalogue it was copied from wherever a path is an identity (unfrozen_path): the
// faction index keeps data/factions.json's ids on the live catalogues (D-142), and a roster's units are offered by and
// the Warlord rules read from the catalogue by that identity (25.04); loading reads the frozen file itself.
// tools/test_fetch_bsdata.py (D145_Swap, D145_SwapStates) tests the swap.

#include <gtest/gtest.h>

#include <algorithm>
#include <string>
#include <vector>

#include "core/data/army_list.hpp"
#include "core/data/catalogue.hpp"
#include "core/data/faction_index.hpp"
#include "core/data/unit_files.hpp"
#include "support/army_fixtures.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using wh40k::test::army_resolver;
using wh40k::test::factions;
using wh40k::test::repo_root;

namespace {

constexpr const char* kPin = "0f9035541630";

std::string frozen(const std::string& path) { return "data/frozen/" + std::string(kPin) + "/" + path.substr(5); }

// A resolver that reads a frozen path's datasheet from the file it names once unfrozen (the copy is that file, D-145).
DatasheetResolver frozen_resolver() {
    return [](const std::string& unit_file) { return army_resolver()(unfrozen_path(unit_file)); };
}

}  // namespace

TEST(D145_Frozen, UnfrozenPathReadsAFrozenCopyAsTheFileItWasCopiedFrom) {
    EXPECT_EQ(unfrozen_path("data/frozen/0f9035541630/units/tyranids/termagants.json"),
              "data/units/tyranids/termagants.json");
    EXPECT_EQ(unfrozen_path("data/frozen/0f9035541630/catalogues/tyranids.json"), "data/catalogues/tyranids.json");
    // Any other path is unchanged: a live one, an old flat one, a malformed frozen one.
    EXPECT_EQ(unfrozen_path("data/units/tyranids/termagants.json"), "data/units/tyranids/termagants.json");
    EXPECT_EQ(unfrozen_path("data/units/termagants.json"), "data/units/termagants.json");
    EXPECT_EQ(unfrozen_path("data/frozen/0f9035541630"), "data/frozen/0f9035541630");
    EXPECT_EQ(unfrozen_path("data/frozen/0f9035541630/"), "data/frozen/0f9035541630/");
    EXPECT_EQ(unfrozen_path("data/frozen//units/x.json"), "data/frozen//units/x.json");
    EXPECT_EQ(unfrozen_path(""), "");
}

TEST(D145_Frozen, TheFactionIndexKeepsTheLegacyIdsWhenTheirCataloguesAreFrozen) {
    // After a swap data/factions.json names frozen copies; the live catalogues keep its ids (D-142), as before it.
    std::vector<Faction> legacy = factions();
    const std::vector<FactionIndexEntry> before = faction_index(repo_root(), legacy);
    for (Faction& f : legacy) f.catalogue = frozen(f.catalogue);
    const std::vector<FactionIndexEntry> after = faction_index(repo_root(), legacy);
    EXPECT_EQ(after, before);
    const FactionIndexEntry* csm = find_index_entry(after, "chaos_space_marines");
    ASSERT_NE(csm, nullptr);
    EXPECT_EQ(csm->catalogue, "data/catalogues/chaos_chaos_space_marines.json");
    ASSERT_NE(find_index_entry(after, "tyranids"), nullptr);
    EXPECT_EQ(find_index_entry(after, "chaos_chaos_space_marines"), nullptr);
}

TEST(D145_Frozen, AnOlderRosterNamingFrozenCopiesIsCheckedAsBefore) {
    // 25.04: a frozen copy is offered by the catalogue as the datasheet it was copied from, and its Warlord rule is
    // that datasheet's: an older format-2 list whose paths were rewritten has the problems it had (none).
    for (const Faction& f : factions()) {
        ArmyList list = load_army(repo_root() / f.strike_force_army);
        ASSERT_TRUE(list.roster.has_value());
        ASSERT_TRUE(army_problems(list, f, army_resolver()).empty());
        for (ArmyUnit& u : list.units) u.unit_file = frozen(u.unit_file);
        EXPECT_TRUE(army_problems(list, f, frozen_resolver()).empty()) << f.id;
        for (const ArmyUnit& u : list.units) {
            EXPECT_EQ(warlord_rule(*f.loaded.data, u.unit_file), warlord_rule(*f.loaded.data, unfrozen_path(u.unit_file)));
        }
    }
}

TEST(D145_Frozen, AFrozenPathIsNotADifferentDatasheet) {
    // A path of another datasheet, frozen or not, is still refused (25.04: not offered).
    const Faction& f = wh40k::test::tyranids();
    ArmyList list = load_army(repo_root() / f.strike_force_army);
    list.units.front().unit_file = frozen("data/units/orks/gorkanaut.json");
    const std::vector<ArmyProblem> problems = army_problems(list, f, frozen_resolver());
    const bool not_offered = std::any_of(problems.begin(), problems.end(), [](const ArmyProblem& p) {
        return p.unit == 0u && p.reason.starts_with("25.04") && p.reason.find("is not a datasheet") != std::string::npos;
    });
    EXPECT_TRUE(not_offered);
}
