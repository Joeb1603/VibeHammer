// M187 (D-213): Necrons datasheet abilities, part 1: Grand Strategist, Lord of the Storm (Imotekh the Stormlord), Master
// Chronomancer (Orikan the Diviner), Illuminor and Mechanical Augmentation (Illuminor Szeras), Ancient Collector (Trazyn
// the Infinite), Adaptive Strategy and Engrammatic Logic (Royal Warden), United In Destruction and Crimson Harvest
// (Skorpekh Lord), Destroyer Cult and Driven by Hatred (Lokhust Lord).

#include "support/m187_fixtures.hpp"

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "core/engine/movement.hpp"
#include "core/rules/attacks.hpp"
#include "core/rules/characteristics.hpp"
#include "core/rules/charge.hpp"
#include "core/rules/core_abilities.hpp"
#include "core/rules/shooting.hpp"
#include "core/state/mission.hpp"

namespace {

using namespace m187;
using wh40k::test::attack_profile;
using wh40k::test::events_of;
using wh40k::test::in;
using wh40k::test::row_at;
using wh40k::test::unit_with;

const AttackContext kShooting{AttackType::Shooting};
const AttackContext kFighting{AttackType::Fighting};

// The twelve records of this part.
const std::vector<std::string>& part_files() {
    static const std::vector<std::string> files{
        "grand_strategist",    "lord_of_the_storm",      "master_chronomancer", "illuminor",
        "mechanical_augmentation", "ancient_collector",  "adaptive_strategy",   "engrammatic_logic",
        "united_in_destruction", "crimson_harvest",      "destroyer_cult",      "driven_by_hatred"};
    return files;
}

float radius_in(const Model& m) { return mm_to_inches(m.base.diameter_mm / 2.0f); }

// Paced play from the start of the battle until side A's Movement phase of battle round `round` (every window and
// optional rule declined).
GameState until_movement(GameState gs, int round = 1, Side side = Side::A) {
    start_game_paced(gs);
    drive(gs, [round, side](const GameState& g) {
        return g.flow.battle_round == round && phase_of(g.flow.stage) == Phase::Movement && active_side(g) == side;
    }, 3000);
    return gs;
}

}  // namespace

// ==== The records ====

TEST(D213_Part1, EveryRecordLoadsAndIsWrittenBackExactly) {
    for (const std::string& file : part_files()) {
        SCOPED_TRACE(file);
        const Json j = record_json(file);
        const RuleRecord r = parse_rule_record(j, file);
        EXPECT_EQ(Json(r), j);
    }
}

TEST(D213_Part1, EveryRecordIsAppliedOnItsDatasheet) {
    GameState gs = battle({necron("Immortals", 15), leading("Trazyn the Infinite", 0), necron("Imotekh the Stormlord", 22),
                           necron("Illuminor Szeras", 30), necron("Royal Warden", 38), necron("Skorpekh Lord", 45),
                           necron("Lokhust Lord", 52), necron("Necron Warriors", 5), leading("Orikan the Diviner", 7)});
    for (const char* name : {"Grand Strategist", "Lord of the Storm", "Master Chronomancer", "Illuminor",
                             "Mechanical Augmentation (Aura)", "Ancient Collector", "Adaptive Strategy", "Engrammatic Logic",
                             "United In Destruction", "Crimson Harvest", "Destroyer Cult", "Driven by Hatred"}) {
        SCOPED_TRACE(name);
        const auto rec = find_record(gs, name);
        ASSERT_TRUE(rec.has_value());
        EXPECT_TRUE(std::any_of(gs.army_rules->attachments.begin(), gs.army_rules->attachments.end(),
                                [&](const RecordAttachment& a) { return a.record == *rec && a.side == Side::A; }));
    }
}

// ==== Grand Strategist (Imotekh the Stormlord) ====

