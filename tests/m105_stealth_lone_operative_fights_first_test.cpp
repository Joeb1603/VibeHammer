// M105 (D-107): 24.33 Stealth, 24.24 Lone Operative (with the app's 24.24.01 and 02.02.01) and 24.13 Fights First as a
// datasheet ability (12.04). No datasheet in data/units/ has any of the three (D-105: the Genestealers' Stealth is hidden
// without Chameleonic), so the tests give the V1 units stand-in abilities (as D-101 part 8 and D-106 did).

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <string>
#include <variant>
#include <vector>

#include "core/data/datasheet.hpp"
#include "core/data/load_error.hpp"
#include "core/data/scenario_loader.hpp"
#include "core/dice/dice.hpp"
#include "core/engine/engine.hpp"
#include "core/engine/movement.hpp"
#include "core/engine/replay.hpp"
#include "core/geometry/terrain_shape.hpp"
#include "core/rules/attacks.hpp"
#include "core/rules/charge.hpp"
#include "core/rules/core_abilities.hpp"
#include "core/rules/shooting.hpp"
#include "core/rules/terrain.hpp"
#include "core/serialization/engine_json.hpp"
#include "core/serialization/json.hpp"
#include "core/state/queries.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using wh40k::test::at;
using wh40k::test::decider;
using wh40k::test::events_of;
using wh40k::test::in;
using wh40k::test::rejection;
using wh40k::test::repo_root;
using wh40k::test::shoot_step_state;
using Json = nlohmann::json;

namespace {

constexpr std::size_t kMarines = 0;
constexpr std::size_t kGants = 1;
constexpr std::size_t kBoltRifle = 0;
constexpr std::size_t kFocused = 0;

void give(Unit& u, std::vector<std::string> abilities) {
    for (const std::string& a : abilities) u.abilities.push_back(make_ability_text(a, "stand-in (M105)"));
}

void row(Unit& u, float x_in, float y_in, float step_in) {
    for (std::size_t i = 0; i < u.models.size(); ++i) u.models[i].position = at(x_in + step_in * static_cast<float>(i), y_in);
}

// Side A's Shoot step on the V1 scenario: the Intercessors along y = 6" and the Termagants along y = `gants_y`, with
// these stand-in abilities on the Termagants. At y = 17" the closest bases are 9.88" apart, at y = 20" 12.88".
GameState marines_shoot(std::vector<std::string> gant_abilities, float gants_y = 17.0f) {
    GameState gs = shoot_step_state(Side::A);
    row(gs.units[kMarines], 10.0f, 6.0f, 1.5f);
    row(gs.units[kGants], 4.0f, gants_y, 1.3f);
    give(gs.units[kGants], std::move(gant_abilities));
    return gs;
}

// The first `n` Intercessors fire their Bolt Rifles (Focused Fire: BS 3+, 24") at the Termagants.
action::Shoot rifles(const GameState& gs, std::size_t n, ShootingType type = ShootingType::Normal) {
    action::Shoot a{gs.units[kMarines].id, type, {}};
    for (std::size_t i = 0; i < n; ++i) {
        a.shots.push_back(ShotDeclaration{gs.units[kMarines].models[i].id, kBoltRifle, kFocused, gs.units[kGants].id});
    }
    return a;
}

std::vector<WeaponSelection> selections_of(const GameState& gs, const action::Shoot& a) {
    return make_weapon_selections(gs, *gs.find_unit(a.unit), a.type, a.shots);
}

// The skill of the batches the attacks would be resolved with (13.08: the BS worsened by 1).
std::optional<int> batch_skill(const GameState& gs, const action::Shoot& a) {
    const auto sels = selections_of(gs, a);
    const auto batches = gather_attack_batches(gs, sels, shooting_context(gs, *gs.find_unit(a.unit), a.type));
    if (batches.empty()) return std::nullopt;
    return batches.front().profile.skill;
}

TerrainShape rect_in(float x0, float x1, float y0, float y1) {
    return polygon_shape({at(x0, y0), at(x1, y0), at(x1, y1), at(x0, y1)});
}

// M88's barricade area between the units at y 10-13 (an obscuring area, 13.10): neither unit sees the other.
std::vector<TerrainArea> barricades() {
    TerrainFeature f;
    f.name = "Barricades";
    f.category = TerrainCategory::Light;
    f.shape = rect_in(1, 23, 11.4f, 11.6f);
    TerrainArea a;
    a.name = "Barricades";
    a.shape = rect_in(0.5f, 23.5f, 10, 13);
    a.features = {f};
    return {a};
}

void give_indirect_fire(GameState& gs) {
    for (Model& m : gs.units[kMarines].models) {
        m.weapons[kBoltRifle].profiles[kFocused].abilities.push_back(ability::IndirectFire{});
    }
}

// The V1 scenario's Side A Charge step after the Intercessors' successful charge, then on to the Fight step: Side A's
// Intercessors and Side B's Termagants engaged. `charged`: keep the charge's Fights First (11.04); otherwise it is taken
// away (the units engaged as if from an earlier turn). The Termagants get these stand-in abilities.
GameState fight_step(bool charged, std::vector<std::string> gant_abilities, std::vector<std::string> marine_abilities = {}) {
    GameState gs = wh40k::test::after_successful_charge();
    if (!charged) gs.units[kMarines].turn_flags.fights_first = false;
    give(gs.units[kGants], std::move(gant_abilities));
    give(gs.units[kMarines], std::move(marine_abilities));
    for (int guard = 0; guard < 40 && !(gs.pending && std::holds_alternative<decision::SelectUnitToFight>(gs.pending->kind));
         ++guard) {
        apply_action(gs, decider(gs), legal_actions(gs, decider(gs)).front());
    }
    return gs;
}

bool offered(const GameState& gs, Side side, const GameAction& a) {
    const auto legal = legal_actions(gs, side);
    return std::find(legal.begin(), legal.end(), a) != legal.end();
}

Json v1_scenario() { return read_json_file(repo_root() / "data/scenarios/v1_skirmish.json"); }

// build_game_state of the V1 scenario with `ability` added to every datasheet: the DataError's text, or "" if built.
std::string load_problem(const std::string& ability) {
    const DatasheetResolver with = [&ability](const std::string& file) {
        Datasheet d = load_datasheet(repo_root() / file);
        d.abilities.push_back(make_ability_text(ability, "stand-in"));
        return d;
    };
    try {
        (void)build_game_state(v1_scenario(), with);
    } catch (const DataError& e) {
        return e.what();
    }
    return "";
}

}  // namespace

