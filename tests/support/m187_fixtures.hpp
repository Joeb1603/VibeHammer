#pragma once
// M187 (D-213): the Necrons battles the datasheet and wargear abilities' tests play (tests/m187_necrons_abilities_*).
// Side A a Necrons roster (army rules on) holding the scenario's own units, so the inventory lists their datasheets'
// rules (D-147); side B the stock Tyranids. No Necrons detachment's record is written by M187, so only its own
// records (and the core rules) are in play.

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <map>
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

namespace m187 {

using namespace wh40k::core;
using Json = nlohmann::json;
using wh40k::test::build;
using wh40k::test::decider;
using wh40k::test::repo_root;
using wh40k::test::small_battle;
using wh40k::test::tyranids_strike_force;
using wh40k::test::unit_json;
using wh40k::test::unit_with;

inline const std::string kNecrons = "necrons";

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
        for (const FactionIndexEntry& e : faction_index(root, load_factions(root))) out.all.push_back(catalogue_faction(root, e));
        return out;
    }();
    return f;
}

inline const Faction& faction(const std::string& id) {
    const Faction* f = find_faction(factions().all, id);
    if (f == nullptr) throw DataError("no faction " + id);
    return *f;
}
inline const Catalogue& necrons() { return *faction(kNecrons).loaded.data; }

// The catalogue's default unit of the datasheet at `path`, as a scenario unit (a row at `x`). A datasheet with no list
// data (BSData's, D-138; twelve Necrons CHARACTERs until M185) takes each model type's minimum (at least one) with its
// default weapons, up to the unit's minimum size.
inline Json default_json(const std::string& path, float x) {
    const std::optional<ArmyUnit> u = default_unit(factions().resolve(path), path);
    Json models = Json::array();
    if (u && !u->models.empty()) {
        for (const ArmyModelGroup& g : u->models) models.push_back({{"type", g.type}, {"count", g.count}, {"weapons", g.weapons}});
    } else {
        const Json sheet = read_json_file(repo_root() / path);
        std::vector<int> counts;
        int total = 0;
        for (const Json& t : sheet.at("model_types")) {
            counts.push_back(std::max(t.at("min").get<int>(), sheet.at("model_types").size() == 1 ? 1 : 0));
            total += counts.back();
        }
        const int least = sheet.at("composition").at("min_models").get<int>();
        for (std::size_t i = 0; i < counts.size() && total < least; ++i) {
            const int room = std::min(sheet.at("model_types")[i].at("max").get<int>() - counts[i], least - total);
            counts[i] += room;
            total += room;
        }
        for (std::size_t i = 0; i < counts.size(); ++i) {
            const Json& t = sheet.at("model_types")[i];
            if (counts[i] > 0) models.push_back({{"type", t.at("name")}, {"count", counts[i]}, {"weapons", t.at("default_weapons")}});
        }
    }
    return {{"unit_file", path},
            {"models", models},
            {"formation", {{"ranks", 2}, {"gap_in", 0}, {"centre_x_in", x}, {"anchor", "zone_front"}}}};
}

// The datasheet file of the Necrons datasheet named `name`.
inline std::string path_of(const std::string& name) {
    for (const CatalogueDatasheet& d : necrons().datasheets) {
        if (d.name == name && d.path) return *d.path;
    }
    throw DataError("no datasheet " + name + " in " + kNecrons);
}
// The default unit of the Necrons datasheet named `name`, as a scenario unit (a row at `x`).
inline Json necron(const std::string& name, float x = 20.0f) { return default_json(path_of(name), x); }
// The same unit, attached to the scenario's unit `bodyguard` (19.01).
inline Json leading(const std::string& name, std::size_t bodyguard) {
    Json u = necron(name, 30.0f);
    u["attached_to"] = bodyguard;
    u.erase("formation");
    return u;
}

inline Json termagants(float x = 20.0f) {
    return unit_json("tyranids/termagants.json", {{"Termagants", 10, {"Fleshborer", "Chitinous claws and teeth"}}}, x);
}
inline Json carnifex(float x = 40.0f) {
    return unit_json("tyranids/carnifexes.json",
                     {{"Carnifex", 1, {"Chitinous claws and teeth", "Carnifex scything talons", "Carnifex extra scything talons"}}},
                     x);
}

inline ArmyUnit army_unit(const Json& u) {
    ArmyUnit au;
    au.unit_file = u.at("unit_file").get<std::string>();
    for (const Json& m : u.at("models")) {
        au.models.push_back(ArmyModelGroup{m.at("type").get<std::string>(), m.at("count").get<int>(),
                                           m.at("weapons").get<std::vector<std::string>>()});
    }
    return au;
}

// A Strike Force roster of `detachment` (Awakened Dynasty by default) with Trazyn the Infinite (the Warlord, not on the
// battlefield) and the scenario's own units.
inline ArmyList necrons_list(const std::vector<Json>& units, const std::string& detachment = "Awakened Dynasty") {
    const Catalogue& c = necrons();
    const std::string warlord_path = path_of("Trazyn the Infinite");
    const std::optional<ArmyUnit> warlord = default_unit(factions().resolve(warlord_path), warlord_path);
    if (!warlord) throw DataError("no default Trazyn the Infinite (" + warlord_path + ")");
    ArmyList l{"M187", kNecrons, {*warlord}, BattleSize::StrikeForce, std::nullopt};
    const std::vector<std::string> dets{detachment};
    l.roster = ArmyRoster{army_faction_keywords(c).front(), dets,
                          available_dispositions(c, std::span<const std::string>(dets)).front(),
                          ArmyWarlord{0, l.units[0].models.front().type}};
    for (const Json& u : units) l.units.push_back(army_unit(u));
    return l;
}

