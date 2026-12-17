// M159 (D-165): the triggers of batch 4.2 (D-163's T1-T13) and the steps they run (K1-K6): has fought, destroys an enemy
// unit or model, a model of this unit destroyed, an enemy unit destroyed near the rule's unit, set up (from reserves, with
// Deep Strike, disembarking), a charge declared and a Charge move ended, selected to Advance or Fall Back, 08.03's
// Battle-shock step, the Reinforcements step (app 09.02.03), a test taken, targeted by an enemy unit, the fight-on-death
// variants; dice pools, a roll or a test for each unit of a filter, the healing forms, a test as a gate, a table whose
// rows are effects and a unit's Battle-shock ended. Test-only records: tests/data/rules/d165_*.json.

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
#include "core/rules/characteristics.hpp"
#include "core/rules/leadership.hpp"
#include "core/rules/record_effects.hpp"
#include "core/rules/record_stratagems.hpp"
#include "core/serialization/engine_json.hpp"
#include "core/serialization/json.hpp"
#include "core/state/game_state.hpp"
#include "core/state/queries.hpp"
#include "core/state/reserves.hpp"
#include "core/state/rule_record.hpp"
#include "core/state/rule_uses.hpp"
#include "core/state/triggered_rules.hpp"
#include "support/army_rules_helpers.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::test;
using Json = nlohmann::json;

namespace {

const std::vector<std::string> kRecords{
    "d165_bloodied", "d165_blooded",  "d165_trophy",   "d165_headhunter", "d165_vengeance", "d165_witness",
    "d165_arrival",  "d165_war_cry",  "d165_impact",   "d165_swift",      "d165_terror",    "d165_reinforce",
    "d165_resolve",  "d165_pact",     "d165_pact_rider", "d165_targeted", "d165_last_stand", "d165_frenzy",
    "d165_carnage",  "d165_shockwave", "d165_regrowth", "d165_omen",       "d165_rally",      "d165_echo",
    "d165_resolve_army", "d165_shaken", "d165_last_bearer", "d165_last_rites"};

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

// The record files given, for side A's Legionaries or side B's Termagants (by the side named), with none of the stock
// lists' records: Legionaries (side A) and two Termagants units (side B), the first Termagants' row at (20", 30"), the
// Legionaries' row `gap_in`" below it, the second Termagants far away at (40", 40").
struct Battle {
    GameState gs;
    UnitId legion;
    UnitId gants;
    UnitId gants2;
};

Battle battle(const std::vector<std::pair<Side, std::string>>& records, float gap_in = 12.0f) {
    Json scenario = small_battle({legionaries()}, {termagants(10.0f), termagants(40.0f)});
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
    for (const auto& [side, name] : records) {
        add_test_record(scenario, side, name, {side == Side::A ? "Legionaries" : "Termagants"});
    }
    Battle b{build(scenario), {}, {}, {}};
    Unit& t = unit_with(b.gs, Side::B, "Termagants");
    Unit& a = unit_with(b.gs, Side::A, "Aspiring Champion");
    row_at(t, 20, 30, +1);
    row_below(a, t.models.front(), gap_in);
    b.legion = a.id;
    b.gants = t.id;
    for (Unit& u : b.gs.units) {
        if (u.side == Side::B && u.id != t.id) b.gants2 = u.id;
    }
    row_at(*b.gs.find_unit(b.gants2), 40, 40, +1);
    return b;
}

std::uint32_t record_index(const GameState& gs, const std::string& name) {
    for (std::uint32_t i = 0; i < gs.army_rules->records.size(); ++i) {
        if (record_name(gs, i) == name) return i;
    }
    throw std::logic_error("no record " + name);
}

// The neutral answer, paced: a window declined, a pre-battle ability skipped, a unit remaining stationary, every other
// decision its first listed answer (rolls: made with the dice given).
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

// The face each roll is made with (by its kind and its roller), or none for the state's own dice.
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

// Neutral answers, paced, until `stop(gs)`; the events of every answer.
template <typename Stop>
std::vector<GameEvent> drive(GameState& gs, Stop stop, const Faces& faces = {}, int guard = 1200) {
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

auto at_phase(Side side, Phase phase, int round) {
    return [side, phase, round](const GameState& g) {
        return g.flow.battle_round == round && turn_side(g) == side && phase_of(g.flow.stage) == phase;
    };
}

std::vector<std::string> rules_used(const std::vector<GameEvent>& events) {
    std::vector<std::string> out;
    for (const event::RuleUsed& e : events_of<event::RuleUsed>(events)) out.push_back(e.rule);
    return out;
}

// The wounds the unit's models have left (a Legionary has 2: one mortal wound removes no model).
int wounds_left(const Unit& unit) {
    int total = 0;
    for (const Model& m : unit.models) total += m.wounds_remaining;
    return total;
}

std::size_t used(const std::vector<GameEvent>& events, const std::string& rule) {
    const std::vector<std::string> u = rules_used(events);
    return static_cast<std::size_t>(std::count(u.begin(), u.end(), rule));
}

// The attacker's hits and wounds are all 6s, the defender's saves all 1s: every attack inflicts its damage.
const Faces kLethal = [](RollKind k, Side) -> std::optional<int> {
    if (k == RollKind::Hit || k == RollKind::Wound) return 6;
    if (k == RollKind::Save) return 1;
    return std::nullopt;
};
// Every hit and wound succeeds, every save too: no damage.
const Faces kSaved = [](RollKind k, Side) -> std::optional<int> {
    if (k == RollKind::Hit || k == RollKind::Wound || k == RollKind::Save) return 6;
    return std::nullopt;
};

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

// Side A's Shoot step: the Legionaries fire their boltguns at the first Termagants (left with `models` models); the
// events from the Shoot action until the Shoot decision is back (or `stop`).
std::vector<GameEvent> shoot(Battle& b, std::size_t models, const Faces& faces) {
    b.gs.find_unit(b.gants)->models.resize(models);
    start_game_paced(b.gs);
    drive(b.gs, [](const GameState& g) { return deciding<decision::Shoot>(g, Side::A); });
    std::vector<GameEvent> events = step(b.gs, fire(b.gs, b.legion, "Boltgun", b.gants));
    std::vector<GameEvent> rest = drive(
        b.gs, [](const GameState& g) { return deciding<decision::Shoot>(g, Side::A) || deciding<decision::Shoot>(g, Side::B); },
        faces);
    events.insert(events.end(), rest.begin(), rest.end());
    return events;
}

// Side A's Fight phase: the Legionaries 1" below the first Termagants (left with `models` models), charged this turn
// (Fights First, 12.04); the events from their selection to fight until the next Fight-phase decision of the step.
std::vector<GameEvent> fight(Battle& b, std::size_t models, const Faces& faces) {
    b.gs.find_unit(b.gants)->models.resize(models);
    start_game_paced(b.gs);
    const UnitId unit = b.legion;
    for (int i = 0; i < 1200 && !deciding<decision::SelectUnitToFight>(b.gs, Side::A); ++i) {
        if (b.gs.flow.stage == Stage::Charge && turn_side(b.gs) == Side::A) b.gs.find_unit(unit)->turn_flags.fights_first = true;
        (void)step(b.gs, neutral(b.gs));
    }
    EXPECT_TRUE(deciding<decision::SelectUnitToFight>(b.gs, Side::A)) << describe(b.gs, *b.gs.pending);
    std::vector<GameEvent> events = step(b.gs, action::SelectToFight{b.legion, FightType::Normal});
    std::vector<GameEvent> rest = drive(
        b.gs,
        [](const GameState& g) {
            return deciding<decision::SelectUnitToFight>(g, Side::A) || deciding<decision::SelectUnitToFight>(g, Side::B) ||
                   deciding<decision::Consolidate>(g, Side::A) || deciding<decision::PileIn>(g, Side::B) ||
                   g.flow.stage == Stage::EndOfFightPhase || phase_of(g.flow.stage) != Phase::Fight;
        },
        faces);
    events.insert(events.end(), rest.begin(), rest.end());
    return events;
}

std::string refusal(const Json& record) {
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
                 {{"kind", "datasheet_ability"}, {"datasheet", "d165-test-0099"}, {"name", "Probe"}, {"hash", "fnv1a64:d165000000000099"}}},
                {"effects", Json::array({std::move(effect)})}};
}

}  // namespace

