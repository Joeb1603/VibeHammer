// M158 (D-164): what a record can say about when and for whom its effects hold: the unit's state as a filter part (D-163's
// C1-C8: Starting Strength and Half-strength, Battle-shocked, this turn's moves and this phase's targeting, objective
// range and control, the opponent's zone, the battlefield edges, other units near, another rule's aura, the unit's
// make-up, one of several), an effect's "while" on the rule's own unit, the attack's own conditions (C9: a Psychic Attack,
// the closest target, a hidden target, S greater than T; the attacking unit's state, "against" too), the modifiers of a
// test and of a roll step (C10), a step's "if" and "unless", "who": "selected" (W1), an aura on enemy units' tests (W2),
// some models of a unit or an aura (W3), the new lifetimes (D1: until the start of your next turn, Movement or Shooting
// phase, the end of your next Fight phase or your opponent's next turn, until this unit has shot), a choice of each
// option once (F2) and one record for several datasheets (F1). Test-only records: tests/data/rules/d164_*.json.

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/data/load_error.hpp"
#include "core/dice/dice.hpp"
#include "core/engine/attack_flow.hpp"
#include "core/engine/engine.hpp"
#include "core/rules/attacks.hpp"
#include "core/rules/characteristics.hpp"
#include "core/rules/leadership.hpp"
#include "core/rules/record_effects.hpp"
#include "core/serialization/engine_json.hpp"
#include "core/serialization/json.hpp"
#include "core/state/game_state.hpp"
#include "core/state/mission.hpp"
#include "core/state/queries.hpp"
#include "core/state/rule_record.hpp"
#include "core/state/rule_uses.hpp"
#include "support/army_rules_helpers.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::test;
using Json = nlohmann::json;

namespace {

// The stock lists' inventories with none of their records applied, so only the test records given play.
Json only_test_records(Json scenario) {
    scenario = with_stock_rules(std::move(scenario));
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
    return scenario;
}

Json legionaries(float x = 30.0f) {
    return unit_json("chaos_chaos_space_marines/legionaries.json",
                     {{"Aspiring Champion", 1, {"Close combat weapon", "Bolt pistol", "Boltgun"}},
                      {"Legionary w/ boltgun", 4, {"Boltgun", "Bolt pistol", "Close combat weapon"}}},
                     x);
}

Json sorcerer(float x = 45.0f) {
    return unit_json("chaos_chaos_space_marines/sorcerer.json", {{"Sorcerer", 1, {"Bolt pistol", "Infernal Gaze", "Force weapon"}}},
                     x);
}

Json termagants(float x = 20.0f) {
    return unit_json("tyranids/termagants.json", {{"Termagants", 10, {"Fleshborer", "Chitinous claws and teeth"}}}, x);
}

Json chaos_lord(float x = 50.0f) {
    return unit_json("chaos_chaos_space_marines/chaos_lord.json", {{"Chaos Lord", 1, {"Plasma pistol", "Astartes chainblade"}}},
                     x);
}

Json hive_tyrant(float x = 45.0f) {
    return unit_json("tyranids/hive_tyrant.json",
                     {{"Hive Tyrant", 1, {"Heavy venom cannon", "Monstrous bonesword and lash whip"}}}, x);
}

// The CSM list with a Sorcerer in it, so its inventory lists the Sorcerer.
ArmyList csm_with_sorcerer() {
    ArmyList list = csm_strike_force();
    ArmyUnit s;
    s.unit_file = "data/units/chaos_chaos_space_marines/sorcerer.json";
    list.units.push_back(s);
    return list;
}

std::uint32_t record_index(const GameState& gs, const std::string& name) {
    for (std::uint32_t i = 0; i < gs.army_rules->records.size(); ++i) {
        if (record_name(gs, i) == name) return i;
    }
    throw std::logic_error("no record " + name);
}

std::vector<ActiveRuleEffect> entries(const GameState& gs, const std::string& name) {
    std::vector<ActiveRuleEffect> out;
    const std::uint32_t ri = record_index(gs, name);
    for (const ActiveRuleEffect& x : gs.rule_effects) {
        if (x.record == ri) out.push_back(x);
    }
    return out;
}

// Each model of the unit at (x_in + 2" * i, y_in).
void line_up(Unit& u, float x_in, float y_in) {
    for (std::size_t i = 0; i < u.models.size(); ++i) {
        u.models[i].position = Position{in(x_in + 2.0f * static_cast<float>(i)), in(y_in), 0.0f};
    }
}

void place(Model& m, float x_in, float y_in) { m.position = Position{in(x_in), in(y_in), 0.0f}; }

Unit& unit_named(GameState& gs, Side side, const std::string& name, std::size_t nth = 0) {
    for (Unit& u : gs.units) {
        if (u.side == side && u.name == name && nth-- == 0) return u;
    }
    throw std::logic_error("no unit " + name);
}

std::size_t modifiers_of(const GameState& gs, const Unit& attacker, const Model& m, const std::string& weapon,
                         const Unit& target, ModifiedValue v) {
    return record_attack_effects(gs, attacker, m, weapon_of(m, weapon), target).of(v).size();
}

// The neutral answer, paced: a roll made (the state's dice), a window declined, a pre-battle ability skipped, a unit
// remaining stationary, every other decision its first listed answer.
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

template <typename Stop>
std::vector<GameEvent> drive(GameState& gs, Stop stop, int guard = 800) {
    std::vector<GameEvent> events;
    for (int i = 0; i < guard && gs.pending && !stop(gs); ++i) {
        std::vector<GameEvent> e = apply_action_paced(gs, decider(gs), neutral(gs));
        events.insert(events.end(), e.begin(), e.end());
    }
    EXPECT_TRUE(stop(gs)) << (gs.pending ? describe(gs, *gs.pending) : std::string("no decision"));
    return events;
}

auto at_phase(Side side, Phase phase, int round) {
    return [side, phase, round](const GameState& g) {
        return g.flow.battle_round == round && turn_side(g) == side && phase_of(g.flow.stage) == phase;
    };
}

std::string refusal(const Json& record) {
    try {
        (void)parse_rule_record(record, "test");
    } catch (const DataError& e) {
        return e.what();
    }
    return "accepted";
}

Json base_record(Json effects) {
    return Json{{"kind", "vibehammer-army-rule"},
                {"source",
                 {{"kind", "datasheet_ability"}, {"datasheet", "d164-test-0099"}, {"name", "Probe"}, {"hash", "fnv1a64:d164000000000099"}}},
                {"effects", std::move(effects)}};
}

Json one_effect(Json effect) { return base_record(Json::array({std::move(effect)})); }

// ---- A battle: Legionaries (side A) and two Termagant units (side B) with the records given. ----
struct Battle {
    GameState gs;
    UnitId legion;
    UnitId gants;
    UnitId gants2;
};

// A record written in the test (its source key its own), as `name` for the units named.
struct InlineRecord {
    Side side;
    std::string name;
    Json record;
    std::vector<std::string> units;
};

void add_inline_record(Json& scenario, const InlineRecord& x) {
    const RuleRecord r = parse_rule_record(x.record, x.name);
    InventoryRule rule{r.key, x.name, r.hash, x.units, RuleStatus::Record, "D-148: by its record"};
    scenario["army_rules"][x.side == Side::A ? "A" : "B"]["rules"].push_back(Json(rule));
    scenario["army_rules"]["records"].push_back(r.json);
}

// A record with one effect and its own source key (`n` tells two in one battle apart).
Json probe_record(Json effect, int n = 0) {
    Json r = one_effect(std::move(effect));
    r["source"]["datasheet"] = "d164-test-01" + std::to_string(10 + n);
    r["source"]["name"] = "Probe " + std::to_string(n);
    r["source"]["hash"] = "fnv1a64:d1640000000001" + std::to_string(10 + n);
    return r;
}

Battle battle(const std::vector<std::pair<Side, std::pair<std::string, std::vector<std::string>>>>& records,
              std::vector<Json> extra_a = {}, std::vector<Json> extra_b = {}, const ArmyList& list_a = csm_strike_force(),
              const std::vector<InlineRecord>& inline_records = {}, Json first_a = legionaries()) {
    std::vector<Json> a{std::move(first_a)};
    a.insert(a.end(), extra_a.begin(), extra_a.end());
    std::vector<Json> b{termagants(10.0f), termagants(40.0f)};
    b.insert(b.end(), extra_b.begin(), extra_b.end());
    Json scenario = small_battle(a, b);
    add_army_rules(scenario, list_a, tyranids_strike_force(), stock_factions(), stock_resolver());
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
    for (const auto& [side, rec] : records) add_test_record(scenario, side, rec.first, rec.second);
    for (const InlineRecord& x : inline_records) add_inline_record(scenario, x);
    Battle out{build(scenario), {}, {}, {}};
    out.legion = unit_named(out.gs, Side::A, "Legionaries").id;
    out.gants = unit_named(out.gs, Side::B, "Termagants", 0).id;
    out.gants2 = unit_named(out.gs, Side::B, "Termagants", 1).id;
    line_up(*out.gs.find_unit(out.legion), 10.0f, 10.0f);
    line_up(*out.gs.find_unit(out.gants), 10.0f, 30.0f);
    line_up(*out.gs.find_unit(out.gants2), 10.0f, 38.0f);
    return out;
}

}  // namespace

// ==== The record format (the parser) ====

TEST(D164_Reader, TheTestRecordsReadAndWriteBack) {
    for (const std::string name :
         {"d164_steadfast", "d164_dread", "d164_mark", "d164_rites", "d164_omens", "d164_imperatives", "d164_damaged"}) {
        SCOPED_TRACE(name);
        const RuleRecord r = test_record(name);
        EXPECT_EQ(Json(r), read_json_file(repo_root() / "tests/data/rules" / (name + ".json")));
    }
    const RuleRecord steadfast = test_record("d164_steadfast");
    EXPECT_EQ(steadfast.effects[0].while_unit->strength, RecordStrength::BelowStarting);
    EXPECT_EQ(steadfast.effects[1].models->types, (std::vector<std::string>{"Aspiring Champion"}));
    EXPECT_TRUE(std::get<RecordModify>(steadfast.effects[2].blocks[0]).attacks.target.battle_shocked.value());
    EXPECT_TRUE(std::get<RecordModify>(steadfast.effects[3].blocks[0]).attacks.closest);
    EXPECT_TRUE(std::get<RecordModify>(steadfast.effects[4].blocks[0]).attacks.s_greater_than_t);
    EXPECT_TRUE(steadfast.effects[5].while_on_battlefield);
    EXPECT_EQ(steadfast.effects[5].while_unit->objective, RecordObjectiveRange::Any);
    EXPECT_TRUE(std::get<RecordModify>(steadfast.effects[6].blocks[0]).attacks.psychic);
    const RuleRecord mark = test_record("d164_mark");
    EXPECT_EQ(mark.effects[0].who, RecordWho::Selected);
    EXPECT_EQ(mark.effects[0].lifetime, RuleLifetime::UntilYourNextTurn);
    const RuleRecord rites = test_record("d164_rites");
    ASSERT_EQ(rites.effects[0].step_if.size(), 2u);
    EXPECT_EQ(rites.effects[0].step_unless, (std::vector<bool>{false, true}));
    const RuleRecord omens = test_record("d164_omens");
    EXPECT_EQ(std::get<RecordRollStep>(omens.effects[0].steps[0]).modifiers.size(), 2u);
    EXPECT_TRUE(std::get<RecordChoose>(test_record("d164_imperatives").effects[0].steps[0]).once_each);
    const RuleRecord dread = test_record("d164_dread");
    EXPECT_TRUE(std::get<RecordModify>(dread.effects[0].blocks[0]).value == ModifiedValue::BattleShockRoll);
    EXPECT_TRUE(dread.effects[2].aura.models.has_value());
}

