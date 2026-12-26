// M181 (D-198): batch 4.3's long tail, part 1 (the coordinator's ruling of 2026-12-25 splits D-178's "M181" into M181,
// M181b and M181c). Twelve texts that wait for small forms, each tested as AR_<Rule>: Tactical Focus (M175), DEVOUT
// PUSH and Singular Will (M176), Adept of the Omnissiah (M177), Power of the Rosette, Tox-cycler and Thundershock
// (M180), Dead-shot, Spy Network, Selfless Protector, Death Vision of Sanguinius and Master of Wolves with Howling
// Onslaught (the survey's "M181" rows). The forms they needed (D-198): a pile-in or consolidation move of up to D3+3"
// (F1: rolled as the move starts, `RollDice{FightMove}`; a stratagem's pile_in_step WHEN), a rule heard when another
// friendly unit is targeted (F2), a D6 for CP each time a stratagem targets the unit (F3), an addition bounded on D and a
// has_shot trigger's "hit_with" (F4), the units a named weapon targeted and the units within range of a selection (F5),
// opponent_gains_cp (F6), the hand-written "selfless_protector" (F7), Lone Operative lost by a triggered effect (F8), a
// rule heard when its own model was destroyed, with a D6 modified by the enemy units it was engaged with (F9), and a
// choice of one option kept under a name (F10).

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/data/army_list.hpp"
#include "core/data/catalogue.hpp"
#include "core/data/faction_index.hpp"
#include "core/data/load_error.hpp"
#include "core/data/muster.hpp"
#include "core/data/rule_records.hpp"
#include "core/data/rules_inventory.hpp"
#include "core/dice/dice.hpp"
#include "core/engine/engine.hpp"
#include "core/engine/internal.hpp"
#include "core/engine/movement.hpp"
#include "core/engine/replay.hpp"
#include "core/rules/attacks.hpp"
#include "core/rules/characteristics.hpp"
#include "core/rules/core_abilities.hpp"
#include "core/rules/fight.hpp"
#include "core/rules/modifier_pipeline.hpp"
#include "core/rules/record_effects.hpp"
#include "core/rules/record_stratagems.hpp"
#include "core/rules/shooting.hpp"
#include "core/rules/stratagem_targets.hpp"
#include "core/serialization/json.hpp"
#include "core/state/game_state.hpp"
#include "core/state/rule_record.hpp"
#include "core/state/rule_uses.hpp"
#include "core/state/stratagems.hpp"
#include "core/state/triggered_rules.hpp"
#include "support/army_rules_helpers.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using wh40k::test::attack_profile;
using wh40k::test::build;
using wh40k::test::decider;
using wh40k::test::in;
using wh40k::test::repo_root;
using wh40k::test::row_at;
using wh40k::test::row_below;
using wh40k::test::small_battle;
using wh40k::test::tyranids_strike_force;
using wh40k::test::unit_json;
using wh40k::test::unit_with;
using Json = nlohmann::json;

