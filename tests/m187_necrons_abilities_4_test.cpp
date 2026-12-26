// M187 (D-213): Necrons datasheet abilities, part 4: Malevolent Arcing (Annihilation Barge), Overwhelming Obliteration
// (Doomsday Ark), Optimised for Slaughter (Lokhust Heavy Destroyers), the Damaged rows (Doomsday Ark 1-5, Canoptek
// Doomstalker / Night Scythe / Doom Scythe 1-4, Monolith 1-7, Obelisk 1-8), Sentinel Construct (Canoptek Doomstalker),
// Quantum Invader (Night Scythe), Voice of the Triarch and The Silent King (Aura), and the Silent King's wargear Deadly
// Demise (the core rule's definition, inert).

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <deque>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "core/rules/attacks.hpp"
#include "core/rules/characteristics.hpp"
#include "core/rules/shooting.hpp"
#include "core/state/reserves.hpp"
#include "support/m187_fixtures.hpp"

namespace {

using namespace m187;
using wh40k::test::attack_profile;
using wh40k::test::events_of;
using wh40k::test::in;
using wh40k::test::row_at;

const AttackContext kShooting{AttackType::Shooting};

Unit& unit_named(GameState& gs, Side side, const std::string& name) {
    for (Unit& u : gs.units) {
        if (u.side == side && u.name == name) return u;
    }
    throw std::logic_error("no unit " + name);
}

// The record named `name` attached to `unit` (several catalogues have a "Damaged: 1-4 wounds remaining").
std::uint32_t attached_named(const GameState& gs, const std::string& name, UnitId unit) {
    for (const RecordAttachment& a : gs.army_rules->attachments) {
        if (a.unit && *a.unit == unit &&
            (gs.army_rules->records.at(a.record).key.name == name || record_name(gs, a.record) == name)) {
            return a.record;
        }
    }
    throw std::logic_error("no " + name + " attached");
}

std::set<std::uint32_t> triggered_effects(const GameState& gs, const detail::Trigger& t, std::uint32_t record) {
    std::set<std::uint32_t> out;
    for (const TriggeredRule& r : detail::triggered_rules(gs, t)) {
        if (r.record == record) out.insert(r.effect);
    }
    return out;
}

detail::Trigger trigger_of(RecordTrigger kind, std::optional<UnitId> unit = std::nullopt) {
    detail::Trigger t;
    t.kind = kind;
    t.unit = unit;
    return t;
}

// A Shoot of `shooter` with every weapon named `weapon` at `target`.
action::Shoot fire(const GameState& gs, UnitId shooter, const std::string& weapon, UnitId target,
                   ShootingType type = ShootingType::Normal) {
    action::Shoot a{shooter, type, {}};
    for (const Model& m : gs.find_unit(shooter)->models) {
        for (std::size_t i = 0; i < m.weapons.size(); ++i) {
            if (m.weapons[i].name == weapon) a.shots.push_back(ShotDeclaration{m.id, i, 0, target});
        }
    }
    return a;
}

// Declines every window until a roll is pending (at most `guard` decisions); events gathered into `events`.
void to_next_roll(GameState& gs, std::vector<GameEvent>& events, int guard = 20) {
    for (int i = 0; i < guard && gs.pending && !roll_pending(gs); ++i) {
        ASSERT_TRUE(window_pending(gs)) << describe(gs, *gs.pending);
        const auto more = paced(gs, action::DeclineStratagems{});
        events.insert(events.end(), more.begin(), more.end());
    }
    ASSERT_TRUE(roll_pending(gs)) << (gs.pending ? describe(gs, *gs.pending) : std::string("no decision"));
}

RollKind pending_roll(const GameState& gs) { return roll_dice_info(gs).value().roll; }

std::vector<int> faces_of(int count, int face) { return std::vector<int>(static_cast<std::size_t>(count), face); }

bool has_rule(const std::vector<RuleBlockRef>& refs, std::uint32_t record) {
    return std::any_of(refs.begin(), refs.end(), [record](const RuleBlockRef& r) { return r.record == record; });
}

template <typename T>
bool holds(const std::vector<WeaponAbility>& abilities) {
    return std::any_of(abilities.begin(), abilities.end(), [](const WeaponAbility& a) { return std::holds_alternative<T>(a); });
}

int model_count(const GameState& gs, UnitId unit) { return static_cast<int>(gs.find_unit(unit)->models.size()); }

// ---- Malevolent Arcing ----

struct Arcing {
    GameState gs;
    UnitId barge;
    std::vector<UnitId> gants;  // the target, one within 3" of it, one more than 3" from it
    std::uint32_t record = 0;
};

Arcing arcing_battle() {
    Arcing a{battle({necron("Annihilation Barge", 20)}, {termagants(10), termagants(30), termagants(50)}), {}, {}, 0};
    a.barge = unit_named(a.gs, Side::A, "Annihilation Barge").id;
    for (const Unit& u : a.gs.units) {
        if (u.side == Side::B) a.gants.push_back(u.id);
    }
    row_at(*a.gs.find_unit(a.barge), 20, 10);
    row_at(*a.gs.find_unit(a.gants[0]), 10, 30, +1);  // two ranks: its far edge at about 32.4"
    row_at(*a.gs.find_unit(a.gants[1]), 10, 35, +1);  // about 2" from the target
    row_at(*a.gs.find_unit(a.gants[2]), 30, 38, +1);  // more than 3" from it
    a.record = record_index(a.gs, "Malevolent Arcing");
    return a;
}

// Through play: the Barge shoots its twin tesla destructor at the target, every hit roll a 1; then the rule's rolls are
// answered with `rule_faces` in order (each D6, then a struck unit's D3), every other decision neutral.
void shoot_arcing(Arcing& a, std::vector<int> rule_faces, const std::string& weapon = "Twin tesla destructor") {
    a.gs = at(a.gs, Stage::Shoot, Side::A);
    a.gs.pending = compute_decision(a.gs);
    ASSERT_TRUE(deciding<decision::Shoot>(a.gs, Side::A)) << describe(a.gs, *a.gs.pending);
    const action::Shoot volley = fire(a.gs, a.barge, weapon, a.gants[0]);
    ASSERT_EQ(volley.shots.size(), 1u);
    paced(a.gs, volley);
    std::deque<int> faces(rule_faces.begin(), rule_faces.end());
    for (int i = 0; i < 300 && a.gs.pending; ++i) {
        if (roll_pending(a.gs)) {
            const RollDiceInfo info = *roll_dice_info(a.gs);
            if (info.roll == RollKind::Hit) {
                roll(a.gs, faces_of(info.dice, 1));
                continue;
            }
            ASSERT_TRUE(info.roll == RollKind::RuleRoll || info.roll == RollKind::RuleMortalWounds)
                << roll_kind_name(info.roll);
            EXPECT_EQ(info.rule, "Malevolent Arcing");
            ASSERT_FALSE(faces.empty()) << "a roll more than scripted";
            roll(a.gs, {faces.front()});
            faces.pop_front();
            continue;
        }
        if (faces.empty() && !detail::triggered_rules_pending(a.gs) &&
            (a.gs.flow.stage != Stage::Shoot || deciding<decision::Shoot>(a.gs, Side::A))) {
            break;
        }
        paced(a.gs, neutral(a.gs));
    }
    EXPECT_TRUE(faces.empty());
}

// ---- Damaged ----

struct DamagedValues {
    int oc = 0;
    int hit = 0;
};

DamagedValues damaged_values(GameState gs, UnitId unit, const std::string& weapon, int wounds) {
    Unit& u = *gs.find_unit(unit);
    u.models.front().wounds_remaining = wounds;
    const Model& m = u.models.front();
    return {model_objective_control(gs, u, m).value,
            attack_profile(gs, m, weapon, unit_named(gs, Side::B, "Termagants"), kShooting).hit_modifier};
}

// The datasheet's model at full wounds, at `threshold` wounds remaining and at one more: -1 to its hits (and `oc_loss`
// less OC) at `threshold` and below only.
void expect_damaged(const std::string& datasheet, const std::string& weapon, int threshold, int oc_loss) {
    SCOPED_TRACE(datasheet);
    GameState gs = battle({necron(datasheet, 30)});
    const Unit& u = unit_named(gs, Side::A, datasheet);
    const int full = u.models.front().wounds_remaining;
    ASSERT_GT(full, threshold + 1);
    const std::string name = "Damaged: 1-" + std::to_string(threshold) + " wounds remaining";
    EXPECT_NO_THROW((void)attached_named(gs, name, u.id));
    const DamagedValues whole = damaged_values(gs, u.id, weapon, full);
    const DamagedValues above = damaged_values(gs, u.id, weapon, threshold + 1);
    const DamagedValues at_threshold = damaged_values(gs, u.id, weapon, threshold);
    const DamagedValues last = damaged_values(gs, u.id, weapon, 1);
    EXPECT_EQ(above.hit, whole.hit);
    EXPECT_EQ(above.oc, whole.oc);
    EXPECT_EQ(whole.hit - at_threshold.hit, 1);
    EXPECT_EQ(whole.hit - last.hit, 1);
    EXPECT_EQ(whole.oc - at_threshold.oc, oc_loss);
    EXPECT_EQ(whole.oc - last.oc, oc_loss);
}

// ---- The Silent King ----

struct Court {
    GameState gs;
    UnitId king;
    UnitId near;     // Necron Warriors within 6" of Szarekh
    UnitId menhir;   // Immortals within 6" of a Triarchal Menhir alone
    UnitId monster;  // a C'tan Shard (MONSTER) within 6" of Szarekh
    UnitId far;      // Necron Warriors far away
};

Court court() {
    Court c{battle({necron("The Silent King", 10), necron("Necron Warriors", 30), necron("Immortals", 40),
                    necron("C'tan Shard of the Nightbringer", 50), necron("Necron Warriors", 55)}),
            {}, {}, {}, {}, {}};
    c.king = unit_named(c.gs, Side::A, "The Silent King").id;
    std::vector<UnitId> warriors;
    for (const Unit& u : c.gs.units) {
        if (u.side == Side::A && u.name == "Necron Warriors") warriors.push_back(u.id);
    }
    c.near = warriors.at(0);
    c.far = warriors.at(1);
    c.menhir = unit_named(c.gs, Side::A, "Immortals").id;
    c.monster = unit_named(c.gs, Side::A, "C'tan Shard of the Nightbringer").id;
    // Szarekh (100 mm) first in the row, its edges at x 10"-13.9", y 8"-12"; the Menhirs at about 14.4"-16.4" and
    // 18.9"-20.8".
    row_at(*c.gs.find_unit(c.king), 10, 10);
    EXPECT_EQ(c.gs.find_unit(c.king)->models.front().type_name, "Szarekh");
    row_at(*c.gs.find_unit(c.near), 8, 16, +1);      // about 3.4" above Szarekh
    row_at(*c.gs.find_unit(c.menhir), 24, 10, +1);   // about 3" from the far Menhir, 10" from Szarekh
    row_at(*c.gs.find_unit(c.monster), 10, 3);       // about 3.8" below Szarekh
    row_at(*c.gs.find_unit(c.far), 40, 20, +1);
    return c;
}

float move_bonus_in(const GameState& gs, UnitId unit) {
    const Unit& u = *gs.find_unit(unit);
    const ModifiedDistance d = model_move(gs, u, u.models.front());
    return (d.value_mm - d.base_mm) / MM_PER_INCH;
}

int ld_shift(const GameState& gs, UnitId unit) {
    const Unit& u = *gs.find_unit(unit);
    const Modified m = model_leadership(gs, u, u.models.front());
    return m.value - m.base;
}

// The Silent King's choice `option` (0: Phaeron of the Stars, 1: Phaeron of the Blades, 2: Relentless March) in force.
void triarch(GameState& gs, UnitId king, std::uint32_t record, std::uint32_t option) {
    ActiveRuleEffect chosen;
    chosen.record = record;
    chosen.effect = 0;
    chosen.side = Side::A;
    chosen.unit = king;
    chosen.option = option;
    chosen.name = "triarch";
    gs.rule_effects.push_back(chosen);
}

}  // namespace

