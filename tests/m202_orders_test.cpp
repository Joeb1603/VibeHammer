// M202 (D-232): Astra Militarum's Orders (Voice of Command), D-230's cases OR1 to OR4. An Order is a record effect of
// its own ({"order": name, "do": [...]}) whose blocks hold for a unit while the Order affects it (OR1); an OFFICER's
// "order_allowance" is the Orders it can issue each battle round and to which units (OR2), and an "issue_order" step is
// its player's choice of an OFFICER, an Order and a unit, "issue no more Orders" last; the Orders blocks widen an
// OFFICER's count, range, eligible units and Orders, and the units an Order is also issued to (OR3), and a unit's own
// how many Orders at once, how long they last and which come with them (OR4). Orders are not doctrines (D-230's own
// decision 1). Test-only records: tests/data/rules/d232_*.json (no shipped record has these forms until M207).

#include <gtest/gtest.h>

#include <algorithm>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/data/load_error.hpp"
#include "core/dice/dice.hpp"
#include "core/engine/engine.hpp"
#include "core/engine/internal.hpp"
#include "core/rules/characteristics.hpp"
#include "core/rules/orders.hpp"
#include "core/rules/record_effects.hpp"
#include "core/rules/record_stratagems.hpp"
#include "core/rules/weapon_abilities.hpp"
#include "core/serialization/engine_json.hpp"
#include "core/serialization/json.hpp"
#include "core/state/game_state.hpp"
#include "core/state/queries.hpp"
#include "core/state/rule_record.hpp"
#include "core/state/rule_uses.hpp"
#include "core/state/transports.hpp"
#include "core/state/triggered_rules.hpp"
#include "support/army_fixtures.hpp"
#include "support/army_rules_helpers.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::test;
using Json = nlohmann::json;

