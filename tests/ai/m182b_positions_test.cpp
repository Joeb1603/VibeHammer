// M182b (D-202): the bot's answers to batch 4.3's positional decisions, behind the `rule_answers` key (on by default):
// a rule's shooting made normal where the rule allows it beside snap (D-189's ST2), an Assault Disembark in place of a
// Rapid one (app 18.06), a token set up anywhere stood by an objective worth VP out of the enemy's reach (D-187's TK1),
// a surge move to the closest objective instead of a surge target (D-189's MV1), and a choice of a terrain feature,
// of the objective a secure step secures and of the objective markers alone (D-187's TR3 and OB1, D-192's F3); with the
// key off each answer is as before. And three of D-199's decisions the bot already answered legally, checked: a forced
// arrival from Strategic Reserves (Acrobatic Escape), a set-up that must be engaged with the selected unit (Miraculous
// Savior) and a charge's second selection once a target has embarked (Combat Embarkation).

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <limits>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include <nlohmann/json.hpp>

#include "bot.hpp"
#include "core/data/army_list.hpp"
#include "core/data/catalogue.hpp"
#include "core/data/datasheet.hpp"
#include "core/data/faction_index.hpp"
#include "core/data/load_error.hpp"
#include "core/data/rules_inventory.hpp"
#include "core/engine/engine.hpp"
#include "core/geometry/oval.hpp"
#include "core/geometry/terrain_shape.hpp"
#include "core/rules/record_effects.hpp"
#include "core/serialization/json.hpp"
#include "core/state/game_state.hpp"
#include "core/state/mission.hpp"
#include "core/state/objectives.hpp"
#include "core/state/queries.hpp"
#include "core/state/rule_record.hpp"
#include "core/state/transports.hpp"
#include "support/army_rules_helpers.hpp"
#include "support/engine_helpers.hpp"
#include "support/long_tail_fixtures.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::test;
using Json = nlohmann::json;

