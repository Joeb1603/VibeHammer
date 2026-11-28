// M102 (D-104): the weapon leftovers: a random X in [SUSTAINED HITS] (24.36) and [RAPID FIRE] (24.30), a random A on a
// melee weapon rolled after Select Weapons and before Select Targets (04.01, 04.02), and 24.23's choice for a profile
// with [LETHAL HITS] and [DEVASTATING WOUNDS]. The engine tests use the V1 scenario with stand-in abilities on the
// Fleshborer (A 1, BS 4+, S 5, AP 0, D 1: it wounds the T 5 Intercessors on 4+, and their 3+ save fails on 1-2), the
// Bolt Rifle and the Knives and Fists (A 3).

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <string>
#include <variant>
#include <vector>

#include "core/dice/dice.hpp"
#include "core/engine/engine.hpp"
#include "core/engine/replay.hpp"
#include "core/geometry/distance.hpp"
#include "core/model/weapon.hpp"
#include "core/rules/attack_sequence.hpp"
#include "core/rules/attacks.hpp"
#include "core/rules/fight.hpp"
#include "core/rules/shooting.hpp"
#include "core/serialization/engine_json.hpp"
#include "core/serialization/json.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using wh40k::test::add_unit_copy;
using wh40k::test::after_successful_charge;
using wh40k::test::answer_casualties;
using wh40k::test::decider;
using wh40k::test::events_of;
using wh40k::test::first_melee_options;
using wh40k::test::in;
using wh40k::test::is_rule_cited;
using wh40k::test::rejection;
using wh40k::test::shoot_step_state;
using Json = nlohmann::json;

namespace {

constexpr std::size_t kMarines = 0;
constexpr std::size_t kGants = 1;
constexpr std::size_t kBoltRifle = 0;
constexpr std::size_t kSaturation = 1;  // A2, [ASSAULT], [RAPID FIRE 1]: within half range in the Shoot step
constexpr std::size_t kKnives = 2;
constexpr std::size_t kFleshborer = 0;
const DiceExpr kD3{1, 3, 0};
const DiceExpr kD6Plus3{1, 6, 3};

GameState round_trip(const GameState& gs) { return Json(gs).get<GameState>(); }

// Side B's Shoot step on the V1 scenario, with every Fleshborer given these abilities.
GameState gants_shoot(std::vector<WeaponAbility> abilities) {
    GameState gs = shoot_step_state(Side::B);
    for (Model& m : gs.units[kGants].models) {
        WeaponProfile& p = m.weapons[kFleshborer].profiles[0];
        p.abilities.insert(p.abilities.end(), abilities.begin(), abilities.end());
    }
    return gs;
}

action::Shoot fleshborers(const GameState& gs, std::size_t n) {
    action::Shoot a{gs.units[kGants].id, ShootingType::Normal, {}};
    for (std::size_t i = 0; i < n; ++i) {
        a.shots.push_back(ShotDeclaration{gs.units[kGants].models[i].id, kFleshborer, 0, gs.units[kMarines].id});
    }
    return a;
}

// Side A's Shoot step with every Saturation profile's [RAPID FIRE 1] replaced by `rapid_fire`.
GameState rifles_shoot(ability::RapidFire rapid_fire) {
    GameState gs = shoot_step_state(Side::A);
    for (Model& m : gs.units[kMarines].models) {
        for (WeaponAbility& a : m.weapons[kBoltRifle].profiles[kSaturation].abilities) {
            if (std::holds_alternative<ability::RapidFire>(a)) a = rapid_fire;
        }
    }
    return gs;
}

action::Shoot saturation(const GameState& gs, std::size_t n) {
    action::Shoot a{gs.units[kMarines].id, ShootingType::Normal, {}};
    for (std::size_t i = 0; i < n; ++i) {
        a.shots.push_back(ShotDeclaration{gs.units[kMarines].models[i].id, kBoltRifle, kSaturation, gs.units[kGants].id});
    }
    return a;
}

// D-095 / D-096: answers each pending roll from `dice` and declines each window, until `stop` holds or another
// decision is pending.
void roll_until(GameState& gs, DiceSource& dice, const std::function<bool(const GameState&)>& stop) {
    for (int guard = 0; guard < 40 && gs.pending && !stop(gs); ++guard) {
        if (const auto* r = std::get_if<decision::RollDice>(&gs.pending->kind)) {
            apply_action_paced(gs, gs.pending->side, action::RollDice{r->roll, r->unit}, dice);
        } else if (std::holds_alternative<decision::UseStratagems>(gs.pending->kind)) {
            apply_action_paced(gs, gs.pending->side, action::DeclineStratagems{}, dice);
        } else {
            return;
        }
    }
}

bool rolling(const GameState& gs, RollKind kind) {
    const auto* r = gs.pending ? std::get_if<decision::RollDice>(&gs.pending->kind) : nullptr;
    return r != nullptr && r->roll == kind;
}

// Side A's Fight step after the Intercessors' charge, the Intercessors selected to fight, every Knives and Fists given
// this A.
GameState marines_fight(DiceExpr attacks) {
    GameState gs = after_successful_charge();
    for (Model& m : gs.units[kMarines].models) m.weapons[kKnives].profiles[0].attacks = attacks;
    while (!(gs.pending && std::holds_alternative<decision::SelectUnitToFight>(gs.pending->kind))) {
        apply_action(gs, decider(gs), legal_actions(gs, decider(gs)).front());
    }
    apply_action(gs, Side::A, action::SelectToFight{gs.units[kMarines].id, FightType::Normal});
    return gs;
}

std::vector<MeleeWeaponChoice> knives_of_engaged(const GameState& gs) {
    std::vector<MeleeWeaponChoice> out;
    const Unit& u = gs.units[kMarines];
    for (const Model& m : u.models) {
        if (!enemy_units_engaged_with_model(gs, u, m, m.position).empty()) out.push_back(MeleeWeaponChoice{m.id, kKnives, 0});
    }
    return out;
}

const action::SelectRandomAttackWeapons* offered_selection(const std::vector<GameAction>& legal) {
    for (const GameAction& a : legal) {
        if (const auto* s = std::get_if<action::SelectRandomAttackWeapons>(&a)) return s;
    }
    return nullptr;
}

}  // namespace

// ==== 24.36 [SUSTAINED HITS X] with a random X ====

TEST(R24_36_SustainedHits, ParsesARandomX) {
    EXPECT_EQ(parse_weapon_ability("Sustained Hits D3"), (WeaponAbility{ability::SustainedHits{0, {}, kD3}}));
    EXPECT_EQ(parse_weapon_ability("[SUSTAINED HITS D6+1]"), (WeaponAbility{ability::SustainedHits{0, {}, DiceExpr{1, 6, 1}}}));
    // 24.01 (M100): with a keyword condition too.
    EXPECT_EQ(parse_weapon_ability("Sustained Hits D3: Infantry"),
              (WeaponAbility{ability::SustainedHits{0, ability::TargetCondition{{"infantry"}, false}, kD3}}));
    // A fixed X reads as before; a missing or malformed X stays unknown text (D-071).
    EXPECT_EQ(parse_weapon_ability("Sustained Hits 2"), WeaponAbility{ability::SustainedHits{2}});
    for (const char* s : {"Sustained Hits", "Sustained Hits DX", "Sustained Hits D3-1"}) {
        EXPECT_TRUE(std::holds_alternative<ability::Unknown>(parse_weapon_ability(s))) << s;
    }
    // JSON: "x": "D3" for a random X, the number for a fixed one (older files read and write as before).
    EXPECT_EQ(Json((WeaponAbility{ability::SustainedHits{0, {}, kD3}})), Json({{"kind", "SustainedHits"}, {"x", "D3"}}));
    EXPECT_EQ(Json(WeaponAbility{ability::SustainedHits{1}}), Json({{"kind", "SustainedHits"}, {"x", 1}}));
    EXPECT_EQ(Json({{"kind", "SustainedHits"}, {"x", "D3"}}).get<WeaponAbility>(),
              (WeaponAbility{ability::SustainedHits{0, {}, kD3}}));
    // A file saved before M102 holds it as unknown text and reads it as the ability now (D-071).
    EXPECT_EQ(Json({{"kind", "Unknown"}, {"text", "Sustained Hits D3"}}).get<WeaponAbility>(),
              (WeaponAbility{ability::SustainedHits{0, {}, kD3}}));
    WeaponProfile p;
    p.abilities = {ability::SustainedHits{0, {}, kD3}};
    EXPECT_FALSE(unimplemented_ability_problem(p).has_value());
}

