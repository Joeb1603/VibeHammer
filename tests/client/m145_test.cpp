// M145 (D-147): the pre-game notice, the datasheet window's labels, the builder's "Army rules" checkbox and its
// coverage line from the rules inventory, and the --army-rules / --open-notice flags.

#include <gtest/gtest.h>

#include <algorithm>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "army_builder.hpp"
#include "core/data/army_list.hpp"
#include "core/data/rules_inventory.hpp"
#include "core/serialization/json.hpp"
#include "datasheet_view.hpp"
#include "launch_options.hpp"
#include "pregame_notice.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::client;
using wh40k::test::repo_root;

namespace {

// The stock Strike Force lists, mustered (format 2), in a custom battle with army rules on or off.
GameState stock_battle(bool army_rules) {
    ArmyBuilder b(repo_root());
    b.set_battle_size(BattleSize::StrikeForce);
    EXPECT_EQ(b.start_roster(Side::A), std::nullopt);
    EXPECT_EQ(b.start_roster(Side::B), std::nullopt);
    b.set_army_rules(army_rules);
    return b.battle_state();
}

const Unit& unit_named(const GameState& gs, const std::string& name) {
    for (const std::vector<Unit>* list : {&gs.units, &gs.undeployed, &gs.reserves}) {
        for (const Unit& u : *list) {
            if (u.name == name) return u;
        }
    }
    throw std::runtime_error("no unit " + name);
}

const DatasheetAbility* find_ability(const DatasheetView& v, const std::string& name) {
    const auto it = std::find_if(v.abilities.begin(), v.abilities.end(),
                                 [&name](const DatasheetAbility& a) { return a.name == name; });
    return it == v.abilities.end() ? nullptr : &*it;
}

}  // namespace

// ---- the builder's checkbox ----

TEST(M145_Builder, ArmyRulesAreOnByDefaultAndTheBattleCarriesTheInventory) {
    ArmyBuilder b(repo_root());
    EXPECT_TRUE(b.army_rules());
    EXPECT_TRUE(b.setup().army_rules);
    const GameState on = b.battle_state();
    ASSERT_TRUE(on.army_rules);
    EXPECT_EQ(on.army_rules->sides[0], b.inventory(Side::A));
    EXPECT_EQ(on.army_rules->sides[1], b.inventory(Side::B));
    EXPECT_TRUE(b.battle_scenario().contains("army_rules"));
    b.set_army_rules(false);
    EXPECT_FALSE(b.battle_state().army_rules);
    EXPECT_FALSE(b.battle_scenario().contains("army_rules"));
}

TEST(M145_Builder, AMissionPackBattleCarriesItToo) {
    ArmyBuilder b(repo_root());
    ASSERT_EQ(b.start_roster(Side::A), std::nullopt);
    ASSERT_EQ(b.start_roster(Side::B), std::nullopt);
    ASSERT_EQ(b.use_mission_pack(), std::nullopt);
    ASSERT_TRUE(b.can_start()) << b.start_problem().value_or("");
    const GameState gs = b.battle_state();
    ASSERT_TRUE(gs.army_rules);
    EXPECT_EQ(gs.army_rules->sides[0], b.inventory(Side::A));
}

TEST(M145_Builder, TheCoverageLineCountsFromTheInventory) {
    ArmyBuilder b(repo_root());
    b.set_battle_size(BattleSize::StrikeForce);
    ASSERT_EQ(b.start_roster(Side::B), std::nullopt);
    const CoverageView c = b.coverage(Side::B);
    const SideInventory inv = b.inventory(Side::B);
    EXPECT_EQ(c.applied, inv.applied());
    std::size_t listed = c.army_rules.size() + c.abilities.size() + c.detachment_rules.size() + c.enhancements.size() +
                         c.stratagems.size();
    // Each name once: no more than the rules not applied.
    EXPECT_LE(listed, static_cast<std::size_t>(inv.not_applied()));
    // M146 (D-148): Synapse is applied by its record, so it is no longer listed.
    EXPECT_EQ(std::find(c.army_rules.begin(), c.army_rules.end(), "Synapse"), c.army_rules.end());
    // Invasion Fleet's six, of which M149 (D-151) applies three (Adrenal Surge, Rapid Regeneration, Endless Swarm),
    // M150 (D-152) one more (Overrun) and M151 (D-153) the last two (Death Frenzy, Predatory Imperative).
    EXPECT_TRUE(c.stratagems.empty());
    EXPECT_EQ(c.line, "The engine plays all of this list.");
    // A faction with no records counts its stratagems not applied.
    ASSERT_EQ(b.set_faction(Side::B, "genestealer_cults"), std::nullopt);
    ASSERT_EQ(b.start_roster(Side::B), std::nullopt);
    const RosterView v = b.roster_view(Side::B);
    ASSERT_FALSE(v.detachments.empty());
    ASSERT_EQ(b.set_detachment(Side::B, v.detachments.front().name, true), std::nullopt);
    const CoverageView gsc = b.coverage(Side::B);
    EXPECT_FALSE(gsc.stratagems.empty());
    EXPECT_NE(gsc.line.find(std::to_string(gsc.stratagems.size()) + " stratagems"), std::string::npos) << gsc.line;
    EXPECT_NE(gsc.line.find("not applied:"), std::string::npos) << gsc.line;
}

