// D-184 (the review's display fixes, 2026-12-22): units and models named as the board names them, rule and decision
// codes left out of player-facing text, the roles shown only once the roll-off decides them, the other models' shots
// named on the Shoot menu, and the inventory's reasons in words.

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

#include "action_text.hpp"
#include "battlefield_view.hpp"
#include "board_interaction.hpp"
#include "core/data/scenario_loader.hpp"
#include "core/engine/engine.hpp"
#include "dice_cards.hpp"
#include "pregame_notice.hpp"
#include "session.hpp"
#include "support/army_fixtures.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"
#include "unit_style.hpp"

using namespace wh40k::core;
using namespace wh40k::client;
using wh40k::test::repo_root;

namespace {

bool contains(const std::string& s, const std::string& part) { return s.find(part) != std::string::npos; }

}  // namespace

// ---- codes ----

TEST(D184_Codes, AppFaqAndMilestoneCodesGoLikeRuleNumbers) {
    EXPECT_EQ(plain_text("healed (app 02.02.04)"), "healed");
    EXPECT_EQ(plain_text("it takes to the skies (FAQ Q57)"), "it takes to the skies");
    EXPECT_EQ(plain_text("the bot keeps its plan (D-081, M77)"), "the bot keeps its plan");
    EXPECT_EQ(plain_text("D-076: the battle has ended"), "the battle has ended");
    // A word that only looks like a code stays.
    EXPECT_EQ(plain_text("an M4 road"), "an M4 road");
    EXPECT_EQ(plain_text("rule 05.01 says so"), "rule 05.01 says so");
}

TEST(D184_Codes, TheInventorysReasonsReadInWords) {
    EXPECT_EQ(rule_reason_words("D-147: no record yet"), "not in the game yet");
    EXPECT_EQ(rule_reason_words("D-147: not in the army's rules"), "not in this army's rules");
    EXPECT_FALSE(contains(rule_reason_words("24.02 (D-105): an unreadable core ability"), "D-105"));
}

// ---- names ----

TEST(D184_Names, OutsideAScopeIdsStay) {
    EXPECT_EQ(plain_text("unit 2 is destroyed"), "unit 2 is destroyed");
}

TEST(D184_Names, InsideAScopeUnitsAndModelsAreNamedAsTheBoardNamesThem) {
    const GameState gs = wh40k::test::shoot_step_state();
    const Unit& gants = gs.units[1];
    const std::string board = unit_display_name(gs, gants.id);
    const std::string type = gants.models.front().type_name;
    const PlayerNames names(gs);
    EXPECT_EQ(plain_text("unit " + std::to_string(gants.id.v) + " is hit"), board + " is hit");
    EXPECT_EQ(plain_text("Unit " + std::to_string(gants.id.v)), board);
    EXPECT_EQ(plain_text("damage on model " + std::to_string(gants.models.front().id.v)), "damage on the " + type);
    EXPECT_EQ(plain_text("unit 999 is gone"), "unit 999 is gone");  // in neither state: as it was
}

TEST(D184_Names, AUnitNoLongerInPlayIsNamedFromTheStart) {
    const GameState start = wh40k::test::shoot_step_state();
    GameState now = start;
    const UnitId gants = now.units[1].id;
    const std::string board = unit_display_name(start, gants);
    now.units.erase(now.units.begin() + 1);
    EXPECT_EQ(name_ids("unit " + std::to_string(gants.v) + " is destroyed", now, &start), board + " is destroyed");
}

TEST(D184_Names, ActionLabelsUseTheBoardNameWithoutTheId) {
    const GameState gs = wh40k::test::shoot_step_state();
    const UnitId gants = gs.units[1].id;
    EXPECT_EQ(action_label(gs, action::DeclareCharge{gants}), "Declare charge: " + unit_display_name(gs, gants));
}

TEST(D184_Names, AMirrorMatchsSameNameSaysItsSide) {
    // Side B fields an Intercessor Squad in place of its Termagants: both are "Intercessor Squad" on the board.
    GameState gs = wh40k::test::shoot_step_state();
    Unit twin = gs.units[0];
    twin.side = Side::B;
    twin.id = gs.units[1].id;
    for (std::size_t i = 0; i < twin.models.size(); ++i) twin.models[i].id = ModelId{900 + static_cast<std::uint32_t>(i)};
    gs.units[1] = twin;
    ASSERT_EQ(unit_display_name(gs, twin.id), unit_display_name(gs, gs.units[0].id));
    EXPECT_EQ(action_label(gs, action::DeclareCharge{twin.id}), "Declare charge: " + unit_display_name(gs, twin.id) + " (Side B)");
    EXPECT_EQ(action_label(gs, action::DeclareCharge{gs.units[0].id}),
              "Declare charge: " + unit_display_name(gs, gs.units[0].id) + " (Side A)");
}

