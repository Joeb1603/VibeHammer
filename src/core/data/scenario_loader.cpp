#include "core/data/scenario_loader.hpp"

#include "core/rules/core_abilities.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <utility>
#include <limits>
#include <map>
#include <string>
#include <initializer_list>
#include <string_view>
#include <vector>

#include "core/data/attachment.hpp"
#include "core/data/formation.hpp"
#include "core/data/primary_cards.hpp"
#include "core/data/secondary_cards.hpp"
#include "core/data/unit_files.hpp"
#include "core/data/load_error.hpp"
#include "core/geometry/coherency.hpp"
#include "core/geometry/distance.hpp"
#include "core/geometry/oval.hpp"
#include "core/geometry/pose.hpp"
#include "core/geometry/units.hpp"
#include "core/model/keywords.hpp"
#include "core/state/battlefield_roles.hpp"
#include "core/state/deployment.hpp"
#include "core/state/deployment_map.hpp"
#include "core/state/transports.hpp"
#include "core/state/mission_queries.hpp"
#include "core/state/objectives.hpp"
#include "core/state/points_destroyed.hpp"
#include "core/state/queries.hpp"
#include "core/state/terrain.hpp"
#include "core/rules/aircraft.hpp"
#include "core/rules/scoring.hpp"
#include "core/rules/secondaries.hpp"
#include "core/rules/securing.hpp"
#include "core/rules/surging.hpp"
#include "core/rules/unit_actions.hpp"
#include "core/serialization/json.hpp"
#include "core/data/record_attachments.hpp"
#include "core/state/army_rules.hpp"

namespace wh40k::core {

using Json = nlohmann::json;

namespace {

// M181d (D-203): a datasheet's wargear for the records' attachments (an option's non-weapon wargear's bearers)
std::vector<ModelWargear> part_wargear(const Datasheet& ds) {
    return ds.list_building ? ds.list_building->wargear : std::vector<ModelWargear>{};
}

[[noreturn]] void fail(const std::string& what) {
    throw DataError("scenario: " + what);
}

// `where` is a by-value string_view so a string literal argument doesn't bind a temporary
// std::string to a reference parameter (GCC 13 -Wdangling-reference false positive).
const Json& require(const Json& j, const char* key, std::string_view where) {
    if (!j.is_object() || !j.contains(key)) {
        fail(std::string(where) + ": missing field '" + key + "'");
    }
    return j.at(key);
}

float require_inches(const Json& j, const char* key, const std::string& where) {
    const Json& e = require(j, key, where);
    if (!e.is_number()) {
        fail(where + ": field '" + key + "' must be a number of inches");
    }
    return e.get<float>();
}

Side parse_side(const std::string& s) {
    if (s == "A") return Side::A;
    if (s == "B") return Side::B;
    fail("unknown side '" + s + "'");
}

BattlefieldEdge parse_edge(const std::string& s) {
    if (s == "north") return BattlefieldEdge::North;
    if (s == "south") return BattlefieldEdge::South;
    if (s == "east") return BattlefieldEdge::East;
    if (s == "west") return BattlefieldEdge::West;
    fail("unknown battlefield edge '" + s + "'");
}

std::string side_name(Side s) { return s == Side::A ? "A" : "B"; }

// M139 (D-141): a format-2 roster's unit as custom_battle_scenario writes it: "warlord" (the model type whose first model
// gains the WARLORD keyword, 25.04; one per side), "enhancement" ({"name", "model"?}: the first model of that type has
// it, or every model when no model is named), and "bodyguards" (the roster's 19.01 list where it differs from the
// datasheet's: D-139, D-140). The list checks are army_problems'; this reads them into the state.
void read_roster_fields(const Json& uj, Datasheet& ds, Unit& unit, const std::string& where, int& warlords) {
    const auto first_of = [&](const std::string& type, const char* what) -> Model& {
        for (Model& m : unit.models) {
            if (m.type_name == type) return m;
        }
        fail(where + ": 25.04 (D-141): the " + what + " '" + type + "' is not a model of the unit");
    };
    if (uj.contains("warlord")) {
        const Json& w = uj.at("warlord");
        if (!w.is_string()) fail(where + ": 25.04 (D-141): 'warlord' must be a model type of the unit");
        first_of(w.get<std::string>(), "Warlord's model").warlord = true;
        if (++warlords > 1) fail(where + ": 25.04 (D-141): a side has one WARLORD model");
    }
    if (uj.contains("enhancement")) {
        const Json& e = uj.at("enhancement");
        if (!e.is_object() || !e.contains("name") || !e.at("name").is_string() || e.at("name").get<std::string>().empty() ||
            (e.contains("model") && !e.at("model").is_string()) || e.size() != (e.contains("model") ? 2u : 1u)) {
            fail(where + ": 25.04 (D-141): 'enhancement' must be {\"name\", \"model\"?}");
        }
        const std::string name = e.at("name").get<std::string>();
        if (e.contains("model")) {
            first_of(e.at("model").get<std::string>(), "enhancement's model").enhancement = name;
        } else {
            for (Model& m : unit.models) m.enhancement = name;  // an Upgrade on a non-CHARACTER unit: the unit's
        }
    }
    if (uj.contains("mark")) {
        // M162 (D-168): the keyword a detachment's muster rule made it gain (the Marks of Chaos), on its datasheet's
        // keywords (an attached part's own, 19.03).
        const Json& m = uj.at("mark");
        if (!m.is_string() || m.get<std::string>().empty()) fail(where + ": 25.04 (D-168): 'mark' must be a keyword");
        const std::string mark = m.get<std::string>();
        const auto same = [&mark](const std::string& k) {
            return std::equal(k.begin(), k.end(), mark.begin(), mark.end(), [](char a, char b) {
                return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
            });
        };
        if (std::none_of(ds.keywords.begin(), ds.keywords.end(), same)) {
            ds.keywords.push_back(mark);
            unit.keywords.push_back(mark);
        }
    }
    if (uj.contains("gains")) {
        // M168 (D-174): the keywords and core abilities the roster's detachment rules gave it (Leader-beasts'
        // BATTLELINE, a selected Trygon's CHARACTER, Masters of Misdirection's Infiltrators), on its datasheet's (an
        // attached part's own, 19.03).
        const Json& g = uj.at("gains");
        const auto names = [&](const char* key) {
            std::vector<std::string> out;
            if (!g.contains(key)) return out;
            const Json& v = g.at(key);
            if (!v.is_array() || v.empty() ||
                std::any_of(v.begin(), v.end(), [](const Json& x) { return !x.is_string() || x.get<std::string>().empty(); })) {
                fail(where + ": 25.04 (D-174): 'gains' lists keywords, core abilities and the rules they are from");
            }
            return v.get<std::vector<std::string>>();
        };
        if (!g.is_object() || std::any_of(g.items().begin(), g.items().end(), [](const auto& kv) {
                return kv.key() != "keywords" && kv.key() != "abilities" && kv.key() != "rules";
            })) {
            fail(where + ": 25.04 (D-174): 'gains' is {\"rules\", \"keywords\"?, \"abilities\"?}");
        }
        const std::vector<std::string> rules = names("rules");
        if (rules.empty()) fail(where + ": 25.04 (D-174): 'gains' names the rules they are from");
        const auto same = [](const std::string& a, const std::string& b) {
            return std::equal(a.begin(), a.end(), b.begin(), b.end(), [](char x, char y) {
                return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y));
            });
        };
        for (const std::string& k : names("keywords")) {
            if (std::none_of(ds.keywords.begin(), ds.keywords.end(), [&](const std::string& x) { return same(x, k); })) {
                ds.keywords.push_back(k);
                unit.keywords.push_back(k);
            }
        }
        for (const std::string& a : names("abilities")) {
            AbilityText t = make_ability_text(a, "Gained from " + rules.front() + " (D-174).");
            if (!t.ability || std::holds_alternative<unit_ability::Unknown>(*t.ability)) {
                fail(where + ": 25.04 (D-174): '" + a + "' is not a core ability");
            }
            if (std::none_of(ds.abilities.begin(), ds.abilities.end(), [&](const AbilityText& x) { return same(x.name, a); })) {
                ds.abilities.push_back(t);
                unit.abilities.push_back(std::move(t));
            }
        }
    }
    if (uj.contains("bodyguards")) {
        const Json& b = uj.at("bodyguards");
        if (!b.is_array() || std::any_of(b.begin(), b.end(), [](const Json& n) { return !n.is_string(); })) {
            fail(where + ": 19.01 (D-141): 'bodyguards' must be a list of datasheet names");
        }
        ds.bodyguards = b.get<std::vector<std::string>>();
    }
    if (uj.contains("role")) {
        // M181b (D-199, LS2): "replace this unit's Leader ability with the Support ability" (Captain of the Honour
        // Guard, by the roster: army_problems checks it).
        if (uj.at("role") != "support" || leader_role(ds) != AttachedRole::Leader) {
            fail(where + ": 24.34 (D-199): 'role' is \"support\", for a unit with the Leader ability");
        }
        ds = as_support(ds);
        unit.abilities = ds.abilities;
    }
    // M210 (D-240): the unit's own Declare Battle Formations rules (its records' muster parts, by the roster).
    if (uj.contains("joins")) ds.joins = parse_unit_join(uj.at("joins"), "scenario: " + where + " 'joins'");
    if (uj.contains("leaders")) ds.leaders = parse_leader_limit(uj.at("leaders"), "scenario: " + where + " 'leaders'");
}

// M181b (D-199, LS1): the models of a unit split in the Declare Battle Formations step that form its second unit: those
// of the "types" ({"types": [...]}), or the second half of its models in their order ({"equal": true}: the first has
// the odd one). Each unit has one or more models.
std::vector<std::size_t> split_models(const Unit& unit, const Json& split, const std::string& where) {
    const bool equal = split.is_object() && split.size() == 1 && split.contains("equal") && split.at("equal") == true;
    const bool types = split.is_object() && split.size() == 1 && split.contains("types") && split.at("types").is_array() &&
                       !split.at("types").empty() &&
                       std::all_of(split.at("types").begin(), split.at("types").end(),
                                   [](const Json& t) { return t.is_string() && !t.get<std::string>().empty(); });
    if (!equal && !types) fail(where + ": 25.04 (D-199): 'split' is {\"equal\": true} or {\"types\": [model types]}");
    std::vector<std::size_t> out;
    for (std::size_t m = 0; m < unit.models.size(); ++m) {
        if (equal) {
            if (m >= unit.models.size() - unit.models.size() / 2) out.push_back(m);
        } else {
            for (const Json& t : split.at("types")) {
                if (t.get<std::string>() == unit.models[m].type_name) out.push_back(m);
            }
        }
    }
    if (out.empty() || out.size() == unit.models.size()) {
        fail(where + ": 25.04 (D-199): a split makes two units of one or more models each");
    }
    return out;
}