// ---- the pre-game notice ----

TEST(M145_Notice, WithArmyRulesOffItSaysOnlyTheCoreRulesArePlayed) {
    const PregameNotice n = pregame_notice(stock_battle(false));
    EXPECT_FALSE(n.army_rules);
    EXPECT_NE(n.summary.find("only the core rules are played"), std::string::npos) << n.summary;
    for (const NoticeSide& s : n.sides) {
        EXPECT_TRUE(s.army.empty());
        EXPECT_TRUE(s.units.empty());
    }
}

TEST(M145_Notice, WithArmyRulesOnItListsEachSidesRulesNotApplied) {
    // M151 (D-153): every rule of the stock lists is applied, so nothing is listed...
    for (const NoticeSide& s : pregame_notice(stock_battle(true)).sides) {
        EXPECT_TRUE(s.army.empty()) << s.title;
        EXPECT_TRUE(s.units.empty()) << s.title;
    }
    // ... so the stock battle with a few rules marked not applied (as before M151) is listed instead.
    nlohmann::json j = stock_battle(true);
    for (const char* side : {"A", "B"}) {
        for (nlohmann::json& r : j.at("army_rules").at(side).at("rules")) {
            const std::string name = r.at("name").get<std::string>();
            if (name == "BLACK CRUSADE" || name == "DEATH FRENZY" || name == "PREDATORY IMPERATIVE" ||
                name == "Damaged: 1-5 Wounds Remaining") {
                r["status"] = "not_applied";
                r["reason"] = "D-147: no record yet";
            }
        }
    }
    const GameState gs = j.get<GameState>();
    const PregameNotice n = pregame_notice(gs);
    ASSERT_TRUE(n.army_rules);
    for (const Side side : {Side::A, Side::B}) {
        const NoticeSide& s = n.sides[side_index(side)];
        const SideInventory& inv = gs.army_rules->sides[side_index(side)];
        EXPECT_EQ(s.title.rfind(side == Side::A ? "Side A" : "Side B", 0), 0u) << s.title;
        EXPECT_NE(s.applied.find(std::to_string(inv.applied()) + " rules applied"), std::string::npos) << s.applied;
        EXPECT_FALSE(s.army.empty());
        // M148 (D-150): every rule of the CSM stock list's units is applied (Chance for Glory and Despoilers by their
        // records), so Side A lists no unit; the Tyranids list the Tyrannofex's Damaged (marked not applied above).
        EXPECT_EQ(s.units.empty(), side == Side::A);
        for (const NoticeRule& r : s.army) EXPECT_FALSE(r.reason.empty()) << r.name;
        for (const NoticeUnit& u : s.units) {
            for (const NoticeRule& r : u.rules) EXPECT_FALSE(r.reason.empty()) << u.name << ": " << r.name;
        }
    }
    // The army's: the detachment's rules and stratagems, named by kind (M146, D-148: Synapse is applied by its record,
    // so it is not listed).
    const NoticeSide& tyranids = n.sides[1];
    const auto has = [&tyranids](const std::string& name) {
        return std::any_of(tyranids.army.begin(), tyranids.army.end(),
                           [&name](const NoticeRule& r) { return r.name == name; });
    };
    EXPECT_FALSE(has("Synapse (army rule)"));
    // Invasion Fleet's six stratagems: the two marked not applied above.
    EXPECT_EQ(std::count_if(tyranids.army.begin(), tyranids.army.end(),
                            [](const NoticeRule& r) { return r.name.find("(stratagem)") != std::string::npos; }),
              2);
}

// ---- the datasheet window's labels ----

TEST(M145_DatasheetLabels, CoreAbilitiesAreAppliedAndTheRestSayWhyNot) {
    const GameState on = stock_battle(true);
    const DatasheetView v = datasheet_view(unit_named(on, "Hive Tyrant"), &*on.army_rules);
    ASSERT_FALSE(v.abilities.empty());
    bool core = false;
    for (const DatasheetAbility& a : v.abilities) {
        EXPECT_FALSE(a.label.empty()) << a.name;
        if (a.help) {
            core = true;
            EXPECT_TRUE(a.applied) << a.name;
            EXPECT_EQ(a.label, "Applied: core ability") << a.label;  // D-185: no rule code
        } else if (a.applied) {
            EXPECT_EQ(a.label, "Applied") << a.name;  // M146; D-185: no reason code
        } else {
            EXPECT_FALSE(a.applied) << a.name;
            EXPECT_EQ(a.label.rfind("Not applied: ", 0), 0u) << a.label;
        }
    }
    EXPECT_TRUE(core);
    const DatasheetAbility* synapse = find_ability(v, "Synapse");
    ASSERT_NE(synapse, nullptr);
    EXPECT_TRUE(synapse->applied);
    EXPECT_EQ(synapse->label, "Applied");  // M146 (D-148); D-185
}

