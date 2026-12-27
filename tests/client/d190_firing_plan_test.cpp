// D-190 part 29: the firing plan: each weapon's row, the ones that fire elsewhere and why, holding fire, the lent weapons
// of Firing Deck (24.14), and where terrain stops a line.

#include <gtest/gtest.h>

#include <algorithm>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "board_interaction.hpp"
#include "core/data/scenario_loader.hpp"
#include "core/engine/engine.hpp"
#include "core/geometry/terrain_shape.hpp"
#include "core/rules/shooting.hpp"
#include "core/rules/terrain.hpp"
#include "core/state/transports.hpp"
#include "firing_plan.hpp"
#include "shot_plan.hpp"
#include "support/army_rules_helpers.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"
#include "unit_style.hpp"

namespace {

using namespace wh40k::core;
using namespace wh40k::client;

constexpr UnitId kGants{2};
constexpr UnitId kHidden{1};  // the marines behind the wall
constexpr UnitId kOpen{9};    // others in the open

// Three Termagants about to shoot at the marines behind a wall: the first can't see them but sees another unit, the other
// two stand beyond the wall's end and see them.
GameState walled() {
    GameState gs = wh40k::test::shoot_step_state(Side::B);
    Unit marines = gs.units[0];
    marines.models.resize(1);
    marines.models[0].position = Position{400.0f, 400.0f, 0.0f};
    Unit others = marines;
    others.id = kOpen;
    others.models[0].id = ModelId{900};
    others.models[0].position = Position{200.0f, 300.0f, 0.0f};
    Unit gants = gs.units[1];
    gants.models.resize(3);
    gants.models[0].position = Position{300.0f, 100.0f, 0.0f};
    gants.models[1].position = Position{620.0f, 420.0f, 0.0f};
    gants.models[2].position = Position{620.0f, 455.0f, 0.0f};
    gs.units = {marines, gants, others};
    TerrainArea ruin;
    ruin.shape = polygon_shape({{310.0f, 300.0f}, {550.0f, 300.0f}, {550.0f, 308.0f}, {310.0f, 308.0f}});
    ruin.features.push_back(TerrainFeature{});
    ruin.features.back().category = TerrainCategory::Dense;
    ruin.features.back().shape = ruin.shape;
    gs.terrain = {ruin};
    return gs;
}

// The plan the board opens: every weapon, at the marines behind the wall.
ShotPlan aimed_plan(const GameState& gs) {
    ShotPlan plan(gs, kGants, ShootingType::Normal);
    plan.fire_every_weapon();
    for (const ShotOption& o : plan.options()) {
        if (o.declaration.target != kHidden || o.hazardous) continue;
        plan.set_default(ShotChoice{o.weapon, o.declaration.profile_index, kHidden});
        break;
    }
    return plan;
}

}  // namespace

TEST(D190_FiringPlan, AWeaponThatCantSeeTheTargetFiresElsewhereAndSaysWhy) {
    const GameState gs = walled();
    const ShotPlan plan = aimed_plan(gs);
    const FiringPlanView view = firing_plan_view(gs, plan, false);
    EXPECT_EQ(view.aimed, kHidden);
    ASSERT_EQ(view.rows.size(), 3u);
    const FiringRow& first = view.rows[0];
    EXPECT_EQ(first.numbers, std::vector<int>{1});
    EXPECT_EQ(first.target, kOpen);
    EXPECT_TRUE(first.elsewhere);
    EXPECT_TRUE(first.switched);
    EXPECT_EQ(first.why, "can't see " + unit_player_name(gs, kHidden));
    EXPECT_FALSE(first.reason.empty());
    EXPECT_FALSE(first.stats.empty());
    for (const std::size_t i : {std::size_t{1}, std::size_t{2}}) {
        EXPECT_EQ(view.rows[i].target, kHidden);
        EXPECT_FALSE(view.rows[i].elsewhere);
        EXPECT_TRUE(view.rows[i].why.empty()) << view.rows[i].why;
    }
    EXPECT_EQ(view.note_title, "1 weapon fires at a different target.");
    EXPECT_EQ(view.note, first.name + " 1 can't see " + unit_player_name(gs, kHidden) + ", so it fires at " +
                             unit_player_name(gs, kOpen) + ". Change it, or set it to Hold fire.");
    ASSERT_EQ(view.targets.size(), 2u);
    EXPECT_EQ(view.targets[0], (FiringTarget{kHidden, true, "2 " + first.name}));
    EXPECT_EQ(view.targets[1], (FiringTarget{kOpen, false, "1 " + first.name}));
    EXPECT_EQ(first_firing_row(view), 0u) << "the one to look at";
    EXPECT_TRUE(validate_action(gs, Side::B, plan.expand()).ok());
}