// 02.06 / 02.07: build the unit's models from the scenario's model groups.
std::vector<Model> build_models(const Datasheet& ds, const Json& groups, const std::string& where) {
    std::vector<Model> models;
    std::map<std::string, int> per_type;
    for (const Json& g : groups) {
        const std::string type = require(g, "type", where).get<std::string>();
        const ModelTypeSheet* mt = ds.find_model_type(type);
        if (mt == nullptr) {
            fail(where + ": 02.06: datasheet '" + ds.name + "' has no model type '" + type + "'");
        }
        const Json& count_j = require(g, "count", where);
        if (!count_j.is_number_integer() || count_j.get<int>() < 1) {
            fail(where + ": model group '" + type + "' count must be a positive integer");
        }
        const int count = count_j.get<int>();
        per_type[type] += count;

        std::vector<Weapon> weapons;
        for (const Json& wn : require(g, "weapons", where)) {
            const std::string weapon_name = wn.get<std::string>();
            const Weapon* w = ds.find_weapon(weapon_name);
            if (w == nullptr) {
                fail(where + ": 02.04: datasheet '" + ds.name + "' has no weapon '" + weapon_name + "'");
            }
            if (std::find(mt->weapon_options.begin(), mt->weapon_options.end(), weapon_name) ==
                mt->weapon_options.end()) {
                fail(where + ": 02.07: '" + type + "' cannot be equipped with '" + weapon_name + "'");
            }
            weapons.push_back(*w);
        }

        for (int i = 0; i < count; ++i) {
            Model m;
            m.type_name = type;
            m.characteristics = mt->characteristics;
            m.base = mt->base;
            m.wounds_remaining = mt->characteristics.wounds;
            m.weapons = weapons;
            models.push_back(std::move(m));
        }
    }

    // 02.06 unit composition.
    for (const ModelTypeSheet& mt : ds.model_types) {
        const auto it = per_type.find(mt.name);
        const int n = it == per_type.end() ? 0 : it->second;
        if (n < mt.min || n > mt.max) {
            fail(where + ": 02.06: '" + mt.name + "' count " + std::to_string(n) + " outside " +
                 std::to_string(mt.min) + "-" + std::to_string(mt.max));
        }
    }
    const int total = static_cast<int>(models.size());
    if (total < ds.min_models || total > ds.max_models) {
        fail(where + ": 02.06: unit size " + std::to_string(total) + " outside " +
             std::to_string(ds.min_models) + "-" + std::to_string(ds.max_models));
    }
    return models;
}

// 03.02 Set up: unit in coherency (03.03); D-009: wholly within its deployment zone.
void check_set_up(const Unit& unit, const Rect& zone, const std::string& where) {
    const CoherencyResult coh = unit_coherency(unit);
    if (!coh.ok()) {
        std::string msg = where + ": 03.03: unit '" + unit.name + "' is not in coherency:";
        for (const ModelId id : coh.isolated) {
            msg += " model " + std::to_string(id.v) + " is more than 2\" from every other model;";
        }
        for (const ModelId id : coh.too_far) {
            msg += " model " + std::to_string(id.v) + " is more than 9\" from another model;";
        }
        fail(msg);
    }
    for (const Model& m : unit.models) {
        if (!wholly_within(zone, pose_of(m))) {  // D-074: by the base's extents at its facing
            fail(where + ": D-009: model " + std::to_string(m.id.v) + " of '" + unit.name +
                 "' is not wholly within its deployment zone");
        }
    }
}

// 03.02 "All other requirements and restrictions are met" / D-064 (as D-027 for moves, 03.01): no
// model is set up on another model. Bases in contact are fine (the D-008 formations touch); any pair,
// friendly or enemy, that intersects by more than EPS_MM is corrupt data.
void check_no_overlap(const GameState& gs) {
    struct Placed {
        const Unit* unit;
        const Model* model;
    };
    std::vector<Placed> all;
    for (const Unit& u : gs.units) {
        for (const Model& m : u.models) {
            all.push_back({&u, &m});
        }
    }
    for (std::size_t i = 0; i < all.size(); ++i) {
        for (std::size_t j = i + 1; j < all.size(); ++j) {
            const Model& a = *all[i].model;
            const Model& b = *all[j].model;
            if (bases_overlap(pose_of(a), pose_of(b))) {  // D-074: each base with its facing
                fail("03.02 / D-064: model " + std::to_string(a.id.v) + " of unit " +
                     std::to_string(all[i].unit->id.v) + " '" + all[i].unit->name + "' overlaps model " +
                     std::to_string(b.id.v) + " of unit " + std::to_string(all[j].unit->id.v) + " '" +
                     all[j].unit->name + "'");
            }
        }
    }
}

// 03.02: a set-up unit must be unengaged (03.04).
void check_unengaged(const GameState& gs) {
    for (const Unit& u : gs.units) {
        const std::vector<UnitId> engaged = engaged_enemy_units(gs, u);
        if (!engaged.empty()) {
            fail("03.02: unit '" + u.name + "' is set up engaged (03.04) with unit " +
                 std::to_string(engaged.front().v));
        }
    }
}

GameState build_game_state_impl(const Json& scenario, const DatasheetResolver& resolve, const JsonFileResolver& files,
                                std::vector<BuiltPart>* parts = nullptr);

// M110 (D-112): 20.01: each side's strategic reserves at most 50% of the points limit (which they need, as their
// points). M168b (D-175): the units in `uncounted` (Aerial Seeding's), with the units embarked within them, count toward
// no limit. M171 (D-178): the limit by reference (GCC 13 at -O3 flagged the copy of a disengaged optional as maybe
// uninitialised, a false positive that -Werror turned into a failed Release build).
void check_reserves_limit(const GameState& gs, const std::optional<int>& points_limit,
                          const std::vector<UnitId>& uncounted) {
    for (const Side side : {Side::A, Side::B}) {
        long long points = 0;
        for (const Unit& u : gs.reserves) {
            if (u.side != side || std::find(uncounted.begin(), uncounted.end(), u.id) != uncounted.end()) continue;
            // M111 (D-113): with the units embarked within it (20.01).
            std::vector<const Unit*> counted{&u};
            for (const EmbarkedUnit& e : gs.embarked) {
                if (e.transport == u.id) counted.push_back(&e.unit);
            }
            for (const Unit* c : counted) {
                if (c->points <= 0) {
                    fail("side " + side_name(side) + " unit '" + c->name + "': 20.01 (D-112): a unit in strategic "
                         "reserves needs its points (the 50% limit counts them)");
                }
                points += c->points;
            }
        }
        if (points == 0) continue;
        if (!points_limit) {
            fail("root: 20.01 (D-112): side " + side_name(side) + " has units in strategic reserves, so the scenario needs "
                 "\"points_limit\" (their combined points can't exceed 50% of it)");
        }
        if (2 * points > *points_limit) {
            fail("side " + side_name(side) + ": 20.01 (D-112): its units in strategic reserves cost " + std::to_string(points) +
                 " points, more than 50% of the points limit of " + std::to_string(*points_limit));
        }
    }
}

// M104 (D-106): a core ability the engine applies must be readable: a unit whose Feel No Pain (24.12) or Deadly Demise
// (24.08) is an unreadable instance (unit_ability::Unknown, e.g. "Feel No Pain 5+*", "Deadly Demise" without its X) is
// refused, never played with the ability ignored. M105 (D-107): Fights First (24.13), Lone Operative (24.24) and
// Stealth (24.33) too ("Lone Operative 6" without its inch mark, "Stealth (Aura)"). M106 (D-108): Scouts (24.31) and
// Infiltrators (24.20) too ("Scouts 6" without its inch mark, "Infiltrators (Aura)").
const char* applied_ability_rule(const std::string& ability) {
    for (const auto& [name, rule] : {std::pair{"Feel No Pain", "24.12"}, std::pair{"Deadly Demise", "24.08"},
                                     std::pair{"Fights First", "24.13"}, std::pair{"Lone Operative", "24.24"},
                                     std::pair{"Stealth", "24.33"}, std::pair{"Scouts", "24.31"},
                                     std::pair{"Infiltrators", "24.20"}, std::pair{"Deep Strike", "24.09"},
                                     std::pair{"Firing Deck", "24.14"}}) {  // M111 (D-113)
        if (ability == name) return rule;
    }
    return nullptr;  // not applied yet: shown only (D-105)
}

}  // namespace

std::optional<std::string> refused_ability_problem(const std::vector<AbilityText>& abilities,
                                                   const std::string& unit_name) {
    for (const unit_ability::Unknown& a : unreadable_core_abilities(abilities)) {
        const char* rule = applied_ability_rule(a.ability);
        if (rule == nullptr) continue;
        // D-144 follow-up: a Feel No Pain the fetch tool couldn't name from the datasheet's own text (no X, an asterisk
        // whose condition isn't a plain restriction of 24.12) is still refused, never ignored.
        const std::string decision = a.ability == "Feel No Pain"    ? "D-106, D-144"
                                     : a.ability == "Deadly Demise" ? "D-106"
                                     : (a.ability == "Scouts" || a.ability == "Infiltrators")      ? "D-108"
                                     : a.ability == "Deep Strike"                                  ? "D-112"
                                     : a.ability == "Firing Deck"                                  ? "D-113"
                                                                                                    : "D-107";
        return std::string(rule) + ": unit '" + unit_name + "' has \"" + a.text + "\", whose " + a.ability +
               " can't be read; the engine applies " + a.ability + ", so the unit is refused (" + decision + ")";
    }
    return std::nullopt;
}

namespace {

void check_applied_abilities_readable(const GameState& state) {
    const auto check = [](const Unit& u) {
        // D-109 (M107): every part of an attached unit.
        if (const auto p = refused_ability_problem(all_part_abilities(u), u.name)) throw DataError(*p);
    };
    for (const Unit& u : state.units) check(u);
    for (const Unit& u : state.undeployed) check(u);
    for (const Unit& u : state.reserves) check(u);  // M110 (D-112)
    for (const EmbarkedUnit& e : state.embarked) check(e.unit);  // M111 (D-113)
}

}  // namespace

namespace {

// M174b (D-189, TP2): 18.01 for the units starting embarked, with the records attached (their "transport_spaces" and
// "embark_as_bodyguard"), in the file's order.
void check_embarked_capacity(const GameState& state) {
    for (std::size_t i = 0; i < state.embarked.size(); ++i) {
        const EmbarkedUnit& e = state.embarked[i];
        const Unit* t = find_unit_anywhere(state, e.transport);
        if (t == nullptr) continue;
        TransportLoad used;
        for (std::size_t k = 0; k < i; ++k) {
            if (state.embarked[k].transport == e.transport && t->transport) {
                used += unit_load(*t->transport, state.embarked[k].unit, &state, t);
            }
        }
        if (auto problem = capacity_problem(*t, e.unit, used, &state)) {
            throw DataError("scenario unit '" + e.unit.name + "': " + *problem);
        }
    }
}

}  // namespace

