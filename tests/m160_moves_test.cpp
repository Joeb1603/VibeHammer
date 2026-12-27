// M160 (D-166): reserves, set-up and moves (D-163's R1-R3 and M1-M6): a unit removed into Strategic Reserves by a rule
// (20.02), set-up permissions (from the first battle round, the battle round one higher, Deep Strike only, 24.09's 8"
// made less) and denials (enemy units from Reserves not within N"), the Advance and Charge rolls modified (their
// modifiers ignored) and an Advance with no roll, moving through models and terrain (Desperate Escape passed, the
// tall-terrain D6), surge moves by a rule (21.01, 21.02: D6", D6+2"), a rule's move of D3+3", of another distance for a
// unit of some keywords, a Fall Back move when engaged, and one ending closer to the trigger's unit, pile-in and
// consolidation distances (12.03, 12.08), Desperate Escape forced and its hazard rolls modified (app 09.07.01), an enemy
// unit made to Remain Stationary instead of Falling Back, and no Advance started or ended within an aura's range.
// Test-only records: tests/data/rules/d166_*.json.

#include <gtest/gtest.h>

#include <algorithm>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/data/load_error.hpp"
#include "core/dice/dice.hpp"
#include "core/engine/engine.hpp"
#include "core/engine/movement.hpp"
#include "core/model/keywords.hpp"
#include "core/rules/charge.hpp"
#include "core/rules/record_effects.hpp"
#include "core/rules/record_stratagems.hpp"
#include "core/rules/surging.hpp"
#include "core/serialization/engine_json.hpp"
#include "core/serialization/json.hpp"
#include "core/state/game_state.hpp"
#include "core/state/queries.hpp"
#include "core/state/reserves.hpp"
#include "core/state/rule_record.hpp"
#include "core/state/rule_uses.hpp"
#include "core/state/terrain.hpp"
#include "support/army_rules_helpers.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::test;
using Json = nlohmann::json;