TEST(AR_GrandStrategist, GainsOneCPAtTheStartOfYourCommandPhaseWhileOnTheBattlefield) {
    const auto cp = [](const GameState& gs) { return gs.command_points[side_index(Side::A)]; };
    const GameState without = until_movement(battle({necron("Necron Warriors", 20)}));
    GameState with = until_movement(battle({necron("Necron Warriors", 20), necron("Imotekh the Stormlord", 40)}));
    EXPECT_EQ(cp(with), cp(without) + 1);
    // Only in its own Command phase: none more by the end of the opponent's.
    const GameState without_b = until_movement(battle({necron("Necron Warriors", 20)}), 1, Side::B);
    const GameState with_b =
        until_movement(battle({necron("Necron Warriors", 20), necron("Imotekh the Stormlord", 40)}), 1, Side::B);
    EXPECT_EQ(cp(with_b), cp(without_b) + 1);
    // Not on the battlefield (in Strategic Reserves): none.
    Json reserves = battle_json({necron("Necron Warriors", 20), necron("Imotekh the Stormlord", 40)});
    reserves["sides"]["A"]["units"][1]["reserves"] = true;
    reserves["sides"]["A"]["units"][1].erase("formation");
    reserves["sides"]["A"]["units"][1]["points"] = 100;  // 20.01 (D-112): the 50% limit counts it
    const GameState away = until_movement(build(reserves));
    ASSERT_NE(find_in_reserves(away, unit_with(with, Side::A, "Imotekh the Stormlord").id), nullptr);
    EXPECT_EQ(cp(away), cp(without));
}

// ==== Lord of the Storm (Imotekh the Stormlord) ====

namespace {

struct Storm {
    GameState gs;
    UnitId gants;
    UnitId fex;
    std::uint32_t record = 0;
};

// Imotekh with the Termagants about 6" away and the Carnifex more than 12" away, paced up to the end of side A's first
// Command phase, where the rule is offered.
Storm storm() {
    Storm s;
    s.gs = battle({necron("Imotekh the Stormlord", 20)}, {termagants(20), carnifex(45)});
    Unit& imotekh = unit_with(s.gs, Side::A, "Imotekh the Stormlord");
    Unit& gants = unit_with(s.gs, Side::B, "Termagants");
    Unit& fex = unit_with(s.gs, Side::B, "Carnifex");
    row_at(imotekh, 20, 15);
    row_at(gants, 20, 22, +1);
    row_at(fex, 45, 34, +1);
    s.gants = gants.id;
    s.fex = fex.id;
    EXPECT_LT(gap_in(s.gs, imotekh.id, gants.id), 12.0f);
    EXPECT_GT(gap_in(s.gs, imotekh.id, fex.id), 12.0f);
    s.record = record_index(s.gs, "Lord of the Storm");
    start_game_paced(s.gs);
    const std::uint32_t record = s.record;
    drive(s.gs, [record](const GameState& g) { return rule_offer(g, Side::A, record, 0).has_value(); });
    return s;
}

}  // namespace

TEST(AR_LordOfTheStorm, AtTheEndOfYourCommandPhaseEachEnemyUnitWithin12RollsOnTheTable) {
    Storm s = storm();
    EXPECT_EQ(s.gs.flow.battle_round, 1);
    EXPECT_EQ(phase_of(s.gs.flow.stage), Phase::Command);
    const int fex_wounds = s.gs.find_unit(s.fex)->models.front().wounds_remaining;
    paced(s.gs, *rule_offer(s.gs, Side::A, s.record, 0));
    // One D6, for the Termagants alone: a 6 is D3+3 mortal wounds (a 4 on the D3's die: 2, so 5).
    roll(s.gs, {6});
    ASSERT_TRUE(roll_pending(s.gs)) << describe(s.gs, *s.gs.pending);
    EXPECT_EQ(std::get<decision::RollDice>(s.gs.pending->kind).roll, RollKind::RuleMortalWounds);
    roll(s.gs, {4});
    drive(s.gs, [](const GameState& g) { return phase_of(g.flow.stage) == Phase::Movement; });
    EXPECT_EQ(s.gs.find_unit(s.gants)->models.size(), 5u);
    EXPECT_EQ(s.gs.find_unit(s.fex)->models.front().wounds_remaining, fex_wounds);
}

TEST(AR_LordOfTheStorm, A2To5IsD3MortalWoundsAndA1Nothing) {
    {
        Storm s = storm();
        paced(s.gs, *rule_offer(s.gs, Side::A, s.record, 0));
        roll(s.gs, {3});
        roll(s.gs, {6});  // the D3: 3
        drive(s.gs, [](const GameState& g) { return phase_of(g.flow.stage) == Phase::Movement; });
        EXPECT_EQ(s.gs.find_unit(s.gants)->models.size(), 7u);
    }
    {
        Storm s = storm();
        paced(s.gs, *rule_offer(s.gs, Side::A, s.record, 0));
        roll(s.gs, {1});
        drive(s.gs, [](const GameState& g) { return phase_of(g.flow.stage) == Phase::Movement; });
        EXPECT_EQ(s.gs.find_unit(s.gants)->models.size(), 10u);
    }
}

