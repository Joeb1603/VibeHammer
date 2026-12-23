// M174 (D-187): psychic levels, tokens, terrain and the other conditions (D-178's PS1, TR1-TR3, HD1, TK1, OB1, CN1-CN3,
// SV1, DU1 and TG1). A psyker level and a psychic limit are passive blocks, a psychic ability an optional use of a level
// whose first step is its psychic roll (battle-shocked on a 1); "terrain_area", "entrenched", "hidden",
// "equipped_with", "objective_state" and near's "toughness_at_least_own" are filter parts; the events "set_up",
// "moved_over_3in", "normal_move", "remained_stationary" and "destroyed_model"; a terrain feature selected; a has_shot
// effect that keeps its unit hidden; a token set up anywhere for its unit, read by Rapid Ingress's cost change; an
// objective's state with a stratagem's reaction, and a secure step's selection; an attack's S against the target's T;
// A for each unit within range; a redeploy of up to D3 units; a save against Psychic Attacks or some attackers; a
// lifetime to the end of the opponent's next Movement phase; and a unit selecting its charge targets as a trigger and a
// stratagem's TARGET. No shipped record has these forms until M175, so the tests use test-only records
// (tests/data/rules/d187_*.json).

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/data/load_error.hpp"
#include "core/dice/dice.hpp"
#include "core/engine/engine.hpp"
#include "core/geometry/terrain_shape.hpp"
#include "core/model/keywords.hpp"
#include "core/rules/attack_sequence.hpp"
#include "core/rules/attacks.hpp"
#include "core/rules/characteristics.hpp"
#include "core/rules/record_effects.hpp"
#include "core/rules/record_stratagems.hpp"
#include "core/rules/terrain.hpp"
#include "core/serialization/json.hpp"
#include "core/state/deployment.hpp"
#include "core/state/game_state.hpp"
#include "core/state/queries.hpp"
#include "core/state/rule_record.hpp"
#include "core/state/rule_uses.hpp"
#include "core/state/stratagems.hpp"
#include "core/state/triggered_rules.hpp"
#include "support/army_rules_helpers.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::test;
using Json = nlohmann::json;

