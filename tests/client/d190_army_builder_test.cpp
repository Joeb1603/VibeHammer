// D-190 part 33: the army builder's columns (logic/builder_view.hpp): the unit rows, whether the list is legal and played
// in full, the rules a unit brings, and the datasheets to add by type. The screen is drawing code, checked by screenshots.

#include <gtest/gtest.h>

#include <algorithm>
#include <string>

#include "army_builder.hpp"
#include "builder_view.hpp"
#include "test_helpers.hpp"

using namespace wh40k::client;
using wh40k::core::Side;
namespace core = wh40k::core;

namespace {

ArmyBuilder rosters() { return ArmyBuilder(wh40k::test::repo_root(), true); }

const AddRow* find_row(const std::vector<AddGroup>& groups, const std::string& name, std::string* title = nullptr) {
    for (const AddGroup& g : groups) {
        for (const AddRow& r : g.rows) {
            if (r.view.name != name) continue;
            if (title != nullptr) *title = g.title;
            return &r;
        }
    }
    return nullptr;
}

std::size_t unit_named(const ArmyBuilder& b, Side side, const std::string& name) {
    for (std::size_t i = 0; i < b.list(side).units.size(); ++i) {
        if (b.datasheet(side, i)->name == name) return i;
    }
    return b.list(side).units.size();
}

}  // namespace

TEST(D190_ArmyBuilder, ARowHasTheModelsTheWarlordAndWhatWasSettled) {
    ArmyBuilder b = rosters();
    const std::size_t havocs = unit_named(b, Side::A, "Havocs");
    const std::size_t lord = unit_named(b, Side::A, "Chaos Lord");
    ASSERT_LT(havocs, b.list(Side::A).units.size());
    ASSERT_LT(lord, b.list(Side::A).units.size());
    ASSERT_EQ(b.set_reserves(Side::A, havocs, true), std::nullopt);
    const std::vector<UnitRow> rows = unit_rows(b, Side::A, b.problems(Side::A));
    ASSERT_EQ(rows.size(), b.list(Side::A).units.size());
    EXPECT_EQ(rows[havocs].name, "Havocs \u00d75");
    EXPECT_EQ(rows[havocs].notes, "reserves");
    EXPECT_EQ(rows[havocs].points, b.unit_points(Side::A, havocs));
    EXPECT_FALSE(rows[havocs].warlord);
    EXPECT_TRUE(rows[lord].warlord);
    EXPECT_EQ(rows[lord].name, "Chaos Lord");
}

TEST(D190_ArmyBuilder, OnlyRepeatedDatasheetsAreNumbered) {
    ArmyBuilder b = rosters();
    const std::size_t havocs = unit_named(b, Side::A, "Havocs");
    EXPECT_EQ(builder_unit_name(b, Side::A, havocs), "Havocs");
    ASSERT_EQ(b.duplicate_unit(Side::A, havocs), std::nullopt);
    EXPECT_EQ(builder_unit_name(b, Side::A, havocs), "Havocs " + std::to_string(havocs + 1));
    EXPECT_EQ(builder_unit_name(b, Side::A, havocs + 1), "Havocs " + std::to_string(havocs + 2));
}

TEST(D190_ArmyBuilder, AProblemIsOnItsUnitsRowAndInTheVerdict) {
    ArmyBuilder b = rosters();
    EXPECT_EQ(list_verdict(b.problems(Side::A), b.unverified(Side::A), b.coverage(Side::A)).tone, ListVerdict::Tone::Good);
    std::vector<BuilderProblem> problems{{std::size_t{0}, "02.06: unit size 4 outside 5-5"}, {std::nullopt, "25.03: too many"}};
    const std::vector<UnitRow> rows = unit_rows(b, Side::A, problems);
    ASSERT_EQ(rows[0].problems.size(), 1u);
    EXPECT_EQ(rows[0].problems[0], "Unit size 4 outside 5-5 (02.06)");
    EXPECT_TRUE(rows[1].problems.empty());
    const ListVerdict v = list_verdict(problems, {}, {});
    EXPECT_EQ(v.tone, ListVerdict::Tone::Bad);
    EXPECT_EQ(v.text, "2 things to fix before this list can be played.");
}

TEST(D190_ArmyBuilder, AProblemNamesItsUnitOnce) {
    const ArmyBuilder b = rosters();
    const std::size_t havocs = unit_named(b, Side::A, "Havocs");
    EXPECT_EQ(problem_line(b, Side::A, {havocs, "02.06: unit size 4 outside 5-5"}), "Havocs: Unit size 4 outside 5-5 (02.06)");
    EXPECT_EQ(problem_line(b, Side::A, {havocs, "25.04: Havocs must gain a mark"}), "Havocs must gain a mark (25.04)");
    EXPECT_EQ(problem_line(b, Side::A, {std::nullopt, "25.03: too many"}), "Too many (25.03)");
}