// ==== 24.33 Stealth ====

TEST(R24_33_Stealth, EveryRangedAttackAtTheUnitHasTheBenefitOfCoverWithoutTerrain) {
    const GameState plain = marines_shoot({});
    const GameState stealthy = marines_shoot({"Stealth"});
    ASSERT_TRUE(plain.terrain.empty());
    EXPECT_FALSE(has_stealth(plain.units[kGants]));
    EXPECT_TRUE(has_stealth(stealthy.units[kGants]));
    for (const WeaponSelection& s : selections_of(plain, rifles(plain, 5))) EXPECT_FALSE(s.benefit_of_cover);
    for (const WeaponSelection& s : selections_of(stealthy, rifles(stealthy, 5))) EXPECT_TRUE(s.benefit_of_cover);
    // 13.08: the BS worsened by 1 (3+ to 4+).
    EXPECT_EQ(batch_skill(plain, rifles(plain, 5)), 3);
    EXPECT_EQ(batch_skill(stealthy, rifles(stealthy, 5)), 4);
}

TEST(R24_33_Stealth, TheEngineRecordsItAtSelectTargetsAndRollsAgainstTheWorsenedBS) {
    GameState gs = marines_shoot({"Stealth"});
    // One Bolt Rifle within half range: two attacks ([RAPID FIRE 1]) at BS 4+ with [HEAVY]'s +1. A 2 misses under
    // Stealth (it would hit at 3+).
    ScriptedDice dice{2, 2};
    const auto events = apply_action(gs, Side::A, rifles(gs, 1), dice);
    const auto started = events_of<event::ShootingStarted>(events);
    ASSERT_EQ(started.size(), 1u);
    ASSERT_EQ(started[0].selections.size(), 1u);
    EXPECT_TRUE(started[0].selections[0].benefit_of_cover);
    const auto hits = events_of<event::HitRollsMade>(events);
    ASSERT_EQ(hits.size(), 1u);
    EXPECT_EQ(hits[0].rolls.hits(), 0);
}

