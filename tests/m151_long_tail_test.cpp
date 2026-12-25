// M151 (D-153): the long tail, and the stock lists complete: Hyper Adaptations (a choice at the start of the first
// battle round, its grants by target keyword and Hive Predators' [PRECISION] on an attack that scores a critical hit, in
// an attack pool of its own: app 05.03.02), Predatory Imperative (the same choice for up to two units, not the first
// round's), Death Frenzy (fighting on death, app 05.04.05), Black Crusade (shooting after advancing or falling back,
// [DEVASTATING WOUNDS] for bolt weapons until 6 wounds) and the Tyrannofex's damaged profile (a wounds-remaining
// condition, -1 to its hit rolls).

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/data/load_error.hpp"
#include "core/data/rules_inventory.hpp"
#include "core/dice/dice.hpp"
#include "core/engine/engine.hpp"
#include "core/engine/replay.hpp"
#include "core/model/keywords.hpp"
#include "core/rules/attacks.hpp"
#include "core/rules/record_effects.hpp"
#include "core/rules/record_stratagems.hpp"
#include "core/serialization/engine_json.hpp"
#include "core/serialization/json.hpp"
#include "core/state/game_state.hpp"
#include "core/state/rule_record.hpp"
#include "support/army_rules_helpers.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::test;
using Json = nlohmann::json;

namespace {

const AttackContext kShooting{AttackType::Shooting};

Json legionaries(float x = 30.0f) {
    return unit_json("chaos_chaos_space_marines/legionaries.json",
                     {{"Aspiring Champion", 1, {"Close combat weapon", "Bolt pistol", "Boltgun"}},
                      {"Legionary w/ boltgun", 4, {"Boltgun", "Bolt pistol", "Close combat weapon"}}},
                     x);
}
Json chaos_lord(float x = 45.0f) {
    return unit_json("chaos_chaos_space_marines/chaos_lord.json", {{"Chaos Lord", 1, {"Plasma pistol", "Astartes chainblade"}}},
                     x);
}
Json helbrute(float x = 50.0f) {
    return unit_json("chaos_chaos_space_marines/helbrute.json", {{"Helbrute", 1, {"Helbrute fist", "Multi-melta"}}}, x);
}
Json termagants(float x = 20.0f) {
    return unit_json("tyranids/termagants.json", {{"Termagants", 10, {"Fleshborer", "Chitinous claws and teeth"}}}, x);
}
Json genestealers(float x = 40.0f) {
    return unit_json("tyranids/genestealers.json", {{"Genestealer", 5, {"Genestealers claws and talons"}}}, x);
}
Json hive_tyrant(float x = 45.0f) {
    return unit_json("tyranids/hive_tyrant.json",
                     {{"Hive Tyrant", 1, {"Heavy venom cannon", "Monstrous bonesword and lash whip"}}}, x);
}
Json tyrannofex(float x = 10.0f) {
    return unit_json("tyranids/tyrannofex.json",
                     {{"Tyrannofex", 1, {"Powerful limbs", "Stinger salvoes", "Rupture cannon"}}}, x);
}

Json battle(const std::vector<Json>& a, const std::vector<Json>& b) { return with_stock_rules(small_battle(a, b)); }

Json first_turn(Json scenario, Side side) {
    scenario["first_turn"] = side == Side::A ? "A" : "B";
    return scenario;
}

GameAction neutral(const GameState& gs) {
    const DecisionKind& k = gs.pending->kind;
    if (const auto* r = std::get_if<decision::RollDice>(&k)) return action::RollDice{r->roll, r->unit};
    if (std::holds_alternative<decision::UseStratagems>(k)) return action::DeclineStratagems{};
    if (std::holds_alternative<decision::PreBattleAbilities>(k)) return unrecorded_pre_battle_answer(gs).value();
    if (std::holds_alternative<decision::MoveUnits>(k)) {
        for (const GameAction& a : legal_actions(gs, decider(gs))) {
            const auto* m = std::get_if<action::StartMove>(&a);
            if (m != nullptr && m->move_type == MoveType::RemainStationary) return a;
        }
    }
    return neutral_action(gs);
}

template <typename Stop, typename Hook>
void drive(GameState& gs, Stop stop, Hook hook, int guard = 800) {
    for (int i = 0; i < guard && gs.pending && !stop(gs); ++i) {
        hook(gs);
        if (stop(gs)) return;
        apply_action_paced(gs, decider(gs), neutral(gs));
    }
    ASSERT_TRUE(stop(gs)) << (gs.pending ? describe(gs, *gs.pending) : std::string("no decision"));
}
template <typename Stop>
void drive(GameState& gs, Stop stop) {
    drive(gs, stop, [](GameState&) {});
}

template <typename D>
bool deciding(const GameState& gs, Side side) {
    return gs.pending && std::holds_alternative<D>(gs.pending->kind) && gs.pending->side == side;
}

bool window_at(const GameState& gs, WindowTiming timing, Side side) {
    return window_pending(gs) && window_info(gs)->timing == timing && gs.pending->side == side;
}

bool rolling(const GameState& gs, RollKind kind) {
    return roll_pending(gs) && std::get<decision::RollDice>(gs.pending->kind).roll == kind;
}

std::vector<GameEvent> paced(GameState& gs, const GameAction& a) {
    ScriptedDice none{std::vector<int>{}};
    auto events = apply_action_paced(gs, gs.pending->side, a, none);
    EXPECT_EQ(none.remaining(), 0u);
    return events;
}

std::vector<GameEvent> roll(GameState& gs, std::vector<int> faces) {
    EXPECT_TRUE(roll_pending(gs)) << (gs.pending ? describe(gs, *gs.pending) : std::string("no decision"));
    const auto& d = std::get<decision::RollDice>(gs.pending->kind);
    ScriptedDice dice{std::move(faces)};
    auto events = apply_action_paced(gs, gs.pending->side, action::RollDice{d.roll, d.unit}, dice);
    EXPECT_EQ(dice.remaining(), 0u);
    return events;
}

std::string refusal(const GameState& gs, Side side, const GameAction& a) {
    const ValidationResult v = validate_action(gs, side, a);
    return v.ok() ? std::string() : v.reasons.front();
}

std::uint32_t record_index(const GameState& gs, const std::string& name) {
    for (std::uint32_t i = 0; i < gs.army_rules->records.size(); ++i) {
        if (gs.army_rules->records[i].key.name == name || record_name(gs, i) == name) return i;
    }
    throw std::logic_error("no record " + name);
}

RuleStatus status(const GameState& gs, Side side, const std::string& name) {
    for (const InventoryRule& r : gs.army_rules->sides[side_index(side)].rules) {
        if (r.name == name) return r.status;
    }
    return RuleStatus::Engine;  // not listed
}

Stratagem stratagem_named(const GameState& gs, Side side, const std::string& name) {
    for (const Stratagem s : faction_stratagems(gs, side)) {
        if (stratagem_label(gs, s) == name) return s;
    }
    throw std::logic_error("no stratagem " + name);
}

std::vector<action::UseStratagem> uses_of(const GameState& gs, Side side, Stratagem s) {
    std::vector<action::UseStratagem> out;
    for (const GameAction& a : legal_actions(gs, side)) {
        const auto* u = std::get_if<action::UseStratagem>(&a);
        if (u != nullptr && u->stratagem == s && !u->discount) out.push_back(*u);
    }
    return out;
}

std::vector<ActiveRuleEffect> entries(const GameState& gs, const std::string& rule) {
    std::vector<ActiveRuleEffect> out;
    for (const ActiveRuleEffect& x : gs.rule_effects) {
        if (record_name(gs, x.record) == rule) out.push_back(x);
    }
    return out;
}

// A persisting entry of `rule` for `unit` (none: the army's), as its use would have made it.
void set_entry(GameState& gs, const std::string& rule, Side side, std::optional<UnitId> unit,
               std::optional<std::uint32_t> option, RuleLifetime until, const std::string& name = {}) {
    ActiveRuleEffect e;
    e.record = record_index(gs, rule);
    e.side = side;
    e.unit = unit;
    e.option = option;
    e.name = name;
    e.until = until;
    gs.rule_effects.push_back(e);
}

action::Shoot fire(const GameState& gs, UnitId shooter, const std::string& weapon, UnitId target) {
    const Unit& u = *gs.find_unit(shooter);
    action::Shoot a{shooter, ShootingType::Normal, {}};
    for (const Model& m : u.models) {
        for (std::size_t i = 0; i < m.weapons.size(); ++i) {
            if (m.weapons[i].name == weapon) a.shots.push_back(ShotDeclaration{m.id, i, 0, target});
        }
    }
    return a;
}

bool has_ability(const AttackProfile& p, const WeaponAbility& a) {
    return std::find(p.attack_time_abilities.begin(), p.attack_time_abilities.end(), a) != p.attack_time_abilities.end();
}

template <typename T>
bool has_kind(const AttackProfile& p) {
    return std::any_of(p.attack_time_abilities.begin(), p.attack_time_abilities.end(),
                       [](const WeaponAbility& a) { return std::holds_alternative<T>(a); });
}

// Windows declined until `stop(gs)`.
template <typename Stop>
void decline_until(GameState& gs, Stop stop) {
    for (int i = 0; i < 12 && window_pending(gs) && !stop(gs); ++i) paced(gs, action::DeclineStratagems{});
}

}  // namespace