TEST(R24_36_SustainedHits, ARandomXIsRolledForEachCriticalHitOnceTheHitRollsStand) {
    GameState gs = gants_shoot({ability::SustainedHits{0, {}, kD3}});
    // Hit rolls 6, 6, 2: two critical hits. Then one D3 per critical hit (a 1 and a 6: 1 and 3).
    ScriptedDice dice{6, 6, 2, 1, 6};
    apply_action_paced(gs, Side::B, fleshborers(gs, 3), dice);
    roll_until(gs, dice, [](const GameState& g) { return rolling(g, RollKind::SustainedHits); });
    ASSERT_TRUE(rolling(gs, RollKind::SustainedHits));
    EXPECT_EQ(gs.pending->side, Side::B);  // the attacking unit's player
    EXPECT_EQ(decision_rule(gs, *gs.pending), "24.36");
    const RollDiceInfo info = *roll_dice_info(gs);
    EXPECT_EQ(info.dice, 2);
    EXPECT_EQ(info.expression, "D3");
    EXPECT_EQ(gs.flow.attack->rolling->hits->sustained_hits, 0);  // not yet rolled
    EXPECT_EQ(round_trip(gs), gs);
    const auto events =
        apply_action_paced(gs, Side::B, action::RollDice{RollKind::SustainedHits, gs.units[kGants].id}, dice);
    const auto rolled = events_of<event::SustainedHitsRolled>(events);
    ASSERT_EQ(rolled.size(), 1u);
    EXPECT_EQ(rolled[0].x, kD3);
    ASSERT_EQ(rolled[0].rolls.size(), 2u);
    EXPECT_EQ(rolled[0].rolls[0].value, 1);
    EXPECT_EQ(rolled[0].rolls[1].value, 3);
    EXPECT_EQ(rolled[0].sustained_hits, 4);
    // 15.02 does not list the roll: no window follows it; the wound rolls are next, one per hit (2 + 4).
    ASSERT_TRUE(rolling(gs, RollKind::Wound)) << describe(gs, *gs.pending);
    EXPECT_EQ(gs.flow.attack->rolling->hits->hits(), 6);
    EXPECT_EQ(roll_dice_info(gs)->dice, 6);
    const Json j = Json(gs).at("flow").at("attack").at("rolling").at("hits");
    EXPECT_EQ(j.at("sustained_rolls").size(), 2u);
    EXPECT_EQ(round_trip(gs), gs);
}

TEST(R24_36_SustainedHits, NoRollIsMadeWithoutACriticalHit) {
    GameState gs = gants_shoot({ability::SustainedHits{0, {}, kD3}});
    ScriptedDice dice{5, 4, 2, 1, 1};  // two hits, no critical: two wound rolls that fail; nothing else
    const auto events = apply_action(gs, Side::B, fleshborers(gs, 3), dice);
    EXPECT_EQ(dice.remaining(), 0u);
    EXPECT_TRUE(events_of<event::SustainedHitsRolled>(events).empty());
    EXPECT_EQ(events_of<event::WoundRollsMade>(events).at(0).rolls.rolls.size(), 2u);
}

TEST(R24_36_SustainedHits, AFixedXStaysAsBeforeAndTheHigherMeanInstanceIsUsed) {
    AttackProfile p;
    p.skill = 3;
    p.attack_time_abilities = {ability::SustainedHits{0, {}, kD3}};
    EXPECT_EQ(sustained_hits(p), 0);
    EXPECT_EQ(random_sustained_hits(p), kD3);
    // 24.02 (D-104): D3 (mean 2) against 1: the D3; against 2: the fixed one on the tie; against 3: the fixed one.
    p.attack_time_abilities = {ability::SustainedHits{1}, ability::SustainedHits{0, {}, kD3}};
    EXPECT_EQ(random_sustained_hits(p), kD3);
    p.attack_time_abilities = {ability::SustainedHits{0, {}, kD3}, ability::SustainedHits{2}};
    EXPECT_FALSE(random_sustained_hits(p).has_value());
    EXPECT_EQ(sustained_hits(p), 2);
    // The rolls themselves.
    p.attack_time_abilities = {ability::SustainedHits{0, {}, kD3}};
    const std::vector<int> faces{6, 6, 3};
    HitRolls hits = judge_hit_rolls(p, 3, faces);
    EXPECT_EQ(hits.sustained_hits, 0);
    EXPECT_EQ(random_sustained_dice(p, hits), 2);
    const std::vector<int> x{2, 5};
    apply_random_sustained_hits(p, hits, x);
    EXPECT_EQ(hits.sustained_hits, 4);  // 1 + 3
    EXPECT_EQ(hits.hits(), 7);
    const std::vector<int> wrong{2};
    EXPECT_THROW(apply_random_sustained_hits(p, hits, wrong), std::logic_error);
}

TEST(R24_36_SustainedHits, TheBatchResolvedAsOneFunctionRollsTheXAfterTheHitRolls) {
    GameState gs = gants_shoot({ability::SustainedHits{0, {}, kD3}});
    // Hits 6, 1, 1; the D3 (a 4: 2); three wound rolls 4, 4, 1; two saves 6, 6.
    ScriptedDice dice{6, 1, 1, 4, 4, 4, 1, 6, 6};
    apply_action(gs, Side::B, fleshborers(gs, 3), dice);
    EXPECT_EQ(dice.remaining(), 0u);

    GameState fresh = gants_shoot({ability::SustainedHits{0, {}, kD3}});
    std::vector<WeaponSelection> selections;
    for (std::size_t i = 0; i < 3; ++i) {
        selections.push_back(select_weapon_target(fresh, fresh.units[kGants].models[i].id, kFleshborer, 0,
                                                  fresh.units[kMarines].id));
    }
    const auto batches =
        gather_attack_batches(fresh, selections, shooting_context(fresh, fresh.units[kGants], ShootingType::Normal));
    Unit target = fresh.units[kMarines];
    ScriptedDice same{6, 1, 1, 4, 4, 4, 1, 6, 6};
    const ModelChooser first = [](const Unit&, std::span<const ModelId> options) { return options.front(); };
    const BatchResult r = resolve_attack_batch(same, target, batches.at(0), {}, first);
    EXPECT_EQ(same.remaining(), 0u);
    EXPECT_EQ(r.hits.sustained_hits, 2);
    EXPECT_EQ(r.wounds.rolls.size(), 3u);
    EXPECT_EQ(target.models, gs.units[kMarines].models);
}

// ==== 24.30 [RAPID FIRE X] with a random X ====

TEST(R24_30_RapidFire, ParsesARandomX) {
    EXPECT_EQ(parse_weapon_ability("Rapid Fire D3"), (WeaponAbility{ability::RapidFire{0, kD3}}));
    EXPECT_EQ(parse_weapon_ability("Rapid Fire D6+3"), (WeaponAbility{ability::RapidFire{0, kD6Plus3}}));
    EXPECT_EQ(parse_weapon_ability("Rapid Fire 2"), WeaponAbility{ability::RapidFire{2}});
    EXPECT_EQ(Json((WeaponAbility{ability::RapidFire{0, kD6Plus3}})), Json({{"kind", "RapidFire"}, {"x", "D6+3"}}));
    EXPECT_EQ(Json(WeaponAbility{ability::RapidFire{1}}), Json({{"kind", "RapidFire"}, {"x", 1}}));
    EXPECT_EQ(Json({{"kind", "Unknown"}, {"text", "Rapid Fire D3"}}).get<WeaponAbility>(),
              (WeaponAbility{ability::RapidFire{0, kD3}}));
    // Other abilities with a random X stay unknown (D-071): none is in the catalogues.
    for (const char* s : {"Melta D3", "Blast D3", "Cleave D3"}) {
        EXPECT_TRUE(std::holds_alternative<ability::Unknown>(parse_weapon_ability(s))) << s;
    }
}

