// M182b (D-202): the bot's attach plan (attach_leaders, D-109, D-144) with a Leader the army makes Support (D-199's
// LS2, Captain of the Honour Guard: Cato Sicarius is Support while the army includes Marneus Calgar). 25.04 "Each
// support unit in your roster must be attached to a bodyguard unit", so a list with Cato and Calgar both free is
// illegal only for Cato's 25.04: the plan attaches such a unit first (to the bodyguard with the most points it can
// lead, the list then legal) and its other leaders as before; roles are core's (roster_role_sheets), never a
// datasheet's name. Without Calgar, Cato is an ordinary Leader (19.01, 24.22). Every list without such a rule is
// planned as before.
//
// The data gives Cato one bodyguard, Victrix Honour Guard, which has no list-building data (D-200), so no roster can
// attach him: the tests that plan his attachment widen his datasheet's bodyguards with Intercessor Squad (a stand-in
// pairing, through the resolver both the plan and army_problems read), and one test checks the data as it is.

#include <gtest/gtest.h>

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "attach_plan.hpp"
#include "core/data/army_list.hpp"
#include "core/data/attachment.hpp"
#include "core/data/catalogue.hpp"
#include "core/data/datasheet.hpp"
#include "core/data/faction_index.hpp"
#include "core/data/load_error.hpp"
#include "core/data/muster.hpp"
#include "core/data/random_roster.hpp"
#include "core/data/scenario_loader.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::ai;

namespace {

const std::string kUM = "imperium_ultramarines";

const Faction& ultramarines() {
    static const Faction f = [] {
        const auto root = wh40k::test::repo_root();
        const std::vector<FactionIndexEntry> index = faction_index(root, load_factions(root));
        const FactionIndexEntry* e = find_index_entry(index, kUM);
        if (e == nullptr) throw DataError("no faction " + kUM);
        return catalogue_faction(root, *e);
    }();
    return f;
}

const DatasheetResolver& data_resolver() {
    static const DatasheetResolver r = caching_datasheet_resolver(wh40k::test::repo_root());
    return r;
}

// The datasheet the catalogue offers by `name` (a hidden entry of the same name comes first in some catalogues: Marneus
// Calgar's in the Ultramarines').
std::string path_of(const std::string& name) {
    for (const CatalogueDatasheet& d : ultramarines().loaded.data->datasheets) {
        if (d.name == name && d.path) return *d.path;
    }
    throw DataError("no datasheet " + name + " in " + kUM);
}

// The data's datasheets, Cato Sicarius's bodyguards widened with Intercessor Squad (the stand-in pairing).
DatasheetResolver stand_in_resolver() {
    const std::string cato = path_of("Cato Sicarius");
    const DatasheetResolver base = data_resolver();
    return [base, cato](const std::string& file) {
        Datasheet ds = base(file);
        if (file == cato) ds.bodyguards.push_back("Intercessor Squad");
        return ds;
    };
}

ArmyUnit unit_named(const std::string& name) {
    const std::string path = path_of(name);
    const std::optional<ArmyUnit> u = default_unit(data_resolver()(path), path);
    if (!u) throw DataError("no default unit of " + name);
    return *u;
}

// A Strike Force Gladius Task Force roster of the named units, the first unit's first model the Warlord.
ArmyList roster(const std::vector<std::string>& names) {
    const Catalogue& c = *ultramarines().loaded.data;
    ArmyList l{"M182b", kUM, {}, BattleSize::StrikeForce, std::nullopt};
    for (const std::string& n : names) l.units.push_back(unit_named(n));
    const std::vector<std::string> dets{"Gladius Task Force"};
    l.roster = ArmyRoster{army_faction_keywords(c).front(), dets,
                          available_dispositions(c, std::span<const std::string>(dets)).front(),
                          ArmyWarlord{0, l.units[0].models.front().type}};
    return l;
}

// Each unit's role in the army (core's roster_role_sheets): Leader, Support or none.
std::vector<std::optional<AttachedRole>> roles(const ArmyList& l, const DatasheetResolver& resolve) {
    std::vector<Datasheet> sheets;
    for (const ArmyUnit& u : l.units) sheets.push_back(resolve(u.unit_file));
    std::vector<const Datasheet*> ptrs;
    for (const Datasheet& s : sheets) ptrs.push_back(&s);
    std::vector<std::optional<AttachedRole>> out;
    const Faction& f = ultramarines();
    for (const Datasheet& s : roster_role_sheets(*f.loaded.data, f.loaded.records.get(), l, ptrs)) {
        out.push_back(leader_role(s));
    }
    return out;
}

std::string first_problem(const ArmyList& l, const DatasheetResolver& resolve) {
    const std::vector<ArmyProblem> ps = army_problems(l, ultramarines(), resolve);
    return ps.empty() ? std::string() : ps.front().reason;
}

}  // namespace