namespace {

const std::vector<std::string> kRecords{"d232_voice",  "d232_orders", "d232_only",       "d232_command", "d232_vox",
                                        "d232_beacon", "d232_rod",    "d232_operatives", "d232_elite",   "d232_spearhead",
                                        "d232_snap",   "d232_share",  "d232_scribes",    "d232_readers", "d232_calm",
                                        "d232_relay",  "d232_own_holders", "d232_extra",   "d232_hatch", "d232_drill",
                                        "d232_double", "d232_narrow", "d232_bay", "d232_types"};

Json legionaries(float x = 30.0f) {
    return unit_json("chaos_chaos_space_marines/legionaries.json",
                     {{"Aspiring Champion", 1, {"Close combat weapon", "Bolt pistol", "Boltgun"}},
                      {"Legionary w/ boltgun", 4, {"Boltgun", "Bolt pistol", "Close combat weapon"}}},
                     x);
}
Json cultists(float x = 10.0f) {
    return unit_json("chaos_chaos_space_marines/cultist_mob.json",
                     {{"Cultist Champion", 1, {"Brutal assault weapon", "Autopistol"}},
                      {"Cultist w/ autopistol and brutal assault weapon", 9, {"Autopistol", "Brutal assault weapon"}}},
                     x);
}
Json chaos_lord(float x = 45.0f) {
    return unit_json("chaos_chaos_space_marines/chaos_lord.json", {{"Chaos Lord", 1, {"Plasma pistol", "Astartes chainblade"}}},
                     x);
}
Json termagants(float x = 20.0f) {
    return unit_json("tyranids/termagants.json", {{"Termagants", 10, {"Fleshborer", "Chitinous claws and teeth"}}}, x);
}
// M111's stand-in TRANSPORT (capacity 10 INFANTRY).
Json transport(float x = 50.0f) {
    return Json{{"unit_file", "tests/data/units/m111_stand_in_transport.json"},
                {"models", {{{"type", "Stand-in Transport"}, {"count", 1}, {"weapons", {"Stand-in hull bolter", "Armoured hull"}}}}},
                {"formation", {{"ranks", 1}, {"gap_in", 0}, {"centre_x_in", x}, {"anchor", "zone_front"}}}};
}

struct Rec {
    std::string name;
    std::vector<std::string> units;  // datasheet names; none: the army's
};
Rec army(const std::string& name) { return Rec{name, {}}; }
Rec on(const std::string& name, const std::string& datasheet) { return Rec{name, {datasheet}}; }
Rec lord_rec(const std::string& name) { return on(name, "Chaos Lord"); }

struct Units {
    bool cultists = true;
    bool embarked_lord = false;  // the Chaos Lord embarked within a stand-in TRANSPORT
};

// Side A: Legionaries, a Chaos Lord and a Cultist Mob (the Lord embarked within a stand-in TRANSPORT, if asked); side B:
// Termagants. Army rules on, with none of the stock lists' records and only the test records named (side A's).
Json scenario_with(const std::vector<Rec>& records, Units units = {}) {
    std::vector<Json> a{legionaries(), chaos_lord()};
    if (units.cultists) a.push_back(cultists());
    if (units.embarked_lord) {
        a.push_back(transport());
        a[1]["embarked_in"] = static_cast<int>(a.size()) - 1;
        a[1].erase("formation");  // 18.01 (D-113): not set up
    }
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
    UnitId lord;
    std::optional<UnitId> cult;
    std::optional<UnitId> carrier;
    UnitId gants;
};

const Unit& unit_of(const GameState& gs, UnitId id) { return *find_unit_anywhere(gs, id); }
Unit& unit_of(GameState& gs, UnitId id) {
    if (Unit* u = gs.find_unit(id)) return *u;
    for (EmbarkedUnit& e : gs.embarked) {
        if (e.unit.id == id) return e.unit;
    }
    throw std::logic_error("no unit " + std::to_string(id.v));
}

// The Lord at (30", 10"), the Legionaries in a row 3" south of it (within 6"), the Cultists far to the west (more than
// 12" away) unless `cultists_at` places them; the Termagants far north.
Battle battle(const std::vector<Rec>& records, Units units = {}, std::optional<std::pair<float, float>> cultists_at = {}) {
    Battle out{build(scenario_with(records, units)), {}, {}, std::nullopt, std::nullopt, {}};
    GameState& gs = out.gs;
    Unit& t = unit_with(gs, Side::B, "Termagants");
    row_at(t, 20, 38, +1);
    out.gants = t.id;
    Unit& l = unit_with(gs, Side::A, "Aspiring Champion");
    row_at(l, 30, 7);
    out.legion = l.id;
    if (units.cultists) {
        Unit& c = unit_with(gs, Side::A, "Cultist Champion");
        const auto [x, y] = cultists_at.value_or(std::pair<float, float>{4.0f, 10.0f});
        row_at(c, x, y);
        out.cult = c.id;
    }
    if (units.embarked_lord) {
        Unit& tr = unit_with(gs, Side::A, "Stand-in Transport");
        row_at(tr, 30, 10);
        out.carrier = tr.id;
        out.lord = gs.embarked.front().unit.id;
    } else {
        Unit& lord = unit_with(gs, Side::A, "Chaos Lord");
        row_at(lord, 30, 10);
        out.lord = lord.id;
    }
    start_game_paced(gs);
    return out;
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
// Any decision in side B's turn of `round`.
bool opponents_turn(const GameState& gs, int round) {
    const Side turn = gs.flow.turn_in_round == 0 ? gs.first_turn : opponent(gs.first_turn);
    return gs.flow.battle_round == round && turn == Side::B && phase_of(gs.flow.stage) == Phase::Movement;
}
bool command_rules(const GameState& gs, int round) {
    return gs.flow.battle_round == round && window_at(gs, WindowTiming::CommandAbilities, Side::A);
}
bool phase_start(const GameState& gs, int round, Phase phase) {
    return gs.flow.battle_round == round && window_at(gs, WindowTiming::StartOfPhase, Side::A) && phase_of(gs.flow.stage) == phase;
}

std::vector<GameEvent> paced(GameState& gs, const GameAction& a) {
    ScriptedDice none{std::vector<int>{}};
    auto events = apply_action_paced(gs, gs.pending->side, a, none);
    EXPECT_EQ(none.remaining(), 0u);
    return events;
}

bool has(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

std::optional<action::UseRule> offered(const GameState& gs, const std::string& record) {
    const std::uint32_t r = record_index(gs, record);
    for (const GameAction& a : legal_actions(gs, decider(gs))) {
        if (const auto* u = std::get_if<action::UseRule>(&a); u != nullptr && u->record == r) return *u;
    }
    return std::nullopt;
}

Stratagem stratagem_named(const GameState& gs, Side side, const std::string& name) {
    for (const Stratagem s : faction_stratagems(gs, side)) {
        if (stratagem_label(gs, s) == name) return s;
    }
    throw std::logic_error("no stratagem " + name);
}

// The pending issue_order decision's options, in words.
std::vector<std::string> labels(const GameState& gs) {
    std::vector<std::string> out;
    const auto* d = gs.pending ? std::get_if<decision::ChooseRuleOption>(&gs.pending->kind) : nullptr;
    if (d == nullptr) return out;
    for (std::uint32_t i = 0; i < d->options; ++i) out.push_back(rule_option_label(gs, d->record, d->effect, i));
    return out;
}
bool issuing(const GameState& gs) {
    const std::vector<std::string> ls = labels(gs);
    return !ls.empty() && ls.back() == "issue no more Orders";
}
std::optional<std::uint32_t> option_of(const GameState& gs, const std::string& order, UnitId unit) {
    const std::vector<std::string> ls = labels(gs);
    for (std::uint32_t i = 0; i + 1 < ls.size(); ++i) {
        if (ls[i].rfind(order + " to ", 0) == 0 && has(ls[i], "(unit " + std::to_string(unit.v) + ")")) return i;
    }
    return std::nullopt;
}
bool offers(const GameState& gs, const std::string& order, UnitId unit) { return option_of(gs, order, unit).has_value(); }

// Issues `order` to `unit` at the pending issue_order decision: the events.
std::vector<GameEvent> issue(GameState& gs, const std::string& order, UnitId unit) {
    const std::optional<std::uint32_t> o = option_of(gs, order, unit);
    EXPECT_TRUE(o.has_value()) << order << " to unit " << unit.v << " not offered";
    if (!o) return {};
    return paced(gs, action::ChooseRuleOption{*o});
}
std::vector<GameEvent> stop_issuing(GameState& gs) {
    const auto n = static_cast<std::uint32_t>(labels(gs).size());
    EXPECT_GT(n, 0u);
    return paced(gs, action::ChooseRuleOption{n - 1});
}

// Side A's Command phase rule of `record` in `round`, used: its first issue_order decision.
void start_issuing(GameState& gs, int round, const std::string& record = "d232_voice") {
    drive(gs, [round](const GameState& g) { return command_rules(g, round); });
    const std::optional<action::UseRule> use = offered(gs, record);
    ASSERT_TRUE(use.has_value()) << record << " not offered";
    paced(gs, *use);
    ASSERT_TRUE(deciding<decision::ChooseRuleOption>(gs, Side::A)) << describe(gs, *gs.pending);
    ASSERT_TRUE(issuing(gs));
}

std::vector<std::string> orders_of(const GameState& gs, UnitId id) { return unit_orders(gs, unit_of(gs, id)); }
float move_in(const GameState& gs, UnitId id, std::size_t model = 0) {
    const Unit& u = unit_of(gs, id);
    return mm_to_inches(model_move(gs, u, u.models.at(model)).value_mm);
}
int oc(const GameState& gs, UnitId id) {
    const Unit& u = unit_of(gs, id);
    return model_objective_control(gs, u, u.models.at(1)).value;
}
int counted_orders(const GameState& gs) {
    return static_cast<int>(std::count_if(gs.orders_issued.begin(), gs.orders_issued.end(),
                                          [](const IssuedOrder& x) { return x.counted; }));
}

std::string record_refusal(const Json& record) {
    try {
        (void)parse_rule_record(record, "test");
    } catch (const DataError& e) {
        return e.what();
    }
    return "accepted";
}
Json ability_record(Json effects) {
    return Json{{"kind", "vibehammer-army-rule"},
                {"source", {{"kind", "datasheet_ability"}, {"datasheet", "d232-test-0099"}, {"name", "Test"}, {"hash", "fnv1a64:d232000000000099"}}},
                {"effects", std::move(effects)}};
}

// The Cultists' row within 3" of the Lord, or within 6" of the Legionaries (and of the Lord).
const std::pair<float, float> kNearLord{22.0f, 13.0f};
const std::pair<float, float> kNearLegion{22.0f, 4.0f};

const std::string kMove = "Move! Move! Move!";
const std::string kAim = "Take Aim!";
const std::string kDuty = "Duty and Honour!";
const std::string kCover = "Take Cover!";

}  // namespace

// ==== D232_Records: the forms, read strictly ====

TEST(D232_Records, EveryTestRecordReadsAndNamesOrders) {
    for (const std::string& name : kRecords) {
        SCOPED_TRACE(name);
        const RuleRecord r = test_record(name);
        EXPECT_TRUE(r.orders);
        EXPECT_EQ(Json(r), r.json);
    }
    const RuleRecord v = test_record("d232_voice");
    ASSERT_EQ(v.effects.size(), 5u);
    EXPECT_EQ(v.effects[0].order, kMove);
    EXPECT_EQ(v.effects[3].order, kCover);
    ASSERT_TRUE(v.effects[3].order_to.has_value());
    EXPECT_EQ(v.effects[3].order_to->keywords, std::vector<std::string>{"BATTLELINE"});
    EXPECT_TRUE(std::holds_alternative<RecordIssueOrder>(v.effects[4].steps.at(0)));
    const RuleRecord orders = test_record("d232_orders");
    const auto& a = std::get<RecordOrders>(orders.effects[0].blocks.at(0));
    EXPECT_EQ(a.kind, OrderBlockKind::Allowance);
    EXPECT_EQ(a.count, 2);
    const RuleRecord vox = test_record("d232_vox");
    const auto& also = std::get<RecordOrders>(vox.effects[1].blocks.at(0));
    EXPECT_EQ(also.kind, OrderBlockKind::Also);
    EXPECT_EQ(also.also.up_to, 2);
    EXPECT_TRUE(also.also.own_unit);
    EXPECT_TRUE(also.also.regardless);
    const RuleRecord spearhead = test_record("d232_spearhead");
    const auto& step = std::get<RecordIssueOrder>(spearhead.effects[0].steps.at(0));
    EXPECT_TRUE(step.to_trigger);
    EXPECT_TRUE(step.uncounted);
    EXPECT_EQ(step.up_to, 1);
    EXPECT_EQ(test_record("d232_readers").effects[0].while_unit->order, kAim);
    EXPECT_TRUE(test_record("d232_readers").effects[1].while_unit->order_any);
    ASSERT_TRUE(test_record("d232_command").effects[3].trigger.has_value());
    EXPECT_TRUE(test_record("d232_command").effects[3].trigger->holders.has_value());
    // A record without Orders doesn't read them: the off path.
    EXPECT_FALSE(test_record("d180_doctrines").orders);
}

TEST(D232_Records, MalformedOrderFormsAreRefusedWithTheirReason) {
    const Json move = {{"modify", {{"value", "M"}, {"add", 3}}}};
    const Json command = {{"on", "command_phase"}, {"player", "self"}};
    const std::vector<std::pair<Json, std::string>> cases{
        {Json::array({{{"order", ""}, {"do", {move}}}}), "D-148: 'order' must be a non-empty string"},
        {Json::array({{{"order", "Move!"}, {"who", "unit"}, {"do", {move}}}}), "'who' is not a key here"},
        {Json::array({{{"order", "Move!"}, {"do", {{{"grant", {{"keyword", "FLY"}}}}}}}}),
         "D-232 (own decision): an Order grants no core ability or keyword"},
        {Json::array({{{"order", "Move!"}, {"do", {{{"modify", {{"value", "W"}, {"add", 1}}}}}}}}),
         "D-232 (own decision): an Order adds no W"},
        {Json::array({{{"order", "Move!"}, {"models", {{"side", "friendly"}}}, {"do", {move}}}}),
         "D-164: an effect's \"models\" are of model keywords"},
        {Json::array({{{"to", {{"keywords", {"INFANTRY"}}}}, {"do", {move}}}}), "D-232: \"to\" is an Order definition's"},
        {Json::array({{{"do", {{{"order_allowance", {{"count", 2}}}}}}}}),
         "D-232: an allowance names the units its Orders are issued to (\"units\")"},
        {Json::array({{{"do", {{{"order_range", {{"in", 12}, {"regardless", true}}}}}}}}),
         "D-232: a range is one of \"in\", \"marker\", \"regardless\" and \"embarked\""},
        {Json::array({{{"do", {{{"order_range", {{"marker", "Beacon"}, {"within_in", 6}}}}}}}}),
         "D-232: a marker's or regardless range names its units (\"units\")"},
        {Json::array({{{"do", {{{"order_eligible", Json::object()}}}}}}),
         "D-232: \"order_eligible\" names units, Orders or both"},
        {Json::array({{{"do", {{{"order_also", {{"units", {{"keywords", {"INFANTRY"}}}}}}}}}}}),
         "D-232: \"order_also\" is \"up_to\": N, \"any\" or \"every\""},
        {Json::array({{{"do", {{{"order_also", {{"up_to", 1}, {"units", {{"side", "friendly"}}}}}}}}}}),
         "D-232: \"order_also\"'s units are keywords and a \"within_in\" from the unit first issued it"},
        {Json::array({{{"do", {{{"orders_at_once", 1}}}}}}), "D-232: \"orders_at_once\" is 2 or more"},
        {Json::array({{{"do", {{{"order_lasting", {{"battle_shock", true}}}}}}}}),
         "D-232: \"battle_shock\" is false or omitted"},
        {Json::array({{{"do", {{{"share_orders", true}}}}}}),
         "D-232 (own decision): \"share_orders\" is a stratagem's"},
        {Json::array({{{"do", {{{"order_range", {{"in", 24}, {"next", true}}}}}}, {"limit", "once_per_battle"}}}),
         "D-150: 'limit' is on re-rolls and roll changes"},
        {Json::array({{{"do", {{{"order_also", {{"up_to", 1}, {"units", {{"keywords", {"INFANTRY"}}}}, {"next", true}}}}}},
                       {"limit", "once_per_turn"}}}),
         "D-232: \"next\" is a limit of its own"},
        {Json::array({{{"when", command}, {"who", "unit"}, {"do", {{{"issue_order", {{"in_addition", true}}}}}}}}),
         "D-232 (own decision): \"in_addition\" goes with \"by\": \"unit\""},
        {Json::array({{{"when", command}, {"who", "unit"}, {"do", {{{"issue_order", {{"uncounted", true}}}}}}}}),
         "D-232 (own decision): \"uncounted\" goes with \"up_to\": N"},
        {Json::array({{{"when", command}, {"who", "army"}, {"do", {{{"issue_order", Json::object()}}}}}}),
         "D-232: Orders are issued by the rule's own unit (its OFFICER models)"},
        {Json::array({{{"while", {{"order", 3}}}, {"do", {move}}}}), "D-232: \"order\" names an Order, or is true (any Order)"},
    };
    for (const auto& [effects, reason] : cases) {
        SCOPED_TRACE(effects.dump());
        const std::string got = record_refusal(ability_record(effects));
        EXPECT_TRUE(has(got, reason)) << got;
    }
}

// ==== D232_Issue: OR1 and OR2 ====

TEST(D232_Issue, AnOfficerIssuesItsAllowanceOfOrdersToUnitsInRange) {
    Battle b = battle({lord_rec("d232_voice"), lord_rec("d232_orders")});
    start_issuing(b.gs, 1);
    // OR2: every Order to every BATTLELINE unit within 6" (the Legionaries; the Cultists are far away), no more last.
    EXPECT_EQ(labels(b.gs).size(), 5u);
    for (const std::string& o : {kMove, kAim, kDuty, kCover}) EXPECT_TRUE(offers(b.gs, o, b.legion)) << o;
    EXPECT_FALSE(offers(b.gs, kMove, *b.cult));
    EXPECT_FALSE(offers(b.gs, kMove, b.lord));  // not BATTLELINE
    const std::uint32_t move = *option_of(b.gs, kMove, b.legion);
    EXPECT_TRUE(has(labels(b.gs)[move], "Move! Move! Move! to Legionaries (unit " + std::to_string(b.legion.v) +
                                            "), issued by Chaos Lord (model "));
    EXPECT_FLOAT_EQ(move_in(b.gs, b.legion), 6.0f);
    const auto events = issue(b.gs, kMove, b.legion);
    // OR1: the Order affects the unit: +3" M.
    const auto issued = events_of<event::OrderIssued>(events);
    ASSERT_EQ(issued.size(), 1u);
    EXPECT_EQ(issued[0].order, kMove);
    EXPECT_EQ(issued[0].unit, b.lord);
    EXPECT_EQ(issued[0].units, std::vector<UnitId>{b.legion});
    EXPECT_TRUE(issued[0].model.has_value());
    EXPECT_EQ(orders_of(b.gs, b.legion), std::vector<std::string>{kMove});
    EXPECT_FLOAT_EQ(move_in(b.gs, b.legion), 9.0f);
    EXPECT_FLOAT_EQ(move_in(b.gs, b.lord), 6.0f);
    ASSERT_EQ(b.gs.orders_issued.size(), 1u);
    EXPECT_EQ(b.gs.orders_issued[0].round, 1);
    EXPECT_TRUE(b.gs.orders_issued[0].counted);
    EXPECT_TRUE(b.gs.orders_issued[0].command_phase);
    EXPECT_EQ(b.gs.orders_issued[0].allowance.record, record_index(b.gs, "d232_orders"));
    // One more: a different Order replaces the current one (OR1).
    ASSERT_TRUE(issuing(b.gs));
    const auto again = issue(b.gs, kAim, b.legion);
    const auto ended = events_of<event::OrderEnded>(again);
    ASSERT_EQ(ended.size(), 1u);
    EXPECT_EQ(ended[0].order, kMove);
    EXPECT_TRUE(ended[0].replaced);
    EXPECT_EQ(orders_of(b.gs, b.legion), std::vector<std::string>{kAim});
    EXPECT_FLOAT_EQ(move_in(b.gs, b.legion), 6.0f);
    // Two issued: the allowance is spent, the step ends.
    EXPECT_FALSE(issuing(b.gs));
    EXPECT_EQ(counted_orders(b.gs), 2);
    EXPECT_EQ(orders_left(b.gs, unit_of(b.gs, b.lord), unit_of(b.gs, b.lord).models.front()), 0);
}

TEST(D232_Issue, TheLastOptionIssuesNoMoreOrders) {
    Battle b = battle({lord_rec("d232_voice"), lord_rec("d232_orders")});
    start_issuing(b.gs, 1);
    const auto events = stop_issuing(b.gs);
    EXPECT_FALSE(issuing(b.gs));
    EXPECT_TRUE(b.gs.orders_issued.empty());
    EXPECT_TRUE(events_of<event::OrderIssued>(events).empty());
    const auto chosen = events_of<event::RuleOptionChosen>(events);
    ASSERT_EQ(chosen.size(), 1u);
    EXPECT_EQ(chosen[0].label, "issue no more Orders");
}

TEST(D232_Issue, OnlyTheModelsAnOrderNamesGainItsBenefit) {
    // The Cultists within 6" of the Lord: DAMNED models don't gain the benefit (OR1's "Only ASTRA MILITARUM models").
    Battle b = battle({lord_rec("d232_voice"), lord_rec("d232_orders")}, {}, kNearLord);
    start_issuing(b.gs, 1);
    ASSERT_TRUE(offers(b.gs, kMove, *b.cult));
    issue(b.gs, kMove, *b.cult);
    EXPECT_EQ(orders_of(b.gs, *b.cult), std::vector<std::string>{kMove});
    EXPECT_FLOAT_EQ(move_in(b.gs, *b.cult), 6.0f);
}

TEST(D232_Issue, AnAllowanceAndAnOrderNameTheUnitsAndOrders) {
    // d232_only: 1 Order (Duty and Honour! or Take Cover!) to an INFANTRY unit; Take Cover! only to BATTLELINE units.
    Battle b = battle({lord_rec("d232_voice"), lord_rec("d232_only")});
    start_issuing(b.gs, 1);
    EXPECT_TRUE(offers(b.gs, kDuty, b.lord));
    EXPECT_FALSE(offers(b.gs, kCover, b.lord));
    EXPECT_TRUE(offers(b.gs, kCover, b.legion));
    EXPECT_FALSE(offers(b.gs, kMove, b.legion));
    EXPECT_FALSE(offers(b.gs, kAim, b.lord));
    EXPECT_EQ(labels(b.gs).size(), 4u);
    issue(b.gs, kDuty, b.lord);
    EXPECT_FALSE(issuing(b.gs));
    EXPECT_EQ(model_objective_control(b.gs, unit_of(b.gs, b.lord), unit_of(b.gs, b.lord).models.front()).value,
              unit_of(b.gs, b.lord).models.front().characteristics.objective_control.value_or(0) + 1);
}

TEST(D232_Issue, AnOfficerIsTheModelItsAllowanceNamesByKeywordOrType) {
    // d232_types: 1 Order for an OFFICER model, or for an Aspiring Champion (as D-236 section 4 reads the Command Squad
    // model types whose OFFICER keyword the datasheet's data lacks). No model here has the keyword: the Champion alone
    // is the officer, with one Order.
    Battle b = battle({on("d232_voice", "Legionaries"), on("d232_types", "Legionaries")}, {.cultists = false});
    const Unit& legion = unit_of(b.gs, b.legion);
    ASSERT_EQ(legion.models.size(), 5u);
    std::optional<ModelId> champion;
    for (const Model& m : legion.models) {
        const bool officer = m.type_name == "Aspiring Champion";
        if (officer) champion = m.id;
        EXPECT_EQ(can_issue_orders(b.gs, legion, m), officer);
        EXPECT_EQ(orders_left(b.gs, legion, m), officer ? 1 : 0);
    }
    ASSERT_TRUE(champion.has_value());
    start_issuing(b.gs, 1);
    issue(b.gs, kAim, b.legion);
    EXPECT_FALSE(issuing(b.gs));
    ASSERT_EQ(b.gs.orders_issued.size(), 1u);
    EXPECT_EQ(b.gs.orders_issued.front().model, champion);
}

TEST(D232_Issue, OrdersEndAtYourNextCommandPhaseAndTheAllowanceResets) {
    Battle b = battle({lord_rec("d232_voice"), lord_rec("d232_orders")});
    start_issuing(b.gs, 1);
    issue(b.gs, kMove, b.legion);
    stop_issuing(b.gs);
    EXPECT_EQ(orders_of(b.gs, b.legion), std::vector<std::string>{kMove});
    // Through the opponent's turn: still affected.
    drive(b.gs, [](const GameState& g) { return opponents_turn(g, 1); });
    EXPECT_EQ(orders_of(b.gs, b.legion), std::vector<std::string>{kMove});
    // OR1: "until the start of your next Command phase".
    drive(b.gs, [](const GameState& g) { return command_rules(g, 2); });
    EXPECT_TRUE(orders_of(b.gs, b.legion).empty());
    EXPECT_FLOAT_EQ(move_in(b.gs, b.legion), 6.0f);
    // OR2: "N Orders each battle round": two again.
    start_issuing(b.gs, 2);
    issue(b.gs, kAim, b.legion);
    ASSERT_TRUE(issuing(b.gs));
    issue(b.gs, kDuty, b.legion);
    EXPECT_FALSE(issuing(b.gs));
    EXPECT_EQ(b.gs.orders_issued.size(), 2u);  // round 1's pruned
    EXPECT_TRUE(std::all_of(b.gs.orders_issued.begin(), b.gs.orders_issued.end(),
                            [](const IssuedOrder& x) { return x.round == 2; }));
}

// ==== D232_Count, D232_Range: OR3's count, range and eligibility ====

TEST(D232_Count, ACommandPhaseCountAndEligibleUnitsAndOrdersWidenTheAllowance) {
    // d232_command: +1 Order in the Command phase for CHARACTER models; CHARACTER units eligible; Move! eligible.
    Battle b = battle({lord_rec("d232_voice"), lord_rec("d232_orders"), army("d232_command")});
    start_issuing(b.gs, 1);
    EXPECT_TRUE(offers(b.gs, kMove, b.lord));   // a CHARACTER unit
    EXPECT_TRUE(offers(b.gs, kCover, b.legion));
    EXPECT_FALSE(offers(b.gs, kCover, b.lord));  // Take Cover! is a BATTLELINE unit's
    issue(b.gs, kMove, b.legion);
    issue(b.gs, kMove, b.lord);
    ASSERT_TRUE(issuing(b.gs));  // a third (the Command phase's +1)
    issue(b.gs, kAim, b.legion);
    EXPECT_FALSE(issuing(b.gs));
    EXPECT_EQ(counted_orders(b.gs), 3);
}

TEST(D232_Count, EligibleOrdersWidenAnAllowanceThatNamesItsOrders) {
    // d232_only names Duty and Honour! and Take Cover!; d232_command's "orders" adds Move! (to INFANTRY units).
    Battle b = battle({lord_rec("d232_voice"), lord_rec("d232_only"), army("d232_command")});
    start_issuing(b.gs, 1);
    EXPECT_TRUE(offers(b.gs, kMove, b.legion));
    EXPECT_TRUE(offers(b.gs, kMove, b.lord));
    EXPECT_FALSE(offers(b.gs, kAim, b.legion));
}

TEST(D232_Count, AOncePerBattleOrderIsSpentWhenTheAllowanceRunsOut) {
    // d232_scribes: once per battle, one additional Order.
    Battle b = battle({lord_rec("d232_voice"), lord_rec("d232_orders"), lord_rec("d232_scribes")}, {.cultists = false});
    start_issuing(b.gs, 1);
    issue(b.gs, kMove, b.legion);
    issue(b.gs, kAim, b.legion);
    ASSERT_TRUE(issuing(b.gs));
    issue(b.gs, kDuty, b.legion);
    EXPECT_FALSE(issuing(b.gs));
    const std::uint32_t scribes = record_index(b.gs, "d232_scribes");
    EXPECT_TRUE(std::any_of(b.gs.rule_uses.begin(), b.gs.rule_uses.end(), [&](const RuleUse& u) {
        return u.record == scribes && u.effect == 0 && u.limit == RuleLimit::OncePerBattle;
    }));
    // Round 2: two again, not three.
    start_issuing(b.gs, 2);
    issue(b.gs, kMove, b.legion);
    issue(b.gs, kAim, b.legion);
    EXPECT_FALSE(issuing(b.gs));
}

TEST(D232_Count, TheCommandPhasesAdditionalOrderLeavesAOncePerBattleOneForLater) {
    // d232_orders: 2; d232_command: +1 in the Command phase; d232_scribes: +1 once per battle; d232_snap: an Order at
    // the start of the Movement phase. The third Order of the Command phase is its additional one, so the once per
    // battle one is still there after it.
    Battle b = battle({lord_rec("d232_voice"), lord_rec("d232_orders"), lord_rec("d232_scribes"), army("d232_command"),
                       army("d232_snap")},
                      {.cultists = false});
    start_issuing(b.gs, 1);
    issue(b.gs, kMove, b.legion);
    issue(b.gs, kAim, b.legion);
    issue(b.gs, kDuty, b.legion);
    ASSERT_TRUE(issuing(b.gs));  // the once per battle Order is left
    stop_issuing(b.gs);
    drive(b.gs, [](const GameState& g) { return phase_start(g, 1, Phase::Movement); });
    paced(b.gs, action::UseStratagem{stratagem_named(b.gs, Side::A, "d232_snap"), b.lord, std::nullopt});
    ASSERT_TRUE(issuing(b.gs)) << describe(b.gs, *b.gs.pending);
    EXPECT_TRUE(offers(b.gs, kAim, b.legion));
}

TEST(D232_Count, TwoOncePerBattleAdditionsAreEachSpentForAnOrderOfTheirOwn) {
    // d232_extra: two once per battle additions of one (Codex on PR 196): 2 + 1 + 1 Orders, each addition spent for its
    // own Order (IssuedOrder::funded_by), so the second is still there once the first is spent.
    Battle b = battle({lord_rec("d232_voice"), lord_rec("d232_orders"), lord_rec("d232_extra")}, {.cultists = false});
    start_issuing(b.gs, 1);
    issue(b.gs, kMove, b.legion);
    issue(b.gs, kAim, b.legion);
    ASSERT_TRUE(issuing(b.gs));
    issue(b.gs, kDuty, b.legion);
    ASSERT_TRUE(issuing(b.gs));  // the second addition is left
    issue(b.gs, kCover, b.legion);
    EXPECT_FALSE(issuing(b.gs));
    EXPECT_EQ(counted_orders(b.gs), 4);
    const auto funded = std::count_if(b.gs.orders_issued.begin(), b.gs.orders_issued.end(),
                                      [](const IssuedOrder& x) { return x.funded_by.has_value(); });
    EXPECT_EQ(funded, 2);
    const std::uint32_t extra = record_index(b.gs, "d232_extra");
    for (std::uint32_t e : {0u, 1u}) {
        EXPECT_TRUE(std::any_of(b.gs.rule_uses.begin(), b.gs.rule_uses.end(), [&](const RuleUse& u) {
            return u.record == extra && u.effect == e && u.limit == RuleLimit::OncePerBattle;
        })) << e;
    }
    // Round 2: two again (both additions spent).
    start_issuing(b.gs, 2);
    issue(b.gs, kMove, b.legion);
    issue(b.gs, kAim, b.legion);
    EXPECT_FALSE(issuing(b.gs));
}

TEST(D232_Count, TheCommandPhasesAdditionalOrderStaysItsOwnWhenAnAdditionIsSpentLater) {
    // d232_orders: 2; d232_command: +1 in the Command phase; d232_extra: two once per battle additions of one;
    // d232_snap: an Order at the start of the Movement phase. The third Order of the Command phase took that phase's
    // addition (IssuedOrder::command_only), so the Movement phase's spends one once per battle addition and leaves the
    // other (Codex on PR 196).
    Battle b = battle({lord_rec("d232_voice"), lord_rec("d232_orders"), lord_rec("d232_extra"), army("d232_command"),
                       army("d232_snap")},
                      {.cultists = false});
    start_issuing(b.gs, 1);
    issue(b.gs, kMove, b.legion);
    issue(b.gs, kAim, b.legion);
    issue(b.gs, kDuty, b.legion);
    ASSERT_TRUE(issuing(b.gs));
    stop_issuing(b.gs);
    EXPECT_EQ(std::count_if(b.gs.orders_issued.begin(), b.gs.orders_issued.end(),
                            [](const IssuedOrder& x) { return x.command_only; }),
              1);
    drive(b.gs, [](const GameState& g) { return phase_start(g, 1, Phase::Movement); });
    paced(b.gs, action::UseStratagem{stratagem_named(b.gs, Side::A, "d232_snap"), b.lord, std::nullopt});
    ASSERT_TRUE(issuing(b.gs)) << describe(b.gs, *b.gs.pending);
    issue(b.gs, kAim, b.legion);
    const Unit& lord = unit_of(b.gs, b.lord);
    EXPECT_EQ(orders_left(b.gs, lord, lord.models.front()), 1);
}

TEST(D232_Count, EligibleUnitsAndEligibleOrdersWidenEachOther) {
    // d232_narrow: 1 Order (Duty and Honour!) to a BATTLELINE unit; d232_command adds CHARACTER units and Move! Move!
    // Move!: each addition widens the other's, so Move! goes to the (not BATTLELINE) Lord too (Codex on PR 196).
    Battle b = battle({lord_rec("d232_voice"), lord_rec("d232_narrow"), army("d232_command")});
    start_issuing(b.gs, 1);
    EXPECT_TRUE(offers(b.gs, kMove, b.lord));
    EXPECT_TRUE(offers(b.gs, kDuty, b.lord));
    EXPECT_TRUE(offers(b.gs, kMove, b.legion));
    EXPECT_FALSE(offers(b.gs, kAim, b.lord));
    EXPECT_FALSE(offers(b.gs, kAim, b.legion));
}

TEST(D232_Count, AOncePerBattleAdditionOfTwoAddsBothOrdersWhenSpent) {
    // d232_double: a once per battle addition of two (Codex on PR 196): spent for the third Order, it still adds the
    // fourth that battle round, then none.
    Battle b = battle({lord_rec("d232_voice"), lord_rec("d232_orders"), lord_rec("d232_double")}, {.cultists = false});
    start_issuing(b.gs, 1);
    issue(b.gs, kMove, b.legion);
    issue(b.gs, kAim, b.legion);
    ASSERT_TRUE(issuing(b.gs));
    issue(b.gs, kDuty, b.legion);
    ASSERT_TRUE(issuing(b.gs));  // the addition's second Order is left
    issue(b.gs, kCover, b.legion);
    EXPECT_FALSE(issuing(b.gs));
    EXPECT_EQ(counted_orders(b.gs), 4);
    const auto funded = std::count_if(b.gs.orders_issued.begin(), b.gs.orders_issued.end(),
                                      [](const IssuedOrder& x) { return x.funded_by.has_value(); });
    EXPECT_EQ(funded, 1);
    // Round 2: two again (the addition spent).
    start_issuing(b.gs, 2);
    issue(b.gs, kMove, b.legion);
    issue(b.gs, kAim, b.legion);
    EXPECT_FALSE(issuing(b.gs));
}

TEST(D232_Stratagem, OnlyTheUnitsOfOneSharingEffectShareTheirOrders) {
    Battle b = battle({lord_rec("d232_voice"), lord_rec("d232_orders"), army("d232_share")});
    const std::uint32_t share = record_index(b.gs, "d232_share");
    GameState g = b.gs;
    // Only the Legionaries have the sharing effect's entry: they share with no one; once the Lord's unit has one of the
    // same effect too, the two share.
    g.rule_effects.push_back(ActiveRuleEffect{share, 0, Side::A, b.legion, {}, std::nullopt, {}, {}, RuleLifetime::Phase});
    EXPECT_FALSE(orders_shared(g, b.legion, b.lord));
    g.rule_effects.push_back(ActiveRuleEffect{share, 0, Side::A, b.lord, {}, std::nullopt, {}, {}, RuleLifetime::Phase});
    EXPECT_TRUE(orders_shared(g, b.legion, b.lord));
    EXPECT_FALSE(orders_shared(g, b.legion, b.legion));
}

TEST(D232_Range, ARangeBlockWidensWhereTheOfficerIssuesOrders) {
    // The Cultists 10" from the Lord: not within 6"; within d232_vox's 12".
    const std::pair<float, float> ten{24.0f - 10.0f - 1.0f, 10.0f};
    Battle plain = battle({lord_rec("d232_voice"), lord_rec("d232_orders")}, {}, ten);
    start_issuing(plain.gs, 1);
    EXPECT_FALSE(offers(plain.gs, kMove, *plain.cult));
    Battle vox = battle({lord_rec("d232_voice"), lord_rec("d232_orders"), lord_rec("d232_vox")}, {}, ten);
    start_issuing(vox.gs, 1);
    EXPECT_TRUE(offers(vox.gs, kMove, *vox.cult));
}

TEST(D232_Range, TheNextOrderReachesFurtherOncePerBattle) {
    // d232_scribes: the next Order within 24" (once per battle), with the Cultists about 19" away.
    Battle b = battle({lord_rec("d232_voice"), lord_rec("d232_orders"), lord_rec("d232_scribes")});
    start_issuing(b.gs, 1);
    ASSERT_TRUE(offers(b.gs, kMove, *b.cult));
    issue(b.gs, kMove, *b.cult);
    // The range block is spent with the first Order: the Cultists are out of range again.
    EXPECT_FALSE(offers(b.gs, kAim, *b.cult));
    EXPECT_TRUE(offers(b.gs, kAim, b.legion));
}

TEST(D232_Range, AMarkerOrARegardlessRangeReachesItsUnits) {
    Battle b = battle({lord_rec("d232_voice"), lord_rec("d232_orders"), lord_rec("d232_beacon")});
    // A Vox Beacon marker of side A beside the Cultists (far from the Lord): BATTLELINE units within 6" of it.
    const Unit& c = unit_of(b.gs, *b.cult);
    b.gs.markers.push_back(RuleMarker{Side::A, "Vox Beacon", c.models.front().position, 40.0f});
    start_issuing(b.gs, 1);
    EXPECT_TRUE(offers(b.gs, kMove, *b.cult));
    // Another side's marker doesn't count.
    b.gs.markers.front().side = Side::B;
    EXPECT_FALSE(offers(b.gs, kMove, *b.cult));
}

// ==== D232_Also: OR3's other units ====

TEST(D232_Also, AnOrderToTheOfficersOwnUnitIsAlsoIssuedToUnitsNearIt) {
    // d232_vox: an Order to the Lord's own unit (eligible by d232_command) is also issued to up to 2 INFANTRY units
    // within 3" of it, regardless of range; its player selects them (none too).
    Battle b = battle({lord_rec("d232_voice"), lord_rec("d232_orders"), lord_rec("d232_vox"), army("d232_command")},
                      {}, kNearLord);
    start_issuing(b.gs, 1);
    issue(b.gs, kAim, b.lord);
    ASSERT_TRUE(deciding<decision::SelectRuleTargets>(b.gs, Side::A)) << describe(b.gs, *b.gs.pending);
    const auto& d = std::get<decision::SelectRuleTargets>(b.gs.pending->kind);
    EXPECT_TRUE(d.or_none);
    EXPECT_TRUE(d.up_to);
    EXPECT_EQ(d.count, 2);
    EXPECT_EQ(d.candidates, (std::vector<UnitId>{b.legion, *b.cult}));
    // None is a legal answer, listed last.
    const std::vector<GameAction> legal = legal_actions(b.gs, Side::A);
    ASSERT_FALSE(legal.empty());
    EXPECT_EQ(legal.back(), GameAction{action::SelectRuleTargets{}});
    EXPECT_TRUE(validate_action(b.gs, Side::A, action::SelectRuleTargets{}).ok());
    const auto events = paced(b.gs, action::SelectRuleTargets{{b.legion}});
    EXPECT_EQ(orders_of(b.gs, b.legion), std::vector<std::string>{kAim});
    EXPECT_TRUE(orders_of(b.gs, *b.cult).empty());
    ASSERT_EQ(events_of<event::OrderIssued>(events).size(), 1u);
    EXPECT_EQ(counted_orders(b.gs), 1);  // the same Order: counted once
    ASSERT_TRUE(issuing(b.gs));
}

TEST(D232_Also, AnOrderAlsoIssuedOncePerTurnWhenItsOrderAndUnitMatch) {
    // d232_calm: once per turn, Take Aim! to a BATTLELINE unit is also issued to one other BATTLELINE unit in range.
    Battle b = battle({lord_rec("d232_voice"), lord_rec("d232_orders"), lord_rec("d232_calm")}, {},
                      kNearLord);
    start_issuing(b.gs, 1);
    issue(b.gs, kMove, b.legion);  // not Take Aim!: no other unit
    ASSERT_TRUE(issuing(b.gs));
    issue(b.gs, kAim, b.legion);
    ASSERT_TRUE(deciding<decision::SelectRuleTargets>(b.gs, Side::A));
    EXPECT_EQ(std::get<decision::SelectRuleTargets>(b.gs.pending->kind).candidates, std::vector<UnitId>{*b.cult});
    paced(b.gs, action::SelectRuleTargets{{*b.cult}});
    EXPECT_EQ(orders_of(b.gs, *b.cult), std::vector<std::string>{kAim});
    const std::uint32_t calm = record_index(b.gs, "d232_calm");
    EXPECT_TRUE(std::any_of(b.gs.rule_uses.begin(), b.gs.rule_uses.end(), [&](const RuleUse& u) {
        return u.record == calm && u.limit == RuleLimit::OncePerTurn && u.unit == std::optional<UnitId>(b.lord);
    }));
}

TEST(D232_Also, EveryOrderAlsoBlockThatAppliesIsResolvedInTurn) {
    // d232_vox (up to 2 INFANTRY units within 3" of the Lord's own unit, its player's choice) and d232_scribes (every
    // INFANTRY unit within 6" of the unit, the first Order of the phase) both apply to an Order to the Lord (Codex on PR
    // 196): declining Vox's units leaves Scribes' to resolve, and its "next" block is spent only then.
    Battle b = battle({lord_rec("d232_voice"), lord_rec("d232_orders"), lord_rec("d232_vox"), lord_rec("d232_scribes"),
                       army("d232_command")},
                      {}, kNearLord);
    start_issuing(b.gs, 1);
    issue(b.gs, kAim, b.lord);
    for (int i = 0; i < 4 && deciding<decision::SelectRuleTargets>(b.gs, Side::A); ++i) {
        paced(b.gs, action::SelectRuleTargets{});  // none of a block's units the player chooses
    }
    EXPECT_EQ(orders_of(b.gs, b.legion), std::vector<std::string>{kAim});
    EXPECT_EQ(orders_of(b.gs, *b.cult), std::vector<std::string>{kAim});
    ASSERT_TRUE(issuing(b.gs));
    const RuleResolution& res = *b.gs.flow.rule_running;
    EXPECT_TRUE(res.order_also_done.empty());
    EXPECT_TRUE(res.order_also_units.empty());
}

TEST(D232_Also, TheFirstOrderOfThePhaseAffectsEveryUnitNearItsUnit) {
    // d232_scribes: the first Order this Command phase is also issued to every INFANTRY unit within 6" of its unit
    // (no choice), once per battle.
    Battle b = battle({lord_rec("d232_voice"), lord_rec("d232_orders"), lord_rec("d232_scribes")}, {},
                      kNearLegion);
    start_issuing(b.gs, 1);
    const auto events = issue(b.gs, kAim, b.legion);
    EXPECT_EQ(orders_of(b.gs, *b.cult), std::vector<std::string>{kAim});
    EXPECT_EQ(events_of<event::OrderIssued>(events).size(), 2u);
    ASSERT_TRUE(issuing(b.gs));
    issue(b.gs, kMove, b.legion);
    EXPECT_EQ(orders_of(b.gs, *b.cult), std::vector<std::string>{kAim});  // not the first: no others
}

// ==== D232_Lasting: OR4 ====

TEST(D232_Lasting, TwoOrdersAtOnceAndAnOrderThatComesWithEach) {
    // d232_rod on the Legionaries: two Orders at once; Take Cover! with each Order issued to them.
    Battle b = battle({lord_rec("d232_voice"), lord_rec("d232_orders"), on("d232_rod", "Legionaries")});
    start_issuing(b.gs, 1);
    issue(b.gs, kMove, b.legion);
    std::vector<std::string> got = orders_of(b.gs, b.legion);
    std::sort(got.begin(), got.end());
    EXPECT_EQ(got, (std::vector<std::string>{kMove, kCover}));
    const auto events = issue(b.gs, kAim, b.legion);
    EXPECT_TRUE(events_of<event::OrderEnded>(events).empty());
    got = orders_of(b.gs, b.legion);
    std::sort(got.begin(), got.end());
    EXPECT_EQ(got, (std::vector<std::string>{kMove, kAim, kCover}));
}

TEST(D232_Lasting, AThirdOrderReplacesTheOldestOfTwoAtOnce) {
    // With d232_command's +1 in the Command phase: Move!, Take Aim!, then Duty and Honour! replaces Move!.
    Battle b = battle({lord_rec("d232_voice"), lord_rec("d232_orders"), on("d232_rod", "Legionaries"), army("d232_command")});
    start_issuing(b.gs, 1);
    issue(b.gs, kMove, b.legion);
    issue(b.gs, kAim, b.legion);
    const auto events = issue(b.gs, kDuty, b.legion);
    const auto ended = events_of<event::OrderEnded>(events);
    ASSERT_EQ(ended.size(), 1u);
    EXPECT_EQ(ended[0].order, kMove);
    std::vector<std::string> got = orders_of(b.gs, b.legion);
    std::sort(got.begin(), got.end());
    EXPECT_EQ(got, (std::vector<std::string>{kDuty, kAim, kCover}));
}

TEST(D232_Lasting, AnOrderForTheBattleOutlivesTheCommandPhase) {
    Battle b = battle({lord_rec("d232_voice"), lord_rec("d232_orders"), on("d232_operatives", "Legionaries")});
    start_issuing(b.gs, 1);
    issue(b.gs, kMove, b.legion);
    stop_issuing(b.gs);
    drive(b.gs, [](const GameState& g) { return command_rules(g, 2); });
    EXPECT_EQ(orders_of(b.gs, b.legion), std::vector<std::string>{kMove});
}

TEST(D232_Lasting, ABattleShockedUnitLosesItsOrdersUnlessTheyLast) {
    Battle b = battle({lord_rec("d232_voice"), lord_rec("d232_orders")});
    start_issuing(b.gs, 1);
    issue(b.gs, kMove, b.legion);
    stop_issuing(b.gs);
    Unit& l = unit_of(b.gs, b.legion);
    l.battle_shocked = true;
    std::vector<GameEvent> events;
    detail::orders_after_battle_shock(b.gs, l, events);
    const auto ended = events_of<event::OrderEnded>(events);
    ASSERT_EQ(ended.size(), 1u);
    EXPECT_FALSE(ended[0].replaced);
    EXPECT_TRUE(orders_of(b.gs, b.legion).empty());
    // d232_rod: its Orders don't cease (battle_shock false).
    Battle r = battle({lord_rec("d232_voice"), lord_rec("d232_orders"), on("d232_rod", "Legionaries")});
    start_issuing(r.gs, 1);
    issue(r.gs, kMove, r.legion);
    stop_issuing(r.gs);
    Unit& rl = unit_of(r.gs, r.legion);
    rl.battle_shocked = true;
    std::vector<GameEvent> kept;
    detail::orders_after_battle_shock(r.gs, rl, kept);
    EXPECT_TRUE(kept.empty());
    EXPECT_FALSE(orders_of(r.gs, r.legion).empty());
    // A battle-shocked unit is issued no Order.
    Battle s = battle({lord_rec("d232_voice"), lord_rec("d232_orders")});
    drive(s.gs, [](const GameState& g) { return command_rules(g, 1); });
    unit_of(s.gs, s.legion).battle_shocked = true;
    paced(s.gs, *offered(s.gs, "d232_voice"));
    EXPECT_FALSE(issuing(s.gs));
}

TEST(D232_Lasting, AFailedBattleShockTestEndsALastingOrder) {
    // d232_operatives keeps the Order into round 2; the Legionaries below half-strength fail their Battle-shock test.
    Battle b = battle({lord_rec("d232_voice"), lord_rec("d232_orders"), on("d232_operatives", "Legionaries")});
    start_issuing(b.gs, 1);
    issue(b.gs, kMove, b.legion);
    stop_issuing(b.gs);
    // Three of the five destroyed after round 1's Battle-shock step: round 2's tests them.
    Unit& l = unit_of(b.gs, b.legion);
    l.models.erase(l.models.begin() + 2, l.models.end());
    const UnitId legion = b.legion;
    drive(b.gs, [legion](const GameState& g) {
        const auto* r = g.pending ? std::get_if<decision::RollDice>(&g.pending->kind) : nullptr;
        return r != nullptr && r->roll == RollKind::BattleShock && r->unit == legion;
    });
    ScriptedDice dice{std::vector<int>{1, 1}};
    const auto events = apply_action_paced(b.gs, Side::A, action::RollDice{RollKind::BattleShock, legion}, dice);
    EXPECT_TRUE(unit_of(b.gs, legion).battle_shocked);
    EXPECT_EQ(events_of<event::OrderEnded>(events).size(), 1u);
    EXPECT_TRUE(orders_of(b.gs, legion).empty());
}

// ==== D232_Readers: OR1's filter part ====

TEST(D232_Readers, AFilterReadsTheOrdersAffectingAUnit) {
    Battle b = battle({lord_rec("d232_voice"), lord_rec("d232_orders"), on("d232_readers", "Legionaries")});
    const auto sustained = [&b]() {
        const Unit& u = unit_of(b.gs, b.legion);
        const Model& m = u.models.at(1);
        return weapon_abilities(b.gs, u, m, weapon_of(m, "Boltgun")).has<ability::SustainedHits>();
    };
    const int base = oc(b.gs, b.legion);
    EXPECT_FALSE(sustained());
    start_issuing(b.gs, 1);
    issue(b.gs, kMove, b.legion);
    EXPECT_FALSE(sustained());
    EXPECT_EQ(oc(b.gs, b.legion), base + 1);  // any Order
    issue(b.gs, kAim, b.legion);
    EXPECT_TRUE(sustained());
    EXPECT_EQ(oc(b.gs, b.legion), base + 1);
}

// ==== D232_ByUnit, D232_Trigger, D232_Stratagem, D232_Holders: the other ways an Order is issued ====

TEST(D232_ByUnit, AUnitSelectsItsOwnOrderInAddition) {
    Battle b = battle({lord_rec("d232_voice"), lord_rec("d232_orders"), on("d232_elite", "Legionaries")});
    start_issuing(b.gs, 1);
    issue(b.gs, kMove, b.legion);
    stop_issuing(b.gs);
    drive(b.gs, [](const GameState& g) { return phase_start(g, 1, Phase::Movement); });
    const std::optional<action::UseRule> use = offered(b.gs, "d232_elite");
    ASSERT_TRUE(use.has_value());
    paced(b.gs, *use);
    ASSERT_TRUE(issuing(b.gs));
    // Every Order of its side, to itself, no OFFICER (no "issued by").
    EXPECT_EQ(labels(b.gs).size(), 5u);
    EXPECT_FALSE(has(labels(b.gs).front(), "issued by"));
    const auto events = issue(b.gs, kAim, b.legion);
    const auto issued = events_of<event::OrderIssued>(events);
    ASSERT_EQ(issued.size(), 1u);
    EXPECT_TRUE(issued[0].in_addition);
    EXPECT_FALSE(issued[0].model.has_value());
    std::vector<std::string> got = orders_of(b.gs, b.legion);
    std::sort(got.begin(), got.end());
    EXPECT_EQ(got, (std::vector<std::string>{kMove, kAim}));
    EXPECT_EQ(counted_orders(b.gs), 1);  // the Lord's alone
}

TEST(D232_Trigger, AnOrderToTheUnitATriggerIsAboutIsUncountedAndOutOfRange) {
    Battle b = battle({lord_rec("d232_voice"), lord_rec("d232_orders"), lord_rec("d232_spearhead")});
    const std::uint32_t r = record_index(b.gs, "d232_spearhead");
    RuleResolution res;
    res.rule.record = r;
    res.rule.effect = 0;
    res.rule.side = Side::A;
    res.rule.unit = b.lord;
    res.rule.about = *b.cult;  // far from the Lord
    const auto& step = std::get<RecordIssueOrder>(b.gs.army_rules->records[r].effects[0].steps.at(0));
    const std::vector<OrderIssue> issues = order_issues(b.gs, res, step);
    ASSERT_FALSE(issues.empty());
    EXPECT_TRUE(std::all_of(issues.begin(), issues.end(), [&](const OrderIssue& i) { return i.unit == *b.cult; }));
    EXPECT_FALSE(order_count(b.gs, issues.front(), step.uncounted).allowance.has_value());
    // Up to 1: none once one is issued.
    res.orders_issued = 1;
    EXPECT_TRUE(order_issues(b.gs, res, step).empty());
}

TEST(D232_Stratagem, AStratagemIssuesAnOrderCountedAgainstTheAllowance) {
    Battle b = battle({lord_rec("d232_voice"), lord_rec("d232_orders"), army("d232_snap")});
    drive(b.gs, [](const GameState& g) { return phase_start(g, 1, Phase::Movement); });
    const Stratagem snap = stratagem_named(b.gs, Side::A, "d232_snap");
    paced(b.gs, action::UseStratagem{snap, b.lord, std::nullopt});
    ASSERT_TRUE(issuing(b.gs)) << describe(b.gs, *b.gs.pending);
    issue(b.gs, kMove, b.legion);
    EXPECT_FALSE(issuing(b.gs));  // up to 1
    EXPECT_EQ(orders_of(b.gs, b.legion), std::vector<std::string>{kMove});
    ASSERT_EQ(b.gs.orders_issued.size(), 1u);
    EXPECT_FALSE(b.gs.orders_issued[0].command_phase);
}

TEST(D232_Stratagem, UnitsShareTheirOrdersForThePhase) {
    Battle b = battle({lord_rec("d232_voice"), lord_rec("d232_orders"), army("d232_share"), on("d232_readers", "Cultist Mob")});
    start_issuing(b.gs, 1);
    issue(b.gs, kMove, b.legion);
    stop_issuing(b.gs);
    const int base = oc(b.gs, *b.cult);
    drive(b.gs, [](const GameState& g) { return phase_start(g, 1, Phase::Movement); });
    action::UseStratagem use{stratagem_named(b.gs, Side::A, "d232_share"), b.legion, std::nullopt};
    use.also = {*b.cult};
    paced(b.gs, use);
    EXPECT_EQ(orders_of(b.gs, *b.cult), std::vector<std::string>{kMove});
    EXPECT_EQ(oc(b.gs, *b.cult), base + 1);
    EXPECT_FLOAT_EQ(move_in(b.gs, *b.cult), 6.0f);  // DAMNED: no benefit
    {
        // OR1: a Battle-shocked unit is affected by no Order, a shared one included.
        GameState shocked = b.gs;
        shocked.find_unit(*b.cult)->battle_shocked = true;
        EXPECT_TRUE(orders_of(shocked, *b.cult).empty());
    }
    // For the phase.
    drive(b.gs, [](const GameState& g) { return phase_of(g.flow.stage) == Phase::Shooting; });
    EXPECT_TRUE(orders_of(b.gs, *b.cult).empty());
}

TEST(D232_Holders, ARuleOfEachUnitAffectedByAnOrder) {
    Battle b = battle({lord_rec("d232_voice"), lord_rec("d232_orders"), army("d232_command")});
    start_issuing(b.gs, 1);
    issue(b.gs, kAim, b.legion);
    stop_issuing(b.gs);
    drive(b.gs, [](const GameState& g) { return phase_of(g.flow.stage) == Phase::Movement; });
    const int before = b.gs.command_points[0];
    // A mandatory rule of each unit Take Aim! affects, at the start of the Shooting phase: 1CP.
    drive(b.gs, [](const GameState& g) { return phase_of(g.flow.stage) == Phase::Shooting; });
    EXPECT_EQ(b.gs.command_points[0], before + 1);
}

TEST(D232_Holders, AUnitsOwnRuleWithHoldersIsHeardWhileItsUnitIsOfTheFilter) {
    // d232_own_holders: the Legionaries' own rule, heard by them while Take Aim! affects them.
    Battle b = battle({lord_rec("d232_voice"), lord_rec("d232_orders"), on("d232_own_holders", "Legionaries")});
    start_issuing(b.gs, 1);
    issue(b.gs, kAim, b.legion);
    stop_issuing(b.gs);
    drive(b.gs, [](const GameState& g) { return phase_of(g.flow.stage) == Phase::Movement; });
    const int before = b.gs.command_points[0];
    drive(b.gs, [](const GameState& g) { return phase_of(g.flow.stage) == Phase::Shooting; });
    EXPECT_EQ(b.gs.command_points[0], before + 1);
    // Not of the filter (another Order): not heard.
    Battle other = battle({lord_rec("d232_voice"), lord_rec("d232_orders"), on("d232_own_holders", "Legionaries")});
    start_issuing(other.gs, 1);
    issue(other.gs, kMove, other.legion);
    stop_issuing(other.gs);
    drive(other.gs, [](const GameState& g) { return phase_of(g.flow.stage) == Phase::Movement; });
    const int unchanged = other.gs.command_points[0];
    drive(other.gs, [](const GameState& g) { return phase_of(g.flow.stage) == Phase::Shooting; });
    EXPECT_EQ(other.gs.command_points[0], unchanged);
}

// ==== D232_Embarked: OR3's "embarked" range ====

TEST(D232_Embarked, AnEmbarkedOfficerIssuesOrdersOnlyWithAnEmbarkedRange) {
    Battle plain = battle({lord_rec("d232_voice"), lord_rec("d232_orders")}, {.cultists = true, .embarked_lord = true});
    // Without an "embarked" range its rule isn't heard: no Command phase rules' window.
    drive(plain.gs, [](const GameState& g) {
        return command_rules(g, 1) || (g.flow.battle_round == 1 && phase_of(g.flow.stage) == Phase::Movement);
    });
    EXPECT_FALSE(command_rules(plain.gs, 1));
    Battle relay = battle({lord_rec("d232_voice"), lord_rec("d232_orders"), lord_rec("d232_relay")},
                          {.cultists = true, .embarked_lord = true});
    start_issuing(relay.gs, 1);
    // Measured from the TRANSPORT's models: the Legionaries within 6" of it.
    EXPECT_TRUE(offers(relay.gs, kMove, relay.legion));
}

TEST(D232_Embarked, AnEmbarkedOfficerWithNoOrdersLeftStillIssuesAnUncountedOne) {
    // d232_hatch: the Lord issues Orders embarked in every phase; d232_drill: one additional (uncounted) Order at the
    // start of its Movement phase (Codex on PR 196: heard with the allowance spent).
    Battle b = battle({lord_rec("d232_voice"), lord_rec("d232_orders"), lord_rec("d232_hatch"), lord_rec("d232_drill")},
                      {.cultists = true, .embarked_lord = true});
    start_issuing(b.gs, 1);
    issue(b.gs, kMove, b.legion);
    issue(b.gs, kAim, b.legion);
    ASSERT_FALSE(issuing(b.gs));
    const Unit& lord = unit_of(b.gs, b.lord);
    EXPECT_EQ(orders_left(b.gs, lord, lord.models.front()), 0);
    EXPECT_TRUE(can_issue_orders(b.gs, lord, lord.models.front()));
    drive(b.gs, [](const GameState& g) { return phase_start(g, 1, Phase::Movement); });
    const std::optional<action::UseRule> use = offered(b.gs, "d232_drill");
    ASSERT_TRUE(use.has_value());
    paced(b.gs, *use);
    ASSERT_TRUE(issuing(b.gs)) << describe(b.gs, *b.gs.pending);
    issue(b.gs, kDuty, b.legion);
    EXPECT_FALSE(issuing(b.gs));  // up to 1
    EXPECT_EQ(orders_of(b.gs, b.legion), std::vector<std::string>{kDuty});
}

TEST(D232_Embarked, ATransportsNextOrderRangeIsSpentByThatTransport) {
    // d232_bay: the stand-in TRANSPORT's "embarked" range for the next Order only: spent by the TRANSPORT once the
    // Lord has issued one, so it issues no more (Codex on PR 196).
    Battle b = battle({lord_rec("d232_voice"), lord_rec("d232_orders"), on("d232_bay", "Stand-in Transport")},
                      {.cultists = true, .embarked_lord = true});
    ASSERT_TRUE(b.carrier.has_value());
    start_issuing(b.gs, 1);
    issue(b.gs, kMove, b.legion);
    EXPECT_FALSE(issuing(b.gs));
    const Unit& lord = unit_of(b.gs, b.lord);
    EXPECT_FALSE(can_issue_orders(b.gs, lord, lord.models.front()));
    const std::uint32_t bay = record_index(b.gs, "d232_bay");
    EXPECT_TRUE(std::any_of(b.gs.rule_uses.begin(), b.gs.rule_uses.end(), [&](const RuleUse& u) {
        return u.record == bay && u.unit == b.carrier;
    }));
}

// ==== D232_Json: the new state, round tripped ====

TEST(D232_Json, TheNewStateRoundTripsAndAGameWithoutOrdersWritesNone) {
    Battle b = battle({lord_rec("d232_voice"), lord_rec("d232_orders"), lord_rec("d232_vox"), army("d232_command")}, {},
                      kNearLord);
    EXPECT_FALSE(Json(b.gs).contains("orders_issued"));
    start_issuing(b.gs, 1);
    issue(b.gs, kAim, b.lord);
    // Mid-rule: the resolution's Order fields and the decision's "or_none".
    ASSERT_TRUE(deciding<decision::SelectRuleTargets>(b.gs, Side::A));
    const Json j = b.gs;
    EXPECT_TRUE(j.contains("orders_issued"));
    EXPECT_EQ(j.get<GameState>(), b.gs);
    EXPECT_EQ(Json(*b.gs.pending).get<PendingDecision>(), *b.gs.pending);
    const auto events = paced(b.gs, action::SelectRuleTargets{});
    EXPECT_EQ(Json(b.gs).get<GameState>(), b.gs);
    const event::OrderIssued issued{"d232_voice", Side::A, b.lord, ModelId{7}, kAim, {b.legion, *b.cult}, true};
    EXPECT_EQ(Json(GameEvent{issued}).get<GameEvent>(), GameEvent{issued});
    const event::OrderEnded ended{Side::A, b.legion, kMove, true};
    EXPECT_EQ(Json(GameEvent{ended}).get<GameEvent>(), GameEvent{ended});
    const IssuedOrder x{Side::A, b.lord, ModelId{7}, 2, RuleBlockRef{1, 2, 0}, true, true};
    EXPECT_EQ(Json(x).get<IssuedOrder>(), x);
    const IssuedOrder uncounted{Side::B, b.lord, std::nullopt, 3, RuleBlockRef{}, false, false};
    EXPECT_EQ(Json(uncounted).get<IssuedOrder>(), uncounted);
    EXPECT_FALSE(Json(uncounted).contains("allowance"));
    EXPECT_FALSE(Json(uncounted).contains("funded_by"));
    EXPECT_FALSE(Json(uncounted).contains("command_only"));
    const IssuedOrder funded{Side::A, b.lord, ModelId{7}, 1, RuleBlockRef{1, 0, 0}, true, true, RuleBlockRef{4, 1, 0}, true};
    EXPECT_EQ(Json(funded).get<IssuedOrder>(), funded);
    // A resolution's "order_also" progress.
    RuleResolution res;
    res.order_also_done = {RuleBlockRef{3, 1, 0}};
    res.order_also_units = {b.legion};
    EXPECT_EQ(Json(res).get<RuleResolution>(), res);
    EXPECT_FALSE(Json(RuleResolution{}).contains("order_also_done"));
}
