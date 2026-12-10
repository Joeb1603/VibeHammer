// M152 (D-154): the army builder shows the muster rules' new problems (the allies rules, BSData's caps on the army's
// units) through its existing problem lines, and Start stays disabled while one stands.

#include <gtest/gtest.h>

#include <algorithm>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "army_builder.hpp"
#include "core/data/army_list.hpp"
#include "core/data/catalogue.hpp"
#include "core/data/faction_index.hpp"
#include "core/data/scenario_loader.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::client;
using wh40k::test::repo_root;
namespace fs = std::filesystem;

TEST(M152_Builder, TwoFreebladeKnightsAreProblemLinesAndStartIsDisabled) {
    const fs::path root = repo_root();
    const DatasheetResolver resolve = caching_datasheet_resolver(root);
    const std::vector<FactionIndexEntry> index = faction_index(root, load_factions(root));
    const auto entry = std::find_if(index.begin(), index.end(),
                                    [](const FactionIndexEntry& e) { return e.id == "imperium_space_marines"; });
    ASSERT_NE(entry, index.end());
    const Faction marines = catalogue_faction(root, *entry);
    const Catalogue& c = *marines.loaded.data;
    const auto unit = [&](const std::string& name) {
        const CatalogueDatasheet* d = find_offered(c, name);
        EXPECT_NE(d, nullptr) << name;
        return *default_unit(resolve(*d->path), *d->path);
    };
    ArmyList l{"M152", "imperium_space_marines", {}, BattleSize::StrikeForce, std::nullopt};
    l.units.push_back(unit("Captain in Terminator Armour"));
    l.units.push_back(unit("Knight Paladin"));
    const std::vector<std::string> dets{"Gladius Task Force"};
    l.roster = ArmyRoster{"Adeptus Astartes", dets, ForceDisposition::TakeAndHold,
                          ArmyWarlord{0, l.units[0].models.front().type}};
    const fs::path dir = fs::temp_directory_path() / "vibehammer_m152_builder";
    fs::create_directories(dir);
    save_army(l, dir / "one.json");
    l.units.push_back(unit("Knight Paladin"));
    save_army(l, dir / "two.json");

    ArmyBuilder b(root);
    b.set_battle_size(BattleSize::StrikeForce);
    ASSERT_EQ(b.load(Side::A, dir / "one.json"), std::nullopt);
    const auto d154 = [&] {
        std::vector<BuilderProblem> out;
        for (const BuilderProblem& p : b.problems(Side::A)) {
            if (p.text.find("(D-154)") != std::string::npos) out.push_back(p);
        }
        return out;
    };
    EXPECT_TRUE(d154().empty());
    ASSERT_EQ(b.load(Side::A, dir / "two.json"), std::nullopt);
    const std::vector<BuilderProblem> p = d154();
    ASSERT_EQ(p.size(), 2u);
    for (const BuilderProblem& x : p) {
        EXPECT_EQ(x.unit, std::optional<std::size_t>(2u)) << x.text;  // on the second Knight
    }
    EXPECT_EQ(p[0].text, "25.04 (D-154): the army's 'Faction: Imperial Knights' units number 2, more than the Strike "
                         "Force limit of 1 with the army's other units");
    EXPECT_EQ(p[1].text, "25.04 (D-154): Freeblades: an army can include either 1 Titanic Imperial Knights model or 3 "
                         "Armiger Imperial Knights models; it has 2 Imperial Knights models (Knight Paladin)");
    EXPECT_TRUE(b.unverified(Side::A).empty());
    EXPECT_FALSE(b.can_start());
    fs::remove_all(dir);
}
