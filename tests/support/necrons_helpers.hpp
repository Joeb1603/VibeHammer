#pragma once

// Batch 4.4's record tests (M186 onwards, D-210): a Necrons army (the catalogue's detachment, an enhancement on a
// bearer) against the stock Tyranids, the Necrons units the tests use, and the record helpers every record test file of
// batch 4.3 defined for itself (a record by name, a stratagem by its label, a use, a moment, the triggered rules run).

#include <algorithm>
#include <cstdint>
#include <optional>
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
#include "core/data/rules_inventory.hpp"
#include "core/engine/internal.hpp"
#include "core/rules/record_effects.hpp"
#include "core/rules/record_stratagems.hpp"
#include "core/serialization/json.hpp"
#include "core/state/game_state.hpp"
#include "core/state/rule_record.hpp"
#include "core/state/rule_uses.hpp"
#include "core/state/stratagems.hpp"
#include "support/army_rules_helpers.hpp"
#include "test_helpers.hpp"

namespace wh40k::test::necrons {

// ---- the factions: every catalogue's ----

struct Factions {
    std::vector<core::Faction> all;
    core::DatasheetResolver resolve;
};

inline const Factions& factions() {
    static const Factions f = [] {
        Factions out;
        const auto root = repo_root();
        out.resolve = core::caching_datasheet_resolver(root);
        for (const core::FactionIndexEntry& e : core::faction_index(root, core::load_factions(root))) {
            out.all.push_back(core::catalogue_faction(root, e));
        }
        return out;
    }();
    return f;
}

inline const std::string kNecrons = "necrons";

inline const core::Catalogue& catalogue() {
    const core::Faction* f = core::find_faction(factions().all, kNecrons);
    if (f == nullptr) throw core::DataError("no faction necrons");
    return *f->loaded.data;
}

// A Strike Force roster of `detachment`: one `bearer` (the Warlord; a datasheet with list building), with `enhancement`
// when given, so the inventory lists the army rules, the detachment's rule, its stratagems and that enhancement.
inline core::ArmyList necrons_list(const std::string& detachment, const std::string& enhancement = {},
                                   const std::string& bearer = "Geomancer") {
    const core::Catalogue& c = catalogue();
    const core::CatalogueDatasheet* d = core::find_offered(c, bearer);
    if (d == nullptr || !d->path) throw core::DataError("no " + bearer + " in necrons");
    const std::optional<core::ArmyUnit> unit = core::default_unit(factions().resolve(*d->path), *d->path);
    if (!unit) throw core::DataError("no default " + bearer + " (" + *d->path + ")");
    core::ArmyList l{"M186", kNecrons, {*unit}, core::BattleSize::StrikeForce, std::nullopt};
    const std::vector<std::string> dets{detachment};
    l.roster = core::ArmyRoster{core::army_faction_keywords(c).front(), dets,
                                core::available_dispositions(c, std::span<const std::string>(dets)).front(),
                                core::ArmyWarlord{0, l.units[0].models.front().type}};
    if (!enhancement.empty()) {
        l.units[0].enhancement = core::ArmyEnhancement{enhancement, detachment, l.units[0].models.front().type};
    }
    return l;
}

// ---- the units (scenario JSON, `x` the centre of their row in inches) ----

inline nlohmann::json nec(const std::string& file, const std::vector<ModelsJson>& models, float x) {
    return unit_json("necrons/" + file + ".json", models, x);
}
inline nlohmann::json geomancer(float x = 50.0f) { return nec("geomancer", {{"Geomancer", 1, {"Tremorglaive"}}}, x); }
inline nlohmann::json warriors(float x = 10.0f, int count = 10) {
    return nec("necron_warriors", {{"Warrior w/ gauss flayer", count, {"Gauss flayer", "Close combat weapon"}}}, x);
}
inline nlohmann::json immortals(float x = 20.0f, int count = 5) {
    return nec("immortals", {{"Immortal", count, {"Close combat weapon", "Gauss blaster"}}}, x);
}
inline nlohmann::json lychguard(float x = 25.0f, int count = 5) {
    return nec("lychguard", {{"Lychguard", count, {"Warscythe"}}}, x);
}
inline nlohmann::json scarabs(float x = 30.0f, int count = 3) {
    return nec("canoptek_scarab_swarms", {{"Canoptek Scarab Swarm", count, {"Feeder mandibles"}}}, x);
}
inline nlohmann::json wraiths(float x = 35.0f, int count = 3) {
    return nec("canoptek_wraiths", {{"Wraith w/ claws", count, {"Vicious claws"}}}, x);
}
inline nlohmann::json tomb_blades(float x = 40.0f, int count = 3) {
    return nec("tomb_blades", {{"Tomb Blade", count, {"Close combat weapon", "Twin gauss blaster"}}}, x);
}
inline nlohmann::json skorpekhs(float x = 30.0f, int count = 3) {
    return nec("skorpekh_destroyers", {{"Skorpekh Destroyer", count, {"Skorpekh hyperphase weapons"}}}, x);
}
inline nlohmann::json lokhusts(float x = 30.0f, int count = 3) {
    return nec("lokhust_destroyers", {{"Lokhust Destroyer", count, {"Gauss cannon", "Close combat weapon"}}}, x);
}
inline nlohmann::json flayed_ones(float x = 15.0f, int count = 5) {
    return nec("flayed_ones", {{"Flayed One", count, {"Flayer claws"}}}, x);
}
inline nlohmann::json deathmarks(float x = 15.0f, int count = 5) {
    return nec("deathmarks", {{"Deathmark", count, {"Synaptic disintegrator", "Close combat weapon"}}}, x);
}
inline nlohmann::json praetorians(float x = 15.0f, int count = 5) {
    return nec("triarch_praetorians", {{"Triarch Praetorian", count, {"Rod of covenant"}}}, x);
}
inline nlohmann::json doomsday_ark(float x = 40.0f) {
    return nec("doomsday_ark", {{"Doomsday Ark", 1, {"Doomsday cannon", "Gauss flayer array", "Armoured bulk"}}}, x);
}
inline nlohmann::json annihilation_barge(float x = 40.0f) {
    return nec("annihilation_barge", {{"Annihilation Barge", 1, {"Twin tesla destructor", "Armoured bulk", "Gauss cannon"}}}, x);
}
inline nlohmann::json doomstalker(float x = 40.0f) {
    return nec("canoptek_doomstalker",
               {{"Canoptek Doomstalker", 1, {"Doomsday blaster", "Doomstalker limbs", "Twin gauss flayer"}}}, x);
}
inline nlohmann::json nightbringer(float x = 45.0f) {
    return nec("ctan_shard_of_the_nightbringer",
               {{"C'tan Shard of the Nightbringer", 1, {"Gaze of death", "Scythe of the Nightbringer"}}}, x);
}
inline nlohmann::json termagants(float x = 20.0f) {
    return unit_json("tyranids/termagants.json", {{"Termagants", 10, {"Fleshborer", "Chitinous claws and teeth"}}}, x);
}
inline nlohmann::json carnifex(float x = 40.0f) {
    return unit_json("tyranids/carnifexes.json",
                     {{"Carnifex", 1, {"Chitinous claws and teeth", "Carnifex scything talons", "Carnifex extra scything talons"}}},
                     x);
}
// `unit` with its first model of type `model` bearing the enhancement `name`.
inline nlohmann::json bearing(nlohmann::json unit, const std::string& name, const std::string& model) {
    unit["enhancement"] = nlohmann::json{{"name", name}, {"model", model}};
    return unit;
}

// Side A the Necrons army (the detachment's, and the enhancement's when given, on the list's bearer), side B the stock
// Tyranids. The scenario's own units are `a` and `b`; give the bearer's unit `bearing(...)` for the enhancement's model.
inline core::GameState necrons_battle(const std::string& detachment, const std::vector<nlohmann::json>& a,
                                      const std::vector<nlohmann::json>& b = {termagants()},
                                      const std::string& enhancement = {}, const std::string& bearer = "Geomancer") {
    nlohmann::json scenario = small_battle(a, b);
    scenario["points_limit"] = 2000;
    core::add_army_rules(scenario, necrons_list(detachment, enhancement, bearer), tyranids_strike_force(), factions().all,
                         factions().resolve);
    return build(scenario);
}

// ---- the records ----

inline std::uint32_t record_index(const core::GameState& gs, const std::string& name) {
    for (std::uint32_t i = 0; i < gs.army_rules->records.size(); ++i) {
        if (gs.army_rules->records[i].key.name == name || core::record_name(gs, i) == name) return i;
    }
    throw std::logic_error("no record " + name);
}

// A record of data/rules/necrons/, by its file's stem.
inline nlohmann::json record_json(const std::string& file) {
    return core::read_json_file(repo_root() / "data/rules/necrons" / (file + ".json"));
}
inline core::RuleRecord parsed(const std::string& file) { return core::parse_rule_record(record_json(file), file); }

inline const nlohmann::json& first_block(const nlohmann::json& record, std::size_t effect = 0) {
    return record.at("effects").at(effect).at("do").at(0);
}

inline core::Stratagem stratagem_named(const core::GameState& gs, core::Side side, const std::string& name) {
    for (const core::Stratagem s : core::faction_stratagems(gs, side)) {
        if (core::stratagem_label(gs, s) == name) return s;
    }
    throw std::logic_error("no stratagem " + name);
}

// Why `name` can't be used now at `m` on `target` ("" when it can).
inline std::string use_problem(const core::GameState& gs, core::Side side, const std::string& name,
                               const core::StratagemMoment& m, core::UnitId target) {
    return core::faction_stratagem_problem(gs, side, stratagem_named(gs, side, name), m, {target}, std::nullopt).value_or("");
}

// Uses `name` on `targets` (its CP paid); true when steps were queued (run them with `settle`).
inline bool use(core::GameState& gs, const std::string& name, const std::vector<core::UnitId>& targets,
                core::Side side = core::Side::A) {
    core::detail::Events events;
    return core::detail::start_faction_stratagem(gs, side, stratagem_named(gs, side, name), targets, std::nullopt, events);
}

// `gs` in `stage` of `turn`'s turn of battle round `round`, each side with 3CP.
inline core::GameState at(core::GameState gs, core::Stage stage, core::Side turn, int round = 1) {
    gs.flow.stage = stage;
    gs.flow.battle_round = round;
    gs.flow.turn_in_round = turn == gs.first_turn ? 0 : 1;
    gs.command_points = {3, 3};
    return gs;
}

inline core::StratagemMoment moment(core::WindowTiming timing, std::optional<core::UnitId> unit = std::nullopt) {
    core::StratagemMoment m;
    m.timing = timing;
    m.unit = unit;
    return m;
}

// Runs the queued triggered rules that need no decision.
inline void settle(core::GameState& gs) {
    core::detail::Events events;
    for (int guard = 0; guard < 40 && core::detail::triggered_rules_pending(gs); ++guard) {
        if (core::detail::triggered_rule_decision(gs).has_value()) return;
        core::detail::triggered_rule_progress(gs, events);
    }
}

// `name`'s effect `effect` in force for `unit` (as a use or a trigger leaves it).
inline void in_force(core::GameState& gs, const std::string& name, std::optional<core::UnitId> unit,
                     std::uint32_t effect = 0, std::optional<std::uint32_t> option = std::nullopt,
                     core::Side side = core::Side::A) {
    core::ActiveRuleEffect x;
    x.record = record_index(gs, name);
    x.effect = effect;
    x.side = side;
    x.unit = unit;
    x.option = option;
    gs.rule_effects.push_back(x);
}

// The fixed shift `name`'s record makes to `v` of `m` (its adds less its subtracts).
inline int record_shift(const core::GameState& gs, const core::Unit& unit, const core::Model& m, core::ModifiedValue v,
                        const std::string& name, std::optional<core::WeaponKind> kind = std::nullopt) {
    const std::uint32_t idx = record_index(gs, name);
    int out = 0;
    for (const core::Modifier& x : core::record_characteristic_effects(gs, unit, m, v, kind).modifiers) {
        if (x.source.record != idx) continue;
        if (x.op == core::ModifierOp::Add) out += x.amount.fixed_value();
        if (x.op == core::ModifierOp::Subtract) out -= x.amount.fixed_value();
    }
    return out;
}

inline bool rerolls(const core::GameState& gs, const core::Unit& unit, core::RecordRoll roll) {
    return !core::record_roll_rules(gs, unit, nullptr, roll).empty();
}

inline core::UnitId id_of(core::GameState& gs, core::Side side, const std::string& type) {
    return unit_with(gs, side, type).id;
}

// The status of every inventory rule of side A named `name` (the inventory's rules of the army built).
inline std::vector<core::RuleStatus> statuses(const core::GameState& gs, const std::string& name) {
    std::vector<core::RuleStatus> out;
    for (const core::InventoryRule& r : gs.army_rules->sides[0].rules) {
        if (r.name == name || r.key.name == name) out.push_back(r.status);
    }
    return out;
}

}  // namespace wh40k::test::necrons
