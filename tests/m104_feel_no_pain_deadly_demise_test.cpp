// M104 (D-106): the first unit core abilities applied: 24.12 Feel No Pain and 24.08 Deadly Demise. The engine tests use
// the V1 scenario's Side B Shoot step (the Termagants' Fleshborers at the Intercessors) with stand-in abilities on the
// Intercessor Squad (no datasheet of ours has Feel No Pain; the Deadly Demise datasheets are checked at the end).

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <variant>
#include <vector>

#include "core/data/datasheet.hpp"
#include "core/data/load_error.hpp"
#include "core/data/scenario_loader.hpp"
#include "core/dice/dice.hpp"
#include "core/engine/casualties.hpp"
#include "core/engine/engine.hpp"
#include "core/engine/replay.hpp"
#include "core/rules/attack_sequence.hpp"
#include "core/rules/core_abilities.hpp"
#include "core/rules/mortal_wounds.hpp"
#include "core/serialization/engine_json.hpp"
#include "core/serialization/json.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using wh40k::test::decider;
using wh40k::test::events_of;
using wh40k::test::model_ids;
using wh40k::test::repo_root;
using wh40k::test::shoot_step_state;
using Json = nlohmann::json;

namespace {

constexpr std::size_t kMarines = 0;
constexpr std::size_t kGants = 1;
constexpr std::size_t kFleshborer = 0;

// Side B's Shoot step on the V1 scenario with every Fleshborer (A 1, BS 4+, S 5 against T 5: wounds on 4+) at this D,
// and these abilities on the Intercessors (Sv 3+, W 2, five models in base contact).
GameState gants_shoot(std::vector<std::string> marine_abilities, DiceExpr damage = DiceExpr::fixed(1)) {
    GameState gs = shoot_step_state(Side::B);
    for (Model& m : gs.units[kGants].models) m.weapons[kFleshborer].profiles[0].damage = damage;
    for (const std::string& a : marine_abilities) gs.units[kMarines].abilities.push_back(make_ability_text(a, "stand-in"));
    return gs;
}

action::Shoot fleshborers(const GameState& gs, std::size_t n) {
    action::Shoot a{gs.units[kGants].id, ShootingType::Normal, {}};
    for (std::size_t i = 0; i < n; ++i) {
        a.shots.push_back(ShotDeclaration{gs.units[kGants].models[i].id, kFleshborer, 0, gs.units[kMarines].id});
    }
    return a;
}

action::OrderCasualties in_unit_order(const GameState& gs) {
    const UnitId target = std::get<decision::OrderCasualties>(gs.pending->kind).target;
    return action::OrderCasualties{target, model_ids(*gs.find_unit(target))};
}

bool pending_is(const GameState& gs, const DecisionKind& k) { return gs.pending && gs.pending->kind == k; }

bool roll_pending_of(const GameState& gs, RollKind roll) {
    const auto* r = gs.pending ? std::get_if<decision::RollDice>(&gs.pending->kind) : nullptr;
    return r != nullptr && r->roll == roll;
}

// Answers the pending RollDice paced, with these dice.
std::vector<GameEvent> roll(GameState& gs, std::initializer_list<int> faces) {
    const auto& d = std::get<decision::RollDice>(gs.pending->kind);
    ScriptedDice dice(faces);
    auto events = apply_action_paced(gs, decider(gs), action::RollDice{d.roll, d.unit}, dice);
    EXPECT_EQ(dice.remaining(), 0u);
    // A window after the roll (15.02 Command Re-roll) is declined.
    while (window_pending(gs)) apply_action_paced(gs, decider(gs), action::DeclineStratagems{});
    return events;
}

GameState round_trip(const GameState& gs) { return Json(gs).get<GameState>(); }

Unit marines_with(std::vector<std::string> abilities) {
    Unit u = wh40k::test::load_v1_scenario().units[kMarines];
    for (const std::string& a : abilities) u.abilities.push_back(make_ability_text(a, "stand-in"));
    return u;
}

const ModelChooser kFirst = [](const Unit&, std::span<const ModelId> options) { return options.front(); };

}  // namespace

// ==== 24.12 Feel No Pain: the rules layer ====

TEST(R24_12_FeelNoPain, EachWoundTheModelWouldLoseIsRolledForAndAnXPlusIsNotLost) {
    Unit u = marines_with({"Feel No Pain 5+"});
    const ModelId front = u.models[0].id;
    std::vector<int> asked;
    const FeelNoPainRoller roller = [&asked](const Unit&, ModelId, int wounds) {
        asked.push_back(wounds);
        return std::vector<int>{5, 1, 6};
    };
    // D 3 on a 2-wound model: three D6, the 1 is the only wound lost.
    DamageResult r = resolve_damage(u, front, 3, roller);
    EXPECT_EQ(asked, std::vector<int>{3});
    EXPECT_EQ(r.feel_no_pain, (std::vector<int>{5, 1, 6}));
    EXPECT_EQ(r.wounds_lost, 1);
    EXPECT_FALSE(r.destroyed);
    EXPECT_EQ(u.models[0].wounds_remaining, 1);
    // Every die failing: the model loses them all (05.04: "0 or fewer") and the rest is lost with it.
    const FeelNoPainRoller fails = [](const Unit&, ModelId, int w) { return std::vector<int>(static_cast<std::size_t>(w), 4); };
    r = resolve_damage(u, front, 3, fails);
    EXPECT_EQ(r.wounds_lost, 1);
    EXPECT_TRUE(r.destroyed);
    EXPECT_EQ(u.models.size(), 4u);
    EXPECT_EQ(wounds_not_lost(5, std::vector<int>{4, 5, 6, 1}), 2);
}

