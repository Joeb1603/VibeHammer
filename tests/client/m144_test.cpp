// M144 (D-146): the army builder under Towering Example (a Titanicus roster: no detachment, a Titan Warlord without
// CHARACTER, Take and Hold) and the "legality unverified" notes (never problems: Start stays enabled).

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "army_builder.hpp"
#include "core/data/army_list.hpp"
#include "core/data/faction_index.hpp"
#include "core/data/random_roster.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::client;
using wh40k::test::repo_root;
namespace fs = std::filesystem;

namespace {

std::string problems_text(const ArmyBuilder& b, Side side) {
    std::string out;
    for (const BuilderProblem& p : b.problems(side)) out += (p.unit ? std::to_string(*p.unit) + ": " : "") + p.text + "\n";
    return out;
}

}  // namespace

TEST(M144_Builder, ATitanicusRosterWithAWarhoundWarlord) {
    ArmyBuilder b(repo_root());
    b.set_battle_size(BattleSize::StrikeForce);
    ASSERT_EQ(b.set_faction(Side::A, "imperium_adeptus_titanicus"), std::nullopt);
    RosterView r = b.roster_view(Side::A);
    EXPECT_EQ(r.army_faction, "Adeptus Titanicus");
    EXPECT_EQ(r.muster_rule, "Towering Example");
    EXPECT_TRUE(r.detachments.empty());
    EXPECT_EQ(r.dispositions_given, std::vector<ForceDisposition>{ForceDisposition::TakeAndHold});
    const std::vector<AddUnitView> add = b.add_list(Side::A, AddUnitFilter{"Warhound", "", false});
    const auto warhound = std::find_if(add.begin(), add.end(), [](const AddUnitView& v) { return v.name == "Warhound Titan"; });
    ASSERT_NE(warhound, add.end());
    ASSERT_EQ(b.add_unit(Side::A, warhound->unit_file), std::nullopt);
    // The Warlord control offers the Titan (no CHARACTER keyword), with no refusal.
    const std::vector<WarlordOptionView> w = b.warlord_options(Side::A);
    const auto titan = std::find_if(w.begin(), w.end(), [](const WarlordOptionView& o) { return o.unit == 0u; });
    ASSERT_NE(titan, w.end());
    EXPECT_FALSE(titan->refusal.has_value()) << *titan->refusal;
    ASSERT_EQ(b.set_warlord(Side::A, titan->unit, titan->model), std::nullopt);
    ASSERT_EQ(b.set_roster_disposition(Side::A, ForceDisposition::TakeAndHold), std::nullopt);
    EXPECT_TRUE(b.problems(Side::A).empty()) << problems_text(b, Side::A);
    EXPECT_TRUE(b.unverified(Side::A).empty());
    // The Titan has no enhancement to take: no detachment gives one.
    EXPECT_EQ(b.enhancement_options(Side::A, 0).size(), 1u);
    EXPECT_TRUE(b.can_start()) << b.start_problem().value_or("") << problems_text(b, Side::B);
}

TEST(M144_Builder, AnUnknownLimitsUnitIsANoteAndStartStaysEnabled) {
    // A legal Space Marines roster at Strike Force with Inquisitor Greyfax (an Assigned Agents ally, D-146 section 5).
    const fs::path root = repo_root();
    const DatasheetResolver resolve = caching_datasheet_resolver(root);
    const std::vector<FactionIndexEntry> index = faction_index(root, load_factions(root));
    const auto entry = std::find_if(index.begin(), index.end(),
                                    [](const FactionIndexEntry& e) { return e.id == "imperium_space_marines"; });
    ASSERT_NE(entry, index.end());
    const Faction marines = catalogue_faction(root, *entry);
    // The first seed from 2 whose roster stays legal with Greyfax added (seed 2's did until M201's datasheets changed
    // the pool: it drew two Assigned Agents characters already, and a third is over the limit).
    const std::string greyfax = "data/units/imperium_agents_of_the_imperium/inquisitor_greyfax.json";
    const std::optional<ArmyUnit> agent_unit = default_unit(resolve(greyfax), greyfax);
    ASSERT_TRUE(agent_unit.has_value());
    ArmyList l;
    bool legal = false;
    for (std::uint64_t seed = 2; seed < 200 && !legal; ++seed) {
        l = random_roster_army(marines, resolve, seed, BattleSize::StrikeForce);
        l.units.push_back(*agent_unit);
        legal = army_problems(l, marines, resolve).empty();
    }
    ASSERT_TRUE(legal) << "no seed from 2 to 199 gives a legal roster with Greyfax";
    const fs::path dir = fs::temp_directory_path() / "vibehammer_m144_builder";
    fs::create_directories(dir);
    save_army(l, dir / "marines.json");

    ArmyBuilder b(root);
    b.set_battle_size(BattleSize::StrikeForce);
    ASSERT_EQ(b.load(Side::A, dir / "marines.json"), std::nullopt);
    // M152 (D-154): the limit is read from BSData's conditions now, so it is checked (the list keeps within it) and
    // there is no note; a limit still unknown would be one (core's D146_Unverified keeps the note's form).
    const std::vector<BuilderProblem> notes = b.unverified(Side::A);
    const auto agent = std::find_if(notes.begin(), notes.end(), [](const BuilderProblem& p) {
        return p.text.find("'Assigned Agents - Character'") != std::string::npos;
    });
    EXPECT_EQ(agent, notes.end());
    EXPECT_TRUE(b.problems(Side::A).empty()) << problems_text(b, Side::A);
    EXPECT_TRUE(b.can_start()) << b.start_problem().value_or("");
    fs::remove_all(dir);
}
