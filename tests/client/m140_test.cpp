// M140 (D-142): the army builder for every faction: each faction catalogue in the faction list (by alliance, chapters
// under their parent), the roster of a format-2 list (25.01-25.04: army faction, detachments with DP, the disposition,
// the Warlord, enhancements), the searchable add-unit list with the datasheets that don't load greyed out, the coverage
// line, format 2 saved and loaded, and data/factions.json's factions kept for older files and settings.

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

#include "army_builder.hpp"
#include "launch_options.hpp"
#include "core/data/army_list.hpp"
#include "core/data/faction_index.hpp"
#include "core/state/mission.hpp"
#include "settings.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::client;
using wh40k::test::repo_root;
namespace fs = std::filesystem;

namespace {

bool any_problem(const ArmyBuilder& b, Side side, const std::string& part) {
    const std::vector<BuilderProblem> p = b.problems(side);
    return std::any_of(p.begin(), p.end(), [&](const BuilderProblem& q) { return q.text.find(part) != std::string::npos; });
}

std::string problems_text(const ArmyBuilder& b, Side side) {
    std::string out;
    for (const BuilderProblem& p : b.problems(side)) out += (p.unit ? std::to_string(*p.unit) + ": " : "") + p.text + "\n";
    return out;
}

const AddUnitView* find_add(const std::vector<AddUnitView>& list, const std::string& name) {
    const auto it = std::find_if(list.begin(), list.end(), [&](const AddUnitView& v) { return v.name == name; });
    return it == list.end() ? nullptr : &*it;
}

std::optional<std::size_t> index_of(const std::vector<FactionChoice>& v, const std::string& id) {
    for (std::size_t i = 0; i < v.size(); ++i) {
        if (v[i].id == id) return i;
    }
    return std::nullopt;
}

// A legal list of the faction on side A, made through the builder's edits only: for each detachment in turn (alone, so
// a 3DP one is legal at Incursion), the first CHARACTER datasheet the add-unit list lets it add becomes the Warlord's
// unit, then datasheets are added in the list's order while they keep the list free of problems. Returns the detachment
// that worked; nullopt when none did.
std::optional<std::string> build_legal_list(ArmyBuilder& b, const std::string& faction, std::size_t min_units = 3) {
    if (b.set_faction(Side::A, faction)) return std::nullopt;
    const RosterView start = b.roster_view(Side::A);
    for (const DetachmentView& d : start.detachments) {
        b.reset_to_stock(Side::A);
        if (b.set_detachment(Side::A, d.name, true)) continue;
        std::vector<AddUnitView> chars = b.add_list(Side::A, AddUnitFilter{"", "Character", true});
        std::stable_partition(chars.begin(), chars.end(), [](const AddUnitView& v) {  // an EPIC HERO last (25.04)
            return std::find(v.keywords.begin(), v.keywords.end(), "Epic Hero") == v.keywords.end();
        });
        bool warlord = false;
        for (const AddUnitView& c : chars) {
            if (b.add_unit(Side::A, c.unit_file)) continue;
            const std::size_t unit = b.list(Side::A).units.size() - 1;
            for (const WarlordOptionView& w : b.warlord_options(Side::A)) {
                if (w.unit == unit && !w.refusal) {
                    warlord = !b.set_warlord(Side::A, w.unit, w.model) && b.problems(Side::A).empty();
                    break;
                }
            }
            if (warlord) break;
            (void)b.remove_unit(Side::A, unit);
            (void)b.set_warlord(Side::A, std::nullopt);
        }
        if (!warlord) continue;
        for (const AddUnitView& v : b.add_list(Side::A, AddUnitFilter{"", "", true})) {
            if (b.list(Side::A).units.size() >= min_units) break;
            if (b.add_unit(Side::A, v.unit_file)) continue;
            if (!b.problems(Side::A).empty()) (void)b.remove_unit(Side::A, b.list(Side::A).units.size() - 1);
        }
        if (b.problems(Side::A).empty()) return d.name;
    }
    return std::nullopt;
}

}  // namespace

// ==== The faction list ====