TEST(AR_LordOfTheStorm, NotOfferedWithNoEnemyUnitWithin12) {
    GameState gs = battle({necron("Imotekh the Stormlord", 20)}, {termagants(20)});
    row_at(unit_with(gs, Side::A, "Imotekh the Stormlord"), 20, 10);
    row_at(unit_with(gs, Side::B, "Termagants"), 20, 34, +1);
    ASSERT_GT(gap_in(gs, unit_with(gs, Side::A, "Imotekh the Stormlord").id, unit_with(gs, Side::B, "Termagants").id), 12.0f);
    const std::uint32_t record = record_index(gs, "Lord of the Storm");
    start_game_paced(gs);
    bool offered = false;
    drive(gs, [&](const GameState& g) {
        offered = offered || rule_offer(g, Side::A, record, 0).has_value();
        return offered || phase_of(g.flow.stage) == Phase::Movement;
    });
    EXPECT_FALSE(offered);  // its once per battle not spent on nothing (D-213 reading 1)
}

TEST(AR_LordOfTheStorm, OncePerBattle) {
    Storm s = storm();
    paced(s.gs, *rule_offer(s.gs, Side::A, s.record, 0));
    roll(s.gs, {1});
    // Never offered again: not at the end of side A's Command phase in battle round 2.
    bool offered = false;
    for (int i = 0; i < 3000 && s.gs.pending &&
                    !(s.gs.flow.battle_round == 2 && phase_of(s.gs.flow.stage) == Phase::Movement);
         ++i) {
        offered = offered || rule_offer(s.gs, Side::A, s.record, 0).has_value();
        apply_action_paced(s.gs, decider(s.gs), neutral(s.gs));
    }
    EXPECT_EQ(s.gs.flow.battle_round, 2);
    EXPECT_FALSE(offered);
    // Declined, it stays for a later Command phase.
    Storm d = storm();
    paced(d.gs, action::DeclineStratagems{});
    const std::uint32_t record = d.record;
    drive(d.gs, [record](const GameState& g) { return rule_offer(g, Side::A, record, 0).has_value(); }, 3000);
    EXPECT_EQ(d.gs.flow.battle_round, 2);
}

// ==== Master Chronomancer (Orikan the Diviner) ====

TEST(AR_MasterChronomancer, WhileLeadingAUnitItsModelsHaveA4PlusInvulnerableSave) {
    GameState gs = battle({necron("Immortals", 20), leading("Orikan the Diviner", 0)});
    Unit& u = unit_with(gs, Side::A, "Immortal");
    ASSERT_FALSE(u.attached.empty());
    for (const Model& m : u.models) EXPECT_EQ(model_invuln_save(gs, u, m).number(), std::optional<int>(4)) << m.type_name;
    // Not leading: the Immortals have none of their own.
    GameState alone = battle({necron("Immortals", 20)});
    Unit& a = unit_with(alone, Side::A, "Immortal");
    EXPECT_FALSE(model_invuln_save(alone, a, a.models.front()).number().has_value());
    // Orikan destroyed: no longer leading.
    std::erase_if(u.models, [](const Model& m) { return m.type_name == "Orikan the Diviner"; });
    EXPECT_FALSE(model_invuln_save(gs, u, u.models.front()).number().has_value());
}

// ==== Illuminor and Mechanical Augmentation (Illuminor Szeras) ====

namespace {

// Szeras alone at (20, 15) and the unit `other` a row whose nearest model is `gap` inches above it.
void beside(GameState& gs, Unit& other, float gap) {
    Unit& szeras = unit_with(gs, Side::A, "Illuminor Szeras");
    row_at(szeras, 20, 15);
    const Model& s = szeras.models.front();
    row_at(other, mm_to_inches(s.position.x) - radius_in(other.models.front()),
           15.0f + radius_in(s) + gap + radius_in(other.models.front()), +1);
}

}  // namespace