// ==== The record format (the parser) ====

TEST(D165_Reader, TheTestRecordsReadAndWriteBack) {
    std::map<std::string, RuleRecord> rec;
    for (const std::string& name : kRecords) {
        SCOPED_TRACE(name);
        rec.emplace(name, test_record(name));
        EXPECT_EQ(Json(rec.at(name)), read_json_file(repo_root() / "tests/data/rules" / (name + ".json")));
    }
    const RecordOn& blooded = *rec.at("d165_blooded").effects[0].trigger;
    EXPECT_EQ(blooded.on, (std::vector<RecordTrigger>{RecordTrigger::HasShot, RecordTrigger::HasFought}));
    ASSERT_TRUE(blooded.destroyed_units.has_value());
    EXPECT_EQ(blooded.destroyed_units->keywords, (std::vector<std::string>{"INFANTRY"}));
    EXPECT_EQ(rec.at("d165_headhunter").effects[0].trigger->victim->types, (std::vector<std::string>{"Termagants"}));
    EXPECT_EQ(rec.at("d165_arrival").effects[0].trigger->how, (std::vector<RecordSetUp>{RecordSetUp::Reserves}));
    EXPECT_EQ(rec.at("d165_swift").effects[0].trigger->moves, (std::vector<MoveType>{MoveType::Advance, MoveType::FallBack}));
    const RecordOn& resolve = *rec.at("d165_resolve").effects[0].trigger;
    EXPECT_EQ(resolve.battle_shock_tests, std::optional<bool>(true));
    EXPECT_EQ(resolve.passed, std::optional<bool>(false));
    const RecordOn& rider = *rec.at("d165_pact_rider").effects[0].trigger;
    EXPECT_EQ(rider.passed, std::optional<bool>(true));
    EXPECT_EQ(rider.result_at_least, 7);
    const RecordEffect& pact = rec.at("d165_pact").effects[0];
    ASSERT_EQ(pact.step_gate.size(), 3u);
    EXPECT_FALSE(pact.step_gate[0].has_value());
    EXPECT_TRUE(pact.step_gate[1]->passed);
    EXPECT_FALSE(pact.step_gate[2]->passed);
    const auto& terror = std::get<RecordBattleShockStep>(rec.at("d165_terror").effects[0].blocks[0]);
    EXPECT_EQ(terror.add, -1);
    EXPECT_TRUE(terror.no_other_tests);
    const auto& last_stand = std::get<RecordFightOnDeath>(rec.at("d165_last_stand").effects[0].blocks[0]);
    EXPECT_FALSE(last_stand.roll);
    EXPECT_TRUE(last_stand.melee);
    const auto& frenzy = std::get<RecordFightOnDeath>(rec.at("d165_frenzy").effects[0].blocks[0]);
    ASSERT_EQ(frenzy.modifiers.size(), 1u);
    EXPECT_EQ(frenzy.modifiers[0].add, 1);
    const auto& pool = std::get<RecordPool>(rec.at("d165_carnage").effects[0].steps[1]);
    EXPECT_EQ(pool.per, RecordPoolPer::ModelEngaged);
    EXPECT_EQ(pool.units, RecordUnits::Selected);
    EXPECT_TRUE(std::get<RecordSelect>(rec.at("d165_carnage").effects[0].steps[0]).units.engaged);
    const auto& wave = std::get<RecordRollStep>(rec.at("d165_shockwave").effects[0].steps[0]);
    EXPECT_EQ(wave.units, RecordUnits::Filter);
    EXPECT_EQ(wave.filter.within_in, 6);
    EXPECT_EQ(wave.success->units, RecordUnits::Each);
    EXPECT_TRUE(std::get<RecordHeal>(rec.at("d165_regrowth").effects[0].steps[0]).all);
    const RecordEffect& omen = rec.at("d165_omen").effects[0];
    const auto& table = std::get<RecordRollStep>(omen.steps[0]);
    ASSERT_EQ(table.table.size(), 2u);
    EXPECT_TRUE(table.table[0].mortal_wounds.has_value());
    EXPECT_FALSE(table.table[1].mortal_wounds.has_value());
    EXPECT_EQ(table.table[1].option, 1u);  // numbered among the rows of blocks, from 1
    EXPECT_EQ(omen.block_option, (std::vector<std::uint32_t>{1}));
    EXPECT_EQ(std::get<RecordEndBattleShock>(rec.at("d165_rally").effects[0].steps[1]).units, RecordUnits::Subject);
}