// ==== Malevolent Arcing ====

TEST(AR_MalevolentArcing, TheTargetAndEachEnemyUnitWithin3OfItAreStruckOnA5PlusThroughPlay) {
    Arcing a = arcing_battle();
    const int target = model_count(a.gs, a.gants[0]);
    const int near = model_count(a.gs, a.gants[1]);
    const int far = model_count(a.gs, a.gants[2]);
    // The target: a 5, then its D3 (a 3: 2 mortal wounds); the unit within 3": a 4, not struck; the unit more than 3"
    // away is not rolled for.
    shoot_arcing(a, {5, 3, 4});
    EXPECT_EQ(model_count(a.gs, a.gants[0]), target - 2);
    EXPECT_EQ(model_count(a.gs, a.gants[1]), near);
    EXPECT_EQ(model_count(a.gs, a.gants[2]), far);
}

TEST(AR_MalevolentArcing, AUnitNearTheTargetStruckOnA6SuffersD3MortalWounds) {
    Arcing a = arcing_battle();
    const int target = model_count(a.gs, a.gants[0]);
    const int near = model_count(a.gs, a.gants[1]);
    shoot_arcing(a, {2, 6, 5});  // the target: a 2; the unit within 3": a 6, then D3 = 3
    EXPECT_EQ(model_count(a.gs, a.gants[0]), target);
    EXPECT_EQ(model_count(a.gs, a.gants[1]), near - 3);
}