GameState build_game_state(const Json& scenario, const DatasheetResolver& resolve) {
    return build_game_state(scenario, resolve, [](const std::string& path) -> Json {
        throw DataError("scenario: D-120: '" + path + "' names a file, which needs a scenario loaded from disk (load_scenario)");
    });
}

GameState build_game_state(const Json& scenario, const DatasheetResolver& resolve, const JsonFileResolver& files) {
    try {
        std::vector<BuiltPart> parts;
        GameState state = build_game_state_impl(scenario, resolve, files, &parts);
        check_applied_abilities_readable(state);
        // M145 (D-147): army rules on: each side's rules inventory (add_army_rules), carried by the state. M146 (D-148):
        // with the records of the rules they apply, attached to the units as formed.
        if (scenario.contains("army_rules")) {
            ArmyRulesState rules = scenario.at("army_rules").get<ArmyRulesState>();
            attach_records(state, rules, parts);
            state.army_rules = rules;
            build_rule_templates(state, rules, parts, resolve);  // M168b (D-175)
            // M110 (D-112): 20.01's 50%, Aerial Seeding's units uncounted (M168b, D-175; the limit was read by
            // build_game_state_impl).
            const std::optional<int> limit =
                scenario.contains("points_limit") ? std::optional<int>(scenario.at("points_limit").get<int>()) : std::nullopt;
            check_reserves_limit(state, limit, uncounted_reserves(rules));
            check_embarked_capacity(state);  // M174b (D-189)
            state.army_rules = std::move(rules);
        }
        return state;
    } catch (const Json::exception& e) {
        // Wrong JSON types etc. are corrupt data too.
        throw DataError(std::string("scenario: ") + e.what());
    }
}

GameState layout_preview_state(const Json& layout, const JsonFileResolver& files, const std::string& where) {
    // A scenario as a mission-pack game builds it from the layout (expand_mission_pack), with no units: the layout's
    // objectives scoring no VP, its map's battlefield and zones, its terrain.
    const LayoutFile l = parse_layout_file(layout, where);
    try {
        const Json map = files(l.deployment_map);
        if (!map.is_object() || !map.contains("battlefield_in")) {
            fail("D-128: '" + l.deployment_map + "' is not a deployment map");
        }
        Json objectives = Json::array();
        for (Json o : l.objectives) {
            o["vp"] = Json{{"A", 0}, {"B", 0}};
            objectives.push_back(std::move(o));
        }
        const auto side = [](const char* name) { return Json{{"name", name}, {"units", Json::array()}}; };
        Json scenario = Json::object();
        scenario["name"] = l.name;
        scenario["battlefield"] = Json{{"width_in", map.at("battlefield_in").at("width")},
                                       {"depth_in", map.at("battlefield_in").at("depth")}};
        scenario["battle_rounds"] = 5;
        scenario["first_turn"] = "A";
        scenario["deployment"] = "alternating";
        scenario["deployment_map"] = l.deployment_map;
        scenario["attacker"] = "A";
        scenario["result"] = "mission";
        scenario["mission"] = Json{{"first_scoring_round", 1},
                                   {"kill_vp", Json{{"points", 25}, {"vp", 1}}},
                                   {"objectives", std::move(objectives)}};
        scenario["terrain"] = l.terrain;
        scenario["sides"] = Json{{"A", side("Side A")}, {"B", side("Side B")}};
        return build_game_state(
            scenario,
            [](const std::string& unit_file) -> Datasheet {
                fail("D-131: a layout has no units ('" + unit_file + "')");
            },
            files);
    } catch (const DataError& e) {
        throw DataError(where + ": " + e.what());
    } catch (const Json::exception& e) {
        throw DataError(where + ": " + e.what());
    }
}