TEST(D165_Reader, MalformedTriggersAndStepsAreRefusedWithTheirReason) {
    const auto triggered = [](Json on, Json do_, std::string who = "unit") {
        return one_effect({{"when", std::move(on)}, {"who", who}, {"do", std::move(do_)}});
    };
    const Json cp = Json::array({{{"cp", 1}}});
    const Json start = {{"on", "start_of_phase"}, {"phase", "command"}, {"player", "self"}};
    const std::vector<std::pair<Json, std::string>> cases{
        {triggered({{"on", "has_shot"}, {"victim", {{"keywords", {"INFANTRY"}}}}}, cp), "\"victim\" is a destroys trigger's"},
        {triggered({{"on", "destroys_unit"}, {"victim", {{"side", "enemy"}}}}, cp), "a victim is an enemy unit or model of keywords"},
        {triggered({{"on", "start_of_turn"}, {"if", {{"destroyed", {{"units", {{"keywords", {"X"}}}}}}}}}, cp),
         "\"destroyed\" is a has_shot or has_fought trigger's"},
        {triggered({{"on", "has_fought"}, {"if", {{"destroyed", {{"units", {{"side", "enemy"}}}}}}}}, cp),
         "the enemy units or models destroyed are of keywords"},
        {triggered({{"on", "has_shot"}, {"how", {"reserves"}}}, cp), "\"how\" is a set_up trigger's"},
        {triggered({{"on", "set_up"}, {"how", {"teleport"}}}, cp), "a set-up is \"reserves\", \"deep_strike\" or \"disembark\""},
        {triggered({{"on", "has_shot"}, {"tests", "battle_shock"}}, cp), "\"tests\" is a test_taken trigger's"},
        {triggered({{"on", "test_taken"}, {"tests", "toughness"}}, cp), "\"tests\" is \"battle_shock\" or \"leadership\""},
        {triggered({{"on", "has_shot"}, {"by", {{"keywords", {"X"}}}}}, cp), "\"by\" is a targeted trigger's"},
        {triggered({{"on", "targeted"}, {"by", {{"side", "enemy"}}}}, cp), "\"by\" is the attacking unit's"},
        {triggered({{"on", "selected_to_move"}, {"phase", "shooting"}}, cp), "selected to move in the Movement phase"},
        {triggered({{"on", "has_shot"}, {"if", {{"passed", true}}}}, cp), "\"passed\" is a test_taken or rule_used trigger's"},
        {triggered({{"on", "test_taken"}, {"if", {{"passed", true}, {"result_at_least", 7}}}}, cp),
         "\"result_at_least\" is a passed test's, the rule_used trigger's"},
        {triggered({{"on", "set_up"}, {"units", {{"within_in", 6}}}}, cp), "measures nothing"},
        {triggered({{"on", {"has_shot", "set_up"}}}, cp), "a list of triggers is selected_to_shoot and selected_to_fight"},
        {triggered(start, {{{"if_test", {{"passed", true}}}, {"cp", 1}}}), "\"if_test\" reads an earlier test step"},
        {triggered(start, {{{"test", {{"kind", "leadership"}}}}, {{"if_test", {{"passed", false}, {"result_at_least", 7}}}, {"cp", 1}}}),
         "\"result_at_least\" is a passed test's"},
        {triggered(start, {{{"pool", {{"dice", 3}, {"per", "model"}, {"on", 4}}}}}), "a pool has its \"dice\" (N) or one \"per\""},
        {triggered(start, {{{"pool", {{"per", "squad"}, {"on", 4}}}}}), "\"per\" is \"model\", \"model_engaged\" or \"wound_remaining\""},
        {triggered(start, {{{"pool", {{"per", "model_engaged"}, {"on", 4}, {"units", "subject"}}}}}),
         "a pool per model engaged counts the rule's models"},
        {triggered(start, {{{"pool", {{"dice", 3}, {"on", 4}}}}}), "a pool names the units suffering its mortal wounds"},
        {triggered(start, {{{"pool", {{"dice", 3}, {"on", 4}, {"units", "selected"}}}}}), "follows a select step"},
        {triggered(start, {{{"mortal_wounds", {{"dice", 1}, {"units", "selected"}}}}}), "follows a select step"},
        {triggered(start, {{{"end_battle_shock", "selected"}}}), "follows a select step"},
        {triggered(start, {{{"pool", {{"dice", 3}, {"on", 7}}}}}), "a D6's success is 2-6"},
        {triggered(start, {{{"roll", {{"on", 4}, {"units", {{"side", "enemy"}, {"within_in", 6}}}, {"do", {{{"cp", 1}}}}}}}}),
         "a roll for each unit inflicts mortal wounds"},
        {triggered(start, {{{"roll", {{"on", 4}, {"units", {{"side", "enemy"}, {"within_in", 6}}},
                                      {"do", {{{"mortal_wounds", {{"dice", 1}, {"units", "selected"}}}}}}}}}}),
         "inflicts its mortal wounds on the unit rolled for"},
        {triggered(start, {{{"mortal_wounds", {{"dice", 1}, {"units", "selected"}, {"from", "trigger"}}}}}),
         "\"from\": \"trigger\" measures a filter's"},
        {triggered(start, {{{"heal", {{"dice", "all"}, {"return_models", true}}}}}), "\"all\" lost wounds are regained by each"},
        {triggered(start, {{{"heal", {{"dice", 1}, {"one_model", true}, {"return_models", true}}}}}), "\"one_model\" regains wounds"},
        {triggered(start, {{{"heal", {{"dice", 1}, {"units", "trigger"}}}}}), "a heal's \"units\" is \"selected\""},
        {triggered(start, {{{"heal", {{"dice", 1}, {"units", "selected"}}}}}), "follows the effect's one selection"},
        {triggered(start, {{{"end_battle_shock", {{"side", "enemy"}}}}}), "\"end_battle_shock\" is \"selected\", \"subject\" or \"trigger\""},
        {triggered(start, {{{"select", {{"units", {{"side", "enemy"}, {"own", true}}}, {"count", 1}}}}}), "\"own\" goes with \"selected\""},
        {triggered(start, {{{"select", {{"units", {{"hit", true}, {"psychic", true}}}}}}}), "is_unit_trigger"},
        {triggered({{"on", "destroyed"}, {"units", {{"side", "enemy"}}}}, {{{"mortal_wounds", {{"dice", 1}, {"units", "trigger"}}}}}),
         "trigger"},
        {triggered({{"on", "reinforcements_step"}, {"player", "self"}}, cp, "army"), "accepted"},
        {one_effect({{"who", "unit"}, {"do", {{{"battle_shock_step", {{"subtract", 1}}}}}}}), "battle_shock_step block is an aura's only block"},
        {one_effect({{"who", "unit"}, {"do", {{{"fight_on_death", {{"roll", false}, {"on", 4}}}}}}}),
         "a fight on death with no roll has no \"on\""},
        {one_effect({{"who", "unit"}, {"do", {{{"fight_on_death", {{"on", 4}, {"modifiers", {{{"add", 1}}}}}}}}}}),
         "a fight on death's modifier is for a unit of a filter"},
        {one_effect({{"who", "unit"}, {"do", {{{"fight_on_death", {{"on", 4}, {"modifiers", {{{"add", 1}, {"if", {{"battle_shocked", true}}}}}}}}}}}}),
         "of the unit's keywords"},
    };
    for (const auto& [record, reason] : cases) {
        SCOPED_TRACE(record.dump());
        const std::string why = refusal(record);
        if (reason == "accepted") {
            EXPECT_EQ(why, "accepted");
        } else {
            EXPECT_NE(why, "accepted");
        }
        if (reason != "is_unit_trigger" && reason != "trigger") {
            EXPECT_NE(why.find(reason), std::string::npos) << why;
        }
    }
}

// ==== T1, T2: has fought; destroys an enemy unit or model; "if those attacks destroyed ..." ====

TEST(D165_HasFought, EachTimeThisUnitHasFoughtItsRulesResolve) {
    Battle b = battle({{Side::A, "d165_bloodied"}, {Side::A, "d165_blooded"}, {Side::A, "d165_trophy"}, {Side::A, "d165_headhunter"}},
                      1.0f);
    const std::vector<GameEvent> events = fight(b, 10, kSaved);
    EXPECT_EQ(used(events, "d165_bloodied"), 1u);
    EXPECT_EQ(used(events, "d165_blooded"), 0u);  // no unit destroyed
    EXPECT_EQ(used(events, "d165_trophy"), 0u);
    EXPECT_EQ(used(events, "d165_headhunter"), 0u);
}

TEST(D165_Destroys, EachModelAndTheUnitDestroyedByTheseAttacksTriggerItsRules) {
    Battle b = battle({{Side::A, "d165_bloodied"}, {Side::A, "d165_blooded"}, {Side::A, "d165_trophy"}, {Side::A, "d165_headhunter"}},
                      1.0f);
    const std::vector<GameEvent> events = fight(b, 3, kLethal);
    ASSERT_EQ(events_of<event::UnitDestroyed>(events).size(), 1u);
    EXPECT_EQ(used(events, "d165_bloodied"), 1u);
    EXPECT_EQ(used(events, "d165_blooded"), 1u);     // those attacks destroyed an INFANTRY unit
    EXPECT_EQ(used(events, "d165_trophy"), 1u);      // this unit destroyed an INFANTRY unit
    EXPECT_EQ(used(events, "d165_headhunter"), 3u);  // each Termagant destroyed by one of its models
    // 05.04.04: the rules triggered by a destroyed model or unit resolve once the attacks are resolved; has fought after.
    const std::vector<std::string> order = rules_used(events);
    const auto first = [&order](const std::string& n) { return std::find(order.begin(), order.end(), n) - order.begin(); };
    EXPECT_LT(first("d165_trophy"), first("d165_bloodied"));
    EXPECT_LT(first("d165_headhunter"), first("d165_bloodied"));
}

TEST(D165_Destroys, AVictimOfAnotherKindTriggersNothing) {
    Json headhunter = read_json_file(repo_root() / "tests/data/rules/d165_headhunter.json");
    headhunter["effects"][0]["when"]["victim"] = {{"keywords", {"CHARACTER"}}};
    Json trophy = read_json_file(repo_root() / "tests/data/rules/d165_trophy.json");
    trophy["effects"][0]["when"]["victim"] = {{"keywords", {"MONSTER"}}};
    EXPECT_EQ(refusal(headhunter), "accepted");
    EXPECT_EQ(refusal(trophy), "accepted");
    Battle b = battle({}, 1.0f);
    // The records' filters, read on the victims directly.
    const RuleRecord h = parse_rule_record(headhunter, "h");
    const RuleRecord t = parse_rule_record(trophy, "t");
    const Unit& gants = *b.gs.find_unit(b.gants);
    EXPECT_FALSE(record_model_matches(*h.effects[0].trigger->victim, gants, gants.models.front()));
    EXPECT_FALSE(record_unit_matches(b.gs, *t.effects[0].trigger->victim, Side::A, gants));
    const RuleRecord h0 = test_record("d165_headhunter");
    const RuleRecord t0 = test_record("d165_trophy");
    EXPECT_TRUE(record_model_matches(*h0.effects[0].trigger->victim, gants, gants.models.front()));
    EXPECT_TRUE(record_unit_matches(b.gs, *t0.effects[0].trigger->victim, Side::A, gants));
}

