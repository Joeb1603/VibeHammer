// M203 (D-233): conditions, attacks and stratagems (D-230's CV1, CN4, CN5, AT3, AT4, ST3, MD1, GR1 and MU1): models
// that screen others (the benefit of cover against a ranged attack, 15.10's and D-198's query
// generalised), a unit's state (charged this turn, disembarked from this TRANSPORT, a model of W N or more, wholly within
// N" of friendly units or of a battlefield edge, the WARLORD's keywords, the core stratagems that targeted it this
// phase), an ends_any_move trigger of enemy units by move type measured from the whole unit, a deployed trigger of the
// bearer on the battlefield itself, "other" units selected or redeployed; attack filters (within half range, the benefit
// of cover, a fixed D, the attacks whose closest target is the unit), a target always within half range, close-quarters
// shooting with every ranged weapon or those of an ability; a TARGET of further units of other filters, a target of
// stratagems while battle-shocked, "it can only target that enemy unit", a rule's shooting at its selection or at any
// target with some models and weapons, a stratagem's steps made once for its targets; a modifier of OC instead of
// 01.07's '-'; a rule granted by another rule; a muster selection of any number or exactly N. No shipped record has these
// forms until M207-M209, so the tests use test-only records (tests/data/rules/d233_*.json).

#include <gtest/gtest.h>

#include <algorithm>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/data/army_list.hpp"
#include "core/data/load_error.hpp"
#include "core/data/muster.hpp"
#include "core/data/record_attachments.hpp"
#include "core/engine/attack_flow.hpp"
#include "core/engine/engine.hpp"
#include "core/engine/internal.hpp"
#include "core/rules/attacks.hpp"
#include "core/rules/characteristics.hpp"
#include "core/rules/fight.hpp"
#include "core/rules/record_effects.hpp"
#include "core/rules/record_stratagems.hpp"
#include "core/rules/shooting.hpp"
#include "core/rules/stratagem_targets.hpp"
#include "core/rules/weapon_abilities.hpp"
#include "core/serialization/json.hpp"
#include "core/state/flow.hpp"
#include "core/state/game_state.hpp"
#include "core/state/queries.hpp"
#include "core/state/rule_record.hpp"
#include "core/state/rule_uses.hpp"
#include "core/state/stratagems.hpp"
#include "core/state/transports.hpp"
#include "support/army_fixtures.hpp"
#include "support/army_rules_helpers.hpp"
#include "support/engine_helpers.hpp"
#include "support/long_tail_fixtures.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::test;
using Json = nlohmann::json;