TEST(R24_33_Stealth, NotAgainstIgnoresCoverOrAPsychicWeapon) {
    GameState gs = marines_shoot({"Stealth"});
    // 24.18: "including from rules that give a model or unit the benefit of cover (e.g. Stealth)".
    gs.units[kMarines].models[0].weapons[kBoltRifle].profiles[kFocused].abilities.push_back(ability::IgnoresCover{});
    // 24.29: a [PSYCHIC] weapon ignores the modifiers that worsen its BS.
    gs.units[kMarines].models[1].weapons[kBoltRifle].profiles[kFocused].abilities.push_back(ability::Psychic{});
    const auto sels = selections_of(gs, rifles(gs, 3));
    ASSERT_EQ(sels.size(), 3u);
    EXPECT_FALSE(sels[0].benefit_of_cover);
    EXPECT_FALSE(sels[1].benefit_of_cover);
    EXPECT_TRUE(sels[2].benefit_of_cover);
}

TEST(R24_33_Stealth, WithTerrainItAddsNothingToCoverTheUnitAlreadyHas) {
    // Behind the barricades with [INDIRECT FIRE]: 10.07 gives the cover already; Stealth gives the same benefit once.
    GameState gs = marines_shoot({"Stealth"});
    gs.terrain = barricades();
    give_indirect_fire(gs);
    const auto sels = selections_of(gs, rifles(gs, 2, ShootingType::Indirect));
    ASSERT_EQ(sels.size(), 2u);
    EXPECT_TRUE(sels[0].benefit_of_cover);
    EXPECT_EQ(batch_skill(gs, rifles(gs, 2, ShootingType::Indirect)), 4);  // worsened once, not twice
}

TEST(R24_33_Stealth, AnUnreadableOneIsReportedInPlayAndRefusedAtLoad) {
    GameState gs = marines_shoot({"Stealth (Aura)"});
    EXPECT_FALSE(has_stealth(gs.units[kGants]));
    ScriptedDice dice{1, 1};
    const auto events = apply_action(gs, Side::A, rifles(gs, 1), dice);
    const auto reports = events_of<event::UnreadableAbility>(events);
    ASSERT_EQ(reports.size(), 1u);
    EXPECT_EQ(reports[0].unit, gs.units[kGants].id);
    EXPECT_EQ(reports[0].text, "Stealth (Aura)");
    EXPECT_EQ(reports[0].rule, "24.33");
    EXPECT_FALSE(events_of<event::ShootingStarted>(events).front().selections.front().benefit_of_cover);
    const std::string problem = load_problem("Stealth (Aura)");
    EXPECT_EQ(problem.rfind("24.33", 0), 0u) << problem;
    EXPECT_EQ(load_problem("Stealth"), "");
}

// ==== 24.24 Lone Operative ====

TEST(R24_24_LoneOperative, NotVisibleToEnemyModelsMoreThan12InchesAway) {
    const GameState near = marines_shoot({"Lone Operative"}, 17.0f);
    const GameState far = marines_shoot({"Lone Operative"}, 20.0f);
    const GameState plain_far = marines_shoot({}, 20.0f);
    EXPECT_EQ(lone_operative_mm(near.units[kGants]), in(12.0f));
    const Model& sergeant = near.units[kMarines].models[0];
    EXPECT_TRUE(unit_visible_to_model(near, sergeant, near.units[kGants]));
    EXPECT_FALSE(unit_visible_to_model(far, far.units[kMarines].models[0], far.units[kGants]));
    EXPECT_TRUE(unit_visible_to_model(plain_far, plain_far.units[kMarines].models[0], plain_far.units[kGants]));
    EXPECT_FALSE(model_visible_to_model(far, far.units[kMarines].models[0], far.units[kGants], far.units[kGants].models[0]));
    // The Shoot is refused with the rule (no target for any rifle), and no Shoot template is offered.
    const auto why = rejection(far, Side::A, rifles(far, 1));
    ASSERT_FALSE(why.empty());
    EXPECT_EQ(why.front().rfind("24.24", 0), 0u) << why.front();
    EXPECT_NE(why.front().find("12.00\""), std::string::npos) << why.front();
    EXPECT_TRUE(shot_options(far, far.units[kMarines], ShootingType::Normal).empty());
    EXPECT_FALSE(shot_options(near, near.units[kMarines], ShootingType::Normal).empty());
}

TEST(R24_24_LoneOperative, EachModelIsJudgedFromWhereItIs) {
    // The Termagants along y = 20" (12.88" from the Intercessors' row); the Sergeant steps 1" forward, within 12".
    GameState gs = marines_shoot({"Lone Operative"}, 20.0f);
    gs.units[kMarines].models[0].position.y += in(1.0f);
    const auto problems = shot_problems(gs, gs.units[kMarines], ShootingType::Normal, rifles(gs, 2).shots);
    ASSERT_EQ(problems.size(), 1u);  // only the second rifle's
    EXPECT_NE(problems.front().find("model " + std::to_string(gs.units[kMarines].models[1].id.v)), std::string::npos);
    const action::Shoot one = rifles(gs, 1);
    EXPECT_TRUE(validate_action(gs, Side::A, one).ok());
}