namespace {

// ---- the factions: every catalogue's ----

struct Factions {
    std::vector<Faction> all;
    DatasheetResolver resolve;
};

const Factions& factions() {
    static const Factions f = [] {
        Factions out;
        const auto root = repo_root();
        out.resolve = caching_datasheet_resolver(root);
        out.all = catalogue_factions(root, faction_index(root, load_factions(root)));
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
const std::string kBT = "imperium_black_templars";
const std::string kBA = "imperium_blood_angels";
const std::string kDA = "imperium_dark_angels";
const std::string kIH = "imperium_iron_hands";
const std::string kSW = "imperium_space_wolves";

// The catalogue's default unit of the datasheet at `path`, as a scenario unit (a row at `x`).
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

// The chapter catalogue's default unit of the datasheet named `name` (an allied one too).
Json unit_of(const std::string& name, const std::string& chapter, float x = 20.0f) {
    const CatalogueDatasheet* d = find_offered(catalogue(chapter), name);
    if (d == nullptr || !d->path) throw DataError("no datasheet " + name + " in " + chapter);
    return default_json(*d->path, x);
}

Json termagants(float x = 20.0f) {
    return unit_json("tyranids/termagants.json", {{"Termagants", 10, {"Fleshborer", "Chitinous claws and teeth"}}}, x);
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

// A Strike Force roster of `detachment` in the chapter's catalogue: a Chaplain (the Warlord) and the scenario's own
// units, with `enhancement` on the scenario's unit at `bearer` when given, so the inventory lists the detachment's
// rules, its stratagems, the enhancement and the units' datasheets' rules (D-147).
struct Enhanced {
    std::string name;
    std::size_t bearer = 0;
};
ArmyList list_for(const std::string& chapter, const std::string& detachment, const std::vector<Json>& units,
                  const std::optional<Enhanced>& enhancement) {
    const Catalogue& c = catalogue(chapter);
    const CatalogueDatasheet* d = find_offered(c, "Chaplain");
    if (d == nullptr || !d->path) throw DataError("no Chaplain in " + chapter);
    const std::optional<ArmyUnit> chaplain = default_unit(factions().resolve(*d->path), *d->path);
    if (!chaplain) throw DataError("no default Chaplain (" + *d->path + ")");
    ArmyList l{"M181", chapter, {*chaplain}, BattleSize::StrikeForce, std::nullopt};
    const std::vector<std::string> dets{detachment};
    l.roster = ArmyRoster{army_faction_keywords(c).front(), dets,
                          available_dispositions(c, std::span<const std::string>(dets)).front(),
                          ArmyWarlord{0, l.units[0].models.front().type}};
    for (const Json& u : units) l.units.push_back(army_unit(u));
    if (enhancement) {
        ArmyUnit& bearer = l.units.at(enhancement->bearer + 1);
        bearer.enhancement = ArmyEnhancement{enhancement->name, detachment, bearer.models.front().type};
    }
    return l;
}

// Side A the chapter's units (army rules on), side B the stock Tyranids' units `b`.
Json battle_json(const std::string& chapter, const std::string& detachment, const std::vector<Json>& a,
                 const std::vector<Json>& b = {termagants()}, const std::optional<Enhanced>& enhancement = std::nullopt) {
    std::vector<Json> units = a;
    if (enhancement) {
        Json& bearer = units.at(enhancement->bearer);
        bearer["enhancement"] = Json{{"name", enhancement->name}, {"model", bearer.at("models").at(0).at("type")}};
    }
    Json scenario = small_battle(units, b);
    scenario["points_limit"] = 2000;
    scenario["sides"]["A"]["deployment_zone"]["depth_in"] = 20;
    wh40k::core::add_army_rules(scenario, list_for(chapter, detachment, a, enhancement), tyranids_strike_force(),
                                factions().all, factions().resolve);
    return scenario;
}
GameState battle(const std::string& chapter, const std::string& detachment, const std::vector<Json>& a,
                 const std::vector<Json>& b = {termagants()}, const std::optional<Enhanced>& enhancement = std::nullopt) {
    return build(battle_json(chapter, detachment, a, b, enhancement));
}

// The side's unit of that datasheet.
Unit& unit_named(GameState& gs, Side side, const std::string& name) {
    for (Unit& u : gs.units) {
        if (u.side == side && u.name == name) return u;
    }
    throw std::logic_error("no unit " + name);
}

// ---- the records ----

std::uint32_t record_index(const GameState& gs, const std::string& name) {
    for (std::uint32_t i = 0; i < gs.army_rules->records.size(); ++i) {
        if (gs.army_rules->records[i].key.name == name || record_name(gs, i) == name) return i;
    }
    throw std::logic_error("no record " + name);
}

// A record of the milestone, by "<catalogue>/<file>" under data/rules/imperium_<catalogue>/.
Json record_json(const std::string& path) {
    return read_json_file(repo_root() / "data/rules" / ("imperium_" + path + ".json"));
}
RuleRecord parsed(const std::string& path) { return parse_rule_record(record_json(path), path); }

std::string record_refusal(const Json& record) {
    try {
        (void)parse_rule_record(record, "test");
    } catch (const DataError& e) {
        return e.what();
    }
    return "accepted";
}
bool has(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

Stratagem stratagem_named(const GameState& gs, Side side, const std::string& name) {
    for (const Stratagem s : faction_stratagems(gs, side)) {
        if (stratagem_label(gs, s) == name) return s;
    }
    throw std::logic_error("no stratagem " + name);
}

GameState at(GameState gs, Stage stage, Side turn, int round = 1) {
    gs.flow.stage = stage;
    gs.flow.battle_round = round;
    gs.flow.turn_in_round = turn == gs.first_turn ? 0 : 1;
    gs.command_points = {3, 3};
    return gs;
}

std::set<std::uint32_t> triggered_effects(const GameState& gs, const detail::Trigger& t, std::uint32_t record) {
    std::set<std::uint32_t> out;
    for (const TriggeredRule& r : detail::triggered_rules(gs, t)) {
        if (r.record == record) out.insert(r.effect);
    }
    return out;
}
std::vector<TriggeredRule> triggered_of(const GameState& gs, const detail::Trigger& t, std::uint32_t record) {
    std::vector<TriggeredRule> out;
    for (const TriggeredRule& r : detail::triggered_rules(gs, t)) {
        if (r.record == record) out.push_back(r);
    }
    return out;
}
detail::Trigger trigger_of(RecordTrigger kind, std::optional<UnitId> unit = std::nullopt) {
    detail::Trigger t;
    t.kind = kind;
    t.unit = unit;
    return t;
}

// Runs the queued rules to their end: each rule roll with the next of `faces`, every queued offer (an optional rule's
// window) declined, the casualties of their mortal wounds ordered as listed first (06.02).
void run_rules(GameState& gs, std::vector<int> faces, detail::Events& events) {
    std::erase_if(gs.flow.rule_queue, [](const QueuedRule& q) { return q.offer.has_value(); });
    ScriptedDice dice{std::move(faces)};
    for (int guard = 0; guard < 60 && detail::triggered_rules_pending(gs); ++guard) {
        if (const auto d = detail::triggered_rule_decision(gs)) {
            if (const auto* roll = std::get_if<decision::RollDice>(&d->kind)) {
                detail::make_rule_roll(gs, roll->roll, dice, events);
                continue;
            }
            ASSERT_TRUE(std::holds_alternative<decision::OrderCasualties>(d->kind)) << describe(gs, *d);
            gs.pending = d;
            const std::vector<GameEvent> more = apply_action_paced(gs, d->side, wh40k::test::neutral_action(gs), dice);
            events.insert(events.end(), more.begin(), more.end());
            continue;
        }
        detail::triggered_rule_progress(gs, events);
    }
    EXPECT_FALSE(detail::triggered_rules_pending(gs));
    EXPECT_EQ(dice.remaining(), 0u);
}

// ---- paced play ----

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
    return wh40k::test::neutral_action(gs);
}

template <typename Stop>
void drive(GameState& gs, Stop stop, int guard = 800) {
    for (int i = 0; i < guard && gs.pending && !stop(gs); ++i) {
        if (phase_of(gs.flow.stage) == Phase::Fight) gs.command_points = {3, 3};
        apply_action_paced(gs, decider(gs), neutral(gs));
    }
    ASSERT_TRUE(stop(gs)) << (gs.pending ? describe(gs, *gs.pending) : std::string("no decision"));
}

template <typename D>
bool deciding(const GameState& gs, Side side) {
    return gs.pending && std::holds_alternative<D>(gs.pending->kind) && gs.pending->side == side;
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

std::vector<action::UseStratagem> uses_of(const GameState& gs, Side side, Stratagem s) {
    std::vector<action::UseStratagem> out;
    for (const GameAction& a : legal_actions(gs, side)) {
        const auto* u = std::get_if<action::UseStratagem>(&a);
        if (u != nullptr && u->stratagem == s && !u->discount) out.push_back(*u);
    }
    return out;
}

// A Shoot of `shooter` with each model's first weapon that can target `target` (10.02).
action::Shoot volley_at(const GameState& gs, UnitId shooter, UnitId target) {
    action::Shoot s{shooter, ShootingType::Normal, {}};
    const Unit& u = *gs.find_unit(shooter);
    const std::vector<ShotDeclaration> options = shot_options(gs, u, ShootingType::Normal);
    for (const Model& m : u.models) {
        const auto o = std::find_if(options.begin(), options.end(),
                                    [&](const ShotDeclaration& x) { return x.model == m.id && x.target == target; });
        if (o != options.end()) s.shots.push_back(*o);
    }
    return s;
}

template <typename A>
std::optional<A> legal_of(const GameState& gs, Side side, UnitId unit) {
    for (const GameAction& a : legal_actions(gs, side)) {
        const auto* x = std::get_if<A>(&a);
        if (x != nullptr && x->unit == unit) return *x;
    }
    return std::nullopt;
}

// Side A's `unit` engaged with the Termagants from the start (both fight), paced play up to `D` for side A.
template <typename D>
GameState fight_step(GameState gs, UnitId unit) {
    Unit& gants = unit_with(gs, Side::B, "Termagants");
    Unit& own = *gs.find_unit(unit);
    row_at(own, 20, 30, +1);
    row_below(gants, own.models.front(), 1.0f);
    gs.first_turn = Side::A;
    start_game_paced(gs);
    drive(gs, [](const GameState& g) { return deciding<D>(g, Side::A); });
    return gs;
}

const AttackContext kShooting{AttackType::Shooting};

// The 12 records of M181.
const std::vector<std::string>& m181_files() {
    static const std::vector<std::string> files{
        "agents_of_the_imperium/dead_shot",     "agents_of_the_imperium/power_of_the_rosette",
        "agents_of_the_imperium/spy_network",   "agents_of_the_imperium/tox_cycler",
        "black_templars/devout_push",           "blood_angels/death_vision_of_sanguinius",
        "dark_angels/singular_will",            "imperial_knights_library/selfless_protector",
        "imperial_knights_library/thundershock", "iron_hands/adept_of_the_omnissiah",
        "space_marines/tactical_focus",         "space_wolves/master_of_wolves"};
    return files;
}

// A survey row's name as the report's key spells it: one space where BSData has two, and the typographic apostrophe
// (U+2019) as the survey's ASCII one.
std::string spaced(const std::string& name) {
    std::string out;
    for (std::size_t i = 0; i < name.size(); ++i) {
        if (name.compare(i, 3, "\xE2\x80\x99") == 0) {
            out += '\'';
            i += 2;
            continue;
        }
        const char c = name[i];
        if (c != ' ' || out.empty() || out.back() != ' ') out += c;
    }
    return out;
}

}  // namespace

// ==== The survey ====

// The coordinator's ruling: D-178's 14 "M181" rows are split; five are this part's, the other nine M181b's.
TEST(D198_Survey, TheSurveysM181RowsAreThisPartsFiveAndM181bsNine) {
    const Json survey = read_json_file(repo_root() / "docs/dev/coverage/batch43_survey.json");
    const Json report = read_json_file(repo_root() / "docs/dev/coverage/army_rules.json");
    std::set<std::string> catalogues;
    for (const Json& c : survey.at("catalogues")) catalogues.insert(c.get<std::string>());
    std::map<std::string, std::set<std::string>> status;
    for (const Json& entry : report.at("catalogues")) {
        if (catalogues.count(entry.at("catalogue").get<std::string>()) == 0) continue;
        for (const Json& r : entry.at("rules")) {
            status[r.at("hash").get<std::string>() + "|" + spaced(r.at("key").value("name", std::string()))].insert(
                r.at("status").get<std::string>());
        }
    }
    const std::set<std::string> mine{"Death Vision of Sanguinius", "Master of Wolves", "Dead-shot", "Spy Network",
                                     "Selfless Protector"};
    std::set<std::string> applied;
    std::set<std::string> waiting;
    for (const Json& row : survey.at("rows")) {
        if (row.at("record") != "M181") continue;
        const std::string name = row.at("name").get<std::string>();
        SCOPED_TRACE(name);
        const auto it = status.find(row.at("hash").get<std::string>() + "|" + spaced(name));
        ASSERT_NE(it, status.end());
        if (mine.count(name) != 0) {
            // D-153: a record with a hand-written block is "hand_written".
            EXPECT_EQ(it->second, std::set<std::string>{name == "Selfless Protector" ? "hand_written" : "record"});
            applied.insert(name);
        } else {
            // M181b's, applied by its records since (D-199; Assigned Agents' a hand-written "muster_listed").
            EXPECT_EQ(it->second, std::set<std::string>{name == "Assigned Agents" ? "hand_written" : "record"});
            waiting.insert(name);
        }
    }
    EXPECT_EQ(applied, mine);
    EXPECT_EQ(waiting.size(), 8u);  // Combat Embarkation's two rows are one name
}

TEST(D198_Survey, EveryRecordOfTheMilestoneLoadsAndIsWrittenBackExactly) {
    for (const std::string& file : m181_files()) {
        SCOPED_TRACE(file);
        const Json j = record_json(file);
        const RuleRecord r = parse_rule_record(j, file);
        EXPECT_EQ(Json(r), j);
    }
}

// The texts earlier milestones left for M181 are applied by their records.
TEST(D198_Survey, TheTextsLeftForM181AreAppliedByTheirRecords) {
    const Json report = read_json_file(repo_root() / "docs/dev/coverage/army_rules.json");
    const std::set<std::string> names{"TACTICAL FOCUS", "DEVOUT PUSH", "Singular Will", "Adept of the Omnissiah",
                                      "Power of the Rosette", "Tox\xE2\x80\x91" "cycler", "Thundershock"};
    std::map<std::string, std::set<std::string>> status;
    for (const Json& entry : report.at("catalogues")) {
        if (entry.at("catalogue").get<std::string>().find("/imperium_") == std::string::npos) continue;
        for (const Json& r : entry.at("rules")) {
            const std::string name = r.at("key").value("name", std::string());
            if (names.count(name) != 0) status[name].insert(r.at("status").get<std::string>());
        }
    }
    for (const std::string& n : names) {
        SCOPED_TRACE(n);
        EXPECT_EQ(status[n], std::set<std::string>{"record"});
    }
}

// ==== F1: a pile-in or consolidation move of up to D3+3" ====

TEST(AR_TacticalFocus, ATacticusUnitAboutToConsolidateMovesUpToD3Plus3) {
    GameState gs = battle(kSM, "Tacticus Attack Force", {unit_of("Intercessor Squad", kSM, 20)});
    const UnitId squad = unit_with(gs, Side::A, "Intercessor Sergeant").id;
    gs = fight_step<decision::Consolidate>(gs, squad);
    const Stratagem focus = stratagem_named(gs, Side::A, "TACTICAL FOCUS");
    const std::vector<action::UseStratagem> uses = uses_of(gs, Side::A, focus);
    ASSERT_EQ(uses.size(), 1u);
    EXPECT_EQ(uses.front().unit, squad);
    EXPECT_FALSE(record_fight_move_distance(gs, *gs.find_unit(squad), MoveType::Consolidation).roll.has_value());
    paced(gs, uses.front());
    EXPECT_EQ(gs.command_points[0], 2);
    EXPECT_EQ(Json(gs).get<GameState>(), gs);  // the effect's lifetime "fight_move" round-trips
    const FightMoveDistance d = record_fight_move_distance(gs, *gs.find_unit(squad), MoveType::Consolidation);
    ASSERT_TRUE(d.roll.has_value());
    EXPECT_EQ(*d.roll, parse_dice_expr("D3+3"));
    EXPECT_FALSE(record_fight_move_distance(gs, *gs.find_unit(squad), MoveType::PileIn).roll.has_value());
    // The distance is rolled as the move starts (its player's RollDice), before any model moves.
    const std::optional<action::StartConsolidation> start = legal_of<action::StartConsolidation>(gs, Side::A, squad);
    ASSERT_TRUE(start.has_value());
    paced(gs, *start);
    ASSERT_TRUE(roll_pending(gs));
    EXPECT_EQ(std::get<decision::RollDice>(gs.pending->kind).roll, RollKind::FightMove);
    EXPECT_EQ(Json(gs).get<GameState>(), gs);  // RollKind::FightMove round-trips
    const ModelId first = gs.find_unit(squad)->models.front().id;
    EXPECT_FALSE(max_move_distance_mm(gs, first).has_value());
    roll(gs, {5});  // D3 = 3: 6"
    ASSERT_TRUE(deciding<decision::MoveModels>(gs, Side::A)) << describe(gs, *gs.pending);
    EXPECT_NEAR(max_move_distance_mm(gs, first).value(), in(6.0f), 0.01f);
    ASSERT_TRUE(gs.flow.move.has_value());
    EXPECT_EQ(gs.flow.move->fight_move_in, 6);
    EXPECT_EQ(Json(gs).get<GameState>(), gs);  // MoveInProgress::fight_move_in round-trips
    // A move taken back (its player's ResetUnitMove, as a commit 03.03 or 12.08 refuses) goes back to its MoveModels
    // decision with the same distance: the distance is never rolled again (D-198, as D-018's charge).
    const std::vector<GameEvent> back = paced(gs, action::ResetUnitMove{});
    EXPECT_EQ(wh40k::test::events_of<event::UnitMoveReverted>(back).size(), 1u);
    ASSERT_TRUE(deciding<decision::MoveModels>(gs, Side::A)) << describe(gs, *gs.pending);
    EXPECT_NEAR(max_move_distance_mm(gs, first).value(), in(6.0f), 0.01f);
    // Once the move is made the stratagem's effect ends with it.
    paced(gs, action::CommitUnitMove{});
    EXPECT_FALSE(record_fight_move_distance(gs, *gs.find_unit(squad), MoveType::Consolidation).roll.has_value());
}

TEST(AR_TacticalFocus, OnlyATacticusUnitAboutToConsolidate) {
    GameState gs = battle(kSM, "Tacticus Attack Force", {unit_of("Intercessor Squad", kSM, 20)});
    const UnitId squad = unit_with(gs, Side::A, "Intercessor Sergeant").id;
    gs = at(gs, Stage::Fight, Side::A);
    const Stratagem focus = stratagem_named(gs, Side::A, "TACTICAL FOCUS");
    StratagemMoment m;
    m.timing = WindowTiming::AfterAttacks;
    EXPECT_TRUE(faction_stratagem_problem(gs, Side::A, focus, m, {squad}, std::nullopt).has_value());
    const RuleRecord r = parsed("space_marines/tactical_focus");
    EXPECT_TRUE(r.stratagem->target.about_to_consolidate);
    EXPECT_EQ(r.effects.front().lifetime, RuleLifetime::FightMove);
}

TEST(AR_DevoutPush, AnAdeptusAstartesInfantryUnitAboutToPileInMovesUpToD3Plus3) {
    GameState gs = battle(kBT, "Vow-Sworn Crusaders", {unit_of("Sword Brethren Squad", kBT, 20)});
    const UnitId brethren = unit_named(gs, Side::A, "Sword Brethren Squad").id;
    gs = fight_step<decision::PileIn>(gs, brethren);
    const Stratagem push = stratagem_named(gs, Side::A, "DEVOUT PUSH");
    const std::vector<action::UseStratagem> uses = uses_of(gs, Side::A, push);
    ASSERT_EQ(uses.size(), 1u);
    EXPECT_EQ(uses.front().unit, brethren);
    paced(gs, uses.front());
    EXPECT_EQ(record_fight_move_distance(gs, *gs.find_unit(brethren), MoveType::PileIn).roll, parse_dice_expr("D3+3"));
    const std::optional<action::StartPileIn> start = legal_of<action::StartPileIn>(gs, Side::A, brethren);
    ASSERT_TRUE(start.has_value());
    // The review of M181: a preview of the move (D-047's skip, the bot) leaves the distance's roll pending, unknown.
    const std::optional<GameState> preview = preview_fight_move(gs, Side::A, *start);
    ASSERT_TRUE(preview.has_value());
    EXPECT_TRUE(roll_pending(*preview));
    EXPECT_FALSE(max_move_distance_mm(*preview, gs.find_unit(brethren)->models.front().id).has_value());
    paced(gs, *start);
    roll(gs, {1});  // D3 = 1: 4"
    ASSERT_TRUE(deciding<decision::MoveModels>(gs, Side::A)) << describe(gs, *gs.pending);
    const ModelId first = gs.find_unit(brethren)->models.front().id;
    EXPECT_NEAR(max_move_distance_mm(gs, first).value(), in(4.0f), 0.01f);
    paced(gs, action::CommitUnitMove{});
    // Its effect ends with that move: the consolidation is 3" again unless DEVOUT PUSH is used again.
    EXPECT_FALSE(record_fight_move_distance(gs, *gs.find_unit(brethren), MoveType::Consolidation).roll.has_value());
}

TEST(AR_DevoutPush, NotOnAUnitEligibleToPileInWithNoPileInTarget) {
    // 12.03: a unit eligible to pile in (it made a charge move) with no enemy unit within 5" has no pile-in target, so
    // the Pile In decision offers it no StartPileIn: DEVOUT PUSH's "about to pile in" TARGET refuses it (the code review
    // of D-198: its CP would buy nothing).
    GameState gs = battle(kBT, "Vow-Sworn Crusaders", {unit_of("Sword Brethren Squad", kBT, 20)});
    const UnitId brethren = unit_named(gs, Side::A, "Sword Brethren Squad").id;
    gs = fight_step<decision::PileIn>(gs, brethren);
    const Stratagem push = stratagem_named(gs, Side::A, "DEVOUT PUSH");
    ASSERT_EQ(uses_of(gs, Side::A, push).size(), 1u);
    row_at(unit_with(gs, Side::B, "Termagants"), 20, 50, +1);  // far from the squad now
    gs.find_unit(brethren)->turn_flags.made_charge_move = true;  // still eligible to pile in
    ASSERT_TRUE(eligible_to_pile_in(gs, *gs.find_unit(brethren)));
    ASSERT_TRUE(pile_in_target_options(gs, *gs.find_unit(brethren)).empty());
    EXPECT_TRUE(uses_of(gs, Side::A, push).empty());
}

TEST(AR_DevoutPush, ARolledPileInThatCantStandWithNoModelMovedIsNotMade) {
    // A rolled move that can't stand goes back to its MoveModels decision with the same distance; committed with no
    // model moved it is not made, so the unit is never held there (the review of M181): it has had its pile-in, and
    // DEVOUT PUSH's distance ends with it.
    GameState gs = battle(kBT, "Vow-Sworn Crusaders", {unit_of("Sword Brethren Squad", kBT, 20)});
    const UnitId brethren = unit_named(gs, Side::A, "Sword Brethren Squad").id;
    gs = fight_step<decision::PileIn>(gs, brethren);
    row_below(unit_with(gs, Side::B, "Termagants"), gs.find_unit(brethren)->models.front(), 4.0f);  // within 5"
    gs.find_unit(brethren)->turn_flags.made_charge_move = true;  // eligible, not engaged
    const Stratagem push = stratagem_named(gs, Side::A, "DEVOUT PUSH");
    const std::vector<action::UseStratagem> uses = uses_of(gs, Side::A, push);
    ASSERT_EQ(uses.size(), 1u);
    paced(gs, uses.front());
    const std::optional<action::StartPileIn> start = legal_of<action::StartPileIn>(gs, Side::A, brethren);
    ASSERT_TRUE(start.has_value());
    paced(gs, *start);
    roll(gs, {1});  // D3 = 1: 4"
    ASSERT_TRUE(deciding<decision::MoveModels>(gs, Side::A)) << describe(gs, *gs.pending);
    paced(gs, action::CommitUnitMove{});  // 12.03: it must end engaged, and no model moved
    EXPECT_FALSE(gs.flow.move.has_value());  // the game goes on (here to the Fight step: no other unit piles in)
    EXPECT_FALSE(deciding<decision::MoveModels>(gs, Side::A)) << describe(gs, *gs.pending);
    EXPECT_TRUE(gs.find_unit(brethren)->phase_flags.piled_in);
    EXPECT_FALSE(legal_of<action::StartPileIn>(gs, Side::A, brethren).has_value());
    EXPECT_FALSE(record_fight_move_distance(gs, *gs.find_unit(brethren), MoveType::PileIn).roll.has_value());
    EXPECT_EQ(Json(gs).get<GameState>(), gs);
}

TEST(AR_DevoutPush, AtAnOverrunsAdditionalPileInMove) {
    // 12.06: an Overrun fight's unit "can make one additional pile-in move", so DEVOUT PUSH's WHEN ("selected to make a
    // pile-in move") holds there too (the review of M181); a skipped move ends its distance (else it would reach the
    // consolidation).
    for (const bool skip : {false, true}) {
        SCOPED_TRACE(skip);
        GameState gs = battle(kBT, "Vow-Sworn Crusaders", {unit_of("Sword Brethren Squad", kBT, 20)});
        const UnitId brethren = unit_named(gs, Side::A, "Sword Brethren Squad").id;
        gs = fight_step<decision::PileIn>(gs, brethren);
        row_below(unit_with(gs, Side::B, "Termagants"), gs.find_unit(brethren)->models.front(), 4.0f);  // unengaged
        gs.find_unit(brethren)->turn_flags.made_charge_move = true;  // eligible to fight
        const Stratagem push = stratagem_named(gs, Side::A, "DEVOUT PUSH");
        drive(gs, [](const GameState& g) { return deciding<decision::OverrunPileIn>(g, Side::A); });
        const std::vector<action::UseStratagem> uses = uses_of(gs, Side::A, push);
        ASSERT_EQ(uses.size(), 1u);
        EXPECT_EQ(uses.front().unit, brethren);
        paced(gs, uses.front());
        ASSERT_TRUE(deciding<decision::OverrunPileIn>(gs, Side::A)) << describe(gs, *gs.pending);
        EXPECT_TRUE(uses_of(gs, Side::A, push).empty());  // once per phase (15.01)
        const Unit& u = *gs.find_unit(brethren);
        EXPECT_EQ(record_fight_move_distance(gs, u, MoveType::PileIn).roll, parse_dice_expr("D3+3"));
        if (skip) {
            paced(gs, action::SkipPileIn{brethren});
            EXPECT_FALSE(record_fight_move_distance(gs, *gs.find_unit(brethren), MoveType::Consolidation).roll);
            continue;
        }
        const std::optional<action::StartPileIn> start = legal_of<action::StartPileIn>(gs, Side::A, brethren);
        ASSERT_TRUE(start.has_value());
        paced(gs, *start);
        roll(gs, {3});  // a 3 on the D6: D3 = 2, so 5"
        ASSERT_TRUE(deciding<decision::MoveModels>(gs, Side::A)) << describe(gs, *gs.pending);
        EXPECT_NEAR(max_move_distance_mm(gs, gs.find_unit(brethren)->models.front().id).value(), in(5.0f), 0.01f);
    }
}

TEST(AR_DevoutPush, ItsWhenIsEitherFightMove) {
    const RuleRecord r = parsed("black_templars/devout_push");
    EXPECT_TRUE(r.stratagem->target.about_to_pile_in);
    EXPECT_TRUE(r.stratagem->target.about_to_consolidate);
    // A pile_in_step WHEN targets the unit about to pile in.
    Json bad = record_json("black_templars/devout_push");
    bad["target"].erase("about_to_pile_in");
    EXPECT_TRUE(has(record_refusal(bad), "D-198")) << record_refusal(bad);
}

TEST(AR_SingularWill, TheBearersUnitConsolidatesUpToD3Plus3) {
    GameState gs = battle(kDA, "Inner Circle Task Force", {unit_of("Captain in Terminator Armour", kDA, 20)}, {termagants()},
                          Enhanced{"Singular Will", 0});
    const Unit& captain = unit_named(gs, Side::A, "Captain in Terminator Armour");
    EXPECT_EQ(record_fight_move_distance(gs, captain, MoveType::Consolidation).roll, parse_dice_expr("D3+3"));
    EXPECT_FALSE(record_fight_move_distance(gs, captain, MoveType::PileIn).roll.has_value());
}

// F1: a random distance is dice of at least 4" (12.03's and 12.08's are 3"); "fight_move" is a lifetime of a stratagem's.
TEST(D198_FightMove, ARandomDistanceIsDiceOfAtLeast4Inches) {
    Json r = record_json("space_marines/tactical_focus");
    r["effects"][0]["do"][0]["consolidation"]["set"] = "D3";
    EXPECT_TRUE(has(record_refusal(r), "D-198")) << record_refusal(r);
    Json plus = record_json("space_marines/tactical_focus");
    plus["effects"][0]["do"][0]["consolidation"]["set"] = "D3+3";
    EXPECT_EQ(record_refusal(plus), "accepted");
}

// ==== F2: a rule heard when another friendly unit within 6" is targeted ====

TEST(AR_AdeptOfTheOmnissiah, AFriendlyVehicleWithin6TargetedHasFeelNoPain5UntilTheAttacksAreResolved) {
    GameState gs = battle(kIH, "Medusa's Wrath",
                          {unit_of("Techmarine", kIH, 20), unit_of("Redemptor Dreadnought", kIH, 30),
                           unit_of("Intercessor Squad", kIH, 40)},
                          {termagants()}, Enhanced{"Adept of the Omnissiah", 0});
    const UnitId tech = unit_named(gs, Side::A, "Techmarine").id;
    const UnitId dread = unit_named(gs, Side::A, "Redemptor Dreadnought").id;
    const UnitId squad = unit_named(gs, Side::A, "Intercessor Squad").id;
    const UnitId gants = unit_with(gs, Side::B, "Termagants").id;
    row_below(*gs.find_unit(dread), gs.find_unit(tech)->models.front(), 3.0f);
    gs = at(gs, Stage::Shoot, Side::B);
    const std::uint32_t rec = record_index(gs, "Adept of the Omnissiah");
    detail::Trigger t = trigger_of(RecordTrigger::Targeted, dread);
    t.other = gants;
    const std::vector<TriggeredRule> rules = triggered_of(gs, t, rec);
    ASSERT_EQ(rules.size(), 1u);
    EXPECT_EQ(rules.front().unit, std::optional<UnitId>(dread));
    EXPECT_EQ(rules.front().about, std::optional<UnitId>(gants));
    // Not an INFANTRY unit, and not a VEHICLE more than 6" away.
    detail::Trigger infantry = trigger_of(RecordTrigger::Targeted, squad);
    infantry.other = gants;
    EXPECT_TRUE(triggered_effects(gs, infantry, rec).empty());
    GameState far = gs;
    row_below(*far.find_unit(dread), far.find_unit(tech)->models.front(), 12.0f);
    EXPECT_TRUE(triggered_effects(far, t, rec).empty());
    // Used, through play: the Termagants select the Redemptor as their target, and it has Feel No Pain 5+ while their
    // attacks are resolved.
    EXPECT_FALSE(unit_feel_no_pain(gs, *gs.find_unit(dread)).has_value());
    row_below(*gs.find_unit(gants), gs.find_unit(dread)->models.front(), 8.0f);  // within the fleshborers' 18"
    gs.pending = compute_decision(gs);
    ASSERT_TRUE(deciding<decision::Shoot>(gs, Side::B)) << describe(gs, *gs.pending);
    const action::Shoot volley = volley_at(gs, gants, dread);
    ASSERT_FALSE(volley.shots.empty());
    paced(gs, volley);
    ASSERT_TRUE(window_pending(gs)) << describe(gs, *gs.pending);
    std::optional<GameAction> use;
    for (const GameAction& a : legal_actions(gs, Side::A)) {
        const auto* u = std::get_if<action::UseRule>(&a);
        if (u != nullptr && u->record == rec) use = a;
    }
    ASSERT_TRUE(use.has_value());
    paced(gs, *use);
    EXPECT_EQ(unit_feel_no_pain(gs, *gs.find_unit(dread)), std::optional<int>(5));
    EXPECT_FALSE(unit_feel_no_pain(gs, *gs.find_unit(squad)).has_value());
    // Once per battle round, for the army.
    EXPECT_EQ(parsed("iron_hands/adept_of_the_omnissiah").effects.front().limit, RuleLimit::OncePerBattleRound);
}

// ==== F3: a D6 for CP each time a stratagem targets the unit ====

TEST(AR_PowerOfTheRosette, EachTimeAStratagemTargetsTheUnitA3PlusGains1CP) {
    for (const int face : {2, 3}) {
        SCOPED_TRACE(face);
        GameState gs = battle(kSM, "Gladius Task Force", {unit_of("Inquisitor", kSM, 20)});
        const UnitId inquisitor = unit_named(gs, Side::A, "Inquisitor").id;
        // Through play: the Inquisitor advances, and Command Re-roll targets its unit for the advance roll (15.02).
        gs = at(gs, Stage::MoveUnits, Side::A);
        gs.pending = compute_decision(gs);
        gs.command_points = {2, 2};
        ASSERT_TRUE(deciding<decision::MoveUnits>(gs, Side::A)) << describe(gs, *gs.pending);
        paced(gs, action::StartMove{inquisitor, MoveType::Advance, std::nullopt});
        roll(gs, {2});  // the advance roll
        ASSERT_TRUE(window_pending(gs)) << describe(gs, *gs.pending);
        const action::UseStratagem reroll{Stratagem::CommandReroll, inquisitor, std::size_t{0}};
        ASSERT_TRUE(validate_action(gs, Side::A, reroll).ok()) << validate_action(gs, Side::A, reroll).reasons.front();
        ScriptedDice dice{std::vector<int>{4}};  // the advance roll's re-roll
        apply_action_paced(gs, Side::A, reroll, dice);
        EXPECT_EQ(gs.command_points[0], 1);
        // Power of the Rosette's D6 (its unit's mandatory rule) is rolled once the stratagem is used.
        bool rolled = false;
        for (int guard = 0; guard < 6 && roll_pending(gs) && !rolled; ++guard) {
            const auto& d = std::get<decision::RollDice>(gs.pending->kind);
            if (d.roll == RollKind::RuleRoll) {
                roll(gs, {face});
                rolled = true;
            } else {
                roll(gs, {4});
            }
        }
        EXPECT_TRUE(rolled);
        EXPECT_EQ(gs.command_points[0], face >= 3 ? 2 : 1);
    }
}

TEST(AR_PowerOfTheRosette, HeardForItsUnitInStrategicReserves) {
    // "Each time you target this model's unit with a Stratagem": wherever the unit is (Rapid Ingress targets one in
    // Strategic Reserves; the review of M181).
    GameState gs = battle(kSM, "Gladius Task Force", {unit_of("Inquisitor", kSM, 20)});
    const UnitId inquisitor = unit_named(gs, Side::A, "Inquisitor").id;
    detail::Trigger t;
    t.kind = RecordTrigger::StratagemTargets;
    t.unit = inquisitor;
    EXPECT_EQ(detail::triggered_rules(gs, t).size(), 1u);
    const auto it = std::find_if(gs.units.begin(), gs.units.end(), [&](const Unit& u) { return u.id == inquisitor; });
    gs.reserves.push_back(*it);
    gs.units.erase(it);
    ASSERT_EQ(gs.find_unit(inquisitor), nullptr);
    const std::vector<TriggeredRule> heard = detail::triggered_rules(gs, t);
    ASSERT_EQ(heard.size(), 1u);
    EXPECT_EQ(heard.front().unit, std::optional<UnitId>(inquisitor));
    // The review of M181 (its third round): resolved with its unit still there (a stratagem whose effect leaves it in
    // reserves, or one on an embarked unit): its D6 rolled and the CP gained.
    for (const int face : {2, 3}) {
        SCOPED_TRACE(face);
        GameState g = gs;
        g.command_points = {1, 1};
        g.flow.rule_queue.push_back(QueuedRule{std::nullopt, heard.front(), true});
        detail::Events events;
        run_rules(g, {face}, events);
        EXPECT_EQ(g.command_points[0], face >= 3 ? 2 : 1);
    }
    // The review of M181 (its fourth round): the D6 is the targeting's, rolled although its unit was destroyed after it
    // (a stratagem used as an enemy unit's targets are selected waits for that unit's attacks, 05.04.04).
    GameState g = gs;
    g.units.push_back(g.reserves.front());
    g.reserves.clear();
    g.units.back().models.clear();  // destroyed
    g.command_points = {1, 1};
    g.flow.rule_queue.push_back(QueuedRule{std::nullopt, heard.front(), true});
    detail::Events events;
    run_rules(g, {3}, events);
    EXPECT_EQ(g.command_points[0], 2);
}

TEST(AR_PowerOfTheRosette, RapidIngressOnItsUnitInStrategicReservesThenItsD6) {
    // Through play: Rapid Ingress targets the Inquisitor in Strategic Reserves (15.07); the rule is heard there and
    // resolved once the stratagem's effect is (D-198 F3), so its D6 follows the unit's ingress move.
    for (const int face : {2, 3}) {
        SCOPED_TRACE(face);
        Json inquisitor = unit_of("Inquisitor", kSM, 20);
        inquisitor["reserves"] = true;
        inquisitor.erase("formation");
        inquisitor["points"] = 55;
        Json scenario = battle_json(kSM, "Gladius Task Force", {unit_of("Intercessor Squad", kSM, 20), inquisitor});
        scenario["first_turn"] = "B";
        GameState gs = build(scenario);
        ASSERT_EQ(gs.reserves.size(), 1u);
        const UnitId id = gs.reserves.front().id;
        start_game_paced(gs);
        drive(
            gs,
            [](const GameState& g) {
                return g.flow.battle_round == 2 && g.flow.stage == Stage::EndOfMovementPhase && window_pending(g) &&
                       g.pending->side == Side::A;
            },
            4000);
        gs.command_points[0] = 2;
        const action::UseStratagem ingress{Stratagem::RapidIngress, id, std::nullopt};
        const ValidationResult v = validate_action(gs, Side::A, ingress);
        ASSERT_TRUE(v.ok()) << v.reasons.front();
        paced(gs, ingress);
        EXPECT_EQ(gs.command_points[0], 1);
        EXPECT_EQ(gs.flow.rule_queue.size(), 1u);  // heard for the unit in reserves
        ASSERT_TRUE(deciding<decision::IngressMove>(gs, Side::A)) << describe(gs, *gs.pending);
        paced(gs, legal_actions(gs, Side::A).front());
        EXPECT_EQ(find_in_reserves(gs, id), nullptr);
        ASSERT_TRUE(roll_pending(gs)) << describe(gs, *gs.pending);
        EXPECT_EQ(std::get<decision::RollDice>(gs.pending->kind).roll, RollKind::RuleRoll);
        roll(gs, {face});
        EXPECT_EQ(gs.command_points[0], face >= 3 ? 2 : 1);
    }
}

// ==== F4: an addition bounded on D, and a has_shot trigger's "hit_with" ====

TEST(AR_ToxCycler, AHitWithTheToxCyclerAddsTwoToItsSAndDForTheBattleToAMaximumOf6) {
    GameState gs = battle(kSM, "Gladius Task Force", {unit_of("Inquisitor Kroyle", kSM, 20)});
    const Unit& kroyle = unit_named(gs, Side::A, "Inquisitor Kroyle");
    const UnitId id = kroyle.id;
    const ModelId model = kroyle.models.front().id;
    const Unit& gants = unit_with(gs, Side::B, "Termagants");
    const UnitId gid = gants.id;
    gs = at(gs, Stage::Shoot, Side::A);
    const std::uint32_t rec = record_index(gs, "Tox\xE2\x80\x91" "cycler");
    const auto profile = [&](const GameState& g) {
        return attack_profile(g, g.find_unit(id)->models.front(), "Jindarii tox-cycler", *g.find_unit(gid), kShooting);
    };
    EXPECT_EQ(profile(gs).strength, 6);
    EXPECT_EQ(profile(gs).damage, DiceExpr::fixed(2));
    detail::Trigger stub = trigger_of(RecordTrigger::HasShot, id);
    stub.shooters = {model};
    stub.hits = {{model, gid}};
    stub.hit_profiles = {"Stubcarbine"};
    EXPECT_TRUE(triggered_effects(gs, stub, rec).empty());  // a hit with another weapon
    detail::Trigger tox = stub;
    tox.hit_profiles = {"Jindarii tox-cycler"};
    EXPECT_EQ(triggered_effects(gs, tox, rec), std::set<std::uint32_t>{0});
    detail::Events events;
    for (const int k : {1, 2, 3}) {
        SCOPED_TRACE(k);
        ASSERT_TRUE(detail::fire_trigger(gs, tox, events));
        run_rules(gs, {}, events);
        EXPECT_EQ(profile(gs).strength, 6 + 2 * k);
        EXPECT_EQ(profile(gs).damage, DiceExpr::fixed(std::min(2 + 2 * k, 6)));
    }
}

TEST(D198_BoundedAdd, ABoundOnDIsAnAdditionsMaximum) {
    Modifier add;
    add.op = ModifierOp::Add;
    add.amount = DiceExpr::fixed(2);
    add.bound = 6;
    const std::vector<Modifier> mods{add};
    const auto d = [&mods](int base) {
        return apply_dice_modifiers(ModifiedValue::Damage, DiceExpr::fixed(base), mods).value;
    };
    EXPECT_EQ(d(5), DiceExpr::fixed(6));
    EXPECT_EQ(d(3), DiceExpr::fixed(5));
    EXPECT_EQ(d(7), DiceExpr::fixed(7));  // never lowered
    // A random D that can't pass it takes the addition alone; one that could is not supported.
    EXPECT_EQ(apply_dice_modifiers(ModifiedValue::Damage, parse_dice_expr("D3"), mods).value, parse_dice_expr("D3+2"));
    EXPECT_THROW((void)apply_dice_modifiers(ModifiedValue::Damage, parse_dice_expr("D6"), mods), std::logic_error);
    // A bound on D is an addition's alone.
    Json r = record_json("agents_of_the_imperium/tox_cycler");
    r["effects"][0]["do"][1]["modify"].erase("add");
    r["effects"][0]["do"][1]["modify"]["multiply"] = 2;
    EXPECT_TRUE(has(record_refusal(r), "D-198")) << record_refusal(r);
}

// ==== F5: the units a named weapon targeted, and the units within range of a selection ====

TEST(AR_Thundershock, TheHarpoonsTargetAndEachEnemyUnitWithin6OfItAreStruckOnA4Plus) {
    GameState gs = battle(kSM, "Gladius Task Force", {unit_of("Knight Valiant", kSM, 20)},
                          {termagants(10), termagants(30), termagants(50)});
    const Unit& valiant = unit_named(gs, Side::A, "Knight Valiant");
    const UnitId vid = valiant.id;
    const ModelId vm = valiant.models.front().id;
    std::vector<UnitId> gants;
    for (const Unit& u : gs.units) {
        if (u.side == Side::B) gants.push_back(u.id);
    }
    ASSERT_EQ(gants.size(), 3u);
    row_at(*gs.find_unit(gants[0]), 10, 40, +1);
    row_at(*gs.find_unit(gants[1]), 10, 44, +1);  // within 6" of the target
    row_at(*gs.find_unit(gants[2]), 10, 70, +1);  // far away
    gs = at(gs, Stage::Shoot, Side::A);
    const std::uint32_t rec = record_index(gs, "Thundershock");
    detail::Trigger t = trigger_of(RecordTrigger::HasShot, vid);
    t.shooters = {vm};
    t.aimed = {{vm, gants[0]}, {vm, gants[2]}};
    t.aimed_profiles = {"Thundercoil harpoon", "Conflagration cannon"};
    EXPECT_EQ(triggered_effects(gs, t, rec), std::set<std::uint32_t>{0});
    std::vector<int> before;
    for (const UnitId g : gants) before.push_back(static_cast<int>(gs.find_unit(g)->models.size()));
    detail::Events events;
    ASSERT_TRUE(detail::fire_trigger(gs, t, events));
    // The target, then the unit within 6" of it, each unit's D3 mortal wounds after its D6 (D-198): a 4 and its D3 (a
    // 6: 3), then a 3 (the third unit, the cannon's target, is not rolled for).
    run_rules(gs, {4, 6, 3}, events);
    EXPECT_EQ(static_cast<int>(gs.find_unit(gants[0])->models.size()), before[0] - 3);
    EXPECT_EQ(static_cast<int>(gs.find_unit(gants[1])->models.size()), before[1]);
    EXPECT_EQ(static_cast<int>(gs.find_unit(gants[2])->models.size()), before[2]);
    Json bad = record_json("imperial_knights_library/thundershock");
    bad["effects"][0]["when"]["on"] = "has_fought";
    bad["effects"][0]["when"]["phase"] = "fight";
    EXPECT_TRUE(has(record_refusal(bad), "D-198")) << record_refusal(bad);
}

TEST(AR_Thundershock, AUnitNearATargetTheHarpoonDestroyedIsStillRolledFor) {
    // "Each time you select a target ...: roll one D6 for the target unit and one D6 for each other enemy unit within 6\"
    // of the target unit": the range is measured from the target as it was when targeted (the attacks' snapshot), so a
    // target the harpoon destroyed still counts (the code review of D-198).
    GameState gs = battle(kSM, "Gladius Task Force", {unit_of("Knight Valiant", kSM, 20)},
                          {termagants(10), termagants(30), termagants(50)});
    const Unit& valiant = unit_named(gs, Side::A, "Knight Valiant");
    const UnitId vid = valiant.id;
    const ModelId vm = valiant.models.front().id;
    std::vector<UnitId> gants;
    for (const Unit& u : gs.units) {
        if (u.side == Side::B) gants.push_back(u.id);
    }
    ASSERT_EQ(gants.size(), 3u);
    row_at(*gs.find_unit(gants[0]), 10, 40, +1);
    row_at(*gs.find_unit(gants[1]), 10, 44, +1);  // within 6" of the target as it was targeted
    row_at(*gs.find_unit(gants[2]), 10, 70, +1);  // far away
    gs = at(gs, Stage::Shoot, Side::A);
    const std::uint32_t rec = record_index(gs, "Thundershock");
    EXPECT_TRUE(detail::shot_targets_read(gs));  // the attacks keep their targets as targeted
    detail::Trigger t = trigger_of(RecordTrigger::HasShot, vid);
    t.shooters = {vm};
    t.aimed = {{vm, gants[0]}};
    t.aimed_profiles = {"Thundercoil harpoon"};
    t.targets = {gants[0]};
    t.targeted = {*gs.find_unit(gants[0])};
    gs.find_unit(gants[0])->models.clear();  // the harpoon's attacks destroyed it
    EXPECT_EQ(triggered_effects(gs, t, rec), std::set<std::uint32_t>{0});
    const int near_before = static_cast<int>(gs.find_unit(gants[1])->models.size());
    detail::Events events;
    ASSERT_TRUE(detail::fire_trigger(gs, t, events));
    run_rules(gs, {5, 3}, events);  // the unit within 6" of it: a 5, then D3 = 2
    EXPECT_EQ(static_cast<int>(gs.find_unit(gants[1])->models.size()), near_before - 2);
    // A range on a selection of the units hit (not a named weapon's targets) is refused.
    Json bad = record_json("imperial_knights_library/thundershock");
    bad["effects"][0]["do"][0]["select"]["units"].erase("weapons");
    EXPECT_TRUE(has(record_refusal(bad), "D-198")) << record_refusal(bad);
}

// ==== F6: opponent_gains_cp ====

TEST(AR_SpyNetwork, EachTimeTheOpponentGainsCPByAnAbilityA2PlusGainsOne) {
    for (const int face : {1, 2}) {
        SCOPED_TRACE(face);
        Json scenario = battle_json(kSM, "Gladius Task Force", {unit_of("Inquisitor Coteaz", kSM, 20)});
        wh40k::test::add_test_record(scenario, Side::B, "d150_tithe", {});  // side B gains 1CP at its Command phase's end
        GameState gs = at(build(scenario), Stage::EndOfCommandPhase, Side::B);
        const int a = gs.command_points[0];
        const int b = gs.command_points[1];
        detail::Trigger t = trigger_of(RecordTrigger::EndOfPhase);
        detail::Events events;
        ASSERT_TRUE(detail::fire_trigger(gs, t, events));
        run_rules(gs, {face}, events);
        EXPECT_EQ(gs.command_points[1], b + 1);
        EXPECT_EQ(gs.command_points[0], a + (face >= 2 ? 1 : 0));
    }
}

TEST(AR_SpyNetwork, ItsOwnCPDoesNotTriggerTheOpponentsAndAnOpponentGainsCpRuleIsAMandatoryD6) {
    Json bad = record_json("agents_of_the_imperium/spy_network");
    bad["effects"][0]["decision"] = "optional";
    EXPECT_TRUE(has(record_refusal(bad), "D-198")) << record_refusal(bad);
    // The rule's own side gaining CP is not heard.
    Json scenario = battle_json(kSM, "Gladius Task Force", {unit_of("Inquisitor Coteaz", kSM, 20)});
    wh40k::test::add_test_record(scenario, Side::A, "d150_tithe", {});
    GameState gs = at(build(scenario), Stage::EndOfCommandPhase, Side::A);
    const int a = gs.command_points[0];
    detail::Events events;
    ASSERT_TRUE(detail::fire_trigger(gs, trigger_of(RecordTrigger::EndOfPhase), events));
    run_rules(gs, {}, events);
    EXPECT_EQ(gs.command_points[0], a + 1);  // the tithe alone; no D6 rolled
}

// ==== F7: Selfless Protector ====

TEST(AR_SelflessProtector, AKnightNotFullyVisibleBecauseOfTheDefenderHasCoverAndA4PlusInvulnerableSave) {
    GameState gs =
        battle(kSM, "Gladius Task Force", {unit_of("Knight Defender", kSM, 20), unit_of("Knight Valiant", kSM, 50)});
    Unit& defender = unit_named(gs, Side::A, "Knight Defender");
    Unit& valiant = unit_named(gs, Side::A, "Knight Valiant");
    Unit& gants = unit_with(gs, Side::B, "Termagants");
    const UnitId vid = valiant.id;
    const UnitId did = defender.id;
    const UnitId gid = gants.id;
    ASSERT_TRUE(model_has_keyword(valiant, valiant.models.front(), "IMPERIAL KNIGHTS"));
    // The Termagants in a row at y = 50", the Valiant at y = 20" and the Defender between them, in the line of sight.
    row_at(gants, 30, 50, +1);
    valiant.models.front().position = Position{in(30.0f), in(20.0f), 0.0f};
    defender.models.front().position = Position{in(30.0f), in(32.0f), 0.0f};
    EXPECT_TRUE(selfless_protector(gs, *gs.find_unit(gid), *gs.find_unit(vid)).has_value());
    // Moved aside: fully visible, no protection.
    gs.find_unit(did)->models.front().position = Position{in(70.0f), in(32.0f), 0.0f};
    EXPECT_FALSE(selfless_protector(gs, *gs.find_unit(gid), *gs.find_unit(vid)).has_value());
    // The Defender does not protect itself.
    gs.find_unit(did)->models.front().position = Position{in(30.0f), in(32.0f), 0.0f};
    EXPECT_FALSE(selfless_protector(gs, *gs.find_unit(gid), *gs.find_unit(did)).has_value());
}

TEST(AR_SelflessProtector, ItsCoverIsTheUnitsWhenEveryModelIsScreened) {
    // The review of M181: 13.08 "if every model in that unit meets one or more of the conditions": a unit of two
    // IMPERIAL KNIGHTS models has the benefit of cover from the Knight Defender only while both are screened.
    GameState gs =
        battle(kSM, "Gladius Task Force", {unit_of("Knight Defender", kSM, 20), unit_of("Knight Valiant", kSM, 50)});
    Unit& valiant = unit_named(gs, Side::A, "Knight Valiant");
    Unit& gants = unit_with(gs, Side::B, "Termagants");
    const UnitId vid = valiant.id;
    const UnitId gid = gants.id;
    row_at(gants, 30, 50, +1);
    unit_named(gs, Side::A, "Knight Defender").models.front().position = Position{in(30.0f), in(32.0f), 0.0f};
    valiant.models.front().position = Position{in(30.0f), in(20.0f), 0.0f};
    Model second = valiant.models.front();  // a stand-in second model of the unit
    second.id = ModelId{900};
    second.position = Position{in(30.0f), in(8.0f), 0.0f};  // behind the Defender too
    valiant.models.push_back(second);
    const auto covered = [&](const GameState& g) {
        std::vector<ShotDeclaration> shots;
        for (const Model& m : g.find_unit(gid)->models) shots.push_back(ShotDeclaration{m.id, 0, 0, vid});
        const std::vector<WeaponSelection> sels =
            make_weapon_selections(g, *g.find_unit(gid), ShootingType::Normal, shots);
        EXPECT_FALSE(sels.empty());
        return !sels.empty() &&
               std::all_of(sels.begin(), sels.end(), [](const WeaponSelection& s) { return s.benefit_of_cover; });
    };
    EXPECT_TRUE(covered(gs));
    // The second model in the open: one model screened is not the unit's cover (its 4+ save stays the screened
    // model's, as each attack is allocated).
    gs.find_unit(vid)->models.back().position = Position{in(70.0f), in(20.0f), 0.0f};
    EXPECT_TRUE(selfless_protector(gs, *gs.find_unit(gid), *gs.find_unit(vid)).has_value());
    EXPECT_FALSE(covered(gs));
    EXPECT_FALSE(
        selfless_protector(gs, *gs.find_unit(gid), *gs.find_unit(vid), &gs.find_unit(vid)->models.back()).has_value());
}

// ==== F8: Lone Operative lost by a triggered effect ====

TEST(AR_DeadShot, UntilTheUnitHasShotEnemyUnitsDoNotHaveLoneOperative) {
    Json enemy = unit_of("Vindicare Assassin", kSM, 40);
    GameState gs = battle(kSM, "Gladius Task Force", {unit_of("Vindicare Assassin", kSM, 20)}, {termagants(), enemy});
    const UnitId vindicare = unit_named(gs, Side::A, "Vindicare Assassin").id;
    const UnitId other = unit_named(gs, Side::B, "Vindicare Assassin").id;
    ASSERT_TRUE(lone_operative_mm(gs, *gs.find_unit(other)).has_value());
    gs = at(gs, Stage::Shoot, Side::A);
    const std::uint32_t rec = record_index(gs, "Dead-shot");
    detail::Trigger t = trigger_of(RecordTrigger::SelectedToShoot, vindicare);
    EXPECT_EQ(triggered_effects(gs, t, rec), std::set<std::uint32_t>{0});
    detail::Events events;
    ASSERT_TRUE(detail::fire_trigger(gs, t, events));
    run_rules(gs, {}, events);
    EXPECT_FALSE(lone_operative_mm(gs, *gs.find_unit(other)).has_value());
    EXPECT_TRUE(lone_operative_mm(gs, *gs.find_unit(vindicare)).has_value());  // its own unit keeps it
    const auto entry = std::find_if(gs.rule_effects.begin(), gs.rule_effects.end(),
                                    [rec](const ActiveRuleEffect& e) { return e.record == rec; });
    ASSERT_NE(entry, gs.rule_effects.end());
    EXPECT_EQ(entry->until, RuleLifetime::UntilHasShot);
    // "Lone Operative" alone is lost this way.
    Json bad = record_json("agents_of_the_imperium/dead_shot");
    bad["effects"][0]["do"][1]["lose_rule"]["rule"] = "Stealth";
    EXPECT_NE(record_refusal(bad), "accepted");
}

// ==== F9: a rule heard when its own model was destroyed ====

TEST(AR_DeathVisionOfSanguinius, DestroyedByAnEnemyUnitThatFoughtItRollsForMortalWounds) {
    for (const bool warlord : {false, true}) {
        SCOPED_TRACE(warlord);
        // A second unit far away: the Captain's side still has models once it is destroyed (D-007).
        GameState gs = battle(kBA, "Angelic Inheritors",
                              {unit_of("Death Company Captain", kBA, 20), unit_of("Intercessor Squad", kBA, 50)});
        Unit& captain = unit_named(gs, Side::A, "Death Company Captain");
        Unit& gants = unit_with(gs, Side::B, "Termagants");
        const UnitId cid = captain.id;
        const UnitId gid = gants.id;
        row_below(gants, captain.models.front(), 0.5f);
        if (warlord) gants.models.front().warlord = true;
        gs = at(gs, Stage::Fight, Side::B);
        const std::uint32_t rec = record_index(gs, "Death Vision of Sanguinius");
        Unit& c = *gs.find_unit(cid);
        detail::Trigger t = trigger_of(RecordTrigger::HasFought, gid);
        t.destroyed.push_back(AttackVictim{cid, c.models.front()});
        c.models.clear();  // destroyed
        const std::vector<TriggeredRule> rules = triggered_of(gs, t, rec);
        ASSERT_EQ(rules.size(), 1u);
        EXPECT_EQ(rules.front().unit, std::optional<UnitId>(cid));
        EXPECT_EQ(rules.front().about, std::optional<UnitId>(gid));
        // Used (optional): a 1 is nothing, a 2-3 D3 mortal wounds; +2 if the Captain was engaged with an enemy WARLORD
        // unit (a 1 becomes a 3: D3).
        detail::Events events;
        ASSERT_TRUE(detail::fire_trigger(gs, t, events));
        // The queued offers in order (the moment's faction stratagems first): the rule's opens its window.
        for (int g = 0; g < 5 && !gs.flow.window && detail::triggered_rules_pending(gs); ++g) {
            detail::triggered_rule_progress(gs, events);
        }
        ASSERT_TRUE(gs.flow.window.has_value());
        gs.pending = compute_decision(gs);
        ASSERT_TRUE(window_pending(gs)) << describe(gs, *gs.pending);
        std::optional<GameAction> use;
        for (const GameAction& a : legal_actions(gs, Side::A)) {
            const auto* u = std::get_if<action::UseRule>(&a);
            if (u != nullptr && u->record == rec) use = a;
        }
        ASSERT_TRUE(use.has_value());
        const int before = static_cast<int>(gs.find_unit(gid)->models.size());
        paced(gs, *use);
        if (warlord) {
            roll(gs, {1});  // 1 + 2 = 3: D3 mortal wounds
            ASSERT_TRUE(roll_pending(gs)) << describe(gs, *gs.pending);
            EXPECT_EQ(std::get<decision::RollDice>(gs.pending->kind).roll, RollKind::RuleMortalWounds);
            roll(gs, {6});  // the D3: 3
            ASSERT_TRUE(deciding<decision::OrderCasualties>(gs, Side::B)) << describe(gs, *gs.pending);
            paced(gs, wh40k::test::neutral_action(gs));
            EXPECT_EQ(static_cast<int>(gs.find_unit(gid)->models.size()), before - 3);
        } else {
            roll(gs, {1});
            EXPECT_EQ(static_cast<int>(gs.find_unit(gid)->models.size()), before);
        }
    }
}

TEST(AR_DeathVisionOfSanguinius, OnlyWhenThisModelWasDestroyedByThoseAttacks) {
    GameState gs = battle(kBA, "Angelic Inheritors",
                          {unit_of("Death Company Captain", kBA, 20), unit_of("Intercessor Squad", kBA, 40)});
    const UnitId cid = unit_named(gs, Side::A, "Death Company Captain").id;
    const UnitId squad = unit_named(gs, Side::A, "Intercessor Squad").id;
    const UnitId gid = unit_with(gs, Side::B, "Termagants").id;
    gs = at(gs, Stage::Fight, Side::B);
    const std::uint32_t rec = record_index(gs, "Death Vision of Sanguinius");
    detail::Trigger t = trigger_of(RecordTrigger::HasFought, gid);
    t.destroyed.push_back(AttackVictim{squad, gs.find_unit(squad)->models.front()});
    EXPECT_TRUE(triggered_effects(gs, t, rec).empty());  // another unit's model
    EXPECT_TRUE(gs.find_unit(cid) != nullptr);
    Json bad = record_json("blood_angels/death_vision_of_sanguinius");
    bad["effects"][0]["when"]["units"]["side"] = "friendly";
    EXPECT_TRUE(has(record_refusal(bad), "D-198")) << record_refusal(bad);
    // The review of M181: a table's modifiers are a roll for the subject's; a table for each unit has none.
    Json each = record_json("blood_angels/death_vision_of_sanguinius");
    each["effects"][0]["do"][0]["roll"]["units"] = "trigger";
    EXPECT_TRUE(has(record_refusal(each), "D-198: a table for each unit has no \"modifiers\"")) << record_refusal(each);
}

// ==== F10: a choice of one option kept under a name ====

TEST(AR_MasterOfWolves, ItsAbilitiesHoldForUnitsButMonstersAndVehiclesUntilHowlingOnslaught) {
    GameState gs = battle(kSW, "Saga of the Great Wolf",
                          {unit_of("Logan Grimnar", kSW, 20), unit_of("Grey Hunters", kSW, 30),
                           unit_of("Redemptor Dreadnought", kSW, 45)});
    const UnitId logan = unit_named(gs, Side::A, "Logan Grimnar").id;
    const UnitId hunters = unit_named(gs, Side::A, "Grey Hunters").id;
    const UnitId dread = unit_named(gs, Side::A, "Redemptor Dreadnought").id;
    const std::uint32_t rec = record_index(gs, "Master of Wolves");
    // Every friendly unit has the rule; its definitions hold where a doctrine is active (D-180), but for a MONSTER or
    // VEHICLE only while Howling Onslaught holds.
    const RuleRecord& r = gs.army_rules->records[rec];
    ASSERT_EQ(r.effects.size(), 4u);
    EXPECT_EQ(r.effects[3].trigger->on.front(), RecordTrigger::CommandPhase);
    gs = at(gs, Stage::CommandAbilities, Side::A);
    detail::Trigger t = trigger_of(RecordTrigger::CommandPhase);
    const std::vector<TriggeredRule> rules = triggered_of(gs, t, rec);
    ASSERT_EQ(rules.size(), 1u);  // once, for the army
    EXPECT_EQ(rules.front().effect, 3u);
    (void)logan;
    // Used: the choice of one option is made without a decision, and holds until the start of the next Command phase.
    detail::Events events;
    ASSERT_TRUE(detail::fire_trigger(gs, t, events));
    detail::triggered_rule_progress(gs, events);  // the queued offer opens its window
    gs.pending = compute_decision(gs);
    ASSERT_TRUE(window_pending(gs)) << describe(gs, *gs.pending);
    std::optional<GameAction> use;
    for (const GameAction& a : legal_actions(gs, Side::A)) {
        const auto* u = std::get_if<action::UseRule>(&a);
        if (u != nullptr && u->record == rec) use = a;
    }
    ASSERT_TRUE(use.has_value());
    paced(gs, *use);
    const auto entry = std::find_if(gs.rule_effects.begin(), gs.rule_effects.end(),
                                    [rec](const ActiveRuleEffect& e) { return e.record == rec && e.effect == 3; });
    ASSERT_NE(entry, gs.rule_effects.end());
    EXPECT_EQ(entry->option, std::optional<std::uint32_t>(0));
    EXPECT_EQ(entry->until, RuleLifetime::UntilYourNextCommandPhase);
    (void)hunters;
    (void)dread;
    // A choice of one option needs "as" (a kept name), and only one option is made without a decision.
    Json bad = record_json("space_wolves/master_of_wolves");
    bad["effects"][3]["do"][0]["choose"].erase("as");
    EXPECT_NE(record_refusal(bad), "accepted");
}

// ==== D198_Replay: tests/replays/m181_devout_push.json (army rules on, a rolled pile-in move) ====

namespace {

std::filesystem::path m181_path() { return repo_root() / "tests/replays/m181_devout_push.json"; }

// M181b (D-199): the rules M181b applies by its records in the Space Marines catalogues (Assigned Agents is an army rule
// of every one): the M181 replay's game leaves them out (without_records), so the file stays byte for byte the game it
// recorded.
const std::vector<std::string>& m181b_rule_names() {
    static const std::vector<std::string> names{
        "Acrobatic Escape", "Assigned Agents", "Captain of the Honour Guard", "Combat Embarkation", "Healing Balms",
        "Iron Father", "Legendary Tenacity", "Let Loose the Wolves", "Miraculous Savior", "Old Greymanes",
        "Primarch of the First Legion", "The Emperor's Shield"};
    return names;
}

// The Sword Brethren 1" from ten Termagants from the start (Vow-Sworn Crusaders), side A first, seed 181. Their models
// as the replay has them (each model type's minimum, at least 1, with its default weapons: the squad before M181d gave
// the datasheet list building, D-203).
GameState m181_initial() {
    const Json brethren = unit_json("imperium_black_templars/sword_brethren_squad.json",
                                    {{"Sword Brother", 4, {"Heavy Bolt Pistol", "Chainsword"}},
                                     {"Sword Brother w/ Twin Lightning Claws", 1, {"Twin Lightning Claws"}}},
                                    20);
    GameState gs =
        build(wh40k::test::without_records(battle_json(kBT, "Vow-Sworn Crusaders", {brethren}), m181b_rule_names()));
    Unit& own = unit_named(gs, Side::A, "Sword Brethren Squad");
    row_at(own, 20, 30, +1);
    row_below(unit_with(gs, Side::B, "Termagants"), own.models.front(), 1.0f);
    gs.first_turn = Side::A;
    gs.dice.seed = 181;
    return gs;
}

// At side A's first Pile In decision, DEVOUT PUSH on the Sword Brethren, then their pile-in move: its D3+3" rolled as
// it starts (RollDice{FightMove}) and committed where they stand (engaged already); every other answer neutral. It stops
// once the move is committed.
Match m181_match(GameState initial) {
    Match match(std::move(initial), RollMode::Paced);
    GameState copy = match.state();
    const UnitId brethren = unit_named(copy, Side::A, "Sword Brethren Squad").id;
    bool used = false;
    bool started = false;
    bool committed = false;
    for (int guard = 0; guard < 800 && match.state().pending && !committed; ++guard) {
        const GameState& gs = match.state();
        GameAction a = neutral(gs);
        if (!used && deciding<decision::PileIn>(gs, Side::A)) {
            const std::vector<action::UseStratagem> uses =
                uses_of(gs, Side::A, stratagem_named(gs, Side::A, "DEVOUT PUSH"));
            if (uses.empty()) {
                ADD_FAILURE() << "DEVOUT PUSH not offered: " << describe(gs, *gs.pending);
                break;
            }
            a = uses.front();
            used = true;
        } else if (used && !started && deciding<decision::PileIn>(gs, Side::A)) {
            const std::optional<action::StartPileIn> start = legal_of<action::StartPileIn>(gs, Side::A, brethren);
            if (!start) {
                ADD_FAILURE() << "no pile-in move: " << describe(gs, *gs.pending);
                break;
            }
            a = *start;
            started = true;
        } else if (started && deciding<decision::MoveModels>(gs, Side::A)) {
            a = action::CommitUnitMove{};
            committed = true;
        }
        const ValidationResult v = match.submit(decider(match.state()), a);
        if (!v.ok()) {
            ADD_FAILURE() << describe(match.state(), *match.state().pending) << ": " << v.reasons.front();
            break;
        }
    }
    EXPECT_TRUE(committed);
    return match;
}

}  // namespace

TEST(D198_Replay, TheM181ReplayPlaysDevoutPush) {
    const Replay saved = load_replay(m181_path());
    EXPECT_EQ(saved.format, kReplayFormatMissionSequence);  // written before format 9 (D-199)
    const ReplayResult r = run_replay(saved, repo_root());
    ASSERT_TRUE(r.ok()) << *r.failed_step << ": " << r.reasons.front();
    EXPECT_EQ(replay_expectation(r.final_state), saved.expect);
    ASSERT_TRUE(r.final_state.army_rules);
    // The distance's roll is a step of its own (D-095), and the move was made with it.
    EXPECT_TRUE(std::any_of(saved.steps.begin(), saved.steps.end(), [](const ReplayStep& s) {
        const auto* d = std::get_if<action::RollDice>(&s.action);
        return d != nullptr && d->roll == RollKind::FightMove;
    }));
    const Unit* brethren = nullptr;
    for (const Unit& u : r.final_state.units) {
        if (u.side == Side::A && u.name == "Sword Brethren Squad") brethren = &u;
    }
    ASSERT_NE(brethren, nullptr);
    EXPECT_TRUE(brethren->phase_flags.piled_in);
    const Match match = m181_match(m181_initial());
    EXPECT_EQ(match.steps(), saved.steps);
    EXPECT_EQ(match.state(), r.final_state);
}

// Writes tests/replays/m181_devout_push.json. Run on purpose only:
//   wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D198_Replay.DISABLED_RegenerateM181Replay
TEST(D198_Replay, DISABLED_RegenerateM181Replay) {
    const Match match = m181_match(m181_initial());
    Replay replay = match.to_replay(
        "M181 (D-198): a battle with army rules on (Vow-Sworn Crusaders): Sword Brethren 1\" from ten Termagants, "
        "seed 181. At side A's first Pile In decision the Sword Brethren use DEVOUT PUSH, then start their pile-in "
        "move: its D3+3\" is rolled as it starts (RollDice{FightMove}), and the move is committed where they stand; "
        "every other answer neutral; it stops there.");
    const ReplayResult r = run_replay(replay, repo_root());
    ASSERT_TRUE(r.ok()) << *r.failed_step << ": " << r.reasons.front();
    replay.expect = replay_expectation(r.final_state);
    std::printf("steps %zu\n", replay.steps.size());
    save_replay(replay, m181_path());
}