TEST(R24_12_FeelNoPain, WithoutTheAbilityNothingIsRolledAndWithItARollIsRequired) {
    Unit plain = marines_with({});
    bool called = false;
    const FeelNoPainRoller roller = [&called](const Unit&, ModelId, int w) {
        called = true;
        return std::vector<int>(static_cast<std::size_t>(w), 6);
    };
    const DamageResult r = resolve_damage(plain, plain.models[0].id, 1, roller);
    EXPECT_FALSE(called);
    EXPECT_TRUE(r.feel_no_pain.empty());
    EXPECT_EQ(r.wounds_lost, 1);
    // The ability is never ignored: no roller for a unit with it is a programmer error.
    Unit fnp = marines_with({"Feel No Pain 4+"});
    EXPECT_THROW((void)resolve_damage(fnp, fnp.models[0].id, 1), std::logic_error);
    // 24.02 (D-105): of two instances the lowest X applies.
    Unit two = marines_with({"Feel No Pain 6+", "Feel No Pain 4+"});
    const FeelNoPainRoller fours = [](const Unit&, ModelId, int w) { return std::vector<int>(static_cast<std::size_t>(w), 4); };
    EXPECT_EQ(resolve_damage(two, two.models[0].id, 2, fours).wounds_lost, 0);
}

TEST(R24_12_FeelNoPain, EachMortalWoundHasItsOwnRollInOrder) {
    Unit u = marines_with({"Feel No Pain 5+"});
    std::vector<int> dice{5, 1, 2, 6};
    std::size_t next = 0;
    const FeelNoPainRoller roller = [&](const Unit&, ModelId, int w) {
        EXPECT_EQ(w, 1);  // 06.02: one wound at a time
        return std::vector<int>{dice.at(next++)};
    };
    const MortalWoundsResult r = inflict_mortal_wounds(u, 4, kFirst, false, roller);
    ASSERT_EQ(r.steps.size(), 4u);
    // The first is not lost; the second wounds model 1; the third must go to it (06.02: a wounded model) and destroys
    // it; the fourth is not lost.
    EXPECT_EQ(r.steps[0].wounds_lost, 0);
    EXPECT_EQ(r.steps[1].wounds_lost, 1);
    EXPECT_TRUE(r.steps[2].destroyed);
    EXPECT_EQ(r.steps[3].wounds_lost, 0);
    EXPECT_EQ(r.models_destroyed, 1);
}

TEST(R24_12_FeelNoPain, ResolveAttackBatchRollsItFromTheDiceAfterEachDamage) {
    Unit u = marines_with({"Feel No Pain 5+"});
    AttackProfile p;
    p.skill = 3;
    p.strength = 5;
    p.damage = DiceExpr::fixed(2);
    const AttackBatch batch{u.id, p, {}, 1, {}};
    const AllocationOrderChooser order = [](const Unit&, std::span<const AllocationGroup>,
                                            std::span<const std::vector<std::size_t>> legal) { return legal.front(); };
    ScriptedDice dice{3, 4, 1, 5, 2};  // hit, wound, failed save, then Feel No Pain: 5 not lost, 2 lost
    const BatchResult r = resolve_attack_batch(dice, u, batch, order, kFirst);
    EXPECT_EQ(dice.remaining(), 0u);
    ASSERT_TRUE(r.damage.steps.at(0).damage);
    EXPECT_EQ(r.damage.steps[0].damage->feel_no_pain, (std::vector<int>{5, 2}));
    EXPECT_EQ(r.damage.steps[0].damage->wounds_lost, 1);
}

// ==== 24.12 in the engine ====