TEST(R24_24_LoneOperative, TheFormLoneOperativeXTheHighestInstanceAndTheAppsBounds) {
    EXPECT_TRUE(unit_visible_to_model(marines_shoot({"Lone Operative 15\""}, 20.0f),
                                      marines_shoot({}, 20.0f).units[kMarines].models[0],
                                      marines_shoot({"Lone Operative 15\""}, 20.0f).units[kGants]));
    Unit u = marines_shoot({}).units[kGants];
    EXPECT_FALSE(lone_operative_mm(u).has_value());
    give(u, {"Lone Operative 15\"", "Lone Operative"});
    EXPECT_EQ(lone_operative_mm(u), in(15.0f));  // 24.02 / app 24.24.01: the highest
    Unit short_x = marines_shoot({}).units[kGants];
    give(short_x, {"Lone Operative 6\""});
    EXPECT_EQ(lone_operative_mm(short_x), in(9.0f));  // app 02.02.01: no better than 9"
    Unit long_x = marines_shoot({}).units[kGants];
    give(long_x, {"Lone Operative 36\""});
    EXPECT_EQ(lone_operative_mm(long_x), in(30.0f));  // and no worse than 30"
}

TEST(R24_24_LoneOperative, OnlyEnemyModelsAreKeptAway) {
    GameState gs = marines_shoot({"Lone Operative"}, 20.0f);
    // A friendly unit far from the Termagants still sees them (10.07: "visible to one or more friendly units").
    const UnitId friend_id = wh40k::test::add_unit_copy(gs, kGants);
    Unit& friends = *gs.find_unit(friend_id);
    row(friends, 4.0f, 2.0f, 1.3f);
    EXPECT_FALSE(beyond_lone_operative(gs, friends.models[0], gs.units[kGants]));
    EXPECT_TRUE(beyond_lone_operative(gs, gs.units[kMarines].models[0], gs.units[kGants]));
    EXPECT_TRUE(unit_visible_to_side(gs, Side::B, gs.units[kGants]));
    EXPECT_FALSE(unit_visible_to_side(gs, Side::A, gs.units[kGants]));
}

TEST(R24_24_LoneOperative, WithTerrainTheVisibilityProblemNamesIt) {
    GameState gs = marines_shoot({"Lone Operative"}, 20.0f);
    gs.terrain = barricades();
    const VisibilityProblem p = visibility_problem(gs, gs.units[kMarines].models[0], gs.units[kGants]);
    EXPECT_EQ(p.kind, VisibilityProblemKind::LoneOperative);
    EXPECT_EQ(p.text.rfind("24.24", 0), 0u) << p.text;
    // Within 12" the barricades are the reason (13.10).
    GameState near = marines_shoot({"Lone Operative"}, 17.0f);
    near.terrain = barricades();
    EXPECT_EQ(visibility_problem(near, near.units[kMarines].models[0], near.units[kGants]).kind,
              VisibilityProblemKind::Terrain);
}

TEST(R24_24_LoneOperative, IndirectFireCanTargetItOnlyFromWithinX) {
    // 10.07: [INDIRECT FIRE] targets a unit nobody can see, but not a Lone Operative more than 12" from the model.
    GameState far = marines_shoot({"Lone Operative"}, 20.0f);
    far.terrain = barricades();
    give_indirect_fire(far);
    far.units[kMarines].turn_flags.remained_stationary = true;
    const auto why = rejection(far, Side::A, rifles(far, 1, ShootingType::Indirect));
    ASSERT_FALSE(why.empty());
    EXPECT_EQ(why.front().rfind("24.24", 0), 0u) << why.front();
    EXPECT_NE(why.front().find("[INDIRECT FIRE]"), std::string::npos) << why.front();
    // Within 12" the barricades hide the Termagants, and the Indirect shot is allowed (D-103).
    GameState near = marines_shoot({"Lone Operative"}, 17.0f);
    near.terrain = barricades();
    give_indirect_fire(near);
    near.units[kMarines].turn_flags.remained_stationary = true;
    EXPECT_FALSE(unit_visible_to_model(near, near.units[kMarines].models[0], near.units[kGants]));
    EXPECT_TRUE(validate_action(near, Side::A, rifles(near, 1, ShootingType::Indirect)).ok());
    // Without the ability the far shot is allowed too.
    GameState plain = marines_shoot({}, 20.0f);
    plain.terrain = barricades();
    give_indirect_fire(plain);
    plain.units[kMarines].turn_flags.remained_stationary = true;
    EXPECT_TRUE(validate_action(plain, Side::A, rifles(plain, 1, ShootingType::Indirect)).ok());
}