TEST(D190_FiringPlan, HoldingFireAndPickingATarget) {
    const GameState gs = walled();
    ShotPlan plan = aimed_plan(gs);
    set_firing_row(plan, firing_plan_view(gs, plan, false).rows[0], std::nullopt);
    FiringPlanView view = firing_plan_view(gs, plan, false);
    EXPECT_FALSE(view.rows[0].target.has_value());
    EXPECT_TRUE(view.note_title.empty()) << "nothing fires elsewhere now";
    ASSERT_EQ(view.targets.size(), 1u);
    EXPECT_EQ(plan.expand().shots.size(), 2u);
    EXPECT_EQ(first_firing_row(view), 1u);
    EXPECT_EQ(next_firing_row(view, 2), 0u) << "round to the first: it can still pick a target";
    // Back to a target of its list, and that is what is submitted.
    ASSERT_FALSE(view.rows[0].options.empty());
    set_firing_row(plan, view.rows[0], view.rows[0].options.front());
    EXPECT_EQ(plan.expand().shots.front().target, kOpen);
    // The player's own choice of another target isn't a switch the note warns about.
    view = firing_plan_view(gs, plan, false);
    const auto open = std::find_if(view.rows[1].options.begin(), view.rows[1].options.end(),
                                   [](const FiringOption& o) { return o.target == kOpen; });
    if (open != view.rows[1].options.end()) {
        set_firing_row(plan, view.rows[1], *open);
        const FiringRow row = firing_plan_view(gs, plan, false).rows[1];
        EXPECT_TRUE(row.elsewhere);
        EXPECT_FALSE(row.switched);
    }
}

TEST(D190_FiringPlan, TheWholeUnitsViewSharesARowForTheWeaponsThatFireAlike) {
    const GameState gs = walled();
    ShotPlan plan = aimed_plan(gs);
    const FiringPlanView view = firing_plan_view(gs, plan, true);
    ASSERT_EQ(view.rows.size(), 2u);
    EXPECT_EQ(view.rows[1].numbers, (std::vector<int>{2, 3}));
    EXPECT_EQ(view.rows[1].weapons.size(), 2u);
    set_firing_row(plan, view.rows[1], std::nullopt);
    EXPECT_EQ(plan.expand().shots.size(), 1u) << "both hold fire";
}

TEST(D190_FiringPlan, ABlockedLineEndsAtTheWall) {
    const GameState gs = walled();
    const auto line = blocked_sight(gs, gs.find_unit(kGants)->models[0].id, kHidden);
    ASSERT_TRUE(line.has_value());
    EXPECT_EQ(line->from, gs.find_unit(kGants)->models[0].position);
    EXPECT_NEAR(line->to.y, 300.0f, 0.1f);
    EXPECT_NEAR(line->to.x, 300.0f + 100.0f * 200.0f / 300.0f, 0.1f);
    EXPECT_FALSE(blocked_sight(gs, gs.find_unit(kGants)->models[1].id, kHidden).has_value()) << "it sees them";
}