TEST(D165_HasShot, ThoseAttacksDestroyedAUnitAndTheTargetWasTargeted) {
    Battle b = battle({{Side::A, "d165_blooded"}, {Side::B, "d165_targeted"}});
    const std::vector<GameEvent> events = shoot(b, 2, kLethal);
    ASSERT_EQ(events_of<event::UnitDestroyed>(events).size(), 1u);
    EXPECT_EQ(used(events, "d165_blooded"), 1u);
    EXPECT_EQ(used(events, "d165_targeted"), 1u);  // the Termagants' rule: targeted by an INFANTRY unit
    const auto targeted = events_of<event::RuleUsed>(events);
    const auto it = std::find_if(targeted.begin(), targeted.end(), [](const event::RuleUsed& e) { return e.rule == "d165_targeted"; });
    ASSERT_NE(it, targeted.end());
    EXPECT_EQ(it->side, Side::B);
    EXPECT_EQ(it->unit, std::optional<UnitId>(b.gants));
}

TEST(D165_HasShot, NoUnitDestroyedNoRule) {
    Battle b = battle({{Side::A, "d165_blooded"}});
    const std::vector<GameEvent> events = shoot(b, 10, kSaved);
    EXPECT_EQ(used(events, "d165_blooded"), 0u);
}

// ==== T3, T4: a model of this unit destroyed; an enemy unit destroyed within 6" ====

TEST(D165_ModelDestroyed, EachModelOfTheUnitDestroyed) {
    Battle b = battle({{Side::B, "d165_vengeance"}});
    start_game_paced(b.gs);
    drive(b.gs, [](const GameState& g) { return deciding<decision::Shoot>(g, Side::A); });
    std::vector<GameEvent> events = step(b.gs, fire(b.gs, b.legion, "Boltgun", b.gants));
    // Every hit and wound roll a 6, the first two saves 1s and the rest 6s: two Termagants destroyed.
    for (int i = 0; i < 200 && !deciding<decision::Shoot>(b.gs, Side::A); ++i) {
        const auto* r = std::get_if<decision::RollDice>(&b.gs.pending->kind);
        std::vector<GameEvent> e;
        if (r != nullptr && r->roll == RollKind::Save) {
            std::vector<int> faces(static_cast<std::size_t>(roll_dice_info(b.gs)->dice), 6);
            faces[0] = 1;
            faces[1] = 1;
            ScriptedDice dice{faces};
            e = apply_action_paced(b.gs, decider(b.gs), neutral(b.gs), dice);
        } else {
            e = step(b.gs, neutral(b.gs), kLethal);
        }
        events.insert(events.end(), e.begin(), e.end());
    }
    EXPECT_EQ(b.gs.find_unit(b.gants)->models.size(), 8u);
    EXPECT_EQ(used(events, "d165_vengeance"), 2u);
}

TEST(D165_ModelDestroyed, AUnitDestroyedByTheAttacksResolvesNoneOfItsRules) {
    // Own decision (D-150): a rule whose unit left the battlefield while it waited is not resolved; the last model is the
    // unit destroyed (app 05.04.06), which no model_destroyed rule is about.
    Battle b = battle({{Side::B, "d165_vengeance"}});
    const std::vector<GameEvent> events = shoot(b, 3, kLethal);
    ASSERT_EQ(events_of<event::UnitDestroyed>(events).size(), 1u);
    EXPECT_EQ(used(events, "d165_vengeance"), 0u);
}

TEST(D165_ModelDestroyed, AStratagemIsOfferedForEveryModelButTheLast) {
    // Own decision: the models of a unit these casualties destroy are its unit destroyed (D-150's destroyed), for a
    // stratagem as for a rule: its window is not opened, though its TARGET (the second Termagants) is still there.
    for (const bool wiped : {false, true}) {
        SCOPED_TRACE(wiped);
        Battle b = battle({{Side::B, "d165_last_rites"}});
        b.gs.find_unit(b.gants)->models.resize(wiped ? 3 : 10);
        start_game_paced(b.gs);
        drive(b.gs, [](const GameState& g) { return deciding<decision::Shoot>(g, Side::A); });
        b.gs.command_points = {2, 2};
        (void)step(b.gs, fire(b.gs, b.legion, "Boltgun", b.gants));
        int windows = 0;
        for (int i = 0; i < 300 && !deciding<decision::Shoot>(b.gs, Side::A); ++i) {
            if (window_pending(b.gs) && window_info(b.gs)->timing == WindowTiming::AfterModelDestroyed) {
                EXPECT_EQ(b.gs.pending->side, Side::B);
                ++windows;
            }
            const auto* r = std::get_if<decision::RollDice>(&b.gs.pending->kind);
            if (r != nullptr && r->roll == RollKind::Save && !wiped) {
                // The first two saves 1s and the rest 6s: two Termagants destroyed.
                std::vector<int> faces(static_cast<std::size_t>(roll_dice_info(b.gs)->dice), 6);
                faces[0] = 1;
                faces[1] = 1;
                ScriptedDice dice{faces};
                (void)apply_action_paced(b.gs, decider(b.gs), neutral(b.gs), dice);
            } else {
                (void)step(b.gs, neutral(b.gs), kLethal);
            }
        }
        if (wiped) {
            const Unit* gants = b.gs.find_unit(b.gants);
            EXPECT_TRUE(gants == nullptr || is_destroyed(*gants));
            EXPECT_EQ(windows, 0);
        } else {
            EXPECT_EQ(b.gs.find_unit(b.gants)->models.size(), 8u);
            EXPECT_EQ(windows, 2);  // one for each Termagant destroyed
        }
    }
}

TEST(D165_Destroyed, AnEnemyUnitDestroyedWithinRangeOfTheRulesUnit) {
    for (const float gap : {5.0f, 8.0f}) {
        SCOPED_TRACE(gap);
        Battle b = battle({{Side::A, "d165_witness"}}, gap);
        const std::vector<GameEvent> events = shoot(b, 1, kLethal);
        ASSERT_EQ(events_of<event::UnitDestroyed>(events).size(), 1u);
        EXPECT_EQ(used(events, "d165_witness"), gap < 6.0f ? 1u : 0u);
    }
}

// ==== T6, T7: a charge declared, a Charge move ended; selected to Advance or Fall Back ====

TEST(R11_02_DeclareCharge, EachTimeThisUnitDeclaresAChargeItsRulesResolveBeforeTheChargeRoll) {
    Battle b = battle({{Side::A, "d165_war_cry"}, {Side::A, "d165_impact"}}, 5.0f);
    start_game_paced(b.gs);
    drive(b.gs, [](const GameState& g) { return deciding<decision::Charge>(g, Side::A); });
    std::vector<GameEvent> events = step(b.gs, action::DeclareCharge{b.legion});
    EXPECT_EQ(used(events, "d165_war_cry"), 1u);
    ASSERT_TRUE(roll_pending(b.gs)) << describe(b.gs, *b.gs.pending);
    EXPECT_EQ(std::get<decision::RollDice>(b.gs.pending->kind).roll, RollKind::Charge);
    Always six{6};
    (void)apply_action_paced(b.gs, Side::A, action::RollDice{RollKind::Charge, b.legion}, six);
    if (window_pending(b.gs)) (void)step(b.gs, action::DeclineStratagems{});  // 15.02 Command Re-roll's window
    (void)step(b.gs, action::StartChargeMove{b.legion, {b.gants}});
    for (const Model& m : std::vector<Model>(b.gs.find_unit(b.legion)->models)) {
        const Position s = *move_start_position(b.gs, m.id);
        (void)step(b.gs, action::ProposeModelMove{m.id, {Position{s.x, s.y + in(4.0f), 0.0f}}});
    }
    events = step(b.gs, action::CommitUnitMove{});
    EXPECT_EQ(used(events, "d165_impact"), 1u);
    // Its selection is of the enemy units within its Engagement Range: the Termagants charged.
    ASSERT_TRUE(deciding<decision::SelectRuleTargets>(b.gs, Side::A)) << describe(b.gs, *b.gs.pending);
    EXPECT_EQ(legal_actions(b.gs, Side::A), (std::vector<GameAction>{action::SelectRuleTargets{{b.gants}}}));
    const std::size_t before = b.gs.find_unit(b.gants)->models.size();
    events = drive(b.gs, [](const GameState& g) { return !g.flow.rule_running && !g.flow.rule_queue.size(); });
    EXPECT_EQ(b.gs.find_unit(b.gants)->models.size(), before - 1);  // 1 mortal wound on a 1-wound model
}