namespace {

const std::vector<std::string> kRecords{
    "d187_librarius", "d187_smite",   "d187_veil",     "d187_entrenched", "d187_in_cover", "d187_identify",
    "d187_unseen",    "d187_homer",   "d187_snare",    "d187_seize",      "d187_dense",    "d187_events",
    "d187_fervour",   "d187_torrents", "d187_redeemer", "d187_warrant",   "d187_wardings", "d187_lasting",
    "d187_ambush",    "d187_shadows"};

Json legionaries(float x = 30.0f) {
    return unit_json("chaos_chaos_space_marines/legionaries.json",
                     {{"Aspiring Champion", 1, {"Close combat weapon", "Bolt pistol", "Boltgun"}},
                      {"Legionary w/ boltgun", 4, {"Boltgun", "Bolt pistol", "Close combat weapon"}}},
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

// Legionaries (side A) and Termagants (side B) with army rules on, none of the stock lists' records and the test records
// named (as M173's tests), side A's unless `b` names them for side B.
Json scenario_with(const std::vector<Rec>& records, const std::vector<Rec>& b = {}, bool legion_in_reserves = false) {
    Json legion = legionaries();
    if (legion_in_reserves) {
        legion.erase("formation");
        legion["reserves"] = true;
        legion["points"] = 90;
    }
    Json scenario = small_battle({legion}, {termagants()});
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
    for (const Rec& r : b) add_test_record(scenario, Side::B, r.name, r.units);
    return scenario;
}

struct Battle {
    GameState gs;
    UnitId legion;
    UnitId gants;
};
Battle battle(const std::vector<Rec>& records, const std::vector<Rec>& b = {}) {
    Battle out{build(scenario_with(records, b)), {}, {}};
    Unit& t = unit_with(out.gs, Side::B, "Termagants");
    Unit& l = unit_with(out.gs, Side::A, "Aspiring Champion");
    row_at(t, 20, 30, +1);
    row_below(l, t.models.front(), 12.0f);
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

GameAction neutral(const GameState& gs) {
    const DecisionKind& k = gs.pending->kind;
    if (const auto* r = std::get_if<decision::RollDice>(&k)) return action::RollDice{r->roll, r->unit};
    if (std::holds_alternative<decision::UseStratagems>(k)) return action::DeclineStratagems{};
    if (std::holds_alternative<decision::MoveUnits>(k)) {
        for (const GameAction& a : legal_actions(gs, decider(gs))) {
            const auto* m = std::get_if<action::StartMove>(&a);
            if (m != nullptr && m->move_type == MoveType::RemainStationary) return a;
        }
    }
    return neutral_action(gs);
}

template <typename Stop>
void drive(GameState& gs, Stop stop, int guard = 1500) {
    if (gs.flow.stage == Stage::NotStarted) start_game_paced(gs);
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

bool command_rules(const GameState& gs, int round) {
    return gs.flow.battle_round == round && window_at(gs, WindowTiming::CommandAbilities, Side::A);
}

std::vector<GameEvent> paced(GameState& gs, const GameAction& a, std::vector<int> dice = {}) {
    ScriptedDice scripted{dice};
    auto events = apply_action_paced(gs, gs.pending->side, a, scripted);
    EXPECT_EQ(scripted.remaining(), 0u);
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

std::string record_refusal(const Json& record) {
    try {
        (void)parse_rule_record(record, "test");
    } catch (const DataError& e) {
        return e.what();
    }
    return "accepted";
}

Json bad_ability(Json effects) {
    return Json{{"kind", "vibehammer-army-rule"},
                {"source",
                 {{"kind", "datasheet_ability"}, {"datasheet", "d187-test-0099"}, {"name", "Bad"},
                  {"hash", "fnv1a64:d187000000000099"}}},
                {"effects", std::move(effects)}};
}

const Unit& unit_of(const GameState& gs, UnitId id) { return *find_unit_anywhere(gs, id); }
Unit& unit_of(GameState& gs, UnitId id) { return *gs.find_unit(id); }

int oc(const GameState& gs, UnitId id) {
    const Unit& u = unit_of(gs, id);
    return model_objective_control(gs, u, u.models.front()).value;
}
int toughness(const GameState& gs, UnitId id) {
    const Unit& u = unit_of(gs, id);
    return model_toughness(gs, u, u.models.front()).value;
}

// A square terrain area round the unit's first model (`half_in` each way), with one feature of `category`.
TerrainArea area_round(const Unit& u, float half_in, TerrainCategory category, const std::string& name = "ruin") {
    const Position c = u.models.front().position;
    const float h = in(half_in);
    TerrainArea a;
    a.name = name;
    a.shape = polygon_shape({Position{c.x - h, c.y - h}, Position{c.x + h, c.y - h}, Position{c.x + h, c.y + h},
                             Position{c.x - h, c.y + h}});
    const float f = h / 2.0f;  // the feature: a square round the same model
    a.features.push_back(TerrainFeature{name + " feature", category,
                                        category == TerrainCategory::Dense ? std::optional<float>(in(5)) : std::nullopt,
                                        polygon_shape({Position{c.x - f, c.y - f}, Position{c.x + f, c.y - f},
                                                       Position{c.x + f, c.y + f}, Position{c.x - f, c.y + f}})});
    return a;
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

}  // namespace

// ---- The records ----

TEST(D187_Records, EveryTestRecordReadsAndRoundTrips) {
    for (const std::string& name : kRecords) {
        SCOPED_TRACE(name);
        const RuleRecord r = test_record(name);
        EXPECT_EQ(Json(r), r.json);
    }
    EXPECT_EQ(test_record("d187_smite").effects[0].psychic_level, 1);
    EXPECT_TRUE(std::holds_alternative<RecordPsychicRoll>(test_record("d187_smite").effects[0].steps.at(0)));
    EXPECT_EQ(std::get<RecordPsyker>(test_record("d187_librarius").effects[0].blocks.at(0)).level, 1);
    EXPECT_TRUE(test_record("d187_snare").effects[1].reaction);
    EXPECT_EQ(test_record("d187_homer").effects[1].cost_marker, "Homer Token");
    EXPECT_TRUE(test_record("d187_events").reads_normal_move);
    EXPECT_TRUE(test_record("d187_events").reads_remained_stationary);
    EXPECT_TRUE(test_record("d187_events").reads_destroyed_model);
    EXPECT_TRUE(test_record("d187_unseen").keeps_hidden);
    EXPECT_TRUE(test_record("d187_seize").reads_controlled);
    EXPECT_TRUE(std::get<RecordRedeploy>(test_record("d187_warrant").effects[0].steps.at(0)).up_to_dice.has_value());
    // A record without these forms reads none of them: the off path.
    const RuleRecord plain = test_record("d180_acumen");
    EXPECT_FALSE(plain.reads_normal_move || plain.reads_remained_stationary || plain.reads_destroyed_model ||
                 plain.keeps_hidden || plain.reads_controlled);
}

TEST(D187_Records, MalformedFormsAreRefusedWithTheirReason) {
    const Json cmd = {{"on", "command_phase"}, {"player", "self"}};
    const Json cp = {{"cp", 1}};
    const std::vector<std::pair<Json, std::string>> cases{
        // PS1: a psychic ability's first step is its psychic roll, an optional triggered use.
        {bad_ability({{{"when", cmd}, {"who", "unit"}, {"decision", "optional"}, {"psychic_level", 1}, {"do", {cp}}}}),
         "first step"},
        {bad_ability({{{"when", cmd}, {"who", "unit"}, {"decision", "optional"}, {"do", {{{"psychic_roll", true}}, cp}}}}),
         "psychic roll is a psychic ability's first step"},
        {bad_ability({{{"when", cmd}, {"who", "unit"}, {"psychic_level", 1}, {"do", {{{"psychic_roll", true}}, cp}}}}),
         "optional triggered use"},
        // TR2: an entrenched block's conditions don't read entrenched (no loop), and it is passive.
        {bad_ability({{{"who", "unit"}, {"while", {{"entrenched", true}}}, {"do", {{{"entrenched", true}}}}}}), "D-187"},
        {bad_ability({{{"when", cmd}, {"who", "unit"}, {"do", {{{"entrenched", true}}}}}}), "passive blocks"},
        // TK1: a marker's cost change is Rapid Ingress's alone; a marker set up anywhere has no distances.
        {bad_ability({{{"when", {{"on", "stratagem_targets"}}},
                   {"who", "unit"},
                   {"decision", "optional"},
                   {"do",
                    {{{"cp",
                       {{"stratagem_cost", -1},
                        {"stratagems", {"FireOverwatch"}},
                        {"marker", {{"name", "T"}, {"within_in", 3}, {"more_than_in", 8}}}}}}}}}}),
         "RapidIngress"},
        {bad_ability({{{"when", cmd},
                   {"who", "unit"},
                   {"do", {{{"place_marker", {{"name", "T"}, {"diameter_mm", 40}, {"outside_opponent_zone", true}}}}}}}}),
         "goes with \"anywhere\""},
        // CN3: a random redeploy count is a dice expression; equipped_with names weapon abilities.
        {bad_ability({{{"when", {{"on", "deployed"}}},
                   {"who", "army"},
                   {"do", {{{"redeploy", {{"units", {{"side", "friendly"}}}, {"up_to", "3"}}}}}}}}),
         "dice expression"},
        {bad_ability({{{"who", "unit"}, {"while", {{"equipped_with", {"bolter"}}}}, {"do", {{{"modify", {{"value", "OC"}, {"add", 1}}}}}}}}),
         "is not a weapon ability"},
        // CN3 (Codex on PR 141): "toughness_at_least_own" never reads a T its own effect changes.
        {bad_ability({{{"who", "unit"},
                   {"while", {{"near", {{"within_in", 2}, {"toughness_at_least_own", true}, {"units", {{"side", "enemy"}}}}}}},
                   {"do", {{{"modify", {{"value", "T"}, {"add", 1}}}}}}}}),
         "modifies no T"},
    };
    for (const auto& [record, part] : cases) {
        SCOPED_TRACE(record.dump());
        const std::string why = record_refusal(record);
        EXPECT_TRUE(has(why, part)) << why;
    }
    // OB1: a stratagem's reaction is a mandatory ends_any_move trigger of enemy units within range of an objective in
    // its state.
    Json snare = test_record("d187_snare").json;
    snare["effects"][1]["decision"] = "optional";
    EXPECT_TRUE(has(record_refusal(snare), "stratagem's reaction")) << record_refusal(snare);
}

// ---- PS1: psyker and psychic levels, the psychic roll ----

TEST(D187_Psychic, ThePsychicRollAndTheLevelLimitInABattleRound) {
    Battle b = battle({on("d187_librarius", "Legionaries"), on("d187_smite", "Legionaries"), on("d187_veil", "Legionaries")});
    const PsykerLevel level = psyker_level(b.gs, unit_of(b.gs, b.legion));
    EXPECT_EQ(level.level, 1);
    EXPECT_TRUE(level.limited);
    drive(b.gs, [](const GameState& g) { return command_rules(g, 1); });
    ASSERT_TRUE(offered(b.gs, "d187_smite"));
    ASSERT_TRUE(offered(b.gs, "d187_veil"));
    const int cp = b.gs.command_points[0];
    (void)paced(b.gs, *offered(b.gs, "d187_smite"));
    // The psychic roll is its player's D6 (D-095); on a 4 the ability goes on.
    ASSERT_TRUE(deciding<decision::RollDice>(b.gs, Side::A)) << describe(b.gs, *b.gs.pending);
    const auto events = paced(b.gs, neutral(b.gs), {4});
    EXPECT_FALSE(events_of<event::RuleDiceRolled>(events).empty());
    EXPECT_EQ(b.gs.command_points[0], cp + 1);
    EXPECT_FALSE(unit_of(b.gs, b.legion).battle_shocked);
    EXPECT_EQ(unit_of(b.gs, b.legion).psychic_levels, 1);
    // Its level is spent for the battle round: the other psychic ability of level 1 is not offered.
    if (window_at(b.gs, WindowTiming::CommandAbilities, Side::A)) {
        EXPECT_FALSE(offered(b.gs, "d187_veil"));
    }
    // The next battle round its levels are counted afresh.
    drive(b.gs, [](const GameState& g) { return command_rules(g, 2); });
    EXPECT_EQ(unit_of(b.gs, b.legion).psychic_levels, 0);
    EXPECT_TRUE(offered(b.gs, "d187_veil"));
}

TEST(D187_Psychic, OnAOneTheUnitIsBattleShockedAndTheAbilityGoesOn) {
    Battle b = battle({on("d187_smite", "Legionaries")});
    drive(b.gs, [](const GameState& g) { return command_rules(g, 1); });
    const int cp = b.gs.command_points[0];
    (void)paced(b.gs, *offered(b.gs, "d187_smite"));
    (void)paced(b.gs, neutral(b.gs), {1});
    EXPECT_TRUE(unit_of(b.gs, b.legion).battle_shocked);
    EXPECT_EQ(b.gs.command_points[0], cp + 1);
    // Without a psychic limit, every psychic ability is used as before: no level is counted against it.
    EXPECT_EQ(psyker_level(b.gs, unit_of(b.gs, b.legion)).level, 0);
}

// ---- TR1, TR2: within a terrain area, entrenched ----

TEST(D187_Terrain, EntrenchedWithinATerrainAreaNotSetUpAndNotMovedOver3) {
    Battle b = battle({on("d187_entrenched", "Legionaries"), on("d187_in_cover", "Legionaries")});
    EXPECT_FALSE(unit_entrenched(b.gs, unit_of(b.gs, b.legion)));
    const int t = toughness(b.gs, b.legion);
    EXPECT_EQ(oc(b.gs, b.legion), 2);
    b.gs.terrain.push_back(area_round(unit_of(b.gs, b.legion), 2.0f, TerrainCategory::Light));
    EXPECT_TRUE(unit_entrenched(b.gs, unit_of(b.gs, b.legion)));
    EXPECT_EQ(toughness(b.gs, b.legion), t + 1);
    EXPECT_EQ(oc(b.gs, b.legion), 3);  // "terrain_area": one model within an area (D-009) is enough
    unit_of(b.gs, b.legion).turn_flags.set_up_this_turn = true;
    EXPECT_FALSE(unit_entrenched(b.gs, unit_of(b.gs, b.legion)));
    EXPECT_EQ(toughness(b.gs, b.legion), t);
    unit_of(b.gs, b.legion).turn_flags.set_up_this_turn = false;
    unit_of(b.gs, b.legion).turn_flags.moved_over_3in = true;
    EXPECT_FALSE(unit_entrenched(b.gs, unit_of(b.gs, b.legion)));
    EXPECT_EQ(oc(b.gs, b.legion), 3);
}

// ---- TR3: a terrain feature selected ----

TEST(D187_Terrain, AFeatureVisibleToTheUnitIsSelectedAndItsUnitsGainTheBlocks) {
    Battle b = battle({on("d187_identify", "Legionaries")});
    // A feature round the Termagants, and an obscuring area between the two units with none of them in it.
    b.gs.terrain.push_back(area_round(unit_of(b.gs, b.gants), 3.0f, TerrainCategory::Exposed, "crater"));
    const RuleRecord identify = test_record("d187_identify");
    const RecordSelectFeature& sf = std::get<RecordSelectFeature>(identify.effects[0].steps.at(0));
    ASSERT_EQ(feature_candidates(b.gs, b.legion, sf).size(), 1u);
    TerrainArea wall;
    wall.name = "wall";
    const Position l = unit_of(b.gs, b.legion).models.front().position;
    const Position t = unit_of(b.gs, b.gants).models.front().position;
    const float mid = 0.5f * (l.y + t.y);
    wall.shape = polygon_shape({Position{0, mid - in(0.5f)}, Position{in(60), mid - in(0.5f)}, Position{in(60), mid + in(0.5f)},
                                Position{0, mid + in(0.5f)}});
    wall.features.push_back(TerrainFeature{"wall", TerrainCategory::Dense, in(5), wall.shape});
    GameState blocked = b.gs;
    blocked.terrain.push_back(wall);
    // Only the wall's own feature is visible now (its area is the one in the way).
    EXPECT_EQ(feature_candidates(blocked, b.legion, sf),
              (std::vector<std::pair<std::uint32_t, std::uint32_t>>{{1, 0}}));
    EXPECT_FALSE(feature_visible_to_model(blocked, unit_of(blocked, b.legion).models.front(), 0, 0));
    // Used in the Command phase: its player selects the feature; the enemy units within it gain the blocks (+3"
    // detection range) for the turn.
    drive(b.gs, [](const GameState& g) { return command_rules(g, 1); });
    (void)paced(b.gs, *offered(b.gs, "d187_identify"));
    ASSERT_TRUE(deciding<decision::ChooseRuleOption>(b.gs, Side::A)) << describe(b.gs, *b.gs.pending);
    (void)paced(b.gs, action::ChooseRuleOption{0});
    const auto entry = std::find_if(b.gs.rule_effects.begin(), b.gs.rule_effects.end(),
                                    [](const ActiveRuleEffect& x) { return x.feature.has_value(); });
    ASSERT_NE(entry, b.gs.rule_effects.end());
    EXPECT_EQ(*entry->feature, (std::pair<std::uint32_t, std::uint32_t>{0, 0}));
    const Unit& gants = unit_of(b.gs, b.gants);
    const RecordValueEffects fx = record_characteristic_effects(b.gs, gants, gants.models.front(),
                                                                ModifiedValue::DetectionRange);
    EXPECT_EQ(fx.modifiers.size(), 1u);
    const Unit& legion = unit_of(b.gs, b.legion);
    EXPECT_TRUE(record_characteristic_effects(b.gs, legion, legion.models.front(), ModifiedValue::DetectionRange)
                    .modifiers.empty());
    EXPECT_EQ(Json(b.gs).get<GameState>(), b.gs);
}

// ---- HD1: hidden as a condition ----

TEST(D187_Hidden, HiddenHoldsOnlyWhileEveryModelIsHidden) {
    Battle b = battle({on("d187_unseen", "Legionaries")});
    EXPECT_EQ(oc(b.gs, b.legion), 2);  // no terrain: not hidden (13.09)
    EXPECT_TRUE(any_record(b.gs, &RuleRecord::keeps_hidden));
    // Without the record the engine doesn't record the ranged attacks as they stood (RangedAttackRecord::before).
    Battle plain = battle({on("d187_in_cover", "Legionaries")});
    EXPECT_FALSE(any_record(plain.gs, &RuleRecord::keeps_hidden));
}

// Codex on PR 141: 13.09: selecting a unit to shoot is not making a ranged attack, so a hidden unit is still hidden for
// the rules triggered as it is selected ("when a friendly hidden PHOBOS unit is selected to attack"); its attacks count
// from when it makes them.
TEST(D187_Hidden, AHiddenUnitSelectedToShootIsHiddenForTheRulesItsSelectionTriggers) {
    Battle b = battle({army("d187_shadows")});
    EXPECT_TRUE(any_record(b.gs, &RuleRecord::reads_hidden));
    const Unit& legion = unit_of(b.gs, b.legion);
    // A ruin's area round the Legionaries, its dense feature behind them (south, off their lines of sight north).
    float x0 = legion.models.front().position.x, x1 = x0, y0 = legion.models.front().position.y, y1 = y0;
    for (const Model& m : legion.models) {
        x0 = std::min(x0, m.position.x);
        x1 = std::max(x1, m.position.x);
        y0 = std::min(y0, m.position.y);
        y1 = std::max(y1, m.position.y);
    }
    TerrainArea ruin;
    ruin.name = "ruin";
    ruin.shape = polygon_shape({Position{x0 - in(2), y0 - in(6)}, Position{x1 + in(2), y0 - in(6)},
                                Position{x1 + in(2), y1 + in(2)}, Position{x0 - in(2), y1 + in(2)}});
    ruin.features.push_back(TerrainFeature{"wall", TerrainCategory::Dense, std::optional<float>(in(5)),
                                           polygon_shape({Position{x0, y0 - in(5)}, Position{x1, y0 - in(5)},
                                                          Position{x1, y0 - in(3)}, Position{x0, y0 - in(3)}})});
    b.gs.terrain.push_back(ruin);
    const auto hidden = [&b] {
        const Unit& u = unit_of(b.gs, b.legion);
        return std::all_of(u.models.begin(), u.models.end(), [&](const Model& m) { return is_hidden(b.gs, u, m); });
    };
    ASSERT_TRUE(hidden());
    drive(b.gs, [](const GameState& g) { return deciding<decision::Shoot>(g, Side::A); });
    ASSERT_TRUE(hidden());
    (void)paced(b.gs, fire(b.gs, b.legion, "Boltgun", b.gants));
    ASSERT_TRUE(window_at(b.gs, WindowTiming::AfterSelectedToShoot, Side::A)) << describe(b.gs, *b.gs.pending);
    EXPECT_TRUE(hidden());  // selected, no attack made yet
    std::optional<GameAction> use;
    for (const GameAction& a : legal_actions(b.gs, Side::A)) {
        const auto* u = std::get_if<action::UseStratagem>(&a);
        if (u != nullptr && stratagem_label(b.gs, u->stratagem) == "d187_shadows" && u->unit == b.legion) use = a;
    }
    ASSERT_TRUE(use.has_value());
    (void)paced(b.gs, *use);
    // Its attacks have started: the unit has made ranged attacks this turn and is no longer hidden.
    EXPECT_TRUE(unit_of(b.gs, b.legion).ranged_attacks.this_turn);
    EXPECT_FALSE(hidden());
}

// ---- TK1: a token for its unit, read by Rapid Ingress's cost change ----

TEST(D187_Token, TheTokenIsSetUpAnywhereForItsUnitAndRapidIngressSetsItUpNearIt) {
    GameState gs = build(scenario_with({on("d187_homer", "Legionaries")}, {}, true));
    const UnitId legion = find_unit_anywhere(gs, gs.reserves.front().id)->id;
    drive(gs, [](const GameState& g) {
        return g.flow.battle_round == 1 && window_pending(g) && g.pending->side == Side::A &&
               window_info(g)->timing == WindowTiming::StartOfBattleRound;
    });
    ASSERT_TRUE(offered(gs, "d187_homer"));
    (void)paced(gs, *offered(gs, "d187_homer"));
    ASSERT_TRUE(deciding<decision::PlaceMarker>(gs, Side::A)) << describe(gs, *gs.pending);
    const GameAction place = legal_actions(gs, Side::A).front();
    (void)paced(gs, place);
    ASSERT_EQ(gs.markers.size(), 1u);
    EXPECT_EQ(gs.markers.front().unit, std::optional<UnitId>(legion));
    EXPECT_EQ(gs.markers.front().name, "Homer Token");
    // Not in the opponent's deployment zone (north, 12" deep).
    EXPECT_LT(gs.markers.front().position.y, in(44 - 12));
    EXPECT_EQ(Json(gs).get<GameState>(), gs);
    // The cost change is offered for Rapid Ingress's use on its unit while the token is on the battlefield.
    const std::vector<RuleBlockRef> discounts = stratagem_discounts(gs, Side::A, 1, {legion}, Stratagem::RapidIngress);
    ASSERT_EQ(discounts.size(), 1u);
    EXPECT_TRUE(stratagem_discounts(gs, Side::A, 1, {legion}, Stratagem::FireOverwatch).empty());
    GameState none = gs;
    none.markers.clear();
    const auto why = discount_problem(none, Side::A, 1, {legion}, discounts.front(), Stratagem::RapidIngress);
    ASSERT_TRUE(why.has_value());
    EXPECT_TRUE(has(*why, "D-187")) << *why;
    // Its use with the token: every model within 3" of it and more than 8" from every enemy model.
    GameState with = gs;
    with.flow.ingress = legion;
    with.flow.ingress_marker = discounts.front();
    const std::optional<action::DeployUnit> spot = propose_set_up(with, legion);
    ASSERT_TRUE(spot.has_value());
    const Position token = with.markers.front().position;
    for (const ModelPlacement& m : spot->models) {
        const float gap = std::hypot(m.position.x - token.x, m.position.y - token.y);
        EXPECT_LT(gap, in(3) + in(1) + 20.0f + 16.0f);  // the centres: 3" plus the two radii at most
    }
    action::DeployUnit far = *spot;
    for (ModelPlacement& m : far.models) m.position.y += in(10);
    const ValidationResult v = validate_action(with, Side::A, far);
    EXPECT_FALSE(v.ok());
}

// The code review's case: with every strip of 20.04's area within 8" of an enemy model, Rapid Ingress is still offered
// and used with the token's cost change (the token's area instead of 20.04's), and the token is removed.
TEST(D187_Token, RapidIngressIsOfferedByTheTokenWhenEveryEdgeIsBlocked) {
    Json scenario = scenario_with({on("d187_homer", "Legionaries")}, {}, true);
    scenario["first_turn"] = "B";
    GameState gs = build(scenario);
    const UnitId legion = gs.reserves.front().id;
    drive(gs, [](const GameState& g) {
        return g.flow.battle_round == 1 && window_pending(g) && g.pending->side == Side::A &&
               window_info(g)->timing == WindowTiming::StartOfBattleRound;
    });
    ASSERT_TRUE(offered(gs, "d187_homer"));
    (void)paced(gs, *offered(gs, "d187_homer"));
    ASSERT_TRUE(deciding<decision::PlaceMarker>(gs, Side::A)) << describe(gs, *gs.pending);
    const Position token{in(30), in(20)};
    ASSERT_TRUE(validate_action(gs, Side::A, action::PlaceMarker{token}).ok());
    (void)paced(gs, action::PlaceMarker{token});
    drive(gs, [](const GameState& g) {
        return g.flow.battle_round == 2 && window_at(g, WindowTiming::EndOfPhase, Side::A);
    });
    // Then the Termagants along the south edge and the east and west edges outside side B's zone (north, 12" deep);
    // they are used at once, before 03.03's coherency check at the end of the turn.
    Unit& t = unit_with(gs, Side::B, "Termagants");
    const std::vector<std::pair<float, float>> spots{{4, 3},  {18, 3}, {32, 3},  {46, 3},  {57, 3},
                                                     {3, 15}, {3, 28}, {57, 15}, {57, 28}, {30, 40}};
    ASSERT_EQ(t.models.size(), spots.size());
    for (std::size_t i = 0; i < spots.size(); ++i) t.models[i].position = Position{in(spots[i].first), in(spots[i].second)};
    EXPECT_FALSE(propose_set_up(gs, legion).has_value());  // 20.04's area is blocked
    const std::optional<WindowInfo> info = window_info(gs);
    ASSERT_TRUE(info.has_value());
    EXPECT_TRUE(std::any_of(info->options.begin(), info->options.end(), [&](const StratagemOption& o) {
        return o.stratagem == Stratagem::RapidIngress && std::find(o.targets.begin(), o.targets.end(), legion) != o.targets.end();
    }));
    std::optional<action::UseStratagem> use;
    for (const GameAction& a : legal_actions(gs, Side::A)) {
        const auto* u = std::get_if<action::UseStratagem>(&a);
        if (u == nullptr || u->stratagem != Stratagem::RapidIngress) continue;
        EXPECT_TRUE(u->discount.has_value());  // never without the token
        if (u->discount) use = *u;
    }
    ASSERT_TRUE(use.has_value());
    action::UseStratagem plain = *use;
    plain.discount.reset();
    EXPECT_FALSE(validate_action(gs, Side::A, plain).ok());
    (void)paced(gs, *use);
    drive(gs, [](const GameState& g) { return g.pending && g.pending->side == Side::A && !legal_actions(g, Side::A).empty() &&
                                              std::holds_alternative<action::DeployUnit>(legal_actions(g, Side::A).front()); });
    const std::optional<action::DeployUnit> spot = propose_set_up(gs, legion);
    ASSERT_TRUE(spot.has_value());
    for (const ModelPlacement& m : spot->models) {
        EXPECT_LT(std::hypot(m.position.x - token.x, m.position.y - token.y), in(3) + in(1) + 20.0f + 16.0f);
    }
    (void)paced(gs, *spot);
    EXPECT_NE(gs.find_unit(legion), nullptr);
    EXPECT_TRUE(gs.markers.empty());
    EXPECT_FALSE(gs.flow.ingress_marker.has_value());
}

// ---- OB1: an objective's state, a secure step's selection ----

TEST(D187_Objectives, TheSecureStepSelectsAnObjectiveWithNoEnemyUnitInRange) {
    const RuleRecord seize = test_record("d187_seize");
    const RecordSecure& sec = std::get<RecordSecure>(seize.effects[0].steps.at(0));
    EXPECT_TRUE(sec.select);
    EXPECT_TRUE(sec.controlled_previous_phase);
    ASSERT_TRUE(sec.no_units.has_value());
    Battle b = battle({on("d187_seize", "Legionaries")});
    // Without a mission there is no objective to select.
    EXPECT_TRUE(secure_candidates(b.gs, Side::A, b.legion, sec).empty());
}

// Codex on PR 141: at the end of the Command phase the rule reads the objectives its unit was controlling at the end of
// the phase before (side B's Fight phase), though the unit lost control in this one (battle-shocked: OC 0).
TEST(D187_Objectives, TheEndOfPhaseRulesReadTheControlOfThePhaseBefore) {
    Battle b = battle({on("d187_seize", "Legionaries")});
    const Position centre = unit_of(b.gs, b.legion).models.front().position;
    Mission mission;
    mission.objectives.push_back(objective_area("Held", centre, 40.0f / MM_PER_INCH + 6.0f));  // a marker's range
    b.gs.mission = mission;
    b.gs.result_rule = ResultRule::Mission;
    for (Unit& u : b.gs.units) {
        u.points = u.side == Side::A ? 80 : 55;
        u.starting_wounds = 0;
        for (const Model& m : u.models) u.starting_wounds += m.characteristics.wounds;
    }
    SCOPED_TRACE("side B's turn");
    drive(b.gs, [](const GameState& g) { return g.flow.battle_round == 1 && g.flow.turn_in_round == 1; });
    unit_of(b.gs, b.legion).models.resize(1);  // below half-strength: a Battle-shock test in its next Command phase
    SCOPED_TRACE("side A's Battle-shock test");
    drive(b.gs, [](const GameState& g) { return g.flow.battle_round == 2 && deciding<decision::RollDice>(g, Side::A); });
    ASSERT_EQ(std::get<decision::RollDice>(b.gs.pending->kind).roll, RollKind::BattleShock);
    EXPECT_EQ(unit_of(b.gs, b.legion).controlled_objectives, std::vector<std::uint32_t>{0});
    (void)paced(b.gs, action::RollDice{RollKind::BattleShock, b.legion}, {1, 1});
    EXPECT_TRUE(unit_of(b.gs, b.legion).battle_shocked);
    SCOPED_TRACE("the end of the Command phase");
    drive(b.gs, [](const GameState& g) {
        return g.flow.battle_round == 2 &&
               (deciding<decision::ChooseRuleOption>(g, Side::A) || phase_of(g.flow.stage) == Phase::Movement);
    });
    ASSERT_TRUE(deciding<decision::ChooseRuleOption>(b.gs, Side::A));
    EXPECT_EQ(std::get<decision::ChooseRuleOption>(b.gs.pending->kind).options, 1u);
    EXPECT_FALSE(b.gs.mission->objectives[0].controller.has_value());  // this phase's check: neither player
    EXPECT_TRUE(unit_of(b.gs, b.legion).controlling_objectives.empty());
    (void)paced(b.gs, action::ChooseRuleOption{0});
    EXPECT_EQ(b.gs.mission->objectives[0].secured_by, std::optional<Side>(Side::A));
    // Once the phase has ended, the unit was controlling nothing at its end.
    drive(b.gs, [](const GameState& g) { return phase_of(g.flow.stage) == Phase::Movement; });
    EXPECT_TRUE(unit_of(b.gs, b.legion).controlled_objectives.empty());
}

// ---- CN1: S against T ----

TEST(D187_Conditions, AnAttacksStrengthLessThanTheTargetsToughness) {
    const RuleRecord r = test_record("d187_dense");
    const auto& m = std::get<RecordModify>(r.effects[0].blocks.at(0));  // `r` is kept: a reference into it
    EXPECT_TRUE(m.attacks.s_less_than_t);
    EXPECT_FALSE(m.attacks.s_at_most_t);
}

// ---- CN2: this turn's events ----

TEST(D187_Conditions, ANormalMoveRemainingStationaryAndAModelDestroyedThisPhase) {
    Battle b = battle({on("d187_events", "Legionaries")});
    EXPECT_EQ(oc(b.gs, b.legion), 2);
    unit_of(b.gs, b.legion).turn_flags.made_normal_move = true;
    EXPECT_EQ(oc(b.gs, b.legion), 3);
    unit_of(b.gs, b.legion).turn_flags.remained_stationary = true;
    const Unit& u = unit_of(b.gs, b.legion);
    // Ld is a roll's target (6+): subtracting 1 improves it.
    EXPECT_EQ(model_leadership(b.gs, u, u.models.front()).value, u.models.front().characteristics.leadership.value() - 1);
    const int t = toughness(b.gs, b.legion);
    unit_of(b.gs, b.legion).phase_flags.destroyed_model = true;
    EXPECT_EQ(toughness(b.gs, b.legion), t + 1);
    EXPECT_EQ(Json(b.gs).get<GameState>(), b.gs);
    // In play the flags are recorded: the unit's Movement phase choice to remain stationary.
    Battle play = battle({on("d187_events", "Legionaries")});
    drive(play.gs, [&play](const GameState& g) {
        return g.flow.battle_round == 1 && unit_of(g, play.legion).turn_flags.remained_stationary;
    });
}

TEST(D187_Conditions, AModelDestroyedThisPhaseEndsWithThePhase) {
    Battle b = battle({on("d187_events", "Legionaries")});
    drive(b.gs, [](const GameState& g) {
        return g.flow.battle_round == 1 && g.flow.turn_in_round == 0 && phase_of(g.flow.stage) == Phase::Shooting;
    });
    unit_of(b.gs, b.legion).phase_flags.destroyed_model = true;
    drive(b.gs, [](const GameState& g) {
        return g.flow.battle_round == 1 && g.flow.turn_in_round == 0 && phase_of(g.flow.stage) == Phase::Charge;
    });
    EXPECT_FALSE(unit_of(b.gs, b.legion).phase_flags.destroyed_model);
}

TEST(D187_State, EveryNewFieldRoundTrips) {
    Battle b = battle({on("d187_events", "Legionaries")});
    Unit& u = unit_of(b.gs, b.legion);
    u.psychic_levels = 2;
    u.controlled_objectives = {0, 2};
    u.controlling_objectives = {1};
    u.ranged_attacks.before = true;
    u.turn_flags.made_normal_move = true;
    u.phase_flags.destroyed_model = true;
    b.gs.flow.ingress_marker = RuleBlockRef{0, 0, 0};
    b.gs.markers.push_back(RuleMarker{Side::A, "Homer Token", Position{in(10), in(10), 0.0f}, 40.0f, b.legion});
    ActiveRuleEffect objective_entry;
    objective_entry.name = "snared";
    objective_entry.objective = 1;
    ActiveRuleEffect feature_entry;
    feature_entry.feature = std::pair<std::uint32_t, std::uint32_t>{0, 1};
    b.gs.rule_effects.push_back(objective_entry);
    b.gs.rule_effects.push_back(feature_entry);
    RuleResolution running;  // Codex on PR 141: an end step's objectives, kept as the rule starts
    running.state_objectives = {1};
    b.gs.flow.rule_running = running;
    const Json j = b.gs;
    EXPECT_EQ(j.get<GameState>(), b.gs);
}

// ---- CN3: small counts ----

TEST(D187_Counts, AttacksForEachEnemyUnitWithinRangeOfTheModelAtMostTheMax) {
    Battle b = battle({on("d187_fervour", "Legionaries")});
    const Unit& legion = unit_of(b.gs, b.legion);
    const Model& champion = legion.models.front();
    const WeaponProfile& ccw = weapon_of(champion, "Close combat weapon");
    EXPECT_FALSE(record_weapon_attacks(b.gs, legion, champion, ccw).has_value());  // no enemy unit within 6"
    Unit& gants = unit_of(b.gs, b.gants);
    row_below(gants, champion, -2.0f);  // the Termagants within 6" of the champion
    const std::optional<DiceExpr> a = record_weapon_attacks(b.gs, unit_of(b.gs, b.legion), champion, ccw);
    ASSERT_TRUE(a.has_value());
    EXPECT_EQ(a->fixed_value(), ccw.attacks.fixed_value() + 1);
    const WeaponProfile& boltgun = weapon_of(champion, "Boltgun");
    EXPECT_FALSE(record_weapon_attacks(b.gs, unit_of(b.gs, b.legion), champion, boltgun).has_value());  // melee only
}

TEST(D187_Counts, EquippedWithAndAnEnemyUnitsToughnessAtLeastTheUnits) {
    Battle b = battle({on("d187_torrents", "Legionaries"), on("d187_redeemer", "Legionaries")});
    EXPECT_EQ(oc(b.gs, b.legion), 2);  // no Torrent or Melta weapon; no enemy unit within 2"
    const RuleRecord torrents = test_record("d187_torrents");
    const RecordUnitFilter& f = *torrents.effects[0].while_unit;
    EXPECT_EQ(f.equipped_with.size(), 2u);
    EXPECT_TRUE(test_record("d187_redeemer").effects[0].while_unit->near_toughness_at_least);
    // Termagants (T3) within 2": their T is less than the Legionaries' (T5), so it doesn't hold.
    row_below(unit_of(b.gs, b.gants), unit_of(b.gs, b.legion).models.front(), -1.0f);
    EXPECT_EQ(oc(b.gs, b.legion), 2);
    // With T5 they are: it holds.
    for (Model& m : unit_of(b.gs, b.gants).models) m.characteristics.toughness = 5;
    EXPECT_EQ(oc(b.gs, b.legion), 3);
}

// Codex on PR 141: with Combat Doctrines in play (every doctrine's effect read for every query), a T query doesn't read
// the condition of an effect that modifies no T, so "a T greater than or equal to this unit's T" doesn't recurse.
TEST(D187_Counts, AToughnessConditionBesideCombatDoctrinesReadsOnce) {
    Battle b = battle({army("d180_doctrines"), on("d187_redeemer", "Legionaries")});
    ASSERT_FALSE(side_doctrines(*b.gs.army_rules, Side::A).empty());
    EXPECT_EQ(oc(b.gs, b.legion), 2);
    row_below(unit_of(b.gs, b.gants), unit_of(b.gs, b.legion).models.front(), -1.0f);
    EXPECT_EQ(oc(b.gs, b.legion), 2);  // T3 against T5
    for (Model& m : unit_of(b.gs, b.gants).models) m.characteristics.toughness = 5;
    EXPECT_EQ(oc(b.gs, b.legion), 3);
    EXPECT_EQ(toughness(b.gs, b.legion), 5);
}

TEST(D187_Counts, ARedeployOfUpToD3UnitsRollsItsNumberFirst) {
    GameState gs = build(scenario_with({on("d187_warrant", "Legionaries")}));
    drive(gs, [](const GameState& g) {
        return deciding<decision::RollDice>(g, Side::A) && g.flow.rule_running.has_value();
    });
    const auto events = paced(gs, neutral(gs), {5});  // D3: 3
    ASSERT_FALSE(events_of<event::RuleDiceRolled>(events).empty());
    EXPECT_EQ(events_of<event::RuleDiceRolled>(events).front().mortal_wounds, 3);  // the D3's total
    ASSERT_TRUE(deciding<decision::Redeploy>(gs, Side::A)) << describe(gs, *gs.pending);
    EXPECT_EQ(std::get<decision::Redeploy>(gs.pending->kind).left, 3);
    EXPECT_EQ(Json(gs).get<GameState>(), gs);
}

// ---- SV1: a save against an attack filter ----

TEST(D187_Saves, AnInvulnerableSaveAgainstPsychicAttacksAndSomeAttackers) {
    Battle b = battle({on("d187_wardings", "Legionaries")});
    const Unit& legion = unit_of(b.gs, b.legion);
    const Model& m = legion.models.front();
    EXPECT_EQ(model_invuln_save(b.gs, legion, m, WeaponKind::Ranged).value, 6);
    EXPECT_EQ(model_invuln_save(b.gs, legion, m, SaveAgainst{WeaponKind::Ranged, true, {}, {}}).value, 4);
    const Unit& gants = unit_of(b.gs, b.gants);
    EXPECT_EQ(model_invuln_save(b.gs, legion, m, SaveAgainst{WeaponKind::Ranged, false, gants.id.v, gants.models.front().id.v})
                  .value,
              6);  // Termagants are not MONSTER models
    // Without an attack (the datasheet window's value), only the modifiers of every attack.
    EXPECT_EQ(model_invuln_save(b.gs, legion, m).value, 6);
    const std::vector<AllocationGroup> groups =
        create_allocation_groups(b.gs, legion, SaveAgainst{WeaponKind::Ranged, true, {}, {}});
    ASSERT_FALSE(groups.empty());
}

// Codex on PR 141: an attack by a MONSTER model and one by another model are not identical (their saves differ), so
// they are two batches even with the same profile.
TEST(D187_Saves, AttacksWhoseSavesDifferByTheirAttackerAreNotOneBatch) {
    Battle b = battle({on("d187_wardings", "Legionaries")});
    const Unit& legion = unit_of(b.gs, b.legion);
    Unit& gants = unit_with(b.gs, Side::B, "Termagants");
    ASSERT_GE(gants.models.size(), 2u);
    GrantedRule monster_keyword;
    monster_keyword.keyword = "MONSTER";
    gants.models[0].granted.push_back(monster_keyword);
    const std::vector<bool> monster = attacker_save_key(b.gs, legion, gants, gants.models[0]);
    const std::vector<bool> other = attacker_save_key(b.gs, legion, gants, gants.models[1]);
    ASSERT_EQ(monster.size(), legion.models.size());  // one attacker-dependent modifier per model
    EXPECT_NE(monster, other);
    std::vector<WeaponSelection> selections;
    for (std::size_t i = 0; i < 2; ++i) {
        WeaponSelection sel;
        sel.attacker = gants.models[i].id;
        sel.weapon_index = 0;
        sel.target = b.legion;
        sel.target_models_at_selection = static_cast<int>(legion.models.size());
        selections.push_back(sel);
    }
    const AttackContext context{};
    EXPECT_EQ(gather_attack_batches(b.gs, selections, context).size(), 2u);
    // Without the keyword both are one batch, as before.
    gants.models[0].granted.clear();
    EXPECT_EQ(gather_attack_batches(b.gs, selections, context).size(), 1u);
}

// ---- DU1: until the end of the opponent's next Movement phase ----

TEST(D187_Lifetimes, UntilTheEndOfTheOpponentsNextMovementPhase) {
    Battle b = battle({on("d187_lasting", "Legionaries")});
    drive(b.gs, [](const GameState& g) { return command_rules(g, 1); });
    (void)paced(b.gs, *offered(b.gs, "d187_lasting"));
    EXPECT_EQ(oc(b.gs, b.legion), 4);
    // Through side B's Movement phase: in its Shooting phase the effect has ended.
    drive(b.gs, [](const GameState& g) {
        return g.flow.battle_round == 1 && g.flow.turn_in_round == 1 && phase_of(g.flow.stage) == Phase::Movement;
    });
    EXPECT_EQ(oc(b.gs, b.legion), 4);
    drive(b.gs, [](const GameState& g) {
        return g.flow.battle_round == 1 && g.flow.turn_in_round == 1 && phase_of(g.flow.stage) == Phase::Shooting;
    });
    EXPECT_EQ(oc(b.gs, b.legion), 2);
}

// ---- TG1: a unit selecting its charge targets ----

TEST(D187_Triggers, SelectsChargeTargetsHasItsWindowTiming) {
    const RuleRecord r = test_record("d187_ambush");
    ASSERT_TRUE(r.stratagem.has_value());
    EXPECT_TRUE(r.stratagem->target.charge_target);
    EXPECT_EQ(window_timing_name(WindowTiming::AfterChargeTargetsSelected), std::string("AfterChargeTargetsSelected"));
}

TEST(D187_Objectives, AStratagemPutsTheObjectivesItsUnitControlsInAStateForItsLifetime) {
    Battle b = battle({army("d187_snare")});
    const Unit& legion = unit_of(b.gs, b.legion);
    Mission mission;
    mission.objectives.push_back(objective_area("Snare", legion.models.front().position, 40.0f / MM_PER_INCH));
    b.gs.mission = mission;
    b.gs.result_rule = ResultRule::Mission;
    for (Unit& u : b.gs.units) {
        u.points = u.side == Side::A ? 80 : 55;
        u.starting_wounds = 0;
        for (const Model& m : u.models) u.starting_wounds += m.characteristics.wounds;
    }
    drive(b.gs, [](const GameState& g) {
        return g.flow.battle_round == 1 && window_at(g, WindowTiming::EndOfPhase, Side::A) &&
               phase_of(g.flow.stage) == Phase::Command;
    });
    std::optional<GameAction> use;
    for (const GameAction& a : legal_actions(b.gs, Side::A)) {
        const auto* u = std::get_if<action::UseStratagem>(&a);
        if (u != nullptr && stratagem_label(b.gs, u->stratagem) == "d187_snare" && u->unit == b.legion) use = a;
    }
    ASSERT_TRUE(use.has_value());
    std::vector<GameEvent> events = paced(b.gs, *use);
    for (int i = 0; i < 20 && b.gs.flow.rule_running; ++i) {
        auto more = paced(b.gs, neutral(b.gs));
        events.insert(events.end(), more.begin(), more.end());
    }
    const auto changed = events_of<event::ObjectiveStateChanged>(events);
    ASSERT_EQ(changed.size(), 1u);
    EXPECT_EQ(changed.front().state, "snared");
    EXPECT_FALSE(changed.front().ended);
    const auto entry = std::find_if(b.gs.rule_effects.begin(), b.gs.rule_effects.end(),
                                    [](const ActiveRuleEffect& x) { return x.objective.has_value(); });
    ASSERT_NE(entry, b.gs.rule_effects.end());
    EXPECT_EQ(*entry->objective, 0u);
    EXPECT_EQ(Json(b.gs).get<GameState>(), b.gs);
    // The reaction's filter: an enemy unit within range of a snared objective.
    RecordUnitFilter f;
    f.friendly = false;
    f.objective_state = "snared";
    EXPECT_FALSE(record_unit_matches(b.gs, f, Side::A, unit_of(b.gs, b.gants)));
    row_below(unit_of(b.gs, b.gants), unit_of(b.gs, b.legion).models.front(), -1.0f);
    EXPECT_TRUE(record_unit_matches(b.gs, f, Side::A, unit_of(b.gs, b.gants)));
}

// Codex on PR 141: the reaction's mortal wounds destroy the enemy unit that ended its move on the snared objective,
// and the snare still ends (its objectives are read as the rule starts).
TEST(D187_Objectives, TheSnareEndsWhenItsMortalWoundsDestroyTheUnit) {
    Battle b = battle({army("d187_snare")});
    Unit& gants = unit_with(b.gs, Side::B, "Termagants");
    gants.models.resize(1);
    const Position centre = unit_of(b.gs, b.legion).models.front().position;
    gants.models.front().position = Position{centre.x, centre.y + in(8)};
    // A second Termagant unit far away, so side B still has models once the first is destroyed (D-007).
    Unit other = gants;
    std::uint32_t top_unit = 0;
    std::uint32_t top_model = 0;
    for (const Unit& u : b.gs.units) {
        top_unit = std::max(top_unit, u.id.v);
        for (const Model& m : u.models) top_model = std::max(top_model, m.id.v);
    }
    other.id = UnitId{top_unit + 1};
    other.models.front().id = ModelId{top_model + 1};
    other.models.front().position = Position{centre.x + in(20), centre.y + in(14)};
    b.gs.units.push_back(other);
    Mission mission;
    // Its range circle: a 40 mm marker and 3" round it (14.01.01).
    mission.objectives.push_back(objective_area("Snare", centre, 40.0f / MM_PER_INCH + 6.0f));
    b.gs.mission = mission;
    b.gs.result_rule = ResultRule::Mission;
    for (Unit& u : b.gs.units) {
        u.points = u.side == Side::A ? 80 : 55;
        u.starting_wounds = 0;
        for (const Model& m : u.models) u.starting_wounds += m.characteristics.wounds;
    }
    drive(b.gs, [](const GameState& g) {
        return g.flow.battle_round == 1 && window_at(g, WindowTiming::EndOfPhase, Side::A) &&
               phase_of(g.flow.stage) == Phase::Command;
    });
    std::optional<GameAction> use;
    for (const GameAction& a : legal_actions(b.gs, Side::A)) {
        const auto* u = std::get_if<action::UseStratagem>(&a);
        if (u != nullptr && stratagem_label(b.gs, u->stratagem) == "d187_snare" && u->unit == b.legion) use = a;
    }
    ASSERT_TRUE(use.has_value());
    (void)paced(b.gs, *use);
    const auto snared = [](const GameState& g) {
        return std::count_if(g.rule_effects.begin(), g.rule_effects.end(),
                             [](const ActiveRuleEffect& x) { return x.objective.has_value() && x.name == "snared"; });
    };
    SCOPED_TRACE("the snare in place");
    drive(b.gs, [&](const GameState& g) { return snared(g) == 1 && !g.flow.rule_running; });
    // Side B's Movement phase: the Termagant moves 4.3" onto the objective (within range, not engaged).
    SCOPED_TRACE("side B's Move Units step");
    drive(b.gs, [](const GameState& g) { return deciding<decision::MoveUnits>(g, Side::B); });
    const UnitId gid = b.gants;
    (void)paced(b.gs, action::StartMove{gid, MoveType::Normal, std::nullopt});
    const ModelId model = unit_of(b.gs, gid).models.front().id;
    (void)paced(b.gs, action::ProposeModelMove{model, {Position{centre.x, centre.y + in(3.7f)}}});
    ASSERT_TRUE(validate_action(b.gs, Side::B, action::CommitUnitMove{}).ok());
    (void)paced(b.gs, action::CommitUnitMove{});
    SCOPED_TRACE("the reaction resolved");
    drive(b.gs, [gid](const GameState& g) {
        const Unit* u = g.find_unit(gid);
        return (u == nullptr || is_destroyed(*u)) && !g.flow.rule_running;
    });
    EXPECT_EQ(snared(b.gs), 0);
}