// 24.14: a lent weapon has its row with its name and stats, and the unit-wide choice stays when it is lent.
TEST(D190_FiringPlan, FiringDecksLentWeapons) {
    GameState gs = load_scenario(wh40k::test::repo_root() / "tests/data/scenarios/m111_transports_44x30.json",
                                 wh40k::test::repo_root());
    start_game(gs);
    const auto at_shoot = [&] {
        return gs.pending && gs.pending->side == Side::A && std::holds_alternative<decision::Shoot>(gs.pending->kind);
    };
    for (int guard = 0; guard < 3000 && gs.pending && !at_shoot(); ++guard) {
        const Side side = gs.pending->side;
        apply_action(gs, side, legal_actions(gs, side).front());
    }
    ASSERT_TRUE(at_shoot());
    const UnitId transport{1};
    const std::vector<FiringDeckWeapon> options = firing_deck_options(gs, transport);
    ASSERT_FALSE(options.empty());
    ShotPlan plan(gs, transport, ShootingType::Normal);
    plan.fire_every_weapon();
    const std::size_t before = firing_plan_view(gs, plan, false).rows.size();
    plan.set_firing_deck(gs, {options[0]});
    const FiringPlanView view = firing_plan_view(gs, plan, false);
    ASSERT_EQ(view.rows.size(), before + 1);
    EXPECT_TRUE(view.rows.back().name.starts_with("Bolt Rifle")) << view.rows.back().name;
    EXPECT_FALSE(view.rows.back().stats.empty());
    EXPECT_TRUE(view.rows.back().target.has_value());
    EXPECT_TRUE(validate_action(gs, Side::A, plan.expand()).ok());
    // The player's edits stay when another weapon is lent: a weapon of its own that holds fire still does.
    ASSERT_GT(before, 0u);
    ASSERT_TRUE(view.rows[0].target.has_value());
    set_firing_row(plan, view.rows[0], std::nullopt);
    plan.set_firing_deck(gs, {});
    EXPECT_FALSE(firing_plan_view(gs, plan, false).rows.at(0).target.has_value());
    plan.set_firing_deck(gs, {options[0]});
    const FiringPlanView again = firing_plan_view(gs, plan, false);
    EXPECT_FALSE(again.rows.at(0).target.has_value());
    EXPECT_TRUE(again.rows.back().target.has_value()) << "the lent weapon fires";
    EXPECT_TRUE(validate_action(gs, Side::A, plan.expand()).ok());
    // So do the edits of a weapon still lent, though another takes its place: it holds fire, the new one fires.
    const auto other = std::find_if(options.begin(), options.end(),
                                    [&](const FiringDeckWeapon& o) { return !(o.model == options[0].model); });
    ASSERT_NE(other, options.end());
    set_firing_row(plan, again.rows.back(), std::nullopt);
    plan.set_firing_deck(gs, {*other, options[0]});
    const FiringPlanView two = firing_plan_view(gs, plan, false);
    ASSERT_EQ(two.rows.size(), before + 2);
    EXPECT_FALSE(two.rows.at(0).target.has_value());
    EXPECT_TRUE(two.rows.at(before).target.has_value()) << "newly lent";
    EXPECT_FALSE(two.rows.at(before + 1).target.has_value()) << "still holds fire";
    EXPECT_TRUE(validate_action(gs, Side::A, plan.expand()).ok());
}

// "Split fire..." aims at the unit clicked, though the first model can't see it and fires elsewhere.
TEST(D190_FiringPlan, TheBoardOpensItAtTheUnitClicked) {
    const GameState gs = walled();
    BoardInteraction board(gs, legal_actions(gs, Side::B));
    ClickResult picked = board.click(gs, kGants);
    for (const MenuEntry& e : picked.menu) {  // several shooting types: the normal one
        const auto* s = std::get_if<action::Shoot>(&e.action);
        if (s == nullptr || e.cancel || s->type != ShootingType::Normal) continue;
        (void)board.choose(gs, e);
        break;
    }
    const ClickResult r = board.click(gs, kHidden);
    const auto custom = std::find_if(r.menu.begin(), r.menu.end(), [](const MenuEntry& e) { return e.custom; });
    ASSERT_NE(custom, r.menu.end());
    ASSERT_EQ(std::get<action::Shoot>(custom->action).shots.front().target, kOpen) << "the first model's shot";
    (void)board.choose(gs, *custom);
    ASSERT_TRUE(board.custom_shot());
    const FiringPlanView view = firing_plan_view(gs, *board.shot_plan(), false);
    EXPECT_EQ(view.aimed, kHidden);
    ASSERT_EQ(view.rows.size(), 3u);
    EXPECT_TRUE(view.rows[0].switched);
    EXPECT_FALSE(view.rows[1].switched);
}

