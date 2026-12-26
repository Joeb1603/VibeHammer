// M187 (D-213): Necrons datasheet abilities, part 2: Carrier Wave (Aura), Advanced Quantum Shielding, Implacable
// Resilience, Rites of Reanimation, Nightmare Shroud (Aura), Harbinger of Despair, Timesplinter Mantle, Chronometron,
// Harbinger of Destruction, Implacable Eradication, Inescapable Death and Multi-threat Eliminator.

#include "support/m187_fixtures.hpp"

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "core/engine/engine.hpp"
#include "core/engine/internal.hpp"
#include "core/engine/movement.hpp"
#include "core/rules/attacks.hpp"
#include "core/rules/characteristics.hpp"
#include "core/rules/core_abilities.hpp"
#include "core/rules/leadership.hpp"
#include "core/rules/record_effects.hpp"
#include "core/rules/record_stratagems.hpp"
#include "core/state/mission.hpp"
#include "core/state/stratagems.hpp"

namespace {

using namespace m187;
using wh40k::test::attack_profile;
using wh40k::test::events_of;
using wh40k::test::in;
using wh40k::test::model_of;
using wh40k::test::row_at;
using wh40k::test::row_below;

const AttackContext kShooting{AttackType::Shooting};
const AttackContext kFighting{AttackType::Fighting};

int oc(const GameState& gs, const Unit& u) { return model_objective_control(gs, u, u.models.front()).value; }

// The scenario of `a` and `b` with side `first` taking the first turn.
GameState battle_first(const std::vector<Json>& a, const std::vector<Json>& b, Side first) {
    Json scenario = battle_json(a, b);
    scenario["first_turn"] = first == Side::A ? "A" : "B";
    return build(scenario);
}

// The shots of every model of `shooter` with its weapon `weapon` at `target`.
action::Shoot shots(const GameState& gs, UnitId shooter, const std::string& weapon, UnitId target,
                    ShootingType type = ShootingType::Normal) {
    action::Shoot a{shooter, type, {}};
    for (const Model& m : gs.find_unit(shooter)->models) {
        for (std::size_t i = 0; i < m.weapons.size(); ++i) {
            if (m.weapons[i].name == weapon) a.shots.push_back(ShotDeclaration{m.id, i, 0, target});
        }
    }
    return a;
}

// Whether `side` is offered stratagem `st` (for `unit`, if given) now.
std::vector<action::UseStratagem> stratagem_offers(const GameState& gs, Side side, Stratagem st,
                                                   std::optional<UnitId> unit = std::nullopt) {
    std::vector<action::UseStratagem> out;
    if (!deciding<decision::UseStratagems>(gs, side)) return out;
    for (const GameAction& a : legal_actions(gs, side)) {
        const auto* u = std::get_if<action::UseStratagem>(&a);
        if (u != nullptr && u->stratagem == st && (!unit || u->unit == *unit)) out.push_back(*u);
    }
    return out;
}

// The rules trigger `t` makes for `record` now, by effect.
std::vector<std::uint32_t> triggered_effects(const GameState& gs, const detail::Trigger& t, std::uint32_t record) {
    std::vector<std::uint32_t> out;
    for (const TriggeredRule& r : detail::triggered_rules(gs, t)) {
        if (r.record == record) out.push_back(r.effect);
    }
    return out;
}

}  // namespace

// ==== Carrier Wave (Aura): the Catacomb Command Barge ====

TEST(AR_CarrierWave, FriendlyNecronsUnitsWithin6InchesHavePlusOneOC) {
    GameState gs = battle({necron("Catacomb Command Barge", 20), necron("Immortals", 40)});
    Unit& barge = unit_with(gs, Side::A, "Catacomb Command Barge");
    Unit& imm = unit_with(gs, Side::A, "Immortal");
    Unit& gants = unit_with(gs, Side::B, "Termagants");
    row_at(barge, 20, 20);
    row_below(imm, barge.models.front(), 3.0f);
    row_at(gants, 26, 20.5f, +1);  // within 6" of the Barge too
    ASSERT_LE(gap_in(gs, barge.id, gants.id), 6.0f);
    EXPECT_EQ(oc(gs, imm), 2 + 1);
    EXPECT_EQ(oc(gs, barge), 3 + 1);  // 22.01: always within range of its own aura
    EXPECT_EQ(oc(gs, gants), 2);      // a friendly NECRONS unit only
    row_below(imm, barge.models.front(), 7.0f);
    EXPECT_EQ(oc(gs, imm), 2);
}