// ==== D-153: the records, the reader ====

TEST(D153_Reader, TheStockRulesAreAppliedByTheirRecordsAndTwoHandWrittenRules) {
    const GameState gs = build(battle({legionaries()}, {termagants(), tyrannofex()}));
    EXPECT_EQ(status(gs, Side::A, "BLACK CRUSADE"), RuleStatus::HandWritten);
    EXPECT_EQ(status(gs, Side::B, "Hyper Adaptions"), RuleStatus::HandWritten);
    EXPECT_EQ(status(gs, Side::B, "PREDATORY IMPERATIVE"), RuleStatus::HandWritten);  // Hive Predators' option
    for (const std::string name : {"DEATH FRENZY", "Damaged: 1-5 Wounds Remaining"}) {
        EXPECT_EQ(status(gs, Side::B, name), RuleStatus::Record) << name;
    }
    EXPECT_EQ(faction_stratagems(gs, Side::A).size(), 9u);
    EXPECT_EQ(faction_stratagems(gs, Side::B).size(), 6u);
}

TEST(D153_Reader, MalformedRecordsAreRefusedWithTheirReason) {
    const auto refused = [](const Json& j, const std::string& needle) {
        try {
            (void)parse_rule_record(j, "test record");
        } catch (const DataError& e) {
            EXPECT_NE(std::string(e.what()).find(needle), std::string::npos) << e.what();
            return;
        }
        ADD_FAILURE() << "accepted; expected: " << needle;
    };
    const Json damaged = read_json_file(repo_root() / "data/rules/tyranids/tyrannofex_damaged.json");
    Json j = damaged;
    j["effects"][0]["who"] = "unit";
    refused(j, "wounds remaining are the rule's own model's");
    j = damaged;
    j["effects"][0]["when"]["while"]["wounds_remaining"]["from"] = 0;
    refused(j, "a range of 1 or more");
    j = damaged;
    j["effects"][0]["when"]["while"]["wounds_remaining"]["from"] = 6;
    refused(j, "a range of 1 or more");
    j = damaged;
    j["effects"][0]["do"] = Json::array({Json{{"fight_on_death", Json{{"on", 4}}}}});
    refused(j, "fighting on death is a stratagem's");
    j = damaged;
    j["effects"][0]["do"] = Json::array({Json{{"hand_written", "black_crusade"}}});
    refused(j, "a hand-written rule is a stratagem's or a triggered effect's");
    const Json frenzy = read_json_file(repo_root() / "data/rules/tyranids/death_frenzy.json");
    j = frenzy;
    j["effects"][0]["do"][0]["fight_on_death"]["on"] = 7;
    refused(j, "a D6's success is 2-6");
    j = frenzy;
    j["effects"][0]["do"][0] = Json{{"hand_written", "hive_tyranny"}};
    refused(j, "is not a hand-written rule");
    const Json imperative = read_json_file(repo_root() / "data/rules/tyranids/predatory_imperative.json");
    j = imperative;
    j["effects"][0]["do"][0]["choose"]["names"].erase(2);
    refused(j, "\"names\" names each option");
    j = imperative;
    j["effects"][0]["do"].push_back(Json{{"cp", 1}});
    refused(j, "a stratagem's choice is its effect's only step");
    const Json adaptations = read_json_file(repo_root() / "data/rules/tyranids/hyper_adaptations.json");
    j = adaptations;
    j["effects"][0]["do"][0]["choose"]["options"][0][0]["grant"]["attacks"]["against"] = true;
    refused(j, "an attack against the unit has no \"target\" filter");
}