TEST(AR_Illuminor, ALoneOperativeWithin3OfAnotherFriendlyNecronsUnit) {
    GameState gs = battle({necron("Illuminor Szeras", 20), necron("Necron Warriors", 40)}, {termagants(20)});
    const UnitId szeras = unit_with(gs, Side::A, "Illuminor Szeras").id;
    Unit& warriors = unit_with(gs, Side::A, "Warrior w/ gauss flayer");
    beside(gs, warriors, 2.0f);
    EXPECT_TRUE(lone_operative_mm(gs, *gs.find_unit(szeras)).has_value());
    beside(gs, warriors, 5.0f);
    EXPECT_FALSE(lone_operative_mm(gs, *gs.find_unit(szeras)).has_value());
    // An enemy unit within 3" is not a friendly NECRONS unit.
    beside(gs, unit_with(gs, Side::B, "Termagants"), 1.0f);
    EXPECT_FALSE(lone_operative_mm(gs, *gs.find_unit(szeras)).has_value());
}

TEST(AR_MechanicalAugmentation, BattlelineWithin3ImproveTheirAPAndWorsenTheAPOfAttacksAtThem) {
    GameState gs = battle({necron("Illuminor Szeras", 20), necron("Necron Warriors", 40)}, {termagants(20), carnifex(45)});
    Unit& warriors = unit_with(gs, Side::A, "Warrior w/ gauss flayer");
    const UnitId wid = warriors.id;
    const Unit& gants = unit_with(gs, Side::B, "Termagants");
    const Model fex = unit_with(gs, Side::B, "Carnifex").models.front();
    const auto own_ap = [&](const GameState& g) {
        return attack_profile(g, g.find_unit(wid)->models.front(), "Gauss flayer", gants, kShooting).armour_penetration;
    };
    const auto their_ap = [&](const GameState& g) {
        return attack_profile(g, fex, "Carnifex scything talons", *g.find_unit(wid), kFighting).armour_penetration;
    };
    beside(gs, warriors, 5.0f);
    EXPECT_EQ(own_ap(gs), 0);
    EXPECT_EQ(their_ap(gs), -2);
    beside(gs, *gs.find_unit(wid), 2.0f);
    EXPECT_EQ(own_ap(gs), -1);   // AP 0 improved by 1
    EXPECT_EQ(their_ap(gs), -1);  // AP -2 worsened by 1
}

TEST(AR_MechanicalAugmentation, NotForAUnitThatIsNotBattleline) {
    GameState gs = battle({necron("Illuminor Szeras", 20), necron("Lychguard", 40)}, {termagants(20), carnifex(45)});
    Unit& lychguard = unit_with(gs, Side::A, "Lychguard");
    beside(gs, lychguard, 1.0f);
    const Unit& gants = unit_with(gs, Side::B, "Termagants");
    EXPECT_EQ(attack_profile(gs, lychguard.models.front(), "Warscythe", gants, kFighting).armour_penetration, -3);
    const Model fex = unit_with(gs, Side::B, "Carnifex").models.front();
    EXPECT_EQ(attack_profile(gs, fex, "Carnifex scything talons", lychguard, kFighting).armour_penetration, -2);
    // Nor Szeras's own attacks.
    const Model sz = unit_with(gs, Side::A, "Illuminor Szeras").models.front();
    EXPECT_EQ(attack_profile(gs, sz, "Impaling legs", gants, kFighting).armour_penetration, -1);
}

// ==== Ancient Collector (Trazyn the Infinite) ====

namespace {

// An objective under the Immortals' first model, paced to side A's first Movement phase.
std::pair<GameState, std::vector<GameEvent>> collected(bool trazyn) {
    std::vector<Json> units{necron("Immortals", 20)};
    if (trazyn) units.push_back(leading("Trazyn the Infinite", 0));
    GameState gs = battle(units);
    Mission mission;
    ObjectiveArea area;
    area.name = "Relic";
    area.centre = unit_with(gs, Side::A, "Immortal").models.front().position;
    area.diameter_mm = in(6.0f);
    mission.objectives.push_back(area);
    gs.mission = mission;
    std::vector<GameEvent> events = start_game_paced(gs);
    for (int i = 0; i < 400 && gs.pending && !(gs.flow.battle_round == 1 && phase_of(gs.flow.stage) == Phase::Movement);
         ++i) {
        auto e = apply_action_paced(gs, decider(gs), neutral(gs));
        events.insert(events.end(), e.begin(), e.end());
    }
    EXPECT_EQ(phase_of(gs.flow.stage), Phase::Movement);
    return {gs, events};
}

}  // namespace

