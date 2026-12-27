// M204 (D-234): death, transports and rolls (D-230's SD1, DD1, FD1, EM1, AR1 and RS1): a Deadly Demise on an N+ instead
// of a 6 (its own, a destroying weapon's, a stratagem's with a modifier) and a model destroyed without one; a model kept
// in play to shoot once the attacking unit's attacks are resolved (at the destroyer or any target, by normal shooting,
// in the opponent's Shooting phase), a model set back up with D3 wounds; transport spaces within some TRANSPORTs, a
// weapon counting as N models' for Firing Deck (24.14), a model embarking as if INFANTRY (18.01), OC per models embarked;
// a rule's embark of 18.02's form within a TRANSPORT of a filter, a disembark after the TRANSPORT Advanced (18.04), a
// secure step from the TRANSPORT; a roll's successes capped by battle size and a pool of one D6 per model of the unit
// suffering them; an ingress move wholly within 8" of a battlefield edge (20.04). No shipped record has these forms until
// M208 and M209, so the tests use test-only records (tests/data/rules/d234_*.json).

#include <gtest/gtest.h>

#include <algorithm>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/dice/dice.hpp"
#include "core/engine/engine.hpp"
#include "core/engine/internal.hpp"
#include "core/geometry/oval.hpp"
#include "core/rules/characteristics.hpp"
#include "core/rules/record_effects.hpp"
#include "core/serialization/engine_json.hpp"
#include "core/serialization/json.hpp"
#include "core/state/game_state.hpp"
#include "core/state/queries.hpp"
#include "core/state/reserves.hpp"
#include "core/state/rule_record.hpp"
#include "core/state/transports.hpp"
#include "support/army_fixtures.hpp"
#include "support/army_rules_helpers.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::test;
using Json = nlohmann::json;

namespace {

Json legionaries(float x = 30.0f) {
    return unit_json("chaos_chaos_space_marines/legionaries.json",
                     {{"Aspiring Champion", 1, {"Close combat weapon", "Bolt pistol", "Boltgun"}},
                      {"Legionary w/ boltgun", 4, {"Boltgun", "Bolt pistol", "Close combat weapon"}}},
                     x);
}
Json termagants(float x = 20.0f) {
    return unit_json("tyranids/termagants.json", {{"Termagants", 10, {"Fleshborer", "Chitinous claws and teeth"}}}, x);
}
Json rhino(float x = 10.0f) {
    return unit_json("chaos_chaos_space_marines/chaos_rhino.json", {{"Chaos Rhino", 1, {"Armoured tracks", "Combi-bolter"}}},
                     x);
}
Json helbrute(float x = 45.0f) {
    return unit_json("chaos_chaos_space_marines/helbrute.json",
                     {{"Helbrute", 1, {"Helbrute fist", "Twin heavy bolter"}}}, x);
}
Json havocs(float x = 45.0f) {
    return unit_json("chaos_chaos_space_marines/havocs.json",
                     {{"Havoc Champion", 1, {"Astartes chainsword", "Flamer"}},
                      {"Havoc w/ lascannon", 4, {"Havoc lascannon", "Close combat weapon"}}},
                     x);
}
Json embarked_in(Json unit, std::size_t transport) {
    unit.erase("formation");
    unit["embarked_in"] = transport;
    return unit;
}

struct Rec {
    Side side;
    std::string name;
    std::vector<std::string> units;
};
Rec A(const std::string& name, std::vector<std::string> units = {"Legionaries"}) { return Rec{Side::A, name, std::move(units)}; }

// Side A's and side B's units with army rules on, none of the stock lists' records and the test records named.
Json scenario_with(const std::vector<Json>& a, const std::vector<Json>& b, const std::vector<Rec>& records) {
    Json scenario = small_battle(a, b);
    scenario["points_limit"] = 2000;
    scenario["first_turn"] = "A";
    add_army_rules(scenario, csm_strike_force(), tyranids_strike_force(), stock_factions(), stock_resolver());
    ArmyRulesState rules = scenario.at("army_rules").get<ArmyRulesState>();
    for (SideInventory& side : rules.sides) {
        for (InventoryRule& r : side.rules) {
            if (r.status != RuleStatus::Record && r.status != RuleStatus::HandWritten) continue;
            r.status = RuleStatus::NotApplied;
            r.reason = "D-147: no record yet";
        }
    }
    rules.records.clear();
    scenario["army_rules"] = rules;
    for (const Rec& r : records) add_test_record(scenario, r.side, r.name, r.units);
    return scenario;
}

struct Battle {
    GameState gs;
    UnitId legion;
    UnitId gants;
};
// Legionaries 12" south of ten Termagants, with `more_a` beside them.
Battle battle(const std::vector<Rec>& records, std::vector<Json> more_a = {}) {
    std::vector<Json> a{legionaries()};
    a.insert(a.end(), more_a.begin(), more_a.end());
    Battle out{build(scenario_with(a, {termagants()}, records)), {}, {}};
    Unit& t = unit_with(out.gs, Side::B, "Termagants");
    Unit& l = unit_with(out.gs, Side::A, "Aspiring Champion");
    row_at(t, 20, 30, +1);
    row_below(l, t.models.front(), 12.0f);
    out.legion = l.id;
    out.gants = t.id;
    return out;
}

// Legionaries embarked within a Chaos Rhino (side A), ten Termagants (side B).
struct Ride {
    GameState gs;
    UnitId legion;
    UnitId rhino;
};
Ride ride(const std::vector<Rec>& records, std::vector<Json> more_a = {}) {
    std::vector<Json> a{embarked_in(legionaries(), 1), rhino(30.0f)};
    a.insert(a.end(), more_a.begin(), more_a.end());
    Ride out{build(scenario_with(a, {termagants()}, records)), {}, {}};
    out.legion = out.gs.embarked.at(0).unit.id;
    out.rhino = unit_with(out.gs, Side::A, "Chaos Rhino").id;
    return out;
}

std::uint32_t record_index(const GameState& gs, const std::string& name) {
    for (std::uint32_t i = 0; i < gs.army_rules->records.size(); ++i) {
        if (record_name(gs, i) == name) return i;
    }
    throw std::logic_error("no record " + name);
}

// A datasheet ability's record of these effects.
Json sheet_record(const Json& effects) {
    return Json{{"kind", "vibehammer-army-rule"},
                {"source", {{"kind", "datasheet_ability"}, {"datasheet", "d234-x"}, {"name", "X"}, {"hash", "fnv1a64:d234ffffffffffff"}}},
                {"effects", effects}};
}
Json one_block(const Json& block) { return Json::array({{{"who", "unit"}, {"do", Json::array({block})}}}); }

const std::vector<std::string> kRecords{"d234_unstable",  "d234_obliteration", "d234_cascade",   "d234_final_duty",
                                        "d234_officer",   "d234_tough",        "d234_embarking", "d234_compact",
                                        "d234_rapid_strike", "d234_vanguard",  "d234_imposing",  "d234_barrage",
                                        "d234_minefield", "d234_manoeuvrist",  "d234_bold",      "d234_demolition",
                                        "d234_spiteful",  "d234_hasty"};

}  // namespace

