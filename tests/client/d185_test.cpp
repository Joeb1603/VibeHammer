// D-185 (the review's display fixes, 2026-12-22): units and models named as the board names them, rule and decision
// codes left out of player-facing text, the roles shown only once the roll-off decides them, the other models' shots
// named on the Shoot menu, and the inventory's reasons in words.

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

#include "action_text.hpp"
#include "attack_view.hpp"
#include "auto_actions.hpp"
#include "army_builder.hpp"
#include "battlefield_view.hpp"
#include "board_interaction.hpp"
#include "core/data/scenario_loader.hpp"
#include "core/engine/engine.hpp"
#include "dice_cards.hpp"
#include "pregame_notice.hpp"
#include "scenario_army_rules.hpp"
#include "session.hpp"
#include "session_fixtures.hpp"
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

TEST(D185_Codes, AppFaqAndMilestoneCodesGoLikeRuleNumbers) {
    EXPECT_EQ(plain_text("healed (app 02.02.04)"), "healed");
    EXPECT_EQ(plain_text("it takes to the skies (FAQ Q57)"), "it takes to the skies");
    EXPECT_EQ(plain_text("the bot keeps its plan (D-081, M77)"), "the bot keeps its plan");
    EXPECT_EQ(plain_text("D-076: the battle has ended"), "the battle has ended");
    // A word that only looks like a code stays.
    EXPECT_EQ(plain_text("an M4 road"), "an M4 road");
    EXPECT_EQ(plain_text("rule 05.01 says so"), "rule 05.01 says so");
}

TEST(D185_Codes, TheInventorysReasonsReadInWords) {
    EXPECT_EQ(rule_reason_words("D-147: no record yet"), "not in the game yet");
    EXPECT_EQ(rule_reason_words("D-147: not in the army's rules"), "not in this army's rules");
    EXPECT_FALSE(contains(rule_reason_words("24.02 (D-105): an unreadable core ability"), "D-105"));
}

// ---- names ----

TEST(D185_Names, OutsideAScopeIdsStay) {
    EXPECT_EQ(plain_text("unit 2 is destroyed"), "unit 2 is destroyed");
}