TEST(AR_AncientCollector, WhileLeadingItsUnitKeepsTheObjectiveItControlsAtTheEndOfYourCommandPhase) {
    auto [gs, events] = collected(true);
    const ObjectiveArea& now = gs.mission->objectives.at(0);
    EXPECT_EQ(now.controller, std::optional<Side>(Side::A));
    EXPECT_EQ(now.secured_by, std::optional<Side>(Side::A));
    const auto secured = events_of<event::ObjectiveSecured>(events);
    ASSERT_EQ(secured.size(), 1u);
    EXPECT_EQ(secured[0].rule_name, record_name(gs, record_index(gs, "Ancient Collector")));
    EXPECT_EQ(secured[0].unit, unit_with(gs, Side::A, "Immortal").id);
}

TEST(AR_AncientCollector, NotWithoutTrazynLeadingTheUnit) {
    auto [gs, events] = collected(false);
    EXPECT_EQ(gs.mission->objectives.at(0).controller, std::optional<Side>(Side::A));
    EXPECT_EQ(gs.mission->objectives.at(0).secured_by, std::nullopt);
    EXPECT_TRUE(events_of<event::ObjectiveSecured>(events).empty());
}

// ==== Adaptive Strategy and Engrammatic Logic (Royal Warden) ====

TEST(AR_AdaptiveStrategy, ItsUnitShootsAndDeclaresAChargeInATurnInWhichItFellBack) {
    for (const bool warden : {false, true}) {
        SCOPED_TRACE(warden);
        std::vector<Json> units{necron("Immortals", 20)};
        if (warden) units.push_back(leading("Royal Warden", 0));
        GameState gs = battle(units);
        Unit& u = unit_with(gs, Side::A, "Immortal");
        u.turn_flags.fell_back = true;
        EXPECT_EQ(unit_shoot_problem(gs, u).has_value(), !warden);
        EXPECT_EQ(declare_charge_problem(gs, u).has_value(), !warden);
        // Not after an Advance.
        u.turn_flags.fell_back = false;
        u.turn_flags.advanced = true;
        EXPECT_TRUE(declare_charge_problem(gs, u).has_value());
    }
}

namespace {

struct Logic {
    GameState gs;
    UnitId warden;
    UnitId warriors;
    std::uint32_t record = 0;
};

// The Royal Warden and battle-shocked Necron Warriors `gap` inches apart, before the battle.
Logic logic(float gap) {
    Logic l;
    l.gs = battle({necron("Royal Warden", 20), necron("Necron Warriors", 40)});
    Unit& warden = unit_with(l.gs, Side::A, "Royal Warden");
    Unit& warriors = unit_with(l.gs, Side::A, "Warrior w/ gauss flayer");
    row_at(warden, 10, 15);
    row_at(warriors, 10.0f + 2.0f * radius_in(warden.models.front()) + gap, 15);
    warriors.battle_shocked = true;
    l.warden = warden.id;
    l.warriors = warriors.id;
    l.record = record_index(l.gs, "Engrammatic Logic");
    EXPECT_NEAR(gap_in(l.gs, l.warden, l.warriors), gap, 0.01f);
    return l;
}

}  // namespace

TEST(AR_EngrammaticLogic, OncePerBattleABattleShockedNecronsUnitWithin12IsNoLongerBattleShocked) {
    Logic l = logic(10.0f);
    start_game_paced(l.gs);
    const std::uint32_t record = l.record;
    drive(l.gs, [record](const GameState& g) { return rule_offer(g, Side::A, record, 0).has_value(); });
    EXPECT_EQ(l.gs.flow.stage, Stage::StartOfCommandPhase);  // the start of side A's first Command phase
    paced(l.gs, *rule_offer(l.gs, Side::A, l.record, 0));
    ASSERT_TRUE(deciding<decision::SelectRuleTargets>(l.gs, Side::A)) << describe(l.gs, *l.gs.pending);
    EXPECT_EQ(legal_actions(l.gs, Side::A), (std::vector<GameAction>{action::SelectRuleTargets{{l.warriors}}}));
    paced(l.gs, action::SelectRuleTargets{{l.warriors}});
    EXPECT_FALSE(l.gs.find_unit(l.warriors)->battle_shocked);
    // Once per battle: battle-shocked again at the start of every later phase, never offered again.
    bool offered = false;
    for (int i = 0; i < 3000 && l.gs.pending && l.gs.flow.battle_round < 2; ++i) {
        l.gs.find_unit(l.warriors)->battle_shocked = true;
        offered = offered || rule_offer(l.gs, Side::A, l.record, 0).has_value();
        apply_action_paced(l.gs, decider(l.gs), neutral(l.gs));
    }
    EXPECT_EQ(l.gs.flow.battle_round, 2);
    EXPECT_FALSE(offered);
}