TEST(M140_Factions, EveryFactionCatalogueGroupedByAllianceWithChaptersUnderTheirParent) {
    const ArmyBuilder b(repo_root());
    const std::vector<FactionChoice> f = b.faction_choices();
    EXPECT_EQ(f.size(), 36u);  // the faction catalogues of data/catalogues (the nine libraries left out)
    std::set<std::string> ids;
    for (const FactionChoice& c : f) EXPECT_TRUE(ids.insert(c.id).second) << c.id;
    // By alliance: Imperium, Chaos, Xenos, never back.
    std::size_t last = 0;
    for (const FactionChoice& c : f) {
        const std::size_t rank = static_cast<std::size_t>(
            std::find(std::begin(kAlliances), std::end(kAlliances), c.alliance) - std::begin(kAlliances));
        ASSERT_LT(rank, std::size(kAlliances)) << c.id << " " << c.alliance;
        EXPECT_GE(rank, last) << c.id;
        last = rank;
    }
    // data/factions.json's two keep their ids (older files and settings) and their stock lists.
    const auto csm = index_of(f, "chaos_space_marines");
    const auto nids = index_of(f, "tyranids");
    ASSERT_TRUE(csm && nids);
    EXPECT_TRUE(f[*csm].stock && f[*nids].stock);
    EXPECT_EQ(f[*csm].alliance, "Chaos");
    EXPECT_EQ(f[*nids].alliance, "Xenos");
    EXPECT_FALSE(index_of(f, "chaos_chaos_space_marines"));
    // The Space Marine chapters right after Space Marines, each a chapter; the Chaos legions are factions of their own.
    const auto sm = index_of(f, "imperium_space_marines");
    ASSERT_TRUE(sm);
    EXPECT_FALSE(f[*sm].chapter);
    int chapters = 0;
    for (std::size_t i = *sm + 1; i < f.size() && f[i].chapter; ++i) ++chapters;
    EXPECT_EQ(chapters, 11);  // Black Templars ... White Scars
    EXPECT_EQ(std::count_if(f.begin(), f.end(), [](const FactionChoice& c) { return c.chapter; }), 11);
    const auto ba = index_of(f, "imperium_blood_angels");
    ASSERT_TRUE(ba);
    EXPECT_TRUE(f[*ba].chapter);
    EXPECT_EQ(f[*ba].name, "Blood Angels");
    const auto dg = index_of(f, "chaos_death_guard");
    ASSERT_TRUE(dg);
    EXPECT_FALSE(f[*dg].chapter);
    const auto gsc = index_of(f, "genestealer_cults");
    ASSERT_TRUE(gsc);
    EXPECT_EQ(f[*gsc].alliance, "Xenos");  // own decision: no alliance in its name
    EXPECT_FALSE(f[*index_of(f, "imperium_agents_of_the_imperium")].chapter);  // an ally, not a parent
}

TEST(M140_Factions, ACatalogueFactionStartsOnAnEmptyRosterAndIsReadOnce) {
    ArmyBuilder b(repo_root());
    const std::size_t before = b.factions().size();
    ASSERT_EQ(b.set_faction(Side::A, "orks"), std::nullopt);
    EXPECT_EQ(b.factions().size(), before + 1);
    ASSERT_TRUE(b.has_roster(Side::A));
    EXPECT_EQ(b.list(Side::A).faction, "orks");
    EXPECT_EQ(b.list(Side::A).name, "Orks");
    EXPECT_TRUE(b.list(Side::A).units.empty());
    EXPECT_EQ(b.list(Side::A).roster->army_faction, "Orks");
    EXPECT_TRUE(any_problem(b, Side::A, "25.04: the army has no detachment: choose at least one"));
    EXPECT_TRUE(any_problem(b, Side::A, "25.04: the roster names no Warlord"));
    EXPECT_TRUE(any_problem(b, Side::A, "D-079: an army needs at least one unit"));
    EXPECT_FALSE(b.can_start());
    // Away and back: the faction is read once.
    ASSERT_EQ(b.set_faction(Side::A, "necrons"), std::nullopt);
    ASSERT_EQ(b.set_faction(Side::A, "orks"), std::nullopt);
    EXPECT_EQ(b.factions().size(), before + 2);
    EXPECT_TRUE(b.set_faction(Side::A, "no_such_faction").has_value());
    EXPECT_TRUE(b.ensure_faction("aeldari_aeldari_library").has_value());  // a library is no faction
    // D-079 (no mirror matches): picking the other side's faction swaps the armies, as before.
    ASSERT_EQ(b.set_faction(Side::B, "orks"), std::nullopt);
    EXPECT_EQ(b.list(Side::B).faction, "orks");
    EXPECT_EQ(b.list(Side::A).faction, "tyranids");
}

// ==== The roster ====

TEST(M140_Roster, ALegalListOfSeveralFactionsThroughTheBuildersEdits) {
    for (const char* faction : {"orks", "necrons", "imperium_blood_angels", "tau_empire", "chaos_death_guard",
                                "imperium_adepta_sororitas"}) {
        ArmyBuilder b(repo_root());
        const std::optional<std::string> detachment = build_legal_list(b, faction);
        ASSERT_TRUE(detachment) << faction << "\n" << problems_text(b, Side::A);
        EXPECT_TRUE(b.problems(Side::A).empty()) << faction;
        EXPECT_GE(b.list(Side::A).units.size(), 3u) << faction;
        const RosterView r = b.roster_view(Side::A);
        EXPECT_TRUE(r.format2);
        EXPECT_FALSE(r.warlord.empty());
        EXPECT_LE(r.dp, r.dp_limit + 1);  // a 3DP detachment alone at Incursion
        EXPECT_TRUE(b.can_start()) << faction << ": " << b.start_problem().value_or("");
        // The battle is core's: the Warlord model has the WARLORD keyword (D-141).
        const GameState gs = b.battle_state();
        EXPECT_TRUE(std::any_of(gs.units.begin(), gs.units.end(), [](const Unit& u) {
            return std::any_of(u.models.begin(), u.models.end(), [](const Model& m) { return m.warlord; });
        })) << faction;
    }
}