TEST(D185_Names, InsideAScopeUnitsAndModelsAreNamedAsTheBoardNamesThem) {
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

TEST(D185_Names, AUnitNoLongerInPlayIsNamedFromTheStart) {
    const GameState start = wh40k::test::shoot_step_state();
    GameState now = start;
    const UnitId gants = now.units[1].id;
    const std::string board = unit_display_name(start, gants);
    now.units.erase(now.units.begin() + 1);
    EXPECT_EQ(name_ids("unit " + std::to_string(gants.v) + " is destroyed", now, &start), board + " is destroyed");
}

TEST(D185_Names, ActionLabelsUseTheBoardNameWithoutTheId) {
    const GameState gs = wh40k::test::shoot_step_state();
    const UnitId gants = gs.units[1].id;
    EXPECT_EQ(action_label(gs, action::DeclareCharge{gants}), "Declare charge: " + unit_display_name(gs, gants));
}

TEST(D185_Names, AMirrorMatchsSameNameSaysItsSide) {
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

TEST(D185_Names, AMirrorMatchCountsEmbarkedUnitsAndNamesInsideAScope) {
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

TEST(D185_Names, AScopeReadsItsStatesWhenATextIsNamed) {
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

TEST(D185_Roles, TheRolesAreUndecidedUntilTheRollOff) {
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

TEST(D185_Roles, WithoutAMissionPackTheZonesAreKnownFromTheStart) {
    const GameState gs = wh40k::test::shoot_step_state();
    EXPECT_TRUE(roles_decided(gs));
}

// ---- the Shoot menu ----

TEST(D185_ShootMenu, TheOtherModelsShotsAreNamed) {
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

// ---- Part 2: army rules in scenario games (item 1) ----

TEST(D185_ScenarioArmyRules, TheStockListScenariosPlayWithArmyRules) {
    const std::vector<Faction> factions = load_factions(repo_root());
    const std::filesystem::path terrain = repo_root() / "data/scenarios/incursion_terrain_44x60.json";
    EXPECT_FALSE(scenario_army_rules_problem(terrain, repo_root(), factions).has_value());
    const GameState on = load_scenario_game(terrain, repo_root(), true, factions);
    ASSERT_TRUE(on.army_rules.has_value());
    // Without army rules it is the scenario as it was.
    EXPECT_EQ(load_scenario_game(terrain, repo_root(), false, factions), load_scenario(terrain, repo_root()));
    // Each roster's Warlord is marked.
    const auto warlords = std::count_if(on.units.begin(), on.units.end(), [](const Unit& u) {
        return std::any_of(u.models.begin(), u.models.end(), [](const Model& m) { return m.warlord; });
    });
    EXPECT_EQ(warlords, 2);
}

TEST(D185_ScenarioArmyRules, AScenarioOfOtherArmiesPlaysAsItIs) {
    const std::vector<Faction> factions = load_factions(repo_root());
    const std::filesystem::path v1 = repo_root() / "data/scenarios/v1_skirmish.json";
    EXPECT_TRUE(scenario_army_rules_problem(v1, repo_root(), factions).has_value());
    EXPECT_EQ(load_scenario_game(v1, repo_root(), true, factions), load_scenario(v1, repo_root()));
}

TEST(D185_Builder, TheStartingListsAreTheStockRosters) {
    // The game's builder starts on the stock list as mustered, so its army rules apply from the first game; the
    // default (D-142's start, which the older tests pin) keeps format-1 lists.
    ArmyBuilder b(repo_root(), true);
    for (const Side side : {Side::A, Side::B}) {
        const ArmyList& list = b.list(side);
        ASSERT_TRUE(list.roster.has_value()) << list.name;
        EXPECT_FALSE(list.roster->detachments.empty()) << list.name;
        EXPECT_TRUE(list.roster->warlord.has_value()) << list.name;
        EXPECT_TRUE(b.problems(side).empty()) << list.name;
        EXPECT_FALSE(b.edited(side));
    }
    EXPECT_TRUE(b.can_start());
    EXPECT_EQ(b.settings(), CustomBattleSettings{});  // the stock rosters are left out of the settings
    // Strike Force swaps in the Strike Force stock rosters.
    b.set_battle_size(BattleSize::StrikeForce);
    for (const Side side : {Side::A, Side::B}) {
        ASSERT_TRUE(b.list(side).roster.has_value());
        EXPECT_EQ(b.list(side).battle_size, BattleSize::StrikeForce);
    }
    // On the mission pack a side's disposition is its roster's: picking another records it there, so the list
    // still starts (D-141).
    const ArmyBuilder plain(repo_root());
    EXPECT_FALSE(plain.list(Side::A).roster.has_value());
    ASSERT_EQ(b.use_mission_pack(), std::nullopt);
    ASSERT_EQ(b.set_disposition(Side::B, ForceDisposition::PurgeTheFoe), std::nullopt);
    EXPECT_EQ(b.list(Side::B).roster->disposition, ForceDisposition::PurgeTheFoe);
    for (const auto& p : b.problems(Side::B)) {
        EXPECT_EQ(p.text.find("D-141: the roster's force disposition is"), std::string::npos) << p.text;
    }
}

// ---- Part 2: the log in words (item 3) ----

TEST(D297_MatchedPair, TheGamesBuilderStartsOnThePairAndTheCurrentListsStayLoadable) {
    ArmyBuilder b(repo_root(), true);
    const std::array<std::string, 2> pair{"data/armies/chaos_space_marines_matched_incursion.json",
                                          "data/armies/tyranids_matched_incursion.json"};
    const std::array<std::string, 2> current{"data/armies/chaos_space_marines_incursion.json",
                                             "data/armies/tyranids_incursion.json"};
    std::array<int, 2> points{};
    for (const Side side : {Side::A, Side::B}) {
        const std::size_t i = side_index(side);
        EXPECT_EQ(b.source(side), pair[i]);
        EXPECT_EQ(b.list(side), load_army(repo_root() / pair[i]));
        EXPECT_TRUE(b.problems(side).empty());
        points[i] = b.points(side);
        EXPECT_LE(points[i], 1000);
    }
    EXPECT_LE(std::abs(points[0] - points[1]), 15);  // matched within a few points
    // The leaders lead (19.01) whoever plays the side: the Lord the 10 Legionaries, the Broodlord the Genestealers and
    // the Prime the Warriors.
    EXPECT_EQ(b.list(Side::A).units[0].attached_to, std::optional<std::size_t>(1));
    EXPECT_EQ(b.list(Side::B).units[0].attached_to, std::optional<std::size_t>(1));
    EXPECT_EQ(b.list(Side::B).units[2].attached_to, std::optional<std::size_t>(3));
    // The lists of before are still stock lists to load, and a reset goes back to the pair.
    EXPECT_FALSE(b.load(Side::A, current[0]).has_value());
    EXPECT_EQ(b.list(Side::A), load_army(repo_root() / current[0]));
    b.reset_to_stock(Side::A);
    EXPECT_EQ(b.source(Side::A), pair[0]);
    // Strike Force has no pair: its stock lists, then the pair again at Incursion.
    b.set_battle_size(BattleSize::StrikeForce);
    EXPECT_EQ(b.source(Side::A), "data/armies/chaos_space_marines_strike_force.json");
    b.set_battle_size(BattleSize::Incursion);
    EXPECT_EQ(b.source(Side::A), pair[0]);
    // The list of before is still a stock list: unedited, it takes the Strike Force stock list with the size (D-118), and
    // a format-1 list of its units takes its roster (D-141 section 5).
    EXPECT_FALSE(b.load(Side::A, current[0]).has_value());
    b.set_battle_size(BattleSize::StrikeForce);
    EXPECT_EQ(b.source(Side::A), "data/armies/chaos_space_marines_strike_force.json");
    b.set_battle_size(BattleSize::Incursion);
    CustomBattleSettings saved;
    saved.army_a = load_army(repo_root() / current[0]);
    saved.army_a->roster.reset();
    b.apply(saved);
    EXPECT_FALSE(b.has_roster(Side::A));
    EXPECT_FALSE(b.start_roster(Side::A).has_value());
    EXPECT_EQ(b.list(Side::A), load_army(repo_root() / current[0]));
    // Every other reader (the arena, the scenarios, the older tests' builder) still plays default_army.
    const ArmyBuilder plain(repo_root());
    EXPECT_EQ(plain.source(Side::A), current[0]);
    EXPECT_EQ(plain.source(Side::B), current[1]);
}

TEST(D185_Log, EachStepIsHeadedByItsArmyAndItsButtonsWords) {
    GameSession session(wh40k::test::shoot_step_state());
    const GameState before = session.state();
    const GameAction end = action::EndShootStep{};
    const Side side = session.pending()->side;
    ASSERT_TRUE(session.submit(end).ok());
    const LogEntry& entry = session.log().back();
    EXPECT_EQ(entry.heading, before.side(side).name + ": " + action_label(before, end));
    EXPECT_EQ(step_heading(before, side, end), entry.heading);
    EXPECT_EQ(entry.label.rfind("Step ", 0), 0u);  // the log's step label stays (tests and saves read it)
}


// D-185 (Joe's game of 2026-12-22): a bot's shooting waited at a window just after it selected its targets (army rules
// on: FlowState::deferred_shooting, no AttackFlow yet). The view went at that window, so the hit rolls after it showed
// no lines; it is drawn from the deferred attacks now, and the hold keeps it.
TEST(D185_AttackView, AShootingWaitingForItsTriggeredRulesIsDrawn) {
    GameSession s(wh40k::test::shoot_step(3), {true, true}, {false, false});
    ASSERT_TRUE(s.submit(wh40k::test::rifle_volley(s.state())).ok());
    ASSERT_TRUE(s.state().flow.attack.has_value());
    const AttackFlow& flow = *s.state().flow.attack;
    GameState waiting = s.state();
    waiting.flow.deferred_shooting = DeferredShooting{flow.attacker, flow.context, flow.selections, ShootingType::Normal};
    waiting.flow.attack.reset();

    const std::optional<AttackView> view = attack_view(waiting);
    ASSERT_TRUE(view.has_value());
    EXPECT_EQ(view->attacker, flow.attacker);
    EXPECT_FALSE(view->lines.empty());
    EXPECT_TRUE(std::all_of(view->lines.begin(), view->lines.end(),
                            [](const AttackLine& l) { return l.state == AttackLineState::Now; }));
    EXPECT_NE(view->banner.find("shooting at"), std::string::npos) << view->banner;

    AttackViewHold hold;
    hold.update(waiting, false);  // the window's frame: no dice card yet
    EXPECT_TRUE(hold.view().has_value());
}

// D-185 (Joe, 2026-12-22): a 6 is gold and counted as critical on a hit card only when a critical hit changes something
// (D-181 item 12's critical_hits_matter): the Intercessors' bolt rifles have no such ability.
TEST(D185_Criticals, ASixThatChangesNothingIsNotMarkedCritical) {
    bool saw_six = false;
    for (std::uint64_t seed = 1; seed <= 20 && !saw_six; ++seed) {
        GameSession s(wh40k::test::shoot_step(seed), {true, true}, {false, false});
        ASSERT_TRUE(s.submit(wh40k::test::rifle_volley(s.state())).ok());
        for (const DiceCard& card : dice_cards(s.state(), s.log(), 0)) {
            if (card.title != "Hit rolls") continue;
            for (const DieFace& d : card.dice) {
                saw_six = saw_six || d.value == 6;
                EXPECT_FALSE(d.critical) << "seed " << seed;
            }
            EXPECT_EQ(card.result.find("critical"), std::string::npos) << card.result;
            EXPECT_EQ(card.need.find("critical"), std::string::npos) << card.need;
        }
    }
    EXPECT_TRUE(saw_six);
}

// D-185 (Joe's playtest of 2026-12-22): a unit eligible to fight with nothing to attack (12.04, 12.06) is drawn dim with
// why, stays a choice, and "Skip steps with nothing to do" passes for it (the Appendix's pass) when every unit left is
// like it.
TEST(D185_IdleFighter, AUnitWithNothingToAttackIsDimAndPassedFor) {
    using wh40k::test::decider;
    GameState gs = wh40k::test::load_v1_scenario();
    start_game(gs);
    while (gs.flow.stage != Stage::Charge) (void)apply_action(gs, decider(gs), legal_actions(gs, decider(gs)).front());
    gs.units[0].turn_flags.made_charge_move = true;  // eligible to fight (12.04), far from the Termagants
    gs.units[1].turn_flags.made_charge_move = true;
    (void)apply_action(gs, decider(gs), action::EndChargeStep{});
    while (gs.flow.stage == Stage::PileIn) (void)apply_action(gs, decider(gs), action::EndPileIns{});
    ASSERT_EQ(gs.flow.stage, Stage::Fight);
    ASSERT_TRUE(gs.pending && std::holds_alternative<decision::SelectUnitToFight>(gs.pending->kind));
    const Side side = gs.pending->side;
    const std::vector<GameAction> legal = legal_actions(gs, side);
    const UnitId unit = gs.units[side == Side::A ? 0 : 1].id;

    ASSERT_TRUE(idle_fighter_reason(gs, unit).has_value());
    EXPECT_NE(idle_fighter_reason(gs, unit)->find("Nothing to attack"), std::string::npos);
    const BoardInteraction board(gs, legal);
    EXPECT_TRUE(board.idle_fighter(unit));
    EXPECT_TRUE(board.clickable(unit));  // still a choice (12.04's alternation)
    EXPECT_TRUE(board.model_dimmed(unit, gs.find_unit(unit)->models.front().id));
    EXPECT_EQ(idle_fight_pass(gs, legal), std::optional<GameAction>(action::PassFight{}));
    AutoSettings settings;
    EXPECT_EQ(next_auto_action(gs, legal, settings), std::optional<GameAction>(action::PassFight{}));
    settings.skip_empty_steps = false;
    EXPECT_FALSE(next_auto_action(gs, legal, settings).has_value());

    // An enemy within 5" can be piled in towards: the unit has something to attack, and nothing is passed.
    GameState near = gs;
    Unit& enemy = near.units[side == Side::A ? 1 : 0];
    const Position at = near.find_unit(unit)->models.front().position;
    const Position from = enemy.models.front().position;
    for (Model& m : enemy.models) {
        m.position.x += at.x - from.x;
        m.position.y += at.y - from.y + (from.y > at.y ? 1.0f : -1.0f) * wh40k::test::in(3.5f);
    }
    EXPECT_FALSE(idle_fighter_reason(near, unit).has_value());
    EXPECT_FALSE(idle_fight_pass(near, legal_actions(near, side)).has_value());
}
