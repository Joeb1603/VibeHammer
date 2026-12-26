// M186 (D-212): batch 4.4's Necrons records, group d: the stratagems and enhancements of the Canoptek Court, Hypercrypt
// Legion, Cryptek Conclave and Cursed Legion detachments (19 records in data/rules/necrons/), each tested as
// AR_<Rule>. These four detachments' own rules are written by later milestones, so a battle of each detachment checks
// its stratagems and enhancements only.

#include <gtest/gtest.h>

#include <algorithm>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/dice/dice.hpp"
#include "core/engine/actions.hpp"
#include "core/engine/internal.hpp"
#include "core/model/keywords.hpp"
#include "core/model/weapon.hpp"
#include "core/rules/attack_types.hpp"
#include "core/rules/attacks.hpp"
#include "core/rules/characteristics.hpp"
#include "core/rules/core_abilities.hpp"
#include "core/rules/modifier_pipeline.hpp"
#include "core/rules/record_effects.hpp"
#include "core/rules/record_stratagems.hpp"
#include "core/rules/weapon_abilities.hpp"
#include "core/state/decision.hpp"
#include "core/state/deployment.hpp"
#include "core/state/mission.hpp"
#include "core/state/reserves.hpp"
#include "core/state/rule_record.hpp"
#include "core/state/rule_uses.hpp"
#include "core/state/triggered_rules.hpp"
#include "support/necrons_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::test;
using namespace wh40k::test::necrons;
using Json = nlohmann::json;

namespace {

const AttackContext kShooting{AttackType::Shooting};

// ---- units the header has no maker for ----

Json spyders(float x = 35.0f) { return nec("canoptek_spyders", {{"Canoptek Spyder", 1, {"Automaton claws"}}}, x); }
Json overlord(float x = 45.0f) { return nec("overlord", {{"Overlord", 1, {"Overlord's blade", "Tachyon arrow"}}}, x); }
Json skorpekh_lord(float x = 45.0f) {
    return nec("skorpekh_lord", {{"Skorpekh Lord", 1, {"Enmitic annihilator", "Flensing claw", "Hyperphase harvester"}}}, x);
}
// `leader` attached to the side's first unit (19.01; a Support unit too).
Json leading(Json leader) {
    leader["attached_to"] = 0;
    leader.erase("formation");
    return leader;
}
Json in_reserves(Json unit, int points) {
    unit.erase("formation");
    unit["reserves"] = true;
    unit["points"] = points;
    return unit;
}

// The attacking unit's targets as its Select Targets step left them (the deferred shooting a targets_selected WHEN's
// TARGET reads): one selection per target, by its first model.
void aim(GameState& gs, UnitId attacker, const std::vector<UnitId>& targets) {
    DeferredShooting d;
    d.unit = attacker;
    for (const UnitId t : targets) {
        WeaponSelection w{};
        w.attacker = gs.find_unit(attacker)->models.front().id;
        w.target = t;
        d.selections.push_back(w);
    }
    gs.flow.deferred_shooting = d;
}

// Whether `name`'s WHEN holds at `m` for side A.
bool when_now(const GameState& gs, const std::string& name, const StratagemMoment& m) {
    return !faction_when_problem(gs, Side::A, stratagem_named(gs, Side::A, name), m).has_value();
}

bool refused_for(const std::string& problem, const std::string& part) {
    return problem.find(part) != std::string::npos;
}

// The rules `t` triggers of the record `name` (the trigger's other listeners left out).
std::vector<TriggeredRule> heard(const GameState& gs, const detail::Trigger& t, const std::string& name) {
    const std::uint32_t idx = record_index(gs, name);
    std::vector<TriggeredRule> out;
    for (const TriggeredRule& r : detail::triggered_rules(gs, t)) {
        if (r.record == idx) out.push_back(r);
    }
    return out;
}

// Resolves `rule` alone to its end, each of its rolls with the next of `faces`.
void resolve_alone(GameState& gs, const TriggeredRule& rule, std::vector<int> faces) {
    gs.flow.rule_queue.clear();
    gs.flow.rule_queue.push_back(QueuedRule{std::nullopt, rule, false});
    ScriptedDice dice{std::move(faces)};
    detail::Events events;
    for (int guard = 0; guard < 40 && detail::triggered_rules_pending(gs); ++guard) {
        if (const std::optional<PendingDecision> d = detail::triggered_rule_decision(gs)) {
            const auto* roll = std::get_if<decision::RollDice>(&d->kind);
            ASSERT_NE(roll, nullptr);
            detail::make_rule_roll(gs, roll->roll, dice, events);
            continue;
        }
        detail::triggered_rule_progress(gs, events);
    }
    EXPECT_FALSE(detail::triggered_rules_pending(gs));
    EXPECT_EQ(dice.remaining(), 0u);
}

// The re-roll blocks of `name`'s record that hold for `unit`'s rolls of `roll`.
std::vector<RuleBlockRef> own_refs(const GameState& gs, const Unit& unit, const std::string& name, RecordRoll roll) {
    const std::uint32_t idx = record_index(gs, name);
    std::vector<RuleBlockRef> out;
    for (const RuleBlockRef& r : record_roll_rules(gs, unit, nullptr, roll)) {
        if (r.record == idx) out.push_back(r);
    }
    return out;
}

bool ignores(const GameState& gs, const Unit& unit, ModifiedValue v) {
    return record_characteristic_effects(gs, unit, unit.models.front(), v).ignore.detrimental;
}

bool sustained_hits(const GameState& gs, const Unit& u, const Model& m, const std::string& weapon) {
    return weapon_abilities(gs, u, m, weapon_of(m, weapon)).has<ability::SustainedHits>();
}

// A battle of `detachment` (each enhancement in a battle of its own, on a Geomancer): every stratagem and enhancement
// listed is in play by its record, and the stratagems are side A's.
struct DetachmentRows {
    std::string detachment;
    std::vector<std::string> stratagems;
    std::vector<std::string> enhancements;
};

void expect_in_play(const DetachmentRows& rows) {
    const GameState gs = necrons_battle(rows.detachment, {geomancer()});
    EXPECT_TRUE(records_in_play(gs));
    for (const std::string& s : rows.stratagems) {
        const std::vector<RuleStatus> st = statuses(gs, s);
        ASSERT_FALSE(st.empty()) << s;
        for (const RuleStatus x : st) EXPECT_EQ(x, RuleStatus::Record) << s;
        EXPECT_NO_THROW((void)stratagem_named(gs, Side::A, s)) << s;
    }
    for (const std::string& e : rows.enhancements) {
        const GameState with = necrons_battle(rows.detachment, {bearing(geomancer(), e, "Geomancer")}, {termagants()}, e);
        const std::vector<RuleStatus> st = statuses(with, e);
        ASSERT_FALSE(st.empty()) << e;
        for (const RuleStatus x : st) EXPECT_EQ(x, RuleStatus::Record) << e;
    }
}

}  // namespace