// ==== Advanced Quantum Shielding: the Catacomb Command Barge ====

TEST(AR_AdvancedQuantumShielding, MinusOneToWoundTheBargeOnlyWhenSIsGreaterThanT) {
    GameState gs = battle({necron("Catacomb Command Barge", 20), necron("Immortals", 40)}, {carnifex()});
    const Unit& barge = unit_with(gs, Side::A, "Catacomb Command Barge");
    const Unit& imm = unit_with(gs, Side::A, "Immortal");
    const Model& fex = unit_with(gs, Side::B, "Carnifex").models.front();
    // Scything talons S9 against T8; the claws and teeth S6.
    EXPECT_EQ(attack_profile(gs, fex, "Carnifex scything talons", barge, kFighting).wound_modifier, -1);
    EXPECT_EQ(attack_profile(gs, fex, "Chitinous claws and teeth", barge, kFighting).wound_modifier, 0);
    // Another unit's T is not the Barge's.
    EXPECT_EQ(attack_profile(gs, fex, "Carnifex scything talons", imm, kFighting).wound_modifier, 0);
}

// ==== Implacable Resilience: the Overlord ====

TEST(AR_ImplacableResilience, AttacksAllocatedToTheOverlordHaveMinusOneDamageNotToItsBodyguard) {
    GameState gs = battle({necron("Immortals", 20), leading("Overlord", 0)});
    Unit& u = unit_with(gs, Side::A, "Overlord");
    ASSERT_EQ(u.attached.size(), 1u);
    const Model& lord = model_of(u, "Overlord");
    const Model& imm = model_of(u, "Immortal");
    EXPECT_EQ(record_allocated_damage(gs, u, lord.id, 3), 2);
    EXPECT_EQ(record_allocated_damage(gs, u, lord.id, 1), 1);  // 02.02.01: never below 1
    EXPECT_EQ(record_allocated_damage(gs, u, imm.id, 3), 3);
    EXPECT_TRUE(static_cast<bool>(record_damage_adjust(gs)));
}

// ==== Rites of Reanimation: the Technomancer ====

TEST(AR_RitesOfReanimation, ModelsInTheUnitItLeadsHaveFeelNoPain5Plus) {
    GameState led = battle({necron("Immortals", 20), leading("Technomancer", 0)});
    Unit& u = unit_with(led, Side::A, "Technomancer");
    ASSERT_EQ(u.attached.size(), 1u);
    EXPECT_EQ(model_feel_no_pain(led, u, model_of(u, "Immortal")), std::optional<int>(5));
    EXPECT_EQ(model_feel_no_pain(led, u, model_of(u, "Technomancer")), std::optional<int>(5));
    EXPECT_EQ(unit_feel_no_pain(led, u), std::optional<int>(5));
    // Not leading: neither the Technomancer nor the Immortals.
    GameState alone = battle({necron("Immortals", 20), necron("Technomancer", 40)});
    EXPECT_EQ(unit_feel_no_pain(alone, unit_with(alone, Side::A, "Technomancer")), std::nullopt);
    EXPECT_EQ(unit_feel_no_pain(alone, unit_with(alone, Side::A, "Immortal")), std::nullopt);
}

// ==== Nightmare Shroud (Aura): the Psychomancer ====

namespace {

// The Psychomancer at (20", 20"), the Termagants `gap` inches north of it with `lost` models removed, at the start of
// the Battle-shock step of `turn`'s Command phase: the units that take a test there.
struct Shroud {
    GameState gs;
    UnitId gants;
};
Shroud shroud(float gap, int lost, Side turn) {
    Shroud s{battle({necron("Psychomancer", 20)}), UnitId{0}};
    Unit& p = unit_with(s.gs, Side::A, "Psychomancer");
    Unit& g = unit_with(s.gs, Side::B, "Termagants");
    row_at(p, 20, 20);
    row_at(g, 20, 20.0f + mm_to_inches(p.models.front().base.diameter_mm / 2.0f + g.models.front().base.diameter_mm / 2.0f) + gap, +1);
    g.models.resize(g.models.size() - static_cast<std::size_t>(lost));
    s.gants = g.id;
    s.gs = at(s.gs, Stage::BattleShock, turn);
    detail::battle_shock_step(s.gs);
    return s;
}

}  // namespace