namespace {

const std::vector<std::string> kRecords{
    "d233_screen",          "d233_screen_each",   "d233_screen_self",  "d233_charged",       "d233_transport_support",
    "d233_heavy_bodies",    "d233_edges",         "d233_warlord",      "d233_counterstrategist", "d233_wholly",
    "d233_tripwires",       "d233_fusillade",     "d233_titan_killer", "d233_urban_warfare", "d233_fleshmetal",
    "d233_diversion",       "d233_cannonade",     "d233_barrage",      "d233_coordinated",   "d233_grim",
    "d233_engine_of_wrath", "d233_fusillade_only", "d233_servo_sentry", "d233_fiery",        "d233_fields",
    "d233_death_mask",      "d233_flares",        "d233_designated",   "d233_steel_hammer",  "d233_war_dogs",
    "d233_guerrilla",       "d233_others",        "d233_plain",        "d233_conquering",
    "d233_wrath_eligible",  "d233_one_damage",    "d233_transport_champion", "d233_hazard_hits",
    "d233_hazard_grant",    "d233_stalk_wholly"};

Json legionaries(float x = 30.0f) {
    return unit_json("chaos_chaos_space_marines/legionaries.json",
                     {{"Aspiring Champion", 1, {"Close combat weapon", "Bolt pistol", "Boltgun"}},
                      {"Legionary w/ boltgun", 4, {"Boltgun", "Bolt pistol", "Close combat weapon"}}},
                     x);
}
Json termagants(float x = 20.0f) {
    return unit_json("tyranids/termagants.json", {{"Termagants", 10, {"Fleshborer", "Chitinous claws and teeth"}}}, x);
}
Json helbrute(float x = 45.0f) {
    return unit_json("chaos_chaos_space_marines/helbrute.json", {{"Helbrute", 1, {"Helbrute fist", "Multi-melta"}}}, x);
}
Json carnifex(float x = 40.0f) {
    return unit_json("tyranids/carnifexes.json",
                     {{"Carnifex", 1, {"Chitinous claws and teeth", "Carnifex scything talons", "Carnifex extra scything talons"}}},
                     x);
}

struct Rec {
    Side side;
    std::string name;
    std::vector<std::string> units;
};
Rec A(const std::string& name, std::vector<std::string> units = {"Legionaries"}) { return Rec{Side::A, name, std::move(units)}; }
Rec B(const std::string& name, std::vector<std::string> units = {"Termagants"}) { return Rec{Side::B, name, std::move(units)}; }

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
// Legionaries `gap_in` south of ten Termagants, with `more_a` and `more_b` beside them.
Battle battle(const std::vector<Rec>& records, float gap_in = 12.0f, std::vector<Json> more_a = {},
              std::vector<Json> more_b = {}) {
    std::vector<Json> a{legionaries()};
    a.insert(a.end(), more_a.begin(), more_a.end());
    std::vector<Json> b{termagants()};
    b.insert(b.end(), more_b.begin(), more_b.end());
    Battle out{build(scenario_with(a, b, records)), {}, {}};
    Unit& t = unit_with(out.gs, Side::B, "Termagants");
    Unit& l = unit_with(out.gs, Side::A, "Aspiring Champion");
    row_at(t, 20, 30, +1);
    row_below(l, t.models.front(), gap_in);
    out.legion = l.id;
    out.gants = t.id;
    return out;
}

std::uint32_t record_index(const GameState& gs, const std::string& name) {
    for (std::uint32_t i = 0; i < gs.army_rules->records.size(); ++i) {
        if (record_name(gs, i) == name) return i;
    }
    throw std::logic_error("no record " + name);
}

// A stratagem's (or a triggered rule's) effect `effect` in force for `unit`, with its selection.
void in_force(GameState& gs, const std::string& name, UnitId unit, std::vector<UnitId> selected = {},
              const std::string& as = {}, Side side = Side::A) {
    ActiveRuleEffect x;
    x.record = record_index(gs, name);
    x.effect = 0;
    x.side = side;
    x.unit = unit;
    x.selected = std::move(selected);
    x.name = as;
    gs.rule_effects.push_back(x);
}

GameState at(GameState gs, Stage stage, Side turn) {
    gs.flow.stage = stage;
    gs.flow.battle_round = 1;
    gs.flow.turn_in_round = turn == gs.first_turn ? 0 : 1;
    gs.command_points = {3, 3};
    return gs;
}

StratagemMoment moment(WindowTiming timing, std::optional<UnitId> unit = std::nullopt) {
    StratagemMoment m;
    m.timing = timing;
    m.unit = unit;
    return m;
}

Stratagem stratagem_named(const GameState& gs, Side side, const std::string& name) {
    for (const Stratagem s : faction_stratagems(gs, side)) {
        if (stratagem_label(gs, s) == name) return s;
    }
    throw std::logic_error("no stratagem " + name);
}

std::string use_problem(const GameState& gs, Side side, const std::string& name, const StratagemMoment& m,
                        const std::vector<UnitId>& targets) {
    return faction_stratagem_problem(gs, side, stratagem_named(gs, side, name), m, targets, std::nullopt).value_or("");
}

bool has(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

std::string record_refusal(const Json& record) {
    try {
        (void)parse_rule_record(record, "test");
    } catch (const DataError& e) {
        return e.what();
    }
    return "accepted";
}

Json ability_json(Json effects) {
    return Json{{"kind", "vibehammer-army-rule"},
                {"source",
                 {{"kind", "datasheet_ability"}, {"datasheet", "d233-test-0099"}, {"name", "Bad"},
                  {"hash", "fnv1a64:d233000000000099"}}},
                {"effects", std::move(effects)}};
}
Json stratagem(Json when, Json target, Json effects) {
    return Json{{"kind", "vibehammer-army-rule"},
                {"source", {{"kind", "stratagem"}, {"wahapedia", "d233-test-0098"}, {"hash", "fnv1a64:d233000000000098"}}},
                {"cp", 1},
                {"when", std::move(when)},
                {"target", std::move(target)},
                {"effects", std::move(effects)}};
}
Json passive(Json block) { return ability_json(Json::array({{{"who", "unit"}, {"do", Json::array({std::move(block)})}}})); }
Json triggered(Json when) {
    return ability_json(Json::array({{{"when", std::move(when)}, {"who", "unit"}, {"for", "turn"},
                                      {"do", Json::array({{{"modify", {{"value", "OC"}, {"add", 1}}}}})}}}));
}

int oc(const GameState& gs, UnitId unit, std::size_t model = 0) {
    const Unit& u = *gs.find_unit(unit);
    return model_objective_control(gs, u, u.models.at(model)).value;
}

const AttackContext kShooting{AttackType::Shooting};

// The batch one model's attacks with `weapon` at `target` gather into (04.03), with the target's cover as given.
AttackBatch batch_of(const GameState& gs, const Model& m, const std::string& weapon, const Unit& target,
                     std::optional<bool> cover = std::nullopt) {
    WeaponSelection sel = select_weapon_target(gs, m.id, weapon_index(m, weapon), 0, target.id);
    if (cover) sel.benefit_of_cover = *cover;
    const std::vector<WeaponSelection> sels{sel};
    return gather_attack_batches(gs, sels, kShooting).at(0);
}

// Whether one model's attacks with `weapon` at `target` have the target's benefit of cover, as the shooting's selections
// are made (10.04: make_weapon_selections, where the records' screens are read).
bool cover_of(const GameState& gs, const Model& m, const std::string& weapon, UnitId target) {
    const std::vector<ShotDeclaration> shots{ShotDeclaration{m.id, weapon_index(m, weapon), 0, target}};
    const Unit& shooter = *std::find_if(gs.units.begin(), gs.units.end(), [&](const Unit& u) {
        return std::any_of(u.models.begin(), u.models.end(), [&](const Model& x) { return x.id == m.id; });
    });
    return make_weapon_selections(gs, shooter, ShootingType::Normal, shots).at(0).benefit_of_cover;
}

// The weapons of the shots `unit` can make, by name, and their targets.
std::vector<std::pair<std::string, UnitId>> shots(const GameState& gs, UnitId unit) {
    std::vector<std::pair<std::string, UnitId>> out;
    const Unit& u = *gs.find_unit(unit);
    for (const ShotDeclaration& d : shot_options(gs, u, ShootingType::Normal)) {
        const Model& m = *std::find_if(u.models.begin(), u.models.end(), [&](const Model& x) { return x.id == d.model; });
        out.emplace_back(m.weapons[d.weapon_index].name, d.target);
    }
    return out;
}

}  // namespace

// ==== The records ====

TEST(D233_Records, EveryTestRecordReadsAndRoundTrips) {
    for (const std::string& name : kRecords) {
        SCOPED_TRACE(name);
        const RuleRecord r = test_record(name);
        EXPECT_EQ(Json(r), r.json);
    }
    const RecordScreen each = std::get<RecordScreen>(test_record("d233_screen_each").effects[0].blocks.at(0));
    EXPECT_TRUE(each.per_model);
    EXPECT_TRUE(each.models.has_value());
    EXPECT_TRUE(std::get<RecordScreen>(test_record("d233_screen_self").effects[0].blocks.at(0)).self);
    EXPECT_TRUE(test_record("d233_charged").reads_was_charged);
    EXPECT_TRUE(test_record("d233_transport_support").reads_disembarked_from);
    EXPECT_EQ(test_record("d233_transport_support").effects[0].aura.range_in, 0);
    EXPECT_EQ(test_record("d233_heavy_bodies").effects[0].while_unit->models_wounds_at_least, 3);
    EXPECT_EQ(test_record("d233_edges").effects[0].while_unit->edge_wholly_in, 6);
    EXPECT_EQ(test_record("d233_warlord").effects[0].while_unit->warlord, std::vector<std::string>{"INFANTRY"});
    EXPECT_TRUE(test_record("d233_counterstrategist").reads_stratagems);
    const RecordOn trip = *test_record("d233_tripwires").effects[0].trigger;
    EXPECT_EQ(trip.moves, (std::vector<MoveType>{MoveType::Normal, MoveType::Advance}));
    EXPECT_TRUE(trip.from_unit);
    EXPECT_TRUE(trip.units.has_value());
    EXPECT_TRUE(std::get<RecordModify>(test_record("d233_fusillade").effects[0].blocks.at(0)).attacks.half_range);
    EXPECT_TRUE(std::holds_alternative<RecordHalfRange>(test_record("d233_titan_killer").effects[0].blocks.at(0)));
    EXPECT_EQ(std::get<RecordModify>(test_record("d233_urban_warfare").effects[0].blocks.at(0)).attacks.cover,
              std::optional<bool>(true));
    EXPECT_EQ(std::get<RecordModify>(test_record("d233_fleshmetal").effects[0].blocks.at(0)).attacks.damage_at_most, 1);
    EXPECT_TRUE(std::get<RecordModify>(test_record("d233_diversion").effects[0].blocks.at(0)).attacks.against_closest);
    EXPECT_TRUE(test_record("d233_diversion").reads_against_closest);
    const RecordCloseQuarters cq = std::get<RecordCloseQuarters>(test_record("d233_cannonade").effects[0].blocks.at(0));
    EXPECT_TRUE(cq.every_ranged);
    EXPECT_TRUE(cq.no_hit_penalty);
    EXPECT_EQ(cq.penalty_kept.size(), 1u);
    const RecordSelect barrage = std::get<RecordSelect>(test_record("d233_barrage").effects[0].steps.at(0));
    EXPECT_TRUE(barrage.all);
    EXPECT_EQ(barrage.abilities.size(), 1u);
    EXPECT_EQ(test_record("d233_coordinated").stratagem->target.also.size(), 1u);
    EXPECT_EQ(test_record("d233_coordinated").stratagem->target.also[0].within_in, 6);
    EXPECT_TRUE(test_record("d233_engine_of_wrath").effects[0].steps_once);
    EXPECT_EQ(std::get<RecordShootStep>(test_record("d233_servo_sentry").effects[0].steps.at(0)).at, RecordShootAt::Any);
    EXPECT_EQ(std::get<RecordShootStep>(test_record("d233_fiery").effects[0].steps.at(1)).at, RecordShootAt::Selected);
    EXPECT_TRUE(std::get<RecordModify>(test_record("d233_death_mask").effects[0].blocks.at(0)).instead_of_battle_shock);
    EXPECT_EQ(std::get<RecordGrant>(test_record("d233_designated").effects[0].blocks.at(0)).rule, "Flares");
    EXPECT_TRUE(test_record("d233_steel_hammer").muster->select.at(0).any);
    EXPECT_EQ(test_record("d233_war_dogs").muster->select.at(0).exactly, 2);
    EXPECT_TRUE(test_record("d233_guerrilla").effects[0].trigger->on_battlefield_itself);
    EXPECT_TRUE(std::get<RecordRedeploy>(test_record("d233_guerrilla").effects[0].steps.at(0)).other);
    EXPECT_TRUE(std::get<RecordSelect>(test_record("d233_others").effects[0].steps.at(0)).other);
}

// Codex on PR 204: "wholly_within_in" measures a selection from the rule's whole unit (or a trigger's), as "within_in"
// does.
TEST(D233_Records, ASelectionWhollyWithinNOfTheRulesWholeUnitLoads) {
    const Json record = ability_json(Json::parse(R"([{
        "when": {"on": "has_shot", "phase": "shooting", "player": "self"}, "who": "unit",
        "do": [{"select": {"units": {"side": "enemy", "wholly_within_in": 6}, "from": "unit", "as": "near"}}]}])"));
    ASSERT_EQ(record_refusal(record), "accepted");
    const RecordSelect x = std::get<RecordSelect>(parse_rule_record(record, "test").effects.at(0).steps.at(0));
    EXPECT_EQ(x.units.wholly_within_in, 6);
    EXPECT_EQ(x.from, RecordFrom::Unit);
}

