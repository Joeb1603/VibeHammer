// M207 (D-237): the Orders records: Voice of Command with its six Orders, the OFFICERs' Orders lines, the enhancements,
// detachment rules, stratagems, datasheet and wargear abilities that issue, widen or read them: the 48 texts of the
// survey's M207 rows (D-230), with a record each in data/rules/imperium_astra_militarum/, each tested in play as
// AR_<Rule>. The small forms they needed are tested as D237_Forms.

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <tuple>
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
#include "core/rules/attacks.hpp"
#include "core/rules/characteristics.hpp"
#include "core/rules/core_abilities.hpp"
#include "core/rules/leadership.hpp"
#include "core/rules/orders.hpp"
#include "core/rules/record_effects.hpp"
#include "core/rules/record_stratagems.hpp"
#include "core/rules/weapon_abilities.hpp"
#include "core/serialization/json.hpp"
#include "core/state/game_state.hpp"
#include "core/state/queries.hpp"
#include "core/state/reserves.hpp"
#include "core/state/transports.hpp"
#include "core/state/rule_record.hpp"
#include "core/state/rule_uses.hpp"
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
using wh40k::test::weapon_index;
using wh40k::test::weapon_of;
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

const std::string kAM = "imperium_astra_militarum";

const Catalogue& am_catalogue() {
    const Faction* f = find_faction(factions().all, kAM);
    if (f == nullptr) throw DataError("no faction " + kAM);
    return *f->loaded.data;
}

std::string sheet(const std::string& file) { return "data/units/imperium_astra_militarum_library/" + file + ".json"; }

// The catalogue's default unit of the datasheet file `file`, as a scenario unit (a row at `x`). A datasheet with no
// list data (BSData's, D-138) takes each model type's minimum with its default weapons, filled to the unit's minimum.
Json am(const std::string& file, float x) {
    const std::string path = sheet(file);
    const std::optional<ArmyUnit> u = default_unit(factions().resolve(path), path);
    Json models = Json::array();
    if (u && !u->models.empty()) {
        for (const ArmyModelGroup& g : u->models) models.push_back({{"type", g.type}, {"count", g.count}, {"weapons", g.weapons}});
    } else {
        const Json s = read_json_file(repo_root() / path);
        std::vector<int> counts;
        int total = 0;
        for (const Json& t : s.at("model_types")) {
            counts.push_back(t.at("min").get<int>());
            total += counts.back();
        }
        const int least = s.at("composition").at("min_models").get<int>();
        for (std::size_t i = 0; i < counts.size() && total < least; ++i) {
            const int room = std::min(s.at("model_types")[i].at("max").get<int>() - counts[i], least - total);
            counts[i] += room;
            total += room;
        }
        for (std::size_t i = 0; i < counts.size(); ++i) {
            const Json& t = s.at("model_types")[i];
            if (counts[i] > 0) models.push_back({{"type", t.at("name")}, {"count", counts[i]}, {"weapons", t.at("default_weapons")}});
        }
    }
    return {{"unit_file", path},
            {"models", models},
            {"formation", {{"ranks", 2}, {"gap_in", 0}, {"centre_x_in", x}, {"anchor", "zone_front"}}}};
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
    if (u.contains("enhancement")) {
        au.enhancement = ArmyEnhancement{u.at("enhancement").at("name").get<std::string>(), u.at("detachment").get<std::string>(),
                                         u.at("enhancement").at("model").get<std::string>()};
    }
    return au;
}

// A Strike Force roster of `detachment`: a Cadian Castellan (the Warlord) and the scenario's own units, so the
// inventory lists the detachment's rules and the units' datasheets' rules (D-147).
ArmyList list_with(const std::vector<Json>& units, const std::string& detachment) {
    const Catalogue& c = am_catalogue();
    const CatalogueDatasheet* d = find_offered(c, "Cadian Castellan");
    if (d == nullptr || !d->path) throw DataError("no Cadian Castellan");
    const std::optional<ArmyUnit> castellan = default_unit(factions().resolve(*d->path), *d->path);
    if (!castellan) throw DataError("no default Cadian Castellan");
    ArmyList l{"M207", kAM, {*castellan}, BattleSize::StrikeForce, std::nullopt};
    const std::vector<std::string> dets{detachment};
    l.roster = ArmyRoster{army_faction_keywords(c).front(), dets,
                          available_dispositions(c, std::span<const std::string>(dets)).front(),
                          ArmyWarlord{0, l.units[0].models.front().type}};
    for (const Json& u : units) l.units.push_back(army_unit(u));
    return l;
}

// Side A the Astra Militarum units (army rules on), side B the stock Tyranids' units `b`.
Json battle_json(const std::vector<Json>& a, const std::vector<Json>& b = {termagants()},
                 const std::string& detachment = "Combined Arms") {
    std::vector<Json> scenario_units;
    for (Json u : a) {
        u.erase("detachment");
        scenario_units.push_back(u);
    }
    Json scenario = small_battle(scenario_units, b);
    scenario["points_limit"] = 2000;
    scenario["sides"]["A"]["deployment_zone"]["depth_in"] = 20;
    add_army_rules(scenario, list_with(a, detachment), tyranids_strike_force(), factions().all, factions().resolve);
    return scenario;
}
GameState battle(const std::vector<Json>& a, const std::vector<Json>& b = {termagants()},
                 const std::string& detachment = "Combined Arms") {
    return build(battle_json(a, b, detachment));
}

// ---- the records ----

std::optional<std::uint32_t> find_record(const GameState& gs, const std::string& name) {
    for (std::uint32_t i = 0; i < gs.army_rules->records.size(); ++i) {
        if (gs.army_rules->records[i].key.name == name || record_name(gs, i) == name) return i;
    }
    return std::nullopt;
}
std::uint32_t record_index(const GameState& gs, const std::string& name) {
    const auto i = find_record(gs, name);
    if (!i) throw std::logic_error("no record " + name);
    return *i;
}

Json record_json(const std::string& file) {
    return read_json_file(repo_root() / "data/rules/imperium_astra_militarum" / (file + ".json"));
}