// ---- the forms read ----

TEST(D234_Records, EachTestRecordReads) {
    for (const std::string& n : kRecords) EXPECT_NO_THROW((void)test_record(n)) << n;
    const RecordDeadlyDemise d = std::get<RecordDeadlyDemise>(test_record("d234_cascade").effects.front().blocks.front());
    EXPECT_EQ(d.on, 4);
    ASSERT_EQ(d.modifiers.size(), 1u);
    EXPECT_EQ(d.modifiers.front().add, 1);
    const RecordFightOnDeath f = std::get<RecordFightOnDeath>(test_record("d234_officer").effects.front().blocks.front());
    EXPECT_TRUE(f.shoot && f.at_destroyer && f.normal_only && f.shooting_phase);
    EXPECT_EQ(f.on, 2);
    const RecordSetBackUp s = std::get<RecordSetBackUp>(test_record("d234_tough").effects.front().blocks.front());
    ASSERT_TRUE(s.wounds_dice.has_value());
    EXPECT_EQ(to_string(*s.wounds_dice), "D3");
    const RecordRollStep r = std::get<RecordRollStep>(test_record("d234_barrage").effects.front().steps.front());
    EXPECT_EQ(r.max_successes, 2);
    EXPECT_EQ(r.max_successes_strike_force, 3);
    const RecordPool p = std::get<RecordPool>(test_record("d234_minefield").effects.front().steps.front());
    EXPECT_EQ(p.per, RecordPoolPer::TargetModel);
    const RecordEmbarkStep e = std::get<RecordEmbarkStep>(test_record("d234_manoeuvrist").effects.front().steps.front());
    EXPECT_EQ(e.within_in, 3);
    EXPECT_TRUE(e.transports.has_value());
    EXPECT_TRUE(std::get<RecordSecure>(test_record("d234_bold").effects.front().steps.front()).from_transport);
    EXPECT_TRUE(std::get<RecordDestroyModel>(test_record("d234_demolition").effects.front().steps.front()).no_deadly_demise);
    const RecordSetUpPermission u = std::get<RecordSetUpPermission>(test_record("d234_imposing").effects.front().blocks.front());
    EXPECT_EQ(u.edge_in, 8);
    EXPECT_EQ(u.more_than_in, 6);
}

TEST(D234_Records, MalformedFormsAreRefused) {
    for (const Json& block : {Json{{"deadly_demise", {{"on", 6}}}}, Json{{"deadly_demise", {{"on", 3}, {"automatic", true}}}},
                              Json{{"shoot_on_death", {{"on", 3}, {"at", "closest"}}}},
                              Json{{"transport_spaces", {{"models", {{"types", {"X"}}}}, {"spaces", 2}, {"firing_deck", 5}}}},
                              Json{{"set_up", {{"edge_in", 6}}}}, Json{{"set_up", {{"more_than_in", 6}}}}}) {
        EXPECT_ANY_THROW((void)parse_rule_record(sheet_record(one_block(block)), "x")) << block.dump();
    }
    // A roll's maximum successes is a roll for each unit's that selects them.
    const Json roll{{"roll", {{"on", 5}, {"units", {{"side", "enemy"}}}, {"max_successes", 2},
                              {"do", Json::array({{{"mortal_wounds", {{"dice", 1}, {"units", "each"}}}}})}}}};
    EXPECT_ANY_THROW((void)parse_rule_record(
        sheet_record(Json::array({{{"when", {{"on", "start_of_battle_round"}}}, {"do", Json::array({roll})}}})), "x"));
    // A stratagem's Deadly Demise "on" is a deadly_demise or destroyed moment's.
    Json strat = test_record("d234_cascade").json;
    strat["when"] = Json{{"on", "start_of_turn"}};
    EXPECT_ANY_THROW((void)parse_rule_record(strat, "x"));
}

// ---- DD1 ----