TEST(D233_Records, MalformedFormsAreRefusedWithTheirReason) {
    const auto j = [](const char* text) { return Json::parse(text); };
    const Json oc_plus = j(R"([{"modify": {"value": "OC", "add": 1}}])");
    const Json start = j(R"({"on": "start_of_phase", "phase": "shooting", "player": "self"})");
    const Json friendly = j(R"({"units": {"side": "friendly"}})");
    const auto with_also = [&](const char* also) {
        Json target = friendly;
        target["also"] = Json::parse(also);
        return stratagem(start, target, Json::array({{{"do", oc_plus}}}));
    };
    const std::vector<std::pair<Json, std::string>> cases{
        // CV1.
        {passive(j(R"({"screen": {"cover": false}})")), "gives the benefit of cover"},
        {passive(j(R"({"screen": {"invuln": 5}})")), "Selfless Protector's invulnerable save stays hand-written"},
        {passive(j(R"({"screen": {"self": true, "per_model": true}})")), "15.10's reading"},
        // CN4, CN5.
        {triggered(j(R"({"on": "ends_any_move", "moves": ["normal"], "units": {"side": "friendly"}})")),
         "are enemy units"},
        {triggered(j(R"({"on": "set_up", "from": "unit"})")), "\"from\": \"unit\" measures an ends_any_move"},
        {triggered(j(R"({"on": "start_of_turn", "player": "self", "if": {"on_battlefield": "itself"}})")),
         "a deployed trigger's"},
        // Codex on PR 204, round 4: the measured parts only where a filter is measured from a unit.
        {ability_json(Json::array({{{"who", "unit"}, {"while", j(R"({"disembarked_from": "this"})")}, {"do", oc_plus}}})),
         "is measured from the rule's unit"},
        {passive(j(R"({"modify": {"value": "A", "add": 1, "per": {"side": "enemy", "within_in": 6, "disembarked_from": "this"}}})")),
         "counts units of a side within N"},
        {stratagem(j(R"({"on": "has_shot", "phase": "shooting", "player": "opponent", "units": {"side": "enemy"}})"),
                   j(R"({"units": {"side": "friendly"}, "hit": true})"),
                   j(R"([{"do": [{"shoot": {"at": "trigger", "as": "snap", "normal_if": {"disembarked_from": "this"}}}]}])")),
         "\"normal_if\" reads the shooting unit"},
        {ability_json(j(R"([{"when": {"on": "destroys_unit"}, "who": "this_model", "do": [{"test": {"kind": "battle_shock",
            "units": {"side": "enemy", "wholly_within_in": 3}, "from": "victim"}}]}])")),
         "\"from\": \"victim\" measures \"within_in\""},
        // The review: nor where a WHEN is read without a unit to measure from.
        {stratagem(j(R"({"on": "ends_move", "phase": "movement", "player": "opponent",
                         "units": {"side": "enemy", "wholly_within_in": 6}})"),
                   friendly, Json::array({{{"do", oc_plus}}})),
         "a stratagem's WHEN measures no"},
        {ability_json(j(R"([{"when": {"on": "destroyed", "units": {"side": "friendly", "wholly_within_in": 6}},
            "who": "unit", "do": [{"cp": 1}]}])")),
         "a destroyed trigger's \"units\" no \"wholly_within_in\""},
        {ability_json(j(R"([{"when": {"on": "stratagem_targets", "units": {"side": "friendly", "wholly_within_in": 6}},
            "who": "unit", "decision": "optional", "limit": "once_per_battle",
            "do": [{"cp": {"stratagem_cost": -1}}]}])")),
         "a cost change's \"units\" are measured by \"within_in\""},
        // AT3, AT4.
        {passive(j(R"({"half_range": {"attacks": {"against": true}}})")), "its unit's own"},
        {passive(j(R"({"close_quarters": {"weapons": "all", "abilities": ["Blast"]}})")), "or those of some abilities"},
        {passive(j(R"({"close_quarters": {"weapons": "all", "no_hit_penalty": {"except": ["Shiny"]}}})")), "Shiny"},
        // ST3.
        {passive(j(R"({"shocked_target": false})")), "is true"},
        {passive(j(R"({"only_target": {"if_eligible": true}})")), "selected"},
        {with_also("[]"), "lists the TARGET's further parts"},
        {with_also(R"([{"units": {"side": "enemy"}}])"), "are its player's"},
        {with_also(R"([{"units": {"keywords": ["VEHICLE"]}, "exactly": 1, "up_to": 2}])"),
         "counts \"exactly\", \"up_to\" or \"at_least\""},
        {ability_json(Json::array({{{"steps", "once"}, {"who", "unit"}, {"do", oc_plus}}})), "is a stratagem effect's"},
        {ability_json(Json::array({{{"when", start}, {"who", "unit"}, {"do", j(R"([{"shoot": {"at": "nowhere"}}])")}}})),
         "\"trigger\", \"selected\" or \"any\""},
        // MD1, GR1.
        {passive(j(R"({"modify": {"value": "T", "add": 1, "instead_of": "battle_shock"}})")), "modifies the OC"},
        {passive(j(R"({"modify": {"value": "OC", "add": 1, "instead_of": "anything"}})")), "01.07's OC"},
        {ability_json(Json::array({{{"who", "unit"}, {"while", j(R"({"battle_shocked": true})")},
                                    {"do", j(R"([{"grant": {"rule": "Flares"}}])")}}})),
         "a passive effect of its units"},
        // A definition's blocks hold only while its Combat Doctrine (D-180) or Order (D-232) is active.
        {ability_json(Json::array({{{"doctrine", "hold"}, {"do", j(R"([{"grant": {"rule": "Flares"}}])")}}})),
         "not a Combat Doctrine's or an Order's definition"},
        {ability_json(Json::array({{{"order", "Hold!"}, {"do", j(R"([{"grant": {"rule": "Flares"}}])")}}})),
         "not a Combat Doctrine's or an Order's definition"},
    };
    for (const auto& [record, part] : cases) {
        SCOPED_TRACE(record.dump());
        const std::string why = record_refusal(record);
        EXPECT_TRUE(has(why, part)) << why;
    }
}

// ==== CV1: models that screen others ====

namespace {

// The Helbrute halfway between the first Termagant and the first Legionary.
void screen_between(Battle& b) {
    Unit& h = unit_with(b.gs, Side::A, "Helbrute");
    const Unit& l = *b.gs.find_unit(b.legion);
    const Unit& t = *b.gs.find_unit(b.gants);
    h.models[0].position = Position{l.models[0].position.x, (l.models[0].position.y + t.models[0].position.y) / 2.0f, 0.0f};
}

}  // namespace

TEST(D233_Screen, AUnitBehindTheScreeningModelsHasTheBenefitOfCover) {
    for (const bool with : {false, true}) {
        SCOPED_TRACE(with);
        std::vector<Rec> recs;
        if (with) recs.push_back(A("d233_screen", {"Helbrute"}));
        Battle b = battle(recs, 12.0f, {helbrute()});
        screen_between(b);
        const Model& shooter = b.gs.find_unit(b.gants)->models[0];
        EXPECT_EQ(cover_of(b.gs, shooter, "Fleshborer", b.legion), with);
        if (with) {
            EXPECT_EQ(record_screens(b.gs, unit_with(b.gs, Side::A, "Helbrute")).size(), 1u);
            EXPECT_TRUE(record_screens(b.gs, *b.gs.find_unit(b.legion)).empty());
        }
    }
}

