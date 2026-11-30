// M103 (D-105): the client shows the typed unit core abilities: each one's label as the datasheet writes it, its help
// (the rule, in plain words, with its number) and that it is not applied yet; a datasheet's own ability gets none.

#include <gtest/gtest.h>

#include <algorithm>
#include <optional>
#include <string>
#include <vector>

#include "core/model/unit_ability.hpp"
#include "datasheet_view.hpp"
#include "rules_help.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::client;

namespace {

bool plain_ascii(const std::string& s) {
    return std::all_of(s.begin(), s.end(), [](char c) { return static_cast<unsigned char>(c) < 128; });
}

const DatasheetAbility* find(const DatasheetView& v, std::string_view name) {
    for (const DatasheetAbility& a : v.abilities) {
        if (a.name == name) return &a;
    }
    return nullptr;
}

const Unit& unit_named(const GameState& gs, std::string_view name) {
    for (const Unit& u : gs.units) {
        if (u.name == name) return u;
    }
    ADD_FAILURE() << "no unit " << name;
    return gs.units.front();
}

}  // namespace

// M104 (D-106): Feel No Pain and Deadly Demise are applied since M104 (M104_UnitAbilityHelp); M105 (D-107): Fights
// First, Lone Operative and Stealth since M105 (M105_UnitAbilityHelp); M106 (D-108): Infiltrators and Scouts since M106
// (M106_UnitAbilityHelp); M107 (D-109): Leader and Support since M107 (M107_UnitAbilityHelp); M110 (D-112): Deep Strike
// since M110 (M110_Help); M111 (D-113): Firing Deck since M111 (M111_Help); M113 (D-115): Hover since M113 (M113_Help);
// M115 (D-117): Super-Heavy Walker since M115 (M115_Help); M117 (D-119): Damaged since M117 (M117_Help): every core
// ability is applied, so only the unreadable forms are not in the game.
TEST(M103_UnitAbilityHelp, EveryCoreAbilityHasPlainHelpWithItsRuleAndIsNotInTheGameYet) {
    for (const char* name : {"Feel No Pain 5+*", "Deadly Demise"}) {
        const std::optional<UnitAbility> a = parse_unit_ability(name);
        ASSERT_TRUE(a.has_value()) << name;
        const HelpEntry h = unit_ability_help(*a);
        EXPECT_EQ(h.title, name);
        EXPECT_EQ(h.rule, rule_number(*a)) << name;
        EXPECT_FALSE(h.in_this_game) << name;
        EXPECT_FALSE(h.summary.empty()) << name;
        EXPECT_TRUE(plain_ascii(h.summary)) << h.summary;  // D-034: the font has no other glyphs
        EXPECT_NE(h.summary.find("Not applied in this game yet."), std::string::npos) << name;
    }
}

TEST(M103_UnitAbilityHelp, TheHelpUsesTheAbilitysNumber) {
    EXPECT_NE(unit_ability_help(*parse_unit_ability("Feel No Pain 5+")).summary.find("on a 5+"), std::string::npos);
    EXPECT_NE(unit_ability_help(*parse_unit_ability("Scouts 8\"")).summary.find("up to 8\""), std::string::npos);
    EXPECT_NE(unit_ability_help(*parse_unit_ability("Deadly Demise D3")).summary.find("D3 mortal wounds (rolled for each "
                                                                                     "unit)"),
              std::string::npos);
    EXPECT_NE(unit_ability_help(*parse_unit_ability("Deadly Demise 1")).summary.find("1 mortal wounds,"),
              std::string::npos);
    EXPECT_NE(unit_ability_help(*parse_unit_ability("Lone Operative")).summary.find("more than 12\""),
              std::string::npos);
    EXPECT_NE(unit_ability_help(*parse_unit_ability("Firing Deck 2")).summary.find("up to 2 of their models"),
              std::string::npos);
    EXPECT_NE(unit_ability_help(*parse_unit_ability("Deadly Demise")).summary.find("can't read"), std::string::npos);
}

TEST(M103_Datasheet, CoreAbilitiesShowTheirXAndHelp) {
    const GameState gs = wh40k::test::load_rosters_scenario();
    const DatasheetView tyrant = datasheet_view(unit_named(gs, "Hive Tyrant"));
    const DatasheetAbility* dd = find(tyrant, "Deadly Demise D3");
    ASSERT_NE(dd, nullptr);
    ASSERT_TRUE(dd->help.has_value());
    EXPECT_EQ(dd->help->rule, "24.08");
    EXPECT_EQ(dd->help->title, "Deadly Demise D3");
    const DatasheetAbility* synapse = find(tyrant, "Synapse");
    ASSERT_NE(synapse, nullptr);
    EXPECT_FALSE(synapse->help.has_value());  // a datasheet's own ability
    const DatasheetView genestealers = datasheet_view(unit_named(gs, "Genestealers"));
    const DatasheetAbility* scouts = find(genestealers, "Scouts 8\"");
    ASSERT_NE(scouts, nullptr);
    ASSERT_TRUE(scouts->help.has_value());
    EXPECT_EQ(scouts->help->rule, "24.31");
    EXPECT_EQ(find(genestealers, "Stealth"), nullptr);  // hidden without Chameleonic (D-105)
}

TEST(M103_Datasheet, TheV1UnitsHaveNoCoreAbilityHelp) {
    const GameState gs = wh40k::test::load_v1_scenario();
    for (const Unit& u : gs.units) {
        for (const DatasheetAbility& a : datasheet_view(u).abilities) EXPECT_FALSE(a.help.has_value()) << a.name;
    }
}