// D-071: "Split fire..." doesn't open with a [HAZARDOUS] profile listed first (a Plasma pistol's supercharge): the player
// hasn't picked it.
TEST(D190_FiringPlan, ItDoesntOpenWithAHazardousProfile) {
    GameState gs = walled();
    for (Model& m : gs.units[1].models) {
        for (Weapon& w : m.weapons) {
            if (w.profiles.empty() || w.profiles.front().kind != WeaponKind::Ranged) continue;
            WeaponProfile standard = w.profiles.front();
            standard.name = w.name + " - standard";
            w.profiles.front().name = w.name + " - supercharge";
            w.profiles.front().abilities.push_back(ability::Hazardous{});
            w.profiles.push_back(standard);
        }
    }
    BoardInteraction board(gs, legal_actions(gs, Side::B));
    const ClickResult picked = board.click(gs, kGants);
    for (const MenuEntry& e : picked.menu) {
        const auto* s = std::get_if<action::Shoot>(&e.action);
        if (s == nullptr || e.cancel || s->type != ShootingType::Normal) continue;
        (void)board.choose(gs, e);
        break;
    }
    const ClickResult r = board.click(gs, kHidden);
    const auto custom = std::find_if(r.menu.begin(), r.menu.end(), [](const MenuEntry& e) { return e.custom; });
    ASSERT_NE(custom, r.menu.end());
    (void)board.choose(gs, *custom);
    ASSERT_TRUE(board.custom_shot());
    const std::vector<ShotDeclaration> shots = board.shot_plan()->expand().shots;
    ASSERT_EQ(shots.size(), 3u);
    for (const ShotDeclaration& d : shots) EXPECT_EQ(d.profile_index, 1u);

    // D-190 part 31: pressed with the supercharge in focus (what Fire says it would fire), it starts from that.
    board.cancel();
    const ClickResult again = board.click(gs, kHidden);
    MenuEntry split = *std::find_if(again.menu.begin(), again.menu.end(), [](const MenuEntry& e) { return e.custom; });
    EXPECT_FALSE(split.choice);
    const auto hot = std::find_if(again.menu.begin(), again.menu.end(),
                                  [](const MenuEntry& e) { return e.choice && e.choice->profile_index == 0; });
    ASSERT_NE(hot, again.menu.end());
    split.choice = hot->choice;
    (void)board.choose(gs, split);
    ASSERT_TRUE(board.custom_shot());
    EXPECT_EQ(GameAction{board.shot_plan()->expand()}, hot->action);
    EXPECT_EQ(firing_plan_view(gs, *board.shot_plan(), false).aimed, kHidden);
}

// 10.04: a model with two of the weapon fires both with the profile chosen.
TEST(D190_FiringPlan, TwoOfAWeaponFireTheProfileChosen) {
    GameState gs = wh40k::test::shoot_step_state();
    Model& m = gs.units[0].models[0];
    const auto rifle = std::find_if(m.weapons.begin(), m.weapons.end(), [](const Weapon& w) { return w.profiles.size() > 1; });
    ASSERT_NE(rifle, m.weapons.end());
    const Weapon twin = *rifle;
    m.weapons.push_back(twin);
    ShotPlan plan(gs, gs.units[0].id, ShootingType::Normal);
    plan.fire_every_weapon();
    plan.set_default(ShotChoice{twin.name, 1, gs.units[1].id});
    const std::vector<ShotDeclaration> shots = plan.declarations_for(m.id);
    EXPECT_EQ(std::count_if(shots.begin(), shots.end(), [](const ShotDeclaration& d) { return d.profile_index == 1; }), 2);
    EXPECT_TRUE(validate_action(gs, Side::A, plan.expand()).ok());
}