TEST(M145_DatasheetLabels, WithArmyRulesOffTheyAreOff) {
    const GameState off = stock_battle(false);
    const DatasheetView v = datasheet_view(unit_named(off, "Hive Tyrant"));
    const DatasheetAbility* synapse = find_ability(v, "Synapse");
    ASSERT_NE(synapse, nullptr);
    EXPECT_FALSE(synapse->applied);
    EXPECT_EQ(synapse->label, "Not applied: army rules are off");
}

// ---- the flags ----

TEST(M145_Flags, ArmyRulesAndOpenNotice) {
    LaunchOptions o = parse_launch_args({"--army-rules", "0", "--open-notice", "1"});
    ASSERT_TRUE(o.army_rules);
    EXPECT_FALSE(*o.army_rules);
    EXPECT_TRUE(o.open_notice);
    EXPECT_TRUE(o.custom_battle());
    EXPECT_THROW((void)parse_launch_args({"--army-rules", "2"}), std::invalid_argument);
    EXPECT_THROW((void)parse_launch_args({"--army-rules", "1", "--scenario", "x.json"}), std::invalid_argument);
    ArmyBuilder b(repo_root());
    apply_launch_armies(o, b);
    EXPECT_FALSE(b.army_rules());
}

// The builder's labels say what a battle with army rules on applies (the rules inventory's catalogue view, with the
// records), not what the engine applied before Phase 4's records: a detachment's rules and stratagems, an enhancement's
// effect and an add-unit row's abilities.
TEST(M145_Builder, TheDetachmentEnhancementAndAddUnitLabelsReadTheRecords) {
    ArmyBuilder b(repo_root());
    ASSERT_EQ(b.start_roster(Side::A), std::nullopt);
    const RosterView r = b.roster_view(Side::A);
    const auto warband = std::find_if(r.detachments.begin(), r.detachments.end(),
                                      [](const DetachmentView& d) { return d.name == "Renegade Warband"; });
    ASSERT_NE(warband, r.detachments.end());
    ASSERT_FALSE(warband->rules.empty());
    ASSERT_FALSE(warband->stratagems.empty());
    for (const RuleStatusView& x : warband->rules) EXPECT_TRUE(x.applied) << x.name << ": " << x.reason;
    for (const RuleStatusView& x : warband->stratagems) EXPECT_TRUE(x.applied) << x.name << ": " << x.reason;
    // The stock list's enhancements (Veterans of the Long War) on its CHARACTER: applied.
    std::size_t lord = 0;
    while (lord < b.list(Side::A).units.size() && b.enhancement_options(Side::A, lord).size() < 2) ++lord;
    ASSERT_LT(lord, b.list(Side::A).units.size());
    const std::vector<EnhancementOptionView> options = b.enhancement_options(Side::A, lord);
    EXPECT_FALSE(options.front().applied);  // "No enhancement"
    for (std::size_t i = 1; i < options.size(); ++i) EXPECT_TRUE(options[i].applied) << options[i].label;
    // An add-unit row counts only the abilities without a record: none for Legionaries.
    const std::vector<AddUnitView> csm = b.add_list(Side::A, AddUnitFilter{});
    const auto legionaries =
        std::find_if(csm.begin(), csm.end(), [](const AddUnitView& v) { return v.name == "Legionaries"; });
    ASSERT_NE(legionaries, csm.end());
    EXPECT_EQ(legionaries->coverage.find("not applied"), std::string::npos) << legionaries->coverage;
    EXPECT_EQ(legionaries->coverage.find("implemented"), std::string::npos) << legionaries->coverage;
    // A faction's datasheet abilities without records (Genestealer Cults): their rows say so.
    ASSERT_EQ(b.set_faction(Side::B, "genestealer_cults"), std::nullopt);
    const std::vector<AddUnitView> gsc = b.add_list(Side::B, AddUnitFilter{});
    EXPECT_TRUE(std::any_of(gsc.begin(), gsc.end(), [](const AddUnitView& v) {
        return v.coverage.find("not applied") != std::string::npos;
    }));
    // M181b (D-199): batch 4.3 applies every Space Marines datasheet ability: no row says "not applied". M175 (D-191):
    // the shared detachments' rules are applied.
    ASSERT_EQ(b.set_faction(Side::B, "imperium_space_marines"), std::nullopt);
    const std::vector<AddUnitView> sm = b.add_list(Side::B, AddUnitFilter{});
    for (const AddUnitView& v : sm) EXPECT_EQ(v.coverage.find("not applied"), std::string::npos) << v.name << ": " << v.coverage;
    if (b.start_roster(Side::B) == std::nullopt) {
        for (const DetachmentView& d : b.roster_view(Side::B).detachments) {
            for (const RuleStatusView& x : d.rules) EXPECT_TRUE(x.applied) << d.name << ": " << x.name << ": " << x.reason;
        }
    }
}