TEST(AR_NightmareShroud, AnEnemyUnitBelowStartingStrengthWithin6InchesTestsAtMinusOne) {
    Shroud s = shroud(5.0f, 1, Side::B);
    ASSERT_NEAR(gap_in(s.gs, unit_with(s.gs, Side::A, "Psychomancer").id, s.gants), 5.0f, 0.05f);
    EXPECT_EQ(s.gs.flow.battle_shock_tests, std::vector<UnitId>{s.gants});
    // The test: 4 + 4 - 1 = 7, less than the Termagants' Ld 8+.
    ScriptedDice dice{std::vector<int>{4, 4}};
    const BattleShockRoll r = make_battle_shock_roll(dice, s.gs, *s.gs.find_unit(s.gants));
    EXPECT_EQ(r.leadership.modifier, -1);
    EXPECT_FALSE(r.leadership.success);
    // Played: the Termagants' roll is Side B's, and it makes them battle-shocked.
    s.gs.pending = compute_decision(s.gs);
    drive(s.gs, [](const GameState& g) { return roll_pending(g); }, 10);
    roll(s.gs, {4, 4});
    EXPECT_TRUE(s.gs.find_unit(s.gants)->battle_shocked);
}

TEST(AR_NightmareShroud, NoTestAtStartingStrengthBeyond6InchesOrInItsOwnCommandPhase) {
    EXPECT_TRUE(shroud(5.0f, 0, Side::B).gs.flow.battle_shock_tests.empty());  // at Starting Strength
    EXPECT_TRUE(shroud(7.0f, 1, Side::B).gs.flow.battle_shock_tests.empty());  // more than 6" away
    EXPECT_TRUE(shroud(5.0f, 1, Side::A).gs.flow.battle_shock_tests.empty());  // not the enemy's Battle-shock step
    // The Termagants at Half-strength test anyway (08.03), and the aura still subtracts 1 (D-165, T8).
    Shroud half = shroud(5.0f, 5, Side::B);
    ASSERT_EQ(half.gs.flow.battle_shock_tests, std::vector<UnitId>{half.gants});
    ScriptedDice dice{std::vector<int>{4, 4}};
    EXPECT_EQ(make_battle_shock_roll(dice, half.gs, *half.gs.find_unit(half.gants)).leadership.modifier, -1);
}

// ==== Harbinger of Despair: the Psychomancer ====

namespace {

// The Psychomancer at (20", 14"), the Termagants `gap` inches north of it; the game started (Side A first).
struct Despair {
    GameState gs;
    UnitId psychomancer;
    UnitId gants;
    std::uint32_t record = 0;
};
Despair despair(float gap) {
    Despair d{battle({necron("Psychomancer", 20)}), UnitId{0}, UnitId{0}, 0};
    Unit& p = unit_with(d.gs, Side::A, "Psychomancer");
    Unit& g = unit_with(d.gs, Side::B, "Termagants");
    row_at(p, 20, 14);
    row_at(g, 20, 14.0f + mm_to_inches(p.models.front().base.diameter_mm / 2.0f + g.models.front().base.diameter_mm / 2.0f) + gap, +1);
    d.psychomancer = p.id;
    d.gants = g.id;
    d.record = record_index(d.gs, "Harbinger of Despair");
    start_game_paced(d.gs);
    return d;
}

}  // namespace