// ==== D-153: the stock lists complete ====

TEST(D153_StockLists, EveryRuleOfTheFourStockListsIsAppliedWithArmyRulesOn) {
    struct Pair {
        const char* a;
        const char* b;
    };
    for (const Pair& p : {Pair{"data/armies/chaos_space_marines_incursion.json", "data/armies/tyranids_incursion.json"},
                          Pair{"data/armies/chaos_space_marines_strike_force.json", "data/armies/tyranids_strike_force.json"}}) {
        SCOPED_TRACE(p.a);
        const GameState gs = build(with_stock_rules(small_battle({legionaries()}, {termagants()}), stock_list(p.a),
                                                    stock_list(p.b)));
        for (const Side side : {Side::A, Side::B}) {
            for (const InventoryRule& r : gs.army_rules->sides[side_index(side)].rules) {
                EXPECT_NE(r.status, RuleStatus::NotApplied) << r.name << ": " << r.reason;
            }
        }
    }
}

// ==== Tyrannofex: Damaged: 1-5 Wounds Remaining ====

TEST(AR_TyrannofexDamaged, WithOneToFiveWoundsRemainingItsAttacksSubtract1FromTheHitRoll) {
    GameState gs = build(battle({legionaries()}, {tyrannofex()}));
    Unit& fex = unit_with(gs, Side::B, "Tyrannofex");
    const Unit& legion = unit_with(gs, Side::A, "Aspiring Champion");
    const auto hit = [&](int wounds) {
        fex.models.front().wounds_remaining = wounds;
        return attack_profile(gs, fex.models.front(), "Stinger salvoes", legion, kShooting).hit_modifier;
    };
    EXPECT_EQ(hit(6), 0);  // 6 wounds remaining: not damaged
    EXPECT_EQ(hit(5), -1);
    EXPECT_EQ(hit(1), -1);
    EXPECT_EQ(hit(16), 0);
}

TEST(AR_TyrannofexDamaged, ArmyRulesOffLeaveItsHitRollsAlone) {
    GameState gs = build_game_state(small_battle({legionaries()}, {tyrannofex()}), stock_resolver());
    Unit& fex = unit_with(gs, Side::B, "Tyrannofex");
    fex.models.front().wounds_remaining = 3;
    EXPECT_EQ(attack_profile(gs, fex.models.front(), "Stinger salvoes", unit_with(gs, Side::A, "Aspiring Champion"),
                             kShooting)
                  .hit_modifier,
              0);
}

// ==== Hyper Adaptations (Invasion Fleet) ====

TEST(AR_HyperAdaptations, AtTheStartOfTheFirstBattleRoundTheTyranidsPlayerSelectsOneForTheBattle) {
    GameState gs = build(battle({legionaries()}, {termagants()}));
    start_game_paced(gs);
    drive(gs, [](const GameState& g) { return deciding<decision::ChooseRuleOption>(g, Side::B); });
    const auto& d = std::get<decision::ChooseRuleOption>(gs.pending->kind);
    EXPECT_EQ(record_name(gs, d.record), "Hyper Adaptions");
    EXPECT_EQ(d.options, 3u);
    EXPECT_EQ(legal_actions(gs, Side::B).size(), 3u);
    const auto events = paced(gs, action::ChooseRuleOption{2});
    const auto chosen = events_of<event::RuleOptionChosen>(events);
    ASSERT_EQ(chosen.size(), 1u);
    EXPECT_EQ(chosen.front().label.rfind("Hive Predators (", 0), 0u) << chosen.front().label;
    const auto e = entries(gs, "Hyper Adaptions");
    ASSERT_EQ(e.size(), 1u);
    EXPECT_EQ(e.front().option, std::optional<std::uint32_t>(2));
    EXPECT_EQ(e.front().name, "hyper_adaptation");
    EXPECT_EQ(e.front().until, RuleLifetime::Battle);
    EXPECT_EQ(e.front().unit, std::nullopt);  // every TYRANIDS unit of the army
}

TEST(AR_HyperAdaptations, SwarmingInstinctsGivesSustainedHits1AgainstInfantryOrSwarmUnits) {
    GameState gs = build(battle({legionaries(), helbrute()}, {termagants()}));
    const Model& gant = unit_with(gs, Side::B, "Termagants").models.front();
    const Unit& legion = unit_with(gs, Side::A, "Aspiring Champion");
    const Unit& brute = gs.units.at(1);
    ASSERT_TRUE(has_keyword(brute, "VEHICLE"));
    EXPECT_FALSE(has_kind<ability::SustainedHits>(attack_profile(gs, gant, "Fleshborer", legion, kShooting)));
    set_entry(gs, "Hyper Adaptions", Side::B, std::nullopt, 0, RuleLifetime::Battle, "hyper_adaptation");
    EXPECT_TRUE(has_ability(attack_profile(gs, gant, "Fleshborer", legion, kShooting), ability::SustainedHits{1}));
    EXPECT_FALSE(has_kind<ability::SustainedHits>(attack_profile(gs, gant, "Fleshborer", brute, kShooting)));
    EXPECT_FALSE(has_kind<ability::LethalHits>(attack_profile(gs, gant, "Fleshborer", brute, kShooting)));
}

TEST(AR_HyperAdaptations, HyperAggressionGivesLethalHitsAgainstMonsterOrVehicleUnits) {
    GameState gs = build(battle({legionaries(), helbrute()}, {termagants()}));
    const Model& gant = unit_with(gs, Side::B, "Termagants").models.front();
    set_entry(gs, "Hyper Adaptions", Side::B, std::nullopt, 1, RuleLifetime::Battle, "hyper_adaptation");
    EXPECT_TRUE(has_kind<ability::LethalHits>(attack_profile(gs, gant, "Fleshborer", gs.units.at(1), kShooting)));
    EXPECT_FALSE(has_kind<ability::LethalHits>(
        attack_profile(gs, gant, "Fleshborer", unit_with(gs, Side::A, "Aspiring Champion"), kShooting)));
}