// 10.07: an [INDIRECT FIRE] weapon needs no line of sight, so out of its range is why it can't fire over the wall.
TEST(D190_FiringPlan, AnIndirectWeaponIsOutOfRangeNotOutOfSight) {
    GameState gs = walled();
    for (Weapon& w : gs.units[1].models[0].weapons) {
        for (WeaponProfile& p : w.profiles) {
            if (p.kind != WeaponKind::Ranged) continue;
            p.abilities.push_back(ability::IndirectFire{});
            p.range_mm = 100.0f;
        }
    }
    ShotPlan plan(gs, kGants, ShootingType::Indirect);
    plan.fire_every_weapon();
    for (const ShotOption& o : plan.options()) {
        if (o.declaration.target == kHidden) plan.set_default(ShotChoice{o.weapon, o.declaration.profile_index, kHidden});
    }
    const FiringPlanView view = firing_plan_view(gs, plan, false);
    ASSERT_EQ(view.aimed, kHidden);
    EXPECT_EQ(view.rows.at(0).why, "out of range of " + unit_player_name(gs, kHidden)) << view.rows.at(0).reason;
    // Its weapon without the ability does need one.
    for (Weapon& w : gs.units[1].models[0].weapons) {
        for (WeaponProfile& p : w.profiles) {
            if (p.kind == WeaponKind::Ranged) p.abilities.pop_back();
        }
    }
    EXPECT_EQ(firing_plan_view(gs, plan, false).rows.at(0).why, "can't see " + unit_player_name(gs, kHidden));
}

// 15.09: snap shooting can only target one enemy unit: a model that can't see it holds fire, and no row offers another.
TEST(D190_FiringPlan, SnapShootingKeepsToOneUnit) {
    const GameState gs = walled();
    ShotPlan plan(gs, kGants, ShootingType::Snap);
    plan.fire_every_weapon();
    for (const ShotOption& o : plan.options()) {
        if (o.declaration.target != kHidden) continue;
        plan.set_default(ShotChoice{o.weapon, o.declaration.profile_index, kHidden});
        break;
    }
    const std::vector<ShotDeclaration> shots = plan.expand().shots;
    ASSERT_EQ(shots.size(), 2u);
    EXPECT_TRUE(shot_problems(gs, *gs.find_unit(kGants), ShootingType::Snap, shots).empty());
    const FiringPlanView view = firing_plan_view(gs, plan, false);
    ASSERT_EQ(view.rows.size(), 3u);
    EXPECT_FALSE(view.rows[0].target.has_value());
    EXPECT_EQ(view.rows[0].why, "can't see " + unit_player_name(gs, kHidden));
    for (const FiringRow& r : view.rows) {
        for (const FiringOption& o : r.options) EXPECT_EQ(o.target, kHidden);
    }
}

// 24.26: a [ONE SHOT] weapon is spent for the battle, so it fires only when the player picks it.
TEST(D190_FiringPlan, AOneShotWeaponFiresOnlyWhenPicked) {
    GameState gs = walled();
    Model& gant = gs.units[1].models[1];
    Weapon missile = *std::find_if(gant.weapons.begin(), gant.weapons.end(), [](const Weapon& w) {
        return !w.profiles.empty() && w.profiles.front().kind == WeaponKind::Ranged;
    });
    missile.name = "Seeker missile";
    missile.profiles.resize(1);
    missile.profiles.front().abilities.push_back(ability::OneShot{});
    gant.weapons.push_back(missile);
    const std::size_t index = gant.weapons.size() - 1;
    ShotPlan plan = aimed_plan(gs);
    ASSERT_EQ(plan.declarations_for(gant.id).size(), 1u);
    EXPECT_NE(plan.declarations_for(gant.id).front().weapon_index, index);
    const FiringPlanView view = firing_plan_view(gs, plan, false);
    const auto row = std::find_if(view.rows.begin(), view.rows.end(),
                                  [&](const FiringRow& r) { return r.weapons.front() == FiringWeapon{gant.id, index}; });
    ASSERT_NE(row, view.rows.end());
    EXPECT_FALSE(row->target.has_value());
    EXPECT_EQ(row->why, "one shot a battle: fires only if you pick it");
    ASSERT_FALSE(row->options.empty());
    set_firing_row(plan, *row, row->options.front());
    EXPECT_EQ(plan.declarations_for(gant.id).size(), 2u);
    EXPECT_TRUE(validate_action(gs, Side::B, plan.expand()).ok());
}