TEST(D234_DeadlyDemise, ItsOwnRuleSucceedsOnA4Plus) {
    Ride r = ride({A("d234_unstable", {"Chaos Rhino"})});
    const Unit before = *r.gs.find_unit(r.rhino);
    EXPECT_EQ(record_deadly_demise_need(r.gs, before, before.models.front(), std::nullopt, ""), 4);
    // Queued with its success (24.08's D6), and its roll's card says so.
    std::vector<GameEvent> events;
    detail::model_removed(r.gs, before, before.models.front(), events);
    ASSERT_FALSE(r.gs.flow.deadly_demises.empty());
    EXPECT_EQ(r.gs.flow.deadly_demises.back().need, 4);
    RollDiceInfo info;
    detail::describe_deadly_demise_roll(r.gs, RollKind::DeadlyDemise, info);
    EXPECT_EQ(info.need, 4);
    // Without the record: a 6.
    Ride plain = ride({});
    const Unit p = *plain.gs.find_unit(plain.rhino);
    detail::model_removed(plain.gs, p, p.models.front(), events);
    EXPECT_EQ(plain.gs.flow.deadly_demises.back().need, 6);
}

TEST(D234_DeadlyDemise, AnEnemyModelDestroyedByANamedWeaponSucceedsOnA3Plus) {
    Battle b = battle({A("d234_obliteration", {"Havocs"})}, {havocs()});
    const UnitId h = unit_with(b.gs, Side::A, "Havoc Champion").id;
    const Unit& t = *b.gs.find_unit(b.gants);
    EXPECT_EQ(record_deadly_demise_need(b.gs, t, t.models.front(), h, "Havoc lascannon"), 3);
    EXPECT_EQ(record_deadly_demise_need(b.gs, t, t.models.front(), h, "Flamer"), 6);
    EXPECT_EQ(record_deadly_demise_need(b.gs, t, t.models.front(), b.legion, "Havoc lascannon"), 6);
    // Its own side's models are not the enemy's.
    const Unit& l = *b.gs.find_unit(b.legion);
    EXPECT_EQ(record_deadly_demise_need(b.gs, l, l.models.front(), h, "Havoc lascannon"), 6);
}

TEST(D234_DeadlyDemise, ADestroyModelStepCanSkipTheDeadlyDemise) {
    Ride r = ride({A("d234_demolition", {"Chaos Rhino"})});
    const Unit before = *r.gs.find_unit(r.rhino);
    std::vector<GameEvent> events;
    detail::model_removed(r.gs, before, before.models.front(), events);
    ASSERT_EQ(r.gs.flow.deadly_demises.size(), 1u);  // queued as any destroyed model's (the step then erases it)
    const RecordDestroyModel d =
        std::get<RecordDestroyModel>(test_record("d234_demolition").effects.front().steps.front());
    EXPECT_TRUE(d.no_deadly_demise);
}

// ---- SD1 ----

TEST(D234_ShootOnDeath, AKeptModelShootsOnceTheAttacksAreResolved) {
    Battle b = battle({A("d234_final_duty")});
    GameState& gs = b.gs;
    gs.flow.stage = Stage::Shoot;
    gs.flow.battle_round = 1;
    gs.flow.turn_in_round = 1;  // side B's turn
    AttackFlow f;
    f.attacker = b.gants;
    gs.flow.attack = f;
    const Unit before = *gs.find_unit(b.legion);
    const Model gunner = before.models.back();
    gs.find_unit(b.legion)->models.pop_back();
    EXPECT_TRUE(detail::queue_fight_on_death(gs, before, gunner));
    ASSERT_EQ(gs.flow.fights_on_death.size(), 1u);
    EXPECT_TRUE(gs.flow.fights_on_death.front().shoot);
    EXPECT_EQ(gs.flow.fights_on_death.front().on, 3);
    EXPECT_EQ(gs.flow.fights_on_death.front().destroyer, b.gants);
    // The Aspiring Champion is no Legionary w/ boltgun: it is removed as before.
    EXPECT_FALSE(detail::queue_fight_on_death(gs, before, before.models.front()));
    gs.flow.attack.reset();
    std::vector<GameEvent> events;
    detail::settle_fight_on_death(gs, 3, events);
    ASSERT_TRUE(gs.flow.rule_shooter.has_value());
    EXPECT_EQ(gs.flow.rule_shooter->models, std::vector<ModelId>{gunner.id});
    EXPECT_TRUE(gs.flow.rule_shooter->any_target);
    EXPECT_EQ(gs.find_unit(b.legion)->models.size(), before.models.size());  // back in its unit to shoot
    // Only it shoots.
    gs.pending = detail::rule_shoot_decision(gs);
    ASSERT_TRUE(gs.pending.has_value());
    const ValidationResult champion = validate_action(
        gs, Side::A, action::Shoot{b.legion, ShootingType::Normal, {ShotDeclaration{before.models.front().id, 2, 0, b.gants}}});
    ASSERT_FALSE(champion.ok());
    EXPECT_NE(champion.reasons.front().find("D-234"), std::string::npos) << champion.reasons.front();
    // Declined: it is removed from play now.
    ASSERT_TRUE(validate_action(gs, Side::A, action::DeclineRuleShooting{b.legion}).ok());
    (void)apply_action(gs, Side::A, action::DeclineRuleShooting{b.legion});
    EXPECT_EQ(gs.find_unit(b.legion)->models.size(), before.models.size() - 1);
    EXPECT_TRUE(gs.flow.fighting_dead.empty());
}