TEST(M140_Roster, DetachmentsWithDpTheirDispositionsAndTheArmyFaction) {
    ArmyBuilder b(repo_root());
    ASSERT_EQ(b.set_faction(Side::A, "orks"), std::nullopt);
    RosterView r = b.roster_view(Side::A);
    ASSERT_FALSE(r.detachments.empty());
    EXPECT_EQ(r.dp, 0);
    EXPECT_EQ(r.dp_limit, 2);  // 25.03 at Incursion
    EXPECT_EQ(r.enhancement_limit, 2);
    EXPECT_EQ(r.army_factions, std::vector<std::string>{"Orks"});
    EXPECT_TRUE(b.set_army_faction(Side::A, "Imperium").has_value());
    EXPECT_EQ(b.set_army_faction(Side::A, "Orks"), std::nullopt);
    EXPECT_TRUE(b.set_detachment(Side::A, "No Such Detachment", true).has_value());
    // Detachments over the DP: a problem, not a refusal.
    int dp = 0;
    for (const DetachmentView& d : r.detachments) {
        if (d.three_dp) continue;
        ASSERT_EQ(b.set_detachment(Side::A, d.name, true), std::nullopt);
        dp += d.dp;
        if (dp > 2) break;
    }
    r = b.roster_view(Side::A);
    EXPECT_EQ(r.dp, dp);
    EXPECT_TRUE(any_problem(b, Side::A, "25.03: the detachments cost " + std::to_string(dp) + " DP"));
    // Every chosen detachment's dispositions are given; the recorded one is the Companion's step 1's.
    std::set<ForceDisposition> given;
    for (const DetachmentView& d : r.detachments) {
        if (d.chosen) given.insert(d.dispositions.begin(), d.dispositions.end());
    }
    EXPECT_EQ(std::set<ForceDisposition>(r.dispositions_given.begin(), r.dispositions_given.end()), given);
    ForceDisposition not_given = ForceDisposition::TakeAndHold;
    bool found = false;
    for (const ForceDisposition d : kForceDispositions) {
        if (!given.count(d)) {
            not_given = d;
            found = true;
        }
    }
    if (found) {
        ASSERT_EQ(b.set_roster_disposition(Side::A, not_given), std::nullopt);
        EXPECT_TRUE(any_problem(b, Side::A, "is not a force disposition the detachments give"));
    }
    ASSERT_EQ(b.set_roster_disposition(Side::A, *given.begin()), std::nullopt);
    EXPECT_FALSE(any_problem(b, Side::A, "force disposition"));
    EXPECT_EQ(b.roster_view(Side::A).disposition, *given.begin());
    // Deselected: the DP drops.
    for (const DetachmentView& d : b.roster_view(Side::A).detachments) {
        if (d.chosen) ASSERT_EQ(b.set_detachment(Side::A, d.name, false), std::nullopt);
    }
    EXPECT_EQ(b.roster_view(Side::A).dp, 0);
}

TEST(M140_Roster, EnhancementsAndTheWarlordWithCoresRefusals) {
    // The first of these factions whose legal list's Warlord can be given an enhancement (some factions' only playable
    // CHARACTER datasheets at the pin are EPIC HEROES, refused with 25.04's reason).
    std::optional<ArmyBuilder> found;
    std::optional<std::string> detachment;
    std::size_t lord = 0;
    std::vector<EnhancementOptionView> options;
    std::vector<EnhancementOptionView>::const_iterator pick;
    for (const char* faction : {"necrons", "tau_empire", "orks", "imperium_adepta_sororitas", "chaos_death_guard"}) {
        ArmyBuilder b(repo_root());
        detachment = build_legal_list(b, faction, 1);
        if (!detachment) continue;
        lord = b.list(Side::A).roster->warlord->unit;
        options = b.enhancement_options(Side::A, lord);
        pick = std::find_if(options.begin() + 1, options.end(), [](const EnhancementOptionView& o) { return !o.refusal; });
        if (pick == options.end()) continue;
        found.emplace(std::move(b));
        break;
    }
    ASSERT_TRUE(found);
    ArmyBuilder& b = *found;
    const int before = b.points(Side::A);
    ASSERT_GE(options.size(), 2u);
    EXPECT_FALSE(options.front().record);  // "No enhancement"
    EXPECT_TRUE(options.front().chosen);
    ASSERT_EQ(b.set_enhancement(Side::A, lord, pick->record), std::nullopt);
    EXPECT_EQ(b.points(Side::A), before + pick->points);  // 25.04, D-076
    EXPECT_EQ(b.roster_view(Side::A).enhancements, 1);
    EXPECT_TRUE(b.problems(Side::A).empty()) << problems_text(b, Side::A);
    const std::vector<EnhancementOptionView> after = b.enhancement_options(Side::A, lord);
    EXPECT_TRUE(std::any_of(after.begin(), after.end(), [&](const EnhancementOptionView& o) {
        return o.chosen && o.record == pick->record;
    }));
    // The same enhancement on a second CHARACTER is refused with core's reason (25.04: no duplicates), unless an Upgrade.
    if (!pick->upgrade) {
        ASSERT_EQ(b.duplicate_unit(Side::A, lord), std::nullopt);
        for (const EnhancementOptionView& o : b.enhancement_options(Side::A, lord + 1)) {
            if (o.record && o.record->name == pick->record->name) {
                ASSERT_TRUE(o.refusal);
                EXPECT_NE(o.refusal->find("25.04"), std::string::npos) << *o.refusal;
            }
        }
        ASSERT_EQ(b.remove_unit(Side::A, lord + 1), std::nullopt);
    }
    // The detachment deselected: its enhancement goes with it (own decision).
    ASSERT_EQ(b.set_detachment(Side::A, *detachment, false), std::nullopt);
    EXPECT_FALSE(b.list(Side::A).units[lord].enhancement);
    EXPECT_TRUE(b.enhancement_options(Side::A, lord).size() == 1u);  // "No enhancement" alone
    // The Warlord options: "No Warlord", then each CHARACTER unit's models; a non-CHARACTER unit is not offered.
    const std::vector<WarlordOptionView> w = b.warlord_options(Side::A);
    ASSERT_FALSE(w.empty());
    EXPECT_FALSE(w.front().unit);
    EXPECT_TRUE(std::any_of(w.begin(), w.end(), [&](const WarlordOptionView& o) { return o.unit == lord && o.chosen; }));
    ASSERT_EQ(b.set_warlord(Side::A, std::nullopt), std::nullopt);
    EXPECT_TRUE(any_problem(b, Side::A, "25.04: the roster names no Warlord"));
    EXPECT_TRUE(b.set_warlord(Side::A, lord, "No such model").has_value());
    EXPECT_TRUE(b.set_warlord(Side::A, 99, "x").has_value());
}