namespace {

int require_int(const Json& j, const char* key, const std::string& where) {
    const Json& e = require(j, key, where);
    if (!e.is_number_integer() || e.get<std::int64_t>() < std::numeric_limits<int>::min() ||
        e.get<std::int64_t>() > std::numeric_limits<int>::max()) {
        fail(where + ": field '" + key + "' must be an integer, not " + e.dump());
    }
    return e.get<int>();
}

// D-084 (M86): the "mission" block, in inches like the rest of the file. Its numbers are checked against the state by
// check_mission_data once the units are built.
// M118 (D-120): a key of `j` not in `allowed` is refused (a mission file's and a deployment map's keys).
void refuse_unknown_keys(const Json& j, std::initializer_list<std::string_view> allowed, const std::string& where) {
    for (auto it = j.begin(); it != j.end(); ++it) {
        if (std::find(allowed.begin(), allowed.end(), it.key()) == allowed.end()) {
            fail(where + ": D-120: unknown field '" + it.key() + "'");
        }
    }
}

// M123 (D-125): a mission file's "primaries": {"A": "<card file>", "B": "<card file>"}, each side's primary mission
// card (data/missions/primaries/), attached after the file's own cards: A's then B's. The two must be the matrix's pair
// (each the card of its deck against the other's deck).
void attach_primaries(GameState& gs, const Json& mission, const JsonFileResolver& files, const std::string& where) {
    if (!mission.contains("primaries")) return;
    const Json& p = mission.at("primaries");
    if (!p.is_object() || p.size() != 2 || !p.contains("A") || !p.contains("B") || !p.at("A").is_string() ||
        !p.at("B").is_string()) {
        fail(where + ": D-125: 'primaries' names a card file for each side: {\"A\": \"<path>\", \"B\": \"<path>\"}");
    }
    std::vector<PrimaryCardFile> cards;
    for (const Side side : {Side::A, Side::B}) {
        const std::string path = p.at(side == Side::A ? "A" : "B").get<std::string>();
        cards.push_back(parse_primary_card(files(path), side, where + ": primary card '" + path + "'"));
    }
    if (cards[0].opponent_deck != cards[1].deck || cards[1].opponent_deck != cards[0].deck) {
        fail(where + ": D-125: the primary cards are not a pair of the matrix: '" + cards[0].card.name + "' is " +
             std::string(force_disposition_title(cards[0].deck)) + " against " +
             std::string(force_disposition_title(cards[0].opponent_deck)) + ", '" + cards[1].card.name + "' " +
             std::string(force_disposition_title(cards[1].deck)) + " against " +
             std::string(force_disposition_title(cards[1].opponent_deck)));
    }
    for (const PrimaryCardFile& c : cards) attach_primary_card(gs, c);
}

// M118 (D-120): a mission file (data/missions/): "kind": "vibehammer-mission", with a "name" and the rule it plays
// ("rule"); its other keys are D-084's block. Such a file refuses unknown keys; an inline block (no "kind") reads as
// before, with an optional "kind" per objective.
TerrainShape parse_terrain_shape(const Json& j, const std::string& where);  // below (D-087)

Mission parse_mission(const Json& j, const std::string& where = "mission") {
    if (!j.is_object()) fail(where + ": D-084: must be an object");
    Mission m;
    const bool file = j.contains("kind");
    if (file) {
        if (!j.at("kind").is_string() || j.at("kind").get<std::string>() != "vibehammer-mission") {
            fail(where + ": D-120: a mission file's kind is \"vibehammer-mission\", not " + j.at("kind").dump());
        }
        refuse_unknown_keys(j, {"kind", "name", "rule", "source", "first_scoring_round", "kill_vp", "objectives", "mission_state",
                                "cards", "vp_caps", "primaries", "secondary_deck"},
                           where);
        // M127 (D-129): a mission-pack game's deck is taken out of its mission file before this (expand_mission_pack).
        if (j.contains("secondary_deck")) {
            fail(where + ": D-129: a secondary deck is played only in a mission-pack game (\"mission_pack\")");
        }
        const Json& name = require(j, "name", where);
        if (!name.is_string() || name.get<std::string>().empty()) fail(where + ": D-120: a mission file needs a name");
        m.name = name.get<std::string>();
        for (const char* key : {"rule", "source"}) {
            if (j.contains(key) && !j.at(key).is_string()) fail(where + ": field '" + key + "' must be a string");
        }
    } else if (j.contains("name")) {
        fail(where + ": D-120: a mission's name is given in a mission file (\"kind\": \"vibehammer-mission\")");
    }
    if (j.contains("mission_state")) {
        // M119 (D-121): the game keeps the cards' tags, operation markers and the turn history.
        if (!j.at("mission_state").is_boolean()) fail(where + ": D-121: 'mission_state' must be true or false");
        if (j.at("mission_state").get<bool>()) m.state = MissionState{};
    }
    if (j.contains("cards")) {
        // M121 (D-123): the mission cards (core/state/scoring.hpp), read strictly; check_scoring_data checks them once
        // the game is built.
        if (!j.at("cards").is_array()) fail(where + ": D-123: 'cards' must be an array of cards");
        for (const Json& c : j.at("cards")) m.cards.push_back(c.get<ScoringCard>());
    }
    if (j.contains("vp_caps")) m.vp_caps = j.at("vp_caps").get<VpCaps>();
    m.first_scoring_round = require_int(j, "first_scoring_round", where);
    const Json& kill = require(j, "kill_vp", where);
    m.kill_points = require_int(kill, "points", where + ".kill_vp");
    m.kill_vp = require_int(kill, "vp", where + ".kill_vp");
    const Json& objectives = require(j, "objectives", where);
    if (!objectives.is_array()) fail(where + ": D-084: 'objectives' must be an array");
    for (std::size_t i = 0; i < objectives.size(); ++i) {
        const Json& o = objectives[i];
        const std::string owhere = where + ".objectives[" + std::to_string(i) + "]";
        if (file) refuse_unknown_keys(o, {"name", "x_in", "y_in", "diameter_in", "polygon_in", "marker", "vp", "kind"}, owhere);
        ObjectiveArea a;
        if (o.contains("kind")) {
            // M118 (D-120): home, central or expansion.
            const Json& k = o.at("kind");
            const std::optional<ObjectiveKind> kind =
                k.is_string() ? objective_kind_from_name(k.get<std::string>()) : std::nullopt;
            if (!kind || *kind == ObjectiveKind::Unspecified) {
                fail(owhere + ": D-120: unknown objective kind " + k.dump() + " (home, central or expansion)");
            }
            a.kind = *kind;
        }
        const Json& name = require(o, "name", owhere);
        if (!name.is_string()) fail(owhere + ": field 'name' must be a string");
        a.name = name.get<std::string>();
        if (o.contains("polygon_in")) {
            // M129 (D-131): a terrain objective of any convex shape, its area's polygon in inches (either winding).
            for (const char* key : {"x_in", "y_in", "diameter_in", "marker"}) {
                if (o.contains(key)) fail(owhere + ": D-131: an objective with 'polygon_in' takes no '" + key + "'");
            }
            const TerrainShape s = parse_terrain_shape(Json{{"polygon_in", o.at("polygon_in")}}, owhere);
            ObjectiveArea shaped = objective_from_polygon(a.name, s.vertices);
            shaped.kind = a.kind;
            a = std::move(shaped);
            const Json& vp = require(o, "vp", owhere);
            a.vp[side_index(Side::A)] = require_int(vp, "A", owhere + ".vp");
            a.vp[side_index(Side::B)] = require_int(vp, "B", owhere + ".vp");
            m.objectives.push_back(std::move(a));
            continue;
        }
        a.centre = Position{inches_to_mm(require_inches(o, "x_in", owhere)), inches_to_mm(require_inches(o, "y_in", owhere)),
                            0.0f};
        if (o.contains("marker")) {
            // D-094 (14.01.01): an objective marker: 40 mm across, within range at 3"; no diameter of its own.
            if (!o.at("marker").is_boolean()) fail(owhere + ": field 'marker' must be true or false");
            a.marker = o.at("marker").get<bool>();
        }
        if (a.marker) {
            if (o.contains("diameter_in")) fail(owhere + ": D-094: an objective marker is 40 mm across; give no 'diameter_in'");
            a.diameter_mm = kObjectiveMarkerDiameterMm + 2.0f * kObjectiveMarkerRangeMm;
        } else {
            a.diameter_mm = inches_to_mm(require_inches(o, "diameter_in", owhere));
        }
        const Json& vp = require(o, "vp", owhere);
        a.vp[side_index(Side::A)] = require_int(vp, "A", owhere + ".vp");
        a.vp[side_index(Side::B)] = require_int(vp, "B", owhere + ".vp");
        m.objectives.push_back(std::move(a));
    }
    return m;
}

// D-087 (M88): a footprint in inches: "polygon_in": [[x, y], ...] (either winding; stored counter-clockwise) or
// "circle_in": {"x", "y", "diameter"}. Exactly one; check_terrain_data checks the shape itself.
TerrainShape parse_terrain_shape(const Json& j, const std::string& where) {
    const bool polygon = j.contains("polygon_in");
    const bool circle = j.contains("circle_in");
    if (polygon == circle) fail(where + ": D-087: give exactly one of 'polygon_in' and 'circle_in'");
    if (circle) {
        const Json& c = j.at("circle_in");
        const std::string cwhere = where + ".circle_in";
        return circle_shape(Position{inches_to_mm(require_inches(c, "x", cwhere)), inches_to_mm(require_inches(c, "y", cwhere)),
                                     0.0f},
                            inches_to_mm(require_inches(c, "diameter", cwhere)));
    }
    const Json& poly = j.at("polygon_in");
    if (!poly.is_array()) fail(where + ": D-087: 'polygon_in' must be an array of [x, y] points in inches");
    std::vector<Position> vertices;
    for (const Json& v : poly) {
        if (!v.is_array() || v.size() != 2 || !v[0].is_number() || !v[1].is_number()) {
            fail(where + ": D-087: each 'polygon_in' point is [x, y] in inches, not " + v.dump());
        }
        vertices.push_back(Position{inches_to_mm(v[0].get<float>()), inches_to_mm(v[1].get<float>()), 0.0f});
    }
    if (polygon_doubled_area(vertices) < 0.0) std::reverse(vertices.begin(), vertices.end());  // stored CCW
    return polygon_shape(std::move(vertices));
}

// D-087 (M88): the "terrain" block, in inches like the rest of the file. An area linked to a mission objective
// ("objective": its name) takes that objective's circle (14.01). check_terrain_data checks the rest once the units
// are built.
std::vector<TerrainArea> parse_terrain(const Json& j, const GameState& gs) {
    const std::string where = "terrain";
    if (!j.is_object()) fail(where + ": D-087: must be an object");
    const Json& areas = require(j, "areas", where);
    if (!areas.is_array()) fail(where + ": D-087: 'areas' must be an array");
    std::vector<TerrainArea> out;
    for (std::size_t i = 0; i < areas.size(); ++i) {
        const Json& a = areas[i];
        const std::string awhere = where + ".areas[" + std::to_string(i) + "]";
        TerrainArea area;
        const Json& name = require(a, "name", awhere);
        if (!name.is_string()) fail(awhere + ": field 'name' must be a string");
        area.name = name.get<std::string>();
        if (a.contains("objective")) {
            if (a.contains("polygon_in") || a.contains("circle_in")) {
                fail(awhere + ": D-087: an area linked to an objective takes the objective's circle (no 'polygon_in' or "
                              "'circle_in')");
            }
            const Json& o = a.at("objective");
            if (!o.is_string()) fail(awhere + ": field 'objective' must be an objective's name");
            area.objective = o.get<std::string>();
            const ObjectiveArea* objective = nullptr;
            if (gs.mission) {
                for (const ObjectiveArea& obj : gs.mission->objectives) {
                    if (obj.name == *area.objective) objective = &obj;
                }
            }
            if (objective == nullptr) {
                fail(awhere + ": D-087: no mission objective '" + *area.objective + "' to link the area to");
            }
            area.shape = objective->shape ? *objective->shape : circle_shape(objective->centre, objective->diameter_mm);
        } else {
            area.shape = parse_terrain_shape(a, awhere);
        }
        const Json& features = require(a, "features", awhere);
        if (!features.is_array()) fail(awhere + ": D-087: 'features' must be an array");
        for (std::size_t k = 0; k < features.size(); ++k) {
            const Json& f = features[k];
            const std::string fwhere = awhere + ".features[" + std::to_string(k) + "]";
            TerrainFeature feature;
            const Json& fname = require(f, "name", fwhere);
            if (!fname.is_string()) fail(fwhere + ": field 'name' must be a string");
            feature.name = fname.get<std::string>();
            const Json& cat = require(f, "category", fwhere);
            const std::optional<TerrainCategory> c =
                cat.is_string() ? terrain_category_from_name(cat.get<std::string>()) : std::nullopt;
            if (!c) fail(fwhere + ": D-087: unknown category " + cat.dump() + " (exposed, light or dense)");
            feature.category = *c;
            if (f.contains("height_in")) feature.height_mm = inches_to_mm(require_inches(f, "height_in", fwhere));
            feature.shape = parse_terrain_shape(f, fwhere);
            area.features.push_back(std::move(feature));
        }
        out.push_back(std::move(area));
    }
    return out;
}

// M118 (D-120): a deployment map file (data/deployments/), in inches: its kind, name, battlefield, the Attacker's and
// the Defender's edge and zone (convex polygon parts, circle cut-outs) and the territory line. Unknown keys are
// refused; check_and_build_map checks the rest and builds its geometry.
ZoneShape parse_zone_shape(const Json& j, const std::string& where) {
    if (!j.is_object()) fail(where + ": D-120: a zone is an object with 'parts' (and 'cutouts')");
    refuse_unknown_keys(j, {"parts", "cutouts"}, where);
    ZoneShape z;
    const Json& parts = require(j, "parts", where);
    if (!parts.is_array()) fail(where + ": D-120: 'parts' must be an array");
    for (std::size_t i = 0; i < parts.size(); ++i) {
        const std::string pwhere = where + ".parts[" + std::to_string(i) + "]";
        if (!parts[i].is_object()) fail(pwhere + ": D-120: a part is {\"polygon_in\": [[x, y], ...]}");
        refuse_unknown_keys(parts[i], {"polygon_in"}, pwhere);
        if (!parts[i].contains("polygon_in")) fail(pwhere + ": D-120: a part is a convex polygon ('polygon_in')");
        z.parts.push_back(parse_terrain_shape(parts[i], pwhere));
    }
    if (j.contains("cutouts")) {
        const Json& cuts = j.at("cutouts");
        if (!cuts.is_array()) fail(where + ": D-120: 'cutouts' must be an array");
        for (std::size_t i = 0; i < cuts.size(); ++i) {
            const std::string cwhere = where + ".cutouts[" + std::to_string(i) + "]";
            if (!cuts[i].is_object()) fail(cwhere + ": D-120: a cut-out is {\"circle_in\": {\"x\", \"y\", \"diameter\"}}");
            refuse_unknown_keys(cuts[i], {"circle_in"}, cwhere);
            if (!cuts[i].contains("circle_in")) fail(cwhere + ": D-120: a cut-out is a circle ('circle_in')");
            refuse_unknown_keys(cuts[i].at("circle_in"), {"x", "y", "diameter"}, cwhere + ".circle_in");
            z.cutouts.push_back(parse_terrain_shape(cuts[i], cwhere));
        }
    }
    return z;
}

}  // namespace

DeploymentMapFile parse_deployment_map_file(const Json& j, const std::string& where) {
    try {
        if (!j.is_object()) fail(where + ": D-120: a deployment map is an object");
        refuse_unknown_keys(j, {"kind", "name", "source", "battlefield_in", "attacker", "defender", "territory_line_in"},
                            where);
        const Json& kind = require(j, "kind", where);
        if (!kind.is_string() || kind.get<std::string>() != "vibehammer-deployment") {
            fail(where + ": D-120: a deployment map's kind is \"vibehammer-deployment\", not " + kind.dump());
        }
        DeploymentMapFile out;
        const Json& name = require(j, "name", where);
        if (!name.is_string()) fail(where + ": field 'name' must be a string");
        out.map.name = name.get<std::string>();
        if (j.contains("source") && !j.at("source").is_string()) fail(where + ": field 'source' must be a string");
        const Json& bf = require(j, "battlefield_in", where);
        refuse_unknown_keys(bf, {"width", "depth"}, where + ".battlefield_in");
        out.battlefield.width_mm = inches_to_mm(require_inches(bf, "width", where + ".battlefield_in"));
        out.battlefield.depth_mm = inches_to_mm(require_inches(bf, "depth", where + ".battlefield_in"));
        for (const char* role : {"attacker", "defender"}) {
            const std::string rwhere = where + "." + role;
            const Json& r = require(j, role, where);
            refuse_unknown_keys(r, {"edge", "zone"}, rwhere);
            const Json& edge = require(r, "edge", rwhere);
            if (!edge.is_string()) fail(rwhere + ": field 'edge' must be a string");
            const BattlefieldEdge e = parse_edge(edge.get<std::string>());
            ZoneShape z = parse_zone_shape(require(r, "zone", rwhere), rwhere + ".zone");
            if (std::string_view(role) == "attacker") {
                out.map.attacker_edge = e;
                out.map.attacker_zone = std::move(z);
            } else {
                out.map.defender_edge = e;
                out.map.defender_zone = std::move(z);
            }
        }
        const Json& line = require(j, "territory_line_in", where);
        if (!line.is_array() || line.size() != 2) fail(where + ": D-120: 'territory_line_in' is two [x, y] points in inches");
        for (std::size_t i = 0; i < 2; ++i) {
            const Json& v = line[i];
            if (!v.is_array() || v.size() != 2 || !v[0].is_number() || !v[1].is_number()) {
                fail(where + ": D-120: each 'territory_line_in' point is [x, y] in inches, not " + v.dump());
            }
            out.map.territory_line[i] = Position{inches_to_mm(v[0].get<float>()), inches_to_mm(v[1].get<float>()), 0.0f};
        }
        check_and_build_map(out.map, out.battlefield, "scenario: " + where);
        return out;
    } catch (const Json::exception& e) {
        throw DataError("scenario: " + where + ": " + e.what());
    }
}