// ==== The detachments: their stratagems and enhancements in play ====

TEST(D212_CanoptekCourt, ItsStratagemsAndEnhancementsAreAppliedByTheirRecords) {
    expect_in_play({"Canoptek Court", {"COUNTERTEMPORAL SHIFT", "REACTIVE SUBROUTINES"}, {"Autodivinator", "Dimensional Sanctum"}});
    // Another detachment's stratagems are not in this army's.
    const GameState gs = necrons_battle("Canoptek Court", {geomancer()});
    EXPECT_TRUE(statuses(gs, "IMAGE OF DEATH").empty());
}

TEST(D212_HypercryptLegion, ItsStratagemsAndEnhancementsAreAppliedByTheirRecords) {
    expect_in_play({"Hypercrypt Legion",
                    {"COSMIC PRECISION", "QUANTUM DEFLECTION"},
                    {"Arisen Tyrant", "Hyperspatial Transfer Node", "Osteoclave Fulcrum"}});
}

TEST(D212_CryptekConclave, ItsStratagemsAndEnhancementsAreAppliedByTheirRecords) {
    expect_in_play({"Cryptek Conclave",
                    {"MOLECULAR TARGETING", "MICROSCARAB SWARM"},
                    {"Gauntlet of Compression", "Gravitic Bolas", "Quantum Abacus"}});
}

TEST(D212_CursedLegion, ItsStratagemsAndEnhancementsAreAppliedByTheirRecords) {
    expect_in_play({"Cursed Legion", {"METHODICAL MURDER", "IMAGE OF DEATH"}, {"Destroyer Ankh", "Mark of the Nekrosor", "Murdermind"}});
}

// ==== Canoptek Court ====

TEST(AR_CountertemporalShift, ACanoptekUnitTheAttacksTargetIsOnlyTargetableWithin18) {
    GameState gs = at(necrons_battle("Canoptek Court", {scarabs(), warriors()}), Stage::Shoot, Side::B);
    const UnitId s = id_of(gs, Side::A, "Canoptek Scarab Swarm");
    const UnitId w = id_of(gs, Side::A, "Warrior w/ gauss flayer");
    const UnitId g = id_of(gs, Side::B, "Termagants");
    aim(gs, g, {s, w});
    const StratagemMoment m = moment(WindowTiming::AfterTargetsSelected, g);
    EXPECT_EQ(use_problem(gs, Side::A, "COUNTERTEMPORAL SHIFT", m, s), "");
    EXPECT_TRUE(refused_for(use_problem(gs, Side::A, "COUNTERTEMPORAL SHIFT", m, w), "its keywords"));
    // A CANOPTEK unit the attacking unit did not select.
    aim(gs, g, {w});
    EXPECT_TRUE(refused_for(use_problem(gs, Side::A, "COUNTERTEMPORAL SHIFT", m, s), "a target of the attacking unit"));
    aim(gs, g, {s, w});
    // WHEN: your opponent's Shooting phase only.
    EXPECT_FALSE(when_now(at(gs, Stage::Shoot, Side::A), "COUNTERTEMPORAL SHIFT", m));
    EXPECT_FALSE(when_now(at(gs, Stage::Fight, Side::B), "COUNTERTEMPORAL SHIFT", m));
    // EFFECT: until the end of the phase, only an attacking model within 18" can select it as a ranged attack's target.
    row_at(unit_with(gs, Side::A, "Canoptek Scarab Swarm"), 30, 5);
    row_at(unit_with(gs, Side::B, "Termagants"), 30, 30, 1);  // about 24" away
    EXPECT_FALSE(record_targetable_problem(gs, unit_with(gs, Side::B, "Termagants").models.front(), *gs.find_unit(s)));
    EXPECT_FALSE(use(gs, "COUNTERTEMPORAL SHIFT", {s}));  // no steps queued: its block holds from now
    EXPECT_TRUE(record_targetable_problem(gs, unit_with(gs, Side::B, "Termagants").models.front(), *gs.find_unit(s)));
    row_at(unit_with(gs, Side::B, "Termagants"), 30, 15, 1);  // about 9" away
    EXPECT_FALSE(record_targetable_problem(gs, unit_with(gs, Side::B, "Termagants").models.front(), *gs.find_unit(s)));
    EXPECT_EQ(first_block(record_json("countertemporal_shift")).at("targetable_within").at("in"), 18);
}