TEST(AR_MalevolentArcing, OnlyTheTwinTeslaDestructorsTargetInYourShootingPhase) {
    Arcing a = arcing_battle();
    GameState gs = at(a.gs, Stage::Shoot, Side::A);
    const ModelId m = gs.find_unit(a.barge)->models.front().id;
    detail::Trigger t = trigger_of(RecordTrigger::HasShot, a.barge);
    t.shooters = {m};
    t.aimed = {{m, a.gants[0]}};
    t.aimed_profiles = {"Twin tesla destructor"};
    EXPECT_EQ(triggered_effects(gs, t, a.record), std::set<std::uint32_t>{0});
    // The gauss cannon's target is not rolled for: no rule roll follows its attacks.
    Arcing c = arcing_battle();
    const int target = model_count(c.gs, c.gants[0]);
    shoot_arcing(c, {}, "Gauss cannon");
    EXPECT_EQ(model_count(c.gs, c.gants[0]), target);
    // Not in the opponent's Shooting phase.
    EXPECT_TRUE(triggered_effects(at(a.gs, Stage::Shoot, Side::B), t, a.record).empty());
}

// ==== Overwhelming Obliteration ====

TEST(AR_OverwhelmingObliteration, ItsDoomsdayCannonHasDevastatingWoundsAfterRemainingStationary) {
    GameState gs = battle({necron("Doomsday Ark", 20)});
    const UnitId ark = unit_named(gs, Side::A, "Doomsday Ark").id;
    const auto devastating = [ark](const GameState& g, const std::string& weapon) {
        const Model& m = g.find_unit(ark)->models.front();
        GameState copy = g;
        return holds<ability::DevastatingWounds>(
            attack_profile(copy, m, weapon, unit_named(copy, Side::B, "Termagants"), kShooting).attack_time_abilities);
    };
    gs = at(gs, Stage::MoveUnits, Side::A);
    gs.pending = compute_decision(gs);
    ASSERT_TRUE(deciding<decision::MoveUnits>(gs, Side::A)) << describe(gs, *gs.pending);
    EXPECT_FALSE(devastating(gs, "Doomsday cannon"));
    // Through play: the Ark Remains Stationary in its Movement phase.
    paced(gs, action::StartMove{ark, MoveType::RemainStationary, std::nullopt, {}});
    EXPECT_TRUE(gs.find_unit(ark)->turn_flags.remained_stationary);
    EXPECT_TRUE(devastating(gs, "Doomsday cannon"));
    EXPECT_FALSE(devastating(gs, "Gauss flayer array"));  // its doomsday cannon alone
    // Until the end of the turn: the next turn's flags are fresh.
    gs.find_unit(ark)->turn_flags = UnitTurnFlags{};
    EXPECT_FALSE(devastating(gs, "Doomsday cannon"));
}