TEST(AR_HyperAdaptations, HivePredatorsMarksTheAttacksAgainstACharacterUnit) {
    GameState gs = build(battle({legionaries(), chaos_lord()}, {termagants()}));
    const Model& gant = unit_with(gs, Side::B, "Termagants").models.front();
    const Unit& lord = unit_with(gs, Side::A, "Chaos Lord");
    const Unit& legion = unit_with(gs, Side::A, "Aspiring Champion");
    EXPECT_FALSE(attack_profile(gs, gant, "Fleshborer", lord, kShooting).precision_on_critical_hit);
    set_entry(gs, "Hyper Adaptions", Side::B, std::nullopt, 2, RuleLifetime::Battle, "hyper_adaptation");
    const AttackProfile at_lord = attack_profile(gs, gant, "Fleshborer", lord, kShooting);
    EXPECT_TRUE(at_lord.precision_on_critical_hit);
    EXPECT_FALSE(has_kind<ability::Precision>(at_lord));  // only an attack that scores a critical hit (app 05.03.02)
    EXPECT_FALSE(attack_profile(gs, gant, "Fleshborer", legion, kShooting).precision_on_critical_hit);
}

// ==== App 05.03.02: attack pools (Hive Predators) ====

namespace {

// Side B's Termagants about to shoot Legionaries led by a Chaos Lord (an attached unit, 19.01), Hive Predators active.
struct Pools {
    GameState gs;
    UnitId gants;
    UnitId legion;
};

Pools pools_battle() {
    Json scenario = small_battle({legionaries(), chaos_lord()}, {termagants()});
    scenario["sides"]["A"]["units"][1]["attached_to"] = 0;
    scenario["sides"]["A"]["units"][1].erase("formation");
    Pools p{build(first_turn(with_stock_rules(scenario), Side::B)), {}, {}};
    Unit& legion = unit_with(p.gs, Side::A, "Aspiring Champion");
    Unit& gants = unit_with(p.gs, Side::B, "Termagants");
    row_at(legion, 20, 20, -1);
    row_at(gants, 20, 30, +1);
    p.gants = gants.id;
    p.legion = legion.id;
    start_game_paced(p.gs);
    drive(p.gs, [](const GameState& g) { return deciding<decision::Shoot>(g, Side::B); },
          [](GameState& g) {
              if (deciding<decision::ChooseRuleOption>(g, Side::B)) paced(g, action::ChooseRuleOption{2});
          });
    return p;
}

}  // namespace

TEST(R05_03_02_AttackPools, AnAttackThatScoresACriticalHitAgainstACharacterUnitHasPrecisionInAPoolResolvedFirst) {
    Pools p = pools_battle();
    ASSERT_EQ(p.gs.find_unit(p.legion)->attached.size(), 1u);
    paced(p.gs, fire(p.gs, p.gants, "Fleshborer", p.legion));
    drive(p.gs, [](const GameState& g) { return rolling(g, RollKind::Hit); });
    roll(p.gs, {6, 4, 1, 1, 1, 1, 1, 1, 1, 1});  // one critical hit, one hit
    drive(p.gs, [](const GameState& g) { return rolling(g, RollKind::Wound); });
    roll(p.gs, {5, 5});  // both wound (S5 against T4)
    decline_until(p.gs, [](const GameState&) { return false; });
    ASSERT_TRUE(p.gs.flow.attack.has_value());
    const AttackFlow& f = *p.gs.flow.attack;
    ASSERT_TRUE(f.current.has_value());
    EXPECT_EQ(f.batches.size(), 2u);  // the pool with [PRECISION] split off
    EXPECT_TRUE(has_kind<ability::Precision>(f.batches.at(f.current->batch).profile));
    EXPECT_EQ(f.current->wounds, 1);
    ASSERT_EQ(f.pools.size(), 1u);
    EXPECT_EQ(f.pools.front().saves, 1);
    EXPECT_FALSE(has_kind<ability::Precision>(f.batches.at(f.pools.front().batch).profile));
    // 24.28: the attacking unit's player selects the CHARACTER model's group for the [PRECISION] pool.
    EXPECT_TRUE(deciding<decision::SelectPrecisionGroup>(p.gs, Side::B)) << describe(p.gs, *p.gs.pending);
}

TEST(R05_03_02_AttackPools, HivePredatorsWithoutACriticalHitLeavesTheBatchWhole) {
    Pools p = pools_battle();
    paced(p.gs, fire(p.gs, p.gants, "Fleshborer", p.legion));
    drive(p.gs, [](const GameState& g) { return rolling(g, RollKind::Hit); });
    roll(p.gs, {5, 4, 1, 1, 1, 1, 1, 1, 1, 1});  // two hits, no critical hit
    drive(p.gs, [](const GameState& g) { return rolling(g, RollKind::Wound); });
    roll(p.gs, {5, 5});
    decline_until(p.gs, [](const GameState&) { return false; });
    const AttackFlow& f = *p.gs.flow.attack;
    EXPECT_EQ(f.batches.size(), 1u);
    EXPECT_TRUE(f.pools.empty());
    EXPECT_FALSE(has_kind<ability::Precision>(f.batches.front().profile));
    EXPECT_FALSE(deciding<decision::SelectPrecisionGroup>(p.gs, Side::B));
}

TEST(R05_03_02_AttackPools, OnlyTheAttacksThatScoredACriticalHitWoundedTheWholeBatchHasPrecision) {
    Pools p = pools_battle();
    paced(p.gs, fire(p.gs, p.gants, "Fleshborer", p.legion));
    drive(p.gs, [](const GameState& g) { return rolling(g, RollKind::Hit); });
    roll(p.gs, {6, 4, 1, 1, 1, 1, 1, 1, 1, 1});
    drive(p.gs, [](const GameState& g) { return rolling(g, RollKind::Wound); });
    roll(p.gs, {5, 1});  // the critical hit's attack wounds, the other fails
    decline_until(p.gs, [](const GameState&) { return false; });
    const AttackFlow& f = *p.gs.flow.attack;
    EXPECT_EQ(f.batches.size(), 1u);
    EXPECT_TRUE(f.pools.empty());
    EXPECT_TRUE(has_kind<ability::Precision>(f.batches.front().profile));
    EXPECT_TRUE(deciding<decision::SelectPrecisionGroup>(p.gs, Side::B));
}

// ==== Predatory Imperative (Invasion Fleet) ====