TEST(D233_Screen, NoCoverWhenTheScreenIsNotInTheWay) {
    Battle b = battle({A("d233_screen", {"Helbrute"})}, 12.0f, {helbrute()});
    unit_with(b.gs, Side::A, "Helbrute").models[0].position = Position{in(4.0f), in(4.0f), 0.0f};
    const Model& shooter = b.gs.find_unit(b.gants)->models[0];
    EXPECT_FALSE(cover_of(b.gs, shooter, "Fleshborer", b.legion));
}

// D-198's reading ("per_model"): every model of the target is one of the screen's models not fully visible to one or
// more attacking models, or meets 13.08's own conditions (none here: no terrain).
TEST(D233_Screen, PerModelEveryModelMustBeScreenedForTheBenefitOfCover) {
    Battle b = battle({A("d233_screen_each", {"Helbrute"})}, 12.0f, {helbrute()});
    screen_between(b);
    const Model& shooter = b.gs.find_unit(b.gants)->models[0];
    EXPECT_FALSE(cover_of(b.gs, shooter, "Fleshborer", b.legion));  // the other Legionaries are in the clear
    b.gs.find_unit(b.legion)->models.resize(1);                     // the screened Legionary alone
    EXPECT_TRUE(cover_of(b.gs, shooter, "Fleshborer", b.legion));
}

TEST(D233_Screen, SelfCoversTheScreeningUnitItself) {
    Battle b = battle({A("d233_screen_self", {"Legionaries"})}, 12.0f);
    const Model& shooter = b.gs.find_unit(b.gants)->models[0];
    EXPECT_TRUE(cover_of(b.gs, shooter, "Fleshborer", b.legion));
    // Not against melee attacks, nor for the other side's units.
    const Model& legionary = b.gs.find_unit(b.legion)->models[1];
    EXPECT_FALSE(cover_of(b.gs, legionary, "Boltgun", b.gants));
}

// ==== CN4: the unit's state ====

TEST(D233_Conditions, ChargedThisTurnIsReadFromTheTurnFlag) {
    Battle b = battle({A("d233_charged")});
    Unit& l = *b.gs.find_unit(b.legion);
    const int before = model_toughness(b.gs, l, l.models[0]).value;
    l.turn_flags.was_charged = true;
    EXPECT_EQ(model_toughness(b.gs, l, l.models[0]).value, before + 1);
}

TEST(D233_Conditions, TheUnitsThatDisembarkedFromTheTransportThisTurnWhereverTheyAre) {
    Battle b = battle({A("d233_transport_support", {"Helbrute"})}, 12.0f, {helbrute()});
    const UnitId r = unit_with(b.gs, Side::A, "Helbrute").id;
    Unit& l = *b.gs.find_unit(b.legion);
    const int base = oc(b.gs, b.legion);
    l.turn_flags.disembarked_from = b.gants;  // another unit's
    EXPECT_EQ(oc(b.gs, b.legion), base);
    l.turn_flags.disembarked_from = r;
    EXPECT_EQ(oc(b.gs, b.legion), base + 1);
    EXPECT_EQ(oc(b.gs, r), model_objective_control(*b.gs.find_unit(r), b.gs.find_unit(r)->models[0]).value);
}

// Codex on PR 204: an aura of no range still reads its "models" (D-164, W3).
TEST(D233_Conditions, ARangeFreeAuraOnlyHoldsForItsModels) {
    Battle b = battle({A("d233_transport_champion", {"Helbrute"})}, 12.0f, {helbrute()});
    const UnitId r = unit_with(b.gs, Side::A, "Helbrute").id;
    Unit& l = *b.gs.find_unit(b.legion);
    ASSERT_EQ(l.models[0].type_name, "Aspiring Champion");
    const int champion = oc(b.gs, b.legion, 0);
    const int other = oc(b.gs, b.legion, 1);
    l.turn_flags.disembarked_from = r;
    EXPECT_EQ(oc(b.gs, b.legion, 0), champion + 1);
    EXPECT_EQ(oc(b.gs, b.legion, 1), other);
}

TEST(D233_Conditions, AModelOfWNOrMore) {
    Battle b = battle({A("d233_heavy_bodies", {"Legionaries", "Helbrute"})}, 12.0f, {helbrute()});
    const UnitId h = unit_with(b.gs, Side::A, "Helbrute").id;
    EXPECT_EQ(oc(b.gs, b.legion), model_objective_control(*b.gs.find_unit(b.legion), b.gs.find_unit(b.legion)->models[0]).value);
    EXPECT_EQ(oc(b.gs, h), model_objective_control(*b.gs.find_unit(h), b.gs.find_unit(h)->models[0]).value + 1);
}

TEST(D233_Conditions, WhollyWithinNOfABattlefieldEdge) {
    Battle b = battle({A("d233_edges")});
    Unit& l = *b.gs.find_unit(b.legion);
    const int base = model_objective_control(l, l.models[0]).value;
    EXPECT_EQ(oc(b.gs, b.legion), base);
    row_at(l, 1.0f, 3.0f);  // every model within 6" of the western edge
    EXPECT_EQ(oc(b.gs, b.legion), base + 1);
}

TEST(D233_Conditions, TheWarlordsKeywords) {
    Battle b = battle({A("d233_warlord")}, 12.0f, {helbrute()});
    Unit& l = *b.gs.find_unit(b.legion);
    const int base = model_objective_control(l, l.models[0]).value;
    EXPECT_EQ(oc(b.gs, b.legion), base);
    unit_with(b.gs, Side::A, "Helbrute").models[0].warlord = true;  // not INFANTRY
    EXPECT_EQ(oc(b.gs, b.legion), base);
    unit_with(b.gs, Side::A, "Helbrute").models[0].warlord = false;
    l.models[0].warlord = true;
    EXPECT_EQ(oc(b.gs, b.legion), base + 1);
}

TEST(D233_Conditions, TheCoreStratagemsThatTargetedTheUnitThisPhase) {
    Battle b = battle({A("d233_counterstrategist")});
    Unit& l = *b.gs.find_unit(b.legion);
    const int base = model_objective_control(l, l.models[0]).value;
    EXPECT_EQ(oc(b.gs, b.legion), base + 2);
    l.phase_flags.stratagems.emplace_back("FireOverwatch");
    EXPECT_EQ(oc(b.gs, b.legion), base + 1);
    // JSON keeps the flags, omitted when unset.
    const Json j = Json(l);
    EXPECT_EQ(j.at("phase_flags").at("stratagems"), Json::array({"FireOverwatch"}));
    EXPECT_EQ(j.get<Unit>(), l);
}

TEST(D233_Conditions, WhollyWithinNOfANearUnit) {
    Battle b = battle({A("d233_wholly", {"Helbrute"})}, 12.0f, {helbrute()});
    Unit& h = unit_with(b.gs, Side::A, "Helbrute");
    Unit& l = *b.gs.find_unit(b.legion);
    const int base = model_objective_control(l, l.models[0]).value;
    h.models[0].position = Position{l.models[2].position.x, l.models[2].position.y - in(4.0f), 0.0f};
    // Within 6" of the Helbrute, but not every Legionary wholly within 3" of it.
    EXPECT_EQ(oc(b.gs, b.legion), base);
    // Round the Helbrute, each Legionary's base 0.75" from its base.
    const float d = h.models[0].base.diameter_mm / 2.0f + l.models[0].base.diameter_mm / 2.0f + in(0.75f);
    const Position c = h.models[0].position;
    const std::vector<Position> ring{{c.x + d, c.y, 0.0f}, {c.x - d, c.y, 0.0f}, {c.x, c.y + d, 0.0f}, {c.x, c.y - d, 0.0f},
                                     {c.x + d * 0.7071f, c.y + d * 0.7071f, 0.0f}};
    ASSERT_EQ(l.models.size(), ring.size());
    for (std::size_t i = 0; i < ring.size(); ++i) l.models[i].position = ring[i];
    ASSERT_TRUE(std::all_of(l.models.begin(), l.models.end(), [&](const Model& m) {
        return wholly_within_of(pose_of(m), pose_of(h.models[0]), in(3.0f));
    }));
    EXPECT_EQ(oc(b.gs, b.legion), base + 1);
}