TEST(AR_HarbingerOfDespair, AtTheStartOfYourCommandPhaseAnEnemyUnitWithin18TestsAtMinusOneOncePerTurn) {
    Despair d = despair(17.0f);
    drive(d.gs, [&d](const GameState& g) { return rule_offer(g, Side::A, d.record, 0).has_value(); });
    EXPECT_EQ(d.gs.flow.stage, Stage::StartOfCommandPhase);
    EXPECT_EQ(d.gs.flow.battle_round, 1);
    paced(d.gs, *rule_offer(d.gs, Side::A, d.record, 0));
    ASSERT_TRUE(deciding<decision::SelectRuleTargets>(d.gs, Side::A)) << describe(d.gs, *d.gs.pending);
    for (const GameAction& a : legal_actions(d.gs, Side::A)) {
        const auto* t = std::get_if<action::SelectRuleTargets>(&a);
        ASSERT_NE(t, nullptr);
        EXPECT_EQ(t->units, std::vector<UnitId>{d.gants});
    }
    paced(d.gs, action::SelectRuleTargets{{d.gants}});
    drive(d.gs, [](const GameState& g) { return roll_pending(g); }, 10);
    const auto& r = std::get<decision::RollDice>(d.gs.pending->kind);
    EXPECT_EQ(r.roll, RollKind::RuleTest);
    EXPECT_EQ(d.gs.pending->side, Side::B);
    roll(d.gs, {4, 4});  // 4 + 4 - 1 = 7: failed against Ld 8+
    EXPECT_TRUE(d.gs.find_unit(d.gants)->battle_shocked);
    // Once per turn: not offered at the start of this turn's Movement or Shooting phase.
    bool offered = false;
    drive(d.gs, [&d, &offered](const GameState& g) {
        offered = offered || rule_offer(g, Side::A, d.record, 0).has_value();
        return offered || deciding<decision::Shoot>(g, Side::A);
    });
    EXPECT_FALSE(offered);
}

TEST(AR_HarbingerOfDespair, AnEnemyUnitWithinItsRangePassesWithoutTheMinusOneAndNoneBeyond18) {
    // 4 + 5 - 1 = 8: passed.
    Despair pass = despair(10.0f);
    drive(pass.gs, [&pass](const GameState& g) { return rule_offer(g, Side::A, pass.record, 0).has_value(); });
    paced(pass.gs, *rule_offer(pass.gs, Side::A, pass.record, 0));
    paced(pass.gs, action::SelectRuleTargets{{pass.gants}});
    drive(pass.gs, [](const GameState& g) { return roll_pending(g); }, 10);
    roll(pass.gs, {4, 5});
    EXPECT_FALSE(pass.gs.find_unit(pass.gants)->battle_shocked);
    // More than 18" away: no unit to select (the engine offers the rule, its selection empty, D-199), so no test.
    Despair far = despair(19.0f);
    drive(far.gs, [&far](const GameState& g) { return rule_offer(g, Side::A, far.record, 0).has_value(); });
    paced(far.gs, *rule_offer(far.gs, Side::A, far.record, 0));
    EXPECT_FALSE(deciding<decision::SelectRuleTargets>(far.gs, Side::A)) << describe(far.gs, *far.gs.pending);
    EXPECT_FALSE(roll_pending(far.gs) && std::get<decision::RollDice>(far.gs.pending->kind).roll == RollKind::RuleTest);
    EXPECT_FALSE(far.gs.find_unit(far.gants)->battle_shocked);
}

// ==== Timesplinter Mantle: the Chronomancer ====

TEST(AR_TimesplinterMantle, TheUnitHasStealthAndMeleeAttacksAtItHaveMinusOneToHit) {
    GameState gs = battle({necron("Immortals", 20), leading("Chronomancer", 0)}, {carnifex(), termagants(20)});
    const Unit& u = unit_with(gs, Side::A, "Immortal");
    ASSERT_EQ(u.attached.size(), 1u);
    const Model& fex = unit_with(gs, Side::B, "Carnifex").models.front();
    const Model& gant = unit_with(gs, Side::B, "Termagants").models.front();
    EXPECT_TRUE(has_stealth(gs, u));
    EXPECT_EQ(attack_profile(gs, fex, "Carnifex scything talons", u, kFighting).hit_modifier, -1);
    EXPECT_EQ(attack_profile(gs, gant, "Fleshborer", u, kShooting).hit_modifier, 0);  // melee attacks only
    // Without the Chronomancer: neither.
    GameState plain = battle({necron("Immortals", 20)}, {carnifex(), termagants(20)});
    const Unit& v = unit_with(plain, Side::A, "Immortal");
    EXPECT_FALSE(has_stealth(plain, v));
    EXPECT_EQ(attack_profile(plain, unit_with(plain, Side::B, "Carnifex").models.front(), "Carnifex scything talons", v,
                             kFighting)
                  .hit_modifier,
              0);
}