TEST(AR_PredatoryImperative, SelectsOneHyperAdaptationForUpToTwoUnitsNotTheFirstRoundsOne) {
    GameState gs = build(first_turn(
        battle({legionaries(), helbrute()}, {termagants(10.0f), termagants(30.0f), termagants(50.0f), hive_tyrant()}), Side::B));
    std::vector<UnitId> gants;
    for (Unit& u : gs.units) {
        if (u.side != Side::B || u.name != "Termagants") continue;
        gants.push_back(u.id);
        if (gants.size() < 3) row_at(u, gants.size() == 1 ? 10.0f : 20.0f, 30.0f, -1);
        else row_at(u, 2.0f, 42.0f, -1);  // the third, beyond Synapse Range: not a target
    }
    gants.pop_back();
    row_at(unit_with(gs, Side::B, "Hive Tyrant"), 16, 34, -1);
    start_game_paced(gs);
    drive(gs, [](const GameState& g) { return window_at(g, WindowTiming::CommandAbilities, Side::B); },
          [](GameState& g) {
              if (deciding<decision::ChooseRuleOption>(g, Side::B)) paced(g, action::ChooseRuleOption{0});
              if (phase_of(g.flow.stage) == Phase::Command) g.command_points = {0, 1};
          });
    ASSERT_EQ(entries(gs, "Hyper Adaptions").size(), 1u);
    const Stratagem imperative = stratagem_named(gs, Side::B, "PREDATORY IMPERATIVE");
    action::UseStratagem both{imperative, gants[0], std::nullopt};
    both.also = {gants[1]};
    ASSERT_TRUE(validate_action(gs, Side::B, both).ok()) << refusal(gs, Side::B, both);
    paced(gs, both);
    ASSERT_TRUE(deciding<decision::ChooseRuleOption>(gs, Side::B)) << describe(gs, *gs.pending);
    // RESTRICTIONS: not the Hyper-adaptation selected at the start of the first battle round (Swarming Instincts).
    EXPECT_EQ(legal_actions(gs, Side::B),
              (std::vector<GameAction>{action::ChooseRuleOption{1}, action::ChooseRuleOption{2}}));
    EXPECT_NE(refusal(gs, Side::B, action::ChooseRuleOption{0}).find("restriction"), std::string::npos);
    paced(gs, action::ChooseRuleOption{1});
    // One choice for both units (made once for the stratagem's targets).
    drive(gs, [](const GameState& g) { return !g.flow.rule_running && g.flow.rule_queue.empty(); });
    const auto e = entries(gs, "PREDATORY IMPERATIVE");
    ASSERT_EQ(e.size(), 2u);
    for (const ActiveRuleEffect& x : e) {
        EXPECT_EQ(x.option, std::optional<std::uint32_t>(1));
        EXPECT_EQ(x.until, RuleLifetime::UntilYourNextCommandPhase);
    }
    // Hyper-aggression for those units, in addition to the army's Swarming Instincts (the Hive Tyrant moved away first:
    // its Onslaught aura gives [LETHAL HITS] too).
    row_at(unit_with(gs, Side::B, "Hive Tyrant"), 55, 25, -1);
    const Model& gant = gs.find_unit(gants[0])->models.front();
    const Unit& legion = unit_with(gs, Side::A, "Aspiring Champion");
    const Unit& brute = unit_with(gs, Side::A, "Helbrute");
    const AttackProfile profile = attack_profile(gs, gant, "Fleshborer", legion, kShooting);
    EXPECT_TRUE(has_ability(profile, ability::SustainedHits{1}));
    EXPECT_FALSE(has_kind<ability::LethalHits>(profile));  // Legionaries are no MONSTER or VEHICLE
    EXPECT_TRUE(has_kind<ability::LethalHits>(attack_profile(gs, gant, "Fleshborer", brute, kShooting)));
    // Not for a unit it didn't target.
    Unit* third = nullptr;
    for (Unit& u : gs.units) {
        if (u.side == Side::B && u.name == "Termagants" && u.id != gants[0] && u.id != gants[1]) third = &u;
    }
    ASSERT_NE(third, nullptr);
    EXPECT_FALSE(has_kind<ability::LethalHits>(attack_profile(gs, third->models.front(), "Fleshborer", brute, kShooting)));
}

// ==== Death Frenzy (Invasion Fleet): app 05.04.05 ====

namespace {

// The Chaos Lord (charged: it fights first) engaged with five Genestealers in side A's Fight phase; side B has 1CP.
struct Frenzy {
    GameState gs;
    UnitId lord;
    UnitId stealers;
};

Frenzy frenzy_fight() {
    Frenzy f{build(battle({chaos_lord(20.0f)}, {genestealers()})), {}, {}};
    Unit& st = unit_with(f.gs, Side::B, "Genestealer");
    Unit& lord = unit_with(f.gs, Side::A, "Chaos Lord");
    row_at(st, 20, 30, +1);
    row_below(lord, st.models.front(), 1.0f);
    f.lord = lord.id;
    f.stealers = st.id;
    const UnitId lid = lord.id;
    start_game_paced(f.gs);
    drive(f.gs, [](const GameState& g) { return deciding<decision::DeclareMeleeAttacks>(g, Side::A); },
          [lid](GameState& g) {
              if (phase_of(g.flow.stage) == Phase::Charge) {
                  g.find_unit(lid)->turn_flags.made_charge_move = true;
                  g.command_points = {0, 1};
              }
          });
    return f;
}

// The Chaos Lord's melee attacks declared, Death Frenzy used (or not) on the Genestealers, then its 7 attacks: four
// hits, four wounds and four failed saves (two Genestealers destroyed).
void lord_attacks(Frenzy& f, bool frenzy) {
    paced(f.gs, neutral_action(f.gs));  // its melee attacks declared
    decline_until(f.gs, [](const GameState& g) { return window_at(g, WindowTiming::AfterTargetsSelected, Side::B); });
    ASSERT_TRUE(window_at(f.gs, WindowTiming::AfterTargetsSelected, Side::B)) << describe(f.gs, *f.gs.pending);
    if (frenzy) {
        const std::vector<action::UseStratagem> uses = uses_of(f.gs, Side::B, stratagem_named(f.gs, Side::B, "DEATH FRENZY"));
        ASSERT_EQ(uses.size(), 1u);
        EXPECT_EQ(uses.front().unit, f.stealers);
        paced(f.gs, uses.front());
    }
    drive(f.gs, [](const GameState& g) { return rolling(g, RollKind::Hit); });
    roll(f.gs, {6, 6, 6, 6, 1, 1, 1});
    drive(f.gs, [](const GameState& g) { return rolling(g, RollKind::Wound); });
    roll(f.gs, {6, 6, 6, 6});
    drive(f.gs, [](const GameState& g) { return rolling(g, RollKind::Save); });
    roll(f.gs, {1, 1, 1, 1});
}

}  // namespace