TEST(M182b_AttachPlan, CatoWithCalgarIsAttachedAsSupportAndCalgarLeads) {
    // D-199 (LS2), 25.04, 19.01: Calgar (0, the Warlord), Cato (1) and two Intercessor Squads (2, 3), every one free.
    const DatasheetResolver resolve = stand_in_resolver();
    const ArmyList free = roster({"Marneus Calgar", "Cato Sicarius", "Intercessor Squad", "Intercessor Squad"});
    ASSERT_EQ(roles(free, resolve)[1], std::optional<AttachedRole>(AttachedRole::Support));
    ASSERT_EQ(roles(free, resolve)[0], std::optional<AttachedRole>(AttachedRole::Leader));
    // Illegal as given only for Cato's 25.04 (a support unit attached).
    const std::vector<ArmyProblem> given = army_problems(free, ultramarines(), resolve);
    ASSERT_EQ(given.size(), 1u) << given.front().reason;
    EXPECT_EQ(given.front().unit, std::optional<std::size_t>(1));
    const ArmyList planned = attach_leaders(free, ultramarines(), resolve);
    EXPECT_EQ(first_problem(planned, resolve), "");
    // Cato attached first, to the first of the two (same points); then Calgar, in list order, to the same squad: one
    // Leader with one Support (19.01), not two Leaders.
    EXPECT_EQ(planned.units[1].attached_to, std::optional<std::size_t>(2));
    EXPECT_EQ(planned.units[0].attached_to, std::optional<std::size_t>(2));
    EXPECT_FALSE(planned.units[2].attached_to.has_value());
    EXPECT_FALSE(planned.units[3].attached_to.has_value());
    EXPECT_EQ(roles(planned, resolve)[1], std::optional<AttachedRole>(AttachedRole::Support));
    // The plan is deterministic and a planned list is kept.
    EXPECT_EQ(attach_leaders(free, ultramarines(), resolve), planned);
    EXPECT_EQ(attach_leaders(planned, ultramarines(), resolve), planned);
}

TEST(M182b_AttachPlan, CalgarLeadsTheSquadThePlayerAttachedCatoTo) {
    // A list the player made legal (Cato attached to the one squad): Calgar joins him there as its Leader, which the
    // checks allow only because the army makes Cato Support (19.01: one Leader and one Support).
    const DatasheetResolver resolve = stand_in_resolver();
    ArmyList l = roster({"Marneus Calgar", "Cato Sicarius", "Intercessor Squad"});
    l.units[1].attached_to = 2;
    ASSERT_EQ(first_problem(l, resolve), "");
    const ArmyList planned = attach_leaders(l, ultramarines(), resolve);
    EXPECT_EQ(planned.units[0].attached_to, std::optional<std::size_t>(2));
    EXPECT_EQ(planned.units[1].attached_to, std::optional<std::size_t>(2));
    EXPECT_EQ(first_problem(planned, resolve), "");
}

TEST(M182b_AttachPlan, CatoIsAttachedWhenAnotherLeaderTakesTheOnlySquad) {
    // A Chaplain (0, the Warlord) before Cato and Calgar, one Intercessor Squad (3): Cato must be attached (25.04) and
    // is; the Chaplain, first in list order, leads the squad; Calgar finds no free bodyguard and stays free.
    const DatasheetResolver resolve = stand_in_resolver();
    const ArmyList free = roster({"Chaplain", "Cato Sicarius", "Marneus Calgar", "Intercessor Squad"});
    const ArmyList planned = attach_leaders(free, ultramarines(), resolve);
    EXPECT_EQ(first_problem(planned, resolve), "");
    EXPECT_EQ(planned.units[1].attached_to, std::optional<std::size_t>(3));
    EXPECT_EQ(planned.units[0].attached_to, std::optional<std::size_t>(3));
    EXPECT_FALSE(planned.units[2].attached_to.has_value());
}

TEST(M182b_AttachPlan, WithoutCalgarCatoIsAnOrdinaryLeader) {
    // 24.22, 19.01: no Calgar, so Cato is a Leader: never a second Leader of the squad the Chaplain leads.
    const DatasheetResolver resolve = stand_in_resolver();
    const ArmyList one = roster({"Chaplain", "Cato Sicarius", "Intercessor Squad"});
    ASSERT_EQ(roles(one, resolve)[1], std::optional<AttachedRole>(AttachedRole::Leader));
    ASSERT_EQ(first_problem(one, resolve), "");  // a free Leader is legal
    const ArmyList planned_one = attach_leaders(one, ultramarines(), resolve);
    EXPECT_EQ(planned_one.units[0].attached_to, std::optional<std::size_t>(2));
    EXPECT_FALSE(planned_one.units[1].attached_to.has_value());
    EXPECT_EQ(first_problem(planned_one, resolve), "");
    // With a second squad he leads it, as before.
    const ArmyList two = roster({"Chaplain", "Cato Sicarius", "Intercessor Squad", "Intercessor Squad"});
    const ArmyList planned_two = attach_leaders(two, ultramarines(), resolve);
    EXPECT_EQ(planned_two.units[0].attached_to, std::optional<std::size_t>(2));
    EXPECT_EQ(planned_two.units[1].attached_to, std::optional<std::size_t>(3));
    EXPECT_EQ(roles(planned_two, resolve)[1], std::optional<AttachedRole>(AttachedRole::Leader));
    EXPECT_EQ(first_problem(planned_two, resolve), "");
}