TEST(D164_Reader, EveryStatePartParses) {
    const Json filter = {{"side", "enemy"},
                         {"strength", "at_or_below_half"},
                         {"battle_shocked", false},
                         {"this_turn", {"charged", "advanced", "fell_back", "disembarked", "arrived", "deep_strike"}},
                         {"this_phase", {"targeted"}},
                         {"objective", "not_controlled"},
                         {"opponent_zone", {{"wholly_within_in", 9}}},
                         {"edge", {{"within_in", 6}}},
                         {"near", {{"within_in", 3}, {"units", {{"side", "friendly"}, {"keywords", {"CHARACTER"}}}}, {"none", true}}},
                         {"in_aura", "Synapse"},
                         {"models", {{"contains", {"Aspiring Champion"}}, {"at_least", 5}}},
                         {"any_of", {{{"battle_shocked", true}}, {{"strength", "below_half"}}}}};
    const Json record = one_effect({{"when", {{"on", "start_of_turn"}, {"player", "self"}}},
                                    {"who", "unit"},
                                    {"do", {{{"select", {{"units", filter}, {"count", 1}}}}}}});
    ASSERT_EQ(refusal(record), "accepted");
    const RuleRecord r = parse_rule_record(record, "test");
    const RecordUnitFilter& f = std::get<RecordSelect>(r.effects[0].steps[0]).units;
    EXPECT_EQ(f.strength, RecordStrength::AtOrBelowHalf);
    EXPECT_EQ(f.battle_shocked, std::optional<bool>(false));
    EXPECT_EQ(f.this_turn.size(), 6u);
    EXPECT_EQ(f.this_phase, (std::vector<RecordEvent>{RecordEvent::Targeted}));
    EXPECT_EQ(f.objective, RecordObjectiveRange::NotControlled);
    EXPECT_EQ(f.opponent_zone_in, 9);
    EXPECT_EQ(f.edge_in, 6);
    EXPECT_EQ(f.near_in, 3);
    EXPECT_TRUE(f.near_none);
    EXPECT_EQ(f.near.front().keywords, (std::vector<std::string>{"CHARACTER"}));
    EXPECT_EQ(f.in_aura, "Synapse");
    EXPECT_EQ(f.at_least_models, 5);
    EXPECT_EQ(f.any_of.size(), 2u);
    EXPECT_TRUE(f.reads_state());
}

TEST(D164_Reader, MalformedConditionsAreRefusedWithTheirReason) {
    // The default is null, not Json::object(): MSVC refuses a qualified name in a lambda's default argument (C2653).
    const auto passive = [](Json do_, Json extra = nullptr) {
        Json e = {{"who", "unit"}, {"do", std::move(do_)}};
        if (extra.is_object()) e.update(extra);
        return one_effect(e);
    };
    const Json ld = Json::array({{{"modify", {{"value", "Ld"}, {"improve", 1}}}}});
    const std::vector<std::pair<Json, std::string>> cases{
        {passive(ld, {{"while", {{"strength", "half"}}}}), "D-164: a strength is"},
        {passive(ld, {{"while", {{"this_turn", {"targeted"}}}}}), "\"targeted\" is this phase's"},
        {passive(ld, {{"while", {{"this_phase", {"charged"}}}}}), "\"targeted\" is this phase's"},
        {passive(ld, {{"while", {{"this_turn", {"flew"}}}}}), "is not an event"},
        {passive(ld, {{"while", {{"objective", "near"}}}}), "an objective range is"},
        {passive(ld, {{"while", {{"near", {{"within_in", 6}}}}}}), "near names its units"},
        {passive(ld, {{"while", {{"near", {{"within_in", 6}, {"units", {{"keywords", {"X"}}}}}}}}}), "near's units name their side"},
        {passive(ld, {{"while", {{"near", {{"engaged", true}, {"units", {{"side", "friendly"}}}}}}}}), "Engagement Range is of enemy"},
        {passive(ld, {{"while", {{"near", {{"within_in", 6}, {"engaged", true}, {"units", {{"side", "enemy"}}}}}}}}),
         "near is \"within_in\" N or \"engaged\""},
        {passive(ld, {{"while", {{"any_of", {{{"battle_shocked", true}}}}}}}), "\"any_of\" lists two or more"},
        {passive(ld, {{"while", {{"models", {{"except", {"X"}}}}}}}), "\"except\" goes with \"every_other\""},
        {passive(ld, {{"while", {{"side", "friendly"}}}}), "the rule's own unit's (no side)"},
        {passive(ld, {{"models", {{"battle_shocked", true}}}}), "an effect's \"models\" are of model keywords"},
        {passive(Json::array({{{"grant", {{"core_ability", "Deep Strike"}}}}}), {{"while", {{"battle_shocked", true}}}}),
         "Lone Operative, Stealth, Fights First"},  // M161 (D-167): those three while a condition holds (M168: and FNP)
        {passive(ld, {{"who", "selected"}}), "\"selected\" is a triggered effect's or a stratagem's who"},
        {one_effect({{"when", {{"on", "start_of_turn"}, {"player", "self"}}}, {"who", "selected"}, {"for", "turn"},
                     {"do", ld}}),
         "goes with one select step"},
        {one_effect({{"when", {{"on", "start_of_turn"}, {"player", "self"}}}, {"who", "selected"}, {"for", "turn"},
                     {"do", Json::array({{{"select", {{"units", {{"side", "enemy"}}}, {"count", 1}}}},
                                         {{"select", {{"units", {{"side", "enemy"}}}, {"count", 1}}}},
                                         {{"modify", {{"value", "hit"}, {"subtract", 1}}}}})}}),
         "goes with one select step"},
        {one_effect({{"when", {{"on", "start_of_turn"}, {"player", "self"}}}, {"who", "unit"}, {"for", "until_tea"},
                     {"do", ld}}),
         "until_has_shot"},
        {passive(Json::array({{{"modify", {{"value", "hit"}, {"add", 1}, {"attacks", {{"closest", false}}}}}}})),
         "'closest' is true or omitted"},
        {one_effect({{"when", {{"on", "start_of_turn"}, {"player", "self"}}}, {"who", "unit"},
                     {"do", {{{"if", {{"side", "enemy"}}}, {"cp", 1}}}}}),
         "a step's \"if\" is the rule's unit's"},
        {one_effect({{"when", {{"on", "start_of_turn"}, {"player", "self"}}}, {"who", "unit"},
                     {"do", {{{"choose", {{"options", {{{{"modify", {{"value", "M"}, {"add", 1}}}}}, {{{"modify", {{"value", "OC"}, {"add", 1}}}}}}},
                                          {"once_each", false}}}}}}}),
         "\"once_each\" is true or omitted"},
    };
    for (const auto& [record, reason] : cases) {
        SCOPED_TRACE(record.dump());
        EXPECT_NE(refusal(record).find(reason), std::string::npos) << refusal(record);
    }
    // F1: "datasheets" lists two or more, each once.
    Json one = one_effect({{"who", "unit"}, {"do", ld}});
    one["source"].erase("datasheet");
    one["source"]["datasheets"] = {"d164-test-0099"};
    EXPECT_NE(refusal(one).find("\"datasheets\" lists two or more"), std::string::npos);
    one["source"]["datasheets"] = {"d164-test-0099", "d164-test-0099"};
    EXPECT_NE(refusal(one).find("a datasheet is listed once"), std::string::npos);
}

// ==== F1: one record for several datasheets ====

TEST(D164_Sources, ARecordNamingSeveralDatasheetsIsForEachOfThem) {
    const RuleRecord r = test_record("d164_damaged");
    EXPECT_EQ(r.key.id, "d164-test-0007");
    EXPECT_EQ(r.also_ids, (std::vector<std::string>{"d164-test-0008"}));
    for (const std::string id : {"d164-test-0007", "d164-test-0008"}) {
        EXPECT_TRUE(record_is_for(r, RuleKey{RuleKind::DatasheetAbility, id, "Damaged: 1-4 Wounds Remaining", ""})) << id;
    }
    EXPECT_FALSE(record_is_for(r, RuleKey{RuleKind::DatasheetAbility, "d164-test-0009", "Damaged: 1-4 Wounds Remaining", ""}));
    EXPECT_FALSE(record_is_for(r, RuleKey{RuleKind::DatasheetAbility, "d164-test-0008", "Damaged: 1-5 Wounds Remaining", ""}));
}

// ==== C1-C8: the unit's state as a filter part ====

TEST(Appendix_StartingStrength, AFilterReadsStartingStrengthAndHalfStrength) {
    Battle b = battle({});
    Unit& legion = *b.gs.find_unit(b.legion);
    RecordUnitFilter starting;
    starting.strength = RecordStrength::Starting;
    RecordUnitFilter below;
    below.strength = RecordStrength::BelowStarting;
    RecordUnitFilter below_half;
    below_half.strength = RecordStrength::BelowHalf;
    RecordUnitFilter at_or_below_half;
    at_or_below_half.strength = RecordStrength::AtOrBelowHalf;
    EXPECT_TRUE(record_unit_matches(b.gs, starting, Side::A, legion));
    EXPECT_FALSE(record_unit_matches(b.gs, below, Side::A, legion));
    legion.models.pop_back();  // 4 of 5
    EXPECT_FALSE(record_unit_matches(b.gs, starting, Side::A, legion));
    EXPECT_TRUE(record_unit_matches(b.gs, below, Side::A, legion));
    EXPECT_FALSE(record_unit_matches(b.gs, at_or_below_half, Side::A, legion));
    legion.models.pop_back();
    legion.models.pop_back();  // 2 of 5: below half
    EXPECT_TRUE(record_unit_matches(b.gs, below_half, Side::A, legion));
    EXPECT_TRUE(record_unit_matches(b.gs, at_or_below_half, Side::A, legion));
}

TEST(R01_07_BattleShock, AFilterReadsBattleShockAndOneOfSeveralParts) {
    Battle b = battle({});
    Unit& gants = *b.gs.find_unit(b.gants);
    RecordUnitFilter shocked;
    shocked.battle_shocked = true;
    RecordUnitFilter steady;
    steady.battle_shocked = false;
    RecordUnitFilter below_half;
    below_half.strength = RecordStrength::BelowHalf;
    RecordUnitFilter either;
    either.any_of = {shocked, below_half};  // "Battle-shocked and/or Below Half-strength"
    EXPECT_FALSE(record_unit_matches(b.gs, shocked, Side::A, gants));
    EXPECT_TRUE(record_unit_matches(b.gs, steady, Side::A, gants));
    EXPECT_FALSE(record_unit_matches(b.gs, either, Side::A, gants));
    gants.battle_shocked = true;
    EXPECT_TRUE(record_unit_matches(b.gs, shocked, Side::A, gants));
    EXPECT_TRUE(record_unit_matches(b.gs, either, Side::A, gants));
    gants.battle_shocked = false;
    gants.models.resize(4);  // 4 of 10
    EXPECT_TRUE(record_unit_matches(b.gs, either, Side::A, gants));
}