// ==== Chronometron: the Chronomancer ====

namespace {

// The Immortals led by the Chronomancer at (20", 14"), the Termagants at (20", 30"): Side A's Shoot decision.
struct Chrono {
    GameState gs;
    UnitId unit;
    UnitId gants;
    std::uint32_t record = 0;
};
Chrono chrono() {
    Chrono c{battle({necron("Immortals", 20), leading("Chronomancer", 0)}), UnitId{0}, UnitId{0}, 0};
    Unit& u = unit_with(c.gs, Side::A, "Immortal");
    Unit& g = unit_with(c.gs, Side::B, "Termagants");
    row_at(u, 20, 14);
    row_at(g, 20, 30, +1);
    c.unit = u.id;
    c.gants = g.id;
    c.record = record_index(c.gs, "Chronometron");
    c.gs = at(c.gs, Stage::Shoot, Side::A);
    c.gs.pending = compute_decision(c.gs);
    return c;
}

}  // namespace

TEST(AR_Chronometron, AfterShootingTheUnitCanMakeANormalMoveOfUpTo5InchesAndCannotCharge) {
    Chrono c = chrono();
    ASSERT_TRUE(deciding<decision::Shoot>(c.gs, Side::A)) << describe(c.gs, *c.gs.pending);
    paced(c.gs, shots(c.gs, c.unit, "Gauss blaster", c.gants));
    drive(c.gs, [&c](const GameState& g) { return rule_offer(g, Side::A, c.record, 0).has_value(); });
    paced(c.gs, *rule_offer(c.gs, Side::A, c.record, 0));
    ASSERT_TRUE(c.gs.flow.move.has_value()) << describe(c.gs, *c.gs.pending);
    EXPECT_EQ(c.gs.flow.move->unit, c.unit);
    EXPECT_EQ(c.gs.flow.move->type, MoveType::Normal);
    EXPECT_EQ(c.gs.flow.move->rule_move_in, std::optional<int>(5));
    const Unit& u = *c.gs.find_unit(c.unit);
    EXPECT_NEAR(max_move_distance_mm(c.gs, u.models.front().id).value(), in(5.0f), 0.01f);
    // Until the end of the turn, the unit is not eligible to declare a charge.
    EXPECT_TRUE(record_ineligible(c.gs, u, true));
}

TEST(AR_Chronometron, NotOfferedWhileEngagedOrAfterShootingInTheOpponentsTurn) {
    Chrono c = chrono();
    detail::Trigger t;
    t.kind = RecordTrigger::HasShot;
    t.unit = c.unit;
    for (const Model& m : c.gs.find_unit(c.unit)->models) t.shooters.push_back(m.id);  // the unit made attacks
    EXPECT_EQ(triggered_effects(c.gs, t, c.record), std::vector<std::uint32_t>{0});
    // Engaged: a Termagant 1" from the unit.
    GameState engaged = c.gs;
    Unit& g = *engaged.find_unit(c.gants);
    row_below(g, engaged.find_unit(c.unit)->models.front(), -3.0f);
    EXPECT_TRUE(triggered_effects(engaged, t, c.record).empty());
    // In Side B's Shooting phase (Fire Overwatch's shooting is in the Movement phase; "your Shooting phase").
    EXPECT_TRUE(triggered_effects(at(c.gs, Stage::Shoot, Side::B), t, c.record).empty());
}

// ==== Harbinger of Destruction: the Plasmancer ====