// ==== Optimised for Slaughter ====

namespace {

Json heavy_destroyers(float x = 20.0f) {
    return wh40k::test::unit_json("necrons/lokhust_heavy_destroyers.json",
                                  {{"Destroyer w/ enmitic exterminator", 1, {"Enmitic exterminator", "Close combat weapon"}},
                                   {"Destroyer w/ gauss destructor", 1, {"Gauss destructor", "Close combat weapon"}}},
                                  x);
}

// Through play: the destroyers shoot `weapon` at `target` (22" away), every hit roll a 3, the wound rolls `wounds`;
// returns whether a re-roll of them is then pending (D-149: the roller's own RollDice{Reroll}).
bool wound_reroll_pending(const std::string& weapon, bool at_monster, std::vector<int> wounds) {
    GameState gs = battle({heavy_destroyers()}, {termagants(20), carnifex(45)});
    const UnitId d = unit_named(gs, Side::A, "Lokhust Heavy Destroyers").id;
    const UnitId target = unit_named(gs, Side::B, at_monster ? "Carnifexes" : "Termagants").id;
    row_at(*gs.find_unit(d), 20, 10);
    row_at(*gs.find_unit(target), 20, 32, +1);
    gs = at(gs, Stage::Shoot, Side::A);
    gs.pending = compute_decision(gs);
    EXPECT_TRUE(deciding<decision::Shoot>(gs, Side::A));
    paced(gs, fire(gs, d, weapon, target));
    std::vector<GameEvent> events;
    to_next_roll(gs, events);
    EXPECT_EQ(pending_roll(gs), RollKind::Hit);
    roll(gs, faces_of(roll_dice_info(gs)->dice, 3));
    to_next_roll(gs, events);
    EXPECT_EQ(pending_roll(gs), RollKind::Wound);
    EXPECT_EQ(static_cast<std::size_t>(roll_dice_info(gs)->dice), wounds.size());
    roll(gs, wounds);
    return roll_pending(gs) && pending_roll(gs) == RollKind::Reroll;
}

}  // namespace