// Codex on PR 204: each model wholly within range of a model of one or more of the units, not the same one for all.
TEST(D233_Conditions, WhollyWithinNOfSeveralNearUnitsTogether) {
    Battle b = battle({A("d233_wholly", {"Helbrute"})}, 12.0f, {helbrute(), helbrute(55.0f)});
    std::vector<Unit*> h;
    for (Unit& u : b.gs.units) {
        if (u.side == Side::A && u.models.front().type_name == "Helbrute") h.push_back(&u);
    }
    ASSERT_EQ(h.size(), 2u);
    Unit& l = *b.gs.find_unit(b.legion);
    const int base = model_objective_control(l, l.models[0]).value;
    // Three Legionaries round the first Helbrute and two round the second, 10" east, each base 0.75" from its base.
    const float d = h[0]->models[0].base.diameter_mm / 2.0f + l.models[0].base.diameter_mm / 2.0f + in(0.75f);
    const Position c1 = l.models[2].position;
    const Position c2{c1.x + in(10.0f), c1.y, 0.0f};
    h[0]->models[0].position = c1;
    const std::vector<Position> ring{{c1.x - d, c1.y, 0.0f}, {c1.x, c1.y + d, 0.0f}, {c1.x, c1.y - d, 0.0f},
                                     {c2.x + d, c2.y, 0.0f}, {c2.x, c2.y + d, 0.0f}};
    ASSERT_EQ(l.models.size(), ring.size());
    for (std::size_t i = 0; i < ring.size(); ++i) l.models[i].position = ring[i];
    // The second Helbrute elsewhere: two Legionaries are wholly within 3" of neither.
    h[1]->models[0].position = Position{c2.x, c2.y - in(8.0f), 0.0f};
    EXPECT_EQ(oc(b.gs, b.legion), base);
    // The second Helbrute between its two: neither Helbrute alone has every Legionary wholly within 3", both together do.
    h[1]->models[0].position = c2;
    for (const Unit* v : h) {
        EXPECT_FALSE(std::all_of(l.models.begin(), l.models.end(), [&](const Model& m) {
            return wholly_within_of(pose_of(m), pose_of(v->models[0]), in(3.0f));
        }));
    }
    EXPECT_EQ(oc(b.gs, b.legion), base + 1);
}

TEST(D233_Conditions, TheTurnAndPhaseFlagsRoundTripAndAreOmittedWhenUnset) {
    Battle b = battle({});
    Unit& l = *b.gs.find_unit(b.legion);
    const Json plain = Json(l);
    EXPECT_FALSE(plain.at("turn_flags").contains("was_charged"));
    EXPECT_FALSE(plain.at("turn_flags").contains("disembarked_from"));
    l.turn_flags.was_charged = true;
    l.turn_flags.disembarked_from = b.gants;
    const Json j = Json(l);
    EXPECT_EQ(j.get<Unit>(), l);
    RuleShooting r{0, b.legion, b.legion, false, false, false, true, {l.models[0].id}, {"Bolt pistol"}};
    EXPECT_EQ(Json(r).get<RuleShooting>(), r);
    const RuleShooting plain_r{0, b.legion, b.gants, false, false, false, false, {}, {}};
    EXPECT_FALSE(Json(plain_r).contains("any_target"));
    EXPECT_EQ(Json(plain_r).get<RuleShooting>(), plain_r);
}

// ==== CN5: triggers ====

namespace {

// The unit of the triggered rule fired (begun or queued), if any.
std::optional<UnitId> fired(const GameState& gs) {
    if (!gs.rule_effects.empty()) return gs.rule_effects.front().unit;
    for (const QueuedRule& q : gs.flow.rule_queue) {
        if (!q.offer) return q.rule.unit;  // a window queued beside it offers nothing here
    }
    if (gs.flow.rule_running) return gs.flow.rule_running->rule.unit;
    return std::nullopt;
}

}  // namespace

TEST(D233_Triggers, AnEnemyUnitEndingANormalOrAdvanceMoveWithin8OfTheWholeUnit) {
    Battle b = battle({A("d233_tripwires")}, 7.0f);
    b.gs = at(b.gs, Stage::MoveUnits, Side::B);
    detail::Events events;
    detail::any_move_ended(b.gs, b.gants, events, MoveType::Charge);  // not one of its moves
    EXPECT_EQ(fired(b.gs), std::nullopt);
    detail::any_move_ended(b.gs, b.gants, events, MoveType::Normal);
    EXPECT_EQ(fired(b.gs), std::optional<UnitId>(b.legion));
}

TEST(D233_Triggers, NotBeyond8NorForAFriendlyUnit) {
    Battle b = battle({A("d233_tripwires")}, 12.0f);
    b.gs = at(b.gs, Stage::MoveUnits, Side::B);
    detail::Events events;
    detail::any_move_ended(b.gs, b.gants, events, MoveType::Normal);
    EXPECT_EQ(fired(b.gs), std::nullopt);
    detail::any_move_ended(b.gs, b.legion, events, MoveType::Normal);
    EXPECT_EQ(fired(b.gs), std::nullopt);
}

// ==== AT3, AT4: attack filters ====

TEST(D233_Attacks, AnAttackOfMoreAttacksWithinHalfRange) {
    for (const float gap : {14.0f, 10.0f}) {
        SCOPED_TRACE(gap);
        Battle b = battle({A("d233_fusillade", {})}, gap);
        b.gs = at(b.gs, Stage::Shoot, Side::A);
        const Unit& l = *b.gs.find_unit(b.legion);
        const Unit& t = *b.gs.find_unit(b.gants);
        const int before = batch_of(b.gs, l.models[1], "Boltgun", t).attack_dice;
        in_force(b.gs, "d233_fusillade", b.legion);
        EXPECT_EQ(batch_of(b.gs, b.gs.find_unit(b.legion)->models[1], "Boltgun", t).attack_dice, before + (gap < 12.0f ? 1 : 0));
    }
}

// Codex on PR 204: an A modifier's attack filter is read whole, its fixed D too.
TEST(D233_Attacks, AnAttackOfMoreAttacksOnlyWithAFixedDamageOf1) {
    Battle b = battle({A("d233_one_damage", {})});
    b.gs = at(b.gs, Stage::Shoot, Side::A);
    Unit& l = *b.gs.find_unit(b.legion);
    l.models[2].weapons[weapon_index(l.models[2], "Boltgun")].profiles[0].damage = DiceExpr::fixed(2);
    l.models[3].weapons[weapon_index(l.models[3], "Boltgun")].profiles[0].damage = DiceExpr{1, 3, 0};
    const Unit& t = *b.gs.find_unit(b.gants);
    std::vector<int> before;
    for (std::size_t i = 1; i <= 3; ++i) before.push_back(batch_of(b.gs, l.models[i], "Boltgun", t).attack_dice);
    in_force(b.gs, "d233_one_damage", b.legion);
    const Unit& after = *b.gs.find_unit(b.legion);
    EXPECT_EQ(batch_of(b.gs, after.models[1], "Boltgun", t).attack_dice, before[0] + 1);  // D1
    EXPECT_EQ(batch_of(b.gs, after.models[2], "Boltgun", t).attack_dice, before[1]);      // D2
    EXPECT_EQ(batch_of(b.gs, after.models[3], "Boltgun", t).attack_dice, before[2]);      // D3: a random D
}