std::string record_refusal(const Json& record) {
    try {
        (void)parse_rule_record(record, "test");
    } catch (const DataError& e) {
        return e.what();
    }
    return "accepted";
}
bool has(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

template <class T>
bool has_kind(const AttackProfile& p) {
    return std::any_of(p.attack_time_abilities.begin(), p.attack_time_abilities.end(),
                       [](const WeaponAbility& a) { return std::holds_alternative<T>(a); });
}

bool rolls_with(const AttackProfile& p, std::uint32_t record) {
    return std::any_of(p.roll_rules.begin(), p.roll_rules.end(), [record](const RuleBlockRef& r) { return r.record == record; });
}

std::string weapon_named(const Model& m, WeaponKind kind) {
    for (const Weapon& w : m.weapons) {
        if (w.kind == kind) return w.name;
    }
    throw std::logic_error("no weapon of that kind");
}

const AttackContext kShooting{AttackType::Shooting};
const AttackContext kFighting{AttackType::Fighting};

// The rules a trigger makes for `record` now, by effect.
std::set<std::uint32_t> triggered_effects(const GameState& gs, const detail::Trigger& t, std::uint32_t record) {
    std::set<std::uint32_t> out;
    for (const TriggeredRule& r : detail::triggered_rules(gs, t)) {
        if (r.record == record) out.insert(r.effect);
    }
    return out;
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
void drive(GameState& gs, Stop stop, int guard = 2000) {
    for (int i = 0; i < guard && gs.pending && !stop(gs); ++i) apply_action_paced(gs, decider(gs), neutral(gs));
    ASSERT_TRUE(stop(gs)) << (gs.pending ? describe(gs, *gs.pending) : std::string("no decision"));
}

template <typename D>
bool deciding(const GameState& gs, Side side) {
    return gs.pending && std::holds_alternative<D>(gs.pending->kind) && gs.pending->side == side;
}

std::vector<GameEvent> paced(GameState& gs, const GameAction& a) {
    ScriptedDice none{std::vector<int>{}};
    const ValidationResult v = validate_action(gs, gs.pending->side, a);
    EXPECT_TRUE(v.ok()) << (v.ok() ? std::string() : v.reasons.front());
    auto events = apply_action_paced(gs, gs.pending->side, a, none);
    EXPECT_EQ(none.remaining(), 0u);
    return events;
}

std::string refusal(const GameState& gs, Side side, const GameAction& a) {
    const ValidationResult v = validate_action(gs, side, a);
    return v.ok() ? std::string() : v.reasons.front();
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

// The Command phase rules' window of side A in `round`.
bool command_rules(const GameState& gs, int round = 1) {
    return gs.flow.battle_round == round && window_pending(gs) &&
           window_info(gs)->timing == WindowTiming::CommandAbilities && gs.pending->side == Side::A;
}
bool phase_start(const GameState& gs, Phase phase, Side side = Side::A) {
    return window_pending(gs) && window_info(gs)->timing == WindowTiming::StartOfPhase && gs.pending->side == side &&
           phase_of(gs.flow.stage) == phase;
}
Side turn_of(const GameState& gs) { return gs.flow.turn_in_round == 0 ? gs.first_turn : opponent(gs.first_turn); }

const Unit& unit_at(const GameState& gs, UnitId id) { return *find_unit_anywhere(gs, id); }
Unit& unit_at(GameState& gs, UnitId id) {
    if (Unit* u = gs.find_unit(id)) return *u;
    throw std::logic_error("no unit " + std::to_string(id.v));
}

// Places side A's unit with a model of `type` in a row from (x, y), and returns its id.
UnitId place(GameState& gs, const std::string& type, float x, float y, Side side = Side::A) {
    Unit& u = unit_with(gs, side, type);
    row_at(u, x, y);
    return u.id;
}
// The unit with one of its models of a type it has several of being a `type` model instead.
Json with_type(Json unit, const std::string& type) {
    const Json s = read_json_file(repo_root() / unit.at("unit_file").get<std::string>());
    for (const Json& g : unit.at("models")) {
        if (g.at("type") == type) return unit;
    }
    for (Json& g : unit.at("models")) {
        if (g.at("count").get<int>() < 2) continue;
        for (const Json& t : s.at("model_types")) {
            if (t.at("name") != type) continue;
            g["count"] = g.at("count").get<int>() - 1;
            unit.at("models").push_back({{"type", type}, {"count", 1}, {"weapons", t.at("default_weapons")}});
            return unit;
        }
    }
    throw std::logic_error("no model to be a " + type);
}
Json bearing(Json unit, const std::string& name, const std::string& model, const std::string& detachment) {
    unit["enhancement"] = Json{{"name", name}, {"model", model}};
    unit["detachment"] = detachment;
    return unit;
}
Json attached(Json unit, int to) {
    unit["attached_to"] = to;
    unit.erase("formation");
    return unit;
}

// Side A's optional rule `name` of `unit` (any unit when not given) at the window pending.
std::optional<action::UseRule> offered(const GameState& gs, const std::string& name, std::optional<UnitId> unit = {}) {
    const std::uint32_t r = record_index(gs, name);
    if (!gs.pending) return std::nullopt;
    for (const GameAction& a : legal_actions(gs, gs.pending->side)) {
        const auto* u = std::get_if<action::UseRule>(&a);
        if (u != nullptr && u->record == r && (!unit || u->unit == unit)) return *u;
    }
    return std::nullopt;
}

// Voice of Command of `unit`, used in side A's Command phase: its first issue_order decision.
void start_issuing(GameState& gs, UnitId unit, int round = 1) {
    drive(gs, [round](const GameState& g) { return command_rules(g, round); });
    const std::optional<action::UseRule> use = offered(gs, "Voice Of Command", unit);
    ASSERT_TRUE(use.has_value()) << "Voice of Command not offered to unit " << unit.v;
    paced(gs, *use);
    ASSERT_TRUE(issuing(gs)) << describe(gs, *gs.pending);
}

std::vector<std::string> orders_of(const GameState& gs, UnitId id) { return unit_orders(gs, unit_at(gs, id)); }
std::vector<std::string> just(const std::string& order) { return {order}; }

// The Order `order` affecting `unit`, as if issued to it (its definition's entry, for the state tests).
void affect(GameState& gs, UnitId unit, const std::string& order) {
    const std::optional<OrderRef> o = find_order(*gs.army_rules, Side::A, order);
    ASSERT_TRUE(o.has_value()) << order;
    ActiveRuleEffect x;
    x.record = o->record;
    x.effect = o->effect;
    x.side = Side::A;
    x.unit = unit;
    x.until = RuleLifetime::UntilYourNextCommandPhase;
    gs.rule_effects.push_back(x);
    ASSERT_TRUE(affected_by_order(gs, unit_at(gs, unit), &order));
}

Stratagem stratagem_named(const GameState& gs, const std::string& name) {
    for (const Stratagem s : faction_stratagems(gs, Side::A)) {
        if (stratagem_label(gs, s) == name) return s;
    }
    throw std::logic_error("no stratagem " + name);
}
// The uses of the stratagem `name` side A is offered now.
std::vector<action::UseStratagem> uses_of(const GameState& gs, const std::string& name) {
    std::vector<action::UseStratagem> out;
    const Stratagem s = stratagem_named(gs, name);
    if (!gs.pending || gs.pending->side != Side::A) return out;
    for (const GameAction& a : legal_actions(gs, Side::A)) {
        const auto* u = std::get_if<action::UseStratagem>(&a);
        if (u != nullptr && u->stratagem == s) out.push_back(*u);
    }
    return out;
}
std::optional<action::UseStratagem> use_on(const GameState& gs, const std::string& name, UnitId unit) {
    for (const action::UseStratagem& u : uses_of(gs, name)) {
        if (u.unit == std::optional<UnitId>(unit) && u.also.empty()) return u;
    }
    return std::nullopt;
}

int orders_left_of(const GameState& gs, UnitId id, std::size_t model = 0) {
    const Unit& u = unit_at(gs, id);
    return orders_left(gs, u, u.models.at(model));
}
float move_in(const GameState& gs, UnitId id) {
    const Unit& u = unit_at(gs, id);
    return mm_to_inches(model_move(gs, u, u.models.front()).value_mm);
}

const std::string kMove = "Move! Move! Move!";
const std::string kBayonets = "Fix Bayonets!";
const std::string kAim = "Take Aim!";
const std::string kRank = "First Rank, Fire! Second Rank, Fire!";
const std::string kCover = "Take Cover!";
const std::string kDuty = "Duty and Honour!";
const std::vector<std::string> kSix{kMove, kBayonets, kAim, kRank, kCover, kDuty};

// A Cadian Castellan, Shock Troops 3" south of it and Kasrkin far to the west; the Termagants far north.
struct Company {
    GameState gs;
    UnitId officer;
    UnitId troops;
    UnitId kasrkin;
};
Company company(const std::string& detachment = "Combined Arms", Json officer = am("cadian_castellan", 30.0f),
                const std::string& officer_type = "Cadian Castellan", std::vector<Json> more = {}) {
    std::vector<Json> units{std::move(officer), am("cadian_shock_troops", 20.0f), am("kasrkin", 10.0f)};
    units.insert(units.end(), more.begin(), more.end());
    Company c{battle(units, {termagants()}, detachment), {}, {}, {}};
    c.officer = place(c.gs, officer_type, 30, 12);
    c.troops = place(c.gs, "Shock Trooper Sergeant", 30, 8);
    c.kasrkin = place(c.gs, "Kasrkin Trooper", 4, 8);
    place(c.gs, "Termagants", 20, 40, Side::B);
    return c;
}

// The 48 records of M207, by file.
const std::vector<std::string>& m207_files() {
    static const std::vector<std::string> files{
        "abhuman_detail",
        "absolutist_principles",
        "aquilan_eye",
        "battalion_commander",
        "bombast_class_vox_array",
        "calm_under_fire",
        "command_rod",
        "coordinated_action",
        "counterstrategist",
        "decisive_command",
        "exemplary_officer",
        "flexible_command",
        "grand_strategist_combined_arms",
        "grim_determination",
        "hero_of_hades_hive",
        "independent_operatives",
        "inspired_command",
        "inspiring_hero",
        "laud_hailer",
        "lord_castellan",
        "master_vox",
        "mechanised_spearhead",
        "mordian_minute",
        "no_retreat",
        "orders_cadian_castellan",
        "orders_command_squads",
        "orders_commissar",
        "orders_commissar_graves",
        "orders_commissar_graves_on_foot",
        "orders_commissar_yarrick",
        "orders_gaunts_ghosts",
        "orders_lord_marshal_dreir",
        "orders_lord_solar_leontus",
        "orders_ursula_creed",
        "over_the_top",
        "purging_fire",
        "reactive_command",
        "rearm_reload_fire",
        "ruthless_discipline",
        "servo_scribes",
        "snap_to_it",
        "spec_ops_veteran",
        "squadron_command",
        "stalwarts_honours",
        "voice_of_command",
        "vox_relay",
        "vox_relay_beacon",
        "warrior_elite",
    };
    return files;
}

}  // namespace

// ==== The survey: every M207 row is applied ====

TEST(D237_Survey, EveryM207RowIsAppliedByItsRecord) {
    const Json survey = read_json_file(repo_root() / "docs/dev/coverage/batch45_survey.json");
    const Json report = read_json_file(repo_root() / "docs/dev/coverage/army_rules.json");
    std::map<std::pair<std::string, std::string>, std::vector<std::string>> status;
    for (const Json& entry : report.at("catalogues")) {
        if (entry.at("catalogue") != survey.at("catalogue")) continue;
        for (const Json& r : entry.at("rules")) {
            status[{r.at("hash").get<std::string>(), r.at("key").at("kind").get<std::string>()}].push_back(
                r.at("status").get<std::string>());
        }
    }
    int rows = 0;
    for (const Json& row : survey.at("rows")) {
        if (row.at("record").get<std::string>() != "M207") continue;
        ++rows;
        SCOPED_TRACE(row.at("name").get<std::string>());
        const auto it = status.find({row.at("hash").get<std::string>(), row.at("kind").get<std::string>()});
        ASSERT_NE(it, status.end());
        for (const std::string& s : it->second) EXPECT_EQ(s, "record");
    }
    EXPECT_EQ(rows, 48);
}

TEST(D237_Survey, EveryRecordOfTheMilestoneLoadsAndIsWrittenBackExactly) {
    EXPECT_EQ(m207_files().size(), 48u);
    for (const std::string& file : m207_files()) {
        SCOPED_TRACE(file);
        const Json j = record_json(file);
        const RuleRecord r = parse_rule_record(j, file);
        EXPECT_EQ(Json(r), j);
        EXPECT_TRUE(r.not_in_play.empty());
    }
}

// ==== Voice of Command and its six Orders ====

TEST(AR_VoiceOfCommand, AnOfficerIssuesItsOrdersInItsCommandPhase) {
    Company c = company();
    start_game_paced(c.gs);
    start_issuing(c.gs, c.officer);
    // The six Orders, to the one REGIMENT unit within 6"; the Kasrkin are far away.
    EXPECT_EQ(labels(c.gs).size(), 7u);
    for (const std::string& o : kSix) EXPECT_TRUE(offers(c.gs, o, c.troops)) << o;
    EXPECT_FALSE(offers(c.gs, kMove, c.kasrkin));
    issue(c.gs, kMove, c.troops);
    EXPECT_EQ(orders_of(c.gs, c.troops), just(kMove));
    EXPECT_FLOAT_EQ(move_in(c.gs, c.troops), 9.0f);
    // Any Order issued later replaces the current one.
    issue(c.gs, kAim, c.troops);
    EXPECT_EQ(orders_of(c.gs, c.troops), just(kAim));
    EXPECT_FALSE(issuing(c.gs));  // the Castellan's two Orders
}

TEST(AR_VoiceOfCommand, EachOrderImprovesItsCharacteristic) {
    Company c = company();
    Unit& gants = unit_with(c.gs, Side::B, "Termagants");
    const Unit& before = unit_at(c.gs, c.troops);
    const auto trooper = std::find_if(before.models.begin(), before.models.end(),
                                      [](const Model& m) { return m.type_name == "Shock Trooper"; });
    ASSERT_NE(trooper, before.models.end());
    row_below(gants, *trooper, 1.0f);
    const Model m = *trooper;
    const std::string gun = weapon_named(m, WeaponKind::Ranged);
    const std::string blade = weapon_named(m, WeaponKind::Melee);
    const auto with = [&](const std::string& order) {
        GameState g = c.gs;
        if (!order.empty()) affect(g, c.troops, order);
        return g;
    };
    const auto skill = [&](const GameState& g, const std::string& weapon, const AttackContext& context) {
        return *attack_profile(g, m, weapon, *g.find_unit(gants.id), context).skill;
    };
    const GameState plain = with("");
    EXPECT_EQ(skill(with(kBayonets), blade, kFighting), skill(plain, blade, kFighting) - 1);
    EXPECT_EQ(skill(with(kBayonets), gun, kShooting), skill(plain, gun, kShooting));
    EXPECT_EQ(skill(with(kAim), gun, kShooting), skill(plain, gun, kShooting) - 1);
    EXPECT_EQ(skill(with(kAim), blade, kFighting), skill(plain, blade, kFighting));
    const auto attacks = [&](const GameState& g, const std::string& weapon) {
        const Unit& u = unit_at(g, c.troops);
        const WeaponProfile& p = weapon_of(m, weapon);
        return to_string(record_weapon_attacks(g, u, m, p).value_or(p.attacks));
    };
    EXPECT_EQ(attacks(plain, gun), "1");
    EXPECT_EQ(attacks(with(kRank), gun), "2");  // a lasgun is [RAPID FIRE 1]
    EXPECT_EQ(attacks(with(kRank), blade), attacks(plain, blade));  // not a Rapid Fire weapon
    const auto save = [&](const GameState& g) { return model_save(g, unit_at(g, c.troops), m, WeaponKind::Ranged).value; };
    EXPECT_EQ(save(with(kCover)), save(plain) - 1);
    const auto oc = [&](const GameState& g) { return model_objective_control(g, unit_at(g, c.troops), m).value; };
    EXPECT_EQ(oc(with(kDuty)), oc(plain) + 1);
    EXPECT_EQ(*leadership_target(with(kDuty), unit_at(c.gs, c.troops)), *leadership_target(plain, unit_at(c.gs, c.troops)) - 1);
}

TEST(AR_VoiceOfCommand, OnlyAstraMilitarumModelsGainTheBenefitAndAnOrderEndsAtTheNextCommandPhase) {
    Company c = company();
    start_game_paced(c.gs);
    start_issuing(c.gs, c.officer);
    issue(c.gs, kMove, c.troops);
    stop_issuing(c.gs);
    EXPECT_FLOAT_EQ(move_in(c.gs, c.troops), 9.0f);
    drive(c.gs, [](const GameState& g) { return g.flow.battle_round == 1 && turn_of(g) == Side::B; });
    EXPECT_EQ(orders_of(c.gs, c.troops), just(kMove));  // until the start of your next Command phase
    drive(c.gs, [](const GameState& g) { return command_rules(g, 2); });
    EXPECT_TRUE(orders_of(c.gs, c.troops).empty());
    EXPECT_EQ(orders_left_of(c.gs, c.officer), 2);
}

// "At the end of a phase in which they disembarked from a TRANSPORT or were set up on the battlefield."
TEST(AR_VoiceOfCommand, AtTheEndOfAPhaseInWhichTheOfficerDisembarked) {
    Json castellan = am("cadian_castellan", 30.0f);
    castellan["embarked_in"] = 2;
    castellan.erase("formation");
    GameState gs = battle({castellan, am("cadian_shock_troops", 20.0f), am("chimera", 40.0f)});
    const UnitId chimera = place(gs, "Chimera", 28, 14);
    const UnitId troops = place(gs, "Shock Trooper Sergeant", 30, 8);
    place(gs, "Termagants", 20, 40, Side::B);
    const UnitId officer = gs.embarked.front().unit.id;
    start_game_paced(gs);
    // Embarked, it issues none in the Command phase.
    drive(gs, [](const GameState& g) { return phase_of(g.flow.stage) == Phase::Movement && deciding<decision::MoveUnits>(g, Side::A); });
    paced(gs, action::StartDisembark{officer, DisembarkMode::Tactical});
    const std::optional<action::DeployUnit> spot = propose_disembark(gs, officer, DisembarkMode::Tactical);
    ASSERT_TRUE(spot.has_value());
    paced(gs, *spot);
    EXPECT_TRUE(unit_at(gs, officer).phase_flags.set_up);
    EXPECT_EQ(Json(gs).get<GameState>(), gs);
    row_at(unit_at(gs, troops), 30, 8);
    drive(gs, [](const GameState& g) {
        return window_pending(g) && window_info(g)->timing == WindowTiming::EndOfPhase && g.pending->side == Side::A;
    });
    const std::optional<action::UseRule> use = offered(gs, "Voice Of Command", officer);
    ASSERT_TRUE(use.has_value());
    paced(gs, *use);
    ASSERT_TRUE(issuing(gs));
    if (offers(gs, kAim, troops)) issue(gs, kAim, troops);
    // The next phase: it was not set up in it.
    drive(gs, [](const GameState& g) { return phase_of(g.flow.stage) == Phase::Shooting; });
    EXPECT_FALSE(unit_at(gs, officer).phase_flags.set_up);
    EXPECT_TRUE(find_unit_anywhere(gs, chimera) != nullptr);
}

// 15.07: an OFFICER set up by Rapid Ingress at the end of the opponent's Movement phase issues its Orders there: the
// window opens again (D-199) with the rules of the unit set up in it.
TEST(AR_VoiceOfCommand, AtTheEndOfTheOpponentsMovementPhaseAfterRapidIngress) {
    Json castellan = am("cadian_castellan", 30.0f);
    castellan["reserves"] = true;
    castellan["points"] = 55;
    castellan.erase("formation");
    GameState gs = battle({castellan, am("cadian_shock_troops", 20.0f)});
    gs.first_turn = Side::A;
    const UnitId troops = place(gs, "Shock Trooper Sergeant", 30, 8);
    place(gs, "Termagants", 20, 40, Side::B);
    const UnitId officer = gs.reserves.front().id;
    start_game_paced(gs);
    drive(gs, [](const GameState& g) {
        return g.flow.battle_round == 2 && turn_of(g) == Side::B && g.pending->side == Side::A && window_pending(g) &&
               window_info(g)->timing == WindowTiming::EndOfPhase && phase_of(g.flow.stage) == Phase::Movement;
    });
    EXPECT_FALSE(offered(gs, "Voice Of Command", officer).has_value());
    paced(gs, action::UseStratagem{Stratagem::RapidIngress, officer, std::nullopt});
    ASSERT_TRUE(deciding<decision::IngressMove>(gs, Side::A)) << describe(gs, *gs.pending);
    paced(gs, legal_actions(gs, Side::A).front());
    ASSERT_NE(gs.find_unit(officer), nullptr);
    EXPECT_TRUE(unit_at(gs, officer).phase_flags.set_up);
    ASSERT_TRUE(window_pending(gs)) << describe(gs, *gs.pending);
    EXPECT_EQ(window_info(gs)->timing, WindowTiming::EndOfPhase);
    EXPECT_EQ(Json(gs).get<GameState>(), gs);
    row_at(unit_at(gs, troops), unit_at(gs, officer).models.front().position.x / MM_PER_INCH + 2.0f,
           unit_at(gs, officer).models.front().position.y / MM_PER_INCH);
    const std::optional<action::UseRule> use = offered(gs, "Voice Of Command", officer);
    ASSERT_TRUE(use.has_value());
    paced(gs, *use);
    ASSERT_TRUE(issuing(gs));
    issue(gs, kAim, troops);
    EXPECT_EQ(orders_of(gs, troops), just(kAim));
}

// ==== The OFFICERs' Orders lines ====

struct OrdersLine {
    std::string file;
    std::string officer;  // the OFFICER's model type
    int count;
    std::vector<std::string> can;     // datasheets of units it can issue Orders to
    std::vector<std::string> cannot;
    std::vector<std::string> only;    // the Orders it can issue (every one: empty)
};

TEST(AR_Orders, EachOfficerIssuesItsNumberOfOrdersToItsUnits) {
    const std::vector<OrdersLine> lines{
        {"commissar_graves", "Commissar Graves", 1, {"cadian_shock_troops", "leman_russ_battle_tank"}, {"baneblade"},
         {kMove, kDuty, kBayonets}},
        {"commissar", "Commissar", 1, {"cadian_shock_troops"}, {"leman_russ_battle_tank"}, {kDuty, kBayonets}},
        {"cadian_command_squad", "Cadian Commander", 1, {"cadian_shock_troops"}, {"leman_russ_battle_tank"}, {}},
        {"militarum_tempestus_command_squad", "Tempestor Prime", 1, {"cadian_shock_troops"}, {"leman_russ_battle_tank"}, {}},
        {"krieg_command_squad", "Lord Commissar", 2,  // one of them Servo-scribes' (once per battle)
         {"cadian_shock_troops"}, {"leman_russ_battle_tank"}, {}},
        {"catachan_command_squad", "Catachan Commander", 1, {"cadian_shock_troops"}, {"leman_russ_battle_tank"}, {}},
        {"lord_solar_leontus", "Lord Solar Leontus", 3, {"cadian_shock_troops", "leman_russ_battle_tank", "baneblade"}, {}, {}},
        {"gaunts_ghosts", "Ibram Gaunt", 2, {"cadian_shock_troops", "gaunts_ghosts"}, {"leman_russ_battle_tank"}, {}},
        {"commissar_graves_on_foot", "Commissar Graves on Foot", 1, {"cadian_shock_troops"}, {"leman_russ_battle_tank"},
         {kMove, kDuty, kBayonets}},
        {"commissar_yarrick", "Commissar Yarrick", 2, {"cadian_shock_troops", "leman_russ_battle_tank", "baneblade"}, {}, {}},
        {"ursula_creed", "Ursula Creed", 3, {"cadian_shock_troops"}, {"leman_russ_battle_tank"}, {}},
        {"lord_marshal_dreir", "Lord Marshal Dreir", 3, {"cadian_shock_troops"}, {"leman_russ_battle_tank"}, {}},
        {"cadian_castellan", "Cadian Castellan", 2, {"cadian_shock_troops"}, {"leman_russ_battle_tank"}, {}},
    };
    const std::map<std::string, std::pair<std::string, std::pair<float, float>>> targets{
        {"cadian_shock_troops", {"Shock Trooper Sergeant", {30.0f, 8.0f}}},
        {"leman_russ_battle_tank", {"Leman Russ Battle Tank", {36.0f, 12.0f}}},
        {"baneblade", {"Baneblade", {22.0f, 14.0f}}}};
    for (const OrdersLine& l : lines) {
        SCOPED_TRACE(l.file);
        GameState gs = battle({am(l.file, 30.0f), am("cadian_shock_troops", 10.0f), am("leman_russ_battle_tank", 40.0f),
                               am("baneblade", 50.0f)});
        const UnitId officer = place(gs, l.officer, 30, 12, Side::A);
        std::map<std::string, UnitId> ids{{l.file, officer}};
        for (const auto& [file, at_] : targets) ids[file] = place(gs, at_.first, at_.second.first, at_.second.second);
        place(gs, "Termagants", 20, 40, Side::B);
        start_game_paced(gs);
        const Unit& u = unit_at(gs, officer);
        int officers = 0;
        for (std::size_t i = 0; i < u.models.size(); ++i) {
            const int n = orders_left_of(gs, officer, i);
            EXPECT_EQ(n, u.models[i].type_name == l.officer ? l.count : 0) << u.models[i].type_name;
            officers += n > 0 ? 1 : 0;
        }
        EXPECT_EQ(officers, 1);
        start_issuing(gs, officer);
        for (const std::string& t : l.can) {
            for (const std::string& o : kSix) {
                const bool may = l.only.empty() || std::find(l.only.begin(), l.only.end(), o) != l.only.end();
                EXPECT_EQ(offers(gs, o, ids.at(t)), may) << o << " to " << t;
            }
        }
        for (const std::string& t : l.cannot) EXPECT_FALSE(offers(gs, kDuty, ids.at(t))) << t;
        for (int i = 0; i < l.count; ++i) {
            ASSERT_TRUE(issuing(gs));
            issue(gs, kDuty, ids.at("cadian_shock_troops"));
        }
        EXPECT_FALSE(issuing(gs));
    }
}

// M211b (D-244): "This OFFICER can issue N Orders" is the model's own, in an Attached unit too: with a Command Squad
// leading the same unit (D-240's two Leader units), its Commander has its own Order and its Veterans none (each had the
// Castellan's 2 before).
TEST(AR_Orders, AnAttachedOfficersNumberIsItsOwnModelsAlone) {
    for (const auto& [file, name, count] : std::vector<std::tuple<std::string, std::string, int>>{
             {"cadian_castellan", "Cadian Castellan", 2}, {"commissar", "Commissar", 1}, {"commissar_yarrick", "Commissar Yarrick", 2},
             {"commissar_graves_on_foot", "Commissar Graves on Foot", 1}, {"lord_solar_leontus", "Lord Solar Leontus", 3},
             {"ursula_creed", "Ursula Creed", 3}}) {
        SCOPED_TRACE(file);
        Json led = am("cadian_shock_troops", 20.0f);
        led["leaders"] = record_json("unit_composition").at("muster").at("leaders");
        GameState gs = battle({led, attached(am("cadian_command_squad", 24.0f), 0), attached(am(file, 28.0f), 0)});
        const UnitId unit = place(gs, name, 14, 13);
        place(gs, "Termagants", 14, 40, Side::B);
        start_game_paced(gs);
        const Unit& u = unit_at(gs, unit);
        EXPECT_EQ(u.models.size(), 16u);
        for (std::size_t i = 0; i < u.models.size(); ++i) {
            const std::string& type = u.models[i].type_name;
            EXPECT_EQ(orders_left_of(gs, unit, i), type == name ? count : type == "Cadian Commander" ? 1 : 0) << type;
        }
    }
}

// ==== What issues, widens and reads them: datasheet and wargear abilities ====

TEST(AR_GrimDetermination, WithAnOfficerAShockedUnitKeepsItsOrdersAndIsATarget) {
    GameState gs = battle({am("krieg_command_squad", 30.0f), am("cadian_shock_troops", 10.0f)});
    const UnitId squad = place(gs, "Lord Commissar", 30, 12);
    affect(gs, squad, kMove);
    unit_at(gs, squad).battle_shocked = true;
    std::vector<GameEvent> events;
    detail::orders_after_battle_shock(gs, unit_at(gs, squad), events);
    EXPECT_EQ(orders_of(gs, squad), just(kMove));
    EXPECT_TRUE(record_shocked_target(gs, unit_at(gs, squad)));
    // The Lord Commissar gone: no OFFICER.
    Unit& u = unit_at(gs, squad);
    std::erase_if(u.models, [](const Model& m) { return m.type_name == "Lord Commissar"; });
    EXPECT_FALSE(record_shocked_target(gs, u));
    detail::orders_after_battle_shock(gs, u, events);
    EXPECT_TRUE(orders_of(gs, squad).empty());
}

TEST(AR_IndependentOperatives, AnOrderLastsUntilAnotherOne) {
    Company c = company("Combined Arms", am("cadian_castellan", 30.0f), "Cadian Castellan", {with_type(am("cadian_recon_squad", 40.0f), "Recon Trooper w/ Vox-caster")});
    const UnitId recon = place(c.gs, "Recon Sergeant", 34, 12);
    start_game_paced(c.gs);
    start_issuing(c.gs, c.officer);
    issue(c.gs, kAim, recon);
    issue(c.gs, kAim, c.troops);
    drive(c.gs, [](const GameState& g) { return command_rules(g, 2); });
    EXPECT_EQ(orders_of(c.gs, recon), just(kAim));
    EXPECT_TRUE(orders_of(c.gs, c.troops).empty());
}

TEST(AR_LordCastellan, TheUnitCreedLeadsCanHaveTwoOrders) {
    GameState gs = battle({am("cadian_shock_troops", 20.0f), attached(am("ursula_creed", 30.0f), 0), am("kasrkin", 10.0f)});
    const UnitId led = place(gs, "Ursula Creed", 30, 12);
    const UnitId other = place(gs, "Kasrkin Trooper", 30, 7);
    place(gs, "Termagants", 20, 40, Side::B);
    start_game_paced(gs);
    start_issuing(gs, led);
    issue(gs, kMove, led);
    issue(gs, kAim, led);
    EXPECT_EQ(orders_of(gs, led).size(), 2u);
    issue(gs, kDuty, other);
    EXPECT_EQ(orders_of(gs, other), just(kDuty));
}

TEST(AR_CommandRod, TheUnitTheBearerLeadsCanHaveTwoOrders) {
    Json squad = am("militarum_tempestus_command_squad", 30.0f);
    for (Json& g : squad.at("models")) {
        if (g.at("type") != "Tempestor Prime") continue;
        Json kept = Json::array();  // its Bolt pistol exchanged for a Command rod (no weapon)
        for (const Json& w : g.at("weapons")) {
            if (w != "Bolt pistol") kept.push_back(w);
        }
        g["weapons"] = kept;
    }
    GameState gs = battle({am("tempestus_scions", 20.0f), attached(squad, 0),
                           am("cadian_castellan", 40.0f)});
    const UnitId led = place(gs, "Tempestor Prime", 28, 8);
    const UnitId officer = place(gs, "Cadian Castellan", 30, 12);
    place(gs, "Termagants", 20, 40, Side::B);
    start_game_paced(gs);
    start_issuing(gs, officer);
    issue(gs, kMove, led);
    issue(gs, kAim, led);
    EXPECT_EQ(orders_of(gs, led).size(), 2u);
}

TEST(AR_MechanisedSpearhead, ARegimentDisembarkingNearGravesGetsAnUncountedOrder) {
    Json troops = am("cadian_shock_troops", 20.0f);
    troops["embarked_in"] = 2;
    troops.erase("formation");
    GameState gs = battle({am("commissar_graves", 30.0f), troops, am("chimera", 40.0f)});
    const UnitId graves = place(gs, "Commissar Graves", 22, 12);
    place(gs, "Chimera", 27, 12);
    place(gs, "Termagants", 20, 40, Side::B);
    const UnitId riders = gs.embarked.front().unit.id;
    start_game_paced(gs);
    drive(gs, [](const GameState& g) { return deciding<decision::MoveUnits>(g, Side::A); });
    const int left = orders_left_of(gs, graves);
    const GameState before = gs;
    const auto disembark = [&](GameState& g) {
        paced(g, action::StartDisembark{riders, DisembarkMode::Tactical});
        const std::optional<action::DeployUnit> spot = propose_disembark(g, riders, DisembarkMode::Tactical);
        ASSERT_TRUE(spot.has_value());
        paced(g, *spot);
    };
    disembark(gs);
    ASSERT_TRUE(window_pending(gs)) << describe(gs, *gs.pending);
    EXPECT_EQ(window_info(gs)->timing, WindowTiming::AfterSetUp);
    const std::optional<action::UseRule> use = offered(gs, "Mechanised Spearhead", graves);
    ASSERT_TRUE(use.has_value());
    paced(gs, *use);
    ASSERT_TRUE(issuing(gs));
    EXPECT_TRUE(offers(gs, kMove, riders));
    EXPECT_FALSE(offers(gs, kAim, riders));  // Graves' own Orders alone
    issue(gs, kMove, riders);
    EXPECT_EQ(orders_of(gs, riders), just(kMove));
    EXPECT_FALSE(issuing(gs));
    EXPECT_EQ(orders_left_of(gs, graves), left);  // regardless of how many it has issued
    // The TRANSPORT more than 6" from Graves.
    GameState far = before;
    row_at(unit_at(far, graves), 2, 12);
    disembark(far);
    EXPECT_FALSE(window_pending(far) && offered(far, "Mechanised Spearhead", graves).has_value());
}

TEST(AR_RearmReloadFire, AnOrderedStationaryBatterysHeavyWeaponsHaveSustainedHits) {
    GameState gs = battle({am("field_ordnance_battery", 30.0f), am("cadian_castellan", 10.0f)});
    const Unit& first = unit_with(gs, Side::A, "Ordnance Team w/ Malleus rocket launcher");
    const UnitId battery = first.id;
    const Model m = first.models.front();
    const auto heavy = std::find_if(m.weapons.begin(), m.weapons.end(), [](const Weapon& w) {
        return std::any_of(w.profiles.front().abilities.begin(), w.profiles.front().abilities.end(),
                           [](const WeaponAbility& a) { return std::holds_alternative<ability::Heavy>(a); });
    });
    ASSERT_NE(heavy, m.weapons.end());
    const auto sustained = [&](const GameState& g) {
        const Unit& u = unit_at(g, battery);
        return weapon_abilities(g, u, u.models.front(), heavy->profiles.front()).has<ability::SustainedHits>();
    };
    EXPECT_FALSE(sustained(gs));
    affect(gs, battery, kAim);
    EXPECT_FALSE(sustained(gs));
    unit_at(gs, battery).turn_flags.remained_stationary = true;
    EXPECT_TRUE(sustained(gs));
}

TEST(AR_WarriorElite, TheKasrkinSelectAnOrderOfTheirOwnInAddition) {
    Company c = company();
    place(c.gs, "Kasrkin Trooper", 34, 14);
    start_game_paced(c.gs);
    start_issuing(c.gs, c.officer);
    issue(c.gs, kMove, c.kasrkin);
    stop_issuing(c.gs);
    drive(c.gs, [](const GameState& g) { return phase_start(g, Phase::Movement); });
    const std::optional<action::UseRule> use = offered(c.gs, "Warrior Elite", c.kasrkin);
    ASSERT_TRUE(use.has_value());
    paced(c.gs, *use);
    ASSERT_TRUE(issuing(c.gs));
    EXPECT_EQ(labels(c.gs).size(), 7u);
    issue(c.gs, kAim, c.kasrkin);
    EXPECT_EQ(orders_of(c.gs, c.kasrkin).size(), 2u);
    // Once per battle round.
    drive(c.gs, [](const GameState& g) { return phase_of(g.flow.stage) == Phase::Shooting; });
    EXPECT_FALSE(offered(c.gs, "Warrior Elite", c.kasrkin).has_value());
}

TEST(AR_MasterVox, TheOfficerOfItsUnitIssuesOrdersToTwentyFourInches) {
    Json squad = am("cadian_command_squad", 30.0f);
    GameState gs = battle({squad, am("kasrkin", 10.0f), am("cadian_shock_troops", 20.0f)});
    const UnitId near = place(gs, "Shock Trooper Sergeant", 40, 8);
    const UnitId command = place(gs, "Cadian Commander", 40, 12);
    const UnitId far = place(gs, "Kasrkin Trooper", 15, 12);
    place(gs, "Termagants", 20, 40, Side::B);
    ASSERT_TRUE(std::any_of(unit_at(gs, command).models.begin(), unit_at(gs, command).models.end(),
                            [](const Model& m) { return m.type_name == "Cadian Veteran Guardsman w/ Master vox"; }));
    start_game_paced(gs);
    GameState mute = gs;
    std::erase_if(unit_at(mute, command).models,
                  [](const Model& m) { return m.type_name == "Cadian Veteran Guardsman w/ Master vox"; });
    start_issuing(gs, command);
    EXPECT_TRUE(offers(gs, kMove, far));
    start_issuing(mute, command);
    EXPECT_FALSE(offers(mute, kMove, far));  // 6" without it
    EXPECT_TRUE(offers(mute, kMove, near));
}

TEST(AR_ServoScribes, OncePerBattleTheLordCommissarIssuesOneMore) {
    GameState gs = battle({am("krieg_command_squad", 30.0f), am("cadian_shock_troops", 10.0f)});
    const UnitId squad = place(gs, "Lord Commissar", 30, 12);
    const UnitId troops = place(gs, "Shock Trooper Sergeant", 30, 8);
    place(gs, "Termagants", 20, 40, Side::B);
    ASSERT_TRUE(find_record(gs, "Servo-scribes").has_value());
    start_game_paced(gs);
    start_issuing(gs, squad);
    issue(gs, kMove, troops);
    ASSERT_TRUE(issuing(gs));  // one additional
    issue(gs, kAim, troops);
    EXPECT_FALSE(issuing(gs));
    // Spent for the battle.
    drive(gs, [](const GameState& g) { return command_rules(g, 2); });
    paced(gs, offered(gs, "Voice Of Command", squad).value());
    issue(gs, kMove, troops);
    EXPECT_FALSE(issuing(gs));
}

TEST(AR_VoxRelayBeacon, OfficersReachARegimentNearTheTokenUntilAnEnemyIsNearIt) {
    Company c = company("Combined Arms", am("cadian_castellan", 30.0f), "Cadian Castellan", {with_type(am("cadian_recon_squad", 40.0f), "Recon Trooper w/ Vox-caster")});
    const UnitId recon = place(c.gs, "Recon Sergeant", 45, 12);
    start_game_paced(c.gs);
    drive(c.gs, [&](const GameState& g) { return window_pending(g) && offered(g, "Vox-relay beacon", recon).has_value(); });
    paced(c.gs, *offered(c.gs, "Vox-relay beacon", recon));
    ASSERT_TRUE(deciding<decision::PlaceMarker>(c.gs, Side::A)) << describe(c.gs, *c.gs.pending);
    // Not in the opponent's deployment zone.
    EXPECT_FALSE(refusal(c.gs, Side::A, action::PlaceMarker{wh40k::test::at(8, 42)}).empty());
    paced(c.gs, action::PlaceMarker{wh40k::test::at(8, 14)});
    ASSERT_EQ(c.gs.markers.size(), 1u);
    start_issuing(c.gs, c.officer);
    EXPECT_TRUE(offers(c.gs, kMove, c.kasrkin));  // within 6" of the token
    issue(c.gs, kMove, c.kasrkin);
    stop_issuing(c.gs);
    // An enemy unit within 1" of it at the end of a phase: removed.
    row_at(unit_with(c.gs, Side::B, "Termagants"), 8.5f, 15.5f, +1);
    drive(c.gs, [](const GameState& g) { return phase_of(g.flow.stage) == Phase::Shooting; });
    EXPECT_TRUE(c.gs.markers.empty());
}

// ==== Commissar Yarrick ====

struct Yarrick {
    GameState gs;
    UnitId yarrick;
    UnitId troops;
    UnitId kasrkin;
    UnitId gants;
};
// Yarrick with the Shock Troops and the Kasrkin within 6", and one ability of his three selected in the Command phase.
Yarrick yarrick(std::uint32_t option) {
    Yarrick y{battle({am("commissar_yarrick", 30.0f), am("cadian_shock_troops", 20.0f), am("kasrkin", 10.0f)}), {}, {}, {}, {}};
    y.yarrick = place(y.gs, "Commissar Yarrick", 30, 12);
    y.troops = place(y.gs, "Shock Trooper Sergeant", 30, 9);
    y.kasrkin = place(y.gs, "Kasrkin Trooper", 22, 12);
    y.gants = place(y.gs, "Termagants", 20, 40, Side::B);
    start_game_paced(y.gs);
    drive(y.gs, [](const GameState& g) { return command_rules(g); });
    paced(y.gs, offered(y.gs, "Hero of Hades Hive", y.yarrick).value());
    const auto* d = std::get_if<decision::ChooseRuleOption>(&y.gs.pending->kind);
    if (d == nullptr || d->options != 3u) throw std::logic_error("no choice of three abilities");
    paced(y.gs, action::ChooseRuleOption{option});
    return y;
}

TEST(AR_HeroOfHadesHive, OneAbilityUntilYourNextCommandPhase) {
    Yarrick y = yarrick(2);
    const std::uint32_t hero = record_index(y.gs, "Hero of Hades Hive");
    const auto kept = [&](const GameState& g) {
        return std::any_of(g.rule_effects.begin(), g.rule_effects.end(),
                           [&](const ActiveRuleEffect& x) { return x.record == hero && x.option == 2u; });
    };
    EXPECT_TRUE(kept(y.gs));
    drive(y.gs, [](const GameState& g) { return turn_of(g) == Side::B && phase_of(g.flow.stage) == Phase::Fight; });
    EXPECT_TRUE(kept(y.gs));
    drive(y.gs, [](const GameState& g) { return command_rules(g, 2); });
    EXPECT_FALSE(kept(y.gs));
}

TEST(AR_DecisiveCommand, TheNextOrderReachesTwelveInchesAndEveryUnitNearIts) {
    Yarrick y = yarrick(1);
    // The Shock Troops more than 6" and within 12" of Yarrick, the Kasrkin within 6" of them.
    row_at(unit_at(y.gs, y.troops), 40, 12);
    row_at(unit_at(y.gs, y.kasrkin), 40, 8);
    start_issuing(y.gs, y.yarrick);
    ASSERT_TRUE(offers(y.gs, kMove, y.troops));
    issue(y.gs, kMove, y.troops);
    EXPECT_EQ(orders_of(y.gs, y.troops), just(kMove));
    EXPECT_EQ(orders_of(y.gs, y.kasrkin), just(kMove));
    // The next one alone: Yarrick's second Order is within 6" only.
    EXPECT_FALSE(offers(y.gs, kAim, y.troops));
    // Not selected: 6".
    Yarrick other = yarrick(2);
    row_at(unit_at(other.gs, other.troops), 40, 12);
    start_issuing(other.gs, other.yarrick);
    EXPECT_FALSE(offers(other.gs, kMove, other.troops));
}

TEST(AR_InspiringHero, FriendlyAstraMilitarumUnitsNearbyRerollTheirTests) {
    Yarrick y = yarrick(2);
    const auto auras = [](const GameState& g) {
        std::size_t n = 0;
        for (const AuraInPlay& a : auras_in_play(g)) n += g.army_rules->records[a.record].key.name == "Inspiring Hero (Aura)" ? 1 : 0;
        return n;
    };
    EXPECT_TRUE(record_leadership_reroll(y.gs, unit_at(y.gs, y.troops)));
    EXPECT_TRUE(record_leadership_reroll(y.gs, unit_at(y.gs, y.troops), true));
    const Yarrick other = yarrick(1);
    EXPECT_FALSE(record_leadership_reroll(other.gs, unit_at(other.gs, other.troops)));
    EXPECT_GE(auras(y.gs), 1u);
    row_at(unit_at(y.gs, y.troops), 50, 12);
    EXPECT_FALSE(record_leadership_reroll(y.gs, unit_at(y.gs, y.troops)));
}

// Counterstrategist at the end of side B's Movement phase: the Termagants have moved to within 8" of Yarrick.
std::optional<action::UseRule> counter(Yarrick& y, float gap_y = 19.0f) {
    drive(y.gs, [](const GameState& g) { return turn_of(g) == Side::B && deciding<decision::MoveUnits>(g, Side::B); });
    Unit& g = unit_at(y.gs, y.gants);
    row_at(g, 28, gap_y, +1);
    g.turn_flags.made_normal_move = true;
    drive(y.gs, [](const GameState& s) {
        return phase_of(s.flow.stage) != Phase::Movement ||
               (window_pending(s) && window_info(s)->timing == WindowTiming::EndOfPhase && s.pending->side == Side::A);
    });
    return offered(y.gs, "Counterstrategist", y.yarrick);
}

// The rule used on the Termagants and the Shock Troops, then its option.
void strike(Yarrick& y, const action::UseRule& use, std::uint32_t option) {
    paced(y.gs, use);
    ASSERT_TRUE(deciding<decision::SelectRuleTargets>(y.gs, Side::A)) << describe(y.gs, *y.gs.pending);
    EXPECT_EQ(std::get<decision::SelectRuleTargets>(y.gs.pending->kind).candidates, std::vector<UnitId>{y.gants});
    paced(y.gs, action::SelectRuleTargets{{y.gants}});
    ASSERT_TRUE(deciding<decision::SelectRuleTargets>(y.gs, Side::A)) << describe(y.gs, *y.gs.pending);
    EXPECT_EQ(std::get<decision::SelectRuleTargets>(y.gs.pending->kind).candidates, (std::vector<UnitId>{y.troops, y.kasrkin}));
    paced(y.gs, action::SelectRuleTargets{{y.troops}});
    ASSERT_TRUE(deciding<decision::ChooseRuleOption>(y.gs, Side::A)) << describe(y.gs, *y.gs.pending);
    EXPECT_EQ(Json(y.gs).get<GameState>(), y.gs);
    paced(y.gs, action::ChooseRuleOption{option});
}

TEST(AR_Counterstrategist, TheRegimentUnitMakesANormalMove) {
    Yarrick y = yarrick(0);
    const auto use = counter(y);
    ASSERT_TRUE(use.has_value());
    strike(y, *use, 0);
    ASSERT_TRUE(std::holds_alternative<decision::RollDice>(y.gs.pending->kind)) << describe(y.gs, *y.gs.pending);
    ScriptedDice dice{std::vector<int>{4}};
    apply_action_paced(y.gs, Side::A, neutral(y.gs), dice);
    ASSERT_TRUE(y.gs.flow.move.has_value());
    EXPECT_EQ(y.gs.flow.move->unit, y.troops);
    EXPECT_EQ(y.gs.flow.move->type, MoveType::Normal);
}

TEST(AR_Counterstrategist, OrShootsAtThatEnemyUnitHittingOnUnmodifiedSixesOnly) {
    Yarrick y = yarrick(0);
    const auto use = counter(y);
    ASSERT_TRUE(use.has_value());
    strike(y, *use, 1);
    ASSERT_TRUE(deciding<decision::RuleShoot>(y.gs, Side::A)) << describe(y.gs, *y.gs.pending);
    const Unit& troops = unit_at(y.gs, y.troops);
    const Unit& gants = unit_at(y.gs, y.gants);
    ASSERT_TRUE(y.gs.flow.rule_shooter.has_value());
    EXPECT_TRUE(y.gs.flow.rule_shooter->hits_on_sixes);
    EXPECT_EQ(Json(y.gs).get<GameState>(), y.gs);
    const Model& m = *std::find_if(troops.models.begin(), troops.models.end(), [](const Model& x) { return x.type_name == "Shock Trooper"; });
    const std::string gun = weapon_named(m, WeaponKind::Ranged);
    action::Shoot shoot;
    shoot.unit = y.troops;
    shoot.type = ShootingType::Normal;
    shoot.shots = {ShotDeclaration{m.id, weapon_index(m, gun), 0, gants.id}};
    paced(y.gs, shoot);
    drive(y.gs, [](const GameState& g) {
        const auto* r = g.pending ? std::get_if<decision::RollDice>(&g.pending->kind) : nullptr;
        return r != nullptr && r->roll == RollKind::Hit;
    });
    ASSERT_TRUE(y.gs.flow.attack.has_value());
    EXPECT_TRUE(y.gs.flow.attack->context.hits_on_sixes);
    EXPECT_EQ(Json(y.gs).get<GameState>(), y.gs);
    const auto n = static_cast<std::size_t>(roll_dice_info(y.gs)->dice);
    std::vector<int> rolls(n, 5);
    rolls.front() = 6;
    ScriptedDice dice{rolls};
    const auto events = apply_action_paced(y.gs, Side::A, neutral(y.gs), dice);
    int hits = 0;
    for (const auto& h : wh40k::test::events_of<event::HitRollsMade>(events)) {
        for (const HitRoll& r : h.rolls.rolls) hits += r.outcome == HitOutcome::Fail ? 0 : 1;
    }
    EXPECT_EQ(hits, 1);
}

TEST(AR_Counterstrategist, OrMakesASurgeMove) {
    Yarrick y = yarrick(0);
    const auto use = counter(y);
    ASSERT_TRUE(use.has_value());
    strike(y, *use, 2);
    ASSERT_TRUE(deciding<decision::SurgeMove>(y.gs, Side::A)) << describe(y.gs, *y.gs.pending);
    EXPECT_EQ(Json(y.gs).get<GameState>(), y.gs);
    paced(y.gs, action::StartSurgeMove{y.troops, y.gants});
    ScriptedDice dice{std::vector<int>{4}};
    apply_action_paced(y.gs, Side::A, neutral(y.gs), dice);
    ASSERT_TRUE(y.gs.flow.move.has_value());
    EXPECT_EQ(y.gs.flow.move->unit, y.troops);
    EXPECT_EQ(y.gs.flow.move->type, MoveType::Surge);
}

TEST(AR_Counterstrategist, OnlyWithAnEnemyNearAndARegimentThatHasNotActed) {
    Yarrick far = yarrick(0);
    EXPECT_FALSE(counter(far, 38.0f).has_value());
    Yarrick other = yarrick(1);  // not the ability selected
    EXPECT_FALSE(counter(other).has_value());
    // A REGIMENT unit targeted with Fire Overwatch this phase isn't selected.
    Yarrick y = yarrick(0);
    const auto use = counter(y);
    ASSERT_TRUE(use.has_value());
    unit_at(y.gs, y.kasrkin).phase_flags.stratagems = {"FireOverwatch"};
    paced(y.gs, *use);
    paced(y.gs, action::SelectRuleTargets{{y.gants}});
    // The Shock Troops alone are left.
    EXPECT_TRUE(deciding<decision::ChooseRuleOption>(y.gs, Side::A) ||
                std::get<decision::SelectRuleTargets>(y.gs.pending->kind).candidates == std::vector<UnitId>{y.troops});
}

// ==== Detachment rules ====

TEST(AR_AbsolutistPrinciples, CommissarsIssueTakeAimAndOneOrderToAnAbhumanUnit) {
    GameState gs = battle({am("commissar", 30.0f), am("cadian_shock_troops", 20.0f), am("ogryn_squad", 10.0f)}, {termagants()},
                          "Abhuman Auxiliaries");
    const UnitId commissar = place(gs, "Commissar", 30, 12);
    const UnitId troops = place(gs, "Shock Trooper Sergeant", 30, 8);
    const UnitId ogryns = place(gs, "Ogryn", 20, 12);
    place(gs, "Termagants", 20, 40, Side::B);
    EXPECT_TRUE(has_keyword(unit_at(gs, ogryns), "Abhuman"));
    EXPECT_FALSE(has_keyword(unit_at(gs, troops), "Abhuman"));
    start_game_paced(gs);
    start_issuing(gs, commissar);
    EXPECT_TRUE(offers(gs, kAim, troops));
    EXPECT_TRUE(offers(gs, kDuty, troops));
    EXPECT_FALSE(offers(gs, kMove, troops));
    EXPECT_TRUE(offers(gs, kDuty, ogryns));
    issue(gs, kAim, troops);
    ASSERT_TRUE(issuing(gs));  // one more, to an ABHUMAN unit
    EXPECT_FALSE(offers(gs, kDuty, troops));
    issue(gs, kDuty, ogryns);
    EXPECT_FALSE(issuing(gs));
}

// The units whose rule of `record` an enemy unit's move ending triggers.
std::vector<UnitId> movers(const GameState& gs, UnitId mover, MoveType move, std::uint32_t record) {
    detail::Trigger t;
    t.kind = RecordTrigger::EndsMove;
    t.unit = mover;
    t.move = move;
    std::vector<UnitId> out;
    for (const TriggeredRule& r : detail::triggered_rules(gs, t)) {
        if (r.record == record && r.unit) out.push_back(*r.unit);
    }
    return out;
}

TEST(AR_SquadronCommand, OfficersOrderSquadronsAndOnMySignalMovesAfterAnEnemyMove) {
    GameState gs = battle({am("cadian_castellan", 30.0f), am("leman_russ_battle_tank", 20.0f), am("scout_sentinels", 10.0f)},
                          {termagants()}, "Armoured Infantry");
    const UnitId officer = place(gs, "Cadian Castellan", 30, 12);
    const UnitId tank = place(gs, "Leman Russ Battle Tank", 36, 12);
    const UnitId sentinels = place(gs, "Scout Sentinel", 22, 14);
    const UnitId gants = place(gs, "Termagants", 20, 40, Side::B);
    start_game_paced(gs);
    // The detachment's Keywords rule (M208's record) gives ARMOURED SKIRMISHER: here the Sentinels have it.
    unit_at(gs, sentinels).keywords.push_back("Armoured Skirmisher");
    start_issuing(gs, officer);
    EXPECT_TRUE(offers(gs, kMove, tank));
    EXPECT_FALSE(offers(gs, "On My Signal", tank));
    ASSERT_TRUE(offers(gs, "On My Signal", sentinels));
    issue(gs, "On My Signal", sentinels);
    EXPECT_EQ(orders_of(gs, sentinels), just("On My Signal"));
    stop_issuing(gs);
    // An enemy unit ends a Normal move within 8" of them.
    drive(gs, [](const GameState& g) { return turn_of(g) == Side::B && deciding<decision::MoveUnits>(g, Side::B); });
    row_at(unit_at(gs, gants), 22, 20, +1);
    const std::uint32_t r = record_index(gs, "Squadron Command");
    EXPECT_EQ(movers(gs, gants, MoveType::Normal, r), std::vector<UnitId>{sentinels});
    row_at(unit_at(gs, gants), 22, 30, +1);
    EXPECT_TRUE(movers(gs, gants, MoveType::Normal, r).empty());
    row_at(unit_at(gs, gants), 22, 20, +1);
    EXPECT_TRUE(movers(gs, gants, MoveType::FallBack, r).empty());
}

TEST(AR_RuthlessDiscipline, OneMoreOrderAndOrderedUnitsRerollHitRollsOfOne) {
    Company c = company("Grizzled Company");
    EXPECT_EQ(orders_left_of(c.gs, c.officer), 3);
    Unit& gants = unit_with(c.gs, Side::B, "Termagants");
    const Unit& troops = unit_at(c.gs, c.troops);
    const Model m = troops.models.back();
    row_below(gants, troops.models.front(), 3.0f);
    const std::string gun = weapon_named(m, WeaponKind::Ranged);
    const std::uint32_t r = record_index(c.gs, "Ruthless Discipline");
    EXPECT_FALSE(rolls_with(attack_profile(c.gs, m, gun, gants, kShooting), r));
    affect(c.gs, c.troops, kDuty);
    EXPECT_TRUE(rolls_with(attack_profile(c.gs, m, gun, *c.gs.find_unit(gants.id), kShooting), r));
    // The Command Squads' OFFICER models too (by type).
    GameState gs = battle({am("krieg_command_squad", 30.0f)}, {termagants()}, "Grizzled Company");
    const Unit& squad = unit_with(gs, Side::A, "Lord Commissar");
    for (const Model& x : squad.models) {
        const int servo = 1;  // Servo-scribes: one more, once per battle
        EXPECT_EQ(orders_left(gs, squad, x), x.type_name == "Lord Commissar" ? 2 + servo : 0) << x.type_name;
    }
}

// ==== Enhancements ====

Json castellan_with(const std::string& enhancement, const std::string& detachment) {
    return bearing(am("cadian_castellan", 30.0f), enhancement, "Cadian Castellan", detachment);
}

TEST(AR_ExemplaryOfficer, AnOrderToItsOwnUnitGoesToTwoPlatoonsNearIt) {
    // Attached to the Shock Troops: its own unit is a REGIMENT one.
    GameState gs = battle({am("cadian_shock_troops", 20.0f), attached(castellan_with("Exemplary Officer", "Armoured Infantry"), 0),
                           am("catachan_jungle_fighters", 40.0f), am("kasrkin", 50.0f), am("cadian_command_squad", 10.0f)},
                          {termagants()}, "Armoured Infantry");
    const UnitId own = place(gs, "Cadian Castellan", 30, 12);
    const UnitId jungle = place(gs, "Jungle Fighter", 30, 8);
    const UnitId kasrkin = place(gs, "Kasrkin Trooper", 22, 12);
    const UnitId squad = place(gs, "Cadian Commander", 30, 14.5f);
    place(gs, "Termagants", 20, 40, Side::B);
    start_game_paced(gs);
    start_issuing(gs, own);
    issue(gs, kAim, kasrkin);  // not its own unit: no other unit
    ASSERT_TRUE(issuing(gs)) << describe(gs, *gs.pending);
    issue(gs, kMove, own);
    ASSERT_TRUE(deciding<decision::SelectRuleTargets>(gs, Side::A)) << describe(gs, *gs.pending);
    const auto& d = std::get<decision::SelectRuleTargets>(gs.pending->kind);
    // PLATOON units, a Command Squad (no REGIMENT) included.
    EXPECT_EQ(d.candidates, (std::vector<UnitId>{jungle, squad}));
    EXPECT_EQ(d.count, 2);
    paced(gs, action::SelectRuleTargets{{jungle, squad}});
    EXPECT_EQ(orders_of(gs, jungle), just(kMove));
    EXPECT_EQ(orders_of(gs, squad), just(kMove));
    EXPECT_EQ(orders_of(gs, kasrkin), just(kAim));
}

TEST(AR_BombastClassVoxArray, WithAMasterVoxTheOrderGoesToThreeRegiments) {
    const Json squad = bearing(with_type(am("militarum_tempestus_command_squad", 30.0f), "Tempestus Scion w/ Master Vox"),
                               "Bombast-class Vox-array", "Tempestor Prime", "Bridgehead Strike");
    GameState gs = battle({squad, am("cadian_shock_troops", 20.0f), am("kasrkin", 10.0f), am("tempestus_scions", 40.0f)},
                          {termagants()}, "Bridgehead Strike");
    const UnitId command = place(gs, "Tempestor Prime", 30, 12);
    const UnitId troops = place(gs, "Shock Trooper Sergeant", 30, 8);
    const UnitId kasrkin = place(gs, "Kasrkin Trooper", 22, 12);
    const UnitId scions = place(gs, "Tempestor", 30, 15);
    place(gs, "Termagants", 20, 40, Side::B);
    start_game_paced(gs);
    GameState mute = gs;
    start_issuing(gs, command);
    issue(gs, kMove, troops);
    ASSERT_TRUE(deciding<decision::SelectRuleTargets>(gs, Side::A)) << describe(gs, *gs.pending);
    const auto& d = std::get<decision::SelectRuleTargets>(gs.pending->kind);
    EXPECT_EQ(d.candidates, (std::vector<UnitId>{kasrkin, scions}));
    EXPECT_EQ(d.count, 2);
    paced(gs, action::SelectRuleTargets{{kasrkin, scions}});
    EXPECT_EQ(orders_of(gs, scions), just(kMove));
    // Without the Master Vox: one unit.
    std::erase_if(unit_at(mute, command).models, [](const Model& m) { return m.type_name == "Tempestus Scion w/ Master Vox"; });
    start_issuing(mute, command);
    issue(mute, kMove, troops);
    EXPECT_FALSE(deciding<decision::SelectRuleTargets>(mute, Side::A) &&
                 std::get<decision::SelectRuleTargets>(mute.pending->kind).or_none);
    EXPECT_TRUE(orders_of(mute, scions).empty());
}

TEST(AR_GrandStrategist, OneAdditionalOrderInItsCommandPhase) {
    Company c = company("Combined Arms", castellan_with("Grand Strategist", "Combined Arms"));
    start_game_paced(c.gs);
    start_issuing(c.gs, c.officer);
    for (int i = 0; i < 3; ++i) {
        ASSERT_TRUE(issuing(c.gs)) << i;
        issue(c.gs, i == 1 ? kAim : kMove, c.troops);
    }
    EXPECT_FALSE(issuing(c.gs));
}

// With Absolutist Principles too (a detachment rule's own allowance for ABHUMAN units), the additional Order is of the
// number its datasheet gives: a Commissar's to a REGIMENT unit.
TEST(AR_GrandStrategist, TheAdditionalOrderIsOfTheDatasheetsNumber) {
    const std::vector<Json> units{bearing(am("commissar", 30.0f), "Grand Strategist", "Commissar", "Combined Arms"),
                                  am("cadian_shock_troops", 20.0f), am("ogryn_squad", 10.0f)};
    Json scenario = battle_json(units);
    ArmyList list = list_with(units, "Combined Arms");
    list.roster->detachments = {"Combined Arms", "Abhuman Auxiliaries"};
    add_army_rules(scenario, list, tyranids_strike_force(), factions().all, factions().resolve);
    GameState gs = build(scenario);
    const UnitId commissar = place(gs, "Commissar", 30, 12);
    const UnitId troops = place(gs, "Shock Trooper Sergeant", 30, 8);
    const UnitId ogryns = place(gs, "Ogryn", 20, 12);
    place(gs, "Termagants", 20, 40, Side::B);
    start_game_paced(gs);
    start_issuing(gs, commissar);
    issue(gs, kDuty, troops);
    ASSERT_TRUE(issuing(gs));
    EXPECT_TRUE(offers(gs, kAim, troops));
    issue(gs, kDuty, ogryns);
    ASSERT_TRUE(issuing(gs));
    EXPECT_TRUE(offers(gs, kAim, troops));
    EXPECT_FALSE(offers(gs, kDuty, ogryns));
}

TEST(AR_ReactiveCommand, AnEnemySetUpWithinEightInchesOfTheBearersUnitGivesAnOrder) {
    GameState gs = battle({am("cadian_shock_troops", 20.0f), attached(castellan_with("Reactive Command", "Combined Arms"), 0)});
    const UnitId led = place(gs, "Cadian Castellan", 30, 12);
    const UnitId gants = place(gs, "Termagants", 30, 21, Side::B);
    const std::uint32_t r = record_index(gs, "Reactive Command");
    detail::Trigger t;
    t.kind = RecordTrigger::SetUp;
    t.unit = gants;
    t.how = RecordSetUp::Reserves;
    const auto heard = [&] { return !triggered_effects(gs, t, r).empty(); };
    // The unit's nearest model counts, not the bearer's own place.
    Unit& u = unit_at(gs, led);
    Model& bearer = *std::find_if(u.models.begin(), u.models.end(), [](const Model& m) { return m.type_name == "Cadian Castellan"; });
    bearer.position = wh40k::test::at(30, 6);
    EXPECT_TRUE(heard());
    row_at(unit_with(gs, Side::B, "Termagants"), 30, 30);
    EXPECT_FALSE(heard());
}

TEST(AR_AbhumanDetail, TheCommissarOrdersOgryns) {
    const Json commissar = bearing(am("commissar", 30.0f), "Abhuman Detail", "Commissar", "Grizzled Company");
    GameState gs = battle({commissar, am("ogryn_squad", 10.0f)}, {termagants()}, "Grizzled Company");
    const UnitId officer = place(gs, "Commissar", 30, 12);
    const UnitId ogryns = place(gs, "Ogryn", 30, 8);
    place(gs, "Termagants", 20, 40, Side::B);
    start_game_paced(gs);
    start_issuing(gs, officer);
    EXPECT_TRUE(offers(gs, kDuty, ogryns));
    EXPECT_FALSE(offers(gs, kMove, ogryns));  // a Commissar's two Orders
}

TEST(AR_AquilanEye, TheBearerIssuesTargetWeakSpot) {
    Company c = company("Grizzled Company", castellan_with("Aquilan Eye", "Grizzled Company"), "Cadian Castellan",
                        {am("commissar", 50.0f)});
    const UnitId other = place(c.gs, "Commissar", 34, 12);
    start_game_paced(c.gs);
    GameState commissar = c.gs;
    start_issuing(c.gs, c.officer);
    EXPECT_TRUE(offers(c.gs, "Target Weak Spot", c.troops));
    issue(c.gs, "Target Weak Spot", c.troops);
    start_issuing(commissar, other);
    EXPECT_FALSE(offers(commissar, "Target Weak Spot", c.troops));  // the bearer's alone
    Unit& gants = unit_with(c.gs, Side::B, "Termagants");
    const Unit& troops = unit_at(c.gs, c.troops);
    const Model m = troops.models.front();
    const std::string gun = weapon_named(m, WeaponKind::Ranged);
    row_below(gants, m, 5.0f);
    const int near = attack_profile(c.gs, m, gun, gants, kShooting).armour_penetration;
    EXPECT_EQ(near, weapon_of(m, gun).armour_penetration - 1);
}

TEST(AR_LaudHailer, TwelveInches) {
    Company c = company("Grizzled Company", castellan_with("Laud Hailer", "Grizzled Company"));
    row_at(unit_at(c.gs, c.troops), 40, 12);
    start_game_paced(c.gs);
    start_issuing(c.gs, c.officer);
    EXPECT_TRUE(offers(c.gs, kMove, c.troops));
    EXPECT_FALSE(offers(c.gs, kMove, c.kasrkin));
}

TEST(AR_SpecOpsVeteran, MoveToTheShadowsGivesTheBenefitOfCover) {
    Company c = company("Grizzled Company", castellan_with("Spec Ops Veteran", "Grizzled Company"));
    start_game_paced(c.gs);
    start_issuing(c.gs, c.officer);
    EXPECT_FALSE(record_cover(c.gs, unit_at(c.gs, c.troops)));
    issue(c.gs, "Move to the Shadows", c.troops);
    EXPECT_TRUE(record_cover(c.gs, unit_at(c.gs, c.troops)));
}

TEST(AR_CalmUnderFire, OncePerTurnAnotherSquadronHasTheOrderToo) {
    const Json commander = bearing(am("leman_russ_commander", 30.0f), "Calm Under Fire", "Leman Russ Commander", "Hammer of the Emperor");
    GameState gs = battle({am("lord_solar_leontus", 10.0f), commander, am("leman_russ_battle_tank", 20.0f), am("hellhound", 40.0f)},
                          {termagants()}, "Hammer of the Emperor");
    const std::uint32_t r = record_index(gs, "Calm Under Fire");
    const UnitId officer = place(gs, "Leman Russ Commander", 30, 12);
    const UnitId tank = place(gs, "Leman Russ Battle Tank", 24, 12);
    const UnitId hound = place(gs, "Hellhound", 37, 12);
    // The Leman Russ Commander's own Orders line is M209's: Lord Solar Leontus' allowance is lent to it here, and the block
    // is read as an Order has been issued to the tank.
    ArmyRulesState rules = *gs.army_rules;
    for (RecordAttachment& a : rules.attachments) {
        const std::vector<RecordEffect>& fx = rules.records[a.record].effects;
        const bool allowance = std::any_of(fx.begin(), fx.end(), [](const RecordEffect& e) {
            return std::any_of(e.blocks.begin(), e.blocks.end(), [](const RecordBlock& b) {
                const auto* o = std::get_if<RecordOrders>(&b);
                return o != nullptr && o->kind == OrderBlockKind::Allowance;
            });
        });
        if (allowance) {
            a.unit = officer;
            a.models = {unit_at(gs, officer).models.front().id};
        }
    }
    gs.army_rules = std::move(rules);
    RuleResolution res;
    res.rule.record = record_index(gs, "Voice Of Command");
    res.rule.side = Side::A;
    res.rule.unit = officer;
    res.order_unit = tank;
    res.order_officer = unit_at(gs, officer).models.front().id;
    res.order = kMove;
    const std::optional<OrderAlso> also = order_also(gs, res);
    ASSERT_TRUE(also.has_value());
    EXPECT_EQ(also->block.record, r);
    EXPECT_EQ(also->up_to, 1);
    EXPECT_TRUE(std::find(also->candidates.begin(), also->candidates.end(), hound) != also->candidates.end());
}

TEST(AR_StalwartsHonours, TheLedUnitHasTakeCoverWithEveryOrder) {
    GameState gs = battle({am("cadian_shock_troops", 20.0f), attached(castellan_with("Stalwart's Honours", "Siege Regiment"), 0)},
                          {termagants()}, "Siege Regiment");
    const UnitId led = place(gs, "Cadian Castellan", 30, 12);
    place(gs, "Termagants", 20, 40, Side::B);
    start_game_paced(gs);
    start_issuing(gs, led);
    issue(gs, kMove, led);
    const std::vector<std::string> got = orders_of(gs, led);
    EXPECT_EQ(std::set<std::string>(got.begin(), got.end()), (std::set<std::string>{kMove, kCover}));
}

TEST(AR_BattalionCommander, ATitanicCharacterIsAnOfficerWithVoiceOfCommandAndTwoOrders) {
    const Json tank = bearing(am("baneblade", 30.0f), "Battalion Commander", "Baneblade", "Steel Hammer");
    GameState gs = battle({tank, am("leman_russ_battle_tank", 20.0f), am("shadowsword", 50.0f), am("cadian_shock_troops", 10.0f)},
                          {termagants()}, "Steel Hammer");
    const UnitId bearer = place(gs, "Baneblade", 30, 12);
    const UnitId russ = place(gs, "Leman Russ Battle Tank", 24, 14);
    const UnitId sword = place(gs, "Shadowsword", 38, 12);
    const UnitId troops = place(gs, "Shock Trooper Sergeant", 30, 5);
    place(gs, "Termagants", 20, 40, Side::B);
    EXPECT_TRUE(model_has_keyword(unit_at(gs, bearer), unit_at(gs, bearer).models.front(), "Officer"));
    EXPECT_EQ(orders_left_of(gs, bearer), 2);
    start_game_paced(gs);
    start_issuing(gs, bearer);
    EXPECT_TRUE(offers(gs, kAim, russ));
    EXPECT_TRUE(offers(gs, kAim, sword));
    EXPECT_FALSE(offers(gs, kAim, troops));
    issue(gs, kAim, russ);
    issue(gs, kAim, sword);
    EXPECT_FALSE(issuing(gs));
}

// ==== Stratagems ====

TEST(AR_CoordinatedAction, OrdersAffectingOneUnitAffectTheOther) {
    Company c = company("Combined Arms", am("cadian_castellan", 30.0f), "Cadian Castellan", {am("leman_russ_battle_tank", 40.0f)});
    const UnitId tank = place(c.gs, "Leman Russ Battle Tank", 36, 8);
    start_game_paced(c.gs);
    start_issuing(c.gs, c.officer);
    issue(c.gs, kMove, c.troops);
    stop_issuing(c.gs);
    drive(c.gs, [](const GameState& g) { return phase_start(g, Phase::Movement); });
    c.gs.command_points = {5, 5};
    const std::vector<action::UseStratagem> uses = uses_of(c.gs, "COORDINATED ACTION");
    ASSERT_EQ(uses.size(), 1u);  // the Kasrkin have no SQUADRON unit within 6"
    EXPECT_EQ(uses.front().unit, std::optional<UnitId>(c.troops));
    EXPECT_EQ(uses.front().also, std::vector<UnitId>{tank});
    paced(c.gs, uses.front());
    EXPECT_EQ(orders_of(c.gs, tank), just(kMove));
    drive(c.gs, [](const GameState& g) { return phase_of(g.flow.stage) == Phase::Shooting; });
    EXPECT_TRUE(orders_of(c.gs, tank).empty());
}

TEST(AR_FlexibleCommand, AnyNumberOfOfficersOrderRegimentsAndSquadrons) {
    Company c = company("Combined Arms", am("cadian_castellan", 30.0f), "Cadian Castellan",
                        {am("krieg_command_squad", 40.0f), am("leman_russ_battle_tank", 50.0f)});
    const UnitId squad = place(c.gs, "Lord Commissar", 36, 14);
    const UnitId tank = place(c.gs, "Leman Russ Battle Tank", 36, 8);
    start_game_paced(c.gs);
    drive(c.gs, [](const GameState& g) { return command_rules(g); });
    c.gs.command_points = {5, 5};
    // Each OFFICER unit alone, or both: once each.
    const std::vector<action::UseStratagem> uses = uses_of(c.gs, "FLEXIBLE COMMAND");
    EXPECT_EQ(uses.size(), 3u);
    const auto both = std::find_if(uses.begin(), uses.end(), [](const action::UseStratagem& u) { return u.also.size() == 1; });
    ASSERT_NE(both, uses.end());
    paced(c.gs, *both);
    EXPECT_EQ(c.gs.command_points[0], 3);  // 2CP
    start_issuing(c.gs, squad);
    EXPECT_TRUE(offers(c.gs, kMove, tank));
    EXPECT_TRUE(offers(c.gs, kMove, c.troops));
    stop_issuing(c.gs);
    start_issuing(c.gs, c.officer);
    EXPECT_TRUE(offers(c.gs, kMove, tank));
}

TEST(AR_InspiredCommand, AnOfficerIssuesOneOrderInTheOpponentsCommandPhase) {
    Company c = company();
    start_game_paced(c.gs);
    drive(c.gs, [](const GameState& g) {
        return turn_of(g) == Side::B && phase_of(g.flow.stage) == Phase::Command && window_pending(g) && g.pending->side == Side::A &&
               window_info(g)->timing == WindowTiming::CommandAbilities;
    });
    c.gs.command_points = {5, 5};
    const auto use = use_on(c.gs, "INSPIRED COMMAND", c.officer);
    ASSERT_TRUE(use.has_value());
    paced(c.gs, *use);
    ASSERT_TRUE(issuing(c.gs));
    issue(c.gs, kCover, c.troops);
    EXPECT_FALSE(issuing(c.gs));
    EXPECT_EQ(orders_of(c.gs, c.troops), just(kCover));
}

TEST(AR_SnapToIt, AnOfficerIssuesOneOrderAtTheStartOfAnyPhase) {
    Company c = company("Grizzled Company");
    start_game_paced(c.gs);
    drive(c.gs, [](const GameState& g) { return turn_of(g) == Side::B && phase_start(g, Phase::Movement); });
    c.gs.command_points = {5, 5};
    const auto use = use_on(c.gs, "SNAP TO IT", c.officer);
    ASSERT_TRUE(use.has_value());
    paced(c.gs, *use);
    ASSERT_TRUE(issuing(c.gs));
    issue(c.gs, kCover, c.troops);
    EXPECT_FALSE(issuing(c.gs));
    EXPECT_EQ(orders_of(c.gs, c.troops), just(kCover));
}

// One objective, centred at (x, y).
void objective_under(GameState& gs, float x, float y) {
    Mission m;
    m.objectives.push_back(wh40k::test::objective_area("Centre", wh40k::test::at(x, y), 1.6f));
    gs.mission = m;
}

bool at_shoot_step(const GameState& g) { return turn_of(g) == Side::A && deciding<decision::Shoot>(g, Side::A); }

TEST(AR_MordianMinute, FirstRankFireGetsPlusOneStrength) {
    Company c = company("Grizzled Company");
    row_at(unit_with(c.gs, Side::B, "Termagants"), 30, 20, +1);
    start_game_paced(c.gs);
    start_issuing(c.gs, c.officer);
    issue(c.gs, kRank, c.troops);
    stop_issuing(c.gs);
    drive(c.gs, at_shoot_step);
    c.gs.command_points = {5, 5};
    EXPECT_FALSE(use_on(c.gs, "MORDIAN MINUTE", c.kasrkin).has_value());
    const auto use = use_on(c.gs, "MORDIAN MINUTE", c.troops);
    ASSERT_TRUE(use.has_value());
    const Model m = unit_at(c.gs, c.troops).models.back();
    const std::string gun = weapon_named(m, WeaponKind::Ranged);
    const Unit gants = unit_with(c.gs, Side::B, "Termagants");
    const int s = attack_profile(c.gs, m, gun, gants, kShooting).strength;
    paced(c.gs, *use);
    EXPECT_EQ(attack_profile(c.gs, m, gun, gants, kShooting).strength, s + 1);
}

TEST(AR_PurgingFire, AnOrderedUnitOnAnObjectiveHasLethalHits) {
    Company c = company("Grizzled Company");
    row_at(unit_with(c.gs, Side::B, "Termagants"), 30, 20, +1);
    objective_under(c.gs, 31, 9);
    start_game_paced(c.gs);
    start_issuing(c.gs, c.officer);
    issue(c.gs, kMove, c.troops);
    stop_issuing(c.gs);
    drive(c.gs, at_shoot_step);
    c.gs.command_points = {5, 5};
    EXPECT_FALSE(use_on(c.gs, "PURGING FIRE", c.kasrkin).has_value());  // no Order
    const auto use = use_on(c.gs, "PURGING FIRE", c.troops);
    ASSERT_TRUE(use.has_value());
    paced(c.gs, *use);
    const auto lethal = [&](const GameState& g) {
        const Unit& u = unit_at(g, c.troops);
        const Model& m = u.models.back();
        return weapon_abilities(g, u, m, weapon_of(m, weapon_named(m, WeaponKind::Ranged))).has<ability::LethalHits>();
    };
    EXPECT_TRUE(lethal(c.gs));
    c.gs.mission->objectives.clear();
    EXPECT_FALSE(lethal(c.gs));
}

TEST(AR_NoRetreat, ADutyAndHonourUnitSecuresItsObjective) {
    Company c = company("Grizzled Company");
    objective_under(c.gs, 31, 9);
    start_game_paced(c.gs);
    start_issuing(c.gs, c.officer);
    issue(c.gs, kDuty, c.troops);
    stop_issuing(c.gs);
    c.gs.command_points = {5, 5};
    ASSERT_TRUE(command_rules(c.gs)) << describe(c.gs, *c.gs.pending);
    const auto use = use_on(c.gs, "NO RETREAT!", c.troops);
    ASSERT_TRUE(use.has_value());
    EXPECT_FALSE(use_on(c.gs, "NO RETREAT!", c.kasrkin).has_value());
}

TEST(AR_VoxRelay, AnEmbarkedOfficerIssuesOrdersToTransportsAnywhere) {
    Json riders = am("kasrkin", 10.0f);  // a DEDICATED TRANSPORT needs its own (18.01)
    riders["embarked_in"] = 3;
    riders.erase("formation");
    Json castellan = am("cadian_castellan", 30.0f);
    castellan["embarked_in"] = 2;
    castellan.erase("formation");
    // Without the Chimera's own Mobile Command Vehicle (M209), which lets an embarked OFFICER issue Orders by itself.
    GameState gs = build(wh40k::test::without_records(
        battle_json({castellan, am("cadian_shock_troops", 20.0f), am("chimera", 40.0f), am("taurox", 50.0f), riders}, {termagants()},
                    "Mechanised Assault"),
        {"Mobile Command Vehicle"}));
    const UnitId chimera = place(gs, "Chimera", 28, 12);
    const UnitId troops = place(gs, "Shock Trooper Sergeant", 30, 8);
    const UnitId taurox = place(gs, "Taurox", 4, 12);
    place(gs, "Termagants", 20, 40, Side::B);
    const UnitId officer = gs.embarked.front().unit.id;
    start_game_paced(gs);
    gs.command_points = {5, 5};
    drive(gs, [](const GameState& g) { return command_rules(g); });
    const auto use = use_on(gs, "VOX-RELAY", officer);
    ASSERT_TRUE(use.has_value());
    EXPECT_EQ(uses_of(gs, "VOX-RELAY").size(), 1u);
    EXPECT_FALSE(offered(gs, "Voice Of Command", officer).has_value());
    paced(gs, *use);
    start_issuing(gs, officer);
    EXPECT_TRUE(offers(gs, kMove, troops));
    EXPECT_TRUE(offers(gs, kMove, chimera));
    EXPECT_TRUE(offers(gs, kMove, taurox));
}

TEST(AR_OverTheTop, OneOfficersMoveOrderReachesEveryInfantryRegiment) {
    Company c = company("Siege Regiment");
    start_game_paced(c.gs);
    c.gs.command_points = {5, 5};
    drive(c.gs, [](const GameState& g) { return phase_start(g, Phase::Command); });
    const auto use = use_on(c.gs, "OVER THE TOP", c.officer);
    ASSERT_TRUE(use.has_value());
    EXPECT_FALSE(use_on(c.gs, "OVER THE TOP", c.troops).has_value());
    paced(c.gs, *use);
    start_issuing(c.gs, c.officer);
    EXPECT_FALSE(offers(c.gs, kAim, c.kasrkin));
    ASSERT_TRUE(offers(c.gs, kMove, c.kasrkin));
    issue(c.gs, kMove, c.troops);
    ASSERT_TRUE(deciding<decision::SelectRuleTargets>(c.gs, Side::A)) << describe(c.gs, *c.gs.pending);
    EXPECT_EQ(std::get<decision::SelectRuleTargets>(c.gs.pending->kind).candidates, std::vector<UnitId>{c.kasrkin});
    paced(c.gs, action::SelectRuleTargets{{c.kasrkin}});
    EXPECT_EQ(orders_of(c.gs, c.kasrkin), just(kMove));
}

// ==== D237_Forms: the forms M207 added, and the malformed ones refused ====

namespace {

// The record `file` with `edit` applied to it, read: "accepted", or why it is refused.
template <class Edit>
std::string edited(const std::string& file, Edit edit) {
    Json j = record_json(file);
    edit(j);
    return record_refusal(j);
}

}  // namespace

TEST(D237_Forms, ThisPhasesSetUpAndNormalMove) {
    EXPECT_TRUE(parse_rule_record(record_json("voice_of_command"), "voice").reads_set_up_phase);
    EXPECT_FALSE(parse_rule_record(record_json("counterstrategist"), "counter").reads_set_up_phase);  // this turn's
    EXPECT_PRED2(has, edited("counterstrategist", [](Json& j) {
                     j["effects"][0]["do"][1]["select"]["units"]["none_of"][0]["this_phase"] = Json::array({"advanced"});
                 }), "D-237");
    // The state: written only when set.
    UnitPhaseFlags f;
    EXPECT_FALSE(Json(f).contains("set_up"));
    f.set_up = true;
    EXPECT_TRUE(Json(f).at("set_up").get<bool>());
    EXPECT_EQ(Json(f).get<UnitPhaseFlags>(), f);
}

TEST(D237_Forms, ASelectionThatBecomesAnotherSubjectIsOneUnit) {
    const auto select = [](Json& j) -> Json& { return j["effects"][0]["do"][0]["select"]; };
    const RuleRecord r = parse_rule_record(record_json("counterstrategist"), "counter");
    EXPECT_EQ(std::get<RecordSelect>(r.effects.at(0).steps.at(0)).becomes, RecordBecomes::Trigger);
    EXPECT_EQ(std::get<RecordSelect>(r.effects.at(0).steps.at(1)).becomes, RecordBecomes::Unit);
    EXPECT_PRED2(has, edited("counterstrategist", [&](Json& j) { select(j)["becomes"] = "target"; }), "D-237");
    EXPECT_PRED2(has, edited("counterstrategist", [&](Json& j) { select(j)["count"] = 2; }), "D-237");
}

TEST(D237_Forms, ShootingThatHitsOnSixesIsAtTheTriggersUnitAlone) {
    const auto shoot = [](Json& j) -> Json& {
        for (Json& s : j["effects"][0]["do"]) {
            if (s.contains("shoot")) return s["shoot"];
        }
        throw std::logic_error("no shoot step");
    };
    EXPECT_PRED2(has, edited("counterstrategist", [&](Json& j) { shoot(j)["hits_on_sixes"] = false; }), "D-237");
    EXPECT_PRED2(has, edited("counterstrategist", [&](Json& j) { shoot(j)["at"] = "any"; }), "D-237");
    EXPECT_PRED2(has, edited("counterstrategist", [&](Json& j) { shoot(j).erase("at"); }), "D-237");
}

TEST(D237_Forms, ASetUpNearATransportOrTheWholeUnit) {
    const auto when = [](Json& j) -> Json& { return j["effects"][0]["when"]; };
    EXPECT_EQ(parse_rule_record(record_json("mechanised_spearhead"), "spearhead").effects.at(0).trigger->transport_within_in, 6);
    EXPECT_PRED2(has, edited("mechanised_spearhead", [&](Json& j) { when(j)["how"] = Json::array({"reserves"}); }), "D-237");
    EXPECT_PRED2(has, edited("mechanised_spearhead", [&](Json& j) { when(j).erase("how"); }), "D-237");
    EXPECT_PRED2(has, edited("mechanised_spearhead", [&](Json& j) { when(j)["units"]["side"] = "enemy"; }), "D-237");
    EXPECT_NE(edited("mechanised_spearhead", [&](Json& j) { when(j)["if"]["transport"]["within_in"] = 0; }), "accepted");
    EXPECT_TRUE(parse_rule_record(record_json("reactive_command"), "reactive").effects.at(0).trigger->from_unit);
    EXPECT_PRED2(has, edited("reactive_command", [&](Json& j) { when(j)["from"] = "trigger"; }), "D-237");
}

TEST(D237_Forms, OrderRangesAlsoUnitsAndMarkersRemoved) {
    // "order_range": "orders": for those Orders only; one not in play is no error, an empty list is.
    EXPECT_NE(edited("over_the_top", [](Json& j) {
                  for (Json& b : j["effects"][0]["do"]) {
                      if (b.contains("order_range")) b["order_range"]["orders"] = Json::array();
                  }
              }), "accepted");
    EXPECT_PRED2(has, edited("exemplary_officer", [](Json& j) {
                     for (Json& e : j["effects"]) {
                         for (Json& b : e["do"]) {
                             if (b.contains("order_also")) b["order_also"]["eligible"] = true;
                         }
                     }
                 }), "D-237");
    EXPECT_PRED2(has, edited("vox_relay_beacon", [](Json& j) { j["effects"][2]["do"][0]["marker_removal"]["at"] = "end_of_turn"; }),
                 "D-237");
}

TEST(D237_Forms, AnyNumberOfUnitsInAPartAndAnEmbarkedTarget) {
    const auto also = [](Json& j) -> Json& { return j["target"]["also"][0]; };
    ASSERT_TRUE(record_json("flexible_command").at("target").contains("also"));
    EXPECT_PRED2(has, edited("flexible_command", [&](Json& j) { also(j)["any"] = false; }), "D-237");
    EXPECT_PRED2(has, edited("flexible_command", [&](Json& j) { also(j)["up_to"] = 2; }), "D-233");
    // An embarked TARGET's filter reads nothing of where the unit is.
    EXPECT_PRED2(has, edited("vox_relay", [](Json& j) { j["target"]["units"]["battle_shocked"] = false; }), "D-189");
}

TEST(D237_Forms, AnEmptyDoIsAnOrderAnotherEffectReads) {
    const RuleRecord r = parse_rule_record(record_json("squadron_command"), "squadron");
    const auto signal = std::find_if(r.effects.begin(), r.effects.end(), [](const RecordEffect& e) {
        return !e.order.empty() && e.blocks.empty();
    });
    ASSERT_NE(signal, r.effects.end());
    EXPECT_NE(edited("squadron_command", [](Json& j) {
                  for (Json& e : j["effects"]) {
                      if (e.contains("order") && e["do"].empty()) e.erase("order");
                  }
              }), "accepted");
}

// The window an end-of-phase rule was used in waits for the shooting the rule allows, then opens again.
TEST(D237_Forms, AWindowSetAsideWaitsForTheRulesShooting) {
    QueuedRule q;
    q.offer = StratagemWindow{WindowTiming::EndOfPhase, std::nullopt, std::nullopt, 0, {}, {}, {}};
    EXPECT_FALSE(Json(q).contains("after_shooting"));
    q.after_shooting = true;
    EXPECT_EQ(Json(q).get<QueuedRule>(), q);

    Yarrick y = yarrick(0);
    const auto use = counter(y);
    ASSERT_TRUE(use.has_value());
    strike(y, *use, 1);
    ASSERT_TRUE(deciding<decision::RuleShoot>(y.gs, Side::A));
    ASSERT_FALSE(y.gs.flow.rule_queue.empty());
    EXPECT_TRUE(y.gs.flow.rule_queue.front().offer.has_value());
    EXPECT_TRUE(y.gs.flow.rule_queue.front().after_shooting);
    paced(y.gs, neutral(y.gs));  // no shooting
    ASSERT_TRUE(window_pending(y.gs)) << describe(y.gs, *y.gs.pending);
    EXPECT_EQ(window_info(y.gs)->timing, WindowTiming::EndOfPhase);
}

// The rules those attacks trigger (a has_shot or destroyed rule, queued as they are resolved) come before that window too.
TEST(D237_Forms, TheRulesOfTheRulesShootingComeBeforeTheWindow) {
    Yarrick y = yarrick(0);
    const auto use = counter(y);
    ASSERT_TRUE(use.has_value());
    strike(y, *use, 1);
    ASSERT_TRUE(deciding<decision::RuleShoot>(y.gs, Side::A));
    const Unit& troops = unit_at(y.gs, y.troops);
    const Model& m = *std::find_if(troops.models.begin(), troops.models.end(), [](const Model& x) { return x.type_name == "Shock Trooper"; });
    action::Shoot shoot;
    shoot.unit = y.troops;
    shoot.type = ShootingType::Normal;
    shoot.shots = {ShotDeclaration{m.id, weapon_index(m, weapon_named(m, WeaponKind::Ranged)), 0, y.gants}};
    paced(y.gs, shoot);
    ASSERT_TRUE(y.gs.flow.attack.has_value());
    // A rule queued by the attacks, as fire_trigger queues one: last (Hero of Hades Hive stands in, for its choice).
    const std::uint32_t hero = record_index(y.gs, "Hero of Hades Hive");
    y.gs.flow.rule_queue.push_back(QueuedRule{std::nullopt, TriggeredRule{hero, 0, Side::A, y.yarrick, {}, {}}});
    drive(y.gs, [](const GameState& g) { return !g.flow.attack.has_value(); });
    ASSERT_TRUE(deciding<decision::ChooseRuleOption>(y.gs, Side::A)) << describe(y.gs, *y.gs.pending);
    paced(y.gs, action::ChooseRuleOption{0});
    ASSERT_TRUE(window_pending(y.gs)) << describe(y.gs, *y.gs.pending);
    EXPECT_EQ(window_info(y.gs)->timing, WindowTiming::EndOfPhase);
}

// ==== D237_Replay: tests/replays/m207_orders.json (army rules on, an Order issued, then the ordered unit's shots) ====

namespace {

std::filesystem::path m207_path() { return repo_root() / "tests/replays/m207_orders.json"; }

// The Company with the Termagants 12" from the Shock Troops, side A first, seed 207.
GameState m207_initial() {
    // The rules M208, M209 and M210 apply are left out: the file is the game M207 recorded.
    std::vector<std::string> later = wh40k::test::m208_rule_names();
    later.insert(later.end(), wh40k::test::m209_rule_names().begin(), wh40k::test::m209_rule_names().end());
    later.insert(later.end(), wh40k::test::m210_rule_names().begin(), wh40k::test::m210_rule_names().end());
    GameState gs = build(wh40k::test::without_records(
        battle_json({am("cadian_castellan", 30.0f), am("cadian_shock_troops", 20.0f), am("kasrkin", 10.0f)}),
        later));
    place(gs, "Cadian Castellan", 30, 12);
    place(gs, "Shock Trooper Sergeant", 30, 8);
    place(gs, "Kasrkin Trooper", 4, 8);
    place(gs, "Termagants", 24, 21, Side::B);
    gs.first_turn = Side::A;
    gs.dice.seed = 207;
    return gs;
}

// In side A's first Command phase the Castellan issues Take Aim! to the Shock Troops and no second Order; in its Shooting
// phase they shoot; every other answer neutral. It stops once their attacks are resolved.
Match m207_match(GameState initial) {
    Match match(std::move(initial), RollMode::Paced);
    GameState copy = match.state();
    const UnitId officer = unit_with(copy, Side::A, "Cadian Castellan").id;
    const UnitId troops = unit_with(copy, Side::A, "Shock Trooper Sergeant").id;
    const UnitId gants = unit_with(copy, Side::B, "Termagants").id;
    int orders = 0;
    bool voiced = false;
    bool shot = false;
    for (int guard = 0; guard < 800 && match.state().pending; ++guard) {
        const GameState& gs = match.state();
        GameAction a = neutral(gs);
        if (!voiced && command_rules(gs)) {
            const std::optional<action::UseRule> use = offered(gs, "Voice Of Command", officer);
            if (use) {
                a = *use;
                voiced = true;
            }
        } else if (issuing(gs)) {
            const std::optional<std::uint32_t> aim = option_of(gs, kAim, troops);
            const auto stop = static_cast<std::uint32_t>(labels(gs).size() - 1);
            a = action::ChooseRuleOption{orders == 0 && aim ? *aim : stop};
            ++orders;
        } else if (!shot && deciding<decision::Shoot>(gs, Side::A)) {
            action::Shoot shoot{troops, ShootingType::Normal, {}};  // every trooper's lasgun
            for (const Model& m : unit_at(gs, troops).models) {
                if (m.type_name != "Shock Trooper") continue;
                shoot.shots.push_back(ShotDeclaration{m.id, weapon_index(m, weapon_named(m, WeaponKind::Ranged)), 0, gants});
            }
            a = shoot;
            shot = true;
        } else if (shot && !gs.flow.attack && deciding<decision::Shoot>(gs, Side::A)) {
            break;
        }
        const ValidationResult v = match.submit(decider(match.state()), a);
        if (!v.ok()) {
            ADD_FAILURE() << describe(match.state(), *match.state().pending) << ": " << v.reasons.front();
            break;
        }
    }
    EXPECT_TRUE(shot);
    return match;
}

}  // namespace

TEST(D237_Replay, TheM207ReplayIssuesAnOrder) {
    const Replay saved = load_replay(m207_path());
    const ReplayResult r = run_replay(saved, repo_root());
    ASSERT_TRUE(r.ok()) << *r.failed_step << ": " << r.reasons.front();
    EXPECT_EQ(replay_expectation(r.final_state), saved.expect);
    GameState final_state = r.final_state;
    const UnitId troops = unit_with(final_state, Side::A, "Shock Trooper Sergeant").id;
    EXPECT_EQ(orders_of(r.final_state, troops), just(kAim));  // until the next Command phase
    EXPECT_EQ(r.final_state.orders_issued.size(), 1u);
    EXPECT_TRUE(std::any_of(saved.steps.begin(), saved.steps.end(), [troops](const ReplayStep& x) {
        const auto* shoot = std::get_if<action::Shoot>(&x.action);
        return shoot != nullptr && shoot->unit == troops;
    }));
    const Match match = m207_match(m207_initial());
    EXPECT_EQ(match.steps(), saved.steps);
    EXPECT_EQ(match.state(), r.final_state);
}

// Writes tests/replays/m207_orders.json. Run on purpose only:
//   wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D237_Replay.DISABLED_RegenerateM207Replay
TEST(D237_Replay, DISABLED_RegenerateM207Replay) {
    const Match match = m207_match(m207_initial());
    Replay replay = match.to_replay(
        "M207 (D-237): a battle with army rules on (Combined Arms): a Cadian Castellan, Shock Troops and Kasrkin against "
        "ten Termagants, seed 207. In side A's first Command phase the Castellan uses Voice of Command, issues Take Aim! "
        "to the Shock Troops and issues no more Orders; in its Shooting phase they shoot at the Termagants with BS "
        "improved by 1; every other answer neutral; it stops once their attacks are resolved.");
    const ReplayResult r = run_replay(replay, repo_root());
    ASSERT_TRUE(r.ok()) << *r.failed_step << ": " << r.reasons.front();
    replay.expect = replay_expectation(r.final_state);
    std::printf("steps %zu\n", replay.steps.size());
    save_replay(replay, m207_path());
}