TEST(AR_OptimisedForSlaughter, TheEnmiticExterminatorsWoundRollsOf1AreReRolledAgainstNonMonsterNonVehicleUnits) {
    EXPECT_TRUE(wound_reroll_pending("Enmitic exterminator", false, {1, 2, 2, 2, 2, 2}));
    EXPECT_FALSE(wound_reroll_pending("Enmitic exterminator", false, {2, 2, 2, 2, 2, 2}));  // no 1
    EXPECT_FALSE(wound_reroll_pending("Enmitic exterminator", true, {1, 2, 2, 2, 2, 2}));   // at a MONSTER
}

TEST(AR_OptimisedForSlaughter, TheGaussDestructorsWoundRollOf1IsReRolledAgainstMonstersAndVehicles) {
    EXPECT_TRUE(wound_reroll_pending("Gauss destructor", true, {1}));
    EXPECT_FALSE(wound_reroll_pending("Gauss destructor", false, {1}));  // at INFANTRY
}

TEST(AR_OptimisedForSlaughter, EachWeaponsAttacksCarryOnlyItsOwnReRoll) {
    GameState gs = battle({heavy_destroyers()}, {termagants(20), carnifex(45)});
    Unit& d = unit_named(gs, Side::A, "Lokhust Heavy Destroyers");
    const std::uint32_t rec = record_index(gs, "Optimised for Slaughter");
    const Unit& gants = unit_named(gs, Side::B, "Termagants");
    const Unit& fex = unit_named(gs, Side::B, "Carnifexes");
    const Model& enmitic = d.models.at(0);
    const Model& gauss = d.models.at(1);
    EXPECT_TRUE(has_rule(attack_profile(gs, enmitic, "Enmitic exterminator", gants, kShooting).roll_rules, rec));
    EXPECT_FALSE(has_rule(attack_profile(gs, enmitic, "Enmitic exterminator", fex, kShooting).roll_rules, rec));
    EXPECT_TRUE(has_rule(attack_profile(gs, gauss, "Gauss destructor", fex, kShooting).roll_rules, rec));
    EXPECT_FALSE(has_rule(attack_profile(gs, gauss, "Gauss destructor", gants, kShooting).roll_rules, rec));
    EXPECT_FALSE(has_rule(attack_profile(gs, gauss, "Close combat weapon", gants, AttackContext{AttackType::Fighting}).roll_rules,
                          rec));
    // A re-roll of 1s (mandatory: "re-roll a Wound roll of 1").
    const RuleRecord r = parsed("optimised_for_slaughter");
    for (const RecordEffect& e : r.effects) {
        EXPECT_FALSE(e.optional);
        const auto& rr = std::get<RecordReroll>(e.blocks.front());
        EXPECT_EQ(rr.roll, RecordRoll::Wound);
        EXPECT_EQ(rr.dice, RecordDice::Ones);
    }
}

// ==== The Damaged rows ====

TEST(AR_Damaged15WoundsRemaining, TheDoomsdayArkHitsMinusOneAtOneToFiveWoundsRemaining) {
    expect_damaged("Doomsday Ark", "Gauss flayer array", 5, 0);
}

TEST(AR_Damaged14WoundsRemaining, TheDoomstalkerAndNightScytheHitMinusOneAtOneToFourWoundsRemaining) {
    expect_damaged("Canoptek Doomstalker", "Twin gauss flayer", 4, 0);
    expect_damaged("Night Scythe", "Twin tesla destructor", 4, 0);
}

TEST(AR_Damaged14WoundsRemaining, TheDoomScytheInStrategicReservesHasTheSameRecord) {
    Json scythe = necron("Doom Scythe", 40);
    scythe["reserves"] = true;  // 23.01: an AIRCRAFT unit starts in Strategic Reserves
    scythe["points"] = 100;     // 20.01 (D-112): the 50% limit counts it
    scythe.erase("formation");
    GameState gs = battle({necron("Canoptek Doomstalker", 20), scythe});
    ASSERT_EQ(gs.reserves.size(), 1u);
    const std::uint32_t rec =
        attached_named(gs, "Damaged: 1-4 wounds remaining", unit_named(gs, Side::A, "Canoptek Doomstalker").id);
    EXPECT_TRUE(attached_to(gs, rec, gs.reserves.front().id));
    EXPECT_EQ(gs.army_rules->records.at(rec).also_ids.size(), 2u);  // the Doomstalker's id, and the two others
}