TEST(R09_02_MoveUnits, SelectedToAdvanceOrFallBackTriggersItsRulesAndANormalMoveDoesNot) {
    for (const MoveType type : {MoveType::Advance, MoveType::Normal}) {
        Battle b = battle({{Side::A, "d165_swift"}});
        start_game_paced(b.gs);
        drive(b.gs, [](const GameState& g) { return deciding<decision::MoveUnits>(g, Side::A); });
        const std::vector<GameEvent> events = step(b.gs, action::StartMove{b.legion, type, std::nullopt});
        EXPECT_EQ(used(events, "d165_swift"), type == MoveType::Advance ? 1u : 0u);
    }
}

// ==== T5: set up from reserves (a Deep Strike set-up is one too) ====

TEST(R20_04_IngressMove, ASetUpFromReservesTriggersItsRulesAndADeepStrikeSetUpIsOneToo) {
    Json scenario = read_json_file(repo_root() / "tests/data/scenarios/m110_reserves_44x30.json");
    scenario["army_rules"] = {{"A", {{"rules", Json::array()}}}, {"B", {{"rules", Json::array()}}}};
    add_test_record(scenario, Side::A, "d165_arrival", {"Intercessor Squad", "Chaos Terminator Squad"});
    // The same rule for a set-up by disembarking only: neither unit triggers it.
    Json disembark = read_json_file(repo_root() / "tests/data/rules/d165_arrival.json");
    disembark["effects"][0]["when"]["how"] = {"disembark"};
    disembark["source"]["name"] = "Arrival by transport";
    disembark["source"]["datasheet"] = "d165-test-0098";
    const RuleRecord r = parse_rule_record(disembark, "d165_disembark");
    scenario["army_rules"]["A"]["rules"].push_back(Json(InventoryRule{
        r.key, "d165_disembark", r.hash, {"Intercessor Squad", "Chaos Terminator Squad"}, RuleStatus::Record, "D-148: by its record"}));
    scenario["army_rules"]["records"].push_back(r.json);
    GameState gs = build(scenario);
    start_game_paced(gs);
    drive(gs, [](const GameState& g) {
        return g.flow.battle_round == 2 && g.flow.stage == Stage::MoveUnits && deciding<decision::MoveUnits>(g, Side::A);
    });
    // Each unit's models in a line from (x0, y0), 1.5" apart along y (M110's placements).
    const auto line = [&gs](UnitId id, float x0, float y0, float dx, float dy) {
        const Unit* u = find_in_reserves(gs, id);
        action::DeployUnit a{id, {}};
        for (std::size_t i = 0; i < u->models.size(); ++i) {
            const float k = static_cast<float>(i);
            a.models.push_back(ModelPlacement{u->models[i].id, at(x0 + dx * k, y0 + dy * k), 0.0f});
        }
        return a;
    };
    std::vector<GameEvent> events = step(gs, line(UnitId{2}, 40.0f, 8.0f, 0.0f, 1.5f));  // the east edge's 6"
    ASSERT_EQ(events_of<event::UnitArrived>(events).size(), 1u);
    EXPECT_EQ(used(events, "d165_arrival"), 1u);
    EXPECT_EQ(used(events, "d165_disembark"), 0u);
    events = drive(gs, [](const GameState& g) { return deciding<decision::MoveUnits>(g, Side::A) && !g.flow.rule_running; });
    events = step(gs, line(UnitId{3}, 17.0f, 12.0f, 2.0f, 0.0f));  // the middle: Deep Strike (24.09)
    ASSERT_EQ(events_of<event::UnitArrived>(events).size(), 1u);
    EXPECT_TRUE(events_of<event::UnitArrived>(events).front().deep_strike);
    EXPECT_EQ(used(events, "d165_arrival"), 1u);  // "reserves" holds for a Deep Strike set-up (D-165)
    EXPECT_EQ(used(events, "d165_disembark"), 0u);
    EXPECT_TRUE(set_up_listed({RecordSetUp::Reserves}, RecordSetUp::DeepStrike));
    EXPECT_FALSE(set_up_listed({RecordSetUp::DeepStrike}, RecordSetUp::Reserves));
    EXPECT_FALSE(set_up_listed({RecordSetUp::Reserves}, RecordSetUp::Disembark));
}

// ==== T9: the Reinforcements step (app 09.02.03: during the Move Units step) ====

TEST(D165_Reinforcements, AtTheStartOfTheMoveUnitsStepOfItsPlayersTurn) {
    Battle b = battle({{Side::A, "d165_reinforce"}});
    std::vector<GameEvent> events = start_game_paced(b.gs);
    const std::vector<GameEvent> rest = drive(b.gs, at_phase(Side::B, Phase::Movement, 1));
    events.insert(events.end(), rest.begin(), rest.end());
    EXPECT_EQ(used(events, "d165_reinforce"), 1u);  // side A's Move Units step, not side B's
    const auto e = events_of<event::RuleUsed>(events);
    EXPECT_EQ(e.front().side, Side::A);
    EXPECT_FALSE(e.front().unit.has_value());  // the army's rule
}

// ==== T8, T10: 08.03's Battle-shock step; a test taken ====

namespace {

// The Legionaries 3" below the Termagants and one model short of Starting Strength (not Below Half-strength).
Battle shocked_battle(const std::vector<std::pair<Side, std::string>>& records) {
    Battle b = battle(records, 3.0f);
    b.gs.find_unit(b.legion)->models.pop_back();
    return b;
}

}  // namespace

TEST(R08_03_BattleShockStep, AnAurasUnitsBelowStartingStrengthTakeATestWithItsModifier) {
    for (const bool with : {true, false}) {
        SCOPED_TRACE(with);
        Battle b = with ? shocked_battle({{Side::B, "d165_terror"}}) : shocked_battle({});
        start_game_paced(b.gs);
        const auto shock = [](const GameState& g) {
            const auto* r = g.pending ? std::get_if<decision::RollDice>(&g.pending->kind) : nullptr;
            return (r != nullptr && r->roll == RollKind::BattleShock) || at_phase(Side::A, Phase::Movement, 1)(g);
        };
        drive(b.gs, shock);
        if (!with) {
            EXPECT_TRUE(at_phase(Side::A, Phase::Movement, 1)(b.gs));  // 4 of 5: not Below Half-strength
            continue;
        }
        ASSERT_TRUE(roll_pending(b.gs));
        EXPECT_EQ(std::get<decision::RollDice>(b.gs.pending->kind).unit, b.legion);
        EXPECT_TRUE(b.gs.find_unit(b.legion)->phase_flags.no_other_battle_shock_tests);
        const BattleShockStepRule rule = battle_shock_step_rule(b.gs, *b.gs.find_unit(b.legion));
        EXPECT_TRUE(rule.holds);
        EXPECT_EQ(rule.add, -1);
        ScriptedDice dice{4, 3};  // 7 - 1 = 6: passed against Ld 6+
        const auto events = apply_action_paced(b.gs, Side::A, action::RollDice{RollKind::BattleShock, b.legion}, dice);
        const auto rolled = events_of<event::BattleShockRolled>(events);
        ASSERT_EQ(rolled.size(), 1u);
        EXPECT_EQ(rolled[0].roll.leadership.modifier, -1);
        EXPECT_FALSE(rolled[0].roll.becomes_battle_shocked);
        // Out of the aura: no test.
        Battle far = shocked_battle({{Side::B, "d165_terror"}});
        Unit& legion = *far.gs.find_unit(far.legion);
        for (Model& m : legion.models) m.position.y -= in(10.0f);
        EXPECT_FALSE(battle_shock_step_rule(far.gs, legion).holds);
    }
}