TEST(D234_ShootOnDeath, OnAFailedRollTheModelIsRemoved) {
    Battle b = battle({A("d234_final_duty")});
    GameState& gs = b.gs;
    gs.flow.stage = Stage::Shoot;
    gs.flow.turn_in_round = 1;
    AttackFlow f;
    f.attacker = b.gants;
    gs.flow.attack = f;
    const Unit before = *gs.find_unit(b.legion);
    gs.find_unit(b.legion)->models.pop_back();
    ASSERT_TRUE(detail::queue_fight_on_death(gs, before, before.models.back()));
    gs.flow.attack.reset();
    std::vector<GameEvent> events;
    detail::settle_fight_on_death(gs, 2, events);
    EXPECT_FALSE(gs.flow.rule_shooter.has_value());
    EXPECT_EQ(gs.find_unit(b.legion)->models.size(), before.models.size() - 1);
}

TEST(D234_ShootOnDeath, OnlyInTheOpponentsShootingPhaseWhereTheRuleSaysSo) {
    Battle b = battle({A("d234_officer")});
    GameState& gs = b.gs;
    AttackFlow f;
    f.attacker = b.gants;
    gs.flow.attack = f;
    const Unit before = *gs.find_unit(b.legion);
    gs.flow.stage = Stage::Fight;
    gs.flow.turn_in_round = 1;
    EXPECT_FALSE(detail::queue_fight_on_death(gs, before, before.models.back()));  // the Fight phase
    gs.flow.stage = Stage::Shoot;
    gs.flow.turn_in_round = 0;  // its own turn
    EXPECT_FALSE(detail::queue_fight_on_death(gs, before, before.models.back()));
    gs.flow.turn_in_round = 1;
    ASSERT_TRUE(detail::queue_fight_on_death(gs, before, before.models.back()));
    EXPECT_TRUE(gs.flow.fights_on_death.front().at_destroyer);
    EXPECT_TRUE(gs.flow.fights_on_death.front().normal_only);
    gs.flow.attack.reset();
    gs.find_unit(b.legion)->models.pop_back();
    std::vector<GameEvent> events;
    detail::settle_fight_on_death(gs, 6, events);
    ASSERT_TRUE(gs.flow.rule_shooter.has_value());
    EXPECT_FALSE(gs.flow.rule_shooter->any_target);
    EXPECT_EQ(gs.flow.rule_shooter->target, b.gants);
    EXPECT_TRUE(gs.flow.rule_shooter->normal_only);
}

// Two units' models kept in play by the same attacks each shoot, one unit after the other; and a model shoots although its
// unit had been selected to shoot this phase, whose flag is put back once it is removed.
TEST(D234_ShootOnDeath, EachUnitsKeptModelShootsInTurn) {
    Battle b = battle({A("d234_final_duty")}, {legionaries(45.0f)});
    GameState& gs = b.gs;
    const auto other = std::find_if(gs.units.begin(), gs.units.end(),
                                    [&b](const Unit& u) { return u.side == Side::A && u.id != b.legion; });
    ASSERT_NE(other, gs.units.end());
    const UnitId second = other->id;
    row_at(*gs.find_unit(second), 28, 24);
    gs.flow.stage = Stage::Shoot;
    gs.flow.battle_round = 1;
    gs.flow.turn_in_round = 1;  // side B's turn
    gs.find_unit(b.legion)->phase_flags.selected_to_shoot = true;
    AttackFlow f;
    f.attacker = b.gants;
    gs.flow.attack = f;
    for (const UnitId id : {b.legion, second}) {
        const Unit before = *gs.find_unit(id);
        gs.find_unit(id)->models.pop_back();
        ASSERT_TRUE(detail::queue_fight_on_death(gs, before, before.models.back()));
    }
    gs.flow.attack.reset();
    std::vector<GameEvent> events;
    detail::settle_fight_on_death(gs, 5, events);
    detail::settle_fight_on_death(gs, 5, events);
    ASSERT_TRUE(gs.flow.rule_shooter.has_value());
    EXPECT_EQ(gs.flow.rule_shooter->unit, b.legion);
    ASSERT_EQ(gs.flow.rule_shooters_next.size(), 1u);
    EXPECT_EQ(gs.flow.rule_shooters_next.front().unit, second);
    EXPECT_EQ(Json(gs).get<GameState>(), gs);
    gs.pending = detail::rule_shoot_decision(gs);
    ASSERT_TRUE(gs.pending.has_value());
    (void)apply_action(gs, Side::A, action::DeclineRuleShooting{b.legion});
    EXPECT_TRUE(gs.find_unit(b.legion)->phase_flags.selected_to_shoot);
    ASSERT_TRUE(gs.pending.has_value());
    const auto* next = std::get_if<decision::RuleShoot>(&gs.pending->kind);
    ASSERT_NE(next, nullptr);
    EXPECT_EQ(next->unit, second);
    (void)apply_action(gs, Side::A, action::DeclineRuleShooting{second});
    EXPECT_FALSE(gs.find_unit(second)->phase_flags.selected_to_shoot);
    EXPECT_TRUE(gs.flow.fighting_dead.empty());
    EXPECT_TRUE(gs.flow.rule_shooters_next.empty());
}