TEST(AR_HarbingerOfDestruction, WhileLeadingRangedHitRollsOf5PlusAreCriticalHits) {
    GameState gs = battle({necron("Immortals", 20), leading("Plasmancer", 0)});
    Unit& u = unit_with(gs, Side::A, "Immortal");
    const Unit& gants = unit_with(gs, Side::B, "Termagants");
    const AttackProfile gauss = attack_profile(gs, model_of(u, "Immortal"), "Gauss blaster", gants, kShooting);
    EXPECT_EQ(gauss.critical_hit_on_success, 5);
    EXPECT_EQ(gauss.critical_hit_on, 6);  // a successful hit roll only
    EXPECT_EQ(attack_profile(gs, model_of(u, "Plasmancer"), "Plasmic lance", gants, kShooting).critical_hit_on_success, 5);
    EXPECT_EQ(attack_profile(gs, model_of(u, "Immortal"), "Close combat weapon", gants, kFighting).critical_hit_on_success,
              6);  // ranged attacks only
    // Not leading.
    GameState alone = battle({necron("Plasmancer", 20)});
    EXPECT_EQ(attack_profile(alone, unit_with(alone, Side::A, "Plasmancer").models.front(), "Plasmic lance",
                             unit_with(alone, Side::B, "Termagants"), kShooting)
                  .critical_hit_on_success,
              6);
}

// ==== Implacable Eradication: Immortals ====

TEST(AR_ImplacableEradication, WoundRollsOf1ReRolledOrAnyAgainstAUnitWithinRangeOfAnObjective) {
    GameState gs = battle({necron("Immortals", 20)});
    const std::uint32_t rec = record_index(gs, "Implacable Eradication");
    const Unit& imm = unit_with(gs, Side::A, "Immortal");
    const Unit& gants = unit_with(gs, Side::B, "Termagants");
    const auto rules = [&] {
        return attack_profile(gs, imm.models.front(), "Gauss blaster", *gs.find_unit(gants.id), kShooting).roll_rules;
    };
    EXPECT_EQ(rules(), (std::vector<RuleBlockRef>{RuleBlockRef{rec, 0, 0}}));  // the 1s, mandatory
    // An objective marker under the Termagants: any wound roll, optional instead.
    Mission mission;
    mission.objectives.push_back(ObjectiveArea{"Centre", gants.models.front().position, in(1.57f), {1, 1}, std::nullopt, std::nullopt});
    gs.mission = mission;
    gs.result_rule = ResultRule::Mission;
    EXPECT_EQ(rules(), (std::vector<RuleBlockRef>{RuleBlockRef{rec, 1, 0}}));
    EXPECT_TRUE(gs.army_rules->records[rec].effects[1].optional);
    EXPECT_FALSE(gs.army_rules->records[rec].effects[0].optional);
}

// ==== Inescapable Death: the Hexmark Destroyer ====

namespace {

// The Immortals at (20", 14") and the Hexmark Destroyer at (32", 14"), the Termagants at (20", 30"); Side B first, at
// the end of its Movement phase: Side A's Fire Overwatch window.
struct Overwatch {
    GameState gs;
    UnitId imm;
    UnitId hex;
    UnitId gants;
    std::uint32_t record = 0;
};
Overwatch overwatch() {
    Overwatch o{battle_first({necron("Immortals", 20), necron("Hexmark Destroyer", 40)}, {termagants()}, Side::B),
                UnitId{0}, UnitId{0}, UnitId{0}, 0};
    Unit& imm = unit_with(o.gs, Side::A, "Immortal");
    Unit& hex = unit_with(o.gs, Side::A, "Hexmark Destroyer");
    Unit& g = unit_with(o.gs, Side::B, "Termagants");
    row_at(imm, 20, 14);
    row_at(hex, 32, 14);
    row_at(g, 20, 30, +1);
    o.imm = imm.id;
    o.hex = hex.id;
    o.gants = g.id;
    o.record = record_index(o.gs, "Inescapable Death");
    start_game_paced(o.gs);
    drive(o.gs, [](const GameState& g2) {
        return g2.flow.stage == Stage::EndOfMovementPhase && !stratagem_offers(g2, Side::A, Stratagem::FireOverwatch).empty();
    });
    return o;
}

// The offer of Fire Overwatch for `unit` with Inescapable Death's cost change, if any.
std::optional<action::UseStratagem> free_overwatch(const GameState& gs, UnitId unit, std::uint32_t record) {
    for (const action::UseStratagem& u : stratagem_offers(gs, Side::A, Stratagem::FireOverwatch, unit)) {
        if (u.discount && u.discount->record == record) return u;
    }
    return std::nullopt;
}

}  // namespace