TEST(AR_ReactiveSubroutines, ACanoptekUnitWithin8OfAnEnemyThatMovedMakesANormalMoveOf6) {
    GameState gs = at(necrons_battle("Canoptek Court", {scarabs(), warriors()}), Stage::MoveUnits, Side::B);
    const UnitId s = id_of(gs, Side::A, "Canoptek Scarab Swarm");
    const UnitId w = id_of(gs, Side::A, "Warrior w/ gauss flayer");
    const UnitId g = id_of(gs, Side::B, "Termagants");
    row_at(unit_with(gs, Side::B, "Termagants"), 30, 30, 1);
    const Model anchor = unit_with(gs, Side::B, "Termagants").models.front();
    row_below(unit_with(gs, Side::A, "Canoptek Scarab Swarm"), anchor, 5.0f);
    row_below(unit_with(gs, Side::A, "Warrior w/ gauss flayer"), anchor, 5.0f);
    for (const MoveType t : {MoveType::Normal, MoveType::Advance, MoveType::FallBack}) {
        StratagemMoment m = moment(WindowTiming::AfterMoveEnded, g);
        m.move = t;
        EXPECT_EQ(use_problem(gs, Side::A, "REACTIVE SUBROUTINES", m, s), "");
    }
    StratagemMoment m = moment(WindowTiming::AfterMoveEnded, g);
    m.move = MoveType::Normal;
    EXPECT_TRUE(refused_for(use_problem(gs, Side::A, "REACTIVE SUBROUTINES", m, w), "its keywords"));
    // WHEN: your opponent's Movement phase only.
    EXPECT_FALSE(when_now(at(gs, Stage::MoveUnits, Side::A), "REACTIVE SUBROUTINES", m));
    EXPECT_FALSE(when_now(at(gs, Stage::Shoot, Side::B), "REACTIVE SUBROUTINES", m));
    // TARGET: within 8" of that enemy unit; a Normal move needs it unengaged (09.05).
    row_below(unit_with(gs, Side::A, "Canoptek Scarab Swarm"), anchor, 10.0f);
    EXPECT_TRUE(refused_for(use_problem(gs, Side::A, "REACTIVE SUBROUTINES", m, s), "within 8\""));
    row_below(unit_with(gs, Side::A, "Canoptek Scarab Swarm"), anchor, 1.0f);
    EXPECT_TRUE(refused_for(use_problem(gs, Side::A, "REACTIVE SUBROUTINES", m, s), "unengaged"));
    // EFFECT: a Normal move of up to 6" (the move step, D-152).
    const Json mv = first_block(record_json("reactive_subroutines")).at("move");
    EXPECT_EQ(mv.at("type").get<std::string>(), "normal");
    EXPECT_EQ(mv.at("up_to"), 6);
}

// ==== Hypercrypt Legion ====

TEST(AR_CosmicPrecision, ANonMonsterUnitArrivingIsSetUpMoreThan6FromEnemiesAndCannotCharge) {
    GameState gs = at(necrons_battle("Hypercrypt Legion",
                                     {warriors(), in_reserves(immortals(), 100), in_reserves(nightbringer(), 300)}),
                      Stage::MoveUnits, Side::A, 2);
    ASSERT_EQ(gs.reserves.size(), 2u);
    UnitId monster = gs.reserves.front().id;
    UnitId immortal_unit = gs.reserves.back().id;
    for (const Unit& u : gs.reserves) {
        if (u.models.front().type_name == "Immortal") immortal_unit = u.id;
        if (u.models.front().type_name == "C'tan Shard of the Nightbringer") monster = u.id;
    }
    ASSERT_NE(monster, immortal_unit);
    const UnitId w = id_of(gs, Side::A, "Warrior w/ gauss flayer");
    const StratagemMoment m = moment(WindowTiming::StartOfMoveUnits);
    EXPECT_EQ(use_problem(gs, Side::A, "COSMIC PRECISION", m, immortal_unit), "");
    EXPECT_TRUE(refused_for(use_problem(gs, Side::A, "COSMIC PRECISION", m, monster), "its keywords"));  // a MONSTER
    EXPECT_TRUE(refused_for(use_problem(gs, Side::A, "COSMIC PRECISION", m, w), "Strategic Reserves"));
    // WHEN: your Movement phase, from the second battle round (20.03).
    EXPECT_FALSE(when_now(at(gs, Stage::MoveUnits, Side::A, 1), "COSMIC PRECISION", m));
    EXPECT_FALSE(when_now(at(gs, Stage::MoveUnits, Side::B, 2), "COSMIC PRECISION", m));
    // EFFECT: set up anywhere more than 6" horizontally from every enemy model.
    row_at(unit_with(gs, Side::B, "Termagants"), 30, 36, 1);
    ASSERT_TRUE(use(gs, "COSMIC PRECISION", {immortal_unit}));
    settle(gs);
    const std::optional<PendingDecision> d = detail::triggered_rule_decision(gs);
    ASSERT_TRUE(d.has_value());
    ASSERT_TRUE(std::holds_alternative<decision::SetUpByRule>(d->kind));
    const Unit* waiting = find_undeployed(gs, immortal_unit);
    ASSERT_NE(waiting, nullptr);
    const auto row = [&waiting](float y_in) {
        action::DeployUnit a{waiting->id, {}};
        float x = in(25.0f);
        for (const Model& md : waiting->models) {
            a.models.push_back(ModelPlacement{md.id, Position{x, in(y_in), 0.0f}, 0.0f});
            x += in(1.5f);
        }
        return a;
    };
    EXPECT_FALSE(set_up_problems(gs, Side::A, row(31.0f)).empty());  // within 6" of the Termagants
    const action::DeployUnit far = row(22.0f);                         // about 13" away
    const std::vector<std::string> why = set_up_problems(gs, Side::A, far);
    EXPECT_TRUE(why.empty()) << why.front();
    detail::Events events;
    detail::rule_set_up(gs, Side::A, far, events);
    settle(gs);
    const Unit* placed = gs.find_unit(immortal_unit);
    ASSERT_NE(placed, nullptr);
    EXPECT_TRUE(placed->turn_flags.set_up_this_turn);
    // RESTRICTIONS: not eligible to declare a charge this turn.
    EXPECT_TRUE(record_ineligible(gs, *placed, true));
    EXPECT_FALSE(record_ineligible(gs, *gs.find_unit(w), true));
}