// "It can shoot": at any target, which the decision says by naming its own unit (D-233's convention), so that the client
// and the bot offer every target.
TEST(D234_ShootOnDeath, AnyTargetIsNamedByItsOwnUnit) {
    Battle b = battle({A("d234_final_duty")});
    GameState& gs = b.gs;
    gs.flow.stage = Stage::Shoot;
    gs.flow.battle_round = 1;
    gs.flow.turn_in_round = 1;
    AttackFlow f;
    f.attacker = b.gants;
    gs.flow.attack = f;
    const Unit before = *gs.find_unit(b.legion);
    gs.find_unit(b.legion)->models.pop_back();
    ASSERT_TRUE(detail::queue_fight_on_death(gs, before, before.models.back()));
    gs.flow.attack.reset();
    RollDiceInfo info;
    detail::describe_fight_on_death_roll(gs, info);
    EXPECT_EQ(info.rule, "d234_final_duty");
    std::vector<GameEvent> events;
    detail::settle_fight_on_death(gs, 5, events);
    const std::optional<PendingDecision> d = detail::rule_shoot_decision(gs);
    ASSERT_TRUE(d.has_value());
    EXPECT_EQ(std::get<decision::RuleShoot>(d->kind).target, b.legion);
    ASSERT_EQ(events_of<event::FightOnDeathRolled>(events).size(), 1u);
    EXPECT_TRUE(events_of<event::FightOnDeathRolled>(events).front().shoots);
}

// A unit under two shoot-on-death rules (an attached unit's gunner and officer): each rule's model shoots; the first
// one's removal leaves the other in play.
TEST(D234_ShootOnDeath, TwoRulesOfOneUnitEachLetTheirModelShoot) {
    Battle b = battle({A("d234_final_duty"), A("d234_officer")});
    GameState& gs = b.gs;
    gs.flow.stage = Stage::Shoot;
    gs.flow.battle_round = 1;
    gs.flow.turn_in_round = 1;
    Unit& u = *gs.find_unit(b.legion);
    const Model gunner = u.models[3];
    const Model officer = u.models[4];
    u.models.resize(3);
    const auto entry = [&](const Model& m, const std::string& rule) {
        FightOnDeathEntry e{b.legion, m, 2, std::nullopt, false};
        e.shoot = true;
        e.record = record_index(gs, rule);
        e.destroyer = b.gants;
        return e;
    };
    gs.flow.fights_on_death = {entry(gunner, "d234_final_duty"), entry(officer, "d234_officer")};
    std::vector<GameEvent> events;
    detail::settle_fight_on_death(gs, 5, events);
    detail::settle_fight_on_death(gs, 5, events);
    ASSERT_EQ(gs.flow.rule_shooters_next.size(), 1u);
    gs.pending = detail::rule_shoot_decision(gs);
    (void)apply_action(gs, Side::A, action::DeclineRuleShooting{b.legion});
    EXPECT_EQ(find_model(*gs.find_unit(b.legion), gunner.id), nullptr);
    ASSERT_NE(find_model(*gs.find_unit(b.legion), officer.id), nullptr);
    ASSERT_TRUE(gs.pending.has_value());
    ASSERT_TRUE(std::holds_alternative<decision::RuleShoot>(gs.pending->kind));
    EXPECT_EQ(gs.flow.rule_shooter->models, std::vector<ModelId>{officer.id});
    (void)apply_action(gs, Side::A, action::DeclineRuleShooting{b.legion});
    EXPECT_EQ(find_model(*gs.find_unit(b.legion), officer.id), nullptr);
    EXPECT_TRUE(gs.flow.fighting_dead.empty());
}

// The destroying weapon's "on a 3+ instead" holds for a model kept in play (or rolled for) first, whose Deadly Demise
// comes only once the attacks are over.
TEST(D234_DeadlyDemise, TheWeaponsSuccessIsKeptUntilTheModelIsRemoved) {
    Battle b = battle({}, {helbrute()});
    GameState& gs = b.gs;
    const UnitId h = unit_with(gs, Side::A, "Helbrute").id;
    FightOnDeathEntry e{h, gs.find_unit(h)->models.front(), 4, std::nullopt, false};
    e.demise_need = 3;
    gs.find_unit(h)->models.clear();
    gs.flow.fights_on_death.push_back(e);
    EXPECT_EQ(Json(gs).get<GameState>(), gs);
    std::vector<GameEvent> events;
    detail::settle_fight_on_death(gs, 1, events);
    ASSERT_EQ(gs.flow.deadly_demises.size(), 1u);
    EXPECT_EQ(gs.flow.deadly_demises.front().need, 3);
    ScriptedDice dice{3};
    detail::make_deadly_demise_roll(gs, RollKind::DeadlyDemise, dice, events);
    const auto rolled = events_of<event::DeadlyDemiseRolled>(events);
    ASSERT_EQ(rolled.size(), 1u);
    EXPECT_EQ(rolled.front().need, 3);
    EXPECT_EQ(Json(GameEvent{rolled.front()}).get<GameEvent>(), GameEvent{rolled.front()});
}

// And it is read from the batch being resolved as the model is destroyed.
TEST(D234_DeadlyDemise, TheWeaponIsReadAsTheModelIsDestroyed) {
    Battle b = battle({A("d234_obliteration", {"Havocs"})}, {havocs()});
    GameState& gs = b.gs;
    const Unit& h = unit_with(gs, Side::A, "Havoc Champion");
    const Unit before = *gs.find_unit(b.gants);
    WeaponSelection sel;
    sel.attacker = h.models.back().id;
    sel.target = b.gants;
    for (std::size_t w = 0; w < h.models.back().weapons.size(); ++w) {
        if (h.models.back().weapons[w].name == "Havoc lascannon") sel.weapon_index = w;
    }
    AttackBatch batch;
    batch.target = b.gants;
    batch.selections = {0};
    AttackFlow f;
    f.attacker = h.id;
    f.selections = {sel};
    f.batches = {batch};
    f.current.emplace();
    f.current->batch = 0;
    gs.flow.attack = f;
    EXPECT_EQ(detail::destroyed_demise_need(gs, before, before.models.front()), 3);
    gs.flow.attack.reset();
    EXPECT_EQ(detail::destroyed_demise_need(gs, before, before.models.front()), 6);
}