TEST(R24_30_RapidFire, ARandomXIsRolledPerWeaponWithinHalfRangeAfterItsA) {
    GameState gs = rifles_shoot(ability::RapidFire{0, kD3});
    const WeaponSelection sel = wh40k::test::select(gs, kMarines, 0, kBoltRifle, kSaturation, gs.units[kGants].id);
    ASSERT_TRUE(sel.target_within_half_range);
    const WeaponProfile& profile = selected_profile(gs, sel);
    const SelectionDice sd = selection_dice(profile, sel, AttackContext{});
    ASSERT_TRUE(sd.random.has_value());
    EXPECT_EQ(*sd.random, DiceExpr::fixed(2));  // the fixed A, rolling no dice
    EXPECT_EQ(sd.rapid_fire, kD3);
    // What it does, for clients.
    const auto effects = ability_effects(profile, sel, AttackContext{});
    const auto rf = std::find_if(effects.begin(), effects.end(),
                                 [](const AbilityEffect& e) { return std::holds_alternative<ability::RapidFire>(e.ability); });
    ASSERT_NE(rf, effects.end());
    EXPECT_TRUE(rf->active);
    EXPECT_EQ(rf->random_extra_dice, kD3);

    // Three Intercessors fire: the batch's RandomAttacks roll is one D3 per weapon (a 2, a 5 and a 6: 1, 3 and 3).
    ScriptedDice dice{2, 5, 6};
    apply_action_paced(gs, Side::A, saturation(gs, 3), dice);
    ASSERT_TRUE(rolling(gs, RollKind::RandomAttacks));
    EXPECT_EQ(roll_dice_info(gs)->dice, 3);
    EXPECT_EQ(roll_dice_info(gs)->expression, "D3");
    const auto& random = gs.flow.attack->batches.at(0).random_attacks;
    ASSERT_EQ(random.size(), 3u);
    EXPECT_EQ(random[0].rapid_fire, kD3);
    EXPECT_TRUE(Json(random[0]).contains("rapid_fire"));
    EXPECT_EQ(round_trip(gs), gs);
    const auto events =
        apply_action_paced(gs, Side::A, action::RollDice{RollKind::RandomAttacks, gs.units[kMarines].id}, dice);
    const auto rolled = events_of<event::AttackDiceRolled>(events).at(0);
    ASSERT_EQ(rolled.rolls.size(), 3u);
    EXPECT_EQ(rolled.rolls[0].roll.value, 2);  // the fixed A
    ASSERT_TRUE(rolled.rolls[0].rapid_fire.has_value());
    EXPECT_EQ(rolled.rolls[0].rapid_fire->value, 1);
    EXPECT_EQ(rolled.rolls[1].total(), 5);
    EXPECT_EQ(rolled.attack_dice, 3 * 2 + 1 + 3 + 3);
    EXPECT_EQ(Json(GameEvent{rolled}).get<GameEvent>(), GameEvent{rolled});
}

TEST(R24_30_RapidFire, NoRollBeyondHalfRange) {
    GameState gs = rifles_shoot(ability::RapidFire{0, kD3});
    for (Model& m : gs.units[kGants].models) m.position.y += in(6.0f);  // beyond 12", within 24"
    const WeaponSelection sel = wh40k::test::select(gs, kMarines, 0, kBoltRifle, kSaturation, gs.units[kGants].id);
    ASSERT_FALSE(sel.target_within_half_range);
    ScriptedDice dice{1, 1, 1, 1};  // two hit rolls per weapon, every one a miss
    const auto events = apply_action(gs, Side::A, saturation(gs, 2), dice);
    EXPECT_EQ(dice.remaining(), 0u);
    EXPECT_TRUE(events_of<event::AttackDiceRolled>(events).empty());
    EXPECT_EQ(events_of<event::AttackBatchSelected>(events).at(0).attack_dice, 4);
}

TEST(R24_30_RapidFire, CommandRerollCanTakeOneWeaponsX) {
    GameState gs = rifles_shoot(ability::RapidFire{0, kD3});
    ASSERT_GE(gs.command_points[side_index(Side::A)], 1);
    ScriptedDice dice{2, 2, 6};  // two D3s of 1; the re-roll of the second is a 6 (3)
    apply_action_paced(gs, Side::A, saturation(gs, 2), dice);
    apply_action_paced(gs, Side::A, action::RollDice{RollKind::RandomAttacks, gs.units[kMarines].id}, dice);
    ASSERT_TRUE(window_pending(gs));
    const WindowInfo w = *window_info(gs);
    ASSERT_EQ(w.pickable.size(), 2u);
    EXPECT_TRUE(w.pickable[0] && w.pickable[1]);  // each X is a roll of its own
    const auto events = apply_action_paced(
        gs, Side::A, action::UseStratagem{Stratagem::CommandReroll, gs.units[kMarines].id, std::size_t{1}}, dice);
    const auto rerolled = events_of<event::DiceRerolled>(events).at(0);
    EXPECT_EQ(rerolled.after, (std::vector<int>{2, 6}));
    const auto& result = std::get<event::AttackDiceRolled>(rerolled.result);
    EXPECT_EQ(result.attack_dice, 2 + 1 + 2 + 3);
}

// ==== 04.02: a random A on a melee weapon, rolled after Select Weapons and before Select Targets ====