TEST(AR_DeathFrenzy, OnA4PlusADestroyedModelFightsWithItsUnitAfterTheAttackingUnitThenIsRemoved) {
    Frenzy f = frenzy_fight();
    lord_attacks(f, true);
    drive(f.gs, [](const GameState& g) { return rolling(g, RollKind::FightOnDeath); });
    EXPECT_EQ(f.gs.pending->side, Side::B);
    EXPECT_EQ(f.gs.find_unit(f.stealers)->models.size(), 3u);  // destroyed: not on the battlefield yet
    const auto first = events_of<event::FightOnDeathRolled>(roll(f.gs, {4}));
    ASSERT_EQ(first.size(), 1u);
    EXPECT_TRUE(first.front().stays);
    EXPECT_EQ(first.front().rule, "DEATH FRENZY");
    EXPECT_EQ(f.gs.find_unit(f.stealers)->models.size(), 4u);  // back: not removed from play
    ASSERT_TRUE(rolling(f.gs, RollKind::FightOnDeath));
    const auto second = events_of<event::FightOnDeathRolled>(roll(f.gs, {3}));
    ASSERT_EQ(second.size(), 1u);
    EXPECT_FALSE(second.front().stays);  // on a 3 it is removed
    EXPECT_EQ(f.gs.find_unit(f.stealers)->models.size(), 4u);
    ASSERT_EQ(f.gs.flow.fighting_dead.size(), 1u);
    // It fights after the attacking unit, with its unit (outside the alternation).
    drive(f.gs, [](const GameState& g) { return deciding<decision::ForcedFight>(g, Side::B); });
    std::vector<GameEvent> events;
    paced(f.gs, action::SelectToFight{f.stealers, FightType::Normal});
    for (int i = 0; i < 200 && f.gs.pending && f.gs.flow.fight && f.gs.flow.fight->unit == f.stealers; ++i) {
        const auto e = apply_action_paced(f.gs, decider(f.gs), neutral(f.gs));
        events.insert(events.end(), e.begin(), e.end());
    }
    EXPECT_EQ(events_of<event::FightingDeadRemoved>(events).size(), 1u);
    EXPECT_TRUE(f.gs.flow.fighting_dead.empty());
    EXPECT_EQ(f.gs.find_unit(f.stealers)->models.size(), 3u);
    EXPECT_TRUE(f.gs.find_unit(f.stealers)->phase_flags.selected_to_fight);
}

TEST(AR_DeathFrenzy, WithoutTheStratagemTheDestroyedModelsAreRemovedAtOnce) {
    Frenzy f = frenzy_fight();
    lord_attacks(f, false);
    drive(f.gs, [](const GameState& g) { return g.flow.attack.has_value() == false || rolling(g, RollKind::FightOnDeath); });
    EXPECT_FALSE(rolling(f.gs, RollKind::FightOnDeath));
    EXPECT_EQ(f.gs.find_unit(f.stealers)->models.size(), 3u);
    EXPECT_TRUE(f.gs.flow.fights_on_death.empty());
}

TEST(R05_04_05_FightOnDeath, AFailedRollRemovesTheModelAndNoFightFollows) {
    Frenzy f = frenzy_fight();
    lord_attacks(f, true);
    drive(f.gs, [](const GameState& g) { return rolling(g, RollKind::FightOnDeath); });
    roll(f.gs, {3});
    roll(f.gs, {1});
    EXPECT_TRUE(f.gs.flow.fighting_dead.empty());
    EXPECT_TRUE(f.gs.flow.forced_fights.empty());
    EXPECT_EQ(f.gs.find_unit(f.stealers)->models.size(), 3u);
}

TEST(R05_04_05_FightOnDeath, AModelWhoseUnitHasFoughtThisPhaseIsRemovedWithoutARoll) {
    Frenzy f = frenzy_fight();
    f.gs.find_unit(f.stealers)->phase_flags.selected_to_fight = true;  // as if it had fought
    lord_attacks(f, true);
    drive(f.gs, [](const GameState& g) { return !g.flow.attack.has_value() || rolling(g, RollKind::FightOnDeath); });
    EXPECT_FALSE(rolling(f.gs, RollKind::FightOnDeath));
    EXPECT_EQ(f.gs.find_unit(f.stealers)->models.size(), 3u);
}

TEST(R05_04_05_FightOnDeath, EveryModelThatStaysFightsWithItsUnitAndIsRemovedOnceItHasFought) {
    Frenzy f = frenzy_fight();
    lord_attacks(f, true);
    drive(f.gs, [](const GameState& g) { return rolling(g, RollKind::FightOnDeath); });
    roll(f.gs, {5});
    roll(f.gs, {6});
    ASSERT_EQ(f.gs.flow.fighting_dead.size(), 2u);
    EXPECT_EQ(f.gs.find_unit(f.stealers)->models.size(), 5u);
    // Its five models fight (the forced fight, 12.08's way); then both destroyed ones are removed.
    drive(f.gs, [](const GameState& g) { return deciding<decision::ForcedFight>(g, Side::B); });
    paced(f.gs, action::SelectToFight{f.stealers, FightType::Normal});
    drive(f.gs, [](const GameState& g) { return phase_of(g.flow.stage) != Phase::Fight; });
    EXPECT_TRUE(f.gs.flow.fighting_dead.empty());
    EXPECT_TRUE(f.gs.flow.fights_on_death.empty());
    EXPECT_EQ(f.gs.find_unit(f.stealers)->models.size(), 3u);
}

// ==== Black Crusade (Veterans of the Long War) ====