TEST(D164_Events, AFilterReadsThisTurnsMovesAndThisPhasesTargets) {
    Battle b = battle({});
    Unit& legion = *b.gs.find_unit(b.legion);
    const auto did = [&](std::vector<RecordEvent> turn, std::vector<RecordEvent> phase = {}) {
        RecordUnitFilter f;
        f.this_turn = std::move(turn);
        f.this_phase = std::move(phase);
        return record_unit_matches(b.gs, f, Side::A, legion);
    };
    EXPECT_FALSE(did({RecordEvent::Advanced}));
    legion.turn_flags.advanced = true;
    EXPECT_TRUE(did({RecordEvent::Advanced}));
    EXPECT_FALSE(did({RecordEvent::Advanced, RecordEvent::Charged}));  // every one listed
    legion.turn_flags.made_charge_move = true;
    EXPECT_TRUE(did({RecordEvent::Advanced, RecordEvent::Charged}));
    EXPECT_FALSE(did({RecordEvent::FellBack}));
    legion.turn_flags.fell_back = true;
    EXPECT_TRUE(did({RecordEvent::FellBack}));
    // App 20.03.01: set up as Reinforcements (an ingress move); a disembark set-up is not.
    legion.turn_flags.set_up_this_turn = true;
    EXPECT_TRUE(did({RecordEvent::Arrived}));
    legion.turn_flags.disembarked = true;
    EXPECT_FALSE(did({RecordEvent::Arrived}));
    EXPECT_TRUE(did({RecordEvent::Disembarked}));
    EXPECT_FALSE(did({RecordEvent::DeepStrike}));
    legion.turn_flags.deep_struck = true;
    EXPECT_TRUE(did({RecordEvent::DeepStrike}));
    EXPECT_FALSE(did({}, {RecordEvent::Targeted}));
    legion.phase_flags.targeted = true;
    EXPECT_TRUE(did({}, {RecordEvent::Targeted}));
}

TEST(R14_02_ObjectiveControl, AFilterReadsTheUnitsObjectiveRangeAndControl) {
    Battle b = battle({});
    Unit& legion = *b.gs.find_unit(b.legion);
    const auto in_range = [&](RecordObjectiveRange r) {
        RecordUnitFilter f;
        f.objective = r;
        return record_unit_matches(b.gs, f, Side::A, legion);
    };
    EXPECT_FALSE(in_range(RecordObjectiveRange::Any));  // no mission
    EXPECT_TRUE(in_range(RecordObjectiveRange::None));
    Mission mission;
    mission.objectives.push_back(objective_area("Under the champion", legion.models.front().position, 3.0f));
    mission.objectives.push_back(objective_area("Far", Position{in(50.0f), in(20.0f), 0.0f}, 3.0f));
    b.gs.mission = mission;
    EXPECT_TRUE(in_range(RecordObjectiveRange::Any));
    EXPECT_FALSE(in_range(RecordObjectiveRange::None));
    EXPECT_FALSE(in_range(RecordObjectiveRange::Controlled));
    EXPECT_TRUE(in_range(RecordObjectiveRange::NotControlled));
    b.gs.mission->objectives[0].controller = Side::A;
    EXPECT_TRUE(in_range(RecordObjectiveRange::Controlled));
    EXPECT_FALSE(in_range(RecordObjectiveRange::NotControlled));
    b.gs.mission->objectives[1].controller = Side::B;  // out of range: not read
    EXPECT_FALSE(in_range(RecordObjectiveRange::NotControlled));
}

TEST(D164_Positions, AFilterReadsTheOpponentsZoneAndTheBattlefieldEdges) {
    Battle b = battle({});
    Unit& legion = *b.gs.find_unit(b.legion);
    RecordUnitFilter zone;
    zone.opponent_zone_in = 6;  // side B's zone: the north strip, y >= 32"
    RecordUnitFilter edge;
    edge.edge_in = 3;
    line_up(legion, 20.0f, 20.0f);
    EXPECT_FALSE(record_unit_matches(b.gs, zone, Side::A, legion));
    EXPECT_FALSE(record_unit_matches(b.gs, edge, Side::A, legion));
    line_up(legion, 20.0f, 28.0f);  // each base's far edge within 6" of the zone
    EXPECT_TRUE(record_unit_matches(b.gs, zone, Side::A, legion));
    legion.models.back().position.y = in(20.0f);  // one model not wholly within 6"
    EXPECT_FALSE(record_unit_matches(b.gs, zone, Side::A, legion));
    place(legion.models.back(), 1.5f, 20.0f);  // within 3" of the west edge
    EXPECT_TRUE(record_unit_matches(b.gs, edge, Side::A, legion));
}

TEST(D164_Near, AFilterReadsOtherUnitsNearTheUnit) {
    Battle b = battle({});
    Unit& legion = *b.gs.find_unit(b.legion);
    RecordUnitFilter enemy;
    enemy.friendly = false;
    RecordUnitFilter near;
    near.near_in = 6;
    near.near = {enemy};
    RecordUnitFilter none = near;
    none.near_none = true;
    RecordUnitFilter engaged;
    engaged.near_engaged = true;
    engaged.near = {enemy};
    EXPECT_FALSE(record_unit_matches(b.gs, near, Side::A, legion));  // 20" apart
    EXPECT_TRUE(record_unit_matches(b.gs, none, Side::A, legion));
    line_up(*b.gs.find_unit(b.gants), 10.0f, 15.0f);
    EXPECT_TRUE(record_unit_matches(b.gs, near, Side::A, legion));
    EXPECT_FALSE(record_unit_matches(b.gs, none, Side::A, legion));
    EXPECT_FALSE(record_unit_matches(b.gs, engaged, Side::A, legion));
    line_up(*b.gs.find_unit(b.gants), 10.0f, 11.6f);  // within 2" (03.04)
    EXPECT_TRUE(record_unit_matches(b.gs, engaged, Side::A, legion));
    // Never the unit itself: a friendly unit near the Legionaries is another one.
    RecordUnitFilter friendly;
    friendly.friendly = true;
    RecordUnitFilter near_friend;
    near_friend.near_in = 6;
    near_friend.near = {friendly};
    EXPECT_FALSE(record_unit_matches(b.gs, near_friend, Side::A, legion));
}

TEST(D164_Makeup, AFilterReadsTheUnitsModels) {
    Battle b = battle({});
    Unit& legion = *b.gs.find_unit(b.legion);
    RecordUnitFilter champion;
    champion.has_models = {"Aspiring Champion"};
    RecordUnitFilter five;
    five.at_least_models = 5;
    RecordUnitFilter all_infantry;
    RecordUnitFilter infantry;
    infantry.keywords = {"INFANTRY"};
    all_infantry.every_other = {infantry};
    RecordUnitFilter all_vehicles;
    RecordUnitFilter vehicle;
    vehicle.keywords = {"VEHICLE"};
    all_vehicles.every_other = {vehicle};
    RecordUnitFilter all_but_legionaries = all_vehicles;
    all_but_legionaries.except_models = {"Legionary w/ boltgun", "Aspiring Champion"};
    EXPECT_TRUE(record_unit_matches(b.gs, champion, Side::A, legion));
    EXPECT_TRUE(record_unit_matches(b.gs, five, Side::A, legion));
    EXPECT_TRUE(record_unit_matches(b.gs, all_infantry, Side::A, legion));
    EXPECT_FALSE(record_unit_matches(b.gs, all_vehicles, Side::A, legion));
    EXPECT_TRUE(record_unit_matches(b.gs, all_but_legionaries, Side::A, legion));
    legion.models.erase(legion.models.begin());  // the champion is gone
    EXPECT_FALSE(record_unit_matches(b.gs, champion, Side::A, legion));
    EXPECT_FALSE(record_unit_matches(b.gs, five, Side::A, legion));
}

TEST(R22_01_Auras, AFilterReadsAnotherRulesAura) {
    Battle b = battle({{Side::B, {"d164_dread", {"Termagants"}}}});
    Unit& legion = *b.gs.find_unit(b.legion);
    RecordUnitFilter in_dread;
    in_dread.in_aura = "Dread";
    EXPECT_FALSE(record_unit_matches(b.gs, in_dread, Side::B, legion));
    line_up(*b.gs.find_unit(b.gants), 10.0f, 15.0f);  // within 6"
    EXPECT_TRUE(record_unit_matches(b.gs, in_dread, Side::B, legion));
    EXPECT_FALSE(record_unit_matches(b.gs, in_dread, Side::A, legion));  // side A has no Dread
}

// ==== An effect's "while" and "models" (W3) ====

TEST(D164_While, AnEffectHoldsWhileItsUnitsConditionDoes) {
    Battle b = battle({{Side::A, {"d164_steadfast", {"Legionaries"}}}});
    Unit& legion = *b.gs.find_unit(b.legion);
    const Model& m = legion.models.back();
    const int ld = leadership_characteristic(legion, m).value();
    EXPECT_EQ(leadership_characteristic(b.gs, legion, m), ld);  // at its Starting Strength
    legion.models.erase(legion.models.begin() + 1);
    EXPECT_EQ(leadership_characteristic(b.gs, legion, legion.models.back()), ld - 1);  // improved by 1 (6+ to 5+)
    // "while this model is on the battlefield" and within range of an objective.
    const int oc = objective_control_characteristic(legion, legion.models.front()).value();
    EXPECT_EQ(objective_control_characteristic(b.gs, legion, legion.models.front()), oc);
    Mission mission;
    mission.objectives.push_back(objective_area("Here", legion.models.front().position, 3.0f));
    b.gs.mission = mission;
    EXPECT_EQ(objective_control_characteristic(b.gs, legion, legion.models.front()), oc + 1);
}

TEST(D164_Models, AnEffectsModelsAreTheOnlyOnesItHoldsFor) {
    Battle b = battle({{Side::A, {"d164_steadfast", {"Legionaries"}}}});
    Unit& legion = *b.gs.find_unit(b.legion);
    const Model& champion = model_of(legion, "Aspiring Champion");
    const Model& legionary = model_of(legion, "Legionary w/ boltgun");
    EXPECT_EQ(model_toughness(b.gs, legion, champion).value, model_toughness(legion, champion).value + 1);
    EXPECT_EQ(model_toughness(b.gs, legion, legionary).value, model_toughness(legion, legionary).value);
}

TEST(R22_01_Auras, AnAurasModelsAreEachMeasuredTo) {
    Battle b = battle({{Side::B, {"d164_dread", {"Termagants"}}}});
    Unit& legion = *b.gs.find_unit(b.legion);
    Unit& gants = *b.gs.find_unit(b.gants);
    Model& champion = model_of(legion, "Aspiring Champion");
    Model& legionary = model_of(legion, "Legionary w/ boltgun");
    const int t = model_toughness(legion, champion).value;
    EXPECT_EQ(model_toughness(b.gs, legion, champion).value, t);
    place(gants.models.front(), 10.0f, 12.5f);  // within 3" of the champion (10", 10")
    EXPECT_EQ(model_toughness(b.gs, legion, champion).value, t - 1);
    EXPECT_EQ(model_toughness(b.gs, legion, legionary).value, model_toughness(legion, legionary).value);
    // A Legionary within 3" of a Termagant is not one of the aura's models; the champion further away is out of range.
    const Model& last = legion.models.back();  // at (18", 10")
    place(gants.models.front(), 50.0f, 30.0f);
    place(gants.models.back(), 18.0f, 12.0f);
    EXPECT_EQ(model_toughness(b.gs, legion, champion).value, t);
    EXPECT_EQ(model_toughness(b.gs, legion, last).value, model_toughness(legion, last).value);
}

// ==== C9: the attack's own conditions ====