TEST(AR_Damaged17WoundsRemaining, TheMonolithHasMinus4OCAndHitsMinusOneAtOneToSevenWoundsRemaining) {
    expect_damaged("Monolith", "Gauss flux arc", 7, 4);
}

TEST(AR_Damaged18WoundsRemaining, TheObeliskHasMinus4OCAndHitsMinusOneAtOneToEightWoundsRemaining) {
    expect_damaged("Obelisk", "Tesla sphere", 8, 4);
}

// ==== Sentinel Construct ====

TEST(AR_SentinelConstruct, FireOverwatchHitsOnAnUnmodified5PlusThroughPlay) {
    for (const int face : {4, 5}) {
        SCOPED_TRACE(face);
        GameState gs = battle({necron("Canoptek Doomstalker", 20)});
        const UnitId stalker = unit_named(gs, Side::A, "Canoptek Doomstalker").id;
        const UnitId gants = unit_named(gs, Side::B, "Termagants").id;
        row_at(*gs.find_unit(stalker), 20.0f, 14.0f);
        row_at(*gs.find_unit(gants), 20.0f, 30.0f, +1);
        gs.first_turn = Side::A;
        start_game_paced(gs);
        drive(gs, [](const GameState& g) {
            if (g.flow.stage != Stage::EndOfMovementPhase || !deciding<decision::UseStratagems>(g, Side::A)) return false;
            const std::vector<GameAction> legal = legal_actions(g, Side::A);
            return std::any_of(legal.begin(), legal.end(), [](const GameAction& a) {
                const auto* u = std::get_if<action::UseStratagem>(&a);
                return u != nullptr && u->stratagem == Stratagem::FireOverwatch;
            });
        }, 4000);
        paced(gs, action::UseStratagem{Stratagem::FireOverwatch, stalker, std::nullopt});
        drive(gs, [](const GameState& g) { return deciding<decision::SnapShoot>(g, Side::A); }, 40);
        paced(gs, fire(gs, stalker, "Twin gauss flayer", gants, ShootingType::Snap));
        std::vector<GameEvent> events;
        to_next_roll(gs, events);
        ASSERT_EQ(pending_roll(gs), RollKind::Hit);
        ASSERT_EQ(roll_dice_info(gs)->dice, 1);
        const auto rolled = roll(gs, {face});
        events.insert(events.end(), rolled.begin(), rolled.end());
        // Any window after the roll declined: the hit roll stands.
        for (int i = 0; i < 10 && window_pending(gs); ++i) {
            const auto more = paced(gs, action::DeclineStratagems{});
            events.insert(events.end(), more.begin(), more.end());
        }
        const auto hits = events_of<event::HitRollsMade>(events);
        ASSERT_FALSE(hits.empty());
        EXPECT_EQ(hits.back().rolls.hits(), face >= 5 ? 1 : 0);
    }
}

TEST(AR_SentinelConstruct, OnlyTheDoomstalkersSnapShotsAndOnlyWhenSnapShooting) {
    GameState gs = battle({necron("Canoptek Doomstalker", 20), necron("Doomsday Ark", 40)});
    const Unit& gants = unit_named(gs, Side::B, "Termagants");
    const Model& stalker = unit_named(gs, Side::A, "Canoptek Doomstalker").models.front();
    const Model& ark = unit_named(gs, Side::A, "Doomsday Ark").models.front();
    AttackContext snap{AttackType::Shooting};
    snap.snap_shooting = true;
    EXPECT_EQ(attack_profile(gs, stalker, "Twin gauss flayer", gants, snap).snap_hits_on, std::optional<int>(5));
    EXPECT_EQ(attack_profile(gs, stalker, "Twin gauss flayer", gants, kShooting).snap_hits_on, std::nullopt);
    EXPECT_EQ(attack_profile(gs, ark, "Gauss flayer array", gants, snap).snap_hits_on, std::nullopt);
}

// ==== Quantum Invader ====