TEST(M140_Roster, AnEpicHeroIsOfferedNoEnhancementAndCantBeGivenOne) {
    ArmyBuilder b(repo_root());
    ASSERT_EQ(b.set_faction(Side::A, "imperium_blood_angels"), std::nullopt);
    const RosterView r = b.roster_view(Side::A);
    ASSERT_FALSE(r.detachments.empty());
    ASSERT_EQ(b.set_detachment(Side::A, r.detachments.front().name, true), std::nullopt);
    const std::vector<AddUnitView> heroes = b.add_list(Side::A, AddUnitFilter{"", "Epic Hero", true});
    ASSERT_FALSE(heroes.empty());
    ASSERT_EQ(b.add_unit(Side::A, heroes.front().unit_file), std::nullopt);
    const std::vector<EnhancementOptionView> o = b.enhancement_options(Side::A, 0);
    ASSERT_GE(o.size(), 2u);
    for (std::size_t i = 1; i < o.size(); ++i) {
        ASSERT_TRUE(o[i].refusal) << o[i].label;
        EXPECT_NE(o[i].refusal->find("EPIC HERO"), std::string::npos) << *o[i].refusal;
    }
}

// ==== The add-unit list ====

TEST(M140_AddUnit, TheCataloguesDatasheetsSearchableFilterableWithTheUnloadableGreyedOut) {
    ArmyBuilder b(repo_root());
    ASSERT_EQ(b.set_faction(Side::A, "imperium_astra_militarum"), std::nullopt);
    const std::vector<AddUnitView> all = b.add_list(Side::A, AddUnitFilter{});
    EXPECT_GE(all.size(), 130u);  // hundreds across the factions: the catalogue offers 136
    EXPECT_TRUE(std::is_sorted(all.begin(), all.end(), [](const AddUnitView& x, const AddUnitView& y) {
        std::string a = x.name, c = y.name;
        std::transform(a.begin(), a.end(), a.begin(), ::tolower);
        std::transform(c.begin(), c.end(), c.begin(), ::tolower);
        return a < c;
    }));
    // The datasheets the engine doesn't load are listed, greyed out, in words without the data's tools (D-190).
    const auto unloadable = std::count_if(all.begin(), all.end(), [](const AddUnitView& v) { return !v.loads; });
    EXPECT_GT(unloadable, 0);
    for (const AddUnitView& v : all) {
        if (v.loads) continue;
        ASSERT_TRUE(v.refusal) << v.name;
        EXPECT_NE(v.refusal->find("the engine can't load this datasheet"), std::string::npos) << *v.refusal;
        EXPECT_EQ(v.refusal->find(repo_root().string()), std::string::npos) << *v.refusal;  // no machine path
        for (const char* tool : {"BSData", "fetch tool", ".json", "D-070"}) {
            EXPECT_EQ(v.refusal->find(tool), std::string::npos) << *v.refusal;
        }
        EXPECT_TRUE(b.add_unit(Side::A, v.unit_file).has_value());
    }
    // No detachment yet: the datasheets only one detachment allows are greyed with 25.04's reason.
    // The search: part of a name or a keyword, any case.
    const std::vector<AddUnitView> found = b.add_list(Side::A, AddUnitFilter{"leman", "", false});
    ASSERT_FALSE(found.empty());
    for (const AddUnitView& v : found) {
        std::string n = v.name;
        std::transform(n.begin(), n.end(), n.begin(), ::tolower);
        EXPECT_NE(n.find("leman"), std::string::npos) << v.name;
    }
    // The filter: a keyword; playable only drops the refused.
    const std::vector<std::string> keywords = b.add_filter_keywords(Side::A);
    EXPECT_NE(std::find(keywords.begin(), keywords.end(), "Vehicle"), keywords.end());
    EXPECT_NE(std::find(keywords.begin(), keywords.end(), "Character"), keywords.end());
    for (const AddUnitView& v : b.add_list(Side::A, AddUnitFilter{"", "Vehicle", false})) {
        EXPECT_TRUE(std::find(v.keywords.begin(), v.keywords.end(), "Vehicle") != v.keywords.end()) << v.name;
    }
    const std::vector<AddUnitView> playable = b.add_list(Side::A, AddUnitFilter{"", "", true});
    EXPECT_LT(playable.size(), all.size());
    for (const AddUnitView& v : playable) EXPECT_FALSE(v.refusal) << v.name;
    // At the copy limit (25.03 from the keywords) a datasheet is refused with the limit.
    const AddUnitView& first = playable.front();
    for (int i = 0; i < first.limit; ++i) ASSERT_EQ(b.add_unit(Side::A, first.unit_file), std::nullopt) << first.name;
    const std::vector<AddUnitView> listed = b.add_list(Side::A, AddUnitFilter{});
    const AddUnitView* now = find_add(listed, first.name);
    ASSERT_TRUE(now && now->refusal);
    EXPECT_NE(now->refusal->find("25.03: at Incursion an army may include at most"), std::string::npos) << *now->refusal;
    EXPECT_TRUE(b.add_unit(Side::A, first.unit_file).has_value());
}

