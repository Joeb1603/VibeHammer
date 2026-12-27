// D-183: the fixes of the whole-codebase review (2026-12-22) in core: a random value a rule subtracts from kept in the
// state's JSON, the points check with a unit a rule added, a destroyed unit no longer owed a forced fight (12.08), more
// than ten enemy units in reach, both sides' last models lost at once (D-007), files written whole or not at all, frozen
// datasheets in the reserves limit and the rules inventory, and the package's data folders. The client's and the bot's are
// in tests/client/d183_test.cpp and tests/ai/d183_test.cpp.

#include <gtest/gtest.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <set>
#include <string>
#include <variant>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/data/army_list.hpp"
#include "core/data/load_error.hpp"
#include "core/data/rules_inventory.hpp"
#include "core/data/text_file.hpp"
#include "core/data/unit_files.hpp"
#include "core/dice/dice.hpp"
#include "core/engine/engine.hpp"
#include "core/engine/internal.hpp"
#include "core/geometry/distance.hpp"
#include "core/geometry/oval.hpp"
#include "core/model/dice_expr.hpp"
#include "core/rules/random_characteristics.hpp"
#include "core/serialization/engine_json.hpp"
#include "core/serialization/json.hpp"
#include "core/state/flow.hpp"
#include "core/state/queries.hpp"
#include "support/army_rules_helpers.hpp"
#include "support/engine_helpers.hpp"
#include "support/long_tail_fixtures.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::test;
namespace fs = std::filesystem;