TEST(R24_24_LoneOperative, AnIndirectFireWeaponInNormalShootingIsRefusedForItToo) {
    GameState gs = marines_shoot({"Lone Operative"}, 20.0f);
    give_indirect_fire(gs);
    const auto why = rejection(gs, Side::A, rifles(gs, 1));
    ASSERT_FALSE(why.empty());
    EXPECT_NE(why.front().find("[INDIRECT FIRE]"), std::string::npos) << why.front();
}

TEST(R24_24_LoneOperative, AnUnreadableOneIsReportedInPlayAndRefusedAtLoad) {
    GameState gs = marines_shoot({"Lone Operative 6"}, 20.0f);  // no inch mark (D-105)
    EXPECT_FALSE(lone_operative_mm(gs.units[kGants]).has_value());
    ScriptedDice dice{1};
    const auto events = apply_action(gs, Side::A, rifles(gs, 1), dice);
    const auto reports = events_of<event::UnreadableAbility>(events);
    ASSERT_EQ(reports.size(), 1u);
    EXPECT_EQ(reports[0].text, "Lone Operative 6");
    EXPECT_EQ(reports[0].rule, "24.24");
    const std::string problem = load_problem("Lone Operative 6");
    EXPECT_EQ(problem.rfind("24.24", 0), 0u) << problem;
    EXPECT_EQ(load_problem("Lone Operative 9\""), "");
}

// ==== 24.13 Fights First (12.04) ====

TEST(R24_13_FightsFirst, ADatasheetAbilityMakesAFightsFirstUnit) {
    Unit u = marines_shoot({}).units[kGants];
    EXPECT_FALSE(has_fights_first(u));
    EXPECT_FALSE(is_fights_first_unit(u));
    give(u, {"Fights First"});
    EXPECT_TRUE(has_fights_first(u));
    EXPECT_TRUE(is_fights_first_unit(u));
    u.models.clear();
    EXPECT_FALSE(is_fights_first_unit(u));  // a destroyed unit
}

TEST(R12_04_Fight, ADatasheetFightsFirstUnitOfTheOtherPlayerFightsBeforeTheTurnPlayersUnits) {
    // Engaged, nobody charged: in Resolve Fights First Combats the turn player has no Fights First unit, so "the other
    // player selects their next unit": the Termagants.
    const GameState gs = fight_step(false, {"Fights First"});
    ASSERT_TRUE(gs.flow.fight_sequence.has_value());
    EXPECT_EQ(gs.flow.fight_sequence->sub_step, FightSubStep::FightsFirst);
    ASSERT_TRUE(gs.pending.has_value());
    EXPECT_EQ(gs.pending->side, Side::B);
    EXPECT_TRUE(offered(gs, Side::B, action::SelectToFight{gs.units[kGants].id}));
    // Without the ability the turn player selects first (Resolve Remaining Combats).
    const GameState plain = fight_step(false, {});
    EXPECT_EQ(plain.flow.fight_sequence->sub_step, FightSubStep::Remaining);
    EXPECT_EQ(plain.pending->side, Side::A);
}

TEST(R12_04_Fight, AChargersAndADatasheetsFightsFirstShareTheStepFromTheTurnPlayer) {
    GameState gs = fight_step(true, {"Fights First"});
    EXPECT_EQ(gs.flow.fight_sequence->sub_step, FightSubStep::FightsFirst);
    ASSERT_EQ(gs.pending->side, Side::A);  // "starting with the player whose turn it is"
    // A unit that is no Fights First unit can't be selected while one is: the Intercessors fight, then the Termagants
    // are selected in the same step.
    apply_action(gs, Side::A, action::SelectToFight{gs.units[kMarines].id});
    for (int guard = 0; guard < 60 && !(gs.pending && std::holds_alternative<decision::SelectUnitToFight>(gs.pending->kind));
         ++guard) {
        apply_action(gs, decider(gs), wh40k::test::neutral_action(gs));
    }
    if (gs.units[kGants].models.empty()) GTEST_SKIP() << "the Termagants were wiped out";
    ASSERT_TRUE(gs.pending && std::holds_alternative<decision::SelectUnitToFight>(gs.pending->kind));
    EXPECT_EQ(gs.pending->side, Side::B);
    EXPECT_EQ(gs.flow.fight_sequence->sub_step, FightSubStep::FightsFirst);
}