DeploymentMapFile load_deployment_map_file(const std::filesystem::path& path) {
    return parse_deployment_map_file(read_json_file(path), path.generic_string());
}

MissionMatrix parse_mission_matrix(const Json& j, const std::string& where) {
    try {
        if (!j.is_object()) fail(where + ": D-128: a mission matrix is an object");
        refuse_unknown_keys(j, {"kind", "name", "rule", "source", "mission", "battle_rounds", "primaries", "layouts"}, where);
        const Json& kind = require(j, "kind", where);
        if (!kind.is_string() || kind.get<std::string>() != "vibehammer-mission-matrix") {
            fail(where + ": D-128: a mission matrix's kind is \"vibehammer-mission-matrix\", not " + kind.dump());
        }
        MissionMatrix m;
        for (const char* key : {"name", "mission"}) {
            const Json& v = require(j, key, where);
            if (!v.is_string() || v.get<std::string>().empty()) fail(where + ": field '" + key + "' must be a string");
        }
        for (const char* key : {"rule", "source"}) {
            if (j.contains(key) && !j.at(key).is_string()) fail(where + ": field '" + key + "' must be a string");
        }
        m.name = j.at("name").get<std::string>();
        m.mission = j.at("mission").get<std::string>();
        m.battle_rounds = require_int(j, "battle_rounds", where);
        if (m.battle_rounds < 1) fail(where + ": D-128: 'battle_rounds' must be at least 1");
        // Step 2: each disposition's card against each opponent's, all 25.
        const Json& p = require(j, "primaries", where);
        if (!p.is_object() || p.size() != kForceDispositions.size()) {
            fail(where + ": D-128: 'primaries' gives each of the five force dispositions' cards");
        }
        for (const ForceDisposition own : kForceDispositions) {
            const std::string own_name(force_disposition_name(own));
            const Json& row = require(p, own_name.c_str(), where + ".primaries");
            if (!row.is_object() || row.size() != kForceDispositions.size()) {
                fail(where + ".primaries." + own_name + ": D-128: a card file against each of the five dispositions");
            }
            for (const ForceDisposition opp : kForceDispositions) {
                const std::string opp_name(force_disposition_name(opp));
                const Json& f = require(row, opp_name.c_str(), where + ".primaries." + own_name);
                if (!f.is_string() || f.get<std::string>().empty()) {
                    fail(where + ".primaries." + own_name + "." + opp_name + ": D-128: a card file's path");
                }
                m.primaries[static_cast<std::size_t>(own)][static_cast<std::size_t>(opp)] = f.get<std::string>();
            }
        }
        // Step 3: the matchups' layouts ("<disposition>+<disposition>", in kForceDispositions order).
        if (j.contains("layouts")) {
            const Json& l = j.at("layouts");
            if (!l.is_object()) fail(where + ": D-128: 'layouts' maps a matchup to its layout files");
            for (auto it = l.begin(); it != l.end(); ++it) {
                const std::string key = it.key();
                const std::size_t plus = key.find('+');
                const std::optional<ForceDisposition> a =
                    plus == std::string::npos ? std::nullopt : force_disposition_from_name(key.substr(0, plus));
                const std::optional<ForceDisposition> b =
                    plus == std::string::npos ? std::nullopt : force_disposition_from_name(key.substr(plus + 1));
                if (!a || !b || *b < *a) {
                    fail(where + ".layouts: D-128: '" + key + "' is not a matchup (\"<disposition>+<disposition>\", in the "
                         "order take_and_hold, purge_the_foe, reconnaissance, priority_assets, disruption)");
                }
                if (!it->is_array()) fail(where + ".layouts." + key + ": D-128: a list of layout files");
                std::vector<std::string> files;
                for (const Json& f : *it) {
                    if (!f.is_string() || f.get<std::string>().empty()) fail(where + ".layouts." + key + ": D-128: a path");
                    if (std::find(files.begin(), files.end(), f.get<std::string>()) != files.end()) {
                        fail(where + ".layouts." + key + ": D-128: '" + f.get<std::string>() + "' is listed twice");
                    }
                    files.push_back(f.get<std::string>());
                }
                m.layouts[{*a, *b}] = std::move(files);
            }
        }
        return m;
    } catch (const Json::exception& e) {
        throw DataError(where + ": " + e.what());
    }
}

const std::vector<std::string>* matchup_layouts(const MissionMatrix& matrix, ForceDisposition a, ForceDisposition b) {
    const auto it = matrix.layouts.find(b < a ? std::pair{b, a} : std::pair{a, b});
    return it == matrix.layouts.end() ? nullptr : &it->second;
}

LayoutFile parse_layout_file(const Json& j, const std::string& where) {
    try {
        if (!j.is_object()) fail(where + ": D-128: a layout is an object");
        refuse_unknown_keys(j, {"kind", "name", "source", "rule", "deployment_map", "objectives", "terrain"}, where);
        const Json& kind = require(j, "kind", where);
        if (!kind.is_string() || kind.get<std::string>() != "vibehammer-layout") {
            fail(where + ": D-128: a layout's kind is \"vibehammer-layout\", not " + kind.dump());
        }
        LayoutFile l;
        for (const char* key : {"name", "deployment_map"}) {
            const Json& v = require(j, key, where);
            if (!v.is_string() || v.get<std::string>().empty()) fail(where + ": field '" + key + "' must be a string");
        }
        for (const char* key : {"rule", "source"}) {
            if (j.contains(key) && !j.at(key).is_string()) fail(where + ": field '" + key + "' must be a string");
        }
        l.name = j.at("name").get<std::string>();
        l.deployment_map = j.at("deployment_map").get<std::string>();
        l.objectives = require(j, "objectives", where);
        if (!l.objectives.is_array()) fail(where + ": D-128: 'objectives' must be an array");
        for (std::size_t i = 0; i < l.objectives.size(); ++i) {
            // A mission file's objective entry without VP (the mission pack scores none for an objective itself),
            // typed home, central or expansion (the cards read the types).
            const std::string owhere = where + ".objectives[" + std::to_string(i) + "]";
            const Json& o = l.objectives[i];
            if (!o.is_object()) fail(owhere + ": D-128: an objective is an object");
            refuse_unknown_keys(o, {"name", "x_in", "y_in", "diameter_in", "polygon_in", "marker", "kind"}, owhere);
            if (!o.contains("kind")) fail(owhere + ": D-128: a layout's objective is typed: home, central or expansion");
        }
        l.terrain = require(j, "terrain", where);
        return l;
    } catch (const Json::exception& e) {
        throw DataError(where + ": " + e.what());
    }
}