TEST(D234_SetBackUp, WithD3WoundsRemaining) {
    Battle b = battle({A("d234_tough")});
    GameState& gs = b.gs;
    const Unit before = *gs.find_unit(b.legion);
    const Model champion = before.models.front();
    Unit& u = *gs.find_unit(b.legion);
    u.models.erase(u.models.begin());
    detail::queue_set_back_up(gs, before, champion);
    ASSERT_EQ(gs.flow.set_back_ups.size(), 1u);
    ASSERT_TRUE(gs.flow.set_back_ups.front().wounds_dice.has_value());
    ScriptedDice dice{2, 1};  // the D6 (2+), then the D3 (1)
    std::vector<GameEvent> events;
    detail::make_set_back_up_roll(gs, dice, events);
    const Model* back = find_model(*gs.find_unit(b.legion), champion.id);
    ASSERT_NE(back, nullptr);
    EXPECT_EQ(back->wounds_remaining, 1);
}

// ---- FD1 ----

TEST(D234_TransportSpaces, TwoSpacesAndTwoModelsWeaponsWithinAVehicle) {
    Ride r = ride({A("d234_embarking")});
    const Unit& t = *r.gs.find_unit(r.rhino);
    const Unit& l = r.gs.embarked.at(0).unit;
    const Model& boltgun = l.models.back();
    EXPECT_EQ(model_spaces(*t.transport, l, boltgun, &r.gs, &t), 2);
    EXPECT_EQ(model_spaces(*t.transport, l, boltgun, &r.gs, nullptr), 1);  // no TRANSPORT read: not its filter
    EXPECT_EQ(model_spaces(*t.transport, l, l.models.front(), &r.gs, &t), 1);
    EXPECT_EQ(firing_deck_weight(r.gs, t, boltgun.id), 2);
    EXPECT_EQ(firing_deck_weight(r.gs, t, l.models.front().id), 1);
}

TEST(D234_TransportSpaces, AModelEmbarksAsIfInfantry) {
    Ride without = ride({}, {helbrute()});
    const Unit& h0 = unit_with(without.gs, Side::A, "Helbrute");
    ASSERT_TRUE(capacity_problem(*without.gs.find_unit(without.rhino), h0, 0, &without.gs).has_value());
    Ride with = ride({A("d234_compact", {"Helbrute"})}, {helbrute()});
    const Unit& h = unit_with(with.gs, Side::A, "Helbrute");
    const Unit& t = *with.gs.find_unit(with.rhino);
    EXPECT_EQ(model_spaces(*t.transport, h, h.models.front(), &with.gs, &t), 7);
    const std::optional<std::string> p = capacity_problem(t, h, 0, &with.gs);
    EXPECT_FALSE(p.has_value()) << *p;
}

TEST(D234_TransportSpaces, OcPerThreeModelsEmbarked) {
    Ride with = ride({A("d234_rapid_strike", {"Chaos Rhino"})});
    Ride without = ride({});
    const Unit& t = *with.gs.find_unit(with.rhino);
    const Unit& t0 = *without.gs.find_unit(without.rhino);
    const int base = model_objective_control(without.gs, t0, t0.models.front()).value;
    EXPECT_EQ(model_objective_control(with.gs, t, t.models.front()).value, base + 1);  // five embarked: once
    // Six embarked: twice; two or none: not at all.
    const auto embarked = [&](std::size_t models) {
        GameState gs = with.gs;
        std::vector<Model>& m = gs.embarked.at(0).unit.models;
        while (m.size() < models) m.push_back(m.back());
        m.resize(models, m.front());
        if (models == 0) gs.embarked.clear();
        const Unit& u = *gs.find_unit(with.rhino);
        return model_objective_control(gs, u, u.models.front()).value;
    };
    EXPECT_EQ(embarked(6), base + 2);
    EXPECT_EQ(embarked(3), base + 1);
    EXPECT_EQ(embarked(2), base);
    EXPECT_EQ(embarked(0), base);
}

// ---- EM1 ----

TEST(D234_Disembark, AfterTheTransportAdvanced) {
    for (const bool rule : {false, true}) {
        Ride r = ride(rule ? std::vector<Rec>{A("d234_vanguard")} : std::vector<Rec>{});
        r.gs.flow.stage = Stage::MoveUnits;
        r.gs.flow.battle_round = 1;
        r.gs.find_unit(r.rhino)->turn_flags.advanced = true;
        const std::optional<std::string> p = disembark_problem(r.gs, r.legion);
        EXPECT_EQ(p.has_value(), !rule) << p.value_or("");
        if (rule) {
            EXPECT_EQ(required_disembark_mode(r.gs, r.legion), DisembarkMode::Rapid);
        }
    }
}

