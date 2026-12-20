// M142 (D-144): random legal format-2 lists (a roster) for any faction and either battle size. Every faction catalogue
// of data/catalogues gives a legal random roster (army_problems empty) at Incursion and at Strike Force, drawn the same
// from the same seed, saved and loaded the same; its parts follow 25.03-25.04 and the Companion's step 1.

#include <gtest/gtest.h>

#include <cstdint>
#include <algorithm>
#include <filesystem>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "core/data/army_list.hpp"
#include "core/data/attachment.hpp"
#include "core/data/catalogue.hpp"
#include "core/data/faction_index.hpp"
#include "core/data/load_error.hpp"
#include "core/data/muster.hpp"
#include "core/data/random_roster.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;

namespace {

struct Factions {
    std::vector<Faction> all;
    DatasheetResolver resolve;
};

const Factions& factions() {
    static const Factions f = [] {
        Factions out;
        const auto root = wh40k::test::repo_root();
        out.resolve = caching_datasheet_resolver(root);
        for (const FactionIndexEntry& e : faction_index(root, load_factions(root))) {
            out.all.push_back(catalogue_faction(root, e));
        }
        return out;
    }();
    return f;
}

std::string problems_text(const std::vector<ArmyProblem>& problems) {
    std::string out;
    for (const ArmyProblem& p : problems) out += "\n  " + p.reason;
    return out;
}

}  // namespace

TEST(D144_RandomRoster, EveryFactionGivesALegalRosterAtBothBattleSizes) {
    const Factions& f = factions();
    ASSERT_EQ(f.all.size(), 36u);
    for (const BattleSize size : {BattleSize::Incursion, BattleSize::StrikeForce}) {
        for (const Faction& faction : f.all) {
            // The Titanicus catalogues at Incursion (no Titan fits 1,000 points: M144, D-146).
            if (undrawable_reason(faction, f.resolve, size)) continue;
            for (std::uint64_t seed = 1; seed <= 2; ++seed) {
                SCOPED_TRACE(faction.id + " " + std::string(battle_size_name(size)) + " seed " + std::to_string(seed));
                ArmyList list;
                try {
                    list = random_roster_army(faction, f.resolve, seed, size);
                } catch (const DataError& e) {
                    ADD_FAILURE() << e.what();
                    continue;
                }
                ASSERT_TRUE(list.roster.has_value());
                EXPECT_EQ(list.battle_size, size);
                EXPECT_EQ(list.faction, faction.id);
                const std::vector<ArmyProblem> problems = army_problems(list, faction, f.resolve);
                EXPECT_TRUE(problems.empty()) << problems_text(problems);
            }
        }
    }
}

// M144 (D-146): D144_RandomRoster's "only the two Titanicus catalogues can't be mustered" is replaced by
// D146_Titans.EveryCatalogueCanBeMustered and ATitanicusRosterIsDrawnAtStrikeForceOnly (m144_phase3_fixup_test.cpp):
// Towering Example musters them.

TEST(D144_RandomRoster, EveryFactionThatCanBeMusteredIsDrawnCustodesToo) {
    // M142 found every Adeptus Custodes CHARACTER that may be the Warlord refused ("Feel No Pain 5+*"); the D-144
    // follow-up names it from the datasheet's own text ("Feel No Pain 5+ against mortal wounds", 24.12 with a condition),
    // so every faction that can be mustered is drawn, the Custodes with a legal roster at both battle sizes.
    std::vector<std::string> undrawn;
    for (const Faction& faction : factions().all) {
        if (unmusterable_reason(faction)) continue;
        if (const auto why = undrawable_reason(faction, factions().resolve)) undrawn.push_back(faction.id + ": " + *why);
    }
    EXPECT_TRUE(undrawn.empty()) << undrawn.front();
    const Faction* custodes = find_faction(factions().all, "imperium_adeptus_custodes");
    ASSERT_NE(custodes, nullptr);
    for (const BattleSize size : {BattleSize::Incursion, BattleSize::StrikeForce}) {
        const ArmyList list = random_roster_army(*custodes, factions().resolve, 1, size);
        EXPECT_TRUE(army_problems(list, *custodes, factions().resolve).empty());
    }
    // A datasheet the engine still refuses is left out of the pool with the engine's reason: the Cybernetica Datasmith's
    // bare "Feel No Pain" (no text of its gives its X). The Abominant's is named from its "This model has a 5+ Feel No
    // Pain"; Lemartes' is corrected to Feel No Pain 6+ since M172 (D-179).
    const auto left_out = [](std::string_view faction_id, std::string_view name) -> std::optional<std::string> {
        const Faction* faction = find_faction(factions().all, faction_id);
        EXPECT_NE(faction, nullptr);
        if (faction == nullptr) return std::nullopt;
        for (const RosterPoolEntry& e : random_roster_pool(*faction, factions().resolve)) {
            if (e.name == name) return e.left_out.value_or("in the pool");
        }
        ADD_FAILURE() << std::string(name) << " is not offered by " << std::string(faction_id);
        return std::nullopt;
    };
    const auto datasmith = left_out("imperium_adeptus_mechanicus", "Cybernetica Datasmith");
    ASSERT_TRUE(datasmith.has_value());
    EXPECT_EQ(datasmith->rfind("D-144 (Phase 4): 24.12:", 0), 0u) << *datasmith;
    EXPECT_EQ(left_out("imperium_blood_angels", "Lemartes"), "in the pool");
    EXPECT_EQ(left_out("genestealer_cults", "Abominant"), "in the pool");
}