namespace {

// M126 (D-128): a mission-pack scenario's own keys expanded: the scenario it plays, and the pack.
struct ExpandedPack {
    Json scenario;
    MissionPack pack;
    Json secondary_deck;          // M127 (D-129): the mission file's "secondary_deck", or null
    std::string secondary_where;  // where it was read
};

// M127 (D-129): a mission-pack game's mission file's "secondary_deck": ["<card file>", ...], each player's deck,
// attached once the game is built (the cards' actions with it), then checked.
void attach_secondaries(GameState& gs, const Json& deck, const JsonFileResolver& files, const std::string& where) {
    if (!deck.is_array() || deck.empty()) fail(where + ": D-129: 'secondary_deck' is a list of secondary card files");
    std::vector<SecondaryCardFile> cards;
    for (const Json& p : deck) {
        if (!p.is_string()) fail(where + ": D-129: 'secondary_deck' is a list of secondary card files");
        const std::string path = p.get<std::string>();
        cards.push_back(parse_secondary_card(files(path), where + ": secondary card '" + path + "'"));
    }
    attach_secondary_deck(gs, cards);
    check_actions_data(gs, where);
    check_secondary_data(gs, where);
}

ExpandedPack expand_mission_pack(const Json& scenario, const JsonFileResolver& files) {
    for (const char* key : {"battlefield", "battle_rounds", "first_turn", "deployment", "deployment_map", "attacker",
                            "result", "mission", "terrain"}) {
        if (scenario.contains(key)) {
            fail(std::string("root: D-128: a mission-pack scenario takes '") + key +
                 "' from its matrix and layout: give none");
        }
    }
    const std::string where = "mission_pack";
    const Json& p = scenario.at("mission_pack");
    if (!p.is_object()) fail(where + ": D-128: must be an object");
    refuse_unknown_keys(p, {"matrix", "dispositions", "layout"}, where);
    const auto path_of = [&p, &where](const char* key) {
        const Json& v = require(p, key, where);
        if (!v.is_string() || v.get<std::string>().empty()) fail(where + ": field '" + key + "' must be a file's path");
        return v.get<std::string>();
    };
    const std::string matrix_path = path_of("matrix");
    const std::string layout_path = path_of("layout");
    const MissionMatrix matrix = parse_mission_matrix(files(matrix_path), "matrix '" + matrix_path + "'");
    // Step 1: each player's force disposition.
    const Json& d = require(p, "dispositions", where);
    if (!d.is_object() || d.size() != 2) fail(where + ": D-128: 'dispositions' is {\"A\": \"<name>\", \"B\": \"<name>\"}");
    MissionPack pack;
    for (const Side side : {Side::A, Side::B}) {
        const Json& v = require(d, side == Side::A ? "A" : "B", where + ".dispositions");
        const std::optional<ForceDisposition> f =
            v.is_string() ? force_disposition_from_name(v.get<std::string>()) : std::nullopt;
        if (!f) {
            fail(where + ".dispositions: D-128: unknown force disposition " + v.dump() +
                 " (take_and_hold, purge_the_foe, reconnaissance, priority_assets or disruption)");
        }
        pack.dispositions[side_index(side)] = *f;
    }
    const ForceDisposition a = pack.dispositions[side_index(Side::A)];
    const ForceDisposition b = pack.dispositions[side_index(Side::B)];
    // Step 3: a layout of the matchup (own decision: the scenario names it; once the matrix lists the matchup's
    // layouts it must be one of them).
    if (const std::vector<std::string>* listed = matchup_layouts(matrix, a, b); listed != nullptr && !listed->empty()) {
        if (std::find(listed->begin(), listed->end(), layout_path) == listed->end()) {
            fail(where + ": D-128: '" + layout_path + "' is not one of the matrix's layouts for " +
                 std::string(force_disposition_title(a)) + " against " + std::string(force_disposition_title(b)));
        }
    }
    const LayoutFile layout = parse_layout_file(files(layout_path), "layout '" + layout_path + "'");
    pack.layout = layout.name;
    // Step 2: each player's primary mission, the card of their disposition against the opponent's.
    Json primaries = Json::object();
    for (const Side side : {Side::A, Side::B}) {
        const ForceDisposition own = pack.dispositions[side_index(side)];
        const ForceDisposition opp = pack.dispositions[side_index(opponent(side))];
        const std::string& card = matrix.primaries[static_cast<std::size_t>(own)][static_cast<std::size_t>(opp)];
        const PrimaryCardFile c = parse_primary_card(files(card), side, "matrix '" + matrix_path + "': card '" + card + "'");
        if (c.deck != own || c.opponent_deck != opp) {
            fail("matrix '" + matrix_path + "': D-128: '" + card + "' is not " + std::string(force_disposition_title(own)) +
                 "'s card against " + std::string(force_disposition_title(opp)));
        }
        primaries[side == Side::A ? "A" : "B"] = card;
    }
    // The mission: the matrix's mission file with the layout's objectives (scoring no VP of their own) and the primaries.
    Json mission = files(matrix.mission);
    const std::string mwhere = "mission '" + matrix.mission + "'";
    if (!mission.is_object() || !mission.contains("kind")) {
        fail(mwhere + ": D-128: the matrix's mission is a mission file (\"kind\": \"vibehammer-mission\")");
    }
    if (mission.contains("primaries")) fail(mwhere + ": D-128: a mission-pack game's primaries come from the matrix");
    Json secondary_deck;  // M127 (D-129): attached once the game is built
    if (mission.is_object() && mission.contains("secondary_deck")) {
        secondary_deck = mission.at("secondary_deck");
        mission.erase("secondary_deck");
    }
    if (!mission.contains("objectives") || !mission.at("objectives").is_array() || !mission.at("objectives").empty()) {
        fail(mwhere + ": D-128: a mission-pack game's objectives come from its layout: give \"objectives\": []");
    }
    Json objectives = Json::array();
    for (Json o : layout.objectives) {
        o["vp"] = Json{{"A", 0}, {"B", 0}};
        objectives.push_back(std::move(o));
    }
    mission["objectives"] = std::move(objectives);
    mission["primaries"] = std::move(primaries);
    // The battlefield is the layout's deployment map's (step 4).
    const Json map = files(layout.deployment_map);
    if (!map.is_object() || !map.contains("battlefield_in")) {
        fail("layout '" + layout_path + "': D-128: '" + layout.deployment_map + "' is not a deployment map");
    }
    Json out = scenario;
    out.erase("mission_pack");
    out["battlefield"] = Json{{"width_in", map.at("battlefield_in").at("width")},
                              {"depth_in", map.at("battlefield_in").at("depth")}};
    out["battle_rounds"] = matrix.battle_rounds;
    out["first_turn"] = "A";  // step 10's roll-off decides it
    out["deployment"] = "alternating";
    out["deployment_map"] = layout.deployment_map;
    out["attacker"] = "A";    // step 5's roll-off decides it
    out["result"] = "mission";
    out["mission"] = std::move(mission);
    out["terrain"] = layout.terrain;
    return ExpandedPack{std::move(out), std::move(pack), std::move(secondary_deck), mwhere};
}

GameState build_game_state_impl(const Json& scenario, const DatasheetResolver& resolve, const JsonFileResolver& files,
                                std::vector<BuiltPart>* parts) {
    if (scenario.contains("mission_pack")) {
        // M126 (D-128): the Companion's mission sequence: expanded from the matrix and the layout, then built as before.
        ExpandedPack e = expand_mission_pack(scenario, files);
        // D-148: the expanded scenario's parts too, so a mission-pack game's records attach to its units.
        GameState pack_game = build_game_state_impl(e.scenario, resolve, files, parts);
        pack_game.mission->pack = std::move(e.pack);
        if (!e.secondary_deck.is_null()) attach_secondaries(pack_game, e.secondary_deck, files, e.secondary_where);
        return pack_game;
    }
    GameState gs;
    gs.scenario_name = require(scenario, "name", "root").get<std::string>();

    const Json& bf = require(scenario, "battlefield", "root");
    gs.battlefield.width_mm = inches_to_mm(require_inches(bf, "width_in", "battlefield"));
    gs.battlefield.depth_mm = inches_to_mm(require_inches(bf, "depth_in", "battlefield"));
    gs.battle_rounds = require(scenario, "battle_rounds", "root").get<int>();
    gs.first_turn = parse_side(require(scenario, "first_turn", "root").get<std::string>());
    // Optional PRNG seed; GameState::dice starts at position 0 (M13 adds a seed override).
    if (scenario.contains("seed")) {
        gs.dice.seed = scenario.at("seed").get<std::uint64_t>();
    }
    // D-076: optional; absent means D-007 (a draw after the last battle round). D-084 (M86): "mission" plays the
    // objective mission of the "mission" block.
    if (scenario.contains("result")) {
        const Json& r = scenario.at("result");
        if (r.is_string() && r.get<std::string>() == "points_destroyed") {
            gs.result_rule = ResultRule::PointsDestroyed;
        } else if (r.is_string() && r.get<std::string>() == "mission") {
            gs.result_rule = ResultRule::Mission;
        } else {
            fail("root: D-076: unknown result " + r.dump() + " (the values are \"points_destroyed\" and \"mission\")");
        }
    }
    if (scenario.contains("mission")) {
        // M118 (D-120): the block, or a mission file's path (repo-relative, as unit_file).
        const Json& mj = scenario.at("mission");
        if (mj.is_string()) {
            const std::string path = mj.get<std::string>();
            const Json file = files(path);
            if (!file.is_object() || !file.contains("kind")) {
                fail("mission: D-120: '" + path + "' is not a mission file (\"kind\": \"vibehammer-mission\")");
            }
            gs.mission = parse_mission(file, "mission '" + path + "'");
            attach_primaries(gs, file, files, "mission '" + path + "'");  // M123 (D-125)
        } else {
            gs.mission = parse_mission(mj);
            // M126 (D-128): an inline mission file (a mission-pack game's, expanded) attaches its primaries too.
            if (mj.is_object() && mj.contains("kind")) attach_primaries(gs, mj, files, "mission");
        }
    }
    if (scenario.contains("terrain")) gs.terrain = parse_terrain(scenario.at("terrain"), gs);  // D-087 (M88)
    if (scenario.contains("actions")) {
        // M108 (D-110): the actions the units can perform (16.01), each a card; check_actions_data checks them below.
        const Json& acts = scenario.at("actions");
        if (!acts.is_array()) fail("actions: D-110: a list of actions");
        for (std::size_t i = 0; i < acts.size(); ++i) {
            try {
                gs.actions.push_back(acts.at(i).get<ActionDefinition>());
            } catch (const DataError& e) {
                fail("actions[" + std::to_string(i) + "]: " + e.what());
            } catch (const nlohmann::json::exception& e) {
                fail("actions[" + std::to_string(i) + "]: D-110: " + e.what());
            }
        }
    }
    if (scenario.contains("secure_rules")) {
        // M109 (D-111): the rules that secure objectives (14.03); check_secure_rules_data checks them below.
        const Json& rules = scenario.at("secure_rules");
        if (!rules.is_array()) fail("secure_rules: D-111: a list of rules");
        for (std::size_t i = 0; i < rules.size(); ++i) {
            try {
                gs.secure_rules.push_back(rules.at(i).get<SecureRule>());
            } catch (const DataError& e) {
                fail("secure_rules[" + std::to_string(i) + "]: " + e.what());
            } catch (const nlohmann::json::exception& e) {
                fail("secure_rules[" + std::to_string(i) + "]: D-111: " + e.what());
            }
        }
    }
    if (scenario.contains("surge_rules")) {
        // M113 (D-115): the rules that allow a surge move (21.01); check_surge_rules_data checks them below.
        const Json& rules = scenario.at("surge_rules");
        if (!rules.is_array()) fail("surge_rules: D-115: a list of rules");
        for (std::size_t i = 0; i < rules.size(); ++i) {
            try {
                gs.surge_rules.push_back(rules.at(i).get<SurgeRule>());
            } catch (const DataError& e) {
                fail("surge_rules[" + std::to_string(i) + "]: " + e.what());
            } catch (const nlohmann::json::exception& e) {
                fail("surge_rules[" + std::to_string(i) + "]: D-115: " + e.what());
            }
        }
    }

    // M110 (D-112): 20.01's "points limit for your battle size", for the strategic reserves' 50% (needed with them).
    std::optional<int> points_limit;
    if (scenario.contains("points_limit")) {
        const Json& p = scenario.at("points_limit");
        if (!p.is_number_integer() || p.get<std::int64_t>() < 1 || p.get<std::int64_t>() > kMaxUnitPoints * 100) {
            fail("root: 20.01 (D-112): points_limit must be a positive integer, not " + p.dump());
        }
        points_limit = p.get<int>();
    }

    // D-081 (M74): optional; absent means the formations below (D-003). "alternating": every unit is set up by hand,
    // the sides alternating, before battle round 1 (GameState::undeployed).
    bool by_hand = false;
    if (scenario.contains("deployment")) {
        const Json& d = scenario.at("deployment");
        if (!d.is_string() || d.get<std::string>() != "alternating") {
            fail("root: D-081: unknown deployment " + d.dump() + " (the only value is \"alternating\")");
        }
        by_hand = true;
    }

    // M118 (D-120): optional; a deployment map's zones in place of the sides' strips, with the Attacker named. Its units
    // are set up by hand (D-081; own decision: no formations on a map).
    if (scenario.contains("deployment_map")) {
        const Json& dm = scenario.at("deployment_map");
        if (!dm.is_string()) fail("root: D-120: 'deployment_map' is the path of a deployment map file");
        const std::string path = dm.get<std::string>();
        DeploymentMapFile file = parse_deployment_map_file(files(path), "deployment_map '" + path + "'");
        if (!(file.battlefield == gs.battlefield)) {
            fail("root: D-120: the battlefield must be the deployment map's (" + path + ")");
        }
        if (!by_hand) fail("root: D-120: a deployment map's units are set up by hand: give \"deployment\": \"alternating\"");
        if (!scenario.contains("attacker")) fail("root: D-120: a deployment map needs \"attacker\": \"A\" or \"B\"");
        const Json& a = scenario.at("attacker");
        if (!a.is_string()) fail("root: D-120: 'attacker' must be \"A\" or \"B\"");
        gs.attacker = parse_side(a.get<std::string>());
        gs.deployment_map = std::move(file.map);
    } else if (scenario.contains("attacker")) {
        fail("root: D-120: 'attacker' needs a deployment map ('deployment_map')");
    }

    const Json& sides = require(scenario, "sides", "root");
    std::uint32_t next_unit = 1;
    std::uint32_t next_model = 1;
    for (const Side side : {Side::A, Side::B}) {
        const std::string sname = side_name(side);
        const Json& sj = require(sides, sname.c_str(), "sides");
        const std::string where = "side " + sname;

        SideInfo& info = gs.sides[side_index(side)];
        info.name = require(sj, "name", where).get<std::string>();
        Rect zone;
        if (gs.deployment_map) {
            if (sj.contains("deployment_zone")) {
                fail(where + ": D-120: on a deployment map the map gives the zones: give no 'deployment_zone'");
            }
        } else {
            const Json& dz = require(sj, "deployment_zone", where);
            DeploymentZone strip;
            strip.edge = parse_edge(require(dz, "edge", where).get<std::string>());
            strip.depth_mm = inches_to_mm(require_inches(dz, "depth_in", where));
            info.deployment_zone = strip;
            zone = zone_rect(gs.battlefield, strip);
            if (by_hand && strip.edge != BattlefieldEdge::South && strip.edge != BattlefieldEdge::North) {
                // D-081: units are set up by hand in north and south zones only (as formations and the auto-layout).
                fail(where + ": D-081: deployment \"alternating\" needs a north or south deployment zone");
            }
        }

        // D-109 (M107): the entries first (each its datasheet, models, points and 19.01 attachment), then the units
        // they form: an entry attached to another ("attached_to", the bodyguard's index) joins it as a leader or
        // support part, so it takes no number of its own. Without an attachment every unit and model is numbered as
        // before M107.
        struct Entry {
            Datasheet ds;
            Unit unit;  // its models and points, no ids yet
            const Json* json = nullptr;
            std::string where;
            std::optional<std::size_t> attached_to;
            std::optional<std::size_t> embarked_in;  // M111 (D-113)
            std::string unit_file;                   // M168b (D-175)
        };
        std::vector<Entry> entries;
        int warlords = 0;  // M139 (D-141): 25.04: one WARLORD model per side
        const Json& units_j = require(sj, "units", where);
        for (const Json& uj : units_j) {
            // D-137 (M135): an old flat path of the eleven reads as its folder's.
            const std::string unit_file = canonical_unit_file(require(uj, "unit_file", where).get<std::string>());
            Entry e;
            e.ds = resolve(unit_file);
            e.unit_file = unit_file;
            const std::string uwhere = where + " unit '" + e.ds.name + "'";
            Unit& unit = e.unit;
            unit.side = side;
            unit.name = e.ds.name;
            unit.faction_keywords = e.ds.faction_keywords;
            unit.keywords = e.ds.keywords;
            unit.abilities = e.ds.abilities;
            unit.transport = e.ds.transport;  // M111 (D-113): 18.01 transport capacity
            unit.models = build_models(e.ds, require(uj, "models", uwhere), uwhere);
            read_roster_fields(uj, e.ds, unit, uwhere, warlords);  // M139 (D-141)
            // D-076: the unit's points (required with result "points_destroyed") and its starting wounds.
            if (uj.contains("points")) {
                const Json& p = uj.at("points");
                if (!p.is_number_integer() || p.get<std::int64_t>() < 1 || p.get<std::int64_t>() > kMaxUnitPoints) {
                    fail(uwhere + ": D-076: points must be a positive integer of at most " +
                         std::to_string(kMaxUnitPoints) + ", not " + p.dump());
                }
                const std::int64_t wounds = sum_of_wounds_characteristics(unit);
                if (wounds < 1 || wounds > std::numeric_limits<int>::max()) {
                    fail(uwhere + ": D-076: the unit's starting wounds (" + std::to_string(wounds) + ") must be a positive int");
                }
                unit.points = p.get<int>();
                unit.starting_wounds = static_cast<int>(wounds);
            } else if (gs.result_rule == ResultRule::PointsDestroyed) {
                fail(uwhere + ": D-076: missing field 'points' (result \"points_destroyed\" needs every unit's points)");
            } else if (gs.result_rule == ResultRule::Mission) {
                fail(uwhere + ": D-084: missing field 'points' (result \"mission\" needs every unit's points)");
            }
            if (uj.contains("attached_to")) {
                const Json& a = uj.at("attached_to");
                if (!a.is_number_integer() || a.get<std::int64_t>() < 0 ||
                    static_cast<std::uint64_t>(a.get<std::int64_t>()) >= units_j.size()) {
                    fail(uwhere + ": 19.01 (D-109): 'attached_to' must be the index of another unit of side " + sname +
                         " (0 to " + std::to_string(units_j.size() - 1) + "), not " + a.dump());
                }
                e.attached_to = static_cast<std::size_t>(a.get<std::int64_t>());
                if (uj.contains("formation")) {
                    fail(uwhere + ": 19.01 (D-109): an attached unit is set up with its bodyguard unit: give it no formation");
                }
                if (uj.contains("reserves")) {
                    fail(uwhere + ": 20.01 (D-112): an attached unit goes into strategic reserves with its bodyguard "
                                  "unit: give the bodyguard \"reserves\", not this one");
                }
                if (uj.contains("embarked_in")) {
                    fail(uwhere + ": 18.01 (D-113): an attached unit starts embarked with its bodyguard unit: give the "
                                  "bodyguard \"embarked_in\", not this one");
                }
            }
            if (uj.contains("embarked_in")) {
                // M111 (D-113): 18.01: the unit starts embarked within the TRANSPORT at this index of the side's units.
                const Json& t = uj.at("embarked_in");
                if (!t.is_number_integer() || t.get<std::int64_t>() < 0 ||
                    static_cast<std::uint64_t>(t.get<std::int64_t>()) >= units_j.size() ||
                    static_cast<std::size_t>(t.get<std::int64_t>()) == entries.size()) {
                    fail(uwhere + ": 18.01 (D-113): 'embarked_in' must be the index of another unit of side " + sname +
                         " (0 to " + std::to_string(units_j.size() - 1) + "), not " + t.dump());
                }
                e.embarked_in = static_cast<std::size_t>(t.get<std::int64_t>());
                if (uj.contains("formation")) {
                    fail(uwhere + ": 18.01 (D-113): a unit that starts embarked within a TRANSPORT is not set up: give it "
                                  "no formation");
                }
                if (uj.contains("reserves")) {
                    fail(uwhere + ": 20.01 (D-113): an embarked unit goes into strategic reserves with its TRANSPORT: give "
                                  "the TRANSPORT \"reserves\", not this one");
                }
            }
            e.json = &uj;
            e.where = uwhere;
            entries.push_back(std::move(e));
        }
        std::vector<std::optional<std::size_t>> attached_to;
        {
            std::vector<const Datasheet*> sheets;
            for (const Entry& e : entries) {
                sheets.push_back(&e.ds);
                attached_to.push_back(e.attached_to);
            }
            if (const auto problems = attachment_problems(sheets, attached_to); !problems.empty()) {
                fail(entries[problems.front().unit].where + ": " + problems.front().reason);
            }
        }

        // M111 (D-113): 18.01: an embarked entry's TRANSPORT is another entry of the side, attached to none and embarked
        // in none.
        for (const Entry& e : entries) {
            if (!e.embarked_in) continue;
            const Entry& t = entries[*e.embarked_in];
            if (t.attached_to || t.embarked_in) {
                fail(e.where + ": 18.01 (D-113): its 'embarked_in' unit is " +
                     std::string(t.attached_to ? "attached to another unit" : "itself embarked") + ", not a TRANSPORT");
            }
        }
        std::vector<std::optional<UnitId>> entry_ids(entries.size());  // M111 (D-113): each formed unit's id
        std::vector<std::pair<std::size_t, Unit>> to_embark;           // (its TRANSPORT's entry, the unit)

        for (std::size_t i = 0; i < entries.size(); ++i) {
            if (entries[i].attached_to) continue;
            Unit unit = std::move(entries[i].unit);
            const std::string& uwhere = entries[i].where;
            const Json& uj = *entries[i].json;
            if (takes_no_part(entries[i].ds, false)) {
                // M210 (D-240, LA1): "If it is not possible to join this model to a COMMAND SQUAD, it does not take part
                // in the battle and counts as having been destroyed" (attachment_problems: it could join none).
                for (const char* key : {"formation", "reserves", "embarked_in", "split"}) {
                    if (uj.contains(key)) {
                        fail(uwhere + ": 19.01 (D-240): the unit joins no unit, so it takes no part in the battle: give "
                                      "it no '" + key + "'");
                    }
                }
                unit.id = UnitId{next_unit++};
                unit.starting_strength = static_cast<int>(unit.models.size());
                unit.models.clear();
                entry_ids[i] = unit.id;
                gs.units.push_back(std::move(unit));
                continue;
            }
            // M181b (D-199, LS1): split in the Declare Battle Formations step: the second unit takes these of its own
            // models (and their share of its points), its leader and support units stay with the first.
            std::vector<std::size_t> picked;
            if (uj.contains("split")) {
                picked = split_models(unit, uj.at("split"), uwhere);
                if (unit.transport) fail(uwhere + ": 25.04 (D-199): a TRANSPORT is not split");
            }
            const int own_points = unit.points;
            const int own_models = static_cast<int>(unit.models.size());
            std::optional<Unit> second;
            // D-109: 19.01's leader part, then the support part, each its models after the bodyguard's; then the units
            // joined to it, each with the part of the unit it joined (M210, D-240).
            std::vector<std::pair<std::size_t, std::size_t>> part_models;  // (first model index, count) per part
            std::vector<std::size_t> part_entries;                          // M146 (D-148): each part's entry
            for (const AttachedRole role : {AttachedRole::Leader, AttachedRole::Support, AttachedRole::Joined}) {
                for (std::size_t k = 0; k < entries.size(); ++k) {
                    if (k == i || attached_root(attached_to, k) != i || leader_role(entries[k].ds) != role) continue;
                    const Unit& leader = entries[k].unit;
                    AttachedUnit part;
                    part.role = role;
                    if (const auto host = std::find(part_entries.begin(), part_entries.end(), *entries[k].attached_to);
                        host != part_entries.end()) {
                        part.joined_to = static_cast<std::uint32_t>(host - part_entries.begin());
                    }
                    part.name = leader.name;
                    part.faction_keywords = leader.faction_keywords;
                    part.keywords = leader.keywords;
                    part.abilities = leader.abilities;
                    part.points = leader.points;
                    part.starting_wounds = leader.starting_wounds;
                    part_models.emplace_back(unit.models.size(), leader.models.size());
                    part_entries.push_back(k);
                    unit.models.insert(unit.models.end(), leader.models.begin(), leader.models.end());
                    unit.points += leader.points;
                    unit.starting_wounds += leader.starting_wounds;
                    unit.attached.push_back(std::move(part));
                }
            }
            unit.id = UnitId{next_unit++};
            for (Model& m : unit.models) {
                m.id = ModelId{next_model++};
            }
            for (std::size_t p = 0; p < unit.attached.size(); ++p) {
                for (std::size_t m = 0; m < part_models[p].second; ++m) {
                    unit.attached[p].models.push_back(unit.models[part_models[p].first + m].id);
                }
            }
            if (!picked.empty()) {
                // M181b (D-199, LS1): its own models keep their numbers (their order is the formation's), the second
                // unit is numbered next.
                Unit rest = unit;
                rest.attached.clear();
                rest.models.clear();
                std::vector<Model> kept;
                for (std::size_t m = 0; m < unit.models.size(); ++m) {
                    const bool moves = std::find(picked.begin(), picked.end(), m) != picked.end();
                    (moves ? rest.models : kept).push_back(unit.models[m]);
                }
                unit.models = std::move(kept);
                rest.points = own_points * static_cast<int>(rest.models.size()) / own_models;
                unit.points -= rest.points;
                if (unit.starting_wounds > 0) {
                    rest.starting_wounds = static_cast<int>(sum_of_wounds_characteristics(rest));
                    unit.starting_wounds = static_cast<int>(sum_of_wounds_characteristics(unit));
                }
                rest.id = UnitId{next_unit++};
                rest.starting_strength = static_cast<int>(rest.models.size());  // "with new starting strengths"
                second = std::move(rest);
            }
            if (parts != nullptr) {  // M146 (D-148): each datasheet's models, for the records' attachments
                BuiltPart body{unit.id, unit.side, entries[i].ds.name, entries[i].ds.faction_keywords, {},
                               entries[i].ds.entry_abilities, entries[i].unit_file, part_wargear(entries[i].ds)};
                for (const Model& m : unit.models) {
                    if (attached_part_of(unit, m.id) == nullptr) body.models.push_back(m.id);
                }
                parts->push_back(std::move(body));
                for (std::size_t p = 0; p < unit.attached.size(); ++p) {
                    const Datasheet& ds = entries[part_entries[p]].ds;
                    parts->push_back(BuiltPart{unit.id, unit.side, ds.name, ds.faction_keywords, unit.attached[p].models,
                                               ds.entry_abilities, entries[part_entries[p]].unit_file,
                                               part_wargear(ds)});
                }
            }
            // Rules Appendix: an attached unit's starting strength is all of its models (D-109).
            unit.starting_strength = static_cast<int>(unit.models.size());
            entry_ids[i] = unit.id;
            if (second && parts != nullptr) {
                parts->push_back(BuiltPart{second->id, second->side, entries[i].ds.name, entries[i].ds.faction_keywords,
                                           {}, entries[i].ds.entry_abilities, entries[i].unit_file, part_wargear(entries[i].ds)});
                for (const Model& m : second->models) parts->back().models.push_back(m.id);
            }
            // M114 (D-116): 23.01: "all AIRCRAFT units must be placed in strategic reserves" (with the army, D-112).
            if (is_aircraft(unit) &&
                (entries[i].embarked_in || !uj.contains("reserves") || !uj.at("reserves").is_boolean() ||
                 !uj.at("reserves").get<bool>())) {
                fail(uwhere + ": 23.01 (D-116): '" + unit.name + "' is an AIRCRAFT unit, which must be placed in "
                              "strategic reserves: give it \"reserves\": true" +
                     (entries[i].embarked_in ? std::string(" (not \"embarked_in\")") : std::string()));
            }
            if (entries[i].embarked_in) {
                // M111 (D-113): 18.01: it starts embarked within its TRANSPORT (checked once every unit is formed).
                to_embark.emplace_back(*entries[i].embarked_in, std::move(unit));
                if (second) to_embark.emplace_back(*entries[i].embarked_in, std::move(*second));  // M181b (D-199)
                continue;
            }

            if (uj.contains("reserves")) {
                // M110 (D-112): 20.01: placed in strategic reserves instead of being set up during deployment.
                const Json& r = uj.at("reserves");
                if (!r.is_boolean()) fail(uwhere + ": 20.01 (D-112): reserves must be true or false, not " + r.dump());
                if (r.get<bool>()) {
                    if (uj.contains("formation")) {
                        fail(uwhere + ": 20.01 (D-112): a unit in strategic reserves is not set up during deployment: "
                                      "give it no formation");
                    }
                    if (has_keyword(unit, "FORTIFICATIONS") || has_keyword(unit, "FORTIFICATION")) {
                        fail(uwhere + ": 20.01 (D-112): a FORTIFICATIONS unit can't be placed in strategic reserves");
                    }
                    gs.reserves.push_back(std::move(unit));
                    if (second) gs.reserves.push_back(std::move(*second));  // M181b (D-199)
                    continue;
                }
            }
            if (by_hand) {
                // D-081: set up by hand during the deployment step, so no formation (its place is chosen then).
                if (uj.contains("formation")) {
                    fail(uwhere + ": D-081: a unit set up by hand (deployment \"alternating\") takes no formation");
                }
                gs.undeployed.push_back(std::move(unit));
                if (second) gs.undeployed.push_back(std::move(*second));  // M181b (D-199)
                continue;
            }
            // D-109: the bodyguard's formation places every model of the attached unit.
            if (second) {
                // M181b (D-199, LS1): one formation for both units' models (the auto-layout's slot), the first unit's
                // (its leader's and support's too) before the second's, so each unit stands together in coherency
                // (03.03); then each unit its own.
                std::vector<Model> both = unit.models;
                both.insert(both.end(), second->models.begin(), second->models.end());
                place_formation(both, parse_formation(require(uj, "formation", uwhere), uwhere), gs.battlefield,
                                info.deployment_zone.value(), uwhere);
                for (Unit* u : {&unit, &*second}) {
                    for (Model& m : u->models) {
                        m = *std::find_if(both.begin(), both.end(), [&m](const Model& x) { return x.id == m.id; });
                    }
                }
                check_set_up(unit, zone, uwhere);
                check_set_up(*second, zone, uwhere);
                gs.units.push_back(std::move(unit));
                gs.units.push_back(std::move(*second));
                continue;
            }
            place_formation(unit.models, parse_formation(require(uj, "formation", uwhere), uwhere),
                            gs.battlefield, info.deployment_zone.value(), uwhere);
            check_set_up(unit, zone, uwhere);
            gs.units.push_back(std::move(unit));
        }
        // M111 (D-113): 18.01: "your units can start embarked within any friendly TRANSPORT model that has sufficient
        // transport capacity remaining for the whole unit", in the file's order.
        for (auto& [transport_entry, unit] : to_embark) {
            const UnitId transport = entry_ids[transport_entry].value();
            const Unit* t = nullptr;
            for (const std::vector<Unit>* list : {&gs.units, &gs.undeployed, &gs.reserves}) {
                for (const Unit& u : *list) {
                    if (u.id == transport) t = &u;
                }
            }
            if (t == nullptr) fail(where + ": 18.01 (D-113): unit " + std::to_string(transport.v) + " is not a TRANSPORT");
            TransportLoad used;
            for (const EmbarkedUnit& e : gs.embarked) {
                if (e.transport == transport && t->transport) used += unit_load(*t->transport, e.unit);
            }
            // M174b (D-189, TP2): with army rules, checked once the records are attached (check_embarked_capacity),
            // since a record can change a model's space or eligibility.
            if (auto problem = capacity_problem(*t, unit, used); problem && !scenario.contains("army_rules")) {
                fail(where + " unit '" + unit.name + "': " + *problem);
            }
            gs.embarked.push_back(EmbarkedUnit{transport, std::move(unit)});
        }
        // App 18.01: "A friendly unit must be embarked within each friendly DEDICATED TRANSPORT model" (D-113, own
        // decision: a file without one is refused rather than its transport destroyed).
        for (const std::vector<Unit>* list : {&gs.units, &gs.undeployed, &gs.reserves}) {
            for (const Unit& u : *list) {
                if (u.side != side || !has_keyword(u, "Dedicated Transport")) continue;
                const bool carries = std::any_of(gs.embarked.begin(), gs.embarked.end(),
                                                 [&u](const EmbarkedUnit& e) { return e.transport == u.id; });
                if (!carries) {
                    fail(where + " unit '" + u.name + "': 18.01 (D-113): a friendly unit must be embarked within each "
                                 "DEDICATED TRANSPORT (give a unit \"embarked_in\" this one)");
                }
            }
        }
    }
    std::stable_sort(gs.embarked.begin(), gs.embarked.end(),
                     [](const EmbarkedUnit& a, const EmbarkedUnit& b) { return a.unit.id < b.unit.id; });
    check_no_overlap(gs);
    check_unengaged(gs);
    // M110 (D-112): 20.01's 50%. M168b (D-175): with army rules, once their records have placed the units that start in
    // Strategic Reserves (build_game_state), so a record's uncounted unit is known.
    if (!scenario.contains("army_rules")) check_reserves_limit(gs, points_limit, {});
    check_points_data(gs, "scenario");  // D-076: the bound on the exact count (D-081: units to set up included)
    check_battlefield_roles_data(gs, "scenario");  // M118 (D-120): the map and the Attacker go together
    check_mission_data(gs, "scenario");  // D-084: the mission block and result "mission" go together, in range
    check_terrain_data(gs, "scenario");  // D-087: the terrain, and no formation on a Light or Dense feature
    check_actions_data(gs, "scenario");  // D-110 (M108): the actions' cards
    check_secure_rules_data(gs, "scenario");  // D-111 (M109): the rules that secure objectives
    check_surge_rules_data(gs, "scenario");  // D-115 (M113): the rules that allow a surge move
    check_mission_state_data(gs, "scenario");  // M119 (D-121): an empty mission state, kept from the start
    check_scoring_data(gs, "scenario");        // M121 (D-123): the mission cards, after the actions they name
    // D-081: every unit to set up by hand has a legal spot with nothing else on the battlefield (as a formation must be
    // a legal set-up, D-008, D-064). So the side that sets up first always sets up its first unit.
    for (const Side side : {Side::A, Side::B}) {
        if (!by_hand) break;
        for (const SetUpProposal& p : deployment_proposals(gs, side)) {
            if (!p.action) {
                const Unit& u = *find_undeployed(gs, p.unit);
                fail("side " + side_name(side) + " unit '" + u.name + "': D-081: unit " + std::to_string(u.id.v) +
                     " cannot be set up in its deployment zone even alone");
            }
        }
    }
    return gs;
}

}  // namespace