TEST(R04_02_SelectTargets, AMeleeWeaponsRandomAIsSelectedAndRolledBeforeItsTargets) {
    GameState gs = marines_fight(kD3);
    const UnitId marines = gs.units[kMarines].id;
    const UnitId gants = gs.units[kGants].id;
    ASSERT_TRUE(gs.pending && std::holds_alternative<decision::DeclareMeleeAttacks>(gs.pending->kind));
    // Not refused any more (D-069 refused it), but not offered as a declaration until its A is rolled.
    EXPECT_FALSE(unimplemented_ability_problem(gs.units[kMarines].models[0].weapons[kKnives].profiles[0]).has_value());
    EXPECT_TRUE(can_make_melee_attacks(gs, gs.units[kMarines]));
    EXPECT_TRUE(melee_options(gs, gs.units[kMarines]).empty());
    const std::vector<MeleeWeaponChoice> engaged = knives_of_engaged(gs);
    ASSERT_FALSE(engaged.empty());
    // A declaration without the roll is refused, citing the rule.
    const action::Fight early{marines, {MeleeDeclaration{engaged[0].model, kKnives, 0, {MeleeTarget{gants, 2}}}}};
    const auto early_reasons = rejection(gs, Side::A, early);
    ASSERT_FALSE(early_reasons.empty());
    EXPECT_EQ(early_reasons.front().rfind("04.02: 'Knives and Fists' has a random A (D3)", 0), 0u) << early_reasons.front();
    EXPECT_TRUE(is_rule_cited(early_reasons.front()));
    // The engine offers every engaged model's random-A weapon, after the Fight template.
    const auto legal = legal_actions(gs, Side::A);
    ASSERT_GE(legal.size(), 2u);
    EXPECT_TRUE(std::holds_alternative<action::Fight>(legal.front()));
    const auto* offered = offered_selection(legal);
    ASSERT_NE(offered, nullptr);
    EXPECT_EQ(offered->weapons, engaged);

    gs.command_points[side_index(Side::A)] = 1;  // for 15.02's window below
    // Select them: the roll waits for Side A, one D3 per weapon.
    std::vector<int> faces;
    for (std::size_t i = 0; i < engaged.size(); ++i) faces.push_back(i == 0 ? 6 : 1);  // 3 for the first, 1 for the rest
    ScriptedDice dice(faces);
    apply_action_paced(gs, Side::A, *offered, dice);
    ASSERT_TRUE(rolling(gs, RollKind::MeleeAttacks));
    EXPECT_EQ(decision_rule(gs, *gs.pending), "04.02");
    EXPECT_EQ(roll_dice_info(gs)->dice, static_cast<int>(engaged.size()));
    EXPECT_EQ(roll_dice_info(gs)->expression, "D3");
    EXPECT_EQ(gs.flow.fight->random_attacks.size(), engaged.size());
    EXPECT_TRUE(Json(*gs.flow.fight).contains("random_attacks"));
    EXPECT_EQ(round_trip(gs), gs);
    const auto events = apply_action_paced(gs, Side::A, action::RollDice{RollKind::MeleeAttacks, marines}, dice);
    const auto rolled = events_of<event::MeleeAttacksRolled>(events);
    ASSERT_EQ(rolled.size(), 1u);
    EXPECT_EQ(rolled[0].rolls.front().roll->value, 3);
    EXPECT_EQ(Json(GameEvent{rolled[0]}).get<GameEvent>(), GameEvent{rolled[0]});
    // 15.02: "a roll to determine the number of attacks": Command Re-roll's window follows; declined.
    ASSERT_TRUE(window_pending(gs));
    EXPECT_EQ(window_info(gs)->roll, RollKind::MeleeAttacks);
    apply_action_paced(gs, Side::A, action::DeclineStratagems{}, dice);

    // Now the declaration: each with its rolled A.
    ASSERT_TRUE(gs.pending && std::holds_alternative<decision::DeclareMeleeAttacks>(gs.pending->kind));
    EXPECT_EQ(offered_selection(legal_actions(gs, Side::A)), nullptr);  // selected once
    const std::vector<MeleeDeclaration> options = melee_options(gs, gs.units[kMarines]);
    ASSERT_EQ(options.size(), engaged.size());
    EXPECT_EQ(options[0].targets.at(0).attacks, 3);
    for (std::size_t i = 1; i < options.size(); ++i) EXPECT_EQ(options[i].targets.at(0).attacks, 1);
    // A count other than the rolled A is refused.
    action::Fight wrong{marines, options};
    wrong.declarations[0].targets[0].attacks = 2;
    EXPECT_EQ(rejection(gs, Side::A, wrong).at(0).rfind("04.02: ", 0), 0u);
    // A model that selected it must declare it.
    if (options.size() > 1) {
        action::Fight missing{marines, std::vector<MeleeDeclaration>(options.begin() + 1, options.end())};
        const auto reasons = rejection(gs, Side::A, missing);
        ASSERT_FALSE(reasons.empty());
        EXPECT_EQ(reasons.front().rfind("04.01: model " + std::to_string(options[0].model.v), 0), 0u) << reasons.front();
    }
    // Declared: the selections carry the rolled A, and the batch gathers it.
    const action::Fight fight{marines, options};
    ASSERT_TRUE(validate_action(gs, Side::A, fight).ok());
    ScriptedDice misses(std::vector<int>(40, 1));
    const auto fought = apply_action(gs, Side::A, fight, misses);
    const auto declared = events_of<event::MeleeAttacksDeclared>(fought).at(0);
    EXPECT_EQ(declared.selections.at(0).rolled_attacks, 3);
    EXPECT_EQ(events_of<event::AttackBatchesGathered>(fought).at(0).batches.at(0).attack_dice,
              3 + static_cast<int>(engaged.size()) - 1);
}

TEST(D104_MeleeRandomAttacks, TheRolledAIsSplitBetweenTargetsAndLimitsThem) {
    GameState gs = marines_fight(kD3);
    const UnitId marines = gs.units[kMarines].id;
    const UnitId gants = gs.units[kGants].id;
    const UnitId copy = add_unit_copy(gs, kGants);  // a second unit on the same spot: engaged with the same models
    const ModelId first = knives_of_engaged(gs).at(0).model;
    ScriptedDice dice{6, 1};  // the first model's D3: 3; the second's: 1
    apply_action(gs, Side::A, action::SelectRandomAttackWeapons{marines, {MeleeWeaponChoice{first, kKnives, 0}}}, dice);
    ASSERT_TRUE(gs.pending && std::holds_alternative<decision::DeclareMeleeAttacks>(gs.pending->kind));
    ASSERT_EQ(gs.flow.fight->random_attacks.at(0).roll->value, 3);
    // 3 attacks split 2 and 1 (04.02 Splitting Melee Attacks).
    const MeleeDeclaration split{first, kKnives, 0, {MeleeTarget{gants, 2}, MeleeTarget{copy, 1}}};
    const std::vector<std::string> ok = melee_problems(gs, gs.units[kMarines], std::vector<MeleeDeclaration>{split});
    for (const std::string& r : ok) EXPECT_EQ(r.find("model " + std::to_string(first.v) + "'s"), std::string::npos) << r;
    const auto selections = make_melee_selections(gs, std::vector<MeleeDeclaration>{split});
    ASSERT_EQ(selections.size(), 2u);
    EXPECT_EQ(selections[0].declared_attacks, 2);
    EXPECT_EQ(selections[0].rolled_attacks, 3);
    // A third attack against a target is more than the rolled A.
    const MeleeDeclaration too_many{first, kKnives, 0, {MeleeTarget{gants, 2}, MeleeTarget{copy, 2}}};
    const auto reasons = melee_problems(gs, gs.units[kMarines], std::vector<MeleeDeclaration>{too_many});
    ASSERT_FALSE(reasons.empty());
    EXPECT_NE(reasons.front().find("has 3 attacks but 4 are declared"), std::string::npos) << reasons.front();
    // The models that did not select it can't declare it.
    const Unit& u = gs.units[kMarines];
    for (const Model& m : u.models) {
        if (m.id == first) continue;
        const MeleeDeclaration other{m.id, kKnives, 0, {MeleeTarget{gants, 1}}};
        const auto r = melee_problems(gs, u, std::vector<MeleeDeclaration>{split, other});
        bool refused = false;
        for (const std::string& s : r) refused = refused || s.rfind("04.02: 'Knives and Fists' has a random A", 0) == 0;
        EXPECT_TRUE(refused);
        break;
    }
}

TEST(D104_MeleeRandomAttacks, ARolledAOfOneSelectsOneTargetAndCleaveAddsAfterTheRoll) {
    GameState gs = marines_fight(kD3);
    for (Model& m : gs.units[kMarines].models) m.weapons[kKnives].profiles[0].abilities.push_back(ability::Cleave{1});
    const UnitId marines = gs.units[kMarines].id;
    const UnitId gants = gs.units[kGants].id;
    const UnitId copy = add_unit_copy(gs, kGants);
    const ModelId first = knives_of_engaged(gs).at(0).model;
    ScriptedDice dice{1};  // a D3 of 1
    apply_action(gs, Side::A, action::SelectRandomAttackWeapons{marines, {MeleeWeaponChoice{first, kKnives, 0}}}, dice);
    const MeleeDeclaration two{first, kKnives, 0, {MeleeTarget{gants, 1}, MeleeTarget{copy, 1}}};
    const auto reasons = melee_problems(gs, gs.units[kMarines], std::vector<MeleeDeclaration>{two});
    ASSERT_FALSE(reasons.empty());
    EXPECT_NE(reasons.front().find("(A1) cannot select 2 targets"), std::string::npos) << reasons.front();
    // One target: the rolled 1 plus [CLEAVE 1]'s two dice for the ten Termagants (24.06).
    const MeleeDeclaration one{first, kKnives, 0, {MeleeTarget{gants, 1}}};
    const auto sel = make_melee_selections(gs, std::vector<MeleeDeclaration>{one}).at(0);
    EXPECT_EQ(gather_attack_dice(selected_profile(gs, sel), sel, AttackContext{AttackType::Fighting, false}), 3);
}