TEST(D165_TestTaken, AFailedBattleShockTestTriggersItsRulesAndAPassedOneDoesNot) {
    for (const int face : {1, 6}) {
        SCOPED_TRACE(face);
        Battle b = shocked_battle({{Side::B, "d165_terror"}, {Side::A, "d165_resolve"}});
        start_game_paced(b.gs);
        drive(b.gs, [](const GameState& g) {
            const auto* r = g.pending ? std::get_if<decision::RollDice>(&g.pending->kind) : nullptr;
            return r != nullptr && r->roll == RollKind::BattleShock;
        });
        Always dice{face};
        const auto events = apply_action_paced(b.gs, Side::A, action::RollDice{RollKind::BattleShock, b.legion}, dice);
        EXPECT_EQ(used(events, "d165_resolve"), face == 1 ? 1u : 0u);
        EXPECT_EQ(b.gs.find_unit(b.legion)->battle_shocked, face == 1);
    }
}

TEST(D165_TestTaken, AnArmysRuleReadsItsTestsKindAndOutcome) {
    // "who": "army" names the rule's subject; its trigger's unit and outcome are read as a unit's rule's.
    for (const int face : {1, 6}) {
        SCOPED_TRACE(face);
        Battle b = shocked_battle({{Side::B, "d165_terror"}, {Side::A, "d165_resolve_army"}});
        start_game_paced(b.gs);
        drive(b.gs, [](const GameState& g) {
            const auto* r = g.pending ? std::get_if<decision::RollDice>(&g.pending->kind) : nullptr;
            return r != nullptr && r->roll == RollKind::BattleShock;
        });
        Always dice{face};
        const auto events = apply_action_paced(b.gs, Side::A, action::RollDice{RollKind::BattleShock, b.legion}, dice);
        EXPECT_EQ(used(events, "d165_resolve_army"), face == 1 ? 1u : 0u);
    }
}

TEST(D165_TestTaken, ItsRulesReadTheUnitAsTheTestLeftIt) {
    // A rule's failed Battle-shock test leaves its unit battle-shocked before test_taken's rules are found (01.07).
    for (const int face : {1, 6}) {
        SCOPED_TRACE(face);
        Battle b = battle({{Side::A, "d165_shaken"}});
        start_game_paced(b.gs);
        drive(b.gs, [](const GameState& g) {
            const auto* r = g.pending ? std::get_if<decision::RollDice>(&g.pending->kind) : nullptr;
            return r != nullptr && r->roll == RollKind::RuleTest;
        });
        Always dice{face};
        std::vector<GameEvent> events = apply_action_paced(b.gs, Side::A, action::RollDice{RollKind::RuleTest, b.legion}, dice);
        std::vector<GameEvent> rest = drive(b.gs, [](const GameState& g) {
            const auto* r = g.pending ? std::get_if<decision::RollDice>(&g.pending->kind) : nullptr;
            return (r != nullptr && r->roll == RollKind::BattleShock) || at_phase(Side::A, Phase::Movement, 1)(g);
        });
        events.insert(events.end(), rest.begin(), rest.end());
        EXPECT_EQ(b.gs.find_unit(b.legion)->battle_shocked, face == 1);
        EXPECT_EQ(used(events, "d165_shaken"), face == 1 ? 1u : 0u);  // its rider, only once the unit is shocked
    }
}

// ==== T11, K4: a test as a gate, and a rider reading the rule's own test ====

TEST(D165_TestGate, AStepGatedOnTheEffectsTestRunsOnlyForItsOutcome) {
    for (const int face : {6, 1}) {
        SCOPED_TRACE(face);
        Battle b = battle({{Side::A, "d165_pact"}, {Side::A, "d165_pact_rider"}});
        start_game_paced(b.gs);
        drive(b.gs, [](const GameState& g) {
            const auto* r = g.pending ? std::get_if<decision::RollDice>(&g.pending->kind) : nullptr;
            return r != nullptr && r->roll == RollKind::RuleTest;
        });
        const int cp = b.gs.command_points[0];
        const int wounds = wounds_left(*b.gs.find_unit(b.legion));
        Always dice{face};
        std::vector<GameEvent> events = apply_action_paced(b.gs, Side::A, action::RollDice{RollKind::RuleTest, b.legion}, dice);
        std::vector<GameEvent> rest = drive(b.gs, at_phase(Side::A, Phase::Movement, 1));
        events.insert(events.end(), rest.begin(), rest.end());
        const auto tests = events_of<event::RuleTestTaken>(events);
        ASSERT_EQ(tests.size(), 1u);
        EXPECT_EQ(tests[0].roll.success, face == 6);
        // Passed (12): 1CP, and the rider (its result 7 or more): 1CP more. Failed: 1 mortal wound, no CP.
        EXPECT_EQ(used(events, "d165_pact_rider"), face == 6 ? 1u : 0u);
        EXPECT_EQ(events_of<event::MortalWoundsInflicted>(events).empty(), face == 6);
        EXPECT_EQ(b.gs.command_points[0] - cp >= 2, face == 6);
        EXPECT_EQ(wounds_left(*b.gs.find_unit(b.legion)), face == 6 ? wounds : wounds - 1);
    }
}

TEST(D165_RuleUsed, ARuleTriggeredByARulesUseTriggersNoRuleItself) {
    // d165_echo's second effect triggers on its own rule's use: it resolves once, after the first effect, and its own
    // use triggers nothing (no loop).
    Battle b = battle({{Side::A, "d165_echo"}});
    const int cp = b.gs.command_points[0];
    std::vector<GameEvent> events = start_game_paced(b.gs);
    std::vector<GameEvent> rest = drive(b.gs, at_phase(Side::A, Phase::Movement, 1));
    events.insert(events.end(), rest.begin(), rest.end());
    EXPECT_EQ(used(events, "d165_echo"), 2u);
    EXPECT_GE(b.gs.command_points[0] - cp, 2);
}

TEST(D165_EndBattleShock, APassedTestEndsTheUnitsBattleShock) {
    for (const int face : {6, 1}) {
        SCOPED_TRACE(face);
        Battle b = battle({{Side::A, "d165_rally"}});
        b.gs.find_unit(b.legion)->battle_shocked = true;
        start_game_paced(b.gs);
        drive(b.gs, [](const GameState& g) {
            const auto* r = g.pending ? std::get_if<decision::RollDice>(&g.pending->kind) : nullptr;
            return r != nullptr && r->roll == RollKind::RuleTest;
        });
        Always dice{face};
        std::vector<GameEvent> events = apply_action_paced(b.gs, Side::A, action::RollDice{RollKind::RuleTest, b.legion}, dice);
        EXPECT_EQ(b.gs.find_unit(b.legion)->battle_shocked, face != 6);
        EXPECT_EQ(events_of<event::BattleShockEnded>(events).size(), face == 6 ? 1u : 0u);
    }
}

// ==== T13: the fight-on-death variants ====

TEST(D165_FightOnDeath, NoRollAMeleeOnlyBlockAndAModifierByKeyword) {
    Battle b = battle({{Side::B, "d165_last_stand"}});
    const Unit& gants = *b.gs.find_unit(b.gants);
    const std::optional<RecordFightOnDeathInForce> melee = record_fight_on_death(b.gs, gants, true);
    ASSERT_TRUE(melee.has_value());
    EXPECT_EQ(melee->on, 0);  // no roll
    EXPECT_FALSE(record_fight_on_death(b.gs, gants, false).has_value());  // "destroyed by a melee attack" only
    Battle f = battle({{Side::B, "d165_frenzy"}});
    const std::optional<RecordFightOnDeathInForce> frenzy = record_fight_on_death(f.gs, *f.gs.find_unit(f.gants), false);
    ASSERT_TRUE(frenzy.has_value());
    EXPECT_EQ(frenzy->on, 3);  // 4+, +1 for an INFANTRY unit
}