TEST(AR_EngrammaticLogic, AtTheStartOfAnyPhaseEvenTheOpponents) {
    Logic l = logic(10.0f);
    start_game_paced(l.gs);
    // Declined at the start of side A's Command phase; battle-shocked again, it is offered at the start of each later
    // phase, side B's Movement phase included.
    std::vector<Stage> stages;
    for (int i = 0; i < 3000 && l.gs.pending && l.gs.flow.battle_round < 2; ++i) {
        l.gs.find_unit(l.warriors)->battle_shocked = true;
        if (rule_offer(l.gs, Side::A, l.record, 0)) stages.push_back(l.gs.flow.stage);
        apply_action_paced(l.gs, decider(l.gs), neutral(l.gs));
    }
    EXPECT_NE(std::find(stages.begin(), stages.end(), Stage::StartOfCommandPhase), stages.end());
    EXPECT_NE(std::find(stages.begin(), stages.end(), Stage::StartOfMovementPhase), stages.end());
    EXPECT_NE(std::find(stages.begin(), stages.end(), Stage::StartOfChargePhase), stages.end());
    EXPECT_GE(stages.size(), 10u);  // both players' five phases
}

TEST(AR_EngrammaticLogic, NotOfferedForAUnitMoreThan12AwayOrAnEnemyUnit) {
    Logic l = logic(14.0f);
    Unit& gants = unit_with(l.gs, Side::B, "Termagants");
    row_at(gants, 10, 20, +1);
    gants.battle_shocked = true;
    const UnitId gants_id = gants.id;
    ASSERT_LT(gap_in(l.gs, l.warden, gants_id), 12.0f);
    start_game_paced(l.gs);
    // No unit to select (the Warriors 14" away, the Termagants an enemy unit): never offered, so its once per battle is
    // not spent on nothing (D-213 reading 1); both stay Battle-shocked.
    bool offered = false;
    for (int i = 0; i < 3000 && l.gs.pending && l.gs.flow.battle_round < 2; ++i) {
        l.gs.find_unit(l.warriors)->battle_shocked = true;
        offered = offered || rule_offer(l.gs, Side::A, l.record, 0).has_value();
        apply_action_paced(l.gs, decider(l.gs), neutral(l.gs));
    }
    EXPECT_EQ(l.gs.flow.battle_round, 2);
    EXPECT_FALSE(offered);
    EXPECT_TRUE(l.gs.find_unit(gants_id)->battle_shocked);
}

TEST(AR_EngrammaticLogic, OfferedForTheWardensOwnBattleShockedUnit) {
    GameState gs = battle({necron("Necron Warriors", 20), leading("Royal Warden", 0)});
    Unit& u = unit_with(gs, Side::A, "Warrior w/ gauss flayer");
    ASSERT_EQ(u.attached.size(), 1u);
    u.battle_shocked = true;
    const UnitId id = u.id;
    const std::uint32_t record = record_index(gs, "Engrammatic Logic");
    start_game_paced(gs);
    drive(gs, [record](const GameState& g) { return rule_offer(g, Side::A, record, 0).has_value(); });
    paced(gs, *rule_offer(gs, Side::A, record, 0));
    ASSERT_TRUE(deciding<decision::SelectRuleTargets>(gs, Side::A)) << describe(gs, *gs.pending);
    paced(gs, action::SelectRuleTargets{{id}});
    EXPECT_FALSE(gs.find_unit(id)->battle_shocked);
}

// ==== United In Destruction and Crimson Harvest (Skorpekh Lord) ====