TEST(R12_04_Fight, OnlyFightsFirstUnitsCanBeSelectedInItsStep) {
    // Side A's Intercessors are no Fights First unit here, and the Termagants are: Side A can't select first.
    const GameState gs = fight_step(false, {"Fights First"});
    const auto why = rejection(gs, Side::A, action::SelectToFight{gs.units[kMarines].id});
    EXPECT_FALSE(why.empty());
}

TEST(R24_13_FightsFirst, AnUnreadableOneIsReportedAsTheFightStepBeginsAndRefusedAtLoad) {
    GameState gs = wh40k::test::after_successful_charge();
    gs.units[kMarines].turn_flags.fights_first = false;
    give(gs.units[kGants], {"Fights First (Aura)"});
    std::vector<event::UnreadableAbility> reports;
    for (int guard = 0; guard < 40 && !(gs.pending && std::holds_alternative<decision::SelectUnitToFight>(gs.pending->kind));
         ++guard) {
        for (const auto& r : events_of<event::UnreadableAbility>(apply_action(gs, decider(gs), legal_actions(gs, decider(gs)).front()))) {
            reports.push_back(r);
        }
    }
    ASSERT_EQ(reports.size(), 1u);
    EXPECT_EQ(reports[0].rule, "24.13");
    EXPECT_EQ(reports[0].text, "Fights First (Aura)");
    EXPECT_EQ(gs.pending->side, Side::A);  // not applied: the turn player selects first
    const std::string problem = load_problem("Fights First (Aura)");
    EXPECT_EQ(problem.rfind("24.13", 0), 0u) << problem;
    EXPECT_EQ(load_problem("Fights First"), "");
}

// ==== Serialization: nothing new is written ====

TEST(D107_Serialization, TheAbilitiesAreWrittenAsTheirNamesAndRoundTrip) {
    GameState gs = marines_shoot({"Stealth", "Lone Operative 15\""});
    give(gs.units[kMarines], {"Fights First"});
    const Json j = gs;
    const GameState back = j.get<GameState>();
    EXPECT_EQ(back, gs);
    EXPECT_TRUE(has_stealth(back.units[kGants]));
    EXPECT_EQ(lone_operative_mm(back.units[kGants]), in(15.0f));
    EXPECT_TRUE(has_fights_first(back.units[kMarines]));
    const GameEvent e = event::UnreadableAbility{UnitId{2}, "Stealth (Aura)", "24.33"};
    EXPECT_EQ(Json(e).get<GameEvent>(), e);
}

// ==== The M105 replay ====