// Side A the Necrons' units `a` (army rules on), side B the stock Tyranids' units `b`.
inline Json battle_json(const std::vector<Json>& a, const std::vector<Json>& b = {termagants()},
                        const std::string& detachment = "Awakened Dynasty") {
    Json scenario = small_battle(a, b);
    scenario["points_limit"] = 2000;
    scenario["sides"]["A"]["deployment_zone"]["depth_in"] = 20;
    add_army_rules(scenario, necrons_list(a, detachment), tyranids_strike_force(), factions().all, factions().resolve);
    return scenario;
}
inline GameState battle(const std::vector<Json>& a, const std::vector<Json>& b = {termagants()},
                        const std::string& detachment = "Awakened Dynasty") {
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

// A record of the milestone: data/rules/necrons/<file>.json.
inline Json record_json(const std::string& file) {
    return read_json_file(repo_root() / "data/rules/necrons" / (file + ".json"));
}
inline RuleRecord parsed(const std::string& file) { return parse_rule_record(record_json(file), file); }

// The parser's refusal of `record`, or "accepted".
inline std::string record_refusal(const Json& record) {
    try {
        (void)parse_rule_record(record, "test");
    } catch (const DataError& e) {
        return e.what();
    }
    return "accepted";
}
inline bool has(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

// Whether record `record` is attached to unit `unit` (D-148).
inline bool attached_to(const GameState& gs, std::uint32_t record, UnitId unit) {
    return std::any_of(gs.army_rules->attachments.begin(), gs.army_rules->attachments.end(),
                       [&](const RecordAttachment& a) { return a.record == record && a.unit && *a.unit == unit; });
}

inline GameState at(GameState gs, Stage stage, Side turn, int round = 1) {
    gs.flow.stage = stage;
    gs.flow.battle_round = round;
    gs.flow.turn_in_round = turn == gs.first_turn ? 0 : 1;
    gs.command_points = {3, 3};
    return gs;
}

inline std::string weapon_named(const Model& m, WeaponKind kind) {
    for (const Weapon& w : m.weapons) {
        if (w.kind == kind) return w.name;
    }
    throw std::logic_error("no weapon of that kind");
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

// Plays neutral answers until `stop` holds (at most `guard` decisions).
template <typename Stop>
void drive(GameState& gs, Stop stop, int guard = 800) {
    for (int i = 0; i < guard && gs.pending && !stop(gs); ++i) apply_action_paced(gs, decider(gs), neutral(gs));
    ASSERT_TRUE(stop(gs)) << (gs.pending ? describe(gs, *gs.pending) : std::string("no decision"));
}

template <typename D>
bool deciding(const GameState& gs, Side side) {
    return gs.pending && std::holds_alternative<D>(gs.pending->kind) && gs.pending->side == side;
}

// Validates and applies `a` (paced) with no dice.
inline std::vector<GameEvent> paced(GameState& gs, const GameAction& a) {
    ScriptedDice none{std::vector<int>{}};
    const ValidationResult v = validate_action(gs, gs.pending->side, a);
    EXPECT_TRUE(v.ok()) << (v.ok() ? std::string() : v.reasons.front());
    auto events = apply_action_paced(gs, gs.pending->side, a, none);
    EXPECT_EQ(none.remaining(), 0u);
    return events;
}

// Answers the pending RollDice with `faces`.
inline std::vector<GameEvent> roll(GameState& gs, std::vector<int> faces) {
    EXPECT_TRUE(roll_pending(gs)) << (gs.pending ? describe(gs, *gs.pending) : std::string("no decision"));
    const auto& d = std::get<decision::RollDice>(gs.pending->kind);
    ScriptedDice dice{std::move(faces)};
    auto events = apply_action_paced(gs, gs.pending->side, action::RollDice{d.roll, d.unit}, dice);
    EXPECT_EQ(dice.remaining(), 0u);
    return events;
}

inline std::string refusal(const GameState& gs, Side side, const GameAction& a) {
    const ValidationResult v = validate_action(gs, side, a);
    return v.ok() ? std::string() : v.reasons.front();
}

// The UseRule that uses effect `effect` of record `record` now (a triggered rule's window), if offered.
inline std::optional<action::UseRule> rule_offer(const GameState& gs, Side side, std::uint32_t record, std::uint32_t effect) {
    if (!gs.pending || gs.pending->side != side) return std::nullopt;
    for (const GameAction& a : legal_actions(gs, side)) {
        const auto* u = std::get_if<action::UseRule>(&a);
        if (u != nullptr && u->record == record && u->effect == effect) return *u;
    }
    return std::nullopt;
}

inline float gap_in(const GameState& gs, UnitId a, UnitId b) {
    float best = 1e9f;
    for (const Model& x : gs.find_unit(a)->models) {
        for (const Model& y : gs.find_unit(b)->models) best = std::min(best, base_distance(pose_of(x), pose_of(y)));
    }
    return best / MM_PER_INCH;
}

// A survey row's name as the report's key spells it: one space where BSData has two, and the typographic apostrophe
// (U+2019) as the survey's ASCII one.
inline std::string spaced(const std::string& name) {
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

}  // namespace m187