TEST(AR_InescapableDeath, FireOverwatchFor0CPAfterAnotherUnitsAndItsSnapShotsHitOn2Plus) {
    Overwatch o = overwatch();
    o.gs.command_points[side_index(Side::A)] = 3;
    // Fire Overwatch on the Immortals first (1CP).
    paced(o.gs, action::UseStratagem{Stratagem::FireOverwatch, o.imm, std::nullopt});
    EXPECT_EQ(o.gs.command_points[side_index(Side::A)], 2);
    drive(o.gs, [](const GameState& g) { return deciding<decision::SnapShoot>(g, Side::A); }, 40);
    paced(o.gs, shots(o.gs, o.imm, "Gauss blaster", o.gants, ShootingType::Snap));
    drive(o.gs, [](const GameState& g) {
        return !g.flow.reopen_window && deciding<decision::UseStratagems>(g, Side::A) && g.flow.window &&
               g.flow.window->timing == WindowTiming::EndOfPhase;
    }, 400);
    // Fire Overwatch again, on the Hexmark Destroyer: only with Inescapable Death (15.01's once per phase otherwise).
    const std::optional<action::UseStratagem> use = free_overwatch(o.gs, o.hex, o.record);
    ASSERT_TRUE(use.has_value());
    EXPECT_NE(refusal(o.gs, Side::A, action::UseStratagem{Stratagem::FireOverwatch, o.hex, std::nullopt}), "");
    paced(o.gs, *use);
    EXPECT_EQ(o.gs.command_points[side_index(Side::A)], 2);  // 0CP
    drive(o.gs, [](const GameState& g) { return deciding<decision::SnapShoot>(g, Side::A); }, 40);
    const Model& hm = o.gs.find_unit(o.hex)->models.front();
    AttackContext snap = kShooting;
    snap.snap_shooting = true;
    EXPECT_EQ(attack_profile(o.gs, hm, "Enmitic disintegrator pistols", *o.gs.find_unit(o.gants), snap).snap_hits_on,
              std::optional<int>(2));
    paced(o.gs, shots(o.gs, o.hex, "Enmitic disintegrator pistols", o.gants, ShootingType::Snap));
    drive(o.gs, [](const GameState& g) {
        return roll_pending(g) && std::get<decision::RollDice>(g.pending->kind).roll == RollKind::Hit;
    }, 40);
    // Six attacks: unmodified 2s hit (snap shooting's 6 otherwise), 1s miss.
    const std::vector<GameEvent> events = roll(o.gs, {2, 2, 2, 2, 1, 1});
    const auto hits = events_of<event::HitRollsMade>(events);
    ASSERT_EQ(hits.size(), 1u);
    EXPECT_EQ(hits.front().rolls.hits(), 4);
}

TEST(AR_InescapableDeath, OncePerTurnForTheArmyAndNotForAnotherUnit) {
    Overwatch o = overwatch();
    o.gs.command_points[side_index(Side::A)] = 3;
    // The Immortals have no such ability.
    EXPECT_FALSE(free_overwatch(o.gs, o.imm, o.record).has_value());
    ASSERT_TRUE(free_overwatch(o.gs, o.hex, o.record).has_value());
    // A use spent this turn (the army's): no 0CP Fire Overwatch for the Hexmark Destroyer.
    o.gs.rule_uses.push_back(RuleUse{o.record, 0, Side::A, std::nullopt, RuleLimit::OncePerTurn});
    EXPECT_FALSE(free_overwatch(o.gs, o.hex, o.record).has_value());
    EXPECT_FALSE(stratagem_offers(o.gs, Side::A, Stratagem::FireOverwatch, o.hex).empty());  // at its 1CP still
}

// ==== Multi-threat Eliminator: the Hexmark Destroyer ====

