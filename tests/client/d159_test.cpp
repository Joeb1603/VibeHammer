// D-159 (the playtest feedback of 2026-12-12, item 4): 15.08 Fire Overwatch's snap shooting is picked on the board like
// any shot (click a target, then a weapon), with the shooter fixed; with no target in reach a step button ends it.
// Item 5: who is attacking whom (attack_view: a line per attacking model, coloured by weapon, and a banner), kept
// while the attack's dice cards still show (AttackViewHold).

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "attack_view.hpp"
#include "board_interaction.hpp"
#include "core/data/load_error.hpp"
#include "core/engine/engine.hpp"
#include "core/engine/replay.hpp"
#include "core/serialization/json.hpp"
#include "saved_game.hpp"
#include "session.hpp"
#include "session_fixtures.hpp"
#include "shot_plan.hpp"
#include "unit_style.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::client;

namespace {

// V1 in a session that declines no window: the Intercessors remain stationary, Side B uses Fire Overwatch with the
// Termagants and the SnapShoot decision waits (as M96's test).
GameSession at_snap_shoot() {
    GameSession s(wh40k::test::load_v1_scenario(), {true, true}, {false, false});
    EXPECT_TRUE(s.submit(action::StartMove{s.state().units[0].id, MoveType::RemainStationary, std::nullopt}).ok());
    EXPECT_TRUE(window_pending(s.state()));
    EXPECT_TRUE(s.submit(action::UseStratagem{Stratagem::FireOverwatch, s.state().units[1].id, std::nullopt}).ok());
    EXPECT_TRUE(s.pending() && std::holds_alternative<decision::SnapShoot>(s.pending()->kind));
    return s;
}

}  // namespace

TEST(D159_SnapShootOnTheBoard, TheBoardPicksTheTargetWithTheShooterFixed) {
    GameSession s = at_snap_shoot();
    const UnitId gants = s.state().units[1].id;
    const UnitId marines = s.state().units[0].id;
    BoardInteraction board(s.state(), s.legal());
    ASSERT_TRUE(board.active());
    EXPECT_TRUE(board.picking_target());
    EXPECT_EQ(board.actor(), gants);
    ASSERT_NE(board.shot_plan(), nullptr);
    EXPECT_EQ(board.shot_plan()->type(), ShootingType::Snap);
    EXPECT_TRUE(board.clickable(marines));
    EXPECT_FALSE(board.greyed(marines));
    EXPECT_FALSE(board.can_cancel());  // the stratagem names the unit: no other shooter to pick
    EXPECT_NE(board.hint(s.state()).find("Fire Overwatch"), std::string::npos);
    EXPECT_TRUE(board.step_buttons().empty());  // a target is in reach: no "shoot nothing" button

    // Clicking the shooter or pressing Esc keeps it the shooter.
    EXPECT_FALSE(board.click(s.state(), gants).submit);
    board.cancel();
    EXPECT_EQ(board.actor(), gants);
    ASSERT_NE(board.shot_plan(), nullptr);

    // A click on the target offers the weapons; the first is a snap Shoot the engine accepts.
    const ClickResult menu = board.click(s.state(), marines);
    ASSERT_FALSE(menu.menu.empty());
    const MenuEntry& first = menu.menu.front();
    ASSERT_FALSE(first.custom);
    const auto* shoot = std::get_if<action::Shoot>(&first.action);
    ASSERT_NE(shoot, nullptr);
    EXPECT_EQ(shoot->type, ShootingType::Snap);
    EXPECT_FALSE(shoot->shots.empty());
    ASSERT_FALSE(first.chips.empty());
    EXPECT_EQ(first.chips.front().text, "Hit 6+");  // 15.09, not the weapon's BS (D-190 part 26)
    const ClickResult picked = board.choose(s.state(), first);
    ASSERT_TRUE(picked.submit);
    ASSERT_TRUE(s.submit(*picked.submit).ok());
    EXPECT_TRUE(s.state().flow.attack.has_value());
}