TEST(D190_ArmyBuilder, AMarkIsOnItsUnitsRow) {
    ArmyBuilder b = rosters();
    b.set_detachment(Side::A, "Pactbound Zealots", true);
    const std::vector<UnitRow> rows = unit_rows(b, Side::A, {});
    EXPECT_EQ(rows[unit_named(b, Side::A, "Havocs")].notes, "Khorne");
}

TEST(D190_ArmyBuilder, TheVerdictSaysWhatTheEngineDoesNotPlay) {
    EXPECT_EQ(list_verdict({}, {}, {}).text, "The list is legal, and the engine plays every army rule in it.");
    CoverageView c;
    c.stratagems = {"One", "Two"};
    ListVerdict v = list_verdict({}, {}, c);
    EXPECT_EQ(v.tone, ListVerdict::Tone::Note);
    EXPECT_EQ(v.text, "The list is legal; 2 of its rules aren't played yet.");
    // A limit nobody could check (D-146): the list isn't called legal.
    v = list_verdict({}, {{std::nullopt, "25.04: unknown"}}, {});
    EXPECT_EQ(v.text, "The list can be played, and the engine plays every army rule in it. 1 limit couldn't be checked.");
    c.army_rules_off = true;
    EXPECT_EQ(list_verdict({}, {}, c).text, "The list is legal; army rules are switched off for this battle.");
}

TEST(D190_ArmyBuilder, AUnitsRulesComeWithTheArmysFirst) {
    ArmyBuilder b = rosters();
    const std::size_t havocs = unit_named(b, Side::A, "Havocs");
    const std::vector<UnitRuleLine> rules = unit_rule_lines(b.inventory(Side::A), b, Side::A, havocs);
    ASSERT_FALSE(rules.empty());
    EXPECT_EQ(rules.front().name, "Dark Pacts");
    EXPECT_EQ(rules.front().from, "army rule");
    EXPECT_EQ(rule_status_words(rules.front().status), "played by the engine");
    const auto has = [&](const std::string& name, const std::string& from) {
        return std::any_of(rules.begin(), rules.end(),
                           [&](const UnitRuleLine& r) { return r.name == name && r.from == from; });
    };
    EXPECT_TRUE(has("Stabilisation Talons", ""));
    EXPECT_TRUE(std::any_of(rules.begin(), rules.end(), [](const UnitRuleLine& r) { return r.from == "detachment"; }));
    EXPECT_FALSE(has("Lord of Chaos", ""));  // the Chaos Lord's
}

TEST(D190_ArmyBuilder, WhyAUnitCanTakeNoEnhancement) {
    ArmyBuilder b = rosters();
    const std::size_t havocs = unit_named(b, Side::A, "Havocs");
    const std::size_t lord = unit_named(b, Side::A, "Chaos Lord");
    EXPECT_EQ(no_enhancement_reason(b, Side::A, havocs, b.enhancement_options(Side::A, havocs)),
              "Havocs can't take one: only a CHARACTER unit can.");
    EXPECT_EQ(no_enhancement_reason(b, Side::A, lord, b.enhancement_options(Side::A, lord)), "");
    const ArmyBuilder plain(wh40k::test::repo_root());  // the stock lists without their rosters (format 1)
    EXPECT_EQ(no_enhancement_reason(plain, Side::A, 0, plain.enhancement_options(Side::A, 0)),
              "Muster the list as a roster to give enhancements.");
}

TEST(D190_ArmyBuilder, TheDatasheetsAreGroupedByTypeWithTheAlliesApart) {
    ArmyBuilder b = rosters();
    const std::vector<AddGroup> all = add_groups(b, Side::A, {});
    ASSERT_FALSE(all.empty());
    EXPECT_EQ(all.front().title, "BATTLELINE");
    EXPECT_EQ(all.back().title, "ALLIES");
    std::string title;
    const AddRow* legionaries = find_row(all, "Legionaries", &title);
    ASSERT_NE(legionaries, nullptr);
    EXPECT_EQ(title, "BATTLELINE");
    EXPECT_NE(legionaries->points.find("\u2013"), std::string::npos) << legionaries->points;  // 5 to 10 models
    ASSERT_NE(find_row(all, "Chaos Lord", &title), nullptr);
    EXPECT_EQ(title, "CHARACTERS");
    std::size_t rows = 0;
    for (const AddGroup& g : all) rows += g.rows.size();
    EXPECT_EQ(rows, b.add_list(Side::A, {}).size());  // each datasheet once
    // The Allies chip keeps only them.
    const std::vector<AddGroup> allies = add_groups(b, Side::A, AddUnitFilter{"", kAlliesFilter, false});
    ASSERT_EQ(allies.size(), 1u);
    EXPECT_EQ(allies.front().rows.size(), all.back().rows.size());
}