nlohmann::json load_terrain_block(const std::filesystem::path& scenario_path) {
    const Json scenario = read_json_file(scenario_path);
    if (!scenario.is_object() || !scenario.contains("terrain")) {
        throw DataError("scenario " + scenario_path.generic_string() + ": D-087: no \"terrain\" block");
    }
    return scenario.at("terrain");
}

nlohmann::json load_mission_block(const std::filesystem::path& scenario_path) {
    const Json scenario = read_json_file(scenario_path);
    // M118 (D-120): a mission file is its own block.
    if (scenario.is_object() && scenario.contains("kind") && scenario.at("kind") == "vibehammer-mission") return scenario;
    if (!scenario.is_object() || !scenario.contains("mission") || !scenario.at("mission").is_object()) {
        throw DataError("scenario " + scenario_path.generic_string() + ": D-084: no \"mission\" block");
    }
    return scenario.at("mission");
}

GameState load_scenario(const std::filesystem::path& scenario_path,
                        const std::filesystem::path& repo_root) {
    const Json scenario = read_json_file(scenario_path);
    return build_game_state(
        scenario,
        [&repo_root](const std::string& unit_file) {
            return load_datasheet(repo_root / canonical_unit_file(unit_file));
        },
        [&repo_root](const std::string& file) { return read_json_file(repo_root / file); });
}

}  // namespace wh40k::core