TEST(D104_MeleeRandomAttacks, TheSelectionIsChecked) {
    GameState gs = marines_fight(kD3);
    const UnitId marines = gs.units[kMarines].id;
    const ModelId first = knives_of_engaged(gs).at(0).model;
    const auto refused = [&](std::vector<MeleeWeaponChoice> weapons) {
        const auto r = rejection(gs, Side::A, action::SelectRandomAttackWeapons{marines, std::move(weapons)});
        return r.empty() ? std::string() : r.front();
    };
    EXPECT_EQ(refused({}).rfind("04.01: select one or more", 0), 0u);
    EXPECT_EQ(refused({MeleeWeaponChoice{first, kBoltRifle, 0}}).rfind("04.01: weapon 0", 0), 0u);  // not a melee weapon
    EXPECT_EQ(refused({MeleeWeaponChoice{first, kKnives, 0}, MeleeWeaponChoice{first, kKnives, 0}}).rfind("04.01: ", 0), 0u);
    EXPECT_EQ(refused({MeleeWeaponChoice{ModelId{9999}, kKnives, 0}}).rfind("04.01: ", 0), 0u);
    const auto wrong_unit = rejection(gs, Side::A, action::SelectRandomAttackWeapons{gs.units[kGants].id, {}});
    EXPECT_EQ(wrong_unit.at(0).rfind("04.01: the unit fighting is", 0), 0u);
    // A fixed A is not selected this way.
    GameState fixed = marines_fight(DiceExpr::fixed(3));
    EXPECT_EQ(offered_selection(legal_actions(fixed, Side::A)), nullptr);
    EXPECT_FALSE(validate_action(fixed, Side::A,
                                 action::SelectRandomAttackWeapons{marines, {MeleeWeaponChoice{first, kKnives, 0}}})
                     .ok());
    // Once selected, not again.
    ScriptedDice dice{3};
    apply_action(gs, Side::A, action::SelectRandomAttackWeapons{marines, {MeleeWeaponChoice{first, kKnives, 0}}}, dice);
    EXPECT_EQ(refused({MeleeWeaponChoice{first, kKnives, 0}}).rfind("04.01: unit ", 0), 0u);
}

TEST(D104_MeleeRandomAttacks, ANewTargetKeepsTheRolledA) {
    // 04.03.03 (D-093): a second Termagant unit stands on the first's spot, so every engaged Intercessor is engaged with
    // both. The first engaged Intercessor's Knives and Fists have A 10 and [LANCE] (+1 to wound after the charge: a
    // batch of its own); the others roll their D3 (3 each). The [LANCE] batch destroys the first unit; the other batch
    // has lost its target and is given the second unit, with its rolled A.
    GameState gs = marines_fight(kD3);
    const UnitId marines = gs.units[kMarines].id;
    const UnitId gants = gs.units[kGants].id;
    const UnitId copy = add_unit_copy(gs, kGants);
    const std::vector<MeleeWeaponChoice> engaged = knives_of_engaged(gs);
    ASSERT_GE(engaged.size(), 2u);
    for (Model& m : gs.units[kMarines].models) {
        if (m.id != engaged[0].model) continue;
        WeaponProfile& p = m.weapons[kKnives].profiles[0];
        p.attacks = DiceExpr::fixed(10);
        p.abilities.push_back(ability::Lance{});
    }
    const std::vector<GameAction> legal = legal_actions(gs, Side::A);
    const auto* offered = offered_selection(legal);
    ASSERT_NE(offered, nullptr);
    ASSERT_EQ(offered->weapons.size(), engaged.size() - 1);  // the A 10 weapon is not random
    ScriptedDice rolls(std::vector<int>(engaged.size() - 1, 6));
    apply_action(gs, Side::A, *offered, rolls);
    action::Fight fight{marines, {}};
    for (const MeleeWeaponChoice& c : engaged) {
        fight.declarations.push_back(MeleeDeclaration{c.model, kKnives, 0, {MeleeTarget{gants, c.model == engaged[0].model ? 10 : 3}}});
    }
    ASSERT_TRUE(validate_action(gs, Side::A, fight).ok()) << rejection(gs, Side::A, fight).front();
    ScriptedDice none{};
    apply_action(gs, Side::A, fight, none);
    ASSERT_TRUE(gs.pending && std::holds_alternative<decision::SelectAttackBatch>(gs.pending->kind));
    // The [LANCE] batch first: ten hits, ten wounds and ten failed saves destroy the ten Termagants.
    const auto& batches = gs.flow.attack->batches;
    ASSERT_EQ(batches.size(), 2u);
    const std::size_t lance = batches[0].profile.wound_modifier > 0 ? 0 : 1;
    std::vector<int> kill(20, 6);
    kill.insert(kill.end(), 10, 1);
    ScriptedDice dice(kill);
    apply_action(gs, Side::A, action::SelectAttackBatch{lance}, dice);
    if (gs.pending && std::holds_alternative<decision::OrderCasualties>(gs.pending->kind)) answer_casualties(gs);
    ASSERT_TRUE(gs.find_unit(gants)->models.empty());
    ASSERT_TRUE(gs.pending && std::holds_alternative<decision::RetargetAttacks>(gs.pending->kind))
        << describe(gs, *gs.pending);
    action::RetargetAttacks retarget;
    for (const std::size_t i : gs.flow.attack->batches[lance == 0 ? 1 : 0].selections) {
        retarget.retargets.push_back(AttackRetarget{i, copy});
    }
    ScriptedDice misses(std::vector<int>(40, 1));
    const auto events = apply_action(gs, Side::A, retarget, misses);
    const auto retargeted = events_of<event::AttacksRetargeted>(events).at(0);
    for (const WeaponSelection& sel : retargeted.selections) EXPECT_EQ(sel.rolled_attacks, 3);
    EXPECT_EQ(retargeted.batches.at(0).attack_dice, 3 * static_cast<int>(engaged.size() - 1));
}

TEST(D104_MeleeRandomAttacks, ARandomDInMeleeIsRolledAsAnyOther) {
    // (Kept from D-069's refusal test: a random D on a melee weapon is rolled like any other.)
    GameState gs = after_successful_charge();
    WeaponProfile random_d = gs.units[kMarines].models[0].weapons[kKnives].profiles[0];
    random_d.attacks = DiceExpr::fixed(3);
    random_d.damage = kD3;
    EXPECT_FALSE(unimplemented_ability_problem(random_d).has_value());
}

// ==== 24.23 [LETHAL HITS] with [DEVASTATING WOUNDS]: the attacker's choice ====