TEST(AR_QuantumInvader, TheNightScytheCanArriveFromReservesInTheFirstBattleRound) {
    const auto in_reserves = [](const std::string& name, float x) {
        Json u = necron(name, x);
        u["reserves"] = true;
        u["points"] = 100;  // 20.01 (D-112): the 50% limit counts it
        u.erase("formation");
        return u;
    };
    GameState gs = battle({necron("Necron Warriors", 20), in_reserves("Night Scythe", 30), in_reserves("Doomsday Ark", 40)});
    ASSERT_EQ(gs.reserves.size(), 2u);
    UnitId scythe{};
    UnitId ark{};
    for (const Unit& u : gs.reserves) (u.name == "Night Scythe" ? scythe : ark) = u.id;
    gs.first_turn = Side::A;
    start_game_paced(gs);
    drive(gs, [](const GameState& g) { return deciding<decision::MoveUnits>(g, Side::A); });
    ASSERT_EQ(gs.flow.battle_round, 1);
    EXPECT_TRUE(arrival_rules(gs, *find_in_reserves(gs, scythe)).open);
    EXPECT_FALSE(arrival_rules(gs, *find_in_reserves(gs, ark)).open);  // 20.03: not in battle round 1
    bool scythe_arrives = false;
    for (const GameAction& a : legal_actions(gs, Side::A)) {
        const auto* d = std::get_if<action::DeployUnit>(&a);
        if (d == nullptr) continue;
        if (d->unit == scythe) scythe_arrives = true;
        EXPECT_NE(d->unit, ark);
    }
    EXPECT_TRUE(scythe_arrives);
    const RuleRecord invader = parsed("quantum_invader");
    const RecordSetUpPermission& p = std::get<RecordSetUpPermission>(invader.effects.front().blocks.front());
    EXPECT_EQ(p.from_round, 1);
    EXPECT_FALSE(p.deep_strike);  // every set-up from Reserves, not only by Deep Strike
}

// ==== Voice of the Triarch ====

TEST(AR_VoiceOfTheTriarch, AtTheStartOfTheBattleRoundRelentlessMarchIsChosenThroughPlay) {
    Court c = court();
    const std::uint32_t rec = record_index(c.gs, "Voice of the Triarch");
    c.gs.first_turn = Side::A;
    start_game_paced(c.gs);
    EXPECT_EQ(move_bonus_in(c.gs, c.near), 0.0f);
    drive(c.gs, [](const GameState& g) { return deciding<decision::ChooseRuleOption>(g, Side::A); });
    EXPECT_EQ(c.gs.flow.battle_round, 1);
    const auto& d = std::get<decision::ChooseRuleOption>(c.gs.pending->kind);
    EXPECT_EQ(d.record, rec);
    EXPECT_EQ(d.options, 3u);
    paced(c.gs, action::ChooseRuleOption{2});  // Relentless March
    EXPECT_NEAR(move_bonus_in(c.gs, c.near), 2.0f, 0.01f);
    EXPECT_NEAR(move_bonus_in(c.gs, c.king), 2.0f, 0.01f);  // 22.01: within its own aura
    EXPECT_EQ(move_bonus_in(c.gs, c.menhir), 0.0f);           // within 6" of a Menhir, not of Szarekh
    EXPECT_EQ(move_bonus_in(c.gs, c.monster), 0.0f);          // excluding MONSTER units
    EXPECT_EQ(move_bonus_in(c.gs, c.far), 0.0f);
    // Until the start of the next battle round.
    EXPECT_EQ(parsed("voice_of_the_triarch").effects.front().lifetime, RuleLifetime::BattleRound);
    detail::end_rule_effects(c.gs, RuleLifetime::BattleRound, Side::A);
    EXPECT_EQ(move_bonus_in(c.gs, c.near), 0.0f);
}

TEST(AR_VoiceOfTheTriarch, PhaeronOfTheStarsReRollsHitAndWoundRollsOf1) {
    Court c = court();
    const std::uint32_t rec = record_index(c.gs, "Voice of the Triarch");
    const Unit& gants = unit_named(c.gs, Side::B, "Termagants");
    const auto rerolls = [&](const GameState& g, UnitId unit) {
        const Model& m = g.find_unit(unit)->models.front();
        return attack_profile(g, m, weapon_named(m, WeaponKind::Ranged), gants, kShooting).roll_rules;
    };
    EXPECT_FALSE(has_rule(rerolls(c.gs, c.near), rec));
    triarch(c.gs, c.king, rec, 0);
    std::size_t hit_and_wound = 0;
    for (const RuleBlockRef& r : rerolls(c.gs, c.near)) {
        if (r.record != rec) continue;
        ++hit_and_wound;
        const auto& rr = std::get<RecordReroll>(record_block(c.gs, r));
        EXPECT_EQ(rr.dice, RecordDice::Ones);
        EXPECT_FALSE(roll_rule_optional(c.gs, r));
    }
    EXPECT_EQ(hit_and_wound, 2u);
    EXPECT_FALSE(has_rule(rerolls(c.gs, c.menhir), rec));
    EXPECT_FALSE(has_rule(rerolls(c.gs, c.monster), rec));
    EXPECT_FALSE(has_rule(rerolls(c.gs, c.far), rec));
    EXPECT_EQ(move_bonus_in(c.gs, c.near), 0.0f);  // not Relentless March
}