TEST(AR_UnitedInDestruction, WhileLeadingTheUnitsMeleeWeaponsHaveLethalHits) {
    GameState gs = battle({necron("Skorpekh Destroyers", 20), leading("Skorpekh Lord", 0)});
    const Unit& gants = unit_with(gs, Side::B, "Termagants");
    const Model d = unit_with(gs, Side::A, "Skorpekh Destroyer").models.front();
    const Model lord = wh40k::test::model_of(unit_with(gs, Side::A, "Skorpekh Lord"), "Skorpekh Lord");
    EXPECT_TRUE(lethal_hits(attack_profile(gs, d, "Skorpekh hyperphase weapons", gants, kFighting)));
    EXPECT_TRUE(lethal_hits(attack_profile(gs, lord, "Hyperphase harvester", gants, kFighting)));
    EXPECT_FALSE(lethal_hits(attack_profile(gs, lord, "Enmitic annihilator", gants, kShooting)));  // a ranged weapon
    GameState alone = battle({necron("Skorpekh Destroyers", 20)});
    const Model a = unit_with(alone, Side::A, "Skorpekh Destroyer").models.front();
    EXPECT_FALSE(lethal_hits(attack_profile(alone, a, "Skorpekh hyperphase weapons", unit_with(alone, Side::B, "Termagants"),
                                            kFighting)));
}

namespace {

struct Harvest {
    GameState gs;
    UnitId lord;
    UnitId gants;
    UnitId fex;
    std::uint32_t record = 0;
};

// The Skorpekh Lord 5" below the Termagants (the Carnifex 4" to its side, not a charge target), its charge declared, its
// Charge roll a 12 and its charge move made 4" straight up: it ends 1" from the Termagants.
Harvest harvest() {
    Harvest h;
    h.gs = battle({necron("Skorpekh Lord", 20)}, {termagants(20), carnifex(45)});
    Unit& lord = unit_with(h.gs, Side::A, "Skorpekh Lord");
    Unit& gants = unit_with(h.gs, Side::B, "Termagants");
    Unit& fex = unit_with(h.gs, Side::B, "Carnifex");
    row_at(lord, 20, 15);
    const Model& l = lord.models.front();
    const float lx = mm_to_inches(l.position.x);
    row_at(gants, lx - radius_in(gants.models.front()), 15.0f + radius_in(l) + 5.0f + radius_in(gants.models.front()), +1);
    row_at(fex, lx + radius_in(l) + 4.0f, 19.0f, +1);
    h.lord = lord.id;
    h.gants = gants.id;
    h.fex = fex.id;
    h.record = record_index(h.gs, "Crimson Harvest");
    start_game_paced(h.gs);
    drive(h.gs, [](const GameState& g) { return deciding<decision::Charge>(g, Side::A); }, 2000);
    paced(h.gs, action::DeclareCharge{h.lord});
    roll(h.gs, {6, 6});
    if (window_pending(h.gs)) paced(h.gs, action::DeclineStratagems{});  // 15.02 Command Re-roll's window
    paced(h.gs, action::StartChargeMove{h.lord, {h.gants}});
    const Position s = *move_start_position(h.gs, l.id);
    paced(h.gs, action::ProposeModelMove{l.id, {Position{s.x, s.y + in(4.0f), 0.0f}}});
    return h;
}

}  // namespace

TEST(AR_CrimsonHarvest, EndingAChargeMoveAnEnemyUnitInEngagementRangeRollsOnTheTable) {
    Harvest h = harvest();
    paced(h.gs, action::CommitUnitMove{});
    EXPECT_LT(gap_in(h.gs, h.lord, h.gants), 2.0f);
    EXPECT_GT(gap_in(h.gs, h.lord, h.fex), 2.0f);
    // Only the enemy unit within Engagement Range of the Lord can be selected.
    ASSERT_TRUE(deciding<decision::SelectRuleTargets>(h.gs, Side::A)) << describe(h.gs, *h.gs.pending);
    EXPECT_EQ(legal_actions(h.gs, Side::A), (std::vector<GameAction>{action::SelectRuleTargets{{h.gants}}}));
    paced(h.gs, action::SelectRuleTargets{{h.gants}});
    roll(h.gs, {6});  // a 6: D3+3 mortal wounds
    ASSERT_TRUE(roll_pending(h.gs)) << describe(h.gs, *h.gs.pending);
    EXPECT_EQ(std::get<decision::RollDice>(h.gs.pending->kind).roll, RollKind::RuleMortalWounds);
    roll(h.gs, {6});  // the D3: 3, so 6
    drive(h.gs, [](const GameState& g) { return !g.flow.rule_running && g.flow.rule_queue.empty(); });
    EXPECT_EQ(h.gs.find_unit(h.gants)->models.size(), 4u);
}