TEST(D164_Attacks, ATargetsStateAndTheAttackingUnitsStateAreRead) {
    Battle b = battle({{Side::A, {"d164_steadfast", {"Legionaries"}}}, {Side::B, {"d164_dread", {"Termagants"}}}});
    Unit& legion = *b.gs.find_unit(b.legion);
    Unit& gants = *b.gs.find_unit(b.gants);
    const Model& m = model_of(legion, "Legionary w/ boltgun");
    // Steadfast: +1 to hit against a Battle-shocked target.
    EXPECT_EQ(modifiers_of(b.gs, legion, m, "Boltgun", gants, ModifiedValue::HitRoll), 0u);
    gants.battle_shocked = true;
    EXPECT_EQ(modifiers_of(b.gs, legion, m, "Boltgun", gants, ModifiedValue::HitRoll), 1u);
    gants.battle_shocked = false;
    // Dread (against): -1 to hit for attacks by a Battle-shocked unit.
    legion.battle_shocked = true;
    const std::vector<Modifier> hit = record_attack_effects(b.gs, legion, m, weapon_of(m, "Boltgun"), gants).of(ModifiedValue::HitRoll);
    ASSERT_EQ(hit.size(), 1u);
    EXPECT_EQ(hit[0].op, ModifierOp::Subtract);
    EXPECT_EQ(hit[0].source.record, record_index(b.gs, "d164_dread"));
}

TEST(R10_02_Closest, AClosestTargetIsTheNearestVisibleEnemyUnit) {
    Battle b = battle({{Side::A, {"d164_steadfast", {"Legionaries"}}}});
    Unit& legion = *b.gs.find_unit(b.legion);
    const Model& m = model_of(legion, "Legionary w/ boltgun");
    Unit& near = *b.gs.find_unit(b.gants);
    Unit& far = *b.gs.find_unit(b.gants2);
    EXPECT_EQ(modifiers_of(b.gs, legion, m, "Boltgun", near, ModifiedValue::Damage), 1u);
    EXPECT_EQ(modifiers_of(b.gs, legion, m, "Boltgun", far, ModifiedValue::Damage), 0u);
    line_up(far, 10.0f, 22.0f);  // now the closer of the two
    EXPECT_EQ(modifiers_of(b.gs, legion, m, "Boltgun", near, ModifiedValue::Damage), 0u);
    EXPECT_EQ(modifiers_of(b.gs, legion, m, "Boltgun", far, ModifiedValue::Damage), 1u);
}

TEST(R05_02_StrengthAgainstToughness, AnAttackWhoseStrengthBeatsTheTargetsToughness) {
    Battle b = battle({{Side::A, {"d164_steadfast", {"Legionaries"}}}}, {}, {hive_tyrant()});
    Unit& legion = *b.gs.find_unit(b.legion);
    const Model& m = model_of(legion, "Legionary w/ boltgun");
    const Unit& gants = *b.gs.find_unit(b.gants);
    const Unit& tyrant = unit_named(b.gs, Side::B, "Hive Tyrant");
    EXPECT_EQ(modifiers_of(b.gs, legion, m, "Boltgun", gants, ModifiedValue::WoundRoll), 1u);   // S4 > T3
    EXPECT_EQ(modifiers_of(b.gs, legion, m, "Boltgun", tyrant, ModifiedValue::WoundRoll), 0u);  // S4 < T10
}

TEST(R22_03_PsychicAttacks, APsychicAttackIsOneMadeWithAPsychicWeapon) {
    Battle b = battle({{Side::A, {"d164_steadfast", {"Legionaries", "Sorcerer"}}}}, {sorcerer()}, {}, csm_with_sorcerer());
    Unit& s = unit_named(b.gs, Side::A, "Sorcerer");
    const Model& m = s.models.front();
    const Unit& gants = *b.gs.find_unit(b.gants);
    EXPECT_EQ(modifiers_of(b.gs, s, m, "Infernal Gaze", gants, ModifiedValue::ArmourPenetration), 1u);
    EXPECT_EQ(modifiers_of(b.gs, s, m, "Bolt pistol", gants, ModifiedValue::ArmourPenetration), 0u);
}

// ==== C10 and W2: the modifiers of a test and a roll step ====

TEST(R01_07_BattleShock, AnEnemyAuraModifiesTheBattleShockTestsOfUnitsInIt) {
    Battle b = battle({{Side::B, {"d164_dread", {"Termagants"}}}});
    const Unit& legion = *b.gs.find_unit(b.legion);
    ScriptedDice far_dice{{3, 4}};
    EXPECT_EQ(make_battle_shock_roll(far_dice, b.gs, legion).leadership.modifier, 0);
    line_up(*b.gs.find_unit(b.gants), 10.0f, 15.0f);  // within 6" of the Termagants
    ScriptedDice dice{{3, 4}};
    const BattleShockRoll r = make_battle_shock_roll(dice, b.gs, legion);
    EXPECT_EQ(r.leadership.modifier, -1);
    EXPECT_EQ(r.leadership.total(), 6);
    EXPECT_EQ(battle_shock_roll_from_faces(b.gs, legion, {3, 4}), r);
    const std::vector<Modifier> mods = record_test_modifiers(b.gs, legion, true);
    ASSERT_EQ(mods.size(), 1u);
    EXPECT_EQ(mods[0].source.record, record_index(b.gs, "d164_dread"));
    EXPECT_TRUE(record_test_modifiers(b.gs, legion, false).empty());  // a Leadership test: "tests" only
}

TEST(D164_RollModifiers, ARollStepsD6IsModifiedPerUnitAndByItsOwnUnit) {
    Battle b = battle({{Side::A, {"d164_omens", {"Legionaries"}}}});
    b.gs.find_unit(b.gants)->battle_shocked = true;  // +1: a Battle-shocked enemy unit
    Unit& legion = *b.gs.find_unit(b.legion);
    legion.models.pop_back();  // +1: below its Starting Strength
    start_game_paced(b.gs);
    drive(b.gs, [](const GameState& g) {
        const auto* r = g.pending ? std::get_if<decision::RollDice>(&g.pending->kind) : nullptr;
        return r != nullptr && r->roll == RollKind::RuleRoll;
    });
    ScriptedDice dice{{3}};
    const std::vector<GameEvent> events = apply_action_paced(b.gs, Side::A, action::RollDice{RollKind::RuleRoll, b.legion}, dice);
    const auto rolled = events_of<event::RuleDiceRolled>(events);
    ASSERT_EQ(rolled.size(), 1u);
    EXPECT_EQ(rolled[0].modifier, 2);
    EXPECT_TRUE(rolled[0].success);  // 3 + 2 >= 5
    // Its 1CP comes just after the roll (08.02's CP gains may follow as the phase goes on).
    const auto at = std::find_if(events.begin(), events.end(),
                                 [](const GameEvent& e) { return std::holds_alternative<event::RuleDiceRolled>(e); });
    ASSERT_NE(at + 1, events.end());
    const auto* gained = std::get_if<event::CommandPointGained>(&*(at + 1));
    ASSERT_NE(gained, nullptr);
    EXPECT_EQ(gained->side, Side::A);
    EXPECT_EQ(Json(GameEvent{rolled[0]}).at("modifier"), 2);
}

// ==== A step's own condition ====

TEST(D164_StepConditions, AStepsIfAndUnlessReadTheRulesUnit) {
    const auto cp_at_movement = [](bool with_record, bool below) {
        Battle b = with_record ? battle({{Side::A, {"d164_rites", {"Legionaries"}}}}) : battle({});
        if (below) b.gs.find_unit(b.legion)->models.pop_back();
        start_game_paced(b.gs);
        drive(b.gs, at_phase(Side::A, Phase::Movement, 1));
        return b.gs.command_points[0];
    };
    const int base = cp_at_movement(false, false);
    EXPECT_EQ(cp_at_movement(true, false), base + 1);  // "unless" Below Starting Strength: 1CP
    EXPECT_EQ(cp_at_movement(true, true), base + 2);   // "if" Below Starting Strength: 2CP instead
}

// ==== F2: each option once ====

TEST(D164_OnceEach, AChoicesOptionsAreEachChosenOncePerBattle) {
    Battle b = battle({{Side::B, {"d164_imperatives", {}}}});
    start_game_paced(b.gs);
    const auto choosing = [](const GameState& g) {
        return g.pending && std::holds_alternative<decision::ChooseRuleOption>(g.pending->kind);
    };
    const auto options = [&b]() {
        std::vector<std::uint32_t> out;
        for (const GameAction& a : legal_actions(b.gs, Side::B)) out.push_back(std::get<action::ChooseRuleOption>(a).option);
        return out;
    };
    drive(b.gs, choosing);
    EXPECT_EQ(options(), (std::vector<std::uint32_t>{0, 1, 2}));
    (void)apply_action_paced(b.gs, Side::B, action::ChooseRuleOption{1});
    ASSERT_EQ(b.gs.rule_uses.size(), 1u);
    EXPECT_EQ(b.gs.rule_uses[0].option, std::optional<std::uint32_t>(1));
    EXPECT_EQ(b.gs.rule_uses[0].limit, RuleLimit::OncePerBattle);
    drive(b.gs, [&](const GameState& g) { return g.flow.battle_round == 2 && choosing(g); });
    EXPECT_EQ(options(), (std::vector<std::uint32_t>{0, 2}));
    const std::vector<std::string> why = rejection(b.gs, Side::B, action::ChooseRuleOption{1});
    ASSERT_FALSE(why.empty());
    EXPECT_NE(why[0].find("D-164"), std::string::npos) << why[0];
    (void)apply_action_paced(b.gs, Side::B, action::ChooseRuleOption{0});
    drive(b.gs, [&](const GameState& g) { return g.flow.battle_round == 3 && choosing(g); });
    EXPECT_EQ(options(), (std::vector<std::uint32_t>{2}));
    (void)apply_action_paced(b.gs, Side::B, action::ChooseRuleOption{2});
    // Battle round 4: every option chosen, nothing to choose; no option holds.
    drive(b.gs, [&](const GameState& g) { return g.flow.battle_round == 4 && turn_side(g) == Side::A && phase_of(g.flow.stage) == Phase::Movement; });
    const std::vector<ActiveRuleEffect> e = entries(b.gs, "d164_imperatives");
    ASSERT_EQ(e.size(), 1u);
    EXPECT_FALSE(e[0].option.has_value());
}

// ==== W1 and D1: an effect on the selected units, and its lifetime ====

TEST(D164_Selected, ASelectedUnitsEffectHoldsForItUntilTheStartOfYourNextTurn) {
    Battle b = battle({{Side::A, {"d164_mark", {"Legionaries"}}}});
    start_game_paced(b.gs);
    drive(b.gs, [](const GameState& g) {
        return g.pending && std::holds_alternative<decision::SelectRuleTargets>(g.pending->kind);
    });
    (void)apply_action_paced(b.gs, Side::A, action::SelectRuleTargets{{b.gants}});
    const std::uint32_t mark = record_index(b.gs, "d164_mark");
    const auto marked = [&](UnitId id) {
        const Unit& u = *b.gs.find_unit(id);
        const Unit& legion = *b.gs.find_unit(b.legion);
        const Model& m = u.models.front();
        const bool hit = modifiers_of(b.gs, u, m, "Fleshborer", legion, ModifiedValue::HitRoll) == 1u;
        const bool fnp = std::any_of(m.granted.begin(), m.granted.end(), [mark](const GrantedRule& g) {
            return g.record == mark && g.ability.has_value();
        });
        EXPECT_EQ(hit, fnp);
        return hit;
    };
    EXPECT_TRUE(marked(b.gants));
    EXPECT_FALSE(marked(b.gants2));
    drive(b.gs, at_phase(Side::B, Phase::Movement, 1));
    EXPECT_TRUE(marked(b.gants));
    drive(b.gs, at_phase(Side::A, Phase::Movement, 2));
    EXPECT_FALSE(marked(b.gants));
    EXPECT_TRUE(entries(b.gs, "d164_mark").empty());
}

