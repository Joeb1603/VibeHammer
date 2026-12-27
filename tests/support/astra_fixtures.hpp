#pragma once
// M208 (D-238): the Astra Militarum battles its records' tests play: side A an Astra Militarum Strike Force roster (army
// rules on) of a detachment holding the scenario's own units, so the inventory lists their datasheets' rules and the
// detachment's (D-147); side B the stock Tyranids. The helpers M206's and M207's test files each have, for the files
// after them.

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <set>
#include <span>
#include <stdexcept>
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
#include "core/rules/attacks.hpp"
#include "core/rules/record_effects.hpp"
#include "core/rules/record_stratagems.hpp"
#include "core/serialization/json.hpp"
#include "core/state/game_state.hpp"
#include "core/state/queries.hpp"
#include "core/state/rule_record.hpp"
#include "core/state/rule_uses.hpp"
#include "core/state/triggered_rules.hpp"
#include "support/army_rules_helpers.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

namespace astra {

using namespace wh40k::core;
using Json = nlohmann::json;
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

// ---- the factions: every catalogue's ----

struct Factions {
    std::vector<Faction> all;
    DatasheetResolver resolve;
};

inline const Factions& factions() {
    static const Factions f = [] {
        Factions out;
        const auto root = repo_root();
        out.resolve = caching_datasheet_resolver(root);
        out.all = catalogue_factions(root, faction_index(root, load_factions(root)));
        return out;
    }();
    return f;
}

inline const std::string kAM = "imperium_astra_militarum";

inline const Catalogue& am_catalogue() {
    const Faction* f = find_faction(factions().all, kAM);
    if (f == nullptr) throw DataError("no faction " + kAM);
    return *f->loaded.data;
}

inline std::string sheet(const std::string& file) { return "data/units/imperium_astra_militarum_library/" + file + ".json"; }

// The catalogue's default unit of the datasheet file `file`, as a scenario unit (a row at `x`). A datasheet with no
// list data (BSData's, D-138) takes each model type's minimum with its default weapons, filled to the unit's minimum.
inline Json am(const std::string& file, float x) {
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

inline Json termagants(float x = 20.0f) {
    return unit_json("tyranids/termagants.json", {{"Termagants", 10, {"Fleshborer", "Chitinous claws and teeth"}}}, x);
}
inline ArmyUnit army_unit(const Json& u) {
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
inline ArmyList list_with(const std::vector<Json>& units, const std::string& detachment) {
    const Catalogue& c = am_catalogue();
    const CatalogueDatasheet* d = find_offered(c, "Cadian Castellan");
    if (d == nullptr || !d->path) throw DataError("no Cadian Castellan");
    const std::optional<ArmyUnit> castellan = default_unit(factions().resolve(*d->path), *d->path);
    if (!castellan) throw DataError("no default Cadian Castellan");
    ArmyList l{"M208", kAM, {*castellan}, BattleSize::StrikeForce, std::nullopt};
    const std::vector<std::string> dets{detachment};
    l.roster = ArmyRoster{army_faction_keywords(c).front(), dets,
                          available_dispositions(c, std::span<const std::string>(dets)).front(),
                          ArmyWarlord{0, l.units[0].models.front().type}};
    for (const Json& u : units) l.units.push_back(army_unit(u));
    return l;
}

// Side A the Astra Militarum units (army rules on), side B the stock Tyranids' units `b`.
inline Json battle_json(const std::vector<Json>& a, const std::vector<Json>& b = {termagants()},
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
inline GameState battle(const std::vector<Json>& a, const std::vector<Json>& b = {termagants()},
                 const std::string& detachment = "Combined Arms") {
    return build(battle_json(a, b, detachment));
}

// ---- the records ----

inline std::optional<std::uint32_t> find_record(const GameState& gs, const std::string& name) {
    for (std::uint32_t i = 0; i < gs.army_rules->records.size(); ++i) {
        if (gs.army_rules->records[i].key.name == name || record_name(gs, i) == name) return i;
    }
    return std::nullopt;
}
inline std::uint32_t record_index(const GameState& gs, const std::string& name) {
    const auto i = find_record(gs, name);
    if (!i) throw std::logic_error("no record " + name);
    return *i;
}

inline Json record_json(const std::string& file) {
    return read_json_file(repo_root() / "data/rules/imperium_astra_militarum" / (file + ".json"));
}

inline std::string record_refusal(const Json& record) {
    try {
        (void)parse_rule_record(record, "test");
    } catch (const DataError& e) {
        return e.what();
    }
    return "accepted";
}
inline bool has(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

template <class T>
inline bool has_kind(const AttackProfile& p) {
    return std::any_of(p.attack_time_abilities.begin(), p.attack_time_abilities.end(),
                       [](const WeaponAbility& a) { return std::holds_alternative<T>(a); });
}

inline bool rolls_with(const AttackProfile& p, std::uint32_t record) {
    return std::any_of(p.roll_rules.begin(), p.roll_rules.end(), [record](const RuleBlockRef& r) { return r.record == record; });
}

inline std::string weapon_named(const Model& m, WeaponKind kind) {
    for (const Weapon& w : m.weapons) {
        if (w.kind == kind) return w.name;
    }
    throw std::logic_error("no weapon of that kind");
}

inline const AttackContext kShooting{AttackType::Shooting};
inline const AttackContext kFighting{AttackType::Fighting};

// The rules a trigger makes for `record` now, by effect.
inline std::set<std::uint32_t> triggered_effects(const GameState& gs, const detail::Trigger& t, std::uint32_t record) {
    std::set<std::uint32_t> out;
    for (const TriggeredRule& r : detail::triggered_rules(gs, t)) {
        if (r.record == record) out.insert(r.effect);
    }
    return out;
}

// ---- paced play ----

inline GameAction neutral(const GameState& gs) {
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
inline void drive(GameState& gs, Stop stop, int guard = 2000) {
    for (int i = 0; i < guard && gs.pending && !stop(gs); ++i) apply_action_paced(gs, decider(gs), neutral(gs));
    ASSERT_TRUE(stop(gs)) << (gs.pending ? describe(gs, *gs.pending) : std::string("no decision"));
}

template <typename D>
inline bool deciding(const GameState& gs, Side side) {
    return gs.pending && std::holds_alternative<D>(gs.pending->kind) && gs.pending->side == side;
}

inline std::vector<GameEvent> paced(GameState& gs, const GameAction& a) {
    ScriptedDice none{std::vector<int>{}};
    const ValidationResult v = validate_action(gs, gs.pending->side, a);
    EXPECT_TRUE(v.ok()) << (v.ok() ? std::string() : v.reasons.front());
    auto events = apply_action_paced(gs, gs.pending->side, a, none);
    EXPECT_EQ(none.remaining(), 0u);
    return events;
}

inline std::string refusal(const GameState& gs, Side side, const GameAction& a) {
    const ValidationResult v = validate_action(gs, side, a);
    return v.ok() ? std::string() : v.reasons.front();
}

// The Command phase rules' window of side A in `round`.
inline bool command_rules(const GameState& gs, int round = 1) {
    return gs.flow.battle_round == round && window_pending(gs) &&
           window_info(gs)->timing == WindowTiming::CommandAbilities && gs.pending->side == Side::A;
}
inline bool phase_start(const GameState& gs, Phase phase, Side side = Side::A) {
    return window_pending(gs) && window_info(gs)->timing == WindowTiming::StartOfPhase && gs.pending->side == side &&
           phase_of(gs.flow.stage) == phase;
}
inline Side turn_of(const GameState& gs) { return gs.flow.turn_in_round == 0 ? gs.first_turn : opponent(gs.first_turn); }

inline const Unit& unit_at(const GameState& gs, UnitId id) { return *find_unit_anywhere(gs, id); }
inline Unit& unit_at(GameState& gs, UnitId id) {
    if (Unit* u = gs.find_unit(id)) return *u;
    throw std::logic_error("no unit " + std::to_string(id.v));
}

// Places side A's unit with a model of `type` in a row from (x, y), and returns its id.
inline UnitId place(GameState& gs, const std::string& type, float x, float y, Side side = Side::A) {
    Unit& u = unit_with(gs, side, type);
    row_at(u, x, y);
    return u.id;
}
// The unit with one of its models of a type it has several of being a `type` model instead.
inline Json with_type(Json unit, const std::string& type) {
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
inline Json bearing(Json unit, const std::string& name, const std::string& model, const std::string& detachment) {
    unit["enhancement"] = Json{{"name", name}, {"model", model}};
    unit["detachment"] = detachment;
    return unit;
}
inline Json attached(Json unit, int to) {
    unit["attached_to"] = to;
    unit.erase("formation");
    return unit;
}

// Side A's optional rule `name` of `unit` (any unit when not given) at the window pending.
inline std::optional<action::UseRule> offered(const GameState& gs, const std::string& name, std::optional<UnitId> unit = {}) {
    const std::uint32_t r = record_index(gs, name);
    if (!gs.pending) return std::nullopt;
    for (const GameAction& a : legal_actions(gs, gs.pending->side)) {
        const auto* u = std::get_if<action::UseRule>(&a);
        if (u != nullptr && u->record == r && (!unit || u->unit == unit)) return *u;
    }
    return std::nullopt;
}

inline Stratagem stratagem_named(const GameState& gs, const std::string& name) {
    for (const Stratagem s : faction_stratagems(gs, Side::A)) {
        if (stratagem_label(gs, s) == name) return s;
    }
    throw std::logic_error("no stratagem " + name);
}
// The uses of the stratagem `name` side A is offered now.
inline std::vector<action::UseStratagem> uses_of(const GameState& gs, const std::string& name) {
    std::vector<action::UseStratagem> out;
    const Stratagem s = stratagem_named(gs, name);
    if (!gs.pending || gs.pending->side != Side::A) return out;
    for (const GameAction& a : legal_actions(gs, Side::A)) {
        const auto* u = std::get_if<action::UseStratagem>(&a);
        if (u != nullptr && u->stratagem == s) out.push_back(*u);
    }
    return out;
}
inline std::optional<action::UseStratagem> use_on(const GameState& gs, const std::string& name, UnitId unit) {
    for (const action::UseStratagem& u : uses_of(gs, name)) {
        if (u.unit == std::optional<UnitId>(unit) && u.also.empty()) return u;
    }
    return std::nullopt;
}

// A Carnifex for side B.
inline Json carnifex(float x = 40.0f) {
    return unit_json("tyranids/carnifexes.json",
                     {{"Carnifex", 1, {"Chitinous claws and teeth", "Carnifex scything talons", "Carnifex extra scything talons"}}},
                     x);
}
// `gs` at a stage of a turn, with CP for both sides (its decision not found: advance it with after_change).
inline GameState at_stage(GameState gs, Stage stage, Side turn, int round = 1) {
    gs.flow.stage = stage;
    gs.flow.battle_round = round;
    gs.flow.turn_in_round = turn == gs.first_turn ? 0 : 1;
    gs.command_points = {3, 3};
    return gs;
}
// `effect` of the record `name` in force for `unit` until the end of the phase, as if used.
inline void in_force(GameState& gs, const std::string& name, UnitId unit, std::uint32_t effect = 0, Side side = Side::A) {
    ActiveRuleEffect x;
    x.record = record_index(gs, name);
    x.effect = effect;
    x.side = side;
    x.unit = unit;
    gs.rule_effects.push_back(x);
}

}  // namespace astra