TEST(AR_QuantumDeflection, ANecronsVehicleTheAttacksTargetHasA4PlusInvulnerableSave) {
    GameState gs = at(necrons_battle("Hypercrypt Legion", {spyders(), warriors()}), Stage::Shoot, Side::B);
    const UnitId s = id_of(gs, Side::A, "Canoptek Spyder");
    const UnitId w = id_of(gs, Side::A, "Warrior w/ gauss flayer");
    const UnitId g = id_of(gs, Side::B, "Termagants");
    aim(gs, g, {s, w});
    const StratagemMoment m = moment(WindowTiming::AfterTargetsSelected, g);
    EXPECT_EQ(use_problem(gs, Side::A, "QUANTUM DEFLECTION", m, s), "");
    EXPECT_TRUE(refused_for(use_problem(gs, Side::A, "QUANTUM DEFLECTION", m, w), "its keywords"));
    // WHEN: your opponent's Shooting phase or the Fight phase.
    EXPECT_FALSE(when_now(at(gs, Stage::Shoot, Side::A), "QUANTUM DEFLECTION", m));
    EXPECT_TRUE(when_now(at(gs, Stage::Fight, Side::A), "QUANTUM DEFLECTION", m));
    EXPECT_TRUE(when_now(at(gs, Stage::Fight, Side::B), "QUANTUM DEFLECTION", m));
    const Unit& before = *gs.find_unit(s);
    EXPECT_EQ(invuln_save_characteristic(gs, before, before.models.front()), std::nullopt);
    EXPECT_FALSE(use(gs, "QUANTUM DEFLECTION", {s}));
    const Unit& after = *gs.find_unit(s);
    EXPECT_EQ(invuln_save_characteristic(gs, after, after.models.front()), std::optional<int>(4));
    const Unit& other = *gs.find_unit(w);
    EXPECT_EQ(invuln_save_characteristic(gs, other, other.models.front()), std::nullopt);
}

TEST(AR_ArisenTyrant, HitRollsOfOneReRolledOrAnyHitRollTheTurnTheUnitIsSetUp) {
    GameState gs = necrons_battle("Hypercrypt Legion", {warriors(), leading(bearing(geomancer(), "Arisen Tyrant", "Geomancer")), immortals()},
                                  {termagants()}, "Arisen Tyrant");
    Unit& u = unit_with(gs, Side::A, "Geomancer");
    ASSERT_FALSE(u.attached.empty());
    const UnitId uid = u.id;
    // The bearer's unit (the Warriors it leads too): a Hit roll of 1 re-rolled, not a decision.
    std::vector<RuleBlockRef> refs = own_refs(gs, *gs.find_unit(uid), "Arisen Tyrant", RecordRoll::Hit);
    ASSERT_EQ(refs.size(), 1u);
    EXPECT_EQ(refs.front().effect, 0u);
    EXPECT_EQ(std::get<RecordReroll>(record_block(gs, refs.front())).dice, RecordDice::Ones);
    EXPECT_FALSE(roll_rule_optional(gs, refs.front()));
    // Set up on the battlefield this turn: the Hit roll instead, the roller's choice.
    gs.find_unit(uid)->turn_flags.set_up_this_turn = true;
    refs = own_refs(gs, *gs.find_unit(uid), "Arisen Tyrant", RecordRoll::Hit);
    ASSERT_EQ(refs.size(), 1u);
    EXPECT_EQ(refs.front().effect, 1u);
    EXPECT_EQ(std::get<RecordReroll>(record_block(gs, refs.front())).dice, RecordDice::Any);
    EXPECT_TRUE(roll_rule_optional(gs, refs.front()));
    // Another unit has neither.
    EXPECT_TRUE(own_refs(gs, unit_with(gs, Side::A, "Immortal"), "Arisen Tyrant", RecordRoll::Hit).empty());
}

TEST(AR_HyperspatialTransferNode, TheBearersUnitAdvancesSixInchesWithoutARoll) {
    GameState gs = necrons_battle("Hypercrypt Legion",
                                  {warriors(), leading(bearing(geomancer(), "Hyperspatial Transfer Node", "Geomancer")), immortals()},
                                  {termagants()}, "Hyperspatial Transfer Node");
    const std::optional<RecordAdvanceInstead> a = record_advance_instead(gs, unit_with(gs, Side::A, "Geomancer"));
    ASSERT_TRUE(a.has_value());
    EXPECT_EQ(a->inches, 6);
    EXPECT_EQ(a->record, record_index(gs, "Hyperspatial Transfer Node"));
    EXPECT_FALSE(record_advance_instead(gs, unit_with(gs, Side::A, "Immortal")).has_value());
}

TEST(AR_OsteoclaveFulcrum, ModelsInTheBearersUnitHaveDeepStrike) {
    GameState gs = necrons_battle("Hypercrypt Legion",
                                  {warriors(), leading(bearing(geomancer(), "Osteoclave Fulcrum", "Geomancer")), immortals()},
                                  {termagants()}, "Osteoclave Fulcrum");
    EXPECT_TRUE(has_deep_strike(unit_with(gs, Side::A, "Geomancer")));  // every model: the Warriors' too (24.09)
    EXPECT_FALSE(has_deep_strike(unit_with(gs, Side::A, "Immortal")));
}