namespace {

// d164_mark with another lifetime (and used at the start of another of your phases), as a record named "Mark" for side
// A's Legionaries; with `engaged`, the second Termagants engaged with the Legionaries (so the Fight phase has decisions).
Battle mark_for(const std::string& lifetime, const std::string& phase = "shooting", std::vector<Json> extra_a = {},
                bool engaged = false) {
    Json record = read_json_file(repo_root() / "tests/data/rules/d164_mark.json");
    record["effects"][0]["for"] = lifetime;
    record["effects"][0]["when"]["phase"] = phase;
    std::vector<Json> a{legionaries()};
    a.insert(a.end(), extra_a.begin(), extra_a.end());
    Json scenario = only_test_records(small_battle(a, {termagants(10.0f), termagants(40.0f)}));
    const RuleRecord r = parse_rule_record(record, lifetime);
    InventoryRule rule{r.key, "Mark", r.hash, {"Legionaries"}, RuleStatus::Record, "D-148: by its record"};
    scenario["army_rules"]["A"]["rules"].push_back(Json(rule));
    scenario["army_rules"]["records"].push_back(r.json);
    Battle b{build(scenario), {}, {}, {}};
    b.legion = unit_named(b.gs, Side::A, "Legionaries").id;
    b.gants = unit_named(b.gs, Side::B, "Termagants", 0).id;
    b.gants2 = unit_named(b.gs, Side::B, "Termagants", 1).id;
    line_up(*b.gs.find_unit(b.legion), 10.0f, 10.0f);
    line_up(*b.gs.find_unit(b.gants), 10.0f, 30.0f);
    line_up(*b.gs.find_unit(b.gants2), 10.0f, engaged ? 11.6f : 38.0f);
    start_game_paced(b.gs);
    drive(b.gs, [](const GameState& g) {
        return g.pending && std::holds_alternative<decision::SelectRuleTargets>(g.pending->kind);
    });
    (void)apply_action_paced(b.gs, Side::A, action::SelectRuleTargets{{b.gants}});
    EXPECT_EQ(entries(b.gs, "Mark").size(), 1u);
    return b;
}

}  // namespace

TEST(R01_02_02_PersistingEffects, UntilTheEndOfYourOpponentsNextTurn) {
    Battle b = mark_for("until_end_of_opponents_next_turn");
    EXPECT_FALSE(entries(b.gs, "Mark")[0].armed);
    drive(b.gs, at_phase(Side::B, Phase::Movement, 1));
    ASSERT_EQ(entries(b.gs, "Mark").size(), 1u);
    EXPECT_TRUE(entries(b.gs, "Mark")[0].armed);  // the opponent's next turn has started
    drive(b.gs, at_phase(Side::A, Phase::Movement, 2));
    EXPECT_TRUE(entries(b.gs, "Mark").empty());
}

TEST(R01_02_02_PersistingEffects, UntilTheEndOfYourNextFightPhase) {
    Battle b = mark_for("until_end_of_your_next_fight_phase", "shooting", {}, true);
    EXPECT_FALSE(entries(b.gs, "Mark")[0].armed);
    drive(b.gs, at_phase(Side::A, Phase::Fight, 1));
    ASSERT_EQ(entries(b.gs, "Mark").size(), 1u);
    EXPECT_TRUE(entries(b.gs, "Mark")[0].armed);
    drive(b.gs, at_phase(Side::B, Phase::Movement, 1));
    EXPECT_TRUE(entries(b.gs, "Mark").empty());
}

TEST(R01_02_02_PersistingEffects, UntilTheStartOfYourNextMovementPhase) {
    Battle b = mark_for("until_your_next_movement_phase");
    drive(b.gs, at_phase(Side::B, Phase::Movement, 1));
    EXPECT_EQ(entries(b.gs, "Mark").size(), 1u);
    drive(b.gs, at_phase(Side::A, Phase::Movement, 2));
    EXPECT_TRUE(entries(b.gs, "Mark").empty());
}

TEST(R01_02_02_PersistingEffects, UntilTheStartOfYourNextShootingPhase) {
    // Used at the start of your Movement phase: your next Shooting phase is this turn's.
    Battle b = mark_for("until_your_next_shooting_phase", "movement", {chaos_lord()});
    drive(b.gs, at_phase(Side::A, Phase::Movement, 1));
    EXPECT_EQ(entries(b.gs, "Mark").size(), 1u);
    drive(b.gs, [](const GameState& g) { return g.pending && std::holds_alternative<decision::Shoot>(g.pending->kind); });
    EXPECT_TRUE(entries(b.gs, "Mark").empty());
}

TEST(R01_02_02_PersistingEffects, UntilThisUnitHasShot) {
    Battle b = mark_for("until_has_shot", "shooting", {chaos_lord()});
    place(unit_named(b.gs, Side::A, "Chaos Lord").models.front(), 30.0f, 22.0f);  // its pistol in range: a second shooter
    drive(b.gs, [](const GameState& g) { return g.pending && std::holds_alternative<decision::Shoot>(g.pending->kind); });
    EXPECT_EQ(entries(b.gs, "Mark").size(), 1u);
    action::Shoot shoot{b.legion, ShootingType::Normal, {}};
    for (const Model& m : b.gs.find_unit(b.legion)->models) {
        shoot.shots.push_back(ShotDeclaration{m.id, weapon_index(m, "Boltgun"), 0, b.gants});
    }
    (void)apply_action_paced(b.gs, Side::A, shoot);
    EXPECT_TRUE(b.gs.find_unit(b.gants)->phase_flags.targeted);  // selected as the target of attacks this phase
    drive(b.gs, [](const GameState& g) { return g.pending && std::holds_alternative<decision::Shoot>(g.pending->kind); });
    EXPECT_EQ(phase_of(b.gs.flow.stage), Phase::Shooting);
    EXPECT_TRUE(entries(b.gs, "Mark").empty());  // its unit has shot
    drive(b.gs, at_phase(Side::B, Phase::Movement, 1));
    for (const Unit& u : b.gs.units) EXPECT_FALSE(u.phase_flags.targeted) << u.name;  // cleared with the phase
}

TEST(R01_02_02_PersistingEffects, UntilThisUnitHasShotEndsWithThePhaseAtTheLatest) {
    Battle b = mark_for("until_has_shot");
    drive(b.gs, at_phase(Side::B, Phase::Movement, 1));
    EXPECT_TRUE(entries(b.gs, "Mark").empty());
}

// ==== Saves: the new state, written only when set ====

TEST(D164_Json, TheNewStateRoundTripsAndIsOmittedWhenUnset) {
    Battle b = battle({{Side::A, {"d164_mark", {"Legionaries"}}}});
    const Json plain = Json(b.gs);
    Unit& legion = *b.gs.find_unit(b.legion);
    legion.turn_flags.deep_struck = true;
    legion.phase_flags.targeted = true;
    ActiveRuleEffect x{record_index(b.gs, "d164_mark"), 0, Side::A, b.legion, {}, std::nullopt, "", {b.gants},
                       RuleLifetime::UntilEndOfOpponentsNextTurn};
    x.armed = true;
    b.gs.rule_effects.push_back(x);
    RuleUse use{0, 0, Side::B, std::nullopt, RuleLimit::OncePerBattle};
    use.option = 2;
    b.gs.rule_uses.push_back(use);
    const Json j = Json(b.gs);
    EXPECT_EQ(j.get<GameState>(), b.gs);
    const std::string text = j.dump();
    for (const std::string key : {"\"deep_struck\"", "\"targeted\"", "\"armed\"", "\"option\"",
                                  "\"until_end_of_opponents_next_turn\""}) {
        EXPECT_NE(text.find(key), std::string::npos) << key;
    }
    const std::string plain_text = plain.dump();
    for (const std::string key : {"\"deep_struck\"", "\"targeted\"", "\"armed\""}) {
        EXPECT_EQ(plain_text.find(key), std::string::npos) << key;
    }
    for (const RuleLifetime l : {RuleLifetime::UntilYourNextTurn, RuleLifetime::UntilYourNextMovementPhase,
                                 RuleLifetime::UntilYourNextShootingPhase, RuleLifetime::UntilEndOfYourNextFightPhase,
                                 RuleLifetime::UntilEndOfOpponentsNextTurn, RuleLifetime::UntilHasShot}) {
        EXPECT_EQ(rule_lifetime_from_string(to_string(l)), l);
    }
    event::RuleDiceRolled e{"Omens", Side::A, b.legion, {3}, 0, 5, true};
    EXPECT_FALSE(Json(GameEvent{e}).contains("modifier"));
    e.modifier = -1;
    EXPECT_EQ(Json(GameEvent{e}).get<GameEvent>(), GameEvent{e});
}

// ==== The review's cases (PR 114) ====

namespace {

// d164_mark with `edit` applied, as "Mark" for side A's Legionaries, the game driven to its selection.
Battle marked(const std::function<void(Json&)>& edit, std::vector<Json> extra_a = {}) {
    Json record = read_json_file(repo_root() / "tests/data/rules/d164_mark.json");
    edit(record);
    Battle b = battle({}, std::move(extra_a), {}, csm_strike_force(), {{Side::A, "Mark", record, {"Legionaries"}}});
    start_game_paced(b.gs);
    drive(b.gs, [](const GameState& g) {
        return g.pending && std::holds_alternative<decision::SelectRuleTargets>(g.pending->kind);
    });
    return b;
}

bool granted_by(const Model& m, std::uint32_t record) {
    return std::any_of(m.granted.begin(), m.granted.end(),
                       [record](const GrantedRule& g) { return g.record == record && g.ability.has_value(); });
}

}  // namespace

TEST(D164_Selected, ASelectedEffectsModelsAreTheOnlyOnesGranted) {
    Battle b = marked([](Json& r) {
        r["effects"][0]["do"][0]["select"]["units"]["side"] = "friendly";
        r["effects"][0]["models"] = Json{{"types", Json::array({"Aspiring Champion"})}};
    });
    (void)apply_action_paced(b.gs, Side::A, action::SelectRuleTargets{{b.legion}});
    const std::uint32_t mark = record_index(b.gs, "Mark");
    Unit& legion = *b.gs.find_unit(b.legion);
    EXPECT_TRUE(granted_by(model_of(legion, "Aspiring Champion"), mark));
    EXPECT_FALSE(granted_by(model_of(legion, "Legionary w/ boltgun"), mark));
}

TEST(D164_Selected, ANewUseEndsTheReplacedSelectionsGrants) {
    Battle b = marked([](Json& r) { r["effects"][0]["for"] = "battle"; });
    (void)apply_action_paced(b.gs, Side::A, action::SelectRuleTargets{{b.gants}});
    const std::uint32_t mark = record_index(b.gs, "Mark");
    EXPECT_TRUE(granted_by(b.gs.find_unit(b.gants)->models.front(), mark));
    drive(b.gs, [](const GameState& g) {
        return g.flow.battle_round == 2 && g.pending && std::holds_alternative<decision::SelectRuleTargets>(g.pending->kind);
    });
    (void)apply_action_paced(b.gs, Side::A, action::SelectRuleTargets{{b.gants2}});
    ASSERT_EQ(entries(b.gs, "Mark").size(), 1u);
    EXPECT_FALSE(granted_by(b.gs.find_unit(b.gants)->models.front(), mark));  // the replaced entry's
    EXPECT_TRUE(granted_by(b.gs.find_unit(b.gants2)->models.front(), mark));
}