namespace {

const std::vector<std::string> kRecords{
    "d166_portal",   "d166_raiders",     "d166_runes",       "d166_tunnels", "d166_binding",   "d166_flank_speed",
    "d166_daemonkin", "d166_aflame",     "d166_crawler",     "d166_walker",  "d166_climber",   "d166_blood_surge",
    "d166_howl",     "d166_pounce",      "d166_pursuit",     "d166_stalk",   "d166_cruel_hunter", "d166_onslaught",
    "d166_cowards",  "d166_bounding",    "d166_tendrils",    "d166_withdraw", "d166_bloodlust",
    "d166_leaper",   "d166_deep_haste", "d166_mired"};

// Every die rolls `face`.
class Always final : public DiceSource {
public:
    explicit Always(int face) : face_(face) {}
    [[nodiscard]] int roll_d6() override { return face_; }

private:
    int face_;
};

Json legionaries(float x = 30.0f) {
    return unit_json("chaos_chaos_space_marines/legionaries.json",
                     {{"Aspiring Champion", 1, {"Close combat weapon", "Bolt pistol", "Boltgun"}},
                      {"Legionary w/ boltgun", 4, {"Boltgun", "Bolt pistol", "Close combat weapon"}}},
                     x);
}
Json termagants(float x = 20.0f) {
    return unit_json("tyranids/termagants.json", {{"Termagants", 10, {"Fleshborer", "Chitinous claws and teeth"}}}, x);
}
Json hive_tyrant(float x = 45.0f) {
    return unit_json("tyranids/hive_tyrant.json",
                     {{"Hive Tyrant", 1, {"Heavy venom cannon", "Monstrous bonesword and lash whip"}}}, x);
}
Json in_reserves(Json unit, int points) {
    unit.erase("formation");
    unit["reserves"] = true;
    unit["points"] = points;
    return unit;
}
Json terminators_in_reserves() {
    return in_reserves(unit_json("chaos_chaos_space_marines/chaos_terminator_squad.json",
                                 {{"Terminator Champion", 1, {"Accursed weapon", "Combi-bolter"}},
                                  {"Accursed weapon and combi-bolter", 4, {"Combi-bolter", "Accursed weapon"}}},
                                 0.0f),
                       185);
}

struct Rec {
    Side side;
    std::string name;
    std::vector<std::string> units;
};
Rec A(const std::string& name, std::vector<std::string> units = {"Legionaries"}) { return Rec{Side::A, name, std::move(units)}; }
Rec B(const std::string& name, std::vector<std::string> units = {"Termagants"}) { return Rec{Side::B, name, std::move(units)}; }

// The units given (side A Chaos Space Marines, side B Tyranids) with army rules on, none of the stock lists' records
// (as M159's tests) and the test records named, for the datasheets named (none: a stratagem or the army).
Json scenario_with(const std::vector<Json>& a, const std::vector<Json>& b, const std::vector<Rec>& records,
                   Side first = Side::A) {
    Json scenario = small_battle(a, b);
    scenario["points_limit"] = 2000;
    scenario["first_turn"] = first == Side::A ? "A" : "B";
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

// Legionaries (side A) and Termagants (side B, `gants` models): the Termagants' row at (20", 30") going north, the
// Legionaries' row `gap_in`" below it; more units as given (in reserves, or placed by the test).
struct Battle {
    GameState gs;
    UnitId legion;
    UnitId gants;
};
Battle battle(const std::vector<Rec>& records, float gap_in = 12.0f, std::vector<Json> more_a = {},
              std::vector<Json> more_b = {}, Side first = Side::A, std::size_t gants = 10) {
    std::vector<Json> a{legionaries()};
    a.insert(a.end(), more_a.begin(), more_a.end());
    std::vector<Json> b{termagants()};
    b.insert(b.end(), more_b.begin(), more_b.end());
    Battle out{build(scenario_with(a, b, records, first)), {}, {}};
    Unit& t = unit_with(out.gs, Side::B, "Termagants");
    t.models.resize(gants);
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

// The neutral answer, paced: a window declined, a pre-battle ability skipped, a unit remaining stationary or its
// reserves staying there, every other decision its first listed answer (rolls: made with the dice given).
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

using Faces = std::function<std::optional<int>(RollKind, Side)>;

std::vector<GameEvent> step(GameState& gs, const GameAction& a, const Faces& faces = {}) {
    const auto* r = std::get_if<decision::RollDice>(&gs.pending->kind);
    const std::optional<int> face = r != nullptr && faces ? faces(r->roll, gs.pending->side) : std::nullopt;
    if (face) {
        Always dice{*face};
        return apply_action_paced(gs, decider(gs), a, dice);
    }
    return apply_action_paced(gs, decider(gs), a);
}

template <typename Stop>
std::vector<GameEvent> drive(GameState& gs, Stop stop, const Faces& faces = {}, int guard = 1500) {
    std::vector<GameEvent> events;
    for (int i = 0; i < guard && gs.pending && !stop(gs); ++i) {
        std::vector<GameEvent> e = step(gs, neutral(gs), faces);
        events.insert(events.end(), e.begin(), e.end());
    }
    EXPECT_TRUE(stop(gs)) << (gs.pending ? describe(gs, *gs.pending) : std::string("no decision"));
    return events;
}

template <typename D>
bool deciding(const GameState& gs, Side side) {
    return gs.pending && std::holds_alternative<D>(gs.pending->kind) && gs.pending->side == side;
}

bool move_units_of(const GameState& gs, int round, Side side) {
    return gs.flow.battle_round == round && deciding<decision::MoveUnits>(gs, side);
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
    // 15.02 Command Re-roll's window just after the roll: declined.
    while (window_pending(gs) && window_info(gs)->timing == WindowTiming::AfterRoll) {
        auto more = paced(gs, action::DeclineStratagems{});
        events.insert(events.end(), more.begin(), more.end());
    }
    return events;
}

std::string refusal(const GameState& gs, Side side, const GameAction& a) {
    const ValidationResult v = validate_action(gs, side, a);
    return v.ok() ? std::string() : v.reasons.front();
}

bool has(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

bool offers_rule(const GameState& gs, Side side, const std::string& rule) {
    if (!gs.pending || gs.pending->side != side) return false;
    for (const GameAction& a : legal_actions(gs, side)) {
        const auto* u = std::get_if<action::UseRule>(&a);
        if (u != nullptr && record_name(gs, u->record) == rule) return true;
    }
    return false;
}

action::UseRule use_rule(const GameState& gs, const std::string& rule, UnitId unit) {
    return action::UseRule{record_index(gs, rule), 0, 0, {}, unit};
}

std::vector<std::string> rules_used(const std::vector<GameEvent>& events) {
    std::vector<std::string> out;
    for (const event::RuleUsed& e : events_of<event::RuleUsed>(events)) out.push_back(e.rule);
    return out;
}

bool legal(const GameState& gs, Side side, const GameAction& a) {
    const std::vector<GameAction> all = legal_actions(gs, side);
    return std::find(all.begin(), all.end(), a) != all.end();
}

// Every model of `unit` proposed `dx_in`, `dy_in` inches from where it stands (one straight line each), the models
// furthest along that way first.
void propose_all(GameState& gs, UnitId unit, float dx_in, float dy_in) {
    std::vector<std::pair<float, std::pair<ModelId, Position>>> to;
    for (const Model& m : gs.find_unit(unit)->models) {
        to.push_back({m.position.x * dx_in + m.position.y * dy_in,
                      {m.id, Position{m.position.x + in(dx_in), m.position.y + in(dy_in), 0.0f}}});
    }
    std::stable_sort(to.begin(), to.end(), [](const auto& l, const auto& r) { return l.first > r.first; });
    for (const auto& entry : to) paced(gs, action::ProposeModelMove{entry.second.first, {entry.second.second}});
}

float front_y_in(const GameState& gs, UnitId unit) {
    float y = 1e9f;
    for (const Model& m : gs.find_unit(unit)->models) y = std::min(y, m.position.y);
    return mm_to_inches(y);
}

// `unit`'s models (in strategic reserves) set up in a row from (x0", y"), 2" apart along x.
action::DeployUnit row_set_up(const GameState& gs, UnitId unit, float x0, float y) {
    const Unit* u = find_in_reserves(gs, unit);
    EXPECT_NE(u, nullptr);
    action::DeployUnit a{unit, {}};
    if (u == nullptr) return a;
    for (std::size_t i = 0; i < u->models.size(); ++i) {
        a.models.push_back(ModelPlacement{u->models[i].id, at(x0 + 2.0f * static_cast<float>(i), y), 0.0f});
    }
    return a;
}

UnitId reserve_unit(const GameState& gs, Side side) {
    for (const Unit& r : gs.reserves) {
        if (r.side == side) return r.id;
    }
    throw std::logic_error("no unit in reserves");
}

// Side A's Move Units decision in battle round 1 (the windows on the way declined).
void to_move_units(GameState& gs, Side side = Side::A, int round = 1) {
    start_game_paced(gs);
    drive(gs, [side, round](const GameState& g) { return move_units_of(g, round, side); });
}

std::string record_refusal(const Json& record) {
    try {
        (void)parse_rule_record(record, "test");
    } catch (const DataError& e) {
        return e.what();
    }
    return "accepted";
}

Json one_effect(Json effect) {
    return Json{{"kind", "vibehammer-army-rule"},
                {"source",
                 {{"kind", "datasheet_ability"}, {"datasheet", "d166-test-0099"}, {"name", "Probe"}, {"hash", "fnv1a64:d166000000000099"}}},
                {"effects", Json::array({std::move(effect)})}};
}
Json passive(Json do_) { return one_effect({{"who", "unit"}, {"do", std::move(do_)}}); }
Json aura(Json do_) {
    return one_effect({{"when", {{"aura", {{"range", 6}, {"units", {{"side", "enemy"}}}}}}}, {"do", std::move(do_)}});
}

}  // namespace

// ==== The record format (the parser) ====

TEST(D166_Reader, TheTestRecordsReadAndWriteBack) {
    std::map<std::string, RuleRecord> rec;
    for (const std::string& name : kRecords) {
        SCOPED_TRACE(name);
        rec.emplace(name, test_record(name));
        EXPECT_EQ(Json(rec.at(name)), read_json_file(repo_root() / "tests/data/rules" / (name + ".json")));
    }
    const auto block = [&rec](const std::string& name, std::size_t i = 0) -> const RecordBlock& {
        return rec.at(name).effects.at(0).blocks.at(i);
    };
    EXPECT_EQ(std::get<RecordToReserves>(rec.at("d166_portal").effects[0].steps[0]).units, RecordUnits::Subject);
    EXPECT_EQ(std::get<RecordToReserves>(rec.at("d166_withdraw").effects[0].steps[0]).units, RecordUnits::Subject);
    const auto& raiders = std::get<RecordSetUpPermission>(block("d166_raiders"));
    // M168b (D-175): by name (the permission gained its marker fields).
    const auto permission = [](bool deep_strike, int from_round, int round_plus, int more_than_in) {
        RecordSetUpPermission p;
        p.deep_strike = deep_strike;
        p.from_round = from_round;
        p.round_plus = round_plus;
        p.more_than_in = more_than_in;
        return p;
    };
    EXPECT_EQ(raiders, permission(false, 1, 1, 0));
    EXPECT_EQ(std::get<RecordSetUpPermission>(block("d166_runes")), permission(true, 1, 0, 0));
    EXPECT_EQ(std::get<RecordSetUpPermission>(block("d166_tunnels")), permission(true, 0, 0, 6));
    EXPECT_EQ(std::get<RecordDenySetUp>(block("d166_binding")).within_in, 12);
    EXPECT_EQ(std::get<RecordAdvance>(block("d166_flank_speed")), (RecordAdvance{8, false}));
    EXPECT_EQ(std::get<RecordAdvance>(block("d166_bounding")), (RecordAdvance{0, true}));
    EXPECT_EQ(rec.at("d166_bounding").effects[0].when, RecordWhen::Aura);
    const auto& daemonkin = std::get<RecordModify>(block("d166_daemonkin"));
    EXPECT_EQ(daemonkin.value, ModifiedValue::AdvanceRoll);
    EXPECT_EQ(std::get<RecordModify>(block("d166_daemonkin", 1)).value, ModifiedValue::ChargeRoll);
    EXPECT_FALSE(std::get<RecordModify>(block("d166_daemonkin", 1)).charge_target.has_value());
    const auto& walker = std::get<RecordMoveThrough>(block("d166_walker"));
    EXPECT_EQ(walker.moves, (std::vector<MoveType>{MoveType::Normal, MoveType::Advance, MoveType::FallBack}));
    ASSERT_TRUE(walker.models.has_value());
    EXPECT_EQ(walker.models->not_keywords, (std::vector<std::string>{"TITANIC"}));
    EXPECT_EQ(walker.terrain, RecordTerrainPass::All);
    EXPECT_TRUE(walker.desperate_escape_passed);
    const auto& climber = std::get<RecordMoveThrough>(block("d166_climber"));
    EXPECT_EQ(climber.terrain, RecordTerrainPass::UpTo);
    EXPECT_EQ(climber.height_at_most, 4);
    EXPECT_TRUE(climber.taller_roll);
    EXPECT_FALSE(climber.models.has_value());
    const auto& surge = std::get<RecordSurge>(block("d166_blood_surge"));
    EXPECT_EQ(surge.distance, parse_dice_expr("D6"));
    EXPECT_EQ(surge.condition, SurgeCondition::ModelDestroyed);
    const auto& howl = std::get<RecordSurge>(block("d166_howl"));
    EXPECT_EQ(howl.distance, parse_dice_expr("D6+2"));
    EXPECT_EQ(howl.condition, SurgeCondition::LostWound);
    EXPECT_EQ(std::get<RecordMoveStep>(rec.at("d166_pounce").effects[0].steps[0]).up_to, parse_dice_expr("D3+3"));
    const auto& pursuit = std::get<RecordMoveStep>(rec.at("d166_pursuit").effects[0].steps[0]);
    EXPECT_EQ(pursuit.up_to, DiceExpr::fixed(6));
    ASSERT_TRUE(pursuit.instead_if.has_value());
    EXPECT_EQ(pursuit.instead_if->keywords, (std::vector<std::string>{"MOUNTED"}));
    EXPECT_EQ(pursuit.instead_up_to, 12);
    EXPECT_TRUE(pursuit.fall_back_if_engaged);
    EXPECT_TRUE(std::get<RecordMoveStep>(rec.at("d166_stalk").effects[0].steps[0]).toward_trigger);
    EXPECT_EQ(std::get<RecordPileIn>(block("d166_cruel_hunter")), (RecordPileIn{6, 0}));
    EXPECT_EQ(std::get<RecordConsolidation>(block("d166_cruel_hunter", 1)).set, 6);
    EXPECT_EQ(std::get<RecordPileIn>(block("d166_onslaught")), (RecordPileIn{0, 3}));
    EXPECT_EQ(std::get<RecordConsolidation>(block("d166_onslaught", 1)).add, 3);
    const auto& cowards = std::get<RecordEnemyFallBack>(block("d166_cowards"));
    EXPECT_EQ(cowards.units.not_keywords, (std::vector<std::string>{"MONSTER", "VEHICLE"}));
    ASSERT_EQ(cowards.hazard.size(), 1u);
    EXPECT_EQ(cowards.hazard[0].add, -1);
    EXPECT_EQ(cowards.hazard[0].unit_if.battle_shocked, std::optional<bool>(true));
    const auto& tendrils = std::get<RecordRollStep>(rec.at("d166_tendrils").effects[0].steps[0]);
    EXPECT_TRUE(tendrils.success_stationary);
    EXPECT_EQ(rec.at("d166_tendrils").effects[0].trigger->moves, (std::vector<MoveType>{MoveType::FallBack}));
    EXPECT_EQ(std::get<RecordPileIn>(rec.at("d166_bloodlust").effects[0].blocks[0]).set, 6);
}

TEST(D166_Reader, MalformedBlocksAreRefusedWithTheirReason) {
    const std::vector<std::pair<Json, std::string>> cases{
        // R1
        {one_effect({{"when", {{"on", "end_of_turn"}, {"player", "opponent"}}},
                     {"who", "unit"},
                     {"decision", "optional"},
                     {"do", Json::array({{{"to_reserves", "subject"}}, {{"cp", 1}}})}}),
         "\"to_reserves\" is the effect's last step"},
        {one_effect({{"when", {{"on", "end_of_turn"}, {"player", "opponent"}}},
                     {"who", "unit"},
                     {"do", Json::array({{{"to_reserves", "everyone"}}})}}),
         "to_reserves"},
        {one_effect({{"when", {{"on", "end_of_turn"}, {"player", "opponent"}}},
                     {"who", "army"},
                     {"do", Json::array({{{"select", {{"units", {{"side", "enemy"}}}}}}, {{"to_reserves", "selected"}}})}}),
         "\"to_reserves\": \"selected\" removes friendly units"},
        {one_effect({{"when", {{"on", "end_of_turn"}, {"player", "opponent"}}},
                     {"who", "army"},
                     {"do", Json::array({{{"to_reserves", "subject"}}})}}),
         "an army's rule removes the units it selected"},
        // Codex's review of PR 117: only between units' activations (a fight under way would read the unit).
        {one_effect({{"when", {{"on", "selected_to_fight"}}},
                     {"who", "unit"},
                     {"do", Json::array({{{"to_reserves", "subject"}}})}}),
         "removes units into Strategic Reserves only between units' activations"},
        {one_effect({{"when", {{"on", Json::array({"has_shot", "has_fought"})}}},
                     {"who", "unit"},
                     {"do", Json::array({{{"to_reserves", "subject"}}})}}),
         "removes units into Strategic Reserves only between units' activations"},
        // R2
        {passive(Json::array({{{"set_up", Json::object()}}})), "a set-up permission has \"from_round\", \"round_plus\" or \"more_than_in\""},
        {passive(Json::array({{{"set_up", {{"from_round", 2}}}}})), "\"from_round\" is 1"},
        {passive(Json::array({{{"set_up", {{"more_than_in", 6}}}}})), "\"more_than_in\" is Deep Strike's distance"},
        {passive(Json::array({{{"set_up", {{"deep_strike", true}, {"more_than_in", 9}}}}})),
         "\"more_than_in\" is less than 24.09's 8\""},
        {one_effect({{"when", {{"on", "start_of_turn"}, {"player", "self"}}},
                     {"who", "unit"},
                     {"do", Json::array({{{"set_up", {{"from_round", 1}}}}})}}),
         "a set-up permission is the unit's own ability"},
        {aura(Json::array({{{"set_up", {{"from_round", 1}}}}})), "a set-up permission is the unit's own ability"},
        // R3
        {aura(Json::array({{{"deny_set_up", {{"within_in", 12}}}}})), "are the rule's own unit's (no aura)"},
        // M1
        {passive(Json::array({{{"advance", Json::object()}}})), "an advance block has \"instead\""},
        {aura(Json::array({{{"advance", {{"instead", 6}}}}})), "an Advance with no roll is the unit's own (no aura)"},
        {passive(Json::array({{{"advance", {{"forbidden", true}}}}})), "\"forbidden\" is an aura on enemy units"},
        {one_effect({{"who", "unit"}, {"models", {{"keywords", {"INFANTRY"}}}}, {"do", Json::array({{{"advance", {{"instead", 6}}}}})}}),
         "are the whole unit's"},
        {passive(Json::array({{{"modify", {{"value", "advance"}, {"add", 1}, {"charge_target", {{"side", "enemy"}}}}}}})),
         "\"charge_target\" goes with the value \"charge\""},
        // M2
        {passive(Json::array({{{"move_through", {{"moves", Json::array()}, {"terrain", "all"}}}}})), "\"moves\" lists"},
        {passive(Json::array({{{"move_through", {{"moves", {"normal"}}, {"taller", "roll"}}}}})), "\"taller\" goes with"},
        {passive(Json::array({{{"move_through", {{"moves", {"normal"}}, {"desperate_escape", "passed"}}}}})),
         "Desperate Escape tests are a Fall Back move's"},
        {passive(Json::array({{{"move_through", {{"moves", {"normal"}}, {"models", {{"side", "friendly"}}}}}}})),
         "the models moved through are enemy models"},
        {passive(Json::array({{{"move_through", {{"moves", {"normal"}}}}}})), "a move_through block names its"},
        // M3
        {passive(Json::array({{{"surge", {{"distance", "2D6"}, {"if", "model_destroyed"}}}}})),
         "a surge move's distance is N\", D6\" or D6+N\" (one die)"},
        {passive(Json::array({{{"surge", {{"distance", "D6"}}}}})), "a surge move names its condition"},
        {aura(Json::array({{{"surge", {{"distance", "D6"}, {"if", "model_destroyed"}}}}})),
         "a surge move by a rule is a unit's own"},
        // M4
        {one_effect({{"when", {{"on", "end_of_phase"}, {"phase", "fight"}, {"player", "any"}}},
                     {"who", "unit"},
                     {"decision", "optional"},
                     {"do", Json::array({{{"move", {{"type", "normal"}, {"up_to", "2D6"}}}}})}}),
         "D-152: a move is of 1\" or more, or D6\" (M160: or D3+3\"; M175: or \"M\")"},
        {one_effect({{"when", {{"on", "end_of_phase"}, {"phase", "fight"}, {"player", "any"}}},
                     {"who", "unit"},
                     {"decision", "optional"},
                     {"do", Json::array({{{"move", {{"type", "normal"}, {"up_to", 6}, {"engaged", "advance"}}}}})}}),
         "\"engaged\" is \"fall_back\""},
        {one_effect({{"when", {{"on", "end_of_phase"}, {"phase", "fight"}, {"player", "any"}}},
                     {"who", "unit"},
                     {"decision", "optional"},
                     {"do", Json::array({{{"move", {{"type", "normal"}, {"up_to", 6}, {"toward", "objective"}}}}})}}),
         "\"toward\" is \"trigger\""},
        // M5
        {passive(Json::array({{{"pile_in", Json::object()}}})), "a pile_in block has \"set\" or \"add\""},
        {passive(Json::array({{{"pile_in", {{"set", 3}}}}})), "a pile-in's distance \"set\" is more than 3\""},
        {passive(Json::array({{{"consolidation", {{"set", 2}}}}})), "a consolidation's distance \"set\" is more than 3\""},
        // M6
        {passive(Json::array({{{"enemy_fall_back", {{"units", Json::object()}, {"hazard", Json::array()}}}}})),
         "\"hazard\" is a non-empty list"},
        {one_effect({{"when", {{"on", "selected_to_move"}, {"moves", {"fall_back"}}, {"player", "opponent"}, {"units", {{"side", "enemy"}}}}},
                     {"who", "unit"},
                     {"decision", "optional"},
                     {"do", Json::array({{{"cp", 1}}, {{"roll", {{"on", 3}, {"do", Json::array({{{"remain_stationary", "trigger"}}})}}}}})}}),
         "\"remain_stationary\" is the only step of a selected_to_move rule"},
    };
    for (const auto& [record, reason] : cases) {
        SCOPED_TRACE(record.dump());
        const std::string why = record_refusal(record);
        EXPECT_TRUE(has(why, reason)) << why;
    }
}

// ==== The new state: written only when set ====

TEST(D166_Json, TheNewFieldsRoundTripAndAreWrittenOnlyWhenSet) {
    MoveInProgress mv;
    mv.unit = UnitId{3};
    Json plain = mv;
    EXPECT_FALSE(plain.contains("rule_fall_back"));
    EXPECT_FALSE(plain.contains("toward"));
    mv.rule_fall_back = true;
    mv.toward = UnitId{7};
    const Json j = mv;
    EXPECT_EQ(j.at("rule_fall_back"), true);
    EXPECT_EQ(j.at("toward"), 7);
    EXPECT_EQ(j.get<MoveInProgress>(), mv);

    SurgeOffer offer{UnitId{4}, 0, std::nullopt, std::nullopt, std::nullopt};
    EXPECT_FALSE(Json(offer).contains("record"));
    offer.record = RuleBlockRef{2, 0, 1};
    EXPECT_EQ(Json(offer).get<SurgeOffer>(), offer);

    FlowState f;
    EXPECT_FALSE(Json(f).contains("mobile_rule"));
    f.mobile_roll = UnitId{5};
    f.mobile_rule = 3u;
    EXPECT_EQ(Json(f).at("mobile_rule"), 3);
    EXPECT_EQ(Json(f).get<FlowState>(), f);

    const event::MobileRolled plain_roll{UnitId{5}, 1, true, ""};
    EXPECT_FALSE(Json(GameEvent{plain_roll}).contains("name"));
    const GameEvent named{event::MobileRolled{UnitId{5}, 1, true, "d166_climber"}};
    EXPECT_EQ(Json(named).get<GameEvent>(), named);
    const GameEvent placed{event::UnitPlacedInReserves{UnitId{4}, Side::A, "d166_portal"}};
    EXPECT_EQ(Json(placed).get<GameEvent>(), placed);
}

TEST(D166_ArmyRulesOff, TheQueriesReadNothing) {
    Json scenario = small_battle({legionaries(), terminators_in_reserves()}, {termagants()});
    scenario["points_limit"] = 2000;
    GameState gs = build(scenario);
    ASSERT_FALSE(gs.army_rules);
    const Unit& l = unit_with(gs, Side::A, "Aspiring Champion");
    EXPECT_EQ(desperate_escape_dice(gs, l), 5);
    EXPECT_EQ(desperate_escape_modifier(gs, l), 0);
    const FightMoveDistance d = record_fight_move_distance(gs, l, MoveType::PileIn);
    EXPECT_EQ(d.base_in, 3);
    EXPECT_EQ(d.add_in + d.engaged_add_in, 0);
    EXPECT_TRUE(record_set_up_denials(gs, Side::A).empty());
    const ArrivalRules r = arrival_rules(gs, *find_in_reserves(gs, reserve_unit(gs, Side::A)));
    EXPECT_FALSE(r.open);  // battle round 0, then 1: 20.03's second battle round
    EXPECT_TRUE(r.enemy_zone_barred);
    EXPECT_FLOAT_EQ(r.deep_strike_keep_away_mm, kIngressKeepAwayMm);
}

// ==== R1: removed into Strategic Reserves by a rule (20.02) ====

TEST(R20_02_StrategicReserves, AtTheEndOfTheOpponentsTurnAnUnengagedUnitCanBePlacedIntoStrategicReserves) {
    Battle b = battle({A("d166_portal")});
    start_game_paced(b.gs);
    drive(b.gs, [](const GameState& g) { return offers_rule(g, Side::A, "d166_portal"); });
    // The opponent's (Side B's) turn of battle round 1 ends.
    EXPECT_EQ(b.gs.flow.battle_round, 1);
    EXPECT_EQ(turn_side(b.gs), Side::B);
    const std::vector<GameEvent> events = paced(b.gs, use_rule(b.gs, "d166_portal", b.legion));
    const auto placed = events_of<event::UnitPlacedInReserves>(events);
    ASSERT_EQ(placed.size(), 1u);
    EXPECT_EQ(placed[0].unit, b.legion);
    EXPECT_EQ(placed[0].rule, "d166_portal");
    EXPECT_EQ(b.gs.find_unit(b.legion), nullptr);  // no longer on the battlefield
    const Unit* in = find_in_reserves(b.gs, b.legion);
    ASSERT_NE(in, nullptr);
    EXPECT_TRUE(in->repositioned);  // 20.02: a repositioned unit
    // Battle round 2: its player's Move Units step sets it up (an ingress move, 20.04).
    drive(b.gs, [](const GameState& g) { return move_units_of(g, 2, Side::A); });
    const action::DeployUnit set_up = row_set_up(b.gs, b.legion, 40.0f, 3.0f);
    EXPECT_EQ(refusal(b.gs, Side::A, set_up), "");
    paced(b.gs, set_up);
    EXPECT_NE(b.gs.find_unit(b.legion), nullptr);
}

TEST(R20_02_StrategicReserves, NotOfferedToAnEngagedUnit) {
    Battle b = battle({A("d166_portal")}, 1.0f);
    start_game_paced(b.gs);
    drive(b.gs, [](const GameState& g) { return g.flow.battle_round == 2; });
    EXPECT_NE(b.gs.find_unit(b.legion), nullptr);
    EXPECT_EQ(find_in_reserves(b.gs, b.legion), nullptr);
}

TEST(R20_02_StrategicReserves, AStratagemsTargetIsPlacedIntoStrategicReserves) {
    Battle b = battle({A("d166_withdraw", {})});
    start_game_paced(b.gs);
    b.gs.command_points = {3, 3};
    const Stratagem withdraw = [&] {
        for (const Stratagem s : faction_stratagems(b.gs, Side::A)) {
            if (stratagem_label(b.gs, s) == "d166_withdraw") return s;
        }
        throw std::logic_error("no stratagem");
    }();
    const auto offered = [withdraw](const GameState& g) {
        if (!g.pending || g.pending->side != Side::A) return false;
        for (const GameAction& a : legal_actions(g, Side::A)) {
            const auto* u = std::get_if<action::UseStratagem>(&a);
            if (u != nullptr && u->stratagem == withdraw) return true;
        }
        return false;
    };
    drive(b.gs, offered);
    EXPECT_EQ(turn_side(b.gs), Side::B);
    action::UseStratagem use{};
    for (const GameAction& a : legal_actions(b.gs, Side::A)) {
        const auto* u = std::get_if<action::UseStratagem>(&a);
        if (u != nullptr && u->stratagem == withdraw && u->unit == std::optional<UnitId>(b.legion) && !u->discount) use = *u;
    }
    ASSERT_EQ(use.stratagem, withdraw);
    const int cp = b.gs.command_points[0];
    const std::vector<GameEvent> events = paced(b.gs, use);
    const auto used = events_of<event::StratagemUsed>(events);
    ASSERT_EQ(used.size(), 1u);
    EXPECT_EQ(used[0].cost, 1);
    EXPECT_EQ(used[0].cp_left, cp - 1);  // (the next Command phase gives one back before the next decision)
    const auto placed = events_of<event::UnitPlacedInReserves>(events);
    ASSERT_EQ(placed.size(), 1u) << (b.gs.pending ? describe(b.gs, *b.gs.pending) : std::string());
    EXPECT_EQ(placed[0].rule, "d166_withdraw");
    EXPECT_EQ(b.gs.find_unit(b.legion), nullptr);
    EXPECT_NE(find_in_reserves(b.gs, b.legion), nullptr);
}

namespace {

// The d166_withdraw stratagem offered to Side A at the end of Side B's Fight phase, and its use on the Legionaries.
action::UseStratagem withdraw_use(Battle& b) {
    start_game_paced(b.gs);
    b.gs.command_points = {3, 3};
    std::optional<Stratagem> withdraw;
    for (const Stratagem s : faction_stratagems(b.gs, Side::A)) {
        if (stratagem_label(b.gs, s) == "d166_withdraw") withdraw = s;
    }
    EXPECT_TRUE(withdraw.has_value());
    const auto use = [&b, &withdraw](const GameState& g) -> std::optional<action::UseStratagem> {
        if (!g.pending || g.pending->side != Side::A) return std::nullopt;
        for (const GameAction& a : legal_actions(g, Side::A)) {
            const auto* u = std::get_if<action::UseStratagem>(&a);
            if (u != nullptr && u->stratagem == withdraw && u->unit == std::optional<UnitId>(b.legion) && !u->discount) {
                return *u;
            }
        }
        return std::nullopt;
    };
    drive(b.gs, [&use](const GameState& g) { return use(g).has_value(); });
    return use(b.gs).value_or(action::UseStratagem{});
}

}  // namespace

TEST(R20_02_StrategicReserves, ARepositionedUnitsTurnFlagsEndAtTheEndOfTheTurn) {
    // Codex's review of PR 117: kept for the rest of the turn it was removed in (20.02's same-turn clause), not into the
    // next turns (the End of Turn step ends the turn flags of the units in strategic reserves too).
    Battle b = battle({A("d166_withdraw", {})});
    const action::UseStratagem use = withdraw_use(b);
    Unit& l = *b.gs.find_unit(b.legion);
    l.turn_flags.advanced = true;  // as if it had Advanced this turn
    l.turn_flags.fell_back = true;
    // The use (at the end of Side B's Fight phase) runs on to the next decision, past the End of Turn step, where they
    // end.
    paced(b.gs, use);
    EXPECT_EQ(b.gs.flow.battle_round, 2);
    const Unit* in = find_in_reserves(b.gs, b.legion);
    ASSERT_NE(in, nullptr);
    EXPECT_EQ(in->turn_flags, UnitTurnFlags{});
}

TEST(R16_01_Actions, AUnitPlacedIntoStrategicReservesByARuleDoesNotCompleteItsAction) {
    // Codex's review of PR 117: 16.01, "if that unit leaves the battlefield ... the action is not completed".
    Battle b = battle({A("d166_withdraw", {})});
    ActionDefinition beacon;
    beacon.name = "Test Beacon";
    b.gs.actions.push_back(beacon);
    const action::UseStratagem use = withdraw_use(b);
    b.gs.find_unit(b.legion)->performing = PerformingAction{0, std::nullopt};
    const std::vector<GameEvent> events = paced(b.gs, use);
    const auto ended = events_of<event::ActionNotCompleted>(events);
    ASSERT_EQ(ended.size(), 1u);
    EXPECT_EQ(ended[0].unit, b.legion);
    EXPECT_TRUE(has(ended[0].reason, "16.01")) << ended[0].reason;
    EXPECT_TRUE(has(ended[0].reason, "d166_withdraw")) << ended[0].reason;
    const Unit* in = find_in_reserves(b.gs, b.legion);
    ASSERT_NE(in, nullptr);
    EXPECT_FALSE(in->performing.has_value());
}

// ==== R2: set-up permissions ====

TEST(R20_03_ArrivingFromStrategicReserves, ARulesUnitCanBeSetUpFromTheFirstBattleRound) {
    for (const bool rule : {false, true}) {
        SCOPED_TRACE(rule);
        std::vector<Rec> records{B("d166_cowards")};  // records in play either way
        if (rule) records.push_back(A("d166_raiders"));
        Battle b = battle(records, 12.0f, {in_reserves(legionaries(), 90)});
        to_move_units(b.gs);
        const UnitId t = reserve_unit(b.gs, Side::A);
        const ArrivalRules r = arrival_rules(b.gs, *find_in_reserves(b.gs, t));
        EXPECT_EQ(r.open, rule);
        const action::DeployUnit edge = row_set_up(b.gs, t, 40.0f, 3.0f);
        if (rule) {
            EXPECT_EQ(refusal(b.gs, Side::A, edge), "");
            EXPECT_FALSE(r.deep_strike_only);
            EXPECT_EQ(r.record, std::optional<std::uint32_t>(record_index(b.gs, "d166_raiders")));
            // Battle round 1 read as 2 (round_plus): still before the third, so not in the opponent's zone (20.04).
            EXPECT_TRUE(r.enemy_zone_barred);
            const std::string why = refusal(b.gs, Side::A, row_set_up(b.gs, t, 40.0f, 41.0f));
            EXPECT_TRUE(has(why, "20.04")) << why;
        } else {
            EXPECT_TRUE(has(refusal(b.gs, Side::A, edge), "20.03")) << refusal(b.gs, Side::A, edge);
        }
    }
}

TEST(R20_04_IngressMove, TheBattleRoundReadOneHigherOpensTheOpponentsZoneInTheSecondRound) {
    Battle b = battle({A("d166_raiders")}, 12.0f, {in_reserves(legionaries(), 90)});
    start_game_paced(b.gs);
    drive(b.gs, [](const GameState& g) { return move_units_of(g, 2, Side::A); });
    const UnitId t = reserve_unit(b.gs, Side::A);
    const ArrivalRules r = arrival_rules(b.gs, *find_in_reserves(b.gs, t));
    EXPECT_TRUE(r.open);
    EXPECT_FALSE(r.enemy_zone_barred);
    EXPECT_EQ(refusal(b.gs, Side::A, row_set_up(b.gs, t, 40.0f, 41.0f)), "");
}

TEST(R24_09_DeepStrike, APermissionToDeepStrikeFromTheFirstRoundNeedsDeepStrike) {
    // The Terminators (Deep Strike) arrive in battle round 1, but only by Deep Strike: anywhere more than 8" from the
    // enemy; the Legionaries' reserves (no Deep Strike) can't use the permission.
    Json more = in_reserves(legionaries(), 90);
    Battle b = battle({A("d166_runes", {"Chaos Terminator Squad", "Legionaries"})}, 12.0f,
                      {terminators_in_reserves(), more});
    to_move_units(b.gs);
    UnitId terminators{};
    UnitId reserve_legion{};
    for (const Unit& r : b.gs.reserves) {
        (r.name == "Chaos Terminator Squad" ? terminators : reserve_legion) = r.id;
    }
    const ArrivalRules t = arrival_rules(b.gs, *find_in_reserves(b.gs, terminators));
    EXPECT_TRUE(t.open);
    EXPECT_TRUE(t.deep_strike_only);
    EXPECT_FALSE(arrival_rules(b.gs, *find_in_reserves(b.gs, reserve_legion)).open);
    // In the middle of the battlefield, more than 8" from every enemy model.
    EXPECT_EQ(refusal(b.gs, Side::A, row_set_up(b.gs, terminators, 40.0f, 22.0f)), "");
    const std::string near = refusal(b.gs, Side::A, row_set_up(b.gs, terminators, 21.0f, 24.0f));
    EXPECT_TRUE(has(near, "24.09")) << near;
}

TEST(R24_09_DeepStrike, ARuleSetsUpMoreThan6InchesAwayInstead) {
    // The Termagants' front rank is at y 30" (radius 0.49"); a Terminator (radius 0.79") at y 21.72" is about 7.7" from
    // the nearest, at y 24" about 5.7".
    for (const bool rule : {false, true}) {
        SCOPED_TRACE(rule);
        std::vector<Rec> records{A("d166_runes", {"Chaos Terminator Squad"})};
        if (rule) records.push_back(A("d166_tunnels", {"Chaos Terminator Squad"}));
        Battle b = battle(records, 12.0f, {terminators_in_reserves()});
        to_move_units(b.gs);
        const UnitId t = reserve_unit(b.gs, Side::A);
        EXPECT_FLOAT_EQ(arrival_rules(b.gs, *find_in_reserves(b.gs, t)).deep_strike_keep_away_mm,
                        rule ? in(6.0f) : kIngressKeepAwayMm);
        const std::string seven = refusal(b.gs, Side::A, row_set_up(b.gs, t, 30.0f, 21.72f));
        if (rule) {
            EXPECT_EQ(seven, "");
        } else {
            EXPECT_TRUE(has(seven, "24.09")) << seven;
        }
        const std::string five = refusal(b.gs, Side::A, row_set_up(b.gs, t, 30.0f, 24.0f));
        EXPECT_TRUE(has(five, "24.09")) << five;
        if (rule) EXPECT_TRUE(has(five, "d166_tunnels") || has(five, "6\"")) << five;
    }
}

TEST(D172_SetUp, AnInYourMovementPhasePermissionHoldsOnlyInItsPlayersOwnMovementPhase) {
    // M166 (D-172): Subterranean Tunnels' "In your Movement phase": not in the opponent's (15.07 Rapid Ingress at the
    // end of it reads the same arrival rules); an ungated permission (D-166's) holds in both.
    for (const bool gated : {false, true}) {
        SCOPED_TRACE(gated);
        Battle b = battle({A(gated ? "d172_tunnels" : "d166_tunnels", {"Chaos Terminator Squad"})}, 12.0f,
                          {terminators_in_reserves()}, {}, Side::B);
        start_game_paced(b.gs);
        drive(b.gs, [](const GameState& g) { return move_units_of(g, 1, Side::B); });
        const UnitId t = reserve_unit(b.gs, Side::A);
        EXPECT_FLOAT_EQ(arrival_rules(b.gs, *find_in_reserves(b.gs, t)).deep_strike_keep_away_mm,
                        gated ? kIngressKeepAwayMm : in(6.0f));
        drive(b.gs, [](const GameState& g) { return move_units_of(g, 1, Side::A); });
        EXPECT_FLOAT_EQ(arrival_rules(b.gs, *find_in_reserves(b.gs, t)).deep_strike_keep_away_mm, in(6.0f));
    }
}

// ==== R3: set-up denial ====

TEST(R24_09_DeepStrike, ADeepStrikePermissionsRoundBonusOpensOnlyADeepStrikeSetUp) {
    // Codex's review of PR 117: {"deep_strike": true, "round_plus": 1} is read only for a unit with Deep Strike, and only
    // for its Deep Strike set-up (D-166 section 2): no plain ingress from the battlefield edge in battle round 1.
    Battle b = battle({A("d166_deep_haste", {"Chaos Terminator Squad", "Legionaries"})}, 12.0f,
                      {terminators_in_reserves(), in_reserves(legionaries(), 90)});
    to_move_units(b.gs);
    UnitId terminators{};
    UnitId reserve_legion{};
    for (const Unit& r : b.gs.reserves) {
        (r.name == "Chaos Terminator Squad" ? terminators : reserve_legion) = r.id;
    }
    const ArrivalRules t = arrival_rules(b.gs, *find_in_reserves(b.gs, terminators));
    EXPECT_TRUE(t.open);
    EXPECT_TRUE(t.deep_strike_only);
    EXPECT_EQ(t.record, std::optional<std::uint32_t>(record_index(b.gs, "d166_deep_haste")));
    EXPECT_FALSE(arrival_rules(b.gs, *find_in_reserves(b.gs, reserve_legion)).open);
    const std::string edge = refusal(b.gs, Side::A, row_set_up(b.gs, reserve_legion, 40.0f, 3.0f));
    EXPECT_TRUE(has(edge, "20.03")) << edge;
    // The Terminators: a Deep Strike set-up, more than 8" from every enemy model.
    EXPECT_EQ(refusal(b.gs, Side::A, row_set_up(b.gs, terminators, 40.0f, 22.0f)), "");
    EXPECT_TRUE(ingress_needs_deep_strike(b.gs, row_set_up(b.gs, terminators, 40.0f, 3.0f)));
}

TEST(R20_04_IngressMove, EnemyUnitsFromReservesCannotBeSetUpWithin12InchesOfTheRulesUnit) {
    for (const bool rule : {false, true}) {
        SCOPED_TRACE(rule);
        std::vector<Rec> records{A("d166_runes", {"Chaos Terminator Squad"})};
        if (rule) records.push_back(B("d166_binding"));
        Battle b = battle(records, 12.0f, {terminators_in_reserves()});
        to_move_units(b.gs);
        const UnitId t = reserve_unit(b.gs, Side::A);
        // About 10.5" from the nearest Termagant: beyond Deep Strike's 8", within the rule's 12".
        const std::string ten = refusal(b.gs, Side::A, row_set_up(b.gs, t, 30.0f, 18.72f));
        if (rule) {
            EXPECT_TRUE(has(ten, "20.04 (D-166)")) << ten;
            EXPECT_TRUE(has(ten, "d166_binding")) << ten;
            EXPECT_EQ(record_set_up_denials(b.gs, Side::A).size(), 10u);
        } else {
            EXPECT_EQ(ten, "");
        }
        EXPECT_EQ(refusal(b.gs, Side::A, row_set_up(b.gs, t, 44.0f, 14.0f)), "");
    }
}

// ==== M1: the Advance and Charge rolls ====

TEST(R09_06_AdvanceMoves, NoAdvanceRollAndPlus8InchesInstead) {
    Battle b = battle({A("d166_flank_speed")});
    to_move_units(b.gs);
    paced(b.gs, action::StartMove{b.legion, MoveType::Advance, std::nullopt});
    EXPECT_FALSE(roll_pending(b.gs));  // "do not make an Advance roll"
    ASSERT_TRUE(deciding<decision::MoveModels>(b.gs, Side::A)) << describe(b.gs, *b.gs.pending);
    const ModelId first = b.gs.find_unit(b.legion)->models.front().id;
    EXPECT_NEAR(max_move_distance_mm(b.gs, first).value(), in(6.0f + 8.0f), 0.01f);
    propose_all(b.gs, b.legion, 0.0f, -13.0f);
    paced(b.gs, action::CommitUnitMove{});
    EXPECT_TRUE(b.gs.find_unit(b.legion)->turn_flags.advanced);
}

TEST(R09_06_AdvanceMoves, ThePlus8InchesIsAModifierOfMInTheModifiersOrder) {
    // Codex's review of PR 117: "add 8\" to the Move characteristic" goes through 02.02.01's order with M's other
    // modifiers: added before a division, (6" + 8") / 2 = 7" (not 6" / 2 + 8" = 11").
    Battle b = battle({A("d166_flank_speed"), A("d166_mired")});
    to_move_units(b.gs);
    paced(b.gs, action::StartMove{b.legion, MoveType::Advance, std::nullopt});
    ASSERT_TRUE(deciding<decision::MoveModels>(b.gs, Side::A)) << describe(b.gs, *b.gs.pending);
    const ModelId first = b.gs.find_unit(b.legion)->models.front().id;
    EXPECT_NEAR(max_move_distance_mm(b.gs, first).value(), in(7.0f), 0.01f);
    paced(b.gs, action::ResetUnitMove{});
    paced(b.gs, action::StartMove{b.legion, MoveType::Normal, std::nullopt});
    EXPECT_NEAR(max_move_distance_mm(b.gs, first).value(), in(3.0f), 0.01f);  // M halved alone
}

TEST(R09_06_AdvanceMoves, AdvanceRollsModifiedAtLeast1AndDetrimentalModifiersIgnored) {
    const auto max_after = [](const std::vector<Rec>& records, int face) {
        Battle b = battle(records);
        to_move_units(b.gs);
        paced(b.gs, action::StartMove{b.legion, MoveType::Advance, std::nullopt});
        roll(b.gs, {face});
        const ModelId first = b.gs.find_unit(b.legion)->models.front().id;
        return mm_to_inches(max_move_distance_mm(b.gs, first).value());
    };
    EXPECT_NEAR(max_after({A("d166_daemonkin")}, 3), 6.0f + 4.0f, 0.01f);
    EXPECT_NEAR(max_after({A("d166_aflame")}, 4), 6.0f + 2.0f, 0.01f);
    EXPECT_NEAR(max_after({A("d166_aflame")}, 2), 6.0f + 1.0f, 0.01f);  // 02.02.01: a roll modified to less than 1 is 1
    EXPECT_NEAR(max_after({A("d166_aflame"), A("d166_crawler")}, 2), 6.0f + 2.0f, 0.01f);  // the -2 ignored
    EXPECT_NEAR(max_after({A("d166_daemonkin"), A("d166_crawler")}, 2), 6.0f + 3.0f, 0.01f);  // the +1 kept
}

TEST(R11_03_ChargeRoll, ChargeRollsModifiedWithoutAChargeTarget) {
    const auto bonus = [](const std::vector<Rec>& records) {
        Battle b = battle(records, 5.0f);
        return record_charge_bonus(b.gs, *b.gs.find_unit(b.legion), {b.gants});
    };
    EXPECT_EQ(bonus({A("d166_daemonkin")}), 1);
    EXPECT_EQ(bonus({A("d166_aflame")}), -2);
    EXPECT_EQ(bonus({A("d166_aflame"), A("d166_crawler")}), 0);
    EXPECT_EQ(bonus({A("d166_aflame"), A("d166_daemonkin"), A("d166_crawler")}), 1);
    // In play: the Legionaries 5" from the Termagants; the charge fails without a charge target within its roll (11.02).
    const auto charges = [](const std::vector<Rec>& records, int a, int b) {
        Battle bt = battle(records, 5.0f);
        start_game_paced(bt.gs);
        drive(bt.gs, [](const GameState& g) { return deciding<decision::Charge>(g, Side::A); });
        paced(bt.gs, action::DeclareCharge{bt.legion});
        for (int i = 0; i < 10 && !roll_pending(bt.gs); ++i) paced(bt.gs, neutral(bt.gs));
        roll(bt.gs, {a, b});
        while (window_pending(bt.gs)) paced(bt.gs, action::DeclineStratagems{});
        return !deciding<decision::Charge>(bt.gs, Side::A);
    };
    EXPECT_FALSE(charges({B("d166_cowards")}, 2, 2));
    EXPECT_TRUE(charges({A("d166_daemonkin")}, 2, 2));
    EXPECT_FALSE(charges({A("d166_aflame")}, 3, 3));
    EXPECT_TRUE(charges({A("d166_aflame"), A("d166_crawler")}, 3, 3));
}

TEST(R09_06_AdvanceMoves, NoAdvanceStartedOrEndedWithinTheAurasRange) {
    {  // 4" away: no Advance move can start
        Battle b = battle({B("d166_bounding")}, 4.0f);
        to_move_units(b.gs);
        const action::StartMove advance{b.legion, MoveType::Advance, std::nullopt};
        EXPECT_FALSE(legal(b.gs, Side::A, advance));
        EXPECT_TRUE(legal(b.gs, Side::A, action::StartMove{b.legion, MoveType::Normal, std::nullopt}));
        const std::string why = refusal(b.gs, Side::A, advance);
        EXPECT_TRUE(has(why, "09.06 (D-166)")) << why;
        EXPECT_TRUE(has(why, "d166_bounding")) << why;
    }
    {  // 8" away: an Advance can start, but not end within 6"
        Battle b = battle({B("d166_bounding")}, 8.0f);
        to_move_units(b.gs);
        paced(b.gs, action::StartMove{b.legion, MoveType::Advance, std::nullopt});
        roll(b.gs, {6});
        propose_all(b.gs, b.legion, 0.0f, 3.0f);  // 5" from the Termagants
        const std::vector<std::string> why = move_end_problems(b.gs);
        ASSERT_FALSE(why.empty());
        EXPECT_TRUE(has(why.front(), "09.06 (D-166)")) << why.front();
        paced(b.gs, action::ResetUnitMove{});
        paced(b.gs, action::StartMove{b.legion, MoveType::Advance, std::nullopt});  // its roll stands (D-005)
        propose_all(b.gs, b.legion, 0.0f, -3.0f);  // away from them
        EXPECT_TRUE(move_end_problems(b.gs).empty());
    }
    {  // a friendly unit near its own aura is not stopped
        Battle b = battle({A("d166_bounding")}, 4.0f);
        to_move_units(b.gs);
        EXPECT_TRUE(legal(b.gs, Side::A, action::StartMove{b.legion, MoveType::Advance, std::nullopt}));
    }
}

// ==== M2: moving through models and terrain ====

TEST(R03_01_MovingThroughModels, ARulesModelsMoveThroughEnemyModels) {
    for (const bool rule : {false, true}) {
        SCOPED_TRACE(rule);
        std::vector<Rec> records{B("d166_cowards")};
        if (rule) records.push_back(A("d166_walker"));
        Battle b = battle(records, 2.5f, {}, {}, Side::A, 5);  // one rank of 5 Termagants
        to_move_units(b.gs);
        paced(b.gs, action::StartMove{b.legion, MoveType::Advance, std::nullopt});
        roll(b.gs, {6});  // 12"
        const Model& m = b.gs.find_unit(b.legion)->models.front();  // below the first Termagant
        const action::ProposeModelMove through{m.id, {Position{m.position.x, m.position.y + in(11.0f), 0.0f}}};
        const std::string why = refusal(b.gs, Side::A, through);
        if (rule) {
            EXPECT_EQ(why, "");
        } else {
            EXPECT_TRUE(has(why, "03.01")) << why;
        }
        // Never ending on one.
        const Model& g = b.gs.find_unit(b.gants)->models.front();
        EXPECT_FALSE(validate_action(b.gs, Side::A, action::ProposeModelMove{m.id, {g.position}}).ok());
    }
}

TEST(R09_07_FallBackMoves, ARulePassesDesperateEscapeTests) {
    Battle b = battle({A("d166_walker"), B("d166_cowards")}, 1.0f);
    to_move_units(b.gs);
    const Unit& l = *b.gs.find_unit(b.legion);
    EXPECT_EQ(desperate_escape_dice(b.gs, l), 0);
    paced(b.gs, action::StartMove{b.legion, MoveType::FallBack, FallBackMode::DesperateEscape});
    EXPECT_FALSE(roll_pending(b.gs));  // no hazard roll: every test passed
    ASSERT_TRUE(deciding<decision::MoveModels>(b.gs, Side::A)) << describe(b.gs, *b.gs.pending);
}

TEST(R13_06_MovingThroughTerrain, FeaturesUpTo4InchesAndTallerOnesWithAD6AfterTheMove) {
    // A Hive Tyrant (a MONSTER: dense features over 2" stop it, 13.06) south of a dense wall 3" high at y 33"-34" (x 0"-35")
    // and one 6" high (x 36"-60"): its Normal move south crosses one.
    const auto tyrant_battle = [](const std::vector<Rec>& records, float x_in) {
        GameState gs = build(scenario_with({legionaries()}, {hive_tyrant()}, records, Side::B));
        TerrainArea area;
        area.name = "ruins";
        area.shape = polygon_shape({at(0, 32), at(60, 32), at(60, 35), at(0, 35)});
        area.features.push_back(TerrainFeature{"low wall", TerrainCategory::Dense, in(3),
                                               polygon_shape({at(0, 33), at(35, 33), at(35, 34), at(0, 34)})});
        area.features.push_back(TerrainFeature{"tall wall", TerrainCategory::Dense, in(6),
                                               polygon_shape({at(36, 33), at(60, 33), at(60, 34), at(36, 34)})});
        gs.terrain.push_back(area);
        Unit& t = unit_with(gs, Side::B, "Hive Tyrant");
        row_at(t, x_in, 36.5f);
        row_at(unit_with(gs, Side::A, "Aspiring Champion"), 30, 5);
        const UnitId id = t.id;
        to_move_units(gs, Side::B);
        paced(gs, action::StartMove{id, MoveType::Normal, std::nullopt});
        return std::pair<GameState, UnitId>{std::move(gs), id};
    };
    for (const bool rule : {false, true}) {
        SCOPED_TRACE(rule);
        std::vector<Rec> records{A("d166_cowards")};
        if (rule) records.push_back(B("d166_climber", {"Hive Tyrant"}));
        auto [gs, tyrant] = tyrant_battle(records, 20.0f);
        const Model& m = gs.find_unit(tyrant)->models.front();
        const std::string why =
            refusal(gs, Side::B, action::ProposeModelMove{m.id, {Position{m.position.x, m.position.y - in(5.0f), 0.0f}}});
        if (rule) {
            EXPECT_EQ(why, "");
        } else {
            EXPECT_TRUE(has(why, "13.06")) << why;
        }
    }
    // The tall wall: crossed with the rule, then its D6 (on a 1, Battle-shocked).
    for (const int face : {1, 2}) {
        SCOPED_TRACE(face);
        auto [gs, tyrant] = tyrant_battle({B("d166_climber", {"Hive Tyrant"})}, 40.0f);
        propose_all(gs, tyrant, 0.0f, -5.0f);
        paced(gs, action::CommitUnitMove{});
        ASSERT_TRUE(roll_pending(gs)) << describe(gs, *gs.pending);
        EXPECT_EQ(std::get<decision::RollDice>(gs.pending->kind).roll, RollKind::Mobile);
        const std::vector<GameEvent> events = roll(gs, {face});
        const auto rolled = events_of<event::MobileRolled>(events);
        ASSERT_EQ(rolled.size(), 1u);
        EXPECT_EQ(rolled[0].rule, "d166_climber");
        EXPECT_EQ(gs.find_unit(tyrant)->battle_shocked, face == 1);
    }
    {  // The low wall: no roll owed.
        auto [gs, tyrant] = tyrant_battle({B("d166_climber", {"Hive Tyrant"})}, 20.0f);
        propose_all(gs, tyrant, 0.0f, -5.0f);
        paced(gs, action::CommitUnitMove{});
        EXPECT_FALSE(roll_pending(gs));
    }
}

TEST(R13_06_MovingThroughTerrain, AChargeMoveOverATallerFeatureOwesItsD6Too) {
    // Codex's review of PR 117: a record listing "charge" with "taller": "roll" owes its D6 after a charge move as after
    // a Normal one; own decision (D-166 section 5): rolled once the window just after the charge move is closed.
    for (const int face : {1, 2}) {
        SCOPED_TRACE(face);
        GameState gs = build(scenario_with({legionaries()}, {hive_tyrant()}, {B("d166_leaper", {"Hive Tyrant"})}, Side::B));
        TerrainArea area;
        area.name = "ruins";
        area.shape = polygon_shape({at(0, 32), at(60, 32), at(60, 35), at(0, 35)});
        area.features.push_back(TerrainFeature{"tall wall", TerrainCategory::Dense, in(6),
                                               polygon_shape({at(30, 33), at(60, 33), at(60, 34), at(30, 34)})});
        gs.terrain.push_back(area);
        Unit& t = unit_with(gs, Side::B, "Hive Tyrant");
        row_at(t, 39, 36.5f);
        const UnitId tyrant = t.id;
        Unit& l = unit_with(gs, Side::A, "Aspiring Champion");
        row_at(l, 36, 29);
        const UnitId legion = l.id;
        start_game_paced(gs);
        drive(gs, [](const GameState& g) { return deciding<decision::Charge>(g, Side::B); });
        paced(gs, action::DeclareCharge{tyrant});
        for (int i = 0; i < 10 && !roll_pending(gs); ++i) paced(gs, neutral(gs));
        roll(gs, {6, 6});
        paced(gs, action::StartChargeMove{tyrant, {legion}});
        const Model& m = gs.find_unit(tyrant)->models.front();
        // Over the 6" wall at y 33"-34", to 1/2" from the Legionaries (within Engagement Range).
        const Position to{m.position.x, in(29.0f) + in(0.63f) + in(0.5f) + m.base.diameter_mm / 2.0f, 0.0f};
        ASSERT_EQ(refusal(gs, Side::B, action::ProposeModelMove{m.id, {to}}), "");
        paced(gs, action::ProposeModelMove{m.id, {to}});
        paced(gs, action::CommitUnitMove{});
        EXPECT_TRUE(gs.find_unit(tyrant)->turn_flags.made_charge_move);
        while (window_pending(gs)) paced(gs, action::DeclineStratagems{});  // 15.06 Crushing Impact's window
        ASSERT_TRUE(roll_pending(gs)) << describe(gs, *gs.pending);
        EXPECT_EQ(std::get<decision::RollDice>(gs.pending->kind).roll, RollKind::Mobile);
        const std::vector<GameEvent> events = roll(gs, {face});
        const auto rolled = events_of<event::MobileRolled>(events);
        ASSERT_EQ(rolled.size(), 1u);
        EXPECT_EQ(rolled[0].rule, "d166_leaper");
        EXPECT_EQ(gs.find_unit(tyrant)->battle_shocked, face == 1);
    }
}

// ==== M3: surge moves by a rule (21.01, 21.02) ====

TEST(R21_02_SurgeMoves, AModelDestroyedByAnEnemyUnitsShootingAllowsASurgeMoveOfUpToD6) {
    for (const std::string& name : {std::string("d166_blood_surge"), std::string("d166_howl")}) {
        SCOPED_TRACE(name);
        Battle b = battle({B(name)}, 14.0f);  // beyond half range: 5 shots, 5 Termagants left
        start_game_paced(b.gs);
        drive(b.gs, [](const GameState& g) { return deciding<decision::Shoot>(g, Side::A); });
        action::Shoot fire{b.legion, ShootingType::Normal, {}};
        for (const Model& m : b.gs.find_unit(b.legion)->models) {
            if (m.id != b.gs.find_unit(b.legion)->models.front().id) continue;  // one model's boltgun: some Termagants left
            for (std::size_t i = 0; i < m.weapons.size(); ++i) {
                if (m.weapons[i].name == "Boltgun") fire.shots.push_back(ShotDeclaration{m.id, i, 0, b.gants});
            }
        }
        (void)step(b.gs, fire);
        const Faces lethal = [](RollKind k, Side) -> std::optional<int> {
            if (k == RollKind::Hit || k == RollKind::Wound) return 6;
            if (k == RollKind::Save) return 1;
            return std::nullopt;
        };
        const std::vector<GameEvent> shot =
            drive(b.gs, [](const GameState& g) { return deciding<decision::SurgeMove>(g, Side::B) || !g.pending; }, lethal, 200);
        ASSERT_EQ(events_of<event::SurgeMoveTriggered>(shot).size(), 1u)
            << "gants left " << b.gs.find_unit(b.gants)->models.size() << ", events " << shot.size();
        ASSERT_EQ(b.gs.flow.surges.size(), 1u);
        EXPECT_TRUE(b.gs.flow.surges[0].record.has_value());
        EXPECT_EQ(surge_offer_name(b.gs, b.gs.flow.surges[0]), name);
        paced(b.gs, action::StartSurgeMove{b.gants, b.legion});
        roll(b.gs, {4});
        EXPECT_EQ(b.gs.flow.surges[0].distance_in, std::optional<int>(name == "d166_howl" ? 6 : 4));
        const ModelId first = b.gs.find_unit(b.gants)->models.front().id;
        EXPECT_NEAR(max_move_distance_mm(b.gs, first).value(), in(name == "d166_howl" ? 6.0f : 4.0f), 0.01f);
    }
}

TEST(R15_02_CommandReroll, ASurgeMovesDistanceRollIsNeverReRolled) {
    // D-115: 15.02 doesn't list a surge move's distance roll. With records in play its window opens only for a record's
    // re-roll (M168b, D-175: Synaptic Goading), so a player with CP and no such record is offered nothing (code review).
    Battle b = battle({B("d166_blood_surge")}, 14.0f);
    start_game_paced(b.gs);
    drive(b.gs, [](const GameState& g) { return deciding<decision::Shoot>(g, Side::A); });
    action::Shoot fire{b.legion, ShootingType::Normal, {}};
    const Model& first = b.gs.find_unit(b.legion)->models.front();
    for (std::size_t i = 0; i < first.weapons.size(); ++i) {
        if (first.weapons[i].name == "Boltgun") fire.shots.push_back(ShotDeclaration{first.id, i, 0, b.gants});
    }
    (void)step(b.gs, fire);
    const Faces lethal = [](RollKind k, Side) -> std::optional<int> {
        if (k == RollKind::Hit || k == RollKind::Wound) return 6;
        if (k == RollKind::Save) return 1;
        return std::nullopt;
    };
    drive(b.gs, [](const GameState& g) { return deciding<decision::SurgeMove>(g, Side::B) || !g.pending; }, lethal, 200);
    ASSERT_TRUE(deciding<decision::SurgeMove>(b.gs, Side::B));
    b.gs.command_points = {3, 3};
    paced(b.gs, action::StartSurgeMove{b.gants, b.legion});
    roll(b.gs, {4});
    EXPECT_FALSE(window_pending(b.gs));
    EXPECT_EQ(b.gs.flow.surges[0].distance_in, std::optional<int>(4));
}

TEST(AR_SynapticGoading, ASurgeTowardAnObjectiveMarkerIsMeasuredToTheMarkerItself) {
    // Codex review (M168b, D-175 section 10): "as close as possible to the closest objective marker": a Termagant
    // already within the marker's 3" range still moves closer to the 40 mm marker (the range circle measured 0 before
    // and after, so every move was refused); one moving away is refused.
    Battle b = battle({B("d166_blood_surge")}, 14.0f);
    start_game_paced(b.gs);
    drive(b.gs, [](const GameState& g) { return deciding<decision::Shoot>(g, Side::A); });
    action::Shoot fire{b.legion, ShootingType::Normal, {}};
    const Model& shooter = b.gs.find_unit(b.legion)->models.front();
    for (std::size_t i = 0; i < shooter.weapons.size(); ++i) {
        if (shooter.weapons[i].name == "Boltgun") fire.shots.push_back(ShotDeclaration{shooter.id, i, 0, b.gants});
    }
    (void)step(b.gs, fire);
    const Faces lethal = [](RollKind k, Side) -> std::optional<int> {
        if (k == RollKind::Hit || k == RollKind::Wound) return 6;
        if (k == RollKind::Save) return 1;
        return std::nullopt;
    };
    drive(b.gs, [](const GameState& g) { return deciding<decision::SurgeMove>(g, Side::B) || !g.pending; }, lethal, 200);
    ASSERT_TRUE(deciding<decision::SurgeMove>(b.gs, Side::B));
    paced(b.gs, action::StartSurgeMove{b.gants, b.legion});
    roll(b.gs, {4});
    ASSERT_TRUE(b.gs.flow.move.has_value());
    // An objective marker 2.5" north of the last Termagant (within its 3" range), the surge made toward it.
    const Model& m = b.gs.find_unit(b.gants)->models.back();
    ObjectiveArea marker;
    marker.name = "test";
    marker.marker = true;
    marker.centre = Position{m.position.x, m.position.y + in(2.5f), 0.0f};
    marker.diameter_mm = kObjectiveMarkerDiameterMm + 2.0f * kObjectiveMarkerRangeMm;
    b.gs.mission.emplace();
    b.gs.mission->objectives.push_back(marker);
    b.gs.flow.move->toward_objective = 0;
    const auto objective_reason = [&](float dy) {
        const ValidationResult r = validate_action(
            b.gs, Side::B, action::ProposeModelMove{m.id, {Position{m.position.x, m.position.y + in(dy), 0.0f}}, {}});
        return std::any_of(r.reasons.begin(), r.reasons.end(),
                           [](const std::string& x) { return x.find("closer to objective") != std::string::npos; });
    };
    EXPECT_FALSE(objective_reason(0.5f));  // toward the marker
    EXPECT_TRUE(objective_reason(-0.5f));  // away from it
}

TEST(R21_01_Surge, NotOfferedWithoutTheBlocksCondition) {
    // Every save made: no model destroyed, no wound lost.
    Battle b = battle({B("d166_blood_surge")}, 14.0f);
    start_game_paced(b.gs);
    drive(b.gs, [](const GameState& g) { return deciding<decision::Shoot>(g, Side::A); });
    action::Shoot fire{b.legion, ShootingType::Normal, {}};
    for (const Model& m : b.gs.find_unit(b.legion)->models) {
        for (std::size_t i = 0; i < m.weapons.size(); ++i) {
            if (m.weapons[i].name == "Boltgun") fire.shots.push_back(ShotDeclaration{m.id, i, 0, b.gants});
        }
    }
    (void)step(b.gs, fire);
    const Faces saved = [](RollKind k, Side) -> std::optional<int> {
        if (k == RollKind::Hit || k == RollKind::Wound || k == RollKind::Save) return 6;
        return std::nullopt;
    };
    bool offered = false;
    drive(
        b.gs,
        [&offered](const GameState& g) {
            offered = offered || deciding<decision::SurgeMove>(g, Side::B);
            return deciding<decision::Shoot>(g, Side::A) || offered;
        },
        saved);
    EXPECT_FALSE(offered);
}

// ==== M4: a rule's moves ====

TEST(R09_05_NormalMoves, ARulesMoveOfUpToD3Plus3) {
    Battle b = battle({B("d166_pounce")}, 12.0f);
    to_move_units(b.gs);
    paced(b.gs, action::StartMove{b.legion, MoveType::Normal, std::nullopt});
    propose_all(b.gs, b.legion, 0.0f, 5.0f);  // ends 7" from the Termagants
    paced(b.gs, action::CommitUnitMove{});
    ASSERT_TRUE(offers_rule(b.gs, Side::B, "d166_pounce")) << describe(b.gs, *b.gs.pending);
    paced(b.gs, use_rule(b.gs, "d166_pounce", b.gants));
    ASSERT_TRUE(roll_pending(b.gs));
    const std::vector<GameEvent> rolled = roll(b.gs, {4});  // D3 = 2: 5"
    ASSERT_TRUE(b.gs.flow.move.has_value());
    EXPECT_EQ(b.gs.flow.move->rule_move_in, std::optional<int>(5));
}

TEST(R09_05_NormalMoves, ARulesMoveOfAnotherDistanceForAUnitOfSomeKeywordsOrAFallBackWhenEngaged) {
    {  // Unengaged at the end of the Fight phase: up to 6" (the Legionaries are not MOUNTED)
        Battle b = battle({A("d166_pursuit")}, 12.0f);
        start_game_paced(b.gs);
        drive(b.gs, [](const GameState& g) { return offers_rule(g, Side::A, "d166_pursuit"); });
        paced(b.gs, use_rule(b.gs, "d166_pursuit", b.legion));
        ASSERT_TRUE(b.gs.flow.move.has_value()) << describe(b.gs, *b.gs.pending);
        EXPECT_EQ(b.gs.flow.move->type, MoveType::Normal);
        EXPECT_EQ(b.gs.flow.move->rule_move_in, std::optional<int>(6));
    }
    {  // Engaged: a Fall Back move (Ordered Retreat: no hazard rolls)
        Battle b = battle({A("d166_pursuit")}, 1.0f);
        start_game_paced(b.gs);
        drive(b.gs, [](const GameState& g) { return offers_rule(g, Side::A, "d166_pursuit"); });
        ASSERT_TRUE(is_engaged(b.gs, *b.gs.find_unit(b.legion)))
            << "round " << b.gs.flow.battle_round << " turn " << static_cast<int>(turn_side(b.gs)) << " gants "
            << (b.gs.find_unit(b.gants) ? b.gs.find_unit(b.gants)->models.size() : 0u);
        paced(b.gs, use_rule(b.gs, "d166_pursuit", b.legion));
        ASSERT_TRUE(b.gs.flow.move.has_value()) << describe(b.gs, *b.gs.pending);
        EXPECT_EQ(b.gs.flow.move->type, MoveType::FallBack);
        EXPECT_TRUE(b.gs.flow.move->rule_fall_back);
        // Codex's review of PR 117: its rule waits for the move (D-150: resolved before the next rule or window), as a
        // rule's Normal move does.
        EXPECT_TRUE(b.gs.flow.rule_running.has_value());
        EXPECT_EQ(b.gs.flow.move->mode, std::optional<FallBackMode>(FallBackMode::OrderedRetreat));
        const ModelId first = b.gs.find_unit(b.legion)->models.front().id;
        EXPECT_NEAR(max_move_distance_mm(b.gs, first).value(), in(6.0f), 0.01f);
        propose_all(b.gs, b.legion, 0.0f, -4.0f);
        paced(b.gs, action::CommitUnitMove{});
        EXPECT_FALSE(b.gs.find_unit(b.legion)->battle_shocked);
        EXPECT_FALSE(b.gs.flow.rule_running.has_value());  // then its rule is resolved
    }
    {  // M162 (D-168): the Fall Back committed with no model moved (staying engaged would not stand) is not made
        Battle b = battle({A("d166_pursuit")}, 1.0f);
        start_game_paced(b.gs);
        drive(b.gs, [](const GameState& g) { return offers_rule(g, Side::A, "d166_pursuit"); });
        paced(b.gs, use_rule(b.gs, "d166_pursuit", b.legion));
        ASSERT_TRUE(b.gs.flow.move.has_value() && b.gs.flow.move->rule_fall_back) << describe(b.gs, *b.gs.pending);
        const Position before = b.gs.find_unit(b.legion)->models.front().position;
        paced(b.gs, action::CommitUnitMove{});
        EXPECT_FALSE(b.gs.flow.move.has_value());
        EXPECT_FALSE(b.gs.find_unit(b.legion)->turn_flags.fell_back);  // the move was not made
        EXPECT_EQ(b.gs.find_unit(b.legion)->models.front().position, before);
        EXPECT_FALSE(b.gs.flow.rule_running.has_value());  // its rule is resolved
    }
}

TEST(R09_05_NormalMoves, ARulesMoveEndsCloserToTheTriggersUnit) {
    Battle b = battle({B("d166_stalk")}, 12.0f);
    to_move_units(b.gs);
    paced(b.gs, action::StartMove{b.legion, MoveType::Normal, std::nullopt});
    propose_all(b.gs, b.legion, 0.0f, 5.0f);  // ends 7" from the Termagants
    paced(b.gs, action::CommitUnitMove{});
    ASSERT_TRUE(offers_rule(b.gs, Side::B, "d166_stalk")) << describe(b.gs, *b.gs.pending);
    paced(b.gs, use_rule(b.gs, "d166_stalk", b.gants));
    ASSERT_TRUE(b.gs.flow.move.has_value());
    EXPECT_EQ(b.gs.flow.move->toward, std::optional<UnitId>(b.legion));
    const Model& m = b.gs.find_unit(b.gants)->models.back();  // the back rank's
    const std::string away = refusal(b.gs, Side::B, action::ProposeModelMove{m.id, {Position{m.position.x, m.position.y + in(2.0f), 0}}});
    EXPECT_TRUE(has(away, "D-166")) << away;
    EXPECT_TRUE(has(away, "closer")) << away;
    const Model& f = b.gs.find_unit(b.gants)->models.front();  // the front rank's, toward the Legionaries
    EXPECT_EQ(refusal(b.gs, Side::B, action::ProposeModelMove{f.id, {Position{f.position.x, f.position.y - in(2.0f), 0}}}), "");
}

// M203 (D-233, CN4; Codex on PR 204): an ends_move rule's "wholly_within_in" is measured from the rule's models: every
// model of the unit that ended its move wholly within that distance of one of them (D-009).
TEST(D233_Triggers, AnEndsMoveRulesWhollyWithinIsMeasuredFromItsModels) {
    for (const float dy : {5.0f, 6.0f}) {
        SCOPED_TRACE(dy);
        Battle b = battle({B("d233_stalk_wholly")}, 12.0f);
        to_move_units(b.gs);
        paced(b.gs, action::StartMove{b.legion, MoveType::Normal, std::nullopt});
        propose_all(b.gs, b.legion, 0.0f, dy);  // ends 7" (within 8", not wholly) or 6" from the Termagants
        paced(b.gs, action::CommitUnitMove{});
        EXPECT_EQ(offers_rule(b.gs, Side::B, "d233_stalk_wholly"), dy == 6.0f)
            << (b.gs.pending ? describe(b.gs, *b.gs.pending) : std::string("no decision"));
    }
}

// ==== M5: pile-in and consolidation distances ====

TEST(R12_03_PileInMoves, ARuleSetsOrAddsToThePileInAndConsolidationDistances) {
    const auto distance = [](const std::vector<Rec>& records, MoveType type) {
        Battle b = battle(records);
        const FightMoveDistance d = record_fight_move_distance(b.gs, *b.gs.find_unit(b.legion), type);
        return std::max(3, d.base_in) + d.add_in + d.engaged_add_in;
    };
    EXPECT_EQ(distance({B("d166_cowards")}, MoveType::PileIn), 3);
    EXPECT_EQ(distance({A("d166_cruel_hunter")}, MoveType::PileIn), 6);
    EXPECT_EQ(distance({A("d166_cruel_hunter")}, MoveType::Consolidation), 6);
    EXPECT_EQ(distance({A("d166_onslaught")}, MoveType::PileIn), 6);
    EXPECT_EQ(distance({A("d166_onslaught")}, MoveType::Consolidation), 6);
    EXPECT_EQ(distance({A("d166_cruel_hunter"), A("d166_onslaught")}, MoveType::PileIn), 9);
    EXPECT_EQ(distance({B("d166_cruel_hunter")}, MoveType::PileIn), 3);  // another unit's
}

TEST(R12_03_PileInMoves, ThePileInMovesMaximumDistanceInPlay) {
    for (const bool rule : {false, true}) {
        SCOPED_TRACE(rule);
        Battle b = battle({rule ? A("d166_cruel_hunter") : B("d166_cowards")}, 1.0f);
        start_game_paced(b.gs);
        drive(b.gs, [](const GameState& g) { return deciding<decision::PileIn>(g, Side::A); });
        GameAction start{action::EndPileIns{}};
        for (const GameAction& a : legal_actions(b.gs, Side::A)) {
            const auto* x = std::get_if<action::StartPileIn>(&a);
            if (x != nullptr && x->unit == b.legion) start = a;
        }
        ASSERT_TRUE(std::holds_alternative<action::StartPileIn>(start));
        paced(b.gs, start);
        ASSERT_TRUE(deciding<decision::MoveModels>(b.gs, Side::A)) << describe(b.gs, *b.gs.pending);
        const ModelId first = b.gs.find_unit(b.legion)->models.front().id;
        EXPECT_NEAR(max_move_distance_mm(b.gs, first).value(), in(rule ? 6.0f : 3.0f), 0.01f);
    }
}

TEST(R11_04_ChargeMove, AMoveThroughBlockReadForEachMoveItLists) {
    Battle b = battle({A("d166_walker")}, 5.0f);
    const Unit& l = *b.gs.find_unit(b.legion);
    const Unit& g = *b.gs.find_unit(b.gants);
    for (const MoveType t : {MoveType::Normal, MoveType::Advance, MoveType::FallBack}) {
        const RecordMovePass pass = record_move_pass(b.gs, l, l.models.front(), t);
        EXPECT_TRUE(pass.any());
        EXPECT_TRUE(pass.passes_model(g, g.models.front()));
        EXPECT_TRUE(pass.desperate_escape_passed);
    }
    EXPECT_FALSE(record_move_pass(b.gs, l, l.models.front(), MoveType::Charge).any());  // not listed
    EXPECT_FALSE(record_move_pass(b.gs, g, g.models.front(), MoveType::Normal).any());   // another unit's
}

TEST(R12_03_PileInMoves, AStratagemsPileInDistanceUntilTheEndOfThePhase) {
    Battle b = battle({A("d166_bloodlust", {})}, 1.0f);
    start_game_paced(b.gs);
    b.gs.command_points = {3, 3};
    Stratagem lust{};
    for (const Stratagem s : faction_stratagems(b.gs, Side::A)) {
        if (stratagem_label(b.gs, s) == "d166_bloodlust") lust = s;
    }
    const auto offered = [lust](const GameState& g) {
        if (!g.pending || g.pending->side != Side::A) return false;
        for (const GameAction& a : legal_actions(g, Side::A)) {
            const auto* u = std::get_if<action::UseStratagem>(&a);
            if (u != nullptr && u->stratagem == lust) return true;
        }
        return false;
    };
    drive(b.gs, offered);
    action::UseStratagem use{};
    for (const GameAction& a : legal_actions(b.gs, Side::A)) {
        const auto* u = std::get_if<action::UseStratagem>(&a);
        if (u != nullptr && u->stratagem == lust && u->unit == std::optional<UnitId>(b.legion) && !u->discount) use = *u;
    }
    ASSERT_EQ(use.stratagem, lust);
    paced(b.gs, use);
    const FightMoveDistance pile = record_fight_move_distance(b.gs, *b.gs.find_unit(b.legion), MoveType::PileIn);
    EXPECT_EQ(pile.base_in, 6);
    const FightMoveDistance cons = record_fight_move_distance(b.gs, *b.gs.find_unit(b.legion), MoveType::Consolidation);
    EXPECT_EQ(cons.base_in + cons.add_in, 6);
}

// ==== M6: Desperate Escape forced, hazard rolls modified, Remain Stationary instead ====

TEST(R09_07_FallBackMoves, AnEngagedEnemysRuleForcesDesperateEscapeTests) {
    Battle b = battle({B("d166_cowards")}, 1.0f);
    to_move_units(b.gs);
    const action::StartMove ordered{b.legion, MoveType::FallBack, FallBackMode::OrderedRetreat};
    EXPECT_FALSE(legal(b.gs, Side::A, ordered));
    EXPECT_TRUE(legal(b.gs, Side::A, action::StartMove{b.legion, MoveType::FallBack, FallBackMode::DesperateEscape}));
    const std::string why = refusal(b.gs, Side::A, ordered);
    EXPECT_TRUE(has(why, "app 09.07.01 (D-166)")) << why;
    EXPECT_TRUE(has(why, "d166_cowards")) << why;
    EXPECT_EQ(desperate_escape_modifier(b.gs, *b.gs.find_unit(b.legion)), 0);
    b.gs.find_unit(b.legion)->battle_shocked = true;
    EXPECT_EQ(desperate_escape_modifier(b.gs, *b.gs.find_unit(b.legion)), -1);
}

TEST(R09_07_FallBackMoves, ABattleShockedUnitsHazardRollOf3Fails) {
    Battle b = battle({B("d166_cowards")}, 1.0f);
    to_move_units(b.gs);
    b.gs.find_unit(b.legion)->battle_shocked = true;
    paced(b.gs, action::StartMove{b.legion, MoveType::FallBack, FallBackMode::DesperateEscape});
    ASSERT_TRUE(roll_pending(b.gs));
    const std::vector<GameEvent> events = roll(b.gs, {3, 3, 4, 4, 4});
    const auto made = events_of<event::HazardRollsMade>(events);
    ASSERT_EQ(made.size(), 1u);
    EXPECT_EQ(made[0].rolls.mortal_wounds, 2);  // the two 3s, each -1
}

TEST(R09_07_FallBackMoves, MonstersAreNotForced) {
    Json scenario = scenario_with({legionaries()}, {hive_tyrant()}, {A("d166_cowards")}, Side::B);
    GameState gs = build(scenario);
    Unit& t = unit_with(gs, Side::B, "Hive Tyrant");
    Unit& l = unit_with(gs, Side::A, "Aspiring Champion");
    row_at(t, 20, 30, +1);
    row_below(l, t.models.front(), 1.0f);
    const UnitId tyrant = t.id;
    start_game_paced(gs);
    drive(gs, [](const GameState& g) { return move_units_of(g, 1, Side::B); });
    EXPECT_TRUE(legal(gs, Side::B, action::StartMove{tyrant, MoveType::FallBack, FallBackMode::OrderedRetreat}));
}

TEST(D172_OneOrMore, AnEnemyUnitEngagedWithTwoUnitsWithTheAbilityGetsOneRoll) {
    // M166 (D-172, Codex on PR 123): Grasping Tendrils' "within Engagement Range of one or more units from your army
    // with this ability ... you can roll one D6": one use however many of them; without "one_or_more" (D-166's) one each.
    for (const bool one : {false, true}) {
        SCOPED_TRACE(one);
        const std::string rule = one ? "d172_tendrils" : "d166_tendrils";
        Battle b = battle({B(rule, {"Termagants", "Hive Tyrant"})}, 1.0f, {}, {hive_tyrant()});
        Unit& tyrant = unit_with(b.gs, Side::B, "Hive Tyrant");
        row_below(tyrant, b.gs.find_unit(b.legion)->models.front(), 1.0f);
        to_move_units(b.gs);
        paced(b.gs, action::StartMove{b.legion, MoveType::FallBack, FallBackMode::OrderedRetreat});
        ASSERT_TRUE(offers_rule(b.gs, Side::B, rule)) << describe(b.gs, *b.gs.pending);
        std::size_t uses = 0;
        for (const GameAction& a : legal_actions(b.gs, Side::B)) {
            const auto* u = std::get_if<action::UseRule>(&a);
            if (u != nullptr && record_name(b.gs, u->record) == rule) ++uses;
        }
        EXPECT_EQ(uses, one ? 1u : 2u);
    }
}

TEST(R09_04_RemainStationary, OnA3PlusAnEnemyUnitSelectedToFallBackRemainsStationaryInstead) {
    for (const int face : {2, 3}) {
        SCOPED_TRACE(face);
        Battle b = battle({B("d166_tendrils")}, 1.0f);
        to_move_units(b.gs);
        const Position before = b.gs.find_unit(b.legion)->models.front().position;
        paced(b.gs, action::StartMove{b.legion, MoveType::FallBack, FallBackMode::OrderedRetreat});
        ASSERT_TRUE(offers_rule(b.gs, Side::B, "d166_tendrils")) << describe(b.gs, *b.gs.pending);
        paced(b.gs, use_rule(b.gs, "d166_tendrils", b.gants));
        ASSERT_TRUE(roll_pending(b.gs));
        const std::vector<GameEvent> events = roll(b.gs, {face});
        if (face >= 3) {
            EXPECT_EQ(events_of<event::UnitRemainedStationary>(events).size(), 1u);
            EXPECT_FALSE(b.gs.flow.move.has_value());
            EXPECT_TRUE(b.gs.find_unit(b.legion)->phase_flags.selected_to_move);
            EXPECT_EQ(b.gs.find_unit(b.legion)->models.front().position, before);
            // Its player's only unit: the Movement phase ends.
            EXPECT_NE(phase_of(b.gs.flow.stage), Phase::Movement) << describe(b.gs, *b.gs.pending);
        } else {
            ASSERT_TRUE(b.gs.flow.move.has_value());
            EXPECT_EQ(b.gs.flow.move->type, MoveType::FallBack);
        }
    }
}