TEST(R24_12_FeelNoPain, EachDamagingAttackWaitsForTheDefendersRollPaced) {
    GameState gs = gants_shoot({"Feel No Pain 5+"});
    ScriptedDice dice{4, 4, 4, 4, 2, 2};  // two hits, two wounds, two failed saves
    apply_action(gs, Side::B, fleshborers(gs, 2), dice);
    ASSERT_TRUE(pending_is(gs, decision::OrderCasualties{gs.units[kMarines].id}));
    EXPECT_EQ(decision_rule(gs, *gs.pending), "05.04");
    apply_action_paced(gs, Side::A, in_unit_order(gs));
    // 24.12: the first damaging attack's roll, by the target's controlling player, for the model selected.
    ASSERT_TRUE(roll_pending_of(gs, RollKind::FeelNoPain));
    EXPECT_EQ(gs.pending->side, Side::A);
    const RollDiceInfo info = roll_dice_info(gs).value();
    EXPECT_EQ(info.dice, 1);
    EXPECT_EQ(info.need, 5);
    EXPECT_EQ(info.model, gs.units[kMarines].models[0].id);
    EXPECT_EQ(decision_rule(gs, *gs.pending), "24.12");
    const GameState mid = gs;
    EXPECT_EQ(round_trip(mid), mid);
    auto events = roll(gs, {6});
    ASSERT_EQ(events_of<event::FeelNoPainRolled>(events).size(), 1u);
    EXPECT_EQ(events_of<event::FeelNoPainRolled>(events)[0].dice, std::vector<int>{6});
    // 15.02 does not list the roll: no window, the next attack's roll follows.
    ASSERT_TRUE(roll_pending_of(gs, RollKind::FeelNoPain));
    EXPECT_EQ(gs.flow.attack->current->feel_no_pain, std::vector<int>{6});
    EXPECT_EQ(round_trip(gs), gs);
    events = roll(gs, {2});
    const auto resolved = events_of<event::SavesResolved>(events);
    ASSERT_EQ(resolved.size(), 1u);
    EXPECT_EQ(resolved[0].result.steps[0].damage->wounds_lost, 0);
    EXPECT_EQ(resolved[0].result.steps[1].damage->wounds_lost, 1);
    EXPECT_EQ(gs.units[kMarines].models[0].wounds_remaining, 1);  // the same model: no wounded model before it
    EXPECT_TRUE(std::holds_alternative<decision::Shoot>(gs.pending->kind));
}

TEST(R24_12_FeelNoPain, InlinePlayMakesTheSameRollsAsPaced) {
    GameState inline_gs = gants_shoot({"Feel No Pain 5+"});
    GameState paced = inline_gs;
    ScriptedDice dice{4, 4, 4, 4, 2, 2};
    apply_action(inline_gs, Side::B, fleshborers(inline_gs, 2), dice);
    ScriptedDice dice2{4, 4, 4, 4, 2, 2};
    apply_action(paced, Side::B, fleshborers(paced, 2), dice2);
    ScriptedDice fnp{6, 2};
    apply_action(inline_gs, Side::A, in_unit_order(inline_gs), fnp);
    apply_action_paced(paced, Side::A, in_unit_order(paced));
    roll(paced, {6});
    roll(paced, {2});
    EXPECT_EQ(paced.units, inline_gs.units);
    EXPECT_EQ(paced.flow, inline_gs.flow);
}

TEST(R24_12_FeelNoPain, ARandomDamageIsRolledFirstThenItsWounds) {
    GameState gs = gants_shoot({"Feel No Pain 4+"}, parse_dice_expr("D3"));
    ScriptedDice dice{4, 4, 1};
    apply_action(gs, Side::B, fleshborers(gs, 1), dice);
    apply_action_paced(gs, Side::A, in_unit_order(gs));
    ASSERT_TRUE(roll_pending_of(gs, RollKind::Damage));
    EXPECT_EQ(gs.pending->side, Side::B);
    roll(gs, {6});  // D3 = 3
    ASSERT_TRUE(roll_pending_of(gs, RollKind::FeelNoPain));
    EXPECT_EQ(roll_dice_info(gs)->dice, 3);
    roll(gs, {4, 4, 1});
    EXPECT_EQ(gs.units[kMarines].models.size(), 5u);
    EXPECT_EQ(gs.units[kMarines].models[0].wounds_remaining, 1);
}

TEST(R24_12_FeelNoPain, DevastatingWoundsMortalWoundsAreRolledForPerCriticalWound) {
    GameState gs = gants_shoot({"Feel No Pain 5+"}, DiceExpr::fixed(2));
    for (Model& m : gs.units[kGants].models) {
        m.weapons[kFleshborer].profiles[0].abilities.push_back(WeaponAbility{ability::DevastatingWounds{}});
    }
    ScriptedDice dice{4, 6};  // a hit, a critical wound: no save roll
    apply_action(gs, Side::B, fleshborers(gs, 1), dice);
    ASSERT_TRUE(pending_is(gs, decision::OrderCasualties{gs.units[kMarines].id}));
    EXPECT_EQ(decision_rule(gs, *gs.pending), "06.02");
    apply_action_paced(gs, Side::A, in_unit_order(gs));
    ASSERT_TRUE(roll_pending_of(gs, RollKind::FeelNoPain));
    EXPECT_EQ(roll_dice_info(gs)->dice, 2);
    const auto events = roll(gs, {1, 5});
    ASSERT_EQ(events_of<event::DevastatingWoundsInflicted>(events).size(), 1u);
    EXPECT_EQ(events_of<event::DevastatingWoundsInflicted>(events)[0].result.steps[0].damage.wounds_lost, 1);
}