TEST(D164_Selected, AGrantEndsWithItsEntryUnlessAnotherEntryGrantsIt) {
    // Two of the record's effects select the same unit: one grants Feel No Pain until the end of the phase, the other
    // lasts the battle and grants it too or only modifies hit rolls.
    for (const bool second_grants : {false, true}) {
        Battle b = marked([second_grants](Json& r) {
            Json first = r["effects"][0];
            first.erase("for");  // until the end of the phase
            first["do"] = Json::array({first["do"][0], first["do"][2]});
            Json second = r["effects"][0];
            second["for"] = "battle";
            second["do"] = second_grants ? Json::array({second["do"][0], second["do"][2]})
                                         : Json::array({second["do"][0], second["do"][1]});
            r["effects"] = Json::array({first, second});
        });
        (void)apply_action_paced(b.gs, Side::A, action::SelectRuleTargets{{b.gants}});
        drive(b.gs, [](const GameState& g) {
            return g.pending && std::holds_alternative<decision::SelectRuleTargets>(g.pending->kind);
        });
        (void)apply_action_paced(b.gs, Side::A, action::SelectRuleTargets{{b.gants}});
        const std::uint32_t mark = record_index(b.gs, "Mark");
        ASSERT_EQ(entries(b.gs, "Mark").size(), 2u);
        EXPECT_TRUE(granted_by(b.gs.find_unit(b.gants)->models.front(), mark));
        drive(b.gs, at_phase(Side::A, Phase::Charge, 1));
        ASSERT_EQ(entries(b.gs, "Mark").size(), 1u);  // the battle's
        EXPECT_EQ(granted_by(b.gs.find_unit(b.gants)->models.front(), mark), second_grants) << second_grants;
    }
}

TEST(R22_03_PsychicAttacks, AnAModifierForPsychicAttacksIsThePsychicWeaponsOnly) {
    const Json effect = {{"who", "unit"}, {"do", Json::array({{{"modify", {{"value", "A"}, {"add", 1}, {"attacks", {{"psychic", true}}}}}}})}};
    Battle b = battle({}, {sorcerer()}, {}, csm_with_sorcerer(), {{Side::A, "Probe", probe_record(effect), {"Sorcerer"}}});
    const Unit& s = unit_named(b.gs, Side::A, "Sorcerer");
    const Model& m = s.models.front();
    EXPECT_TRUE(record_weapon_attacks(b.gs, s, m, weapon_of(m, "Infernal Gaze")).has_value());
    EXPECT_FALSE(record_weapon_attacks(b.gs, s, m, weapon_of(m, "Bolt pistol")).has_value());
    // The conditions about a target are not known when A is read (04.02).
    for (const char* part : {"closest", "hidden", "s_greater_than_t"}) {
        Json e = effect;
        e["do"][0]["modify"]["attacks"] = Json{{part, true}};
        const std::string why = refusal(probe_record(e));
        EXPECT_NE(why.find("D-164"), std::string::npos) << part << ": " << why;
    }
}

TEST(D164_Attacks, AWeaponAbilityFilterIsReadOnEveryAttackBlock) {
    // A critical threshold for the attacks of [PISTOL] weapons: the Bolt pistol's, not Infernal Gaze's.
    const Json effect = {{"who", "unit"},
                         {"do", Json::array({{{"critical", {{"roll", "hit"}, {"on", 5}, {"attacks", {{"ability", "Pistol"}}}}}}})}};
    Battle b = battle({}, {sorcerer()}, {}, csm_with_sorcerer(), {{Side::A, "Probe", probe_record(effect), {"Sorcerer"}}});
    const Unit& s = unit_named(b.gs, Side::A, "Sorcerer");
    const Model& m = s.models.front();
    const Unit& gants = *b.gs.find_unit(b.gants);
    EXPECT_EQ(record_attack_effects(b.gs, s, m, weapon_of(m, "Bolt pistol"), gants).critical_hit_on, 5);
    EXPECT_NE(record_attack_effects(b.gs, s, m, weapon_of(m, "Infernal Gaze"), gants).critical_hit_on, 5);
}

TEST(D164_Attacks, AnAModifierForAUnitThatFellBackHoldsOnlyOnceItHas) {
    const Json effect = {{"who", "unit"},
                         {"do", Json::array({{{"modify", {{"value", "A"}, {"add", 1}, {"attacks", {{"fell_back", true}}}}}}})}};
    Battle b = battle({}, {sorcerer()}, {}, csm_with_sorcerer(), {{Side::A, "Probe", probe_record(effect), {"Sorcerer"}}});
    Unit& s = unit_named(b.gs, Side::A, "Sorcerer");
    const Model& m = s.models.front();
    EXPECT_FALSE(record_weapon_attacks(b.gs, s, m, weapon_of(m, "Bolt pistol")).has_value());
    s.turn_flags.fell_back = true;
    EXPECT_TRUE(record_weapon_attacks(b.gs, s, m, weapon_of(m, "Bolt pistol")).has_value());
}

TEST(R05_02_StrengthAgainstToughness, TheStrengthIsTheAttacksWithItsIgnoredModifiers) {
    const Json ignores = {{"who", "unit"},
                          {"do", Json::array({{{"ignore_modifiers", {{"values", Json::array({"S"})}}}},
                                              {{"modify", {{"value", "wound"}, {"add", 1}, {"attacks", {{"s_greater_than_t", true}}}}}}})}};
    const Json weakens = {{"who", "unit"},
                          {"do", Json::array({{{"modify", {{"value", "S"}, {"subtract", 2}, {"attacks", {{"against", true}}}}}}})}};
    const auto wound_mods = [](const std::vector<InlineRecord>& records) {
        Battle b = battle({}, {}, {}, csm_strike_force(), records);
        Unit& legion = *b.gs.find_unit(b.legion);
        const Model& m = model_of(legion, "Legionary w/ boltgun");
        return modifiers_of(b.gs, legion, m, "Boltgun", *b.gs.find_unit(b.gants), ModifiedValue::WoundRoll);
    };
    Json no_ignore = ignores;
    no_ignore["do"].erase(0);
    // S4 against T3, worsened to S2 by the target's rule: not greater, unless the attacker ignores it (S4).
    EXPECT_EQ(wound_mods({{Side::A, "Ignores", probe_record(no_ignore, 1), {"Legionaries"}},
                          {Side::B, "Weakens", probe_record(weakens, 2), {"Termagants"}}}),
              0u);
    EXPECT_EQ(wound_mods({{Side::A, "Ignores", probe_record(ignores, 1), {"Legionaries"}},
                          {Side::B, "Weakens", probe_record(weakens, 2), {"Termagants"}}}),
              1u);
}

TEST(D164_While, OneOfSeveralMeasuresFromTheRulesOwnModels) {
    Json lord = chaos_lord();
    lord["attached_to"] = 0;
    lord.erase("formation");  // 19.01: set up with its bodyguard unit
    const Json effect = {{"who", "unit"},
                         {"while", {{"any_of", Json::array({{{"objective", "any"}}, {{"strength", "below_starting"}}})}}},
                         {"do", Json::array({{{"modify", {{"value", "OC"}, {"add", 1}}}}})}};
    Battle b = battle({}, {lord}, {}, csm_strike_force(), {{Side::A, "Probe", probe_record(effect), {"Chaos Lord"}}});
    Unit& legion = *b.gs.find_unit(b.legion);
    const Model& bearer = model_of(legion, "Chaos Lord");
    const Model& bodyguard = model_of(legion, "Legionary w/ boltgun");
    ASSERT_GT(std::abs(bearer.position.x - bodyguard.position.x), in(6.0f));
    const int oc = objective_control_characteristic(legion, bearer).value();
    Mission mission;
    mission.objectives.push_back(objective_area("Here", bodyguard.position, 3.0f));
    b.gs.mission = mission;
    EXPECT_EQ(objective_control_characteristic(b.gs, legion, bearer), oc);  // only a bodyguard model is in range
    b.gs.mission->objectives[0] = objective_area("Here", bearer.position, 3.0f);
    EXPECT_EQ(objective_control_characteristic(b.gs, legion, bearer), oc + 1);
}

TEST(D164_While, AConditionOnBeingWithinTheSourcesOwnAuraIsRead) {
    // Probe 1: the Termagants' aura on friendly units; Probe 2: +1 to their hits while within it (no change to its
    // range, so the aura's sources are found without reading Probe 2's condition).
    const Json aura = {{"when", {{"aura", {{"range", 6}, {"units", {{"side", "friendly"}}}}}}},
                       {"do", Json::array({{{"modify", {{"value", "battle_shock_test"}, {"add", 1}}}}})}};
    const Json bonus = {{"who", "unit"},
                        {"while", {{"in_aura", "Probe 1"}}},
                        {"do", Json::array({{{"modify", {{"value", "hit"}, {"add", 1}}}}})}};
    Battle b = battle({}, {}, {}, csm_strike_force(),
                      {{Side::B, "Probe 1", probe_record(aura, 1), {"Termagants"}},
                       {Side::B, "Probe 2", probe_record(bonus, 2), {"Termagants"}}});
    const Unit& gants = *b.gs.find_unit(b.gants);
    const Unit& legion = *b.gs.find_unit(b.legion);
    EXPECT_EQ(modifiers_of(b.gs, gants, gants.models.front(), "Fleshborer", legion, ModifiedValue::HitRoll), 1u);
}

TEST(D164_Reader, AnAurasConditionsNameNoAura) {
    const Json hit = Json::array({{{"modify", {{"value", "hit"}, {"add", 1}}}}});
    const Json friendly_aura = {{"aura", {{"range", 6}, {"units", {{"side", "friendly"}}}}}};
    const Json in_aura_units = {{"aura", {{"range", 6}, {"units", {{"side", "friendly"}, {"in_aura", "Synapse"}}}}}};
    const std::vector<Json> refused = {
        {{"when", friendly_aura}, {"while", {{"in_aura", "Synapse"}}}, {"do", hit}},
        {{"when", friendly_aura},
         {"while", {{"any_of", Json::array({{{"in_aura", "Synapse"}}, {{"battle_shocked", true}}})}}},
         {"do", hit}},
        {{"when", in_aura_units}, {"do", hit}},
        {{"when", friendly_aura},
         {"while", {{"near", {{"within_in", 6}, {"units", {{"side", "friendly"}, {"in_aura", "Synapse"}}}}}}},
         {"do", hit}},
        {{"who", "bearer"},
         {"while", {{"in_aura", "Synapse"}}},
         {"do", Json::array({{{"modify", {{"value", "range_in"}, {"rule", "Synapse"}, {"add", 3}}}}})}},
    };
    for (const Json& e : refused) {
        const std::string why = refusal(one_effect(e));
        EXPECT_NE(why.find("D-164 (own decision): an aura's conditions"), std::string::npos) << e.dump() << ": " << why;
    }
    // Not an aura and no change to one's range: read as any other condition.
    EXPECT_EQ(refusal(one_effect({{"who", "unit"}, {"while", {{"in_aura", "Synapse"}}}, {"do", hit}})), "accepted");
}

TEST(D164_Reader, ACostChangeHasNoStepCondition) {
    for (const char* key : {"if", "unless"}) {
        const Json e = {{"when", {{"on", "stratagem_targets"}}},
                        {"who", "unit"},
                        {"decision", "optional"},
                        {"do", Json::array({{{"cp", {{"stratagem_cost", -1}}}, {key, {{"objective", "any"}}}}})}};
        const std::string why = refusal(one_effect(e));
        EXPECT_NE(why.find("D-164 (own decision): a cost change (15.01.01) has no"), std::string::npos) << key << ": " << why;
    }
}

