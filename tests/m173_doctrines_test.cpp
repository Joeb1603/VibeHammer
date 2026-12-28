// M173 (D-180): Combat Doctrines and the army's selections (D-178's CD1-CD4 and AS1-AS4). A Combat Doctrine is a record
// effect of its own ({"doctrine": name, "do": [...]}) whose blocks hold for a unit while the doctrine is active for it;
// a "doctrine" step makes doctrines active (selected by its player, every option, or copied from another rule's use)
// for the effect's lifetime, one per unit unless "in_addition"; "select" counts once against each doctrine's once per
// battle, and "doctrine_extra" gives extra selections; "doctrine_active" and "doctrine_never" make one always or never
// active for a unit; a filter's "doctrine" is "if the X doctrine is active for your unit" and "army_includes" is "if
// your army includes a X unit". The muster parts "cannot_include" (the chapters' restriction) and "allies" (Deathwatch
// Allies) are checked by army_problems, the builder, random rosters and the importer; a datasheet ability's selection
// may grant core abilities while its unit leads ("leads"). Test-only records: tests/data/rules/d180_*.json; the muster
// tests add records to a copy of the Chaos Space Marines faction (no shipped record has these forms until M175).

#include <gtest/gtest.h>

#include <algorithm>
#include <fstream>
#include <iterator>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/data/army_list.hpp"
#include "core/data/load_error.hpp"
#include "core/data/muster.hpp"
#include "core/data/random_roster.hpp"
#include "core/data/roster_export.hpp"
#include "core/data/roster_import.hpp"
#include "core/data/rule_records.hpp"
#include "core/dice/dice.hpp"
#include "core/engine/engine.hpp"
#include "core/rules/characteristics.hpp"
#include "core/rules/record_effects.hpp"
#include "core/rules/record_stratagems.hpp"
#include "core/rules/weapon_abilities.hpp"
#include "core/serialization/json.hpp"
#include "core/state/game_state.hpp"
#include "core/state/queries.hpp"
#include "core/state/rule_record.hpp"
#include "core/state/rule_uses.hpp"
#include "core/state/stratagems.hpp"
#include "core/state/triggered_rules.hpp"
#include "support/army_fixtures.hpp"
#include "support/army_rules_helpers.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::test;
using Json = nlohmann::json;