TEST(D165_FightOnDeath, AModelWithNoRollFightsWithoutADie) {
    Battle b = battle({{Side::B, "d165_last_stand"}}, 1.0f);
    b.gs.find_unit(b.legion)->models.resize(1);  // the Aspiring Champion alone: some Termagants are left (D-153)
    const std::vector<GameEvent> events = fight(b, 10, kLethal);
    ASSERT_NE(b.gs.find_unit(b.gants), nullptr);
    EXPECT_TRUE(events_of<event::FightOnDeathRolled>(events).empty());  // no die
    // The Termagants destroyed in the Fight step fight before they are removed (app 05.04.05): their unit is forced to
    // fight next (12.08), its dead models still in play.
    const auto batches = events_of<event::AttackBatchesGathered>(events);
    const bool fought = std::any_of(batches.begin(), batches.end(), [&b](const event::AttackBatchesGathered& e) {
        return e.attacker == b.gants;
    });
    EXPECT_TRUE(fought || !b.gs.flow.fighting_dead.empty()) << describe(b.gs, *b.gs.pending);
}

TEST(D165_FightOnDeath, AUnitWipedOutByOneBatchStillFightsOnDeath) {
    // The passive rule is read on the unit as it was before the batch's casualties: its source models are the dead.
    Battle b = battle({{Side::B, "d165_last_stand"}}, 1.0f);
    const std::vector<GameEvent> events = fight(b, 2, kLethal);
    EXPECT_FALSE(events_of<event::UnitDestroyed>(events).empty());  // both Termagants destroyed (D-153: fired once)
    const auto batches = events_of<event::AttackBatchesGathered>(events);
    const bool fought = std::any_of(batches.begin(), batches.end(), [&b](const event::AttackBatchesGathered& e) {
        return e.attacker == b.gants;
    });
    EXPECT_TRUE(fought || b.gs.flow.fighting_dead.size() == 2u) << describe(b.gs, *b.gs.pending);
}

TEST(D165_FightOnDeath, ABearersRuleHoldsForItsOwnDeath) {
    // "who": "this_model": the rule is read for the dying model (each Termagant its own bearer), not the unit as a whole.
    Battle b = battle({{Side::B, "d165_last_bearer"}}, 1.0f);
    b.gs.find_unit(b.legion)->models.resize(1);  // the Aspiring Champion alone: some Termagants are left (D-153)
    const std::vector<GameEvent> events = fight(b, 10, kLethal);
    ASSERT_NE(b.gs.find_unit(b.gants), nullptr);
    EXPECT_TRUE(events_of<event::FightOnDeathRolled>(events).empty());  // no die
    const auto batches = events_of<event::AttackBatchesGathered>(events);
    const bool fought = std::any_of(batches.begin(), batches.end(), [&b](const event::AttackBatchesGathered& e) {
        return e.attacker == b.gants;
    });
    EXPECT_TRUE(fought || !b.gs.flow.fighting_dead.empty()) << describe(b.gs, *b.gs.pending);
}

// ==== K1, K2, K3, K6: a pool, a roll for each unit, a heal, a table whose rows are effects ====

TEST(D165_Pool, ADiePerModelEngagedAndAMortalWoundPerSuccess) {
    Battle b = battle({{Side::A, "d165_carnage"}}, 1.0f);
    const Faces faces = [](RollKind k, Side s) -> std::optional<int> {
        if (k == RollKind::RuleRoll || k == RollKind::RuleMortalWounds) return 4;
        return kSaved(k, s);
    };
    const std::vector<GameEvent> events = fight(b, 10, faces);
    EXPECT_EQ(used(events, "d165_carnage"), 1u);
    const auto rolled = events_of<event::RuleDiceRolled>(events);
    ASSERT_FALSE(rolled.empty());
    EXPECT_EQ(rolled.front().dice.size(), 5u);  // each of the five Legionaries is within Engagement Range of them
    EXPECT_EQ(rolled.front().mortal_wounds, 5);  // every 4+ a mortal wound
}

TEST(D165_RollEach, ADieForEachEnemyUnitWithinRangeAndItsMortalWoundsOnThatUnit) {
    Battle b = battle({{Side::A, "d165_shockwave"}}, 5.0f);
    start_game_paced(b.gs);
    const auto rolling = [](const GameState& g) {
        const auto* r = g.pending ? std::get_if<decision::RollDice>(&g.pending->kind) : nullptr;
        return (r != nullptr && r->roll == RollKind::RuleRoll) || deciding<decision::Shoot>(g, Side::A);
    };
    drive(b.gs, rolling);
    ASSERT_TRUE(roll_pending(b.gs)) << describe(b.gs, *b.gs.pending);
    EXPECT_EQ(std::get<decision::RollDice>(b.gs.pending->kind).unit, b.gants);  // only the Termagants within 6"
    const std::size_t before = b.gs.find_unit(b.gants)->models.size();
    Always five{5};
    (void)apply_action_paced(b.gs, Side::A, action::RollDice{RollKind::RuleRoll, b.gants}, five);
    drive(b.gs, [](const GameState& g) { return deciding<decision::Shoot>(g, Side::A); });
    EXPECT_EQ(b.gs.find_unit(b.gants)->models.size(), before - 1);
    EXPECT_EQ(b.gs.find_unit(b.gants2)->models.size(), 10u);
}

TEST(D165_Heal, AllLostWoundsAreRegained) {
    Battle b = battle({{Side::A, "d165_regrowth"}});
    Model& champion = b.gs.find_unit(b.legion)->models.front();
    const int full = champion.wounds_remaining;
    champion.wounds_remaining = 1;
    start_game_paced(b.gs);
    drive(b.gs, at_phase(Side::A, Phase::Movement, 1));
    EXPECT_EQ(b.gs.find_unit(b.legion)->models.front().wounds_remaining, full);
}

TEST(D165_Table, ARowOfBlocksHoldsAsTheEffectsOptionForItsDuration) {
    for (const int face : {5, 2}) {
        SCOPED_TRACE(face);
        Battle b = battle({{Side::A, "d165_omen"}});
        start_game_paced(b.gs);
        drive(b.gs, [](const GameState& g) {
            const auto* r = g.pending ? std::get_if<decision::RollDice>(&g.pending->kind) : nullptr;
            return r != nullptr && r->roll == RollKind::RuleRoll;
        });
        const Unit& legion = *b.gs.find_unit(b.legion);
        const int oc = model_objective_control(b.gs, legion, legion.models.front()).value;
        const int wounds = wounds_left(legion);
        Always dice{face};
        (void)apply_action_paced(b.gs, Side::A, action::RollDice{RollKind::RuleRoll, b.legion}, dice);
        drive(b.gs, at_phase(Side::A, Phase::Movement, 1));
        const Unit& after = *b.gs.find_unit(b.legion);
        EXPECT_EQ(model_objective_control(b.gs, after, after.models.front()).value, face >= 4 ? oc + 1 : oc);
        EXPECT_EQ(wounds_left(after), face >= 4 ? wounds : wounds - 1);  // 1-3: a mortal wound
        drive(b.gs, at_phase(Side::B, Phase::Movement, 1));
        const Unit& later = *b.gs.find_unit(b.legion);
        EXPECT_EQ(model_objective_control(b.gs, later, later.models.front()).value, oc);  // for the turn
    }
}

// ==== The new state: written only when set, read back ====