TEST(D164_Attacks, AnAttackersOneOfSeveralIsReadOnTheAttackingModel) {
    // 19.03: in an attached unit each model has its own keywords; only the Chaos Lord is a CHARACTER.
    Json lord = chaos_lord();
    lord["attached_to"] = 0;
    lord.erase("formation");  // 19.01: set up with its bodyguard unit
    const Json attacker = {{"any_of", Json::array({{{"keywords", Json::array({"CHARACTER"})}},
                                                   {{"keywords", Json::array({"PSYKER"})}}})}};
    const Json effect = {{"who", "unit"},
                         {"do", Json::array({{{"modify", {{"value", "hit"}, {"add", 1}, {"attacks", {{"attacker", attacker}}}}}}})}};
    Battle b = battle({}, {lord}, {}, csm_strike_force(), {{Side::A, "Probe", probe_record(effect), {"Chaos Lord"}}});
    Unit& legion = *b.gs.find_unit(b.legion);
    const Unit& gants = *b.gs.find_unit(b.gants);
    EXPECT_EQ(modifiers_of(b.gs, legion, model_of(legion, "Chaos Lord"), "Plasma pistol", gants, ModifiedValue::HitRoll),
              1u);
    EXPECT_EQ(
        modifiers_of(b.gs, legion, model_of(legion, "Legionary w/ boltgun"), "Boltgun", gants, ModifiedValue::HitRoll), 0u);
}

TEST(D164_OnceEach, AChoiceWithNoOptionLeftBesidesUnlikesIsSkipped) {
    const Json options = Json::array({Json::array({{{"modify", {{"value", "M"}, {"add", 1}}}}}),
                                      Json::array({{{"modify", {{"value", "Ld"}, {"improve", 1}}}}}),
                                      Json::array({{{"modify", {{"value", "OC"}, {"add", 1}}}}})});
    Json record = base_record(Json::array(
        {{{"when", {{"on", "start_of_battle_round"}, {"round", 1}}},
          {"who", "army"},
          {"for", "battle"},
          {"do", Json::array({{{"choose", {{"options", options}, {"as", "first"}}}}})}},
         {{"when", {{"on", "command_phase"}, {"player", "self"}}},
          {"who", "army"},
          {"for", "battle_round"},
          {"do", Json::array({{{"choose", {{"options", options}, {"once_each", true}, {"unlike", "first"}}}}})}}}));
    record["source"] = Json{{"kind", "detachment_rule"}, {"id", "d164-test-0120"}, {"hash", "fnv1a64:d164000000000120"}};
    Battle b = battle({}, {}, {}, csm_strike_force(), {{Side::B, "Imperatives", record, {}}});
    start_game_paced(b.gs);
    const auto choosing = [](const GameState& g) {
        return g.pending && std::holds_alternative<decision::ChooseRuleOption>(g.pending->kind);
    };
    const auto options_now = [&b]() {
        std::vector<std::uint32_t> out;
        for (const GameAction& a : legal_actions(b.gs, Side::B)) out.push_back(std::get<action::ChooseRuleOption>(a).option);
        return out;
    };
    drive(b.gs, choosing);  // the first battle round's choice
    (void)apply_action_paced(b.gs, Side::B, action::ChooseRuleOption{2});
    drive(b.gs, choosing);  // the Command phase's, unlike the first's
    EXPECT_EQ(options_now(), (std::vector<std::uint32_t>{0, 1}));
    (void)apply_action_paced(b.gs, Side::B, action::ChooseRuleOption{0});
    drive(b.gs, [&](const GameState& g) { return g.flow.battle_round == 2 && choosing(g); });
    EXPECT_EQ(options_now(), (std::vector<std::uint32_t>{1}));
    (void)apply_action_paced(b.gs, Side::B, action::ChooseRuleOption{1});
    // Battle round 3: 0 and 1 chosen and 2 excluded: no choice, and the game goes on.
    drive(b.gs, at_phase(turn_side(b.gs), Phase::Movement, 3));
    EXPECT_FALSE(choosing(b.gs));
}

// ==== The review's second round (PR 114) ====

TEST(D164_Near, EngagementIsMeasuredFromTheRulesOwnModels) {
    Json lord = chaos_lord();
    lord["attached_to"] = 0;
    lord.erase("formation");  // 19.01: set up with its bodyguard unit
    const Json effect = {{"who", "unit"},
                         {"while", {{"near", {{"engaged", true}, {"units", {{"side", "enemy"}}}}}}},
                         {"do", Json::array({{{"modify", {{"value", "OC"}, {"add", 1}}}}})}};
    Battle b = battle({}, {lord}, {}, csm_strike_force(), {{Side::A, "Probe", probe_record(effect), {"Chaos Lord"}}});
    Unit& legion = *b.gs.find_unit(b.legion);
    const Model& bearer = model_of(legion, "Chaos Lord");
    const Model& bodyguard = model_of(legion, "Legionary w/ boltgun");
    Model& gant = b.gs.find_unit(b.gants)->models.front();
    const int oc = objective_control_characteristic(legion, bearer).value();
    EXPECT_EQ(objective_control_characteristic(b.gs, legion, bearer), oc);
    gant.position = Position{bodyguard.position.x, bodyguard.position.y + in(1.5f), 0.0f};  // engaged with a bodyguard
    ASSERT_TRUE(is_engaged(b.gs, legion));
    EXPECT_EQ(objective_control_characteristic(b.gs, legion, bearer), oc);  // not with the bearer
    gant.position = Position{bearer.position.x, bearer.position.y + in(1.5f), 0.0f};
    EXPECT_EQ(objective_control_characteristic(b.gs, legion, bearer), oc + 1);
}

TEST(D164_Reader, ACoreAbilityGrantedWhileAConditionHoldsIsRefusedForEveryEffect) {
    const Json triggered = {{"when", {{"on", "start_of_phase"}, {"phase", "shooting"}, {"player", "self"}}},
                            {"who", "unit"},
                            {"while", {{"battle_shocked", true}}},
                            {"do", Json::array({{{"grant", {{"core_ability", "Stealth"}}}}})}};
    const std::string why = refusal(one_effect(triggered));
    // M161: a triggered effect's grant is whole (M168, D-174: but Feel No Pain, read through its state forms).
    EXPECT_NE(why.find("D-167"), std::string::npos) << why;
}

TEST(D164_Reader, AnAttackAllocatedEffectWithAConditionIsRefused) {
    // Resilient Organism's form (the D set to 0 as the attack is allocated) is read where no condition is.
    const Json zero = {{"modify", {{"value", "D"}, {"set", 0}, {"attacks", {{"against", true}}}}}};
    const Json plain = {{"when", {{"on", "attack_allocated"}}},
                        {"who", "this_model"},
                        {"decision", "optional"},
                        {"do", Json::array({zero})}};
    EXPECT_EQ(refusal(one_effect(plain)), "accepted");
    Json with_while = plain;
    with_while["while"] = {{"objective", "any"}};
    Json with_models = plain;
    with_models["models"] = {{"keywords", Json::array({"CHARACTER"})}};
    for (const Json& e : {with_while, with_models}) {
        const std::string why = refusal(one_effect(e));
        EXPECT_NE(why.find("D-164 (own decision): an attack_allocated effect has no"), std::string::npos) << why;
    }
    // Nor is an attack filter beyond "against": every attack allocated to the bearer.
    for (const Json& extra : {Json{{"psychic", true}}, Json{{"s_greater_than_t", true}}, Json{{"type", "melee"}},
                              Json{{"attacker", {{"battle_shocked", true}}}}}) {
        Json e = plain;
        e["do"][0]["modify"]["attacks"].update(extra);
        const std::string why = refusal(one_effect(e));
        EXPECT_NE(why.find("D-150 (own decision): an attack_allocated effect is the bearer's optional"), std::string::npos)
            << extra.dump() << ": " << why;
    }
}

TEST(D164_Reader, AConditionOnAnEffectWithNoBlocksIsRefused) {
    // Lord of Chaos's form (15.01.01's cost change) and a triggered effect of steps only: no block reads a "while".
    const Json cost = {{"when", {{"on", "stratagem_targets"}}},
                       {"who", "unit"},
                       {"decision", "optional"},
                       {"limit", "once_per_battle_round"},
                       {"do", Json::array({{{"cp", {{"stratagem_cost", -1}}}}})}};
    const Json steps = {{"when", {{"on", "start_of_phase"}, {"phase", "command"}, {"player", "self"}}},
                        {"who", "unit"},
                        {"do", Json::array({{{"cp", 1}}})}};
    for (const Json& plain : {cost, steps}) {
        EXPECT_EQ(refusal(one_effect(plain)), "accepted") << plain.dump();
        Json with_while = plain;
        with_while["while"] = {{"objective", "any"}};
        Json on_field = plain;
        on_field["while"] = {{"on_battlefield", true}};
        Json with_models = plain;
        with_models["models"] = {{"keywords", Json::array({"CHARACTER"})}};
        for (const Json& e : {with_while, on_field, with_models}) {
            const std::string why = refusal(one_effect(e));
            EXPECT_NE(why.find("D-164 (own decision): \"while\" and \"models\" are read on an effect's blocks"),
                      std::string::npos)
                << why;
        }
    }
}

TEST(D164_Selected, AnAttackFilterIsReadForTheRecordsSide) {
    // Side A's Mark on a selected enemy unit: -1 to its attacks at a unit within range of an objective A controls.
    Battle b = marked([](Json& r) {
        r["effects"][0]["do"][1] =
            Json{{"modify", {{"value", "hit"}, {"subtract", 1}, {"attacks", {{"target", {{"objective", "controlled"}}}}}}}};
    });
    (void)apply_action_paced(b.gs, Side::A, action::SelectRuleTargets{{b.gants}});
    Unit& legion = *b.gs.find_unit(b.legion);
    const Unit& gants = *b.gs.find_unit(b.gants);
    Mission mission;
    mission.objectives.push_back(objective_area("Here", legion.models.front().position, 3.0f));
    mission.objectives[0].controller = Side::A;
    b.gs.mission = mission;
    EXPECT_EQ(modifiers_of(b.gs, gants, gants.models.front(), "Fleshborer", legion, ModifiedValue::HitRoll), 1u);
    b.gs.mission->objectives[0].controller = Side::B;
    EXPECT_EQ(modifiers_of(b.gs, gants, gants.models.front(), "Fleshborer", legion, ModifiedValue::HitRoll), 0u);
}

TEST(D164_Selected, AttacksAgainstTheSelectedUnitAreModified) {
    Battle b = marked([](Json& r) {
        r["effects"][0]["do"][1] = Json{{"modify", {{"value", "hit"}, {"add", 1}, {"attacks", {{"against", true}}}}}};
    });
    (void)apply_action_paced(b.gs, Side::A, action::SelectRuleTargets{{b.gants}});
    Unit& legion = *b.gs.find_unit(b.legion);
    const Model& m = model_of(legion, "Legionary w/ boltgun");
    EXPECT_EQ(modifiers_of(b.gs, legion, m, "Boltgun", *b.gs.find_unit(b.gants), ModifiedValue::HitRoll), 1u);
    EXPECT_EQ(modifiers_of(b.gs, legion, m, "Boltgun", *b.gs.find_unit(b.gants2), ModifiedValue::HitRoll), 0u);
}