TEST(D234_Embark, WithinThreeInchesOfATransportOfTheFilter) {
    Battle b = battle({A("d234_manoeuvrist")}, {rhino(10.0f), embarked_in(legionaries(), 1)});
    GameState& gs = b.gs;
    gs.flow.stage = Stage::Fight;
    gs.flow.battle_round = 1;
    const UnitId t = unit_with(gs, Side::A, "Chaos Rhino").id;
    Unit& l = *gs.find_unit(b.legion);
    // Around the Rhino, each within 3" of it.
    const Model& tm = gs.find_unit(t)->models.front();
    const float radius = std::max(tm.base.diameter_mm, tm.base.length_mm) / 2.0f + inches_to_mm(1.2f);
    for (std::size_t k = 0; k < l.models.size(); ++k) {
        l.models[k].position = point_around(tm.position, radius, 72.0 * static_cast<double>(k));
    }
    gs.flow.embark = b.legion;
    gs.flow.embark_rule = RuleBlockRef{record_index(gs, "d234_manoeuvrist"), 0, 0};
    const std::optional<std::string> why = embark_problem(gs, b.legion, t);
    EXPECT_FALSE(why.has_value()) << *why;
    detail::offer_rule_embark_within(gs, b.legion, RuleBlockRef{record_index(gs, "d234_manoeuvrist"), 0, 0}, std::nullopt);
    ASSERT_EQ(gs.flow.embark, std::optional<UnitId>(b.legion));
    EXPECT_FALSE(embark_problem(gs, b.legion, t).has_value());
    row_below(l, gs.find_unit(t)->models.front(), 5.0f);
    const std::optional<std::string> far = embark_problem(gs, b.legion, t);
    ASSERT_TRUE(far.has_value());
    EXPECT_NE(far->find("within 3"), std::string::npos) << *far;
}

// A charge target that embarks as the charge's targets were selected: asked before the charging unit moves, which then
// selects new charge targets.
TEST(D234_Embark, AChargeTargetEmbarksBeforeTheChargingUnitMovesAndItSelectsNewTargets) {
    Battle b = battle({A("d234_hasty", {})}, {rhino(10.0f), embarked_in(legionaries(), 1)});
    GameState& gs = b.gs;
    const UnitId t = unit_with(gs, Side::A, "Chaos Rhino").id;
    Unit& l = *gs.find_unit(b.legion);
    const Position centre = at(30, 14);
    gs.find_unit(t)->models.front().position = centre;
    const Base& hull = gs.find_unit(t)->models.front().base;
    const float radius = std::max(hull.diameter_mm, hull.length_mm) / 2.0f + inches_to_mm(1.5f);
    for (std::size_t k = 0; k < l.models.size(); ++k) {
        l.models[k].position = point_around(centre, radius, 72.0 * static_cast<double>(k));
    }
    row_at(*gs.find_unit(b.gants), 26, 23, +1);
    gs.flow.stage = Stage::Charge;
    gs.flow.battle_round = 1;
    gs.flow.turn_in_round = 1;  // side B's turn
    gs.command_points = {3, 3};
    gs.pending = compute_decision(gs);
    ScriptedDice dice{{6, 6}};
    (void)apply_action_paced(gs, Side::B, action::DeclareCharge{b.gants}, dice);
    for (int i = 0; i < 10 && gs.pending && !std::holds_alternative<decision::SelectChargeTargets>(gs.pending->kind); ++i) {
        (void)apply_action_paced(gs, gs.pending->side, neutral_action(gs), dice);
    }
    ASSERT_TRUE(std::holds_alternative<decision::SelectChargeTargets>(gs.pending->kind)) << describe(gs, *gs.pending);
    (void)apply_action_paced(gs, Side::B, action::StartChargeMove{b.gants, {b.legion}}, dice);
    ASSERT_TRUE(window_pending(gs)) << describe(gs, *gs.pending);
    std::optional<GameAction> use;
    for (const GameAction& a : legal_actions(gs, Side::A)) {
        if (std::holds_alternative<action::UseStratagem>(a)) use = a;
    }
    ASSERT_TRUE(use.has_value());
    (void)apply_action_paced(gs, Side::A, *use, dice);
    ASSERT_TRUE(std::holds_alternative<decision::Embark>(gs.pending->kind)) << describe(gs, *gs.pending);
    EXPECT_EQ(compute_decision(gs), gs.pending);
    GameState declined = gs;
    (void)apply_action_paced(declined, Side::A, action::DeclineEmbark{b.legion}, dice);
    EXPECT_TRUE(std::holds_alternative<decision::MoveModels>(declined.pending->kind)) << describe(declined, *declined.pending);
    (void)apply_action_paced(gs, Side::A, action::Embark{b.legion, t}, dice);
    EXPECT_NE(find_embarked(gs, b.legion), nullptr);
    ASSERT_TRUE(std::holds_alternative<decision::SelectChargeTargets>(gs.pending->kind)) << describe(gs, *gs.pending);
    EXPECT_TRUE(validate_action(gs, Side::B, action::StartChargeMove{b.gants, {t}}).ok());
}

// ---- RS1 ----

TEST(D234_Ingress, TheProposedSetUpReachesTheWiderEdge) {
    for (const bool rule : {false, true}) {
        Battle b = battle(rule ? std::vector<Rec>{A("d234_imposing")} : std::vector<Rec>{}, {helbrute()});
        GameState& gs = b.gs;
        // A hull 7.1" across in strategic reserves: no spot wholly within 6" of an edge.
        const auto it = std::find_if(gs.units.begin(), gs.units.end(), [&](const Unit& u) { return u.id == b.legion; });
        gs.reserves.push_back(*it);
        gs.units.erase(it);
        Unit& hull = gs.reserves.front();
        hull.models.resize(1);
        hull.models.front().base = Base{BaseShape::Oval, 180.0f, 240.0f};
        gs.flow.stage = Stage::MoveUnits;
        gs.flow.battle_round = 2;
        gs.flow.turn_in_round = 0;
        EXPECT_EQ(propose_set_up(gs, b.legion).has_value(), rule);
    }
}