TEST(R24_12_FeelNoPain, ASetOfMortalWoundsHasOneRollAfterItsCasualtyOrder) {
    // [HAZARDOUS] on the Fleshborers and Feel No Pain on the Termagants: the hazard mortal wounds (06.03) wait for the
    // casualty order (06.02), then one D6 per mortal wound.
    GameState gs = shoot_step_state(Side::B);
    for (Model& m : gs.units[kGants].models) {
        m.weapons[kFleshborer].profiles[0].abilities.push_back(WeaponAbility{ability::Hazardous{}});
    }
    gs.units[kGants].abilities.push_back(make_ability_text("Feel No Pain 6+", "stand-in"));
    ScriptedDice dice{1, 1, 1, 2};  // a miss each, then the two hazard rolls fail (06.03: 1-2)
    apply_action(gs, Side::B, fleshborers(gs, 2), dice);
    ASSERT_TRUE(pending_is(gs, decision::OrderCasualties{gs.units[kGants].id}));
    apply_action_paced(gs, Side::B, in_unit_order(gs));
    ASSERT_TRUE(roll_pending_of(gs, RollKind::FeelNoPain));
    ASSERT_TRUE(gs.flow.feel_no_pain);
    EXPECT_EQ(gs.flow.feel_no_pain->mortal_wounds, 2);
    EXPECT_EQ(roll_dice_info(gs)->dice, 2);
    EXPECT_EQ(roll_dice_info(gs)->need, 6);
    EXPECT_EQ(round_trip(gs), gs);
    const std::size_t before = gs.units[kGants].models.size();
    const auto events = roll(gs, {6, 3});
    EXPECT_FALSE(gs.flow.feel_no_pain);
    ASSERT_EQ(events_of<event::MortalWoundsInflicted>(events).size(), 1u);
    EXPECT_EQ(gs.units[kGants].models.size(), before - 1);  // one of the two lost (W 1)
}

TEST(R24_12_FeelNoPain, AnUnreadableOneIsReportedInPlayAndRefusedAtLoad) {
    GameState gs = gants_shoot({"Feel No Pain 5+*"});
    ScriptedDice dice{4, 4, 1};
    apply_action(gs, Side::B, fleshborers(gs, 1), dice);
    const auto events = apply_action(gs, Side::A, in_unit_order(gs));
    const auto reports = events_of<event::UnreadableAbility>(events);
    ASSERT_EQ(reports.size(), 1u);
    EXPECT_EQ(reports[0].text, "Feel No Pain 5+*");
    EXPECT_EQ(reports[0].rule, "24.12");
    EXPECT_EQ(event_rule(GameEvent{reports[0]}), "24.12");

    const Json scenario = read_json_file(repo_root() / "data/scenarios/v1_skirmish.json");
    const DatasheetResolver starred = [](const std::string& file) {
        Datasheet d = load_datasheet(repo_root() / file);
        d.abilities.push_back(make_ability_text("Feel No Pain 5+*", "stand-in"));
        return d;
    };
    try {
        (void)build_game_state(scenario, starred);
        FAIL() << "a unit with an unreadable Feel No Pain must be refused";
    } catch (const DataError& e) {
        EXPECT_NE(std::string(e.what()).find("24.12"), std::string::npos) << e.what();
    }
    const DatasheetResolver bare = [](const std::string& file) {
        Datasheet d = load_datasheet(repo_root() / file);
        d.abilities.push_back(make_ability_text("Deadly Demise", "stand-in"));
        return d;
    };
    EXPECT_THROW((void)build_game_state(scenario, bare), DataError);
}

// ==== 24.08 Deadly Demise ====

TEST(R24_08_DeadlyDemise, TheDestroyedModelsRollComesAfterTheAttacksAndOnASixItsUnitsSuffer) {
    GameState gs = gants_shoot({"Deadly Demise 1"}, DiceExpr::fixed(2));
    ScriptedDice dice{4, 4, 4, 4, 1, 1};  // two failed saves, D 2 each: two Intercessors destroyed
    apply_action(gs, Side::B, fleshborers(gs, 2), dice);
    const ModelId first = gs.units[kMarines].models[0].id;
    apply_action_paced(gs, Side::A, in_unit_order(gs));
    // App 05.04.04: after the attacking unit's attacks; the attack is over now.
    ASSERT_TRUE(roll_pending_of(gs, RollKind::DeadlyDemise));
    EXPECT_FALSE(gs.flow.attack);
    EXPECT_EQ(gs.pending->side, Side::A);  // the model's controlling player
    ASSERT_EQ(gs.flow.deadly_demises.size(), 2u);
    EXPECT_EQ(gs.flow.deadly_demises[0].model.id, first);
    EXPECT_EQ(roll_dice_info(gs)->need, 6);
    EXPECT_EQ(roll_dice_info(gs)->model, first);
    EXPECT_EQ(round_trip(gs), gs);
    auto events = roll(gs, {6});
    const auto rolled = events_of<event::DeadlyDemiseRolled>(events);
    ASSERT_EQ(rolled.size(), 1u);
    EXPECT_EQ(rolled[0].units, std::vector<UnitId>{gs.units[kMarines].id});  // only its own unit is within 6"
    // 06.02: the unit's player orders the casualties (always asked, D-051).
    ASSERT_TRUE(pending_is(gs, decision::OrderCasualties{gs.units[kMarines].id}));
    EXPECT_EQ(decision_rule(gs, *gs.pending), "06.02");
    EXPECT_EQ(preview_casualties(gs, {})->damage_left, 1);
    EXPECT_EQ(round_trip(gs), gs);
    events = apply_action_paced(gs, Side::A, in_unit_order(gs));
    ASSERT_EQ(events_of<event::MortalWoundsInflicted>(events).size(), 1u);
    EXPECT_EQ(gs.units[kMarines].models[0].wounds_remaining, 1);
    // The second deadly demise: a 5, nothing.
    ASSERT_TRUE(roll_pending_of(gs, RollKind::DeadlyDemise));
    events = roll(gs, {5});
    EXPECT_TRUE(events_of<event::DeadlyDemiseRolled>(events).at(0).units.empty());
    EXPECT_TRUE(gs.flow.deadly_demises.empty());
    EXPECT_TRUE(std::holds_alternative<decision::Shoot>(gs.pending->kind));
}