// ==== Canoptek Court's enhancements ====

TEST(AR_Autodivinator, EachTimeTheOpponentGainsACpA2PlusGainsOne) {
    GameState gs = at(necrons_battle("Canoptek Court", {bearing(geomancer(), "Autodivinator", "Geomancer")}, {termagants()},
                                     "Autodivinator"),
                      Stage::EndOfCommandPhase, Side::B);
    detail::Trigger theirs;
    theirs.kind = RecordTrigger::OpponentGainsCp;
    theirs.gained_by = Side::B;
    const std::vector<TriggeredRule> rules = heard(gs, theirs, "Autodivinator");
    ASSERT_EQ(rules.size(), 1u);
    for (const int face : {1, 2}) {
        SCOPED_TRACE(face);
        GameState g = gs;
        g.command_points = {1, 1};
        resolve_alone(g, rules.front(), {face});
        EXPECT_EQ(g.command_points[0], face >= 2 ? 2 : 1);
        EXPECT_EQ(g.command_points[1], 1);
    }
    // Its own player's CP is not heard.
    detail::Trigger ours = theirs;
    ours.gained_by = Side::A;
    EXPECT_TRUE(heard(gs, ours, "Autodivinator").empty());
}

TEST(AR_DimensionalSanctum, ModelsInTheBearersUnitHaveInfiltrators) {
    GameState gs = necrons_battle("Canoptek Court",
                                  {warriors(), leading(bearing(geomancer(), "Dimensional Sanctum", "Geomancer")), immortals()},
                                  {termagants()}, "Dimensional Sanctum");
    EXPECT_TRUE(has_infiltrators(unit_with(gs, Side::A, "Geomancer")));  // every model: the Warriors' too (24.20)
    EXPECT_FALSE(has_infiltrators(unit_with(gs, Side::A, "Immortal")));
}

// ==== Cryptek Conclave ====

TEST(AR_MolecularTargeting, ModifiersToBsWsAndHitIgnoredAndToWoundWithACryptek) {
    GameState gs = at(necrons_battle("Cryptek Conclave", {warriors(), leading(geomancer()), immortals()}), Stage::Shoot, Side::A);
    const UnitId w = id_of(gs, Side::A, "Geomancer");
    const UnitId i = id_of(gs, Side::A, "Immortal");
    const StratagemMoment m = moment(WindowTiming::AfterSelectedToShoot, w);
    EXPECT_EQ(use_problem(gs, Side::A, "MOLECULAR TARGETING", m, w), "");
    EXPECT_TRUE(refused_for(use_problem(gs, Side::A, "MOLECULAR TARGETING", m, i), "the unit its WHEN is about"));
    // WHEN: your Shooting phase or the Fight phase.
    EXPECT_FALSE(when_now(at(gs, Stage::Shoot, Side::B), "MOLECULAR TARGETING", m));
    EXPECT_TRUE(when_now(at(gs, Stage::Fight, Side::B), "MOLECULAR TARGETING", moment(WindowTiming::AfterSelectedToFight, w)));
    EXPECT_FALSE(ignores(gs, *gs.find_unit(w), ModifiedValue::HitRoll));
    EXPECT_FALSE(use(gs, "MOLECULAR TARGETING", {w}));
    // With a CRYPTEK (the Geomancer leading the Warriors, 19.03): BS, WS, the Hit roll and the Wound roll.
    for (const ModifiedValue v : {ModifiedValue::Skill, ModifiedValue::HitRoll, ModifiedValue::WoundRoll}) {
        EXPECT_TRUE(ignores(gs, *gs.find_unit(w), v));
    }
    // Without one: not the Wound roll.
    in_force(gs, "MOLECULAR TARGETING", i, 0);
    in_force(gs, "MOLECULAR TARGETING", i, 1);
    EXPECT_TRUE(ignores(gs, *gs.find_unit(i), ModifiedValue::HitRoll));
    EXPECT_TRUE(ignores(gs, *gs.find_unit(i), ModifiedValue::Skill));
    EXPECT_FALSE(ignores(gs, *gs.find_unit(i), ModifiedValue::WoundRoll));
    // BS with the Hit roll, WS on its own (each Skill block names its weapon type).
    const RuleRecord r = parsed("molecular_targeting");
    EXPECT_EQ(std::get<RecordIgnoreModifiers>(r.effects.at(0).blocks.at(0)).skill, std::optional<WeaponKind>(WeaponKind::Ranged));
    EXPECT_EQ(std::get<RecordIgnoreModifiers>(r.effects.at(0).blocks.at(1)).skill, std::optional<WeaponKind>(WeaponKind::Melee));
}