// D-071: the unit aimed at is reached only with a [HAZARDOUS] profile, so the weapon fires its other one elsewhere: the
// row says so.
TEST(D190_FiringPlan, AWeaponThatNeedsItsHazardousProfileSaysSo) {
    GameState gs = walled();
    gs.terrain.clear();
    gs.units[0].models[0].position = Position{300.0f, 500.0f, 0.0f};
    Model& gant = gs.units[1].models[0];
    for (Weapon& w : gant.weapons) {
        if (w.profiles.empty() || w.profiles.front().kind != WeaponKind::Ranged) continue;
        WeaponProfile charged = w.profiles.front();
        charged.name = w.name + " - supercharge";
        charged.abilities.push_back(ability::Hazardous{});
        w.profiles.front().name = w.name + " - standard";
        w.profiles.front().range_mm = 250.0f;
        charged.range_mm = 600.0f;
        w.profiles.push_back(charged);
    }
    const FiringPlanView view = firing_plan_view(gs, aimed_plan(gs), false);
    ASSERT_EQ(view.aimed, kHidden);
    const FiringRow& r = view.rows.at(0);
    EXPECT_EQ(r.target, kOpen);
    EXPECT_TRUE(r.switched);
    EXPECT_EQ(r.why, "can reach " + unit_player_name(gs, kHidden) + " only with a hazardous profile");
    EXPECT_EQ(view.note_title, "1 weapon fires at a different target.");
}

// D-148: a weapon a rule makes [HAZARDOUS] is one too: it fires only when picked.
TEST(D190_FiringPlan, AGrantedHazardousWeaponFiresOnlyWhenPicked) {
    const auto battle = [](bool volatile_weapons) {
        nlohmann::json scenario = wh40k::test::with_stock_rules(wh40k::test::small_battle(
            {wh40k::test::unit_json("chaos_chaos_space_marines/legionaries.json",
                                    {{"Legionary w/ boltgun", 4, {"Boltgun", "Bolt pistol", "Close combat weapon"}},
                                     {"Aspiring Champion", 1, {"Close combat weapon", "Bolt pistol", "Boltgun"}}},
                                    30.0f)},
            {wh40k::test::unit_json("tyranids/termagants.json",
                                    {{"Termagants", 10, {"Fleshborer", "Chitinous claws and teeth"}}}, 30.0f)}));
        if (volatile_weapons) wh40k::test::add_test_record(scenario, Side::A, "d167_volatile", {"Legionaries"});
        return wh40k::test::build(scenario);
    };
    for (const bool granted : {false, true}) {
        const GameState gs = battle(granted);
        ShotPlan plan(gs, gs.units[0].id, ShootingType::Normal);
        ASSERT_FALSE(plan.options().empty());
        // The bot's plans keep D-071's reading: the profile's own ability.
        EXPECT_TRUE(plan.unit_default().has_value());
        EXPECT_FALSE(plan.every_weapon_at(gs.units[1].id).shots.empty());
        plan.fire_every_weapon();
        for (const ShotOption& o : plan.options()) EXPECT_EQ(o.hazardous, granted);
        EXPECT_EQ(plan.unit_default().has_value(), !granted) << "D-071: no default when every option is hazardous";
    }
}

// A held weapon the player sends elsewhere is their choice: the row doesn't say it was forced there.
TEST(D190_FiringPlan, AHazardousWeaponSentElsewhereByThePlayerIsNotSwitched) {
    GameState gs = walled();
    gs.terrain.clear();
    for (Weapon& w : gs.units[1].models[0].weapons) {
        if (w.profiles.empty() || w.profiles.front().kind != WeaponKind::Ranged) continue;
        w.name = "Plasma gun";  // not the unit-wide choice
        for (WeaponProfile& p : w.profiles) {
            p.range_mm = 1200.0f;
            p.abilities.push_back(ability::Hazardous{});
        }
    }
    ShotPlan plan = aimed_plan(gs);
    const FiringPlanView before = firing_plan_view(gs, plan, false);
    const FiringRow& held = before.rows.at(0);
    EXPECT_FALSE(held.target.has_value());
    const auto open = std::find_if(held.options.begin(), held.options.end(),
                                   [](const FiringOption& o) { return o.target == kOpen; });
    ASSERT_NE(open, held.options.end());
    set_firing_row(plan, held, *open);
    const FiringRow row = firing_plan_view(gs, plan, false).rows.at(0);
    EXPECT_EQ(row.target, kOpen);
    EXPECT_TRUE(row.elsewhere);
    EXPECT_FALSE(row.switched);
    EXPECT_EQ(row.why, "");
}