TEST(D165_Json, TheNewStateRoundTripsAndIsOmittedWhenUnset) {
    TriggeredRule r{1, 0, Side::A, UnitId{3}, {}, {}};
    EXPECT_FALSE(Json(r).contains("about"));
    r.about = UnitId{7};
    EXPECT_EQ(Json(r).at("about"), 7);
    EXPECT_EQ(Json(r).get<TriggeredRule>(), r);
    UnitPhaseFlags f;
    EXPECT_FALSE(Json(f).contains("no_other_battle_shock_tests"));
    f.no_other_battle_shock_tests = true;
    EXPECT_EQ(Json(f).get<UnitPhaseFlags>(), f);
    AttackFlow a;
    EXPECT_FALSE(Json(a).contains("destroyed"));
    a.destroyed.push_back(AttackVictim{UnitId{2}, Model{}});
    EXPECT_EQ(Json(a).get<AttackFlow>(), a);
    StratagemWindow w{WindowTiming::AfterSetUp, std::nullopt, UnitId{2}, 0, {}, {}, {}};
    EXPECT_FALSE(Json(w).contains("how"));
    w.how = RecordSetUp::DeepStrike;
    w.battle_shock = true;
    w.passed = false;
    EXPECT_EQ(Json(w).at("how"), "deep_strike");
    EXPECT_EQ(Json(w).get<StratagemWindow>(), w);
    RuleResolution res;
    EXPECT_FALSE(Json(res).contains("test_passed"));
    res.success = true;
    res.test_passed = true;
    res.test_result = 9;
    res.healed_model = ModelId{4};
    EXPECT_EQ(Json(res).get<RuleResolution>(), res);
    for (const WindowTiming t : {WindowTiming::AfterFighting, WindowTiming::AfterDestroys, WindowTiming::AfterDestroysModel,
                                 WindowTiming::AfterModelDestroyed, WindowTiming::AfterSetUp, WindowTiming::AfterChargeDeclared,
                                 WindowTiming::AfterSelectedToMove, WindowTiming::StartOfMoveUnits, WindowTiming::AfterTest,
                                 WindowTiming::AfterTargeted}) {
        EXPECT_EQ(Json(t).get<WindowTiming>(), t);
    }
}

// ==== With army rules off nothing triggers ====

TEST(D165_Off, WithoutRecordsInPlayNoTriggerFires) {
    Battle b = battle({}, 1.0f);
    const std::vector<GameEvent> events = fight(b, 3, kLethal);
    EXPECT_TRUE(rules_used(events).empty());
    EXPECT_TRUE(b.gs.rule_effects.empty());
    EXPECT_FALSE(b.gs.flow.rule_running.has_value());
}

TEST(D165_Reader, ARuleFiredMidMoveHasNoMoveStep) {
    // Another unit's move or charge is under way at these triggers: a rule's move would be nested in it.
    for (const std::string on : {"selected_to_move", "declares_charge", "ends_charge_move", "test_taken"}) {
        SCOPED_TRACE(on);
        const Json record = one_effect({{"when", {{"on", on}}}, {"who", "unit"},
                                        {"do", Json::array({Json{{"move", {{"type", "normal"}, {"up_to", 3}}}}})}});
        EXPECT_NE(refusal(record).find("has no move step"), std::string::npos) << refusal(record);
    }
    const Json set_up = one_effect({{"when", {{"on", "set_up"}}}, {"who", "unit"},
                                       {"do", Json::array({Json{{"move", {{"type", "normal"}, {"up_to", 3}}}}})}});
    EXPECT_EQ(refusal(set_up), "accepted");  // a set-up is over when its rules resolve
}

TEST(D165_Reader, ATableOfBlocksIsTheEffectsOneChoiceWhicheverStepComesFirst) {
    // The table's rows and a choice's options share the blocks' options: neither order is read.
    const Json table = {{"roll", {{"table", {{{"from", 1}, {"to", 3}, {"do", {{{"modify", {{"value", "Sv"}, {"improve", 1}}}}}}},
                                             {{"from", 4}, {"to", 6}, {"do", {{{"modify", {{"value", "OC"}, {"add", 1}}}}}}}}}}}};
    const Json choose = {{"choose", Json::array({Json::array({{{"modify", {{"value", "Ld"}, {"improve", 1}}}}}),
                                                 Json::array({{{"modify", {{"value", "M"}, {"add", 1}}}}})})}};
    const Json start = {{"on", "start_of_phase"}, {"phase", "command"}, {"player", "self"}};
    for (const Json& steps : {Json::array({table, choose}), Json::array({choose, table})}) {
        SCOPED_TRACE(steps.dump());
        const std::string why = refusal(one_effect({{"when", start}, {"who", "unit"}, {"for", "turn"}, {"do", steps}}));
        EXPECT_NE(why.find("the effect's one choice"), std::string::npos) << why;
    }
    const std::string alone = refusal(one_effect({{"when", start}, {"who", "unit"}, {"for", "turn"}, {"do", Json::array({table})}}));
    EXPECT_EQ(alone, "accepted");
}

TEST(D165_Reader, AStratagemNearTheTriggerUnitIsReadAtAMomentWithOne) {
    // A stratagem's TARGET is measured to units on the battlefield. M159 (D-165, own decision): not at a destroyed
    // moment, whose unit has left it; M168 (D-174): there too, measured to the destroyed unit's last model as it was
    // (Reclaim Biomass). Never at a has_shot moment.
    Json millennia = read_json_file(repo_root() / "data/rules/chaos_chaos_space_marines/millennia_of_experience.json");
    millennia["when"] = Json{{"on", "destroyed"}, {"player", "opponent"}, {"units", {{"side", "enemy"}}}};
    EXPECT_EQ(refusal(millennia), "accepted");
    millennia["when"] = Json{{"on", "has_shot"}, {"phase", "shooting"}, {"player", "opponent"}, {"units", {{"side", "enemy"}}}};
    EXPECT_NE(refusal(millennia).find("\"near_trigger_unit\""), std::string::npos) << refusal(millennia);
    millennia["target"].erase("near_trigger_unit");
    EXPECT_EQ(refusal(millennia), "accepted");
}

// ==== A stratagem's steps on the enemy unit its WHEN names ("trigger") ====

TEST(D165_StratagemTrigger, AStratagemsMortalWoundsGoToTheEnemyUnitThatEndedItsMove) {
    // The stock Millennia of Experience with its move replaced by 1 mortal wound on "trigger": the enemy unit that ended
    // its move within 8" (the Termagants, 13" away, move 6" closer).
    Json scenario = with_stock_rules(small_battle({legionaries()}, {termagants()}));
    for (Json& r : scenario["army_rules"]["records"]) {
        if (r.at("source").value("wahapedia", "") == "000008961007") {
            r["effects"] = Json::array({{{"do", Json::array({{{"mortal_wounds", {{"dice", 1}, {"units", "trigger"}}}}})}}});
        }
    }
    scenario["first_turn"] = "B";
    GameState gs = build(scenario);
    Unit& t = unit_with(gs, Side::B, "Termagants");
    Unit& a = unit_with(gs, Side::A, "Aspiring Champion");
    row_at(t, 20, 30, +1);
    row_below(a, t.models.front(), 13.0f);
    const UnitId gants = t.id;
    const UnitId legion = a.id;
    start_game_paced(gs);
    drive(gs, [](const GameState& g) { return deciding<decision::MoveUnits>(g, Side::B); });
    gs.command_points = {2, 2};
    Stratagem millennia{};
    for (const Stratagem s : faction_stratagems(gs, Side::A)) {
        if (stratagem_label(gs, s) == "MILLENNIA OF EXPERIENCE") millennia = s;
    }
    ASSERT_FALSE(is_core_stratagem(millennia));
    (void)step(gs, action::StartMove{gants, MoveType::Normal, std::nullopt});
    for (const Model& m : std::vector<Model>(gs.find_unit(gants)->models)) {
        (void)step(gs, action::ProposeModelMove{m.id, {Position{m.position.x, m.position.y - in(6.0f), 0.0f}}});
    }
    (void)step(gs, action::CommitUnitMove{});
    ASSERT_TRUE(window_pending(gs) && gs.pending->side == Side::A) << describe(gs, *gs.pending);
    const std::size_t before = gs.find_unit(gants)->models.size();
    std::vector<GameEvent> events = step(gs, action::UseStratagem{millennia, legion, std::nullopt});
    std::vector<GameEvent> rest = drive(gs, [](const GameState& g) { return !g.flow.rule_running && g.flow.rule_queue.empty(); });
    events.insert(events.end(), rest.begin(), rest.end());
    EXPECT_EQ(gs.find_unit(gants)->models.size(), before - 1);
    EXPECT_EQ(gs.find_unit(legion)->models.size(), 5u);
}