TEST(AR_MicroscarabSwarm, ACryptekLeadingWarriorsHas5PlusOrImmortals4PlusInvulnerable) {
    for (const bool led_warriors : {true, false}) {
        SCOPED_TRACE(led_warriors);
        GameState gs = at(necrons_battle("Cryptek Conclave", {led_warriors ? warriors() : immortals(), leading(geomancer())}),
                          Stage::Shoot, Side::B);
        const UnitId u = id_of(gs, Side::A, "Geomancer");
        const UnitId g = id_of(gs, Side::B, "Termagants");
        aim(gs, g, {u});
        const StratagemMoment m = moment(WindowTiming::AfterTargetsSelected, g);
        EXPECT_EQ(use_problem(gs, Side::A, "MICROSCARAB SWARM", m, u), "");
        EXPECT_FALSE(use(gs, "MICROSCARAB SWARM", {u}));
        const Unit& after = *gs.find_unit(u);
        for (const Model& md : after.models) {
            EXPECT_EQ(invuln_save_characteristic(gs, after, md), std::optional<int>(led_warriors ? 5 : 4)) << md.type_name;
        }
    }
    // TARGET: a CRYPTEK INFANTRY unit (Warriors without a Cryptek are not); WHEN: the opponent's Shooting phase or the
    // Fight phase.
    GameState gs = at(necrons_battle("Cryptek Conclave", {warriors()}), Stage::Shoot, Side::B);
    const UnitId w = id_of(gs, Side::A, "Warrior w/ gauss flayer");
    const UnitId g = id_of(gs, Side::B, "Termagants");
    aim(gs, g, {w});
    const StratagemMoment m = moment(WindowTiming::AfterTargetsSelected, g);
    EXPECT_TRUE(refused_for(use_problem(gs, Side::A, "MICROSCARAB SWARM", m, w), "its keywords"));
    EXPECT_FALSE(when_now(at(gs, Stage::Shoot, Side::A), "MICROSCARAB SWARM", m));
    EXPECT_TRUE(when_now(at(gs, Stage::Fight, Side::A), "MICROSCARAB SWARM", m));
    // A Cryptek alone: neither keyword, no save.
    GameState alone = at(necrons_battle("Cryptek Conclave", {geomancer()}), Stage::Shoot, Side::B);
    const UnitId c = id_of(alone, Side::A, "Geomancer");
    const UnitId their = id_of(alone, Side::B, "Termagants");
    aim(alone, their, {c});
    EXPECT_EQ(use_problem(alone, Side::A, "MICROSCARAB SWARM", moment(WindowTiming::AfterTargetsSelected, their), c), "");
    EXPECT_FALSE(use(alone, "MICROSCARAB SWARM", {c}));
    const Unit& geo = *alone.find_unit(c);
    EXPECT_EQ(invuln_save_characteristic(alone, geo, geo.models.front()), std::nullopt);
}

TEST(AR_GauntletOfCompression, RangedWeaponsOfTheBearersUnitHavePlus6Range) {
    GameState gs = necrons_battle("Cryptek Conclave",
                                  {immortals(), leading(bearing(geomancer(), "Gauntlet of Compression", "Geomancer")), warriors()},
                                  {termagants()}, "Gauntlet of Compression");
    Unit& u = unit_with(gs, Side::A, "Geomancer");
    Model& imm = model_of(unit_with(gs, Side::A, "Geomancer"), "Immortal");
    EXPECT_EQ(record_weapon_range_mm(gs, u, imm, weapon_of(imm, "Gauss blaster")), std::optional<float>(in(30.0f)));
    EXPECT_EQ(record_weapon_range_mm(gs, u, imm, weapon_of(imm, "Close combat weapon")), std::nullopt);  // melee
    Model& geo = model_of(unit_with(gs, Side::A, "Geomancer"), "Geomancer");
    EXPECT_EQ(record_weapon_range_mm(gs, u, geo, weapon_of(geo, "Tremorglaive")), std::optional<float>(in(24.0f)));
    Unit& other = unit_with(gs, Side::A, "Warrior w/ gauss flayer");
    const Model& warrior = other.models.front();
    EXPECT_EQ(record_weapon_range_mm(gs, other, warrior, weapon_of(warrior, "Gauss flayer")),
              weapon_of(warrior, "Gauss flayer").range_mm);  // another unit's: as on its datasheet
}

TEST(AR_GraviticBolas, AfterTheBearerShootsAUnitItHitIsPinnedUntilYourNextTurn) {
    GameState gs = at(necrons_battle("Cryptek Conclave", {warriors(), leading(bearing(geomancer(), "Gravitic Bolas", "Geomancer"))},
                                     {termagants(), carnifex()}, "Gravitic Bolas"),
                      Stage::Shoot, Side::A);
    Unit& u = unit_with(gs, Side::A, "Geomancer");
    const UnitId uid = u.id;
    const ModelId geo = model_of(u, "Geomancer").id;
    const ModelId warrior = model_of(u, "Warrior w/ gauss flayer").id;
    const UnitId gants = id_of(gs, Side::B, "Termagants");
    const UnitId fex = id_of(gs, Side::B, "Carnifex");
    const int gants_charge = record_charge_bonus(gs, *gs.find_unit(gants), {});
    const int fex_charge = record_charge_bonus(gs, *gs.find_unit(fex), {});
    // The bearer hit the Termagants, a Warrior the Carnifex: only the bearer's hits count.
    detail::Trigger t;
    t.kind = RecordTrigger::HasShot;
    t.unit = uid;
    t.shooters = {geo, warrior};
    t.hits = {{geo, gants}, {warrior, fex}};
    const std::vector<TriggeredRule> rules = heard(gs, t, "Gravitic Bolas");
    ASSERT_EQ(rules.size(), 1u);
    EXPECT_EQ(rules.front().candidates, std::vector<UnitId>{gants});
    // Resolved alone (the trigger's other listeners left out): its selection, then the pin.
    gs.flow.rule_queue.clear();
    gs.flow.rule_queue.push_back(QueuedRule{std::nullopt, rules.front(), false});
    settle(gs);
    const std::optional<PendingDecision> d = detail::triggered_rule_decision(gs);
    ASSERT_TRUE(d.has_value());
    const auto* select = std::get_if<decision::SelectRuleTargets>(&d->kind);
    ASSERT_NE(select, nullptr);
    EXPECT_EQ(select->record, record_index(gs, "Gravitic Bolas"));
    EXPECT_EQ(select->candidates, std::vector<UnitId>{gants});
    EXPECT_EQ(select->count, 1);
    detail::Events events;
    ScriptedDice none{std::vector<int>{}};
    detail::apply_details(gs, Side::A, action::SelectRuleTargets{{gants}}, none, events);
    settle(gs);
    EXPECT_FALSE(detail::triggered_rules_pending(gs));
    // Pinned: -2 to its Move characteristic and to its Charge rolls; the Carnifex is not.
    const Unit& g = *gs.find_unit(gants);
    EXPECT_EQ(record_shift(gs, g, g.models.front(), ModifiedValue::Move, "Gravitic Bolas"), -2);
    EXPECT_EQ(record_charge_bonus(gs, g, {}), gants_charge - 2);
    const Unit& c = *gs.find_unit(fex);
    EXPECT_EQ(record_shift(gs, c, c.models.front(), ModifiedValue::Move, "Gravitic Bolas"), 0);
    EXPECT_EQ(record_charge_bonus(gs, c, {}), fex_charge);
    // Until the start of your next turn; never a TITANIC unit.
    const RuleRecord r = parsed("gravitic_bolas");
    EXPECT_EQ(r.effects.front().lifetime, RuleLifetime::UntilYourNextTurn);
    EXPECT_TRUE(r.effects.front().trigger->bearer);
    EXPECT_EQ(first_block(record_json("gravitic_bolas")).at("select").at("units").at("not_keywords"), Json::array({"TITANIC"}));
}