namespace {

bool has(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

// The bot as it was before M182b: every answer of D-202 off.
wh40k::ai::BotConfig without_d202(wh40k::ai::BotConfig c = {}) {
    c.move.rule_answers = 0.0;
    return c;
}

bool listed(const std::vector<GameAction>& legal, const GameAction& a) {
    return std::find(legal.begin(), legal.end(), a) != legal.end();
}

// The bot's answer to the pending decision (never stopped, always legal).
wh40k::ai::BotChoice answer(wh40k::ai::Bot& bot, const GameState& gs) {
    const Side side = gs.pending->side;
    wh40k::ai::BotChoice c = bot.decide(gs, side);
    EXPECT_FALSE(c.stopped) << c.reason;
    const ValidationResult v = validate_action(gs, side, c.action);
    EXPECT_TRUE(v.ok()) << c.reason << ": " << (v.ok() ? std::string() : v.reasons.front());
    return c;
}

// The bot answers `side`'s decisions and long_tail's neutral answers the others', until `stop` (each roll from `dice`
// when given).
template <typename Stop>
void play(wh40k::ai::Bot& bot, GameState& gs, Side side, Stop stop, DiceSource* dice = nullptr, int guard = 400) {
    for (int i = 0; i < guard && gs.pending && !stop(gs); ++i) {
        const Side who = decider(gs);
        GameAction a = long_tail::neutral(gs);
        if (who == side) {
            const wh40k::ai::BotChoice c = bot.decide(gs, who);
            ASSERT_FALSE(c.stopped) << c.reason;
            const ValidationResult v = validate_action(gs, who, c.action);
            ASSERT_TRUE(v.ok()) << c.reason << ": " << v.reasons.front();
            a = c.action;
        }
        if (dice != nullptr) {
            (void)apply_action_paced(gs, who, a, *dice);
        } else {
            (void)apply_action_paced(gs, who, a);
        }
    }
    ASSERT_TRUE(stop(gs)) << (gs.pending ? describe(gs, *gs.pending) : std::string("no decision"));
}

// ---- side A's Legionaries and side B's Termagants with the test records named (M174's and M174b's fixtures) ----

struct Rec {
    Side side;
    std::string name;
    std::vector<std::string> units;
};

Json chaos_rhino(float x = 30.0f) {
    return unit_json("chaos_chaos_space_marines/chaos_rhino.json", {{"Chaos Rhino", 1, {"Armoured tracks", "Combi-bolter"}}},
                     x);
}

// Army rules on, none of the stock lists' records, and the test records named.
Json test_scenario(const std::vector<Json>& a, const std::vector<Json>& b, const std::vector<Rec>& records) {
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

// Legionaries 12" south of ten Termagants (M174's battle()).
struct Battle {
    GameState gs;
    UnitId legion;
    UnitId gants;
};
Battle battle(const std::vector<Rec>& records, float gap = 12.0f) {
    Battle out{build(test_scenario({long_tail::legionaries()}, {long_tail::termagants()}, records)), {}, {}};
    Unit& t = unit_with(out.gs, Side::B, "Termagants");
    Unit& l = unit_with(out.gs, Side::A, "Aspiring Champion");
    row_at(t, 20, 30, +1);
    row_below(l, t.models.front(), gap);
    out.legion = l.id;
    out.gants = t.id;
    return out;
}

// An objective marker (40 mm, its 3" range) at `centre` worth `vp` to each side.
ObjectiveArea marker(const std::string& name, Position centre, int vp) {
    ObjectiveArea o;
    o.name = name;
    o.marker = true;
    o.centre = centre;
    o.diameter_mm = kObjectiveMarkerDiameterMm + 2.0f * kObjectiveMarkerRangeMm;
    o.vp = {vp, vp};
    return o;
}

// The mission's objectives, its result (D-084) and every unit's points (D-076).
void with_mission(GameState& gs, std::vector<ObjectiveArea> objectives) {
    Mission mission;
    mission.objectives = std::move(objectives);
    gs.mission = mission;
    gs.result_rule = ResultRule::Mission;
    const auto points = [](Unit& u) {
        u.points = u.side == Side::A ? 80 : 55;
        u.starting_wounds = 0;
        for (const Model& m : u.models) u.starting_wounds += m.characteristics.wounds;
    };
    for (Unit& u : gs.units) points(u);
    for (Unit& u : gs.reserves) points(u);
}

bool window_at(const GameState& gs, WindowTiming timing, Side side) {
    return window_pending(gs) && window_info(gs)->timing == timing && gs.pending->side == side;
}

std::optional<action::UseRule> offered(const GameState& gs, const std::string& record) {
    const std::uint32_t r = long_tail::record_index(gs, record);
    for (const GameAction& a : legal_actions(gs, decider(gs))) {
        if (const auto* u = std::get_if<action::UseRule>(&a); u != nullptr && u->record == r) return *u;
    }
    return std::nullopt;
}

// The closest gap (mm) from the unit's models to the objective.
float objective_gap(const Unit& u, const ObjectiveArea& o) {
    float best = std::numeric_limits<float>::infinity();
    for (const Model& m : u.models) best = std::min(best, objective_gap_mm(pose_of(m), o));
    return best;
}

// A square terrain area of one exposed feature, `half_in` each way round `c`.
TerrainArea crater(const std::string& name, Position c, float half_in) {
    const float h = in(half_in);
    TerrainArea a;
    a.name = name;
    a.shape = polygon_shape({Position{c.x - h, c.y - h}, Position{c.x + h, c.y - h}, Position{c.x + h, c.y + h},
                             Position{c.x - h, c.y + h}});
    a.features.push_back(TerrainFeature{name + " feature", TerrainCategory::Exposed, std::nullopt, a.shape});
    return a;
}

// ---- the Space Marine chapters' units (M181b's fixtures) ----

struct Factions {
    std::vector<Faction> all;
    DatasheetResolver resolve;
};

const Factions& factions() {
    static const Factions f = [] {
        Factions out;
        const auto root = repo_root();
        out.resolve = caching_datasheet_resolver(root);
        for (const FactionIndexEntry& e : faction_index(root, load_factions(root))) out.all.push_back(catalogue_faction(root, e));
        return out;
    }();
    return f;
}

const Catalogue& catalogue(const std::string& id) {
    const Faction* f = find_faction(factions().all, id);
    if (f == nullptr) throw DataError("no faction " + id);
    return *f->loaded.data;
}

const std::string kSM = "imperium_space_marines";
const std::string kBA = "imperium_blood_angels";

Json default_json(const std::string& path, float x) {
    const std::optional<ArmyUnit> u = default_unit(factions().resolve(path), path);
    Json models = Json::array();
    if (u && !u->models.empty()) {
        for (const ArmyModelGroup& g : u->models) models.push_back({{"type", g.type}, {"count", g.count}, {"weapons", g.weapons}});
    } else {
        const Json sheet = read_json_file(repo_root() / path);
        for (const Json& t : sheet.at("model_types")) {
            const int count = std::max(t.at("min").get<int>(), 1);
            models.push_back({{"type", t.at("name")}, {"count", count}, {"weapons", t.at("default_weapons")}});
        }
    }
    return {{"unit_file", path},
            {"models", models},
            {"formation", {{"ranks", 2}, {"gap_in", 0}, {"centre_x_in", x}, {"anchor", "zone_front"}}}};
}

std::string path_of(const std::string& name, const std::string& chapter) {
    for (const CatalogueDatasheet& d : catalogue(chapter).datasheets) {
        if (d.name == name && d.path) return *d.path;
    }
    throw DataError("no datasheet " + name + " in " + chapter);
}
Json chapter_unit(const std::string& name, const std::string& chapter, float x = 20.0f) {
    return default_json(path_of(name, chapter), x);
}

ArmyUnit army_unit(const Json& u) {
    ArmyUnit au;
    au.unit_file = u.at("unit_file").get<std::string>();
    for (const Json& m : u.at("models")) {
        au.models.push_back(ArmyModelGroup{m.at("type").get<std::string>(), m.at("count").get<int>(),
                                           m.at("weapons").get<std::vector<std::string>>()});
    }
    return au;
}

ArmyList list_for(const std::string& chapter, const std::string& detachment, const std::vector<Json>& units) {
    const Catalogue& c = catalogue(chapter);
    const std::string chaplain_path = path_of("Chaplain", chapter);
    const std::optional<ArmyUnit> chaplain = default_unit(factions().resolve(chaplain_path), chaplain_path);
    if (!chaplain) throw DataError("no default Chaplain (" + chaplain_path + ")");
    ArmyList l{"M182b", chapter, {*chaplain}, BattleSize::StrikeForce, std::nullopt};
    const std::vector<std::string> dets{detachment};
    l.roster = ArmyRoster{army_faction_keywords(c).front(), dets,
                          available_dispositions(c, std::span<const std::string>(dets)).front(),
                          ArmyWarlord{0, l.units[0].models.front().type}};
    for (const Json& u : units) l.units.push_back(army_unit(u));
    return l;
}

GameState chapter_battle(const std::string& chapter, const std::string& detachment, const std::vector<Json>& a) {
    Json scenario = small_battle(a, {long_tail::termagants()});
    scenario["points_limit"] = 2000;
    scenario["sides"]["A"]["deployment_zone"]["depth_in"] = 20;
    add_army_rules(scenario, list_for(chapter, detachment, a), tyranids_strike_force(), factions().all, factions().resolve);
    return build(scenario);
}

std::uint32_t chapter_record(const GameState& gs, const std::string& name) {
    for (std::uint32_t i = 0; i < gs.army_rules->records.size(); ++i) {
        if (gs.army_rules->records[i].key.name == name || record_name(gs, i) == name) return i;
    }
    throw std::logic_error("no record " + name);
}

std::optional<action::UseRule> rule_offer(const GameState& gs, Side side, std::uint32_t record, std::uint32_t effect) {
    if (!gs.pending || gs.pending->side != side) return std::nullopt;
    for (const GameAction& a : legal_actions(gs, side)) {
        const auto* u = std::get_if<action::UseRule>(&a);
        if (u != nullptr && u->record == record && u->effect == effect) return *u;
    }
    return std::nullopt;
}

GameState stage_at(GameState gs, Stage stage, Side turn, int round) {
    gs.flow.stage = stage;
    gs.flow.battle_round = round;
    gs.flow.turn_in_round = turn == gs.first_turn ? 0 : 1;
    gs.command_points = {3, 3};
    return gs;
}

void paced(GameState& gs, const GameAction& a, std::vector<int> faces = {}) {
    ScriptedDice dice{std::move(faces)};
    const ValidationResult v = validate_action(gs, gs.pending->side, a);
    ASSERT_TRUE(v.ok()) << v.reasons.front();
    (void)apply_action_paced(gs, gs.pending->side, a, dice);
    EXPECT_EQ(dice.remaining(), 0u);
}

bool in_reserves(const GameState& gs, UnitId id) {
    return std::any_of(gs.reserves.begin(), gs.reserves.end(), [id](const Unit& u) { return u.id == id; });
}

float gap_in(const GameState& gs, UnitId a, UnitId b) {
    float best = 1e9f;
    for (const Model& x : gs.find_unit(a)->models) {
        for (const Model& y : gs.find_unit(b)->models) best = std::min(best, base_distance(pose_of(x), pose_of(y)));
    }
    return best / MM_PER_INCH;
}

}  // namespace

// ==== Item 1: a rule's shooting, normal beside snap (D-189's ST2) ====

TEST(M182b_RuleShoot, ItShootsNormallyWhereTheRuleAllowsItBesideSnapShooting) {
    GameState gs = long_tail::guns_blazing_decision();
    ASSERT_TRUE(gs.pending && std::holds_alternative<decision::RuleShoot>(gs.pending->kind));
    ASSERT_TRUE(gs.flow.rule_shooter.has_value());
    gs.flow.rule_shooter->snap = true;    // "snap shooting (15.09), or normal shooting" (d189_snap's form)
    gs.flow.rule_shooter->normal = true;
    const Side side = gs.pending->side;
    const UnitId unit = std::get<decision::RuleShoot>(gs.pending->kind).unit;
    const std::vector<GameAction> legal = legal_actions(gs, side);
    ASSERT_TRUE(listed(legal, action::Shoot{unit, ShootingType::Snap, {}}));
    ASSERT_TRUE(listed(legal, action::Shoot{unit, ShootingType::Normal, {}}));
    wh40k::ai::Bot bot;
    const wh40k::ai::BotChoice on = answer(bot, gs);
    const auto* shot = std::get_if<action::Shoot>(&on.action);
    ASSERT_NE(shot, nullptr) << on.reason;
    EXPECT_EQ(shot->type, ShootingType::Normal);
    EXPECT_FALSE(shot->shots.empty());
    EXPECT_TRUE(has(on.reason, "D-202")) << on.reason;
    EXPECT_EQ(bot.fallbacks(), 0u);
    // The key off: the first type listed, snap shooting (as M181b).
    wh40k::ai::Bot off(without_d202());
    const wh40k::ai::BotChoice before = answer(off, gs);
    ASSERT_TRUE(std::holds_alternative<action::Shoot>(before.action)) << before.reason;
    EXPECT_EQ(std::get<action::Shoot>(before.action).type, ShootingType::Snap);
    // With one type only the answer is the same either way.
    GameState plain = long_tail::guns_blazing_decision();
    wh40k::ai::Bot again;
    wh40k::ai::Bot off_again(without_d202());
    EXPECT_EQ(answer(again, plain).action, answer(off_again, plain).action);
}

// ==== Item 2: a forced arrival (D-199: Acrobatic Escape's ArrivalRules::must) ====

TEST(M182b_ForcedArrival, TheCallidusArrivesInItsFirstTurnAndNeverTriesToStay) {
    for (const bool key : {true, false}) {
        SCOPED_TRACE(key ? "rule_answers on" : "rule_answers off");
        GameState gs = chapter_battle(kSM, "Gladius Task Force", {chapter_unit("Callidus Assassin", kSM, 20)});
        const UnitId callidus = unit_with(gs, Side::A, "Callidus Assassin").id;
        const std::uint32_t record = chapter_record(gs, "Acrobatic Escape");
        gs.first_turn = Side::B;
        start_game_paced(gs);
        long_tail::drive(gs, [record](const GameState& g) { return rule_offer(g, Side::A, record, 1).has_value(); });
        paced(gs, *rule_offer(gs, Side::A, record, 1));
        ASSERT_TRUE(in_reserves(gs, callidus));
        long_tail::drive(gs, [](const GameState& g) { return long_tail::deciding<decision::MoveUnits>(g, Side::A); });
        ASSERT_EQ(gs.flow.battle_round, 1);
        wh40k::ai::Bot bot(key ? wh40k::ai::BotConfig{} : without_d202());
        play(bot, gs, Side::A, [callidus](const GameState& g) {
            return g.find_unit(callidus) != nullptr || phase_of(g.flow.stage) != Phase::Movement;
        });
        EXPECT_FALSE(in_reserves(gs, callidus));
        EXPECT_NE(gs.find_unit(callidus), nullptr);
        EXPECT_EQ(bot.fallbacks(), 0u);
    }
}

// ==== Item 3: a set-up that must be engaged with the selected unit (D-199: Miraculous Savior) ====

TEST(M182b_MiraculousSavior, TheSanguinorIsSetUpEngagedWithTheChargingUnitByEveryBot) {
    Json sanguinor = chapter_unit("The Sanguinor", kBA, 40);
    sanguinor["reserves"] = true;
    sanguinor["points"] = 260;
    sanguinor.erase("formation");
    GameState start = chapter_battle(kBA, "Angelic Inheritors", {sanguinor, chapter_unit("Intercessor Squad", kBA, 20)});
    const UnitId sanguinor_id = start.reserves.at(0).id;
    const UnitId squad = unit_with(start, Side::A, "Intercessor Sergeant").id;
    const UnitId gants = unit_with(start, Side::B, "Termagants").id;
    const std::uint32_t record = chapter_record(start, "Miraculous Savior");
    row_at(*start.find_unit(squad), 20.0f, 20.0f, -1);
    row_at(*start.find_unit(gants), 20.0f, 21.75f, +1);
    start.find_unit(gants)->turn_flags.made_charge_move = true;
    start = stage_at(start, Stage::Charge, Side::B, 2);
    start.pending = compute_decision(start);
    paced(start, action::EndChargeStep{});
    long_tail::drive(start, [record](const GameState& g) { return rule_offer(g, Side::A, record, 0).has_value(); });
    paced(start, *rule_offer(start, Side::A, record, 0));
    if (long_tail::deciding<decision::SelectRuleTargets>(start, Side::A)) paced(start, action::SelectRuleTargets{{gants}});
    ASSERT_TRUE(long_tail::deciding<decision::SetUpByRule>(start, Side::A)) << describe(start, *start.pending);
    wh40k::ai::BotConfig no_positions = without_d202();
    no_positions.move.rule_positions = 0.0;
    for (const wh40k::ai::BotConfig& config : {wh40k::ai::BotConfig{}, without_d202(), no_positions}) {
        GameState gs = start;
        wh40k::ai::Bot bot(config);
        const wh40k::ai::BotChoice c = answer(bot, gs);
        ASSERT_TRUE(std::holds_alternative<action::DeployUnit>(c.action)) << c.reason;
        EXPECT_FALSE(is_template(c.action));
        paced(gs, c.action);
        ASSERT_NE(gs.find_unit(sanguinor_id), nullptr);
        EXPECT_LE(gap_in(gs, sanguinor_id, gants), 2.0f + 0.01f);
        EXPECT_EQ(bot.fallbacks(), 0u);
    }
}

// ==== Item 4: a charge's second selection once a target has embarked (D-199: Combat Embarkation) ====

TEST(M182b_CombatEmbarkation, TheChargingBotSelectsNewTargetsWithTheSameRollAndEndsItsCharge) {
    GameState start = chapter_battle(kSM, "Gladius Task Force",
                                     {chapter_unit("Repulsor", kSM, 30), chapter_unit("Intercessor Squad", kSM, 10)});
    const UnitId repulsor = unit_with(start, Side::A, "Repulsor").id;
    const UnitId squad = unit_with(start, Side::A, "Intercessor Sergeant").id;
    const UnitId gants = unit_with(start, Side::B, "Termagants").id;
    const std::uint32_t record = chapter_record(start, "Combat Embarkation");
    Model& rep = start.find_unit(repulsor)->models.front();
    rep.position = Position{in(30.0f), in(24.0f), 0.0f};
    const float squad_y = 24.0f - rep.base.diameter_mm / 2.0f / MM_PER_INCH - 1.0f - 16.0f / MM_PER_INCH;
    row_at(*start.find_unit(squad), 25.85f, squad_y, -1);
    row_at(*start.find_unit(gants), 25.0f, squad_y - 5.5f, -1);
    start = stage_at(start, Stage::Charge, Side::B, 2);
    start.pending = compute_decision(start);
    paced(start, action::DeclareCharge{gants});
    for (int i = 0; i < 20 && !long_tail::deciding<decision::SelectChargeTargets>(start, Side::B); ++i) {
        if (roll_pending(start)) {
            paced(start, long_tail::neutral(start), {6, 6});
        } else {
            paced(start, long_tail::neutral(start));
        }
    }
    ASSERT_TRUE(long_tail::deciding<decision::SelectChargeTargets>(start, Side::B));
    paced(start, action::StartChargeMove{gants, {squad}});
    ASSERT_TRUE(rule_offer(start, Side::A, record, 0).has_value());
    paced(start, *rule_offer(start, Side::A, record, 0));
    paced(start, action::SelectRuleTargets{{squad}});
    ASSERT_NE(find_embarked(start, squad), nullptr);
    ASSERT_TRUE(long_tail::deciding<decision::SelectChargeTargets>(start, Side::B)) << describe(start, *start.pending);
    for (const bool key : {true, false}) {
        SCOPED_TRACE(key ? "rule_answers on" : "rule_answers off");
        GameState gs = start;
        wh40k::ai::Bot bot(key ? wh40k::ai::BotConfig{} : without_d202());
        const wh40k::ai::BotChoice c = answer(bot, gs);
        if (const auto* m = std::get_if<action::StartChargeMove>(&c.action)) {
            EXPECT_EQ(std::find(m->targets.begin(), m->targets.end(), squad), m->targets.end());  // embarked: none
            EXPECT_NE(std::find(m->targets.begin(), m->targets.end(), repulsor), m->targets.end());  // the new target
        } else {
            EXPECT_TRUE(std::holds_alternative<action::SkipChargeMove>(c.action)) << c.reason;
        }
        // The bot then makes (or skips) the charge move to its end, with no fallback.
        play(bot, gs, Side::B, [gants](const GameState& g) {
            return !(g.flow.move && g.flow.move->unit == gants) &&
                   !long_tail::deciding<decision::SelectChargeTargets>(g, Side::B);
        });
        EXPECT_EQ(bot.fallbacks(), 0u);
    }
}

// ==== Item 5: an Assault Disembark (app 18.06) in place of a Rapid one ====

TEST(M182b_Disembark, AnAssaultDisembarkAfterTheTransportsNormalMoveSoTheUnitCanStillCharge) {
    Json legion = long_tail::legionaries();
    legion.erase("formation");
    legion["embarked_in"] = 1;
    GameState gs = build(test_scenario({legion, chaos_rhino(30.0f)}, {long_tail::termagants()},
                                       {{Side::A, "d189_ramp", {"Chaos Rhino"}}}));
    const UnitId legion_id = gs.embarked.at(0).unit.id;
    const UnitId rhino = unit_with(gs, Side::A, "Chaos Rhino").id;
    start_game_paced(gs);
    long_tail::drive(gs, [](const GameState& g) {
        return g.flow.battle_round == 1 && long_tail::deciding<decision::MoveUnits>(g, Side::A);
    });
    // The Rhino has made its Normal move.
    gs.find_unit(rhino)->phase_flags.selected_to_move = true;
    gs.find_unit(rhino)->phase_flags.made_normal_move = true;
    gs.pending = compute_decision(gs);
    const action::StartDisembark assault{legion_id, DisembarkMode::Assault};
    const action::StartDisembark rapid{legion_id, DisembarkMode::Rapid};
    const std::vector<GameAction> legal = legal_actions(gs, Side::A);
    ASSERT_TRUE(listed(legal, assault));
    ASSERT_TRUE(listed(legal, rapid));
    wh40k::ai::Bot bot;
    const wh40k::ai::BotChoice on = answer(bot, gs);
    EXPECT_EQ(on.action, GameAction{assault}) << on.reason;
    EXPECT_TRUE(has(on.reason, "D-202")) << on.reason;
    // The key off: the Rapid Disembark (18.04), as before.
    wh40k::ai::Bot off(without_d202());
    EXPECT_EQ(answer(off, gs).action, GameAction{rapid});
    // Without the record the answer is the same either way.
    GameState no_record = build(test_scenario({legion, chaos_rhino(30.0f)}, {long_tail::termagants()}, {}));
    start_game_paced(no_record);
    long_tail::drive(no_record, [](const GameState& g) {
        return g.flow.battle_round == 1 && long_tail::deciding<decision::MoveUnits>(g, Side::A);
    });
    Unit& r = unit_with(no_record, Side::A, "Chaos Rhino");
    r.phase_flags.selected_to_move = true;
    r.phase_flags.made_normal_move = true;
    no_record.pending = compute_decision(no_record);
    wh40k::ai::Bot plain_on;
    wh40k::ai::Bot plain_off(without_d202());
    EXPECT_EQ(answer(plain_on, no_record).action, answer(plain_off, no_record).action);
}

// ==== Item 6: a token set up anywhere (D-187's TK1) ====

TEST(M182b_Token, AnAnywhereTokenStandsByTheObjectiveWorthTheMostOutOfTheEnemysReach) {
    Json legion = long_tail::legionaries();
    legion.erase("formation");
    legion["reserves"] = true;
    legion["points"] = 90;
    GameState gs = build(test_scenario({legion}, {long_tail::termagants()}, {{Side::A, "d187_homer", {"Legionaries"}}}));
    const Position gants = unit_with(gs, Side::B, "Termagants").models.front().position;
    // Worth the most but 4" from the Termagants; worth 3 in side A's corner; worth 1 in the other corner.
    with_mission(gs, {marker("Near", Position{gants.x, gants.y - in(4.0f), 0.0f}, 6),
                      marker("Far", Position{in(50.0f), in(6.0f), 0.0f}, 1),
                      marker("Home", Position{in(8.0f), in(6.0f), 0.0f}, 3)});
    start_game_paced(gs);
    long_tail::drive(gs, [](const GameState& g) {
        return g.flow.battle_round == 1 && window_at(g, WindowTiming::StartOfBattleRound, Side::A);
    });
    ASSERT_TRUE(offered(gs, "d187_homer"));
    paced(gs, *offered(gs, "d187_homer"));
    ASSERT_TRUE(long_tail::deciding<decision::PlaceMarker>(gs, Side::A)) << describe(gs, *gs.pending);
    const std::vector<GameAction> legal = legal_actions(gs, Side::A);
    const auto spot = std::find_if(legal.begin(), legal.end(),
                                   [](const GameAction& a) { return std::holds_alternative<action::PlaceMarker>(a); });
    ASSERT_NE(spot, legal.end());
    wh40k::ai::Bot bot;
    const wh40k::ai::BotChoice on = answer(bot, gs);
    const auto* placed = std::get_if<action::PlaceMarker>(&on.action);
    ASSERT_NE(placed, nullptr) << on.reason;
    EXPECT_TRUE(has(on.reason, "D-202")) << on.reason;
    const BasePose token{placed->position, Base{BaseShape::Round, 40.0f, 0.0f}, 0.0f};
    EXPECT_TRUE(within_objective(token, gs.mission->objectives[2])) << on.reason;  // "Home"
    float enemy = std::numeric_limits<float>::infinity();
    for (const Model& m : unit_with(gs, Side::B, "Termagants").models) enemy = std::min(enemy, base_distance(token, pose_of(m)));
    EXPECT_GT(enemy, in(11.0f));  // room for the unit's set-up by it: within 3" of it, more than 8" from the enemy
    // The key off: the engine's spot (D-004), as before (the unit in reserves has no model to ring).
    wh40k::ai::Bot off(without_d202());
    EXPECT_EQ(answer(off, gs).action, *spot);
}

// ==== Item 7: a surge move to the closest objective instead of a surge target (D-189's MV1) ====

TEST(M182b_Surge, ASurgeMoveGoesToAnObjectiveWorthVpInsteadAndTheBotMakesIt) {
    Battle b = battle({{Side::B, "d166_blood_surge", {"Termagants"}}, {Side::B, "d189_purge", {"Termagants"}}}, 14.0f);
    start_game_paced(b.gs);
    long_tail::drive(b.gs, [](const GameState& g) { return long_tail::deciding<decision::Shoot>(g, Side::A); });
    action::Shoot fire{b.legion, ShootingType::Normal, {}};
    const Model& shooter = b.gs.find_unit(b.legion)->models.front();
    for (std::size_t i = 0; i < shooter.weapons.size(); ++i) {
        if (shooter.weapons[i].name == "Boltgun") fire.shots.push_back(ShotDeclaration{shooter.id, i, 0, b.gants});
    }
    (void)apply_action_paced(b.gs, Side::A, fire);
    long_tail::AlwaysRoll six(6);
    long_tail::AlwaysRoll one(1);
    for (int i = 0; i < 400 && b.gs.pending && !long_tail::deciding<decision::SurgeMove>(b.gs, Side::B); ++i) {
        const auto* r = std::get_if<decision::RollDice>(&b.gs.pending->kind);
        DiceSource& dice = r != nullptr && r->roll == RollKind::Save ? static_cast<DiceSource&>(one) : six;
        (void)apply_action_paced(b.gs, decider(b.gs), long_tail::neutral(b.gs), dice);
    }
    ASSERT_TRUE(long_tail::deciding<decision::SurgeMove>(b.gs, Side::B));
    // An objective marker 6" north of the Termagants, worth VP to side B.
    const Unit& t = *b.gs.find_unit(b.gants);
    const Position north{t.models.back().position.x, t.models.back().position.y + in(6.0f), 0.0f};
    with_mission(b.gs, {marker("North", north, 4)});
    ASSERT_FALSE(unit_within_range_of_objective(b.gs, *b.gs.find_unit(b.gants)));
    const action::StartSurgeMove instead{b.gants, b.legion, std::size_t{0}, true};
    ASSERT_TRUE(listed(legal_actions(b.gs, Side::B), instead));
    wh40k::ai::Bot bot;
    const wh40k::ai::BotChoice on = answer(bot, b.gs);
    EXPECT_EQ(on.action, GameAction{instead}) << on.reason;
    EXPECT_TRUE(has(on.reason, "D-202")) << on.reason;
    // The key off: the surge move at its surge target (M169's answer).
    wh40k::ai::Bot off(without_d202());
    const wh40k::ai::BotChoice before = answer(off, b.gs);
    const auto* at_target = std::get_if<action::StartSurgeMove>(&before.action);
    ASSERT_NE(at_target, nullptr) << before.reason;
    EXPECT_FALSE(at_target->instead);
    // Worth nothing to side B: at its surge target with the key on too.
    GameState worthless = b.gs;
    worthless.mission->objectives[0].vp = {0, 0};
    wh40k::ai::Bot zero;
    const wh40k::ai::BotChoice z = answer(zero, worthless);
    ASSERT_TRUE(std::holds_alternative<action::StartSurgeMove>(z.action)) << z.reason;
    EXPECT_FALSE(std::get<action::StartSurgeMove>(z.action).instead);
    // The bot makes the move (its roll, the models' moves towards the marker, the commit), no fallback.
    GameState played = b.gs;
    const float gap_before = objective_gap(*played.find_unit(b.gants), played.mission->objectives[0]);
    long_tail::AlwaysRoll four(4);
    (void)apply_action_paced(played, Side::B, on.action, four);
    play(bot, played, Side::B, [](const GameState& g) { return g.flow.surges.empty(); }, &four, 80);
    EXPECT_EQ(bot.fallbacks(), 0u);
    EXPECT_LT(objective_gap(*played.find_unit(b.gants), played.mission->objectives[0]), gap_before - in(1.0f));
}

// ==== Item 8: a terrain feature, the objective secured and the objective markers alone ====

TEST(M182b_RuleOption, AFeatureHoldingTheEnemyUnitTheStepNames) {
    Battle b = battle({{Side::A, "d187_identify", {"Legionaries"}}});
    // An empty crater listed first, and one round the Termagants.
    b.gs.terrain.push_back(crater("empty", Position{in(52.0f), in(8.0f), 0.0f}, 2.0f));
    b.gs.terrain.push_back(crater("crater", b.gs.find_unit(b.gants)->models.front().position, 3.0f));
    start_game_paced(b.gs);
    long_tail::drive(b.gs, [](const GameState& g) {
        return g.flow.battle_round == 1 && window_at(g, WindowTiming::CommandAbilities, Side::A);
    });
    ASSERT_TRUE(offered(b.gs, "d187_identify"));
    paced(b.gs, *offered(b.gs, "d187_identify"));
    ASSERT_TRUE(long_tail::deciding<decision::ChooseRuleOption>(b.gs, Side::A)) << describe(b.gs, *b.gs.pending);
    ASSERT_EQ(std::get<decision::ChooseRuleOption>(b.gs.pending->kind).options, 2u);
    wh40k::ai::Bot bot;
    const wh40k::ai::BotChoice on = answer(bot, b.gs);
    EXPECT_EQ(on.action, GameAction{action::ChooseRuleOption{1}}) << on.reason;
    EXPECT_TRUE(has(on.reason, "D-202")) << on.reason;
    wh40k::ai::Bot off(without_d202());
    EXPECT_EQ(answer(off, b.gs).action, GameAction{action::ChooseRuleOption{0}});
}

TEST(M182b_RuleOption, TheSecureStepSecuresTheObjectiveWorthTheMost) {
    Battle b = battle({{Side::A, "d187_seize", {"Legionaries"}}});
    const Unit& l = *b.gs.find_unit(b.legion);
    with_mission(b.gs, {marker("Low", l.models.front().position, 1), marker("High", l.models.back().position, 4)});
    start_game_paced(b.gs);
    long_tail::drive(b.gs, [](const GameState& g) {
        return long_tail::deciding<decision::ChooseRuleOption>(g, Side::A) || g.flow.battle_round > 2;
    });
    ASSERT_TRUE(long_tail::deciding<decision::ChooseRuleOption>(b.gs, Side::A));
    ASSERT_EQ(std::get<decision::ChooseRuleOption>(b.gs.pending->kind).options, 2u);
    const RuleRecord seize = test_record("d187_seize");
    const std::vector<std::uint32_t> candidates =
        secure_candidates(b.gs, Side::A, b.legion, std::get<RecordSecure>(seize.effects[0].steps.at(0)));
    ASSERT_EQ(candidates, (std::vector<std::uint32_t>{0, 1}));
    wh40k::ai::Bot bot;
    const wh40k::ai::BotChoice on = answer(bot, b.gs);
    EXPECT_EQ(on.action, GameAction{action::ChooseRuleOption{1}}) << on.reason;  // "High"
    EXPECT_TRUE(has(on.reason, "D-202")) << on.reason;
    wh40k::ai::Bot off(without_d202());
    EXPECT_EQ(answer(off, b.gs).action, GameAction{action::ChooseRuleOption{0}});
}

TEST(M182b_RuleOption, AChoiceOfTheObjectiveMarkersAloneTakesTheOneWorthTheMost) {
    Battle b = battle({{Side::A, "d192_vowed", {}}});
    with_mission(b.gs, {marker("Low", Position{in(10.0f), in(20.0f), 0.0f}, 1),
                        marker("High", Position{in(50.0f), in(20.0f), 0.0f}, 3)});
    // The army's named choice at the start of battle round 1 (the first listed either way), then its Command phase.
    start_game_paced(b.gs);
    long_tail::drive(b.gs, [](const GameState& g) {
        return g.flow.battle_round == 1 && window_at(g, WindowTiming::CommandAbilities, Side::A);
    });
    ASSERT_TRUE(offered(b.gs, "d192_vowed"));
    paced(b.gs, *offered(b.gs, "d192_vowed"));
    ASSERT_TRUE(long_tail::deciding<decision::ChooseRuleOption>(b.gs, Side::A)) << describe(b.gs, *b.gs.pending);
    ASSERT_EQ(std::get<decision::ChooseRuleOption>(b.gs.pending->kind).options, 2u);
    wh40k::ai::Bot bot;
    const wh40k::ai::BotChoice on = answer(bot, b.gs);
    EXPECT_EQ(on.action, GameAction{action::ChooseRuleOption{1}}) << on.reason;
    EXPECT_TRUE(has(on.reason, "D-202")) << on.reason;
    wh40k::ai::Bot off(without_d202());
    EXPECT_EQ(answer(off, b.gs).action, GameAction{action::ChooseRuleOption{0}});
    // With the chooser weighing choices (its rule_choices key on), the chooser's answer stands where it has one.
    wh40k::ai::BotConfig weighed;
    weighed.move.rule_choices = 1.0;
    wh40k::ai::Bot chooser(weighed);
    (void)answer(chooser, b.gs);
}