// 25.03 "the number of units with the same datasheet name": Black Templars' own Gladiator Lancer and the Space Marines
// one share one limit in the builder too.
TEST(M140_AddUnit, DatasheetsOfOneNameShareTheUnitLimit) {
    const std::string own = "data/units/imperium_black_templars/gladiator_lancer.json";
    const std::string marines = "data/units/imperium_space_marines/gladiator_lancer.json";
    ArmyBuilder b(repo_root());
    ASSERT_EQ(b.set_faction(Side::A, "imperium_black_templars"), std::nullopt);
    ASSERT_EQ(b.list(Side::A).battle_size, BattleSize::Incursion);
    ASSERT_EQ(b.add_unit(Side::A, own), std::nullopt);
    ASSERT_EQ(b.add_unit(Side::A, marines), std::nullopt);
    const std::string refusal = "25.03: at Incursion an army may include at most 2 'Gladiator Lancer' units";
    for (const std::string& file : {own, marines}) {
        const std::optional<std::string> why = b.add_unit(Side::A, file);
        ASSERT_TRUE(why) << file;
        EXPECT_NE(why->find(refusal), std::string::npos) << *why;
    }
    const std::optional<std::string> copy = b.duplicate_unit(Side::A, 0);
    ASSERT_TRUE(copy);
    EXPECT_NE(copy->find(refusal), std::string::npos) << *copy;
    std::size_t listed = 0;
    for (const AddUnitView& v : b.add_list(Side::A, AddUnitFilter{"Gladiator Lancer", "", false})) {
        if (v.unit_file != own && v.unit_file != marines) continue;
        ++listed;
        EXPECT_EQ(v.copies, 2) << v.unit_file;
        ASSERT_TRUE(v.refusal) << v.unit_file;
        EXPECT_NE(v.refusal->find(refusal), std::string::npos) << *v.refusal;
    }
    EXPECT_EQ(listed, 2u);
    EXPECT_FALSE(any_problem(b, Side::A, "'Gladiator Lancer' units"));
}

TEST(M140_AddUnit, EachFactionsDatasheetsAreReadOnce) {
    ArmyBuilder b(repo_root());
    ASSERT_EQ(b.set_faction(Side::A, "imperium_space_wolves"), std::nullopt);  // the biggest: 164 offered
    const auto t0 = std::chrono::steady_clock::now();
    const std::vector<AddUnitView> first = b.add_list(Side::A, AddUnitFilter{});
    const auto t1 = std::chrono::steady_clock::now();
    const std::vector<AddUnitView> again = b.add_list(Side::A, AddUnitFilter{});
    const auto t2 = std::chrono::steady_clock::now();
    EXPECT_GE(first.size(), 150u);
    ASSERT_EQ(first.size(), again.size());
    for (std::size_t i = 0; i < first.size(); ++i) EXPECT_EQ(first[i].name, again[i].name);
    // Kept, not read again: the second listing is far quicker than the first.
    const auto ms = [](auto d) { return std::chrono::duration<double, std::milli>(d).count(); };
    std::printf("M140: Space Wolves' add-unit list: first %.0f ms, again %.0f ms (%zu datasheets)\n", ms(t1 - t0),
                ms(t2 - t1), first.size());
    EXPECT_LT(ms(t2 - t1), ms(t1 - t0));
}

// ==== The coverage line ====