TEST(M182b_AttachPlan, TheDataGivesCatoOnlyTheVictrixHonourGuard) {
    // The data as it is: Cato leads only Victrix Honour Guard, which rosters can take since M181d gave it list building
    // (D-203). Without Calgar he stays a free Leader (legal); with Calgar and no Victrix Honour Guard the list is illegal
    // (25.04) and kept as given, as every illegal list (D-109); with them, the plan attaches him (D-202).
    const DatasheetResolver& resolve = data_resolver();
    const Datasheet cato = resolve(path_of("Cato Sicarius"));
    EXPECT_EQ(cato.bodyguards, std::vector<std::string>{"Victrix Honour Guard"});
    EXPECT_TRUE(resolve(path_of("Victrix Honour Guard")).list_building.has_value());
    const ArmyList alone = roster({"Chaplain", "Cato Sicarius", "Intercessor Squad", "Intercessor Squad"});
    const ArmyList planned = attach_leaders(alone, ultramarines(), resolve);
    EXPECT_FALSE(planned.units[1].attached_to.has_value());
    EXPECT_EQ(first_problem(planned, resolve), "");
    const ArmyList with = roster({"Marneus Calgar", "Cato Sicarius", "Intercessor Squad"});
    ASSERT_NE(first_problem(with, resolve), "");
    EXPECT_EQ(attach_leaders(with, ultramarines(), resolve), with);
    const ArmyList guarded = roster({"Marneus Calgar", "Cato Sicarius", "Intercessor Squad", "Victrix Honour Guard"});
    const ArmyList attached = attach_leaders(guarded, ultramarines(), resolve);
    EXPECT_EQ(attached.units[1].attached_to, std::optional<std::size_t>(3));
    EXPECT_EQ(first_problem(attached, resolve), "");
}

TEST(M182b_AttachPlan, ACalgarListIllegalForOtherReasonsIsKept) {
    // Only 25.04 of a unit the army makes Support is planned away: a list over the points too is kept as given.
    const DatasheetResolver resolve = stand_in_resolver();
    ArmyList l = roster({"Marneus Calgar", "Cato Sicarius", "Intercessor Squad"});
    l.battle_size = BattleSize::Incursion;
    for (int i = 0; i < 6; ++i) l.units.push_back(unit_named("Intercessor Squad"));
    ASSERT_GT(army_problems(l, ultramarines(), resolve).size(), 1u);
    EXPECT_EQ(attach_leaders(l, ultramarines(), resolve), l);
}

TEST(M182b_AttachPlan, RandomUltramarinesRostersStayLegal) {
    // D-144: random rosters attach every support unit or leave it out, a Leader the army makes Support too (D-199); the
    // plan keeps each legal. With the data as it is Cato is drawn only as a free Leader (no bodyguard of his can be
    // taken).
    const DatasheetResolver& resolve = data_resolver();
    for (std::uint64_t seed = 1; seed <= 12; ++seed) {
        const ArmyList l = random_roster_army(ultramarines(), resolve, seed, BattleSize::StrikeForce);
        ASSERT_EQ(first_problem(l, resolve), "") << seed;
        EXPECT_EQ(first_problem(attach_leaders(l, ultramarines(), resolve), resolve), "") << seed;
    }
}

TEST(M182b_AttachPlan, ARandomRosterWithCatoAndCalgarIsLegalAndKeptLegal) {
    // With the stand-in pairing, the first seed that draws both (a search, so a data change that alters the draws doesn't
    // break it; M185 and M221 changed the draws): Cato is attached as Support
    // (25.04), and the plan keeps the roster legal, Calgar led to a bodyguard if one is free.
    const DatasheetResolver resolve = stand_in_resolver();
    ArmyList l;
    std::optional<std::size_t> calgar;
    std::optional<std::size_t> cato;
    for (std::uint64_t seed = 1; seed <= 3000 && !(calgar && cato); ++seed) {
        l = random_roster_army(ultramarines(), resolve, seed, BattleSize::StrikeForce);
        calgar.reset();
        cato.reset();
        for (std::size_t i = 0; i < l.units.size(); ++i) {
            if (l.units[i].unit_file == path_of("Marneus Calgar")) calgar = i;
            if (l.units[i].unit_file == path_of("Cato Sicarius")) cato = i;
        }
    }
    ASSERT_TRUE(calgar && cato) << "no seed up to 3000 draws both";
    EXPECT_EQ(first_problem(l, resolve), "");
    EXPECT_TRUE(l.units[*cato].attached_to.has_value());
    EXPECT_EQ(roles(l, resolve)[*cato], std::optional<AttachedRole>(AttachedRole::Support));
    const ArmyList planned = attach_leaders(l, ultramarines(), resolve);
    EXPECT_EQ(first_problem(planned, resolve), "");
    EXPECT_EQ(planned.units[*cato].attached_to, l.units[*cato].attached_to);  // a list's own attachments are kept
}