TEST(AR_BlackCrusade, OfferedAtTheStartOfYourMovementPhaseForAHereticAstartesInfantryUnit) {
    GameState gs = build(battle({legionaries(), chaos_lord()}, {termagants()}));
    start_game_paced(gs);
    drive(gs,
          [](const GameState& g) {
              return window_at(g, WindowTiming::StartOfPhase, Side::A) && phase_of(g.flow.stage) == Phase::Movement;
          },
          [](GameState& g) {
              if (phase_of(g.flow.stage) == Phase::Command) g.command_points = {1, 0};
          });
    const Stratagem crusade = stratagem_named(gs, Side::A, "BLACK CRUSADE");
    const std::vector<action::UseStratagem> uses = uses_of(gs, Side::A, crusade);
    ASSERT_FALSE(uses.empty());
    const UnitId legion = unit_with(gs, Side::A, "Aspiring Champion").id;
    const auto it = std::find_if(uses.begin(), uses.end(), [legion](const action::UseStratagem& u) { return u.unit == legion; });
    ASSERT_NE(it, uses.end());
    EXPECT_FALSE(record_eligible_after(gs, *gs.find_unit(legion), false, MoveType::Advance));
    paced(gs, *it);
    const auto e = entries(gs, "BLACK CRUSADE");
    ASSERT_EQ(e.size(), 1u);
    EXPECT_EQ(e.front().until, RuleLifetime::Turn);
    // Eligible to shoot in a turn in which it Advanced or Fell Back (not to charge).
    EXPECT_TRUE(record_eligible_after(gs, *gs.find_unit(legion), false, MoveType::Advance));
    EXPECT_TRUE(record_eligible_after(gs, *gs.find_unit(legion), false, MoveType::FallBack));
    EXPECT_FALSE(record_eligible_after(gs, *gs.find_unit(legion), true, MoveType::Advance));
}

TEST(AR_BlackCrusade, ItsBoltWeaponsHaveDevastatingWoundsUntilItsUnitHasInflictedSixWoundsWithThem) {
    GameState gs = build(battle({legionaries()}, {termagants()}));
    const Unit& legion = unit_with(gs, Side::A, "Aspiring Champion");
    const Unit& gants = unit_with(gs, Side::B, "Termagants");
    const Model& m = legion.models.back();
    EXPECT_FALSE(has_kind<ability::DevastatingWounds>(attack_profile(gs, m, "Boltgun", gants, kShooting)));
    set_entry(gs, "BLACK CRUSADE", Side::A, legion.id, std::nullopt, RuleLifetime::Turn);
    for (const std::string weapon : {"Boltgun", "Bolt pistol"}) {
        const AttackProfile p = attack_profile(gs, m, weapon, gants, kShooting);
        EXPECT_TRUE(has_kind<ability::DevastatingWounds>(p)) << weapon;
        EXPECT_TRUE(p.devastating_count.has_value()) << weapon;
    }
    gs.rule_effects.back().wounds = 5;
    EXPECT_TRUE(has_kind<ability::DevastatingWounds>(attack_profile(gs, m, "Boltgun", gants, kShooting)));
    gs.rule_effects.back().wounds = 6;  // the 7th wound: no longer
    const AttackProfile seventh = attack_profile(gs, m, "Boltgun", gants, kShooting);
    EXPECT_FALSE(has_kind<ability::DevastatingWounds>(seventh));
    EXPECT_FALSE(seventh.devastating_count.has_value());
}

TEST(AR_BlackCrusade, TheMortalWoundsItsDevastatingWoundsInflictAreCounted) {
    GameState gs = build(battle({legionaries()}, {termagants()}));
    Unit& legion = unit_with(gs, Side::A, "Aspiring Champion");
    Unit& t = unit_with(gs, Side::B, "Termagants");
    row_at(t, 20, 30, +1);
    row_below(legion, t.models.front(), 8.0f);
    const UnitId lid = legion.id;
    const UnitId tid = t.id;
    start_game_paced(gs);
    drive(gs, [](const GameState& g) { return deciding<decision::Shoot>(g, Side::A); });
    set_entry(gs, "BLACK CRUSADE", Side::A, lid, std::nullopt, RuleLifetime::Turn);
    paced(gs, fire(gs, lid, "Boltgun", tid));
    drive(gs, [](const GameState& g) { return rolling(g, RollKind::Hit); });
    roll(gs, {3, 3, 3, 3, 3, 1, 1, 1, 1, 1});  // five hits of ten (A2 each, BS 3+)
    drive(gs, [](const GameState& g) { return rolling(g, RollKind::Wound); });
    roll(gs, {6, 6, 6, 2, 2});  // three critical wounds: 3 mortal wounds (D 1 each)
    drive(gs, [](const GameState& g) { return !g.flow.attack.has_value(); });
    const auto e = entries(gs, "BLACK CRUSADE");
    ASSERT_EQ(e.size(), 1u);
    EXPECT_EQ(e.front().wounds, 3);
}

// ==== D-153: off, and saves ====

TEST(D153_Off, WithoutArmyRulesNoHyperAdaptationIsSelected) {
    GameState gs = build_game_state(small_battle({legionaries()}, {termagants()}), stock_resolver());
    start_game_paced(gs);
    drive(gs, [](const GameState& g) { return deciding<decision::MoveUnits>(g, Side::A); });
    EXPECT_TRUE(gs.rule_effects.empty());
}

TEST(D153_Save, TheNewFieldsRoundTripAndAreOmittedWhenUnset) {
    GameState gs = build(battle({legionaries()}, {termagants()}));
    const Json plain = gs;
    for (const char* key : {"fights_on_death", "fighting_dead"}) EXPECT_FALSE(plain.at("flow").contains(key)) << key;
    set_entry(gs, "BLACK CRUSADE", Side::A, gs.units.front().id, std::nullopt, RuleLifetime::Turn);
    EXPECT_FALSE(Json(gs.rule_effects.back()).contains("wounds"));
    gs.rule_effects.back().wounds = 4;
    const Unit& b = unit_with(gs, Side::B, "Termagants");
    gs.flow.fights_on_death.push_back(FightOnDeathEntry{b.id, b.models.front(), 4, std::nullopt});
    gs.flow.fighting_dead.push_back(FightOnDeathEntry{b.id, b.models.back(), 4, 5});
    AttackFlow f;
    f.attacker = b.id;
    f.precision_hits = 2;
    f.pools.push_back(AttackPool{0, 1, 1});
    gs.flow.attack = f;
    const Json j = gs;
    EXPECT_EQ(j.at("flow").at("attack").at("precision_hits"), 2);
    EXPECT_EQ(Json(gs.rule_effects.back()).at("wounds"), 4);
    EXPECT_EQ(j.get<GameState>(), gs);
    AttackProfile p;
    EXPECT_FALSE(Json(p).contains("precision_on_critical_hit"));
    EXPECT_FALSE(Json(p).contains("devastating_count"));
    p.precision_on_critical_hit = true;
    p.devastating_count = RuleBlockRef{1, 0, 1};
    EXPECT_EQ(Json(p).get<AttackProfile>(), p);
}