TEST(M140_Coverage, RefusedWeaponsAbilitiesDetachmentRulesAndEnhancements) {
    ArmyBuilder b(repo_root());
    // The stock Chaos Space Marines (format 1): their army rule isn't applied (M145, D-147: the rules inventory's counts;
    // 22.02: a format-1 list has no army faction); no weapon is refused. M148 (D-150): every datasheet ability of theirs
    // is applied by its record (Chance for Glory, Despoilers, Veterans of the Long War, Stabilisation Talons).
    CoverageView c = b.coverage(Side::A);
    EXPECT_TRUE(c.refused_weapons.empty());
    EXPECT_NE(std::find(c.army_rules.begin(), c.army_rules.end(), "Dark Pacts"), c.army_rules.end());
    EXPECT_TRUE(c.abilities.empty());
    EXPECT_TRUE(c.detachment_rules.empty());
    EXPECT_TRUE(c.stratagems.empty());
    EXPECT_GT(c.applied, 0);
    EXPECT_NE(c.line.find("not applied:"), std::string::npos) << c.line;
    // Mustered: the stock roster's detachments. M148 (D-150): Dark Pacts and both detachment rules (Focus of Hatred,
    // Empyric Wellspring) are applied. M149 (D-151): Lord of Chaos too, and six of the stratagems; M150 (D-152) and M151
    // (D-153) the others, so the engine plays all of the list.
    ASSERT_EQ(b.start_roster(Side::A), std::nullopt);
    c = b.coverage(Side::A);
    EXPECT_TRUE(c.army_rules.empty());
    EXPECT_TRUE(c.detachment_rules.empty());
    EXPECT_TRUE(c.stratagems.empty());
    EXPECT_EQ(c.line, "The engine plays all of this list.");
    // The stock Tyranids mustered: M150 (D-152) applies Skulking Horrors, M151 (D-153) the Tyrannofex's Damaged and the
    // Invasion Fleet's detachment rule (Hyper Adaptations) and its last stratagems, so nothing is listed.
    ASSERT_EQ(b.start_roster(Side::B), std::nullopt);
    c = b.coverage(Side::B);
    EXPECT_TRUE(c.abilities.empty());
    EXPECT_TRUE(c.detachment_rules.empty());
    EXPECT_TRUE(c.stratagems.empty());
    EXPECT_EQ(c.line, "The engine plays all of this list.");
    // A faction with no records lists its detachment's stratagems not applied.
    ASSERT_EQ(b.set_faction(Side::B, "genestealer_cults"), std::nullopt);
    ASSERT_EQ(b.start_roster(Side::B), std::nullopt);
    const RosterView v = b.roster_view(Side::B);
    ASSERT_FALSE(v.detachments.empty());
    ASSERT_EQ(b.set_detachment(Side::B, v.detachments.front().name, true), std::nullopt);
    c = b.coverage(Side::B);
    EXPECT_FALSE(c.stratagems.empty());
    EXPECT_NE(c.line.find("stratagem"), std::string::npos) << c.line;
    EXPECT_NE(c.line.find("not applied:"), std::string::npos) << c.line;
    // A datasheet with a refused weapon profile (D-071): the Leagues of Votann's Arkanyst Evaluator says so in the
    // add-unit list (and can't be added: the weapon is its only one of the kind).
    ASSERT_EQ(b.set_faction(Side::B, "leagues_of_votann"), std::nullopt);
    const std::vector<AddUnitView> found = b.add_list(Side::B, AddUnitFilter{"Arkanyst", "", false});
    const AddUnitView* ark = find_add(found, "Arkanyst Evaluator");
    ASSERT_TRUE(ark);
    EXPECT_NE(ark->coverage.find("1 weapon refused"), std::string::npos) << ark->coverage;
    // One that can be added with it: the Death Guard's Great Unclean One (its Doomsday bell refused).
    ASSERT_EQ(b.set_faction(Side::B, "chaos_death_guard"), std::nullopt);
    const std::vector<AddUnitView> guo = b.add_list(Side::B, AddUnitFilter{"Great Unclean One", "", false});
    ASSERT_FALSE(guo.empty());
    for (const DetachmentView& d : b.roster_view(Side::B).detachments) {
        ASSERT_EQ(b.set_detachment(Side::B, d.name, true), std::nullopt);
        if (!b.add_unit(Side::B, guo.front().unit_file)) break;
        ASSERT_EQ(b.set_detachment(Side::B, d.name, false), std::nullopt);
    }
    ASSERT_EQ(b.list(Side::B).units.size(), 1u);
    c = b.coverage(Side::B);
    ASSERT_EQ(c.refused_weapons.size(), 1u);
    EXPECT_NE(c.refused_weapons.front().find("Great Unclean One: Doomsday bell"), std::string::npos)
        << c.refused_weapons.front();
    EXPECT_NE(c.line.find("1 weapon refused"), std::string::npos) << c.line;
}

// ==== Format 2, older files and settings ====

TEST(M140_Files, AMusteredListSavesAndLoadsInFormat2) {
    ArmyBuilder b(repo_root());
    ASSERT_TRUE(build_legal_list(b, "tau_empire")) << problems_text(b, Side::A);
    ASSERT_EQ(b.rename(Side::A, "M140 test roster"), std::nullopt);
    const fs::path file = fs::temp_directory_path() / "vibehammer_m140_roster.json";
    ASSERT_EQ(b.save(Side::A, file), std::nullopt);
    const ArmyList saved = load_army(file);
    EXPECT_TRUE(saved.roster.has_value());
    EXPECT_NE(army_file_text(saved).find("\"format\": 2"), std::string::npos);
    EXPECT_EQ(saved, b.list(Side::A));
    // A fresh builder loads it (the faction read from its catalogue) with the same problems: none.
    ArmyBuilder fresh(repo_root());
    ASSERT_EQ(fresh.load(Side::A, file), std::nullopt);
    fs::remove(file);
    EXPECT_EQ(fresh.list(Side::A), saved);
    EXPECT_TRUE(fresh.problems(Side::A).empty()) << problems_text(fresh, Side::A);
    // The settings keep it too (any faction catalogue's list).
    CustomBattleSettings s;
    s.army_a = saved;
    ArmyBuilder from_settings(repo_root());
    from_settings.apply(s);
    EXPECT_EQ(from_settings.list(Side::A), saved);
    EXPECT_EQ(from_settings.settings().army_a, saved);
}