TEST(R24_08_DeadlyDemise, ARandomXIsRolledForEachUnitAndInlineEqualsPaced) {
    GameState gs = gants_shoot({"Deadly Demise D3"}, DiceExpr::fixed(2));
    GameState inline_gs = gs;
    ScriptedDice dice{4, 4, 1};
    apply_action(gs, Side::B, fleshborers(gs, 1), dice);
    apply_action_paced(gs, Side::A, in_unit_order(gs));
    roll(gs, {6});
    ASSERT_TRUE(roll_pending_of(gs, RollKind::DeadlyDemiseWounds));
    EXPECT_EQ(roll_dice_info(gs)->dice, 1);
    EXPECT_EQ(roll_dice_info(gs)->expression, "D3");
    const auto events = roll(gs, {6});  // D3 = 3
    ASSERT_EQ(events_of<event::DeadlyDemiseWoundsRolled>(events).size(), 1u);
    EXPECT_EQ(events_of<event::DeadlyDemiseWoundsRolled>(events)[0].rolls.at(0).value, 3);
    ASSERT_TRUE(pending_is(gs, decision::OrderCasualties{gs.units[kMarines].id}));
    apply_action_paced(gs, Side::A, in_unit_order(gs));
    EXPECT_EQ(gs.units[kMarines].models.size(), 3u);  // 3 mortal wounds on 2-wound models: one destroyed, one wounded
    ASSERT_TRUE(roll_pending_of(gs, RollKind::DeadlyDemise));  // the model those destroyed has its own deadly demise
    roll(gs, {2});

    ScriptedDice dice2{4, 4, 1};
    apply_action(inline_gs, Side::B, fleshborers(inline_gs, 1), dice2);
    ScriptedDice dd{6, 6};
    apply_action(inline_gs, Side::A, in_unit_order(inline_gs), dd);
    ScriptedDice second{2};
    apply_action(inline_gs, Side::A, in_unit_order(inline_gs), second);
    EXPECT_EQ(inline_gs.units, gs.units);
    EXPECT_EQ(Json(inline_gs.flow).dump(), Json(gs.flow).dump());
}

TEST(R24_08_DeadlyDemise, ChainedDeadlyDemisesResolveInTheOrderTheModelsWereDestroyed) {
    GameState gs = gants_shoot({"Deadly Demise 1"}, DiceExpr::fixed(2));
    ScriptedDice dice{4, 4, 1};
    apply_action(gs, Side::B, fleshborers(gs, 1), dice);
    apply_action_paced(gs, Side::A, in_unit_order(gs));  // model 0 destroyed
    gs.units[kMarines].models[0].wounds_remaining = 1;     // the next model 06.02 selects is down to 1 wound
    const ModelId next = gs.units[kMarines].models[0].id;
    roll(gs, {6});
    apply_action_paced(gs, Side::A, in_unit_order(gs));  // its 1 mortal wound destroys it
    ASSERT_EQ(gs.flow.deadly_demises.size(), 1u);
    EXPECT_EQ(gs.flow.deadly_demises[0].model.id, next);
    ASSERT_TRUE(roll_pending_of(gs, RollKind::DeadlyDemise));
    roll(gs, {2});
    EXPECT_TRUE(gs.flow.deadly_demises.empty());
}

TEST(R24_08_DeadlyDemise, TheControllingPlayerSelectsBetweenDifferentInstances) {
    GameState gs = gants_shoot({"Deadly Demise 1", "Deadly Demise D3"}, DiceExpr::fixed(2));
    ScriptedDice dice{4, 4, 1};
    apply_action(gs, Side::B, fleshborers(gs, 1), dice);
    apply_action_paced(gs, Side::A, in_unit_order(gs));
    EXPECT_FALSE(gs.flow.deadly_demises.at(0).x);  // selected only once it suffers a deadly demise
    roll(gs, {6});
    ASSERT_TRUE(pending_is(gs, decision::SelectDeadlyDemise{gs.units[kMarines].id}));
    EXPECT_EQ(gs.pending->side, Side::A);
    EXPECT_EQ(decision_rule(gs, *gs.pending), "24.02");
    EXPECT_EQ(deadly_demise_choices(gs), (std::vector<DiceExpr>{DiceExpr::fixed(1), parse_dice_expr("D3")}));
    EXPECT_EQ(legal_actions(gs, Side::A).size(), 2u);
    const ValidationResult bad = validate_action(gs, Side::A, action::SelectDeadlyDemise{5});
    EXPECT_FALSE(bad.ok());
    EXPECT_TRUE(wh40k::test::is_rule_cited(bad.reasons.front()));
    EXPECT_EQ(round_trip(gs), gs);
    const auto events = apply_action_paced(gs, Side::A, action::SelectDeadlyDemise{1});
    ASSERT_EQ(events_of<event::DeadlyDemiseSelected>(events).size(), 1u);
    EXPECT_TRUE(roll_pending_of(gs, RollKind::DeadlyDemiseWounds));
    // The same instance twice is no choice.
    GameState twice = gants_shoot({"Deadly Demise 1", "Deadly Demise 1"}, DiceExpr::fixed(2));
    ScriptedDice d2{4, 4, 1};
    apply_action(twice, Side::B, fleshborers(twice, 1), d2);
    apply_action_paced(twice, Side::A, in_unit_order(twice));
    roll(twice, {6});
    EXPECT_TRUE(pending_is(twice, decision::OrderCasualties{twice.units[kMarines].id}));
}