TEST(R24_23_LethalHits, WithDevastatingWoundsTheAttackerChoosesHowManyCriticalHitsWoundAutomatically) {
    GameState gs = gants_shoot({ability::LethalHits{}, ability::DevastatingWounds{}});
    EXPECT_FALSE(shot_options(gs, gs.units[kGants], ShootingType::Normal).empty());  // no longer refused (D-102)
    ScriptedDice dice{6, 6, 2};  // two critical hits, one miss
    apply_action(gs, Side::B, fleshborers(gs, 3), dice);
    EXPECT_EQ(dice.remaining(), 0u);
    ASSERT_TRUE(gs.pending && std::holds_alternative<decision::ChooseAutomaticWounds>(gs.pending->kind));
    EXPECT_EQ(gs.pending->side, Side::B);
    EXPECT_EQ(decision_rule(gs, *gs.pending), "24.23");
    const auto legal = legal_actions(gs, Side::B);
    const UnitId gants = gs.units[kGants].id;
    ASSERT_EQ(legal.size(), 3u);
    EXPECT_EQ(legal[0], (GameAction{action::ChooseAutomaticWounds{gants, 2}}));  // all of them first
    EXPECT_EQ(legal[2], (GameAction{action::ChooseAutomaticWounds{gants, 0}}));
    EXPECT_EQ(rejection(gs, Side::B, action::ChooseAutomaticWounds{gants, 3}).at(0).rfind("24.23: ", 0), 0u);
    EXPECT_EQ(rejection(gs, Side::B, action::ChooseAutomaticWounds{gants, -1}).at(0).rfind("24.23: ", 0), 0u);
    EXPECT_EQ(round_trip(gs), gs);
    // One wounds automatically; the other rolls to wound: a 6 is a critical wound (24.10's mortal wound, no save). The
    // automatic wound's save roll is a 6 (saved); the mortal wound's model is asked next (06.02).
    ScriptedDice wound{6, 6};
    const auto events = apply_action(gs, Side::B, action::ChooseAutomaticWounds{gants, 1}, wound);
    EXPECT_EQ(wound.remaining(), 0u);
    const auto chosen = events_of<event::AutomaticWoundsChosen>(events);
    ASSERT_EQ(chosen.size(), 1u);
    EXPECT_EQ(chosen[0].automatic, 1);
    EXPECT_EQ(chosen[0].critical_hits, 2);
    EXPECT_EQ(Json(GameEvent{chosen[0]}).get<GameEvent>(), GameEvent{chosen[0]});
    const WoundRolls rolls = events_of<event::WoundRollsMade>(events).at(0).rolls;
    EXPECT_EQ(rolls.automatic, 1);
    EXPECT_EQ(rolls.rolls.size(), 1u);
    EXPECT_EQ(rolls.critical_wounds(), 1);
    // The automatic wound makes a save roll; the critical wound does not.
    ASSERT_TRUE(gs.flow.attack->current.has_value());
    EXPECT_EQ(gs.flow.attack->current->wounds, 1);
    EXPECT_EQ(gs.flow.attack->current->devastating, 1);
}

TEST(R24_23_LethalHits, AnAutomaticWoundIsNeverACriticalWound) {
    GameState gs = gants_shoot({ability::LethalHits{}, ability::DevastatingWounds{}});
    ScriptedDice dice{6, 6, 2};
    apply_action(gs, Side::B, fleshborers(gs, 3), dice);
    ScriptedDice saves{6, 6};  // no wound dice: the two saves only
    const auto events = apply_action(gs, Side::B, action::ChooseAutomaticWounds{gs.units[kGants].id, 2}, saves);
    EXPECT_EQ(saves.remaining(), 0u);
    const WoundRolls rolls = events_of<event::WoundRollsMade>(events).at(0).rolls;
    EXPECT_EQ(rolls.wounds(), 2);
    EXPECT_TRUE(rolls.rolls.empty());  // no wound roll is made
    EXPECT_EQ(rolls.critical_wounds(), 0);
    EXPECT_EQ(events_of<event::SaveRollsMade>(events).at(0).rolls.size(), 2u);
    EXPECT_TRUE(events_of<event::DevastatingWoundsInflicted>(events).empty());
}

TEST(R24_23_LethalHits, NoQuestionWithoutACriticalHitOrWithoutDevastatingWounds) {
    GameState gs = gants_shoot({ability::LethalHits{}, ability::DevastatingWounds{}});
    ScriptedDice dice{5, 4, 2, 1, 1};  // no critical hit: two wound rolls that fail
    apply_action(gs, Side::B, fleshborers(gs, 3), dice);
    EXPECT_EQ(dice.remaining(), 0u);
    EXPECT_FALSE(gs.pending && std::holds_alternative<decision::ChooseAutomaticWounds>(gs.pending->kind));
    // [LETHAL HITS] alone: the automatic wound is taken without a question (D-102).
    GameState lethal = gants_shoot({ability::LethalHits{}});
    ScriptedDice same{6, 4, 2, 1, 6};  // one automatic wound, one failed wound roll, the automatic wound's save
    apply_action(lethal, Side::B, fleshborers(lethal, 3), same);
    EXPECT_EQ(same.remaining(), 0u);
    EXPECT_FALSE(lethal.pending && std::holds_alternative<decision::ChooseAutomaticWounds>(lethal.pending->kind));
}

TEST(R24_23_LethalHits, PacedTheChoiceComesAfterTheHitRollsWindowAndRoundTrips) {
    GameState gs = gants_shoot({ability::LethalHits{}, ability::DevastatingWounds{}});
    ScriptedDice dice{6, 4, 2, 5};
    apply_action_paced(gs, Side::B, fleshborers(gs, 3), dice);
    roll_until(gs, dice, [](const GameState&) { return false; });
    ASSERT_TRUE(gs.pending && std::holds_alternative<decision::ChooseAutomaticWounds>(gs.pending->kind));
    EXPECT_FALSE(Json(gs).at("flow").at("attack").at("rolling").contains("lethal_chosen"));
    apply_action_paced(gs, Side::B, action::ChooseAutomaticWounds{gs.units[kGants].id, 0}, dice);
    ASSERT_TRUE(rolling(gs, RollKind::Wound));
    EXPECT_EQ(roll_dice_info(gs)->dice, 2);  // both hits roll to wound
    EXPECT_TRUE(Json(gs).at("flow").at("attack").at("rolling").at("lethal_chosen").get<bool>());
    EXPECT_EQ(round_trip(gs), gs);
    const Json d = Json(*gs.pending);
    EXPECT_EQ(d.get<PendingDecision>(), *gs.pending);
    const PendingDecision choice{Side::B, decision::ChooseAutomaticWounds{gs.units[kGants].id}};
    EXPECT_EQ(Json(choice).get<PendingDecision>(), choice);
    const GameAction answer = action::ChooseAutomaticWounds{gs.units[kGants].id, 1};
    EXPECT_EQ(Json(answer).get<GameAction>(), answer);
}

TEST(R24_23_LethalHits, TheBatchResolvedAsOneFunctionAsksTheChooser) {
    GameState fresh = gants_shoot({ability::LethalHits{}, ability::DevastatingWounds{}});
    std::vector<WeaponSelection> selections;
    for (std::size_t i = 0; i < 2; ++i) {
        selections.push_back(select_weapon_target(fresh, fresh.units[kGants].models[i].id, kFleshborer, 0,
                                                  fresh.units[kMarines].id));
    }
    const auto batches =
        gather_attack_batches(fresh, selections, shooting_context(fresh, fresh.units[kGants], ShootingType::Normal));
    const ModelChooser first = [](const Unit&, std::span<const ModelId> options) { return options.front(); };
    Unit target = fresh.units[kMarines];
    ScriptedDice dice{6, 6};
    EXPECT_THROW((void)resolve_attack_batch(dice, target, batches.at(0), {}, first), std::logic_error);
    Unit again = fresh.units[kMarines];
    ScriptedDice same{6, 6, 3, 1};  // both critical; one automatic; one wound roll (3: fails); one save (1: fails)
    const AutomaticWoundChooser one = [](const HitRolls& h) {
        EXPECT_EQ(h.critical_hits(), 2);
        return 1;
    };
    const BatchResult r = resolve_attack_batch(same, again, batches.at(0), {}, first, {}, one);
    EXPECT_EQ(same.remaining(), 0u);
    EXPECT_EQ(r.wounds.automatic, 1);
    EXPECT_EQ(r.save_rolls.size(), 1u);
}

// ==== the refusals left, and serialization ====