TEST(M140_Files, TheStockListsStayFormat1UntilMusteredThenTakeTheirStockRoster) {
    ArmyBuilder b(repo_root());
    EXPECT_FALSE(b.has_roster(Side::A));
    EXPECT_FALSE(b.roster_view(Side::A).format2);
    EXPECT_TRUE(b.set_detachment(Side::A, "Veterans of the Long War", true).has_value());  // muster it first
    EXPECT_EQ(b.add_list(Side::A).size(), 4u);  // D-079's four datasheets, as before
    ASSERT_EQ(b.start_roster(Side::A), std::nullopt);
    const ArmyList stock = load_army(repo_root() / "data/armies/chaos_space_marines_incursion.json");
    EXPECT_EQ(b.list(Side::A).roster, stock.roster);
    EXPECT_TRUE(b.problems(Side::A).empty()) << problems_text(b, Side::A);
    EXPECT_EQ(b.points(Side::A), 960);
    // Mustered, the add-unit list is the catalogue's (25.04), not D-079's four.
    EXPECT_GT(b.add_list(Side::A).size(), 100u);
    // An edited list mustered gets an empty roster with the army faction.
    ASSERT_EQ(b.remove_unit(Side::B, 0), std::nullopt);
    ASSERT_EQ(b.start_roster(Side::B), std::nullopt);
    ASSERT_TRUE(b.list(Side::B).roster);
    EXPECT_EQ(b.list(Side::B).roster->army_faction, "Tyranids");
    EXPECT_TRUE(b.list(Side::B).roster->detachments.empty());
    EXPECT_FALSE(b.list(Side::B).roster->warlord);
}

TEST(M140_Files, TheRostersDispositionIsTheSidesInTheMissionPack) {
    ArmyBuilder b(repo_root());
    ASSERT_EQ(b.start_roster(Side::A), std::nullopt);  // Chaos Space Marines' stock roster: Take and Hold
    ASSERT_EQ(b.use_mission_pack(), std::nullopt);
    EXPECT_EQ(b.mission_pack()->dispositions[0], ForceDisposition::TakeAndHold);
    const std::vector<ForceDisposition> given = b.roster_view(Side::A).dispositions_given;
    ASSERT_GE(given.size(), 1u);
    const ForceDisposition other = given.back();
    ASSERT_EQ(b.set_roster_disposition(Side::A, other), std::nullopt);
    EXPECT_EQ(b.mission_pack()->dispositions[0], other);  // the pack follows the roster
    EXPECT_TRUE(b.problems(Side::A).empty()) << problems_text(b, Side::A);
    EXPECT_TRUE(b.can_start());
}

// ==== The command line ====

TEST(M140_Launch, AnArmyFileOfAnyFactionAndTheBuildersNewFlags) {
    ArmyBuilder b(repo_root());
    ASSERT_TRUE(build_legal_list(b, "orks")) << problems_text(b, Side::A);
    const fs::path file = fs::temp_directory_path() / "vibehammer_m140_orks.json";
    ASSERT_EQ(b.save(Side::A, file), std::nullopt);
    ArmyBuilder launched(repo_root());
    apply_launch_armies(parse_launch_args({"--army-b", file.string()}), launched);  // a battle: no problem left
    fs::remove(file);
    EXPECT_EQ(launched.list(Side::B), b.list(Side::A));
    EXPECT_EQ(launched.list(Side::A).faction, "chaos_space_marines");
    EXPECT_TRUE(launched.can_start());
    const LaunchOptions o = parse_launch_args({"--builder", "1", "--open-add", "B:dread", "--open-detachments", "A"});
    ASSERT_TRUE(o.open_add);
    EXPECT_EQ(o.open_add->first, Side::B);
    EXPECT_EQ(o.open_add->second, "dread");
    EXPECT_EQ(o.open_detachments, Side::A);
    EXPECT_EQ(parse_launch_args({"--builder", "1", "--open-add", "A"}).open_add->second, "");
    EXPECT_THROW((void)parse_launch_args({"--builder", "1", "--open-add", "C"}), std::invalid_argument);
    EXPECT_THROW((void)parse_launch_args({"--builder", "1", "--open-detachments", "AB"}), std::invalid_argument);
}

// ==== Screenshots ====

// Writes two rosters for the builder's screenshots into $WH40K_SCREEN_DIR (the client's --army-a / --army-b): a Blood
// Angels list (its Warlord with an enhancement where one can be given) and an Orks list.
TEST(M140_Screens, DISABLED_WriteRostersForScreenshots) {
    const char* dir = std::getenv("WH40K_SCREEN_DIR");
    if (dir == nullptr) GTEST_SKIP() << "set WH40K_SCREEN_DIR";
    for (const auto& [faction, file] : {std::pair{"imperium_blood_angels", "m140_blood_angels.json"},
                                        std::pair{"orks", "m140_orks.json"}}) {
        ArmyBuilder b(repo_root());
        ASSERT_TRUE(build_legal_list(b, faction, 5)) << faction << "\n" << problems_text(b, Side::A);
        const std::size_t lord = b.list(Side::A).roster->warlord->unit;
        for (const EnhancementOptionView& o : b.enhancement_options(Side::A, lord)) {
            if (o.record && !o.refusal) {
                ASSERT_EQ(b.set_enhancement(Side::A, lord, o.record), std::nullopt);
                break;
            }
        }
        const std::vector<ForceDisposition> given = b.roster_view(Side::A).dispositions_given;
        if (!given.empty()) ASSERT_EQ(b.set_roster_disposition(Side::A, given.front()), std::nullopt);
        EXPECT_TRUE(b.problems(Side::A).empty()) << problems_text(b, Side::A);
        ASSERT_EQ(b.save(Side::A, fs::path(dir) / file), std::nullopt);
    }
}