TEST(D190_ArmyBuilder, WhyADatasheetCannotBeAdded) {
    ArmyBuilder b = rosters();
    const std::string lord = b.list(Side::A).units[unit_named(b, Side::A, "Chaos Lord")].unit_file;
    while (b.add_unit(Side::A, lord) == std::nullopt) {
    }
    const std::vector<AddGroup> groups = add_groups(b, Side::A, {});
    EXPECT_EQ(find_row(groups, "Chaos Lord")->short_reason, "limit reached");
    // The list is over its points now, which stops nobody adding: it is said on the row.
    const AddRow* legionaries = find_row(groups, "Legionaries");
    EXPECT_EQ(legionaries->short_reason, "");
    EXPECT_TRUE(legionaries->over);
}

TEST(D190_ArmyBuilder, ALoneLeadersBadgeIsItsInitial) {
    GroupView g;
    g.count = 1;
    ModelTypeView t;
    t.name = "Havoc Champion";
    t.max = 1;
    EXPECT_EQ(group_badge(g, t), "C");
    t.max = 4;
    EXPECT_EQ(group_badge(g, t), "1");
    g.count = 4;
    EXPECT_EQ(group_badge(g, t), "4");
}

TEST(D190_ArmyBuilder, TheChipsReadAsGroups) {
    EXPECT_EQ(filter_chip("Character"), "Characters");
    EXPECT_EQ(filter_chip("Battleline"), "Battleline");
    EXPECT_EQ(filter_chip("Epic Hero"), "Epic Heroes");
}

TEST(D190_ArmyBuilder, ADatasheetTheDetachmentsLeaveOutIsNotInThisArmy) {
    ArmyBuilder b = rosters();
    // Renegade Warband cannot include the cult units (25.04).
    const std::vector<std::string> now = b.list(Side::A).roster->detachments;
    for (const std::string& d : now) ASSERT_EQ(b.set_detachment(Side::A, d, false), std::nullopt);
    ASSERT_EQ(b.set_detachment(Side::A, "Renegade Warband", true), std::nullopt);
    const std::vector<AddGroup> groups = add_groups(b, Side::A, {});
    const AddRow* plague = find_row(groups, "Plague Marines");
    ASSERT_NE(plague, nullptr);
    ASSERT_TRUE(plague->view.refusal);
    EXPECT_EQ(plague->short_reason, "not in this army") << *plague->view.refusal;
}

TEST(D190_ArmyBuilder, AFilterTheListDoesNotOfferIsDropped) {
    const std::vector<std::string> offered{"Character", "Monster"};
    EXPECT_EQ(kept_filter("Monster", offered, true), "Monster");
    EXPECT_EQ(kept_filter("Swarm", offered, true), "");
    EXPECT_EQ(kept_filter("", offered, true), "");
    EXPECT_EQ(kept_filter(kAlliesFilter, offered, true), kAlliesFilter);
    EXPECT_EQ(kept_filter(kAlliesFilter, offered, false), "");  // a format-1 list has no Allies chip
}

TEST(D190_ArmyBuilder, AChosenOptionsWeaponsAreNotAlsoFixed) {
    // The option's name isn't its weapon's: "2 heavy bolters" gives Heavy bolter.
    GroupView g;
    g.weapons = {"Armoured tracks", "Heavy bolter", "Heavy bolter"};
    SlotView sponsons;
    sponsons.options = {OptionView{"None", 0, std::nullopt, {}}, OptionView{"2 heavy bolters", 0, std::nullopt, {"Heavy bolter"}}};
    sponsons.chosen = 1;
    SlotView one;  // nothing to choose
    one.options = {OptionView{"Armoured tracks", 0, std::nullopt, {"Armoured tracks"}}};
    one.chosen = 0;
    g.slots = {sponsons, one};
    EXPECT_TRUE(is_choice(sponsons));
    EXPECT_FALSE(is_choice(one));
    EXPECT_EQ(fixed_weapons(g), (std::vector<std::string>{"Armoured tracks", "Heavy bolter"}));  // its own one stays
    // As a datasheet has it.
    ArmyBuilder b = rosters();
    ASSERT_EQ(b.add_unit(Side::A, "data/units/chaos_chaos_space_marines/chaos_predator_destructor.json"), std::nullopt);
    const std::size_t unit = *b.selected_unit();
    const std::vector<GroupView> groups = b.groups(Side::A, unit);
    ASSERT_EQ(groups.size(), 1u);
    for (std::size_t s = 0; s < groups[0].slots.size(); ++s) {
        for (std::size_t o = 0; o < groups[0].slots[s].options.size(); ++o) {
            if (groups[0].slots[s].options[o].name != "2 heavy bolters") continue;
            const std::vector<std::string> before = fixed_weapons(b.groups(Side::A, unit)[0]);
            ASSERT_EQ(b.set_option(Side::A, unit, 0, s, o), std::nullopt);
            EXPECT_EQ(fixed_weapons(b.groups(Side::A, unit)[0]), before);
            return;
        }
    }
    FAIL() << "no \"2 heavy bolters\" option";
}