namespace {

const std::filesystem::path kM105Replay =
    std::filesystem::path(WH40K_REPLAY_DIR) / "m105_stealth_fights_first.json";
constexpr std::uint64_t kM105Seed = 555;  // picked by D107_Replay.DISABLED_SearchM105Seed
constexpr std::size_t kBoltPistol = 1;

// The V1 scenario (the Termagants 1" closer) with stand-in abilities, as no datasheet in data/units/ has Stealth or
// Fights First: the Termagants have both.
GameState m105_replay_state() {
    GameState gs = wh40k::test::load_v1_scenario_closer();
    give(gs.units[kGants], {"Stealth", "Fights First"});
    return gs;
}

struct M105Shown {
    int covered = 0;              // 24.33: selections with the benefit of cover (no terrain: Stealth's)
    int close_quarters_covered = 0;  // of those, in close-quarters shooting
    bool gants_first = false;     // 12.04: round 2, Side A's Fight step: the Termagants selected before any unit of A
};

M105Shown m105_shown(const std::vector<GameEvent>& events) {
    M105Shown s;
    for (const GameEvent& e : events) {
        if (const auto* st = std::get_if<event::ShootingStarted>(&e)) {
            for (const WeaponSelection& sel : st->selections) {
                if (!sel.benefit_of_cover) continue;
                ++s.covered;
                if (st->type == ShootingType::CloseQuarters) ++s.close_quarters_covered;
            }
        }
    }
    return s;
}

// Round 1, Side A: the Intercessors move 5" north and fire their Bolt Rifles (Focused Fire) at the Termagants, who have
// the benefit of cover (24.33 Stealth: BS 3+ worsened to 4+), then charge them: each Intercessor moves straight north to end 1" from
// the closest Termagant if the charge roll allows it. The fight: the Intercessors (Fights First from the charge) and the
// Termagants (Fights First on their datasheet) in Resolve Fights First Combats, from Side A. Round 2, Side A: still
// engaged, the Intercessors fire their Bolt pistols in close-quarters shooting (Stealth again), and in the Fight step
// the Termagants, the only Fights First unit, are selected before the Intercessors (12.04: "the other player selects").
// Every roll a step, every window declined, every casualty order in unit order. Stops once the Termagants have been
// selected to fight in round 2.
Replay m105_replay(std::uint64_t seed, bool& ok, std::string& problem, M105Shown* shown_out = nullptr) {
    ok = false;
    Replay r;
    r.format = kReplayFormatOwnTurnStratagems;
    r.description =
        "M105 (D-107): 24.33 Stealth and 24.13 Fights First as a datasheet ability, as stand-in abilities on the "
        "Termagants of the V1 scenario (no datasheet in data/units/ has either). Round 1, Side A: the Intercessors move 5\" "
        "north and fire their Bolt Rifles (Focused Fire) at the Termagants, who have the benefit of cover without terrain (BS 3+ "
        "worsened to 4+), then charge them. In the Fight step the Intercessors (Fights First from their charge) and the "
        "Termagants (Fights First on their datasheet) are both selected in Resolve Fights First Combats, from Side A. "
        "Round 2, Side A: still engaged, the Intercessors fire their Bolt pistols in close-quarters shooting (Stealth's "
        "cover again), and in the Fight step the Termagants, the only Fights First unit, fight before the Intercessors "
        "(12.04: the turn player has no Fights First unit, so the other player selects). Every roll a step of its own, "
        "every window declined. Stops once the Termagants are selected to fight in round 2.";
    GameState init = m105_replay_state();
    init.dice = DiceState{seed, 0};
    r.initial.state = init;
    Match match(init, RollMode::Paced);
    bool failed = false;
    auto act = [&](const GameAction& a) {
        if (failed) return;
        const ValidationResult v = match.submit(decider(match.state()), a);
        if (!v.ok()) {
            failed = true;
            problem = v.reasons.front();
        }
    };
    auto answer = [](const GameState& gs) -> GameAction {
        if (window_pending(gs)) return action::DeclineStratagems{};
        if (roll_pending(gs)) {
            const auto& d = std::get<decision::RollDice>(gs.pending->kind);
            return action::RollDice{d.roll, d.unit};
        }
        return wh40k::test::neutral_action(gs);
    };
    auto play_until = [&](auto done) {
        for (int i = 0; i < 1500 && !failed && match.state().pending && !done(match.state()); ++i) {
            act(answer(match.state()));
        }
        return !failed && match.state().pending && done(match.state());
    };
    const auto pending_at = [](const GameState& gs, Side side, const DecisionKind& k) {
        return gs.pending && gs.pending->side == side && gs.pending->kind == k;
    };
    const auto marines = [&]() -> const Unit& { return match.state().units[kMarines]; };
    const auto gants = [&]() -> const Unit& { return match.state().units[kGants]; };
    // Round 1, Side A's Movement phase: the Intercessors move 5" north (a Normal move).
    if (!play_until([&](const GameState& gs) { return pending_at(gs, Side::A, decision::MoveUnits{}); })) return r;
    act(action::StartMove{marines().id, MoveType::Normal, std::nullopt});
    {
        const std::vector<Model> movers = marines().models;
        for (const Model& m : movers) {
            const Position s = *move_start_position(match.state(), m.id);
            act(action::ProposeModelMove{m.id, {Position{s.x, s.y + in(5.0f), 0.0f}}});
        }
        act(action::CommitUnitMove{});
    }
    // Round 1, Side A's Shoot step.
    if (!play_until([&](const GameState& gs) { return pending_at(gs, Side::A, decision::Shoot{}); })) return r;
    {
        action::Shoot shoot{marines().id, ShootingType::Normal, {}};
        for (const Model& m : marines().models) shoot.shots.push_back(ShotDeclaration{m.id, kBoltRifle, kFocused, gants().id});
        act(shoot);
    }
    if (!play_until([&](const GameState& gs) { return pending_at(gs, Side::A, decision::Charge{}); })) return r;
    if (gants().models.empty()) return r;
    act(action::DeclareCharge{marines().id});
    if (!play_until([&](const GameState& gs) {
            return pending_at(gs, Side::A, decision::SelectChargeTargets{gs.units[kMarines].id});
        })) {
        return r;
    }
    {
        const float gap = *unit_distance(marines(), gants());
        act(action::StartChargeMove{marines().id, {gants().id}});
        const std::vector<Model> movers = marines().models;
        for (const Model& m : movers) {
            const Position s = *move_start_position(match.state(), m.id);
            act(action::ProposeModelMove{m.id, {Position{s.x, s.y + gap - in(1.0f), 0.0f}}});
        }
        act(action::CommitUnitMove{});
    }
    if (failed) return r;
    // Round 2, Side A's Shoot step: close-quarters shooting with the Bolt pistols.
    if (!play_until([&](const GameState& gs) {
            return gs.flow.battle_round == 2 && pending_at(gs, Side::A, decision::Shoot{});
        })) {
        return r;
    }
    if (marines().models.empty() || gants().models.empty() || !is_engaged(match.state(), marines())) return r;
    {
        action::Shoot shoot{marines().id, ShootingType::CloseQuarters, {}};
        for (const Model& m : marines().models) shoot.shots.push_back(ShotDeclaration{m.id, kBoltPistol, 0, gants().id});
        act(shoot);
    }
    // Round 2, Side A's Fight step: the first selection is Side B's.
    if (!play_until([&](const GameState& gs) {
            return gs.flow.battle_round == 2 && turn_side(gs) == Side::A && gs.pending &&
                   std::holds_alternative<decision::SelectUnitToFight>(gs.pending->kind);
        })) {
        return r;
    }
    M105Shown shown = m105_shown(match.events());
    const GameState& at_fight = match.state();
    shown.gants_first = at_fight.pending->side == Side::B && at_fight.flow.fight_sequence &&
                        at_fight.flow.fight_sequence->sub_step == FightSubStep::FightsFirst &&
                        !at_fight.units[kMarines].phase_flags.selected_to_fight;
    act(action::SelectToFight{gants().id});
    if (failed) return r;
    r.steps = match.steps();
    r.expect = replay_expectation(match.state());
    if (shown_out != nullptr) *shown_out = shown;
    ok = shown.gants_first && shown.covered > 0 && shown.close_quarters_covered > 0;
    return r;
}

}  // namespace