// A detachment change fixes the force disposition that follows it (the Companion's step 1; own decision, D-142's
// addendum of 2026-12-20): the recorded one none of the detachments gives becomes the one they give, and the notice
// says what changed.
TEST(M140_Roster, ADetachmentChangeSetsADispositionTheDetachmentsGiveAndSaysSo) {
    ArmyBuilder b(repo_root());
    ASSERT_EQ(b.start_roster(Side::A), std::nullopt);
    ASSERT_EQ(b.list(Side::A).roster->detachments, std::vector<std::string>{"Veterans of the Long War"});
    ASSERT_EQ(b.list(Side::A).roster->disposition, ForceDisposition::TakeAndHold);
    // Veterans of the Long War swapped for Renegade Warband (Priority Assets only).
    ASSERT_EQ(b.set_detachment(Side::A, "Veterans of the Long War", false), std::nullopt);
    EXPECT_EQ(b.take_notice(), "");  // no detachment: nothing given, nothing changed
    ASSERT_EQ(b.set_detachment(Side::A, "Renegade Warband", true), std::nullopt);
    EXPECT_EQ(b.list(Side::A).roster->disposition, ForceDisposition::PriorityAssets);
    EXPECT_EQ(b.take_notice(), "Force disposition set to Priority Assets: Take and Hold isn't one your detachments "
                               "give, and this is the only one.");
    EXPECT_EQ(b.take_notice(), "");  // taken once
    EXPECT_FALSE(any_problem(b, Side::A, "force disposition")) << problems_text(b, Side::A);
    // A detachment that gives the recorded one too changes nothing.
    ASSERT_EQ(b.set_detachment(Side::A, "Murdertalon Raiders", true), std::nullopt);
    EXPECT_EQ(b.list(Side::A).roster->disposition, ForceDisposition::PriorityAssets);
    EXPECT_EQ(b.take_notice(), "");
    // Several given: the first, with the others named.
    ASSERT_EQ(b.set_detachment(Side::A, "Renegade Warband", false), std::nullopt);
    EXPECT_EQ(b.list(Side::A).roster->disposition, ForceDisposition::Reconnaissance);
    EXPECT_EQ(b.take_notice(), "Force disposition set to Reconnaissance: Priority Assets isn't one your detachments "
                               "give, and this is the only one.");
    ASSERT_EQ(b.set_detachment(Side::A, "Murdertalon Raiders", false), std::nullopt);
    ASSERT_EQ(b.set_detachment(Side::A, "Renegade Raiders", true), std::nullopt);
    EXPECT_EQ(b.list(Side::A).roster->disposition, ForceDisposition::Reconnaissance);  // Renegade Raiders gives it
    ASSERT_EQ(b.set_roster_disposition(Side::A, std::nullopt), std::nullopt);
    ASSERT_EQ(b.set_detachment(Side::A, "Renegade Raiders", false), std::nullopt);
    ASSERT_EQ(b.set_detachment(Side::A, "Huron's Marauders", true), std::nullopt);
    EXPECT_EQ(b.list(Side::A).roster->disposition, ForceDisposition::PurgeTheFoe);
    EXPECT_EQ(b.take_notice(), "Force disposition set to Purge the Foe (you can pick Disruption instead).");
    // A detachment whose rule gives the Marks of Chaos (M162, D-168): each unit that must gain one gets the first it can.
    ASSERT_EQ(b.set_detachment(Side::A, "Huron's Marauders", false), std::nullopt);
    ASSERT_EQ(b.set_detachment(Side::A, "Pactbound Zealots", true), std::nullopt);
    const std::string notice = b.take_notice();
    EXPECT_NE(notice.find("Force disposition set to Priority Assets"), std::string::npos) << notice;
    EXPECT_NE(notice.find("given the Mark of Khorne."), std::string::npos) << notice;
    EXPECT_TRUE(std::any_of(b.list(Side::A).units.begin(), b.list(Side::A).units.end(),
                            [](const ArmyUnit& u) { return u.mark.has_value(); }));
    EXPECT_FALSE(any_problem(b, Side::A, "D-168")) << problems_text(b, Side::A);
    EXPECT_FALSE(any_problem(b, Side::A, "force disposition")) << problems_text(b, Side::A);
}

// D-280 (the playtest of 2026-12-26): a roster with no Warlord takes the first CHARACTER added as its Warlord, and a
// chosen one is kept.
TEST(D280_Builder, FirstCharacterBecomesTheWarlord) {
    ArmyBuilder b(repo_root());
    ASSERT_EQ(b.set_faction(Side::A, "imperium_space_marines"), std::nullopt);
    ASSERT_EQ(b.start_roster(Side::A), std::nullopt);
    const std::vector<AddUnitView> squads = b.add_list(Side::A, AddUnitFilter{"Intercessor Squad", "", false});
    const AddUnitView* squad = find_add(squads, "Intercessor Squad");
    ASSERT_TRUE(squad);
    ASSERT_EQ(b.add_unit(Side::A, squad->unit_file), std::nullopt);
    EXPECT_FALSE(b.list(Side::A).roster->warlord);  // not a CHARACTER
    const std::vector<AddUnitView> captains = b.add_list(Side::A, AddUnitFilter{"Captain", "", false});
    const AddUnitView* captain = find_add(captains, "Captain in Terminator Armour");
    ASSERT_TRUE(captain);
    ASSERT_EQ(b.add_unit(Side::A, captain->unit_file), std::nullopt);
    ASSERT_TRUE(b.list(Side::A).roster->warlord);
    EXPECT_EQ(b.list(Side::A).roster->warlord->unit, 1u);
    ASSERT_EQ(b.add_unit(Side::A, captain->unit_file), std::nullopt);
    EXPECT_EQ(b.list(Side::A).roster->warlord->unit, 1u);  // the first stays
}
