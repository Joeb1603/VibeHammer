#include "core/state/rule_record.hpp"
#include "core/state/stratagems.hpp"

#include <algorithm>
#include <initializer_list>

#include "core/data/datasheet.hpp"
#include "core/data/load_error.hpp"
#include "core/model/unit_ability.hpp"

namespace wh40k::core {

namespace {

using Json = nlohmann::json;

constexpr std::array<std::string_view, 7> kKinds{"core_ability", "army_rule", "datasheet_ability", "wargear_ability",
                                                 "detachment_rule", "enhancement", "stratagem"};

// The keys of D-147's vocabulary that a later milestone adds (refused until then, with the milestone).
std::string later(std::string_view /*key*/) {
    // M151 (D-153): none of batch 4.1's is left (fight_on_death and the wounds-remaining condition are read).
    return {};
}

[[noreturn]] void fail(const std::string& where, const std::string& what) { throw DataError(where + ": " + what); }

void only_keys(const Json& j, std::initializer_list<std::string_view> keys, const std::string& where) {
    if (!j.is_object()) fail(where, "D-148: expected an object, not " + j.dump());
    for (auto it = j.begin(); it != j.end(); ++it) {
        if (std::find(keys.begin(), keys.end(), it.key()) != keys.end()) continue;
        const std::string m = later(it.key());
        fail(where, "D-148: '" + it.key() + "' " +
                        (m.empty() ? std::string("is not a key here (D-147 section 3)")
                                   : "is not read yet: " + m + " adds it (D-147 section 2)"));
    }
}

std::string text(const Json& j, std::string_view key, const std::string& where) {
    if (!j.contains(key)) fail(where, "D-148: missing '" + std::string(key) + "'");
    const Json& v = j.at(key);
    if (!v.is_string() || v.get<std::string>().empty()) {
        fail(where, "D-148: '" + std::string(key) + "' must be a non-empty string, not " + v.dump());
    }
    return v.get<std::string>();
}

int integer(const Json& v, std::string_view key, const std::string& where) {
    if (!v.is_number_integer()) fail(where, "D-148: '" + std::string(key) + "' must be a whole number, not " + v.dump());
    return v.get<int>();
}

std::vector<std::string> keywords(const Json& j, std::string_view key, const std::string& where) {
    std::vector<std::string> out;
    if (!j.contains(key)) return out;
    const Json& v = j.at(key);
    if (!v.is_array() || v.empty()) fail(where, "D-148: '" + std::string(key) + "' must be a non-empty list");
    for (const Json& k : v) {
        if (!k.is_string() || k.get<std::string>().empty()) fail(where, "D-148: a keyword must be a non-empty string");
        out.push_back(k.get<std::string>());
    }
    return out;
}

WeaponKind weapon_kind(const Json& v, const std::string& where) {
    if (v == "ranged") return WeaponKind::Ranged;
    if (v == "melee") return WeaponKind::Melee;
    fail(where, "D-148: a type is \"ranged\" or \"melee\", not " + v.dump());
}

// M158 (D-164): the names of a filter's state parts.
constexpr std::array<std::pair<RecordEvent, std::string_view>, 16> kEvents{{
    {RecordEvent::Charged, "charged"},
    {RecordEvent::Advanced, "advanced"},
    {RecordEvent::FellBack, "fell_back"},
    {RecordEvent::Disembarked, "disembarked"},
    {RecordEvent::Arrived, "arrived"},
    {RecordEvent::DeepStrike, "deep_strike"},
    {RecordEvent::Targeted, "targeted"},
    {RecordEvent::DestroyedUnit, "destroyed_unit"},  // M164 (D-170)
    // M174 (D-187):
    {RecordEvent::SetUp, "set_up"},
    {RecordEvent::MovedOver3, "moved_over_3in"},
    {RecordEvent::NormalMove, "normal_move"},
    {RecordEvent::RemainedStationary, "remained_stationary"},
    {RecordEvent::DestroyedModel, "destroyed_model"},
    {RecordEvent::EligibleToFight, "eligible_to_fight"},  // M177 (D-193, F1)
    // M207 (D-237): this phase's, under this turn's names (events_of tells them apart by the list they are in).
    {RecordEvent::SetUpThisPhase, "set_up"},
    {RecordEvent::NormalMoveThisPhase, "normal_move"},
}};

// M174 (D-187): the events read this phase (the others this turn).
bool phase_event(RecordEvent e) {
    return e == RecordEvent::Targeted || e == RecordEvent::DestroyedUnit || e == RecordEvent::DestroyedModel ||
           e == RecordEvent::EligibleToFight ||  // M177 (D-193, F1)
           e == RecordEvent::SetUpThisPhase || e == RecordEvent::NormalMoveThisPhase;  // M207 (D-237)
}

RecordUnitFilter unit_filter(const Json& j, const std::string& where, bool relative = false, bool model = false);

// ---- M203 (D-233): each reads its own parts off a copy of the JSON and hands the rest to the parser it widens (nullopt:
// none of its parts is there), so the older parsers and their key lists stay as they were. Defined at the end. ----
std::optional<RecordUnitFilter> m203_filter(const Json& j, const std::string& where, bool relative, bool model);
std::optional<RecordAttackFilter> m203_attack_filter(const Json& j, const std::string& where);
std::optional<RecordBlock> m203_block(const std::string& kind, const Json& b, const std::string& at);
// M203 (D-233): the blocks of its forms a stratagem's EFFECT can have (MERCILESS FUSILLADE's "it can only target", a
// half_range block and a screen).
[[nodiscard]] bool m203_stratagem_block(const RecordBlock& b) {
    return std::holds_alternative<RecordOnlyTarget>(b) || std::holds_alternative<RecordHalfRange>(b) ||
           std::holds_alternative<RecordScreen>(b) || std::holds_alternative<RecordTargetsUnengaged>(b);  // M210 (D-240)
}
std::optional<RecordStep> m203_step(const std::string& kind, const Json& b, const std::string& at);
std::optional<RecordOn> m203_on(const Json& w, const std::string& where, bool stratagem);
std::optional<RecordAura> m203_aura(const Json& j, const RuleRecord& r, const std::string& where);
std::optional<RecordEffect> m203_effect(const Json& j, const RuleRecord& r, const std::string& where);

std::vector<RecordEvent> events_of(const Json& j, bool phase, const std::string& where) {
    if (!j.is_array() || j.empty()) fail(where, "D-164: \"this_turn\" and \"this_phase\" list what the unit did");
    std::vector<RecordEvent> out;
    for (const Json& x : j) {
        std::optional<RecordEvent> e;
        for (const auto& [k, n] : kEvents) {
            // A name of both lists is the one of this list (M207, D-237).
            if (x.is_string() && x.get_ref<const std::string&>() == n && (!e || phase_event(k) == phase)) e = k;
        }
        if (!e) fail(where, "D-164: " + x.dump() + " is not an event (charged, advanced, fell_back, disembarked, arrived, "
                            "deep_strike, targeted, destroyed_unit; D-187: set_up, moved_over_3in, normal_move, "
                            "remained_stationary, destroyed_model; D-193: eligible_to_fight)");
        if (phase_event(*e) != phase) {
            fail(where, "D-164 (own decision): \"targeted\" is this phase's (and \"destroyed_unit\", D-170; "
                        "\"destroyed_model\", D-187; \"eligible_to_fight\", D-193; D-237: \"set_up\" and "
                        "\"normal_move\" too), every other event this turn's");
        }
        out.push_back(*e);
    }
    return out;
}

int positive(const Json& j, std::string_view key, const std::string& where) {
    if (!j.contains(key)) fail(where, "D-164: missing '" + std::string(key) + "'");
    const int n = integer(j.at(key), key, where);
    if (n < 1) fail(where, "D-164: '" + std::string(key) + "' is 1 or more");
    return n;
}

std::vector<std::string> names_of(const Json& j, std::string_view key, const std::string& where) {
    return keywords(j, key, where);  // a non-empty list of non-empty strings
}

// M158 (D-164): the unit state parts of a filter (RecordUnitFilter's comment).
// M173 (D-180): a doctrine's name is one lower-case word ("assault"), as a record names it.
bool doctrine_name(const std::string& n) {
    return !n.empty() && std::all_of(n.begin(), n.end(), [](char c) { return c >= 'a' && c <= 'z'; });
}

std::vector<std::string> doctrine_names(const Json& j, const std::string& where) {
    if (!j.is_array() || j.empty()) fail(where, "D-180: a list of doctrines names one or more");
    std::vector<std::string> out;
    for (const Json& x : j) {
        if (!x.is_string() || !doctrine_name(x.get<std::string>())) {
            fail(where, "D-180: a doctrine's name is a lower-case word, not " + x.dump());
        }
        if (std::find(out.begin(), out.end(), x.get<std::string>()) != out.end()) {
            fail(where, "D-180: " + x.dump() + " is listed twice");
        }
        out.push_back(x.get<std::string>());
    }
    return out;
}

void state_parts(const Json& j, RecordUnitFilter& f, const std::string& where, bool model) {
    if (j.contains("strength")) {
        const Json& v = j.at("strength");
        if (v == "starting") {
            f.strength = RecordStrength::Starting;
        } else if (v == "below_starting") {
            f.strength = RecordStrength::BelowStarting;
        } else if (v == "below_half") {
            f.strength = RecordStrength::BelowHalf;
        } else if (v == "at_or_below_half") {
            f.strength = RecordStrength::AtOrBelowHalf;
        } else if (v == "below_starting_or_wounded") {
            f.strength = RecordStrength::BelowStartingOrWounded;  // M168b (D-175)
        } else {
            fail(where, "D-164: a strength is \"starting\", \"below_starting\", \"below_half\" or "
                        "\"at_or_below_half\" (M168b: or \"below_starting_or_wounded\"), not " + v.dump());
        }
    }
    if (j.contains("battle_shocked")) {
        if (!j.at("battle_shocked").is_boolean()) fail(where, "D-164: \"battle_shocked\" is true or false");
        f.battle_shocked = j.at("battle_shocked").get<bool>();
    }
    if (j.contains("this_turn")) f.this_turn = events_of(j.at("this_turn"), false, where);
    if (j.contains("this_phase")) f.this_phase = events_of(j.at("this_phase"), true, where);
    if (j.contains("objective") && j.at("objective").is_object()) {  // M168 (D-174)
        only_keys(j.at("objective"), {"chosen"}, where + " objective");
        f.objective_chosen = text(j.at("objective"), "chosen", where + " objective");
    } else if (j.contains("objective")) {
        const Json& v = j.at("objective");
        if (v == "any") {
            f.objective = RecordObjectiveRange::Any;
        } else if (v == "controlled") {
            f.objective = RecordObjectiveRange::Controlled;
        } else if (v == "not_controlled") {
            f.objective = RecordObjectiveRange::NotControlled;
        } else if (v == "none") {
            f.objective = RecordObjectiveRange::None;
        } else {
            fail(where, "D-164: an objective range is \"any\", \"controlled\", \"not_controlled\" or \"none\", not " +
                            v.dump());
        }
    }
    if (j.contains("opponent_zone")) {
        only_keys(j.at("opponent_zone"), {"wholly_within_in"}, where + " opponent_zone");
        f.opponent_zone_in = positive(j.at("opponent_zone"), "wholly_within_in", where);
    }
    if (j.contains("edge")) {
        only_keys(j.at("edge"), {"within_in"}, where + " edge");
        f.edge_in = positive(j.at("edge"), "within_in", where);
    }
    if (j.contains("near")) {
        const Json& n = j.at("near");
        const std::string at = where + " near";
        only_keys(n, {"within_in", "engaged", "units", "none", "toughness_at_least_own"}, at);
        if (n.contains("toughness_at_least_own")) {  // M174 (D-187, CN3)
            if (n.at("toughness_at_least_own") != true) fail(at, "D-187: \"toughness_at_least_own\" is true or omitted");
            f.near_toughness_at_least = true;
        }
        if (n.contains("within_in") == n.contains("engaged")) fail(at, "D-164: near is \"within_in\" N or \"engaged\"");
        if (n.contains("within_in")) f.near_in = positive(n, "within_in", at);
        if (n.contains("engaged")) {
            if (n.at("engaged") != true) fail(at, "D-164: \"engaged\" is true or omitted");
            f.near_engaged = true;
        }
        if (n.contains("none")) {
            if (n.at("none") != true) fail(at, "D-164: 'none' is true or omitted");
            f.near_none = true;
        }
        if (!n.contains("units")) fail(at, "D-164: near names its units");
        f.near.push_back(unit_filter(n.at("units"), at + " units"));
        if (!f.near.front().friendly) fail(at, "D-164: near's units name their side");
    }
    if (j.contains("in_aura")) {
        if (j.at("in_aura").is_object()) {  // M168 (D-174)
            const Json& a = j.at("in_aura");
            only_keys(a, {"rule", "not_from"}, where + " in_aura");
            f.in_aura = text(a, "rule", where + " in_aura");
            f.in_aura_not_from = keywords(a, "not_from", where + " in_aura");
            if (f.in_aura_not_from.empty()) fail(where, "D-174: \"not_from\" names keywords");
        } else {
            f.in_aura = text(j, "in_aura", where);
        }
    }
    if (j.contains("used")) {
        // M162 (D-168, C3): "made a Dark Pact this phase (and did not fail the resulting Leadership test)".
        const Json& u = j.at("used");
        const std::string at = where + " used";
        only_keys(u, {"rule", "passed"}, at);
        f.used = text(u, "rule", at);
        if (f.used.empty()) fail(at, "D-168: \"used\" names a rule");
        if (u.contains("passed")) {
            if (!u.at("passed").is_boolean()) fail(at, "D-168: \"passed\" is true or false");
            f.used_passed = u.at("passed").get<bool>();
        }
    }
    if (j.contains("models")) {
        const Json& m = j.at("models");
        const std::string at = where + " models";
        only_keys(m, {"contains", "count", "at_least", "every_other", "except"}, at);
        f.has_models = names_of(m, "contains", at);
        if (m.contains("count")) {  // M209 (D-239, F5): N models of each of those types
            f.has_models_count = positive(m, "count", at);
            if (f.has_models.empty() || f.has_models_count < 2) fail(at, "D-239: \"count\" is of the \"contains\" types (2 or more)");
        }
        if (m.contains("at_least")) f.at_least_models = positive(m, "at_least", at);
        if (m.contains("every_other")) {
            f.every_other.push_back(unit_filter(m.at("every_other"), at + " every_other", false, true));
            if (f.every_other.front().friendly || f.every_other.front().reads_state()) {
                fail(at, "D-164: every other model's filter is of model keywords and types");
            }
        }
        f.except_models = names_of(m, "except", at);
        if (!f.except_models.empty() && f.every_other.empty()) fail(at, "D-164: \"except\" goes with \"every_other\"");
        if (f.has_models.empty() && f.at_least_models == 0 && f.every_other.empty()) fail(at, "D-164: an empty make-up");
    }
    if (j.contains("any_of")) {
        const Json& a = j.at("any_of");
        if (!a.is_array() || a.size() < 2) fail(where, "D-164: \"any_of\" lists two or more filters");
        for (const Json& x : a) {
            f.any_of.push_back(unit_filter(x, where + " any_of", false, model));  // D-237: of a model filter, its models
            if (f.any_of.back().friendly) fail(where, "D-164: \"any_of\" filters have no side (the filter's own)");
        }
    }
    // M163 (D-169): "none_of" (one or more) and "all_of" (two or more) filters, of no side.
    for (const char* key : {"none_of", "all_of"}) {
        if (!j.contains(key)) continue;
        const Json& a = j.at(key);
        const std::size_t least = std::string_view(key) == "all_of" ? 2 : 1;
        if (!a.is_array() || a.size() < least) {
            fail(where, "D-169: \"" + std::string(key) + "\" lists " + (least == 2 ? "two" : "one") + " or more filters");
        }
        std::vector<RecordUnitFilter>& out = std::string_view(key) == "all_of" ? f.all_of : f.none_of;
        for (const Json& x : a) {
            out.push_back(unit_filter(x, where + " " + key));
            if (out.back().friendly) fail(where, "D-169: \"" + std::string(key) + "\" filters have no side (the filter's own)");
        }
    }
    if (j.contains("visible_to")) {
        f.visible_to.push_back(unit_filter(j.at("visible_to"), where + " visible_to"));
        if (!f.visible_to.front().friendly) fail(where, "D-169: \"visible_to\" names its units' side");
        if (f.visible_to.front().reads_state()) fail(where, "D-169 (own decision): \"visible_to\"'s units are of keywords");
    }
    if (j.contains("has_ability")) {
        f.has_ability = text(j, "has_ability", where);
        if (f.has_ability.empty()) fail(where, "D-169: \"has_ability\" names an ability");
    }
    // M164 (D-170): "led" and "chosen".
    if (j.contains("led")) {
        if (j.at("led") != true) fail(where, "D-170: \"led\" is true or omitted");
        f.led = true;
    }
    if (j.contains("chosen")) {
        const Json& c = j.at("chosen");
        const std::string at = where + " chosen";
        only_keys(c, {"as", "option"}, at);
        f.chosen_as = text(c, "as", at);
        if (f.chosen_as.empty()) fail(at, "D-170: \"chosen\" names the choice (\"as\")");
        f.chosen_option = static_cast<std::uint32_t>(positive(c, "option", at));
    }
    // M168b (D-175): "near_marker", "moved_over" and "attached".
    if (j.contains("near_marker")) {
        const Json& m = j.at("near_marker");
        const std::string at = where + " near_marker";
        only_keys(m, {"name", "wholly_within_in"}, at);
        f.near_marker = text(m, "name", at);
        if (f.near_marker.empty()) fail(at, "D-175: \"near_marker\" names its markers");
        f.near_marker_in = positive(m, "wholly_within_in", at);
    }
    if (j.contains("moved_over")) {
        if (j.at("moved_over") != true) fail(where, "D-175: \"moved_over\" is true or omitted");
        f.moved_over = true;
    }
    if (j.contains("attached")) {
        if (!j.at("attached").is_boolean()) fail(where, "D-175: \"attached\" is true or false");
        f.attached = j.at("attached").get<bool>();
    }
    // M173 (D-180): "doctrine" (CD4) and "army_includes" (AS3).
    if (j.contains("doctrine")) {
        f.doctrine = text(j, "doctrine", where);
        if (!doctrine_name(f.doctrine)) fail(where, "D-180: \"doctrine\" names a doctrine (a lower-case word)");
    }
    // M202 (D-232, OR1): "order": a unit affected by that Order (a name), or by any Order (true).
    if (j.contains("order")) {
        const Json& o = j.at("order");
        if (o == true) {
            f.order_any = true;
        } else if (o.is_string() && !o.get<std::string>().empty()) {
            f.order = o.get<std::string>();
        } else {
            fail(where, "D-232: \"order\" names an Order, or is true (any Order)");
        }
    }
    // M174 (D-187): "terrain_area", "hidden" and "entrenched" (true or false), "equipped_with" and "objective_state".
    for (const char* key : {"terrain_area", "hidden", "entrenched"}) {
        if (!j.contains(key)) continue;
        if (!j.at(key).is_boolean()) fail(where, std::string("D-187: \"") + key + "\" is true or false");
        const bool v = j.at(key).get<bool>();
        (std::string_view(key) == "terrain_area" ? f.terrain_area : std::string_view(key) == "hidden" ? f.hidden
                                                                                                    : f.entrenched) = v;
    }
    if (j.contains("equipped_with")) {
        const Json& w = j.at("equipped_with");
        if (!w.is_array() || w.empty()) fail(where, "D-187: \"equipped_with\" lists weapon abilities");
        for (const Json& n : w) {
            const std::string name = n.is_string() ? n.get<std::string>() : std::string();
            WeaponAbility a = parse_weapon_ability(name);
            // An ability with an X named without it ("melta": any [MELTA X]; the kind is what is compared).
            if (std::holds_alternative<ability::Unknown>(a)) a = parse_weapon_ability(name + " 1");
            if (std::holds_alternative<ability::Unknown>(a)) fail(where, "D-187: '" + n.dump() + "' is not a weapon ability (24)");
            f.equipped_with.push_back(std::move(a));
        }
    }
    if (j.contains("objective_state")) {
        f.objective_state = text(j, "objective_state", where);
        if (f.objective_state.empty()) fail(where, "D-187: \"objective_state\" names a state");
    }
    if (j.contains("one_shot_left")) {  // M210 (D-240, LA4)
        f.one_shot_left = text(j, "one_shot_left", where);
        if (f.one_shot_left.empty()) fail(where, "D-240: \"one_shot_left\" names a [ONE SHOT] weapon");
    }
    if (j.contains("army_includes")) {
        f.army_includes.push_back(unit_filter(j.at("army_includes"), where + " army_includes"));
        const RecordUnitFilter& a = f.army_includes.front();
        if (a.friendly || a.reads_state() || !a.selected.empty() || !a.has_ability.empty() || !a.any_of.empty() ||
            !a.none_of.empty() || !a.all_of.empty() || (a.keywords.empty() && a.any_keywords.empty())) {
            fail(where, "D-180: \"army_includes\" is a filter of keywords and datasheet names (no side or state)");
        }
    }
    // M174b (D-189, TP2): "carrying" (a filter of the units embarked within it) and "embark_within_in" (wholly within N"
    // of a friendly TRANSPORT it can embark within).
    if (j.contains("carrying")) {
        f.carrying.push_back(unit_filter(j.at("carrying"), where + " carrying"));
        const RecordUnitFilter& c = f.carrying.front();
        if (c.friendly || !c.selected.empty() || (c.keywords.empty() && c.any_keywords.empty())) {
            fail(where, "D-189: \"carrying\" is a filter of the embarked units' keywords (no side or selection)");
        }
    }
    if (j.contains("embark_within_in")) {
        f.embark_within_in = integer(j.at("embark_within_in"), "embark_within_in", where);
        if (f.embark_within_in < 1) fail(where, "D-189: a range is at least 1\"");
    }
}

// `relative`: the filter may measure from a model or unit of the rule's own (M149: "within_in", "visible").
// M158 (D-164): `model`: a model filter (its "types" and "bodyguard" too); every filter reads M158's unit state.
RecordUnitFilter unit_filter(const Json& j, const std::string& where, bool relative, bool model) {
    if (std::optional<RecordUnitFilter> x = m203_filter(j, where, relative, model)) return std::move(*x);  // D-233
    if (model) {
        only_keys(j, {"side", "keywords", "not_keywords", "selected", "any_keywords", "within_in", "visible", "strength",
                      "battle_shocked", "this_turn", "this_phase", "objective", "opponent_zone", "edge", "near",
                      "in_aura", "models", "any_of", "types", "bodyguard", "used", "none_of", "all_of", "visible_to",
                      "has_ability", "led", "chosen", "armed", "near_marker", "moved_over", "attached", "doctrine",
                      "army_includes", "terrain_area", "hidden", "entrenched", "equipped_with", "objective_state",
                      "carrying", "embark_within_in", "order", "one_shot_left"},
                  where);
    } else {
        only_keys(j, {"side", "keywords", "not_keywords", "selected", "any_keywords", "within_in", "visible", "strength",
                      "battle_shocked", "this_turn", "this_phase", "objective", "opponent_zone", "edge", "near",
                      "in_aura", "models", "any_of", "used", "none_of", "all_of", "visible_to", "has_ability", "led",
                      "chosen", "near_marker", "moved_over", "attached", "doctrine", "army_includes", "terrain_area",
                      "hidden", "entrenched", "equipped_with", "objective_state", "carrying", "embark_within_in", "order",
                      "one_shot_left"},
                  where);
    }
    RecordUnitFilter f;
    state_parts(j, f, where, model);  // M158 (D-164)
    if (model) {
        f.types = names_of(j, "types", where);
        if (j.contains("bodyguard")) {
            if (j.at("bodyguard") != true) fail(where, "D-164: \"bodyguard\" is true or omitted");
            f.bodyguard = true;
        }
        if (j.contains("armed")) {  // M164 (D-170)
            const Json& a = j.at("armed");
            only_keys(a, {"weapons", "at_least"}, where + " armed");
            f.armed_with = names_of(a, "weapons", where + " armed");
            f.armed_at_least = positive(a, "at_least", where + " armed");
            if (f.armed_with.empty()) fail(where, "D-170: \"armed\" names its weapons");
        }
    }
    if ((j.contains("within_in") || j.contains("visible")) && !relative) {
        fail(where, "D-151: \"within_in\" and \"visible\" measure from a selection's subject or a stratagem_targets "
                    "rule's models");
    }
    if (j.contains("within_in")) {
        f.within_in = integer(j.at("within_in"), "within_in", where);  // M149 (D-151)
        if (f.within_in < 1) fail(where, "D-151: a range is at least 1\"");
    }
    if (j.contains("visible")) {
        if (j.at("visible") != true) fail(where, "D-151: \"visible\" is true or omitted");
        f.visible = true;
    }
    f.any_keywords = keywords(j, "any_keywords", where);  // M149 (D-151): one of them at least
    if (f.any_keywords.size() == 1) fail(where, "D-151: \"any_keywords\" lists two or more (one: \"keywords\")");
    if (j.contains("selected")) {
        f.selected = text(j, "selected", where);  // M148 (D-150): a selection of the record's side
        if (f.selected.empty()) fail(where, "D-150: a selection has a name");
    }
    if (j.contains("side")) {
        const Json& s = j.at("side");
        if (s == "friendly") {
            f.friendly = true;
        } else if (s == "enemy") {
            f.friendly = false;
        } else {
            fail(where, "D-148: a side is \"friendly\" or \"enemy\", not " + s.dump());
        }
    }
    f.keywords = keywords(j, "keywords", where);
    f.not_keywords = keywords(j, "not_keywords", where);
    // D-164: Engagement Range is of enemy units (03.04). M167 (D-173): an enemy unit's are friendly units (Mischief
    // Makers: "an enemy unit within Engagement Range of one or more units with this ability").
    if (f.near_engaged && f.near.front().friendly == std::optional<bool>(f.friendly != std::optional<bool>(false))) {
        fail(where + " near", "D-164: Engagement Range is of enemy units (03.04)");
    }
    return f;
}

// M159 (D-165): a filter that may carry "own" (with "selected": only the selection its rule's own unit made, read where
// `owned`) and, where it is measured from a unit (`relative`), "engaged" (within its Engagement Range, 03.04).
RecordUnitFilter owned_filter(const Json& j, const std::string& where, bool relative, bool owned) {
    if (!j.is_object()) return unit_filter(j, where, relative);
    Json rest = j;
    bool own = false;
    bool engaged = false;
    if (rest.contains("own")) {
        if (!owned) {
            fail(where, "D-165 (own decision): \"own\" is read on an attack's target, a destroyed trigger's units and a "
                        "step's units");
        }
        if (rest.at("own") != true) fail(where, "D-165: \"own\" is true or omitted");
        own = true;
        rest.erase("own");
    }
    if (rest.contains("engaged")) {
        if (!relative) fail(where, "D-165: \"engaged\" is measured from a unit (a step's units, a selection's)");
        if (rest.at("engaged") != true) fail(where, "D-165: \"engaged\" is true or omitted");
        engaged = true;
        rest.erase("engaged");
    }
    RecordUnitFilter f = unit_filter(rest, where, relative);
    if (own && f.selected.empty()) fail(where, "D-165: \"own\" goes with \"selected\"");
    f.own = own;
    f.engaged = engaged;
    return f;
}

RecordAttackFilter attack_filter(const Json& j, const std::string& where) {
    if (std::optional<RecordAttackFilter> x = m203_attack_filter(j, where)) return std::move(*x);  // D-233
    only_keys(j, {"type", "against", "target", "attacker", "ability", "fell_back", "psychic", "closest", "hidden",
                  "s_greater_than_t", "weapons", "without", "critical_wound", "s_less_than_t", "s_at_most_t",
                  "not_weapons"},
              where);
    RecordAttackFilter f;
    if (j.contains("weapons")) {
        // M161 (D-167, G5): the weapons of these names ("this model's hellforged weapons", "its Bolt of Change").
        f.weapons = keywords(j, "weapons", where);
    }
    if (j.contains("not_weapons")) {
        // M174b (D-189, WA2): the weapons of none of these names ("Other melee weapons": Full-throttle Assault).
        if (j.contains("weapons")) fail(where, "D-189: a filter names its weapons (\"weapons\") or the others (\"not_weapons\")");
        f.not_weapons = keywords(j, "not_weapons", where);
    }
    if (j.contains("without")) {
        // M161 (D-167, G2): the weapons without an ability of their own ("ranged weapons (excluding Blast weapons)").
        const Json& w = j.at("without");
        if (!w.is_array() || w.empty()) fail(where, "D-167: \"without\" lists weapon abilities");
        for (const Json& n : w) {
            const std::string name = n.is_string() ? n.get<std::string>() : std::string();
            WeaponAbility a = parse_weapon_ability(name);
            if (std::holds_alternative<ability::Unknown>(a)) fail(where, "D-167: '" + n.dump() + "' is not a weapon ability (24)");
            f.without.push_back(std::move(a));
        }
    }
    if (j.contains("critical_wound")) {
        // M161 (D-167, G5): "on a Critical Wound, improve the Armour Penetration characteristic of that attack by 1".
        if (j.at("critical_wound") != true) fail(where, "D-167: \"critical_wound\" is true or omitted");
        f.critical_wound = true;
    }
    // M158 (D-164): the attack's own conditions (C9).
    for (const std::string_view key : {"psychic", "closest", "hidden", "s_greater_than_t"}) {
        if (!j.contains(key)) continue;
        if (j.at(key) != true) fail(where, "D-164: '" + std::string(key) + "' is true or omitted");
        (key == "psychic" ? f.psychic : key == "closest" ? f.closest : key == "hidden" ? f.hidden : f.s_greater_than_t) = true;
    }
    // M174 (D-187, CN1): the attack's S less than (or at most) the target's T.
    for (const std::string_view key : {"s_less_than_t", "s_at_most_t"}) {
        if (!j.contains(key)) continue;
        if (j.at(key) != true) fail(where, "D-187: '" + std::string(key) + "' is true or omitted");
        (key == "s_less_than_t" ? f.s_less_than_t : f.s_at_most_t) = true;
    }
    if (static_cast<int>(f.s_greater_than_t) + static_cast<int>(f.s_less_than_t) + static_cast<int>(f.s_at_most_t) > 1) {
        fail(where, "D-187: an attack's S is compared with the target's T one way");
    }
    if (j.contains("fell_back")) {
        // M150 (D-152): "if the bearer's unit Fell Back this turn" (09.07): the attacking unit's.
        if (j.at("fell_back") != true) fail(where, "D-152: \"fell_back\" is true or omitted");
        f.fell_back = true;
    }
    if (j.contains("ability") && j.at("ability").is_array()) {
        // M174b (D-189, WA2): the weapons with one or more of these abilities of their own ("[Melta]/[Torrent] attacks").
        const Json& list = j.at("ability");
        if (list.size() < 2) fail(where, "D-189: a list of abilities names two or more (one: \"ability\": name)");
        for (const Json& n : list) {
            const std::string name = n.is_string() ? n.get<std::string>() : std::string();
            WeaponAbility a = parse_weapon_ability(name);
            if (std::holds_alternative<ability::Unknown>(a)) fail(where, "D-189: '" + n.dump() + "' is not a weapon ability (24)");
            f.any_ability.push_back(std::move(a));
        }
    } else if (j.contains("ability")) {
        // M149 (D-151): the weapons with this ability of their own (24: "Torrent weapons").
        const std::string name = text(j, "ability", where);
        WeaponAbility a = parse_weapon_ability(name);
        if (std::holds_alternative<ability::Unknown>(a)) fail(where, "D-151: '" + name + "' is not a weapon ability (24)");
        f.ability = std::move(a);
    }
    if (j.contains("attacker")) {
        // M148 (D-150): the attacking model's keywords (Focus of Hatred's "HERETIC ASTARTES model ... (excluding DAMNED
        // models)").
        // M158 (D-164): and its model type, and the attacking unit's state (C1-C8).
        f.attacker = unit_filter(j.at("attacker"), where + " attacker", false, true);
        if (f.attacker->friendly || !f.attacker->selected.empty()) {
            fail(where, "D-150: an attacker filter is the attacking model's keywords");
        }
    }
    if (j.contains("type")) f.type = weapon_kind(j.at("type"), where);
    if (j.contains("against")) {
        if (j.at("against") != true) fail(where, "D-148: \"against\" is true or omitted");
        f.against = true;
    }
    if (j.contains("target")) {
        if (f.against) fail(where, "D-148: an attack against the unit has no \"target\" filter");
        Json target = j.at("target");
        if (target.is_object() && target.contains("within_objective_range")) {
            // M147 (D-149): the target unit within range of one or more objectives (14.02), or of none.
            const Json& w = target.at("within_objective_range");
            if (!w.is_boolean()) fail(where, "D-149: \"within_objective_range\" is true or false");
            f.target_within_objective = w.get<bool>();
            target.erase("within_objective_range");
        }
        if (target.is_object() && target.contains("within_in")) {
            // M175 (D-191, F7): the target within N" of the attacking unit.
            f.target_within_in = integer(target.at("within_in"), "within_in", where);
            if (f.target_within_in < 1) fail(where, "D-151: a range is at least 1\"");
            target.erase("within_in");
        }
        if (target.is_object() && target.contains("visible")) {
            // M178 (D-195, F7): the target visible to the attacking model.
            if (target.at("visible") != true) fail(where, "D-151: \"visible\" is true or omitted");
            f.target_visible = true;
            target.erase("visible");
        }
        if (target.is_object() && target.contains("side")) fail(where, "D-148: an attack's target filter has no side");
        // M179 (D-196, F8): the target is an enemy unit, so its Engagement Range is of friendly units ("an enemy unit
        // within Engagement Range of one or more friendly VEHICLE units"): read as an enemy filter, then sideless.
        if (target.is_object()) target["side"] = "enemy";
        // M209 (D-239, F6): "own": "transport": the selection of the TRANSPORT the attacking unit disembarked from.
        const bool transports = target.is_object() && target.contains("own") && target.at("own") == "transport";
        if (transports) target["own"] = true;
        f.target = owned_filter(target, where + " target", false, true);  // M159 (D-165): "own"
        f.target.own_transport = transports;
        f.target.friendly.reset();
    }
    // M158 (D-164): an attack against the unit may name its attacker's state ("if that enemy unit is Battle-shocked"),
    // and the attack's S against the unit's T.
    if (f.against && (f.closest || f.hidden)) fail(where, "D-164: \"closest\" and \"hidden\" are of the attack's target");
    if (f.against && f.fell_back) fail(where, "D-152: \"fell_back\" is the attacking unit's");
    return f;
}

// M147 (D-149): the rolls a record re-rolls or sets.
constexpr std::array<std::pair<RecordRoll, std::string_view>, 11> kRolls{{
    {RecordRoll::Hit, "hit"},
    {RecordRoll::Wound, "wound"},
    {RecordRoll::Save, "save"},
    {RecordRoll::Damage, "damage"},
    {RecordRoll::Advance, "advance"},
    {RecordRoll::Charge, "charge"},
    {RecordRoll::BattleShock, "battle_shock"},
    {RecordRoll::Leadership, "leadership"},  // M164 (D-170)
    {RecordRoll::Surge, "surge"},            // M168b (D-175)
    {RecordRoll::Attacks, "attacks"},        // M174b (D-189, RR1): a weapon's random A (D-069)
    {RecordRoll::Hazard, "hazard"},          // M174b (D-189, RR1): a hazard roll (06.03)
}};

RecordRoll record_roll(const Json& j, const std::string& where) {
    for (const auto& [r, n] : kRolls) {
        // A string compared as a string: MSVC finds json == string_view ambiguous (C2666).
        if (j.is_string() && j.get_ref<const std::string&>() == n) return r;
    }
    fail(where, "D-149: a roll is \"hit\", \"wound\", \"save\", \"damage\", \"advance\", \"charge\" or "
                "\"battle_shock\" (M164: or \"leadership\"; M168b: \"surge\"; M174b: \"attacks\", \"hazard\"), not " +
                    j.dump());
}

bool is_attack_roll(RecordRoll r) { return r == RecordRoll::Hit || r == RecordRoll::Wound || r == RecordRoll::Damage; }

// A roll whose every die is a roll of its own (one per attack, or the advance roll's one D6): its 1s, or any of its
// dice, can be re-rolled one by one (01.05.02).
bool separate_dice(RecordRoll r) {
    return r == RecordRoll::Hit || r == RecordRoll::Wound || r == RecordRoll::Save || r == RecordRoll::Advance;
}

// M174b (D-189, RR1): a roll of several rolls whose any can be picked (each weapon's random A, D-069, its dice added
// together; each hazard roll, 06.03).
bool picked_rolls(RecordRoll r) { return r == RecordRoll::Attacks || r == RecordRoll::Hazard; }

RecordAttackFilter roll_attacks(const Json& b, RecordRoll roll, const std::string& at) {
    if (!b.contains("attacks")) return {};
    if (!is_attack_roll(roll)) fail(at, "D-149: \"attacks\" goes with a hit, wound or damage roll");
    RecordAttackFilter f = attack_filter(b.at("attacks"), at + " attacks");
    if (f.against) fail(at, "D-149 (own decision): a re-roll or roll change is of the effect's own attacks' rolls");
    return f;
}

RecordReroll reroll_block(const Json& b, const std::string& at) {
    only_keys(b, {"roll", "dice", "attacks", "decision", "charge_target"}, at);
    RecordReroll r;
    if (b.contains("decision")) {
        // M148 (D-150): the re-roll's own decision, on a triggered effect whose trigger is mandatory ("you can").
        if (b.at("decision") != "optional") fail(at, "D-150: a re-roll's \"decision\" is \"optional\"");
        r.optional = true;
    }
    if (!b.contains("roll")) fail(at, "D-148: missing 'roll'");
    r.roll = record_roll(b.at("roll"), at);
    const std::string dice = text(b, "dice", at);
    if (dice == "ones") {
        r.dice = RecordDice::Ones;
        if (!separate_dice(r.roll)) {
            fail(at, "D-149: \"ones\" re-rolls the 1s of a hit, wound, save or advance roll (a roll of dice added "
                     "together is re-rolled whole, 01.05.02)");
        }
    } else if (dice == "ones_and_twos") {
        // M174b (D-189, RR1): "re-roll wound rolls of 1 and 2" (Eye of the Pack): the roller's pick of those dice.
        r.dice = RecordDice::OnesAndTwos;
        if (r.roll != RecordRoll::Hit && r.roll != RecordRoll::Wound && r.roll != RecordRoll::Save) {
            fail(at, "D-189: \"ones_and_twos\" re-rolls the 1s and 2s of a hit, wound or save roll");
        }
    } else if (dice == "any") {
        r.dice = RecordDice::Any;
        if (r.roll != RecordRoll::Hit && r.roll != RecordRoll::Wound && r.roll != RecordRoll::Save &&
            !picked_rolls(r.roll)) {
            fail(at, "D-149: \"any\" re-rolls any of a hit, wound or save roll's dice (M174b: or of the rolls for a "
                     "weapon's A, or hazard rolls)");
        }
    } else if (dice == "one") {
        r.dice = RecordDice::One;
    } else {
        fail(at, "D-149: dice are \"ones\", \"any\" or \"one\", not '" + dice + "'");
    }
    if (r.roll == RecordRoll::Leadership && (r.dice != RecordDice::One || b.contains("attacks"))) {
        fail(at, "D-170: a Leadership test is re-rolled whole (\"dice\": \"one\")");
    }
    r.attacks = roll_attacks(b, r.roll, at);
    if (b.contains("charge_target")) {
        // M168 (D-174): Raider's Due.
        if (r.roll != RecordRoll::Charge) fail(at, "D-174: \"charge_target\" goes with a Charge roll's re-roll");
        r.charge_target = unit_filter(b.at("charge_target"), at + " charge_target");
        if (r.charge_target->friendly) fail(at, "D-174: a charge target is an enemy unit (no side)");
    }
    return r;
}

RecordSetRoll set_block(const Json& b, const std::string& at) {
    only_keys(b, {"roll", "set", "attacks"}, at);
    RecordSetRoll r;
    if (!b.contains("roll")) fail(at, "D-148: missing 'roll'");
    r.roll = record_roll(b.at("roll"), at);
    if (!separate_dice(r.roll)) fail(at, "D-149 (own decision): a die of a hit, wound, save or advance roll is set");
    r.value = integer(b.at("set"), "set", at);
    if (r.value < 1 || r.value > 6) fail(at, "D-149 (own decision): a die is set to 1-6 (01.05.08)");
    r.attacks = roll_attacks(b, r.roll, at);
    return r;
}

bool is_roll_rule(const RecordBlock& b) {
    return std::holds_alternative<RecordReroll>(b) || std::holds_alternative<RecordSetRoll>(b);
}

// A value's name: the model's characteristics, an attack's, a roll's. W and the other rolls wait (D-148); M148 (D-150)
// reads A (Chance for Glory).
struct ValueName {
    ModifiedValue value;
    std::optional<WeaponKind> skill;
};
ValueName value_name(const std::string& n, const std::string& where) {
    static const std::array<std::pair<std::string_view, ModifiedValue>, 22> kNames{{
        {"M", ModifiedValue::Move},
        {"T", ModifiedValue::Toughness},
        {"Sv", ModifiedValue::Save},
        {"InSv", ModifiedValue::InvulnSave},
        {"Ld", ModifiedValue::Leadership},
        {"OC", ModifiedValue::ObjectiveControl},
        {"BS", ModifiedValue::Skill},
        {"WS", ModifiedValue::Skill},
        {"S", ModifiedValue::Strength},
        {"AP", ModifiedValue::ArmourPenetration},
        {"D", ModifiedValue::Damage},
        {"hit", ModifiedValue::HitRoll},
        {"wound", ModifiedValue::WoundRoll},
        {"W", ModifiedValue::Wounds},
        {"A", ModifiedValue::Attacks},
        {"charge", ModifiedValue::ChargeRoll},  // M150 (D-152): with its "charge_target" (M160, D-166: or none)
        {"advance", ModifiedValue::AdvanceRoll},  // M160 (D-166, M1): 09.06's Advance roll
        // M158 (D-164): a test's result: Battle-shock tests ("battle_shock_test"), or Battle-shock and Leadership tests
        // ("tests"; RecordModify::leadership_tests).
        {"battle_shock_test", ModifiedValue::BattleShockRoll},
        {"tests", ModifiedValue::BattleShockRoll},
        {"detection", ModifiedValue::DetectionRange},  // M162 (D-168, G5): 13.09's detection range, in inches
        {"R", ModifiedValue::Range},                   // M174b (D-189, WA3): a ranged weapon's Range, in inches
        {"hazard", ModifiedValue::HazardRoll},         // M174b (D-189, RR1): a hazard roll's result (06.03)
    }};
    for (const auto& [k, v] : kNames) {
        if (k != n) continue;
        ValueName out{v, std::nullopt};
        if (n == "BS") out.skill = WeaponKind::Ranged;
        if (n == "WS") out.skill = WeaponKind::Melee;
        return out;
    }
    fail(where, "D-148: '" + n + "' is not a value a record modifies yet (M T Sv InSv Ld OC A BS WS S AP D hit wound "
                "charge advance battle_shock_test tests detection R hazard)");
}

bool is_model_characteristic(ModifiedValue v) {
    return v == ModifiedValue::Move || v == ModifiedValue::Toughness || v == ModifiedValue::Save ||
           v == ModifiedValue::InvulnSave || v == ModifiedValue::Leadership || v == ModifiedValue::ObjectiveControl ||
           v == ModifiedValue::DetectionRange;  // M162 (D-168)
}

// The attack filter's type and the value's own (BS: ranged, WS: melee) must agree.
void check_skill_type(const std::optional<WeaponKind>& skill, RecordAttackFilter& attacks, const std::string& where) {
    if (!skill) return;
    if (attacks.type && *attacks.type != *skill) fail(where, "D-148: BS is ranged attacks', WS melee attacks'");
    attacks.type = skill;
}

RecordModify modify_block(const Json& j, const std::string& where) {
    only_keys(j, {"value", "rule", "set", "add", "subtract", "multiply", "divide", "improve", "worsen", "bound",
                  "not_cumulative", "attacks", "charge_target", "per", "max", "against"},
              where);
    RecordModify m;
    const std::string name = text(j, "value", where);
    if (j.contains("rule")) {
        m.value = ModifiedValue::AuraRange;  // another rule's value: its aura's range (Synaptic Linchpin)
        m.rule = text(j, "rule", where);
        if (name != "range_in") fail(where, "D-148: a rule's value a record modifies is its aura's \"range_in\"");
    } else {
        const ValueName v = value_name(name, where);
        m.value = v.value;
        m.skill = v.skill;
        m.leadership_tests = name == "tests";  // M158 (D-164)
    }
    int ops = 0;
    for (const std::string_view op : {"set", "add", "subtract", "multiply", "divide", "improve", "worsen"}) {
        if (!j.contains(op)) continue;
        ++ops;
        const int n = integer(j.at(op), op, where);
        const ModifierSource none{};
        if (op == "improve") {
            m.modifier = improve(m.value, n, none);
        } else if (op == "worsen") {
            m.modifier = worsen(m.value, n, none);
        } else {
            m.modifier.op = op == "set"        ? ModifierOp::Set
                            : op == "add"      ? ModifierOp::Add
                            : op == "subtract" ? ModifierOp::Subtract
                            : op == "multiply" ? ModifierOp::Multiply
                                               : ModifierOp::Divide;
            m.modifier.amount = DiceExpr::fixed(n);
        }
        if ((op == "improve" || op == "worsen" || op == "add" || op == "subtract") && n < 1) {
            fail(where, "D-148: an amount to " + std::string(op) + " is at least 1");
        }
    }
    if (ops != 1) fail(where, "D-148: a modify has exactly one of set, add, subtract, multiply, divide, improve, worsen");
    if (j.contains("bound")) {
        // D-148 (own decision): a random characteristic's modifiers have no bound of their own (apply_dice_modifiers;
        // 02.02.01's limit of 1 applies). M181 (D-198, F4): a bound on D is an addition's maximum ("to a maximum Damage
        // characteristic of 6": Tox-cycler), of a fixed D or a random one that can't pass it (apply_dice_modifiers).
        if (m.value == ModifiedValue::Attacks ||
            (m.value == ModifiedValue::Damage && m.modifier.op != ModifierOp::Add)) {
            fail(where, "D-148 (own decision): a bound on D is an addition's maximum (M181, D-198), and one on A waits "
                        "(D-150)");
        }
        m.modifier.bound = integer(j.at("bound"), "bound", where);
    }
    if (j.contains("not_cumulative") && j.at("not_cumulative") == "negative") {
        // M163 (D-169): Siegecraft's "not cumulative with any other negative modifiers to that Charge roll".
        if (!j.contains("against") || !j.contains("subtract")) {
            fail(where, "D-169 (own decision): \"not_cumulative\": \"negative\" is a subtraction from an enemy's Charge "
                        "roll (\"against\")");
        }
        m.alone_negative = true;
    } else if (j.contains("not_cumulative")) {
        const int g = integer(j.at("not_cumulative"), "not_cumulative", where);
        if (g < 1 || g > 255) fail(where, "D-148: a not_cumulative group is 1-255");
        m.modifier.not_cumulative = static_cast<std::uint8_t>(g);
    }
    if (m.value == ModifiedValue::Wounds) {
        // M161 (D-167, G5, own decision): W is the wounds a model starts with: a number added to it when the game is
        // built (an unconditional effect's, check_m161_blocks); any other change to W waits for a rule that needs it.
        if (m.modifier.op != ModifierOp::Add || !m.modifier.amount.is_fixed() || j.contains("attacks") ||
            j.contains("bound") || j.contains("not_cumulative")) {
            fail(where, "D-167 (own decision): W is added to (a number), with no attacks, bound or not_cumulative");
        }
    }
    if (m.value == ModifiedValue::DetectionRange &&
        ((m.modifier.op != ModifierOp::Add && m.modifier.op != ModifierOp::Subtract) || j.contains("attacks") ||
         j.contains("bound") || j.contains("not_cumulative"))) {
        // M162 (D-168, G5): "That enemy unit has +6\" detection range": inches added or subtracted (02.02.01's bounds,
        // 9"-30", are the pipeline's).
        fail(where, "D-168: a detection range's modifier adds or subtracts inches, with no attacks or bound");
    }
    if (m.value == ModifiedValue::BattleShockRoll) {
        // M158 (D-164, own decision): a test's modifier adds or subtracts a number (02.02.01), for the effect's unit.
        if ((m.modifier.op != ModifierOp::Add && m.modifier.op != ModifierOp::Subtract) || j.contains("attacks") ||
            j.contains("bound")) {
            fail(where, "D-164: a test's modifier adds or subtracts a number, with no attacks or bound");
        }
    }
    if (j.contains("attacks")) {
        const bool save = m.value == ModifiedValue::Save || m.value == ModifiedValue::InvulnSave;
        if ((is_model_characteristic(m.value) && !save) || m.value == ModifiedValue::AuraRange) {
            fail(where, "D-148: a model's characteristic or a rule's value has no \"attacks\"");
        }
        m.attacks = attack_filter(j.at("attacks"), where + " attacks");
        // M161 (D-167, G3): a save "against ranged attacks" (or melee): Sv and InSv by the attack's type only, read when
        // the batch's allocation groups are created (05.03); nothing else of the attack is known to a model's Sv.
        // M174 (D-187, SV1): or Psychic Attacks (22.03: its weapon's [PSYCHIC]) and the attacking model's keywords ("4+
        // invulnerable save against Psychic Attacks and attacks made by DAEMON models"), read at those groups too.
        RecordAttackFilter only_type;
        only_type.type = m.attacks.type;
        only_type.psychic = m.attacks.psychic;
        only_type.attacker = m.attacks.attacker;
        only_type.damage_at_most = m.attacks.damage_at_most;  // M203 (D-233, AT3): "an attack with a Damage
        only_type.damage_equal = m.attacks.damage_equal;      // characteristic of 1" (SaveAgainst::damage)
        const bool damage = m.attacks.damage_at_most != 0 || m.attacks.damage_equal != 0;
        const bool attacker_keywords = !m.attacks.attacker || (!m.attacks.attacker->reads_state() &&
                                                                m.attacks.attacker->types.empty() &&
                                                                !m.attacks.attacker->bodyguard &&
                                                                m.attacks.attacker->armed_with.empty());
        if (save && ((!m.attacks.type && !m.attacks.psychic && !m.attacks.attacker && !damage) || m.attacks != only_type ||
                     !attacker_keywords)) {
            fail(where, "D-167: a save's \"attacks\" names only the type (ranged or melee; D-187: \"psychic\" and an "
                        "\"attacker\" of keywords)");
        }
    }
    check_skill_type(m.skill, m.attacks, where);
    if (m.value == ModifiedValue::ChargeRoll || m.value == ModifiedValue::AdvanceRoll) {
        // M150 (D-152, own decision): a charge roll's modifier is read where charge targets are selected (11.04), and
        // adds or subtracts. M160 (D-166, M1): without a "charge_target" it is of every Charge roll made for the unit,
        // and the Advance roll's ("advance", 09.06) is read where the roll is added to M.
        const std::string roll = m.value == ModifiedValue::ChargeRoll ? "a charge roll's" : "an Advance roll's";
        if (j.contains("attacks") || j.contains("bound")) fail(where, "D-152: " + roll + " modifier has no attacks or bound");
        if ((m.modifier.op != ModifierOp::Add && m.modifier.op != ModifierOp::Subtract) || !m.modifier.amount.is_fixed()) {
            fail(where, "D-152: " + roll + " modifier adds or subtracts a number (02.02.01)");
        }
        if (j.contains("charge_target")) {
            if (m.value != ModifiedValue::ChargeRoll) fail(where, "D-152: \"charge_target\" goes with the value \"charge\"");
            m.charge_target = unit_filter(j.at("charge_target"), where + " charge_target");
            if (m.charge_target->friendly) fail(where, "D-152: a charge target is an enemy unit (no side)");
        }
        // M163 (D-169): "per" (with "max"), and "against".
        if (j.contains("per") || j.contains("max") || j.contains("against")) {
            // (M174, D-187: A's "per" below.)
            if (m.value != ModifiedValue::ChargeRoll || j.contains("charge_target")) {
                fail(where, "D-169: \"per\" and \"against\" go with the value \"charge\" (no \"charge_target\")");
            }
        }
        if (j.contains("max") && !j.contains("per")) fail(where, "D-169: \"max\" goes with \"per\"");
        if (j.contains("per")) {
            m.per.push_back(unit_filter(j.at("per"), where + " per"));
            if (m.per.front().friendly) fail(where, "D-169 (own decision): \"per\" counts friendly units (no side)");
            if (j.contains("max")) m.per_max = positive(j, "max", where);
        }
        if (j.contains("against")) {
            if (j.at("against") != true) fail(where, "D-169: \"against\" is true or omitted");
            if (j.contains("per")) fail(where, "D-169 (own decision): \"against\" has no \"per\"");
            m.charge_against = true;
        }
    } else if (m.value == ModifiedValue::ObjectiveControl && j.contains("per")) {
        // M204 (D-234, FD1): "+1 to its OC for every 3 models embarked within it" (Rapid Strike Vehicle).
        const Json& per = j.at("per");
        if (!per.is_object() || per.size() != 1 || !per.contains("embarked_models") || !j.contains("add")) {
            fail(where, "D-234: OC's \"per\" is {\"embarked_models\": N}, adding N per that many models embarked");
        }
        m.per_embarked = positive(per, "embarked_models", where);
        if (j.contains("max") || j.contains("charge_target") || j.contains("against")) {
            fail(where, "D-234: OC's \"per\" has no \"max\", \"charge_target\" or \"against\"");
        }
    } else if (m.value == ModifiedValue::Attacks && (j.contains("per") || j.contains("max"))) {
        // M174 (D-187, CN3): "+1 A for each enemy unit within 6\" of this model (to a maximum of +3 A)": N for each unit
        // of the filter (its side) within its distance of the attacking model, at most `per_max` in all.
        if (!j.contains("per") || !j.contains("add")) fail(where, "D-187: A's \"per\" adds N per unit (with \"max\")");
        m.per.push_back(unit_filter(j.at("per"), where + " per", true));
        const RecordUnitFilter& per = m.per.front();
        if (!per.friendly || per.within_in == 0 || per.visible || !per.selected.empty() || per.wholly_within_in != 0 ||
            per.disembarked_from) {  // D-233 (Codex on PR 204): "within_in" alone
            fail(where, "D-187: A's \"per\" counts units of a side within N\" of the attacking model");
        }
        if (j.contains("max")) m.per_max = positive(j, "max", where);
        if (j.contains("charge_target") || j.contains("against")) fail(where, "D-152: \"charge_target\" and \"against\" "
                                                                             "go with the value \"charge\"");
    } else if (j.contains("charge_target") || j.contains("per") || j.contains("max") || j.contains("against")) {
        fail(where, "D-152: \"charge_target\" goes with the value \"charge\" (M163, D-169: \"per\", \"max\" and "
                    "\"against\" too)");
    }
    if (m.value == ModifiedValue::Attacks) {
        // M148 (D-150, own decision): the A is a weapon's characteristic, read before its targets are selected (04.02):
        // its modifiers are of the weapons of a type, never of the attacks at a target, and add (02.02.03's limit of 1
        // binds only a smaller A, which waits for a rule that needs it).
        // M168 (D-174): or subtract (Paroxysm's "subtract 1 from the Attacks characteristic of weapons"; app 02.02.01's
        // A of at least 1, a random A's once rolled).
        const bool adds = m.modifier.op == ModifierOp::Add || m.modifier.op == ModifierOp::Set ||
                          m.modifier.op == ModifierOp::Subtract;
        if (!adds || m.attacks.against || m.attacks.target != RecordUnitFilter{} || m.attacks.attacker ||
            m.attacks.target_within_objective || m.attacks.target_within_in != 0 || m.attacks.target_visible) {
            fail(where, "D-150 (own decision): A is added to (or set) for a type of weapon (\"attacks\": {\"type\": ...})");
        }
        // M158 (D-164): the conditions about a target or the S against its T are not known before targets are selected.
        if (m.attacks.closest || m.attacks.hidden || m.attacks.s_greater_than_t || m.attacks.s_less_than_t ||
            m.attacks.s_at_most_t) {
            fail(where, "D-164 (own decision): A is read before targets are selected (04.02): no \"closest\", "
                        "\"hidden\" or \"s_greater_than_t\"");
        }
    }
    // M174b (D-189, WA2): a weapon ability's filter (the weapon's own) on any attack value: A (D-151), and S, AP, D, BS/WS,
    // hit and wound ("[MELTA]/[TORRENT] attacks ... have +2 S"); not on a model's characteristic or a roll's other value.
    const bool attack_value = m.value == ModifiedValue::Attacks || m.value == ModifiedValue::Strength ||
                              m.value == ModifiedValue::ArmourPenetration || m.value == ModifiedValue::Damage ||
                              m.value == ModifiedValue::Skill || m.value == ModifiedValue::HitRoll ||
                              m.value == ModifiedValue::WoundRoll || m.value == ModifiedValue::Range ||
                              m.value == ModifiedValue::HazardRoll;
    if ((m.attacks.ability || !m.attacks.any_ability.empty()) && !attack_value) {
        fail(where, "D-189: a weapon ability's filter goes with an attack's value (A, BS, WS, S, AP, D, hit, wound, R, "
                    "hazard)");
    }
    if (m.value == ModifiedValue::Range || m.value == ModifiedValue::HazardRoll) {
        // M174b (D-189, WA3, RR1, own decision): a ranged weapon's R (in inches) and a hazard roll's result are read before
        // a target is known (04.02's range; 06.03 after the attacks) and add or subtract a number, for the weapons of a
        // filter without a target ("+6\" R"; "+1 to hazard rolls made for its Plasma Incinerator and Plasma Pistol
        // weapons").
        const std::string what = m.value == ModifiedValue::Range ? "R" : "a hazard roll";
        if ((m.modifier.op != ModifierOp::Add && m.modifier.op != ModifierOp::Subtract) || !m.modifier.amount.is_fixed() ||
            j.contains("bound") || j.contains("not_cumulative")) {
            fail(where, "D-189: " + what + "'s modifier adds or subtracts a number, with no bound");
        }
        const RecordAttackFilter& a = m.attacks;
        if (a.against || a.target != RecordUnitFilter{} || a.target_within_objective || a.target_within_in != 0 || a.target_visible ||
            a.closest || a.hidden || a.s_greater_than_t || a.s_less_than_t || a.s_at_most_t || a.critical_wound ||
            (m.value == ModifiedValue::Range && a.type == WeaponKind::Melee)) {
            fail(where, "D-189: " + what + "'s modifier is of the weapons of a filter without a target (a ranged "
                        "weapon's R)");
        }
        if (m.value == ModifiedValue::HazardRoll && a.weapons.empty() && !a.ability && a.any_ability.empty()) {
            fail(where, "D-189: a hazard roll's modifier is of the hazard rolls made for the weapons of a filter (24.15: "
                        "\"weapons\" or \"ability\")");
        }
        if (m.value == ModifiedValue::Range) m.attacks.type = WeaponKind::Ranged;
    }
    return m;
}

// The weapon abilities a record grants in M146: those read through the weapon abilities query or kept for the attack
// (D-148, own decision); the others ([RAPID FIRE], [BLAST], ... read from the profile when the dice are gathered) wait.
bool grantable(const WeaponAbility& a) {
    return std::holds_alternative<ability::Assault>(a) || std::holds_alternative<ability::Heavy>(a) ||
           std::holds_alternative<ability::Lance>(a) || std::holds_alternative<ability::IgnoresCover>(a) ||
           std::holds_alternative<ability::Psychic>(a) ||
           std::holds_alternative<ability::LethalHits>(a) || std::holds_alternative<ability::SustainedHits>(a) ||
           std::holds_alternative<ability::DevastatingWounds>(a) || std::holds_alternative<ability::TwinLinked>(a) ||
           // M161 (D-167, G2): [PRECISION] (05.03, kept for the attack), [HAZARDOUS] (24.15, counted at Select Weapons
           // through the query), [ANTI-X Y+] (24.03, the attack's critical wound), [INDIRECT FIRE] (10.07, 24.19, through
           // the query) and [PISTOL] (24.27: [CLOSE-QUARTERS], 24.07, through the query).
           std::holds_alternative<ability::Precision>(a) || std::holds_alternative<ability::Hazardous>(a) ||
           std::holds_alternative<ability::Anti>(a) || std::holds_alternative<ability::IndirectFire>(a) ||
           std::holds_alternative<ability::CloseQuarters>(a) ||
           // M174b (D-189, WA1): [BLAST X] (24.05) and [CLEAVE X] (24.06), read where the attack dice are gathered (a
           // granted one on a weapon without its own; "heavy bolters that targeted that selected unit have [BLAST 1]",
           // "melee attacks have [Cleave 1]").
           std::holds_alternative<ability::Blast>(a) || std::holds_alternative<ability::Cleave>(a);
}

RecordGrant grant_block(const Json& j, const std::string& where) {
    only_keys(j, {"weapon_ability", "weapons", "core_ability", "keyword", "attacks"}, where);
    RecordGrant g;
    const int kinds = static_cast<int>(j.contains("weapon_ability")) + static_cast<int>(j.contains("core_ability")) +
                      static_cast<int>(j.contains("keyword"));
    if (kinds != 1) fail(where, "D-148: a grant has exactly one of weapon_ability, core_ability, keyword");
    if (j.contains("weapon_ability")) {
        const std::string name = text(j, "weapon_ability", where);
        WeaponAbility a = parse_weapon_ability(name);
        if (std::holds_alternative<ability::Unknown>(a)) fail(where, "D-148: '" + name + "' is not a weapon ability (24)");
        if (!grantable(a)) fail(where, "D-148 (own decision): granting [" + name + "] waits for a rule that needs it");
        g.weapon_ability = std::move(a);
        if (j.contains("weapons")) {
            only_keys(j.at("weapons"), {"type"}, where + " weapons");
            g.weapons = weapon_kind(j.at("weapons").at("type"), where);
        }
        if (j.contains("attacks")) {
            // M151 (D-153): the attacks it is granted to (the attacking model's and the target's keywords).
            g.attacks = attack_filter(j.at("attacks"), where + " attacks");
            // M161 (D-167): and the target within range of an objective (Brigand, Scour and Seize), read with the target.
            // M174b (D-189, WA1): and by the weapons' own abilities ("Your unit's Torrent weapons ... Have
            // [Close-Quarters]": Forged in Fire).
            if (g.attacks.against || g.attacks.fell_back) {
                fail(where, "D-153 (own decision): a grant's attacks are filtered by type, attacker and target keywords "
                            "(M161: weapons by name or without an ability, the target's objective range; M174b: weapons "
                            "by ability)");
            }
            // M161 (D-167, G2): an ability read before a target is selected ([INDIRECT FIRE], [PISTOL] in the shooting
            // type and its eligibility, [HAZARDOUS] at Select Weapons) is granted to weapons, not to attacks at a target.
            // (Own decision, M146's too: [ASSAULT] and [HEAVY] are read when the unit is selected to shoot.)
            const bool before_target = std::holds_alternative<ability::IndirectFire>(*g.weapon_ability) ||
                                       std::holds_alternative<ability::CloseQuarters>(*g.weapon_ability) ||
                                       std::holds_alternative<ability::Hazardous>(*g.weapon_ability) ||
                                       std::holds_alternative<ability::Assault>(*g.weapon_ability) ||
                                       std::holds_alternative<ability::Heavy>(*g.weapon_ability);
            if (before_target && (g.attacks.target != RecordUnitFilter{} || g.attacks.closest || g.attacks.hidden ||
                                  g.attacks.s_greater_than_t || g.attacks.s_less_than_t || g.attacks.s_at_most_t ||
                                  g.attacks.target_within_objective || g.attacks.target_within_in != 0 || g.attacks.target_visible)) {
                fail(where, "D-167 (own decision): [" + name + "] is read before targets are selected (no target filter)");
            }
        }
    } else if (j.contains("weapons") || j.contains("attacks")) {
        fail(where, "D-148: \"weapons\" and \"attacks\" go with a weapon_ability");
    }
    if (j.contains("core_ability")) {
        AbilityText a = make_ability_text(text(j, "core_ability", where), "");
        // M150 (D-152): and Fights First (24.13: "while every model in a unit has this ability", 12.04).
        // M161 (D-167, G1): and Lone Operative (24.24), Infiltrators (24.20), Scouts X" (24.31) and Deep Strike (24.09).
        const bool ok = a.ability && (std::holds_alternative<unit_ability::FeelNoPain>(*a.ability) ||
                                      std::holds_alternative<unit_ability::Stealth>(*a.ability) ||
                                      std::holds_alternative<unit_ability::FightsFirst>(*a.ability) ||
                                      std::holds_alternative<unit_ability::LoneOperative>(*a.ability) ||
                                      std::holds_alternative<unit_ability::Infiltrators>(*a.ability) ||
                                      std::holds_alternative<unit_ability::Scouts>(*a.ability) ||
                                      std::holds_alternative<unit_ability::DeepStrike>(*a.ability));
        if (!ok) {
            fail(where, "D-148 (own decision): granting '" + a.name + "' waits (Feel No Pain X+, Stealth, Fights First; "
                        "M161: Lone Operative, Infiltrators, Scouts X\", Deep Strike)");
        }
        g.core_ability = std::move(a);
    }
    if (j.contains("keyword")) g.keyword = text(j, "keyword", where);
    return g;
}

// M150 (D-152): D-147 block 8 as a consolidation's (Overrun).
// M181 (D-198, F1): a pile-in's or consolidation's random distance ("D3+3"): dice, at least 4" at the least (it is used
// instead of 3").
DiceExpr random_fight_move(const Json& v, const std::string& at) {
    const DiceExpr d = parse_dice_expr(v.get<std::string>());
    if (d.is_fixed() || d.min_value() <= 3) {
        fail(at, "D-198: a random distance \"set\" is dice of at least 4\" (12.03's and 12.08's are 3\"), not " + v.dump());
    }
    return d;
}

RecordConsolidation consolidation_block(const Json& b, const std::string& at) {
    only_keys(b, {"add", "end_engaged", "or_normal_move", "set", "objective_mode"}, at);
    RecordConsolidation c;
    if (b.contains("objective_mode")) {
        // M174b (D-189, MV4): "you can select the objective consolidation mode ... regardless of that consolidation
        // move's Before Moving restrictions" (Establish Supremacy): a block of its own.
        if (b != Json{{"objective_mode", true}}) {
            fail(at, "D-189: \"objective_mode\" is true, in a consolidation block of its own");
        }
        c.objective_mode = true;
        return c;
    }
    if (b.contains("add")) {
        c.add = integer(b.at("add"), "add", at);
        if (c.add < 1) fail(at, "D-152: an extra distance is at least 1\"");
    }
    if (b.contains("set") && b.at("set").is_string()) {
        // M181 (D-198, F1): "can move up to D3+3\"": a random distance, rolled as the move starts.
        c.set_dice = random_fight_move(b.at("set"), at);
        if (b.size() != 1) fail(at, "D-198 (own decision): a random distance \"set\" is a block of its own");
        return c;
    }
    if (b.contains("set")) {
        // M160 (D-166, M5): "it can move up to 6\" instead of up to 3\"".
        c.set = integer(b.at("set"), "set", at);
        if (c.set <= 3) fail(at, "D-166: a consolidation's distance \"set\" is more than 3\" (12.08's)");
        if (b.contains("end_engaged") || b.contains("or_normal_move")) {
            fail(at, "D-166 (own decision): a distance \"set\" is a block of its own (no \"end_engaged\" or "
                     "\"or_normal_move\")");
        }
    }
    if (b.contains("end_engaged")) {
        if (b.at("end_engaged") != true) fail(at, "D-152: \"end_engaged\" is true or omitted");
        if (c.add == 0) fail(at, "D-152: \"end_engaged\" is the extra distance's condition");
        c.end_engaged = true;
    }
    if (b.contains("or_normal_move")) {
        const Json& n = b.at("or_normal_move");
        only_keys(n, {"up_to", "in_aura"}, at + " or_normal_move");
        if (!n.contains("up_to")) fail(at, "D-152: a Normal move instead has its \"up_to\"");
        c.normal_move_in = integer(n.at("up_to"), "up_to", at);
        if (c.normal_move_in < 1) fail(at, "D-152: a move is of 1\" or more");
        if (n.contains("in_aura")) c.normal_move_in_aura = text(n, "in_aura", at);
    }
    if (c.add == 0 && c.normal_move_in == 0 && c.set == 0) {
        fail(at, "D-152: a consolidation block adds distance or a Normal move (M160: or sets the distance)");
    }
    return c;
}

// M150 (D-152): D-147 block 8 as eligibility (Eager for Vengeance; Black Crusade's first part).
RecordEligible eligible_block(const Json& b, const std::string& at) {
    only_keys(b, {"shoot", "charge", "action", "disembarking"}, at);
    RecordEligible e;
    const auto moves = [&](std::string_view key, bool& advance, bool& fall_back, bool* rapid, bool* action = nullptr) {
        if (!b.contains(key)) return;
        const Json& l = b.at(key);
        if (!l.is_array() || l.empty()) fail(at, "D-152: '" + std::string(key) + "' lists \"advanced\" or \"fell_back\"");
        for (const Json& m : l) {
            if (m == "advanced") {
                advance = true;
            } else if (m == "fell_back") {
                fall_back = true;
            } else if (m == "rapid_disembark" && rapid != nullptr) {
                *rapid = true;  // M163 (D-169): Raid Leader
            } else if (m == "action" && action != nullptr) {
                *action = true;  // M174b (D-189, AC1): Tactical Mainstay
            } else {
                fail(at, "D-152: a move is \"advanced\" or \"fell_back\" (M163: a charge's \"rapid_disembark\"), not " +
                             m.dump());
            }
        }
    };
    moves("shoot", e.shoot_after_advance, e.shoot_after_fall_back, nullptr, &e.shoot_after_action);
    moves("charge", e.charge_after_advance, e.charge_after_fall_back, &e.charge_after_rapid_disembark);
    if (b.contains("action")) {
        // M174b (D-189, AC1): 16.01's eligibility to start an action: an Advance or Fall Back move made this turn, being
        // engaged or battle-shocked does not prevent it.
        const Json& l = b.at("action");
        if (!l.is_array() || l.empty()) fail(at, "D-189: \"action\" lists \"advanced\", \"fell_back\", \"engaged\" or \"battle_shocked\"");
        for (const Json& m : l) {
            if (m == "advanced") {
                e.action_after_advance = true;
            } else if (m == "fell_back") {
                e.action_after_fall_back = true;
            } else if (m == "engaged") {
                e.action_engaged = true;
            } else if (m == "battle_shocked") {
                e.action_battle_shocked = true;
            } else {
                fail(at, "D-189: an action's condition is \"advanced\", \"fell_back\", \"engaged\" or "
                         "\"battle_shocked\", not " + m.dump());
            }
        }
    }
    if (b.contains("disembarking")) {  // M178 (D-195, F1): Aerial Assault
        if (!e.charge_after_rapid_disembark) {
            fail(at, "D-195: \"disembarking\" goes with a charge's \"rapid_disembark\"");
        }
        e.disembarking = unit_filter(b.at("disembarking"), at + " disembarking");
    }
    if (e == RecordEligible{}) fail(at, "D-152: an eligibility block names \"shoot\" or \"charge\" (M174b: \"action\")");
    return e;
}

// ---- M160 (D-166): reserves, set-up and moves ----

// R2: a set-up permission (20.03, 20.04, 24.09).
RecordSetUpPermission set_up_block(const Json& b, const std::string& at) {
    only_keys(b, {"deep_strike", "from_round", "round_plus", "more_than_in", "your_movement_phase", "marker",
                  "repositioned", "must", "edge_in"},
              at);
    RecordSetUpPermission x;
    if (b.contains("marker")) {
        // M168b (D-175): wholly within X" of one of its side's markers and more than Y" from every enemy unit, in the
        // Reinforcements step of its player's Movement phase (Surprise Assault's Tunnel Markers).
        const Json& m = b.at("marker");
        const std::string mat = at + " marker";
        only_keys(m, {"name", "wholly_within_in", "more_than_in"}, mat);
        x.marker = text(m, "name", mat);
        if (x.marker.empty()) fail(mat, "D-175: a marker set-up names its markers");
        x.marker_in = positive(m, "wholly_within_in", mat);
        x.marker_more_than_in = positive(m, "more_than_in", mat);
        if (b.size() != 1) fail(at, "D-175: a marker set-up has no other part");
        return x;
    }
    if (b.contains("your_movement_phase")) {
        // M166 (D-172): "In your Movement phase".
        if (b.at("your_movement_phase") != true) fail(at, "D-172: \"your_movement_phase\" is true or omitted");
        x.your_movement_phase = true;
    }
    if (b.contains("deep_strike")) {
        if (b.at("deep_strike") != true) fail(at, "D-166: \"deep_strike\" is true or omitted");
        x.deep_strike = true;
    }
    if (b.contains("from_round")) {
        x.from_round = integer(b.at("from_round"), "from_round", at);
        if (x.from_round != 1) fail(at, "D-166: \"from_round\" is 1 (20.03's second battle round made the first)");
    }
    if (b.contains("round_plus")) {
        x.round_plus = integer(b.at("round_plus"), "round_plus", at);
        if (x.round_plus != 1) fail(at, "D-166: \"round_plus\" is 1 (\"one higher than it actually is\")");
    }
    if (b.contains("edge_in")) {
        // M204 (D-234, RS1): an ingress move wholly within N" of a battlefield edge (IMPOSING ARRIVAL's 8"), and, with
        // "more_than_in", more than that from every enemy unit instead of 20.04's 8".
        x.edge_in = positive(b, "edge_in", at);
        if (x.edge_in <= 6 || x.deep_strike) fail(at, "D-234: \"edge_in\" is more than 20.04's 6\" (no \"deep_strike\")");
    }
    if (b.contains("more_than_in")) {
        x.more_than_in = positive(b, "more_than_in", at);
        if (!x.deep_strike && x.edge_in == 0) {
            fail(at, "D-166: \"more_than_in\" is Deep Strike's distance (with \"deep_strike\": true; M204, D-234: or "
                     "an ingress move's with \"edge_in\")");
        }
        if (x.more_than_in >= 8) fail(at, "D-166: \"more_than_in\" is less than 24.09's 8\"");
    }
    if (x.from_round == 0 && x.round_plus == 0 && x.more_than_in == 0 && x.edge_in == 0) {
        fail(at, "D-166: a set-up permission has \"from_round\", \"round_plus\" or \"more_than_in\"");
    }
    // M181b (D-199, F2): a repositioned unit's arrival in its next Movement phase (including in its first turn), and its
    // forced ingress move.
    for (const char* k : {"repositioned", "must"}) {
        if (!b.contains(k)) continue;
        if (b.at(k) != true) fail(at, std::string("D-199: \"") + k + "\" is true or omitted");
        (std::string_view(k) == "repositioned" ? x.repositioned : x.must) = true;
    }
    if ((x.repositioned || x.must) && (x.from_round != 1 || x.deep_strike || x.round_plus != 0)) {
        fail(at, "D-199: \"repositioned\" and \"must\" go with \"from_round\": 1 alone");
    }
    if (x.must && !x.repositioned) fail(at, "D-199: \"must\" goes with \"repositioned\"");
    return x;
}

// R3: a set-up denial.
RecordDenySetUp deny_set_up_block(const Json& b, const std::string& at) {
    only_keys(b, {"within_in"}, at);
    RecordDenySetUp x;
    x.within_in = positive(b, "within_in", at);
    return x;
}

// M1 and M6: no Advance roll and N" added to M instead, or no Advance near an aura's source.
RecordAdvance advance_block(const Json& b, const std::string& at) {
    only_keys(b, {"instead", "forbidden"}, at);
    RecordAdvance x;
    if (b.contains("instead") == b.contains("forbidden")) {
        fail(at, "D-166: an advance block has \"instead\" (N\" added to M, no Advance roll) or \"forbidden\"");
    }
    if (b.contains("instead")) {
        x.instead = positive(b, "instead", at);
    } else {
        if (b.at("forbidden") != true) fail(at, "D-166: \"forbidden\" is true or omitted");
        x.forbidden = true;
    }
    return x;
}

// M2: moving through models and terrain features.
RecordMoveThrough move_through_block(const Json& b, const std::string& at) {
    only_keys(b, {"moves", "models", "terrain", "taller", "desperate_escape"}, at);
    RecordMoveThrough x;
    if (!b.contains("moves") || !b.at("moves").is_array() || b.at("moves").empty()) {
        fail(at, "D-166: \"moves\" lists \"normal\", \"advance\", \"fall_back\" or \"charge\"");
    }
    for (const Json& m : b.at("moves")) {
        MoveType t = MoveType::Normal;
        if (m == "normal") {
            t = MoveType::Normal;
        } else if (m == "advance") {
            t = MoveType::Advance;
        } else if (m == "fall_back") {
            t = MoveType::FallBack;
        } else if (m == "charge") {
            t = MoveType::Charge;
        } else {
            fail(at, "D-166: a move is \"normal\", \"advance\", \"fall_back\" or \"charge\", not " + m.dump());
        }
        if (std::find(x.moves.begin(), x.moves.end(), t) != x.moves.end()) fail(at, "D-166: a move is listed once");
        x.moves.push_back(t);
    }
    if (b.contains("models")) {
        // Own decision: friendly models are passed anyway (03.01, D-027), so the filter is of the enemy models passed.
        x.models = unit_filter(b.at("models"), at + " models", false, true);
        if (x.models->friendly || x.models->reads_state() || !x.models->selected.empty() || x.models->bodyguard) {
            fail(at, "D-166: the models moved through are enemy models of keywords or types (\"keywords\", "
                     "\"not_keywords\", \"any_keywords\", \"types\"; no side)");
        }
    }
    if (b.contains("terrain")) {
        const Json& t = b.at("terrain");
        if (t == "all") {
            x.terrain = RecordTerrainPass::All;
        } else if (t.is_object()) {
            only_keys(t, {"height_at_most"}, at + " terrain");
            x.terrain = RecordTerrainPass::UpTo;
            x.height_at_most = positive(t, "height_at_most", at + " terrain");
        } else {
            fail(at, "D-166: \"terrain\" is \"all\" or {\"height_at_most\": N}, not " + t.dump());
        }
    }
    if (b.contains("taller")) {
        if (b.at("taller") != "roll") fail(at, "D-166: \"taller\" is \"roll\" (a D6 after the move: on a 1 Battle-shocked)");
        if (x.terrain != RecordTerrainPass::UpTo) fail(at, "D-166: \"taller\" goes with \"terrain\": {\"height_at_most\": N}");
        x.taller_roll = true;
    }
    if (b.contains("desperate_escape")) {
        if (b.at("desperate_escape") != "passed") fail(at, "D-166: \"desperate_escape\" is \"passed\" (app 09.07.01)");
        if (std::find(x.moves.begin(), x.moves.end(), MoveType::FallBack) == x.moves.end()) {
            fail(at, "D-166: Desperate Escape tests are a Fall Back move's (\"moves\" lists \"fall_back\")");
        }
        x.desperate_escape_passed = true;
    }
    if (!x.models && x.terrain == RecordTerrainPass::None && !x.desperate_escape_passed) {
        fail(at, "D-166: a move_through block names its \"models\", \"terrain\" or \"desperate_escape\"");
    }
    return x;
}

// M3: a surge move by a rule (21.01, D-115's form).
RecordSurge surge_block(const Json& b, const std::string& at) {
    only_keys(b, {"distance", "if"}, at);
    RecordSurge x;
    if (b.contains("distance")) {
        const Json& d = b.at("distance");
        x.distance = d.is_number_integer() ? DiceExpr::fixed(d.get<int>()) : parse_dice_expr(text(b, "distance", at));
        const bool fixed_ok = x.distance.is_fixed() && x.distance.fixed_value() >= 1;
        const bool dice_ok = !x.distance.is_fixed() && x.distance.num_dice == 1 && x.distance.modifier >= 0;
        if (!fixed_ok && !dice_ok) fail(at, "D-166: a surge move's distance is N\", D6\" or D6+N\" (one die)");
    }
    if (!b.contains("if")) {
        fail(at, "D-166: a surge move names its condition (\"if\": \"model_destroyed\" or \"lost_wound\"; M179: "
                 "\"hit\")");
    }
    const Json& c = b.at("if");
    if (c == "model_destroyed") {
        x.condition = SurgeCondition::ModelDestroyed;
    } else if (c == "lost_wound") {
        x.condition = SurgeCondition::LostWound;
    } else if (c == "hit") {
        x.condition = SurgeCondition::Hit;  // M179 (D-196): "if this unit was hit by those attacks" (Driven by Fury)
    } else {
        fail(at, "D-166: a surge move's condition is \"model_destroyed\" or \"lost_wound\" (M179, D-196: or \"hit\"), "
                 "not " + c.dump());
    }
    return x;
}

// M5: a pile-in's distance.
RecordPileIn pile_in_block(const Json& b, const std::string& at) {
    only_keys(b, {"set", "add"}, at);
    RecordPileIn x;
    if (b.contains("set") == b.contains("add")) fail(at, "D-166: a pile_in block has \"set\" or \"add\"");
    if (b.contains("set") && b.at("set").is_string()) {
        x.set_dice = random_fight_move(b.at("set"), at);  // M181 (D-198, F1): "up to D3+3\""
    } else if (b.contains("set")) {
        x.set = integer(b.at("set"), "set", at);
        if (x.set <= 3) fail(at, "D-166: a pile-in's distance \"set\" is more than 3\" (12.03's)");
    } else {
        x.add = positive(b, "add", at);
    }
    return x;
}

// M6: enemy units Falling Back forced into Desperate Escape tests (app 09.07.01).
RecordEnemyFallBack enemy_fall_back_block(const Json& b, const std::string& at) {
    only_keys(b, {"units", "hazard"}, at);
    RecordEnemyFallBack x;
    if (b.contains("units")) {
        x.units = unit_filter(b.at("units"), at + " units");
        if (x.units.friendly || x.units.reads_state() || !x.units.selected.empty()) {
            fail(at, "D-166: the enemy units are of keywords (\"keywords\", \"not_keywords\", \"any_keywords\"; no side)");
        }
    }
    if (b.contains("hazard")) {
        const Json& ms = b.at("hazard");
        if (!ms.is_array() || ms.empty()) fail(at, "D-166: \"hazard\" is a non-empty list of modifiers");
        for (const Json& m : ms) {
            only_keys(m, {"add", "subtract", "if"}, at + " hazard");
            RecordFightOnDeathModifier h;
            if (m.contains("add") == m.contains("subtract")) fail(at, "D-166: a modifier adds or subtracts");
            h.add = m.contains("add") ? positive(m, "add", at) : -positive(m, "subtract", at);
            if (m.contains("if")) {
                h.unit_if = unit_filter(m.at("if"), at + " if");
                if (h.unit_if.friendly) fail(at, "D-166: a hazard roll's modifier's \"if\" is the enemy unit's (no side)");
            }
            x.hazard.push_back(std::move(h));
        }
    }
    return x;
}

// ---- M202 (D-232): Astra Militarum's Orders ----

// An Order's name, as its text writes it ("Take Aim!"), compared without case.
std::vector<std::string> order_names(const Json& j, const std::string& where) {
    if (!j.is_array() || j.empty()) fail(where, "D-232: a list of Orders names one or more");
    std::vector<std::string> out;
    for (const Json& x : j) {
        if (!x.is_string() || x.get<std::string>().empty()) fail(where, "D-232: an Order's name is a non-empty string");
        out.push_back(x.get<std::string>());
    }
    return out;
}

// A filter of keywords alone (the units an Order or an allowance names).
RecordUnitFilter keyword_filter(const Json& j, const std::string& where) {
    RecordUnitFilter f = unit_filter(j, where);
    if (!static_filter(f) || f.friendly || !f.selected.empty()) {
        fail(where, "D-232: this filter is of keywords and datasheet names alone (no side, state or selection)");
    }
    return f;
}

void order_flag(const Json& b, const char* key, bool& v, const std::string& at) {
    if (!b.contains(key)) return;
    if (b.at(key) != true) fail(at, std::string("D-232: \"") + key + "\" is true or omitted");
    v = true;
}

RecordBlock orders_block(const std::string& kind, const Json& b, const std::string& at) {
    RecordOrders x;
    if (kind == "order_allowance") {
        x.kind = OrderBlockKind::Allowance;
        only_keys(b, {"count", "units", "only"}, at);
        x.count = positive(b, "count", at);
        if (!b.contains("units")) fail(at, "D-232: an allowance names the units its Orders are issued to (\"units\")");
        x.units = keyword_filter(b.at("units"), at + " units");
        if (b.contains("only")) x.orders = order_names(b.at("only"), at + " only");
        return x;
    }
    if (kind == "order_count") {
        x.kind = OrderBlockKind::Count;
        only_keys(b, {"add", "command_phase"}, at);
        x.count = positive(b, "add", at);
        order_flag(b, "command_phase", x.command_phase, at);
        return x;
    }
    if (kind == "order_range") {
        x.kind = OrderBlockKind::Range;
        only_keys(b, {"in", "marker", "within_in", "units", "regardless", "embarked", "command_phase", "next", "orders",
                      "one_officer"},
                  at);
        // M207 (D-237): only for those Orders ("issue the Move! Move! Move! Order to any number of ... units on the
        // battlefield": Over the Top).
        if (b.contains("orders")) x.orders = order_names(b.at("orders"), at + " orders");
        order_flag(b, "regardless", x.regardless, at);
        order_flag(b, "embarked", x.embarked, at);
        order_flag(b, "one_officer", x.one_officer, at);  // M209 (D-239, F4)
        if (x.one_officer && (!x.embarked || !b.contains("command_phase"))) {
            fail(at, "D-239: \"one_officer\" goes with \"embarked\" and \"command_phase\"");
        }
        order_flag(b, "command_phase", x.command_phase, at);
        order_flag(b, "next", x.next, at);
        if (b.contains("marker")) x.marker = text(b, "marker", at);
        const int forms = (b.contains("in") ? 1 : 0) + (x.marker.empty() ? 0 : 1) + (x.regardless ? 1 : 0) +
                          (x.embarked ? 1 : 0);
        if (forms != 1) {
            fail(at, "D-232: a range is one of \"in\", \"marker\", \"regardless\" and \"embarked\"");
        }
        if (b.contains("in")) {
            x.range_in = positive(b, "in", at);
            if (b.contains("units") || b.contains("within_in")) fail(at, "D-232: \"in\" is a range of its own");
        }
        if (!x.marker.empty()) x.range_in = positive(b, "within_in", at);
        if (x.regardless && b.contains("within_in")) fail(at, "D-232: \"regardless\" has no \"within_in\"");
        if (x.embarked && b.contains("within_in")) fail(at, "D-232: \"embarked\" has no \"within_in\"");
        if (b.contains("units")) x.units = keyword_filter(b.at("units"), at + " units");
        if ((!x.marker.empty() || x.regardless) && !x.units) {
            fail(at, "D-232: a marker's or regardless range names its units (\"units\")");
        }
        return x;
    }
    if (kind == "order_eligible") {
        x.kind = OrderBlockKind::Eligible;
        only_keys(b, {"units", "orders"}, at);
        if (b.contains("units")) x.units = keyword_filter(b.at("units"), at + " units");
        if (b.contains("orders")) x.orders = order_names(b.at("orders"), at + " orders");
        if (!x.units && x.orders.empty()) fail(at, "D-232: \"order_eligible\" names units, Orders or both");
        return x;
    }
    if (kind == "order_also") {
        x.kind = OrderBlockKind::Also;
        only_keys(b, {"up_to", "any", "every", "units", "own_unit", "if_to", "orders", "regardless", "first_in_phase",
                      "next", "eligible"},
                  at);
        RecordOrderAlso& a = x.also;
        if (b.contains("eligible")) {  // M207 (D-237)
            if (b.at("eligible") != false) fail(at, "D-237: \"eligible\" is false or omitted");
            a.any_unit = true;
        }
        order_flag(b, "any", a.any, at);
        order_flag(b, "every", a.every, at);
        order_flag(b, "own_unit", a.own_unit, at);
        order_flag(b, "regardless", a.regardless, at);
        order_flag(b, "first_in_phase", a.first_in_phase, at);
        order_flag(b, "next", x.next, at);
        if ((b.contains("up_to") ? 1 : 0) + (a.any ? 1 : 0) + (a.every ? 1 : 0) != 1) {
            fail(at, "D-232: \"order_also\" is \"up_to\": N, \"any\" or \"every\"");
        }
        a.up_to = b.contains("up_to") ? positive(b, "up_to", at) : 0;
        if (!b.contains("units")) fail(at, "D-232: \"order_also\" names its units (\"units\")");
        a.units = unit_filter(b.at("units"), at + " units", true);
        // Measured from the unit first issued the Order ("within_in"), keywords and state otherwise; no side (friendly).
        RecordUnitFilter rest = a.units;
        rest.within_in = 0;
        if (rest.friendly || !rest.selected.empty() || rest.visible || !static_filter(rest)) {
            fail(at, "D-232: \"order_also\"'s units are keywords and a \"within_in\" from the unit first issued it");
        }
        if (b.contains("if_to")) a.if_to = keyword_filter(b.at("if_to"), at + " if_to");
        if (b.contains("orders")) a.orders = order_names(b.at("orders"), at + " orders");
        return x;
    }
    if (kind == "orders_at_once") {
        x.kind = OrderBlockKind::AtOnce;
        x.count = integer(b, kind, at);
        if (x.count < 2) fail(at, "D-232: \"orders_at_once\" is 2 or more");
        return x;
    }
    if (kind == "order_lasting") {
        x.kind = OrderBlockKind::Lasting;
        only_keys(b, {"battle", "battle_shock"}, at);
        order_flag(b, "battle", x.battle, at);
        if (b.contains("battle_shock")) {
            if (b.at("battle_shock") != false) fail(at, "D-232: \"battle_shock\" is false or omitted");
            x.keep_on_battle_shock = true;
        }
        if (!x.battle && !x.keep_on_battle_shock) fail(at, "D-232: \"order_lasting\" is \"battle\" or \"battle_shock\"");
        return x;
    }
    if (kind == "order_with") {
        x.kind = OrderBlockKind::With;
        if (!b.is_string() || b.get<std::string>().empty()) fail(at, "D-232: \"order_with\" names an Order");
        x.with = b.get<std::string>();
        return x;
    }
    // "share_orders"
    x.kind = OrderBlockKind::Share;
    if (b != true) fail(at, "D-232: \"share_orders\" is true");
    return x;
}

bool is_orders_block(const std::string& kind) {
    return kind == "order_allowance" || kind == "order_count" || kind == "order_range" || kind == "order_eligible" ||
           kind == "order_also" || kind == "orders_at_once" || kind == "order_lasting" || kind == "order_with" ||
           kind == "share_orders";
}

RecordBlock do_block_of(const Json& j, const std::string& where) {
    if (!j.is_object() || j.size() != 1) fail(where, "D-148: each \"do\" entry is an object with one block");
    const std::string kind = j.begin().key();
    const Json& b = j.at(kind);
    const std::string at = where + " " + kind;
    if (std::optional<RecordBlock> x = m203_block(kind, b, at)) return std::move(*x);  // D-233
    if (kind == "modify") return modify_block(b, at);
    if (kind == "grant") return grant_block(b, at);
    if (is_orders_block(kind)) return orders_block(kind, b, at);  // M202 (D-232)
    if (kind == "critical") {
        only_keys(b, {"roll", "on", "attacks", "successful"}, at);
        RecordCritical c;
        const std::string roll = text(b, "roll", at);
        if (roll != "hit" && roll != "wound") fail(at, "D-148: a critical roll is \"hit\" or \"wound\"");
        c.wound = roll == "wound";
        if (!b.contains("on")) fail(at, "D-148: missing 'on'");
        c.on = integer(b.at("on"), "on", at);
        if (c.on < 2 || c.on > 6) fail(at, "D-148: a critical threshold is 2-6");
        if (b.contains("attacks")) c.attacks = attack_filter(b.at("attacks"), at + " attacks");
        if (c.attacks.against) fail(at, "D-148 (own decision): a critical threshold is the attacker's");
        if (b.contains("successful")) {
            if (!b.at("successful").is_boolean() || !b.at("successful").get<bool>()) {
                fail(at, "D-169: \"successful\" is true or absent");
            }
            c.successful = true;
        }
        return c;
    }
    if (kind == "cover") {
        only_keys(b, {}, at);
        return RecordCover{};
    }
    // M173 (D-180): the Combat Doctrines' passive parts.
    if (kind == "doctrine_active" || kind == "doctrine_never") {
        RecordDoctrine d;
        (kind == "doctrine_active" ? d.active : d.never) = doctrine_names(b, at);
        return d;
    }
    if (kind == "doctrine_extra") {
        only_keys(b, {"doctrines", "one_of"}, at);
        RecordDoctrine d;
        if (!b.contains("doctrines")) fail(at, "D-180: \"doctrine_extra\" names its doctrines");
        d.extra = doctrine_names(b.at("doctrines"), at);
        if (b.contains("one_of")) {
            if (b.at("one_of") != true) fail(at, "D-180: \"one_of\" is true or omitted");
            if (d.extra.size() < 2) fail(at, "D-180: \"one_of\" goes with two or more doctrines");
            d.one_of = true;
        }
        return d;
    }
    if (kind == "ignore_modifiers") {
        only_keys(b, {"values", "attacks"}, at);
        RecordIgnoreModifiers ig;
        if (!b.contains("values") || !b.at("values").is_array() || b.at("values").empty()) {
            fail(at, "D-148: \"values\" must be a non-empty list");
        }
        for (const Json& v : b.at("values")) {
            if (!v.is_string()) fail(at, "D-148: a value is a name");
            const ValueName n = value_name(v.get<std::string>(), at);
            if (n.skill) {
                if (ig.skill && *ig.skill != *n.skill) fail(at, "D-148: BS and WS are listed apart");
                ig.skill = n.skill;
            }
            ig.values.push_back(n.value);
        }
        if (b.contains("attacks")) ig.attacks = attack_filter(b.at("attacks"), at + " attacks");
        check_skill_type(ig.skill, ig.attacks, at);
        const bool rolls = std::any_of(ig.values.begin(), ig.values.end(), [](ModifiedValue v) {
            return v == ModifiedValue::AdvanceRoll || v == ModifiedValue::ChargeRoll;
        });
        if (rolls && b.contains("attacks")) fail(at, "D-166: the Advance and Charge rolls' modifiers are ignored with no \"attacks\"");
        return ig;
    }
    if (kind == "reroll") return reroll_block(b, at);  // M147 (D-149)
    if (kind == "consolidation") return consolidation_block(b, at);  // M150 (D-152)
    if (kind == "eligible") return eligible_block(b, at);            // M150 (D-152)
    if (kind == "shoot_on_death") {
        // M204 (D-234, SD1): Final Duty, Death Befitting An Officer: read as RecordFightOnDeath's shoot form.
        only_keys(b, {"on", "at", "as", "phase"}, at);
        RecordFightOnDeath f;
        f.shoot = true;
        f.on = integer(b.at("on"), "on", at);
        if (f.on < 2 || f.on > 6) fail(at, "D-234: a shoot on death's D6 success is 2-6");
        if (b.contains("at")) {
            if (b.at("at") != "destroyer") fail(at, "D-234: a shoot on death's \"at\" is \"destroyer\" or omitted");
            f.at_destroyer = true;
        }
        if (b.contains("as")) {
            if (b.at("as") != "normal") fail(at, "D-234: a shoot on death's \"as\" is \"normal\" or omitted");
            f.normal_only = true;
        }
        if (b.contains("phase")) {
            if (b.at("phase") != "shooting") fail(at, "D-234: a shoot on death's \"phase\" is \"shooting\" or omitted");
            f.shooting_phase = true;
        }
        return f;
    }
    if (kind == "fight_on_death") {
        // M151 (D-153): D-147 block 13 (app 05.04.05). M159 (D-165, T13): "roll": false, "melee" and "modifiers".
        only_keys(b, {"on", "roll", "melee", "modifiers", "with_unit"}, at);
        RecordFightOnDeath f;
        if (b.contains("with_unit")) {
            // M175 (D-191, F2): the model stays with its unit until it has fought.
            if (b.at("with_unit") != true) fail(at, "D-191: \"with_unit\" is true or omitted");
            f.with_unit = true;
        }
        if (b.contains("roll")) {
            if (b.at("roll") != false) fail(at, "D-165: \"roll\" is false (no roll) or omitted");
            f.roll = false;
            f.on = 0;
            if (b.contains("on") || b.contains("modifiers")) fail(at, "D-165: a fight on death with no roll has no \"on\"");
        } else {
            if (!b.contains("on")) fail(at, "D-153: a fight on death has its D6's \"on\"");
            f.on = integer(b.at("on"), "on", at);
            if (f.on < 2 || f.on > 6) fail(at, "D-153: a D6's success is 2-6");
        }
        if (b.contains("melee")) {
            if (b.at("melee") != true) fail(at, "D-165: \"melee\" is true or omitted");
            f.melee = true;
        }
        if (b.contains("modifiers")) {
            const Json& ms = b.at("modifiers");
            if (!ms.is_array() || ms.empty()) fail(at, "D-165: \"modifiers\" is a non-empty list");
            for (const Json& m : ms) {
                only_keys(m, {"add", "subtract", "if"}, at + " modifier");
                RecordFightOnDeathModifier x;
                if (m.contains("add") == m.contains("subtract")) fail(at, "D-165: a modifier adds or subtracts");
                x.add = m.contains("add") ? positive(m, "add", at) : -positive(m, "subtract", at);
                if (!m.contains("if")) fail(at, "D-165: a fight on death's modifier is for a unit of a filter (\"if\")");
                x.unit_if = unit_filter(m.at("if"), at + " if");
                RecordUnitFilter keywords_only = x.unit_if;
                keywords_only.doctrine.clear();  // M175 (D-191, F2): or a Combat Doctrine active for it
                // M176 (D-192, F7): or where it stands ("if your unit is engaged with an enemy unit within range of your
                // vowed objective": a "near" part), read as the model is destroyed.
                keywords_only.near.clear();
                keywords_only.near_in = 0;
                keywords_only.near_engaged = false;
                keywords_only.near_none = false;
                if (x.unit_if.friendly || keywords_only.reads_state()) {
                    fail(at, "D-165: a fight on death's modifier is of the unit's keywords (\"if it is a Khorne unit\"; "
                             "M175: or a doctrine; M176: or a \"near\" part)");
                }
                f.modifiers.push_back(std::move(x));
            }
        }
        return f;
    }
    if (kind == "battle_shock_step") {
        // M159 (D-165, T8): 08.03.
        only_keys(b, {"add", "subtract", "no_other_tests", "wounded_single"}, at);
        RecordBattleShockStep x;
        if (b.contains("wounded_single")) {  // M168b (D-175)
            if (b.at("wounded_single") != true) fail(at, "D-175: \"wounded_single\" is true or omitted");
            x.wounded_single = true;
        }
        if (b.contains("add") && b.contains("subtract")) fail(at, "D-165: a modifier adds or subtracts");
        if (b.contains("add")) x.add = positive(b, "add", at);
        if (b.contains("subtract")) x.add = -positive(b, "subtract", at);
        if (b.contains("no_other_tests")) {
            if (b.at("no_other_tests") != true) fail(at, "D-165: \"no_other_tests\" is true or omitted");
            x.no_other_tests = true;
        }
        return x;
    }
    // M160 (D-166).
    if (kind == "set_up") return set_up_block(b, at);
    if (kind == "deny_set_up") return deny_set_up_block(b, at);
    if (kind == "advance") return advance_block(b, at);
    if (kind == "move_through") return move_through_block(b, at);
    if (kind == "surge") return surge_block(b, at);
    if (kind == "pile_in") return pile_in_block(b, at);
    if (kind == "enemy_fall_back") return enemy_fall_back_block(b, at);
    // M161 (D-167).
    if (kind == "no_cover") {
        only_keys(b, {}, at);
        return RecordNoCover{};
    }
    if (kind == "ineligible") {
        only_keys(b, {"shoot", "charge", "embark", "fall_back"}, at);
        RecordIneligible x;
        for (const char* k : {"shoot", "charge", "embark", "fall_back"}) {
            if (!b.contains(k)) continue;
            if (b.at(k) != true) fail(at, "D-167: '" + std::string(k) + "' is true or omitted");
            const std::string_view key(k);
            // M174b (D-189): "embark" (18.02, MV2) and "fall_back" (09.07, MV5).
            (key == "shoot" ? x.shoot : key == "charge" ? x.charge : key == "embark" ? x.embark : x.fall_back) = true;
        }
        if (x == RecordIneligible{}) {
            fail(at, "D-167: \"ineligible\" names \"shoot\", \"charge\" or both (M174b, D-189: or \"embark\", \"fall_back\")");
        }
        return x;
    }
    if (kind == "targetable_within") {
        only_keys(b, {"in", "lone_operative_in"}, at);
        RecordTargetableWithin x;
        x.in = positive(b, "in", at);
        if (b.contains("lone_operative_in")) x.lone_operative_in = positive(b, "lone_operative_in", at);
        if (x.lone_operative_in > x.in) fail(at, "D-167: \"lone_operative_in\" is at most \"in\"");
        return x;
    }
    if (kind == "rider") {
        only_keys(b, {"rule", "both_options", "test_add", "test_subtract", "test_reroll", "test_passed",
                      "mortal_wounds_add", "army"},
                  at);
        RecordRider x;
        x.rule = text(b, "rule", at);
        for (const char* k : {"both_options", "test_reroll", "test_passed"}) {
            if (!b.contains(k)) continue;
            if (b.at(k) != true) fail(at, "D-167: '" + std::string(k) + "' is true or omitted");
            const std::string_view key = k;
            (key == "both_options" ? x.both_options : key == "test_reroll" ? x.test_reroll : x.test_passed) = true;
        }
        if (b.contains("test_add") && b.contains("test_subtract")) fail(at, "D-167: a test's modifier adds or subtracts");
        if (b.contains("test_add")) x.test_add = positive(b, "test_add", at);
        if (b.contains("test_subtract")) x.test_add = -positive(b, "test_subtract", at);
        if (b.contains("mortal_wounds_add")) x.mortal_wounds_add = positive(b, "mortal_wounds_add", at);
        const int riders = (x.both_options ? 1 : 0) + (x.test_add != 0 ? 1 : 0) + (x.test_reroll ? 1 : 0) +
                           (x.test_passed ? 1 : 0) + (x.mortal_wounds_add != 0 ? 1 : 0);
        if (riders != 1) fail(at, "D-167 (own decision): a rider block has exactly one rider");
        if (b.contains("army")) {  // M166 (D-172)
            if (b.at("army") != true) fail(at, "D-172: 'army' is true or omitted");
            if (x.test_add == 0) fail(at, "D-172 (own decision): an army's rider is a test's modifier");
            x.army = true;
        }
        return x;
    }
    if (kind == "targets_unengaged") {  // M210 (D-240, LA3): CALLOUS SACRIFICE
        if (b != true) fail(at, "D-240: \"targets_unengaged\" is true");
        return RecordTargetsUnengaged{};
    }
    if (kind == "retaliate") {  // M168 (D-174): Brutal Attrition, Selfless Demise
        only_keys(b, {"per", "type", "max_dice", "victim", "as"}, at);
        RecordRetaliate x;
        if (b.contains("victim")) {
            x.victim = unit_filter(b.at("victim"), at + " victim", false, true);
            if (x.victim->friendly || x.victim->reads_state() || !x.victim->selected.empty()) {
                fail(at, "D-174: a retaliation's \"victim\" is of model keywords");
            }
        }
        if (b.contains("as")) x.as = text(b, "as", at);
        const std::string per = text(b, "per", at);
        if (per == "attack_allocated") {
            x.per = RetaliatePer::AttackAllocated;
        } else if (per == "model_destroyed") {
            x.per = RetaliatePer::ModelDestroyed;
        } else if (per == "destroys_model") {
            x.per = RetaliatePer::DestroysModel;
        } else if (per == "enemy_wound_lost") {
            x.per = RetaliatePer::EnemyWoundLost;  // M210 (D-240, LA3)
        } else {
            fail(at, "D-174: \"per\" is \"attack_allocated\", \"model_destroyed\" or \"destroys_model\" (D-240: or "
                     "\"enemy_wound_lost\"), not '" + per + "'");
        }
        if (b.contains("type")) x.type = weapon_kind(b.at("type"), at);
        if (b.contains("max_dice")) x.max_dice = positive(b, "max_dice", at);
        if (x.per == RetaliatePer::EnemyWoundLost && (x.type || x.max_dice != 0 || x.victim || !x.as.empty())) {
            fail(at, "D-240 (own decision): \"enemy_wound_lost\" counts every wound, whatever takes it (no \"type\", "
                     "\"max_dice\", \"victim\" or \"as\")");
        }
        return x;
    }
    if (kind == "deadly_demise") {  // M168 (D-174): Detonator, Corrosive Viscera
        if (b == Json{{"automatic", true}}) return RecordDeadlyDemise{true, 0, {}, {}};
        // M204 (D-234, DD1): "on a N+ instead of a 6" (Unstable Payload, Armour Obliteration's "weapons"), with modifiers.
        only_keys(b, {"on", "modifiers", "weapons"}, at);
        if (!b.contains("on")) fail(at, "D-174: \"deadly_demise\" is {\"automatic\": true} (M204, D-234: or its \"on\")");
        RecordDeadlyDemise x;
        x.on = integer(b.at("on"), "on", at);
        if (x.on < 2 || x.on > 5) fail(at, "D-234: a Deadly Demise's success instead of a 6 is 2-5");
        if (b.contains("weapons")) x.weapons = keywords(b, "weapons", at);
        if (b.contains("modifiers")) {
            const Json& ms = b.at("modifiers");
            if (!ms.is_array() || ms.empty()) fail(at, "D-234: \"modifiers\" is a non-empty list");
            for (const Json& m : ms) {
                only_keys(m, {"add", "if"}, at + " modifier");
                RecordFightOnDeathModifier md;
                md.add = positive(m, "add", at);
                if (!m.contains("if")) fail(at, "D-234: a Deadly Demise's modifier is for a unit of a filter (\"if\")");
                md.unit_if = unit_filter(m.at("if"), at + " if");
                if (md.unit_if.friendly || md.unit_if.reads_state()) {
                    fail(at, "D-234: a Deadly Demise's modifier is of the unit's keywords (\"+1 if it is an ARMIGER\")");
                }
                x.modifiers.push_back(std::move(md));
            }
        }
        return x;
    }
    if (kind == "tally") {  // M168 (D-174): Tally of Pestilence
        only_keys(b, {"destroyed_by"}, at);
        RecordTally x;
        if (!b.contains("destroyed_by")) fail(at, "D-174: a tally names the units it counts for (\"destroyed_by\")");
        x.destroyed_by = unit_filter(b.at("destroyed_by"), at + " destroyed_by");
        if (x.destroyed_by.friendly || x.destroyed_by.reads_state()) {
            fail(at, "D-174: a tally counts for its side's units of keywords (no side, no state)");
        }
        return x;
    }
    // ---- M168b (D-175) ----
    if (kind == "close_quarters") {  // Siege Shield
        only_keys(b, {"weapons", "no_hit_penalty"}, at);
        RecordCloseQuarters x;
        x.weapons = names_of(b, "weapons", at);
        if (b.contains("no_hit_penalty")) {
            if (b.at("no_hit_penalty") != true) fail(at, "D-175: \"no_hit_penalty\" is true or omitted");
            x.no_hit_penalty = true;
        }
        // M209 (D-239, F1): or no weapon, the penalty alone not suffered (Close-quarters Warfare).
        if (x.weapons.empty() && (b.contains("weapons") || !x.no_hit_penalty)) {
            fail(at, "D-175: \"close_quarters\" names its weapons (D-239: or \"no_hit_penalty\": true alone)");
        }
        return x;
    }
    if (kind == "use_datasheet") {  // Horrors are Pink
        only_keys(b, {"datasheet", "unless_types"}, at);
        RecordUseDatasheet x;
        x.datasheet = text(b, "datasheet", at);
        x.unless_types = names_of(b, "unless_types", at);
        if (x.datasheet.empty() || x.unless_types.empty()) {
            fail(at, "D-175: \"use_datasheet\" names a datasheet (its file, data/units/...) and the model types it waits for");
        }
        return x;
    }
    if (kind == "set_back_up") {  // Chirurgeon, Delightful Agonies
        only_keys(b, {"on", "wounds"}, at);
        RecordSetBackUp x;
        x.on = positive(b, "on", at);
        if (x.on < 2 || x.on > 6) fail(at, "D-175: \"on\" is a D6's 2-6");
        if (b.contains("wounds") && b.at("wounds").is_string()) {
            // M204 (D-234): "with D3 wounds remaining" (Tough to Kill).
            x.wounds_dice = parse_dice_expr(text(b, "wounds", at));
            if (x.wounds_dice->num_dice < 1) fail(at, "D-234: \"wounds\" is N or a random number (\"D3\")");
        } else if (b.contains("wounds")) {
            x.wounds = positive(b, "wounds", at);  // M176 (D-192, F4): "with N wounds remaining"
        }
        return x;
    }
    if (kind == "surge_options") {  // Synaptic Goading
        only_keys(b, {"objective"}, at);
        RecordSurgeOptions x;
        if (b.contains("objective") && b.at("objective") == "instead") {
            x.objective_instead = true;  // M174b (D-189, MV1): Purge and Sanctify
        } else if (b.contains("objective") && b.at("objective") == true) {
            x.objective = true;
        } else {
            fail(at, "D-175: \"surge_options\" is {\"objective\": true} (M174b, D-189: or \"instead\")");
        }
        return x;
    }
    if (kind == "start_in_reserves") {  // Aerial Seeding; M181d (D-203): {} counted toward the limit (Drop Pod Assault)
        if (b != Json{{"uncounted", true}} && b != Json::object()) {
            fail(at, "D-175: \"start_in_reserves\" is {\"uncounted\": true} (M181d, D-203: or {})");
        }
        RecordStartInReserves x;
        x.uncounted = b.contains("uncounted");
        return x;
    }
    if (kind == "arrival_disembark") {  // Aerial Seeding
        only_keys(b, {"more_than_in", "no_embark", "assault"}, at);
        RecordArrivalDisembark x;
        x.more_than_in = positive(b, "more_than_in", at);
        if (b.contains("no_embark")) {
            if (b.at("no_embark") != true) fail(at, "D-175: \"no_embark\" is true or omitted");
            x.no_embark = true;
        }
        if (b.contains("assault")) {  // M174b (D-189, TP1): Drop Pod Assault
            if (b.at("assault") != true) fail(at, "D-189: \"assault\" is true or omitted");
            x.assault = true;
        }
        return x;
    }
    // ---- M174b (D-189) ----
    if (kind == "disembark_within") {  // TP1: Aggressive Disembarkation ("within 3\" ... instead of wholly within")
        if (b != true) fail(at, "D-189: \"disembark_within\" is true");
        RecordDisembark x;
        x.within = true;
        return x;
    }
    if (kind == "disembark_after_advance") {
        // M204 (D-234, EM1): Vanguard Honours: "can disembark from a TRANSPORT after it has Advanced".
        if (b != true) fail(at, "D-234: \"disembark_after_advance\" is true");
        RecordDisembark x;
        x.after_advance = true;
        return x;
    }
    if (kind == "disembark_mode") {  // TP1: the TRANSPORT's Assault (18.06) or Shock (18.07) Disembark
        only_keys(b, {"mode", "after"}, at);
        RecordDisembark x;
        const std::string mode = text(b, "mode", at);
        const std::string after = text(b, "after", at);
        if (mode != "assault" && mode != "shock") fail(at, "D-189: a disembark's \"mode\" is \"assault\" or \"shock\"");
        if (after != "normal" && after != "advance") fail(at, "D-189: \"after\" is \"normal\" or \"advance\" (the TRANSPORT's move)");
        x.mode = mode == "assault" ? DisembarkMode::Assault : DisembarkMode::Shock;
        x.after = after == "normal" ? MoveType::Normal : MoveType::Advance;
        return x;
    }
    if (kind == "no_embark") {  // TP2
        if (b != true) fail(at, "D-189: \"no_embark\" is true");
        return RecordNoEmbark{};
    }
    if (kind == "transport_spaces") {  // TP2
        only_keys(b, {"models", "spaces", "firing_deck", "as_keywords", "transports"}, at);
        RecordTransportSpaces x;
        if (!b.contains("models")) fail(at, "D-189: \"transport_spaces\" names its \"models\" (a model filter)");
        x.models = unit_filter(b.at("models"), at + " models", false, true);
        if (x.models.reads_state() || x.models.friendly) fail(at, "D-189: a transport's models are of keywords and types");
        if (!b.contains("spaces")) fail(at, "D-189: \"transport_spaces\" has its \"spaces\" (0-12)");
        x.spaces = integer(b.at("spaces"), "spaces", at);
        if (x.spaces < 0 || x.spaces > 12) fail(at, "D-189: a model takes up the space of 0-12 models (M204, D-234)");
        // M204 (D-234, FD1): Firing Deck's count, embarking as if of other keywords, and the TRANSPORTs it applies in.
        if (b.contains("firing_deck")) {
            x.firing_deck = integer(b.at("firing_deck"), "firing_deck", at);
            if (x.firing_deck < 2 || x.firing_deck > 3) fail(at, "D-234: a weapon counts as 2-3 models' for Firing Deck");
        }
        if (b.contains("as_keywords")) x.as_keywords = keywords(b, "as_keywords", at);
        if (b.contains("transports")) {
            x.transports = unit_filter(b.at("transports"), at + " transports");
            if (x.transports->reads_state() || x.transports->friendly) fail(at, "D-234: a TRANSPORT's filter is of keywords");
        }
        return x;
    }
    if (kind == "embark_as_bodyguard") {  // TP2
        if (b != true) fail(at, "D-189: \"embark_as_bodyguard\" is true");
        return RecordEmbarkAsBodyguard{};
    }
    if (kind == "remove") {  // WA1
        only_keys(b, {"weapon_ability", "attacks"}, at);
        RecordRemoveAbility x;
        const std::string name = text(b, "weapon_ability", at);
        x.ability = parse_weapon_ability(name);
        if (std::holds_alternative<ability::Unknown>(x.ability)) fail(at, "D-189: '" + name + "' is not a weapon ability (24)");
        // D-189 (own decision; Codex on PR 150): only the kinds every reader takes through the records can be removed
        // ([HEAVY] in attack_values, the attack dice's [BLAST], [CLEAVE] and [RAPID FIRE], [BLAST]'s targeting through
        // WeaponAbilities); another is refused, never accepted and ignored, until a record needs it.
        if (!std::holds_alternative<ability::Heavy>(x.ability) && !std::holds_alternative<ability::Blast>(x.ability) &&
            !std::holds_alternative<ability::Cleave>(x.ability) && !std::holds_alternative<ability::RapidFire>(x.ability)) {
            fail(at, "D-189 (own decision): removing [" + name + "] waits (only [HEAVY], [BLAST], [CLEAVE] and [RAPID FIRE] "
                     "can be removed)");
        }
        if (b.contains("attacks")) x.attacks = attack_filter(b.at("attacks"), at + " attacks");
        const RecordAttackFilter& f = x.attacks;
        if (f.against || f.target != RecordUnitFilter{} || f.target_within_objective || f.target_within_in != 0 || f.target_visible ||
            f.closest || f.hidden || f.s_greater_than_t || f.s_less_than_t || f.s_at_most_t || f.critical_wound) {
            fail(at, "D-189 (own decision): a removed ability is the weapons' (no target): read before a target is "
                     "selected");
        }
        return x;
    }
    if (kind == "rapid_fire") {  // WA1
        only_keys(b, {"full_range", "attacks"}, at);
        if (b.value("full_range", false) != true) fail(at, "D-189: \"rapid_fire\" is {\"full_range\": true, ...}");
        RecordRapidFireRange x;
        if (b.contains("attacks")) x.attacks = attack_filter(b.at("attacks"), at + " attacks");
        if (x.attacks.against || x.attacks.type == WeaponKind::Melee) fail(at, "D-189: [RAPID FIRE] is a ranged weapon's");
        return x;
    }
    if (kind == "weapon") {  // WA4
        if (!b.is_object() || !b.contains("name")) fail(at, "D-189: \"weapon\" is a datasheet weapon entry with its \"name\"");
        Json w = b;
        const std::string name = text(b, "name", at);
        w.erase("name");
        RecordAddWeapon x;
        x.weapon = parse_weapon(name, w, at);
        return x;
    }
    if (kind == "no_stratagems") {  // ST1
        only_keys(b, {"all", "core", "wahapedia"}, at);
        RecordNoStratagems x;
        if (b.contains("all")) {
            if (b != Json{{"all", true}}) fail(at, "D-189: \"all\" is true, alone");
            x.all = true;
            return x;
        }
        x.core = keywords(b, "core", at);
        for (const std::string& n : x.core) {
            if (!stratagem_from_key(n) || !is_core_stratagem(*stratagem_from_key(n))) {
                fail(at, "D-189: '" + n + "' is not a core stratagem's name");
            }
        }
        x.wahapedia = keywords(b, "wahapedia", at);
        if (x.core.empty() && x.wahapedia.empty()) fail(at, "D-189: \"no_stratagems\" names \"all\", \"core\" or \"wahapedia\"");
        return x;
    }
    if (kind == "on_activation") {  // M188 (D-214, RP2)
        only_keys(b, {"name", "heal", "add", "reroll"}, at);
        RecordOnActivation x;
        x.name = text(b, "name", at);
        if (b.contains("heal")) {
            x.heal = parse_dice_expr(text(b, "heal", at));
            if (x.heal.is_fixed() || x.heal.modifier != 0 || x.heal.divide != 0) {
                fail(at, "D-214: an activation's additional heal is dice (\"D3\"), its additions an \"add\"");
            }
        }
        if (b.contains("add")) x.add = integer(b.at("add"), "add", at);
        if (b.contains("reroll")) {
            if (b.at("reroll") != true) fail(at, "D-214: \"reroll\" is true or omitted");
            x.reroll = true;
        }
        if (static_cast<int>(b.contains("heal")) + static_cast<int>(b.contains("add")) + static_cast<int>(x.reroll) != 1 ||
            (b.contains("add") && x.add == 0)) {
            fail(at, "D-214: \"on_activation\" changes its heal by one of \"heal\" (dice), \"add\" (not 0) or "
                     "\"reroll\"");
        }
        return x;
    }
    if (kind == "explosives") {  // ST2
        only_keys(b, {"range_in"}, at);
        RecordExplosives x;
        x.range_in = positive(b, "range_in", at);
        if (x.range_in <= 8) fail(at, "D-189: an Explosives range is more than 15.05's 8\"");
        return x;
    }
    // M174 (D-187): "entrenched" (TR2), "psyker_level" and "psychic_limit" (PS1).
    if (kind == "entrenched") {
        if (b != true) fail(at, "D-187: \"entrenched\" is true");
        return RecordEntrenched{};
    }
    if (kind == "psyker_level") {
        RecordPsyker x;
        x.level = integer(b, "psyker_level", at);
        if (x.level < 1) fail(at, "D-187: a psyker level is 1 or more");
        return x;
    }
    if (kind == "psychic_limit") {
        if (b != true) fail(at, "D-187: \"psychic_limit\" is true");
        RecordPsyker x;
        x.limit = true;
        return x;
    }
    if (kind == "marker_removal") {  // Surprise Assault
        only_keys(b, {"name", "within_in", "not_keywords", "at"}, at);
        RecordMarkerRemoval x;
        if (b.contains("at")) {  // M207 (D-237)
            if (b.at("at") != "end_of_phase") fail(at, "D-237: a removal's \"at\" is \"end_of_phase\" or omitted");
            x.end_of_phase = true;
        }
        x.name = text(b, "name", at);
        x.within_in = positive(b, "within_in", at);
        x.not_keywords = keywords(b, "not_keywords", at);
        return x;
    }
    if (kind == "blast") {  // M168 (D-174): Preservation Imperative
        if (b != Json{{"fewer_than_five", true}}) fail(at, "D-174: \"blast\" is {\"fewer_than_five\": true}");
        return RecordBlast{};
    }
    if (kind == "selected_up_to") {  // M168 (D-174): Regenerating Monstrosity
        only_keys(b, {"as", "times"}, at);
        RecordSelectedUpTo x;
        x.as = text(b, "as", at);
        x.times = positive(b, "times", at);
        if (x.times < 2) fail(at, "D-174: \"times\" is 2 or more (once is the rule's own)");
        return x;
    }
    if (kind == "always_in_aura") {  // M166 (D-172)
        only_keys(b, {"rule"}, at);
        return RecordAlwaysInAura{text(b, "rule", at)};
    }
    if (kind == "lose_rule") {
        only_keys(b, {"rule"}, at);
        return RecordLoseRule{text(b, "rule", at)};
    }
    if (kind == "overwatch") {
        only_keys(b, {"hits_on", "forbidden"}, at);
        RecordOverwatch x;
        if (b.contains("hits_on")) {
            x.hits_on = positive(b, "hits_on", at);
            if (x.hits_on < 2 || x.hits_on > 5) fail(at, "D-167: \"hits_on\" is 2-5 (15.09: otherwise 6)");
        }
        if (b.contains("forbidden")) {
            if (b.at("forbidden") != true) fail(at, "D-167: \"forbidden\" is true or omitted");
            x.forbidden = true;
        }
        if ((x.hits_on != 0) == x.forbidden) fail(at, "D-167: \"overwatch\" has \"hits_on\" or \"forbidden\"");
        return x;
    }
    if (kind == "hand_written") {
        // M151 (D-153): D-147's long tail, a rule the record names.
        if (!b.is_string()) fail(at, "D-153: a hand-written rule is named (\"hand_written\": name)");
        const std::string name = b.get<std::string>();
        if (name != kHivePredators && name != kBlackCrusade && !inert_hand_written(name) && name != kFortification &&
            name != kMalignCover && name != kMortalThralls && name != kSelflessProtector) {
            fail(at, "D-153: '" + name + "' is not a hand-written rule (\"" + std::string(kHivePredators) + "\", \"" +
                         std::string(kBlackCrusade) + "\", M164: \"" + std::string(kBodyguardLists) + "\", M165: \"" +
                         std::string(kCoreDefinition) + "\", \"" + std::string(kRuleListed) + "\", M166: \"" +
                         std::string(kWarlordListed) + "\", \"" + std::string(kArmyRuleCopy) + "\", M168: \"" +
                         std::string(kDetachmentListed) + "\", M168b: \"" + std::string(kFortification) + "\", \"" +
                         std::string(kMalignCover) + "\", \"" + std::string(kMortalThralls) + "\", M178: \"" +
                         std::string(kTransportListed) + "\", M180: \"" + std::string(kLimitListed) + "\", M181: \"" +
                         std::string(kSelflessProtector) + "\", M181b: \"" + std::string(kMusterListed) + "\", M201: \"" +
                         std::string(kSectionListed) + "\")");
        }
        return RecordHandWritten{name};
    }
    if (kind == "roll_change") {
        if (b.is_object() && b.contains("set")) return set_block(b, at);  // M147 (D-149): 01.05.08
        only_keys(b, {"roll", "dice"}, at);
        if (text(b, "roll", at) != "battle_shock" || text(b, "dice", at) != "3D6") {
            fail(at, "D-148: the roll change read is {\"roll\": \"battle_shock\", \"dice\": \"3D6\"} (01.07)");
        }
        return RecordRollChange{3};
    }
    const std::string m = later(kind);
    fail(where, "D-148: '" + kind + "' " +
                    (m.empty() ? std::string("is not a block (D-147 section 2)") : "is not read yet: " + m + " adds it"));
}

// ---- M148 (D-150): triggers and steps ----

constexpr std::array<std::pair<RecordTrigger, std::string_view>, 36> kTriggers{{
    {RecordTrigger::StartOfBattleRound, "start_of_battle_round"},
    {RecordTrigger::StartOfTurn, "start_of_turn"},
    {RecordTrigger::EndOfTurn, "end_of_turn"},
    {RecordTrigger::StartOfPhase, "start_of_phase"},
    {RecordTrigger::EndOfPhase, "end_of_phase"},
    {RecordTrigger::CommandPhase, "command_phase"},
    {RecordTrigger::SelectedToShoot, "selected_to_shoot"},
    {RecordTrigger::SelectedToFight, "selected_to_fight"},
    {RecordTrigger::HasShot, "has_shot"},
    {RecordTrigger::Destroyed, "destroyed"},
    {RecordTrigger::AttackAllocated, "attack_allocated"},
    {RecordTrigger::RuleUsed, "rule_used"},
    {RecordTrigger::ShootStep, "shoot_step"},              // M149 (D-151): a stratagem's WHEN only
    {RecordTrigger::TargetsSelected, "targets_selected"},  // M149 (D-151): a stratagem's WHEN only
    {RecordTrigger::StratagemTargets, "stratagem_targets"},  // M149 (D-151): 15.01.01's cost changes
    {RecordTrigger::EndsMove, "ends_move"},                  // M150 (D-152)
    {RecordTrigger::ConsolidateStep, "consolidate_step"},    // M150 (D-152): a stratagem's WHEN only
    {RecordTrigger::Deployed, "deployed"},                   // M150 (D-152): the Redeploy stage
    {RecordTrigger::HasFought, "has_fought"},                // M159 (D-165)
    {RecordTrigger::DestroysUnit, "destroys_unit"},
    {RecordTrigger::DestroysModel, "destroys_model"},
    {RecordTrigger::ModelDestroyed, "model_destroyed"},
    {RecordTrigger::SetUp, "set_up"},
    {RecordTrigger::DeclaresCharge, "declares_charge"},
    {RecordTrigger::EndsChargeMove, "ends_charge_move"},
    {RecordTrigger::SelectedToMove, "selected_to_move"},
    {RecordTrigger::ReinforcementsStep, "reinforcements_step"},
    {RecordTrigger::TestTaken, "test_taken"},
    {RecordTrigger::Targeted, "targeted"},
    {RecordTrigger::DeadlyDemise, "deadly_demise"},  // M168 (D-174): a stratagem's WHEN only
    {RecordTrigger::SuffersMortalWounds, "suffers_mortal_wounds"},  // M168b (D-175): a stratagem's WHEN only
    {RecordTrigger::MakesSurgeMove, "makes_surge_move"},            // M168b (D-175): a stratagem's WHEN only
    {RecordTrigger::EndsAnyMove, "ends_any_move"},                  // M168b (D-175)
    {RecordTrigger::SelectsChargeTargets, "selects_charge_targets"},  // M174 (D-187, TG1)
    {RecordTrigger::PileInStep, "pile_in_step"},           // M181 (D-198, F1): a stratagem's WHEN only
    {RecordTrigger::OpponentGainsCp, "opponent_gains_cp"},  // M181 (D-198, F6)
}};

// M161 (D-167, G5): "critical_wound" is read on a modify of AP only (the AP is read with each wound roll's result).
RecordBlock do_block(const Json& j, const std::string& where) {
    RecordBlock out = do_block_of(j, where);
    const auto* m = std::get_if<RecordModify>(&out);
    const bool ap = m != nullptr && m->value == ModifiedValue::ArmourPenetration;
    bool critical = false;
    std::visit(
        [&critical](const auto& b) {
            if constexpr (requires { b.attacks.critical_wound; }) critical = b.attacks.critical_wound;
        },
        out);
    if (critical && (!ap || m->attacks.against)) {
        fail(where, "D-167: \"critical_wound\" goes with a modify of AP (\"on a Critical Wound\"), the attacker's");
    }
    return out;
}

RecordTrigger trigger_of(const Json& j, const std::string& where) {
    for (const auto& [t, n] : kTriggers) {
        if (j.is_string() && j.get_ref<const std::string&>() == n) return t;
    }
    fail(where, "D-150: " + j.dump() + " is not a trigger (D-147 section 2's list as M148-M159 read it)");
}

RecordPhase phase_of(const Json& j, const std::string& where) {
    static const std::array<std::pair<RecordPhase, std::string_view>, 5> kPhases{{
        {RecordPhase::Command, "command"},
        {RecordPhase::Movement, "movement"},
        {RecordPhase::Shooting, "shooting"},
        {RecordPhase::Charge, "charge"},
        {RecordPhase::Fight, "fight"},
    }};
    for (const auto& [p, n] : kPhases) {
        if (j.is_string() && j.get_ref<const std::string&>() == n) return p;
    }
    fail(where, "D-150: a phase is \"command\", \"movement\", \"shooting\", \"charge\" or \"fight\", not " + j.dump());
}

bool has_trigger(const RecordOn& o, RecordTrigger t) { return std::find(o.on.begin(), o.on.end(), t) != o.on.end(); }

// M159 (D-165): the triggers about a unit that are the rule's own unit's (an army's rule: any unit of its army's) unless
// their "units" are enemy units, which are measured from the rule's models (as ends_move, D-152).
bool either_trigger(RecordTrigger t) {
    return t == RecordTrigger::SetUp || t == RecordTrigger::SelectedToMove || t == RecordTrigger::TestTaken ||
           t == RecordTrigger::DeclaresCharge || t == RecordTrigger::EndsChargeMove ||
           t == RecordTrigger::SelectsChargeTargets;  // M174 (D-187, TG1)
}

// M159 (D-165, own decision): the triggers that fire while another unit's move or charge is under way (09.02's move
// type selected, 11.02's declaration, 11.04's Charge move, a test taken in a move's After Moving step): a rule's move
// there would be nested in it, which waits for a rule that needs one.
bool mid_move_trigger(RecordTrigger t) {
    return t == RecordTrigger::SelectedToMove || t == RecordTrigger::DeclaresCharge ||
           t == RecordTrigger::EndsChargeMove || t == RecordTrigger::TestTaken ||
           t == RecordTrigger::SelectsChargeTargets;  // M174 (D-187, TG1)
}

// M160 (D-166, own decision): the triggers that fire while no unit is moving, charging, shooting, fighting or being
// attacked: a battle round's, a turn's or a phase's start or end, 08.04's Command Abilities step and the start of the
// Move Units step (app 09.02.03).
bool between_activations_trigger(RecordTrigger t) {
    return t == RecordTrigger::StartOfBattleRound || t == RecordTrigger::StartOfTurn || t == RecordTrigger::EndOfTurn ||
           t == RecordTrigger::StartOfPhase || t == RecordTrigger::EndOfPhase || t == RecordTrigger::CommandPhase ||
           t == RecordTrigger::ReinforcementsStep;
}

void check_no_nested_move(const RecordEffect& e, const RecordOn& o, const std::string& where) {
    const bool move = std::any_of(e.steps.begin(), e.steps.end(),
                                  [](const RecordStep& x) { return std::holds_alternative<RecordMoveStep>(x); });
    if (move && std::any_of(o.on.begin(), o.on.end(), mid_move_trigger)) {
        fail(where, "D-165 (own decision): a selected_to_move, declares_charge, ends_charge_move or test_taken rule has "
                    "no move step (another move or charge is under way)");
    }
    // M160 (D-166, own decision): a unit is removed from the battlefield into Strategic Reserves only between units'
    // activations (no move, charge, shooting, fight or attack under way that would still read it).
    const bool removed = std::any_of(e.steps.begin(), e.steps.end(),
                                     [](const RecordStep& x) { return std::holds_alternative<RecordToReserves>(x); });
    if (removed && !std::all_of(o.on.begin(), o.on.end(), between_activations_trigger)) {
        fail(where, "D-166 (own decision): a rule removes units into Strategic Reserves only between units' activations "
                    "(start_of_battle_round, start_of_turn, end_of_turn, start_of_phase, end_of_phase, command_phase or "
                    "reinforcements_step)");
    }
}

// M208 (D-238): `charge`: an ends_any_move trigger's list names a Charge move too (Tripwires).
std::vector<MoveType> moves_of(const Json& m, const std::string& where, bool charge = false) {
    if (!m.is_array() || m.empty()) fail(where, "D-152: \"moves\" lists \"normal\", \"advance\" or \"fall_back\"");
    std::vector<MoveType> out;
    for (const Json& x : m) {
        if (x == "normal") {
            out.push_back(MoveType::Normal);
        } else if (x == "advance") {
            out.push_back(MoveType::Advance);
        } else if (x == "fall_back") {
            out.push_back(MoveType::FallBack);
        } else if (charge && x == "charge") {
            out.push_back(MoveType::Charge);
        } else {
            fail(where, "D-152: a move is \"normal\", \"advance\" or \"fall_back\", not " + x.dump());
        }
    }
    return out;
}

RecordOn on_of(const Json& w, const std::string& where, bool stratagem = false) {
    if (std::optional<RecordOn> x = m203_on(w, where, stratagem)) return std::move(*x);  // D-233
    only_keys(w,
              {"on", "phase", "player", "round", "from_round", "to_round", "rule", "units", "if", "moves", "victim", "how",
               "tests", "by", "bearer",
               "one_or_more", "weapons", "by_enemy", "hit_with", "holders"},
              where);
    RecordOn o;
    const Json& on = w.at("on");
    if (on.is_array()) {
        if (on.empty()) fail(where, "D-150: \"on\" lists one or more triggers");
        for (const Json& t : on) o.on.push_back(trigger_of(t, where));
    } else {
        o.on.push_back(trigger_of(on, where));
    }
    if (w.contains("phase")) {
        if (w.at("phase").is_array()) {
            // M149 (D-151): a list of phases (any of them: "Your opponent's Shooting phase or the Fight phase").
            if (w.at("phase").size() < 2) fail(where, "D-151: a list of phases has two or more");
            for (const Json& p : w.at("phase")) {
                RecordPlayer player = RecordPlayer::Any;
                if (p.is_object()) {
                    // M168 (D-174, Codex on PR 125): {"phase": phase, "player": "self" or "opponent"}.
                    only_keys(p, {"phase", "player"}, where + " phase");
                    const Json& who = p.at("player");
                    if (who == "self") {
                        player = RecordPlayer::Self;
                    } else if (who == "opponent") {
                        player = RecordPlayer::Opponent;
                    } else {
                        fail(where, "D-174: a listed phase's player is \"self\" or \"opponent\", not " + who.dump());
                    }
                    o.phases.push_back(phase_of(p.at("phase"), where));
                } else {
                    o.phases.push_back(phase_of(p, where));
                }
                o.phase_players.push_back(player);
            }
            if (w.contains("player") && std::any_of(o.phase_players.begin(), o.phase_players.end(),
                                                    [](RecordPlayer x) { return x != RecordPlayer::Any; })) {
                fail(where, "D-174: a listed phase's player or the WHEN's, not both");
            }
        } else {
            o.phase = phase_of(w.at("phase"), where);
        }
    }
    if (w.contains("player")) {
        const Json& p = w.at("player");
        if (p == "self") {
            o.player = RecordPlayer::Self;
        } else if (p == "opponent") {
            o.player = RecordPlayer::Opponent;
        } else if (p != "any") {
            fail(where, "D-150: a player is \"self\", \"opponent\" or \"any\", not " + p.dump());
        }
    }
    const bool phased = has_trigger(o, RecordTrigger::StartOfPhase) || has_trigger(o, RecordTrigger::EndOfPhase);
    if (phased && o.phase == RecordPhase::Any && o.phases.empty()) fail(where, "D-150: a phase's start or end names the phase");
    if (has_trigger(o, RecordTrigger::CommandPhase) && w.contains("phase")) {
        fail(where, "D-150: \"command_phase\" is the Command phase's");
    }
    if (w.contains("round")) {
        if (!has_trigger(o, RecordTrigger::StartOfBattleRound)) fail(where, "D-150: \"round\" goes with start_of_battle_round");
        o.round = integer(w.at("round"), "round", where);
        if (o.round < 1) fail(where, "D-150: a battle round is 1 or more");
    }
    // M168b (D-175): a battle round from or up to (any trigger).
    if (w.contains("from_round")) o.from_round = positive(w, "from_round", where);
    if (w.contains("to_round")) o.to_round = positive(w, "to_round", where);
    if (o.to_round != 0 && o.from_round > o.to_round) fail(where, "D-175: \"from_round\" is at most \"to_round\"");
    if (has_trigger(o, RecordTrigger::RuleUsed) != w.contains("rule")) {
        fail(where, "D-150: \"rule\" goes with rule_used, which names it");
    }
    if (w.contains("rule")) o.rule = text(w, "rule", where);
    // M149 (D-151): a stratagem's WHEN may name its trigger's unit (selected to shoot, targets selected), and a
    // stratagem_targets rule the targeted unit (measured from the rule's models).
    // M159 (D-165): and every trigger about a unit.
    const bool unit_named = has_trigger(o, RecordTrigger::RuleUsed) || has_trigger(o, RecordTrigger::SelectedToShoot) ||
                            has_trigger(o, RecordTrigger::SelectedToFight) ||
                            has_trigger(o, RecordTrigger::TargetsSelected) ||
                            has_trigger(o, RecordTrigger::StratagemTargets) ||
                            has_trigger(o, RecordTrigger::EndsMove) ||  // M150 (D-152): the unit that ended its move
                            has_trigger(o, RecordTrigger::HasShot) ||
                            std::any_of(o.on.begin(), o.on.end(), [](RecordTrigger t) {
                                return t >= RecordTrigger::HasFought && t != RecordTrigger::ReinforcementsStep &&
                                       t != RecordTrigger::PileInStep && t != RecordTrigger::OpponentGainsCp;
                            });
    if (w.contains("units") && w.at("units") == "self") {
        // M164 (D-170): the rule's own unit, an ends_move rule's (not a stratagem's).
        if (stratagem || o.on != std::vector<RecordTrigger>{RecordTrigger::EndsMove}) {
            fail(where, "D-170: \"units\": \"self\" is an ends_move rule's (its own unit ended the move)");
        }
        o.self = true;
        o.units = RecordUnitFilter{};
        o.units->friendly = true;
    }
    // M165 (D-171): a rule's Command phase trigger may name the units it is made for, each as that unit's rule
    // ("In your Command phase, each HARVESTER unit from your army can ...": Feed the Swarm).
    // M175 (D-191, F6): or its end_of_phase trigger, of units in a state ("At the end of your Movement phase, if a
    // friendly PHOBOS unit is hidden, that unit's attacks can ...": Vanguard Ambushers).
    const bool each_unit = !stratagem && w.contains("units") &&
                           (o.on == std::vector<RecordTrigger>{RecordTrigger::CommandPhase} ||
                            o.on == std::vector<RecordTrigger>{RecordTrigger::EndOfPhase});
    if (has_trigger(o, RecordTrigger::Destroyed) != w.contains("units") && !(w.contains("units") && (unit_named || each_unit))) {
        fail(where, "D-150: \"units\" names the destroyed unit (destroyed) or the rule's user (rule_used)");
    }
    const bool either = std::any_of(o.on.begin(), o.on.end(), either_trigger);
    if (w.contains("units") && !o.self) {
        // M150 (D-152): an ends_move rule's "within_in" is measured from the rule's models. M159 (D-165): so is a
        // destroyed rule's (to the destroyed unit's last model, 05.04.06) and an enemy unit's of set_up, selected_to_move
        // and test_taken; a destroyed rule's may name its own selection ("own": "this model's victim", W4).
        // M181 (D-198, F2): and a targeted rule's friendly units ("When an enemy unit targets a friendly ... VEHICLE unit
        // within 6\" of this unit": Adept of the Omnissiah).
        // M206 (D-236): and a model_destroyed rule's friendly units, to where the model was ("if a friendly ... VEHICLE
        // model is destroyed within 12\" of this model": Vengeance for the Omnissiah).
        const bool measured = has_trigger(o, RecordTrigger::StratagemTargets) || has_trigger(o, RecordTrigger::EndsMove) ||
                              (!stratagem && (has_trigger(o, RecordTrigger::Destroyed) || either ||
                                              o.on == std::vector<RecordTrigger>{RecordTrigger::Targeted} ||
                                              o.on == std::vector<RecordTrigger>{RecordTrigger::ModelDestroyed}));
        o.units = owned_filter(w.at("units"), where + " units", measured,
                               !stratagem && has_trigger(o, RecordTrigger::Destroyed));
        const bool end_of_phase = o.on == std::vector<RecordTrigger>{RecordTrigger::EndOfPhase};
        if (each_unit && (o.units->friendly != std::optional<bool>(true) || (o.units->reads_state() && !end_of_phase) ||
                          !o.units->selected.empty() || o.units->within_in != 0 || o.units->visible ||
                          o.units->engaged || o.units->wholly_within_in != 0)) {
            fail(where, "D-171: a command_phase rule's \"units\" are its own side's units of keywords (\"side\": "
                        "\"friendly\"), each making the rule (M175, D-191: an end_of_phase rule's, of their state too)");
        }
        if (either && o.units->friendly != std::optional<bool>(false) &&
            (o.units->within_in != 0 || o.units->visible || o.units->engaged || o.units->wholly_within_in != 0 ||
             o.units->disembarked_from)) {
            fail(where, "D-165 (own decision): a set_up, selected_to_move, test_taken, declares_charge or "
                        "ends_charge_move trigger about the rule's own unit (or its army's) measures nothing; one about "
                        "enemy units (\"side\": \"enemy\") is measured from the rule's models");
        }
        // D-233: M203's measured parts only where the WHEN is measured from a unit: a stratagem's WHEN is read by its
        // keywords and state (faction_when_problem), and a destroyed rule's is measured to the last model, never wholly.
        if ((stratagem && (o.units->wholly_within_in != 0 || o.units->disembarked_from)) ||
            (has_trigger(o, RecordTrigger::Destroyed) && o.units->wholly_within_in != 0)) {
            fail(where, "D-233: a stratagem's WHEN measures no \"wholly_within_in\" or \"disembarked_from\", and a "
                        "destroyed trigger's \"units\" no \"wholly_within_in\" (never a destroyed unit's last model)");
        }
    }
    if (w.contains("if") && w.at("if").is_object() && w.at("if").contains("unit")) {
        // M164 (D-170): "if": {"unit": filter}: the rule's unit is of that filter when the trigger fires ("if this unit
        // is being led", "if this unit contains Fabius Bile", "if this unit destroyed an enemy unit this phase"); beside
        // another condition of the trigger's.
        o.unit_if = unit_filter(w.at("if").at("unit"), where + " if unit", false);
        if (o.unit_if->friendly || !o.unit_if->selected.empty() || o.unit_if->within_in != 0) {
            fail(where, "D-170: \"if\": {\"unit\": ...} reads the rule's own unit (no side, selection or range)");
        }
    }
    const Json if_rest = [&] {
        Json c = w.contains("if") ? w.at("if") : Json();
        if (c.is_object()) c.erase("unit");
        return c;
    }();
    if (w.contains("if") && !(if_rest.is_object() && if_rest.empty())) {
        const Json& c = if_rest;
        if (c == Json{{"wounded", true}}) {
            o.wounded = true;
        } else if (c == Json{{"psychic", true}}) {
            // M168 (D-174): "when a Psychic Attack is allocated to the bearer" (Null Nodules).
            if (o.on != std::vector<RecordTrigger>{RecordTrigger::AttackAllocated}) {
                fail(where, "D-174: \"psychic\" is an attack_allocated trigger's (the allocated attack is psychic)");
            }
            o.psychic_attack = true;
        } else if (c.is_object() && c.size() == 1 && c.contains("targets")) {
            // M168b (D-175): "when an enemy unit makes a ranged attack that targets a friendly ... unit within 3\" of
            // this model" (Guns Blazing).
            if (o.on != std::vector<RecordTrigger>{RecordTrigger::HasShot} || !o.units ||
                o.units->friendly != std::optional<bool>(false)) {
                fail(where, "D-175: \"targets\" is the has_shot trigger's of an enemy unit (\"units\": {\"side\": \"enemy\"})");
            }
            o.targets = unit_filter(c.at("targets"), where + " targets", true);
        } else if (c == Json{{"embarked", true}}) {
            // M174b (D-189, TP2): "if this unit is embarked within a TRANSPORT unit" (Damocles-Class Uplink): the rule's
            // unit, embarked, is heard (a phase's or a turn's moment).
            if (o.units || o.on.size() != 1 ||
                (o.on.front() != RecordTrigger::StartOfPhase && o.on.front() != RecordTrigger::EndOfPhase)) {
                fail(where, "D-189: \"embarked\" is the rule's own unit's, at the start or end of a phase");
            }
            o.embarked = true;
        } else if (c.is_object() && c.size() == 1 && c.contains("transport")) {
            // M207 (D-237): "each time a friendly ... unit disembarks from a Transport within 6\" of this model"
            // (Mechanised Spearhead): heard by the rule's unit, about the unit set up.
            only_keys(c.at("transport"), {"within_in"}, where + " transport");
            if (stratagem || o.on != std::vector<RecordTrigger>{RecordTrigger::SetUp} || !w.contains("how") ||
                w.at("how") != Json::array({"disembark"}) || !o.units ||
                o.units->friendly != std::optional<bool>(true) || o.units->within_in != 0) {
                fail(where, "D-237: \"transport\" is a rule's set_up trigger's (\"how\": [\"disembark\"]) of friendly units "
                            "(\"units\": {\"side\": \"friendly\"})");
            }
            o.transport_within_in = positive(c.at("transport"), "within_in", where + " transport");
        } else if (c == Json{{"fell_back_from", true}}) {
            o.fell_back_from = true;  // M179 (D-196, F2): checked with "moves" below
        } else if (c == Json{{"unengaged", true}}) {
            o.unengaged = true;  // M150 (D-152): "if this unit is not within Engagement Range of one or more enemy units"
        } else if (c == Json{{"on_battlefield", true}}) {
            // Codex on PR 121 (D-170): "if this unit is on the battlefield (or any TRANSPORT it is embarked within is)".
            if (!has_trigger(o, RecordTrigger::Deployed)) fail(where, "D-170: \"on_battlefield\" is a deployed trigger's");
            o.on_battlefield = true;
        } else if (c == Json{{"destroyed", "self"}}) {
            // M181 (D-198, F9): "when an enemy unit has fought, if this model was destroyed by those attacks" (Death
            // Vision of Sanguinius): heard by its destroyed model, about that enemy unit.
            if (stratagem || o.on != std::vector<RecordTrigger>{RecordTrigger::HasFought} || !o.units ||
                o.units->friendly != std::optional<bool>(false) || o.units->reads_state() || o.units->within_in != 0) {
                fail(where, "D-198: \"destroyed\": \"self\" is a rule's has_fought trigger of an enemy unit (\"units\": "
                            "{\"side\": \"enemy\"})");
            }
            o.destroyed_self = true;
        } else if (c.is_object() && c.size() == 1 && c.contains("destroyed")) {
            // M159 (D-165): "if those attacks destroyed one or more enemy units (CHARACTER models)".
            if (!has_trigger(o, RecordTrigger::HasShot) && !has_trigger(o, RecordTrigger::HasFought)) {
                fail(where, "D-165: \"destroyed\" is a has_shot or has_fought trigger's (those attacks)");
            }
            const Json& d = c.at("destroyed");
            if (!d.is_object() || d.size() != 1 || (!d.contains("units") && !d.contains("models"))) {
                fail(where, "D-165: \"destroyed\" names its \"units\" or \"models\" (a filter of keywords)");
            }
            const bool models = d.contains("models");
            Json filter = d.at(models ? "models" : "units");
            if (!models && filter.is_object() && filter.contains("within_in")) {
                // M179 (D-196, F3): "destroyed a friendly DARK ANGELS unit within 6\" of this unit".
                o.destroyed_within_in = integer(filter.at("within_in"), "within_in", where);
                if (o.destroyed_within_in < 1) fail(where, "D-151: a range is at least 1\"");
                filter.erase("within_in");
            }
            RecordUnitFilter f = unit_filter(filter, where + " destroyed", false, models);
            if (f.friendly || f.reads_state() || !f.selected.empty()) {
                fail(where, "D-165: the enemy units or models destroyed are of keywords (no side, state or selection)");
            }
            (models ? o.destroyed_models : o.destroyed_units) = std::move(f);
        } else if (c.is_object() && c.contains("passed")) {
            // M159 (D-165): a test's outcome: test_taken's (T10), or the used rule's own test (rule_used: T11, C10).
            only_keys(c, {"passed", "result_at_least", "option"}, where + " if");
            if (!c.at("passed").is_boolean()) fail(where, "D-165: \"passed\" is true or false");
            o.passed = c.at("passed").get<bool>();
            if (!has_trigger(o, RecordTrigger::TestTaken) && !has_trigger(o, RecordTrigger::RuleUsed)) {
                fail(where, "D-165: \"passed\" is a test_taken or rule_used trigger's");
            }
            if (c.contains("option")) {
                // M162 (D-168, T11): the used rule's choice was this option (1-based).
                if (!has_trigger(o, RecordTrigger::RuleUsed)) fail(where, "D-168: \"option\" is a rule_used trigger's");
                o.option = static_cast<std::uint32_t>(positive(c, "option", where));
            }
            if (c.contains("result_at_least")) {
                if (!has_trigger(o, RecordTrigger::RuleUsed) || !*o.passed) {
                    fail(where, "D-165 (own decision): \"result_at_least\" is a passed test's, the rule_used trigger's");
                }
                o.result_at_least = positive(c, "result_at_least", where);
            }
        } else {
            fail(where, "D-150: the condition read is {\"wounded\": true} (M150: or {\"unengaged\": true}; M159: "
                        "{\"destroyed\": ...} or {\"passed\": ...}; D-170: {\"on_battlefield\": true})");
        }
    }
    if (w.contains("moves")) {
        // M150 (D-152): the moves an ends_move trigger is about. M159 (D-165): and a selected_to_move trigger.
        if (!has_trigger(o, RecordTrigger::EndsMove) && !has_trigger(o, RecordTrigger::SelectedToMove)) {
            fail(where, "D-152: \"moves\" goes with ends_move (M159: or selected_to_move)");
        }
        o.moves = moves_of(w.at("moves"), where);
    }
    if (o.fell_back_from && (o.on != std::vector<RecordTrigger>{RecordTrigger::EndsMove} ||
                             o.moves != std::vector<MoveType>{MoveType::FallBack} || !o.units ||
                             o.units->friendly != std::optional<bool>(false))) {
        // M179 (D-196, F2): "when an enemy unit that was engaged with this unit ends a fall-back move".
        fail(where, "D-196: \"fell_back_from\" is an ends_move trigger's about an enemy unit's Fall Back move "
                    "(\"moves\": [\"fall_back\"], \"units\": {\"side\": \"enemy\", ...})");
    }
    if (has_trigger(o, RecordTrigger::EndsMove) && (!w.contains("units") || o.phase != RecordPhase::Movement)) {
        fail(where, "D-152 (own decision): an ends_move trigger is the Movement phase's (\"phase\": \"movement\") and "
                    "names the unit that ends its move (\"units\")");
    }
    // M159 (D-165): the triggers' own keys.
    if (w.contains("victim")) {
        const bool model = has_trigger(o, RecordTrigger::DestroysModel);
        if (!model && !has_trigger(o, RecordTrigger::DestroysUnit)) fail(where, "D-165: \"victim\" is a destroys trigger's");
        o.victim = unit_filter(w.at("victim"), where + " victim", false, model);
        if (o.victim->friendly || o.victim->reads_state() || !o.victim->selected.empty()) {
            fail(where, "D-165 (own decision): a victim is an enemy unit or model of keywords (no side, state or selection)");
        }
    }
    if (w.contains("hit_with")) {
        // M181 (D-198, F4): "if this model scored a hit with its Jindarii tox-cycler" (Tox-cycler).
        if (stratagem || o.on != std::vector<RecordTrigger>{RecordTrigger::HasShot}) {
            fail(where, "D-198: \"hit_with\" is a rule's has_shot trigger's (its models scored a hit with the weapon)");
        }
        o.hit_with = names_of(w, "hit_with", where);
    }
    if (w.contains("weapons")) {  // M168 (D-174)
        if (o.on != std::vector<RecordTrigger>{RecordTrigger::DestroysModel}) {
            fail(where, "D-174: \"weapons\" is a destroys_model trigger's (the destroying attack's weapon)");
        }
        o.weapons = names_of(w, "weapons", where);
    }
    if (w.contains("how")) {
        if (!has_trigger(o, RecordTrigger::SetUp)) fail(where, "D-165: \"how\" is a set_up trigger's");
        const Json& h = w.at("how");
        if (!h.is_array() || h.empty()) fail(where, "D-165: \"how\" lists \"reserves\", \"deep_strike\" or \"disembark\"");
        for (const Json& x : h) {
            if (x == "reserves") {
                o.how.push_back(RecordSetUp::Reserves);
            } else if (x == "deep_strike") {
                o.how.push_back(RecordSetUp::DeepStrike);
            } else if (x == "disembark") {
                o.how.push_back(RecordSetUp::Disembark);
            } else {
                fail(where, "D-165: a set-up is \"reserves\", \"deep_strike\" or \"disembark\", not " + x.dump());
            }
        }
    }
    if (w.contains("tests")) {
        if (!has_trigger(o, RecordTrigger::TestTaken)) fail(where, "D-165: \"tests\" is a test_taken trigger's");
        const Json& t = w.at("tests");
        if (t != "battle_shock" && t != "leadership") fail(where, "D-165: \"tests\" is \"battle_shock\" or \"leadership\"");
        o.battle_shock_tests = t == "battle_shock";
    }
    if (w.contains("by_enemy")) {
        // M176 (D-192, F9): "is destroyed by an enemy unit": a stratagem's destroyed WHEN only.
        if (w.at("by_enemy") != true) fail(where, "D-192: \"by_enemy\" is true or absent");
        if (!stratagem || o.on != std::vector<RecordTrigger>{RecordTrigger::Destroyed}) {
            fail(where, "D-192: \"by_enemy\" is a stratagem's destroyed WHEN's");
        }
        o.by_enemy = true;
    }
    if (w.contains("holders")) {
        // M202 (D-232, OR1): an army rule heard by each unit of its side of the filter, as that unit's own rule.
        if (stratagem) fail(where, "D-232: a stratagem's WHEN has no \"holders\"");
        o.holders = unit_filter(w.at("holders"), where + " holders");
        if (o.holders->friendly || !o.holders->selected.empty()) {
            fail(where, "D-232: \"holders\" is a filter of the rule's own side's units (no side or selection)");
        }
    }
    if (w.contains("one_or_more")) {
        // M166 (D-172): one use however many of the side's units hold the rule.
        if (w.at("one_or_more") != true) fail(where, "D-172: \"one_or_more\" is true or absent");
        if (stratagem) fail(where, "D-172: a stratagem's WHEN has no \"one_or_more\"");
        o.one_or_more = true;
    }
    if (w.contains("bearer")) {
        if (!has_trigger(o, RecordTrigger::HasShot) && !has_trigger(o, RecordTrigger::HasFought)) {
            fail(where, "D-169: \"bearer\" is a has_shot or has_fought trigger's");
        }
        if (!w.at("bearer").is_boolean() || !w.at("bearer").get<bool>()) fail(where, "D-169: \"bearer\" is true or absent");
        if (stratagem) fail(where, "D-169: a stratagem's WHEN has no bearer");
        o.bearer = true;
    }
    if (w.contains("by")) {
        if (!has_trigger(o, RecordTrigger::Targeted)) fail(where, "D-165: \"by\" is a targeted trigger's");
        o.by = unit_filter(w.at("by"), where + " by", !stratagem);
        if (o.by->friendly) fail(where, "D-165: \"by\" is the attacking unit's (an enemy unit: no side)");
    }
    if (has_trigger(o, RecordTrigger::SelectedToMove) && o.phase != RecordPhase::Any && o.phase != RecordPhase::Movement) {
        fail(where, "D-165: a unit is selected to move in the Movement phase (09.02)");
    }
    if (stratagem && ((o.victim && !has_trigger(o, RecordTrigger::DestroysUnit)) || o.by || o.destroyed_units ||
                      o.destroyed_models || o.result_at_least != 0 ||
                      (o.passed && !has_trigger(o, RecordTrigger::TestTaken)))) {
        // M159 (D-165, own decision): a stratagem's WHEN reads its unit, moves, a set-up's kind and a test's outcome.
        // M162 (D-168): and a destroys_unit WHEN's victim ("just after a unit from your army destroys a CHARACTER unit").
        fail(where, "D-165 (own decision): a stratagem's WHEN names no victim (M162: but a destroys_unit WHEN's), \"by\", "
                    "\"destroyed\" or rule's test (they wait for a stratagem that needs one)");
    }
    if (o.on.size() > 1) {
        const bool selected = std::all_of(o.on.begin(), o.on.end(), [](RecordTrigger t) {
            return t == RecordTrigger::SelectedToShoot || t == RecordTrigger::SelectedToFight;
        });
        const bool attacked = std::all_of(o.on.begin(), o.on.end(), [](RecordTrigger t) {
            return t == RecordTrigger::HasShot || t == RecordTrigger::HasFought;
        });
        // M162 (D-168): "each time you set up or select a unit to move" (Twisted Doctrine), a rule's only.
        const bool moving = !stratagem && std::all_of(o.on.begin(), o.on.end(), [](RecordTrigger t) {
            return t == RecordTrigger::SelectedToMove || t == RecordTrigger::SetUp;
        });
        // M166 (D-172): "when this unit is selected to fight or when an enemy unit targets this unit" (Adaptive
        // Instincts), a rule's only.
        const bool fighting = !stratagem && std::all_of(o.on.begin(), o.on.end(), [](RecordTrigger t) {
            return t == RecordTrigger::SelectedToFight || t == RecordTrigger::Targeted;
        });
        // M174b (D-189, MV3): "when a friendly DREADNOUGHT unit is selected to move or declares a charge" (Unstoppable
        // Advance), a stratagem's too.
        const bool advancing = std::all_of(o.on.begin(), o.on.end(), [](RecordTrigger t) {
            return t == RecordTrigger::SelectedToMove || t == RecordTrigger::DeclaresCharge;
        });
        // M181 (D-198, F1): "just before a friendly unit Piles In or Consolidates" (DEVOUT PUSH), a stratagem's.
        const bool fight_moving = stratagem && std::all_of(o.on.begin(), o.on.end(), [](RecordTrigger t) {
            return t == RecordTrigger::PileInStep || t == RecordTrigger::ConsolidateStep;
        });
        if (!selected && !attacked && !moving && !fighting && !advancing && !fight_moving) {
            fail(where, "D-150 (own decision): a list of triggers is selected_to_shoot and selected_to_fight (M159: or "
                        "has_shot and has_fought; M162: or a rule's selected_to_move and set_up; M166: or a rule's "
                        "selected_to_fight and targeted; M174b: or selected_to_move and declares_charge; M181: or a "
                        "stratagem's pile_in_step and consolidate_step)");
        }
    }
    return o;
}

RecordUnits units_of(const Json& j, RecordUnitFilter& filter, const std::string& where) {
    if (j == "selected") return RecordUnits::Selected;
    if (j == "subject") return RecordUnits::Subject;
    if (j == "trigger") return RecordUnits::Trigger;  // M159 (D-165)
    // M159 (D-165, K2): a step's filter is measured from the rule's unit (or the trigger's: "from"), and may name its own
    // selection ("own").
    filter = owned_filter(j, where, true, true);
    return RecordUnits::Filter;
}

// M159 (D-165): a step's "from": "trigger" (its filter measured from the trigger's unit).
RecordFrom from_of(const Json& b, const std::string& at) {
    if (!b.is_object() || !b.contains("from")) return RecordFrom::Rule;
    if (b.at("from") == "unit") return RecordFrom::Unit;  // M167 (D-173 section 11)
    if (b.at("from") == "victim") return RecordFrom::Victim;  // M168 (D-174): a destroys_unit trigger's victim
    // M174b (D-189, TP2): the TRANSPORT the rule's unit is embarked within ("within 6\" of that TRANSPORT unit").
    if (b.at("from") == "transport") return RecordFrom::Transport;
    // M181 (D-198, F5): each unit the effect's select step selected ("each other enemy unit within 6\" of the target
    // unit": Thundershock).
    if (b.at("from") == "selected") return RecordFrom::Selected;
    if (b.at("from") != "trigger") {
        fail(at, "D-165: \"from\" is \"trigger\", \"unit\" or \"victim\" (D-173, D-174; D-189: \"transport\"; absent: "
                 "the rule's own models)");
    }
    return RecordFrom::Trigger;
}

// M159 (D-165): a filter measured from a unit needs a measure ("from" goes with one).
void check_from(RecordFrom from, RecordUnits units, const RecordUnitFilter& f, const std::string& at) {
    if (from == RecordFrom::Rule) return;
    // M203 (D-233; Codex on PR 204): a destroyed unit's last model is measured with "within_in" alone.
    if (from == RecordFrom::Victim && (f.wholly_within_in != 0 || f.disembarked_from)) {
        fail(at, "D-233: \"from\": \"victim\" measures \"within_in\" (not \"wholly_within_in\" or \"disembarked_from\")");
    }
    if (units != RecordUnits::Filter || (f.within_in == 0 && !f.visible && !f.engaged && f.wholly_within_in == 0)) {
        fail(at, from == RecordFrom::Trigger
                     ? "D-165: \"from\": \"trigger\" measures a filter's \"within_in\", \"visible\" or \"engaged\""
                     : "D-173: \"from\": \"unit\" measures a filter's \"within_in\", \"visible\" or \"engaged\"");
    }
}

RecordMortalWounds mortal_wounds_of(const Json& b, const std::string& at, bool each = false) {
    only_keys(b, {"dice", "units", "psychic", "from", "model"}, at);
    RecordMortalWounds m;
    if (!b.contains("dice")) fail(at, "D-150: mortal wounds have \"dice\" (a number or D3, D6, ...)");
    const Json& d = b.at("dice");
    if (d == "counted") {
        m.counted = true;  // M168b (D-175): a retaliation's count
    } else {
        m.amount = d.is_number_integer() ? DiceExpr::fixed(d.get<int>()) : parse_dice_expr(text(b, "dice", at));
        if (m.amount.is_fixed() && m.amount.fixed_value() < 1) fail(at, "D-150: mortal wounds are at least 1");
    }
    if (b.contains("units")) {
        // M159 (D-165, K2): or the trigger's unit, or each unit of a filter.
        m.units = units_of(b.at("units"), m.filter, at);
    } else if (each) {
        m.units = RecordUnits::Each;  // a roll for each unit: the unit rolled for
    }
    m.from = from_of(b, at);
    check_from(m.from, m.units, m.filter, at);
    if (b.contains("psychic")) {
        if (b.at("psychic") != true) fail(at, "D-150: \"psychic\" is true or omitted");
        m.psychic = true;
    }
    if (b.contains("model")) {
        // M168 (D-174): on the rule's own model alone (the subject's: "that PSYKER model").
        if (b.at("model") != true || m.units != RecordUnits::Subject) {
            fail(at, "D-174: \"model\": true puts the mortal wounds on the rule's own model (the subject's, no \"units\")");
        }
        m.model = true;
    }
    return m;
}

// step_of's cases, one per step kind (step_of dispatches on the kind).
RecordStep step_of(const std::string& kind, const Json& b, const std::string& at);

RecordStep test_step(const Json& b, const std::string& at) {
    only_keys(b, {"kind", "units", "modifiers", "fail", "from"}, at);
    RecordTest t;
    const std::string k = text(b, "kind", at);
    if (k != "leadership" && k != "battle_shock") fail(at, "D-150: a test is \"leadership\" or \"battle_shock\"");
    t.battle_shock = k == "battle_shock";
    if (b.contains("units")) t.units = units_of(b.at("units"), t.filter, at + " units");
    if (t.units == RecordUnits::Filter && t.filter.friendly != std::optional<bool>(false)) {
        fail(at, "D-150 (own decision): a test's filter is of enemy units (\"side\": \"enemy\")");
    }
    t.from = from_of(b, at);  // M159 (D-165, K2)
    check_from(t.from, t.units, t.filter, at);
    if (b.contains("modifiers")) {
        for (const Json& m : b.at("modifiers")) {
            only_keys(m, {"add", "subtract", "within", "if"}, at + " modifier");
            RecordTestModifier x;
            if (m.contains("add") == m.contains("subtract")) fail(at, "D-150: a modifier adds or subtracts");
            x.add = m.contains("add") ? integer(m.at("add"), "add", at) : -integer(m.at("subtract"), "subtract", at);
            if (x.add == 0) fail(at, "D-150: a modifier is not 0");
            if (m.contains("within")) {
                const Json& w = m.at("within");
                only_keys(w, {"range", "of"}, at + " within");
                x.within_in = integer(w.at("range"), "range", at);
                if (x.within_in < 1) fail(at, "D-150: a range is at least 1\"");
                if (!w.contains("of")) fail(at, "D-150: \"within\" names the units (\"of\")");
                x.of = unit_filter(w.at("of"), at + " of");
            }
            if (m.contains("if")) {
                // M158 (D-164): the tested unit's state (C10: "subtracting 1 if it is Below Half-strength").
                x.unit_if = unit_filter(m.at("if"), at + " if");
                if (x.unit_if->friendly) fail(at, "D-164: a test modifier's \"if\" is the tested unit's (no side)");
            }
            t.modifiers.push_back(std::move(x));
        }
    }
    if (b.contains("fail")) {
        const Json& f = b.at("fail");
        if (t.battle_shock) fail(at, "D-150: a failed battle-shock test makes the unit battle-shocked (01.07)");
        if (f.is_array() && f.size() == 1 && f[0].is_object() && f[0].size() == 1 && f[0].contains("remain_stationary")) {
            // M179 (D-196, F4): "if that test is failed, that unit must Remain Stationary instead".
            if (f[0].at("remain_stationary") != "trigger" || t.units != RecordUnits::Trigger) {
                fail(at, "D-196: a failed test's \"remain_stationary\" is \"trigger\", the tested unit (\"units\": "
                         "\"trigger\")");
            }
            t.fail_stationary = true;
            return t;
        }
        if (!f.is_array() || f.size() != 1 || !f[0].is_object() || !f[0].contains("mortal_wounds") || f[0].size() != 1) {
            fail(at, "D-150 (own decision): a failed test's outcome is one mortal_wounds block");
        }
        t.fail = mortal_wounds_of(f[0].at("mortal_wounds"), at + " fail");
        if (t.fail->units != RecordUnits::Subject) fail(at, "D-150: a failed test's mortal wounds are the tested unit's");
    }
    return t;
}

RecordStep select_step(const Json& b, const std::string& at) {
    only_keys(b, {"units", "count", "as", "from", "up_to", "once_each", "becomes"}, at);
    RecordSelect x;
    if (b.contains("becomes")) {  // M207 (D-237)
        if (b.at("becomes") != "trigger" && b.at("becomes") != "unit") {
            fail(at, "D-237: \"becomes\" is \"trigger\" or \"unit\"");
        }
        x.becomes = b.at("becomes") == "trigger" ? RecordBecomes::Trigger : RecordBecomes::Unit;
        if (b.contains("count") || b.contains("up_to")) fail(at, "D-237: a unit that \"becomes\" another is one unit");
    }
    // M165 (D-171): "targets": the units the subject's attacks target (in "units", as "hit").
    if (b.contains("once_each")) {  // M164 (D-170)
        if (b.at("once_each") == "named") {  // M168 (D-174)
            if (!b.contains("as")) fail(at, "D-174: a \"named\" \"once_each\" has \"as\"");
            x.once_each_named = true;
        } else if (b.at("once_each") != true) {
            fail(at, "D-170: \"once_each\" is true, \"named\" or omitted");
        }
        x.once_each = true;
    }
    if (!b.contains("units")) fail(at, "D-150: a selection names its units");
    Json units = b.at("units");
    if (units.is_object() && units.contains("hit")) {
        if (units.at("hit") != true) fail(at, "D-150: \"hit\" is true or omitted");
        x.hit = true;
        units.erase("hit");
    }
    if (units.is_object() && units.contains("psychic")) {
        // M159 (D-165, C9): "hit by one or more of those attacks that had the [PSYCHIC] ability".
        if (!x.hit || units.at("psychic") != true) fail(at, "D-165: \"psychic\" is true, with \"hit\"");
        x.psychic = true;
        units.erase("psychic");
    }
    if (units.is_object() && units.contains("targets")) {
        if (x.hit || units.at("targets") != true) fail(at, "D-171: \"targets\" is true or omitted (not with \"hit\")");
        x.targets = true;
        units.erase("targets");
    }
    if (units.is_object() && units.contains("weapons")) {
        // M167 (D-173, G5): "hit by one or more of those attacks made with <weapon>". M181 (D-198, F5): or the units
        // targeted by those attacks ("each time you select a target for this model's thundercoil harpoon": a has_shot
        // trigger's, as the units were targeted).
        if ((!x.hit && !x.targets) || x.psychic) {
            fail(at, "D-173: \"weapons\" goes with \"hit\" (D-198: or \"targets\"; not with \"psychic\")");
        }
        x.weapons = names_of(units, "weapons", at);
        units.erase("weapons");
    }
    if (units.is_object() && units.contains("others")) {
        // M209 (D-239, F2): "the target unit and every other enemy INFANTRY unit within 3\" of that unit".
        if (!x.targets || x.weapons.empty() || !units.contains("within_in")) {
            fail(at, "D-239: \"others\" goes with a named weapon's \"targets\" and \"within_in\"");
        }
        x.others = unit_filter(units.at("others"), at + " others");
        if (x.others->reads_state() || !x.others->selected.empty()) {
            fail(at, "D-239: \"others\" are units of keywords and a side");
        }
        units.erase("others");
    }
    if (units.is_object() && units.contains("destroyer")) {
        // M168 (D-174): the unit that destroyed the trigger's unit.
        if (x.hit || x.targets || units.at("destroyer") != true) {
            fail(at, "D-174: \"destroyer\" is true or omitted (not with \"hit\" or \"targets\")");
        }
        x.destroyer = true;
        units.erase("destroyer");
    }
    if (units.is_object() && units.contains("in_reserves")) {
        // M179 (D-196, F5): units in Strategic Reserves alone (none measured: they are not on the battlefield).
        if (x.hit || x.targets || x.destroyer || units.at("in_reserves") != true) {
            fail(at, "D-196: \"in_reserves\" is true or omitted (not with \"hit\", \"targets\" or \"destroyer\")");
        }
        x.in_reserves = true;
        units.erase("in_reserves");
    }
    for (const char* k : {"charge_targets", "embark"}) {
        // M181b (D-199, F1): one of the trigger's charge targets, eligible to embark within the rule's TRANSPORT.
        if (!units.is_object() || !units.contains(k)) continue;
        if (x.hit || x.targets || x.destroyer || x.in_reserves || units.at(k) != true) {
            fail(at, std::string("D-199: \"") + k +
                         "\" is true or omitted (not with \"hit\", \"targets\", \"destroyer\" or \"in_reserves\")");
        }
        (std::string_view(k) == "charge_targets" ? x.charge_targets : x.embark) = true;
        units.erase(k);
    }
    x.units = owned_filter(units, at + " units", true, true);  // M159 (D-165): "engaged" and "own" too
    if (x.embark && !x.charge_targets && x.units.wholly_within_in == 0) {
        // M209 (D-239, F7): Mount Up!: "one friendly ... unit ... wholly within 6\" of this TRANSPORT".
        fail(at, "D-239: \"embark\" goes with \"charge_targets\" or a \"wholly_within_in\" of the TRANSPORT");
    }
    if ((x.charge_targets || x.embark) && x.units.friendly != std::optional<bool>(true)) {
        fail(at, "D-199: \"charge_targets\" and \"embark\" select friendly units (\"side\": \"friendly\")");
    }
    // M181 (D-198, F5): the units a named weapon targeted "and each other enemy unit within 6\" of the target unit",
    // measured from each target as it was when targeted; the other trigger-given selections are not measured.
    const bool measured = x.units.within_in > 0 || x.units.visible || x.units.engaged || x.units.wholly_within_in > 0;
    if (measured && (x.hit || x.targets || x.destroyer || x.units.moved_over) &&
        !(x.targets && !x.weapons.empty() && !x.units.visible && !x.units.engaged && x.units.wholly_within_in == 0)) {
        fail(at, "D-198: a selection of the units hit, targeted, destroying or moved over is not measured (only a "
                 "named weapon's targets take \"within_in\": the units within that distance of one as it was "
                 "targeted)");
    }
    if (x.in_reserves && (measured || x.units.reads_state())) {
        fail(at, "D-196: a unit in Strategic Reserves is selected by keywords (not by range, visibility or state)");
    }
    x.from = from_of(b, at);
    if (x.from == RecordFrom::Selected) fail(at, "D-198: \"from\": \"selected\" is a later step's (a selection is made)");
    if (x.from != RecordFrom::Rule && (x.hit || !measured)) {  // D-233: "wholly_within_in" measures too
        fail(at, std::string(x.from == RecordFrom::Trigger ? "D-165: \"from\": \"trigger\"" : "D-173: \"from\": \"unit\"") +
                     " measures a selection's \"within_in\", \"visible\" or \"engaged\"");
    }
    if (!x.hit && x.units.friendly == std::nullopt) fail(at, "D-150: a selection names the side of its units");
    if (x.targets && x.units.friendly != std::optional<bool>(false)) {
        fail(at, "D-171: the units the subject's attacks target are enemy units (\"side\": \"enemy\")");
    }
    if (b.contains("count") && b.at("count").is_object()) {
        // M163 (D-169): by the battle size (25.03: Incursion and Strike Force).
        only_keys(b.at("count"), {"incursion", "strike_force"}, at + " count");
        x.count = positive(b.at("count"), "incursion", at + " count");
        x.count_strike_force = positive(b.at("count"), "strike_force", at + " count");
    } else if (b.contains("count") && b.at("count") == "all") {
        // M176 (D-192, F5): every unit of the filter, without a decision ("Visible enemy units within 6\" of your unit").
        // M181 (D-198, F5): or every unit a named weapon's attacks targeted.
        if (x.hit || (x.targets && x.weapons.empty()) || x.destroyer || x.once_each || b.contains("up_to")) {
            fail(at, "D-192: \"count\": \"all\" is a filter's every unit (no \"hit\", \"targets\", \"destroyer\", "
                     "\"once_each\" or \"up_to\"; D-198: or the units a named weapon targeted)");
        }
        x.all = true;
    } else if (b.contains("count")) {
        x.count = integer(b.at("count"), "count", at);
    }
    if (x.count < 1) fail(at, "D-150: a selection is of 1 or more units");
    if (b.contains("up_to")) {
        if (b.at("up_to") != true) fail(at, "D-169: \"up_to\" is true or omitted");
        x.up_to = true;
    }
    if (b.contains("as")) x.as = text(b, "as", at);
    return x;
}

// M158 (D-164): a D6's modifiers (C10): +N if the rule's unit is of a filter, or +N per unit of one. M181 (D-198, F9): or
// +N if the rule's model was engaged with a unit of a filter where it was destroyed ("if_engaged_with").
std::vector<RecordRollModifier> roll_modifiers_of(const Json& ms, const std::string& at) {
    std::vector<RecordRollModifier> out;
    if (!ms.is_array() || ms.empty()) fail(at, "D-164: \"modifiers\" is a non-empty list");
    for (const Json& m : ms) {
        only_keys(m, {"add", "if", "per", "if_engaged_with", "near_models"}, at + " modifier");
        RecordRollModifier r;
        r.add = positive(m, "add", at);
        if (static_cast<int>(m.contains("if")) + static_cast<int>(m.contains("per")) +
                static_cast<int>(m.contains("if_engaged_with")) + static_cast<int>(m.contains("near_models")) != 1) {
            fail(at, "D-164: a roll's modifier has \"if\" or \"per\" (D-198: or \"if_engaged_with\"; D-239: or "
                     "\"near_models\")");
        }
        if (m.contains("if")) {
            r.if_subject = unit_filter(m.at("if"), at + " if");
            if (r.if_subject->friendly) fail(at, "D-164: a roll modifier's \"if\" is the rule's unit's (no side)");
        } else if (m.contains("per")) {
            r.per = unit_filter(m.at("per"), at + " per");
            if (!r.per->friendly) fail(at, "D-164: \"per\" names its units' side");
        } else if (m.contains("near_models")) {
            // M209 (D-239, F3): "if there are one or more friendly OFFICER models within 6\"".
            const Json& n = m.at("near_models");
            only_keys(n, {"within_in", "models"}, at + " near_models");
            r.near_in = positive(n, "within_in", at + " near_models");
            if (!n.contains("models")) fail(at, "D-239: \"near_models\" names its \"models\"");
            r.near_models = unit_filter(n.at("models"), at + " near_models models", false, true);
            if (r.near_models->friendly || !static_filter(*r.near_models)) {
                fail(at, "D-239: \"near_models\" are friendly models of keywords and types (no side)");
            }
        } else {
            r.engaged_with = unit_filter(m.at("if_engaged_with"), at + " if_engaged_with");
            if (r.engaged_with->friendly != std::optional<bool>(false) || r.engaged_with->reads_state() ||
                r.engaged_with->within_in != 0) {
                fail(at, "D-198: \"if_engaged_with\" names enemy units of keywords (\"side\": \"enemy\")");
            }
        }
        out.push_back(std::move(r));
    }
    return out;
}

RecordStep roll_table_step(const Json& b, const std::string& at) {
    // M149 (D-151): a D6's table of mortal wounds (Fleshy Curse), each face in exactly one row.
    // M159 (D-165, K2, K6): for each unit of "units" (the unit rolled for suffering a row's mortal wounds), a row's
    // mortal wounds on the subject, the selected units or the trigger's unit, and a row of blocks (its option: the
    // effect's parser takes them out of the row's "do" first) or of nothing.
    only_keys(b, {"table", "units", "from", "modifiers"}, at);
    // Built in place: GCC 13's -O3 flags moving a RecordRollStep into the variant (-Wmaybe-uninitialized, a false
    // positive on `cp`), which -Werror makes fatal in a Linux Release build.
    RecordStep step{std::in_place_type<RecordRollStep>};
    RecordRollStep& x = std::get<RecordRollStep>(step);
    if (b.contains("units")) {
        x.units = units_of(b.at("units"), x.filter, at + " units");
        if (x.units == RecordUnits::Subject) fail(at, "D-165: a roll for the subject names no \"units\"");
    }
    x.from = from_of(b, at);
    check_from(x.from, x.units, x.filter, at);
    // M181 (D-198, F9): the D6's modifiers; its row is read for the modified roll (at most 6: "6+"). The review of
    // M181: only a roll for the subject's (a table for each unit reads its rows by the unmodified D6).
    if (b.contains("modifiers")) {
        if (x.units != RecordUnits::Subject) fail(at, "D-198: a table for each unit has no \"modifiers\"");
        x.modifiers = roll_modifiers_of(b.at("modifiers"), at);
    }
    const bool each = x.units != RecordUnits::Subject;
    const Json& t = b.at("table");
    if (!t.is_array() || t.size() < 2) fail(at, "D-151: a table has two or more rows");
    std::array<int, 7> seen{};
    for (const Json& row : t) {
        only_keys(row, {"from", "to", "do", "select"}, at + " row");
        RecordTableRow r;
        if (row.contains("select")) {
            // M168 (D-174): the unit rolled for joins the effect's selection.
            if (row.at("select") != true || !each) fail(at, "D-174: a row's \"select\": true is a roll for each unit's");
            r.select = true;
        }
        r.from = integer(row.at("from"), "from", at);
        r.to = integer(row.at("to"), "to", at);
        if (r.from < 1 || r.to > 6 || r.from > r.to) fail(at, "D-151: a row is a range of a D6's faces");
        for (int f = r.from; f <= r.to; ++f) {
            if (seen[static_cast<std::size_t>(f)]++ != 0) fail(at, "D-151: a face is in one row");
        }
        const Json& d = row.at("do");
        if (!d.is_array() || d.size() > 1 ||
            (d.size() == 1 && (!d[0].is_object() || d[0].size() != 1 || !d[0].contains("mortal_wounds")))) {
            fail(at, "D-151 (own decision): a row's result is one mortal_wounds block (M159: and blocks, or nothing)");
        }
        if (d.size() == 1) {
            r.mortal_wounds = mortal_wounds_of(d[0].at("mortal_wounds"), at + " row", each);
            if (each && r.mortal_wounds->units != RecordUnits::Each) {
                fail(at, "D-165 (own decision): a roll for each unit inflicts its mortal wounds on the unit rolled for");
            }
            if (r.mortal_wounds->units == RecordUnits::Filter) {
                fail(at, "D-165: a row's mortal wounds go to the unit rolled for, the subject, the selected units or "
                         "the trigger's unit");
            }
        }
        x.table.push_back(std::move(r));
    }
    for (int f = 1; f <= 6; ++f) {
        if (seen[static_cast<std::size_t>(f)] == 0) fail(at, "D-151: every face of the D6 is in a row");
    }
    return step;
}

RecordStep heal_step(const Json& b, const std::string& at) {
    // M149 (D-151): app 02.02.04 (heal), app 01.02.03 (return models).
    // M159 (D-165, K3): "dice": "all", "one_model", "models" and "units": "selected".
    only_keys(b, {"dice", "return_models", "one_model", "models", "units", "on", "max", "w_at_most"}, at);
    if ((b.contains("on") || b.contains("max")) && b.value("dice", Json()) != "counted") {
        fail(at, "D-174: a heal's \"on\" and \"max\" go with \"dice\": \"counted\"");
    }
    RecordHeal h;
    if (!b.contains("dice")) fail(at, "D-151: a heal has \"dice\" (a number or D3+1, ...)");
    const Json& d = b.at("dice");
    if (d == "all") {
        h.all = true;
    } else if (d == "mortal_wounds") {
        // M188 (D-214, HL1): as many as the mortal wounds the effect inflicted before it ("regains up to that many").
        h.from_mortal_wounds = true;
    } else if (d == "counted") {
        // M168 (D-174): a retaliation's dice, a wound for each "on"+, at most "max".
        h.counted_on = positive(b, "on", at);
        if (h.counted_on < 2 || h.counted_on > 6) fail(at, "D-150: a D6's success is 2-6");
        if (b.contains("max")) h.max = positive(b, "max", at);
    } else {
        h.amount = d.is_number_integer() ? DiceExpr::fixed(d.get<int>()) : parse_dice_expr(text(b, "dice", at));
        if (h.amount.is_fixed() && h.amount.fixed_value() < 1) fail(at, "D-151: a heal is of 1 or more");
    }
    if (b.contains("return_models")) {
        if (b.at("return_models") != true) fail(at, "D-151: \"return_models\" is true or omitted");
        h.return_models = true;
    }
    if (b.contains("one_model")) {
        if (b.at("one_model") != true) fail(at, "D-165: \"one_model\" is true or omitted");
        h.one_model = true;
    }
    if (b.contains("models")) {
        h.models = unit_filter(b.at("models"), at + " models", false, true);
        // M209 (D-239): their "any_of" too ("Tempestus Scions models": the datasheet's, or the command squad's types).
        if (h.models->friendly || !static_filter(*h.models)) {
            fail(at, "D-165: a heal's \"models\" are of model keywords, types or \"bodyguard\"");
        }
    }
    if (b.contains("units")) {
        if (b.at("units") != "selected") fail(at, "D-165: a heal's \"units\" is \"selected\" (absent: the subject)");
        h.units = RecordUnits::Selected;
    }
    if (h.all && (h.return_models || h.one_model)) {
        fail(at, "D-165: \"all\" lost wounds are regained by each wounded model (no return, no one model)");
    }
    if (h.one_model && h.return_models) fail(at, "D-165: \"one_model\" regains wounds (it returns no model)");
    if (h.from_mortal_wounds && (h.return_models || h.units == RecordUnits::Selected)) {
        fail(at, "D-214: a heal of the mortal wounds inflicted regains wounds of the rule's own unit or model (no return, "
                 "no selected unit)");
    }
    if (b.contains("w_at_most")) {  // M168b (D-175)
        h.w_at_most = positive(b, "w_at_most", at);
        if (!h.return_models) fail(at, "D-175: \"w_at_most\" goes with \"return_models\"");
    }
    return h;
}

RecordStep move_step(const Json& b, const std::string& at) {
    // M150 (D-152): D-147 block 8's "a Normal move of up to X\" or D6\"" (app 03.01.04: the maximum distance).
    // M160 (D-166, M4): D3+3\" too, another distance for a unit of a filter ("instead"), a Fall Back move when its
    // unit is engaged ("engaged": "fall_back") and an end closer to the trigger's unit ("toward": "trigger").
    only_keys(b, {"type", "up_to", "instead", "engaged", "toward", "end"}, at);
    const std::string type = text(b, "type", at);
    if (type != "normal" && type != "fall_back") {
        fail(at, "D-152: the move read is a Normal move (\"type\": \"normal\"; M181b: or \"fall_back\")");
    }
    if (!b.contains("up_to")) fail(at, "D-152: a move has its \"up_to\" (a number or D6)");
    RecordMoveStep m;
    if (type == "fall_back") {
        // M181b (D-199, F3): "this unit can make a fall-back move of up to D6\"" (09.07, its maximum the distance).
        m.fall_back = true;
        if (b.contains("instead") || b.contains("engaged") || b.contains("toward") || b.contains("end") ||
            b.at("up_to") == "M") {
            fail(at, "D-199: a Fall Back move has its \"up_to\" alone (a number, D6 or D3+3)");
        }
    }
    const Json& d = b.at("up_to");
    if (d == "M") {
        // M175 (D-191, F1): "your unit can make a normal move" (up to M, 09.05).
        m.up_to_m = true;
        if (b.contains("instead") || b.contains("toward") || b.contains("end")) {
            fail(at, "D-191 (own decision): a move of up to M has no \"instead\", \"toward\" or \"end\"");
        }
    } else {
        m.up_to = d.is_number_integer() ? DiceExpr::fixed(d.get<int>()) : parse_dice_expr(text(b, "up_to", at));
    }
    if (!m.up_to_m && (m.up_to.is_fixed() ? m.up_to.fixed_value() < 1
                                          : m.up_to != DiceExpr{1, 6, 0} && m.up_to != DiceExpr{1, 3, 3})) {
        fail(at, "D-152: a move is of 1\" or more, or D6\" (M160: or D3+3\"; M175: or \"M\")");
    }
    if (b.contains("instead")) {
        const Json& x = b.at("instead");
        only_keys(x, {"if", "up_to"}, at + " instead");
        if (!x.contains("if")) fail(at, "D-166: \"instead\" names the units it is for (\"if\")");
        m.instead_if = unit_filter(x.at("if"), at + " instead if");
        if (m.instead_if->friendly || m.instead_if->reads_state() || !m.instead_if->selected.empty()) {
            fail(at, "D-166: \"instead\" is for a unit of keywords (\"if it is a MOUNTED unit\")");
        }
        m.instead_up_to = positive(x, "up_to", at + " instead");
    }
    if (b.contains("engaged")) {
        if (b.at("engaged") != "fall_back") fail(at, "D-166: \"engaged\" is \"fall_back\" (a Fall Back move instead)");
        m.fall_back_if_engaged = true;
    }
    if (b.contains("toward")) {
        if (b.at("toward") != "trigger") fail(at, "D-166: \"toward\" is \"trigger\" (the unit its trigger is about)");
        m.toward_trigger = true;
    }
    if (b.contains("end")) {
        // M174b (D-189, MV2): "a Normal move ... it must end that move within range of an objective marker".
        if (b.at("end") != "objective_range") fail(at, "D-189: \"end\" is \"objective_range\"");
        if (m.toward_trigger) fail(at, "D-189: a move ends within range of an objective or closer to the trigger's unit");
        m.end_in_objective_range = true;
    }
    return m;
}

RecordStep redeploy_step(const Json& b, const std::string& at) {
    // M150 (D-152): app 03.02.03.
    only_keys(b, {"units", "up_to", "reserves"}, at);
    RecordRedeploy r;
    if (!b.contains("units")) fail(at, "D-152: a redeploy names its units");
    r.units = unit_filter(b.at("units"), at + " units");
    if (r.units.friendly != std::optional<bool>(true)) fail(at, "D-152: units \"from your army\" (\"side\": \"friendly\")");
    if (b.contains("up_to") && b.at("up_to").is_string()) {
        // M174 (D-187, CN3): "up to D3".
        r.up_to_dice = parse_dice_expr(text(b, "up_to", at));
        if (r.up_to_dice->is_fixed()) fail(at, "D-187: a random \"up_to\" is a dice expression (\"D3\")");
    } else if (b.contains("up_to")) {
        r.up_to = integer(b.at("up_to"), "up_to", at);
    }
    if (r.up_to < 1) fail(at, "D-152: up to 1 or more units");
    if (b.contains("reserves")) {
        if (b.at("reserves") != true) fail(at, "D-152: \"reserves\" is true or omitted");
        r.reserves = true;
    }
    return r;
}

RecordStep roll_options_step(const Json& b, const std::string& at) {
    // M168 (D-174): N D6s, each face's option of the effect's choice holding too (checked with the effect's steps:
    // a choice step comes first); the Warlord's re-roll of one or more of them.
    only_keys(b, {"options", "reroll_if_warlord"}, at);
    RecordStep step{std::in_place_type<RecordRollStep>};
    RecordRollStep& x = std::get<RecordRollStep>(step);
    x.option_dice = positive(b, "options", at);
    if (x.option_dice > 3) fail(at, "D-174 (own decision): a roll of options is of 1-3 dice");
    if (b.contains("reroll_if_warlord")) x.reroll_if_warlord = keywords(b, "reroll_if_warlord", at);
    return step;
}

RecordStep roll_step(const Json& b, const std::string& at) {
    only_keys(b, {"on", "do", "modifiers", "units", "from", "max_successes"}, at);
    RecordStep step{std::in_place_type<RecordRollStep>};  // built in place, as the table's form above
    RecordRollStep& x = std::get<RecordRollStep>(step);
    x.on = integer(b.at("on"), "on", at);
    if (b.contains("max_successes")) {
        // M204 (D-234, AR1): at most N successes, or N by battle size (Creeping Barrage's units shaken).
        const Json& m = b.at("max_successes");
        if (m.is_object()) {
            only_keys(m, {"incursion", "strike_force"}, at + " max_successes");
            x.max_successes = positive(m, "incursion", at);
            x.max_successes_strike_force = positive(m, "strike_force", at);
        } else {
            x.max_successes = positive(b, "max_successes", at);
        }
        const Json& dd = b.at("do");
        if (!b.contains("units") || !dd.is_array() || dd.size() != 1 || dd[0] != Json{{"select", "rolled"}}) {
            fail(at, "D-234: \"max_successes\" is a roll for each unit's (\"units\") whose success selects it");
        }
    }
    if (b.contains("units")) {
        // M159 (D-165, K2): one D6 for each unit of a filter (or the trigger's, or the selected units').
        x.units = units_of(b.at("units"), x.filter, at + " units");
        if (x.units == RecordUnits::Subject) fail(at, "D-165: a roll for the subject names no \"units\"");
    }
    x.from = from_of(b, at);
    check_from(x.from, x.units, x.filter, at);
    if (b.contains("modifiers")) x.modifiers = roll_modifiers_of(b.at("modifiers"), at);
    if (x.on < 2 || x.on > 6) fail(at, "D-150: a D6's success is 2-6");
    const Json& d = b.at("do");
    const bool each = x.units != RecordUnits::Subject;
    if (d.is_array() && d.size() == 1 && d[0].is_object() && d[0].size() == 1 && d[0].contains("mortal_wounds")) {
        // M159 (D-165, K2): a success's mortal wounds (on the unit rolled for, for a roll for each unit).
        x.success = mortal_wounds_of(d[0].at("mortal_wounds"), at + " do", each);
        if (each && x.success->units != RecordUnits::Each) {
            fail(at, "D-165 (own decision): a roll for each unit inflicts its mortal wounds on the unit rolled for");
        }
        if (x.success->units == RecordUnits::Filter) {
            fail(at, "D-165: a success's mortal wounds go to the unit rolled for, the subject, the selected units or "
                     "the trigger's unit");
        }
        return step;
    }
    if (d.is_array() && d.size() == 1 && d[0].is_object() && d[0].size() == 1 && d[0].contains("select") &&
        d[0].at("select") == "rolled") {
        // M168 (D-174): the unit rolled for joins the effect's selection (a later step's "selected").
        if (!each) fail(at, "D-174: a success that selects is a roll for each unit's (\"units\")");
        x.success_select = true;
        return step;
    }
    if (d.is_array() && d.size() == 1 && d[0].is_object() && d[0].size() == 1 && d[0].contains("remain_stationary")) {
        // M160 (D-166, M6): "on a 3+, that enemy unit must Remain Stationary instead" (the trigger's unit).
        if (d[0].at("remain_stationary") != "trigger") {
            fail(at, "D-166: \"remain_stationary\" is \"trigger\" (the unit selected to Fall Back)");
        }
        if (each) fail(at, "D-166: a roll that makes a unit Remain Stationary is one D6 (no \"units\")");
        x.success_stationary = true;
        return step;
    }
    if (!d.is_array() || d.size() != 1 || !d[0].is_object() || d[0].size() != 1 || !d[0].contains("cp") ||
        !d[0].at("cp").is_number_integer()) {
        fail(at, "D-150 (own decision): a roll's success is one cp gain (M159: or one mortal_wounds; M160: or "
                 "remain_stationary)");
    }
    if (each) fail(at, "D-165 (own decision): a roll for each unit inflicts mortal wounds (its success gains no CP)");
    x.cp = d[0].at("cp").get<int>();
    if (x.cp < 1) fail(at, "D-150: a CP gain is at least 1");
    return step;
}

RecordStep pool_step(const Json& b, const std::string& at) {
    // M159 (D-165, K1): a dice pool of mortal wounds.
    only_keys(b, {"dice", "per", "on", "mortal_wounds", "max_dice", "max_mortal_wounds", "units", "psychic"}, at);
    RecordStep step{std::in_place_type<RecordPool>};
    RecordPool& x = std::get<RecordPool>(step);
    if (b.contains("dice") == b.contains("per")) fail(at, "D-165: a pool has its \"dice\" (N) or one \"per\" ...");
    if (b.contains("dice")) {
        x.dice = positive(b, "dice", at);
    } else {
        const Json& per = b.at("per");
        if (per == "model") {
            x.per = RecordPoolPer::Model;
        } else if (per == "model_engaged") {
            x.per = RecordPoolPer::ModelEngaged;
        } else if (per == "wound_remaining") {
            x.per = RecordPoolPer::WoundRemaining;
        } else if (per == "counted") {
            x.per = RecordPoolPer::Counted;  // M168 (D-174): a retaliation's dice
        } else if (per == "target_model") {
            x.per = RecordPoolPer::TargetModel;  // M204 (D-234, AR1): "one D6 for each model in that enemy unit"
        } else {
            fail(at, "D-165: \"per\" is \"model\", \"model_engaged\" or \"wound_remaining\", not " + per.dump());
        }
    }
    x.on = positive(b, "on", at);
    if (x.on < 2 || x.on > 6) fail(at, "D-150: a D6's success is 2-6");
    if (b.contains("mortal_wounds")) {
        const Json& d = b.at("mortal_wounds");
        x.mortal_wounds = d.is_number_integer() ? DiceExpr::fixed(d.get<int>()) : parse_dice_expr(text(b, "mortal_wounds", at));
        if (x.mortal_wounds.is_fixed() && x.mortal_wounds.fixed_value() < 1) fail(at, "D-150: mortal wounds are at least 1");
    }
    if (b.contains("max_dice")) x.max_dice = positive(b, "max_dice", at);
    if (b.contains("max_mortal_wounds")) x.max_mortal_wounds = positive(b, "max_mortal_wounds", at);
    if (!b.contains("units")) fail(at, "D-165: a pool names the units suffering its mortal wounds (\"units\")");
    {
        RecordUnitFilter unused;
        x.units = units_of(b.at("units"), unused, at + " units");
        if (x.units == RecordUnits::Filter) fail(at, "D-165: a pool's mortal wounds go to the selected units, the subject or the trigger's unit");
    }
    if (b.contains("psychic")) {
        if (b.at("psychic") != true) fail(at, "D-150: \"psychic\" is true or omitted");
        x.psychic = true;
    }
    if (x.per == RecordPoolPer::ModelEngaged && x.units == RecordUnits::Subject) {
        fail(at, "D-165: a pool per model engaged counts the rule's models within Engagement Range of the units "
                 "suffering them (not its own unit)");
    }
    return step;
}

// M168 (D-174)
RecordStep tally_cp_step(const Json& b, const std::string& at) {
    only_keys(b, {"at_least", "cp"}, at);
    RecordTallyCp x;
    x.at_least = positive(b, "at_least", at);
    x.cp = positive(b, "cp", at);
    return x;
}

// M168 (D-174)
RecordStep destroy_model_step(const Json& b, const std::string& at) {
    only_keys(b, {"models", "up_to", "on", "mortal_wounds", "units", "silent", "deadly_demise", "dice"}, at);
    RecordDestroyModel x;
    if (b.contains("deadly_demise")) {
        // M204 (D-234, DD1): "instead of using this model's Deadly Demise ability" (Demolition Charges).
        if (b.at("deadly_demise") != false) fail(at, "D-234: a destroy_model's \"deadly_demise\" is false or omitted");
        x.no_deadly_demise = true;
    }
    if (b.contains("units")) {
        // M168b (D-175): a model of the selected unit (Falsehood's).
        if (b.at("units") != "selected") fail(at, "D-175: a destroy_model's \"units\" is \"selected\"");
        x.units = RecordUnits::Selected;
    }
    if (b.contains("silent")) {
        if (b.at("silent") != true) fail(at, "D-175: \"silent\" is true or omitted");
        x.silent = true;
    }
    // M210 (D-240): "one model from your unit is destroyed", for counted dice, names none.
    if (!b.contains("models") && !b.contains("dice")) fail(at, "D-174: \"destroy_model\" names its \"models\"");
    if (b.contains("models")) x.models = unit_filter(b.at("models"), at + " models", false, true);
    if (x.models.friendly || x.models.reads_state() || !x.models.selected.empty()) {
        fail(at, "D-174: the models destroyed are of model keywords, types or \"bodyguard\"");
    }
    if (b.contains("up_to")) x.up_to = b.at("up_to") == "all" ? 0 : positive(b, "up_to", at);
    if (b.contains("on")) {
        x.on = positive(b, "on", at);
        if (x.on < 2 || x.on > 6) fail(at, "D-150: a D6's success is 2-6");
    }
    if (b.contains("mortal_wounds")) x.mortal_wounds = positive(b, "mortal_wounds", at);
    if (b.contains("dice")) {
        // M210 (D-240, LA3): a retaliation's dice, a model of the unit destroyed for each success (CALLOUS SACRIFICE).
        if (b.at("dice") != "counted") fail(at, "D-240: a destroy_model's \"dice\" are \"counted\" or omitted");
        x.counted = true;
        if (x.on == 0 || x.up_to != 1 || x.mortal_wounds != 0 || x.units != RecordUnits::Subject || x.no_deadly_demise ||
            x.silent) {
            fail(at, "D-240: counted dice destroy one model of the rule's unit for each \"on\"+ (no other part)");
        }
    }
    return x;
}

RecordStep place_unit_step(const Json& b, const std::string& at) {
    only_keys(b, {"datasheet", "copy", "subject", "models", "reserves", "again", "within_in", "wholly_within_in", "of",
                  "more_than_in", "marker", "engage", "at_destroyed", "attach"},
              at);
    RecordPlaceUnit x;
    const int whats = static_cast<int>(b.contains("datasheet")) + static_cast<int>(b.contains("copy")) +
                      static_cast<int>(b.contains("subject"));
    if (whats != 1) fail(at, "D-175: a place_unit step places a \"datasheet\", a \"copy\" or its \"subject\"");
    if (b.contains("datasheet")) {
        x.what = PlaceWhat::Datasheet;
        x.datasheet = text(b, "datasheet", at);
        if (x.datasheet.empty()) fail(at, "D-175: \"datasheet\" is a datasheet file (data/units/...)");
    } else if (b.contains("copy")) {
        if (b.at("copy") != "trigger") fail(at, "D-175: \"copy\" is \"trigger\" (the destroyed unit)");
        x.what = PlaceWhat::Copy;
    } else {
        if (b.at("subject") != true) fail(at, "D-175: \"subject\" is true or omitted");
        x.what = PlaceWhat::Subject;
    }
    if (b.contains("models")) {
        if (x.what != PlaceWhat::Datasheet) fail(at, "D-175: \"models\" counts a datasheet's new unit");
        const Json& m = b.at("models");
        if (m == "per_model") {
            x.per_model = true;
        } else {
            x.models = m.is_number_integer() ? DiceExpr::fixed(m.get<int>()) : parse_dice_expr(text(b, "models", at));
            if (x.models.is_fixed() && x.models.fixed_value() < 1) fail(at, "D-175: a unit has at least 1 model");
        }
    }
    const auto flag = [&](std::string_view key, bool& out) {
        if (!b.contains(key)) return;
        if (b.at(key) != true) fail(at, "D-175: \"" + std::string(key) + "\" is true or omitted");
        out = true;
    };
    flag("reserves", x.reserves);
    flag("again", x.again);
    flag("at_destroyed", x.at_destroyed);
    flag("attach", x.attach);
    if (b.contains("within_in")) x.within_in = positive(b, "within_in", at);
    if (b.contains("wholly_within_in")) x.wholly_within_in = positive(b, "wholly_within_in", at);
    if (b.contains("of")) {
        if (b.at("of") == "model") {
            x.of_model = true;
        } else if (b.at("of") != "unit") {
            fail(at, "D-175: \"of\" is \"model\" (the rule's model) or \"unit\"");
        }
        if (x.wholly_within_in == 0) fail(at, "D-175: \"of\" goes with \"wholly_within_in\"");
    }
    if (b.contains("more_than_in")) x.more_than_in = positive(b, "more_than_in", at);
    if (b.contains("marker")) {
        const Json& m = b.at("marker");
        only_keys(m, {"name", "wholly_within_in", "other"}, at + " marker");
        x.marker = text(m, "name", at + " marker");
        x.marker_in = positive(m, "wholly_within_in", at + " marker");
        if (m.contains("other")) {
            if (m.at("other") != true) fail(at, "D-175: a marker's \"other\" is true or omitted");
            x.other_marker = true;
        }
    }
    if (b.contains("engage")) {
        if (b.at("engage") == "selected") {
            // M181b (D-199, F4): "must be set up engaged with that enemy unit" (the unit the effect selected).
            x.engage_selected = true;
            if (x.what != PlaceWhat::Subject || x.within_in != 0 || x.wholly_within_in != 0 || x.more_than_in != 0 ||
                b.contains("marker") || x.at_destroyed || x.again) {
                fail(at, "D-199: \"engage\": \"selected\" sets up its \"subject\" with no other area");
            }
        } else if (b.at("engage") != "trigger") {
            fail(at, "D-175: \"engage\" is \"trigger\" (M181b: or \"selected\")");
        } else {
            x.engage_trigger = true;
        }
    }
    if (x.reserves && (x.within_in != 0 || x.wholly_within_in != 0 || x.more_than_in != 0 || !x.marker.empty() ||
                       x.engage_trigger || x.engage_selected || x.at_destroyed)) {
        fail(at, "D-175: a unit placed in Strategic Reserves has no set-up area");
    }
    if (x.attach && !x.at_destroyed) fail(at, "D-175: \"attach\" goes with \"at_destroyed\"");
    if (x.again && x.what != PlaceWhat::Subject) fail(at, "D-175: \"again\" sets the rule's own unit up again");
    if (x.within_in != 0 && x.wholly_within_in != 0) fail(at, "D-175: \"within_in\" or \"wholly_within_in\", not both");
    return x;
}

RecordStep place_marker_step(const Json& b, const std::string& at) {
    only_keys(b, {"name", "diameter_mm", "within_in", "more_than_in", "anywhere", "own", "outside_opponent_zone",
                  "replaces"},
              at);
    RecordPlaceMarker x;
    x.name = text(b, "name", at);
    if (x.name.empty()) fail(at, "D-175: a marker has a name");
    x.diameter_mm = static_cast<float>(positive(b, "diameter_mm", at));
    // M174 (D-187, TK1): "anywhere" (no distances) and "own" (its unit's).
    for (const char* k : {"anywhere", "own", "outside_opponent_zone"}) {
        if (b.contains(k) && b.at(k) != true) fail(at, std::string("D-187: \"") + k + "\" is true or omitted");
    }
    x.anywhere = b.contains("anywhere");
    x.own = b.contains("own");
    x.outside_opponent_zone = b.contains("outside_opponent_zone");  // "not in your opponent's deployment zone"
    if (x.outside_opponent_zone && !x.anywhere) fail(at, "D-187: \"outside_opponent_zone\" goes with \"anywhere\"");
    if (b.contains("replaces")) {
        // M210 (D-240, LA4): one marker of its unit's, placed, then moved (Designate Target, Adjust Target).
        if (b.at("replaces") != true) fail(at, "D-240: \"replaces\" is true or omitted");
        if (!x.own || !x.anywhere) fail(at, "D-240: \"replaces\" goes with \"own\" and \"anywhere\"");
        x.replaces = true;
    }
    if (x.anywhere) {
        if (b.contains("within_in") || b.contains("more_than_in")) {
            fail(at, "D-187: a marker set up \"anywhere\" has no distances");
        }
        return x;
    }
    x.within_in = positive(b, "within_in", at);
    x.more_than_in = positive(b, "more_than_in", at);
    return x;
}

RecordStep detonate_step(const Json& b, const std::string& at) {
    only_keys(b, {"within_in", "table"}, at);
    RecordDetonate x;
    x.within_in = positive(b, "within_in", at);
    const Json& t = b.at("table");
    if (!t.is_array() || t.empty()) fail(at, "D-175: a detonation's table has rows");
    std::array<int, 7> seen{};
    for (const Json& row : t) {
        only_keys(row, {"from", "to", "mortal_wounds"}, at + " row");
        RecordTableRow r;
        r.from = integer(row.at("from"), "from", at);
        r.to = integer(row.at("to"), "to", at);
        if (r.from < 1 || r.to > 6 || r.from > r.to) fail(at, "D-151: a row is a range of a D6's faces");
        for (int f = r.from; f <= r.to; ++f) {
            if (seen[static_cast<std::size_t>(f)]++ != 0) fail(at, "D-151: a face is in one row");
        }
        const Json& d = row.at("mortal_wounds");
        RecordMortalWounds m;
        m.amount = d.is_number_integer() ? DiceExpr::fixed(d.get<int>()) : parse_dice_expr(text(row, "mortal_wounds", at));
        m.units = RecordUnits::Selected;
        r.mortal_wounds = m;
        x.table.push_back(std::move(r));
    }
    return x;
}

RecordStep add_models_step(const Json& b, const std::string& at) {
    only_keys(b, {"on", "rows"}, at);
    RecordAddModels x;
    x.on = positive(b, "on", at);
    if (x.on < 2 || x.on > 6) fail(at, "D-150: a D6's success is 2-6");
    const Json& rows = b.at("rows");
    if (!rows.is_array() || rows.empty()) fail(at, "D-175: \"add_models\" has rows (a destroyed model's type)");
    for (const Json& row : rows) {
        only_keys(row, {"type", "add", "count"}, at + " row");
        RecordAddRow r;
        r.type = text(row, "type", at + " row");
        r.add = text(row, "add", at + " row");
        r.count = positive(row, "count", at + " row");
        x.rows.push_back(std::move(r));
    }
    return x;
}

RecordStep shoot_step(const Json& b, const std::string& at) {
    if (b == "trigger") return RecordShootStep{};
    // M174b (D-189, ST2): {"at": "trigger", "as": "snap" | "normal", "normal_if": filter}: "it can shoot as if it were
    // your Shooting phase ... as Snap Shooting" (and a Normal shooting instead if the unit matches "normal_if").
    if (!b.is_object()) fail(at, "D-175: \"shoot\" is \"trigger\" (every attack at the trigger's unit; M174b: or an object)");
    only_keys(b, {"at", "as", "normal_if"}, at);
    if (b.value("at", std::string{}) != "trigger") fail(at, "D-189: a shoot step's \"at\" is \"trigger\"");
    RecordShootStep x;
    const std::string as = text(b, "as", at);
    if (as == "snap") {
        x.as = RecordShootAs::Snap;
    } else if (as == "normal") {
        x.as = RecordShootAs::Normal;
    } else {
        fail(at, "D-189: a shoot step's \"as\" is \"snap\" or \"normal\"");
    }
    if (b.contains("normal_if")) {
        if (x.as != RecordShootAs::Snap) fail(at, "D-189: \"normal_if\" widens a Snap shooting");
        x.normal_if = unit_filter(b.at("normal_if"), at + " normal_if", true);
        if (x.normal_if->wholly_within_in != 0 || x.normal_if->disembarked_from) {
            fail(at, "D-233 (Codex on PR 204): \"normal_if\" reads the shooting unit (no \"wholly_within_in\" or "
                     "\"disembarked_from\")");
        }
    }
    return x;
}

// M174b (D-189, TP1): "that unit can embark within a friendly TRANSPORT wholly within 6\"" (Fall Back and Embark).
RecordStep embark_step(const Json& b, const std::string& at) {
    only_keys(b, {"wholly_within_in", "selected", "new_charge_targets", "within_in", "transports"}, at);
    RecordEmbarkStep x;
    if (b.contains("transports")) {
        // M204 (D-234, EM1): "an ASTRA MILITARUM TRANSPORT from your army" (the TRANSPORTs' keywords).
        x.transports = unit_filter(b.at("transports"), at + " transports");
        if (x.transports->reads_state() || x.transports->friendly) fail(at, "D-234: a TRANSPORT's filter is of keywords");
    }
    if (b.contains("within_in")) {
        // M204 (D-234, EM1): 18.02's form: every model within N" of the TRANSPORT (Master Manoeuvrist, HASTY
        // EXTRACTION, MOVE OUT), the subject embarking; with "new_charge_targets" its charging enemy selects again.
        if (b.contains("selected") || b.contains("wholly_within_in")) {
            fail(at, "D-234: \"within_in\" is the subject's embark (no \"selected\" or \"wholly_within_in\")");
        }
        x.within_in = positive(b, "within_in", at);
        x.wholly_within_in = 0;
        if (b.contains("new_charge_targets")) {
            if (b.at("new_charge_targets") != true) fail(at, "D-234: \"new_charge_targets\" is true or omitted");
            x.new_charge_targets = true;
        }
        return x;
    }
    if (b.contains("selected")) {
        // M181b (D-199, F1): the selected unit embarks within the rule's own unit (Combat Embarkation).
        if (b.at("selected") != true) fail(at, "D-199: \"selected\" is true");
        x.selected = true;
        // M209 (D-239, F7): or wholly within N" (Mount Up!), as its selection.
        x.wholly_within_in = b.contains("wholly_within_in") ? positive(b, "wholly_within_in", at) : 0;
        if (b.contains("new_charge_targets")) {
            if (b.at("new_charge_targets") != true) fail(at, "D-199: \"new_charge_targets\" is true or omitted");
            x.new_charge_targets = true;
        }
        return x;
    }
    if (b.contains("new_charge_targets")) fail(at, "D-199: \"new_charge_targets\" goes with \"selected\"");
    x.wholly_within_in = positive(b, "wholly_within_in", at);
    return x;
}

// M174b (D-189, TP1): "it can disembark" (Out of the Fire): a disembark set-up of the rule's own, the TARGET embarked.
RecordStep disembark_step(const Json& b, const std::string& at) {
    if (b == true) return RecordDisembarkStep{};
    // M208 (D-238): the units embarked within the rule's own TRANSPORT (Airborne Insertion).
    if (b != Json{{"passengers", true}}) fail(at, "D-189: \"disembark\" is true (M208, D-238: or {\"passengers\": true})");
    return RecordDisembarkStep{true};
}

RecordStep charge_step(const Json& b, const std::string& at) {
    if (b != "selected") fail(at, "D-175: \"charge\" is \"selected\" (its only charge target)");
    return RecordChargeStep{};
}

RecordStep cancel_attacks_step(const Json& b, const std::string& at) {
    if (b != true) fail(at, "D-175: \"cancel_attacks\" is true");
    return RecordCancelAttacks{};
}

RecordStep drop_attacks_step(const Json& b, const std::string& at) {
    if (b != "trigger") fail(at, "D-175: \"drop_attacks\" is \"trigger\"");
    return RecordDropAttacks{};
}

RecordStep deny_arrival_step(const Json& b, const std::string& at) {
    // "trigger" (always), or {"on": N}: on a D6 of N+.
    if (b == "trigger") return RecordDenyArrival{};
    if (!b.is_object()) fail(at, "D-175: \"deny_arrival\" is \"trigger\" or {\"on\": N}");
    only_keys(b, {"on"}, at);
    RecordDenyArrival d;
    d.on = positive(b, "on", at);
    if (d.on < 2 || d.on > 6) fail(at, "D-175: a D6's \"on\" is 2 to 6");
    return d;
}

RecordStep copy_abilities_step(const Json& b, const std::string& at) {
    if (b != "selected") fail(at, "D-175: \"copy_abilities\" is \"selected\"");
    return RecordCopyAbilities{};
}

// M168 (D-174)
RecordStep surge_move_step(const Json& b, const std::string& at) {
    only_keys(b, {"distance"}, at);
    RecordSurgeStep x;
    x.distance = surge_block(Json{{"distance", b.at("distance")}, {"if", "lost_wound"}}, at).distance;
    return x;
}

// M161 (D-167, O1)
RecordStep secure_step(const Json& b, const std::string& at) {
    // M174 (D-187, OB1): or one objective its player selects, meeting the conditions given.
    only_keys(b, {"select", "no_units", "controlled", "from"}, at);
    RecordSecure x;
    if (b.contains("from")) {
        // M204 (D-234, EM1): "that unit (or any TRANSPORT it is embarked within)" (Bold Leadership).
        if (b.at("from") != "transport") fail(at, "D-234: a secure step's \"from\" is \"transport\" or omitted");
        x.from_transport = true;
    }
    if (b.contains("select")) {
        if (b.at("select") != true) fail(at, "D-187: \"select\" is true or omitted");
        x.select = true;
    }
    if (b.contains("no_units")) {
        x.no_units = unit_filter(b.at("no_units"), at + " no_units");
        if (!x.no_units->friendly) fail(at, "D-187: \"no_units\" names its units' side");
    }
    if (b.contains("controlled")) {
        if (b.at("controlled") != "previous_phase") fail(at, "D-187: \"controlled\" is \"previous_phase\"");
        x.controlled_previous_phase = true;
    }
    if (!x.select && (x.no_units || x.controlled_previous_phase)) {
        fail(at, "D-187: \"no_units\" and \"controlled\" are the conditions of a selected objective (\"select\")");
    }
    if (x.select && !x.no_units && !x.controlled_previous_phase) {
        fail(at, "D-187: a selected objective meets one or more conditions (\"no_units\", \"controlled\")");
    }
    return x;
}

// M174 (D-187): "psychic_roll" (PS1), "select_feature" (TR3), "keep_hidden" (HD1) and "objective_state" (OB1).
RecordStep psychic_roll_step(const Json& b, const std::string& at) {
    if (b != true) fail(at, "D-187: \"psychic_roll\" is true");
    return RecordPsychicRoll{};
}

RecordStep select_feature_step(const Json& b, const std::string& at) {
    only_keys(b, {"visible", "units"}, at);
    RecordSelectFeature x;
    if (b.contains("visible")) {
        if (b.at("visible") != true) fail(at, "D-187: \"visible\" is true or omitted");
        x.visible = true;
    }
    if (!b.contains("units")) fail(at, "D-187: a selected feature's blocks name the units within it they hold for");
    x.units = unit_filter(b.at("units"), at + " units");
    if (!x.units.friendly) fail(at, "D-187: a selected feature's units name their side");
    return x;
}

RecordStep fight_next_step(const Json& b, const std::string& at) {
    // M175 (D-191, F5): 15.12's EFFECT for a stratagem's unit.
    if (b != true) fail(at, "D-191: \"fight_next\" is true");
    return RecordFightNext{};
}

RecordStep keep_hidden_step(const Json& b, const std::string& at) {
    if (b != true) fail(at, "D-187: \"keep_hidden\" is true");
    return RecordKeepHidden{};
}

RecordStep objective_state_step(const Json& b, const std::string& at) {
    only_keys(b, {"name", "end"}, at);
    RecordObjectiveState x;
    x.name = text(b, "name", at);
    if (x.name.empty()) fail(at, "D-187: an objective's state has a name");
    if (b.contains("end")) {
        if (b.at("end") != true) fail(at, "D-187: \"end\" is true or omitted");
        x.end = true;
    }
    return x;
}

RecordStep to_reserves_step(const Json& b, const std::string& at) {
    // M160 (D-166, R1): "remove it from the battlefield and place it into Strategic Reserves" (20.02).
    RecordToReserves x;
    if (b == "subject") {
        x.units = RecordUnits::Subject;
    } else if (b == "selected") {
        x.units = RecordUnits::Selected;
    } else {
        fail(at, "D-166: \"to_reserves\" is \"subject\" (the rule's unit, the stratagem's target) or \"selected\"");
    }
    return x;
}

RecordStep doctrine_step(const Json& b, const std::string& at) {
    // M173 (D-180, CD1-CD3): Combat Doctrines made active.
    only_keys(b, {"doctrines", "all", "copy", "select", "in_addition", "units"}, at);
    RecordDoctrineStep d;
    if (b.contains("doctrines")) d.doctrines = doctrine_names(b.at("doctrines"), at + " doctrines");
    const auto flag = [&](const char* k, bool& v) {
        if (!b.contains(k)) return;
        if (b.at(k) != true) fail(at, std::string("D-180: \"") + k + "\" is true or omitted");
        v = true;
    };
    flag("all", d.all);
    flag("copy", d.copy);
    flag("select", d.select);
    flag("in_addition", d.in_addition);
    if (d.copy && (d.all || d.select || !d.doctrines.empty())) {
        fail(at, "D-180: \"copy\" makes the triggering rule's doctrines active (no \"doctrines\", \"all\" or "
                 "\"select\")");
    }
    if (d.all && d.select) fail(at, "D-180: \"all\" makes every option active (nothing is selected)");
    if (b.contains("units")) {
        d.units = units_of(b.at("units"), d.filter, at + " units");
        if (d.units == RecordUnits::Filter &&
            (d.filter.within_in != 0 || d.filter.visible || d.filter.engaged || d.filter.own ||
             d.filter.friendly == std::optional<bool>(false))) {
            fail(at, "D-180: a doctrine step's filter is of its side's units, measured from nothing");
        }
    }
    return d;
}

RecordStep issue_order_step(const Json& b, const std::string& at) {
    // M202 (D-232, OR2-OR4): OFFICER models issue Orders (Voice of Command).
    only_keys(b, {"up_to", "uncounted", "to", "by", "in_addition"}, at);
    RecordIssueOrder x;
    if (b.contains("up_to")) x.up_to = positive(b, "up_to", at);
    order_flag(b, "uncounted", x.uncounted, at);
    order_flag(b, "in_addition", x.in_addition, at);
    if (b.contains("to")) {
        if (b.at("to") != "trigger") fail(at, "D-232: \"to\" is \"trigger\" (the unit the trigger is about)");
        x.to_trigger = true;
    }
    if (b.contains("by")) {
        if (b.at("by") != "unit") fail(at, "D-232: \"by\" is \"unit\" (the rule's unit selects its own Order)");
        x.by_unit = true;
    }
    if (x.in_addition && !x.by_unit) fail(at, "D-232 (own decision): \"in_addition\" goes with \"by\": \"unit\"");
    // An uncounted step is stopped by no allowance, so its "up_to" is what ends it ("can issue one additional Order").
    if (x.uncounted && x.up_to == 0) fail(at, "D-232 (own decision): \"uncounted\" goes with \"up_to\": N");
    if (x.by_unit && (x.to_trigger || x.uncounted || x.up_to > 1)) {
        fail(at, "D-232: a unit's own Order (\"by\": \"unit\") is one, to itself, with no allowance");
    }
    if (x.by_unit) x.up_to = 1;
    return x;
}

RecordStep end_battle_shock_step(const Json& b, const std::string& at) {
    // M159 (D-165, C2): "that unit is no longer Battle-shocked" (01.07).
    RecordUnitFilter unused;
    RecordEndBattleShock x;
    x.units = units_of(b, unused, at);
    if (x.units == RecordUnits::Filter) fail(at, "D-165: \"end_battle_shock\" is \"selected\", \"subject\" or \"trigger\"");
    return x;
}

// "cp": a CP gain.
RecordStep cp_step(const Json& b, const std::string& at) {
if (!b.is_number_integer()) {
    fail(at, "D-151: \"cp\" is a gain ({\"cp\": N}) or a stratagem_targets rule's {\"stratagem_cost\": N}");
}
RecordCp c;
c.amount = b.get<int>();
if (c.amount < 1) fail(at, "D-150: a CP gain is at least 1");
return c;
}

// M188 (D-214, RP1, RP3): "activate": N or {"name": N, "units": "selected", "add": N, "add_if": filter}.
RecordStep activate_step(const Json& b, const std::string& at) {
    RecordActivate x;
    if (b.is_string()) {
        x.name = b.get<std::string>();
    } else {
        only_keys(b, {"name", "units", "add", "add_if"}, at);
        x.name = text(b, "name", at);
        if (b.contains("units")) {
            if (b.at("units") == "selected") {
                x.units = RecordUnits::Selected;
            } else if (b.at("units") != "subject") {
                fail(at, "D-214: an activation's \"units\" is \"subject\" (the default) or \"selected\"");
            }
        }
        if (b.contains("add")) {
            x.add = positive(b, "add", at);
        }
        if (b.contains("add_if")) {
            if (x.add == 0) fail(at, "D-214: \"add_if\" goes with \"add\"");
            x.add_if = unit_filter(b.at("add_if"), at + " add_if");
            if (x.add_if->friendly || x.add_if->within_in != 0 || x.add_if->visible || x.add_if->engaged) {
                fail(at, "D-214: \"add_if\" is the activating unit's own (no side, no range)");
            }
        }
    }
    if (x.name.empty()) fail(at, "D-214: an activation is named");
    return x;
}

// M188 (D-214, SM1): "select_model": {"units": filter, "within_in": N, "from": filter, "lost_wounds": true,
// "once_each": true, "as": name} (the name: M206, D-236).
RecordStep select_model_step(const Json& b, const std::string& at) {
    only_keys(b, {"units", "within_in", "from", "lost_wounds", "once_each", "as"}, at);
    RecordSelectModel x;
    if (!b.contains("units")) fail(at, "D-214: a model selected is of \"units\" (\"side\": \"friendly\", keywords)");
    x.units = unit_filter(b.at("units"), at + " units");
    if (x.units.friendly != std::optional<bool>(true) || x.units.reads_state() || !x.units.selected.empty() ||
        x.units.within_in != 0 || x.units.visible || x.units.engaged) {
        fail(at, "D-214: a model selected is a friendly model of keywords (\"side\": \"friendly\"; its range is the "
                 "step's \"within_in\")");
    }
    x.within_in = positive(b, "within_in", at);
    if (b.contains("from")) {
        x.from = unit_filter(b.at("from"), at + " from", false, true);
        if (x.from->friendly || x.from->reads_state() || !x.from->selected.empty()) {
            fail(at, "D-214: \"from\" is a filter of the rule's unit's models (keywords, types)");
        }
    }
    for (const char* k : {"lost_wounds", "once_each"}) {
        if (b.contains(k) && b.at(k) != true) fail(at, "D-214: '" + std::string(k) + "' is true or omitted");
    }
    x.lost_wounds = b.contains("lost_wounds");
    x.once_each = b.contains("once_each");
    if (b.contains("as")) {
        x.as = text(b, "as", at);
        if (x.as.empty()) fail(at, "D-236: a selection's \"as\" is a name");
    }
    return x;
}

RecordStep step_of(const std::string& kind, const Json& b, const std::string& at) {
    if (std::optional<RecordStep> x = m203_step(kind, b, at)) return std::move(*x);  // D-233
    if (kind == "test") return test_step(b, at);
    if (kind == "mortal_wounds") return mortal_wounds_of(b, at);
    if (kind == "select") return select_step(b, at);
    if (kind == "roll" && b.is_object() && b.contains("table")) return roll_table_step(b, at);
    if (kind == "heal") return heal_step(b, at);
    if (kind == "move") return move_step(b, at);
    if (kind == "redeploy") return redeploy_step(b, at);
    if (kind == "roll" && b.is_object() && b.contains("options")) return roll_options_step(b, at);
    if (kind == "roll") return roll_step(b, at);
    if (kind == "pool") return pool_step(b, at);
    if (kind == "tally_cp") return tally_cp_step(b, at);
    if (kind == "destroy_model") return destroy_model_step(b, at);
    // ---- M168b (D-175) ----
    if (kind == "place_unit") return place_unit_step(b, at);
    if (kind == "place_marker") return place_marker_step(b, at);
    if (kind == "detonate") return detonate_step(b, at);
    if (kind == "add_models") return add_models_step(b, at);
    if (kind == "shoot") return shoot_step(b, at);
    if (kind == "charge") return charge_step(b, at);
    if (kind == "cancel_attacks") return cancel_attacks_step(b, at);
    if (kind == "drop_attacks") return drop_attacks_step(b, at);
    if (kind == "deny_arrival") return deny_arrival_step(b, at);
    if (kind == "copy_abilities") return copy_abilities_step(b, at);
    if (kind == "surge_move") return surge_move_step(b, at);
    if (kind == "secure") return secure_step(b, at);
    if (kind == "to_reserves") return to_reserves_step(b, at);
    if (kind == "doctrine") return doctrine_step(b, at);
    if (kind == "end_battle_shock") return end_battle_shock_step(b, at);
    if (kind == "psychic_roll") return psychic_roll_step(b, at);  // M174 (D-187)
    if (kind == "select_feature") return select_feature_step(b, at);
    if (kind == "keep_hidden") return keep_hidden_step(b, at);
    if (kind == "objective_state") return objective_state_step(b, at);
    if (kind == "embark") return embark_step(b, at);  // M174b (D-189)
    if (kind == "disembark") return disembark_step(b, at);
    if (kind == "fight_next") return fight_next_step(b, at);  // M175 (D-191)
    if (kind == "activate") return activate_step(b, at);          // M188 (D-214)
    if (kind == "select_model") return select_model_step(b, at);
    if (kind == "issue_order") return issue_order_step(b, at);  // M202 (D-232)
    return cp_step(b, at);  // "cp"
}

bool is_step(const std::string& kind) {
    return kind == "test" || kind == "mortal_wounds" || kind == "select" || kind == "choose" || kind == "roll" ||
           kind == "cp" || kind == "heal" || kind == "move" || kind == "redeploy" || kind == "pool" ||
           kind == "end_battle_shock" ||  // M159 (D-165)
           kind == "to_reserves" ||       // M160 (D-166)
           kind == "secure" ||            // M161 (D-167)
           kind == "surge_move" || kind == "destroy_model" || kind == "tally_cp" ||  // M168 (D-174)
           kind == "place_unit" || kind == "place_marker" || kind == "detonate" || kind == "add_models" ||
           kind == "shoot" || kind == "charge" || kind == "cancel_attacks" || kind == "drop_attacks" ||
           kind == "deny_arrival" || kind == "copy_abilities" ||  // M168b (D-175)
           kind == "doctrine" ||                                   // M173 (D-180)
           kind == "psychic_roll" || kind == "select_feature" || kind == "keep_hidden" ||
           kind == "objective_state" ||  // M174 (D-187)
           kind == "embark" || kind == "disembark" ||  // M174b (D-189)
           kind == "fight_next" ||                       // M175 (D-191)
           kind == "issue_order" ||                      // M202 (D-232)
           kind == "activate" || kind == "select_model";  // M188 (D-214)
}

RecordAura aura_of(const Json& j, const RuleRecord& r, const std::string& where) {
    if (std::optional<RecordAura> x = m203_aura(j, r, where)) return std::move(*x);  // D-233
    only_keys(j, {"from", "range", "units", "models"}, where);
    RecordAura a;
    if (j.contains("from") && j.at("from").is_string()) {
        // M177 (D-193, the review): "this unit" of a rule whose models are some of the unit's (an enhancement's bearer).
        if (j.at("from") != "unit") fail(where, "D-193: an aura's \"from\" is \"unit\" or a filter of the rule's models");
        a.from_unit = true;
    } else if (j.contains("from")) {
        a.from = unit_filter(j.at("from"), where + " from", false, true);
    }
    if (j.contains("models")) {
        // M158 (D-164): the models it holds for, each measured to (W3).
        a.models = unit_filter(j.at("models"), where + " models", false, true);
        if (a.models->friendly || a.models->reads_state() || !a.models->selected.empty()) {
            fail(where, "D-164: an aura's \"models\" are of model keywords, types or \"bodyguard\"");
        }
    }
    if (!j.contains("range")) fail(where, "D-148: an aura has a range");
    const Json& range = j.at("range");
    if (range.is_string()) {
        a.range_value = range.get<std::string>();
        const std::optional<int> v = r.value(a.range_value);
        if (!v) fail(where, "D-148: the range '" + a.range_value + "' is not one of the record's values");
        a.range_in = *v;
    } else {
        a.range_in = integer(range, "range", where);
    }
    if (a.range_in < 1) fail(where, "D-148: an aura's range is at least 1\"");
    if (!j.contains("units")) fail(where, "D-148: an aura names the units it affects (22.01)");
    a.units = unit_filter(j.at("units"), where + " units");
    // M203 (D-233, CN4): "disembarked_from" is read only by an aura of no range (source_reaches), never beside a range.
    if (a.units.disembarked_from) {
        fail(where, "D-233: an aura's units \"disembarked_from\" go with no \"range\" (its units wherever they are)");
    }
    return a;
}

// M158 (D-164): the filter, or a filter nested in it (its branches, the units near it, the other models), is about
// another rule's aura ("in_aura").
bool reads_aura(const RecordUnitFilter& f) {
    return !f.in_aura.empty() || std::any_of(f.any_of.begin(), f.any_of.end(), reads_aura) ||
           std::any_of(f.near.begin(), f.near.end(), reads_aura) ||
           std::any_of(f.every_other.begin(), f.every_other.end(), reads_aura);
}

// M159 (D-165, K3): "a model in a selected unit regains ...": the unit of the effect's one selection of one unit.
void check_heal_selected(const RecordEffect& e, const std::string& where) {
    std::size_t selects = 0;
    bool one = false;
    for (const RecordStep& st : e.steps) {
        if (const auto* x = std::get_if<RecordSelect>(&st)) {
            ++selects;
            one = x->count == 1 && !x->hit;
        }
        if (std::holds_alternative<RecordSelectModel>(st)) {  // M188 (D-214, SM1): one model, of one unit
            ++selects;
            one = true;
        }
        if (std::holds_alternative<RecordHeal>(st)) break;
    }
    if (selects != 1 || !one) {
        fail(where, "D-165: a heal of \"selected\" units follows the effect's one selection of one unit (\"count\": 1)");
    }
}

// M159 (D-165): whether a step reads the trigger's unit (its units, its "from", or the mortal wounds of a failed test,
// a roll's success or a table's row).
bool step_reads_trigger(const RecordStep& st) {
    const auto trigger_unit = [](RecordUnits u, RecordFrom f) { return u == RecordUnits::Trigger || f == RecordFrom::Trigger; };
    return std::visit(
        [&](const auto& x) {
            using T = std::decay_t<decltype(x)>;
            if constexpr (std::is_same_v<T, RecordTest>) {
                return trigger_unit(x.units, x.from) || (x.fail && trigger_unit(x.fail->units, x.fail->from));
            } else if constexpr (std::is_same_v<T, RecordMortalWounds>) {
                return trigger_unit(x.units, x.from);
            } else if constexpr (std::is_same_v<T, RecordSelect>) {
                return x.from == RecordFrom::Trigger;
            } else if constexpr (std::is_same_v<T, RecordRollStep>) {
                return trigger_unit(x.units, x.from) || (x.success && trigger_unit(x.success->units, x.success->from)) ||
                       std::any_of(x.table.begin(), x.table.end(), [&](const RecordTableRow& r) {
                           return r.mortal_wounds && trigger_unit(r.mortal_wounds->units, r.mortal_wounds->from);
                       });
            } else if constexpr (std::is_same_v<T, RecordPool> || std::is_same_v<T, RecordEndBattleShock>) {
                return x.units == RecordUnits::Trigger;
            } else if constexpr (std::is_same_v<T, RecordMoveStep>) {
                return x.toward_trigger;  // M160 (D-166, M4)
            } else {
                return false;
            }
        },
        st) ||
           (std::holds_alternative<RecordRollStep>(st) && std::get<RecordRollStep>(st).success_stationary);  // M160 (M6)
}

// M168 (D-174): whether a step measures from a destroys_unit trigger's victim ("from": "victim").
bool step_reads_victim(const RecordStep& st) {
    return std::visit(
        [](const auto& x) {
            using T = std::decay_t<decltype(x)>;
            if constexpr (std::is_same_v<T, RecordTest> || std::is_same_v<T, RecordMortalWounds> ||
                          std::is_same_v<T, RecordRollStep>) {
                return x.from == RecordFrom::Victim;
            } else {
                return false;
            }
        },
        st);
}

// M174b (D-189, TP2): whether a step measures from the rule's unit's TRANSPORT ("from": "transport").
bool step_reads_transport(const RecordStep& st) {
    return std::visit(
        [](const auto& x) {
            using T = std::decay_t<decltype(x)>;
            if constexpr (std::is_same_v<T, RecordTest> || std::is_same_v<T, RecordMortalWounds> ||
                          std::is_same_v<T, RecordRollStep> || std::is_same_v<T, RecordSelect>) {
                return x.from == RecordFrom::Transport;
            } else {
                return false;
            }
        },
        st);
}

// M159 (D-165, own decision): a step on the "selected" units reads the effect's selection, so it follows a select step
// (refused rather than resolved on no unit).
void check_selected_steps(const RecordEffect& e, const std::string& where) {
    bool selected = false;
    for (const RecordStep& st : e.steps) {
        const auto* selecting = std::get_if<RecordRollStep>(&st);
        if (std::holds_alternative<RecordSelect>(st) || std::holds_alternative<RecordSelectModel>(st) ||  // M188 (D-214)
            (selecting != nullptr && (selecting->success_select ||
                                      std::any_of(selecting->table.begin(), selecting->table.end(),
                                                  [](const RecordTableRow& r) { return r.select; })))) {
            selected = true;  // M168 (D-174): a roll whose rows select
            continue;
        }
        const bool reads = std::visit(
            [](const auto& x) {
                using T = std::decay_t<decltype(x)>;
                const auto mw = [](const std::optional<RecordMortalWounds>& m) { return m && m->units == RecordUnits::Selected; };
                if constexpr (std::is_same_v<T, RecordTest>) {
                    return x.units == RecordUnits::Selected;
                } else if constexpr (std::is_same_v<T, RecordMortalWounds>) {
                    return x.units == RecordUnits::Selected;
                } else if constexpr (std::is_same_v<T, RecordRollStep>) {
                    return x.units == RecordUnits::Selected || mw(x.success) ||
                           std::any_of(x.table.begin(), x.table.end(),
                                       [&mw](const RecordTableRow& r) { return mw(r.mortal_wounds); });
                } else if constexpr (std::is_same_v<T, RecordPool> || std::is_same_v<T, RecordEndBattleShock> ||
                                     std::is_same_v<T, RecordToReserves> ||  // M160 (D-166)
                                     std::is_same_v<T, RecordActivate>) {    // M188 (D-214)
                    return x.units == RecordUnits::Selected;
                } else {
                    return false;
                }
            },
            st);
        if (reads && !selected) fail(where, "D-165 (own decision): a step on the \"selected\" units follows a select step");
    }
    // M209 (D-239, F7): an embark of the selected unit names the distance its selection does ("wholly within 6" of this
    // TRANSPORT", Mount Up!), or neither does (18.02's 3", D-199).
    const RecordSelect* selection = nullptr;
    for (const RecordStep& st : e.steps) {
        if (const auto* sel = std::get_if<RecordSelect>(&st)) selection = sel;
        const auto* em = std::get_if<RecordEmbarkStep>(&st);
        if (em != nullptr && em->selected && selection != nullptr &&
            em->wholly_within_in != selection->units.wholly_within_in) {
            fail(where, "D-199: the selected unit embarks within its selection's own distance (M209, D-239: the same "
                        "\"wholly_within_in\" in both)");
        }
    }
    // M160 (D-166, own decision): "to_reserves" places its player's own units into Strategic Reserves (20.02: "remove it
    // from the battlefield and place it into Strategic Reserves"): the units the effect selected are friendly ones.
    for (std::size_t k = 0; k < e.steps.size(); ++k) {
        const auto* out = std::get_if<RecordToReserves>(&e.steps[k]);
        if (out == nullptr || out->units != RecordUnits::Selected) continue;
        for (std::size_t j = 0; j < k; ++j) {
            const auto* sel = std::get_if<RecordSelect>(&e.steps[j]);
            if (sel != nullptr && sel->units.friendly != std::optional<bool>(true)) {
                fail(where, "D-166 (own decision): \"to_reserves\": \"selected\" removes friendly units (the select "
                            "step's \"side\": \"friendly\")");
            }
        }
    }
}

// M148 (D-150): what a triggered effect may be (own decisions: what the records need, each part applied whole).
void check_triggered(RecordEffect& e, const std::string& where) {
    const RecordOn& o = *e.trigger;
    const bool allocated = has_trigger(o, RecordTrigger::AttackAllocated);
    if (allocated) {
        // Resilient Organism: the allocated attack's D set to 0 (app 02.02.01: final), its only block.
        // M158 (D-164, own decision): its attacks are every attack at the bearer ("against" and nothing else), as the
        // allocation reads no filter.
        const bool zero = e.blocks.size() == 1 && e.steps.empty() && [&] {
            const auto* m = std::get_if<RecordModify>(&e.blocks.front());
            RecordAttackFilter against;
            against.against = true;
            return m != nullptr && m->value == ModifiedValue::Damage && m->modifier.op == ModifierOp::Set &&
                   m->modifier.amount == DiceExpr::fixed(0) && m->attacks == against;
        }();
        // M163 (D-169, T12): or the bearer's unit's ("when a saving throw is failed for the bearer's unit": Bastion
        // Plate; the window opens for an attack that inflicts damage, as Resilient Organism's).
        // M168 (D-174): or one core ability granted to the bearer for the effect's "for" (Null Nodules).
        const bool grant = e.blocks.size() == 1 && e.steps.empty() && [&] {
            const auto* g = std::get_if<RecordGrant>(&e.blocks.front());
            return g != nullptr && g->core_ability && g->keyword.empty();
        }();
        if ((!zero && !grant) || o.on.size() != 1 || (e.who != RecordWho::Models && e.who != RecordWho::Unit) ||
            !e.optional) {
            fail(where, "D-150 (own decision): an attack_allocated effect is the bearer's optional "
                        "{\"modify\": {\"value\": "
                        "\"D\", \"set\": 0, \"attacks\": {\"against\": true}}} (M163, D-169: or its unit's)");
        }
        // M158 (D-164, own decision): the D set to 0 is offered and applied as the attack is allocated, where no
        // "while" or "models" is read: refused until a record needs one.
        if (e.while_unit || e.while_on_battlefield || e.models) {
            fail(where, "D-164 (own decision): an attack_allocated effect has no \"while\" or \"models\"");
        }
        if (grant) {
            e.allocated_grant = true;  // M168 (D-174): the grant is begun as a persisting entry
            return;
        }
        e.zero_damage = true;
        e.blocks.clear();
        e.block_option.clear();
        return;
    }
    if (e.who == RecordWho::Leaders) fail(where, "D-150 (own decision): a trigger's who is the unit, its models or the army");
    if (std::any_of(e.steps.begin(), e.steps.end(), step_reads_victim) &&
        o.on != std::vector<RecordTrigger>{RecordTrigger::DestroysUnit}) {
        fail(where, "D-174: \"from\": \"victim\" measures from a destroys_unit trigger's victim (its last model)");
    }
    if (std::any_of(e.steps.begin(), e.steps.end(), step_reads_transport) != o.embarked) {
        fail(where, "D-189: \"from\": \"transport\" goes with a trigger's {\"if\": {\"embarked\": true}} (and it with "
                    "\"from\": \"transport\")");
    }
    // M167 (D-173): or the enemy unit selected to fight that a selected_to_fight trigger names (Mischief Makers: "each
    // time an enemy unit ... is selected to fight, until the end of the phase, ... that enemy unit").
    const bool enemy_selected = o.on == std::vector<RecordTrigger>{RecordTrigger::SelectedToFight} && o.units &&
                                o.units->friendly == std::optional<bool>(false);
    if (e.who == RecordWho::Trigger &&
        ((o.on != std::vector<RecordTrigger>{RecordTrigger::Targeted} && !enemy_selected) || !e.steps.empty() ||
         e.blocks.empty() || e.optional || e.limit != RuleLimit::None || e.models || e.while_unit ||
         e.while_on_battlefield)) {
        // M164 (D-170, own decision): the attacking unit of a targeted trigger (Reorder Reality), blocks only.
        fail(where, "D-170 (own decision): \"who\": \"trigger\" is a targeted trigger's attacking unit (D-173: or an "
                    "enemy unit selected to fight), of blocks only (mandatory, no limit, \"while\" or \"models\")");
    }
    const bool unit_trigger = std::any_of(o.on.begin(), o.on.end(), [](RecordTrigger t) {
        return t == RecordTrigger::SelectedToShoot || t == RecordTrigger::SelectedToFight || t == RecordTrigger::HasShot ||
               t == RecordTrigger::RuleUsed || t == RecordTrigger::HasFought || t == RecordTrigger::DestroysUnit ||
               t == RecordTrigger::DestroysModel || t == RecordTrigger::ModelDestroyed || t == RecordTrigger::Targeted;
    });
    if (unit_trigger && e.who == RecordWho::Army) {
        fail(where, "D-150 (own decision): a unit's trigger (selected, has shot, rule used; M159: has fought, destroys, a "
                    "model destroyed, targeted) is the unit's or its models'");
    }
    // M159 (D-165, own decision): an either trigger about an enemy unit is measured from the rule's models.
    if (o.units && o.units->friendly == std::optional<bool>(false) && e.who == RecordWho::Army &&
        (o.units->within_in != 0 || o.units->visible || o.units->engaged) &&
        std::any_of(o.on.begin(), o.on.end(), either_trigger)) {
        fail(where, "D-165 (own decision): an enemy unit's distance is measured from the rule's unit (not the army's)");
    }
    if (o.by && e.who == RecordWho::Army) fail(where, "D-165: \"by\" is measured from the targeted unit's rule");
    // M159 (D-165): a step about the trigger's unit needs a trigger about one (another unit than the rule's).
    const bool about = std::any_of(o.on.begin(), o.on.end(), [&o](RecordTrigger t) {
        return t == RecordTrigger::Destroyed || t == RecordTrigger::DestroysUnit || t == RecordTrigger::DestroysModel ||
               t == RecordTrigger::ModelDestroyed || t == RecordTrigger::Targeted || t == RecordTrigger::EndsMove ||
               (either_trigger(t) && o.units && o.units->friendly == std::optional<bool>(false)) ||
               // M208 (D-238): the enemy unit that ended the move (Tripwires), with units named.
               (t == RecordTrigger::EndsAnyMove && o.units && o.units->friendly == std::optional<bool>(false)) ||
               (t == RecordTrigger::HasFought && o.destroyed_self);  // M181 (D-198, F9): the enemy unit that fought
    });
    for (const RecordStep& st : e.steps) {
        const bool reads = step_reads_trigger(st);
        const bool destroyed_about = has_trigger(o, RecordTrigger::Destroyed) || has_trigger(o, RecordTrigger::DestroysUnit);
        if (reads && destroyed_about) {
            // Own decision: the unit it is about is destroyed (no models to measure from or wound).
            fail(where, "D-165 (own decision): a destroyed or destroys_unit trigger's unit is destroyed (no step is "
                        "about it: \"trigger\")");
        }
        if (reads && !about) {
            fail(where, "D-165: \"trigger\" is the unit a destroyed, destroys, model destroyed, targeted or ends_move "
                        "trigger is about (or an enemy unit's set_up, selected_to_move, test_taken, declares_charge or "
                        "ends_charge_move)");
        }
    }
    if (has_trigger(o, RecordTrigger::ModelDestroyed) && e.who == RecordWho::Models) {
        fail(where, "D-165 (own decision): a model_destroyed rule is its unit's (\"who\": \"unit\")");
    }
    // M159 (D-165, own decision): a step's "own" selection is the rule's own (a selection of this effect's subject).
    if (o.units && o.units->own && e.who == RecordWho::Army) fail(where, "D-165: \"own\" is a unit's selection");
    if (o.wounded && e.who != RecordWho::Models) fail(where, "D-150: \"wounded\" is the rule's own model's");
    // M150 (D-152, own decisions): a move is a unit's (its subject's) last step; a redeploy is the army's, after
    // deployment, and the effect's only step.
    if (o.unengaged && e.who == RecordWho::Army) fail(where, "D-152: \"unengaged\" is the rule's unit's");
    if (e.who == RecordWho::Selected && std::any_of(e.steps.begin(), e.steps.end(), [](const RecordStep& x) {
            return std::holds_alternative<RecordMoveStep>(x) || std::holds_alternative<RecordRedeploy>(x);
        })) {
        fail(where, "D-164 (own decision): a selected unit's effect has no move or redeploy step");
    }
    for (std::size_t k = 0; k < e.steps.size(); ++k) {
        if (std::holds_alternative<RecordMoveStep>(e.steps[k])) {
            if (k + 1 != e.steps.size() || e.who == RecordWho::Army) {
                fail(where, "D-152 (own decision): a move is its unit's, the effect's last step");
            }
        }
        if (std::holds_alternative<RecordRedeploy>(e.steps[k])) {
            if (e.steps.size() != 1 || !e.blocks.empty() || o.on != std::vector<RecordTrigger>{RecordTrigger::Deployed} ||
                e.who != RecordWho::Army) {
                fail(where, "D-152 (own decision): a redeploy is the army's only step, \"after both players have deployed "
                            "their armies\" (\"on\": \"deployed\", \"who\": \"army\")");
            }
        }
    }
    check_no_nested_move(e, o, where);  // M159 (D-165)
    for (std::size_t k = 0; k < e.steps.size(); ++k) {
        if (const auto* x = std::get_if<RecordToReserves>(&e.steps[k])) {
            // M160 (D-166, own decisions): the rule's unit (or the units it selected), the effect's last step.
            if (k + 1 != e.steps.size()) fail(where, "D-166 (own decision): \"to_reserves\" is the effect's last step");
            if (e.who == RecordWho::Selected || (x->units == RecordUnits::Subject && e.who == RecordWho::Army)) {
                fail(where, "D-166 (own decision): \"to_reserves\": \"subject\" is the rule's unit's (\"who\": \"unit\" or "
                            "\"this_model\"); an army's rule removes the units it selected (\"selected\")");
            }
        }
        if (const auto* x = std::get_if<RecordRollStep>(&e.steps[k]); x != nullptr && x->success_stationary) {
            // M160 (D-166, M6): "each time an enemy unit ... is selected to Fall Back, you can roll one D6".
            const bool fall_back = o.on == std::vector<RecordTrigger>{RecordTrigger::SelectedToMove} &&
                                   o.moves == std::vector<MoveType>{MoveType::FallBack} && o.units &&
                                   o.units->friendly == std::optional<bool>(false);
            if (!fall_back || e.steps.size() != 1) {
                fail(where, "D-166 (own decision): \"remain_stationary\" is the only step of a selected_to_move rule "
                            "about an enemy unit selected to Fall Back (\"moves\": [\"fall_back\"], \"units\": "
                            "{\"side\": \"enemy\", ...})");
            }
        }
    }
    if (has_trigger(o, RecordTrigger::Deployed) &&
        (e.steps.size() != 1 || !std::holds_alternative<RecordRedeploy>(e.steps.front()))) {
        fail(where, "D-152 (own decision): a deployed trigger's effect is a redeploy");
    }
    if (has_trigger(o, RecordTrigger::OpponentGainsCp) &&
        (o.on.size() != 1 || e.optional || !e.blocks.empty() || e.steps.size() != 1 ||
         !std::holds_alternative<RecordRollStep>(e.steps.front()) ||
         std::get<RecordRollStep>(e.steps.front()).cp < 1)) {
        // M181 (D-198, F6): Spy Network's "roll one D6: on a 2+, you also gain 1CP".
        fail(where, "D-198 (own decision): an opponent_gains_cp rule is a mandatory D6 for CP, alone");
    }
    // M164 (D-170): an optional one is offered in a window just after the use (WindowTiming::AfterRuleUsed).
    // M168 (D-174): but a roll of options (no unit is its subject: Creations of Bile's army).
    if (e.who == RecordWho::Army && std::any_of(e.steps.begin(), e.steps.end(), [](const RecordStep& x) {
            const auto* roll = std::get_if<RecordRollStep>(&x);
            return roll != nullptr && roll->option_dice == 0;
        })) {
        fail(where, "D-150 (own decision): a roll is made for the rule's unit (its who is the unit or its models)");
    }
    for (const RecordStep& st : e.steps) {
        if (const auto* x = std::get_if<RecordSelect>(&st)) {
            // M159 (D-165): or a has_fought trigger's.
            if (x->hit && !has_trigger(o, RecordTrigger::HasShot) && !has_trigger(o, RecordTrigger::HasFought)) {
                fail(where, "D-150: \"hit\" units are a has_shot trigger's (M159: or has_fought's)");
            }
            // M181 (D-198, F5): the units a named weapon targeted are a rule's has_shot trigger's (as they were).
            // M209 (D-239, F2): or its targets_selected trigger's ("just after selecting a target for this model's ...").
            if (x->targets && !x->weapons.empty() && o.on != std::vector<RecordTrigger>{RecordTrigger::HasShot} &&
                o.on != std::vector<RecordTrigger>{RecordTrigger::TargetsSelected}) {
                fail(where, "D-198: the units a named weapon targeted (\"targets\" with \"weapons\") are a has_shot "
                            "trigger's (D-239: or a targets_selected one's)");
            }
        }
        if (const auto* x = std::get_if<RecordHeal>(&st); x != nullptr && x->units == RecordUnits::Selected) {
            check_heal_selected(e, where);
        }
    }
    check_selected_steps(e, where);
    for (const RecordBlock& b : e.blocks) {
        if (const auto* g = std::get_if<RecordGrant>(&b)) {
            // M168b (D-175): a triggered effect's keyword lasts as its entry does (Soul Link's PSYKER; written and
            // stripped as a stratagem's, M165), where D-150 refused it ("it waits").
            // M158 (D-164): or the selected units' for the effect's lifetime (written at the selection, removed with it).
            // M181 (D-198, F2): or the unit's until the attacking unit has attacked ("that VEHICLE unit has the Feel No
            // Pain 5+ ability until that enemy unit has resolved its attacks": Adept of the Omnissiah), written and
            // removed with the entry as a selected unit's.
            // M206 (D-236): or the unit's for any lifetime of its entry but the battle ("This unit has Deep Strike until
            // the start of your next Shooting phase": Covert Stealth Team), written and removed with the entry as those.
            const bool for_entry = e.who == RecordWho::Unit && e.lifetime != RuleLifetime::Battle;
            if (g->core_ability && e.who != RecordWho::Selected && !for_entry &&
                (e.lifetime != RuleLifetime::Battle || e.who != RecordWho::Models)) {
                fail(where, "D-150 (own decision): a triggered core ability is the bearer's for the battle (written into "
                            "the model)");
            }
        } else if (const auto* m = std::get_if<RecordModify>(&b)) {
            // M158 (D-164): or of the attacks against a selected unit ("each time an attack targets that unit").
            // M178 (D-195, F2): or against the rule's own unit ("attacks that target this unit have -1 to hit rolls":
            // Bladeguard, Shrouding), read through the entry as the selected unit's are.
            if (m->value == ModifiedValue::AuraRange ||
                (m->attacks.against && e.who != RecordWho::Selected && e.who != RecordWho::Unit)) {
                fail(where, "D-150 (own decision): a triggered modify is of the subject's own values and attacks");
            }
        } else if (const auto* ig = std::get_if<RecordIgnoreModifiers>(&b);
                   ig != nullptr && e.who == RecordWho::Selected && !ig->attacks.against) {
            // M178 (D-195, F3): the selected unit's attacks ignore modifiers for the effect's lifetime ("That VEHICLE
            // model's attacks can ignore modifiers to hit rolls and wound rolls until the start of your next Movement
            // phase": Blessing of the Omnissiah), read through the entry by record_attack_effects.
        } else if (std::holds_alternative<RecordSetUpPermission>(b) && e.who == RecordWho::Selected &&
                   std::any_of(e.steps.begin(), e.steps.end(), [](const RecordStep& st) {
                       const auto* x = std::get_if<RecordSelect>(&st);
                       return x != nullptr && x->in_reserves;
                   })) {
            // M179 (D-196, F5): a set-up permission for the units in Strategic Reserves the rule selected (High King of
            // Fenris), read by arrival_rules through the entry.
        } else if (std::holds_alternative<RecordSetUpPermission>(b) && e.who == RecordWho::Unit &&
                   std::any_of(e.steps.begin(), e.steps.end(), [](const RecordStep& st) {
                       const auto* x = std::get_if<RecordToReserves>(&st);
                       return x != nullptr && x->units == RecordUnits::Subject;
                   })) {
            // M181b (D-199, F2): a set-up permission for its own unit, which its "to_reserves" step places into Strategic
            // Reserves (Mist-wreathed Shadow Realms, Acrobatic Escape), read by arrival_rules through the entry.
        } else if (std::holds_alternative<RecordRollChange>(b) || std::holds_alternative<RecordIgnoreModifiers>(b) || std::holds_alternative<RecordConsolidation>(b) ||
                   std::holds_alternative<RecordFightOnDeath>(b) ||
                   std::holds_alternative<RecordBattleShockStep>(b) || std::holds_alternative<RecordSetUpPermission>(b) ||
                   std::holds_alternative<RecordSurge>(b)) {
            // M160 (D-166): and advance, deny_set_up, move_through, pile_in and enemy_fall_back (a set-up permission
            // and a surge move by a rule are a unit's own ability). M162 (D-168): and eligible (Twisted Doctrine).
            // M165 (D-171): and cover (Naturalised Camoflage's selected units), read by record_cover through the entry.
            fail(where, "D-150 (own decision): a triggered effect's blocks are modify, grant, critical, reroll, eligible, set "
                        "and cover (M160: advance, deny_set_up, move_through, pile_in, enemy_fall_back)");
        } else if (const auto* x = std::get_if<RecordReroll>(&b)) {
            // M168 (D-174): an optional use's re-roll may be optional too (Protean Purpose's "you can re-roll").
            if (e.optional && !x->optional) {
                fail(where, "D-150: a triggered effect's re-roll is optional by its own \"decision\"");
            }
            if (reroll_face_limit(x->dice) == 0 && !x->optional) {
                fail(where, "D-150: re-rolling \"any\" or \"one\" of a roll is the roller's decision (its \"decision\")");
            }
        }
        // M178 (D-195, F6): a triggered effect may set a die ("This unit can change that advance roll to a 6": Veil of
        // Time), the roller's decision as a stratagem's set is (D-191, roll_rule_optional).

    }
    if (e.steps.empty() && e.blocks.empty()) fail(where, "D-150: a triggered effect does something");
    if (e.who == RecordWho::Army && !e.blocks.empty() && std::any_of(e.steps.begin(), e.steps.end(), [](const RecordStep& x) {
            return std::holds_alternative<RecordTest>(x) || std::holds_alternative<RecordMortalWounds>(x);
        })) {
        fail(where, "D-150 (own decision): an army's triggered effect with tests has no persisting blocks");
    }
}

// M149 (D-151): what a stratagem's effect may be (own decisions: what the records need, each applied whole). Its
// blocks persist for its targets ("who": the unit, 15.01.03) for its "for"; its steps are resolved for each target.
void check_stratagem_effect(const RecordEffect& e, const RecordOn& when, const RecordTarget& target,
                            const std::string& where) {
    // M159 (D-165, own decision): a stratagem's "trigger" is its WHEN's enemy unit (an enemy unit that ended a move, was
    // set up, selected to move, tested, declared or ended a charge): the window's unit.
    // M165 (D-171): and the enemy unit that has selected its targets ("That enemy unit must take a Battle-shock test":
    // Savage Roar).
    const bool about = when.units && when.units->friendly == std::optional<bool>(false) &&
                       std::any_of(when.on.begin(), when.on.end(), [](RecordTrigger t) {
                           return t == RecordTrigger::EndsMove || t == RecordTrigger::TargetsSelected || either_trigger(t);
                       });
    for (const RecordBlock& b : e.blocks) {
        if (const auto* g = std::get_if<RecordGrant>(&b)) {
            // M163 (D-169): "until the end of the battle, your unit has the DAEMON keyword" (Daemonic Possession): a keyword
            // for the battle, of no option, written into the target's models when the stratagem is used.
            // M165 (D-171): for any lifetime, removed when its entry ends ("Until the start of your next Command phase,
            // your unit has the SYNAPSE keyword": Adaptive Optimisation).
            // M188 (D-214, SM1): or the one model its effect's only step selects ("that friendly NECRONS model has the
            // CRYPTEK keyword": Synergistic Empowerment).
            const bool model_selected = e.who == RecordWho::Selected && e.steps.size() == 1 &&
                                        std::holds_alternative<RecordSelectModel>(e.steps.front()) && !e.models;
            if (!g->keyword.empty() && !model_selected && (e.who != RecordWho::Unit || e.steps.size() > 0 || e.models)) {
                fail(where, "D-151 (own decision): a stratagem's keyword is its target unit's (M165, D-171: no steps or "
                            "\"models\"; M188: or the model its one select_model step selects)");
            }
        } else if (const auto* m = std::get_if<RecordModify>(&b)) {
            // M158 (D-164): and its units' characteristics and tests (W1: a selected unit's too). M165 (D-171): or another
            // rule's aura range from its target unit's models.
            if (m->value == ModifiedValue::AuraRange && (e.who != RecordWho::Unit || m->rule.empty())) {
                fail(where, "D-151 (own decision): a stratagem modifies its units' own values and attacks (M165: or "
                            "another rule's aura range from them)");
            }
        } else if (std::holds_alternative<RecordFightOnDeath>(b) &&
                   (std::get<RecordFightOnDeath>(b).melee || !std::get<RecordFightOnDeath>(b).roll)) {
            // M162 (D-168): with its roll's modifiers (Eternal Hate's "adding 1 if it is a KHORNE unit").
            fail(where, "D-165 (own decision): a stratagem's fight on death is Death Frenzy's (a D6, M151; M162: modified)");
        } else if (!std::holds_alternative<RecordCritical>(b) && !std::holds_alternative<RecordConsolidation>(b) &&
                   !std::holds_alternative<RecordEligible>(b) && !std::holds_alternative<RecordFightOnDeath>(b) &&
                   !std::holds_alternative<RecordHandWritten>(b) && !std::holds_alternative<RecordAdvance>(b) &&
                   !std::holds_alternative<RecordDenySetUp>(b) && !std::holds_alternative<RecordMoveThrough>(b) &&
                   !std::holds_alternative<RecordPileIn>(b) && !std::holds_alternative<RecordEnemyFallBack>(b) &&
                   !std::holds_alternative<RecordNoCover>(b) && !std::holds_alternative<RecordIneligible>(b) &&
                   !std::holds_alternative<RecordTargetableWithin>(b) && !std::holds_alternative<RecordReroll>(b) &&
                   !std::holds_alternative<RecordRider>(b) && !std::holds_alternative<RecordIgnoreModifiers>(b) &&
                   !std::holds_alternative<RecordSetUpPermission>(b) && !std::holds_alternative<RecordBlast>(b) &&
                   !std::holds_alternative<RecordDeadlyDemise>(b) && !std::holds_alternative<RecordRetaliate>(b) &&
                   !std::holds_alternative<RecordGrant>(b) && !std::holds_alternative<RecordSurgeOptions>(b) &&
                   !std::holds_alternative<RecordDisembark>(b) && !std::holds_alternative<RecordRemoveAbility>(b) &&
                   !std::holds_alternative<RecordRapidFireRange>(b) && !std::holds_alternative<RecordSetRoll>(b) &&
                   !m203_stratagem_block(b) &&
                   !std::holds_alternative<RecordOrders>(b)) {  // M202 (D-232): OR3's and OR4's, for its lifetime
            // M175 (D-191, F4): a roll change's set (Sudden Onslaught: "can change its advance rolls to a 6").
            // M174b (D-189): disembark_within (Aggressive Disembarkation), remove (Forged in Fire), rapid_fire.
            // M168b (D-175): surge_options (Synaptic Goading).
            // M150 (D-152): and a consolidation's (Overrun). M151 (D-153): eligibility (Black Crusade), fighting on
            // death (Death Frenzy) and a hand-written rule. M160 (D-166): advance, deny_set_up, move_through, pile_in and
            // enemy_fall_back. M161 (D-167, G4): no_cover, ineligible and targetable_within (Unseen Lurkers). M162
            // (D-168): reroll (Pitiless Hunters) and rider (Ruination's Bounty). M165 (D-171): ignore_modifiers
            // (Swarm-guided Salvoes) and set_up (Seeded Broods).
            fail(where, "D-151 (own decision): a stratagem's blocks are modify, grant, critical, consolidation, eligible, "
                        "fight_on_death and hand_written (M160: advance, deny_set_up, move_through, pile_in, "
                        "enemy_fall_back; M161: no_cover, ineligible, targetable_within; M162: reroll, rider; M165: "
                        "ignore_modifiers, set_up; M175: roll_change's set; the others wait)");
        }
    }
    check_no_nested_move(e, when, where);  // M159 (D-165)
    for (std::size_t k = 0; k < e.steps.size(); ++k) {
        if (std::holds_alternative<RecordRedeploy>(e.steps[k])) fail(where, "D-152: a redeploy is a deployed rule's");
        if (std::holds_alternative<RecordMoveStep>(e.steps[k]) && k + 1 != e.steps.size()) {
            fail(where, "D-152 (own decision): a move is the effect's last step");
        }
        if (std::holds_alternative<RecordToReserves>(e.steps[k]) && k + 1 != e.steps.size()) {
            fail(where, "D-166 (own decision): \"to_reserves\" is the effect's last step");  // M160
        }
    }
    check_selected_steps(e, where);
    for (const RecordStep& st : e.steps) {
        if (std::holds_alternative<RecordCp>(st)) {
            // M151 (D-153): and a choice (Predatory Imperative's Hyper-adaptation). M159 (D-165): and a test, a pool and
            // ending battle-shock (K1, K2, C2).
            fail(where, "D-151 (own decision): a stratagem's steps are select, choose, mortal_wounds, roll, heal (M159: "
                        "test, pool, end_battle_shock)");
        }
        if (const auto* x = std::get_if<RecordHeal>(&st); x != nullptr && x->units == RecordUnits::Selected) {
            check_heal_selected(e, where);
        }
        if (step_reads_trigger(st) && !about) {
            fail(where, "D-165 (own decision): a stratagem's \"trigger\" is the enemy unit its WHEN names (\"units\": "
                        "{\"side\": \"enemy\"}) as it ends a move, is set up, selected to move, tested, or declares or "
                        "ends a charge");
        }
        // M165 (D-171): beside other steps for a TARGET of one unit (its WHEN's: "Your unit immediately Regenerates",
        // Rapacious Hunger), where no other target shares the choice.
        // M168 (D-174): or one unit near the WHEN's (Reclaim Biomass: "One HARVESTER unit ... within 6\" of that
        // destroyed unit").
        // M168b (D-175): or one unit of its own ("One TYRANIDS unit from your army, wholly within 9\" of one or more
        // Tunnel Markers": Replenishing Swarms' choice, then its heal).
        const bool one_target = target.up_to == 1 && target.up_to_units.empty();
        if (const auto* x = std::get_if<RecordChoose>(&st); x != nullptr && e.steps.size() != 1 && !one_target) {
            fail(where, "D-153 (own decision): a stratagem's choice is its effect's only step (made once for its targets; "
                        "M165: beside other steps for its WHEN's one unit)");
        }
        // M165 (D-171): or a has_shot WHEN's ("Select one enemy unit hit by those attacks": Tanglestrike Rounds).
        if (const auto* x = std::get_if<RecordSelect>(&st); x != nullptr && x->hit &&
            when.on != std::vector<RecordTrigger>{RecordTrigger::HasShot}) {
            fail(where, "D-151: \"hit\" units are a has_shot trigger's (M165: a stratagem's has_shot WHEN's)");
        }
        if (const auto* x = std::get_if<RecordSelect>(&st); x != nullptr && x->units.own) {
            fail(where, "D-165 (own decision): \"own\" is a triggered effect's selection");
        }
        if (const auto* x = std::get_if<RecordRollStep>(&st); x != nullptr && x->table.empty()) {
            fail(where, "D-151 (own decision): a stratagem's roll is a table");
        }
    }
    if (e.steps.empty() && e.blocks.empty()) fail(where, "D-151: a stratagem's effect does something");
}

// M160 (D-166, own decision): the blocks read for the whole unit (its Advance and Charge rolls, its moves' distances, a
// surge move, its set-ups, the enemy units Falling Back from it), never for one model: an effect of the unit, of the
// units it selected or of the army's units (a rule's own models, "leaders" or "models" would not be read).
bool unit_level_block(const RecordBlock& b) {
    if (const auto* m = std::get_if<RecordModify>(&b)) {
        return m->value == ModifiedValue::AdvanceRoll || (m->value == ModifiedValue::ChargeRoll && !m->charge_target);
    }
    if (const auto* ig = std::get_if<RecordIgnoreModifiers>(&b)) {
        return std::any_of(ig->values.begin(), ig->values.end(), [](ModifiedValue v) {
            return v == ModifiedValue::AdvanceRoll || v == ModifiedValue::ChargeRoll;
        });
    }
    if (const auto* a = std::get_if<RecordAdvance>(&b)) return !a->forbidden;
    if (const auto* c = std::get_if<RecordConsolidation>(&b)) return c->set != 0;
    return std::holds_alternative<RecordSetUpPermission>(b) || std::holds_alternative<RecordSurge>(b) ||
           std::holds_alternative<RecordPileIn>(b) || std::holds_alternative<RecordEnemyFallBack>(b);
}

// M160 (D-166): where each new block is read (own decisions: what the rows need, each read on every path it is
// allowed on), checked once the whole effect is read.
void check_m160_blocks(const RecordEffect& e, bool stratagem, const std::string& where) {
    const bool passive = !e.trigger && !stratagem;
    for (const RecordBlock& b : e.blocks) {
        if (unit_level_block(b)) {
            if (e.who == RecordWho::Models || e.who == RecordWho::Leaders || e.models) {
                fail(where, "D-166 (own decision): an Advance or Charge roll's modifier, an advance, a set-up permission, a "
                            "surge move, a pile-in or consolidation distance and enemy_fall_back are the whole unit's "
                            "(\"who\": \"unit\"; no \"models\")");
            }
        }
        if (std::holds_alternative<RecordSetUpPermission>(b)) {
            // Read for a unit in Reserves, where no "while" (on the battlefield) holds and no trigger or stratagem
            // target reaches it (a stratagem's target in Reserves waits, D-166).
            // M165 (D-171): or a stratagem's on a unit in Reserves (checked with its TARGET), for its "for".
            // M179 (D-196, F5): or a triggered rule's on the units in Strategic Reserves it selected ("select up to one
            // friendly SPACE WOLVES unit in strategic reserves": High King of Fenris).
            const bool reserves_selection =
                e.trigger && e.who == RecordWho::Selected &&
                std::any_of(e.steps.begin(), e.steps.end(), [](const RecordStep& st) {
                    const auto* x = std::get_if<RecordSelect>(&st);
                    return x != nullptr && x->in_reserves;
                });
            // M181b (D-199, F2): or a triggered rule's on its own unit that its "to_reserves" step places into Strategic
            // Reserves, for its "for" ("Place this unit in strategic reserves. This unit can make an ingress move in your
            // next Movement phase": Mist-wreathed Shadow Realms, Acrobatic Escape); only such a permission is
            // "repositioned".
            const bool own_reserves =
                e.trigger && e.who == RecordWho::Unit && !stratagem &&
                std::any_of(e.steps.begin(), e.steps.end(), [](const RecordStep& st) {
                    const auto* x = std::get_if<RecordToReserves>(&st);
                    return x != nullptr && x->units == RecordUnits::Subject;
                });
            if ((!passive && !stratagem && !reserves_selection && !own_reserves) ||
                (e.when != RecordWhen::Always && e.when != RecordWhen::Led) || e.while_unit || e.while_on_battlefield) {
                fail(where, "D-166 (own decision): a set-up permission is the unit's own ability, always or while led "
                            "(no trigger, aura or \"while\"; M165: or a stratagem's on a unit in Strategic Reserves)");
            }
            if (std::get<RecordSetUpPermission>(b).repositioned != own_reserves) {
                fail(where, "D-199: a \"repositioned\" set-up permission is a triggered rule's, for its own unit that its "
                            "\"to_reserves\" step places into Strategic Reserves (and only such a permission is)");
            }
        }
        if (std::holds_alternative<RecordSurge>(b) && (!passive || e.when == RecordWhen::Aura)) {
            fail(where, "D-166 (own decision): a surge move by a rule is a unit's own (or its army's) ability: its trigger "
                        "is the block's own (an enemy unit has shot); a stratagem's surge move waits");
        }
        if (const auto* a = std::get_if<RecordAdvance>(&b)) {
            const bool aura_on_enemies = e.when == RecordWhen::Aura && e.aura.units.friendly == std::optional<bool>(false) &&
                                         !e.aura.models;
            if (a->forbidden && (!passive || !aura_on_enemies)) {
                fail(where, "D-166 (own decision): \"forbidden\" is an aura on enemy units (\"units\": {\"side\": "
                            "\"enemy\"}; Advance moves started or ended within its range)");
            }
            if (!a->forbidden && e.when == RecordWhen::Aura) {
                fail(where, "D-166 (own decision): an Advance with no roll is the unit's own (no aura)");
            }
        }
        const bool own_only = std::holds_alternative<RecordDenySetUp>(b) || std::holds_alternative<RecordMoveThrough>(b) ||
                              std::holds_alternative<RecordPileIn>(b) || std::holds_alternative<RecordEnemyFallBack>(b) ||
                              (std::holds_alternative<RecordConsolidation>(b) && std::get<RecordConsolidation>(b).set != 0);
        if (own_only && e.when == RecordWhen::Aura) {
            fail(where, "D-166 (own decision): deny_set_up, move_through, pile_in, a consolidation's \"set\" and "
                        "enemy_fall_back are the rule's own unit's (no aura)");
        }
        if (const auto* c = std::get_if<RecordConsolidation>(&b); c != nullptr && passive) {
            // M150 (D-152): Overrun's (a Normal move instead, the extra distance's condition) is a stratagem's; M160
            // (D-166, M5): a distance set or added is a unit's own too.
            if (c->end_engaged || c->normal_move_in != 0) {
                fail(where, "D-152 (own decision): a consolidation block with \"end_engaged\" or \"or_normal_move\" is a "
                            "stratagem's (\"until the end of the phase\")");
            }
            if (e.who != RecordWho::Unit) fail(where, "D-166 (own decision): a consolidation's distance is the unit's");
        }
    }
}

// M161 (D-167): where each of M161's blocks is read.
void check_m161_blocks(const RecordEffect& e, bool stratagem, const std::string& where) {
    const bool passive = !e.trigger && !stratagem;
    const bool unconditional = passive && e.when == RecordWhen::Always &&
                               (!e.while_unit || static_filter(*e.while_unit)) && !e.while_on_battlefield && !e.models &&
                               e.who == RecordWho::Unit;
    for (const RecordBlock& b : e.blocks) {
        const bool unit_level = std::holds_alternative<RecordNoCover>(b) || std::holds_alternative<RecordIneligible>(b) ||
                                std::holds_alternative<RecordTargetableWithin>(b) ||
                                std::holds_alternative<RecordRider>(b) || std::holds_alternative<RecordOverwatch>(b);
        if (unit_level && (e.who == RecordWho::Models || e.who == RecordWho::Leaders || e.models)) {
            fail(where, "D-167 (own decision): no_cover, ineligible, targetable_within, a rider and overwatch are the "
                        "whole unit's (\"who\": \"unit\"; no \"models\")");
        }
        // M168 (D-174): or a stratagem's for the battle, added as it is used (Eye of the Gods: "until the end of the
        // battle, add 1 to the ... Wounds characteristics of that CHARACTER model").
        const auto* wm = std::get_if<RecordModify>(&b);
        const bool stratagem_wounds = wm != nullptr && stratagem && e.lifetime == RuleLifetime::Battle && !e.while_unit &&
                                      !e.while_on_battlefield && e.when == RecordWhen::Always &&
                                      wm->modifier.op == ModifierOp::Add && wm->modifier.amount.is_fixed();
        if (const auto* m = wm; m != nullptr && m->value == ModifiedValue::Wounds && !stratagem_wounds &&
            (!passive || e.when != RecordWhen::Always || (e.while_unit && !static_filter(*e.while_unit)) ||
             e.while_on_battlefield || e.who == RecordWho::Leaders)) {
            fail(where, "D-167 (own decision): W is added to when the game is built: the unit's or its models' always (no "
                        "trigger, stratagem, aura or \"while\" that reads the battle)");
        }
        // M181 (D-198, F8): Lone Operative lost while a triggered effect's entry holds ("Until that unit has shot, enemy
        // units cannot make use of the Lone Operative ability": Dead-shot), read in play by lone_operative_mm.
        const auto* lost = std::get_if<RecordLoseRule>(&b);
        const bool lone_in_play = lost != nullptr && lost->rule == "Lone Operative" && e.trigger && !stratagem &&
                                  (e.who == RecordWho::Selected || e.who == RecordWho::Unit);
        if (lost != nullptr && !unconditional && !lone_in_play) {
            // Read when the game is built (the rule's attachment is not made): no trigger, aura or condition.
            fail(where, "D-167 (own decision): a rule lost is the army's or unit's always (no trigger, stratagem, aura, "
                        "\"while\" or \"models\")");
        }
        // M163 (D-169): a rider in an aura too (Tempting Addendum's "while within 3\" of the bearer"), read for the
        // tested unit as every aura's blocks are.
    }
}

// M173 (D-180): where the Combat Doctrines' forms are read.
// M173 (D-180): a filter reads a doctrine, in its own parts or in any filter nested in it, at any depth.
bool filter_reads_doctrine(const RecordUnitFilter& f) {
    if (!f.doctrine.empty()) return true;
    for (const std::vector<RecordUnitFilter>* v :
         {&f.near, &f.every_other, &f.any_of, &f.none_of, &f.all_of, &f.visible_to, &f.army_includes}) {
        if (std::any_of(v->begin(), v->end(), [](const RecordUnitFilter& x) { return filter_reads_doctrine(x); })) {
            return true;
        }
    }
    return false;
}

// M174 (D-187, TR2): a filter (its branches too) that reads whether a unit is entrenched or which doctrines are active.
bool reads_entrenched_or_doctrine(const RecordUnitFilter& f) {
    const auto any = [](const std::vector<RecordUnitFilter>& v) {
        return std::any_of(v.begin(), v.end(), [](const RecordUnitFilter& x) { return reads_entrenched_or_doctrine(x); });
    };
    return f.entrenched.has_value() || !f.doctrine.empty() || any(f.any_of) || any(f.none_of) || any(f.all_of) ||
           any(f.near) || any(f.visible_to) || any(f.every_other);
}

// M174 (D-187, CN3; Codex on PR 141): a filter that compares a unit's T with this unit's ("toughness_at_least_own"),
// at any depth.
bool reads_own_toughness(const RecordUnitFilter& f) {
    if (f.near_toughness_at_least) return true;
    for (const std::vector<RecordUnitFilter>* v : {&f.near, &f.every_other, &f.any_of, &f.none_of, &f.all_of, &f.visible_to,
                                                    &f.army_includes}) {
        if (std::any_of(v->begin(), v->end(), reads_own_toughness)) return true;
    }
    return false;
}

// M174 (D-187): an "entrenched" block's effect is a passive one whose conditions read neither "entrenched" nor
// "doctrine" (reading whether a unit is entrenched reads them: no loop); psyker levels are passive too.
void check_m174_blocks(const RecordEffect& e, bool stratagem, const std::string& where) {
    // The T a "toughness_at_least_own" condition reads is never one its own effect changes: such an effect modifies no T
    // and is no doctrine's (a doctrine's effects are read for every query while doctrines are in play).
    const auto reads = [](const std::optional<RecordUnitFilter>& f) { return f && reads_own_toughness(*f); };
    if (reads(e.while_unit) || reads(e.models) || reads(e.aura.from) || reads_own_toughness(e.aura.units) ||
        reads(e.aura.models)) {
        const bool t = std::any_of(e.blocks.begin(), e.blocks.end(), [](const RecordBlock& b) {
            const auto* m = std::get_if<RecordModify>(&b);
            return m != nullptr && m->value == ModifiedValue::Toughness;
        });
        if (t || !e.doctrine.empty()) {
            fail(where, "D-187: an effect whose condition reads \"toughness_at_least_own\" modifies no T and is no "
                        "doctrine's");
        }
    }
    const bool entrenched = std::any_of(e.blocks.begin(), e.blocks.end(), [](const RecordBlock& b) {
        return std::holds_alternative<RecordEntrenched>(b);
    });
    const bool psyker = std::any_of(e.blocks.begin(), e.blocks.end(), [](const RecordBlock& b) {
        return std::holds_alternative<RecordPsyker>(b);
    });
    if ((entrenched || psyker) && (stratagem || e.trigger || !e.doctrine.empty())) {
        fail(where, "D-187: \"entrenched\", \"psyker_level\" and \"psychic_limit\" are passive blocks");
    }
    if (entrenched && ((e.while_unit && reads_entrenched_or_doctrine(*e.while_unit)) ||
                       (e.when == RecordWhen::Aura && (reads_entrenched_or_doctrine(e.aura.units) ||
                                                       (e.aura.from && reads_entrenched_or_doctrine(*e.aura.from)))))) {
        fail(where, "D-187 (own decision): an \"entrenched\" block's conditions read neither \"entrenched\" nor "
                    "\"doctrine\"");
    }
}

// M174b (D-189): the blocks read where a unit embarks, is mustered, is targeted with a stratagem or disembarks, or when
// the game is built: a passive effect's (or, for "disembark_within", a stratagem's), with no condition that could change
// while they are read.
void check_m174b_blocks(const RecordEffect& e, bool stratagem, const std::string& where) {
    for (const RecordBlock& b : e.blocks) {
        const auto* d = std::get_if<RecordDisembark>(&b);
        const bool passive_only = std::holds_alternative<RecordNoEmbark>(b) ||
                                  std::holds_alternative<RecordTransportSpaces>(b) ||
                                  std::holds_alternative<RecordEmbarkAsBodyguard>(b) ||
                                  std::holds_alternative<RecordAddWeapon>(b) ||
                                  std::holds_alternative<RecordExplosives>(b) || (d != nullptr && d->mode);
        if (passive_only && (stratagem || e.trigger || !e.doctrine.empty() || e.when != RecordWhen::Always ||
                             e.while_unit || e.models || e.while_on_battlefield || e.who == RecordWho::Leaders)) {
            fail(where, "D-189 (own decision): \"no_embark\", \"transport_spaces\", \"embark_as_bodyguard\", "
                        "\"weapon\", \"explosives\" and \"disembark_mode\" are passive blocks with no condition");
        }
        if (d != nullptr && d->within && !stratagem) {
            fail(where, "D-189 (own decision): \"disembark_within\" is a stratagem's (its TARGET the embarked unit)");
        }
        if (std::holds_alternative<RecordNoStratagems>(b) &&
            (stratagem || e.trigger || !e.doctrine.empty() ||
             (e.when != RecordWhen::Always && e.when != RecordWhen::Aura))) {
            fail(where, "D-189 (own decision): \"no_stratagems\" is a passive block or an aura's");
        }
        if (std::holds_alternative<RecordAddWeapon>(b) && e.who != RecordWho::Models) {
            fail(where, "D-189: a weapon is added to the rule's own models (\"who\": \"this_model\" or \"bearer\")");
        }
        if (std::holds_alternative<RecordExplosives>(b) && e.blocks.size() != 1) {
            fail(where, "D-189 (own decision): an \"explosives\" block is an effect of its own");
        }
    }
}

void check_doctrine_parts(const RecordEffect& e, bool stratagem, const std::string& where) {
    const auto doctrine_block = [](const RecordBlock& b) { return std::holds_alternative<RecordDoctrine>(b); };
    const bool has_doctrine_block = std::any_of(e.blocks.begin(), e.blocks.end(), doctrine_block);
    if (!e.doctrine.empty()) {
        // A doctrine's blocks hold while it is active: no steps, no doctrine of its own, and nothing written into the
        // models when the game is built (a core ability or keyword granted).
        if (!e.steps.empty() || has_doctrine_block) {
            fail(where, "D-180: a doctrine's effect is blocks (no steps, no doctrine blocks)");
        }
        for (const RecordBlock& b : e.blocks) {
            if (const auto* g = std::get_if<RecordGrant>(&b); g != nullptr && (g->core_ability || !g->keyword.empty())) {
                fail(where, "D-180 (own decision): a doctrine grants no core ability or keyword (written when the game is "
                            "built)");
            }
            if (const auto* w = std::get_if<RecordModify>(&b); w != nullptr && w->value == ModifiedValue::Wounds) {
                fail(where, "D-180 (own decision): a doctrine adds no W (added when the game is built)");
            }
            // The blocks read for a unit through the effects that hold for it (for_each_effect), so a doctrine's hold
            // only while it is active: a characteristic, roll or attack's modifier (not an aura's range, read from the
            // rule's own models), a weapon ability granted, a critical, cover, Ignore Modifiers, a re-roll or roll
            // change, and eligibility.
            const auto* m = std::get_if<RecordModify>(&b);
            const bool read = (m != nullptr && m->value != ModifiedValue::AuraRange) ||
                              std::holds_alternative<RecordGrant>(b) || std::holds_alternative<RecordCritical>(b) ||
                              std::holds_alternative<RecordCover>(b) || std::holds_alternative<RecordIgnoreModifiers>(b) ||
                              std::holds_alternative<RecordRollChange>(b) || std::holds_alternative<RecordReroll>(b) ||
                              std::holds_alternative<RecordSetRoll>(b) || std::holds_alternative<RecordEligible>(b);
            if (!read) {
                fail(where, "D-180 (own decision): a doctrine's blocks are \"modify\" (not an aura's range), \"grant\", "
                            "\"critical\", \"cover\", \"ignore_modifiers\", \"roll_change\", \"reroll\", \"set\" and "
                            "\"eligible\"");
            }
        }
        return;
    }
    int doctrine_steps = 0;
    for (const RecordStep& st : e.steps) {
        const auto* d = std::get_if<RecordDoctrineStep>(&st);
        if (d == nullptr) continue;
        ++doctrine_steps;
        if (d->units == RecordUnits::Subject && e.who == RecordWho::Army) {
            fail(where, "D-180: an army's doctrine step names its units (\"units\")");
        }
        if (d->copy && (!e.trigger || e.trigger->on != std::vector<RecordTrigger>{RecordTrigger::RuleUsed})) {
            fail(where, "D-180: \"copy\" is a rule_used rule's (the doctrines the used rule made active)");
        }
    }
    if (doctrine_steps > 1) fail(where, "D-180 (own decision): an effect has one doctrine step");
    if (!has_doctrine_block) return;
    if (e.when == RecordWhen::Aura) fail(where, "D-180 (own decision): a doctrine block is no aura's");
    // Read for the unit as a whole (D-180: a doctrine is active for a unit), so not for some of its models.
    if (e.models || e.who == RecordWho::Models || e.who == RecordWho::Leaders) {
        fail(where, "D-180 (own decision): a doctrine block's effect is a unit's (no \"models\", \"this_model\" or "
                    "\"leaders\")");
    }
    // A doctrine block's effect doesn't read doctrines: what is active never depends on what is active.
    if ((e.while_unit && filter_reads_doctrine(*e.while_unit)) || (e.models && filter_reads_doctrine(*e.models))) {
        fail(where, "D-180 (own decision): an effect with a doctrine block reads no doctrine");
    }
    for (const RecordBlock& b : e.blocks) {
        const auto* d = std::get_if<RecordDoctrine>(&b);
        if (d == nullptr || d->extra.empty()) continue;
        // CD2: an extra selection is the army's while the effect holds: a passive effect of the whole unit, whose "while"
        // is at most "army_includes" (the army's, read once for the side).
        const bool army_while = !e.while_unit || (!e.while_unit->army_includes.empty() && [&] {
            RecordUnitFilter rest = *e.while_unit;
            rest.army_includes.clear();
            return rest == RecordUnitFilter{};
        }());
        if (stratagem || e.trigger || e.models || e.who != RecordWho::Unit || e.when != RecordWhen::Always || !army_while ||
            e.while_on_battlefield) {
            fail(where, "D-180: \"doctrine_extra\" is a passive effect's (no trigger, who or models; \"while\" at most "
                        "\"army_includes\")");
        }
    }
}

// M202 (D-232): where Orders' forms are read.
void check_order_parts(const RecordEffect& e, bool stratagem, const std::string& where) {
    if (!e.order.empty()) {
        // OR1: an Order's blocks hold for a unit while the Order affects it (its entries), so they are a doctrine's
        // (D-180): read for the unit or a model through the effects that hold for it, never written into the models.
        if (stratagem || e.trigger || !e.steps.empty() || e.when != RecordWhen::Always || e.while_unit ||
            e.while_on_battlefield || e.who != RecordWho::Unit || e.limit != RuleLimit::None) {
            fail(where, "D-232: an Order's definition is its blocks (no trigger, steps, condition, who or limit)");
        }
        if (e.models && !static_filter(*e.models)) {
            fail(where, "D-232: an Order's \"models\" are keywords (\"Only ASTRA MILITARUM models gain the benefit\")");
        }
        for (const RecordBlock& b : e.blocks) {
            if (const auto* g = std::get_if<RecordGrant>(&b); g != nullptr && (g->core_ability || !g->keyword.empty())) {
                fail(where, "D-232 (own decision): an Order grants no core ability or keyword (written when the game is "
                            "built)");
            }
            const auto* m = std::get_if<RecordModify>(&b);
            if (m != nullptr && m->value == ModifiedValue::Wounds) fail(where, "D-232 (own decision): an Order adds no W");
            const bool read = (m != nullptr && m->value != ModifiedValue::AuraRange) ||
                              std::holds_alternative<RecordGrant>(b) || std::holds_alternative<RecordCritical>(b) ||
                              std::holds_alternative<RecordCover>(b) || std::holds_alternative<RecordIgnoreModifiers>(b) ||
                              std::holds_alternative<RecordRollChange>(b) || std::holds_alternative<RecordReroll>(b) ||
                              std::holds_alternative<RecordSetRoll>(b) || std::holds_alternative<RecordEligible>(b);
            if (!read) {
                fail(where, "D-232 (own decision): an Order's blocks are a doctrine's (D-180): \"modify\" (not an aura's "
                            "range), \"grant\", \"critical\", \"cover\", \"ignore_modifiers\", \"roll_change\", "
                            "\"reroll\", \"set\" and \"eligible\"");
            }
        }
        return;
    }
    for (const RecordBlock& b : e.blocks) {
        const auto* o = std::get_if<RecordOrders>(&b);
        if (o == nullptr) continue;
        if (o->kind == OrderBlockKind::Allowance && (stratagem || e.trigger)) {
            fail(where, "D-232: an allowance is a passive block (an OFFICER's Orders line)");
        }
        if (o->kind == OrderBlockKind::Share && !stratagem) {
            fail(where, "D-232 (own decision): \"share_orders\" is a stratagem's (its target units share their Orders)");
        }
        if (o->next && e.limit != RuleLimit::None) fail(where, "D-232: \"next\" is a limit of its own");
        if (e.limit != RuleLimit::None && o->kind != OrderBlockKind::Count && o->kind != OrderBlockKind::Also) {
            fail(where, "D-232: an Orders block's effect has a limit only for \"order_count\" and \"order_also\"");
        }
    }
    for (const RecordStep& st : e.steps) {
        const auto* x = std::get_if<RecordIssueOrder>(&st);
        if (x == nullptr) continue;
        if (x->to_trigger && !e.trigger) fail(where, "D-232: \"to\": \"trigger\" is a triggered rule's");
        if (e.who != RecordWho::Unit && e.who != RecordWho::Models) {
            fail(where, "D-232: Orders are issued by the rule's own unit (its OFFICER models)");
        }
    }
}

// effect_of's parts, in the order effect_of reads them.

void check_effect_keys(const Json& j, bool stratagem, const std::string& where) {
    if (stratagem) {
        // M149 (D-151): a stratagem's WHEN, TARGET and CP are the record's; an effect is its blocks and steps, how long
        // they last, and an "if" read as it is used.
        // M168 (D-174): and an aura from its target unit ("when": {"aura": ...}: Swarming Assault), and a retaliation.
        only_keys(j, {"do", "for", "if", "while", "models", "who", "when", "retaliation", "overrides"}, where);
        if (j.contains("when") && !(j.at("when").is_object() && j.at("when").size() == 1 && j.at("when").contains("aura"))) {
            fail(where, "D-174: a stratagem effect's \"when\" is an aura from its target unit (D-187: or a reaction's "
                        "trigger)");
        }
    } else {
        only_keys(j, {"when", "who", "do", "decision", "limit", "limit_for", "limit_as", "for", "while", "models",
                      "cumulative", "replaces", "doctrine", "psychic_level", "order", "to", "activation"},
                  where);
        if (j.contains("to") && !j.contains("order")) fail(where, "D-232: \"to\" is an Order definition's");
    }
}

// The effect's doctrine, retaliation, "while", "models" and "if".
void read_effect_parts(RecordEffect& e, const Json& j, const std::string& where) {
    if (j.contains("doctrine")) {
        // M173 (D-180, CD1): a Combat Doctrine's own effect: its name and its blocks, nothing else.
        only_keys(j, {"doctrine", "do"}, where);
        e.doctrine = text(j, "doctrine", where);
        if (!doctrine_name(e.doctrine)) fail(where, "D-180: a doctrine's name is a lower-case word (\"assault\")");
    }
    if (j.contains("activation")) {
        // M188 (D-214, RP1): the named activation's definition: a triggered effect of steps, mandatory, of its unit.
        only_keys(j, {"activation", "when", "who", "do"}, where);
        e.activation = text(j, "activation", where);
    }
    if (j.contains("order")) {
        // M202 (D-232, OR1): an Order's definition: its name, the units it can be issued to, the models that gain its
        // benefit, and its blocks.
        only_keys(j, {"order", "to", "models", "do"}, where);
        e.order = text(j, "order", where);
        if (j.contains("to")) e.order_to = keyword_filter(j.at("to"), where + " to");
    }
    if (j.contains("retaliation")) {  // M168 (D-174)
        const Json& ret = j.at("retaliation");
        if (ret.is_object()) {
            only_keys(ret, {"count", "unless"}, where + " retaliation");
            e.retaliation_count = text(ret, "count", where + " retaliation");
            if (ret.contains("unless")) e.retaliation_unless = text(ret, "unless", where + " retaliation");
        } else if (ret != true) {
            fail(where, "D-174: \"retaliation\" is true, {\"count\": name} or omitted");
        }
        e.retaliation = true;
    }
    if (j.contains("while")) {
        // M158 (D-164): a condition on the rule's own unit, read whenever the effect's blocks are.
        Json w = j.at("while");
        if (w.is_object() && w.contains("on_battlefield")) {
            if (w.at("on_battlefield") != true) fail(where, "D-164: \"on_battlefield\" is true or omitted");
            e.while_on_battlefield = true;
            w.erase("on_battlefield");
        }
        if (w.is_object() && w.contains("from")) {  // M206 (D-236)
            if (w.at("from") != "unit" || w.size() < 2) {
                fail(where, "D-236: a \"while\"'s \"from\": \"unit\" measures its other parts from the rule's whole unit");
            }
            e.while_from_unit = true;
            w.erase("from");
        }
        if (!w.is_object() || (w.empty() && !e.while_on_battlefield)) fail(where, "D-164: \"while\" is a condition");
        if (!w.empty()) {
            e.while_unit = unit_filter(w, where + " while");
            if (e.while_unit->friendly) fail(where, "D-164: \"while\" is the rule's own unit's (no side)");
        }
    }
    if (j.contains("models")) {
        // M158 (D-164): the unit's models the blocks hold for (W3).
        e.models = unit_filter(j.at("models"), where + " models", false, true);
        // M207 (D-237): or of branches of those ("any_of": OFFICER by the keyword or by the model types).
        if (e.models->friendly || !static_filter(*e.models)) {
            fail(where, "D-164: an effect's \"models\" are of model keywords, types or \"bodyguard\"");
        }
    }
    if (j.contains("if")) {
        const Json& c = j.at("if");
        if (!c.is_object() || c.size() != 1 || !c.contains("in_aura")) {
            fail(where, "D-151: a stratagem effect's condition read is {\"in_aura\": rule}");
        }
        e.if_in_aura = text(c, "in_aura", where);
    }
}

void read_effect_when(RecordEffect& e, const Json& j, const RuleRecord& r, const std::string& where) {
    if (j.contains("when")) {
        const Json& w = j.at("when");
        if (w.is_object() && w.contains("on")) {
            e.trigger = on_of(w, where + " when");  // M148 (D-150)
        } else {
            if (!w.is_object() || w.size() != 1) fail(where, "D-148: \"when\" is one condition");
            if (w.contains("aura")) {
                e.when = RecordWhen::Aura;
                e.aura = aura_of(w.at("aura"), r, where + " aura");
            } else if (w.contains("while")) {
                const Json& c = w.at("while");
                if (c == Json{{"led", true}}) {
                    e.when = RecordWhen::Led;
                } else if (c.is_object() && c.size() == 1 && c.contains("wounds_remaining")) {
                    // M151 (D-153): a model's wounds remaining (a datasheet's damaged profile).
                    const Json& wr = c.at("wounds_remaining");
                    only_keys(wr, {"from", "to"}, where + " wounds_remaining");
                    if (!wr.contains("from") || !wr.contains("to")) fail(where, "D-153: wounds remaining are \"from\" X \"to\" Y");
                    e.when = RecordWhen::WoundsRemaining;
                    e.wounds_from = integer(wr.at("from"), "from", where);
                    e.wounds_to = integer(wr.at("to"), "to", where);
                    if (e.wounds_from < 1 || e.wounds_to < e.wounds_from) {
                        fail(where, "D-153: wounds remaining are a range of 1 or more (\"from\" <= \"to\")");
                    }
                } else {
                    fail(where, "D-153: the conditions read are {\"led\": true} (19.04) and {\"wounds_remaining\": "
                                "{\"from\": X, \"to\": Y}}");
                }
            } else {
                only_keys(w, {"aura", "while"}, where + " when");
            }
        }
    }
}

// The effect's "who" and "for".
void read_effect_who(RecordEffect& e, const Json& j, bool stratagem, const std::string& where) {
    if (j.contains("who")) {
        if (e.when == RecordWhen::Aura) fail(where, "D-148: an aura's \"units\" are its who (22.01)");
        const std::string who = text(j, "who", where);
        if (stratagem && who != "selected") fail(where, "D-164: a stratagem's who is its targets, or \"selected\"");
        if (who == "selected") {
            if (!e.trigger && !stratagem) fail(where, "D-164: \"selected\" is a triggered effect's or a stratagem's who");
            e.who = RecordWho::Selected;  // M158 (D-164): W1
        } else if (who == "unit") {
            e.who = RecordWho::Unit;
        } else if (who == "this_model" || who == "bearer") {
            e.who = RecordWho::Models;
        } else if (who == "leaders") {
            e.who = RecordWho::Leaders;
        } else if (who == "army" && e.trigger) {
            e.who = RecordWho::Army;  // M148 (D-150): a triggered rule used once for the army
        } else if (who == "trigger" && e.trigger) {
            e.who = RecordWho::Trigger;  // M164 (D-170): the unit the trigger is about
        } else {
            fail(where, "D-148: who is \"unit\", \"this_model\", \"bearer\" or \"leaders\" (and \"army\" on a trigger, "
                        "M148)");
        }
    }
    if (e.when == RecordWhen::WoundsRemaining && e.who != RecordWho::Models) {
        fail(where, "D-153 (own decision): wounds remaining are the rule's own model's (\"who\": \"this_model\")");
    }
    if (!e.trigger && !stratagem) {
        for (const std::string_view key : {"for"}) {
            if (j.contains(key)) fail(where, "D-150: \"for\" is a triggered effect's duration (M148: \"when\": {\"on\": ...})");
        }
    } else if (j.contains("for")) {
        const Json& f = j.at("for");
        const std::optional<RuleLifetime> l = f.is_string() ? rule_lifetime_from_string(f.get<std::string>()) : std::nullopt;
        if (!l) {
            fail(where, "D-150: \"for\" is \"phase\", \"turn\", \"battle_round\", \"until_your_next_command_phase\", "
                        "\"battle\" (D-164: \"until_your_next_turn\", \"until_your_next_movement_phase\", "
                        "\"until_your_next_shooting_phase\", \"until_end_of_your_next_fight_phase\", "
                        "\"until_end_of_opponents_next_turn\", \"until_has_shot\"), not " + f.dump());
        }
        e.lifetime = *l;
        // M181 (D-198, F2): or a targeted rule's ("until that enemy unit has attacked": Adept of the Omnissiah).
        if (e.lifetime == RuleLifetime::Attacks && !stratagem &&
            !(e.trigger && e.trigger->on == std::vector<RecordTrigger>{RecordTrigger::Targeted})) {
            fail(where, "D-151 (own decision): \"attacks\" is a stratagem's duration (\"until the attacking unit has "
                        "finished making its attacks\"; D-198: or a targeted rule's)");
        }

    }
}

// A "do" entry's gates on its step: "if_option", "if_test" and "if" or "unless" (erased from the entry).
struct StepGates {
    std::optional<RecordUnitFilter> step_if;
    bool unless = false;
    std::optional<RecordTestGate> gate;
    std::uint32_t if_option = 0;
};

StepGates read_step_gates(Json& b, const RecordEffect& e, const std::string& where) {
    StepGates s;
    // M158 (D-164): a step's own condition on the rule's unit ("if" or "unless").
    // M159 (D-165, K4 and C10): a step's gate on the effect's last test.
    if (b.is_object() && b.size() >= 2 && b.contains("if_option")) {
        // M164 (D-170): a step made only when the effect's earlier choice chose this option.
        s.if_option = static_cast<std::uint32_t>(positive(b, "if_option", where));
        // M165 (D-171): the effect's one choice, an earlier step (Feed the Swarm selects the unit first).
        const RecordChoose* c = nullptr;
        for (const RecordStep& st : e.steps) {
            if (const auto* x = std::get_if<RecordChoose>(&st)) c = x;
        }
        if (c == nullptr || s.if_option > c->options) {
            fail(where, "D-170: \"if_option\" names an option of the effect's choice (an earlier step)");
        }
        b.erase("if_option");
    }
    if (b.is_object() && b.size() >= 2 && b.contains("if_test")) {
        const Json& g = b.at("if_test");
        only_keys(g, {"passed", "result_at_least"}, where + " if_test");
        if (!g.contains("passed") || !g.at("passed").is_boolean()) fail(where, "D-165: \"if_test\" names \"passed\" (true or false)");
        RecordTestGate x;
        x.passed = g.at("passed").get<bool>();
        if (g.contains("result_at_least")) {
            if (!x.passed) fail(where, "D-165 (own decision): \"result_at_least\" is a passed test's");
            x.result_at_least = positive(g, "result_at_least", where);
        }
        const bool tested = std::any_of(e.steps.begin(), e.steps.end(), [](const RecordStep& st) {
            return std::holds_alternative<RecordTest>(st);
        });
        if (!tested) fail(where, "D-165: \"if_test\" reads an earlier test step of the effect");
        s.gate = x;
        b.erase("if_test");
    }
    if (b.is_object() && b.size() == 2 && (b.contains("if") != b.contains("unless"))) {
        const std::string ck = b.contains("if") ? "if" : "unless";
        s.step_if = unit_filter(b.at(ck), where + " " + ck);
        if (s.step_if->friendly) fail(where, "D-164: a step's \"" + ck + "\" is the rule's unit's (no side)");
        s.unless = ck == "unless";
        b.erase(ck);
    }
    return s;
}

void push_step(RecordEffect& e, RecordStep st, const StepGates& s) {
    e.steps.push_back(std::move(st));
    e.step_if.push_back(s.step_if);
    e.step_unless.push_back(s.unless);
    e.step_gate.push_back(s.gate);
    e.step_option.push_back(s.if_option);
}

void read_gated_block(RecordEffect& e, const Json& b, const StepGates& s, const std::string& where) {
    // M163 (D-169, own decision): a block's gate: it holds from the effect's passed test on ("if your unit did not
    // fail the resulting Leadership test": Chosen for Glory), as an option the passed test chooses.
    // M165 (D-171): or {"passed": false} (Savage Roar's "If that Battle-shock test was failed").
    if (s.gate->result_at_least != 0 || s.step_if || (s.gate->passed ? e.block_if_failed : e.block_if_passed)) {
        fail(where, "D-169 (own decision): a block's \"if_test\" is {\"passed\": true} or (M165, D-171) "
                    "{\"passed\": false}, one of them for the effect (no \"if\" or \"unless\")");
    }
    RecordBlock block = do_block(b, where);
    if (const auto* g = std::get_if<RecordGrant>(&block); g != nullptr && (g->core_ability || !g->keyword.empty())) {
        fail(where, "D-169 (own decision): a block gated by a test grants no core ability or keyword");
    }
    e.blocks.push_back(std::move(block));
    e.block_option.push_back(1);
    (s.gate->passed ? e.block_if_passed : e.block_if_failed) = true;
}

void read_cost_change(RecordEffect& e, const Json& c, const StepGates& gates, const std::string& where) {
    // M149 (D-151): 15.01.01: a stratagem_targets rule's change to that use's CP cost.
    only_keys(c, {"stratagem_cost", "free", "stratagems", "regardless", "opponent", "multiply", "marker", "uncounted",
                  "wahapedia", "any_target"},
              where + " cp");
    // M158 (D-164, own decision): offered where no step's condition is read.
    if (gates.step_if || gates.gate) fail(where, "D-164 (own decision): a cost change (15.01.01) has no \"if\" or \"unless\"");
    if (!e.trigger || e.trigger->on != std::vector<RecordTrigger>{RecordTrigger::StratagemTargets}) {
        fail(where, "D-151: a stratagem's cost is changed by a stratagem_targets rule");
    }
    // D-233: cost_rule_reaches measures a cost change's "units" by "within_in" alone.
    if (e.trigger->units && (e.trigger->units->wholly_within_in != 0 || e.trigger->units->disembarked_from)) {
        fail(where, "D-233: a cost change's \"units\" are measured by \"within_in\" (not \"wholly_within_in\" or "
                    "\"disembarked_from\")");
    }
    if (c.contains("multiply")) {
        // M167 (D-173): "Each time you target this model with a Stratagem, you must spend three times that
        // Stratagem's stated CP cost" (Striding Colossus): its own player's uses on the rule's unit, every
        // stratagem, mandatory, a block of its own.
        if (c.size() != 1) fail(where, "D-173: \"multiply\" is a cost change of its own");
        e.cost_multiply = integer(c.at("multiply"), "multiply", where);
        if (e.cost_multiply < 2) fail(where, "D-173: a stated cost is multiplied by 2 or more");
        if (e.trigger->units) fail(where, "D-173: a multiplied cost is the rule's own unit's (no \"units\")");
        return;
    }
    for (const char* k : {"free", "regardless", "opponent", "uncounted"}) {
        if (c.contains(k) && c.at(k) != true) fail(where, "D-167: '" + std::string(k) + "' is true or omitted");
    }
    e.cost_free = c.contains("free");
    e.cost_regardless = c.contains("regardless");
    e.cost_uncounted = c.contains("uncounted");  // M176 (D-192, F10)
    if (e.cost_uncounted && !e.cost_regardless) {
        fail(where, "D-192: \"uncounted\" (the use does not prevent other uses this phase) goes with \"regardless\"");
    }
    e.cost_opponent = c.contains("opponent");
    // M178 (D-195, F5): or neither, with "regardless": the use's cost stands, 15.01's once per phase waived for it
    // ("You can target this unit with the Fire Overwatch stratagem, regardless of any other uses of that stratagem this
    // phase": Sentinel Protocols).
    if (e.cost_free == c.contains("stratagem_cost") && !(e.cost_regardless && !e.cost_free)) {
        fail(where, "D-167: a cost change has \"stratagem_cost\": N or \"free\" (0CP)");
    }
    if (c.contains("stratagem_cost")) {
        const int n = integer(c.at("stratagem_cost"), "stratagem_cost", where);
        if (n == 0) fail(where, "D-151: a cost change is not 0");
        if (n > 0 && !e.cost_opponent) {
            fail(where, "D-167 (own decision): an increase is of the opponent's use (\"opponent\"); one of your "
                        "own waits for a rule that needs it");
        }
        e.stratagem_cost = n;
    } else {
        e.stratagem_cost = 0;  // read through cost_free
    }
    if (e.cost_opponent && (e.stratagem_cost <= 0 || e.cost_free || e.cost_regardless || c.contains("stratagems"))) {
        fail(where, "D-167: an increase of the opponent's use adds CP (\"stratagem_cost\": N > 0), to any stratagem");
    }
    if (c.contains("stratagems")) {
        for (const std::string& name : keywords(c, "stratagems", where)) {
            // By its JSON name (stratagem_key), compared here: no JSON conversion of the enum.
            const auto found = std::find_if(kAllStratagems.begin(), kAllStratagems.end(),
                                            [&name](Stratagem k) { return stratagem_key(k) == name; });
            if (found == kAllStratagems.end()) fail(where, "D-167: '" + name + "' is not a core stratagem's name");
            const Stratagem s = *found;
            e.cost_stratagems.push_back(s);
        }
    }
    if (c.contains("wahapedia")) {
        // M177 (D-193, F2): faction stratagems by their records' Wahapedia ids (as D-189's no_stratagems names them).
        e.cost_wahapedia = keywords(c, "wahapedia", where);
        if (e.cost_wahapedia.empty() || e.cost_opponent) {
            fail(where, "D-193: \"wahapedia\" names one or more faction stratagems a change of your own use is for");
        }
    }
    if (c.contains("any_target")) {
        // M177 (D-193, F2): "when you use the X Stratagem, that use is -1CP": whatever unit it targets.
        if (c.at("any_target") != true) fail(where, "D-193: \"any_target\" is true or omitted");
        e.cost_any_target = true;
        if ((e.cost_stratagems.empty() && e.cost_wahapedia.empty()) || e.cost_opponent || c.contains("marker") ||
            (e.trigger->units && e.trigger->units->within_in != 0)) {
            fail(where, "D-193 (own decision): \"any_target\" is a change of named stratagems (\"stratagems\" or "
                        "\"wahapedia\"), with no range, marker or opponent's use");
        }
    }
    if (e.cost_regardless && e.cost_stratagems.empty()) {
        fail(where, "D-167: \"regardless\" names its stratagems (\"stratagems\")");
    }
    if (c.contains("marker")) {
        // M174 (D-187, TK1): "you can use that Teleport Homer token. If you do, that use is -1 CP, but ... this unit
        // must be set up within 3\" of that token and not within 8\" of an enemy unit. That token is then removed":
        // Rapid Ingress's alone, its unit's own marker (RuleMarker::unit) on the battlefield.
        const Json& m = c.at("marker");
        only_keys(m, {"name", "within_in", "more_than_in"}, where + " marker");
        e.cost_marker = text(m, "name", where + " marker");
        e.cost_marker_in = positive(m, "within_in", where + " marker");
        e.cost_marker_more_than_in = positive(m, "more_than_in", where + " marker");
        if (e.cost_marker.empty() || e.cost_stratagems != std::vector<Stratagem>{Stratagem::RapidIngress} ||
            e.cost_opponent || e.cost_regardless || e.trigger->units) {
            fail(where, "D-187: a marker's cost change is its own unit's use of Rapid Ingress (\"stratagems\": "
                        "[\"RapidIngress\"])");
        }
    }
    if (e.cost_regardless) {
        for (const Stratagem s : e.cost_stratagems) {
            // M180 (D-197): Command Re-roll's too (Cherub: "even if you have already targeted a different unit with
            // that Stratagem this phase").
            if (s == Stratagem::InsaneBravery || s == Stratagem::Explosives) {
                fail(where, "D-167 (own decision): \"regardless\" for " + std::string(stratagem_key(s)) +
                                " waits for a rule that needs it (Command Re-roll, Fire Overwatch, Heroic Intervention "
                                "and the other reactions' once per phase only)");
            }
        }
    }
}

RecordChoose read_choose_step(RecordEffect& e, const Json& j, const Json& c, const std::string& at) {
    // M151 (D-153): or {"options": [...], "as": name, "unlike": name}.
    RecordChoose chosen;
    if (c.is_object()) {
        only_keys(c, {"options", "as", "unlike", "names", "once_each", "objectives", "up_to"}, at);
        if (c.contains("up_to")) {
            // M181b (D-199, F5): "select up to two ... abilities": one to N of its named options, kept under "as".
            chosen.up_to = integer(c.at("up_to"), "up_to", at);
            const std::size_t n = c.contains("options") && c.at("options").is_array() ? c.at("options").size() : 0;
            if (chosen.up_to < 2 || static_cast<std::size_t>(chosen.up_to) >= n || !c.contains("as") ||
                !c.contains("names") || c.contains("unlike") || c.contains("once_each") || c.contains("objectives")) {
                fail(at, "D-199: \"up_to\" is 2 or more and fewer than the options, kept (\"as\") with \"names\" (no "
                         "\"unlike\", \"once_each\" or \"objectives\")");
            }
        }
        if (c.contains("objectives")) {  // M168 (D-174)
            if (c.at("objectives") != true) fail(at, "D-174: \"objectives\" is true or omitted");
            if (!c.contains("as") || !c.contains("names")) {
                fail(at, "D-174: a choice of objective markers is kept (\"as\") and names its other options");
            }
            chosen.objectives = true;
        }
        if (c.contains("as")) chosen.as = text(c, "as", at);
        if (c.contains("unlike")) chosen.unlike = text(c, "unlike", at);
        if (c.contains("once_each")) {
            // M158 (D-164, F2): each option once per battle for its side.
            if (c.at("once_each") != true) fail(at, "D-164: \"once_each\" is true or omitted");
            // M176 (D-192, F3): of named options (a choice of the objective markers alone has none to spend).
            if (!c.contains("options") || !c.at("options").is_array() || c.at("options").empty()) {
                fail(at, "D-192: \"once_each\" is a choice of named options'");
            }
            chosen.once_each = true;
        }
        if (!c.contains("as") && !c.contains("unlike") && !c.contains("names") && !c.contains("once_each")) {
            fail(at, "D-153: a choice's object form has \"as\", \"unlike\", \"names\" or \"once_each\"");
        }
    }
    const Json& opts = c.is_object() ? c.at("options") : c;
    // M176 (D-192, F3): a choice of the objective markers alone ("select one objective": Vowed Target).
    // M181 (D-198, F10): or one option kept under "as" (made without a decision: Howling Onslaught); a named option is
    // offered to its player, so named options still need two.
    const bool one_kept = !chosen.as.empty() && !chosen.objectives && !c.contains("names") && opts.is_array() &&
                          opts.size() == 1;
    if (!opts.is_array() || (opts.size() < (chosen.objectives ? 0U : 2U) && !one_kept)) {
        fail(at, "D-150: a choice is of two or more options (M168, D-174: the objective markers and any others; D-192: "
                 "or them alone)");
    }
    if (c.is_object() && c.contains("names")) {
        // M151 (D-153): the options' names, as the rule names them (shown with the option).
        const Json& n = c.at("names");
        if (!n.is_array() || n.size() != opts.size() ||
            std::any_of(n.begin(), n.end(), [](const Json& x) { return !x.is_string() || x.get<std::string>().empty(); })) {
            fail(at, "D-153: \"names\" names each option");
        }
    }
    if (std::any_of(e.steps.begin(), e.steps.end(), [](const RecordStep& x) { return std::holds_alternative<RecordChoose>(x); })) {
        fail(at, "D-150 (own decision): an effect has one choice");
    }
    for (std::size_t k = 0; k < opts.size(); ++k) {
        // M164 (D-170): an option may be empty where the choice is kept ("as": read by "chosen") or a later
        // step's "if_option" reads it (checked once every step is read).
        if (!opts[k].is_array() || (opts[k].empty() && !(c.is_object() && c.contains("as")) &&
                                    !std::any_of(j.at("do").begin(), j.at("do").end(), [](const Json& x) {
                                        return x.is_object() && x.contains("if_option");
                                    }))) {
            fail(at, "D-150: an option is a non-empty list of blocks");
        }
        for (const Json& ob : opts[k]) {
            e.blocks.push_back(do_block(ob, at + " option " + std::to_string(k + 1)));
            e.block_option.push_back(static_cast<std::uint32_t>(k + 1));
        }
    }
    chosen.options = static_cast<std::uint32_t>(opts.size());
    return chosen;
}

RecordStep read_roll_table_step(RecordEffect& e, Json roll, const std::string& at) {
    // M159 (D-165, K6): a row's blocks are the effect's, of the row's option (as a choice's, 1-based); the
    // effect has no other choice or roll step, whichever comes first (checked once every step is read).
    if (roll.contains("units") && std::any_of(roll.at("table").begin(), roll.at("table").end(), [](const Json& row) {
            return row.is_object() && row.contains("do") && row.at("do").is_array() &&
                   std::any_of(row.at("do").begin(), row.at("do").end(), [](const Json& x) {
                       return !(x.is_object() && x.size() == 1 && x.contains("mortal_wounds"));
                   });
        })) {
        fail(at, "D-165 (own decision): a table's rows of blocks are a roll for the rule's unit (no \"units\")");
    }
    std::vector<std::uint32_t> options;
    std::uint32_t next = 1;
    for (Json& row : roll.at("table")) {
        std::uint32_t option = 0;
        if (row.is_object() && row.contains("do") && row.at("do").is_array()) {
            Json keep = Json::array();
            for (const Json& x : row.at("do")) {
                if (x.is_object() && x.size() == 1 && x.contains("mortal_wounds")) {
                    keep.push_back(x);
                    continue;
                }
                if (option == 0) option = next++;
                e.blocks.push_back(do_block(x, at + " row"));
                e.block_option.push_back(option);
            }
            row["do"] = keep;
        }
        options.push_back(option);
    }
    RecordStep st = step_of("roll", roll, at);
    auto& rows = std::get<RecordRollStep>(st).table;
    for (std::size_t k = 0; k < rows.size(); ++k) rows[k].option = options.at(k);
    return st;
}

void read_effect_do(RecordEffect& e, const Json& j, bool stratagem, const std::string& where) {
    // M168 (D-174): an aura's "do" may be empty: the aura names the units "affected by this ability" that another
    // effect of the rule reads ("in_aura": Unrestrained Terror).
    const bool marking_aura = e.when == RecordWhen::Aura && !e.trigger && !stratagem && j.contains("do") &&
                              j.at("do").is_array() && j.at("do").empty();
    // M207 (D-237): and an Order's that another effect of the rule reads ("holders": On My Signal).
    const bool marking_order = !e.order.empty() && j.contains("do") && j.at("do").is_array() && j.at("do").empty();
    if (!marking_aura && !marking_order && (!j.contains("do") || !j.at("do").is_array() || j.at("do").empty())) {
        fail(where, "D-148: \"do\" is a non-empty list (D-174: or an aura's empty list)");
    }
    for (const Json& raw : j.at("do")) {
        Json b = raw;
        const StepGates gates = read_step_gates(b, e, where);
        const std::string kind = b.is_object() && b.size() == 1 ? b.begin().key() : std::string();
        if (gates.step_if && !is_step(kind)) fail(where, "D-164: \"if\" and \"unless\" go with a step");
        if (gates.if_option != 0 && !is_step(kind)) fail(where, "D-170: \"if_option\" goes with a step (an option's blocks are its own)");
        if (gates.gate && !is_step(kind)) {
            read_gated_block(e, b, gates, where);
            continue;
        }
        if (kind == "cp" && b.at(kind).is_object()) {
            read_cost_change(e, b.at(kind), gates, where);
            continue;
        }
        if (!is_step(kind)) {
            e.blocks.push_back(do_block(b, where));
            e.block_option.push_back(0);
            continue;
        }
        // M148 (D-150): a step of a triggered effect. M149 (D-151): or of a stratagem's.
        if (!e.trigger && !stratagem) {
            fail(where, "D-150: '" + kind + "' is a step of a triggered effect (M148 reads it with \"when\": {\"on\": ...})");
        }
        const std::string at = where + " " + kind;
        if (kind == "choose") {
            push_step(e, read_choose_step(e, j, b.at(kind), at), gates);
            continue;
        }
        if (kind == "roll" && b.at(kind).is_object() && b.at(kind).contains("table")) {
            push_step(e, read_roll_table_step(e, b.at(kind), at), gates);
            continue;
        }
        push_step(e, step_of(kind, b.at(kind), at), gates);
    }
}

// The effect's steps together: a table of blocks, a roll of options, a test's gated blocks, "selected".
void check_effect_steps(const RecordEffect& e, const std::string& where) {
    // M159 (D-165, own decision): a table whose rows are blocks is the effect's one choice: they share the blocks'
    // options (ActiveRuleEffect::option), so no choose step and no other roll step goes with it, before or after.
    const auto table_of_blocks = [](const RecordStep& x) {
        const auto* roll = std::get_if<RecordRollStep>(&x);
        return roll != nullptr &&
               std::any_of(roll->table.begin(), roll->table.end(), [](const RecordTableRow& row) { return row.option != 0; });
    };
    if (std::any_of(e.steps.begin(), e.steps.end(), table_of_blocks) &&
        std::count_if(e.steps.begin(), e.steps.end(), [](const RecordStep& x) {
            return std::holds_alternative<RecordChoose>(x) || std::holds_alternative<RecordRollStep>(x);
        }) > 1) {
        fail(where, "D-165 (own decision): a table's rows of blocks are the effect's one choice (no choose or other roll "
                    "step with it)");
    }
    // M168 (D-174, own decision): a roll of options comes after the effect's choice, gated by one of its options (the
    // "roll" option: an empty one), its dice's faces naming the choice's other options (one per face, 1-6).
    for (std::size_t k = 0; k < e.steps.size(); ++k) {
        const auto* roll = std::get_if<RecordRollStep>(&e.steps[k]);
        if (roll == nullptr || roll->option_dice == 0) continue;
        const auto choose = std::find_if(e.steps.begin(), e.steps.begin() + static_cast<std::ptrdiff_t>(k),
                                         [](const RecordStep& x) { return std::holds_alternative<RecordChoose>(x); });
        const std::uint32_t gate = k < e.step_option.size() ? e.step_option[k] : 0;
        if (choose == e.steps.begin() + static_cast<std::ptrdiff_t>(k) || gate == 0 ||
            std::get<RecordChoose>(*choose).options < 7 || std::get<RecordChoose>(*choose).objectives) {
            fail(where, "D-174 (own decision): a roll of options follows the effect's choice of six options and a "
                        "seventh (\"if_option\": the roll's)");
        }
    }
    // M163 (D-169, own decision): blocks gated by the test are the effect's option 1: no choice or table of blocks.
    if ((e.block_if_passed || e.block_if_failed) && (std::any_of(e.steps.begin(), e.steps.end(), table_of_blocks) ||
                              std::any_of(e.steps.begin(), e.steps.end(), [](const RecordStep& x) {
                                  return std::holds_alternative<RecordChoose>(x);
                              }))) {
        fail(where, "D-169 (own decision): an effect with blocks gated by its test has no choice or table of blocks");
    }
    // M158 (D-164, own decision): one select step, whose units the effect holds for (a second would replace them).
    // M174 (D-187, TR3): or one select_feature step (the units within the feature it selected).
    // M188 (D-214, SM1): or one select_model step (the model's unit, its blocks read on that model).
    // M208 (D-238): or one per option of its choice, each gated by an option of its own (Artillery Support): one at most
    // is made.
    std::vector<std::uint32_t> selects;
    for (std::size_t k = 0; k < e.steps.size(); ++k) {
        const RecordStep& x = e.steps[k];
        const auto* roll = std::get_if<RecordRollStep>(&x);  // its successes select the units rolled for (Tripwires)
        if (std::holds_alternative<RecordSelect>(x) || std::holds_alternative<RecordSelectFeature>(x) ||
            std::holds_alternative<RecordSelectModel>(x) || (roll != nullptr && roll->success_select)) {
            selects.push_back(k < e.step_option.size() ? e.step_option[k] : 0);
        }
    }
    std::sort(selects.begin(), selects.end());
    const bool one_each = !selects.empty() && selects.front() != 0 &&
                          std::adjacent_find(selects.begin(), selects.end()) == selects.end();
    if (e.who == RecordWho::Selected && selects.size() != 1 && !one_each) {
        fail(where, "D-164: \"who\": \"selected\" goes with one select step (the units it holds for)");
    }
}

// M188 (D-214): the activations. A definition (RP1) is a mandatory triggered effect of its unit, of steps alone; a
// change to it (RP2) a passive block; an activation step (RP1, RP3) a triggered effect's or a stratagem's; a heal of
// the mortal wounds inflicted (HL1) follows a step that inflicts them; a model selected (SM1) is one select step.
void check_activations(const RecordEffect& e, bool stratagem, const std::string& where) {
    if (!e.activation.empty()) {
        if (stratagem || !e.trigger || e.optional || e.limit != RuleLimit::None || e.who != RecordWho::Unit ||
            !e.blocks.empty() || e.steps.empty()) {
            fail(where, "D-214: an activation's definition is a mandatory triggered effect of its unit (\"who\": "
                        "\"unit\"), of steps alone");
        }
    }
    const bool changes = std::any_of(e.blocks.begin(), e.blocks.end(),
                                     [](const RecordBlock& b) { return std::holds_alternative<RecordOnActivation>(b); });
    if (changes && (stratagem || e.trigger || e.blocks.size() != 1 || e.models ||
                    (e.who != RecordWho::Unit && e.when != RecordWhen::Aura))) {
        fail(where, "D-214 (own decision): \"on_activation\" is a passive effect's one block, of its unit or an aura's "
                    "units");
    }
    if (changes && e.optional && std::get<RecordOnActivation>(e.blocks.front()).add == 0) {
        fail(where, "D-214 (own decision): an optional change to an activation adds wounds (\"add\"; a re-roll is "
                    "optional already)");
    }
    bool inflicts = false;
    int selects = 0;
    for (const RecordStep& st : e.steps) {
        if (std::holds_alternative<RecordSelect>(st) || std::holds_alternative<RecordSelectModel>(st) ||
            std::holds_alternative<RecordSelectFeature>(st)) {
            ++selects;
        }
        if (std::holds_alternative<RecordActivate>(st) && !e.activation.empty()) {
            fail(where, "D-214 (own decision): an activation's definition activates nothing");
        }
        if (std::holds_alternative<RecordMortalWounds>(st) || std::holds_alternative<RecordPool>(st)) inflicts = true;
        if (const auto* r = std::get_if<RecordRollStep>(&st); r != nullptr && r->success) inflicts = true;
        if (const auto* h = std::get_if<RecordHeal>(&st); h != nullptr && h->from_mortal_wounds && !inflicts) {
            fail(where, "D-214: a heal of the mortal wounds inflicted follows a step that inflicts them");
        }
    }
    const bool select_model = std::any_of(e.steps.begin(), e.steps.end(),
                                          [](const RecordStep& x) { return std::holds_alternative<RecordSelectModel>(x); });
    if (select_model && selects != 1) fail(where, "D-214 (own decision): a model selected is the effect's one selection");
}

void check_conditional_grants(const RecordEffect& e, bool stratagem, const std::string& where) {
    // M158 (D-164): a grant of a core ability or keyword is written into the models (D-148; a triggered effect's or a
    // stratagem's when it begins, D-150). M161 (D-167, G1): a passive effect's "while" of keywords alone is read when
    // the game is built (the units it is written into: "Friendly LICTOR units have Deep Strike"); one that reads the
    // unit's state makes a conditional grant, read only where the state is (Lone Operative, Stealth and Fights First).
    if (e.while_unit || e.while_on_battlefield) {
        for (const RecordBlock& b : e.blocks) {
            const auto* g = std::get_if<RecordGrant>(&b);
            if (g == nullptr || (!g->core_ability && g->keyword.empty())) continue;
            // M163 (D-169): a passive effect's keyword under a "while" of keywords alone is written when the game is
            // built (Soul Forge Boons: "HERETIC ASTARTES VEHICLE units from your army gain the DAEMON keyword").
            // M168 (D-174): or a passive effect's under "in_aura" (Neurocytes: a conditional grant, read by the filters
            // that take the state).
            RecordUnitFilter rest = e.while_unit ? *e.while_unit : RecordUnitFilter{};
            const bool aura_only = e.while_unit && !e.while_unit->in_aura.empty();
            rest.in_aura.clear();
            rest.in_aura_not_from.clear();
            const bool in_aura_grant = aura_only && !e.trigger && !stratagem && !e.while_on_battlefield && static_filter(rest);
            if (!g->keyword.empty() && !in_aura_grant &&
                (e.trigger || stratagem || e.while_on_battlefield || !static_filter(*e.while_unit))) {
                fail(where, "D-167: a keyword granted while a condition holds waits (no rule needs one; M163, D-169: a "
                            "passive \"while\" of keywords alone is read when the game is built)");
            }
            if (!g->keyword.empty()) continue;
            // M168 (D-174): but Feel No Pain, read through its state forms with the entry's "while" (Ablative Carapace:
            // "if your unit is within range of an objective marker you control, it has the Feel No Pain 4+ ability").
            const bool fnp = std::holds_alternative<unit_ability::FeelNoPain>(*g->core_ability->ability);
            // M177 (D-193, F3): or under a "while" of keywords alone, written into a unit that has them as the
            // effect begins (Site-to-site Teleportation: "If your unit has KILL TEAM, your unit has Deep Strike until
            // the end of your next Movement phase").
            const bool keywords_only = !e.while_on_battlefield && e.while_unit && static_filter(*e.while_unit);
            if ((e.trigger || stratagem) && keywords_only) {
                // The review (D-193): for the rule's own unit (its "while" read on the unit it is written into).
                if (e.who == RecordWho::Selected) {
                    fail(where, "D-193: a core ability under a \"while\" of keywords is granted to the rule's own unit, "
                                "not to selected units");
                }
                continue;
            }
            if ((e.trigger || stratagem) && !fnp) {  // a stratagem's WHEN is its record's, not the effect's trigger
                fail(where, "D-167 (own decision): a triggered effect's or a stratagem's core ability is granted whole (no "
                            "\"while\"; M168, D-174: but Feel No Pain)");
            }
            if (!e.while_on_battlefield && static_filter(*e.while_unit)) continue;
            const UnitAbility& a = *g->core_ability->ability;
            // M168 (D-174): and Feel No Pain, read through its state forms (Mutated Bodyguard, Singular Purpose).
            if (!std::holds_alternative<unit_ability::LoneOperative>(a) && !std::holds_alternative<unit_ability::Stealth>(a) &&
                !std::holds_alternative<unit_ability::FightsFirst>(a) && !std::holds_alternative<unit_ability::FeelNoPain>(a)) {
                fail(where, "D-167 (own decision): a core ability granted while the unit's state holds is Lone Operative, "
                            "Stealth, Fights First or (M168, D-174) Feel No Pain (Scouts, Infiltrators and Deep Strike are "
                            "read before the battle and in Reserves)");
            }
        }
    }
}

void check_aura_conditions(const RecordEffect& e, const std::string& where) {
    // M158 (D-164, own decision): every "in_aura" condition reads the auras, so an aura's own conditions, and those of
    // a change to an aura's range, name no aura (one that did could read itself).
    const bool range_change = std::any_of(e.blocks.begin(), e.blocks.end(), [](const RecordBlock& b) {
        const auto* m = std::get_if<RecordModify>(&b);
        return m != nullptr && m->value == ModifiedValue::AuraRange;
    });
    if (e.when == RecordWhen::Aura || range_change) {
        bool reads = e.while_unit && reads_aura(*e.while_unit);
        if (e.when == RecordWhen::Aura) {
            reads = reads || reads_aura(e.aura.units) || (e.aura.from && reads_aura(*e.aura.from)) ||
                    (e.aura.models && reads_aura(*e.aura.models));
        }
        if (reads) {
            fail(where, "D-164 (own decision): an aura's conditions, and a change to an aura's range's, name no aura "
                        "(\"in_aura\")");
        }
    }
    // M158 (D-164, own decision): "while" and "models" are read on the effect's blocks (section 3); an effect with
    // none (a stratagem_targets cost change, a triggered effect or a stratagem of steps only) has neither.
    if ((e.while_unit || e.while_on_battlefield || e.models) && e.blocks.empty()) {
        fail(where, "D-164 (own decision): \"while\" and \"models\" are read on an effect's blocks, and this one has "
                    "none");
    }
}

// The use: "decision", "limit", "limit_for", "cumulative", "overrides" and "replaces".
void read_effect_use(RecordEffect& e, const Json& j, bool stratagem, const std::string& where) {
    // M147 (D-149): the roller's decision and a once-per limit, on re-rolls and roll changes only; M148 (D-150): and on
    // a trigger (the use of the triggered effect).
    const bool rolls_only = std::all_of(e.blocks.begin(), e.blocks.end(), is_roll_rule);
    // M168b (D-175): "the first time this model is destroyed": a set_back_up block's mandatory once-per-battle limit.
    const bool set_back_up = !e.blocks.empty() && std::all_of(e.blocks.begin(), e.blocks.end(), [](const RecordBlock& b) {
        return std::holds_alternative<RecordSetBackUp>(b);
    });
    // M174b (D-189, ST2): "Once per battle, when you select this unit as the target of the Grenade Stratagem, you can"
    // (Gheistskull): an explosives block's optional use, its limit counted when its range is used.
    const bool explosives = !e.blocks.empty() && std::all_of(e.blocks.begin(), e.blocks.end(), [](const RecordBlock& b) {
        return std::holds_alternative<RecordExplosives>(b);
    });
    // M188 (D-214, RP2): "Once per battle round, when a friendly NECRONS unit within 3\" of the bearer activates its
    // Reanimation Protocols, the bearer can use this ability" (Nanoscarab Projector): a change's optional use.
    const bool activation = !e.blocks.empty() && std::all_of(e.blocks.begin(), e.blocks.end(), [](const RecordBlock& b) {
        return std::holds_alternative<RecordOnActivation>(b);
    });
    // M202 (D-232, OR3): "Once per battle, when issuing an Order, ... can issue one additional Order" (Servo-scribes),
    // "Once per turn, after the bearer issues an Order ..." (Calm Under Fire): an "order_count"'s or "order_also"'s limit,
    // counted when it is used (no decision of its own).
    const bool order_limited = !e.blocks.empty() && std::all_of(e.blocks.begin(), e.blocks.end(), [](const RecordBlock& b) {
        const auto* o = std::get_if<RecordOrders>(&b);
        return o != nullptr && (o->kind == OrderBlockKind::Count || o->kind == OrderBlockKind::Also);
    });
    for (const std::string_view key : {"decision", "limit"}) {
        if (set_back_up && key == "limit") continue;
        if (order_limited && key == "limit") continue;
        if (j.contains(key) && !rolls_only && !e.trigger && !explosives && !activation) {
            fail(where, "D-150: '" + std::string(key) + "' is on re-rolls and roll changes (D-149) or on a trigger (M148: "
                        "\"when\": {\"on\": ...})");
        }
    }
    const bool any_roll_rule = std::any_of(e.blocks.begin(), e.blocks.end(), is_roll_rule);
    if (any_roll_rule && !rolls_only && !e.trigger) {
        fail(where, "D-149 (own decision): an effect's re-rolls and roll changes are an effect of their own");
    }
    if (j.contains("decision")) {
        if (j.at("decision") != "optional") fail(where, "D-149: \"decision\" is \"optional\" (absent: mandatory)");
        e.optional = true;
    }
    if (j.contains("limit")) {
        const Json& l = j.at("limit");
        const std::optional<RuleLimit> limit = l.is_string() ? rule_limit_from_string(l.get<std::string>()) : std::nullopt;
        if (!limit) {
            fail(where, "D-149: a limit is \"once_per_phase\", \"once_per_turn\", \"once_per_battle_round\" or "
                        "\"once_per_battle\", not " + l.dump());
        }
        e.limit = *limit;
        if (set_back_up) {
            if (e.limit != RuleLimit::OncePerBattle || e.optional || e.trigger) {
                fail(where, "D-175: a set_back_up block's limit is a mandatory \"once_per_battle\" (\"the first time\")");
            }
        } else if (!e.optional && !order_limited) {  // M202 (D-232): an Orders block's limit, counted as it is used
            fail(where, "D-149 (own decision): a once-per limit is on an optional use (\"decision\")");
        }
        if (e.when == RecordWhen::Aura && !activation) {
            fail(where, "D-149 (own decision): an aura's once-per limit waits for M148 (M188, D-214: but an activation's "
                        "change)");
        }
    }
    if (j.contains("limit_for")) {
        // Codex on PR 121 (D-170): a limit shared by every unit with the rule.
        if ((j.at("limit_for") != "army" && j.at("limit_for") != "unit") || e.limit == RuleLimit::None || !e.trigger) {
            fail(where, "D-170: \"limit_for\": \"army\" (or \"unit\") goes with a triggered effect's \"limit\"");
        }
        (j.at("limit_for") == "army" ? e.limit_army : e.limit_unit) = true;
    }
    if (j.contains("limit_as")) {  // M178 (D-195, F4): checked against the effect named once every effect is read
        if (e.limit == RuleLimit::None || !e.trigger) {
            fail(where, "D-195: \"limit_as\" goes with a triggered effect's \"limit\"");
        }
        e.limit_as = static_cast<std::uint32_t>(positive(j, "limit_as", where) - 1);
    }
    if (j.contains("cumulative")) {
        // Codex on PR 121 (D-170): each use of a battle-long effect of blocks adds to those in force.
        if (j.at("cumulative") != true || !e.trigger || e.lifetime != RuleLifetime::Battle || e.blocks.empty() ||
            !e.steps.empty()) {
            fail(where, "D-170: \"cumulative\": true goes with a triggered effect of blocks only, \"for\": \"battle\"");
        }
        e.cumulative = true;
    }
    if (j.contains("overrides")) {  // M168b (D-175): Imperative Dominance
        e.overrides = text(j, "overrides", where);
        if (e.overrides.empty() || !stratagem) fail(where, "D-175: \"overrides\" is a stratagem effect's rule name");
    }
    if (j.contains("replaces")) {  // M168 (D-174)
        e.replaces = text(j, "replaces", where);
        if (!e.trigger || e.cumulative) fail(where, "D-174: \"replaces\" is a triggered effect's (not cumulative)");
    }
    if (j.contains("psychic_level")) {
        // M174 (D-187, PS1): a psychic ability: its player's optional use, its psychic roll first.
        e.psychic_level = positive(j, "psychic_level", where);
        const bool rolls = !e.steps.empty() && std::holds_alternative<RecordPsychicRoll>(e.steps.front());
        if (!e.trigger || !e.optional || !rolls || e.who == RecordWho::Army) {
            fail(where, "D-187: a psychic ability (\"psychic_level\") is a unit's optional triggered use whose first step "
                        "is its psychic roll (\"psychic_roll\")");
        }
    }
    for (std::size_t k = 0; k < e.steps.size(); ++k) {
        if (std::holds_alternative<RecordPsychicRoll>(e.steps[k]) && (k != 0 || e.psychic_level == 0)) {
            fail(where, "D-187: a psychic roll is a psychic ability's first step (\"psychic_level\")");
        }
    }
}

// A stratagem_targets effect (a cost change) is checked alone: true if this effect is one.
bool check_cost_change_effect(const RecordEffect& e, const std::string& where) {
    if (e.trigger && e.trigger->on == std::vector<RecordTrigger>{RecordTrigger::StratagemTargets} && e.cost_multiply != 0) {
        // M167 (D-173): a multiplied stated cost is the effect's only part, mandatory, without a limit.
        if (e.stratagem_cost || !e.blocks.empty() || !e.steps.empty() || e.optional || e.limit != RuleLimit::None ||
            (e.who != RecordWho::Unit && e.who != RecordWho::Models)) {
            fail(where, "D-173 (own decision): a multiplied stated cost is its unit's (or its models') mandatory "
                        "{\"cp\": {\"multiply\": N}}, alone, without a limit");
        }
        return true;
    }
    if (e.trigger && e.trigger->on == std::vector<RecordTrigger>{RecordTrigger::StratagemTargets} && !e.stratagem_cost &&
        e.steps.size() == 1 && std::holds_alternative<RecordRollStep>(e.steps.front())) {
        // M181 (D-198, F3): a D6 for CP each time its player targets the unit with a stratagem ("Each time you target
        // this model's unit with a Stratagem, roll one D6: on a 3+, you gain 1CP": Power of the Rosette), mandatory.
        const auto& roll = std::get<RecordRollStep>(e.steps.front());
        if (roll.cp < 1 || !e.blocks.empty() || e.optional || e.limit != RuleLimit::None || e.who != RecordWho::Unit) {
            fail(where, "D-198 (own decision): a stratagem_targets roll is its unit's mandatory D6 for CP, alone, "
                        "without a limit");
        }
        return true;
    }
    if (e.trigger && e.trigger->on == std::vector<RecordTrigger>{RecordTrigger::StratagemTargets}) {
        // M149 (D-151): 15.01.01: the cost change is the effect's only part, its player's optional use.
        // M168 (D-174): and a destroy_model step run each time it is used ("Each time you use this ability, one
        // Bodyguard model in that unit is destroyed": Brutal Example).
        const bool price = e.steps.size() == 1 && std::holds_alternative<RecordDestroyModel>(e.steps.front());
        if (!e.stratagem_cost || !e.blocks.empty() || (!e.steps.empty() && !price) || !e.optional ||
            e.who == RecordWho::Leaders || e.who == RecordWho::Army) {
            fail(where, "D-151 (own decision): a stratagem_targets rule is its unit's (or its models') optional "
                        "{\"cp\": {\"stratagem_cost\": N}} (M168, D-174: and a destroy_model step)");
        }
        return true;
    }
    return false;
}

void check_stratagem_effect_parts(const RecordEffect& e, const RuleRecord& r, const std::string& where) {
        check_stratagem_effect(e, r.stratagem->when, r.stratagem->target, where);
        // M165 (D-171): a unit in Strategic Reserves is given its set-up's permissions alone (Seeded Broods); a set-up
        // permission is such a unit's (read where it arrives).
        const bool permits = std::any_of(e.blocks.begin(), e.blocks.end(), [](const RecordBlock& b) {
            return std::holds_alternative<RecordSetUpPermission>(b);
        });
        // M168b (D-175): or it sets the unit up itself (a place_unit step of its subject: Screaming Descent), and its
        // other effects hold once it is on the battlefield.
        const bool sets_up = std::any_of(r.effects.begin(), r.effects.end(), [](const RecordEffect& x) {
            return std::any_of(x.steps.begin(), x.steps.end(), [](const RecordStep& st) {
                const auto* p = std::get_if<RecordPlaceUnit>(&st);
                return p != nullptr && p->what == PlaceWhat::Subject;
            });
        }) || std::any_of(e.steps.begin(), e.steps.end(), [](const RecordStep& st) {
            const auto* p = std::get_if<RecordPlaceUnit>(&st);
            return p != nullptr && p->what == PlaceWhat::Subject;
        });
        if (r.stratagem->target.in_reserves && !sets_up &&
            (!e.steps.empty() || std::any_of(e.blocks.begin(), e.blocks.end(), [](const RecordBlock& b) {
                 // M176 (D-192, F8): or what it can't do once set up this turn ("not eligible to declare a charge until
                 // the end of this turn": Relic Teleportarium).
                 return !std::holds_alternative<RecordSetUpPermission>(b) && !std::holds_alternative<RecordIneligible>(b);
             }))) {
            fail(where, "D-171: a stratagem on a unit in Strategic Reserves gives its set-up's permissions alone (D-192: "
                        "and what it is not eligible to do)");
        }
        if (permits && !r.stratagem->target.in_reserves) {
            fail(where, "D-171: a stratagem's set-up permission is for a TARGET in Strategic Reserves (\"in_reserves\")");
        }
}

void check_roll_rules(const RecordEffect& e, const std::string& where) {
    const bool any_roll_rule = std::any_of(e.blocks.begin(), e.blocks.end(), is_roll_rule);
    if (any_roll_rule && e.when == RecordWhen::Aura && e.aura.units.friendly != std::optional<bool>(true)) {
        fail(where, "D-149 (own decision): an aura re-rolls or changes friendly units' rolls (the roller's rule)");
    }
    std::vector<RecordRoll> rerolled;
    for (const RecordBlock& b : e.blocks) {
        if (const auto* x = std::get_if<RecordReroll>(&b)) {
            if (reroll_face_limit(x->dice) == 0 && !e.optional && !x->optional) {
                fail(where, "D-149: re-rolling \"any\" or \"one\" of a roll is the roller's decision "
                            "(\"decision\": \"optional\")");
            }
            if (std::find(rerolled.begin(), rerolled.end(), x->roll) != rerolled.end()) {
                fail(where, "D-149 (own decision): an effect re-rolls each roll once (one block per roll)");
            }
            rerolled.push_back(x->roll);
        }
        if (std::holds_alternative<RecordSetRoll>(b) && !e.optional && !e.trigger) {
            fail(where, "D-149: setting a die is the roller's decision (\"decision\": \"optional\")");
        }
    }
}

void check_special_blocks(const RecordEffect& e, bool stratagem, const std::string& where) {
    for (const RecordBlock& b : e.blocks) {
        if (const auto* sd = std::get_if<RecordFightOnDeath>(&b); sd != nullptr && sd->shoot) {
            // M204 (D-234, SD1): a shoot on death is its unit's own ability, always; for some of its models ("models")
            // and while a condition holds ("while": "while the Fire Coordinator model is on the battlefield").
            if (stratagem || e.trigger || e.who == RecordWho::Army || e.who == RecordWho::Leaders ||
                e.when != RecordWhen::Always) {
                fail(where, "D-234: a shoot on death is its unit's own ability (\"who\": \"unit\" or \"models\"), always");
            }
            continue;
        }
        if (std::holds_alternative<RecordFightOnDeath>(b) &&
            (e.trigger || e.who == RecordWho::Army || e.who == RecordWho::Leaders || e.while_unit ||
             e.while_on_battlefield || e.models ||
             (e.when != RecordWhen::Always &&
              (e.when != RecordWhen::Aura || e.aura.units.friendly != std::optional<bool>(true))))) {
            // M159 (D-165, T13): or a unit's own ability ("each time a model in this unit is destroyed"), always.
            // M179 (D-196, F9): or an aura on friendly units ("when a friendly WULFEN model within 6" of this unit is
            // destroyed": Murder-maker).
            fail(where, "D-153 (own decision): fighting on death is a stratagem's (Death Frenzy) or its unit's own "
                        "ability (\"who\": \"unit\" or \"models\", always)");
        }
        // M168b (D-175): a "while" on the aura's own unit too (Shadow Form's chosen ability, read at the source).
        if (std::holds_alternative<RecordBattleShockStep>(b) &&
            (e.trigger || e.when != RecordWhen::Aura || e.aura.units.friendly != std::optional<bool>(false) ||
             e.aura.models || e.while_on_battlefield || e.models || e.blocks.size() != 1)) {
            // M159 (D-165, T8, own decision): read for the enemy units an aura reaches in 08.03's Battle-shock step.
            fail(where, "D-165 (own decision): a battle_shock_step block is an aura's only block, on enemy units "
                        "(\"units\": {\"side\": \"enemy\"})");
        }
        if (const auto* h = std::get_if<RecordHandWritten>(&b); h != nullptr && inert_hand_written(h->name)) {
            // M164 (D-170): a muster rule the bodyguard lists carry: a passive effect's only block. M165 (D-171): a core
            // ability's definition and a rule the datasheets already list too.
            if (e.trigger || stratagem || e.blocks.size() != 1 || e.when != RecordWhen::Always || e.while_unit ||
                e.while_on_battlefield || e.models || e.optional) {
                fail(where, "D-170 (own decision): \"" + h->name + "\" is a passive effect's only block");
            }
        } else if (h != nullptr &&
                   (h->name == kFortification || h->name == kMalignCover || h->name == kSelflessProtector)) {
            // M168b (D-175): a passive rule core implements, read where its rule applies (has_hand_written_block). M181
            // (D-198, F8): Selfless Protector too.
            if (e.trigger || stratagem || e.blocks.size() != 1 || e.when != RecordWhen::Always || e.while_unit ||
                e.while_on_battlefield || e.models || e.optional) {
                fail(where, "D-175 (own decision): \"" + h->name + "\" is a passive effect's only block");
            }
        } else if (h != nullptr && !e.trigger && !stratagem) {
            fail(where, "D-153 (own decision): a hand-written rule is a stratagem's or a triggered effect's");
        }
    }
}

void check_block_combinations(const RecordEffect& e, bool stratagem, const std::string& where) {
    // The combinations M146 applies (D-148, own decisions).
    for (const RecordBlock& b : e.blocks) {
        if (std::holds_alternative<RecordConsolidation>(b) && e.trigger) {
            fail(where, "D-152 (own decision): a consolidation block is a stratagem's (\"until the end of the phase\"; "
                        "M160: or a unit's own distance)");
        }
        // M163 (D-169): or a triggered army rule's, for each unit of its side its "while" holds for (Tyrannical
        // Motivation's Mobile Marauders: "each HERETIC ASTARTES INFANTRY unit from your army has that ability").
        if (std::holds_alternative<RecordEligible>(b) &&
            ((e.who != RecordWho::Unit && !(e.who == RecordWho::Army && e.trigger)) || e.when == RecordWhen::Aura)) {
            fail(where, "D-152 (own decision): eligibility is the rule's unit's (\"who\": \"unit\")");
        }
        if (const auto* m = std::get_if<RecordModify>(&b); m != nullptr && m->charge_target && e.who != RecordWho::Unit) {
            fail(where, "D-152 (own decision): a charge roll's modifier is the rule's unit's (\"who\": \"unit\")");
        }
        if (const auto* g = std::get_if<RecordGrant>(&b)) {
            // M181b (D-199, F7): or an aura's Feel No Pain, read through the state where it holds, never written into the
            // models ("While a friendly DARK ANGELS unit is within 6\" of this unit, that unit has Feel No Pain 5+ against
            // psychic attacks and mortal wounds": No Hiding from the Watchers).
            const bool aura_feel_no_pain = g->core_ability && g->core_ability->ability && !e.trigger && !stratagem &&
                                           std::holds_alternative<unit_ability::FeelNoPain>(*g->core_ability->ability);
            if ((g->core_ability || !g->keyword.empty()) && e.when == RecordWhen::Aura && !aura_feel_no_pain) {
                fail(where, "D-148 (own decision): a core ability or keyword is granted to the rule's own unit, not by "
                            "an aura (written into the models, 19.04; M181b: but an aura's Feel No Pain)");
            }
            // M167 (D-173): or to the unit ("while this model is leading a unit, models in that unit have the Feel No
            // Pain 4+ ability": Swallow Energy), held while the rule's own models are in it (19.04).
            if (g->core_ability && e.when == RecordWhen::Led && e.who != RecordWho::Leaders && e.who != RecordWho::Unit) {
                fail(where, "D-148 (own decision): a core ability granted while led goes to the \"leaders\" (D-173: or "
                            "the \"unit\")");
            }
            // M163 (D-169): or to the rule's unit (Cybinfernal Font: "models in the bearer's unit"), and a stratagem's for
            // the battle (above).
            if (!g->keyword.empty() && !stratagem &&
                ((e.who != RecordWho::Models && e.who != RecordWho::Unit) || e.when != RecordWhen::Always)) {
                fail(where, "D-148 (own decision): a keyword is granted to the rule's own models (\"bearer\") or unit, always");
            }
        }
        if (const auto* m = std::get_if<RecordModify>(&b)) {
            // M165 (D-171): or a stratagem's, from its target unit's models (Synaptic Channelling: "while a friendly
            // TYRANIDS unit is within 9\" of the selected unit, that unit is within Synapse Range of your army").
            const bool stratagem_range = stratagem && e.who == RecordWho::Unit && !e.trigger && e.blocks.size() == 1 &&
                                         !e.while_unit && !e.models && e.steps.empty();
            // M168 (D-174): or an aura's, for the units in it, of a rule that is no aura (Biophagic Flow: "that
            // HARVESTER model can Regenerate one friendly TYRANIDS unit that is within 9\"", read by a select step).
            const bool aura_range = !stratagem && e.when == RecordWhen::Aura && !e.trigger && e.blocks.size() == 1 &&
                                    !m->rule.empty() && e.steps.empty();
            if (m->value == ModifiedValue::AuraRange && !stratagem_range && !aura_range &&
                (e.who != RecordWho::Models || e.when != RecordWhen::Always)) {
                fail(where, "D-148 (own decision): another rule's aura range is modified from the rule's own models "
                            "(M165, D-171: or a stratagem's target unit's, its effect's one block)");
            }
            // M158 (D-164): or for the units a "selected" effect selected.
            // M164 (D-170): or an attack's D as it is allocated to the rule's own model (halved: Formidably Resilient).
            const bool allocated = m->attacks.against && e.who == RecordWho::Models && e.when == RecordWhen::Always &&
                                   !e.trigger && m->value == ModifiedValue::Damage &&
                                   (m->modifier.op == ModifierOp::Divide || m->modifier.op == ModifierOp::Subtract);
            if (allocated) {
                RecordAttackFilter only_against;
                only_against.against = true;
                if (m->attacks != only_against || m->modifier.not_cumulative != 0 || e.while_unit || e.models) {
                    fail(where, "D-170 (own decision): an attack's D as allocated to the rule's model is halved or "
                                "reduced for every attack (\"attacks\": {\"against\": true} alone, no \"while\")");
                }
            }
            if (m->attacks.against && e.who != RecordWho::Unit && e.who != RecordWho::Selected &&
                e.when != RecordWhen::Aura && !allocated) {
                fail(where, "D-148 (own decision): attacks against a unit are modified for the whole unit");
            }
        }
    }
}

// M181 (D-198, F1): "fight_move" is the duration of a random pile-in or consolidation distance (DEVOUT PUSH, Tactical
// Focus), and such a distance is a passive effect's or lasts for the phase or the fight move.
void check_fight_move(const RecordEffect& e, const std::string& where) {
    const bool random = std::any_of(e.blocks.begin(), e.blocks.end(), [](const RecordBlock& b) {
        const auto* p = std::get_if<RecordPileIn>(&b);
        const auto* c = std::get_if<RecordConsolidation>(&b);
        return (p != nullptr && p->set_dice) || (c != nullptr && c->set_dice);
    });
    if (e.lifetime == RuleLifetime::FightMove && !random) {
        fail(where, "D-198 (own decision): \"fight_move\" is the duration of a random pile-in or consolidation distance");
    }
}

void check_one_name(const RecordEffect& e, const std::string& where) {
    // M168 (D-174, Codex on PR 125): an effect's entry keeps one name (begin_effect), read by its choice and its
    // selection alike: their steps' "as" are the same.
    std::string named;
    for (const RecordStep& st : e.steps) {
        std::string as;
        if (const auto* s = std::get_if<RecordSelect>(&st)) as = s->as;
        if (const auto* m = std::get_if<RecordSelectModel>(&st)) as = m->as;  // M206 (D-236)
        if (const auto* c = std::get_if<RecordChoose>(&st)) as = c->as;
        if (as.empty()) continue;
        if (!named.empty() && as != named) {
            fail(where, "D-174: an effect's choice and selection keep one name (\"" + named + "\" and \"" + as + "\")");
        }
        named = as;
    }
}

// M174 (D-187, OB1): a stratagem's reaction ("While an objective is snared, when an enemy unit ends a move within range of
// that objective, roll one D6 ..."): a triggered effect of the stratagem's own, heard while an objective is in the state
// one of its uses put it in, by an enemy unit within range of it; never part of the stratagem's use.
// M208 (D-238): a stratagem's lasting trigger ("Until the end of the phase, each time an enemy unit ends a Charge move
// within Engagement Range of your unit": MINEFIELD): with a "for", heard as its TARGET's own rule until then.
void check_lasting_trigger(const RecordEffect& e, const std::string& where) {
    const bool charge = e.trigger && e.trigger->on == std::vector<RecordTrigger>{RecordTrigger::EndsChargeMove} &&
                        e.trigger->units && e.trigger->units->friendly == std::optional<bool>(false);
    if (!charge || e.optional || e.limit != RuleLimit::None || !e.blocks.empty() || e.steps.empty() ||
        e.who != RecordWho::Unit) {
        fail(where, "D-238: a stratagem's lasting trigger (its \"when\" with a \"for\") is a mandatory ends_charge_move "
                    "trigger of enemy units (\"units\": {\"side\": \"enemy\", ...}), of steps");
    }
}

// M209 (D-239, F2): a rule of the attacking unit's own at targets_selected ("just after selecting a target for this
// model's tremor cannon"): mandatory, with a selection of its named weapon's targets.
bool names_aimed_weapon(const RecordEffect& e) {
    return !e.optional && e.who != RecordWho::Army && e.trigger && !e.trigger->units &&
           std::any_of(e.steps.begin(), e.steps.end(), [](const RecordStep& st) {
               const auto* x = std::get_if<RecordSelect>(&st);
               return x != nullptr && x->targets && !x->weapons.empty();
           });
}

void check_reaction(const RecordEffect& e, const std::string& where) {
    const bool objective = e.trigger && e.trigger->on == std::vector<RecordTrigger>{RecordTrigger::EndsAnyMove} &&
                           e.trigger->units && e.trigger->units->friendly == std::optional<bool>(false) &&
                           !e.trigger->units->objective_state.empty();
    if (!objective || e.optional || e.limit != RuleLimit::None || !e.blocks.empty() || e.steps.empty() ||
        e.who != RecordWho::Unit) {
        fail(where, "D-187: a stratagem's reaction is a mandatory ends_any_move trigger of enemy units within range of an "
                    "objective in its state (\"units\": {\"side\": \"enemy\", \"objective_state\": name}), of steps");
    }
}

RecordEffect effect_of(const Json& j, const RuleRecord& r, const std::string& where) {
    if (std::optional<RecordEffect> x = m203_effect(j, r, where)) return std::move(*x);  // D-233
    const bool reaction = r.key.kind == RuleKind::Stratagem && j.is_object() && j.contains("when") &&
                          j.at("when").is_object() && j.at("when").contains("on");
    const bool stratagem = r.key.kind == RuleKind::Stratagem && !reaction;
    check_effect_keys(j, stratagem, where);
    RecordEffect e;
    read_effect_parts(e, j, where);
    read_effect_when(e, j, r, where);
    read_effect_who(e, j, stratagem, where);
    read_effect_do(e, j, stratagem, where);
    check_doctrine_parts(e, stratagem, where);
    check_m174_blocks(e, stratagem, where);
    check_m174b_blocks(e, stratagem, where);  // M174b (D-189)
    check_effect_steps(e, where);
    check_fight_move(e, where);  // M181 (D-198, F1)
    check_conditional_grants(e, stratagem, where);
    check_aura_conditions(e, where);
    read_effect_use(e, j, stratagem, where);
    check_activations(e, stratagem, where);  // M188 (D-214): with its use read
    check_order_parts(e, stratagem, where);  // M202 (D-232): with its limit read
    if (check_cost_change_effect(e, where)) return e;
    for (const RecordTrigger t : {RecordTrigger::ShootStep, RecordTrigger::TargetsSelected, RecordTrigger::StratagemTargets,
                                  RecordTrigger::ConsolidateStep, RecordTrigger::PileInStep}) {
        if (t == RecordTrigger::TargetsSelected && e.trigger && has_trigger(*e.trigger, t) && names_aimed_weapon(e)) continue;
        if (e.trigger && has_trigger(*e.trigger, t)) {
            fail(where, "D-151: '" + std::string(to_string(t)) + "' is a stratagem's WHEN (or a cost change's)");
        }
    }
    check_m160_blocks(e, stratagem, where);  // M160 (D-166)
    check_m161_blocks(e, stratagem, where);  // M161 (D-167)
    if (stratagem) {
        check_stratagem_effect_parts(e, r, where);
        return e;
    }
    if (e.trigger) check_triggered(e, where);
    check_roll_rules(e, where);
    check_special_blocks(e, stratagem, where);
    check_block_combinations(e, stratagem, where);
    check_one_name(e, where);
    if (reaction) {
        e.lasting = j.contains("for");  // M208 (D-238)
        if (e.lasting) {
            check_lasting_trigger(e, where);
        } else {
            check_reaction(e, where);
            e.reaction = true;
        }
    }
    return e;
}

// ---- M203 (D-233): conditions, attacks and stratagems ----

// Weapon abilities by name ("blast"; one with an X named without it: any of its kind, as "equipped_with").
std::vector<WeaponAbility> m203_abilities(const Json& list, const std::string& where) {
    if (!list.is_array() || list.empty()) fail(where, "D-233: a list of weapon abilities names one or more");
    std::vector<WeaponAbility> out;
    for (const Json& n : list) {
        const std::string name = n.is_string() ? n.get<std::string>() : std::string();
        WeaponAbility a = parse_weapon_ability(name);
        if (std::holds_alternative<ability::Unknown>(a)) a = parse_weapon_ability(name + " 1");
        if (std::holds_alternative<ability::Unknown>(a)) fail(where, "D-233: '" + n.dump() + "' is not a weapon ability (24)");
        out.push_back(std::move(a));
    }
    return out;
}

bool sub_key(const Json& j, const char* key, const char* part) {
    return j.is_object() && j.contains(key) && j.at(key).is_object() && j.at(key).contains(part);
}

std::optional<RecordUnitFilter> m203_filter(const Json& j, const std::string& where, bool relative, bool model) {
    if (!j.is_object()) return std::nullopt;
    bool was_charged = false;
    if (j.contains("this_turn") && j.at("this_turn").is_array()) {
        for (const Json& e : j.at("this_turn")) was_charged = was_charged || (e.is_string() && e.get<std::string>() == "was_charged");
    }
    if (!was_charged && !j.contains("wholly_within_in") && !j.contains("disembarked_from") && !j.contains("warlord") &&
        !j.contains("stratagems_this_phase") && !j.contains("not_stratagems_this_phase") &&
        !sub_key(j, "models", "wounds_at_least") && !sub_key(j, "near", "wholly_within_in") &&
        !sub_key(j, "edge", "wholly_within_in")) {
        return std::nullopt;
    }
    Json rest = j;
    RecordUnitFilter extra;
    if (was_charged) {
        // CN4: "was charged this turn" (Jungle Fighters), beside the other events of this turn.
        Json kept = Json::array();
        for (const Json& e : rest.at("this_turn")) {
            if (!(e.is_string() && e.get<std::string>() == "was_charged")) kept.push_back(e);
        }
        if (kept.empty()) {
            rest.erase("this_turn");
        } else {
            rest["this_turn"] = kept;
        }
    }
    if (rest.contains("wholly_within_in")) {
        // CN4: wholly within N" of the unit or models the filter is measured from (as "within_in", D-151).
        if (!relative) fail(where, "D-233: \"wholly_within_in\" is measured as \"within_in\" is (a selection's subject, a "
                                   "trigger's or a TARGET's rule's models)");
        if (rest.contains("within_in")) fail(where, "D-233: \"within_in\" or \"wholly_within_in\", not both");
        extra.wholly_within_in = positive(rest, "wholly_within_in", where);
        rest.erase("wholly_within_in");
    }
    if (rest.contains("disembarked_from")) {
        // Codex on PR 204: read only where the filter is measured from a unit (an aura's own, of no range, is m203_aura's).
        if (!relative) fail(where, "D-233: \"disembarked_from\" is measured from the rule's unit (a selection's subject, a "
                                   "trigger's or a TARGET's; an aura's of no range)");
        if (rest.at("disembarked_from") != "this") {
            fail(where, "D-233: \"disembarked_from\" is \"this\" (the TRANSPORT the filter is measured from)");
        }
        extra.disembarked_from = true;
        rest.erase("disembarked_from");
    }
    if (rest.contains("warlord")) {
        const Json& w = rest.at("warlord");
        only_keys(w, {"keywords"}, where + " warlord");
        extra.warlord = keywords(w, "keywords", where + " warlord");
        if (extra.warlord.empty()) fail(where, "D-233: \"warlord\" names the WARLORD model's keywords");
        rest.erase("warlord");
    }
    for (const char* key : {"stratagems_this_phase", "not_stratagems_this_phase"}) {
        if (!rest.contains(key)) continue;
        std::vector<std::string>& out =
            std::string_view(key) == "stratagems_this_phase" ? extra.stratagems_this_phase : extra.not_stratagems_this_phase;
        out = keywords(rest, key, where);
        for (const std::string& n : out) {
            if (!stratagem_from_key(n) || !is_core_stratagem(*stratagem_from_key(n))) {
                fail(where, "D-233: '" + n + "' is not a core stratagem's name");
            }
        }
        rest.erase(key);
    }
    if (sub_key(rest, "models", "wounds_at_least")) {
        // CN4: one or more of its models has a W of N or more (its datasheet's: read with the keywords).
        Json& m = rest.at("models");
        extra.models_wounds_at_least = positive(m, "wounds_at_least", where + " models");
        m.erase("wounds_at_least");
        if (m.empty()) rest.erase("models");
    }
    if (sub_key(rest, "near", "wholly_within_in")) {
        // CN4: wholly within N" of the near units' models (Smoke Grenades).
        Json& n = rest.at("near");
        if (n.contains("within_in") || n.contains("engaged")) fail(where, "D-233: near is \"within_in\", \"wholly_within_in\" or \"engaged\"");
        n["within_in"] = n.at("wholly_within_in");
        n.erase("wholly_within_in");
        extra.near_wholly = true;
    }
    if (sub_key(rest, "edge", "wholly_within_in")) {
        // CN4: every model wholly within N" of one or more battlefield edges (SCOUTING OUTRIDERS, ENCIRCLING PACK).
        only_keys(rest.at("edge"), {"wholly_within_in"}, where + " edge");
        extra.edge_wholly_in = positive(rest.at("edge"), "wholly_within_in", where + " edge");
        rest.erase("edge");
    }
    RecordUnitFilter f = unit_filter(rest, where, relative, model);
    if (was_charged) f.this_turn.push_back(RecordEvent::WasCharged);
    f.wholly_within_in = extra.wholly_within_in;
    f.disembarked_from = extra.disembarked_from;
    f.warlord = std::move(extra.warlord);
    f.stratagems_this_phase = std::move(extra.stratagems_this_phase);
    f.not_stratagems_this_phase = std::move(extra.not_stratagems_this_phase);
    f.models_wounds_at_least = extra.models_wounds_at_least;
    f.near_wholly = extra.near_wholly;
    f.edge_wholly_in = extra.edge_wholly_in;
    return f;
}

std::optional<RecordAttackFilter> m203_attack_filter(const Json& j, const std::string& where) {
    if (!j.is_object()) return std::nullopt;
    const bool closest = j.contains("against") && j.at("against") == "closest";
    if (!closest && !j.contains("half_range") && !j.contains("cover") && !j.contains("damage")) return std::nullopt;
    Json rest = j;
    bool half = false;
    std::optional<bool> cover;
    int at_most = 0;
    int equal = 0;
    if (rest.contains("half_range")) {
        if (rest.at("half_range") != true) fail(where, "D-233: \"half_range\" is true or omitted");
        half = true;
        rest.erase("half_range");
    }
    if (rest.contains("cover")) {
        if (!rest.at("cover").is_boolean()) fail(where, "D-233: \"cover\" is true or false");
        cover = rest.at("cover").get<bool>();
        rest.erase("cover");
    }
    if (rest.contains("damage")) {
        const Json& d = rest.at("damage");
        only_keys(d, {"at_most", "equal"}, where + " damage");
        if (d.contains("at_most") == d.contains("equal")) fail(where, "D-233: \"damage\" is {\"at_most\": N} or {\"equal\": N}");
        if (d.contains("at_most")) at_most = positive(d, "at_most", where + " damage");
        if (d.contains("equal")) equal = positive(d, "equal", where + " damage");
        rest.erase("damage");
    }
    if (closest) rest["against"] = true;
    RecordAttackFilter f = attack_filter(rest, where);
    f.half_range = half;
    f.cover = cover;
    f.damage_at_most = at_most;
    f.damage_equal = equal;
    f.against_closest = closest;
    if (closest && (f.attacker || f.fell_back || f.s_greater_than_t || f.s_less_than_t || f.s_at_most_t)) {
        fail(where, "D-233 (own decision): \"against\": \"closest\" reads the attack's type, ability and weapons alone");
    }
    return f;
}

std::optional<RecordBlock> m203_block(const std::string& kind, const Json& b, const std::string& at) {
    if (kind == "modify" && b.is_object() && b.contains("instead_of")) {
        // MD1: "subtract 1 from the Objective Control characteristic ... instead of changing it to 0" (01.07).
        if (b.at("instead_of") != "battle_shock") fail(at, "D-233: \"instead_of\" is \"battle_shock\" (01.07's OC '-')");
        Json rest = b;
        rest.erase("instead_of");
        RecordModify m = modify_block(rest, at);
        if (m.value != ModifiedValue::ObjectiveControl || !m.attacks.weapons.empty() || m.attacks.type) {
            fail(at, "D-233: \"instead_of\": \"battle_shock\" modifies the OC (\"value\": \"OC\")");
        }
        m.instead_of_battle_shock = true;
        m.modifier.instead_of = CoreSource::BattleShocked;
        return RecordBlock{std::move(m)};
    }
    if (kind == "grant" && b.is_object() && b.contains("rule")) {
        // GR1: another rule granted ("have the Signal Flares ability"): its record attached when the game is built.
        only_keys(b, {"rule"}, at);
        RecordGrant g;
        g.rule = text(b, "rule", at);
        return RecordBlock{std::move(g)};
    }
    if (kind == "close_quarters" && b.is_object() &&
        ((b.contains("weapons") && b.at("weapons") == "all") || b.contains("abilities") ||
         (b.contains("no_hit_penalty") && b.at("no_hit_penalty").is_object()))) {
        // AT4: every ranged weapon (Ceaseless Cannonade) or the weapons of an ability (POINT-BLANK BARRAGE), and the
        // attacks that keep 10.06's penalty.
        only_keys(b, {"weapons", "abilities", "no_hit_penalty"}, at);
        RecordCloseQuarters x;
        if (b.contains("weapons") && b.at("weapons") == "all") {
            x.every_ranged = true;
        } else if (b.contains("weapons")) {
            x.weapons = names_of(b, "weapons", at);
        }
        if (b.contains("abilities")) x.abilities = m203_abilities(b.at("abilities"), at + " abilities");
        if (!x.every_ranged && x.weapons.empty() && x.abilities.empty()) {
            fail(at, "D-233: \"close_quarters\" names its weapons, \"all\" or their abilities");
        }
        if (x.every_ranged && (!x.abilities.empty())) fail(at, "D-233: every ranged weapon, or those of some abilities");
        if (b.contains("no_hit_penalty")) {
            const Json& n = b.at("no_hit_penalty");
            if (n.is_object()) {
                only_keys(n, {"except"}, at + " no_hit_penalty");
                x.penalty_kept = m203_abilities(n.at("except"), at + " no_hit_penalty except");
            } else if (n != true) {
                fail(at, "D-233: \"no_hit_penalty\" is true, {\"except\": [abilities]} or omitted");
            }
            x.no_hit_penalty = true;
        }
        return RecordBlock{std::move(x)};
    }
    if (kind == "screen") {
        // CV1: 15.10's and D-198's query, generalised.
        if (b.is_object() && (b.contains("invuln") || b.contains("cover"))) {
            // Codex on PR 204: a screen's invulnerable save would be judged per attacking model as the targets are
            // selected; no text of batches 4.4-4.6 reads one, so the block gives the benefit of cover alone.
            fail(at, "D-233: a screen gives the benefit of cover (no \"invuln\" or \"cover\": Selfless Protector's "
                     "invulnerable save stays hand-written, D-198)");
        }
        only_keys(b, {"models", "per_model", "self"}, at);
        RecordScreen x;
        if (b.contains("models")) {
            x.models = unit_filter(b.at("models"), at + " models", false, true);
            if (x.models->friendly || x.models->reads_state() || !x.models->selected.empty()) {
                fail(at, "D-233: a screen's \"models\" are of model keywords and types");
            }
        }
        for (const char* key : {"per_model", "self"}) {
            if (!b.contains(key)) continue;
            if (!b.at(key).is_boolean()) fail(at, std::string("D-233: \"") + key + "\" is true or false");
            (std::string_view(key) == "per_model" ? x.per_model : x.self) = b.at(key).get<bool>();
        }
        if (x.self && x.per_model) fail(at, "D-233 (own decision): \"self\" is 15.10's reading (no \"per_model\")");
        return RecordBlock{std::move(x)};
    }
    if (kind == "half_range") {
        // AT3: "that target is always considered to be within half range of that weapon".
        only_keys(b, {"attacks"}, at);
        RecordHalfRange x;
        if (b.contains("attacks")) x.attacks = attack_filter(b.at("attacks"), at + " attacks");
        if (x.attacks.against || x.attacks.half_range || x.attacks.cover || x.attacks.against_closest) {
            fail(at, "D-233: a half_range block's attacks are its unit's own (no \"against\", \"half_range\" or \"cover\")");
        }
        return RecordBlock{std::move(x)};
    }
    if (kind == "only_target") {
        // ST3: "it can only target that enemy unit".
        only_keys(b, {"selected", "if_eligible", "type"}, at);
        RecordOnlyTarget x;
        x.selected = text(b, "selected", at);
        if (b.contains("if_eligible")) {
            if (b.at("if_eligible") != true) fail(at, "D-233: \"if_eligible\" is true or omitted");
            x.if_eligible = true;
        }
        if (b.contains("type")) x.type = weapon_kind(b.at("type"), at);
        return RecordBlock{std::move(x)};
    }
    if (kind == "shocked_target") {
        if (b != true) fail(at, "D-233: \"shocked_target\" is true");
        return RecordBlock{RecordShockedTarget{}};
    }
    return std::nullopt;
}

std::optional<RecordStep> m203_step(const std::string& kind, const Json& b, const std::string& at) {
    if (kind == "shoot" && b.is_object() && b.contains("hits_on_sixes")) {
        // M207 (D-237): shooting at the trigger's unit in which only an unmodified 6 hits (Counterstrategist).
        if (b != Json{{"at", "trigger"}, {"hits_on_sixes", true}}) {
            fail(at, "D-237: \"hits_on_sixes\" is true, with \"at\": \"trigger\" alone");
        }
        RecordShootStep x;
        x.hits_on_sixes = true;
        return RecordStep{std::move(x)};
    }
    if (kind == "shoot" && b.is_object() && b.value("at", std::string{}) != "trigger") {
        // ST3: shooting at the effect's selection ("selected") or at any target ("any"), with some models and weapons.
        only_keys(b, {"at", "models", "weapons"}, at);
        RecordShootStep x;
        const std::string where_at = text(b, "at", at);
        if (where_at == "selected") {
            x.at = RecordShootAt::Selected;
        } else if (where_at == "any") {
            x.at = RecordShootAt::Any;
        } else {
            fail(at, "D-233: a shoot step's \"at\" is \"trigger\", \"selected\" or \"any\"");
        }
        if (b.contains("models")) {
            x.models = unit_filter(b.at("models"), at + " models", false, true);
            if (x.models->friendly || x.models->reads_state() || !x.models->selected.empty()) {
                fail(at, "D-233: a shoot step's \"models\" are of model keywords and types");
            }
        }
        x.weapons = names_of(b, "weapons", at);
        return RecordStep{std::move(x)};
    }
    if (kind == "shoot" && b.is_object() && (b.contains("models") || b.contains("weapons"))) {
        fail(at, "D-233: \"models\" and \"weapons\" go with \"at\": \"selected\" or \"any\"");
    }
    if (kind == "redeploy" && b.is_object() && b.contains("other")) {
        // CN5: "up to three other ... units".
        if (b.at("other") != true) fail(at, "D-233: \"other\" is true or omitted");
        Json rest = b;
        rest.erase("other");
        RecordStep st = step_of(kind, rest, at);
        std::get<RecordRedeploy>(st).other = true;
        return st;
    }
    if (kind == "select" && b.is_object() && b.contains("units") && b.at("units").is_object() &&
        (b.at("units").contains("abilities") || b.at("units").contains("other"))) {
        Json rest = b;
        Json& units = rest.at("units");
        std::vector<WeaponAbility> abilities;
        bool other = false;
        if (units.contains("abilities")) {
            // AT3: the units hit by attacks of weapons with one of these abilities of their own.
            abilities = m203_abilities(units.at("abilities"), at + " units abilities");
            units.erase("abilities");
        }
        if (units.contains("other")) {
            if (units.at("other") != true) fail(at, "D-233: \"other\" is true or omitted");
            other = true;
            units.erase("other");
        }
        // AT3: "count": "all": every unit so hit, without a decision ("that unit must take a Battle-shock test").
        const bool all = !abilities.empty() && rest.contains("count") && rest.at("count") == "all";
        if (all) rest.erase("count");
        RecordStep st = step_of(kind, rest, at);
        auto& x = std::get<RecordSelect>(st);
        if (!abilities.empty() && !x.hit) fail(at, "D-233: \"abilities\" goes with \"hit\"");
        if (all && (x.once_each || x.up_to)) fail(at, "D-233: \"count\": \"all\" goes without \"once_each\" or \"up_to\"");
        if (all) x.all = true;
        if (other && (x.hit || x.targets || x.destroyer || x.in_reserves)) {
            fail(at, "D-233: \"other\" is a selection of the rule's side's units by a filter");
        }
        x.abilities = std::move(abilities);
        x.other = other;
        return st;
    }
    return std::nullopt;
}

std::optional<RecordOn> m203_on(const Json& w, const std::string& where, bool stratagem) {
    if (!w.is_object()) return std::nullopt;
    const bool itself = w.contains("if") && w.at("if") == Json{{"on_battlefield", "itself"}};
    // A units filter alone is the old reading's (M174's reactions, Mortis Snares): taken here only with "moves" or "from".
    const bool any_move = w.contains("on") && w.at("on") == "ends_any_move" && (w.contains("moves") || w.contains("from"));
    if (!itself && !any_move && !w.contains("from")) return std::nullopt;
    Json rest = w;
    if (itself) rest.erase("if");
    Json units;
    std::vector<MoveType> moves;
    bool from_unit = false;
    if (rest.contains("from")) {
        // M206 (D-236): an ends_move trigger's too ("if an enemy unit ends a move within 8\" of this unit": Screening Line).
        // M207 (D-237): and a set_up trigger's ("an enemy unit is set up within 8\" of the bearer's unit": Reactive
        // Command).
        const bool set_up = w.contains("on") && w.at("on") == "set_up" && w.contains("units");
        const bool ends_move = w.contains("on") && (w.at("on") == "ends_move" || set_up) && !stratagem;
        if ((!any_move && !ends_move) || rest.at("from") != "unit") {
            fail(where, "D-233: \"from\": \"unit\" measures an ends_any_move or a rule's ends_move (D-237: or a set_up "
                        "with \"units\") trigger's units from the rule's whole unit");
        }
        from_unit = true;
        rest.erase("from");
    }
    if (any_move) {
        // CN5: an enemy unit of a filter ending moves of some types in any phase, measured from the rule's models.
        if (stratagem) fail(where, "D-233: an ends_any_move trigger with \"units\" or \"moves\" is a rule's");
        if (rest.contains("moves")) {
            moves = moves_of(rest.at("moves"), where, true);
            rest.erase("moves");
        }
        if (rest.contains("units")) {
            units = rest.at("units");
            rest.erase("units");
        }
    }
    RecordOn o = on_of(rest, where, stratagem);
    if (itself) {
        // CN5: "if the bearer is on the battlefield" (not embarked): a deployed trigger's.
        if (!has_trigger(o, RecordTrigger::Deployed)) fail(where, "D-233: {\"on_battlefield\": \"itself\"} is a deployed trigger's");
        o.on_battlefield_itself = true;
    }
    o.from_unit = from_unit;
    if (any_move) {
        o.moves = std::move(moves);
        if (!units.is_null()) {
            o.units = owned_filter(units, where + " units", true, false);
            if (o.units->friendly != std::optional<bool>(false)) {
                fail(where, "D-233: an ends_any_move trigger's \"units\" are enemy units (\"side\": \"enemy\")");
            }
        }
    }
    return o;
}

std::optional<RecordAura> m203_aura(const Json& j, const RuleRecord& r, const std::string& where) {
    // CN4: the units that disembarked from the aura's TRANSPORT this turn, wherever they are (no range: Transport
    // Support).
    if (!j.is_object() || j.contains("range") || !sub_key(j, "units", "disembarked_from")) return std::nullopt;
    if (j.at("units").at("disembarked_from") != "this") {
        fail(where, "D-233: \"disembarked_from\" is \"this\" (the TRANSPORT the filter is measured from)");
    }
    Json rest = j;
    rest["range"] = 1;
    rest.at("units").erase("disembarked_from");  // aura_of refuses it beside a range
    RecordAura a = aura_of(rest, r, where);
    a.range_in = 0;
    a.units.disembarked_from = true;
    return a;
}

std::optional<RecordEffect> m203_effect(const Json& j, const RuleRecord& r, const std::string& where) {
    if (!j.is_object() || !j.contains("steps")) return std::nullopt;
    // ST3: "steps": "once": a stratagem's steps made once for all its targets.
    if (j.at("steps") != "once") fail(where, "D-233: \"steps\" is \"once\" or omitted");
    if (r.key.kind != RuleKind::Stratagem) fail(where, "D-233: \"steps\": \"once\" is a stratagem effect's");
    Json rest = j;
    rest.erase("steps");
    RecordEffect e = effect_of(rest, r, where);
    if (e.steps.empty()) fail(where, "D-233: \"steps\": \"once\" goes with the effect's steps");
    e.steps_once = true;
    return e;
}

}  // namespace

std::string_view to_string(RuleKind k) { return kKinds[static_cast<std::size_t>(k)]; }

std::string_view to_string(RecordEvent e) {
    for (const auto& [k, n] : kEvents) {
        if (k == e) return n;
    }
    return "";
}

std::string_view to_string(RecordTrigger t) {
    for (const auto& [k, n] : kTriggers) {
        if (k == t) return n;
    }
    return "";
}

std::string_view to_string(RecordRoll r) {
    for (const auto& [k, n] : kRolls) {
        if (k == r) return n;
    }
    return "?";
}

std::optional<RuleKind> rule_kind_from_string(std::string_view s) {
    for (std::size_t i = 0; i < kKinds.size(); ++i) {
        if (kKinds[i] == s) return static_cast<RuleKind>(i);
    }
    return std::nullopt;
}

std::optional<int> RuleRecord::value(std::string_view name) const {
    for (const auto& [k, v] : values) {
        if (k == name) return v;
    }
    return std::nullopt;
}

// M149 (D-151): a stratagem's TARGET.
RecordTarget target_of(const Json& j, const std::string& where);

namespace {

// M207 (D-237): a filter of keywords, the model types a unit contains and branches of those: read wherever the unit is.
bool of_keywords_and_models(const RecordUnitFilter& f) {
    RecordUnitFilter own = f;
    own.any_of.clear();
    own.has_models.clear();
    return static_filter(own) && std::all_of(f.any_of.begin(), f.any_of.end(), of_keywords_and_models);
}

// M203 (D-233, ST3): a TARGET's "also" parts: further units beside the main part's one unit.
std::optional<RecordTarget> m203_target(const Json& j, const std::string& where) {
    if (!j.is_object() || !j.contains("also")) return std::nullopt;
    Json rest = j;
    const Json also = rest.at("also");
    rest.erase("also");
    RecordTarget t = target_of(rest, where);
    if (t.destroyer || t.trigger_unit || t.targeted || t.hit || t.lost_models || t.fell_back_from || t.in_reserves ||
        t.model || t.embarked || t.embarked_in_targeted || t.charge_target || t.just_destroyed || t.wounded ||
        t.up_to > 1 || !t.up_to_units.empty()) {
        fail(where, "D-233: a TARGET with \"also\" parts has one unit of a filter as its main part");
    }
    if (!also.is_array() || also.empty()) fail(where, "D-233: \"also\" lists the TARGET's further parts");
    for (const Json& a : also) {
        const std::string at = where + " also";
        only_keys(a, {"units", "exactly", "up_to", "at_least", "any", "within_in", "visible", "engaged_with_same"}, at);
        RecordTarget::Also x;
        if (!a.contains("units")) fail(at, "D-233: an \"also\" part names its units");
        x.units = unit_filter(a.at("units"), at + " units");
        if (x.units.friendly == std::optional<bool>(false)) fail(at, "D-233: an \"also\" part's units are its player's (15.01)");
        x.units.friendly = true;
        // M207 (D-237): "any": true: any number of them, none too ("Any number of ... units": Flexible Command).
        if (a.contains("any") && a.at("any") != true) fail(at, "D-237: \"any\" is true or omitted");
        const int counts = static_cast<int>(a.contains("exactly")) + static_cast<int>(a.contains("up_to")) +
                           static_cast<int>(a.contains("at_least")) + static_cast<int>(a.contains("any"));
        if (counts > 1) fail(at, "D-233: a part counts \"exactly\", \"up_to\" or \"at_least\" (none: exactly 1; D-237: or \"any\")");
        x.exactly = a.contains("exactly") ? positive(a, "exactly", at) : counts == 0 ? 1 : 0;
        if (a.contains("up_to")) x.up_to = positive(a, "up_to", at);
        if (a.contains("at_least")) x.at_least = positive(a, "at_least", at);
        if (a.contains("within_in")) x.within_in = positive(a, "within_in", at);
        for (const char* key : {"visible", "engaged_with_same"}) {
            if (!a.contains(key)) continue;
            if (a.at(key) != true) fail(at, std::string("D-233: \"") + key + "\" is true or omitted");
            (std::string_view(key) == "visible" ? x.visible : x.engaged_with_same) = true;
        }
        t.also.push_back(std::move(x));
    }
    return t;
}

}  // namespace

RecordTarget target_of(const Json& j, const std::string& where) {
    if (std::optional<RecordTarget> x = m203_target(j, where)) return std::move(*x);  // D-233
    only_keys(j, {"units", "the_trigger_unit", "targeted", "not_selected_to_shoot", "eligible_to_fight", "count",
                  "unengaged", "near_trigger_unit", "engaged_with", "about_to_consolidate", "about_to_pile_in", "away_in",
                  "was_eligible_to_fight", "hit", "in_reserves", "just_destroyed", "not_selected_to_fight",
                  "wounded", "model", "charge_target", "embarked", "lost_models", "fell_back_from", "destroyer"},
              where);
    RecordTarget t;
    if (!j.contains("units")) fail(where, "D-151: a TARGET names its units");
    t.units = unit_filter(j.at("units"), where + " units");
    if (j.contains("destroyer")) {
        // M181b (D-199, F6): "TARGET: That enemy unit" (the one that destroyed the WHEN's unit): an enemy unit.
        if (j.at("destroyer") != true) fail(where, "D-199: \"destroyer\" is true or omitted");
        t.destroyer = true;
        if (t.units.friendly != std::optional<bool>(false) || t.units.reads_state() || !t.units.selected.empty() ||
            j.size() != 2) {
            fail(where, "D-199: the destroyer is the one target, an enemy unit of keywords (\"side\": \"enemy\")");
        }
        return t;
    }
    if (t.units.friendly != std::optional<bool>(true)) {
        fail(where, "D-151: a stratagem targets units of its player's army (\"side\": \"friendly\", 15.01)");
    }
    const auto flag = [&](std::string_view key, bool& out) {
        if (!j.contains(key)) return;
        if (j.at(key) != true) fail(where, "D-151: '" + std::string(key) + "' is true or omitted");
        out = true;
    };
    flag("the_trigger_unit", t.trigger_unit);
    flag("targeted", t.targeted);
    flag("not_selected_to_shoot", t.not_selected_to_shoot);
    flag("eligible_to_fight", t.eligible_to_fight);
    flag("unengaged", t.unengaged);                        // M150 (D-152)
    flag("about_to_consolidate", t.about_to_consolidate);  // M150 (D-152)
    flag("about_to_pile_in", t.about_to_pile_in);          // M181 (D-198, F1)
    flag("was_eligible_to_fight", t.was_eligible_to_fight);  // M162 (D-168)
    flag("hit", t.hit);                                      // M162 (D-168)
    flag("in_reserves", t.in_reserves);                      // M165 (D-171)
    flag("just_destroyed", t.just_destroyed);                // M168 (D-174)
    flag("not_selected_to_fight", t.not_selected_to_fight);  // M168 (D-174)
    flag("wounded", t.wounded);                              // M168 (D-174)
    flag("lost_models", t.lost_models);                      // M175 (D-191, F3)
    flag("fell_back_from", t.fell_back_from);                // M176 (D-192, F6)
    flag("charge_target", t.charge_target);                  // M174 (D-187, TG1)
    if (t.charge_target && (t.trigger_unit || t.targeted || t.hit || t.in_reserves || t.up_to > 1)) {
        fail(where, "D-187: a charge target of the WHEN's unit is the one target");
    }
    if (t.just_destroyed && !t.trigger_unit) fail(where, "D-174: \"just_destroyed\" is the trigger's unit (\"the_trigger_unit\")");
    if (j.contains("embarked")) {  // M174b (D-189, TP1)
        const Json& e = j.at("embarked");
        if (e == true) {
            // M207 (D-237): without "the_trigger_unit", any unit embarked within a TRANSPORT on the battlefield
            // (VOX-RELAY: "One INFANTRY OFFICER unit from your army embarked within a TRANSPORT").
            t.embarked = true;
        } else if (e == "targeted") {
            t.embarked_in_targeted = true;
            if (t.trigger_unit || t.targeted || t.hit) {
                fail(where, "D-189: a unit embarked within a targeted TRANSPORT is the one target");
            }
        } else {
            fail(where, "D-189: \"embarked\" is true or \"targeted\"");
        }
    }
    if (j.contains("model")) {  // M168 (D-174, Codex on PR 125): one model of the unit, selected with the stratagem
        t.model = unit_filter(j.at("model"), where + " model", false, true);
        if (t.model->friendly || !static_filter(*t.model)) {  // M207 (D-237): or of branches of those
            fail(where, "D-174: a TARGET's \"model\" is of model keywords, types or \"bodyguard\"");
        }
    }
    if (j.contains("near_trigger_unit")) {
        t.near_trigger_unit = integer(j.at("near_trigger_unit"), "near_trigger_unit", where);  // M150 (D-152)
        if (t.near_trigger_unit < 1) fail(where, "D-152: a range is at least 1\"");
    }
    if (j.contains("away_in")) t.away_in = positive(j, "away_in", where);  // M161 (D-167, S3)
    if (j.contains("engaged_with")) {
        t.engaged_with = text(j, "engaged_with", where);  // M150 (D-152): a selection's name
        if (t.engaged_with.empty()) fail(where, "D-152: \"engaged_with\" names a selection");
    }
    if (j.contains("count")) {
        const Json& c = j.at("count");
        only_keys(c, {"up_to", "in_aura", "units"}, where + " count");
        t.up_to = integer(c.at("up_to"), "up_to", where);
        if (t.up_to < 2) fail(where, "D-151: \"up_to\" is 2 or more (one unit is the default)");
        // M163 (D-169): or any N of them (Siegebreaker Strike).
        if (c.contains("in_aura")) t.in_aura = text(c, "in_aura", where);
        if (c.contains("units")) {  // M165 (D-171): up to N of these, or one of the TARGET's
            if (c.contains("in_aura")) fail(where, "D-171: \"count\" names \"in_aura\" or \"units\"");
            t.up_to_units.push_back(unit_filter(c.at("units"), where + " count units"));
            if (t.up_to_units.front().friendly || t.up_to_units.front().reads_state() ||
                !t.up_to_units.front().selected.empty()) {
                fail(where, "D-171: the units of \"count\" are of keywords (no side, state or selection)");
            }
        }
    }
    if (t.trigger_unit && (t.targeted || t.up_to > 1)) fail(where, "D-151: the trigger's unit is the one target");
    if (t.lost_models && (t.trigger_unit || t.targeted || t.hit || t.up_to > 1)) {
        fail(where, "D-191: a unit that lost models to the attacking unit's attacks is the one target");
    }
    if (t.hit && (t.trigger_unit || t.targeted || t.up_to > 1)) {
        fail(where, "D-168: a unit hit by the attacking unit's attacks is the one target");
    }
    if (t.fell_back_from && (t.trigger_unit || t.targeted || t.hit || t.lost_models || t.up_to > 1 || t.in_reserves ||
                             t.charge_target)) {
        fail(where, "D-192: a unit the falling-back unit was engaged with is the one target");
    }
    // M165 (D-171): a unit in Strategic Reserves has no place to be measured, targeted, engaged or hit.
    if (t.in_reserves && (t.trigger_unit || t.targeted || t.hit || t.unengaged || t.near_trigger_unit != 0 ||
                          !t.engaged_with.empty() || t.about_to_consolidate || t.about_to_pile_in || t.away_in != 0 ||
                          !t.in_aura.empty() || t.not_selected_to_shoot || t.eligible_to_fight || t.was_eligible_to_fight ||
                          t.units.reads_state())) {
        fail(where, "D-171: a TARGET in Strategic Reserves is of keywords alone");
    }
    // M174b (D-189): an embarked unit is not on the battlefield either.
    if ((t.embarked || t.embarked_in_targeted) &&
        (t.in_reserves || t.unengaged || t.near_trigger_unit != 0 || !t.engaged_with.empty() || t.about_to_consolidate ||
         t.about_to_pile_in || t.away_in != 0 || !t.in_aura.empty() || t.up_to > 1 || t.model || t.charge_target ||
         !of_keywords_and_models(t.units))) {
        fail(where, "D-189: an embarked TARGET is of keywords alone (D-237: or of the models it contains)");
    }
    // M168 (D-174, Codex on PR 125): a model of one unit on the battlefield.
    if (t.model && (t.up_to > 1 || t.in_reserves || t.just_destroyed)) {
        fail(where, "D-174: a TARGET's \"model\" is a model of one unit on the battlefield");
    }
    return t;
}

namespace {

// M158 (D-164, F1): a datasheet ability's source names one datasheet ("datasheet") or several with the same ability's
// name and text ("datasheets": the first is the key's id, the others also_ids).
std::string datasheet_ids(const Json& s, std::vector<std::string>& also, const std::string& where) {
    if (s.contains("datasheet") == s.contains("datasheets")) fail(where, "D-164: a source names \"datasheet\" or \"datasheets\"");
    if (s.contains("datasheet")) return text(s, "datasheet", where);
    const std::vector<std::string> ids = keywords(s, "datasheets", where);
    if (ids.size() < 2) fail(where, "D-164: \"datasheets\" lists two or more (one: \"datasheet\")");
    for (std::size_t i = 0; i < ids.size(); ++i) {
        if (std::count(ids.begin(), ids.end(), ids[i]) > 1) fail(where, "D-164: a datasheet is listed once");
    }
    also.assign(ids.begin() + 1, ids.end());
    return ids.front();
}

// M168 (D-174): a muster part's units: of keywords and datasheets (no side, state or selection).
RecordUnitFilter muster_units(const Json& j, const std::string& at) {
    RecordUnitFilter u = unit_filter(j, at);
    if (u.friendly || u.reads_state() || !u.selected.empty()) {
        fail(at, "D-174: a muster part's units are of keywords and datasheets (no side, state or selection)");
    }
    return u;
}

// M168 (D-174, own decision): a detachment rule's other muster parts (RecordMuster).
RecordMuster muster_parts_of(const Json& j, const std::string& where) {
    RecordMuster out;
    out.rule = text(j, "name", where);  // the rule's name: what a unit's "gains" and "selected" name
    if (j.contains("keywords")) {
        const Json& k = j.at("keywords");
        if (!k.is_array() || k.empty()) fail(where, "D-174: \"keywords\" lists units and the keywords they have");
        for (const Json& x : k) {
            only_keys(x, {"units", "keywords", "if_warlord"}, where + " keywords");
            if (!x.contains("units") || !x.contains("keywords")) fail(where, "D-174: a keywords part names units and keywords");
            out.keywords.push_back({muster_units(x.at("units"), where + " keywords units"),
                                    keywords(x, "keywords", where + " keywords"), std::nullopt});
            if (x.contains("if_warlord")) {  // M208 (D-238)
                out.keywords.back().if_warlord = muster_units(x.at("if_warlord"), where + " keywords if_warlord");
            }
        }
    }
    if (j.contains("warlord")) out.warlord = muster_units(j.at("warlord"), where + " warlord");
    if (j.contains("select")) {
        const Json& sel = j.at("select");
        if (!sel.is_array() || sel.empty()) fail(where, "D-174: \"select\" lists the units a player can select");
        for (const Json& x : sel) {
            const std::string at = where + " select";
            only_keys(x, {"units", "up_to", "models", "keywords", "abilities", "attached", "leads", "exactly"}, at);
            RecordMusterSelect s;
            if (!x.contains("units") || x.contains("up_to") == x.contains("exactly")) {
                fail(at, "D-174: a selection names its units and \"up_to\" (D-233: or \"exactly\")");
            }
            s.units = muster_units(x.at("units"), at + " units");
            const Json& u = x.contains("exactly") ? x.at("exactly") : x.at("up_to");
            if (u == "any") {
                // M203 (D-233, MU1): "you can select one or more ... units", with no cap.
                if (x.contains("exactly")) fail(at, "D-233: \"exactly\" is a number");
                s.any = true;
                s.up_to_incursion = s.up_to_strike_force = s.up_to_onslaught = 1;
            } else if (x.contains("exactly")) {
                // M203 (D-233, MU1): "select 3 WAR DOG units": that many, at every battle size (the Knights' KM1).
                s.exactly = positive(x, "exactly", at);
                s.up_to_incursion = s.up_to_strike_force = s.up_to_onslaught = s.exactly;
            } else if (u.is_number_integer()) {
                s.up_to_incursion = s.up_to_strike_force = s.up_to_onslaught = integer(u, "up_to", at);
            } else {
                only_keys(u, {"incursion", "strike_force", "onslaught"}, at + " up_to");
                if (!u.contains("incursion") || !u.contains("strike_force")) {
                    fail(at, "D-174: \"up_to\" by battle size names \"incursion\" and \"strike_force\"");
                }
                s.up_to_incursion = integer(u.at("incursion"), "incursion", at);
                s.up_to_strike_force = integer(u.at("strike_force"), "strike_force", at);
                s.up_to_onslaught = u.contains("onslaught") ? integer(u.at("onslaught"), "onslaught", at) : 0;
            }
            if (s.up_to_incursion < 1 || s.up_to_strike_force < 1 || s.up_to_onslaught < 0) {
                fail(at, "D-174: \"up_to\" is at least 1");
            }
            if (x.contains("models")) {
                if (!x.at("models").is_boolean()) fail(at, "D-174: \"models\" is true or false");
                s.models = x.at("models").get<bool>();
            }
            s.keywords = keywords(x, "keywords", at);
            s.abilities = keywords(x, "abilities", at);
            for (const std::string& a : s.abilities) {
                const AbilityText t = make_ability_text(a, "");
                if (!t.ability || std::holds_alternative<unit_ability::Unknown>(*t.ability)) {
                    fail(at, "D-174: '" + a + "' is not a core ability");
                }
            }
            if (s.keywords.empty() && s.abilities.empty()) fail(at, "D-174: a selection gains keywords or core abilities");
            if (x.contains("attached")) {
                if (!x.at("attached").is_boolean()) fail(at, "D-174: \"attached\" is true or false");
                s.attached = x.at("attached").get<bool>();
            }
            if (x.contains("leads")) {
                // M173 (D-180, AS4): "While the selected unit is leading a unit, models in that unit have ...".
                if (x.at("leads") != true) fail(at, "D-180: \"leads\" is true or omitted");
                if (s.attached || s.models || !s.keywords.empty() || s.abilities.empty()) {
                    fail(at, "D-180: a selection that \"leads\" gains core abilities alone (no \"attached\", \"models\" "
                             "or \"keywords\")");
                }
                // (own decision, D-180) Written into the units' gains at muster, so only the set-up abilities that
                // are used before the battle starts (24.09, 24.20, 24.31): one used in play would outlive the leader.
                for (const std::string& a : s.abilities) {
                    const AbilityText t = make_ability_text(a, "");
                    if (!std::holds_alternative<unit_ability::DeepStrike>(*t.ability) &&
                        !std::holds_alternative<unit_ability::Infiltrators>(*t.ability) &&
                        !std::holds_alternative<unit_ability::Scouts>(*t.ability)) {
                        fail(at, "D-180: a selection that \"leads\" gains set-up abilities alone (Deep Strike, "
                                 "Infiltrators, Scouts X\"), not '" + a + "'");
                    }
                }
                s.leads = true;
            }
            out.select.push_back(std::move(s));
        }
    }
    if (j.contains("cannot_include")) {
        // M173 (D-180, AS1): the units the army cannot include.
        const Json& c = j.at("cannot_include");
        if (!c.is_array() || c.empty()) fail(where, "D-180: \"cannot_include\" lists filters of units");
        for (const Json& x : c) out.cannot_include.push_back(muster_units(x, where + " cannot_include"));
    }
    if (j.contains("allies")) {
        // M173 (D-180, AS2): units included although a restriction would forbid them, with their own limits.
        const Json& a = j.at("allies");
        const std::string at = where + " allies";
        only_keys(a, {"units", "points", "not_warlord", "enhancements"}, at);
        RecordMusterAllies x;
        if (!a.contains("units")) fail(at, "D-180: \"allies\" names its units");
        x.units = muster_units(a.at("units"), at + " units");
        if (a.contains("points")) {
            x.points = integer(a.at("points"), "points", at);
            if (x.points < 1) fail(at, "D-180: an allies' points cap is at least 1");
        }
        if (a.contains("not_warlord")) {
            if (a.at("not_warlord") != true) fail(at, "D-180: \"not_warlord\" is true or omitted");
            x.not_warlord = true;
        }
        if (a.contains("enhancements")) {
            const Json& e = a.at("enhancements");
            only_keys(e, {"units"}, at + " enhancements");
            if (!e.contains("units")) fail(at, "D-180: \"enhancements\" names the units (\"units\")");
            x.enhancement_units = muster_units(e.at("units"), at + " enhancements units");
        }
        out.allies = std::move(x);
    }
    if (j.contains("bodyguard")) {
        // M174b (D-189, AT1): "If a MINISTORUM PRIEST or INQUISITOR model ... can be attached to a SISTERS OF BATTLE
        // SQUAD, it can be attached to this unit instead": the leaders' bodyguard lists widened to the rule's datasheet.
        const Json& b = j.at("bodyguard");
        if (!b.is_array() || b.empty()) fail(where, "D-189: \"bodyguard\" lists {\"as\": datasheet, \"leaders\": filter}");
        for (const Json& x : b) {
            const std::string at = where + " bodyguard";
            only_keys(x, {"as", "leaders"}, at);
            RecordMusterBodyguard g;
            g.as = text(x, "as", at);
            if (g.as.empty()) fail(at, "D-189: \"as\" names the datasheet a leader can be attached to");
            if (!x.contains("leaders")) fail(at, "D-189: \"bodyguard\" names its \"leaders\" (a filter of keywords)");
            g.leaders = muster_units(x.at("leaders"), at + " leaders");
            if (g.leaders.keywords.empty() && g.leaders.any_keywords.empty()) {
                fail(at, "D-189: the leaders are of keywords or datasheet names");
            }
            out.bodyguards.push_back(std::move(g));
        }
    }
    if (j.contains("at_most")) {
        // M179 (D-196, F6): "You cannot include more than one EMPEROR'S CHAMPION unit in your army".
        const Json& a = j.at("at_most");
        if (!a.is_array() || a.empty()) fail(where, "D-196: \"at_most\" lists {\"units\": filter, \"count\": N}");
        for (const Json& x : a) {
            const std::string at = where + " at_most";
            only_keys(x, {"units", "count"}, at);
            if (!x.contains("units") || !x.contains("count")) fail(at, "D-196: \"at_most\" names its units and count");
            RecordMusterAtMost m;
            m.units = muster_units(x.at("units"), at + " units");
            m.count = integer(x.at("count"), "count", at);
            if (m.count < 1) fail(at, "D-196: an army's limit is at least 1 unit");
            out.at_most.push_back(std::move(m));
        }
    }
    if (j.contains("split")) {
        // M181b (D-199, LS1): the unit split in two in the Declare Battle Formations step.
        const Json& x = j.at("split");
        const std::string at = where + " split";
        only_keys(x, {"types", "equal"}, at);
        RecordMusterSplit sp;
        if (x.contains("types")) sp.types = keywords(x, "types", at);
        if (x.contains("equal")) {
            if (x.at("equal") != true) fail(at, "D-199: \"equal\" is true or omitted");
            sp.equal = true;
        }
        if (sp.equal == !sp.types.empty()) fail(at, "D-199: a split names the second unit's model \"types\" or \"equal\"");
        out.split = std::move(sp);
    }
    if (j.contains("support_with")) {
        // M181b (D-199, LS2): the Leader ability is the Support ability while the army includes a unit of the filter.
        out.support_with = muster_units(j.at("support_with"), where + " support_with");
        if (out.support_with->keywords.empty() && out.support_with->any_keywords.empty()) {
            fail(where, "D-199: \"support_with\" names keywords or datasheet names");
        }
    }
    if (j.contains("no_enhancements")) {  // M185 (D-211, X11)
        if (j.at("no_enhancements") != true) fail(where, "D-211: \"no_enhancements\" is true or omitted");
        out.no_enhancements = true;
    }
    if (j.contains("join")) out.join = parse_unit_join(j.at("join"), where + " join");              // M210 (D-240, LA1)
    if (j.contains("leaders")) out.leaders = parse_leader_limit(j.at("leaders"), where + " leaders");  // LA2
    if (!j.contains("keywords") && !j.contains("warlord") && !j.contains("select") && !j.contains("cannot_include") &&
        !j.contains("allies") && !j.contains("bodyguard") && !j.contains("at_most") && !j.contains("split") &&
        !j.contains("support_with") && !j.contains("no_enhancements") && !j.contains("join") && !j.contains("leaders")) {
        fail(where, "D-174: \"name\" goes with a muster part (\"keywords\", \"warlord\" or \"select\"; D-180: "
                    "\"cannot_include\" or \"allies\"; D-189: \"bodyguard\"; D-196: \"at_most\")");
    }
    return out;
}

// M162 (D-168, U1): a detachment rule's list building: the Marks of Chaos.
RecordMarks marks_of(const Json& j, const std::string& where) {
    const Json& m = j.at("marks");
    const std::string at = where + " marks";
    only_keys(m, {"keywords", "units", "forbidden", "same_mark"}, at);
    RecordMarks out;
    out.keywords = keywords(m, "keywords", at);
    if (out.keywords.size() < 2) fail(at, "D-168: the marks are two or more keywords");
    if (!m.contains("units")) fail(at, "D-168: the marks name the units that gain one");
    out.units = unit_filter(m.at("units"), at + " units");
    if (out.units.friendly || out.units.reads_state() || !out.units.selected.empty()) {
        fail(at, "D-168: the units that gain a mark are of keywords (no side, state or selection)");
    }
    if (m.contains("forbidden")) {
        const Json& f = m.at("forbidden");
        if (!f.is_array() || f.empty()) fail(at, "D-168: \"forbidden\" lists marks and their units");
        for (const Json& x : f) {
            only_keys(x, {"mark", "units"}, at + " forbidden");
            RecordMarkForbidden b;
            b.mark = text(x, "mark", at);
            if (std::find(out.keywords.begin(), out.keywords.end(), b.mark) == out.keywords.end()) {
                fail(at, "D-168: a forbidden mark is one of the marks, not '" + b.mark + "'");
            }
            if (!x.contains("units")) fail(at, "D-168: a forbidden mark names its units");
            b.units = unit_filter(x.at("units"), at + " forbidden units");
            if (b.units.friendly || b.units.reads_state() || !b.units.selected.empty()) {
                fail(at, "D-168: a forbidden mark's units are of keywords");
            }
            out.forbidden.push_back(std::move(b));
        }
    }
    if (m.contains("same_mark")) {
        const Json& s = m.at("same_mark");
        if (!s.is_array() || s.empty()) fail(at, "D-168: \"same_mark\" lists \"attached\" and/or \"embarked\"");
        for (const Json& x : s) {
            if (x == "attached") {
                out.same_attached = true;
            } else if (x == "embarked") {
                out.same_embarked = true;
            } else {
                fail(at, "D-168: \"same_mark\" is \"attached\" or \"embarked\", not " + x.dump());
            }
        }
    }
    return out;
}

// M162 (D-168): whether a filter of the record names "used" (a key no other part of the format has).
bool reads_used(const Json& j) {
    if (j.is_object()) {
        if (j.contains("used")) return true;
        for (const auto& [k, v] : j.items()) {
            if (reads_used(v)) return true;
        }
    } else if (j.is_array()) {
        for (const Json& v : j) {
            if (reads_used(v)) return true;
        }
    }
    return false;
}

// M164 (D-170): whether a filter of the record reads "this_phase": ["destroyed_unit"].
bool reads_destroyed_unit(const Json& j) {
    if (j.is_object()) {
        if (const auto it = j.find("this_phase"); it != j.end() && it->is_array()) {
            for (const Json& e : *it) {
                if (e == "destroyed_unit") return true;
            }
        }
        for (const auto& [k, v] : j.items()) {
            if (reads_destroyed_unit(v)) return true;
        }
    } else if (j.is_array()) {
        for (const Json& v : j) {
            if (reads_destroyed_unit(v)) return true;
        }
    }
    return false;
}

// M174 (D-187): whether the record's JSON names `event` in a "this_turn" or "this_phase" list, or has the key `key`
// anywhere (every such key's value is read strictly by its parser).
bool reads_event(const Json& j, std::string_view event) {
    if (j.is_object()) {
        for (const char* list : {"this_turn", "this_phase"}) {
            if (const auto it = j.find(list); it != j.end() && it->is_array()) {
                for (const Json& e : *it) {
                    // A string compared as a string (MSVC finds Json == std::string_view ambiguous).
                    if (e.is_string() && e.get_ref<const std::string&>() == event) return true;
                }
            }
        }
        for (const auto& [k, v] : j.items()) {
            if (reads_event(v, event)) return true;
        }
    } else if (j.is_array()) {
        for (const Json& v : j) {
            if (reads_event(v, event)) return true;
        }
    }
    return false;
}

// M207 (D-237): whether a filter of the record reads "this_phase": [..., `event`, ...].
bool reads_phase_event(const Json& j, std::string_view event) {
    if (j.is_object()) {
        if (const auto it = j.find("this_phase"); it != j.end() && it->is_array()) {
            for (const Json& e : *it) {
                if (e.is_string() && e.get_ref<const std::string&>() == event) return true;
            }
        }
    }
    if (!j.is_object() && !j.is_array()) return false;
    return std::any_of(j.begin(), j.end(), [event](const Json& v) { return reads_phase_event(v, event); });
}

// M203 (D-233): a key of this value anywhere in the record.
bool has_key_value(const Json& j, std::string_view key, std::string_view value) {
    if (j.is_object()) {
        for (const auto& [k, v] : j.items()) {
            if ((k == key && v.is_string() && v.get_ref<const std::string&>() == value) || has_key_value(v, key, value)) {
                return true;
            }
        }
    } else if (j.is_array()) {
        for (const Json& v : j) {
            if (has_key_value(v, key, value)) return true;
        }
    }
    return false;
}

bool has_key(const Json& j, std::string_view key) {
    if (j.is_object()) {
        for (const auto& [k, v] : j.items()) {
            if (k == key || has_key(v, key)) return true;
        }
    } else if (j.is_array()) {
        for (const Json& v : j) {
            if (has_key(v, key)) return true;
        }
    }
    return false;
}

// M173 (D-180): whether the record names doctrines anywhere (an effect's, a step's or a filter's "doctrine", a block's
// "doctrine_active", "doctrine_never" or "doctrine_extra"). Every such key's value is read strictly by its parser.
bool reads_doctrines(const Json& j) {
    if (j.is_object()) {
        for (const auto& [k, v] : j.items()) {
            if (k == "doctrine" || k == "doctrine_active" || k == "doctrine_never" || k == "doctrine_extra") return true;
            if (reads_doctrines(v)) return true;
        }
    } else if (j.is_array()) {
        for (const Json& v : j) {
            if (reads_doctrines(v)) return true;
        }
    }
    return false;
}

// M202 (D-232): whether the record names Orders anywhere (an Order's definition, a filter's "order", an Orders block or
// step, a trigger's "holders"). Every such key's value is read strictly by its parser.
bool reads_orders(const Json& j) {
    if (j.is_object()) {
        for (const auto& [k, v] : j.items()) {
            if (k == "order" || k == "issue_order" || k == "order_allowance" || k == "order_count" || k == "order_range" ||
                k == "order_eligible" || k == "order_also" || k == "orders_at_once" || k == "order_lasting" ||
                k == "order_with" || k == "share_orders" || k == "holders") {
                return true;
            }
            if (reads_orders(v)) return true;
        }
    } else if (j.is_array()) {
        for (const Json& v : j) {
            if (reads_orders(v)) return true;
        }
    }
    return false;
}

}  // namespace

RuleRecord parse_rule_record(const Json& j, const std::string& where) {
    const bool is_stratagem = j.is_object() && j.contains("source") && j.at("source").is_object() &&
                              j.at("source").value("kind", std::string()) == "stratagem";
    if (is_stratagem) {
        only_keys(j, {"kind", "source", "army_faction", "values", "cp", "when", "target", "effects", "once_per_battle"},
                  where);
    } else {
        only_keys(j, {"kind", "source", "army_faction", "values", "muster", "effects", "not_in_play", "any_army_faction"},
                  where);
    }
    if (!j.contains("kind") || j.at("kind") != "vibehammer-army-rule") {
        fail(where, "D-147: a record's kind is \"vibehammer-army-rule\"");
    }
    RuleRecord r;
    r.json = j;
    if (!j.contains("source")) fail(where, "D-147: a record has a source");
    const Json& s = j.at("source");
    const std::string sw = where + " source";
    const std::string kind = text(s, "kind", sw);
    const std::optional<RuleKind> k = rule_kind_from_string(kind);
    if (!k || *k == RuleKind::CoreAbility) fail(sw, "D-147: '" + kind + "' is not a record's source kind");
    r.key.kind = *k;
    switch (*k) {
        case RuleKind::ArmyRule:
            only_keys(s, {"kind", "name", "hash", "also_hashes"}, sw);
            r.key.name = text(s, "name", sw);
            break;
        case RuleKind::DatasheetAbility:
            only_keys(s, {"kind", "datasheet", "datasheets", "name", "hash", "also_hashes"}, sw);
            r.key.id = datasheet_ids(s, r.also_ids, sw);
            r.key.name = text(s, "name", sw);
            break;
        case RuleKind::WargearAbility:
            only_keys(s, {"kind", "datasheet", "datasheets", "entry", "name", "hash"}, sw);
            r.key.id = datasheet_ids(s, r.also_ids, sw);
            r.key.name = text(s, "name", sw);
            if (s.contains("entry")) r.key.entry = text(s, "entry", sw);
            break;
        case RuleKind::DetachmentRule:
        case RuleKind::Enhancement:
            only_keys(s, {"kind", "id", "hash"}, sw);
            r.key.id = text(s, "id", sw);
            break;
        case RuleKind::Stratagem:
            only_keys(s, {"kind", "wahapedia", "hash"}, sw);  // M149 (D-151): D-147 section 3's key
            r.key.id = text(s, "wahapedia", sw);
            break;
        case RuleKind::CoreAbility:
            break;
    }
    r.hash = text(s, "hash", sw);
    // M168b (D-175): the hashes of the rule's other texts it also applies (one shared rule worded per datasheet).
    if (s.contains("also_hashes")) {
        r.also_hashes = s.at("also_hashes").get<std::vector<std::string>>();
        if (r.also_hashes.empty()) fail(sw, "D-175: \"also_hashes\" lists one or more hashes");
        for (const std::string& h : r.also_hashes) {
            if (h.size() != 24 || h.rfind("fnv1a64:", 0) != 0) fail(sw, "D-175: \"" + h + "\" is not an fnv1a64 hash");
        }
    }
    if (r.hash.size() != 24 || r.hash.rfind("fnv1a64:", 0) != 0 ||
        !std::all_of(r.hash.begin() + 8, r.hash.end(), [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); })) {
        fail(sw, "D-147: a hash is \"fnv1a64:\" and 16 lower-case hex digits, not '" + r.hash + "'");
    }
    if (j.contains("army_faction")) r.army_faction = text(j, "army_faction", where);
    if (j.contains("values")) {
        const Json& v = j.at("values");
        if (!v.is_object() || v.empty()) fail(where, "D-148: \"values\" is a non-empty object of numbers");
        for (auto it = v.begin(); it != v.end(); ++it) r.values.emplace_back(it.key(), integer(it.value(), it.key(), where));
    }
    if (is_stratagem) {
        // M149 (D-151): its CP (15.01), WHEN (a trigger) and TARGET.
        RecordStratagem st;
        if (!j.contains("cp")) fail(where, "D-151: a stratagem has its CP cost");
        st.cp = integer(j.at("cp"), "cp", where);
        if (st.cp < 0) fail(where, "D-151: a CP cost is 0 or more");
        if (!j.contains("when") || !j.at("when").is_object() || !j.at("when").contains("on")) {
            fail(where, "D-151: a stratagem's WHEN is a trigger ({\"on\": ...})");
        }
        st.when = on_of(j.at("when"), where + " when", true);
        // M162 (D-168): or the two selections, "Your Shooting phase or the Fight phase ... has just been selected to shoot
        // or fight" (a unit's selection either way).
        const bool selections = st.when.on == std::vector<RecordTrigger>{RecordTrigger::SelectedToShoot,
                                                                          RecordTrigger::SelectedToFight};
        // M174b (D-189, MV3): or "is selected to move or declares a charge" (Unstoppable Advance: a unit's moment either
        // way).
        const bool advancing = st.when.on == std::vector<RecordTrigger>{RecordTrigger::SelectedToMove,
                                                                         RecordTrigger::DeclaresCharge};
        // M181 (D-198, F1): or "selected to make a pile-in or consolidation move" (DEVOUT PUSH: either Fight move).
        const bool fight_moves = st.when.on == std::vector<RecordTrigger>{RecordTrigger::PileInStep,
                                                                           RecordTrigger::ConsolidateStep};
        if ((st.when.on.size() != 1 && !selections && !advancing && !fight_moves) ||
            st.when.on.front() == RecordTrigger::StratagemTargets ||
            st.when.on.front() == RecordTrigger::RuleUsed || st.when.on.front() == RecordTrigger::AttackAllocated ||
            st.when.wounded || st.when.round != 0) {
            fail(where, "D-151 (own decision): a stratagem's WHEN is one moment of a phase, a unit's selection, its "
                        "targets' selection or a unit destroyed");
        }
        if (!j.contains("target")) fail(where, "D-151: a stratagem has its TARGET");
        st.target = target_of(j.at("target"), where + " target");
        if (j.contains("once_per_battle")) {  // M168b (D-175)
            if (j.at("once_per_battle") != true) fail(where, "D-175: \"once_per_battle\" is true or omitted");
            st.once_per_battle = true;
        }
        const RecordTrigger on = st.when.on.front();
        // M159 (D-165): and the unit of each trigger about a unit (the destroyer, the destroyed unit, the unit set up,
        // moving, charging, tested or targeted).
        const bool unit_moment = on == RecordTrigger::SelectedToShoot || on == RecordTrigger::SelectedToFight ||
                                 on == RecordTrigger::TargetsSelected || on == RecordTrigger::HasShot ||
                                 (on >= RecordTrigger::HasFought && on != RecordTrigger::ReinforcementsStep &&
                                  on != RecordTrigger::PileInStep && on != RecordTrigger::OpponentGainsCp) ||
                                 on == RecordTrigger::EndsMove;  // M162 (D-168): the unit that ended its move
        // M168 (D-174): and the unit just destroyed (Broodguard Impulse, Unending Waves: "even though it was just
        // destroyed").
        const bool just_destroyed =
            (on == RecordTrigger::Destroyed || on == RecordTrigger::DeadlyDemise) && st.target.just_destroyed;
        if (st.target.trigger_unit && !unit_moment && !just_destroyed) {
            fail(where, "D-151: the trigger's unit is a unit's moment's");
        }
        // M207 (D-237): any unit embarked within a TRANSPORT at a moment about no unit (VOX-RELAY's Command phase).
        if (st.target.embarked && !st.target.trigger_unit && (unit_moment || on == RecordTrigger::Destroyed)) {
            fail(where, "D-189: an embarked TARGET of a unit's moment is the trigger's unit (\"the_trigger_unit\"), or "
                        "\"embarked\": \"targeted\"");
        }
        if (st.target.just_destroyed && on != RecordTrigger::Destroyed && on != RecordTrigger::DeadlyDemise) {
            fail(where, "D-174: \"just_destroyed\" is a destroyed or deadly_demise moment's");
        }

        // M176 (D-192, F1): or a has_shot moment's ("an enemy unit that targeted a friendly X unit has shot").
        if (st.target.targeted && on != RecordTrigger::TargetsSelected && on != RecordTrigger::HasShot) {
            fail(where, "D-151: a target of the attacking unit's attacks is a targets_selected moment's (D-192: or a "
                        "has_shot one's)");
        }
        if (st.target.fell_back_from &&
            (on != RecordTrigger::EndsMove || st.when.moves != std::vector<MoveType>{MoveType::FallBack})) {
            fail(where, "D-192: a unit the falling-back unit was engaged with is an ends_move moment's of \"moves\": "
                        "[\"fall_back\"]");
        }
        if (st.target.wounded && on != RecordTrigger::HasShot) {
            fail(where, "D-174: a unit that lost wounds as a result of the attacking unit's attacks is a has_shot moment's");
        }
        if (st.target.hit && on != RecordTrigger::HasShot) {
            fail(where, "D-168: a unit hit by the attacking unit's attacks is a has_shot moment's");
        }
        if (st.target.lost_models && on != RecordTrigger::HasShot) {
            fail(where, "D-191: a unit that lost models to the attacking unit's attacks is a has_shot moment's");
        }
        if (st.target.was_eligible_to_fight && st.when.phase != RecordPhase::Fight) {
            fail(where, "D-168: a unit that was eligible to fight this phase is a Fight phase moment's");
        }
        // M150 (D-152): "within N\" of that enemy unit" is an ends_move moment's; the unit about to consolidate is a
        // consolidate_step's (and that moment's TARGET).
        // M159 (D-165): and of a set_up, selected_to_move, test_taken, declares_charge or ends_charge_move moment (own
        // decision: not a destroyed one's, whose unit has left the battlefield: a stratagem's target is measured to units
        // on it, so its last model's place waits for a stratagem that needs it).
        // M168 (D-174): and of a destroyed moment, measured to the destroyed unit's last model as it was before it was
        // removed (Reclaim Biomass: "within 6\" of that destroyed unit").
        if (st.target.near_trigger_unit != 0 && on != RecordTrigger::EndsMove && !either_trigger(on) &&
            on != RecordTrigger::Destroyed && on != RecordTrigger::DeadlyDemise) {
            fail(where, "D-152: \"near_trigger_unit\" is an ends_move moment's (M159: or a set_up, selected_to_move, "
                        "test_taken, declares_charge or ends_charge_move moment's; M168: or a destroyed one's)");
        }
        if (st.target.about_to_consolidate != has_trigger(st.when, RecordTrigger::ConsolidateStep)) {
            fail(where, "D-152: a consolidate_step stratagem targets the unit about to consolidate "
                        "(\"about_to_consolidate\"), and only it does");
        }
        if (st.target.about_to_pile_in != has_trigger(st.when, RecordTrigger::PileInStep)) {  // M181 (D-198, F1)
            fail(where, "D-198: a pile_in_step stratagem targets the unit about to pile in (\"about_to_pile_in\"), and "
                        "only it does");
        }
        if (on == RecordTrigger::OpponentGainsCp) fail(where, "D-198 (own decision): opponent_gains_cp is a rule's trigger");
        if (on == RecordTrigger::Deployed) fail(where, "D-152 (own decision): a deployed moment is a rule's, not a stratagem's");
        r.stratagem = std::move(st);
    }
    if (j.contains("muster")) {
        const Json& m = j.at("muster");
        const std::string at = where + " muster";
        if (r.key.kind == RuleKind::DatasheetAbility) {
            // M173 (D-180, AS4): a datasheet ability's selection in the Declare Battle Formations step ("you can select
            // one friendly ... unit. That unit has Scouts 6\"").
            only_keys(m, {"select", "name", "bodyguard", "at_most", "split", "support_with", "no_enhancements", "join",
                          "leaders"},
                      at);
            if (!m.contains("select") && !m.contains("bodyguard") && !m.contains("at_most") && !m.contains("split") &&
                !m.contains("support_with") && !m.contains("no_enhancements") && !m.contains("join") &&
                !m.contains("leaders")) {
                fail(at, "D-180: a datasheet ability's \"muster\" is a selection (\"select\"; D-189: or \"bodyguard\"; "
                         "D-196: or \"at_most\"; D-199: or \"split\" or \"support_with\"; D-211: or "
                         "\"no_enhancements\"; D-240: or \"join\" or \"leaders\")");
            }
        } else if (r.key.kind == RuleKind::ArmyRule) {
            // M181b (D-199, LS1): a core army rule a datasheet lists (Let Loose the Wolves) splits its unit.
            // Its other muster parts are a detachment rule's (D-168), named so before the keys are read.
            // M210 (D-240, LA2): or widens its Leader units (Unit Composition's two).
            const char* part = m.contains("leaders") ? "leaders" : "split";
            if (!m.contains(part) || std::any_of(m.items().begin(), m.items().end(), [part](const auto& kv) {
                    return kv.key() != "name" && kv.key() != part;
                })) {
                fail(at, "D-168: \"muster\" is a detachment rule's (the Muster Armies step; D-180: or a datasheet "
                         "ability's selection; D-199: an army rule's \"muster\" is a \"split\" alone, with its "
                         "\"name\"; D-240: or its \"leaders\" alone)");
            }
        } else if (r.key.kind != RuleKind::DetachmentRule) {
            fail(at, "D-168: \"muster\" is a detachment rule's (the Muster Armies step; D-180: or a datasheet ability's "
                     "selection; D-199: or an army rule's split)");
        }
        if (r.key.kind == RuleKind::DetachmentRule &&
            (m.contains("split") || m.contains("support_with") || m.contains("no_enhancements") || m.contains("join") ||
             m.contains("leaders"))) {
            fail(at, "D-199: \"split\" and \"support_with\" are a datasheet's (its ability or the army rule it lists; "
                     "D-211: \"no_enhancements\" too; D-240: \"join\" and \"leaders\" too)");
        }
        only_keys(m, {"marks", "keywords", "warlord", "select", "name", "cannot_include", "allies", "bodyguard", "at_most",
                      "split", "support_with", "no_enhancements", "join", "leaders"},
                  at);
        if (!m.contains("marks") && !m.contains("keywords") && !m.contains("warlord") && !m.contains("select") &&
            !m.contains("cannot_include") && !m.contains("allies") && !m.contains("bodyguard") && !m.contains("at_most") &&
            !m.contains("split") && !m.contains("support_with") && !m.contains("no_enhancements") && !m.contains("join") &&
            !m.contains("leaders")) {
            fail(at, "D-168: \"muster\" names its part (\"marks\", \"keywords\", \"warlord\" or \"select\"; D-180: "
                     "\"cannot_include\" or \"allies\")");
        }
        if (m.contains("marks")) r.marks = marks_of(m, at);  // M162 (D-168)
        if (m.contains("keywords") || m.contains("warlord") || m.contains("select") || m.contains("name") ||
            m.contains("cannot_include") || m.contains("allies") || m.contains("bodyguard") || m.contains("at_most") ||
            m.contains("split") || m.contains("support_with") || m.contains("no_enhancements") || m.contains("join") ||
            m.contains("leaders")) {
            r.muster = muster_parts_of(m, at);  // M168 (D-174)
        }
    }
    r.reads_used = reads_used(j);
    r.reads_destroyed_unit = reads_destroyed_unit(j);  // M164 (D-170)
    r.reads_normal_move = reads_event(j, "normal_move");  // M174 (D-187)
    r.reads_remained_stationary = reads_event(j, "remained_stationary");
    r.reads_destroyed_model = reads_event(j, "destroyed_model");
    r.keeps_hidden = has_key(j, "keep_hidden");
    r.reads_controlled = has_key(j, "controlled");
    r.reads_hidden = has_key(j, "hidden");
    // M203 (D-233): CN4's and AT4's state, recorded only for a record that reads it.
    r.reads_was_charged = reads_event(j, "was_charged");
    // M207 (D-237): and its place; M209 (D-239, F6): and an attack's "own": "transport".
    r.reads_disembarked_from =
        has_key(j, "disembarked_from") || has_key(j, "transport") || has_key_value(j, "own", "transport");
    r.reads_set_up_phase = reads_phase_event(j, "set_up");                                 // M207 (D-237)
    r.reads_stratagems = has_key(j, "stratagems_this_phase") || has_key(j, "not_stratagems_this_phase");
    r.reads_against_closest = has_key_value(j, "against", "closest");
    r.has_screen = has_key(j, "screen");
    r.doctrines = reads_doctrines(j);  // M173 (D-180)
    r.orders = reads_orders(j);        // M202 (D-232)
    // M167 (D-173): a rule not in play: it acts only in an army of another faction (D-163 section 4), so its record has
    // no effects, only the army faction it needs. M171 (D-178): or Crucible content ("crucible": true), out in every
    // army.
    if (j.contains("not_in_play")) {
        const Json& n = j.at("not_in_play");
        only_keys(n, {"army_faction", "crucible"}, where + " not_in_play");
        if (n.contains("army_faction") && n.contains("crucible")) {
            fail(where, "D-178: \"not_in_play\" is an army faction's or the Crucible's, not both");
        }
        if (n.contains("crucible")) {
            if (n.at("crucible") != true) fail(where, "D-178: \"crucible\" is true or omitted");
            r.crucible = true;
        } else {
            if (!n.contains("army_faction")) {
                fail(where, "D-173: \"not_in_play\" names the army faction it needs (D-178: or \"crucible\": true)");
            }
            r.not_in_play = text(n, "army_faction", where + " not_in_play");
            if (r.not_in_play.empty()) fail(where, "D-173: \"not_in_play\" names the army faction it needs");
        }
        if (j.contains("effects") || j.contains("army_faction") || j.contains("values") || j.contains("muster") ||
            j.contains("any_army_faction")) {
            fail(where, "D-173: a rule not in play has no effects (\"not_in_play\" alone)");
        }
        // M180 (D-197): or a wargear entry's (Canis Rex's copy of Code Chivalric).
        if (r.key.kind != RuleKind::ArmyRule && r.key.kind != RuleKind::DatasheetAbility &&
            r.key.kind != RuleKind::WargearAbility) {
            fail(where, "D-173: a rule not in play is a datasheet's (an army rule or a datasheet ability; M180, D-197: "
                        "or a wargear ability)");
        }
        return r;
    }
    // M167 (D-173): a datasheet's own ability that BSData links as a shared rule (Wahapedia's "Datasheet" type): 22.02
    // doesn't hold it to the army faction.
    if (j.contains("any_army_faction")) {
        if (j.at("any_army_faction") != true) fail(where, "D-173: \"any_army_faction\" is true or omitted");
        if (r.key.kind != RuleKind::ArmyRule || j.contains("army_faction")) {
            fail(where, "D-173: \"any_army_faction\" is a shared rule's (source kind army_rule, no \"army_faction\")");
        }
        r.any_army_faction = true;
    }
    // M168 (D-174): a detachment rule that is list building alone (Masters of Misdirection) has no effects.
    const bool muster_only = !j.contains("effects") && (r.marks || r.muster);
    if (!muster_only && (!j.contains("effects") || !j.at("effects").is_array() || j.at("effects").empty())) {
        fail(where, "D-148: \"effects\" is a non-empty list");
    }
    for (std::size_t i = 0; !muster_only && i < j.at("effects").size(); ++i) {
        r.effects.push_back(effect_of(j.at("effects")[i], r, where + " effect " + std::to_string(i + 1)));
    }
    // M203 (D-233, AT3; Codex on PR 204): a select step of the units hit by weapons of some abilities.
    r.reads_hit_abilities = std::any_of(r.effects.begin(), r.effects.end(), [](const RecordEffect& e) {
        return std::any_of(e.steps.begin(), e.steps.end(), [](const RecordStep& st) {
            const auto* x = std::get_if<RecordSelect>(&st);
            return x != nullptr && !x->abilities.empty();
        });
    });
    // M203 (D-233, GR1): a rule granted is written when the game is built, so the effect holds always for its units (a
    // static "while").
    for (const RecordEffect& e : r.effects) {
        for (const RecordBlock& b : e.blocks) {
            const auto* g = std::get_if<RecordGrant>(&b);
            if (g == nullptr || g->rule.empty()) continue;
            if (r.key.kind == RuleKind::Stratagem || e.trigger || e.when != RecordWhen::Always ||
                e.while_on_battlefield || (e.while_unit && !static_filter(*e.while_unit)) || e.models ||
                !e.doctrine.empty() || !e.order.empty()) {  // D-180's and D-232's definitions hold only while active
                fail(where, "D-233: a rule is granted by a passive effect of its units (\"while\" of keywords alone; not "
                            "a Combat Doctrine's or an Order's definition)");
            }
        }
    }
    // M178 (D-195, F4): a shared limit names an earlier effect with the same limit and the same unit or army count.
    for (std::size_t i = 0; i < r.effects.size(); ++i) {
        const RecordEffect& e = r.effects[i];
        if (!e.limit_as) continue;
        const std::size_t shared = *e.limit_as;
        // Not a chain (its use is counted as the named effect's own, never as a third's) and not a cost change
        // (15.01.01's uses are counted by their own effect: cost_rule_spent, apply_details).
        if (shared >= i || r.effects[shared].limit != e.limit || !r.effects[shared].trigger ||
            r.effects[shared].limit_army != e.limit_army || r.effects[shared].limit_as || e.stratagem_cost ||
            r.effects[shared].stratagem_cost) {
            fail(where + " effect " + std::to_string(i + 1),
                 "D-195: \"limit_as\" names an earlier triggered effect with the same \"limit\" (not a cost change, "
                 "and not one that has a \"limit_as\" itself)");
        }
    }
    // M178 (D-195, F8): "limit_for": "unit" is a cost change's of its own unit's uses.
    for (std::size_t i = 0; i < r.effects.size(); ++i) {
        const RecordEffect& e = r.effects[i];
        if (e.limit_unit && (!e.stratagem_cost || e.cost_opponent || e.cost_multiply != 0 || e.cost_any_target ||
                             e.trigger->units || e.who != RecordWho::Unit)) {
            fail(where + " effect " + std::to_string(i + 1),
                 "D-195: \"limit_for\": \"unit\" goes with a cost change of its own unit's uses (\"who\": \"unit\", "
                 "no \"units\")");
        }
    }
    // M175 (D-191, F5): "fight_next" is a Fight phase stratagem's, for its one target.
    const bool fights_next = std::any_of(r.effects.begin(), r.effects.end(), [](const RecordEffect& e) {
        return std::any_of(e.steps.begin(), e.steps.end(),
                           [](const RecordStep& x) { return std::holds_alternative<RecordFightNext>(x); });
    });
    if (fights_next && (!r.stratagem || r.stratagem->when.phase != RecordPhase::Fight || r.stratagem->target.up_to > 1)) {
        fail(where, "D-191 (own decision): \"fight_next\" is a Fight phase stratagem's, for its one target");
    }
    // M209 (D-239): a destroying weapon's Deadly Demise and a TRANSPORT's "one_officer" range are read of the whole unit,
    // not model by model.
    for (const RecordEffect& e : r.effects) {
        if (e.who == RecordWho::Unit) continue;
        for (const RecordBlock& b : e.blocks) {
            const auto* d = std::get_if<RecordDeadlyDemise>(&b);
            if (d != nullptr && !d->weapons.empty()) fail(where, "D-239: a Deadly Demise \"on\" of \"weapons\" is for \"who\": \"unit\"");
            const auto* o = std::get_if<RecordOrders>(&b);
            if (o != nullptr && o->one_officer) fail(where, "D-239: \"one_officer\" is for \"who\": \"unit\"");
        }
    }
    // M168 (D-174): the automatic Deadly Demise is a deadly_demise moment's stratagem's, and that moment's effect.
    const bool automatic = std::any_of(r.effects.begin(), r.effects.end(), [](const RecordEffect& e) {
        return std::any_of(e.blocks.begin(), e.blocks.end(), [](const RecordBlock& b) {
            const auto* d = std::get_if<RecordDeadlyDemise>(&b);
            return d != nullptr && d->automatic;
        });
    });
    // M204 (D-234, DD1): a Deadly Demise's "on" is a passive block's, or a deadly_demise or destroyed moment's
    // stratagem's.
    const bool demise_on = std::any_of(r.effects.begin(), r.effects.end(), [](const RecordEffect& e) {
        return std::any_of(e.blocks.begin(), e.blocks.end(), [](const RecordBlock& b) {
            const auto* d = std::get_if<RecordDeadlyDemise>(&b);
            return d != nullptr && !d->automatic;
        });
    });
    if (demise_on && r.stratagem && r.stratagem->when.on.front() != RecordTrigger::DeadlyDemise &&
        r.stratagem->when.on.front() != RecordTrigger::Destroyed) {
        fail(where, "D-234: a stratagem's Deadly Demise \"on\" is a deadly_demise or destroyed moment's");
    }
    r.demise_on_destroyed = demise_on && r.stratagem && r.stratagem->when.on.front() == RecordTrigger::Destroyed;
    // M168 (D-174): a "retaliate" block and a "retaliation" effect go together, in a stratagem; that effect is steps
    // only, and only it pools "counted" dice.
    const bool retaliates = std::any_of(r.effects.begin(), r.effects.end(), [](const RecordEffect& e) {
        return std::any_of(e.blocks.begin(), e.blocks.end(),
                           [](const RecordBlock& b) { return std::holds_alternative<RecordRetaliate>(b); });
    });
    // M210 (D-240, LA3)
    r.counts_enemy_wounds = std::any_of(r.effects.begin(), r.effects.end(), [](const RecordEffect& e) {
        return std::any_of(e.blocks.begin(), e.blocks.end(), [](const RecordBlock& b) {
            const auto* x = std::get_if<RecordRetaliate>(&b);
            return x != nullptr && x->per == RetaliatePer::EnemyWoundLost;
        });
    });
    // M168b (D-175): a mortal_thralls block counts too (its count is the Damage of the wound rolls it replaces, named
    // "mortal_thralls"), and mortal wounds of "counted" dice are its retaliation's.
    const bool thralls = std::any_of(r.effects.begin(), r.effects.end(), [](const RecordEffect& e) {
        return std::any_of(e.blocks.begin(), e.blocks.end(), [](const RecordBlock& b) {
            const auto* h = std::get_if<RecordHandWritten>(&b);
            return h != nullptr && h->name == kMortalThralls;
        });
    });
    const auto counted = [](const RecordEffect& e) {
        return std::any_of(e.steps.begin(), e.steps.end(), [](const RecordStep& st) {
            const auto* p = std::get_if<RecordPool>(&st);
            const auto* h = std::get_if<RecordHeal>(&st);
            const auto* m = std::get_if<RecordMortalWounds>(&st);
            const auto* d = std::get_if<RecordDestroyModel>(&st);  // M210 (D-240, LA3)
            return (p != nullptr && p->per == RecordPoolPer::Counted) || (h != nullptr && h->counted_on != 0) ||
                   (m != nullptr && m->counted) || (d != nullptr && d->counted);
        });
    };
    std::vector<std::string> names;
    if (thralls) names.emplace_back(kMortalThralls);
    for (const RecordEffect& e : r.effects) {
        for (const RecordBlock& b : e.blocks) {
            if (const auto* x = std::get_if<RecordRetaliate>(&b); x != nullptr && !x->as.empty()) names.push_back(x->as);
        }
    }
    for (const RecordEffect& e : r.effects) {
        for (const std::string& n : {e.retaliation_count, e.retaliation_unless}) {
            if (!n.empty() && std::find(names.begin(), names.end(), n) == names.end()) {
                fail(where, "D-174: a retaliation names a count of its record's (a \"retaliate\" block's \"as\")");
            }
        }
        const bool named = !e.retaliation_count.empty();
        // M168b (D-175): Mortal Thralls' named count is its counted dice (the Damage redirected).
        const bool counts = e.retaliation && (!named || e.retaliation_count == kMortalThralls);
        if (counts != counted(e) ||
            (e.retaliation && (!e.blocks.empty() || !(retaliates || thralls) || !r.stratagem))) {
            fail(where, "D-174: a \"retaliation\" effect (a stratagem's, with a \"retaliate\" block) is steps that pool "
                        "(or heal with) \"counted\" dice, and only it does");
        }
    }
    if ((retaliates || thralls) !=
        std::any_of(r.effects.begin(), r.effects.end(), [](const RecordEffect& e) { return e.retaliation; })) {
        fail(where, "D-174: a \"retaliate\" block (M168b: or a mortal_thralls one) goes with a \"retaliation\" effect");
    }
    const bool at_deadly_demise = r.stratagem && r.stratagem->when.on.front() == RecordTrigger::DeadlyDemise;
    if (automatic != at_deadly_demise && !(at_deadly_demise && demise_on)) {
        fail(where, "D-174: \"deadly_demise\" (automatic) is a deadly_demise moment's stratagem's effect, and that "
                    "moment's");
    }
    return r;
}

bool record_is_for(const RuleRecord& record, const RuleKey& key) {
    if (record.key.kind != key.kind) return false;
    switch (key.kind) {
        case RuleKind::ArmyRule: return record.key.name == key.name;
        // M158 (D-164, F1): or one of its other datasheets.
        case RuleKind::DatasheetAbility:
            return (record.key.id == key.id || std::find(record.also_ids.begin(), record.also_ids.end(), key.id) !=
                                                   record.also_ids.end()) &&
                   record.key.name == key.name;
        case RuleKind::WargearAbility:
            return (record.key.id == key.id || std::find(record.also_ids.begin(), record.also_ids.end(), key.id) !=
                                                   record.also_ids.end()) &&
                   record.key.name == key.name && record.key.entry == key.entry;
        case RuleKind::DetachmentRule:
        case RuleKind::Enhancement:
        case RuleKind::Stratagem: return record.key.id == key.id;
        case RuleKind::CoreAbility: return false;
    }
    return false;
}

bool has_hand_written(const RuleRecord& record, std::string* name) {
    for (const RecordEffect& e : record.effects) {
        for (const RecordBlock& b : e.blocks) {
            if (const auto* h = std::get_if<RecordHandWritten>(&b)) {
                if (name != nullptr) *name = h->name;
                return true;
            }
        }
    }
    return false;
}

void to_json(Json& j, const RuleRecord& v) { j = v.json; }

void from_json(const Json& j, RuleRecord& v) { v = parse_rule_record(j, "army rules record"); }

WH40K_DEFINE_VARIANT_COMPILED_ONCE(RecordBlock, RecordBlockVariant)

WH40K_DEFINE_VARIANT_COMPILED_ONCE(RecordStep, RecordStepVariant)

}  // namespace wh40k::core