// Codex on PR 204: a weapon ability granted to the attacks of a fixed D ("an attack with a Damage characteristic of 1")
// is read before any target, by the weapon abilities' query too (hazard rolls, Assault after advancing): not for D2 or
// a random D.
TEST(D233_Attacks, AWeaponAbilityGrantedToAttacksOfAFixedDamageOnly) {
    Battle b = battle({A("d233_hazard_grant")});
    Unit& l = *b.gs.find_unit(b.legion);
    l.models[2].weapons[weapon_index(l.models[2], "Boltgun")].profiles[0].damage = DiceExpr::fixed(2);
    l.models[3].weapons[weapon_index(l.models[3], "Boltgun")].profiles[0].damage = DiceExpr{1, 3, 0};
    const auto hazardous = [&](std::size_t i) {
        const Model& m = l.models[i];
        return weapon_abilities(b.gs, l, m, m.weapons[weapon_index(m, "Boltgun")].profiles[0]).has<ability::Hazardous>();
    };
    EXPECT_TRUE(hazardous(1));   // D1
    EXPECT_FALSE(hazardous(2));  // D2
    EXPECT_FALSE(hazardous(3));  // D3: a random D
}

// Codex on PR 204: the units hit by weapons of an ability are read from the profiles as their attacks hit, so a hit by a
// model that its own hazard roll destroyed once the unit had resolved its attacks (24.15, 06.03) still counts.
TEST(D233_Attacks, AUnitHitByAHazardousWeaponWhoseModelItsHazardRollDestroyed) {
    Battle b = battle({A("d233_hazard_hits")});
    Unit& l = *b.gs.find_unit(b.legion);
    Model& gunner = l.models[1];
    const std::size_t boltgun = weapon_index(gunner, "Boltgun");
    gunner.weapons[boltgun].profiles[0].abilities.push_back(ability::Hazardous{});
    gunner.wounds_remaining = 1;  // its hazard roll's mortal wound destroys it (06.02: a model that lost wounds first)
    const ModelId gunner_id = gunner.id;
    start_game_paced(b.gs);
    long_tail::drive(b.gs, [](const GameState& g) { return long_tail::deciding<decision::Shoot>(g, Side::A); });
    (void)apply_action_paced(b.gs, Side::A,
                             action::Shoot{b.legion, ShootingType::Normal, {ShotDeclaration{gunner_id, boltgun, 0, b.gants}}});
    // Every hit, wound and save roll a 6 (no damage), the hazard roll a 1.
    for (int i = 0; i < 400 && b.gs.pending && !long_tail::deciding<decision::Shoot>(b.gs, Side::A); ++i) {
        const auto* r = std::get_if<decision::RollDice>(&b.gs.pending->kind);
        if (r != nullptr && (r->roll == RollKind::Hit || r->roll == RollKind::Wound || r->roll == RollKind::Save ||
                             r->roll == RollKind::Hazard)) {
            ScriptedDice dice{std::vector<int>(static_cast<std::size_t>(roll_dice_info(b.gs)->dice),
                                               r->roll == RollKind::Hazard ? 1 : 6)};
            (void)apply_action_paced(b.gs, decider(b.gs), long_tail::neutral(b.gs), dice);
        } else {
            (void)apply_action_paced(b.gs, decider(b.gs), long_tail::neutral(b.gs));
        }
    }
    const Unit& after = *b.gs.find_unit(b.legion);
    ASSERT_TRUE(std::none_of(after.models.begin(), after.models.end(), [&](const Model& m) { return m.id == gunner_id; }));
    const auto it = std::find_if(b.gs.rule_effects.begin(), b.gs.rule_effects.end(),
                                 [](const ActiveRuleEffect& x) { return x.name == "hazarded"; });
    ASSERT_NE(it, b.gs.rule_effects.end());
    EXPECT_EQ(it->selected, std::vector<UnitId>{b.gants});
}

TEST(D233_Attacks, TheHitAbilitiesRoundTripAndAreOmittedWhenEmpty) {
    AttackFlow f;
    f.attacker = UnitId{1};
    EXPECT_FALSE(Json(f).contains("hit_abilities"));
    f.hit_abilities = {{}, {ability::Hazardous{}, ability::IndirectFire{}}};
    const Json j = f;
    EXPECT_EQ(j.at("hit_abilities").size(), 2u);
    EXPECT_EQ(j.get<AttackFlow>(), f);
}

// The Necrons' variant (forms_necrons.md): a stratagem's re-roll of the attacks within half range.
TEST(D233_Attacks, AStratagemsRerollOfTheAttacksWithinHalfRange) {
    for (const float gap : {14.0f, 10.0f}) {
        SCOPED_TRACE(gap);
        Battle b = battle({A("d233_conquering", {})}, gap);
        b.gs = at(b.gs, Stage::Shoot, Side::A);
        const Unit& t = *b.gs.find_unit(b.gants);
        EXPECT_TRUE(batch_of(b.gs, b.gs.find_unit(b.legion)->models[1], "Boltgun", t).profile.roll_rules.empty());
        in_force(b.gs, "d233_conquering", b.legion);
        EXPECT_EQ(batch_of(b.gs, b.gs.find_unit(b.legion)->models[1], "Boltgun", t).profile.roll_rules.size(),
                  gap < 12.0f ? 1u : 0u);
    }
}

TEST(D233_Attacks, ATargetAlwaysWithinHalfRange) {
    for (const bool with : {false, true}) {
        SCOPED_TRACE(with);
        std::vector<Rec> recs{A("d233_fusillade", {})};
        if (with) recs.push_back(A("d233_titan_killer"));
        Battle b = battle(recs, 14.0f);
        const Unit& l = *b.gs.find_unit(b.legion);
        const Unit& t = *b.gs.find_unit(b.gants);
        EXPECT_EQ(select_weapon_target(b.gs, l.models[1].id, weapon_index(l.models[1], "Boltgun"), 0, t.id)
                      .target_within_half_range,
                  with);
        const int before = batch_of(b.gs, l.models[1], "Boltgun", t).attack_dice;
        in_force(b.gs, "d233_fusillade", b.legion);
        EXPECT_EQ(batch_of(b.gs, b.gs.find_unit(b.legion)->models[1], "Boltgun", t).attack_dice, before + (with ? 1 : 0));
    }
    // Only at a target of its kind: the Termagants' own attacks at the Legionaries aren't (their unit has no such rule).
    Battle b = battle({B("d233_titan_killer", {"Termagants"})}, 14.0f, {}, {});
    const Unit& t = *b.gs.find_unit(b.gants);
    EXPECT_TRUE(select_weapon_target(b.gs, t.models[0].id, weapon_index(t.models[0], "Fleshborer"), 0, b.legion)
                    .target_within_half_range);  // the Legionaries are INFANTRY
    Battle h = battle({B("d233_titan_killer", {"Termagants"})}, 14.0f, {helbrute()});
    Unit& hb = unit_with(h.gs, Side::A, "Helbrute");
    hb.models[0].position = Position{h.gs.find_unit(h.gants)->models[0].position.x, in(10.0f), 0.0f};
    const Model& gant = h.gs.find_unit(h.gants)->models[0];
    EXPECT_FALSE(select_weapon_target(h.gs, gant.id, weapon_index(gant, "Fleshborer"), 0, hb.id).target_within_half_range);
}

TEST(D233_Attacks, AModifierAgainstAttacksAtATargetWithTheBenefitOfCover) {
    Battle b = battle({A("d233_urban_warfare")}, 12.0f);
    const Unit& l = *b.gs.find_unit(b.legion);
    const Unit& t = *b.gs.find_unit(b.gants);
    const int open = batch_of(b.gs, t.models[0], "Fleshborer", l, false).profile.hit_modifier;
    const int covered = batch_of(b.gs, t.models[0], "Fleshborer", l, true).profile.hit_modifier;
    EXPECT_EQ(covered, open - 1);
}