// Holding a row's fire can merge it into another: the picked row is found by its weapon.
TEST(D190_FiringPlan, ThePickedRowIsFoundAgainAfterRowsMerge) {
    const GameState gs = walled();
    ShotPlan plan = aimed_plan(gs);
    const FiringPlanView each = firing_plan_view(gs, plan, false);
    for (std::size_t i = 0; i < 2; ++i) set_firing_row(plan, each.rows.at(i), std::nullopt);
    const FiringPlanView merged = firing_plan_view(gs, plan, true);
    for (const FiringRow& r : each.rows) {
        const FiringRow& found = merged.rows.at(firing_row_of(merged, r.weapons.front()));
        EXPECT_NE(std::find(found.weapons.begin(), found.weapons.end(), r.weapons.front()), found.weapons.end());
    }
    EXPECT_EQ(firing_row_of(merged, FiringWeapon{ModelId{999}, 0}), 0u);
}

// "Split fire..." on a unit only a [HAZARDOUS] weapon reaches: the plan is aimed at it, and the weapon holds fire.
TEST(D190_FiringPlan, SplitFireHoldsTheWeaponsOnlyThePlayerFires) {
    GameState gs = walled();
    gs.terrain.clear();
    for (Model& m : gs.units[1].models) {
        for (Weapon& w : m.weapons) {
            for (WeaponProfile& p : w.profiles) {
                if (p.kind != WeaponKind::Ranged) continue;
                p.range_mm = 1200.0f;
                p.abilities.push_back(ability::Hazardous{});
            }
        }
    }
    BoardInteraction board(gs, legal_actions(gs, Side::B));
    (void)board.click(gs, kGants);
    const ClickResult r = board.click(gs, kHidden);
    const auto custom = std::find_if(r.menu.begin(), r.menu.end(), [](const MenuEntry& e) { return e.custom; });
    ASSERT_NE(custom, r.menu.end());
    (void)board.choose(gs, *custom);
    ShotPlan* plan = board.shot_plan();
    ASSERT_NE(plan, nullptr);
    EXPECT_TRUE(plan->expand().shots.empty());
    plan->set_firing_deck(gs, {});  // the same plan made again keeps holding them
    EXPECT_TRUE(plan->expand().shots.empty());
    const FiringPlanView view = firing_plan_view(gs, *plan, false);
    EXPECT_EQ(view.aimed, kHidden);
    ASSERT_FALSE(view.rows.empty());
    EXPECT_EQ(view.rows.front().why, "hazardous: fires only if you pick it");
    set_firing_row(*plan, view.rows.front(), view.rows.front().options.front());
    EXPECT_EQ(plan->expand().shots.size(), 1u);
}

// D-190 part 30: a stratagem used with a target picked: the same pick on the board made anew.
TEST(D190_FiringPlan, TheSameUnitAndTargetArePickedAgain) {
    GameState gs = walled();
    gs.terrain.clear();
    const std::vector<GameAction> legal = legal_actions(gs, Side::B);
    BoardInteraction board(gs, legal);
    EXPECT_FALSE(board.shooter().has_value());
    (void)board.click(gs, kGants);
    const auto shooter = board.shooter();
    ASSERT_TRUE(shooter.has_value());
    EXPECT_EQ(shooter->unit, kGants);
    const ClickResult picked = board.click(gs, kOpen);
    ASSERT_FALSE(picked.menu.empty());

    BoardInteraction again(gs, legal);
    const ClickResult r = again.aim_again(gs, *shooter, kOpen);
    ASSERT_EQ(r.menu.size(), picked.menu.size());
    for (std::size_t i = 0; i < r.menu.size(); ++i) EXPECT_EQ(r.menu[i].action, picked.menu[i].action);
    EXPECT_EQ(again.actor(), kGants);

    BoardInteraction none(gs, {});  // it can't shoot any more
    EXPECT_TRUE(none.aim_again(gs, *shooter, kOpen).menu.empty());
    EXPECT_FALSE(none.actor().has_value());
}