TEST(AR_CrimsonHarvest, A2To5IsD3MortalWoundsAndA1Nothing) {
    for (const int face : {1, 2, 5}) {
        SCOPED_TRACE(face);
        Harvest h = harvest();
        paced(h.gs, action::CommitUnitMove{});
        paced(h.gs, action::SelectRuleTargets{{h.gants}});
        roll(h.gs, {face});
        if (face > 1) roll(h.gs, {2});  // the D3: 1
        drive(h.gs, [](const GameState& g) { return !g.flow.rule_running && g.flow.rule_queue.empty(); });
        EXPECT_EQ(h.gs.find_unit(h.gants)->models.size(), face > 1 ? 9u : 10u);
    }
}

// ==== Destroyer Cult and Driven by Hatred (Lokhust Lord) ====

TEST(AR_DestroyerCult, WhileLeadingTheUnitsRangedAttacksScoreCriticalHitsOnASuccessful5Plus) {
    GameState gs = battle({necron("Lokhust Destroyers", 20), leading("Lokhust Lord", 0)});
    const Unit& gants = unit_with(gs, Side::B, "Termagants");
    const Model d = unit_with(gs, Side::A, "Lokhust Destroyer").models.front();
    const Model lord = wh40k::test::model_of(unit_with(gs, Side::A, "Lokhust Lord"), "Lokhust Lord");
    const AttackProfile cannon = attack_profile(gs, d, "Gauss cannon", gants, kShooting);
    EXPECT_EQ(cannon.critical_hit_on_success, 5);
    EXPECT_EQ(cannon.critical_hit_on, 6);  // an unmodified 5 that fails is no critical hit
    EXPECT_EQ(attack_profile(gs, lord, "Staff of light", gants, kShooting).critical_hit_on_success, 5);
    EXPECT_EQ(attack_profile(gs, d, "Close combat weapon", gants, kFighting).critical_hit_on_success, 6);  // melee
    GameState alone = battle({necron("Lokhust Destroyers", 20)});
    const Model a = unit_with(alone, Side::A, "Lokhust Destroyer").models.front();
    EXPECT_EQ(attack_profile(alone, a, "Gauss cannon", unit_with(alone, Side::B, "Termagants"), kShooting)
                  .critical_hit_on_success,
              6);
}

TEST(AR_DrivenByHatred, ItsAttacksAtABelowHalfStrengthUnitCanReRollTheHitAndTheWoundRoll) {
    GameState gs = battle({necron("Lokhust Destroyers", 20), leading("Lokhust Lord", 0)});
    Unit& gants = unit_with(gs, Side::B, "Termagants");
    const Model d = unit_with(gs, Side::A, "Lokhust Destroyer").models.front();
    const Model lord = wh40k::test::model_of(unit_with(gs, Side::A, "Lokhust Lord"), "Lokhust Lord");
    const std::uint32_t rec = record_index(gs, "Driven by Hatred");
    EXPECT_TRUE(attack_profile(gs, lord, "Staff of light", gants, kShooting).roll_rules.empty());
    gants.models.resize(5);  // at half-strength: not below it
    EXPECT_TRUE(attack_profile(gs, lord, "Staff of light", gants, kShooting).roll_rules.empty());
    gants.models.resize(4);
    const std::vector<RuleBlockRef> rules = attack_profile(gs, lord, "Staff of light", gants, kShooting).roll_rules;
    EXPECT_EQ(rules, (std::vector<RuleBlockRef>{RuleBlockRef{rec, 0, 0}, RuleBlockRef{rec, 0, 1}}));
    for (const RuleBlockRef& r : rules) {
        const auto& reroll = std::get<RecordReroll>(record_block(gs, r));
        EXPECT_EQ(reroll.dice, RecordDice::Any);
    }
    EXPECT_EQ(std::get<RecordReroll>(record_block(gs, rules.at(0))).roll, RecordRoll::Hit);
    EXPECT_EQ(std::get<RecordReroll>(record_block(gs, rules.at(1))).roll, RecordRoll::Wound);
    // This model's attacks only: not the Destroyers' it leads.
    EXPECT_TRUE(attack_profile(gs, d, "Gauss cannon", gants, kShooting).roll_rules.empty());
    // An optional re-roll: offered in the window just after the roll (D-149), not a mandatory one.
    EXPECT_TRUE(record_json("driven_by_hatred").at("effects")[0].at("decision") == "optional");
}