TEST(D234_Ingress, WhollyWithin8InchesOfAnEdgeAndMoreThan6FromEnemies) {
    Battle b = battle({A("d234_imposing")});
    const ArrivalRules r = arrival_rules(b.gs, *b.gs.find_unit(b.legion));
    EXPECT_FLOAT_EQ(r.edge_mm, inches_to_mm(8.0f));
    EXPECT_FLOAT_EQ(r.keep_away_mm, inches_to_mm(6.0f));
    Battle plain = battle({});
    const ArrivalRules p = arrival_rules(plain.gs, *plain.gs.find_unit(plain.legion));
    EXPECT_FLOAT_EQ(p.edge_mm, kIngressEdgeMm);
    EXPECT_FLOAT_EQ(p.keep_away_mm, kIngressKeepAwayMm);
}

// ---- the state's new fields round-trip ----

TEST(D234_State, NewFlowFieldsRoundTrip) {
    Ride r = ride({A("d234_unstable", {"Chaos Rhino"})});
    GameState& gs = r.gs;
    const Unit& t = *gs.find_unit(r.rhino);
    DeadlyDemiseInProgress dd{t.id, t.models.front()};
    dd.need = 4;
    gs.flow.deadly_demises.push_back(dd);
    FightOnDeathEntry f{t.id, t.models.front(), 3, std::nullopt, false};
    f.shoot = true;
    f.record = 0;
    f.destroyer = UnitId{7};
    f.at_destroyer = true;
    gs.flow.fights_on_death.push_back(f);
    RuleShooting s{0, t.id, UnitId{7}, false, false, true};
    s.models = {t.models.front().id};
    s.any_target = true;
    gs.flow.rule_shooter = s;
    SetBackUpEntry e{0, t.id, t.models.front(), 2, 0, DiceExpr{1, 3, 0}};
    gs.flow.set_back_ups.push_back(e);
    gs.flow.embark_rule = RuleBlockRef{0, 0, 0};
    gs.flow.embark_clears_charge = UnitId{7};
    const GameState back = Json(gs).get<GameState>();
    EXPECT_EQ(back, gs);
}

// DD1's stratagem form (the Necrons' DISHARMONISATION CASCADE at a deadly_demise moment, the Knights' SPITEFUL DEMISE at
// a destroyed one): its TARGET's Deadly Demises not yet rolled succeed on its N+, with its modifiers for the unit.
TEST(D234_DeadlyDemise, AStratagemLowersItsTargetsSuccessWithAModifier) {
    Ride r = ride({A("d234_cascade", {})});
    const Unit before = *r.gs.find_unit(r.rhino);
    std::vector<GameEvent> events;
    detail::model_removed(r.gs, before, before.models.front(), events);
    ASSERT_EQ(r.gs.flow.deadly_demises.size(), 1u);
    const std::uint32_t ri = record_index(r.gs, "d234_cascade");
    (void)detail::start_faction_stratagem(r.gs, Side::A, record_stratagem(ri), {r.rhino}, std::nullopt, events, std::nullopt);
    EXPECT_EQ(r.gs.flow.deadly_demises.front().need, 3);  // 4+, and +1 for a TRANSPORT
    EXPECT_FALSE(r.gs.flow.deadly_demises.front().automatic);
}

TEST(D234_DeadlyDemise, ADestroyedMomentsStratagemIsOfferedBeforeTheRoll) {
    // SPITEFUL DEMISE's shape: a destroyed moment's stratagem whose TARGET is the unit just destroyed. Its window opens
    // before that unit's Deadly Demise roll (which waits for it), and the roll then succeeds on a 4+.
    Battle b = battle({A("d234_spiteful", {})}, {helbrute()});
    GameState& gs = b.gs;
    gs.flow.stage = Stage::Shoot;
    gs.flow.battle_round = 1;
    gs.flow.turn_in_round = 1;  // side B's turn
    gs.command_points = {3, 0};
    const UnitId h = unit_with(gs, Side::A, "Helbrute").id;
    const Unit before = *gs.find_unit(h);
    gs.find_unit(h)->models.clear();
    std::vector<GameEvent> events;
    detail::model_removed(gs, before, before.models.front(), events);
    detail::unit_destroyed(gs, h, b.gants, true, events, &before.models.front());
    ASSERT_EQ(gs.flow.deadly_demises.size(), 1u);
    EXPECT_TRUE(detail::offer_deadly_demise(gs, events));
    EXPECT_TRUE(detail::deadly_demise_waits_for_rules(gs));
    ScriptedDice dice({});
    detail::advance(gs, dice, events);
    ASSERT_TRUE(gs.pending.has_value());
    EXPECT_EQ(gs.pending->side, Side::A);
    ASSERT_TRUE(window_pending(gs));
    const std::uint32_t ri = record_index(gs, "d234_spiteful");
    const action::UseStratagem use{record_stratagem(ri), h, std::nullopt};
    const ValidationResult ok = validate_action(gs, Side::A, use);
    ASSERT_TRUE(ok.ok()) << (ok.reasons.empty() ? "" : ok.reasons.front());
    ScriptedDice none({});
    (void)apply_action_paced(gs, Side::A, use, none);
    ASSERT_FALSE(gs.flow.deadly_demises.empty());
    EXPECT_EQ(gs.flow.deadly_demises.front().need, 4);  // a Helbrute is no TRANSPORT
    EXPECT_FALSE(gs.flow.deadly_demises.front().roll.has_value());
    // Without the record the roll doesn't wait.
    Battle plain = battle({}, {helbrute()});
    const UnitId ph = unit_with(plain.gs, Side::A, "Helbrute").id;
    const Unit pb = *plain.gs.find_unit(ph);
    plain.gs.find_unit(ph)->models.clear();
    detail::model_removed(plain.gs, pb, pb.models.front(), events);
    EXPECT_FALSE(detail::offer_deadly_demise(plain.gs, events));
}