TEST(R24_08_DeadlyDemise, NothingMoreIsResolvedOnceASideHasNoModels) {
    // The last Intercessor is destroyed: Side A has no models, the game ends (D-007) and its deadly demise lapses.
    GameState gs = gants_shoot({"Deadly Demise 1"}, DiceExpr::fixed(2));
    gs.units[kMarines].models.resize(1);
    ScriptedDice dice{4, 4, 1};
    apply_action(gs, Side::B, fleshborers(gs, 1), dice);
    const auto events = apply_action_paced(gs, Side::A, in_unit_order(gs));
    EXPECT_EQ(events_of<event::DeadlyDemiseNotResolved>(events).size(), 1u);
    EXPECT_EQ(gs.flow.stage, Stage::GameOver);
    EXPECT_EQ(gs.result->winner, Side::B);
}

TEST(R24_08_DeadlyDemise, InAMissionPackGameItIsStillResolvedOnceASideHasNoModels) {
    // D-271: a mission-pack battle goes on to its fifth battle round with no models left (D-128), so the last
    // Intercessor's deadly demise is rolled, not dropped as the game ending would drop it (D-007).
    GameState gs = gants_shoot({"Deadly Demise 1"}, DiceExpr::fixed(2));
    gs.mission.emplace();
    gs.mission->pack.emplace();
    gs.units[kMarines].models.resize(1);
    ScriptedDice dice{4, 4, 1};
    apply_action(gs, Side::B, fleshborers(gs, 1), dice);
    const auto events = apply_action_paced(gs, Side::A, in_unit_order(gs));
    EXPECT_TRUE(events_of<event::DeadlyDemiseNotResolved>(events).empty());
    EXPECT_FALSE(gs.result.has_value());
    EXPECT_TRUE(roll_pending_of(gs, RollKind::DeadlyDemise));
}

TEST(R24_08_DeadlyDemise, FeelNoPainIsRolledForItsMortalWounds) {
    GameState gs = gants_shoot({"Deadly Demise 1", "Feel No Pain 5+"}, DiceExpr::fixed(2));
    ScriptedDice dice{4, 4, 1};
    apply_action(gs, Side::B, fleshborers(gs, 1), dice);
    apply_action_paced(gs, Side::A, in_unit_order(gs));
    roll(gs, {1, 1});  // the attack's Feel No Pain: both lost, the model is destroyed
    ASSERT_TRUE(roll_pending_of(gs, RollKind::DeadlyDemise));
    roll(gs, {6});
    apply_action_paced(gs, Side::A, in_unit_order(gs));
    ASSERT_TRUE(roll_pending_of(gs, RollKind::FeelNoPain));
    EXPECT_EQ(roll_dice_info(gs)->dice, 1);
    roll(gs, {5});
    for (const Model& m : gs.units[kMarines].models) EXPECT_EQ(m.wounds_remaining, 2);
}

TEST(R24_08_DeadlyDemise, AnUnreadableOneIsReportedNotIgnored) {
    GameState gs = gants_shoot({"Deadly Demise"}, DiceExpr::fixed(2));  // a state saved before M103: no X
    ScriptedDice dice{4, 4, 1};
    apply_action(gs, Side::B, fleshborers(gs, 1), dice);
    const auto events = apply_action(gs, Side::A, in_unit_order(gs));
    const auto reports = events_of<event::UnreadableAbility>(events);
    ASSERT_EQ(reports.size(), 1u);
    EXPECT_EQ(reports[0].rule, "24.08");
    EXPECT_TRUE(gs.flow.deadly_demises.empty());
}

TEST(R24_08_DeadlyDemise, TheDatasheetsInstances) {
    const auto instances = [](const char* file) {
        return deadly_demise(load_datasheet(repo_root() / wh40k::test::shipped_unit_file(file)).abilities);
    };
    EXPECT_EQ(instances("hive_tyrant"), std::vector<DiceExpr>{parse_dice_expr("D3")});
    EXPECT_EQ(instances("screamer_killer"), std::vector<DiceExpr>{DiceExpr::fixed(1)});
    EXPECT_EQ(instances("tyrannofex"), std::vector<DiceExpr>{parse_dice_expr("D6")});
    EXPECT_TRUE(instances("termagants").empty());
}

