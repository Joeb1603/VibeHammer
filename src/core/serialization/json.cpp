#include "core/serialization/json.hpp"
#include "core/rules/scoring.hpp"

#include <algorithm>
#include <cstdint>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

#include "core/model/attached.hpp"
#include "core/rules/secondaries.hpp"
#include "core/rules/securing.hpp"
#include "core/rules/surging.hpp"
#include "core/rules/unit_actions.hpp"
#include "core/state/battlefield_roles.hpp"
#include "core/state/deployment_map.hpp"
#include "core/state/mission_queries.hpp"
#include "core/state/objectives.hpp"
#include "core/state/points_destroyed.hpp"
#include "core/serialization/json_util.hpp"

namespace wh40k::core {

using json_detail::bad_enum;
using json_detail::get_opt;
using json_detail::put_opt;

// ---- ids ----
void to_json(Json& j, Side v) { j = (v == Side::A) ? "A" : "B"; }
void from_json(const Json& j, Side& v) {
    const auto s = j.get<std::string>();
    if (s == "A") v = Side::A;
    else if (s == "B") v = Side::B;
    else bad_enum("Side", j);
}
void to_json(Json& j, const UnitId& v) { j = v.v; }
void from_json(const Json& j, UnitId& v) { v.v = j.get<std::uint32_t>(); }
void to_json(Json& j, const ModelId& v) { j = v.v; }
void from_json(const Json& j, ModelId& v) { v.v = j.get<std::uint32_t>(); }

// ---- geometry ----
void to_json(Json& j, const Position& v) { j = Json{{"x", v.x}, {"y", v.y}, {"z", v.z}}; }
void from_json(const Json& j, Position& v) {
    j.at("x").get_to(v.x);
    j.at("y").get_to(v.y);
    j.at("z").get_to(v.z);
}
void to_json(Json& j, BaseShape v) { j = (v == BaseShape::Round) ? "round" : "oval"; }
void from_json(const Json& j, BaseShape& v) {
    const auto s = j.get<std::string>();
    if (s == "round") v = BaseShape::Round;
    else if (s == "oval") v = BaseShape::Oval;
    else bad_enum("BaseShape", j);
}
void to_json(Json& j, const Base& v) {
    j = Json{{"shape", v.shape}, {"diameter_mm", v.diameter_mm}, {"length_mm", v.length_mm}};
    if (v.hull) j["hull"] = true;  // D-117 (17.02): omitted when false
}
void from_json(const Json& j, Base& v) {
    j.at("shape").get_to(v.shape);
    j.at("diameter_mm").get_to(v.diameter_mm);
    j.at("length_mm").get_to(v.length_mm);
    v.hull = false;
    if (j.contains("hull")) j.at("hull").get_to(v.hull);  // D-117 (17.02)
}
void to_json(Json& j, const Rect& v) {
    j = Json{{"min_x", v.min_x}, {"min_y", v.min_y}, {"max_x", v.max_x}, {"max_y", v.max_y}};
}
void from_json(const Json& j, Rect& v) {
    j.at("min_x").get_to(v.min_x);
    j.at("min_y").get_to(v.min_y);
    j.at("max_x").get_to(v.max_x);
    j.at("max_y").get_to(v.max_y);
}

// ---- model ----
void to_json(Json& j, const DiceExpr& v) {
    if (v.is_fixed()) {
        j = static_cast<int>(v.modifier);
    } else {
        j = to_string(v);
    }
}
void from_json(const Json& j, DiceExpr& v) {
    if (j.is_number_integer()) {
        v = DiceExpr::fixed(j.get<int>());
    } else {
        v = parse_modified_dice_expr(j.get<std::string>());  // D-183: "D6-1" too
    }
}

void to_json(Json& j, const Characteristics& v) {
    j = Json::object();
    put_opt(j, "M_mm", v.move_mm);
    j["T"] = v.toughness;
    put_opt(j, "Sv", v.save);
    put_opt(j, "InSv", v.invuln_save);
    j["W"] = v.wounds;
    put_opt(j, "Ld", v.leadership);
    put_opt(j, "OC", v.objective_control);
}
void from_json(const Json& j, Characteristics& v) {
    get_opt(j, "M_mm", v.move_mm);
    j.at("T").get_to(v.toughness);
    get_opt(j, "Sv", v.save);
    get_opt(j, "InSv", v.invuln_save);
    j.at("W").get_to(v.wounds);
    get_opt(j, "Ld", v.leadership);
    get_opt(j, "OC", v.objective_control);
}

void to_json(Json& j, WeaponKind v) { j = (v == WeaponKind::Ranged) ? "ranged" : "melee"; }
void from_json(const Json& j, WeaponKind& v) {
    const auto s = j.get<std::string>();
    if (s == "ranged") v = WeaponKind::Ranged;
    else if (s == "melee") v = WeaponKind::Melee;
    else bad_enum("WeaponKind", j);
}

namespace ability {

namespace {
// 24.01 (M100, D-102): an ability's keyword condition, "against" (and "non"), omitted when it always applies.
void put_condition(Json& j, const TargetCondition& c) {
    if (c.always()) return;
    j["against"] = c.keywords;
    if (c.non) j["non"] = true;
}
// M102 (D-104): an X that may be random: the number, or "D3" for a random one.
Json x_json(int x, const std::optional<DiceExpr>& random) {
    if (random) return Json(to_string(*random));
    return Json(x);
}
std::pair<int, std::optional<DiceExpr>> get_x(const Json& j) {
    const Json& x = j.at("x");
    if (x.is_string()) return {0, parse_dice_expr(x.get<std::string>())};
    return {x.get<int>(), std::nullopt};
}
TargetCondition get_condition(const Json& j) {
    TargetCondition c;
    if (j.contains("against")) j.at("against").get_to(c.keywords);
    c.non = j.contains("non") && j.at("non").get<bool>();
    return c;
}
}  // namespace

void to_json(Json& j, const WeaponAbility& v) {
    std::visit(
        [&j](const auto& a) {
            using T = std::decay_t<decltype(a)>;
            if constexpr (std::is_same_v<T, Assault>) j = Json{{"kind", "Assault"}};
            else if constexpr (std::is_same_v<T, Heavy>) j = Json{{"kind", "Heavy"}};
            else if constexpr (std::is_same_v<T, CloseQuarters>) j = Json{{"kind", "CloseQuarters"}};
            else if constexpr (std::is_same_v<T, RapidFire>) j = Json{{"kind", "RapidFire"}, {"x", x_json(a.x, a.random)}};
            else if constexpr (std::is_same_v<T, Blast>) j = Json{{"kind", "Blast"}, {"x", a.x}};
            else if constexpr (std::is_same_v<T, TwinLinked>) j = Json{{"kind", "TwinLinked"}};
            else if constexpr (std::is_same_v<T, Torrent>) j = Json{{"kind", "Torrent"}};
            else if constexpr (std::is_same_v<T, Hazardous>) j = Json{{"kind", "Hazardous"}};
            else if constexpr (std::is_same_v<T, DevastatingWounds>) {
                j = Json{{"kind", "DevastatingWounds"}};
                put_condition(j, a.only_against);
            } else if constexpr (std::is_same_v<T, SustainedHits>) {
                j = Json{{"kind", "SustainedHits"}, {"x", x_json(a.x, a.random)}};
                put_condition(j, a.only_against);
            } else if constexpr (std::is_same_v<T, LethalHits>) {
                j = Json{{"kind", "LethalHits"}};
                put_condition(j, a.only_against);
            } else if constexpr (std::is_same_v<T, Psychic>) j = Json{{"kind", "Psychic"}};
            else if constexpr (std::is_same_v<T, Cleave>) j = Json{{"kind", "Cleave"}, {"x", a.x}};
            else if constexpr (std::is_same_v<T, OneShot>) j = Json{{"kind", "OneShot"}};
            else if constexpr (std::is_same_v<T, IndirectFire>) j = Json{{"kind", "IndirectFire"}};
            else if constexpr (std::is_same_v<T, Precision>) j = Json{{"kind", "Precision"}};
            else if constexpr (std::is_same_v<T, Harpooned>) j = Json{{"kind", "Harpooned"}};
            else if constexpr (std::is_same_v<T, PlasmaWarhead>) j = Json{{"kind", "PlasmaWarhead"}};  // M210 (D-240)
            else if constexpr (std::is_same_v<T, ExtraAttacks>) j = Json{{"kind", "ExtraAttacks"}};
            else if constexpr (std::is_same_v<T, IgnoresCover>) j = Json{{"kind", "IgnoresCover"}};
            else if constexpr (std::is_same_v<T, Unknown>) j = Json{{"kind", "Unknown"}, {"text", a.text}};
            else if constexpr (std::is_same_v<T, Anti>) {
                j = Json{{"kind", "Anti"}, {"keywords", a.keywords}, {"threshold", a.threshold}};
                if (a.non) j["non"] = true;
            } else if constexpr (std::is_same_v<T, Melta>) j = Json{{"kind", "Melta"}, {"x", a.x}};
            else if constexpr (std::is_same_v<T, Lance>) j = Json{{"kind", "Lance"}};
            else static_assert(sizeof(T) == 0, "unhandled WeaponAbility alternative");
        },
        v);
}

void from_json(const Json& j, WeaponAbility& v) {
    const auto kind = j.at("kind").get<std::string>();
    if (kind == "Assault") v = Assault{};
    else if (kind == "Heavy") v = Heavy{};
    else if (kind == "CloseQuarters") v = CloseQuarters{};
    else if (kind == "RapidFire") {
        auto [x, random] = get_x(j);
        v = RapidFire{x, random};
    }
    else if (kind == "Blast") v = Blast{j.at("x").get<int>()};
    else if (kind == "TwinLinked") v = TwinLinked{};
    else if (kind == "Torrent") v = Torrent{};
    else if (kind == "Hazardous") v = Hazardous{};
    else if (kind == "DevastatingWounds") v = DevastatingWounds{get_condition(j)};
    else if (kind == "SustainedHits") {
        auto [x, random] = get_x(j);
        v = SustainedHits{x, get_condition(j), random};
    }
    else if (kind == "LethalHits") v = LethalHits{get_condition(j)};
    else if (kind == "Psychic") v = Psychic{};
    else if (kind == "Cleave") v = Cleave{j.at("x").get<int>()};
    else if (kind == "OneShot") v = OneShot{};
    else if (kind == "IndirectFire") v = IndirectFire{};
    else if (kind == "Precision") v = Precision{};
    else if (kind == "Harpooned") v = Harpooned{};  // M166 (D-172)
    else if (kind == "PlasmaWarhead") v = PlasmaWarhead{};  // M210 (D-240)
    else if (kind == "ExtraAttacks") v = ExtraAttacks{};
    else if (kind == "IgnoresCover") v = IgnoresCover{};
    else if (kind == "Anti") {
        Anti a;
        j.at("keywords").get_to(a.keywords);
        j.at("threshold").get_to(a.threshold);
        a.non = j.contains("non") && j.at("non").get<bool>();
        v = std::move(a);
    } else if (kind == "Melta") v = Melta{j.at("x").get<int>()};
    else if (kind == "Lance") v = Lance{};
    // D-071: text a file saved before the engine knew the ability (e.g. "Extra Attacks" before M60) is read
    // again, so an old save or replay gets the ability the text now names. Unrecognised text stays Unknown.
    else if (kind == "Unknown") v = parse_weapon_ability(j.at("text").get<std::string>());
    else bad_enum("WeaponAbility", j);
}

}  // namespace ability

void to_json(Json& j, const WeaponProfile& v) {
    j = Json::object();
    j["name"] = v.name;
    j["kind"] = v.kind;
    put_opt(j, "range_mm", v.range_mm);
    j["A"] = v.attacks;
    put_opt(j, "skill", v.skill);
    j["S"] = v.strength;
    j["AP"] = v.armour_penetration;
    j["D"] = v.damage;
    Json abilities = Json::array();
    for (const auto& a : v.abilities) {
        Json e;
        ability::to_json(e, a);
        abilities.push_back(std::move(e));
    }
    j["abilities"] = std::move(abilities);
    if (!v.hunter.empty()) j["hunter"] = v.hunter;  // app 04.01.03 (M136, D-138): omitted when empty
}
void from_json(const Json& j, WeaponProfile& v) {
    j.at("name").get_to(v.name);
    j.at("kind").get_to(v.kind);
    get_opt(j, "range_mm", v.range_mm);
    j.at("A").get_to(v.attacks);
    get_opt(j, "skill", v.skill);
    j.at("S").get_to(v.strength);
    j.at("AP").get_to(v.armour_penetration);
    j.at("D").get_to(v.damage);
    v.abilities.clear();
    for (const Json& e : j.at("abilities")) {
        WeaponAbility a;
        ability::from_json(e, a);
        v.abilities.push_back(std::move(a));
    }
    v.hunter.clear();
    if (const auto it = j.find("hunter"); it != j.end()) it->get_to(v.hunter);  // app 04.01.03 (M136, D-138)
}

void to_json(Json& j, const Weapon& v) {
    j = Json{{"name", v.name}, {"kind", v.kind}, {"profiles", v.profiles}};
    if (v.one_shot_spent) j["spent"] = true;  // 24.26 (D-102): omitted when false
}
void from_json(const Json& j, Weapon& v) {
    j.at("name").get_to(v.name);
    j.at("kind").get_to(v.kind);
    j.at("profiles").get_to(v.profiles);
    v.one_shot_spent = j.contains("spent") && j.at("spent").get<bool>();  // D-102
}

void to_json(Json& j, const Model& v) {
    j = Json{{"id", v.id},
             {"type_name", v.type_name},
             {"characteristics", v.characteristics},
             {"base", v.base},
             {"position", v.position},
             {"wounds_remaining", v.wounds_remaining},
             {"weapons", v.weapons}};
    if (v.facing_deg != 0.0f) j["facing_deg"] = v.facing_deg;  // D-074: omitted when 0, so old files are unchanged
    if (v.warlord) j["warlord"] = true;                        // D-141: omitted when false
    if (v.enhancement) j["enhancement"] = *v.enhancement;      // D-141: omitted when none
    if (!v.granted.empty()) {                                  // D-148: omitted when empty
        Json g = Json::array();
        for (const GrantedRule& r : v.granted) {
            Json e{{"record", r.record}};
            if (r.ability) e["ability"] = r.ability->name;
            if (!r.keyword.empty()) e["keyword"] = r.keyword;
            if (!r.sources.empty()) e["sources"] = r.sources;
            if (r.effect) e["effect"] = *r.effect;  // M161 (D-167): omitted when none
            g.push_back(e);
        }
        j["granted"] = g;
    }
}
void from_json(const Json& j, Model& v) {
    j.at("id").get_to(v.id);
    j.at("type_name").get_to(v.type_name);
    j.at("characteristics").get_to(v.characteristics);
    j.at("base").get_to(v.base);
    j.at("position").get_to(v.position);
    j.at("wounds_remaining").get_to(v.wounds_remaining);
    j.at("weapons").get_to(v.weapons);
    v.facing_deg = 0.0f;
    if (j.contains("facing_deg")) {
        // D-074 part 2: the stored form; a round base has no facing.
        const std::string what = "model " + std::to_string(v.id.v) + "'s facing_deg";
        v.facing_deg = json_detail::stored_facing(j.at("facing_deg"), what);
        if (v.base.shape == BaseShape::Round && v.facing_deg != 0.0f) {
            throw DataError("state JSON: D-074: model " + std::to_string(v.id.v) +
                            " has a round base, which has no facing (facing_deg must be 0)");
        }
    }
    v.warlord = false;
    if (j.contains("warlord")) {
        // M139 (D-141): 25.04.
        if (!j.at("warlord").is_boolean() || !j.at("warlord").get<bool>()) {
            throw DataError("state JSON: D-141: model " + std::to_string(v.id.v) + "'s 'warlord' is written only as true");
        }
        v.warlord = true;
    }
    v.enhancement.reset();
    if (j.contains("enhancement")) {
        if (!j.at("enhancement").is_string() || j.at("enhancement").get<std::string>().empty()) {
            throw DataError("state JSON: D-141: model " + std::to_string(v.id.v) + "'s 'enhancement' must be a name");
        }
        v.enhancement = j.at("enhancement").get<std::string>();
    }
    v.granted.clear();
    if (j.contains("granted")) {  // M146 (D-148)
        for (const Json& e : j.at("granted")) {
            GrantedRule r;
            e.at("record").get_to(r.record);
            if (e.contains("ability")) r.ability = make_ability_text(e.at("ability").get<std::string>(), "");
            r.keyword = e.value("keyword", std::string());
            r.sources = e.value("sources", std::vector<ModelId>{});
            if (e.contains("effect")) r.effect = e.at("effect").get<std::uint32_t>();  // M161 (D-167)
            if (r.ability.has_value() == !r.keyword.empty()) {
                throw DataError("state JSON: D-148: a granted rule is a core ability or a keyword");
            }
            v.granted.push_back(std::move(r));
        }
    }
}

void to_json(Json& j, const AbilityText& v) { j = Json{{"name", v.name}, {"text", v.text}}; }
void from_json(const Json& j, AbilityText& v) {
    // M103 (D-105): the typed core ability comes from the name, as the loader's does; nothing new is in the JSON.
    v = make_ability_text(j.at("name").get<std::string>(), j.at("text").get<std::string>());
}

void to_json(Json& j, const UnitTurnFlags& v) {
    j = Json{{"advanced", v.advanced},
             {"fell_back", v.fell_back},
             {"moved_over_3in", v.moved_over_3in},
             {"made_charge_move", v.made_charge_move},
             {"fights_first", v.fights_first}};
    if (v.remained_stationary) j["remained_stationary"] = true;  // D-103 (10.07): omitted when false
    if (v.started_action) j["started_action"] = true;  // D-110 (16.01): omitted when false
    if (v.set_up_this_turn) j["set_up_this_turn"] = true;  // D-112 (24.16): omitted when false
    if (v.cannot_charge) j["cannot_charge"] = true;  // D-113 (18.04, 18.05): omitted when false
    if (v.cannot_shoot) j["cannot_shoot"] = true;    // D-113 (24.14): omitted when false
    if (v.disembarked) j["disembarked"] = true;      // D-113 (FAQ Q18): omitted when false
    if (v.deep_struck) j["deep_struck"] = true;      // D-164: omitted when false
    if (!v.harpooned.empty()) j["harpooned"] = v.harpooned;  // D-172: omitted when empty
    if (v.cannot_arrive) j["cannot_arrive"] = true;      // D-175: omitted when false
    if (v.no_charge_bonus) j["no_charge_bonus"] = true;  // D-175: omitted when false
    if (v.made_normal_move) j["made_normal_move"] = true;  // D-187: omitted when false
    if (v.was_charged) j["was_charged"] = true;                                 // D-233: omitted when false
    if (v.disembarked_from) j["disembarked_from"] = *v.disembarked_from;        // D-233: omitted when absent
}
void from_json(const Json& j, UnitTurnFlags& v) {
    j.at("advanced").get_to(v.advanced);
    j.at("fell_back").get_to(v.fell_back);
    j.at("moved_over_3in").get_to(v.moved_over_3in);
    j.at("made_charge_move").get_to(v.made_charge_move);
    j.at("fights_first").get_to(v.fights_first);
    v.remained_stationary = j.contains("remained_stationary") && j.at("remained_stationary").get<bool>();  // D-103
    v.started_action = j.contains("started_action") && j.at("started_action").get<bool>();  // D-110
    v.set_up_this_turn = j.contains("set_up_this_turn") && j.at("set_up_this_turn").get<bool>();  // D-112
    v.cannot_charge = j.contains("cannot_charge") && j.at("cannot_charge").get<bool>();  // D-113
    v.cannot_shoot = j.contains("cannot_shoot") && j.at("cannot_shoot").get<bool>();     // D-113
    v.disembarked = j.contains("disembarked") && j.at("disembarked").get<bool>();        // D-113
    v.deep_struck = j.contains("deep_struck") && j.at("deep_struck").get<bool>();        // D-164
    v.harpooned.clear();
    if (j.contains("harpooned")) j.at("harpooned").get_to(v.harpooned);  // D-172
    v.cannot_arrive = j.value("cannot_arrive", false);      // D-175
    v.no_charge_bonus = j.value("no_charge_bonus", false);  // D-175
    v.made_normal_move = j.value("made_normal_move", false);  // D-187
    v.was_charged = j.value("was_charged", false);  // D-233
    v.disembarked_from.reset();
    if (const auto it = j.find("disembarked_from"); it != j.end()) v.disembarked_from = it->get<UnitId>();  // D-233
}

// M168b (D-175): a rule's marker.
void to_json(Json& j, const RuleMarker& v) {
    j = Json{{"side", v.side}, {"name", v.name}, {"position", v.position}, {"diameter_mm", v.diameter_mm}};
    if (v.unit) j["unit"] = *v.unit;  // D-187: omitted when absent
}
void from_json(const Json& j, RuleMarker& v) {
    j.at("side").get_to(v.side);
    j.at("name").get_to(v.name);
    j.at("position").get_to(v.position);
    j.at("diameter_mm").get_to(v.diameter_mm);
    v.unit.reset();
    if (const auto it = j.find("unit"); it != j.end()) v.unit = it->get<UnitId>();  // D-187
}

// M111 (D-113): 18.01 transport capacity.
void to_json(Json& j, const TransportCost& v) {
    j = Json{{"keyword", v.keyword}, {"models", v.models}};
    if (v.wounds_over != 0) j["wounds_over"] = v.wounds_over;  // M213 (D-243)
}
void from_json(const Json& j, TransportCost& v) {
    j.at("keyword").get_to(v.keyword);
    j.at("models").get_to(v.models);
    v.wounds_over = 0;
    if (j.contains("wounds_over")) {
        j.at("wounds_over").get_to(v.wounds_over);
        if (v.wounds_over < 1) throw DataError("18.01 (D-243): a transport cost's \"wounds_over\" is 1 or more");
    }
}
void to_json(Json& j, const TransportCapacity& v) {
    j = Json{{"capacity", v.capacity}, {"keywords", v.keywords}};
    if (!v.excluded_keywords.empty()) j["excluded_keywords"] = v.excluded_keywords;
    if (!v.costs.empty()) j["costs"] = v.costs;
    if (!v.text.empty()) j["text"] = v.text;
    if (v.units) j["units"] = true;  // M185 (D-211)
    if (v.also) j["also"] = Json{{"capacity", v.also->capacity}, {"keywords", v.also->keywords}};
    if (!v.any_of.empty()) j["any_of"] = v.any_of;  // M213 (D-243)
    for (const TransportExclusion& x : v.excluded_unless) {
        j["excluded_unless"].push_back(Json{{"keyword", x.keyword}, {"unless", x.unless}});
    }
    if (v.other) {
        Json o{{"capacity", v.other->capacity}, {"keywords", v.other->keywords}};
        if (v.other->wounds_at_most != 0) o["wounds_at_most"] = v.other->wounds_at_most;
        if (v.other->with != 0) o["with"] = v.other->with;
        j["or"] = std::move(o);
    }
}
void from_json(const Json& j, TransportCapacity& v) {
    j.at("capacity").get_to(v.capacity);
    v.keywords.clear();
    if (j.contains("keywords")) j.at("keywords").get_to(v.keywords);
    v.excluded_keywords.clear();
    if (j.contains("excluded_keywords")) j.at("excluded_keywords").get_to(v.excluded_keywords);
    v.costs.clear();
    if (j.contains("costs")) j.at("costs").get_to(v.costs);
    v.text = j.contains("text") ? j.at("text").get<std::string>() : std::string{};
    // M185 (D-211): a capacity of units, and a second pool.
    v.units = false;
    if (j.contains("units")) {
        if (j.at("units") != true) throw DataError("18.01 (D-211): a transport's \"units\" is true or omitted");
        v.units = true;
    }
    v.also.reset();
    if (j.contains("also")) {
        const Json& a = j.at("also");
        TransportPool p;
        a.at("capacity").get_to(p.capacity);
        a.at("keywords").get_to(p.keywords);
        if (p.capacity < 1 || p.capacity > kMaxTransportCapacity || p.keywords.empty()) {
            throw DataError("18.01 (D-211): a transport's second pool is 1 to " + std::to_string(kMaxTransportCapacity) +
                            " models of its keywords");
        }
        v.also = std::move(p);
    }
    // M213 (D-243): one of several keyword sets, an exclusion with exceptions, one load or another.
    v.any_of.clear();
    if (j.contains("any_of")) {
        j.at("any_of").get_to(v.any_of);
        if (v.any_of.size() < 2 || std::any_of(v.any_of.begin(), v.any_of.end(), [](const auto& set) { return set.empty(); })) {
            throw DataError("18.01 (D-243): a transport's \"any_of\" is two or more sets of keywords");
        }
    }
    v.excluded_unless.clear();
    if (j.contains("excluded_unless")) {
        for (const Json& x : j.at("excluded_unless")) {
            TransportExclusion e;
            x.at("keyword").get_to(e.keyword);
            x.at("unless").get_to(e.unless);
            if (e.keyword.empty() || e.unless.empty()) {
                throw DataError("18.01 (D-243): an exclusion with exceptions has its keyword and the keywords it spares");
            }
            v.excluded_unless.push_back(std::move(e));
        }
    }
    v.other.reset();
    if (j.contains("or")) {
        const Json& o = j.at("or");
        TransportAlternative a;
        o.at("capacity").get_to(a.capacity);
        o.at("keywords").get_to(a.keywords);
        if (o.contains("wounds_at_most")) {
            o.at("wounds_at_most").get_to(a.wounds_at_most);
            if (a.wounds_at_most < 1) throw DataError("18.01 (D-243): a transport's \"wounds_at_most\" is 1 or more");
        }
        if (o.contains("with")) {
            o.at("with").get_to(a.with);
            if (a.with < 1 || a.with > kMaxTransportCapacity) {
                throw DataError("18.01 (D-243): the capacity left \"with\" a transport's other load is 1 to " +
                                std::to_string(kMaxTransportCapacity) + " models");
            }
        }
        if (a.capacity < 1 || a.capacity > kMaxTransportCapacity || a.keywords.empty()) {
            throw DataError("18.01 (D-243): a transport's other load is 1 to " + std::to_string(kMaxTransportCapacity) +
                            " models of its keywords");
        }
        v.other = std::move(a);
    }
    if (v.units && (!v.costs.empty() || v.also || v.other)) {
        throw DataError("18.01 (D-211): a capacity of units has no model costs, no second pool and no other load");
    }
    if (v.capacity < 1 || v.capacity > kMaxTransportCapacity) {
        throw DataError("18.01 (D-113): a transport capacity is 1 to " + std::to_string(kMaxTransportCapacity) +
                        " models, not " + std::to_string(v.capacity));
    }
    for (const TransportCost& c : v.costs) {
        if ((c.keyword.empty() && c.wounds_over == 0) || c.models < kMinTransportCost || c.models > kMaxTransportCost) {
            throw DataError("18.01 (D-113): a model taking up the space of more than one model takes " +
                            std::to_string(kMinTransportCost) + " to " + std::to_string(kMaxTransportCost) +
                            " spaces, with its keyword ('" + c.keyword + "' takes " + std::to_string(c.models) + ")");
        }
    }
}

// D-109 (M107): an attached unit's leader or support part.
void to_json(Json& j, const AttachedUnit& v) {
    j = Json{{"role", role_name(v.role)},
             {"name", v.name},
             {"faction_keywords", v.faction_keywords},
             {"keywords", v.keywords},
             {"abilities", v.abilities},
             {"models", v.models}};
    if (v.points != 0) j["points"] = v.points;  // D-076: omitted at 0, as the unit's
    if (v.starting_wounds != 0) j["starting_wounds"] = v.starting_wounds;
    if (v.joined_to) j["joined_to"] = *v.joined_to;  // M210 (D-240): omitted when absent
}
void from_json(const Json& j, AttachedUnit& v) {
    const std::string role = j.at("role").get<std::string>();
    if (role != "leader" && role != "support" && role != "joined") {
        throw DataError("state JSON: D-109: an attached part's role is \"leader\" or \"support\" (D-240: or \"joined\"), "
                        "not \"" + role + "\"");
    }
    v.role = role == "leader" ? AttachedRole::Leader : role == "support" ? AttachedRole::Support : AttachedRole::Joined;
    v.joined_to.reset();
    if (j.contains("joined_to")) v.joined_to = j.at("joined_to").get<std::uint32_t>();  // M210 (D-240)
    j.at("name").get_to(v.name);
    j.at("faction_keywords").get_to(v.faction_keywords);
    j.at("keywords").get_to(v.keywords);
    j.at("abilities").get_to(v.abilities);
    j.at("models").get_to(v.models);
    v.points = j.contains("points") ? j.at("points").get<int>() : 0;
    v.starting_wounds = j.contains("starting_wounds") ? j.at("starting_wounds").get<int>() : 0;
}

void to_json(Json& j, const Unit& v) {
    j = Json{{"id", v.id},
             {"side", v.side},
             {"name", v.name},
             {"faction_keywords", v.faction_keywords},
             {"keywords", v.keywords},
             {"abilities", v.abilities},
             {"models", v.models},
             {"starting_strength", v.starting_strength},
             {"battle_shocked", v.battle_shocked},
             {"turn_flags", v.turn_flags},
             {"phase_flags", v.phase_flags}};
    // D-076: omitted at 0 (no points given), so older files are unchanged.
    if (v.points != 0) j["points"] = v.points;
    if (v.starting_wounds != 0) j["starting_wounds"] = v.starting_wounds;
    // D-088 (M88): omitted when both are false (always without terrain), so older files are unchanged.
    if (v.ranged_attacks != RangedAttackRecord{}) j["ranged_attacks"] = v.ranged_attacks;
    if (!v.attached.empty()) j["attached"] = v.attached;  // D-109 (M107): omitted when not attached
    if (v.performing) j["performing"] = *v.performing;  // D-110 (M108): omitted when it performs no action
    if (v.transport) j["transport"] = *v.transport;  // D-113 (M111): omitted without a transport capacity
    if (v.repositioned) j["repositioned"] = true;    // D-116 (M114): 20.02, omitted when false
    if (!v.destroyed_models.empty()) j["destroyed_models"] = v.destroyed_models;  // D-151 (M149): omitted when empty
    if (v.psychic_levels != 0) j["psychic_levels"] = v.psychic_levels;  // D-187 (M174): omitted at 0
    if (!v.controlled_objectives.empty()) j["controlled_objectives"] = v.controlled_objectives;  // D-187: omitted when empty
    if (!v.controlling_objectives.empty()) j["controlling_objectives"] = v.controlling_objectives;  // D-187
}
void from_json(const Json& j, Unit& v) {
    j.at("id").get_to(v.id);
    j.at("side").get_to(v.side);
    j.at("name").get_to(v.name);
    j.at("faction_keywords").get_to(v.faction_keywords);
    j.at("keywords").get_to(v.keywords);
    j.at("abilities").get_to(v.abilities);
    j.at("models").get_to(v.models);
    j.at("starting_strength").get_to(v.starting_strength);
    j.at("battle_shocked").get_to(v.battle_shocked);
    j.at("turn_flags").get_to(v.turn_flags);
    j.at("phase_flags").get_to(v.phase_flags);
    // D-076: whole numbers; their ranges are checked with the whole state (check_points_data).
    auto whole = [&j, &v](const char* key) {
        if (!j.contains(key)) return 0;
        const Json& e = j.at(key);
        const bool in_range = e.is_number_unsigned()  ? e.get<std::uint64_t>() <= std::numeric_limits<int>::max()
                              : e.is_number_integer() ? e.get<std::int64_t>() >= std::numeric_limits<int>::min() &&
                                                            e.get<std::int64_t>() <= std::numeric_limits<int>::max()
                                                      : false;
        if (!in_range) {
            throw DataError("state JSON: D-076: unit " + std::to_string(v.id.v) + "'s " + key +
                            " must be a whole number: " + e.dump());
        }
        return e.get<int>();
    };
    v.points = whole("points");
    v.starting_wounds = whole("starting_wounds");
    v.ranged_attacks = RangedAttackRecord{};
    if (j.contains("ranged_attacks")) j.at("ranged_attacks").get_to(v.ranged_attacks);  // D-088
    v.attached.clear();
    if (j.contains("attached")) j.at("attached").get_to(v.attached);  // D-109 (M107)
    check_attached_parts(v);
    v.performing.reset();
    if (j.contains("performing")) v.performing = j.at("performing").get<PerformingAction>();  // D-110
    v.transport.reset();
    if (j.contains("transport")) v.transport = j.at("transport").get<TransportCapacity>();  // D-113 (M111)
    v.repositioned = false;
    if (j.contains("repositioned")) {
        const Json& r = j.at("repositioned");
        if (!r.is_boolean()) {
            throw DataError("state JSON: D-116: unit " + std::to_string(v.id.v) + "'s repositioned must be true or false: " +
                            r.dump());
        }
        v.repositioned = r.get<bool>();  // D-116 (M114): 20.02
    }
    v.destroyed_models.clear();
    if (j.contains("destroyed_models")) j.at("destroyed_models").get_to(v.destroyed_models);  // D-151 (M149)
    v.psychic_levels = j.value("psychic_levels", 0);  // D-187 (M174)
    v.controlled_objectives.clear();
    if (j.contains("controlled_objectives")) j.at("controlled_objectives").get_to(v.controlled_objectives);  // D-187
    v.controlling_objectives.clear();
    if (j.contains("controlling_objectives")) j.at("controlling_objectives").get_to(v.controlling_objectives);  // D-187
}

// M111 (D-113): a unit embarked within a TRANSPORT.
void to_json(Json& j, const EmbarkedUnit& v) { j = Json{{"transport", v.transport}, {"unit", v.unit}}; }
void from_json(const Json& j, EmbarkedUnit& v) {
    j.at("transport").get_to(v.transport);
    j.at("unit").get_to(v.unit);
}

// ---- dice ----
void to_json(Json& j, const DiceState& v) { j = Json{{"seed", v.seed}, {"position", v.position}}; }
void from_json(const Json& j, DiceState& v) {
    j.at("seed").get_to(v.seed);
    j.at("position").get_to(v.position);
}

// ---- state ----
void to_json(Json& j, BattlefieldEdge v) {
    switch (v) {
        case BattlefieldEdge::North: j = "north"; return;
        case BattlefieldEdge::South: j = "south"; return;
        case BattlefieldEdge::East: j = "east"; return;
        case BattlefieldEdge::West: j = "west"; return;
    }
    throw std::logic_error("to_json: invalid BattlefieldEdge");
}
void from_json(const Json& j, BattlefieldEdge& v) {
    const auto s = j.get<std::string>();
    if (s == "north") v = BattlefieldEdge::North;
    else if (s == "south") v = BattlefieldEdge::South;
    else if (s == "east") v = BattlefieldEdge::East;
    else if (s == "west") v = BattlefieldEdge::West;
    else bad_enum("BattlefieldEdge", j);
}
void to_json(Json& j, const Battlefield& v) {
    j = Json{{"width_mm", v.width_mm}, {"depth_mm", v.depth_mm}};
}
void from_json(const Json& j, Battlefield& v) {
    j.at("width_mm").get_to(v.width_mm);
    j.at("depth_mm").get_to(v.depth_mm);
}
void to_json(Json& j, const DeploymentZone& v) {
    j = Json{{"edge", v.edge}, {"depth_mm", v.depth_mm}};
}
void from_json(const Json& j, DeploymentZone& v) {
    j.at("edge").get_to(v.edge);
    j.at("depth_mm").get_to(v.depth_mm);
}
void to_json(Json& j, const SideInfo& v) {
    j = Json{{"name", v.name}};
    if (v.deployment_zone) j["deployment_zone"] = *v.deployment_zone;  // M118 (D-120): absent on a deployment map
}
void from_json(const Json& j, SideInfo& v) {
    j.at("name").get_to(v.name);
    v.deployment_zone.reset();
    if (j.contains("deployment_zone")) v.deployment_zone = j.at("deployment_zone").get<DeploymentZone>();
}
namespace {

// D-081 (M74): the units waiting to be set up. Only checked when there are some (or the stage is Deploy), so no older
// file gets a new refusal: they exist only before battle round 1, in id order, each with its models, and every unit id
// and model id of the state is used once.
void check_undeployed(const GameState& v) {
    if (v.undeployed.empty()) {
        if (v.flow.stage == Stage::Deploy) {
            throw DataError("state JSON: D-081: stage Deploy with no unit waiting to be set up (\"undeployed\" is empty)");
        }
        return;
    }
    // M169 (D-176): during the battle, the unit a rule is setting up (D-175's place_unit: its SetUpByRule decision)
    // waits there too, so a game saved or replayed from that decision loads.
    const bool rule_placing = v.flow.rule_running.has_value() && v.flow.rule_running->placing.has_value();
    if (v.flow.stage != Stage::NotStarted && v.flow.stage != Stage::Deploy &&
        v.flow.stage != Stage::DetermineRoles &&      // M126 (D-128): the roles are determined before deployment
        v.flow.stage != Stage::SelectSecondaries &&   // M127 (D-129): and the secondary missions
        !rule_placing) {
        throw DataError("state JSON: D-081: units waiting to be set up (\"undeployed\") are only possible before battle "
                        "round 1 (stage NotStarted, DetermineRoles, SelectSecondaries or Deploy) or while a rule sets "
                        "one up (D-176), not in stage " +
                        std::string(stage_name(v.flow.stage)));
    }
    std::vector<std::uint32_t> unit_ids;
    std::vector<std::uint32_t> model_ids;
    for (const std::vector<Unit>* list : {&v.units, &v.undeployed}) {
        for (const Unit& u : *list) {
            unit_ids.push_back(u.id.v);
            for (const Model& m : u.models) model_ids.push_back(m.id.v);
        }
    }
    const auto first_repeat = [](std::vector<std::uint32_t> ids) -> std::optional<std::uint32_t> {
        std::sort(ids.begin(), ids.end());
        const auto it = std::adjacent_find(ids.begin(), ids.end());
        return it == ids.end() ? std::nullopt : std::optional<std::uint32_t>(*it);
    };
    if (const auto u = first_repeat(unit_ids)) {
        throw DataError("state JSON: D-081: unit id " + std::to_string(*u) + " is used more than once");
    }
    if (const auto m = first_repeat(model_ids)) {
        throw DataError("state JSON: D-081: model id " + std::to_string(*m) + " is used more than once");
    }
    for (std::size_t i = 1; i < v.undeployed.size(); ++i) {
        if (!(v.undeployed[i - 1].id < v.undeployed[i].id)) {
            throw DataError("state JSON: D-081: \"undeployed\" must be in unit id order (unit " +
                            std::to_string(v.undeployed[i].id.v) + " comes after unit " +
                            std::to_string(v.undeployed[i - 1].id.v) + ")");
        }
    }
    for (const Unit& u : v.undeployed) {
        if (u.models.empty()) {
            throw DataError("state JSON: D-081: unit " + std::to_string(u.id.v) +
                            " is waiting to be set up but has no models");
        }
    }
}

// M110 (D-112): the units in strategic reserves. Only checked when there are some, so no older file gets a new refusal:
// in id order, each with its models, and every unit id and model id of the state (units, undeployed and reserves) used
// once.
void check_reserves(const GameState& v) {
    if (v.reserves.empty() && v.embarked.empty()) return;  // M111 (D-113): the embarked units' ids too
    std::vector<std::uint32_t> unit_ids;
    std::vector<std::uint32_t> model_ids;
    for (const std::vector<Unit>* list : {&v.units, &v.undeployed, &v.reserves}) {
        for (const Unit& u : *list) {
            unit_ids.push_back(u.id.v);
            for (const Model& m : u.models) model_ids.push_back(m.id.v);
        }
    }
    for (const EmbarkedUnit& e : v.embarked) {  // M111 (D-113)
        unit_ids.push_back(e.unit.id.v);
        for (const Model& m : e.unit.models) model_ids.push_back(m.id.v);
    }
    std::sort(unit_ids.begin(), unit_ids.end());
    std::sort(model_ids.begin(), model_ids.end());
    if (const auto it = std::adjacent_find(unit_ids.begin(), unit_ids.end()); it != unit_ids.end()) {
        throw DataError("state JSON: D-112: unit id " + std::to_string(*it) + " is used more than once");
    }
    if (const auto it = std::adjacent_find(model_ids.begin(), model_ids.end()); it != model_ids.end()) {
        throw DataError("state JSON: D-112: model id " + std::to_string(*it) + " is used more than once");
    }
    for (std::size_t i = 1; i < v.reserves.size(); ++i) {
        if (!(v.reserves[i - 1].id < v.reserves[i].id)) {
            throw DataError("state JSON: D-112: \"reserves\" must be in unit id order (unit " +
                            std::to_string(v.reserves[i].id.v) + " comes after unit " +
                            std::to_string(v.reserves[i - 1].id.v) + ")");
        }
    }
    for (const Unit& u : v.reserves) {
        if (u.models.empty()) {
            throw DataError("state JSON: D-112: unit " + std::to_string(u.id.v) + " is in strategic reserves but has no models");
        }
    }
}

// M111 (D-113): the units embarked within a TRANSPORT (their ids are checked with check_reserves): in id order, each
// within a unit of the same side (on the battlefield, waiting to be set up or in strategic reserves) that has a transport
// capacity. Only checked when there are some, so no older file gets a new refusal.
void check_embarked(const GameState& v) {
    for (std::size_t i = 1; i < v.embarked.size(); ++i) {
        if (!(v.embarked[i - 1].unit.id < v.embarked[i].unit.id)) {
            throw DataError("state JSON: D-113: \"embarked\" must be in unit id order (unit " +
                            std::to_string(v.embarked[i].unit.id.v) + " comes after unit " +
                            std::to_string(v.embarked[i - 1].unit.id.v) + ")");
        }
    }
    for (const EmbarkedUnit& e : v.embarked) {
        const Unit* t = nullptr;
        for (const std::vector<Unit>* list : {&v.units, &v.undeployed, &v.reserves}) {
            for (const Unit& u : *list) {
                if (u.id == e.transport) t = &u;
            }
        }
        if (t == nullptr || !t->transport || t->side != e.unit.side) {
            throw DataError("state JSON: D-113: unit " + std::to_string(e.unit.id.v) + " is embarked within unit " +
                            std::to_string(e.transport.v) + ", which is not a friendly TRANSPORT with a transport capacity");
        }
    }
}

}  // namespace

// ---- D-084 (M86): the mission ----
void to_json(Json& j, const ObjectiveArea& v) {
    j = Json{{"name", v.name}, {"centre", v.centre}, {"diameter_mm", v.diameter_mm}, {"vp", v.vp}};
    if (v.controller) j["controller"] = *v.controller;  // 14.02: omitted while neither player controls it
    if (v.secured_by) j["secured_by"] = *v.secured_by;  // 14.03: omitted while not secured
    if (v.marker) j["marker"] = true;                    // D-094: omitted for an area
    if (v.kind != ObjectiveKind::Unspecified) j["kind"] = std::string(objective_kind_name(v.kind));  // D-120
    if (v.shape) j["shape"] = *v.shape;  // M129 (D-131): omitted for a circle
}
void from_json(const Json& j, ObjectiveArea& v) {
    j.at("name").get_to(v.name);
    j.at("centre").get_to(v.centre);
    j.at("diameter_mm").get_to(v.diameter_mm);
    j.at("vp").get_to(v.vp);
    v.controller.reset();
    if (j.contains("controller")) v.controller = j.at("controller").get<Side>();
    v.secured_by.reset();
    if (j.contains("secured_by")) v.secured_by = j.at("secured_by").get<Side>();
    v.marker = j.value("marker", false);
    v.kind = ObjectiveKind::Unspecified;
    if (j.contains("kind")) {  // M118 (D-120)
        const std::optional<ObjectiveKind> k =
            j.at("kind").is_string() ? objective_kind_from_name(j.at("kind").get<std::string>()) : std::nullopt;
        if (!k || *k == ObjectiveKind::Unspecified) {
            throw DataError("state JSON: D-120: unknown objective kind " + j.at("kind").dump() +
                            " (the kinds are \"home\", \"central\" and \"expansion\")");
        }
        v.kind = *k;
    }
    v.shape.reset();
    if (j.contains("shape")) {  // M129 (D-131): a terrain objective's polygon
        TerrainShape s = j.at("shape").get<TerrainShape>();
        if (s.is_circle()) throw DataError("state JSON: D-131: an objective's 'shape' is a polygon");
        v.shape = std::move(s);
    }
}
void to_json(Json& j, const Mission& v) {
    j = Json{{"first_scoring_round", v.first_scoring_round},
             {"kill_points", v.kill_points},
             {"kill_vp", v.kill_vp},
             {"objectives", v.objectives},
             {"objective_vp", v.objective_vp}};
    if (!v.name.empty()) j["name"] = v.name;  // M118 (D-120): omitted when empty, so older files are unchanged
    if (v.state) j["state"] = *v.state;       // M119 (D-121): omitted without mission state, so older files are unchanged
    if (!v.cards.empty()) j["cards"] = v.cards;            // M121 (D-123): omitted without cards
    if (!v.vp_caps.empty()) j["vp_caps"] = v.vp_caps;      // M121 (D-123): omitted without caps
    if (!v.selections_due.empty()) {                        // M122 (D-124): omitted when none is owed
        Json dues = Json::array();
        for (const SelectionDue& d : v.selections_due) {
            Json dj{{"card", d.card}, {"rule", d.rule}};
            if (d.unit) dj["unit"] = d.unit->v;
            if (d.objective) dj["objective"] = *d.objective;  // M128 (D-130): omitted when absent
            dues.push_back(std::move(dj));
        }
        j["selections_due"] = std::move(dues);
    }
    if (v.pack) {  // M126 (D-128): omitted outside a mission-pack game
        j["pack"] = Json{{"dispositions", Json::array({std::string(force_disposition_name(v.pack->dispositions[0])),
                                                       std::string(force_disposition_name(v.pack->dispositions[1]))})},
                         {"layout", v.pack->layout}};
    }
    if (v.secondaries) j["secondaries"] = *v.secondaries;  // M127 (D-129): omitted without a secondary deck
}
void from_json(const Json& j, Mission& v) {
    j.at("first_scoring_round").get_to(v.first_scoring_round);
    j.at("kill_points").get_to(v.kill_points);
    j.at("kill_vp").get_to(v.kill_vp);
    j.at("objectives").get_to(v.objectives);
    j.at("objective_vp").get_to(v.objective_vp);
    v.name = j.value("name", std::string());
    v.state.reset();
    if (const auto it = j.find("state"); it != j.end()) v.state = it->get<MissionState>();  // M119 (D-121)
    v.cards.clear();
    if (const auto it = j.find("cards"); it != j.end()) {  // M121 (D-123)
        if (!it->is_array()) throw DataError("state JSON: D-123: \"cards\" is a list of cards");
        for (const Json& c : *it) v.cards.push_back(c.get<ScoringCard>());
    }
    v.vp_caps = VpCaps{};
    if (const auto it = j.find("vp_caps"); it != j.end()) v.vp_caps = it->get<VpCaps>();
    v.selections_due.clear();
    if (const auto it = j.find("selections_due"); it != j.end()) {  // M122 (D-124)
        if (!it->is_array()) throw DataError("state JSON: D-124: \"selections_due\" is a list");
        for (const Json& d : *it) {
            SelectionDue due;
            d.at("card").get_to(due.card);
            d.at("rule").get_to(due.rule);
            if (d.contains("unit")) due.unit = UnitId{d.at("unit").get<std::uint32_t>()};
            if (d.contains("objective")) due.objective = d.at("objective").get<std::size_t>();  // M128 (D-130)
            v.selections_due.push_back(due);
        }
    }
    v.pack.reset();
    if (const auto it = j.find("pack"); it != j.end()) {  // M126 (D-128)
        const Json& d = it->at("dispositions");
        if (!d.is_array() || d.size() != 2) throw DataError("state JSON: D-128: \"dispositions\" is a pair of names");
        MissionPack pack;
        for (std::size_t i = 0; i < 2; ++i) {
            const std::optional<ForceDisposition> f =
                d[i].is_string() ? force_disposition_from_name(d[i].get<std::string>()) : std::nullopt;
            if (!f) throw DataError("state JSON: D-128: unknown force disposition " + d[i].dump());
            pack.dispositions[i] = *f;
        }
        it->at("layout").get_to(pack.layout);
        v.pack = std::move(pack);
    }
    v.secondaries.reset();
    if (const auto it = j.find("secondaries"); it != j.end()) v.secondaries = it->get<Secondaries>();  // M127 (D-129)
}

// ---- M119 (D-121): the mission state (checked by check_mission_state_data once the units and terrain are read) ----
namespace {

template <typename E>
E enum_from(const Json& j, std::optional<E> (*from_name)(std::string_view), std::string_view what) {
    if (!j.is_string()) throw DataError("state JSON: D-121: " + std::string(what) + " is a name, not " + j.dump());
    const std::optional<E> e = from_name(j.get<std::string>());
    if (!e) throw DataError("state JSON: D-121: unknown " + std::string(what) + " " + j.dump());
    return *e;
}

}  // namespace
void to_json(Json& j, const MissionSubject& v) {
    j = Json{{"kind", subject_kind_name(v.kind)}, {"index", v.index}};
}
void from_json(const Json& j, MissionSubject& v) {
    v.kind = enum_from(j.at("kind"), &subject_kind_from_name, "subject kind");
    j.at("index").get_to(v.index);
}
void to_json(Json& j, const MissionTag& v) {
    j = Json{{"name", v.name}, {"subject", v.subject}, {"owner", v.owner}, {"lifetime", tag_lifetime_name(v.lifetime)},
             {"turn", v.turn}};
    if (v.about) j["about"] = *v.about;
}
void from_json(const Json& j, MissionTag& v) {
    j.at("name").get_to(v.name);
    j.at("subject").get_to(v.subject);
    j.at("owner").get_to(v.owner);
    v.lifetime = enum_from(j.at("lifetime"), &tag_lifetime_from_name, "tag lifetime");
    j.at("turn").get_to(v.turn);
    v.about.reset();
    if (const auto it = j.find("about"); it != j.end()) v.about = it->get<MissionSubject>();
}
void to_json(Json& j, const OperationMarker& v) {
    j = Json{{"owner", v.owner}, {"place", v.place}, {"turn", v.turn}};
}
void from_json(const Json& j, OperationMarker& v) {
    j.at("owner").get_to(v.owner);
    j.at("place").get_to(v.place);
    j.at("turn").get_to(v.turn);
}
void to_json(Json& j, const UnitTurnStart& v) {
    j = Json{{"unit", v.unit}, {"objectives", v.objectives}, {"terrain_areas", v.terrain_areas}};
}
void from_json(const Json& j, UnitTurnStart& v) {
    j.at("unit").get_to(v.unit);
    j.at("objectives").get_to(v.objectives);
    j.at("terrain_areas").get_to(v.terrain_areas);
}
void to_json(Json& j, const TurnStart& v) {
    Json control = Json::array();
    for (const std::optional<Side>& c : v.control) control.push_back(c ? Json(*c) : Json(nullptr));
    j = Json{{"control", control}, {"units", v.units}};
}
void from_json(const Json& j, TurnStart& v) {
    v.control.clear();
    for (const Json& c : j.at("control")) v.control.push_back(c.is_null() ? std::nullopt : std::optional<Side>(c.get<Side>()));
    j.at("units").get_to(v.units);
}
void to_json(Json& j, const DestroyedUnit& v) {
    j = Json{{"unit", v.unit},
             {"side", v.side},
             {"turn", v.turn},
             {"by_within_range_of", v.by_within_range_of},
             {"started_within_range_of", v.started_within_range_of},
             {"started_within_areas", v.started_within_areas},
             {"starting_strength", v.starting_strength},
             {"on_battlefield", v.on_battlefield}};
    if (v.by) j["by"] = *v.by;
}
void from_json(const Json& j, DestroyedUnit& v) {
    j.at("unit").get_to(v.unit);
    j.at("side").get_to(v.side);
    j.at("turn").get_to(v.turn);
    v.by.reset();
    if (const auto it = j.find("by"); it != j.end()) v.by = it->get<UnitId>();
    j.at("by_within_range_of").get_to(v.by_within_range_of);
    j.at("started_within_range_of").get_to(v.started_within_range_of);
    j.at("started_within_areas").get_to(v.started_within_areas);
    j.at("starting_strength").get_to(v.starting_strength);
    j.at("on_battlefield").get_to(v.on_battlefield);
}
void to_json(Json& j, const DestroyedModel& v) {
    j = Json{{"unit", v.unit},           {"model", v.model},         {"side", v.side},
             {"turn", v.turn},           {"character", v.character}, {"wounds", v.wounds}};
}
void from_json(const Json& j, DestroyedModel& v) {
    j.at("unit").get_to(v.unit);
    j.at("model").get_to(v.model);
    j.at("side").get_to(v.side);
    j.at("turn").get_to(v.turn);
    j.at("character").get_to(v.character);
    j.at("wounds").get_to(v.wounds);
}
void to_json(Json& j, const LeftBattlefield& v) {
    j = Json{{"unit", v.unit}, {"side", v.side}, {"turn", v.turn}, {"how", left_how_name(v.how)}};
}
void from_json(const Json& j, LeftBattlefield& v) {
    j.at("unit").get_to(v.unit);
    j.at("side").get_to(v.side);
    j.at("turn").get_to(v.turn);
    v.how = enum_from(j.at("how"), &left_how_from_name, "way of leaving the battlefield");
}
void to_json(Json& j, const CompletedAction& v) {
    j = Json{{"unit", v.unit}, {"side", v.side}, {"action", v.action}, {"turn", v.turn}};
}
void from_json(const Json& j, CompletedAction& v) {
    j.at("unit").get_to(v.unit);
    j.at("side").get_to(v.side);
    j.at("action").get_to(v.action);
    j.at("turn").get_to(v.turn);
}
void to_json(Json& j, const TurnHistory& v) {
    j = Json{{"turn", v.turn},
             {"start", v.start},
             {"destroyed_units", v.destroyed_units},
             {"destroyed_models", v.destroyed_models},
             {"left_battlefield", v.left_battlefield},
             {"actions_completed", v.actions_completed},
             {"character_models_destroyed", v.character_models_destroyed}};
}
void from_json(const Json& j, TurnHistory& v) {
    j.at("turn").get_to(v.turn);
    j.at("start").get_to(v.start);
    j.at("destroyed_units").get_to(v.destroyed_units);
    j.at("destroyed_models").get_to(v.destroyed_models);
    j.at("left_battlefield").get_to(v.left_battlefield);
    j.at("actions_completed").get_to(v.actions_completed);
    j.at("character_models_destroyed").get_to(v.character_models_destroyed);
}
void to_json(Json& j, const MissionState& v) {
    j = Json{{"tags", v.tags}, {"markers", v.markers}, {"history", v.history}};
}
void from_json(const Json& j, MissionState& v) {
    j.at("tags").get_to(v.tags);
    j.at("markers").get_to(v.markers);
    j.at("history").get_to(v.history);
}

// ---- D-087 (M88): terrain (mm, like the rest of the state) ----
void to_json(Json& j, const TerrainShape& v) {
    if (v.is_circle()) {
        j = Json{{"centre", v.centre}, {"diameter_mm", v.diameter_mm}};
    } else {
        j = Json{{"polygon", v.vertices}};
    }
}
void from_json(const Json& j, TerrainShape& v) {
    v = TerrainShape{};
    if (j.contains("polygon")) {
        if (j.contains("centre") || j.contains("diameter_mm")) {
            throw DataError("state JSON: D-087: a terrain shape is a polygon or a circle, not both");
        }
        j.at("polygon").get_to(v.vertices);
        if (v.vertices.empty()) throw DataError("state JSON: D-087: a terrain polygon needs vertices");
        return;
    }
    j.at("centre").get_to(v.centre);
    j.at("diameter_mm").get_to(v.diameter_mm);
}
// ---- M118 (D-120): the deployment map (mm, like the rest of the state; its geometry is derived, not stored) ----
void to_json(Json& j, const ZoneShape& v) {
    j = Json{{"parts", v.parts}};
    if (!v.cutouts.empty()) j["cutouts"] = v.cutouts;
}
void from_json(const Json& j, ZoneShape& v) {
    j.at("parts").get_to(v.parts);
    v.cutouts.clear();
    if (j.contains("cutouts")) j.at("cutouts").get_to(v.cutouts);
}
void to_json(Json& j, const DeploymentMap& v) {
    j = Json{{"name", v.name},
             {"attacker_edge", v.attacker_edge},
             {"defender_edge", v.defender_edge},
             {"attacker_zone", v.attacker_zone},
             {"defender_zone", v.defender_zone},
             {"territory_line", v.territory_line}};
}
void from_json(const Json& j, DeploymentMap& v) {
    v = DeploymentMap{};
    j.at("name").get_to(v.name);
    j.at("attacker_edge").get_to(v.attacker_edge);
    j.at("defender_edge").get_to(v.defender_edge);
    j.at("attacker_zone").get_to(v.attacker_zone);
    j.at("defender_zone").get_to(v.defender_zone);
    j.at("territory_line").get_to(v.territory_line);
}

void to_json(Json& j, TerrainCategory v) { j = std::string(terrain_category_name(v)); }
void from_json(const Json& j, TerrainCategory& v) {
    const std::optional<TerrainCategory> c = j.is_string() ? terrain_category_from_name(j.get<std::string>()) : std::nullopt;
    if (!c) throw DataError("state JSON: D-087: unknown terrain category " + j.dump());
    v = *c;
}
void to_json(Json& j, const TerrainFeature& v) {
    j = Json{{"name", v.name}, {"category", v.category}, {"shape", v.shape}};
    if (v.height_mm) j["height_mm"] = *v.height_mm;  // Dense features only
}
void from_json(const Json& j, TerrainFeature& v) {
    j.at("name").get_to(v.name);
    j.at("category").get_to(v.category);
    j.at("shape").get_to(v.shape);
    v.height_mm.reset();
    if (j.contains("height_mm")) v.height_mm = j.at("height_mm").get<float>();
}
void to_json(Json& j, const TerrainArea& v) {
    j = Json{{"name", v.name}, {"shape", v.shape}, {"features", v.features}};
    if (v.objective) j["objective"] = *v.objective;  // 14.01: omitted for an area that isn't an objective
}
void from_json(const Json& j, TerrainArea& v) {
    j.at("name").get_to(v.name);
    j.at("shape").get_to(v.shape);
    j.at("features").get_to(v.features);
    v.objective.reset();
    if (j.contains("objective")) v.objective = j.at("objective").get<std::string>();
}
// ---- M108 (D-110): actions (16.01) ----
void to_json(Json& j, const ActionDefinition& v) {
    j = Json{{"name", v.name},
             {"starts", std::string(action_starts_name(v.starts))},
             {"from_battle_round", v.from_battle_round},
             {"keywords", v.keywords},
             {"within_objective_range", v.within_objective_range},
             {"use_limit", std::string(action_use_limit_name(v.use_limit))},
             {"completes", std::string(action_completes_name(v.completes))},
             {"effect", v.effect}};
    // M120 (D-122): the card fields, each omitted at its default (so M108's actions write as before).
    if (v.side) j["side"] = *v.side;
    if (v.subject != ActionSubject::None) j["subject"] = std::string(action_subject_name(v.subject));
    if (v.objective_kind != ObjectiveKind::Unspecified) j["objective_kind"] = std::string(objective_kind_name(v.objective_kind));
    if (v.exclude_home_objective) j["exclude_home_objective"] = true;
    if (v.no_own_markers) j["no_own_markers"] = true;
    if (v.area != ActionArea::Any) j["area"] = std::string(action_area_name(v.area));
    if (!v.not_tagged.empty()) j["not_tagged"] = v.not_tagged;
    if (v.enemy_within_in != 0.0f) j["enemy_within_in"] = v.enemy_within_in;
    if (v.different_subject) j["different_subject"] = true;
    if (v.completes_if != ActionCondition::None) j["completes_if"] = std::string(action_condition_name(v.completes_if));
    if (v.restriction != ActionRestriction::None) j["restriction"] = std::string(action_restriction_name(v.restriction));
    if (!v.effect_tag.empty()) j["effect_tag"] = v.effect_tag;
    if (v.effect_tag_lifetime != TagLifetime::Battle) {
        j["effect_tag_lifetime"] = std::string(tag_lifetime_name(v.effect_tag_lifetime));
    }
    if (v.effect_place_marker) j["effect_place_marker"] = true;
    if (v.effect_remove_marker) j["effect_remove_marker"] = true;
    if (!v.secondary.empty()) j["secondary"] = v.secondary;  // M127 (D-129)
}
namespace {

void read_action(const Json& j, ActionDefinition& v);

}  // namespace

// Every field but "name" may be left out (its default): the scenario's "actions" block reads the same way. A missing
// name or a value of the wrong type is a DataError too.
void from_json(const Json& j, ActionDefinition& v) {
    try {
        read_action(j, v);
    } catch (const nlohmann::json::exception& e) {
        throw DataError(std::string("D-110: a bad action: ") + e.what() + ": " + j.dump());
    }
}

namespace {

void read_action(const Json& j, ActionDefinition& v) {
    if (!j.is_object()) throw DataError("D-110: an action is an object: " + j.dump());
    static constexpr std::string_view kKeys[] = {"name",      "starts",    "from_battle_round", "keywords",
                                                 "within_objective_range", "use_limit", "completes", "effect",
                                                 // M120 (D-122)
                                                 "side", "subject", "objective_kind", "exclude_home_objective",
                                                 "no_own_markers", "area", "not_tagged", "enemy_within_in",
                                                 "different_subject", "completes_if", "restriction", "effect_tag",
                                                 "effect_tag_lifetime", "effect_place_marker", "effect_remove_marker",
                                                 "secondary"};  // M127 (D-129)
    for (const auto& [key, value] : j.items()) {
        if (std::find(std::begin(kKeys), std::end(kKeys), key) == std::end(kKeys)) {
            throw DataError("D-110: unknown field '" + key + "' in an action");
        }
    }
    v = ActionDefinition{};
    j.at("name").get_to(v.name);
    if (const auto it = j.find("starts"); it != j.end()) {
        const auto s = action_starts_from_name(it->get<std::string>());
        if (!s) throw DataError("D-110: unknown STARTS " + it->dump() + " (the value is \"YourShootingPhase\")");
        v.starts = *s;
    }
    if (const auto it = j.find("from_battle_round"); it != j.end()) it->get_to(v.from_battle_round);
    if (const auto it = j.find("keywords"); it != j.end()) it->get_to(v.keywords);
    if (const auto it = j.find("within_objective_range"); it != j.end()) it->get_to(v.within_objective_range);
    if (const auto it = j.find("use_limit"); it != j.end()) {
        const auto s = action_use_limit_from_name(it->get<std::string>());
        if (!s) throw DataError("D-110: unknown USE LIMIT " + it->dump() + " (\"OncePerTurn\" or \"Unlimited\")");
        v.use_limit = *s;
    }
    if (const auto it = j.find("completes"); it != j.end()) {
        const auto s = action_completes_from_name(it->get<std::string>());
        if (!s) throw DataError("D-110: unknown COMPLETES " + it->dump() + " (\"Immediately\" or \"EndOfTurn\")");
        v.completes = *s;
    }
    if (const auto it = j.find("effect"); it != j.end()) it->get_to(v.effect);
    // M120 (D-122): the card fields.
    if (const auto it = j.find("side"); it != j.end()) {
        if (!it->is_string() || (it->get<std::string>() != "A" && it->get<std::string>() != "B")) {
            throw DataError("D-122: an action's side is \"A\" or \"B\", not " + it->dump());
        }
        v.side = it->get<Side>();
    }
    const auto named = [&j](const char* key, auto from_name, auto& out, const char* what) {
        if (const auto it = j.find(key); it != j.end()) {
            const auto x = from_name(it->template get<std::string>());
            if (!x) throw DataError(std::string("D-122: unknown ") + what + " " + it->dump());
            out = *x;
        }
    };
    named("subject", action_subject_from_name, v.subject, "action subject");
    named("objective_kind", objective_kind_from_name, v.objective_kind, "objective kind");
    named("area", action_area_from_name, v.area, "action area");
    named("completes_if", action_condition_from_name, v.completes_if, "completion condition");
    named("restriction", action_restriction_from_name, v.restriction, "restriction");
    named("effect_tag_lifetime", tag_lifetime_from_name, v.effect_tag_lifetime, "tag lifetime");
    if (const auto it = j.find("exclude_home_objective"); it != j.end()) it->get_to(v.exclude_home_objective);
    if (const auto it = j.find("no_own_markers"); it != j.end()) it->get_to(v.no_own_markers);
    if (const auto it = j.find("not_tagged"); it != j.end()) it->get_to(v.not_tagged);
    if (const auto it = j.find("enemy_within_in"); it != j.end()) it->get_to(v.enemy_within_in);
    if (const auto it = j.find("different_subject"); it != j.end()) it->get_to(v.different_subject);
    if (const auto it = j.find("effect_tag"); it != j.end()) it->get_to(v.effect_tag);
    if (const auto it = j.find("effect_place_marker"); it != j.end()) it->get_to(v.effect_place_marker);
    if (const auto it = j.find("effect_remove_marker"); it != j.end()) it->get_to(v.effect_remove_marker);
    if (const auto it = j.find("secondary"); it != j.end()) {  // M127 (D-129)
        if (!it->is_string() || it->get<std::string>().empty()) {
            throw DataError("D-129: an action's \"secondary\" names a secondary card, not " + it->dump());
        }
        v.secondary = it->get<std::string>();
    }
}

}  // namespace
// ---- M109 (D-111): rules that secure objectives (14.03) ----
void to_json(Json& j, const SecureRule& v) {
    j = Json{{"name", v.name}, {"at_end_of", v.at_end_of}, {"keywords", v.keywords}, {"text", v.text}};
    if (v.side) j["side"] = *v.side;  // omitted for both armies
}
namespace {

void read_secure_rule(const Json& j, SecureRule& v) {
    if (!j.is_object()) throw DataError("D-111: a secure rule is an object: " + j.dump());
    static constexpr std::string_view kKeys[] = {"name", "at_end_of", "keywords", "side", "text"};
    for (const auto& [key, value] : j.items()) {
        if (std::find(std::begin(kKeys), std::end(kKeys), key) == std::end(kKeys)) {
            throw DataError("D-111: unknown field '" + key + "' in a secure rule");
        }
    }
    v = SecureRule{};
    j.at("name").get_to(v.name);
    if (const auto it = j.find("at_end_of"); it != j.end()) {
        const std::optional<Phase> p = phase_from_name(it->get<std::string>());
        if (!p || *p == Phase::None) {
            throw DataError("D-111: unknown phase " + it->dump() +
                            " (\"Command\", \"Movement\", \"Shooting\", \"Charge\" or \"Fight\")");
        }
        v.at_end_of = *p;
    }
    if (const auto it = j.find("keywords"); it != j.end()) it->get_to(v.keywords);
    if (const auto it = j.find("side"); it != j.end()) {
        if (!it->is_string() || (it->get<std::string>() != "A" && it->get<std::string>() != "B")) {
            throw DataError("D-111: a secure rule's side is \"A\" or \"B\", not " + it->dump());
        }
        v.side = it->get<Side>();
    }
    if (const auto it = j.find("text"); it != j.end()) it->get_to(v.text);
}

}  // namespace
// Every field but "name" may be left out (its default): the scenario's "secure_rules" block reads the same way.
void from_json(const Json& j, SecureRule& v) {
    try {
        read_secure_rule(j, v);
    } catch (const nlohmann::json::exception& e) {
        throw DataError(std::string("D-111: a bad secure rule: ") + e.what() + ": " + j.dump());
    }
}
// ---- M113 (D-115): rules that allow a surge move (21.01) ----
// The distance is in inches, as a dice expression ("D6", "D6+2") or a number (DiceExpr's JSON).
void to_json(Json& j, const SurgeRule& v) {
    j = Json{{"name", v.name},
             {"condition", std::string(surge_condition_name(v.condition))},
             {"distance_in", v.distance},
             {"keywords", v.keywords},
             {"text", v.text}};
    if (v.side) j["side"] = *v.side;  // omitted for both armies
}
namespace {

void read_surge_rule(const Json& j, SurgeRule& v) {
    if (!j.is_object()) throw DataError("D-115: a surge rule is an object: " + j.dump());
    static constexpr std::string_view kKeys[] = {"name", "condition", "distance_in", "keywords", "side", "text"};
    for (const auto& [key, value] : j.items()) {
        if (std::find(std::begin(kKeys), std::end(kKeys), key) == std::end(kKeys)) {
            throw DataError("D-115: unknown field '" + key + "' in a surge rule");
        }
    }
    v = SurgeRule{};
    j.at("name").get_to(v.name);
    if (const auto it = j.find("condition"); it != j.end()) {
        const std::optional<SurgeCondition> c =
            it->is_string() ? surge_condition_from_name(it->get<std::string>()) : std::nullopt;
        if (!c) {
            throw DataError("D-115: unknown surge condition " + it->dump() +
                            " (\"model_destroyed\", \"lost_wound\" or \"hit\")");
        }
        v.condition = *c;
    }
    if (const auto it = j.find("distance_in"); it != j.end()) it->get_to(v.distance);
    if (const auto it = j.find("keywords"); it != j.end()) it->get_to(v.keywords);
    if (const auto it = j.find("side"); it != j.end()) {
        if (!it->is_string() || (it->get<std::string>() != "A" && it->get<std::string>() != "B")) {
            throw DataError("D-115: a surge rule's side is \"A\" or \"B\", not " + it->dump());
        }
        v.side = it->get<Side>();
    }
    if (const auto it = j.find("text"); it != j.end()) it->get_to(v.text);
}

}  // namespace
// Every field but "name" may be left out (its default): the scenario's "surge_rules" block reads the same way.
void from_json(const Json& j, SurgeRule& v) {
    try {
        read_surge_rule(j, v);
    } catch (const nlohmann::json::exception& e) {
        throw DataError(std::string("D-115: a bad surge rule: ") + e.what() + ": " + j.dump());
    }
}
void to_json(Json& j, const PerformingAction& v) {
    j = Json{{"action", v.action}};
    if (v.subject) j["subject"] = *v.subject;  // D-122 (M120): omitted when absent
}
void from_json(const Json& j, PerformingAction& v) {
    j.at("action").get_to(v.action);
    v.subject.reset();
    if (j.contains("subject")) v.subject = j.at("subject").get<MissionSubject>();
}
void to_json(Json& j, const ActionStartRecord& v) { j = Json{{"action", v.action}, {"subject", v.subject}}; }
void from_json(const Json& j, ActionStartRecord& v) {
    j.at("action").get_to(v.action);
    j.at("subject").get_to(v.subject);
}
void to_json(Json& j, const ActionRecord& v) {
    j = Json{{"started_this_turn", v.started_this_turn}, {"completed", v.completed}};
    if (!v.subjects_this_phase.empty()) j["subjects_this_phase"] = v.subjects_this_phase;  // D-122 (M120)
}
void from_json(const Json& j, ActionRecord& v) {
    j.at("started_this_turn").get_to(v.started_this_turn);
    j.at("completed").get_to(v.completed);
    v.subjects_this_phase.clear();
    if (j.contains("subjects_this_phase")) j.at("subjects_this_phase").get_to(v.subjects_this_phase);
}

void to_json(Json& j, const RangedAttackRecord& v) {
    j = Json{{"this_turn", v.this_turn}, {"previous_turn", v.previous_turn}};
    if (v.before) j["before"] = true;  // D-187 (M174): omitted when false
}
void from_json(const Json& j, RangedAttackRecord& v) {
    j.at("this_turn").get_to(v.this_turn);
    j.at("previous_turn").get_to(v.previous_turn);
    v.before = j.value("before", false);  // D-187 (M174)
}

void to_json(Json& j, const GameState& v) {
    j = Json{{"scenario_name", v.scenario_name},
             {"battlefield", v.battlefield},
             {"battle_rounds", v.battle_rounds},
             {"first_turn", v.first_turn},
             {"sides", v.sides},
             {"units", v.units},
             {"dice", v.dice},
             {"command_points", v.command_points},
             {"flow", v.flow}};
    put_opt(j, "pending", v.pending);
    put_opt(j, "result", v.result);
    // D-076: omitted at the default (D-007), so older files are unchanged.
    if (v.result_rule == ResultRule::PointsDestroyed) j["result_rule"] = "points_destroyed";
    if (v.result_rule == ResultRule::Mission) j["result_rule"] = "mission";  // D-084
    if (v.mission) j["mission"] = *v.mission;  // D-084: omitted without a mission, so older files are unchanged
    // D-081: omitted when empty (every state but a deployment by hand), so older files are unchanged.
    if (!v.undeployed.empty()) j["undeployed"] = v.undeployed;
    if (!v.reserves.empty()) j["reserves"] = v.reserves;  // D-112 (M110): omitted when empty, so older files are unchanged
    if (!v.embarked.empty()) j["embarked"] = v.embarked;  // D-113 (M111): omitted when empty, so older files are unchanged
    if (!v.terrain.empty()) j["terrain"] = v.terrain;  // D-087: omitted without terrain, so older files are unchanged
    // D-096: omitted while neither side has used a stratagem, so older files are unchanged.
    if (!v.stratagems[0].empty() || !v.stratagems[1].empty()) j["stratagems"] = v.stratagems;
    // D-110 (M108): omitted without actions / while no side has started one, so older files are unchanged.
    if (!v.actions.empty()) j["actions"] = v.actions;
    if (!v.action_records[0].empty() || !v.action_records[1].empty()) j["action_records"] = v.action_records;
    if (!v.secure_rules.empty()) j["secure_rules"] = v.secure_rules;  // D-111 (M109): omitted without them
    if (!v.surge_rules.empty()) j["surge_rules"] = v.surge_rules;  // D-115 (M113): omitted without them
    // M118 (D-120): omitted without a deployment map, so older files are unchanged.
    if (v.deployment_map) j["deployment_map"] = *v.deployment_map;
    if (v.attacker) j["attacker"] = *v.attacker;
    if (v.army_rules) j["army_rules"] = *v.army_rules;  // M145 (D-147): omitted with army rules off
    if (!v.rule_uses.empty()) j["rule_uses"] = v.rule_uses;  // M147 (D-149): omitted when empty
    if (!v.rule_effects.empty()) j["rule_effects"] = v.rule_effects;  // M148 (D-150): omitted when empty
    if (!v.orders_issued.empty()) j["orders_issued"] = v.orders_issued;  // M202 (D-232): omitted when empty
    if (!v.markers.empty()) j["markers"] = v.markers;  // M168b (D-175): omitted when empty
}
void from_json(const Json& j, GameState& v) {
    j.at("scenario_name").get_to(v.scenario_name);
    j.at("battlefield").get_to(v.battlefield);
    j.at("battle_rounds").get_to(v.battle_rounds);
    j.at("first_turn").get_to(v.first_turn);
    j.at("sides").get_to(v.sides);
    j.at("units").get_to(v.units);
    j.at("dice").get_to(v.dice);
    j.at("command_points").get_to(v.command_points);
    v.stratagems = {};
    if (const auto it = j.find("stratagems"); it != j.end()) it->get_to(v.stratagems);  // D-096
    j.at("flow").get_to(v.flow);
    get_opt(j, "pending", v.pending);
    get_opt(j, "result", v.result);
    v.result_rule = ResultRule::D007Draw;
    if (j.contains("result_rule")) {
        const Json& r = j.at("result_rule");
        if (r.is_string() && r.get<std::string>() == "points_destroyed") {
            v.result_rule = ResultRule::PointsDestroyed;
        } else if (r.is_string() && r.get<std::string>() == "mission") {
            v.result_rule = ResultRule::Mission;  // D-084
        } else {
            throw DataError("state JSON: D-076: unknown result_rule " + r.dump() +
                            " (the values are \"points_destroyed\" and \"mission\")");
        }
    }
    v.mission.reset();
    if (j.contains("mission")) v.mission = j.at("mission").get<Mission>();  // D-084
    v.undeployed.clear();
    if (j.contains("undeployed")) j.at("undeployed").get_to(v.undeployed);  // D-081
    check_undeployed(v);
    v.reserves.clear();
    if (j.contains("reserves")) j.at("reserves").get_to(v.reserves);  // D-112 (M110)
    v.embarked.clear();
    if (j.contains("embarked")) j.at("embarked").get_to(v.embarked);  // D-113 (M111)
    check_reserves(v);
    check_embarked(v);
    // D-183: before the points check, which reads the units a rule can add (their templates).
    v.army_rules.reset();
    if (j.contains("army_rules")) v.army_rules = j.at("army_rules").get<ArmyRulesState>();  // M145 (D-147)
    check_points_data(v, "state JSON");  // D-076: the points and their bounds (undeployed units included, D-081)
    // M118 (D-120): the deployment map (its geometry rebuilt) and the Attacker, before the mission reads the zones.
    v.deployment_map.reset();
    if (j.contains("deployment_map")) {
        v.deployment_map = j.at("deployment_map").get<DeploymentMap>();
        check_and_build_map(*v.deployment_map, v.battlefield, "state JSON");
    }
    v.attacker.reset();
    if (j.contains("attacker")) v.attacker = j.at("attacker").get<Side>();
    v.rule_uses.clear();
    if (const auto it = j.find("rule_uses"); it != j.end()) it->get_to(v.rule_uses);  // M147 (D-149)
    v.rule_effects.clear();
    if (const auto it = j.find("rule_effects"); it != j.end()) it->get_to(v.rule_effects);  // M148 (D-150)
    v.orders_issued.clear();
    if (const auto it = j.find("orders_issued"); it != j.end()) it->get_to(v.orders_issued);  // M202 (D-232)
    v.markers.clear();
    if (const auto it = j.find("markers"); it != j.end()) it->get_to(v.markers);  // M168b (D-175)
    check_battlefield_roles_data(v, "state JSON");
    check_mission_data(v, "state JSON");  // D-084
    // M90 (D-091): an Objective Consolidation in progress names one of the mission's objectives.
    if (v.flow.move && v.flow.move->objective &&
        (!v.mission || *v.flow.move->objective >= v.mission->objectives.size())) {
        throw DataError("state JSON: D-091: the move in progress names objective " +
                        std::to_string(*v.flow.move->objective) + ", which the mission doesn't have");
    }
    v.terrain.clear();
    if (j.contains("terrain")) j.at("terrain").get_to(v.terrain);  // D-087 (M88)
    check_terrain_data(v, "state JSON");
    v.actions.clear();
    if (j.contains("actions")) j.at("actions").get_to(v.actions);  // D-110 (M108)
    v.action_records = {};
    if (j.contains("action_records")) j.at("action_records").get_to(v.action_records);
    check_actions_data(v, "state JSON");
    v.secure_rules.clear();
    if (j.contains("secure_rules")) j.at("secure_rules").get_to(v.secure_rules);  // D-111 (M109)
    check_secure_rules_data(v, "state JSON");
    v.surge_rules.clear();
    if (j.contains("surge_rules")) j.at("surge_rules").get_to(v.surge_rules);  // D-115 (M113)
    check_surge_rules_data(v, "state JSON");
    check_mission_state_data(v, "state JSON");  // M119 (D-121): after the units, mission, terrain and actions
    check_scoring_data(v, "state JSON");        // M121 (D-123): the mission cards
    check_secondary_data(v, "state JSON");      // M127 (D-129): the secondary deck and hands
}

}  // namespace wh40k::core