TEST(D153_Save, TheNewDecisionEventsAndRollRoundTrip) {
    const std::vector<GameEvent> events{event::FightOnDeathRolled{"DEATH FRENZY", UnitId{3}, ModelId{12}, 5, 4, true},
                                        event::FightingDeadRemoved{UnitId{3}, ModelId{12}}};
    for (const GameEvent& e : events) EXPECT_EQ(Json(e).get<GameEvent>(), e) << Json(e).dump();
    EXPECT_EQ(roll_kind_from_name(roll_kind_name(RollKind::FightOnDeath)), RollKind::FightOnDeath);
    EXPECT_EQ(roll_rule(RollKind::FightOnDeath), "05.04.05");
}

// ==== D153_Replay: tests/replays/m151_army_rules.json (army rules on) ====

namespace {

std::filesystem::path m151_path() { return repo_root() / "tests/replays/m151_army_rules.json"; }

// The stock rules (both Strike Force lists' inventories and records), Legionaries 15" from ten Termagants, seed 151.
GameState m151_initial() {
    GameState gs = build(battle({legionaries()}, {termagants()}));
    row_at(unit_with(gs, Side::B, "Termagants"), 20, 30, +1);
    row_at(unit_with(gs, Side::A, "Aspiring Champion"), 20, 14, -1);
    gs.dice.seed = 151;
    return gs;
}

// Hive Predators selected at the start of the first battle round; Black Crusade on the Legionaries at the start of
// Side A's Movement phase; the Legionaries Advance 1" and shoot their boltguns at the Termagants ([DEVASTATING WOUNDS],
// counted); every other answer neutral (every roll made, every other window declined). It stops at the Charge phase.
Match m151_match(GameState initial) {
    Match match(std::move(initial), RollMode::Paced);
    GameState copy = match.state();
    const UnitId legion = unit_with(copy, Side::A, "Aspiring Champion").id;
    const UnitId gants = unit_with(copy, Side::B, "Termagants").id;
    bool crusade = false;
    bool moved = false;
    bool shot = false;
    for (int guard = 0; guard < 600 && match.state().pending; ++guard) {
        const GameState& gs = match.state();
        if (phase_of(gs.flow.stage) == Phase::Charge) break;
        GameAction a = neutral(gs);
        if (deciding<decision::ChooseRuleOption>(gs, Side::B)) a = action::ChooseRuleOption{2};
        if (!crusade && window_at(gs, WindowTiming::StartOfPhase, Side::A) && phase_of(gs.flow.stage) == Phase::Movement) {
            a = action::UseStratagem{stratagem_named(gs, Side::A, "BLACK CRUSADE"), legion, std::nullopt};
            crusade = true;
        } else if (!moved && deciding<decision::MoveUnits>(gs, Side::A)) {
            a = action::StartMove{legion, MoveType::Advance};
            moved = true;
        } else if (std::holds_alternative<decision::MoveModels>(gs.pending->kind) && gs.flow.move &&
                   gs.flow.move->unit == legion && gs.flow.move->paths.empty()) {
            std::vector<std::pair<ModelId, Position>> to;
            for (const Model& m : gs.find_unit(legion)->models) {
                to.emplace_back(m.id, Position{m.position.x, m.position.y + in(1.0f), 0});
            }
            for (const auto& [id, at] : to) {
                const ValidationResult v = match.submit(Side::A, action::ProposeModelMove{id, {at}});
                if (!v.ok()) ADD_FAILURE() << v.reasons.front();
            }
            a = action::CommitUnitMove{};
        } else if (!shot && deciding<decision::Shoot>(gs, Side::A)) {
            a = fire(gs, legion, "Boltgun", gants);
            shot = true;
        }
        const ValidationResult v = match.submit(decider(match.state()), a);
        if (!v.ok()) {
            ADD_FAILURE() << describe(match.state(), *match.state().pending) << ": " << v.reasons.front();
            break;
        }
    }
    return match;
}

}  // namespace

TEST(D153_Replay, TheM151ReplayPlaysTheArmyRulesHivePredatorsAndBlackCrusade) {
    const Replay saved = load_replay(m151_path());
    EXPECT_EQ(saved.format, kReplayFormatMissionSequence);  // written before format 9 (D-199)
    const ReplayResult r = run_replay(saved, repo_root());
    ASSERT_TRUE(r.ok()) << *r.failed_step << ": " << r.reasons.front();
    EXPECT_EQ(replay_expectation(r.final_state), saved.expect);
    EXPECT_EQ(phase_of(r.final_state.flow.stage), Phase::Charge);
    ASSERT_TRUE(r.final_state.army_rules);
    const auto hyper = entries(r.final_state, "Hyper Adaptions");
    ASSERT_EQ(hyper.size(), 1u);
    EXPECT_EQ(hyper.front().option, std::optional<std::uint32_t>(2));
    const auto crusade = entries(r.final_state, "BLACK CRUSADE");
    ASSERT_EQ(crusade.size(), 1u);
    EXPECT_TRUE(r.final_state.find_unit(crusade.front().unit.value())->turn_flags.advanced);
    std::printf("M151 replay: Black Crusade counted %d wound(s)\n", crusade.front().wounds);
    const Match match = m151_match(m151_initial());
    EXPECT_EQ(match.steps(), saved.steps);
    EXPECT_EQ(match.state(), r.final_state);
}

// Writes tests/replays/m151_army_rules.json. Run on purpose only:
//   wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D153_Replay.DISABLED_RegenerateM151Replay
TEST(D153_Replay, DISABLED_RegenerateM151Replay) {
    const Match match = m151_match(m151_initial());
    Replay replay = match.to_replay(
        "M151 (D-153): a battle with army rules on (the stock Strike Force lists' rules and records): Legionaries against "
        "ten Termagants, seed 151. Hive Predators selected at the start of the first battle round; Black Crusade on the "
        "Legionaries at the start of Side A's Movement phase; they Advance 1\" and shoot their boltguns at the "
        "Termagants ([DEVASTATING WOUNDS], its wounds counted). Every other answer neutral; it stops at the Charge "
        "phase.");
    const ReplayResult r = run_replay(replay, repo_root());
    ASSERT_TRUE(r.ok()) << *r.failed_step << ": " << r.reasons.front();
    replay.expect = replay_expectation(r.final_state);
    std::printf("steps %zu\n", replay.steps.size());
    save_replay(replay, m151_path());
}