// M181b (D-199): Fire Overwatch's window is kept while its snap shooting is resolved, to open again after it. A save of
// format 8 taken at the SnapShoot decision (its engine kept no such window) loads, and the game it plays keeps the
// window; a format-9 save must match as it is.
TEST(M181b_Session, AFormatEightSaveTakenDuringFireOverwatchLoads) {
    const GameSession s = at_snap_shoot();
    ASSERT_TRUE(s.state().flow.reopen_window.has_value());
    GameState as_written = s.state();
    as_written.flow.reopen_window.reset();
    nlohmann::json old = s.to_save_json();
    old["format"] = kReplayFormatMissionSequence;
    old["state"] = as_written;
    const GameSession loaded = GameSession::from_save_json(old);
    EXPECT_EQ(loaded.state(), s.state());
    EXPECT_EQ(loaded.history(), s.history());
    EXPECT_EQ(GameSession::from_save_json(s.to_save_json()).state(), s.state());
    nlohmann::json wrong = s.to_save_json();
    wrong["state"] = as_written;
    EXPECT_THROW((void)GameSession::from_save_json(wrong), DataError);
}

TEST(D159_SnapShootOnTheBoard, WithNoTargetInReachAStepButtonEndsIt) {
    GameSession s = at_snap_shoot();
    GameState far = s.state();
    // Without ranged weapons the Termagants reach no target (a stand-in for every target out of 24", 15.09).
    for (Model& m : far.units[1].models) m.weapons.clear();
    const UnitId gants = far.units[1].id;
    BoardInteraction board(far, legal_actions(far, Side::B));
    ASSERT_NE(board.shot_plan(), nullptr);
    ASSERT_TRUE(board.shot_plan()->choices().empty());
    const std::vector<GameAction> steps = board.step_buttons();
    ASSERT_EQ(steps.size(), 1u);
    EXPECT_EQ(steps.front(), GameAction(action::Shoot{gants, ShootingType::Snap, {}}));
    EXPECT_NE(board.hint(far).find("no target"), std::string::npos);
}

TEST(D159_AttackView, NothingIsDrawnWithoutAnAttack) {
    GameSession s = at_snap_shoot();
    EXPECT_FALSE(attack_view(s.state()).has_value());
    AttackViewHold hold;
    hold.update(s.state(), true);
    EXPECT_FALSE(hold.view().has_value());
}

TEST(D159_AttackView, FireOverwatchDrawsALinePerModelToTheTargetAndNamesIt) {
    GameSession s = at_snap_shoot();
    const UnitId gants = s.state().units[1].id;
    const UnitId marines = s.state().units[0].id;
    ShotPlan plan(s.state(), gants, ShootingType::Snap);
    ASSERT_FALSE(plan.choices().empty());
    plan.set_default(plan.choices().front());
    ASSERT_TRUE(s.submit(plan.expand()).ok());
    ASSERT_TRUE(s.state().flow.attack.has_value());

    const std::optional<AttackView> view = attack_view(s.state());
    ASSERT_TRUE(view.has_value());
    EXPECT_EQ(view->attacker, gants);
    EXPECT_EQ(view->side, Side::B);
    EXPECT_EQ(view->lines.size(), s.state().units[1].models.size());  // one weapon each, one target
    ASSERT_EQ(view->weapons.size(), 1u);
    for (const AttackLine& l : view->lines) {
        EXPECT_EQ(l.target, marines);
        EXPECT_EQ(l.weapon, 0);
        // The line ends on one of the target's models.
        const Unit& t = *s.state().find_unit(marines);
        EXPECT_TRUE(std::any_of(t.models.begin(), t.models.end(), [&](const Model& m) { return m.position == l.to; }));
    }
    EXPECT_NE(view->banner.find("firing overwatch at"), std::string::npos) << view->banner;
    EXPECT_NE(view->banner.find(unit_display_name(s.state(), gants)), std::string::npos) << view->banner;
    EXPECT_NE(view->banner.find(unit_display_name(s.state(), marines)), std::string::npos) << view->banner;
    EXPECT_NE(view->banner.find(view->weapons.front().name), std::string::npos) << view->banner;
}