TEST(D233_Attacks, ASaveAgainstAttacksOfAFixedDamage) {
    Battle b = battle({A("d233_fleshmetal")});
    const Unit& l = *b.gs.find_unit(b.legion);
    SaveAgainst one;
    one.damage = 1;
    SaveAgainst two;
    two.damage = 2;
    const SaveAgainst random;  // a random D never matches
    const int base = model_save(l, l.models[0]).value;
    EXPECT_EQ(model_save(b.gs, l, l.models[0], one).value, base - 1);
    EXPECT_EQ(model_save(b.gs, l, l.models[0], two).value, base);
    EXPECT_EQ(model_save(b.gs, l, l.models[0], random).value, base);
}

TEST(D233_Attacks, TheAttacksOfModelsWhoseClosestTargetIsTheUnitWhateverTheyTarget) {
    // The Helbrute (side A) farther from the Termagants than the Legionaries: their attacks at it are modified too.
    Battle b = battle({A("d233_diversion")}, 10.0f, {helbrute()});
    Unit& h = unit_with(b.gs, Side::A, "Helbrute");
    const Unit& t = *b.gs.find_unit(b.gants);
    h.models[0].position = Position{t.models[4].position.x + in(3.0f), t.models[0].position.y - in(16.0f), 0.0f};
    const Unit& l = *b.gs.find_unit(b.legion);
    const int at_legion = batch_of(b.gs, t.models[0], "Fleshborer", l).profile.hit_modifier;
    const int at_helbrute = batch_of(b.gs, t.models[0], "Fleshborer", h).profile.hit_modifier;
    EXPECT_EQ(at_legion, -1);
    EXPECT_EQ(at_helbrute, -1);
    // Closer to the Helbrute: neither.
    h.models[0].position = Position{t.models[0].position.x, t.models[0].position.y - in(4.0f), 0.0f};
    EXPECT_EQ(batch_of(b.gs, t.models[0], "Fleshborer", l).profile.hit_modifier, 0);
}

TEST(D233_Attacks, CloseQuartersWithEveryRangedWeaponAndThePenaltyKeptForAnAbility) {
    Battle b = battle({A("d233_cannonade")});
    const Unit& l = *b.gs.find_unit(b.legion);
    const std::optional<RecordCloseQuarters> cq = record_close_quarters(b.gs, l, l.models[0]);
    ASSERT_TRUE(cq.has_value());
    EXPECT_TRUE(cq->every_ranged);
    WeaponProfile indirect;
    indirect.kind = WeaponKind::Ranged;
    indirect.abilities.push_back(ability::IndirectFire{});
    WeaponProfile direct;
    direct.kind = WeaponKind::Ranged;
    EXPECT_TRUE(record_close_quarters_penalty_kept(*cq, indirect));
    EXPECT_FALSE(record_close_quarters_penalty_kept(*cq, direct));
}

// ==== ST3: stratagems ====

TEST(D233_Stratagems, ATargetOfAMainUnitAndAFurtherUnitWithinAndVisible) {
    Battle b = battle({A("d233_coordinated", {})}, 12.0f, {helbrute()});
    b.gs = at(b.gs, Stage::Shoot, Side::A);
    Unit& r = unit_with(b.gs, Side::A, "Helbrute");
    const Unit& l = *b.gs.find_unit(b.legion);
    r.models[0].position = Position{l.models[2].position.x, l.models[2].position.y - in(4.0f), 0.0f};
    const StratagemMoment m = moment(WindowTiming::StartOfPhase);
    EXPECT_EQ(use_problem(b.gs, Side::A, "d233_coordinated", m, {b.legion, r.id}), "");
    EXPECT_TRUE(has(use_problem(b.gs, Side::A, "d233_coordinated", m, {b.legion}), "1 or more units of a part"));
    EXPECT_TRUE(has(use_problem(b.gs, Side::A, "d233_coordinated", m, {b.legion, b.legion}), "listed twice"));
    // Its sets: the Legionaries with the Rhino.
    const std::vector<std::vector<UnitId>> sets =
        faction_target_sets(b.gs, Side::A, stratagem_named(b.gs, Side::A, "d233_coordinated"), m);
    EXPECT_NE(std::find(sets.begin(), sets.end(), std::vector<UnitId>{b.legion, r.id}), sets.end());
    // Beyond 6": refused.
    r.models[0].position = Position{in(2.0f), in(2.0f), 0.0f};
    EXPECT_TRUE(has(use_problem(b.gs, Side::A, "d233_coordinated", m, {b.legion, r.id}), "is not within 6"));
}

TEST(D233_Stratagems, ABattleShockedUnitIsATargetWithTheRule) {
    for (const bool grim : {false, true}) {
        SCOPED_TRACE(grim);
        std::vector<Rec> recs{A("d233_plain", {})};
        if (grim) recs.push_back(A("d233_grim"));
        Battle b = battle(recs);
        b.gs = at(b.gs, Stage::Shoot, Side::A);
        b.gs.find_unit(b.legion)->battle_shocked = true;
        const std::string why = use_problem(b.gs, Side::A, "d233_plain", moment(WindowTiming::StartOfPhase), {b.legion});
        EXPECT_EQ(has(why, "01.07"), !grim) << why;
    }
}

TEST(D233_Stratagems, ItCanOnlyTargetThatEnemyUnitWhileItIsEligible) {
    Battle b = battle({A("d233_fusillade_only", {})}, 12.0f, {}, {termagants(50.0f)});
    b.gs = at(b.gs, Stage::Shoot, Side::A);
    Unit& other = b.gs.units.back();
    ASSERT_NE(other.id, b.gants);
    row_at(other, 40, 30, +1);
    const auto targets = [&] {
        std::vector<UnitId> out;
        for (const auto& [w, t] : shots(b.gs, b.legion)) {
            if (std::find(out.begin(), out.end(), t) == out.end()) out.push_back(t);
        }
        std::sort(out.begin(), out.end());
        return out;
    };
    ASSERT_EQ(targets().size(), 2u);
    in_force(b.gs, "d233_fusillade_only", b.legion, {b.gants}, "chosen");
    EXPECT_EQ(targets(), std::vector<UnitId>{b.gants});
    // The selection out of range: any target again.
    row_at(*b.gs.find_unit(b.gants), 2, 2);
    b.gs.find_unit(b.gants)->models.resize(1);
    b.gs.find_unit(b.gants)->models[0].position = Position{in(58.0f), in(2.0f), 0.0f};
    EXPECT_EQ(targets(), std::vector<UnitId>{other.id});
}

TEST(D233_Stratagems, ARulesShootingAtAnyTargetWithSomeModelsAndWeapons) {
    Battle b = battle({A("d233_servo_sentry")});
    b.gs = at(b.gs, Stage::Shoot, Side::A);
    const Unit& l = *b.gs.find_unit(b.legion);
    const ModelId champion = model_of(*b.gs.find_unit(b.legion), "Aspiring Champion").id;
    b.gs.flow.rule_shooter = RuleShooting{record_index(b.gs, "d233_servo_sentry"), b.legion, b.legion, false, false, false, true,
                                          {champion}, {"Bolt pistol"}};
    for (const ShotDeclaration& d : shot_options(b.gs, l, ShootingType::Normal)) {
        EXPECT_EQ(d.model, champion);
        EXPECT_EQ(l.models[0].weapons.at(d.weapon_index).name, "Bolt pistol");
    }
}

TEST(D233_Stratagems, OnlyTargetInTheFightPhase) {
    Battle b = battle({A("d233_engine_of_wrath", {})}, 1.0f);
    in_force(b.gs, "d233_engine_of_wrath", b.legion, {b.gants}, "wrath");
    const std::optional<OnlyTargets> only = record_only_targets(b.gs, *b.gs.find_unit(b.legion), WeaponKind::Melee);
    ASSERT_TRUE(only.has_value());
    EXPECT_EQ(only->units, std::vector<UnitId>{b.gants});
    EXPECT_FALSE(record_only_targets(b.gs, *b.gs.find_unit(b.legion), WeaponKind::Ranged).has_value());
}