TEST(D184_Names, AMirrorMatchCountsEmbarkedUnitsAndNamesInsideAScope) {
    // Side B's twin is embarked: it still has the same board name, so Side A's unit says its side.
    GameState gs = wh40k::test::shoot_step_state();
    Unit twin = gs.units[0];
    twin.side = Side::B;
    twin.id = gs.units[1].id;
    for (std::size_t i = 0; i < twin.models.size(); ++i) twin.models[i].id = ModelId{900 + static_cast<std::uint32_t>(i)};
    gs.units.erase(gs.units.begin() + 1);
    gs.embarked.push_back(EmbarkedUnit{UnitId{77}, twin});
    const UnitId marines = gs.units[0].id;
    ASSERT_EQ(unit_display_name(gs, twin.id), unit_display_name(gs, marines));
    EXPECT_EQ(unit_player_name(gs, marines), unit_display_name(gs, marines) + " (Side A)");
    EXPECT_EQ(unit_player_name(gs, twin.id), unit_display_name(gs, twin.id) + " (Side B)");
    // plain_text's naming (the client's frame scope) tells them apart the same way.
    const PlayerNames names(gs);
    EXPECT_EQ(plain_text("unit " + std::to_string(marines.v) + " is hit"), unit_player_name(gs, marines) + " is hit");
}

TEST(D184_Names, AScopeReadsItsStatesWhenATextIsNamed) {
    // The client's frame scope: the game shown can change (or go) while the scope is open.
    const GameState gs = wh40k::test::shoot_step_state();
    const GameState* shown = nullptr;
    const PlayerNames names([&] { return shown; }, [] { return static_cast<const GameState*>(nullptr); });
    const UnitId gants = gs.units[1].id;
    EXPECT_EQ(plain_text("unit " + std::to_string(gants.v)), "unit " + std::to_string(gants.v));
    shown = &gs;
    EXPECT_EQ(plain_text("unit " + std::to_string(gants.v)), unit_display_name(gs, gants));
}

// ---- roles ----

TEST(D184_Roles, TheRolesAreUndecidedUntilTheRollOff) {
    GameState gs = load_scenario(repo_root() / "tests/data/scenarios/m128_secondaries.json", repo_root());
    EXPECT_FALSE(roles_decided(gs));
    for (const RoleLabel& l : role_labels(gs)) {
        EXPECT_FALSE(l.decided);
        EXPECT_TRUE(contains(l.text, "edge")) << l.text;
    }
    const std::optional<std::string> text = deployment_text(gs);
    ASSERT_TRUE(text.has_value());
    EXPECT_TRUE(contains(*text, "a roll-off decides who is the Attacker")) << *text;

    (void)start_game(gs);  // inline: the roll-off is made; the winner's choice of Attacker waits
    EXPECT_FALSE(roles_decided(gs));
    ASSERT_TRUE(gs.pending.has_value());
    const Side chooser = gs.pending->side;
    (void)apply_action(gs, chooser, legal_actions(gs, chooser).front());
    EXPECT_TRUE(roles_decided(gs));
    for (const ZoneView& z : zone_views(gs)) EXPECT_TRUE(z.decided);
}

TEST(D184_Roles, WithoutAMissionPackTheZonesAreKnownFromTheStart) {
    const GameState gs = wh40k::test::shoot_step_state();
    EXPECT_TRUE(roles_decided(gs));
}

// ---- the Shoot menu ----

TEST(D184_ShootMenu, TheOtherModelsShotsAreNamed) {
    GameState start = wh40k::test::shoot_step_state();
    // The last Intercessor carries only its bolt pistol: it can't fire a bolt rifle with the rest (D-001, D-031: the
    // whole unit shoots), so the rifle's entry says where it fires instead.
    Model& last = start.units[0].models.back();
    last.weapons.erase(std::remove_if(last.weapons.begin(), last.weapons.end(),
                                      [](const Weapon& w) { return w.name == "Bolt Rifle"; }),
                       last.weapons.end());
    GameSession session(start);
    const GameState& gs = session.state();
    BoardInteraction board(gs, session.legal());
    (void)board.click(gs, gs.units[0].id);
    const ClickResult r = board.click(gs, gs.units[1].id);
    ASSERT_FALSE(r.menu.empty());
    EXPECT_EQ(r.menu[0].label, "Bolt Rifle - Focused Fire: 4 models (+1 with Bolt pistol at the same unit)");
}