TEST(D106_Serialization, TheNewEventsAndActionRoundTrip) {
    const std::vector<GameEvent> events{
        event::FeelNoPainRolled{UnitId{1}, ModelId{3}, 5, {5, 1}},
        event::FeelNoPainRolled{UnitId{1}, std::nullopt, 6, {6}},
        event::DeadlyDemiseRolled{UnitId{2}, ModelId{7}, 6, {UnitId{1}, UnitId{2}}},
        event::DeadlyDemiseSelected{UnitId{2}, ModelId{7}, parse_dice_expr("D3")},
        event::DeadlyDemiseWoundsRolled{UnitId{2}, ModelId{7}, parse_dice_expr("D6"), {UnitId{1}},
                                        {CharacteristicRoll{{4}, 4}}},
        event::DeadlyDemiseNotResolved{UnitId{2}, ModelId{7}, {UnitId{1}}},
        event::UnreadableAbility{UnitId{2}, "Deadly Demise", "24.08"},
    };
    for (const GameEvent& e : events) EXPECT_EQ(Json(e).get<GameEvent>(), e) << Json(e).dump();
    const GameAction a = action::SelectDeadlyDemise{1};
    EXPECT_EQ(Json(a).get<GameAction>(), a);
    const PendingDecision d{Side::B, decision::SelectDeadlyDemise{UnitId{4}}};
    EXPECT_EQ(Json(d).get<PendingDecision>(), d);
    DamageResult r{ModelId{2}, 2, 1, false, {5, 2}};
    EXPECT_EQ(Json(r).get<DamageResult>(), r);
    EXPECT_FALSE(Json(DamageResult{ModelId{2}, 1, 1, false}).contains("feel_no_pain"));  // omitted when empty
    for (const RollKind k : {RollKind::FeelNoPain, RollKind::DeadlyDemise, RollKind::DeadlyDemiseWounds}) {
        EXPECT_EQ(roll_kind_from_name(roll_kind_name(k)), k);
    }
}

// ==== The M104 replay ====

namespace {

const std::filesystem::path kM104Replay =
    std::filesystem::path(WH40K_REPLAY_DIR) / "m104_feel_no_pain_deadly_demise.json";
constexpr std::uint64_t kM104Seed = 13;  // picked by D106_Replay.DISABLED_SearchM104Seed
constexpr std::size_t kBoltRifle = 0;
constexpr std::size_t kSaturation = 1;

// The V1 scenario (the Termagants 1" closer) with stand-in abilities, as no datasheet in data/units/ has Feel No Pain
// and the Deadly Demise datasheets are MONSTERs: the Intercessor Squad has Feel No Pain 5+, the Termagants Deadly
// Demise 1.
GameState m104_replay_state() {
    GameState gs = wh40k::test::load_v1_scenario_closer();
    gs.units[kMarines].abilities.push_back(make_ability_text("Feel No Pain 5+", "stand-in (M104)"));
    gs.units[kGants].abilities.push_back(make_ability_text("Deadly Demise 1", "stand-in (M104)"));
    return gs;
}

struct M104Shown {
    int fnp_rolls = 0;          // 24.12: FeelNoPainRolled
    int wounds_not_lost = 0;    // dice of those rolls at 5+
    int deadly_demises = 0;     // 24.08: DeadlyDemiseRolled
    int deadly_demise_sixes = 0;  // with a unit within 6"
};

M104Shown m104_shown(const std::vector<GameEvent>& events) {
    M104Shown s;
    for (const GameEvent& e : events) {
        if (const auto* f = std::get_if<event::FeelNoPainRolled>(&e)) {
            ++s.fnp_rolls;
            for (const int d : f->dice) s.wounds_not_lost += d >= f->x ? 1 : 0;
        }
        if (const auto* d = std::get_if<event::DeadlyDemiseRolled>(&e)) {
            ++s.deadly_demises;
            s.deadly_demise_sixes += d->units.empty() ? 0 : 1;
        }
    }
    return s;
}

// Round 1: Side A's Intercessors fire their Saturation Bolt Rifles at the Termagants: each Termagant destroyed rolls its
// Deadly Demise once the attacks are resolved (app 05.04.04), and a 6 inflicts a mortal wound on its own unit. Side B's
// Termagants fire their Fleshborers back: each damaging attack waits for the Intercessors' Feel No Pain roll. Every
// roll a step, every window declined, every casualty order in unit order. Stops at Side B's Charge step.
Replay m104_replay(std::uint64_t seed, bool& ok, std::string& problem) {
    ok = false;
    Replay r;
    r.format = kReplayFormatOwnTurnStratagems;
    r.description =
        "M104 (D-106): 24.12 Feel No Pain and 24.08 Deadly Demise, as stand-in abilities on the V1 units (no datasheet "
        "in data/units/ has Feel No Pain): Feel No Pain 5+ on the Intercessor Squad, Deadly Demise 1 on the Termagants. "
        "Round 1, Side A: the Intercessors fire their Saturation Bolt Rifles at the Termagants; once the attacks are "
        "resolved, each Termagant destroyed rolls a D6 for its deadly demise, and on a 6 each unit within 6\" (its own) "
        "suffers a mortal wound, with its own casualty order. Side B's Fleshborers fire back: after the Intercessors' "
        "casualty order, each damaging attack waits for their Feel No Pain roll, a D6 per wound, each 5+ not lost. Every "
        "roll a step of its own, every window declined. Stops at Side B's Charge step.";
    GameState init = m104_replay_state();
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
    auto play_until = [&](PendingDecision d) {
        for (int i = 0; i < 800 && !failed && match.state().pending && match.state().pending != d; ++i) {
            act(answer(match.state()));
        }
        return !failed && match.state().pending == d;
    };
    if (!play_until(PendingDecision{Side::A, decision::Shoot{}})) return r;
    {
        const GameState& gs = match.state();
        action::Shoot shoot{gs.units[kMarines].id, ShootingType::Normal, {}};
        for (const Model& m : gs.units[kMarines].models) {
            shoot.shots.push_back(ShotDeclaration{m.id, kBoltRifle, kSaturation, gs.units[kGants].id});
        }
        act(shoot);
    }
    if (!play_until(PendingDecision{Side::B, decision::Shoot{}})) return r;
    {
        const GameState& gs = match.state();
        if (gs.units[kGants].models.empty()) return r;
        action::Shoot shoot{gs.units[kGants].id, ShootingType::Normal, {}};
        for (const Model& m : gs.units[kGants].models) {
            shoot.shots.push_back(ShotDeclaration{m.id, kFleshborer, 0, gs.units[kMarines].id});
        }
        act(shoot);
    }
    const bool at_charge = play_until(PendingDecision{Side::B, decision::Charge{}});
    r.steps = match.steps();
    r.expect = replay_expectation(match.state());
    if (!at_charge) return r;
    const M104Shown shown = m104_shown(match.events());
    ok = shown.fnp_rolls >= 2 && shown.wounds_not_lost > 0 && shown.deadly_demises >= 2 && shown.deadly_demise_sixes > 0;
    return r;
}

}  // namespace