TEST(D144_RandomRoster, TheSameSeedDrawsTheSameRosterAndAnotherSeedAnother) {
    const Factions& f = factions();
    for (const Faction& faction : f.all) {
        if (undrawable_reason(faction, f.resolve)) continue;
        SCOPED_TRACE(faction.id);
        const ArmyList one = random_roster_army(faction, f.resolve, 7, BattleSize::StrikeForce);
        EXPECT_EQ(one, random_roster_army(faction, f.resolve, 7, BattleSize::StrikeForce));
        bool differs = false;
        for (std::uint64_t seed = 8; seed < 12 && !differs; ++seed) {
            differs = !(random_roster_army(faction, f.resolve, seed, BattleSize::StrikeForce) == one);
        }
        EXPECT_TRUE(differs);
    }
}

TEST(D144_RandomRoster, ARosterIsSavedAndLoadedTheSame) {
    const Factions& f = factions();
    const std::filesystem::path dir = std::filesystem::temp_directory_path() / "vibehammer_d144_test";
    std::filesystem::create_directories(dir);
    for (const Faction& faction : f.all) {
        if (undrawable_reason(faction, f.resolve)) continue;
        SCOPED_TRACE(faction.id);
        const ArmyList list = random_roster_army(faction, f.resolve, 3, BattleSize::StrikeForce);
        const std::filesystem::path file = dir / (faction.id + ".json");
        save_army(list, file);
        const ArmyList loaded = load_army(file);
        EXPECT_EQ(loaded, list);
        EXPECT_EQ(army_file_text(loaded), army_file_text(list));
        EXPECT_TRUE(army_problems(loaded, faction, f.resolve).empty());
    }
    std::filesystem::remove_all(dir);
}

TEST(D144_RandomRoster, ItsPartsFollowTheRoster) {
    // Over many rosters: DP within the battle size (25.03), a disposition the detachments give (the Companion's step 1),
    // a Warlord on a CHARACTER unit with the army faction keyword (25.04), enhancements within the limit (25.03), every
    // support unit attached (25.04) and every DEDICATED TRANSPORT carrying a unit (18.01); and each of these drawn.
    const Factions& f = factions();
    int several_detachments = 0;
    int with_enhancements = 0;
    int with_support_attached = 0;
    int with_embarked = 0;
    for (const Faction& faction : f.all) {
        const Catalogue& c = *faction.loaded.data;
        for (const BattleSize size : {BattleSize::Incursion, BattleSize::StrikeForce}) {
            // M144 (D-146): the Titanicus catalogues at Strike Force only.
            if (undrawable_reason(faction, f.resolve, size)) continue;
            for (std::uint64_t seed = 20; seed < 23; ++seed) {
                SCOPED_TRACE(faction.id + " " + std::string(battle_size_name(size)) + " seed " + std::to_string(seed));
                const ArmyList list = random_roster_army(faction, f.resolve, seed, size);
                const ArmyRoster& r = *list.roster;
                int dp = 0;
                bool three = false;
                for (const std::string& d : r.detachments) {
                    const Detachment* det = find_detachment(c, d);
                    ASSERT_NE(det, nullptr);
                    dp += det->dp;
                    three = three || det->three_dp;
                }
                if (size == BattleSize::Incursion && three) {
                    EXPECT_EQ(r.detachments.size(), 1u);
                } else {
                    EXPECT_LE(dp, battle_size_dp(size));
                }
                several_detachments += r.detachments.size() > 1 ? 1 : 0;
                ASSERT_TRUE(r.disposition.has_value());
                // M144 (D-146): Towering Example's disposition, and its Warlord without CHARACTER.
                const std::vector<ForceDisposition> given =
                    roster_dispositions(c, r.army_faction, std::span<const std::string>(r.detachments));
                EXPECT_NE(std::find(given.begin(), given.end(), *r.disposition), given.end());
                ASSERT_TRUE(r.warlord.has_value());
                const Datasheet w = f.resolve(list.units.at(r.warlord->unit).unit_file);
                const MusterRule* rule = muster_rule(c, r.army_faction);
                if (rule == nullptr || !rule->warlord_without_character) {
                    EXPECT_NE(std::find(w.keywords.begin(), w.keywords.end(), "Character"), w.keywords.end());
                }
                int enhancements = 0;
                for (std::size_t i = 0; i < list.units.size(); ++i) {
                    const ArmyUnit& u = list.units[i];
                    enhancements += u.enhancement ? 1 : 0;
                    const Datasheet ds = f.resolve(u.unit_file);
                    if (leader_role(ds) == AttachedRole::Support) {
                        EXPECT_TRUE(u.attached_to.has_value());
                        ++with_support_attached;
                    }
                    with_embarked += u.embarked_in ? 1 : 0;
                }
                EXPECT_LE(enhancements, battle_size_enhancement_limit(size));
                with_enhancements += enhancements > 0 ? 1 : 0;
            }
        }
    }
    EXPECT_GT(several_detachments, 0);
    EXPECT_GT(with_enhancements, 0);
    EXPECT_GT(with_support_attached, 0);
    EXPECT_GT(with_embarked, 0);
}