TEST(D104_Refusals, OnlyUnknownAbilitiesAndMalformedTorrentProfilesAreRefused) {
    WeaponProfile p = wh40k::test::load_v1_scenario().units[kGants].models[0].weapons[kFleshborer].profiles[0];
    p.abilities = {ability::LethalHits{}, ability::DevastatingWounds{}, ability::SustainedHits{0, {}, kD3}};
    p.attacks = kD3;
    p.kind = WeaponKind::Melee;
    EXPECT_FALSE(unimplemented_ability_problem(p).has_value());
    p.abilities.push_back(parse_weapon_ability("Conversion"));  // a datasheet's own ability (D-071)
    const auto unknown = unimplemented_ability_problem(p);
    ASSERT_TRUE(unknown.has_value());
    EXPECT_EQ(unknown->rfind("D-071: ", 0), 0u);
    p.abilities = {ability::Torrent{}, ability::Precision{}};
    EXPECT_EQ(unimplemented_ability_problem(p)->rfind("24.37: ", 0), 0u);
}

TEST(D104_Serialization, NewFieldsAreOmittedWhenUnset) {
    WeaponSelection sel;
    EXPECT_FALSE(Json(sel).contains("rolled_attacks"));
    sel.rolled_attacks = 4;
    EXPECT_EQ(Json(sel).at("rolled_attacks").get<int>(), 4);
    EXPECT_EQ(Json(sel).get<WeaponSelection>(), sel);
    RandomAttackDice r{0, ModelId{3}, kD6Plus3, 1};
    EXPECT_FALSE(Json(r).contains("rapid_fire"));
    r.rapid_fire = kD3;
    EXPECT_EQ(Json(r).get<RandomAttackDice>(), r);
    AttackDiceRoll roll{0, ModelId{3}, DiceExpr::fixed(2), CharacteristicRoll{{}, 2}, 0};
    EXPECT_FALSE(Json(roll).contains("rapid_fire"));
    roll.rapid_fire = CharacteristicRoll{{5}, 3};
    EXPECT_EQ(Json(roll).get<AttackDiceRoll>(), roll);
    EXPECT_EQ(roll.total(), 5);
    HitRolls hits;
    EXPECT_FALSE(Json(hits).contains("sustained_rolls"));
    hits.sustained_rolls = {CharacteristicRoll{{4}, 2}};
    hits.sustained_hits = 2;
    EXPECT_EQ(Json(hits).get<HitRolls>(), hits);
    BatchRolls b;
    EXPECT_FALSE(Json(b).contains("lethal_chosen"));
    b.lethal_chosen = true;
    EXPECT_EQ(Json(b).get<BatchRolls>(), b);
    FightInProgress f;
    EXPECT_FALSE(Json(f).contains("random_attacks"));
    f.random_attacks = {MeleeRandomAttacks{MeleeWeaponChoice{ModelId{2}, 1, 0}, DiceExpr{1, 6, 2}, std::nullopt}};
    EXPECT_FALSE(Json(f).at("random_attacks").at(0).contains("roll"));
    EXPECT_EQ(Json(f).get<FightInProgress>(), f);
    f.random_attacks[0].roll = CharacteristicRoll{{4}, 6};
    EXPECT_EQ(Json(f).get<FightInProgress>(), f);
    for (const RollKind k : {RollKind::SustainedHits, RollKind::MeleeAttacks}) {
        EXPECT_EQ(roll_kind_from_name(roll_kind_name(k)), k);
        const GameAction a = action::RollDice{k, UnitId{1}};
        EXPECT_EQ(Json(a).get<GameAction>(), a);
    }
    const GameAction select = action::SelectRandomAttackWeapons{UnitId{1}, {MeleeWeaponChoice{ModelId{2}, 1, 0}}};
    EXPECT_EQ(Json(select).get<GameAction>(), select);
    EXPECT_EQ(action_rule(select), "04.01");
    const GameEvent sustained = event::SustainedHitsRolled{1, kD3, {CharacteristicRoll{{6}, 3}}, 3};
    EXPECT_EQ(Json(sustained).get<GameEvent>(), sustained);
    EXPECT_EQ(event_rule(sustained), "24.36");
}

// ==== the milestone's replay ====