namespace {

// The Immortals at (20", 20"), the Hexmark Destroyer `gap` inches north of them, the Termagants at (18", 31"); Side B
// first: its Shoot decision in battle round 1.
struct Eliminator {
    GameState gs;
    UnitId imm;
    UnitId hex;
    UnitId gants;
    std::uint32_t record = 0;
};
Eliminator eliminator(float gap) {
    Eliminator e{battle_first({necron("Immortals", 20), necron("Hexmark Destroyer", 40)}, {termagants()}, Side::B),
                 UnitId{0}, UnitId{0}, UnitId{0}, 0};
    Unit& imm = unit_with(e.gs, Side::A, "Immortal");
    Unit& hex = unit_with(e.gs, Side::A, "Hexmark Destroyer");
    Unit& g = unit_with(e.gs, Side::B, "Termagants");
    row_at(imm, 20, 20);
    row_at(hex, 20, 20.0f + mm_to_inches(imm.models.front().base.diameter_mm / 2.0f + hex.models.front().base.diameter_mm / 2.0f) + gap);
    row_at(g, 18, 31, +1);
    e.imm = imm.id;
    e.hex = hex.id;
    e.gants = g.id;
    e.record = record_index(e.gs, "Multi-threat Eliminator");
    start_game_paced(e.gs);
    drive(e.gs, [](const GameState& g2) { return deciding<decision::Shoot>(g2, Side::B); });
    return e;
}

}  // namespace

TEST(AR_MultiThreatEliminator, TheHexmarkShootsTheEnemyUnitThatShotAtANecronsUnitWithin3Inches) {
    Eliminator e = eliminator(1.0f);
    paced(e.gs, shots(e.gs, e.gants, "Fleshborer", e.imm));
    drive(e.gs, [&e](const GameState& g) { return rule_offer(g, Side::A, e.record, 0).has_value(); });
    paced(e.gs, *rule_offer(e.gs, Side::A, e.record, 0));
    drive(e.gs, [](const GameState& g) { return deciding<decision::RuleShoot>(g, Side::A); }, 40);
    // The rule's "can": declining is listed first; only that enemy unit can be targeted.
    EXPECT_TRUE(std::holds_alternative<action::DeclineRuleShooting>(legal_actions(e.gs, Side::A).front()));
    const std::size_t before = e.gs.find_unit(e.gants)->models.size();
    paced(e.gs, shots(e.gs, e.hex, "Enmitic disintegrator pistols", e.gants));
    drive(e.gs, [](const GameState& g) {
        return roll_pending(g) && std::get<decision::RollDice>(g.pending->kind).roll == RollKind::Hit;
    }, 40);
    roll(e.gs, {6, 6, 6, 6, 6, 6});
    drive(e.gs, [](const GameState& g) {
        return roll_pending(g) && std::get<decision::RollDice>(g.pending->kind).roll == RollKind::Wound;
    }, 40);
    roll(e.gs, {6, 6, 6, 6, 6, 6});
    drive(e.gs, [](const GameState& g) { return deciding<decision::Shoot>(g, Side::B) || phase_of(g.flow.stage) != Phase::Shooting; });
    EXPECT_LT(e.gs.find_unit(e.gants)->models.size(), before);
    EXPECT_FALSE(e.gs.rule_uses.empty());  // once per turn
}

TEST(AR_MultiThreatEliminator, NotOfferedForANecronsUnitMoreThan3InchesAway) {
    Eliminator e = eliminator(4.0f);
    paced(e.gs, shots(e.gs, e.gants, "Fleshborer", e.imm));
    bool offered = false;
    drive(e.gs, [&e, &offered](const GameState& g) {
        offered = offered || rule_offer(g, Side::A, e.record, 0).has_value();
        return offered || deciding<decision::Shoot>(g, Side::B) || phase_of(g.flow.stage) != Phase::Shooting;
    });
    EXPECT_FALSE(offered);
}

TEST(AR_MultiThreatEliminator, OncePerTurnForTheArmy) {
    const RuleRecord r = parsed("multi_threat_eliminator");
    ASSERT_EQ(r.effects.size(), 1u);
    EXPECT_EQ(r.effects[0].limit, RuleLimit::OncePerTurn);
    EXPECT_TRUE(r.effects[0].limit_army);
    Eliminator e = eliminator(1.0f);
    e.gs.rule_uses.push_back(RuleUse{e.record, 0, Side::A, std::nullopt, RuleLimit::OncePerTurn});
    paced(e.gs, shots(e.gs, e.gants, "Fleshborer", e.imm));
    bool offered = false;
    drive(e.gs, [&e, &offered](const GameState& g) {
        offered = offered || rule_offer(g, Side::A, e.record, 0).has_value();
        return offered || deciding<decision::Shoot>(g, Side::B) || phase_of(g.flow.stage) != Phase::Shooting;
    });
    EXPECT_FALSE(offered);
}