TEST(D159_AttackView, TheHoldKeepsTheLastAttackWhileItsDiceShow) {
    GameSession s = at_snap_shoot();
    const UnitId gants = s.state().units[1].id;
    ShotPlan plan(s.state(), gants, ShootingType::Snap);
    plan.set_default(plan.choices().front());
    ASSERT_TRUE(s.submit(plan.expand()).ok());
    AttackViewHold hold;
    hold.update(s.state(), false);
    ASSERT_TRUE(hold.view().has_value());
    // Once the attacks are over, the view stays while a dice card is up, and goes with the last one.
    GameState after = s.state();
    after.flow.attack.reset();
    hold.update(after, true);
    ASSERT_TRUE(hold.view().has_value());
    EXPECT_EQ(hold.view()->attacker, gants);
    hold.update(after, false);
    EXPECT_FALSE(hold.view().has_value());
}

TEST(D159_AttackView, AShootingPhaseVolleyIsShootingAt) {
    GameSession s(wh40k::test::shoot_step(3), {true, true}, {false, false});
    const action::Shoot volley = wh40k::test::rifle_volley(s.state());
    ASSERT_TRUE(s.submit(volley).ok());
    ASSERT_TRUE(s.state().flow.attack.has_value());
    const std::optional<AttackView> view = attack_view(s.state());
    ASSERT_TRUE(view.has_value());
    EXPECT_EQ(view->side, Side::A);
    EXPECT_NE(view->banner.find("shooting at"), std::string::npos) << view->banner;
    EXPECT_FALSE(view->lines.empty());
}

TEST(D159_AttackView, WeaponColoursAreDistinctAndRepeat) {
    EXPECT_NE(attack_weapon_colour(0), attack_weapon_colour(1));
    EXPECT_EQ(attack_weapon_colour(0), attack_weapon_colour(6));
}

// Screenshots (docs/dev/client_flags.md): with WH40K_SCREEN_DIR set, writes d159_snap_shoot.json (Fire Overwatch's
// SnapShoot waiting: the board picks its target) and d159_attack.json (Side A's volley waiting for its hit roll: the
// attack lines and banner); each shown by `--load <save> --screenshot <png>`.
TEST(D159_Screens, DISABLED_WriteSaves) {
    const char* dir = std::getenv("WH40K_SCREEN_DIR");
    if (dir == nullptr) GTEST_SKIP() << "set WH40K_SCREEN_DIR";
    const std::filesystem::path out(dir);
    save_game_file(out / "d159_snap_shoot.json", at_snap_shoot(), SavePlayers{});
    GameSession hit(wh40k::test::shoot_step(3), {false, false}, {false, false});
    ASSERT_TRUE(hit.submit(wh40k::test::rifle_volley(hit.state())).ok());
    ASSERT_TRUE(roll_pending(hit.state()));
    save_game_file(out / "d159_attack.json", hit, SavePlayers{});
}

// Codex's review of PR 109: an attack resolved within one submit (automatic rolls, windows declined) is in no state the
// client draws; its view comes from the log's ShootingStarted, drawn on the state before the action.
TEST(D159_AttackView, AnAttackResolvedInOneSubmitIsTakenFromTheLog) {
    GameSession s(wh40k::test::shoot_step(3), {true, true}, {true, true});
    const GameState before = s.state();
    const std::size_t log_before = s.log().size();
    ASSERT_TRUE(s.submit(wh40k::test::rifle_volley(s.state())).ok());
    const std::optional<AttackView> view = attack_view_of_events(before, s.log(), log_before);
    ASSERT_TRUE(view.has_value());
    EXPECT_EQ(view->attacker, before.units[0].id);
    EXPECT_NE(view->banner.find("shooting at"), std::string::npos) << view->banner;
    EXPECT_EQ(view->lines.size(), before.units[0].models.size());
    for (const AttackLine& l : view->lines) EXPECT_EQ(l.state, AttackLineState::Now);
    AttackViewHold hold;
    hold.capture(before, view);
    hold.update(before, true);  // the drawn state has no attack; the dice still show
    EXPECT_EQ(hold.view(), view);
    hold.update(before, false);
    EXPECT_FALSE(hold.view().has_value());
    EXPECT_FALSE(attack_view_of_events(before, s.log(), s.log().size()).has_value());  // nothing new
}
