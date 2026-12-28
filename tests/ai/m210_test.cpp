// M210 (D-240): the bot's lists with the Astra Militarum's own Declare Battle Formations rules: the attach plan joins a
// free Loyal Protector to a COMMAND SQUAD (it must join one, so the list is illegal until it does) and gives a unit with
// Unit Composition its second Leader unit; a random roster has no Loyal Protector left out of the battle.

#include "support/astra_fixtures.hpp"

#include <map>

#include "attach_plan.hpp"
#include "core/data/attachment.hpp"
#include "core/data/random_roster.hpp"

using namespace astra;
using namespace wh40k::ai;

namespace {

const Faction& guard() { return *find_faction(factions().all, kAM); }

std::string first_problem(const ArmyList& l) {
    const std::vector<ArmyProblem> ps = army_problems(l, guard(), factions().resolve);
    return ps.empty() ? std::string() : ps.front().reason;
}

const Datasheet& sheet_of(const ArmyUnit& u) {
    static std::map<std::string, Datasheet> sheets;
    const auto it = sheets.find(u.unit_file);
    return it != sheets.end() ? it->second : sheets.emplace(u.unit_file, factions().resolve(u.unit_file)).first->second;
}

}  // namespace

TEST(M210_AttachPlan, AFreeLoyalProtectorIsJoinedToACommandSquadAndTwoLeadersLeadOneUnit) {
    const ArmyList free = list_with({am("cadian_shock_troops", 20.0f), am("cadian_command_squad", 20.0f),
                                     am("ogryn_bodyguard", 20.0f)},
                                    "Combined Arms");
    EXPECT_TRUE(has(first_problem(free), "must join")) << first_problem(free);
    const ArmyList planned = attach_leaders(free, guard(), factions().resolve);
    EXPECT_EQ(first_problem(planned), std::string());
    EXPECT_EQ(planned.units[3].attached_to, std::optional<std::size_t>(2));
    // The Castellan (0) and the Command Squad (2) both lead the Shock Troops (1): D-240's two Leader units.
    EXPECT_EQ(planned.units[0].attached_to, std::optional<std::size_t>(1));
    EXPECT_EQ(planned.units[2].attached_to, std::optional<std::size_t>(1));
}

TEST(M210_AttachPlan, ALoyalProtectorWithNoCommandSquadLeftToJoinStaysFree) {
    // One COMMAND SQUAD has one Loyal Protector joined to it at most: the other takes no part in the battle.
    const ArmyList free = list_with({am("cadian_shock_troops", 20.0f), am("cadian_command_squad", 20.0f),
                                     am("ogryn_bodyguard", 20.0f), am("ogryn_bodyguard", 20.0f)},
                                    "Combined Arms");
    EXPECT_TRUE(has(first_problem(free), "must join")) << first_problem(free);
    const ArmyList planned = attach_leaders(free, guard(), factions().resolve);
    EXPECT_EQ(first_problem(planned), std::string());
    EXPECT_EQ(planned.units[3].attached_to, std::optional<std::size_t>(2));
    EXPECT_EQ(planned.units[4].attached_to, std::nullopt);
}

TEST(M210_RandomRoster, EveryLoyalProtectorDrawnIsJoinedAndTheRosterIsLegal) {
    int drawn = 0;
    for (std::uint64_t seed = 1; seed <= 60 && drawn < 3; ++seed) {
        const ArmyList l = random_roster_army(guard(), factions().resolve, seed, BattleSize::StrikeForce);
        for (const ArmyUnit& u : l.units) {
            const Datasheet& ds = sheet_of(u);
            if (std::find(ds.keywords.begin(), ds.keywords.end(), "Loyal Protector") == ds.keywords.end()) continue;
            ++drawn;
            ASSERT_TRUE(u.attached_to.has_value()) << seed;
            EXPECT_EQ(first_problem(l), std::string()) << seed;
        }
    }
    EXPECT_GE(drawn, 1);
}