TEST(D107_Replay, TheReplayShowsStealthAndFightsFirst) {
    const Replay saved = load_replay(kM105Replay);
    EXPECT_EQ(saved.format, kReplayFormatOwnTurnStratagems);  // D-107 part 5: no format bump
    const ReplayResult run = run_replay(saved, repo_root());
    ASSERT_TRUE(run.ok()) << "step " << *run.failed_step << ": " << run.reasons.front();
    EXPECT_EQ(replay_expectation(run.final_state), saved.expect);
    const M105Shown shown = m105_shown(run.events);
    EXPECT_GT(shown.covered, 0);
    EXPECT_GT(shown.close_quarters_covered, 0);
    // The last step: Side B selects the Termagants to fight in round 2, Side A's turn.
    ASSERT_FALSE(saved.steps.empty());
    EXPECT_EQ(saved.steps.back().side, Side::B);
    EXPECT_TRUE(std::holds_alternative<action::SelectToFight>(saved.steps.back().action));
    // The file is what the builder plays now.
    bool ok = false;
    std::string problem;
    M105Shown again_shown;
    const Replay again = m105_replay(kM105Seed, ok, problem, &again_shown);
    EXPECT_TRUE(problem.empty()) << problem;
    EXPECT_TRUE(ok);
    EXPECT_TRUE(again_shown.gants_first);
    EXPECT_EQ(Json(again).dump(2), Json(saved).dump(2));
}

TEST(D107_Replay, DISABLED_SearchM105Seed) {
    for (std::uint64_t seed = 1; seed <= 2000; ++seed) {
        bool ok = false;
        std::string problem;
        (void)m105_replay(seed, ok, problem);
        if (ok) {
            std::printf("M105 seed %llu\n", static_cast<unsigned long long>(seed));
            return;
        }
    }
    ADD_FAILURE() << "no seed in 1..2000";
}

// Writes tests/replays/m105_stealth_fights_first.json. Run on purpose only:
//   wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D107_Replay.DISABLED_RegenerateM105Replay
TEST(D107_Replay, DISABLED_RegenerateM105Replay) {
    bool ok = false;
    std::string problem;
    const Replay r = m105_replay(kM105Seed, ok, problem);
    ASSERT_TRUE(problem.empty()) << problem;
    ASSERT_TRUE(ok);
    const ReplayResult run = run_replay(r, repo_root());
    ASSERT_TRUE(run.ok()) << "step " << *run.failed_step << ": " << run.reasons.front();
    save_replay(r, kM105Replay);
}