namespace {

const std::filesystem::path kM102Replay = std::filesystem::path(WH40K_REPLAY_DIR) / "m102_weapon_leftovers.json";
constexpr std::uint64_t kM102Seed = 167;  // picked by D104_Replay.DISABLED_SearchM102Seed
constexpr std::size_t kClaws = 1;       // the Termagants' Chitinous claws and teeth

// The V1 scenario with stand-in abilities, as no datasheet in data/units/ has them: every Bolt Rifle (Saturation) has
// [RAPID FIRE D3] (for its [RAPID FIRE 1]) and [SUSTAINED HITS D3], every Knives and Fists an A of D3, and every
// Chitinous claws and teeth [LETHAL HITS] and [DEVASTATING WOUNDS]. The Termagants stand 9.9" from the Intercessors (as
// after_successful_charge places them): within the Bolt Rifles' half range.
GameState m102_replay_state() {
    GameState gs = wh40k::test::load_v1_scenario();
    for (Model& m : gs.units[kMarines].models) {
        WeaponProfile& p = m.weapons[kBoltRifle].profiles[kSaturation];
        for (WeaponAbility& a : p.abilities) {
            if (std::holds_alternative<ability::RapidFire>(a)) a = ability::RapidFire{0, kD3};
        }
        p.abilities.push_back(ability::SustainedHits{0, {}, kD3});
        m.weapons[kKnives].profiles[0].attacks = kD3;
    }
    for (Model& m : gs.units[kGants].models) {
        m.weapons[kClaws].profiles[0].abilities.push_back(ability::LethalHits{});
        m.weapons[kClaws].profiles[0].abilities.push_back(ability::DevastatingWounds{});
    }
    const float gap = mm_to_inches(*unit_distance(gs.units[kMarines], gs.units[kGants]));
    for (Model& m : gs.units[kGants].models) m.position.y -= in(gap - 9.9f);
    return gs;
}

struct M102Shown {
    int rapid_fire_rolls = 0;   // 24.30: random X rolled in a RandomAttacks roll
    int sustained_rolls = 0;    // 24.36: SustainedHitsRolled
    int melee_rolls = 0;        // 04.02: MeleeAttacksRolled
    int lethal_choices = 0;     // 24.23: AutomaticWoundsChosen
    bool charged = false;       // 11.04: the Intercessors made their charge move
};

M102Shown m102_shown(const std::vector<GameEvent>& events) {
    M102Shown s;
    for (const GameEvent& e : events) {
        if (const auto* a = std::get_if<event::AttackDiceRolled>(&e)) {
            for (const AttackDiceRoll& r : a->rolls) s.rapid_fire_rolls += r.rapid_fire ? 1 : 0;
        }
        s.sustained_rolls += std::holds_alternative<event::SustainedHitsRolled>(e) ? 1 : 0;
        s.melee_rolls += std::holds_alternative<event::MeleeAttacksRolled>(e) ? 1 : 0;
        s.lethal_choices += std::holds_alternative<event::AutomaticWoundsChosen>(e) ? 1 : 0;
        if (const auto* c = std::get_if<event::ChargeResolved>(&e)) s.charged = s.charged || c->charge_move_made;
    }
    return s;
}

// The milestone's replay, played through a paced match. Round 1, Side A: the Intercessors remain stationary and fire
// their Saturation Bolt Rifles at the Termagants (a D3 per rifle for [RAPID FIRE D3], a D3 per critical hit for
// [SUSTAINED HITS D3]); Side B removes the rear Termagants first. They charge (a roll of 9 or more moves every model
// 8.9" north), select their Knives and Fists and roll its D3 attacks before selecting targets, then fight; the
// Termagants fight back with [LETHAL HITS] and [DEVASTATING WOUNDS] claws, and Side B takes the middle answer of 24.23's
// choice. Every roll made, every window declined, the other casualties in unit order. Stops at Side B's MoveUnits.
Replay m102_replay(std::uint64_t seed, bool& ok, std::string& problem) {
    ok = false;
    Replay r;
    r.format = kReplayFormatOwnTurnStratagems;
    r.description =
        "M102 (D-104): the weapon leftovers, with stand-in abilities on the V1 weapons (no datasheet in data/units/ has "
        "them): [RAPID FIRE D3] and [SUSTAINED HITS D3] on the Bolt Rifles' Saturation profile, an A of D3 on the "
        "Knives and Fists, [LETHAL HITS] and [DEVASTATING WOUNDS] on the Termagants' claws. Round 1, Side A: the "
        "Intercessors fire their Bolt Rifles at the Termagants 9.9\" away, within half range: the RandomAttacks roll is "
        "a D3 per rifle (24.30), and once the hit rolls stand a D3 per critical hit is rolled for its additional hits "
        "(24.36). They charge, select their Knives and Fists and roll their D3 attacks before selecting targets (04.02), "
        "and fight; the Termagants fight back, and Side B chooses how many critical hits wound automatically (24.23). "
        "Every roll a step of its own, every window declined. Stops at Side B's Movement phase.";
    GameState init = m102_replay_state();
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
    auto answer = [&](const GameState& gs) -> GameAction {
        if (window_pending(gs)) return action::DeclineStratagems{};
        if (roll_pending(gs)) {
            const auto& d = std::get<decision::RollDice>(gs.pending->kind);
            return action::RollDice{d.roll, d.unit};
        }
        if (std::holds_alternative<decision::ChooseAutomaticWounds>(gs.pending->kind)) {
            const std::vector<GameAction> legal = legal_actions(gs, gs.pending->side);
            return legal[legal.size() / 2];  // the middle answer
        }
        if (const auto* d = std::get_if<decision::DeclareMeleeAttacks>(&gs.pending->kind)) {
            const std::vector<GameAction> legal = legal_actions(gs, gs.pending->side);
            if (const auto* s = offered_selection(legal)) return *s;
            return first_melee_options(gs, d->unit);
        }
        if (const auto* c = std::get_if<decision::OrderCasualties>(&gs.pending->kind);
            c != nullptr && gs.flow.stage == Stage::Shoot) {
            // The Termagants lose their rear models first (the furthest north), keeping the front rank's gap.
            std::vector<ModelId> order;
            std::vector<Model> models = gs.find_unit(c->target)->models;
            std::stable_sort(models.begin(), models.end(),
                             [](const Model& a, const Model& b) { return a.position.y > b.position.y; });
            for (const Model& m : models) order.push_back(m.id);
            return action::OrderCasualties{c->target, order};
        }
        return wh40k::test::neutral_action(gs);
    };
    auto play_until = [&](auto done) {
        for (int i = 0; i < 600 && !failed && match.state().pending && !done(match.state()); ++i) act(answer(match.state()));
    };
    const auto pending_is = [](PendingDecision d) {
        return [d](const GameState& gs) { return gs.pending == d; };
    };
    // Side A: the Bolt Rifles.
    play_until(pending_is(PendingDecision{Side::A, decision::Shoot{}}));
    if (failed || match.state().pending != PendingDecision{Side::A, decision::Shoot{}}) return r;
    act(saturation(match.state(), match.state().units[kMarines].models.size()));
    // The charge.
    play_until(pending_is(PendingDecision{Side::A, decision::Charge{}}));
    if (failed || match.state().pending != PendingDecision{Side::A, decision::Charge{}}) return r;
    if (match.state().units[kGants].models.empty()) return r;
    act(action::DeclareCharge{match.state().units[kMarines].id});
    play_until([](const GameState& gs) {
        return gs.pending && std::holds_alternative<decision::SelectChargeTargets>(gs.pending->kind);
    });
    if (failed || !match.state().pending ||
        !std::holds_alternative<decision::SelectChargeTargets>(match.state().pending->kind)) {
        return r;
    }
    const UnitId marines = match.state().units[kMarines].id;
    const Unit* charger = match.state().find_unit(marines);
    if (charger == nullptr || !charger->phase_flags.charge_roll || *charger->phase_flags.charge_roll < 9) {
        act(action::SkipChargeMove{marines});
        return r;
    }
    act(action::StartChargeMove{marines, {match.state().units[kGants].id}});
    {
        const std::vector<Model> models = match.state().units[kMarines].models;
        for (const Model& m : models) {
            act(action::ProposeModelMove{m.id, {Position{m.position.x, m.position.y + in(8.9f), 0.0f}}});
        }
    }
    act(action::CommitUnitMove{});
    // The Fight phase, to Side B's Movement phase.
    play_until(pending_is(PendingDecision{Side::B, decision::MoveUnits{}}));
    r.steps = match.steps();
    r.expect = replay_expectation(match.state());
    if (failed || match.state().pending != PendingDecision{Side::B, decision::MoveUnits{}}) return r;
    const M102Shown shown = m102_shown(match.events());
    ok = shown.rapid_fire_rolls > 0 && shown.sustained_rolls > 0 && shown.charged && shown.melee_rolls > 0 &&
         shown.lethal_choices > 0;
    return r;
}

}  // namespace

TEST(D104_Replay, TheReplayShowsTheRandomXTheMeleeRandomAAndTheChoice) {
    const Replay saved = load_replay(kM102Replay);
    EXPECT_EQ(saved.format, kReplayFormatOwnTurnStratagems);
    const ReplayResult run = run_replay(saved, wh40k::test::repo_root());
    ASSERT_TRUE(run.ok()) << "step " << *run.failed_step << ": " << run.reasons.front();
    EXPECT_EQ(replay_expectation(run.final_state), saved.expect);
    const M102Shown shown = m102_shown(run.events);
    EXPECT_GT(shown.rapid_fire_rolls, 0);
    EXPECT_GT(shown.sustained_rolls, 0);
    EXPECT_TRUE(shown.charged);
    EXPECT_GT(shown.melee_rolls, 0);
    EXPECT_GT(shown.lethal_choices, 0);
    const auto step_count = [&saved](auto pred) { return std::count_if(saved.steps.begin(), saved.steps.end(), pred); };
    EXPECT_EQ(step_count([](const ReplayStep& s) { return std::holds_alternative<action::SelectRandomAttackWeapons>(s.action); }),
              1);
    EXPECT_GE(step_count([](const ReplayStep& s) { return std::holds_alternative<action::ChooseAutomaticWounds>(s.action); }),
              1);
    EXPECT_GE(step_count([](const ReplayStep& s) {
                  const auto* roll = std::get_if<action::RollDice>(&s.action);
                  return roll != nullptr && roll->roll == RollKind::SustainedHits;
              }),
              1);
    // The file is what the builder plays now.
    bool ok = false;
    std::string problem;
    const Replay again = m102_replay(kM102Seed, ok, problem);
    EXPECT_TRUE(problem.empty()) << problem;
    EXPECT_TRUE(ok);
    EXPECT_EQ(Json(again).dump(2), Json(saved).dump(2));
}

TEST(D104_Replay, DISABLED_SearchM102Seed) {
    for (std::uint64_t seed = 1; seed <= 1000; ++seed) {
        bool ok = false;
        std::string problem;
        (void)m102_replay(seed, ok, problem);
        if (!problem.empty()) std::printf("seed %llu: %s\n", static_cast<unsigned long long>(seed), problem.c_str());
        if (ok) {
            std::printf("M102 seed %llu\n", static_cast<unsigned long long>(seed));
            return;
        }
    }
    ADD_FAILURE() << "no seed in 1..1000";
}

// Writes tests/replays/m102_weapon_leftovers.json. Run on purpose only:
//   wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D104_Replay.DISABLED_RegenerateM102Replay
TEST(D104_Replay, DISABLED_RegenerateM102Replay) {
    bool ok = false;
    std::string problem;
    const Replay r = m102_replay(kM102Seed, ok, problem);
    ASSERT_TRUE(problem.empty()) << problem;
    ASSERT_TRUE(ok);
    const ReplayResult run = run_replay(r, wh40k::test::repo_root());
    ASSERT_TRUE(run.ok()) << "step " << *run.failed_step << ": " << run.reasons.front();
    save_replay(r, kM102Replay);
}