TEST(AR_QuantumAbacus, EachTimeAStratagemTargetsTheUnitA4PlusGainsOnePlusOneOnAnObjective) {
    GameState gs = necrons_battle("Cryptek Conclave", {bearing(geomancer(), "Quantum Abacus", "Geomancer")}, {termagants()},
                                  "Quantum Abacus");
    const UnitId u = id_of(gs, Side::A, "Geomancer");
    detail::Trigger t;
    t.kind = RecordTrigger::StratagemTargets;
    t.unit = u;
    const std::vector<TriggeredRule> rules = heard(gs, t, "Quantum Abacus");
    ASSERT_EQ(rules.size(), 1u);
    // Away from every objective: a 4+.
    for (const int face : {3, 4}) {
        SCOPED_TRACE(face);
        GameState g = gs;
        g.command_points = {1, 1};
        resolve_alone(g, rules.front(), {face});
        EXPECT_EQ(g.command_points[0], face >= 4 ? 2 : 1);
    }
    // Within range of an objective: +1 (a 3 is enough, a 2 is not).
    ObjectiveArea o;
    o.name = "Abacus";
    o.centre = gs.find_unit(u)->models.front().position;
    o.diameter_mm = in(4.0f);
    o.vp = {1, 1};
    if (!gs.mission) gs.mission.emplace();
    gs.mission->objectives.push_back(o);
    for (const int face : {2, 3}) {
        SCOPED_TRACE(face);
        GameState g = gs;
        g.command_points = {1, 1};
        resolve_alone(g, rules.front(), {face});
        EXPECT_EQ(g.command_points[0], face >= 3 ? 2 : 1);
    }
}

// ==== Cursed Legion ====

TEST(AR_MethodicalMurder, TheUnitsWeaponsHaveSustainedHits1) {
    GameState gs = at(necrons_battle("Cursed Legion", {skorpekhs(), doomsday_ark()}), Stage::Fight, Side::A);
    const UnitId s = id_of(gs, Side::A, "Skorpekh Destroyer");
    const UnitId ark = id_of(gs, Side::A, "Doomsday Ark");
    EXPECT_EQ(use_problem(gs, Side::A, "METHODICAL MURDER", moment(WindowTiming::AfterSelectedToFight, s), s), "");
    // Excluding MONSTER and VEHICLE units.
    EXPECT_NE(use_problem(gs, Side::A, "METHODICAL MURDER", moment(WindowTiming::AfterSelectedToFight, ark), ark), "");
    // WHEN: your Shooting phase or the Fight phase.
    EXPECT_TRUE(when_now(at(gs, Stage::Shoot, Side::A), "METHODICAL MURDER", moment(WindowTiming::AfterSelectedToShoot, s)));
    EXPECT_FALSE(when_now(at(gs, Stage::Shoot, Side::B), "METHODICAL MURDER", moment(WindowTiming::AfterSelectedToShoot, s)));
    const Unit& before = *gs.find_unit(s);
    EXPECT_FALSE(sustained_hits(gs, before, before.models.front(), "Skorpekh hyperphase weapons"));
    EXPECT_FALSE(use(gs, "METHODICAL MURDER", {s}));
    const Unit& after = *gs.find_unit(s);
    EXPECT_TRUE(sustained_hits(gs, after, after.models.front(), "Skorpekh hyperphase weapons"));
    EXPECT_EQ(first_block(record_json("methodical_murder")).at("grant").at("weapon_ability").get<std::string>(),
              "Sustained Hits 1");
}