namespace {

constexpr std::size_t kMarines = 0;
constexpr std::size_t kGants = 1;

std::vector<GameEvent> act(GameState& gs, const GameAction& a) { return apply_action(gs, decider(gs), a); }
std::vector<GameEvent> act(GameState& gs, const GameAction& a, DiceSource& dice) {
    return apply_action(gs, decider(gs), a, dice);
}

// A one-model copy of units[index] at `pos`, with fresh turn and phase flags.
UnitId add_one_model_unit(GameState& gs, std::size_t index, Position pos) {
    const UnitId id = add_unit_copy(gs, index);
    Unit& u = *gs.find_unit(id);
    u.models.resize(1);
    u.models[0].position = pos;
    u.turn_flags = UnitTurnFlags{};
    u.phase_flags = UnitPhaseFlags{};
    return id;
}

// The V1 scenario at Side A's first Charge step. Nothing has moved: the front ranks are exactly 12"
// apart (D-008), so the Intercessors can declare a charge.
GameState charge_step_state() {
    GameState gs = wh40k::test::load_v1_scenario();
    start_game(gs);
    while (!(gs.flow.stage == Stage::Charge && turn_side(gs) == Side::A)) {
        apply_action(gs, decider(gs), legal_actions(gs, decider(gs)).front());
    }
    return gs;
}

UnitId id_of(const GameState& gs, std::size_t index) { return gs.units[index].id; }

// From the Charge step: end it and make no pile-in moves, reaching the Fight step.
void to_fight_step(GameState& gs) {
    act(gs, action::EndChargeStep{});
    while (gs.flow.stage == Stage::PileIn) act(gs, action::EndPileIns{});
    ASSERT_EQ(gs.flow.stage, Stage::Fight);
}

std::string read_text(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

// An empty folder of this test's own.
fs::path scratch(const std::string& name) {
    const fs::path dir = fs::path(::testing::TempDir()) / ("d183_" + name);
    fs::remove_all(dir);
    fs::create_directories(dir);
    return dir;
}

}  // namespace

// ---- 1. The package ----

TEST(D183_Package, EveryDataFolderTheGameReadsIsCopied) {
    // The game never reads data/bsdata (the fetch tool's alone) or data/bot_scenarios (wh40k_bot_scenarios', D-294). The
    // script checks the files themselves as it runs.
    const std::set<std::string> not_the_games{"bot_scenarios", "bsdata"};
    const std::string script = read_text(repo_root() / "tools" / "package.ps1");
    std::set<std::string> folders;
    for (const fs::directory_entry& e : fs::directory_iterator(repo_root() / "data")) {
        const std::string name = e.path().filename().string();
        if (e.is_directory() && !not_the_games.contains(name)) folders.insert(name);
    }
    EXPECT_TRUE(folders.contains("rules"));
    for (const std::string& f : folders) {
        EXPECT_NE(script.find("\"$root\\data\\" + f), std::string::npos) << "tools/package.ps1 doesn't copy data/" << f;
    }
}

// ---- 7. A random value a rule subtracts from ----

TEST(D183_DiceExpr, ASubtractedRandomValueRoundTrips) {
    for (const char* s : {"D6-1", "2D6-3", "D3-1", "(D6-1)/2", "D6", "D6+1", "(D6+1)/2", "D6/2", "3"}) {
        EXPECT_EQ(to_string(parse_modified_dice_expr(s)), s);
    }
    EXPECT_EQ(parse_modified_dice_expr("D6-1"), (DiceExpr{1, 6, -1}));
    for (const char* s : {"D6-", "-1", "D6--1", "D6-1x", "3-1"}) {
        EXPECT_THROW((void)parse_modified_dice_expr(s), DataError) << s;
    }
    EXPECT_THROW((void)parse_dice_expr("(D6-1)/2"), DataError);  // no datasheet's
}

TEST(D183_DiceExpr, TheStatesJsonKeepsIt) {
    for (const DiceExpr e : {DiceExpr{1, 6, -1}, DiceExpr{2, 3, -2}, DiceExpr{1, 6, -1, 2}, DiceExpr{1, 6, 2}}) {
        AttackProfile p;
        p.damage = e;
        EXPECT_EQ(Json(p).get<AttackProfile>(), p) << to_string(e);
        RandomAttackDice r;  // Paroxysm: "subtract 1 from the Attacks characteristic"
        r.attacks = e;
        EXPECT_EQ(Json(r).get<RandomAttackDice>(), r) << to_string(e);
    }
}

// ---- 3. Units a rule adds are worth no points ----

TEST(D183_AddedUnits, AGameCountingPointsLoadsWithOne) {
    GameState gs = long_tail::seed_spore_mines_window();
    const auto with_points = [](Unit& u) {
        u.points = 100;
        u.starting_wounds = 0;
        for (const Model& m : u.models) u.starting_wounds += m.characteristics.wounds;
    };
    for (Unit& u : gs.units) with_points(u);
    for (Unit& u : gs.reserves) with_points(u);
    gs.result_rule = ResultRule::PointsDestroyed;
    const std::size_t before = gs.units.size();
    const std::optional<GameAction> use = long_tail::seed_spore_mines_use(gs);
    ASSERT_TRUE(use.has_value());
    (void)apply_action(gs, decider(gs), *use);
    for (int i = 0; i < 5 && gs.units.size() == before && gs.pending; ++i) {
        const std::vector<GameAction> legal = legal_actions(gs, decider(gs));
        ASSERT_FALSE(legal.empty());
        (void)apply_action(gs, decider(gs), legal.front());
    }
    ASSERT_GT(gs.units.size(), before);
    EXPECT_EQ(gs.units.back().points, 0);  // D-175
    EXPECT_EQ(Json(gs).get<GameState>(), gs);

    // Any other unit without points is still refused (D-076), and so is one of the initial state.
    GameState bad = gs;
    bad.units.front().points = 0;
    bad.units.front().starting_wounds = 0;
    EXPECT_THROW((void)Json(bad).get<GameState>(), DataError);
    GameState initial = gs;
    initial.flow = FlowState{};
    initial.pending.reset();
    EXPECT_THROW((void)Json(initial).get<GameState>(), DataError);
}

// ---- 4. 12.08 forced fights ----

TEST(D183_ForcedFights, AUnitDestroyedBeforeItsForcedFightIsNotWaitedFor) {
    // One Intercessor (1 wound left) has charged one Termagant. Two more one-Termagant units stand 2.5"
    // away, north-east and south-east of it.
    GameState gs = after_successful_charge();
    Unit& marines = gs.units[kMarines];
    const Model east = marines.models[4];
    marines.models = {east};
    marines.models[0].wounds_remaining = 1;
    const Model* front = &gs.units[kGants].models[0];
    for (const Model& m : gs.units[kGants].models) {
        if (base_distance(m.position, m.base, east.position, east.base) <
            base_distance(front->position, front->base, east.position, east.base)) {
            front = &m;
        }
    }
    const Model gant = *front;
    gs.units[kGants].models = {gant};
    const float d = 92.0f;  // centre offset east: about 2.5" edge to edge at +/-18 mm north/south
    const UnitId third = add_one_model_unit(gs, kGants, Position{east.position.x + d, east.position.y + 18.0f, 0});
    const UnitId fourth = add_one_model_unit(gs, kGants, Position{east.position.x + d, east.position.y - 18.0f, 0});
    ASSERT_FALSE(is_engaged(gs, *gs.find_unit(third)));
    add_one_model_unit(gs, kGants, Position{40.0f, 560.0f, 0});
    add_one_model_unit(gs, kMarines, Position{560.0f, 560.0f, 0});
    gs.units[kMarines].abilities.push_back(make_ability_text("Deadly Demise 1", "x"));
    to_fight_step(gs);

    // The Intercessor destroys the Termagant it charged; units 3 and 4 are not eligible to fight.
    act(gs, action::SelectToFight{id_of(gs, kMarines), FightType::Normal});
    ScriptedDice kill{6, 6, 6, 6, 6, 6, 1, 1, 1};
    act(gs, first_melee_options(gs, id_of(gs, kMarines)), kill);
    wh40k::test::answer_casualties(gs);  // D-051: the forced casualty is still picked
    ASSERT_EQ(gs.flow.stage, Stage::Consolidate);

    // Engaging Consolidation into both: Side B must make both fight (12.08).
    act(gs, action::StartConsolidation{id_of(gs, kMarines), {third, fourth}});
    const Model& m = gs.units[kMarines].models[0];
    act(gs, action::ProposeModelMove{m.id, {Position{m.position.x + in(0.9f), m.position.y, 0}}});
    act(gs, action::CommitUnitMove{});
    ASSERT_EQ(gs.flow.forced_fights, (std::vector<UnitId>{third, fourth}));

    // Unit 3's fight destroys the Intercessor, whose Deadly Demise 1 (a 6) destroys units 3 and 4: unit 4's forced fight
    // is dropped and the game goes on.
    act(gs, action::SelectToFight{third, FightType::Normal});
    struct Lethal final : DiceSource {
        int n = 0;
        [[nodiscard]] int roll_d6() override {
            ++n;
            return n == 3 ? 1 : 6;  // hit, wound, failed save, then Deadly Demise's 6
        }
    } lethal;
    act(gs, first_melee_options(gs, third), lethal);
    for (int i = 0; i < 20 && gs.pending && std::holds_alternative<decision::OrderCasualties>(gs.pending->kind); ++i) {
        const UnitId target = std::get<decision::OrderCasualties>(gs.pending->kind).target;
        act(gs, action::OrderCasualties{target, model_ids(*gs.find_unit(target))}, lethal);
    }
    ASSERT_TRUE(gs.find_unit(fourth)->models.empty());
    EXPECT_TRUE(gs.flow.forced_fights.empty());
    ASSERT_TRUE(gs.pending.has_value());
    EXPECT_FALSE(std::holds_alternative<decision::ForcedFight>(gs.pending->kind));
    EXPECT_FALSE(legal_actions(gs, decider(gs)).empty());
}

// ---- 8. More than ten units ----

TEST(D183_TargetSets, EveryUnitIsInASetBeyondTen) {
    std::vector<UnitId> ids;
    for (std::uint32_t i = 1; i <= 12; ++i) ids.push_back(UnitId{i});
    const std::vector<std::vector<UnitId>> ten = detail::nonempty_subsets({ids.begin(), ids.begin() + 10});
    EXPECT_EQ(ten.size(), 1023u);
    const std::vector<std::vector<UnitId>> all = detail::nonempty_subsets(ids);
    EXPECT_TRUE(std::equal(ten.begin(), ten.end(), all.begin()));  // the first ten's as before
    EXPECT_EQ(all.size(), 1023u + 1u + 10u + 1u + 11u);
    const auto listed = [&all](const std::vector<UnitId>& s) { return std::find(all.begin(), all.end(), s) != all.end(); };
    EXPECT_TRUE(listed({UnitId{11}}));
    EXPECT_TRUE(listed({UnitId{12}}));
    EXPECT_TRUE(listed({UnitId{3}, UnitId{11}}));
    EXPECT_TRUE(listed({UnitId{11}, UnitId{12}}));
}

TEST(D183_TargetSets, ATwelfthUnitCanBeCharged) {
    GameState gs = charge_step_state();
    const Position front = std::max_element(gs.units[kMarines].models.begin(), gs.units[kMarines].models.end(),
                                            [](const Model& a, const Model& b) { return a.position.y < b.position.y; })
                               ->position;
    for (Model& m : gs.units[kGants].models) m.position.y = front.y + in(11);  // units[1]: in the way of nothing
    std::vector<UnitId> ids;
    for (int i = 0; i < 11; ++i) {
        ids.push_back(add_one_model_unit(gs, kGants, Position{front.x - in(10) + in(1.6f) * static_cast<float>(i),
                                                              front.y + in(9), 0.0f}));
    }
    const UnitId last = ids.back();
    gs.find_unit(last)->models[0].position = Position{front.x + in(1), front.y + in(5), 0.0f};
    ScriptedDice twelve{6, 6};
    act(gs, action::DeclareCharge{gs.units[kMarines].id}, twelve);
    ASSERT_TRUE(gs.pending.has_value());
    const std::vector<GameAction> legal = legal_actions(gs, decider(gs));
    EXPECT_TRUE(std::any_of(legal.begin(), legal.end(), [last](const GameAction& a) {
        const auto* c = std::get_if<action::StartChargeMove>(&a);
        return c != nullptr && c->targets == std::vector<UnitId>{last};
    }));
}

// ---- D-007: both sides' last models at once ----

TEST(D183_GameEnd, BothSidesLosingTheirLastModelsAtOnceEndsTheGameByItsResultRule) {
    GameState gs = charge_step_state();
    for (Unit& u : gs.units) u.models.clear();
    act(gs, action::EndChargeStep{});
    ASSERT_TRUE(gs.result.has_value());
    EXPECT_EQ(gs.result->winner, std::nullopt);
    EXPECT_NE(gs.result->reason.find("both sides lost their last models at once"), std::string::npos) << gs.result->reason;

    // D-076: points destroyed decide it: Side A lost 80, Side B 100.
    GameState points = charge_step_state();
    points.result_rule = ResultRule::PointsDestroyed;
    for (Unit& u : points.units) {
        u.points = u.side == Side::A ? 80 : 100;
        u.starting_wounds = 10;
        u.models.clear();
    }
    act(points, action::EndChargeStep{});
    ASSERT_TRUE(points.result.has_value());
    EXPECT_EQ(points.result->winner, Side::A);
}

// ---- 5. Files written whole or not at all ----

TEST(D183_TextFile, WritesReplacesAndKeepsTheOldFileOnAFailure) {
    const fs::path dir = scratch("text");
    const fs::path file = dir / "a.json";
    write_text_file(file, "one\n");
    EXPECT_EQ(read_text(file), "one\n");
    write_text_file(file, "two\n");
    EXPECT_EQ(read_text(file), "two\n");
    EXPECT_EQ(std::distance(fs::directory_iterator(dir), fs::directory_iterator()), 1);  // nothing left beside it

    // The new text can't be written (its place is taken by a folder): the old file stays, and it is reported.
    fs::create_directories(dir / "a.json.tmp" / "x");
    EXPECT_THROW(write_text_file(file, "three\n"), DataError);
    EXPECT_EQ(read_text(file), "two\n");
    fs::remove_all(dir / "a.json.tmp");
    // The file can't be replaced (it is a folder): reported, with nothing left beside it.
    fs::create_directories(dir / "folder" / "x");
    EXPECT_THROW(write_text_file(dir / "folder", "x"), DataError);
    EXPECT_FALSE(fs::exists(dir / "folder.tmp"));
    EXPECT_THROW(write_text_file(dir / "no such folder" / "b.json", "x"), DataError);
#ifdef __linux__
    // A full disk: every write succeeds and the flush fails.
    fs::create_symlink("/dev/full", dir / "a.json.tmp");
    EXPECT_THROW(write_text_file(file, "four\n"), DataError);
    EXPECT_EQ(read_text(file), "two\n");
    EXPECT_FALSE(fs::exists(fs::symlink_status(dir / "a.json.tmp")));
#endif
}

TEST(D183_TextFile, AnArmyListThatCantBeSavedKeepsItsFile) {
    const fs::path dir = scratch("army");
    const fs::path file = dir / "list.json";
    save_army(tyranids_strike_force(), file);
    const std::string before = read_text(file);
    fs::create_directories(dir / "list.json.tmp" / "x");
    ArmyList other = tyranids_strike_force();
    other.name = "Another";
    EXPECT_THROW(save_army(other, file), DataError);
    EXPECT_EQ(read_text(file), before);
}

// ---- Smaller points ----

TEST(D183_Stages, RedeployIsBeforeTheBattle) {
    for (const Stage s : {Stage::NotStarted, Stage::Deploy, Stage::Redeploy, Stage::PreBattle}) {
        EXPECT_TRUE(is_before_battle(s)) << stage_name(s);
    }
    for (const Stage s : {Stage::StartOfBattleRound, Stage::MoveUnits, Stage::Fight, Stage::GameOver}) {
        EXPECT_FALSE(is_before_battle(s)) << stage_name(s);
    }
}

TEST(D183_Geometry, PointAroundIsExactOnTheAxes) {
    const Position c{100.0f, 200.0f, 0.0f};
    EXPECT_EQ(point_around(c, 25.0f, 0.0), (Position{125.0f, 200.0f, 0.0f}));
    EXPECT_EQ(point_around(c, 25.0f, 90.0), (Position{100.0f, 225.0f, 0.0f}));
    EXPECT_EQ(point_around(c, 25.0f, 180.0), (Position{75.0f, 200.0f, 0.0f}));
    EXPECT_EQ(point_around(c, 25.0f, 270.0), (Position{100.0f, 175.0f, 0.0f}));
    EXPECT_NEAR(centre_distance(c, point_around(c, 25.0f, 37.0)), 25.0f, 1e-4f);
}

namespace {

std::string frozen(const std::string& path) { return "data/frozen/0f9035541630/" + path.substr(5); }

// A frozen path's datasheet is the file it was copied from (D-145), as in m143_frozen_test.cpp.
DatasheetResolver frozen_resolver() {
    return [](const std::string& unit_file) { return stock_resolver()(unfrozen_path(unit_file)); };
}

}  // namespace

TEST(D183_Frozen, AFrozenTyrannocyteIsUncountedInReservesToo) {
    // As AR_AerialSeeding's list, its datasheets named by frozen copies (an older list after a data swap).
    ArmyList list = tyranids_strike_force();
    for (ArmyUnit& u : list.units) u.reserves = false;
    ArmyUnit cyte;
    cyte.unit_file = "data/units/library_tyranids/tyrannocyte.json";
    cyte.models.push_back(ArmyModelGroup{"Tyrannocyte", 1, {"Flensing Whips", "Tyrannocyte Bio-weapons"}});
    cyte.reserves = true;
    list.units.push_back(cyte);
    for (ArmyUnit& u : list.units) u.unit_file = frozen(u.unit_file);
    const Faction* f = find_faction(stock_factions(), list.faction);
    ASSERT_NE(f, nullptr);
    const std::vector<ArmyProblem> problems = army_problems(list, *f, frozen_resolver(), 100);
    EXPECT_TRUE(std::none_of(problems.begin(), problems.end(), [](const ArmyProblem& p) {
        return p.reason.find("the units in strategic reserves cost") != std::string::npos;
    }));
}

TEST(D183_Frozen, TheInventoryAppliesAFrozenListsDatasheetRules) {
    ArmyList list = tyranids_strike_force();
    const Faction* f = find_faction(stock_factions(), list.faction);
    ASSERT_NE(f, nullptr);
    const InventorySide side{&list, f->loaded.data.get(), f->loaded.records.get()};
    const SideInventory live = side_inventory(side, stock_resolver());
    for (ArmyUnit& u : list.units) u.unit_file = frozen(u.unit_file);
    const SideInventory old = side_inventory(side, frozen_resolver());
    ASSERT_EQ(old.rules.size(), live.rules.size());
    for (std::size_t i = 0; i < live.rules.size(); ++i) {
        EXPECT_EQ(old.rules[i].key, live.rules[i].key);
        EXPECT_EQ(old.rules[i].status, live.rules[i].status) << live.rules[i].name;
    }
}