// Codex on PR 204: with "if_eligible", whether the selected unit is an eligible target is read per melee profile: a
// Hunter profile that can't target it (app 04.01.03) targets the model's other engaged units.
TEST(D233_Stratagems, OnlyTargetWhileEligibleIsReadPerMeleeProfile) {
    Battle b = battle({A("d233_wrath_eligible", {})}, 1.0f, {}, {carnifex()});
    Unit& l = *b.gs.find_unit(b.legion);
    Unit& c = unit_with(b.gs, Side::B, "Carnifex");
    Model& hunter = l.models[1];
    const float reach = std::max(c.models[0].base.diameter_mm, c.models[0].base.length_mm) / 2.0f +
                        hunter.base.diameter_mm / 2.0f + in(0.5f);
    c.models[0].position = Position{hunter.position.x, hunter.position.y - reach, 0.0f};
    hunter.weapons[weapon_index(hunter, "Close combat weapon")].profiles[0].hunter = {"MONSTER"};
    in_force(b.gs, "d233_wrath_eligible", b.legion, {b.gants}, "wrath");
    const auto targets_of = [&](const Model& m) {
        std::vector<UnitId> out;
        for (const MeleeDeclaration& d : melee_options(b.gs, *b.gs.find_unit(b.legion))) {
            if (d.model == m.id) out.push_back(d.targets.at(0).unit);
        }
        return out;
    };
    const Unit& legion = *b.gs.find_unit(b.legion);
    // The Aspiring Champion is engaged with both and can only target the Termagants.
    EXPECT_EQ(targets_of(legion.models[0]), std::vector<UnitId>{b.gants});
    // The Hunter profile can't target the Termagants, so the block lets it target the Carnifex.
    EXPECT_EQ(targets_of(legion.models[1]), std::vector<UnitId>{c.id});
    const MeleeDeclaration champion{legion.models[0].id, weapon_index(legion.models[0], "Close combat weapon"), 0,
                                    {MeleeTarget{c.id, 1}}};
    const std::vector<std::string> problems = melee_problems(b.gs, legion, std::span(&champion, 1));
    EXPECT_TRUE(std::any_of(problems.begin(), problems.end(),
                            [](const std::string& p) { return p.starts_with("D-233"); }));
}

// Codex on PR 204: once the selected unit is destroyed, the remaining attacks get no new target the block forbids
// (04.03.03, D-093): the Carnifex the Aspiring Champion is also engaged with is no option under the strict form.
TEST(D233_Stratagems, OnlyTargetHoldsForTheNewTargetsOfAttacksWhoseUnitIsGone) {
    for (const bool with : {false, true}) {
        SCOPED_TRACE(with);
        Battle b = battle({A("d233_engine_of_wrath", {})}, 1.0f, {}, {carnifex()});
        Unit& l = *b.gs.find_unit(b.legion);
        Unit& c = unit_with(b.gs, Side::B, "Carnifex");
        const Model& champion = l.models[0];
        const float reach = std::max(c.models[0].base.diameter_mm, c.models[0].base.length_mm) / 2.0f +
                            champion.base.diameter_mm / 2.0f + in(0.5f);
        c.models[0].position = Position{champion.position.x, champion.position.y - reach, 0.0f};
        if (with) in_force(b.gs, "d233_engine_of_wrath", b.legion, {b.gants}, "wrath");
        AttackFlow f;
        f.attacker = b.legion;
        f.context.type = AttackType::Fighting;
        WeaponSelection s;
        s.attacker = champion.id;
        s.weapon_index = weapon_index(champion, "Close combat weapon");
        s.target = b.gants;
        f.selections = {s};
        AttackBatch batch;
        batch.target = b.gants;
        batch.selections = {0};
        f.batches = {batch};
        f.batch_done = {false};
        b.gs.flow.attack = f;
        b.gs.find_unit(b.gants)->models.clear();  // destroyed by an earlier batch
        const std::vector<RetargetChoice> choices = retarget_choices(b.gs);
        ASSERT_EQ(choices.size(), 1u);
        EXPECT_EQ(choices[0].options, with ? std::vector<UnitId>{} : std::vector<UnitId>{c.id});
    }
}

// ==== MD1: OC instead of 0 ====

TEST(D233_Battleshock, ABattleShockedUnitsOCIsModifiedInsteadOfZero) {
    for (const bool with : {false, true}) {
        SCOPED_TRACE(with);
        Battle b = battle(with ? std::vector<Rec>{A("d233_death_mask")} : std::vector<Rec>{});
        Unit& l = *b.gs.find_unit(b.legion);
        const int base = model_objective_control(l, l.models[0]).value;
        EXPECT_EQ(oc(b.gs, b.legion), base);  // not battle-shocked: the "instead of" modifier doesn't apply
        l.battle_shocked = true;
        EXPECT_EQ(oc(b.gs, b.legion), with ? base - 1 : 0);
    }
}

// ==== GR1: a rule granted by another rule ====

TEST(D233_Grants, ADetachmentRuleGrantsAnotherRulesRecordToItsUnits) {
    Battle b = battle({A("d233_designated", {}), A("d233_flares", {})}, 12.0f, {helbrute()});
    const Unit& r = unit_with(b.gs, Side::A, "Helbrute");
    const Unit& l = *b.gs.find_unit(b.legion);
    EXPECT_EQ(oc(b.gs, b.legion), model_objective_control(l, l.models[0]).value + 2);  // INFANTRY
    EXPECT_EQ(oc(b.gs, r.id), model_objective_control(r, r.models[0]).value);         // not
    std::vector<RuleRecord> records{test_record("d233_designated"), test_record("d233_flares")};
    EXPECT_EQ(granted_rule_index(records, "Flares"), std::optional<std::size_t>(1));
    EXPECT_EQ(granted_rule_index(records, "Nothing"), std::nullopt);
}

TEST(D233_Grants, AGrantedRuleTheGameDoesntCarryIsAnError) {
    EXPECT_THROW((void)battle({A("d233_designated", {})}), DataError);
}

// ==== MU1: a muster selection of any number or exactly N ====

TEST(D233_Muster, AnySelectionHasNoCapAndAnExactOneNeedsItsNumber) {
    ArmyList list = csm_strike_force();
    std::vector<Datasheet> keep;
    keep.reserve(list.units.size());
    for (const ArmyUnit& u : list.units) keep.push_back(army_resolver()(u.unit_file));
    std::vector<const Datasheet*> sheets;
    for (const Datasheet& d : keep) sheets.push_back(&d);
    const RuleRecord dogs = test_record("d233_war_dogs");
    const std::vector<const RecordMuster*> muster{&*dogs.muster};
    std::vector<std::size_t> infantry;
    for (std::size_t i = 0; i < keep.size(); ++i) {
        if (muster_filter_matches(dogs.muster->select[0].units, keep[i])) infantry.push_back(i);
    }
    ASSERT_GE(infantry.size(), 3u);
    const auto problems = [&] { return selection_problems(list, muster, sheets); };
    ASSERT_EQ(problems().size(), 1u);  // none selected: not exactly 2
    EXPECT_TRUE(has(problems().front().reason, "selects exactly 2 units")) << problems().front().reason;
    list.units[infantry[0]].selected = {"War Dogs"};
    list.units[infantry[1]].selected = {"War Dogs"};
    EXPECT_TRUE(problems().empty());
    list.units[infantry[2]].selected = {"War Dogs"};
    EXPECT_EQ(problems().size(), 1u);
    // "any": no cap.
    const RuleRecord hammer = test_record("d233_steel_hammer");
    const std::vector<const RecordMuster*> any{&*hammer.muster};
    ArmyList all = csm_strike_force();
    for (std::size_t i = 0; i < keep.size(); ++i) {
        if (muster_filter_matches(hammer.muster->select[0].units, keep[i])) all.units[i].selected = {"Steel Hammer"};
    }
    EXPECT_TRUE(selection_problems(all, any, sheets).empty());
}