namespace {

const std::vector<std::string> kRecords{"d180_doctrines", "d180_acumen",    "d180_commander", "d180_mastery",
                                        "d180_discipline", "d180_calgar",   "d180_fury",      "d180_tactician",
                                        "d180_wrath",     "d180_author",    "d180_adaptive"};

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
Json termagants(float x = 20.0f) {
    return unit_json("tyranids/termagants.json", {{"Termagants", 10, {"Fleshborer", "Chitinous claws and teeth"}}}, x);
}

struct Rec {
    std::string name;
    std::vector<std::string> units;
};
Rec army(const std::string& name) { return Rec{name, {}}; }
Rec on(const std::string& name, const std::string& datasheet) { return Rec{name, {datasheet}}; }

// Legionaries and a Chaos Lord (side A) and Termagants (side B) with army rules on, none of the stock lists' records
// and the test records named, all side A's (as M161's tests).
Json scenario_with(const std::vector<Rec>& records, bool lord = true) {
    std::vector<Json> a{legionaries()};
    if (lord) a.push_back(chaos_lord());
    Json scenario = small_battle(a, {termagants()});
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
    for (const Rec& r : records) add_test_record(scenario, Side::A, r.name, r.units);
    return scenario;
}

struct Battle {
    GameState gs;
    UnitId legion;
    std::optional<UnitId> lord;
    UnitId gants;
};
Battle battle_of(const Json& scenario, bool lord = true) {
    Battle out{build(scenario), {}, std::nullopt, {}};
    Unit& t = unit_with(out.gs, Side::B, "Termagants");
    Unit& l = unit_with(out.gs, Side::A, "Aspiring Champion");
    row_at(t, 20, 30, +1);
    row_below(l, t.models.front(), 12.0f);
    out.legion = l.id;
    out.gants = t.id;
    if (lord) out.lord = unit_with(out.gs, Side::A, "Chaos Lord").id;
    return out;
}
Battle battle(const std::vector<Rec>& records, bool lord = true) {
    return battle_of(scenario_with(records, lord), lord);
}

std::uint32_t record_index(const GameState& gs, const std::string& name) {
    for (std::uint32_t i = 0; i < gs.army_rules->records.size(); ++i) {
        if (record_name(gs, i) == name) return i;
    }
    throw std::logic_error("no record " + name);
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

template <typename Stop>
void drive(GameState& gs, Stop stop, int guard = 1200) {
    for (int i = 0; i < guard && gs.pending && !stop(gs); ++i) apply_action_paced(gs, decider(gs), neutral(gs));
    ASSERT_TRUE(stop(gs)) << (gs.pending ? describe(gs, *gs.pending) : std::string("no decision"));
}

template <typename D>
bool deciding(const GameState& gs, Side side) {
    return gs.pending && std::holds_alternative<D>(gs.pending->kind) && gs.pending->side == side;
}

bool window_at(const GameState& gs, WindowTiming timing, Side side) {
    return window_pending(gs) && window_info(gs)->timing == timing && gs.pending->side == side;
}

// Side A's window at the start of its Command phase (`round`), and the one for its Command phase's rules (08.04).
bool command_start(const GameState& gs, int round) {
    return gs.flow.battle_round == round && window_at(gs, WindowTiming::StartOfPhase, Side::A) &&
           phase_of(gs.flow.stage) == Phase::Command;
}
bool command_rules(const GameState& gs, int round) {
    return gs.flow.battle_round == round && window_at(gs, WindowTiming::CommandAbilities, Side::A);
}

std::vector<GameEvent> paced(GameState& gs, const GameAction& a) {
    ScriptedDice none{std::vector<int>{}};
    auto events = apply_action_paced(gs, gs.pending->side, a, none);
    EXPECT_EQ(none.remaining(), 0u);
    return events;
}

std::string refusal(const GameState& gs, Side side, const GameAction& a) {
    const ValidationResult v = validate_action(gs, side, a);
    return v.ok() ? std::string() : v.reasons.front();
}

bool has(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

// The window's use of `record`'s rule (its first offer).
std::optional<action::UseRule> offered(const GameState& gs, const std::string& record) {
    const std::uint32_t r = record_index(gs, record);
    for (const GameAction& a : legal_actions(gs, decider(gs))) {
        if (const auto* u = std::get_if<action::UseRule>(&a); u != nullptr && u->record == r) return *u;
    }
    return std::nullopt;
}

std::vector<std::uint32_t> options_offered(const GameState& gs) {
    std::vector<std::uint32_t> out;
    for (const GameAction& a : legal_actions(gs, decider(gs))) {
        if (const auto* c = std::get_if<action::ChooseRuleOption>(&a)) out.push_back(c->option);
    }
    return out;
}

std::vector<std::string> doctrines_made(const std::vector<GameEvent>& events, UnitId unit) {
    std::vector<std::string> out;
    for (const event::DoctrineActive& e : events_of<event::DoctrineActive>(events)) {
        if (e.unit == unit) out.push_back(e.doctrine);
    }
    return out;
}

const Unit& unit_of(const GameState& gs, UnitId id) { return *find_unit_anywhere(gs, id); }

bool assault_boltgun(const GameState& gs, UnitId legion) {
    const Unit& u = unit_of(gs, legion);
    const Model& m = u.models.at(1);
    return weapon_abilities(gs, u, m, weapon_of(m, "Boltgun")).has<ability::Assault>();
}
int oc(const GameState& gs, UnitId id) {
    const Unit& u = unit_of(gs, id);
    return model_objective_control(gs, u, u.models.front()).value;
}
int toughness(const GameState& gs, UnitId id) {
    const Unit& u = unit_of(gs, id);
    return model_toughness(gs, u, u.models.front()).value;
}

// The army rule used at the start of side A's Command phase of `round`, with `option` chosen (0 assault, 1 devastator,
// 2 tactical): the events.
std::vector<GameEvent> army_selects(GameState& gs, int round, std::uint32_t option) {
    drive(gs, [round](const GameState& g) { return command_start(g, round); });
    const std::optional<action::UseRule> use = offered(gs, "d180_doctrines");
    EXPECT_TRUE(use.has_value());
    if (!use) return {};
    auto events = paced(gs, *use);
    EXPECT_TRUE(deciding<decision::ChooseRuleOption>(gs, Side::A)) << describe(gs, *gs.pending);
    auto more = paced(gs, action::ChooseRuleOption{option});
    events.insert(events.end(), more.begin(), more.end());
    return events;
}

Stratagem stratagem_named(const GameState& gs, Side side, const std::string& name) {
    for (const Stratagem s : faction_stratagems(gs, side)) {
        if (stratagem_label(gs, s) == name) return s;
    }
    throw std::logic_error("no stratagem " + name);
}

RuleUse selection_of(const GameState& gs, const std::string& doctrine) {
    const std::optional<DoctrineRef> d = find_doctrine(*gs.army_rules, Side::A, doctrine);
    EXPECT_TRUE(d.has_value());
    return RuleUse{d ? d->record : 0, d ? d->effect : 0, Side::A, std::nullopt, RuleLimit::OncePerBattle};
}

std::string record_refusal(const Json& record) {
    try {
        (void)parse_rule_record(record, "test");
    } catch (const DataError& e) {
        return e.what();
    }
    return "accepted";
}

Json detachment_record(Json effects) {
    return Json{{"kind", "vibehammer-army-rule"},
                {"source", {{"kind", "detachment_rule"}, {"id", "d180-test-0099"}, {"hash", "fnv1a64:d180000000000099"}}},
                {"effects", std::move(effects)}};
}

const Json kCommandStart = {{"on", "start_of_phase"}, {"phase", "command"}, {"player", "self"}};

}  // namespace

// ==== D180_Records: the forms, read strictly ====

TEST(D180_Records, EveryTestRecordReadsAndNamesDoctrines) {
    for (const std::string& name : kRecords) {
        SCOPED_TRACE(name);
        const RuleRecord r = test_record(name);
        EXPECT_TRUE(r.doctrines);
        EXPECT_EQ(Json(r), r.json);
    }
    const RuleRecord d = test_record("d180_doctrines");
    ASSERT_EQ(d.effects.size(), 4u);
    EXPECT_EQ(d.effects[0].doctrine, "assault");
    EXPECT_EQ(d.effects[1].doctrine, "devastator");
    EXPECT_EQ(d.effects[2].doctrine, "tactical");
    const auto& step = std::get<RecordDoctrineStep>(d.effects[3].steps.at(0));
    EXPECT_TRUE(step.select);
    EXPECT_EQ(step.units, RecordUnits::Filter);
    EXPECT_EQ(std::get<RecordDoctrine>(test_record("d180_discipline").effects[0].blocks.at(0)).extra.size(), 3u);
    EXPECT_TRUE(std::get<RecordDoctrine>(test_record("d180_discipline").effects[0].blocks.at(0)).one_of);
    EXPECT_EQ(test_record("d180_wrath").effects[0].while_unit->doctrine, "assault");
    // A record without doctrines doesn't read them: the off path.
    EXPECT_FALSE(test_record("d167_heroic").doctrines);
}

TEST(D180_Records, MalformedDoctrineFormsAreRefusedWithTheirReason) {
    const Json assault_grant = {{"grant", {{"weapon_ability", "Assault"}, {"weapons", {{"type", "ranged"}}}}}};
    const Json oc = {{"modify", {{"value", "OC"}, {"add", 1}}}};
    const std::vector<std::pair<Json, std::string>> cases{
        {Json::array({{{"doctrine", "Assault"}, {"do", {assault_grant}}}}), "D-180: a doctrine's name is a lower-case word"},
        {Json::array({{{"doctrine", "assault"}, {"do", {{{"doctrine", Json::object()}}}}}}),
         "D-150: 'doctrine' is a step of a triggered effect"},
        {Json::array({{{"doctrine", "assault"}, {"do", {{{"doctrine_active", {"tactical"}}}}}}}),
         "D-180: a doctrine's effect is blocks"},
        {Json::array({{{"doctrine", "assault"}, {"do", {{{"grant", {{"keyword", "FLY"}}}}}}}}),
         "a doctrine grants no core ability or keyword"},
        // W is added when the game is built (Codex's review of PR 131).
        {Json::array({{{"doctrine", "assault"}, {"do", {{{"modify", {{"value", "W"}, {"add", 1}}}}}}}}),
         "D-180 (own decision): a doctrine adds no W"},
        {Json::array({{{"doctrine", "assault"}, {"do", {{{"no_cover", Json::object()}}}}}}),
         "a doctrine's blocks are \"modify\""},
        {Json::array({{{"doctrine", "assault"}, {"who", "unit"}, {"do", {assault_grant}}}}), "who"},
        {Json::array({{{"when", kCommandStart}, {"who", "unit"}, {"do", {{{"doctrine", {{"copy", true}}}}}}}}),
         "D-180: \"copy\" is a rule_used rule's"},
        {Json::array({{{"when", kCommandStart}, {"who", "army"}, {"do", {{{"doctrine", Json::object()}}}}}}),
         "D-180: an army's doctrine step names its units"},
        {Json::array({{{"when", kCommandStart},
                       {"who", "unit"},
                       {"do", {{{"doctrine", Json::object()}}, {{"doctrine", Json::object()}}}}}}),
         "an effect has one doctrine step"},
        {Json::array({{{"when", kCommandStart}, {"who", "unit"}, {"do", {{{"doctrine", {{"all", true}, {"select", true}}}}}}}}),
         "D-180: \"all\" makes every option active"},
        {Json::array({{{"when", kCommandStart},
                       {"who", "unit"},
                       {"do", {{{"doctrine", {{"copy", true}, {"doctrines", {"assault"}}}}}}}}}),
         "D-180: \"copy\" makes the triggering rule's doctrines active"},
        {Json::array({{{"when", kCommandStart},
                       {"who", "unit"},
                       {"do", {{{"doctrine", {{"in_addition", false}}}}}}}}),
         "D-180: \"in_addition\" is true or omitted"},
        {Json::array({{{"when", kCommandStart}, {"who", "unit"}, {"do", {{{"doctrine_extra", {{"doctrines", {"assault"}}}}}}}}}),
         "D-180: \"doctrine_extra\" is a passive effect's"},
        {Json::array({{{"who", "unit"},
                       {"while", {{"battle_shocked", true}}},
                       {"do", {{{"doctrine_extra", {{"doctrines", {"assault"}}}}}}}}}),
         "D-180: \"doctrine_extra\" is a passive effect's"},
        {Json::array({{{"who", "unit"}, {"do", {{{"doctrine_extra", {{"doctrines", {"assault"}}, {"one_of", true}}}}}}}}),
         "D-180: \"one_of\" goes with two or more doctrines"},
        {Json::array({{{"who", "unit"}, {"do", {{{"doctrine_active", {"assault", "assault"}}}}}}}), "is listed twice"},
        {Json::array({{{"who", "unit"}, {"do", {{{"doctrine_never", Json::array()}}}}}}),
         "D-180: a list of doctrines names one or more"},
        {Json::array({{{"who", "unit"}, {"while", {{"doctrine", "assault"}}}, {"do", {{{"doctrine_never", {"tactical"}}}}}}}),
         "an effect with a doctrine block reads no doctrine"},
        // Nested at any depth (Codex's review of PR 131).
        {Json::array({{{"who", "unit"},
                       {"while", {{"none_of", {{{"none_of", {{{"doctrine", "assault"}}}}}}}}},
                       {"do", {{{"doctrine_never", {"tactical"}}}}}}}),
         "an effect with a doctrine block reads no doctrine"},
        {Json::array({{{"who", "this_model"}, {"do", {{{"doctrine_active", {"tactical"}}}}}}}),
         "a doctrine block's effect is a unit's"},
        {Json::array({{{"who", "unit"}, {"while", {{"doctrine", "Assault"}}}, {"do", {oc}}}}),
         "D-180: \"doctrine\" names a doctrine"},
        {Json::array({{{"who", "unit"},
                       {"while", {{"army_includes", {{"side", "friendly"}, {"keywords", {"CHAOS LORD"}}}}}},
                       {"do", {oc}}}}),
         "D-180: \"army_includes\" is a filter of keywords and datasheet names"},
        {Json::array({{{"who", "unit"}, {"while", {{"army_includes", {{"battle_shocked", true}}}}}, {"do", {oc}}}}),
         "D-180: \"army_includes\" is a filter of keywords and datasheet names"},
    };
    for (const auto& [effects, reason] : cases) {
        SCOPED_TRACE(effects.dump());
        const std::string got = record_refusal(detachment_record(effects));
        EXPECT_TRUE(has(got, reason)) << got;
    }
    // Each well-formed counterpart is read.
    EXPECT_EQ(record_refusal(detachment_record(Json::array(
                  {{{"who", "unit"}, {"while", {{"army_includes", {{"keywords", {"CHAOS LORD"}}}}}}, {"do", {oc}}}}))),
              "accepted");
    EXPECT_EQ(record_refusal(detachment_record(Json::array({{{"doctrine", "assault"}, {"do", {assault_grant}}}}))),
              "accepted");
}

TEST(D180_Records, MalformedMusterPartsAreRefusedWithTheirReason) {
    const auto with_muster = [](const std::string& kind, Json muster) {
        Json j = {{"kind", "vibehammer-army-rule"}, {"muster", std::move(muster)}};
        if (kind == "detachment_rule") {
            j["source"] = {{"kind", kind}, {"id", "d180-test-0098"}, {"hash", "fnv1a64:d180000000000098"}};
        } else {
            j["source"] = {{"kind", kind},
                           {"datasheet", "d180-test-0097"},
                           {"name", "Rites"},
                           {"hash", "fnv1a64:d180000000000097"}};
        }
        return j;
    };
    const Json havocs = {{"keywords", {"HAVOCS"}}};
    const Json lords = {{"keywords", {"CHAOS LORD"}}};
    const std::vector<std::pair<Json, std::string>> cases{
        {with_muster("detachment_rule", {{"name", "R"}, {"cannot_include", Json::array()}}),
         "D-180: \"cannot_include\" lists filters of units"},
        {with_muster("detachment_rule", {{"name", "R"}, {"allies", {{"points", 500}}}}), "D-180: \"allies\" names its units"},
        {with_muster("detachment_rule", {{"name", "R"}, {"allies", {{"units", havocs}, {"points", 0}}}}),
         "D-180: an allies' points cap is at least 1"},
        {with_muster("detachment_rule", {{"name", "R"}, {"allies", {{"units", havocs}, {"not_warlord", false}}}}),
         "D-180: \"not_warlord\" is true or omitted"},
        {with_muster("detachment_rule", {{"name", "R"}, {"allies", {{"units", havocs}, {"enhancements", Json::object()}}}}),
         "D-180: \"enhancements\" names the units"},
        {with_muster("datasheet_ability", {{"name", "Rites"}, {"cannot_include", {havocs}}}), "cannot_include"},
        {with_muster("datasheet_ability", {{"name", "Rites"}}), "D-180: a datasheet ability's \"muster\" is a selection"},
        {with_muster("datasheet_ability",
                     {{"name", "Rites"},
                      {"select",
                       {{{"units", lords}, {"up_to", 1}, {"keywords", {"X"}}, {"abilities", {"Deep Strike"}}, {"leads", true}}}}}),
         "D-180: a selection that \"leads\" gains core abilities alone"},
        {with_muster("datasheet_ability",
                     {{"name", "Rites"}, {"select", {{{"units", lords}, {"up_to", 1}, {"abilities", {"Deep Strike"}}, {"leads", 1}}}}}),
         "D-180: \"leads\" is true or omitted"},
        {with_muster("datasheet_ability",
                     {{"name", "Rites"},
                      {"select",
                       {{{"units", lords}, {"up_to", 1}, {"abilities", {"Feel No Pain 5+"}}, {"leads", true}}}}}),
         "D-180: a selection that \"leads\" gains set-up abilities alone (Deep Strike, Infiltrators, Scouts X\"), not "
         "'Feel No Pain 5+'"},
    };
    for (const auto& [record, reason] : cases) {
        SCOPED_TRACE(record.dump());
        const std::string got = record_refusal(record);
        EXPECT_TRUE(has(got, reason)) << got;
    }
    EXPECT_EQ(record_refusal(with_muster("detachment_rule",
                                         {{"name", "R"},
                                          {"cannot_include", {havocs}},
                                          {"allies", {{"units", lords}, {"points", 500}, {"not_warlord", true},
                                                      {"enhancements", {{"units", lords}}}}}})),
              "accepted");
    EXPECT_EQ(record_refusal(with_muster("datasheet_ability",
                                         {{"name", "Rites"},
                                          {"select", {{{"units", lords}, {"up_to", 1}, {"abilities", {"Deep Strike"}}, {"leads", true}}}}})),
              "accepted");
}

// ==== D180_Doctrines: CD1-CD4 in play ====

TEST(D180_Doctrines, TheArmyRuleMakesTheSelectedDoctrineActiveForItsUnitsUntilTheNextCommandPhase) {
    Battle b = battle({army("d180_doctrines")});
    start_game_paced(b.gs);
    const int base_oc = oc(b.gs, b.legion);
    EXPECT_FALSE(assault_boltgun(b.gs, b.legion));
    drive(b.gs, [](const GameState& g) { return command_start(g, 1); });
    ASSERT_TRUE(offered(b.gs, "d180_doctrines").has_value());
    paced(b.gs, *offered(b.gs, "d180_doctrines"));
    ASSERT_TRUE(deciding<decision::ChooseRuleOption>(b.gs, Side::A)) << describe(b.gs, *b.gs.pending);
    EXPECT_EQ(std::get<decision::ChooseRuleOption>(b.gs.pending->kind).options, 3u);
    EXPECT_EQ(options_offered(b.gs), (std::vector<std::uint32_t>{0, 1, 2}));
    const auto events = paced(b.gs, action::ChooseRuleOption{0});
    // Every HERETIC ASTARTES unit of the army: the Legionaries and the Chaos Lord; not the Termagants.
    EXPECT_EQ(doctrines_made(events, b.legion), std::vector<std::string>{"assault"});
    EXPECT_EQ(doctrines_made(events, *b.lord), std::vector<std::string>{"assault"});
    EXPECT_TRUE(doctrines_made(events, b.gants).empty());
    EXPECT_TRUE(doctrine_active(b.gs, unit_of(b.gs, b.legion), "assault"));
    EXPECT_FALSE(doctrine_active(b.gs, unit_of(b.gs, b.legion), "tactical"));
    EXPECT_TRUE(assault_boltgun(b.gs, b.legion));  // its blocks hold while it is active
    EXPECT_EQ(oc(b.gs, b.legion), base_oc);
    EXPECT_EQ(doctrine_selections(b.gs, Side::A, "assault"), 1);
    EXPECT_FALSE(doctrine_selectable(b.gs, Side::A, "assault"));
    EXPECT_TRUE(doctrine_selectable(b.gs, Side::A, "devastator"));
    // Still active in the opponent's turn.
    drive(b.gs, [](const GameState& g) { return deciding<decision::MoveUnits>(g, Side::B); });
    EXPECT_TRUE(doctrine_active(b.gs, unit_of(b.gs, b.legion), "assault"));
    // Until the start of side A's next Command phase: then the Assault doctrine can't be selected again (CD2).
    drive(b.gs, [](const GameState& g) { return command_start(g, 2); });
    EXPECT_FALSE(doctrine_active(b.gs, unit_of(b.gs, b.legion), "assault"));
    EXPECT_FALSE(assault_boltgun(b.gs, b.legion));
    paced(b.gs, *offered(b.gs, "d180_doctrines"));
    ASSERT_TRUE(deciding<decision::ChooseRuleOption>(b.gs, Side::A)) << describe(b.gs, *b.gs.pending);
    EXPECT_EQ(options_offered(b.gs), (std::vector<std::uint32_t>{1, 2}));
    EXPECT_TRUE(has(refusal(b.gs, Side::A, action::ChooseRuleOption{0}), "D-180: d180_doctrines can't select the assault doctrine"))
        << refusal(b.gs, Side::A, action::ChooseRuleOption{0});
    paced(b.gs, action::ChooseRuleOption{2});
    EXPECT_EQ(active_doctrines(b.gs, unit_of(b.gs, b.legion)), std::vector<std::string>{"tactical"});
    EXPECT_EQ(oc(b.gs, b.legion), base_oc + 1);
    // The state with its doctrines saves and loads.
    EXPECT_EQ(Json(b.gs).get<GameState>(), b.gs);
}

TEST(D180_Doctrines, WithOneDoctrineLeftItIsMadeActiveWithoutAChoice) {
    Battle b = battle({army("d180_doctrines")});
    start_game_paced(b.gs);
    drive(b.gs, [](const GameState& g) { return command_start(g, 1); });
    b.gs.rule_uses.push_back(selection_of(b.gs, "assault"));
    b.gs.rule_uses.push_back(selection_of(b.gs, "devastator"));
    const auto events = paced(b.gs, *offered(b.gs, "d180_doctrines"));
    EXPECT_FALSE(deciding<decision::ChooseRuleOption>(b.gs, Side::A));
    EXPECT_EQ(doctrines_made(events, b.legion), std::vector<std::string>{"tactical"});
    // With none left the rule makes none active.
    drive(b.gs, [](const GameState& g) { return command_start(g, 2); });
    if (const std::optional<action::UseRule> use = offered(b.gs, "d180_doctrines")) {
        EXPECT_TRUE(events_of<event::DoctrineActive>(paced(b.gs, *use)).empty());
        EXPECT_FALSE(deciding<decision::ChooseRuleOption>(b.gs, Side::A));
    }
    EXPECT_TRUE(active_doctrines(b.gs, unit_of(b.gs, b.legion)).empty());
}

TEST(D180_Doctrines, AUnitSelectsOneForItselfUncountedAndItReplacesTheOneActive) {
    Battle b = battle({army("d180_doctrines"), on("d180_acumen", "Chaos Lord")});
    start_game_paced(b.gs);
    army_selects(b.gs, 1, 0);  // assault, for both units
    drive(b.gs, [](const GameState& g) { return command_rules(g, 1); });
    const std::optional<action::UseRule> acumen = offered(b.gs, "d180_acumen");
    ASSERT_TRUE(acumen.has_value());
    EXPECT_EQ(acumen->unit, b.lord);
    paced(b.gs, *acumen);
    ASSERT_TRUE(deciding<decision::ChooseRuleOption>(b.gs, Side::A)) << describe(b.gs, *b.gs.pending);
    // Not "select": the assault doctrine, already selected this battle, can be its choice.
    EXPECT_EQ(options_offered(b.gs), (std::vector<std::uint32_t>{0, 1, 2}));
    const auto events = paced(b.gs, action::ChooseRuleOption{1});
    EXPECT_EQ(doctrines_made(events, *b.lord), std::vector<std::string>{"devastator"});
    EXPECT_TRUE(doctrines_made(events, b.legion).empty());
    EXPECT_EQ(active_doctrines(b.gs, unit_of(b.gs, *b.lord)), std::vector<std::string>{"devastator"});  // one per unit
    EXPECT_EQ(active_doctrines(b.gs, unit_of(b.gs, b.legion)), std::vector<std::string>{"assault"});
    EXPECT_EQ(doctrine_selections(b.gs, Side::A, "devastator"), 0);
    EXPECT_TRUE(doctrine_selectable(b.gs, Side::A, "devastator"));
}

TEST(D180_Doctrines, ARuleUsedByAnotherFriendlyUnitIsCopied) {
    Battle b = battle({army("d180_doctrines"), on("d180_acumen", "Chaos Lord"), on("d180_commander", "Legionaries")});
    start_game_paced(b.gs);
    drive(b.gs, [](const GameState& g) { return command_rules(g, 1); });
    paced(b.gs, *offered(b.gs, "d180_acumen"));
    paced(b.gs, action::ChooseRuleOption{2});  // tactical, for the Chaos Lord
    // The Legionaries' rule, when a friendly CHAOS LORD unit has used its ability: the same doctrine.
    const std::optional<action::UseRule> copy = offered(b.gs, "d180_commander");
    ASSERT_TRUE(copy.has_value()) << describe(b.gs, *b.gs.pending);
    EXPECT_EQ(copy->unit, b.legion);
    const auto events = paced(b.gs, *copy);
    EXPECT_EQ(doctrines_made(events, b.legion), std::vector<std::string>{"tactical"});
    EXPECT_EQ(active_doctrines(b.gs, unit_of(b.gs, b.legion)), std::vector<std::string>{"tactical"});
    EXPECT_EQ(active_doctrines(b.gs, unit_of(b.gs, *b.lord)), std::vector<std::string>{"tactical"});
    EXPECT_EQ(doctrine_selections(b.gs, Side::A, "tactical"), 0);
}

TEST(D180_Doctrines, AnotherFriendlyUnitsUseKeepsTheTriggersOwnFacts) {
    // Codex's review of PR 131: a rule_used rule that hears another friendly unit's use still reads its own "passed"
    // (and "result_at_least", "option"): the Strategic Acumen stand-in takes no test, so "if": {"passed": true} never
    // holds.
    Json scenario =
        scenario_with({army("d180_doctrines"), on("d180_acumen", "Chaos Lord"), on("d180_commander", "Legionaries")});
    for (Json& r : scenario.at("army_rules").at("records")) {
        if (r.at("source").value("name", "") == "Commander") r["effects"][0]["when"]["if"] = {{"passed", true}};
    }
    Battle b = battle_of(scenario);
    start_game_paced(b.gs);
    drive(b.gs, [](const GameState& g) { return command_rules(g, 1); });
    paced(b.gs, *offered(b.gs, "d180_acumen"));
    paced(b.gs, action::ChooseRuleOption{2});
    EXPECT_FALSE(offered(b.gs, "d180_commander").has_value()) << describe(b.gs, *b.gs.pending);
    EXPECT_EQ(active_doctrines(b.gs, unit_of(b.gs, *b.lord)), std::vector<std::string>{"tactical"});
    EXPECT_TRUE(active_doctrines(b.gs, unit_of(b.gs, b.legion)).empty());
}

TEST(D180_Doctrines, ExtraSelectionsAllowADoctrineAgain) {
    // Without an extra: once per battle.
    {
        Battle b = battle({army("d180_doctrines")});
        b.gs.rule_uses.push_back(selection_of(b.gs, "assault"));
        EXPECT_FALSE(doctrine_selectable(b.gs, Side::A, "assault"));
        EXPECT_TRUE(doctrine_selectable(b.gs, Side::A, "tactical"));
    }
    // "Assault Mastery": the assault doctrine once more.
    {
        Battle b = battle({army("d180_doctrines"), army("d180_mastery")});
        b.gs.rule_uses.push_back(selection_of(b.gs, "assault"));
        EXPECT_TRUE(doctrine_selectable(b.gs, Side::A, "assault"));
        b.gs.rule_uses.push_back(selection_of(b.gs, "devastator"));
        EXPECT_FALSE(doctrine_selectable(b.gs, Side::A, "devastator"));
        b.gs.rule_uses.push_back(selection_of(b.gs, "assault"));
        EXPECT_EQ(doctrine_selections(b.gs, Side::A, "assault"), 2);
        EXPECT_FALSE(doctrine_selectable(b.gs, Side::A, "assault"));
    }
    // "Codex Discipline": one of them once more, whichever.
    {
        Battle b = battle({army("d180_doctrines"), army("d180_discipline")});
        b.gs.rule_uses.push_back(selection_of(b.gs, "assault"));
        b.gs.rule_uses.push_back(selection_of(b.gs, "devastator"));
        EXPECT_TRUE(doctrine_selectable(b.gs, Side::A, "assault"));
        EXPECT_TRUE(doctrine_selectable(b.gs, Side::A, "devastator"));
        b.gs.rule_uses.push_back(selection_of(b.gs, "assault"));
        EXPECT_FALSE(doctrine_selectable(b.gs, Side::A, "devastator"));  // the one extra is spent
    }
    // Both: assault's second selection is Assault Mastery's, so devastator's second is Codex Discipline's (a matching).
    {
        Battle b = battle({army("d180_doctrines"), army("d180_mastery"), army("d180_discipline")});
        b.gs.rule_uses.push_back(selection_of(b.gs, "devastator"));
        b.gs.rule_uses.push_back(selection_of(b.gs, "assault"));
        b.gs.rule_uses.push_back(selection_of(b.gs, "assault"));
        EXPECT_TRUE(doctrine_selectable(b.gs, Side::A, "devastator"));
        EXPECT_TRUE(doctrine_selectable(b.gs, Side::A, "assault"));
        b.gs.rule_uses.push_back(selection_of(b.gs, "devastator"));
        EXPECT_FALSE(doctrine_selectable(b.gs, Side::A, "assault"));
        EXPECT_TRUE(doctrine_selectable(b.gs, Side::A, "tactical"));  // its first
    }
}

TEST(D180_Doctrines, AnExtraWhileTheArmyIncludesAUnit) {
    for (const bool lord : {true, false}) {
        SCOPED_TRACE(lord);
        Battle b = battle({army("d180_doctrines"), army("d180_calgar")}, lord);
        RecordUnitFilter lords;
        lords.keywords = {"CHAOS LORD"};
        EXPECT_EQ(army_includes(b.gs, Side::A, lords), lord);
        b.gs.rule_uses.push_back(selection_of(b.gs, "assault"));
        b.gs.rule_uses.push_back(selection_of(b.gs, "tactical"));
        EXPECT_EQ(doctrine_selectable(b.gs, Side::A, "assault"), lord);
        EXPECT_EQ(doctrine_selectable(b.gs, Side::A, "tactical"), lord);
    }
    // The army as mustered: a unit in Strategic Reserves is included; the opponent's units are not.
    Battle b = battle({army("d180_doctrines"), army("d180_calgar")});
    const auto it = std::find_if(b.gs.units.begin(), b.gs.units.end(), [&](const Unit& u) { return u.id == *b.lord; });
    b.gs.reserves.push_back(*it);
    b.gs.units.erase(it);
    RecordUnitFilter lords;
    lords.keywords = {"CHAOS LORD"};
    EXPECT_TRUE(army_includes(b.gs, Side::A, lords));
    RecordUnitFilter gants;
    gants.keywords = {"TERMAGANTS"};
    EXPECT_FALSE(army_includes(b.gs, Side::A, gants));
    EXPECT_TRUE(army_includes(b.gs, Side::B, gants));
}

// M214 (D-245): the records' index: a doctrine block of a triggered effect holds through its persisting entry, though no
// passive effect has one.
TEST(D245_RecordIndex, ADoctrineBlockOfATriggeredEffectIsReadThroughItsEntry) {
    Battle b = battle({army("d180_doctrines"), on("d245_tactician", "Legionaries")});
    start_game_paced(b.gs);
    drive(b.gs, [](const GameState& g) { return command_start(g, 1); });
    EXPECT_EQ(active_doctrines(b.gs, unit_of(b.gs, b.legion)), std::vector<std::string>{"tactical"});
    EXPECT_TRUE(doctrine_active(b.gs, unit_of(b.gs, b.legion), "tactical"));
    EXPECT_FALSE(doctrine_active(b.gs, unit_of(b.gs, *b.lord), "tactical"));
    const int active_oc = oc(b.gs, b.legion);
    // Until the end of the phase.
    drive(b.gs, [](const GameState& g) { return deciding<decision::MoveUnits>(g, Side::A); });
    EXPECT_FALSE(doctrine_active(b.gs, unit_of(b.gs, b.legion), "tactical"));
    EXPECT_EQ(oc(b.gs, b.legion), active_oc - 1);  // the doctrine's +1 OC held with it
}

TEST(D180_Doctrines, ADoctrineActiveAtTheStartOfEachPhaseAndOthersNeverActive) {
    Battle b = battle({army("d180_doctrines"), on("d180_fury", "Legionaries")});
    start_game_paced(b.gs);
    drive(b.gs, [](const GameState& g) { return command_start(g, 1); });
    // The Legionaries' own rule has made the assault doctrine active for the phase, in addition to any other.
    EXPECT_EQ(active_doctrines(b.gs, unit_of(b.gs, b.legion)), std::vector<std::string>{"assault"});
    EXPECT_TRUE(doctrine_never(b.gs, unit_of(b.gs, b.legion), "devastator"));
    EXPECT_FALSE(doctrine_never(b.gs, unit_of(b.gs, *b.lord), "devastator"));
    paced(b.gs, *offered(b.gs, "d180_doctrines"));
    const auto events = paced(b.gs, action::ChooseRuleOption{1});  // devastator: never active for the Legionaries
    const std::vector<std::string> made = doctrines_made(events, b.legion);  // (the Movement phase's assault, after)
    EXPECT_EQ(std::find(made.begin(), made.end(), "devastator"), made.end());
    EXPECT_EQ(doctrines_made(events, *b.lord), std::vector<std::string>{"devastator"});
    EXPECT_EQ(active_doctrines(b.gs, unit_of(b.gs, b.legion)), std::vector<std::string>{"assault"});
    // At the start of every phase, either player's, for that phase.
    for (const Side side : {Side::A, Side::B}) {
        drive(b.gs, [side](const GameState& g) { return deciding<decision::MoveUnits>(g, side); });
        EXPECT_TRUE(doctrine_active(b.gs, unit_of(b.gs, b.legion), "assault"));
        const auto entries = std::count_if(b.gs.rule_effects.begin(), b.gs.rule_effects.end(), [&](const ActiveRuleEffect& x) {
            return x.unit == std::optional<UnitId>(b.legion) && x.in_addition;
        });
        EXPECT_EQ(entries, 1);  // renewed, not stacked
    }
}

TEST(D180_Doctrines, ADoctrineAlwaysActiveInAdditionToAnyOther) {
    Battle b = battle({army("d180_doctrines"), on("d180_tactician", "Legionaries")});
    start_game_paced(b.gs);
    const int base_oc = oc(b.gs, *b.lord);
    EXPECT_EQ(active_doctrines(b.gs, unit_of(b.gs, b.legion)), std::vector<std::string>{"tactical"});
    EXPECT_TRUE(active_doctrines(b.gs, unit_of(b.gs, *b.lord)).empty());
    army_selects(b.gs, 1, 0);
    const std::vector<std::string> both = active_doctrines(b.gs, unit_of(b.gs, b.legion));
    EXPECT_EQ(both.size(), 2u);
    EXPECT_NE(std::find(both.begin(), both.end(), "assault"), both.end());
    EXPECT_NE(std::find(both.begin(), both.end(), "tactical"), both.end());
    EXPECT_TRUE(assault_boltgun(b.gs, b.legion));
    // Selected too, the tactical doctrine's blocks hold once.
    drive(b.gs, [](const GameState& g) { return command_start(g, 2); });
    paced(b.gs, *offered(b.gs, "d180_doctrines"));
    paced(b.gs, action::ChooseRuleOption{2});
    EXPECT_EQ(oc(b.gs, *b.lord), base_oc + 1);
    const Unit& legion = unit_of(b.gs, b.legion);
    EXPECT_EQ(model_objective_control(b.gs, legion, legion.models.front()).value,
              model_objective_control(legion, legion.models.front()).value + 1);
}

TEST(D180_Doctrines, IfTheDoctrineIsActiveForYourUnit) {
    Battle b = battle({army("d180_doctrines"), on("d180_wrath", "Legionaries")});
    start_game_paced(b.gs);
    const int t = toughness(b.gs, b.legion);
    const int lord_t = toughness(b.gs, *b.lord);
    army_selects(b.gs, 1, 0);
    EXPECT_EQ(toughness(b.gs, b.legion), t + 1);
    EXPECT_EQ(toughness(b.gs, *b.lord), lord_t);  // active for it too, but it hasn't the rule
    drive(b.gs, [](const GameState& g) { return command_start(g, 2); });
    EXPECT_EQ(toughness(b.gs, b.legion), t);
    paced(b.gs, *offered(b.gs, "d180_doctrines"));
    paced(b.gs, action::ChooseRuleOption{1});
    EXPECT_EQ(toughness(b.gs, b.legion), t);
}

TEST(D180_Doctrines, EveryDoctrineAtOnceInAdditionToAnyOther) {
    Battle b = battle({army("d180_doctrines"), on("d180_author", "Chaos Lord")});
    start_game_paced(b.gs);
    army_selects(b.gs, 1, 0);  // assault for both units
    drive(b.gs, [](const GameState& g) { return command_rules(g, 1); });
    const auto events = paced(b.gs, *offered(b.gs, "d180_author"));
    EXPECT_FALSE(deciding<decision::ChooseRuleOption>(b.gs, Side::A));
    EXPECT_EQ(doctrines_made(events, *b.lord), (std::vector<std::string>{"assault", "devastator", "tactical"}));
    for (const event::DoctrineActive& e : events_of<event::DoctrineActive>(events)) EXPECT_TRUE(e.in_addition);
    const std::vector<std::string> active = active_doctrines(b.gs, unit_of(b.gs, *b.lord));
    for (const char* d : {"assault", "devastator", "tactical"}) EXPECT_NE(std::find(active.begin(), active.end(), d), active.end());
    EXPECT_EQ(active_doctrines(b.gs, unit_of(b.gs, b.legion)), std::vector<std::string>{"assault"});
    EXPECT_EQ(doctrine_selections(b.gs, Side::A, "devastator"), 0);
}

TEST(D180_Doctrines, AStratagemMakesADoctrineActiveForItsTarget) {
    Battle b = battle({army("d180_doctrines"), army("d180_adaptive")});
    start_game_paced(b.gs);
    army_selects(b.gs, 1, 2);  // tactical
    drive(b.gs, [](const GameState& g) { return command_rules(g, 1); });
    b.gs.command_points = {2, 0};
    const Stratagem adaptive = stratagem_named(b.gs, Side::A, "d180_adaptive");
    // The tactical doctrine, though selected this battle, and only for its TARGET.
    paced(b.gs, action::UseStratagem{adaptive, b.legion, std::nullopt});
    drive(b.gs, [](const GameState& g) { return !window_pending(g) || window_info(g)->timing != WindowTiming::CommandAbilities; });
    EXPECT_EQ(active_doctrines(b.gs, unit_of(b.gs, b.legion)), std::vector<std::string>{"tactical"});
    EXPECT_EQ(doctrine_selections(b.gs, Side::A, "tactical"), 1);
    // In round 2 the army selects assault; the stratagem then makes tactical active for the Legionaries, replacing it.
    army_selects(b.gs, 2, 0);
    drive(b.gs, [](const GameState& g) { return command_rules(g, 2); });
    b.gs.command_points = {2, 0};
    const auto events = paced(b.gs, action::UseStratagem{adaptive, b.legion, std::nullopt});
    (void)events;
    drive(b.gs, [](const GameState& g) { return !window_pending(g) || window_info(g)->timing != WindowTiming::CommandAbilities; });
    EXPECT_EQ(active_doctrines(b.gs, unit_of(b.gs, b.legion)), std::vector<std::string>{"tactical"});
    EXPECT_EQ(active_doctrines(b.gs, unit_of(b.gs, *b.lord)), std::vector<std::string>{"assault"});
}

TEST(D180_Doctrines, TheNewStateRoundTrips) {
    ActiveRuleEffect e{1, 2, Side::A, UnitId{3}, {}, std::nullopt, {}, {}, RuleLifetime::UntilYourNextCommandPhase};
    e.in_addition = true;
    EXPECT_EQ(Json(e).at("in_addition"), true);
    EXPECT_EQ(Json(e).get<ActiveRuleEffect>(), e);
    e.in_addition = false;
    EXPECT_FALSE(Json(e).contains("in_addition"));
    TriggeredRule t;
    t.record = 1;
    t.side = Side::A;
    t.doctrines = {"assault", "tactical"};
    EXPECT_EQ(Json(t).at("doctrines"), Json::array({"assault", "tactical"}));
    EXPECT_EQ(Json(t).get<TriggeredRule>(), t);
    t.doctrines.clear();
    EXPECT_FALSE(Json(t).contains("doctrines"));
    RuleResolution r;
    r.rule.record = 4;
    r.doctrines = {"devastator"};
    EXPECT_EQ(Json(r).get<RuleResolution>(), r);
}

// ==== D180_Muster: AS1-AS4 ====

namespace {

const std::string kFocusOfHatred = "6f2f-8cf6-20e7-4c4c";     // Veterans of the Long War's rule
const std::string kEmpyricWellspring = "e027-6e15-ddbd-194c";  // Cabal of Chaos's rule

// A copy of the Chaos Space Marines faction whose records have these muster parts (each "muster" keyed by a detachment
// rule's id, or a whole record added).
Faction csm_with(const std::vector<std::pair<std::string, Json>>& musters, const std::vector<Json>& added = {}) {
    Faction f = csm();
    auto records = std::make_shared<RuleRecords>(*f.loaded.records);
    for (const auto& [id, muster] : musters) {
        bool found = false;
        for (RuleRecord& r : records->records) {
            if (r.key.kind != RuleKind::DetachmentRule || r.key.id != id) continue;
            Json j = r.json;
            j["muster"] = muster;
            r = parse_rule_record(j, "test " + id);
            found = true;
        }
        EXPECT_TRUE(found) << id;
    }
    for (const Json& j : added) {
        records->records.push_back(parse_rule_record(j, "test"));
        records->files.push_back("test");
    }
    f.loaded.records = records;
    return f;
}

std::vector<std::string> with_text(const std::vector<ArmyProblem>& problems, const std::string& part) {
    std::vector<std::string> out;
    for (const ArmyProblem& p : problems) {
        if (has(p.reason, part)) out.push_back(p.reason);
    }
    return out;
}

std::vector<const Datasheet*> sheets_of(const ArmyList& list, std::vector<Datasheet>& keep) {
    keep.clear();
    keep.reserve(list.units.size());
    for (const ArmyUnit& u : list.units) keep.push_back(army_resolver()(u.unit_file));
    std::vector<const Datasheet*> out;
    for (const Datasheet& d : keep) out.push_back(&d);
    return out;
}

const Json kNoHavocs = {{"name", "Focus of Hatred"}, {"cannot_include", {{{"keywords", {"HAVOCS"}}}}}};
const std::string kHavocsFile = "data/units/chaos_chaos_space_marines/havocs.json";

}  // namespace

TEST(D180_Muster, ADetachmentsRestrictionIsAProblemForEachUnitItExcludes) {
    const Faction f = csm_with({{kFocusOfHatred, kNoHavocs}});
    const ArmyList list = csm_strike_force();  // Veterans of the Long War and Cabal of Chaos; Havocs at 3, 7 and 8
    const std::vector<ArmyProblem> p = army_problems(list, f, army_resolver());
    const std::vector<std::string> excluded =
        with_text(p, "25.04 (D-180): the army cannot include Havocs (Focus of Hatred, Veterans of the Long War)");
    EXPECT_EQ(excluded.size(), 3u);
    EXPECT_TRUE(army_problems(list, csm(), army_resolver()).empty());  // the faction as shipped
    // Without the detachment, no restriction.
    ArmyList other = list;
    other.roster->detachments = {"Cabal of Chaos", "Deceptors"};
    EXPECT_TRUE(with_text(army_problems(other, f, army_resolver()), "D-180").empty());
    // inclusion_problem is the builder's and random rosters' reading of it.
    const std::vector<MusterPart> parts = roster_muster_parts(f, list);
    ASSERT_EQ(parts.size(), 1u);
    EXPECT_EQ(parts.front().detachment, "Veterans of the Long War");
    EXPECT_TRUE(inclusion_problem(parts, army_resolver()(kHavocsFile)).has_value());
    EXPECT_FALSE(inclusion_problem(parts, army_resolver()(list.units.front().unit_file)).has_value());
}

TEST(D180_Muster, AlliesOfAnotherDetachmentAreIncludedWithinTheirLimits) {
    const Json allies = {{"name", "Empyric Wellspring"},
                         {"allies", {{"units", {{"keywords", {"HAVOCS"}}}}, {"points", 1000}}}};
    const Faction f = csm_with({{kFocusOfHatred, kNoHavocs}, {kEmpyricWellspring, allies}});
    ArmyList list = csm_strike_force();
    EXPECT_TRUE(with_text(army_problems(list, f, army_resolver()), "D-180").empty());
    // Their points together over the cap.
    const Json tight = {{"name", "Empyric Wellspring"}, {"allies", {{"units", {{"keywords", {"HAVOCS"}}}}, {"points", 100}}}};
    const std::vector<std::string> over =
        with_text(army_problems(list, csm_with({{kFocusOfHatred, kNoHavocs}, {kEmpyricWellspring, tight}}), army_resolver()),
                  "25.04 (D-180): Empyric Wellspring's units cost");
    ASSERT_EQ(over.size(), 1u);
    EXPECT_TRUE(has(over.front(), "over its 100")) << over.front();
}

TEST(D180_Muster, AlliesCantBeTheWarlordAndTakeOnlyTheirDetachmentsEnhancements) {
    const Json allies = {{"name", "Empyric Wellspring"},
                         {"allies",
                          {{"units", {{"keywords", {"CHAOS LORD"}}}},
                           {"not_warlord", true},
                           {"enhancements", {{"units", {{"keywords", {"CHAOS LORD"}}}}}}}}};
    const Faction f = csm_with({{kEmpyricWellspring, allies}});
    ArmyList list = csm_strike_force();  // the Warlord is the Chaos Lord of unit 1
    EXPECT_EQ(with_text(army_problems(list, f, army_resolver()), "can't be the Warlord's unit (Empyric Wellspring, Cabal of Chaos)")
                  .size(),
              1u);
    list.roster->warlord = ArmyWarlord{2, "Terminator Champion"};
    list.units[5].enhancement = ArmyEnhancement{"Mark of Legend", std::nullopt, "Chaos Lord"};  // Veterans of the Long War's
    const std::vector<ArmyProblem> p = army_problems(list, f, army_resolver());
    EXPECT_TRUE(with_text(p, "can't be the Warlord's unit (Empyric Wellspring").empty());  // (not a CHARACTER: 25.04's)
    EXPECT_EQ(with_text(p, "can only be given enhancements of Cabal of Chaos (Empyric Wellspring)").size(), 1u);
    list.units[5].enhancement = ArmyEnhancement{"Touched by the Warp", std::nullopt, "Chaos Lord"};  // Cabal of Chaos's
    EXPECT_TRUE(with_text(army_problems(list, f, army_resolver()), "can only be given enhancements").empty());
}

TEST(D180_Muster, RandomRostersRespectTheRestriction) {
    const Faction f = csm_with({{kFocusOfHatred, kNoHavocs}});
    int restricted = 0;
    // M221 (D-251): until three lists have the detachment (the Acastus Knights' loading changed the draws of 1-40).
    for (std::uint64_t seed = 1; seed <= 200 && restricted < 3; ++seed) {
        SCOPED_TRACE(seed);
        const ArmyList list = random_roster_army(f, army_resolver(), seed, BattleSize::StrikeForce);
        EXPECT_TRUE(army_problems(list, f, army_resolver()).empty());
        const auto& d = list.roster->detachments;
        if (std::find(d.begin(), d.end(), "Veterans of the Long War") == d.end()) continue;
        ++restricted;
        for (const ArmyUnit& u : list.units) EXPECT_NE(u.unit_file, kHavocsFile);
    }
    EXPECT_GT(restricted, 0);
}

TEST(D180_Muster, AnImportedRosterIsCheckedForIt) {
    const Faction f = csm_with({{kFocusOfHatred, kNoHavocs}});
    const std::string bytes = [] {
        std::ifstream in(repo_root() / "tests/data/rosters/m141_legal_strike_force.ros", std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    }();
    const RosterImport imported = import_roster(parse_roster_export(bytes, "m141_legal_strike_force.ros"), f, army_resolver());
    ASSERT_TRUE(imported.list.roster.has_value());
    EXPECT_TRUE(army_problems(imported.list, csm(), army_resolver()).empty());
    EXPECT_EQ(with_text(army_problems(imported.list, f, army_resolver()), "25.04 (D-180): the army cannot include Havocs").size(),
              3u);
}

TEST(D180_Muster, ASelectionThatLeadsGrantsItsAbilitiesWhileLeading) {
    std::string lord_id;
    for (const CatalogueDatasheet& d : csm().loaded.data->datasheets) {
        if (d.path && *d.path == "data/units/chaos_chaos_space_marines/chaos_lord.json") lord_id = d.id;
    }
    ASSERT_FALSE(lord_id.empty());
    const Json rites = {
        {"kind", "vibehammer-army-rule"},
        {"source", {{"kind", "datasheet_ability"}, {"datasheet", lord_id}, {"name", "Rites"}, {"hash", "fnv1a64:d180000000000012"}}},
        {"muster",
         {{"name", "Rites"},
          {"select", {{{"units", {{"keywords", {"CHAOS LORD"}}}}, {"up_to", 1}, {"abilities", {"Deep Strike"}}, {"leads", true}}}}}}};
    const Faction f = csm_with({}, {rites});
    ArmyList list = csm_strike_force();  // Chaos Lords at 1 and 5, Legionaries at 0
    list.units[1].attached_to = 0;
    list.units[1].selected = {"Rites"};
    std::vector<Datasheet> keep;
    const std::vector<const Datasheet*> sheets = sheets_of(list, keep);
    const std::vector<const RecordMuster*> muster = roster_muster(f, list);
    ASSERT_EQ(muster.size(), 1u);
    EXPECT_TRUE(selection_problems(list, muster, sheets).empty());
    EXPECT_EQ(muster_gains(muster, list, 1, sheets).abilities, std::vector<std::string>{"Deep Strike"});
    EXPECT_EQ(muster_gains(muster, list, 0, sheets).abilities, std::vector<std::string>{"Deep Strike"});  // led
    EXPECT_EQ(muster_gains(muster, list, 1, sheets).rules, std::vector<std::string>{"Rites"});
    EXPECT_TRUE(muster_gains(muster, list, 4, sheets).empty());
    {
        // The battle's scenario writes both gains: the bodyguard's from the leader attached to it.
        std::vector<Faction> factions = stock_factions();
        for (Faction& x : factions) {
            if (x.id == f.id) x = f;
        }
        const Json scenario = custom_battle_scenario(list, tyranids_strike_force(), Side::A, factions, army_resolver());
        const Json& units = scenario.at("sides").at("A").at("units");
        for (const std::size_t i : {std::size_t{0}, std::size_t{1}}) {
            ASSERT_TRUE(units.at(i).contains("gains")) << i;
            EXPECT_EQ(units.at(i).at("gains").at("abilities"), Json::array({"Deep Strike"})) << i;
        }
    }
    {
        // Another part attached to the same bodyguard (19.01: one unit, as a leader's and a support unit's) gains it
        // too, in the battle's scenario as well (Codex's review of PR 131).
        ArmyList two = list;
        two.units.erase(two.units.begin() + 8);  // a Havocs unit, so the support unit fits within 2,000 points
        two.units.push_back(ArmyUnit{"data/units/chaos_chaos_space_marines/master_of_executions.json",
                                     {{"Master of Executions", 1, {"Axe of dismemberment", "Bolt pistol"}}},
                                     0});
        const std::size_t support = two.units.size() - 1;
        std::vector<Datasheet> keep_two;
        const std::vector<const Datasheet*> sheets_two = sheets_of(two, keep_two);
        EXPECT_EQ(muster_gains(muster, two, support, sheets_two).abilities, std::vector<std::string>{"Deep Strike"});
        EXPECT_EQ(muster_gains(muster, two, 0, sheets_two).abilities, std::vector<std::string>{"Deep Strike"});
        std::vector<Faction> factions = stock_factions();
        for (Faction& x : factions) {
            if (x.id == f.id) x = f;
        }
        const Json scenario = custom_battle_scenario(two, tyranids_strike_force(), Side::A, factions, army_resolver());
        const Json& units = scenario.at("sides").at("A").at("units");
        ASSERT_TRUE(units.at(support).contains("gains"));
        EXPECT_EQ(units.at(support).at("gains").at("abilities"), Json::array({"Deep Strike"}));
    }
    // Leading no unit, it gains nothing.
    list.units[1].attached_to.reset();
    EXPECT_TRUE(muster_gains(muster, list, 1, sheets).empty());
    EXPECT_TRUE(muster_gains(muster, list, 0, sheets).empty());
    // Up to one selected.
    list.units[5].selected = {"Rites"};
    const std::vector<ArmyProblem> over = selection_problems(list, muster, sheets);
    ASSERT_EQ(over.size(), 1u);
    EXPECT_TRUE(has(over.front().reason, "Rites selects up to 1 units")) << over.front().reason;
    // Not a datasheet of the list: not the roster's.
    ArmyList none = csm_strike_force();
    std::erase_if(none.units, [](const ArmyUnit& u) { return u.unit_file == "data/units/chaos_chaos_space_marines/chaos_lord.json"; });
    EXPECT_TRUE(roster_muster(f, none).empty());
}