TEST(AR_VoiceOfTheTriarch, PhaeronOfTheBladesAddsOneToMeleeStrengthAndChargeRollsCanBeReRolled) {
    Court c = court();
    const std::uint32_t rec = record_index(c.gs, "Voice of the Triarch");
    const Unit& gants = unit_named(c.gs, Side::B, "Termagants");
    const auto strength = [&](const GameState& g, UnitId unit, WeaponKind kind) {
        const Model& m = g.find_unit(unit)->models.front();
        return attack_profile(g, m, weapon_named(m, kind), gants,
                              AttackContext{kind == WeaponKind::Melee ? AttackType::Fighting : AttackType::Shooting})
            .strength;
    };
    const int melee = strength(c.gs, c.near, WeaponKind::Melee);
    const int ranged = strength(c.gs, c.near, WeaponKind::Ranged);
    const int far_melee = strength(c.gs, c.far, WeaponKind::Melee);
    EXPECT_FALSE(has_rule(record_roll_rules(c.gs, *c.gs.find_unit(c.near), nullptr, RecordRoll::Charge), rec));
    triarch(c.gs, c.king, rec, 1);
    EXPECT_EQ(strength(c.gs, c.near, WeaponKind::Melee), melee + 1);
    EXPECT_EQ(strength(c.gs, c.near, WeaponKind::Ranged), ranged);  // melee attacks alone
    EXPECT_EQ(strength(c.gs, c.far, WeaponKind::Melee), far_melee);
    const std::vector<RuleBlockRef> charge = record_roll_rules(c.gs, *c.gs.find_unit(c.near), nullptr, RecordRoll::Charge);
    ASSERT_TRUE(has_rule(charge, rec));
    for (const RuleBlockRef& r : charge) {
        if (r.record == rec) EXPECT_TRUE(roll_rule_optional(c.gs, r));  // "you can re-roll"
    }
    EXPECT_FALSE(has_rule(record_roll_rules(c.gs, *c.gs.find_unit(c.monster), nullptr, RecordRoll::Charge), rec));
    EXPECT_FALSE(has_rule(record_roll_rules(c.gs, *c.gs.find_unit(c.menhir), nullptr, RecordRoll::Charge), rec));
}

// ==== The Silent King (Aura) ====

TEST(AR_TheSilentKing, FriendlyNecronsUnitsWithin6OfSzarekhImproveLeadershipBy1) {
    Court c = court();
    EXPECT_EQ(ld_shift(c.gs, c.near), -1);     // Ld 7+ to 6+: improved
    EXPECT_EQ(ld_shift(c.gs, c.king), -1);     // 22.01: within its own aura
    EXPECT_EQ(ld_shift(c.gs, c.monster), -1);  // every NECRONS unit, a MONSTER too
    EXPECT_EQ(ld_shift(c.gs, c.menhir), 0);    // within 6" of a Menhir, not of Szarekh
    EXPECT_EQ(ld_shift(c.gs, c.far), 0);
    EXPECT_EQ(ld_shift(c.gs, unit_named(c.gs, Side::B, "Termagants").id), 0);
}

// ==== Deadly Demise (the Silent King's wargear: the core rule's definition) ====

TEST(AR_DeadlyDemiseTheSilentKing, TheCoreDefinitionIsTheEnginesOwn) {
    const RuleRecord r = parsed("deadly_demise_the_silent_king");
    EXPECT_EQ(r.key.kind, RuleKind::WargearAbility);
    const auto& hw = std::get<RecordHandWritten>(r.effects.front().blocks.front());
    EXPECT_EQ(hw.name, kCoreDefinition);
    EXPECT_TRUE(inert_hand_written(hw.name));
    GameState gs = battle({necron("The Silent King", 20)});
    EXPECT_NO_THROW((void)attached_named(gs, "Deadly Demise", unit_named(gs, Side::A, "The Silent King").id));
}