TEST(AR_ImageOfDeath, AttacksAtADestroyerCultUnitTheAttacksTargetHaveMinusOneToHit) {
    GameState gs = at(necrons_battle("Cursed Legion", {skorpekhs(), warriors()}), Stage::Shoot, Side::B);
    const UnitId s = id_of(gs, Side::A, "Skorpekh Destroyer");
    const UnitId w = id_of(gs, Side::A, "Warrior w/ gauss flayer");
    const UnitId g = id_of(gs, Side::B, "Termagants");
    aim(gs, g, {s, w});
    const StratagemMoment m = moment(WindowTiming::AfterTargetsSelected, g);
    EXPECT_EQ(use_problem(gs, Side::A, "IMAGE OF DEATH", m, s), "");
    EXPECT_TRUE(refused_for(use_problem(gs, Side::A, "IMAGE OF DEATH", m, w), "its keywords"));
    EXPECT_FALSE(when_now(at(gs, Stage::Shoot, Side::A), "IMAGE OF DEATH", m));
    EXPECT_TRUE(when_now(at(gs, Stage::Fight, Side::A), "IMAGE OF DEATH", m));
    row_at(unit_with(gs, Side::A, "Skorpekh Destroyer"), 30, 10);
    row_at(unit_with(gs, Side::A, "Warrior w/ gauss flayer"), 40, 10);
    row_at(unit_with(gs, Side::B, "Termagants"), 30, 20, 1);
    const auto hit_modifier = [&gs](UnitId target) {
        return attack_profile(gs, unit_with(gs, Side::B, "Termagants").models.front(), "Fleshborer", *gs.find_unit(target),
                              kShooting)
            .hit_modifier;
    };
    const int at_skorpekhs = hit_modifier(s);
    const int at_warriors = hit_modifier(w);
    EXPECT_FALSE(use(gs, "IMAGE OF DEATH", {s}));
    EXPECT_EQ(hit_modifier(s), at_skorpekhs - 1);
    EXPECT_EQ(hit_modifier(w), at_warriors);  // not the attacks at another unit
}

TEST(AR_DestroyerAnkh, TheBearerIsDestroyerCultWithPlus2MeleeAAndItsUnitPlus2M) {
    GameState gs = necrons_battle("Cursed Legion", {immortals(), leading(bearing(overlord(), "Destroyer Ankh", "Overlord")), warriors()},
                                  {termagants()}, "Destroyer Ankh");
    Unit& u = unit_with(gs, Side::A, "Overlord");
    ASSERT_FALSE(u.attached.empty());
    Model& lord = model_of(u, "Overlord");
    Model& imm = model_of(u, "Immortal");
    EXPECT_TRUE(model_has_keyword(u, lord, "DESTROYER CULT"));
    EXPECT_FALSE(model_has_keyword(u, imm, "DESTROYER CULT"));
    EXPECT_TRUE(has_keyword(u, "DESTROYER CULT"));  // the unit has its models' keywords (19.03)
    const WeaponProfile blade = weapon_of(lord, "Overlord's blade");
    EXPECT_EQ(record_weapon_attacks(gs, u, lord, blade), std::optional<DiceExpr>(DiceExpr::fixed(blade.attacks.fixed_value() + 2)));
    EXPECT_FALSE(record_weapon_attacks(gs, u, lord, weapon_of(lord, "Tachyon arrow")).has_value());  // ranged
    EXPECT_FALSE(record_weapon_attacks(gs, u, imm, weapon_of(imm, "Close combat weapon")).has_value());  // not the bearer
    EXPECT_EQ(record_shift(gs, u, lord, ModifiedValue::Move, "Destroyer Ankh"), 2);
    EXPECT_EQ(record_shift(gs, u, imm, ModifiedValue::Move, "Destroyer Ankh"), 2);
    Unit& other = unit_with(gs, Side::A, "Warrior w/ gauss flayer");
    EXPECT_EQ(record_shift(gs, other, other.models.front(), ModifiedValue::Move, "Destroyer Ankh"), 0);
}

TEST(AR_MarkOfTheNekrosor, ModelsInTheBearersUnitHavePlusOneToHit) {
    GameState gs = necrons_battle("Cursed Legion",
                                  {skorpekhs(), leading(bearing(skorpekh_lord(), "Mark of the Nekrosor", "Skorpekh Lord")), warriors()},
                                  {termagants()}, "Mark of the Nekrosor");
    Unit& u = unit_with(gs, Side::A, "Skorpekh Lord");
    ASSERT_FALSE(u.attached.empty());
    EXPECT_EQ(record_shift(gs, u, model_of(u, "Skorpekh Lord"), ModifiedValue::HitRoll, "Mark of the Nekrosor"), 1);
    EXPECT_EQ(record_shift(gs, u, model_of(u, "Skorpekh Destroyer"), ModifiedValue::HitRoll, "Mark of the Nekrosor"), 1);
    Unit& other = unit_with(gs, Side::A, "Warrior w/ gauss flayer");
    EXPECT_EQ(record_shift(gs, other, other.models.front(), ModifiedValue::HitRoll, "Mark of the Nekrosor"), 0);
}

TEST(AR_Murdermind, TheBearerIsDestroyerCultWithPlus3M) {
    GameState gs = necrons_battle("Cursed Legion", {immortals(), leading(bearing(geomancer(), "Murdermind", "Geomancer"))},
                                  {termagants()}, "Murdermind");
    Unit& u = unit_with(gs, Side::A, "Geomancer");
    ASSERT_FALSE(u.attached.empty());
    Model& geo = model_of(u, "Geomancer");
    Model& imm = model_of(u, "Immortal");
    EXPECT_TRUE(model_has_keyword(u, geo, "DESTROYER CULT"));
    EXPECT_FALSE(model_has_keyword(u, imm, "DESTROYER CULT"));
    EXPECT_EQ(record_shift(gs, u, geo, ModifiedValue::Move, "Murdermind"), 3);
    EXPECT_EQ(record_shift(gs, u, imm, ModifiedValue::Move, "Murdermind"), 0);
    // The unit has the keyword (19.03): Image of Death can target it.
    GameState shoot = at(gs, Stage::Shoot, Side::B);
    const UnitId uid = id_of(shoot, Side::A, "Geomancer");
    const UnitId g = id_of(shoot, Side::B, "Termagants");
    aim(shoot, g, {uid});
    EXPECT_EQ(use_problem(shoot, Side::A, "IMAGE OF DEATH", moment(WindowTiming::AfterTargetsSelected, g), uid), "");
}