TEST(D106_Replay, TheReplayShowsFeelNoPainAndDeadlyDemise) {
    const Replay saved = load_replay(kM104Replay);
    EXPECT_EQ(saved.format, kReplayFormatOwnTurnStratagems);  // D-106 part 5: no format bump
    const ReplayResult run = run_replay(saved, repo_root());
    ASSERT_TRUE(run.ok()) << "step " << *run.failed_step << ": " << run.reasons.front();
    EXPECT_EQ(replay_expectation(run.final_state), saved.expect);
    const M104Shown shown = m104_shown(run.events);
    EXPECT_GE(shown.fnp_rolls, 2);
    EXPECT_GT(shown.wounds_not_lost, 0);
    EXPECT_GE(shown.deadly_demises, 2);
    EXPECT_GT(shown.deadly_demise_sixes, 0);
    const auto rolls_of = [&saved](RollKind k) {
        return std::count_if(saved.steps.begin(), saved.steps.end(), [k](const ReplayStep& s) {
            const auto* roll = std::get_if<action::RollDice>(&s.action);
            return roll != nullptr && roll->roll == k;
        });
    };
    EXPECT_EQ(rolls_of(RollKind::FeelNoPain), shown.fnp_rolls);
    EXPECT_EQ(rolls_of(RollKind::DeadlyDemise), shown.deadly_demises);
    // The file is what the builder plays now.
    bool ok = false;
    std::string problem;
    const Replay again = m104_replay(kM104Seed, ok, problem);
    EXPECT_TRUE(problem.empty()) << problem;
    EXPECT_TRUE(ok);
    EXPECT_EQ(Json(again).dump(2), Json(saved).dump(2));
}

TEST(D106_Replay, DISABLED_SearchM104Seed) {
    for (std::uint64_t seed = 1; seed <= 1000; ++seed) {
        bool ok = false;
        std::string problem;
        (void)m104_replay(seed, ok, problem);
        if (!problem.empty()) std::printf("seed %llu: %s\n", static_cast<unsigned long long>(seed), problem.c_str());
        if (ok) {
            std::printf("M104 seed %llu\n", static_cast<unsigned long long>(seed));
            return;
        }
    }
    ADD_FAILURE() << "no seed in 1..1000";
}

// Writes tests/replays/m104_feel_no_pain_deadly_demise.json. Run on purpose only:
//   wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D106_Replay.DISABLED_RegenerateM104Replay
TEST(D106_Replay, DISABLED_RegenerateM104Replay) {
    bool ok = false;
    std::string problem;
    const Replay r = m104_replay(kM104Seed, ok, problem);
    ASSERT_TRUE(problem.empty()) << problem;
    ASSERT_TRUE(ok);
    const ReplayResult run = run_replay(r, repo_root());
    ASSERT_TRUE(run.ok()) << "step " << *run.failed_step << ": " << run.reasons.front();
    save_replay(r, kM104Replay);
}