TEST(D164_Events, ANewTargetOfRetargetedAttacksIsTargetedThisPhase) {
    // The Aspiring Champion with a Plasma pistol, so its attacks and a Boltgun's are two batches (04.03).
    const Json legion_json = unit_json("chaos_chaos_space_marines/legionaries.json",
                                       {{"Aspiring Champion", 1, {"Close combat weapon", "Plasma pistol", "Boltgun"}},
                                        {"Legionary w/ boltgun", 4, {"Boltgun", "Bolt pistol", "Close combat weapon"}}},
                                       30.0f);
    Battle b = battle({{Side::A, {"d164_steadfast", {"Legionaries"}}}}, {}, {}, csm_strike_force(), {}, legion_json);
    Unit& gants = *b.gs.find_unit(b.gants);
    gants.models.resize(1);
    place(gants.models.front(), 10.0f, 18.0f);
    line_up(*b.gs.find_unit(b.gants2), 10.0f, 20.0f);
    start_game_paced(b.gs);
    drive(b.gs, [](const GameState& g) { return g.pending && std::holds_alternative<decision::Shoot>(g.pending->kind); });
    Unit& legion = *b.gs.find_unit(b.legion);
    const Model& m0 = model_of(legion, "Aspiring Champion");
    const Model& m1 = model_of(legion, "Legionary w/ boltgun");
    // A Plasma pistol and a Boltgun at the one Termagant: the first batch resolved destroys it.
    const std::vector<WeaponSelection> sel{select_weapon_target(b.gs, m0.id, weapon_index(m0, "Plasma pistol"), 0, b.gants),
                                           select_weapon_target(b.gs, m1.id, weapon_index(m1, "Boltgun"), 0, b.gants)};
    ScriptedDice dice{4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4};
    (void)begin_attacks(b.gs, dice, b.legion, AttackContext{AttackType::Shooting, true}, sel);
    for (int i = 0; i < 20 && b.gs.pending && !std::holds_alternative<decision::RetargetAttacks>(b.gs.pending->kind); ++i) {
        (void)apply_action(b.gs, decider(b.gs), neutral(b.gs), dice);
    }
    ASSERT_TRUE(b.gs.pending && std::holds_alternative<decision::RetargetAttacks>(b.gs.pending->kind))
        << (b.gs.pending ? describe(b.gs, *b.gs.pending) : std::string("no decision"));
    EXPECT_FALSE(b.gs.find_unit(b.gants2)->phase_flags.targeted);
    const std::vector<GameAction> answers = legal_actions(b.gs, Side::A);
    ASSERT_FALSE(answers.empty());
    const auto& retarget = std::get<action::RetargetAttacks>(answers.front());
    ASSERT_EQ(retarget.retargets.size(), 1u);
    ASSERT_EQ(retarget.retargets[0].target, b.gants2);
    (void)apply_action(b.gs, Side::A, retarget, dice);
    EXPECT_TRUE(b.gs.find_unit(b.gants2)->phase_flags.targeted);
}

// ==== The review's third round (PR 114) ====

TEST(D164_While, ATriggeredEffectsWhileMeasuresFromTheRulesOwnModels) {
    Json lord = chaos_lord();
    lord["attached_to"] = 0;
    lord.erase("formation");  // 19.01: set up with its bodyguard unit
    const Json effect = {{"when", {{"on", "start_of_phase"}, {"phase", "shooting"}, {"player", "self"}}},
                         {"who", "unit"},
                         {"for", "battle"},
                         {"while", {{"objective", "any"}}},
                         {"do", Json::array({{{"modify", {{"value", "OC"}, {"add", 1}}}}})}};
    Battle b = battle({}, {lord}, {}, csm_strike_force(), {{Side::A, "Probe", probe_record(effect), {"Chaos Lord"}}});
    start_game_paced(b.gs);
    drive(b.gs, at_phase(Side::A, Phase::Shooting, 1));
    ASSERT_EQ(entries(b.gs, "Probe").size(), 1u);
    Unit& legion = *b.gs.find_unit(b.legion);
    const Model& bearer = model_of(legion, "Chaos Lord");
    const Model& bodyguard = model_of(legion, "Legionary w/ boltgun");
    const int oc = objective_control_characteristic(legion, bodyguard).value();
    Mission mission;
    mission.objectives.push_back(objective_area("Here", bodyguard.position, 3.0f));
    b.gs.mission = mission;
    EXPECT_EQ(objective_control_characteristic(b.gs, legion, bodyguard), oc);  // only a bodyguard model is in range
    b.gs.mission->objectives[0] = objective_area("Here", bearer.position, 3.0f);
    EXPECT_EQ(objective_control_characteristic(b.gs, legion, bodyguard), oc + 1);
}

TEST(D164_Selected, OnlyTheChosenOptionsCoreAbilitiesAreGranted) {
    Battle b = marked([](Json& r) {
        Json& d = r["effects"][0]["do"];
        d.erase(2);
        d[1] = Json{{"choose", Json::array({Json::array({{{"grant", {{"core_ability", "Feel No Pain 6+"}}}}}),
                                            Json::array({{{"grant", {{"core_ability", "Stealth"}}}}})})}};
    });
    (void)apply_action_paced(b.gs, Side::A, action::SelectRuleTargets{{b.gants}});
    const std::uint32_t mark = record_index(b.gs, "Mark");
    const auto granted = [&](const std::string& name) {
        const Model& m = b.gs.find_unit(b.gants)->models.front();
        return std::any_of(m.granted.begin(), m.granted.end(), [&](const GrantedRule& g) {
            return g.record == mark && g.ability && g.ability->name == name;
        });
    };
    EXPECT_FALSE(granted("Feel No Pain 6+"));  // nothing chosen yet
    EXPECT_FALSE(granted("Stealth"));
    drive(b.gs, [](const GameState& g) {
        return g.pending && std::holds_alternative<decision::ChooseRuleOption>(g.pending->kind);
    });
    (void)apply_action_paced(b.gs, Side::A, action::ChooseRuleOption{1});
    EXPECT_FALSE(granted("Feel No Pain 6+"));
    EXPECT_TRUE(granted("Stealth"));
}

TEST(D164_Positions, AnOvalBasesLargestDimensionIsItsLengthWhateverItsFacing) {
    Battle b = battle({});
    Unit& legion = *b.gs.find_unit(b.legion);
    legion.models.resize(1);
    Model& m = legion.models.front();
    m.base = Base{BaseShape::Oval, 60.0f, 120.0f, false};
    m.facing_deg = 45.0f;
    RecordUnitFilter zone;
    zone.opponent_zone_in = 6;  // side B's zone: the north strip, y >= 32"
    // The oval's reach towards the zone at 45 degrees: sqrt(60^2 / 2 + 30^2 / 2) mm.
    const float reach = std::sqrt(60.0f * 60.0f / 2.0f + 30.0f * 30.0f / 2.0f);
    const auto at_gap = [&](float gap_mm) { m.position = Position{in(20.0f), in(32.0f) - reach - gap_mm, 0.0f}; };
    at_gap(45.0f);  // 45 + 120 mm > 6" (its bounding box's 95 mm would pass)
    EXPECT_FALSE(record_unit_matches(b.gs, zone, Side::A, legion));
    at_gap(20.0f);  // 20 + 120 mm <= 6"
    EXPECT_TRUE(record_unit_matches(b.gs, zone, Side::A, legion));
}

// ==== The review's fourth round (PR 114) ====

TEST(R22_01_Auras, AnAurasRangeModifierHoldsWhileItsConditionDoes) {
    // Side B's Dread (3" to the Aspiring Champion: -1 T) is 3" longer while the Termagants are within range of an
    // objective.
    const Json effect = {{"who", "bearer"},
                         {"while", {{"objective", "any"}}},
                         {"do", Json::array({{{"modify", {{"value", "range_in"}, {"rule", "Dread"}, {"add", 3}}}}})}};
    Battle b = battle({{Side::B, {"d164_dread", {"Termagants"}}}}, {}, {}, csm_strike_force(),
                      {{Side::B, "Probe", probe_record(effect), {"Termagants"}}});
    Unit& legion = *b.gs.find_unit(b.legion);
    Model& champion = model_of(legion, "Aspiring Champion");
    Model& gant = b.gs.find_unit(b.gants)->models.front();
    place(champion, 10.0f, 10.0f);
    place(gant, 10.0f, 14.5f);  // more than 3" from the champion, within 6"
    const int t = model_toughness(legion, champion).value;
    EXPECT_EQ(model_toughness(b.gs, legion, champion).value, t);
    Mission mission;
    mission.objectives.push_back(objective_area("Here", gant.position, 3.0f));
    b.gs.mission = mission;
    EXPECT_EQ(model_toughness(b.gs, legion, champion).value, t - 1);
}

TEST(R22_01_Auras, AModelGivenAnAurasRangeIsASourceOfItOnlyWhileItsConditionHolds) {
    // The Hive Tyrant has no Dread of its own; its record gives Dread's range (+3") while it is within range of an
    // objective, which makes it a source of Dread then only (D-148).
    const Json effect = {{"who", "bearer"},
                         {"while", {{"objective", "any"}}},
                         {"do", Json::array({{{"modify", {{"value", "range_in"}, {"rule", "Dread"}, {"add", 3}}}}})}};
    Battle b = battle({{Side::B, {"d164_dread", {"Termagants"}}}}, {}, {hive_tyrant()}, csm_strike_force(),
                      {{Side::B, "Probe", probe_record(effect), {"Hive Tyrant"}}});
    Unit& legion = *b.gs.find_unit(b.legion);
    Model& champion = model_of(legion, "Aspiring Champion");
    Unit& tyrant = unit_named(b.gs, Side::B, "Hive Tyrant");
    place(champion, 10.0f, 10.0f);
    place(tyrant.models.front(), 10.0f, 13.0f);  // within 3" of the champion
    const int t = model_toughness(legion, champion).value;
    EXPECT_EQ(model_toughness(b.gs, legion, champion).value, t);  // no objective: not a source
    Mission mission;
    mission.objectives.push_back(objective_area("Here", tyrant.models.front().position, 3.0f));
    b.gs.mission = mission;
    EXPECT_EQ(model_toughness(b.gs, legion, champion).value, t - 1);
}

TEST(R22_01_Auras, AnAurasConditionHoldsOnASourceGivenItsRangeToo) {
    // Probe 1: the Termagants' aura (-1 T within 3") while the source is within range of an objective; the Hive Tyrant
    // is given its range (+3"), so it is a source too (D-148), but only while the aura's condition holds there.
    const Json aura = {{"when", {{"aura", {{"range", 3}, {"units", {{"side", "enemy"}}}}}}},
                       {"while", {{"objective", "any"}}},
                       {"do", Json::array({{{"modify", {{"value", "T"}, {"subtract", 1}}}}})}};
    const Json gives = {{"who", "bearer"},
                        {"do", Json::array({{{"modify", {{"value", "range_in"}, {"rule", "Probe 1"}, {"add", 3}}}}})}};
    Battle b = battle({}, {}, {hive_tyrant()}, csm_strike_force(),
                      {{Side::B, "Probe 1", probe_record(aura, 1), {"Termagants"}},
                       {Side::B, "Probe 2", probe_record(gives, 2), {"Hive Tyrant"}}});
    Unit& legion = *b.gs.find_unit(b.legion);
    Model& champion = model_of(legion, "Aspiring Champion");
    Unit& tyrant = unit_named(b.gs, Side::B, "Hive Tyrant");
    line_up(*b.gs.find_unit(b.gants), 30.0f, 40.0f);
    place(champion, 10.0f, 10.0f);
    place(tyrant.models.front(), 10.0f, 13.0f);  // within 3" of the champion
    const int t = model_toughness(legion, champion).value;
    const std::uint32_t probe = record_index(b.gs, "Probe 1");
    const auto sources = [&] {
        std::size_t n = 0;
        for (const AuraInPlay& a : auras_in_play(b.gs)) {
            if (a.record == probe) n += a.sources.size();
        }
        return n;
    };
    EXPECT_EQ(model_toughness(b.gs, legion, champion).value, t);  // no objective: no source holds the aura
    EXPECT_EQ(sources(), 0u);
    Mission mission;
    mission.objectives.push_back(objective_area("Here", tyrant.models.front().position, 3.0f));
    b.gs.mission = mission;
    EXPECT_EQ(model_toughness(b.gs, legion, champion).value, t - 1);
    EXPECT_EQ(sources(), 1u);  // the Hive Tyrant alone: the Termagants are not within range of it
}
