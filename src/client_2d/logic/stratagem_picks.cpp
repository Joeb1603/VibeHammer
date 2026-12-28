#include "stratagem_picks.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "terrain_view.hpp"
#include "action_text.hpp"
#include "core/model/keywords.hpp"
#include "core/rules/record_effects.hpp"
#include "core/rules/record_stratagems.hpp"
#include "core/rules/stratagem_effects.hpp"
#include "core/state/queries.hpp"
#include "core/rules/characteristics.hpp"
#include "unit_style.hpp"

namespace wh40k::client {

namespace {

// M162 (D-168): "a" or "an" before a unit's or a roll's words ("an enemy unit", "a HERETIC ASTARTES unit", "an
// Advance roll").
std::string a_unit(const std::string& units) {
    if (units.rfind("this ", 0) == 0) return units;  // M164 (D-170): "this unit ends a Normal move"
    if (units.rfind("your ", 0) == 0 || units.rfind("the ", 0) == 0) return units;  // M183 (D-209): "your slowed unit"
    const char c = units.empty() ? 'u' : static_cast<char>(std::tolower(static_cast<unsigned char>(units.front())));
    const bool vowel = c == 'a' || c == 'e' || c == 'i' || c == 'o';  // "a unit": a 'u' sounds as a 'y'
    return (vowel ? "an " : "a ") + units;
}

const core::StratagemEffect* pending_selection(const core::GameState& state) {
    if (!state.pending || !std::holds_alternative<core::decision::SelectModelAndEnemy>(state.pending->kind)) {
        return nullptr;
    }
    return state.flow.effect ? &*state.flow.effect : nullptr;
}

// ---- M149 (D-151): a faction stratagem's card, from its record's structure (D-135) ----

using Json = nlohmann::json;

std::string upper(std::string s) {
    for (char& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return s;
}

std::string capitalised(std::string s) {
    if (!s.empty()) s[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(s[0])));
    return s;
}

std::string joined(const Json& list, const std::string& sep) {
    std::string out;
    for (const Json& x : list) out += (out.empty() ? "" : sep) + x.get<std::string>();
    return out;
}

// M182a (D-201): Combat Doctrines by their cards' names: ["assault", "tactical"] -> "Assault and Tactical", the last
// joined by `last` ("and", "or").
std::string doctrine_names(const Json& list, const std::string& last) {
    std::vector<std::string> names;
    for (const Json& x : list) {
        std::string n = x.get<std::string>();
        if (!n.empty()) n[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(n[0])));
        names.push_back(std::move(n));
    }
    std::string out;
    for (std::size_t i = 0; i < names.size(); ++i) {
        out += (i == 0 ? "" : i + 1 == names.size() ? " " + last + " " : ", ") + names[i];
    }
    return out;
}
std::string doctrine_name(const std::string& name) { return doctrine_names(Json::array({name}), "and") + " Doctrine"; }

std::string text_of(const Json& v) { return v.is_string() ? v.get<std::string>() : v.dump(); }

// M169 (D-176): a selection's or a rule's handle in the records ("hated_foe", a test rule's "d165_echo") in words:
// its underscores as spaces ("your hated foe unit").
std::string name_words(std::string name) {
    std::replace(name.begin(), name.end(), '_', ' ');
    return name;
}

// M169 (D-176): an aura's range, a number or the name of one of the record's "values" (Synapse's "range_in").
std::string range_words(const Json& range, const Json& values) {
    if (range.is_string() && values.is_object() && values.contains(range.get<std::string>())) {
        return text_of(values.at(range.get<std::string>()));
    }
    return text_of(range);
}

std::string unit_words(const Json& f, const std::string& noun = "unit");

// M211b (D-244): "1 mortal wound", "D3 mortal wounds".
std::string mortal_wounds_words(const Json& n) {
    const std::string t = text_of(n);
    return t + (t == "1" ? " mortal wound" : " mortal wounds");
}

// M211b (D-244): each "within N\"" of `words` that doesn't say of what, with `of`.
std::string measured_words(std::string words, const std::string& of) {
    for (std::size_t i = 0; (i = words.find("within ", i)) != std::string::npos;) {
        std::size_t end = i + 7;
        while (end < words.size() && std::isdigit(static_cast<unsigned char>(words[end])) != 0) ++end;
        i = end;
        if (end == words.size() || words[end] != '"' || words[end - 1] == ' ') continue;
        if (words.compare(end + 1, 4, " of ") != 0) words.insert(end + 1, of);
    }
    return words;
}

// M211b (D-244): a filter's state words for several units or models ("that are Battle-shocked and have 2 or more models
// remaining"): each part's leading verb, after "that", "and", "or" or a bracket.
std::string plural_words(std::string w) {
    static const std::vector<std::pair<std::string, std::string>> verbs = {
        {"is ", "are "}, {"has ", "have "}, {"was ", "were "}, {"contains ", "contain "}};
    for (const char* before : {" that ", " and ", " or ", "(", ": "}) {
        for (const auto& [one, many] : verbs) {
            const std::string from = before + one;
            const std::string to = before + many;
            for (std::size_t i = 0; (i = w.find(from, i)) != std::string::npos; i += to.size()) w.replace(i, from.size(), to);
        }
    }
    return w;
}

// M211b (D-244): a filter of alternatives that are only keywords or model types ("OFFICER or Cadian Commander or Ibram
// Gaunt"), for a model noun: nullopt for any other. (As a unit's state it read "models that is an OFFICER unit".)
std::optional<std::string> kinds_words(const Json& f) {
    if (!f.contains("any_of")) return std::nullopt;
    std::string kinds;
    for (const Json& a : f.at("any_of")) {
        if (!a.is_object() || a.size() != 1 || !(a.contains("keywords") || a.contains("types"))) return std::nullopt;
        kinds += (kinds.empty() ? "" : " or ") + (a.contains("keywords") ? joined(a.at("keywords"), " ") : joined(a.at("types"), " or "));
    }
    return kinds;
}

// M162 (D-168): a filter's state parts (D-164's; "used", D-168's), each " that ..." or " (...)".
std::string stratagem_words(const std::string& json_name);

std::string state_words(const Json& f) {
    std::vector<std::string> parts;
    if (f.contains("battle_shocked")) parts.push_back(f.at("battle_shocked").get<bool>() ? "is Battle-shocked" : "is not Battle-shocked");
    if (f.contains("strength")) {
        const std::string x = f.at("strength").get<std::string>();
        parts.push_back(x == "below_half"           ? "is below Half-strength"
                        : x == "at_or_below_half"   ? "is at or below Half-strength"
                        : x == "below_starting"     ? "is below its Starting Strength"
                        // M168b (D-175): Pall of Despair's.
                        : x == "below_starting_or_wounded" ? "is below its Starting Strength (at a Starting Strength of 1: "
                                                             "has lost one or more wounds)"
                                                    : "is at its Starting Strength");
    }
    for (const char* key : {"this_turn", "this_phase"}) {
        if (!f.contains(key)) continue;
        for (const Json& e : f.at(key)) {
            const std::string x = e.get<std::string>();
            const std::string what = x == "arrived"       ? "arrived on the battlefield"
                                     : x == "disembarked" ? "disembarked"
                                     : x == "charged"     ? "made a Charge move"
                                     : x == "fell_back"   ? "Fell Back"
                                     : x == "advanced"    ? "Advanced"
                                     : x == "deep_struck" || x == "deep_strike" ? "was set up using Deep Strike"
                                     : x == "targeted"    ? "was targeted"
                                     : x == "destroyed_unit" ? "destroyed an enemy unit"  // M164 (D-170)
                                     // M174 (D-187): 24.16's set-up and 3" move, a Normal move, Remained Stationary, a
                                     // model destroyed.
                                     : x == "set_up"              ? "was set up on the battlefield"
                                     : x == "moved_over_3in"      ? "had a model move more than 3\""
                                     : x == "normal_move"         ? "made a Normal move"
                                     : x == "remained_stationary" ? "Remained Stationary"
                                     : x == "destroyed_model"     ? "destroyed an enemy model"
                                     : x == "eligible_to_fight"   ? "was eligible to fight"  // M177 (D-193)
                                     : x == "was_charged"         ? "was charged"            // M203 (D-233, CN4)
                                                          : x;
            parts.push_back(what + (std::string(key) == "this_turn" ? " this turn" : " this phase"));
        }
    }
    if (f.contains("objective") && f.at("objective").is_object()) {  // M168 (D-174): the objective a choice selected
        parts.push_back("is within range of the objective marker selected for " +
                        name_words(f.at("objective").value("chosen", std::string("its rule"))));
    } else if (f.contains("objective")) {
        const std::string x = f.at("objective").get<std::string>();
        // M183 (D-209): "not_controlled" and "none" read as they hold (D-164), never as "within range".
        parts.push_back(x == "controlled"       ? "is within range of an objective marker you control"
                        : x == "not_controlled" ? "is within range of an objective marker you do not control"
                        : x == "none"           ? "is not within range of any objective marker"
                                                : "is within range of an objective marker");
    }
    if (f.contains("opponent_zone")) {
        const Json& z = f.at("opponent_zone");
        parts.push_back(z.contains("wholly_within_in")
                            ? "is wholly within " + text_of(z.at("wholly_within_in")) + "\" of your opponent's deployment zone"
                            : "is within your opponent's deployment zone");
    }
    if (f.contains("engaged")) parts.push_back(f.at("engaged").get<bool>() ? "is within Engagement Range of one or more enemy units"
                                                                         : "is not within Engagement Range of any enemy unit");
    if (f.contains("used")) {
        const Json& u = f.at("used");
        std::string s = "has used " + u.at("rule").get<std::string>() + " this phase";
        if (u.contains("passed")) s += u.at("passed").get<bool>() ? " and passed its test" : " and failed its test";
        parts.push_back(s);
    }
    // M163 (D-169): the parts of D-164 its records read, and its own.
    if (f.contains("edge") && f.at("edge").contains("wholly_within_in")) {  // M203 (D-233, CN4)
        parts.push_back("is wholly within " + text_of(f.at("edge").at("wholly_within_in")) + "\" of a battlefield edge");
    } else if (f.contains("edge")) {
        parts.push_back("is within " + text_of(f.at("edge").at("within_in")) + "\" of a battlefield edge");
    }
    if (f.contains("near")) {
        const Json& n = f.at("near");
        const std::string units = unit_words(n.at("units"), "units");
        const std::string where = n.contains("engaged")            ? "within Engagement Range of"
                                  : n.contains("wholly_within_in") ? "wholly within " + text_of(n.at("wholly_within_in")) + "\" of"  // M203
                                                                   : "within " + text_of(n.at("within_in")) + "\" of";
        std::string near = n.value("none", false) ? "is not " + where + " any " + units : "is " + where + " one or more " + units;
        if (n.value("toughness_at_least_own", false)) near += " with a Toughness at least its own";  // M174 (D-187)
        parts.push_back(near);
    }
    if (f.contains("in_aura") && f.at("in_aura").is_object()) {  // M168 (D-174): another rule's aura, not from some models
        const Json& a = f.at("in_aura");
        std::string w = "is within " + a.value("rule", std::string("an aura")) + " range";
        if (a.contains("not_from")) w += " of a model that is not a " + joined(a.at("not_from"), " or ") + " model";
        parts.push_back(w);
    } else if (f.contains("in_aura")) {
        parts.push_back("is within " + f.at("in_aura").get<std::string>() + " range");
    }
    if (f.value("destroyer", false)) parts.push_back("destroyed that unit");  // M168 (D-174)
    if (f.contains("models") && f.at("models").contains("every_other")) {
        const Json& m = f.at("models");
        std::string w = "has every other model " + a_unit(unit_words(m.at("every_other"), "model"));
        if (m.contains("except")) w += " (other than " + joined(m.at("except"), " or ") + ")";
        parts.push_back(w);
    }
    if (f.contains("visible_to")) parts.push_back("is visible to " + a_unit(unit_words(f.at("visible_to"), "model")));
    // M164 (D-170): a unit led by a leader or support unit (19.01), a choice in force, the models it contains.
    if (f.value("led", false)) parts.push_back("is being led by a CHARACTER model (19.01)");
    if (f.contains("chosen")) {
        const Json& c = f.at("chosen");
        parts.push_back(c.contains("name") ? "has selected " + c.at("name").get<std::string>()
                                           : "has selected option " + text_of(c.at("option")) + " of its " +
                                                 name_words(c.at("as").get<std::string>()) + " choice");
    }
    if (f.contains("models") && f.at("models").contains("contains")) {
        // M209 (D-239, F5): N models of each type.
        const int n = f.at("models").value("count", 1);
        const std::string types = joined(f.at("models").at("contains"), " or ");
        parts.push_back("contains " + (n > 1 ? std::to_string(n) + " " + types + " models" : a_unit(types + " model")));
    }
    if (f.contains("one_shot_left")) {  // M210 (D-240, LA4)
        parts.push_back("has not shot with its " + f.at("one_shot_left").get<std::string>() + " this battle");
    }
    if (f.contains("has_ability")) parts.push_back("is a unit with the " + f.at("has_ability").get<std::string>() + " ability");
    // M168b (D-175): models remaining, a marker near, a unit moved over, an Attached unit or not.
    if (f.contains("models") && f.at("models").contains("at_least")) {
        parts.push_back("has " + text_of(f.at("models").at("at_least")) + " or more models remaining");
    }
    if (f.contains("near_marker")) {
        const Json& m = f.at("near_marker");
        parts.push_back("is wholly within " + text_of(m.at("wholly_within_in")) + "\" of one or more of your " +
                        m.at("name").get<std::string>() + "s");
    }
    if (f.value("moved_over", false)) parts.push_back("it moved over during that move");
    if (f.contains("attached")) parts.push_back(f.at("attached").get<bool>() ? "is an Attached unit" : "is not an Attached unit");
    // M173 (D-180): a Combat Doctrine active for it (CD4), its army including a unit (AS3).
    if (f.contains("doctrine")) parts.push_back("has the " + doctrine_name(f.at("doctrine").get<std::string>()) + " active");
    // M202 (D-232, OR1): affected by an Order (that Order, or any).
    if (f.contains("order")) {
        parts.push_back(f.at("order").is_string() ? "is affected by the " + f.at("order").get<std::string>() + " Order"
                                                  : std::string("is affected by an Order"));
    }
    if (f.contains("army_includes")) {
        parts.push_back("is from an army that includes a " + unit_words(f.at("army_includes")));
    }
    // M174 (D-187): within a terrain area, hidden, entrenched, its weapons, an objective's state.
    if (f.contains("terrain_area")) {
        parts.push_back(f.at("terrain_area").get<bool>() ? "is within a terrain area" : "is not within a terrain area");
    }
    if (f.contains("hidden")) parts.push_back(f.at("hidden").get<bool>() ? "is hidden" : "is not hidden");
    if (f.contains("entrenched")) parts.push_back(f.at("entrenched").get<bool>() ? "is entrenched" : "is not entrenched");
    if (f.contains("equipped_with")) {
        std::string w;
        for (const Json& a : f.at("equipped_with")) w += (w.empty() ? "" : " or ") + upper(a.get<std::string>());
        parts.push_back("is equipped with one or more " + w + " weapons");
    }
    if (f.contains("objective_state")) {
        parts.push_back("is within range of a " + f.at("objective_state").get<std::string>() + " objective marker");
    }
    // M174b (D-189): a TRANSPORT with such a unit embarked within it (TP2), wholly within N" of a TRANSPORT it can
    // embark within (TP1).
    if (f.contains("carrying")) parts.push_back("has " + a_unit(unit_words(f.at("carrying"))) + " embarked within it");
    if (f.contains("embark_within_in")) {
        parts.push_back("is wholly within " + text_of(f.at("embark_within_in")) +
                        "\" of a friendly TRANSPORT it is eligible to embark within");
    }
    // M203 (D-233, CN4): a model of W N or more, the WARLORD's keywords, the core stratagems that targeted it this phase.
    if (f.contains("models") && f.at("models").contains("wounds_at_least")) {
        parts.push_back("contains a model with a Wounds characteristic of " + text_of(f.at("models").at("wounds_at_least")) +
                        " or more");
    }
    if (f.contains("warlord")) {
        const std::size_t n = f.at("warlord").at("keywords").size();
        parts.push_back("is from an army whose WARLORD model has the " + joined(f.at("warlord").at("keywords"), " and ") +
                        (n == 1 ? " keyword" : " keywords"));
    }
    for (const char* key : {"stratagems_this_phase", "not_stratagems_this_phase"}) {
        if (!f.contains(key)) continue;
        std::string names;
        for (const Json& n : f.at(key)) names += (names.empty() ? "" : " or ") + stratagem_words(n.get<std::string>());
        parts.push_back((std::string(key) == "stratagems_this_phase" ? "was targeted with " : "was not targeted with ") +
                        names + " this phase");
    }
    // M183 (D-209): a branch with keywords keeps them ("is an ADEPTUS ASTARTES JUMP PACK unit that is not ..."), and a
    // branch that is itself a list is bracketed, so "any_of" holding a "none_of" can't read as one flat list.
    const auto branch = [](const Json& a) {
        const bool keyed = a.contains("keywords") || a.contains("any_keywords") || a.contains("not_keywords") ||
                           a.contains("types");
        std::string w = state_words(a);
        if (w.rfind(" that ", 0) == 0) w = w.substr(6);
        if (keyed || w.empty()) w = "is " + a_unit(unit_words(a));
        if (a.contains("any_of") || a.contains("all_of") || a.contains("none_of")) w = "(" + w + ")";
        return w;
    };
    if (f.contains("any_of")) {
        std::string alt;
        for (const Json& a : f.at("any_of")) alt += (alt.empty() ? "" : " or ") + branch(a);
        // M183 (D-209): beside other parts (those before it, or an "all_of" / "none_of" after it), the alternatives
        // are bracketed ("... and (A or B)").
        const bool beside = !parts.empty() || f.contains("all_of") || f.contains("none_of");
        if (!alt.empty() && f.at("any_of").size() > 1 && beside) alt = "(" + alt + ")";
        if (!alt.empty()) parts.push_back(alt);
    }
    if (f.contains("all_of")) {
        for (const Json& a : f.at("all_of")) parts.push_back(branch(a));
    }
    if (f.contains("none_of")) {
        const Json& n = f.at("none_of");
        std::string one = n.size() == 1 ? branch(n.at(0)) : std::string();
        // Negating the leading "is" negates the whole branch only when it is one part (or a keyed noun phrase whose
        // relative clause holds the rest): "is X and is Y" negated is not "is not X and is Y".
        const bool keyed_one = n.size() == 1 && n.at(0).is_object() &&
                               (n.at(0).contains("keywords") || n.at(0).contains("any_keywords") ||
                                n.at(0).contains("not_keywords") || n.at(0).contains("types"));
        const bool one_part = keyed_one || one.find(" and ") == std::string::npos;
        if (one_part && one.rfind("is not ", 0) == 0) {
            parts.push_back("is " + one.substr(7));
        } else if (one_part && one.rfind("is ", 0) == 0) {  // M183 (D-209): one part: "is not below Half-strength"
            parts.push_back("is not " + one.substr(3));
        } else if (one_part && one.rfind("has an ", 0) == 0) {  // M211b (D-244): "has no INFANTRY unit embarked within it"
            parts.push_back("has no " + one.substr(7));
        } else if (one_part && one.rfind("contains a ", 0) == 0) {
            parts.push_back("contains no " + one.substr(11));
        } else if (!one.empty() && one.front() != '(') {  // "is not a unit that has the Assault Doctrine active"
            parts.push_back("is not a unit that " + one);
        } else {
            std::string alt;
            for (const Json& a : n) alt += (alt.empty() ? "" : " or ") + branch(a);
            parts.push_back("is none of: " + alt);
        }
    }
    std::string out;
    for (std::size_t i = 0; i < parts.size(); ++i) out += (i == 0 ? " that " : " and ") + parts[i];
    return out;
}

// "HERETIC ASTARTES PSYKER or DAEMON unit (not KHORNE)", "your focus unit".
std::string unit_words(const Json& f, const std::string& noun) {
    if (f.is_string()) {
        if (f.get<std::string>() == "self") return "this " + noun;  // M164 (D-170): ends_move's "units": "self"
        if (f.get<std::string>() == "trigger") return "that " + noun;  // M165 (D-171): the unit the trigger is about
        if (f.get<std::string>() == "each_selected") return "each selected " + noun;  // M211b (D-244)
        return f.get<std::string>() == "selected" ? "the selected " + noun : f.get<std::string>();
    }
    if (noun.rfind("model", 0) == 0) {  // M211b (D-244): "OFFICER or Ibram Gaunt models"
        if (const std::optional<std::string> kinds = kinds_words(f)) {
            Json rest = f;
            rest.erase("any_of");
            return unit_words(rest, *kinds + " " + noun);
        }
    }
    if (f.contains("selected")) return "your " + name_words(f.at("selected").get<std::string>()) + " " + noun;
    if (f.value("hit", false)) {  // M153 (D-155): Death Scream; M167 (D-173): made with named weapons
        // M183 (D-209): and its keywords ("enemy MONSTER or VEHICLE unit hit by those attacks").
        std::string kw;
        if (f.contains("keywords")) kw += joined(f.at("keywords"), " ") + " ";
        if (f.contains("any_keywords")) kw += joined(f.at("any_keywords"), " or ") + " ";
        const std::string except = f.contains("not_keywords") ? " (not " + joined(f.at("not_keywords"), " or ") + ")" : "";
        std::string made = f.contains("weapons") ? " made with " + joined(f.at("weapons"), " or ") : std::string();
        if (f.contains("abilities")) {  // M203 (D-233, AT3): made with weapons of these abilities
            std::string list;
            for (const Json& a : f.at("abilities")) list += (list.empty() ? "[" : "]/[") + upper(a.get<std::string>());
            // M208 (D-238): named weapons too (Remorseless Barrage's rocket launcher, firing indirectly).
            made = f.contains("weapons") ? made + " (" + list + "])" : " made with " + list + "] weapons";
        }
        return "enemy " + kw + noun + except + " hit by those attacks" + made;
    }
    // M165 (D-171): Surprise Assault's "selected as the target of one or more of your unit's attacks".
    if (f.value("targets", false)) {
        // M181 (D-198, F5): or of the attacks made with named weapons (Thundershock's thundercoil harpoon).
        std::string w = "enemy " + noun + " selected as a target of its attacks" +
                        (f.contains("weapons") ? " made with its " + joined(f.at("weapons"), " or ") : std::string());
        if (f.contains("others")) {  // M209 (D-239, F2): "every other (enemy INFANTRY) unit within 3\" of that unit"
            w += ", and each other " + unit_words(f.at("others"), "unit") + " within " + text_of(f.at("within_in")) +
                 "\" of one";
        } else if (f.contains("within_in")) {  // measured from each target as it was when targeted
            w += ", and each other enemy " + noun + " within " + text_of(f.at("within_in")) +
                 "\" of one as it was targeted";
        }
        return w;
    }
    std::string s;
    if (f.contains("keywords")) s = joined(f.at("keywords"), " ") + " ";
    if (f.contains("any_keywords")) s += joined(f.at("any_keywords"), " or ") + " ";
    if (f.value("bodyguard", false)) s += "bodyguard ";  // M158 (D-164): a model filter's bodyguard models (19.01)
    s += noun;
    if (f.contains("types")) s += " (" + joined(f.at("types"), " or ") + ")";  // M158 (D-164): model types
    if (f.contains("not_keywords")) s += " (not " + joined(f.at("not_keywords"), " or ") + ")";
    const std::string side = f.value("side", std::string());
    if (side == "friendly") s += " from your army";
    if (side == "enemy") s = "enemy " + s;
    if (f.contains("within_in")) s += " within " + text_of(f.at("within_in")) + "\"";
    // M203 (D-233, CN4, CN5): wholly within, other units, disembarked from this TRANSPORT this turn.
    if (f.contains("wholly_within_in")) s += " wholly within " + text_of(f.at("wholly_within_in")) + "\"";
    if (f.value("other", false)) s = "other " + s;
    if (f.contains("disembarked_from")) s += " that disembarked from this TRANSPORT this turn";
    if (f.value("visible", false)) s += f.contains("within_in") ? " and visible to it" : " visible to it";
    if (f.contains("armed")) {  // M164 (D-170): "equipped with 2 melee weapons" of a list
        const Json& a = f.at("armed");
        s += " equipped with " + text_of(a.value("at_least", Json(1))) + " or more of " + joined(a.at("weapons"), ", ");
    }
    const bool several = !noun.empty() && noun.back() == 's';  // M211b (D-244)
    return s + (several ? plural_words(state_words(f)) : state_words(f));
}

// M183 (D-209): a roll of dice added together (2D6), which a re-roll of "one die" re-rolls whole (app 01.05.02).
bool summed_roll(const std::string& roll) {
    return roll == "charge" || roll == "battle_shock" || roll == "leadership";
}

// A step's "from" (RecordFrom), empty where it has none.
std::string from_of(const Json& step) {
    return step.contains("from") && step.at("from").is_string() ? step.at("from").get<std::string>() : std::string();
}

// M183 (D-209): a step's units, where "engaged": true is measured from the units the step is measured from (D-165:
// "within Engagement Range of this unit", not of any enemy unit). Only where the step is measured from the rule's unit
// (no "from", or "from": "unit"): a step measured from the trigger's unit, a victim, a TRANSPORT or the selected units
// keeps the filter's own words.
std::string measured_unit_words(const Json& units, const std::string& from, const std::string& noun = "unit") {
    if (!units.is_object() || !units.contains("engaged") || !units.at("engaged").get<bool>()) return unit_words(units, noun);
    if (!from.empty() && from != "rule" && from != "unit") return unit_words(units, noun);
    Json rest = units;
    rest.erase("engaged");
    const std::string w = unit_words(rest, noun);
    const std::string st = !noun.empty() && noun.back() == 's' ? plural_words(state_words(rest)) : state_words(rest);
    // unit_words ends with the filter's state words, except where it words a subject of its own ("hit", "selected").
    if (st.size() > w.size() || w.compare(w.size() - st.size(), st.size(), st) != 0) return unit_words(units, noun);
    const std::string head = w.substr(0, w.size() - st.size());
    return head + " within Engagement Range of this unit" + st;
}

std::string phase_words(const Json& when) {
    const std::string player = when.value("player", std::string("any"));
    const std::string whose = player == "self" ? "your " : player == "opponent" ? "your opponent's " : "the ";
    if (!when.contains("phase")) return player == "self" ? "your turn" : "any phase";
    const Json& p = when.at("phase");
    std::string phases;
    if (p.is_array() && std::any_of(p.begin(), p.end(), [](const Json& x) { return x.is_object(); })) {
        // M168 (D-174): a listed phase with its own player: "your opponent's Shooting phase or the Fight phase".
        std::string out;
        for (const Json& x : p) {
            const std::string own = x.is_object() ? x.at("player").get<std::string>() : player;
            const std::string name = x.is_object() ? x.at("phase").get<std::string>() : x.get<std::string>();
            const std::string by = own == "self" ? "your " : own == "opponent" ? "your opponent's " : "the ";
            out += (out.empty() ? "" : " or ") + by + capitalised(name) + " phase";
        }
        return out;
    }
    if (p.is_array() && p.size() == 5) {  // M211b (D-244): all five of them
        return player == "self" ? "any phase of your turn" : player == "opponent" ? "any phase of your opponent's turn" : "any phase";
    }
    if (p.is_array()) {
        for (const Json& x : p) phases += (phases.empty() ? "" : " or ") + capitalised(x.get<std::string>());
    } else {
        phases = capitalised(p.get<std::string>());
    }
    return whose + phases + " phase";
}

std::string when_words(const Json& when) {
    if (when.contains("on") && when.at("on").is_array()) {  // M159 (D-165): a list of triggers: any of them
        std::vector<std::string> each;
        for (const Json& o : when.at("on")) {
            Json one = when;
            one["on"] = o;
            each.push_back(when_words(one));
        }
        // M183 (D-209): the words they share said once ("..., just after X is selected to shoot or fight").
        std::size_t common = each.empty() ? 0 : each.front().size();
        for (const std::string& w : each) {
            std::size_t i = 0;
            while (i < common && i < w.size() && w[i] == each.front()[i]) ++i;
            common = i;
        }
        while (common > 0 && each.front()[common - 1] != ' ') --common;  // whole words only
        std::string out = each.size() > 1 ? each.front().substr(0, common) : std::string();
        for (std::size_t i = 0; i < each.size(); ++i) out += (i == 0 ? "" : " or ") + each[i].substr(out.empty() && i == 0 ? 0 : common);
        return out;
    }
    if (when.contains("holders")) {  // M202 (D-232, OR4): each unit of yours the filter holds for
        Json w = when;
        w.erase("holders");
        Json yours = when.at("holders");
        yours["side"] = "friendly";  // M211b (D-244): "each unit from your army that is affected by ..."
        std::string moment = measured_words(when_words(w), " of it");
        if (!moment.empty()) moment[0] = static_cast<char>(std::tolower(static_cast<unsigned char>(moment[0])));
        return "For each " + unit_words(yours) + ": " + moment;
    }
    const std::string on = when.value("on", std::string());
    const std::string units = when.contains("units") ? unit_words(when.at("units")) : std::string("unit");
    const std::string phase = capitalised(phase_words(when));
    // M211b (D-244): whose attacks: "this unit" for a rule's own, "an ASTRA MILITARUM VEHICLE unit from your army" for a
    // filter's (a stratagem's WHEN: any such unit, not one already known).
    const std::string attacker = when.contains("units") && when.at("units").is_object()
                                     ? a_unit(units)
                                     : "this " + (when.value("bearer", false) ? std::string("bearer") : units);
    // M153 (D-155): a moment with no phase (a rule's "each time a unit is selected to shoot or fight") reads "Just
    // after ...", not "Any phase, just after ...".
    const std::string just = when.contains("phase") || when.value("player", std::string("any")) == "self"
                                 ? phase + ", just"
                                 : std::string("Just");
    if (on == "shoot_step") return phase + ", before a unit is selected to shoot";
    if (on == "selected_to_shoot") return just + " after " + a_unit(units) + " is selected to shoot";
    if (on == "selected_to_fight") return just + " after " + a_unit(units) + " is selected to fight";
    if (on == "targets_selected") return just + " after " + a_unit(units) + " has selected its targets";
    if (on == "destroyed") {  // M176 (D-192, F9): "by an enemy unit"
        // M208 (D-238): its phase where it names one ("in your opponent's Shooting phase": Fiery Vengeance).
        return (when.contains("phase") ? just : std::string("Any phase, just")) + " after " + a_unit(units) +
               " is destroyed" + (when.value("by_enemy", false) ? " by an enemy unit" : "");
    }
    if (on == "command_phase") {
        Json command = when;
        command["phase"] = "command";
        // M165 (D-171): a rule made for each unit of its filter (Feed the Swarm's "each HARVESTER unit").
        if (when.contains("units")) return capitalised(phase_words(command)) + ", for each " + units;
        return capitalised(phase_words(command));
    }
    if (on == "start_of_phase") return "The start of " + phase_words(when);
    if (on == "end_of_phase") {
        // M175 (D-191, F6): a rule made for each unit of its filter (Vanguard Ambushers' "if a friendly PHOBOS unit is
        // hidden").
        if (when.contains("units")) return "The end of " + phase_words(when) + ", for each " + units;
        return "The end of " + phase_words(when);
    }
    if (on == "ends_move") {
        // M150 (D-152): "just after an enemy unit ends a Normal, Advance or Fall Back move".
        std::string moves;
        if (when.contains("moves")) {
            const Json& m = when.at("moves");
            for (std::size_t i = 0; i < m.size(); ++i) {
                const std::string x = m[i].get<std::string>();
                const std::string word = x == "normal" ? "Normal" : x == "advance" ? "Advance" : "Fall Back";
                moves += (i == 0 ? "" : i + 1 == m.size() ? " or " : ", ") + word;
            }
            moves += " ";
        }
        return just + " after " + a_unit(units) + " ends " + a_unit(moves + "move");
    }
    if (on == "consolidate_step") return phase + ", just before a unit from your army Consolidates";  // M150 (D-152)
    if (on == "pile_in_step") return phase + ", just before a unit from your army Piles In";  // M181 (D-198, F1)
    // M181 (D-198, F6): Spy Network's "each time your opponent gains CP".
    if (on == "opponent_gains_cp") return "Each time your opponent gains CP";
    // M153 (D-155): the triggered rules' other moments (D-150).
    const std::string player = when.value("player", std::string("any"));
    const std::string turn = player == "self" ? "your turn" : player == "opponent" ? "your opponent's turn" : "each turn";
    if (on == "start_of_battle_round") {
        // M165 (D-171): one battle round's (Stalker's and Naturalised Camoflage's first).
        const int round = when.value("round", 0);
        if (round == 1) return "The start of the first battle round";
        return round == 0 ? std::string("The start of each battle round") : "The start of battle round " + std::to_string(round);
    }
    if (on == "start_of_turn") return "The start of " + turn;
    if (on == "end_of_turn") return "The end of " + turn;
    if (on == "attack_allocated") return "Each time an attack is allocated to this model";
    if (on == "rule_used") {
        // M162 (D-168): the rule's own test (D-165) and the option chosen.
        std::string outcome;
        if (when.contains("if")) {
            const Json& c = when.at("if");
            if (c.contains("passed")) outcome = c.at("passed").get<bool>() ? " and passes its test" : " and fails its test";
            if (c.contains("result_at_least")) outcome += " with a result of " + text_of(c.at("result_at_least")) + "+";
            if (c.contains("option")) outcome += ", selecting its option " + text_of(c.at("option"));
        }
        return (when.contains("phase") ? phase + ", just" : std::string("Just")) + " after " +
               (when.contains("units") ? a_unit(units) + " uses " : std::string("it uses ")) +
               name_words(when.value("rule", std::string("a rule"))) + outcome;
    }
    if (on == "stratagem_targets") {
        // M183 (D-209): another unit's ("each time you target a BATTLELINE unit within 12\""), or the opponent's.
        if (!when.contains("units")) return "Each time you target this unit with a Stratagem";
        const bool enemy = when.at("units").is_object() && when.at("units").value("side", std::string()) == "enemy";
        return std::string(enemy ? "Each time your opponent targets " : "Each time you target ") + a_unit(units) +
               (when.at("units").is_object() && when.at("units").contains("within_in") ? " of this model" : "") +
               " with a Stratagem";
    }
    // M159 (D-165): M159's triggers.
    std::string condition;
    if (when.contains("if") && when.at("if").contains("passed")) {
        condition = when.at("if").at("passed").get<bool>() ? " and passes it" : " and fails it";
        if (when.at("if").contains("result_at_least")) {
            condition += " with a result of " + text_of(when.at("if").at("result_at_least")) + "+";
        }
    }
    if (when.contains("if") && when.at("if").contains("destroyed") && when.at("if").at("destroyed") == "self") {
        condition = ", if this model was destroyed by those attacks";  // M181 (D-198, F9): Death Vision of Sanguinius
    } else if (when.contains("if") && when.at("if").contains("destroyed")) {
        const Json& d = when.at("if").at("destroyed");
        Json victims = d.contains("units") ? d.at("units") : Json::object();
        std::string near;
        if (victims.is_object() && victims.contains("within_in")) {  // M179 (D-196, F3)
            near = " within " + text_of(victims.at("within_in")) + "\" of this unit";
            victims.erase("within_in");
        }
        condition = d.contains("models") ? ", if those attacks destroyed one or more " + unit_words(d.at("models"), "models")
                                         : ", if those attacks destroyed one or more " + unit_words(victims, "units") + near;
    }
    std::string moves;
    if (when.contains("moves")) {
        const Json& m = when.at("moves");
        for (std::size_t i = 0; i < m.size(); ++i) {
            const std::string x = m[i].get<std::string>();
            const std::string word = x == "normal" ? "Normal" : x == "advance" ? "Advance" : "Fall Back";
            moves += (i == 0 ? "" : i + 1 == m.size() ? " or " : ", ") + word;
        }
        moves += " ";
    }
    if (on == "has_shot") {
        // M163 (D-169): "after the bearer has shot" (its own attacks).
        // M183 (D-209): an enemy unit's ("just after an enemy unit has shot"), as has_fought's.
        std::string s = just + " after " + attacker + " has shot";
        // M181 (D-198, F4): "if this model scored a hit with its Jindarii tox-cycler".
        if (when.contains("hit_with")) s += ", if it scored a hit with its " + joined(when.at("hit_with"), " or ");
        return s + condition;  // M183 (D-209): "if those attacks destroyed a DARK ANGELS unit"
    }
    if (on == "has_fought") {
        // M181 (D-198, F9): an enemy unit's ("when an enemy unit has fought").
        return just + " after " + attacker + " has fought" + condition;
    }
    if (on == "destroys_unit") {
        return "Each time " + attacker + " destroys an enemy " +
               (when.contains("victim") ? unit_words(when.at("victim")) : std::string("unit"));
    }
    if (on == "destroys_model") {
        // M168 (D-174): "as a result of an attack made by this model's gaping maw".
        const std::string with = when.contains("weapons") ? " with an attack made by its " + joined(when.at("weapons"), " or ")
                                                          : std::string();
        return "Each time " + attacker + " destroys an enemy " +
               (when.contains("victim") ? unit_words(when.at("victim"), "model") : std::string("model")) + with;
    }
    if (on == "deadly_demise") {  // M168 (D-174): before a destroyed model's Deadly Demise roll (24.08)
        return just + " after a model in " + a_unit(units) + " is destroyed, before its Deadly Demise roll (24.08)";
    }
    if (on == "model_destroyed") {
        // M206 (D-236): another friendly unit's, measured from the rule's models (Vengeance for the Omnissiah).
        if (when.contains("units") && when.at("units").is_object() &&
            when.at("units").value("side", std::string()) == "friendly") {
            return "Each time a model in " + a_unit(units) + (when.at("units").contains("within_in") ? " of this model" : "") +
                   " is destroyed";
        }
        return "Each time a model in this " + units + " is destroyed";
    }
    if (on == "set_up") {
        std::string how;
        for (const Json& h : when.value("how", Json::array())) {
            const std::string x = h.get<std::string>();
            how += (how.empty() ? "" : " or ") + std::string(x == "reserves" ? "from Reserves"
                                                             : x == "deep_strike" ? "using Deep Strike"
                                                                                  : "by disembarking");
        }
        // M207 (D-237): from a TRANSPORT near this model (Mechanised Spearhead), or measured from this unit whole.
        if (when.contains("if") && when.at("if").contains("transport")) {
            how += " from a TRANSPORT within " + text_of(when.at("if").at("transport").at("within_in")) + "\" of this model";
        }
        const std::string near = when.value("from", std::string()) == "unit" ? " of this unit" : "";
        return just + " after " + a_unit(units) + near + " is set up on the battlefield" + (how.empty() ? "" : " " + how);
    }
    if (on == "declares_charge") return just + " after " + a_unit(units) + " declares a charge";
    if (on == "ends_charge_move" && when.contains("units") && when.at("units").is_object() &&
        when.at("units").value("engaged", false)) {
        // M208 (D-238): engaged with the rule's own unit (MINEFIELD).
        Json u = when.at("units");
        u.erase("engaged");
        return just + " after " + a_unit(unit_words(u)) + " ends a Charge move within Engagement Range of this unit";
    }
    if (on == "ends_charge_move") return just + " after " + a_unit(units) + " ends a Charge move";
    if (on == "selected_to_move") return just + " after " + a_unit(units) + " is selected to make " + a_unit(moves + "move");
    if (on == "reinforcements_step") {  // M211b (D-244): whose ("Start of your opponent's Reinforcements step": SCRAMBLE FIELD)
        return std::string("The start of ") + (player == "self" ? "your" : player == "opponent" ? "your opponent's" : "the") +
               " Reinforcements step";
    }
    if (on == "test_taken") {
        const std::string test = when.contains("tests") ? (when.at("tests") == "battle_shock" ? "Battle-shock" : "Leadership")
                                                        : std::string("Battle-shock or Leadership");
        return just + " after " + a_unit(units) + " takes a " + test + " test" + condition;
    }
    if (on == "targeted") {
        return "Each time an enemy " + (when.contains("by") ? unit_words(when.at("by")) : std::string("unit")) +
               " targets this " + units;
    }
    if (on == "deployed") return "After both armies have deployed";
    // M168b (D-175): the long tail's triggers, part 2.
    if (on == "suffers_mortal_wounds") return "Any phase, just after " + a_unit(units) + " suffers a mortal wound";
    if (on == "makes_surge_move") return "Any phase, just before " + a_unit(units) + " makes a surge move";
    if (on == "ends_any_move" && (when.contains("moves") || when.contains("from"))) {  // M203 (D-233, CN5)
        std::string kinds;
        const Json listed = when.value("moves", Json::array());
        for (std::size_t i = 0; i < listed.size(); ++i) {  // M211b (D-244): "a Normal, Advance, Charge or Fall Back move"
            std::string x = listed[i].get<std::string>();
            std::replace(x.begin(), x.end(), '_', ' ');
            kinds += (i == 0 ? "" : i + 1 == listed.size() ? " or " : ", ") + (x == "fall back" ? "Fall Back" : capitalised(x));
        }
        Json u = when.value("units", Json::object());
        const std::string range = u.contains("within_in") ? " within " + text_of(u.at("within_in")) + "\" of " +
                                                                (when.contains("from") ? std::string("this unit")
                                                                                       : std::string("this model"))
                                                          : std::string();
        u.erase("within_in");
        return "Each time " + a_unit(unit_words(u)) + " ends a " + (kinds.empty() ? std::string("move") : kinds + " move") +
               range;
    }
    if (on == "ends_any_move") {
        // M183 (D-209): of a filter's units (Mortis Snares' "an enemy unit within range of a snared objective").
        if (when.contains("units")) return "Each time " + a_unit(units) + " ends a move";
        return "Each time this unit or an enemy unit ends a move";
    }
    // M174 (D-187, TG1): a unit selecting its charge targets.
    // M183 (D-209): its phase too, as the other moments' ("Your opponent's Charge phase, just after ...").
    if (on == "selects_charge_targets") return just + " after " + a_unit(units) + " has selected its charge targets";
    return on;
}

// M168b (D-175): a trigger's battle rounds ("from the second battle round onwards", "during the first or second battle
// round") and a has_shot trigger's targets ("if it targeted a ... unit"), after its words.
std::string when_words_with_rounds(const Json& when) {
    std::string s = when_words(when);
    const int from = when.value("from_round", 0);
    const int to = when.value("to_round", 0);
    const auto ordinal = [](int n) {
        static const char* const kNames[] = {"", "first", "second", "third", "fourth", "fifth"};
        return n >= 1 && n <= 5 ? std::string(kNames[n]) : std::to_string(n) + "th";
    };
    if (from > 1 && to == 0) s += ", from the " + ordinal(from) + " battle round onwards";
    if (to != 0) {
        std::string rounds;
        for (int r = std::max(from, 1); r <= to; ++r) rounds += (rounds.empty() ? "" : r == to ? " or " : ", ") + ordinal(r);
        s += ", during the " + rounds + " battle round";
    }
    if (when.contains("if") && when.at("if").is_object() && when.at("if").contains("targets")) {
        s += ", if its attacks targeted " + a_unit(unit_words(when.at("if").at("targets")));
    }
    return s;
}

std::string target_words(const Json& t) {
    if (t.contains("also")) {  // M203 (D-233, ST3): further units beside the main one
        Json main = t;
        main.erase("also");
        std::string s = target_words(main);
        for (const Json& a : t.at("also")) {
            Json units = a.at("units");
            const bool visible = a.value("visible", false);
            std::string n = a.contains("exactly")  ? text_of(a.at("exactly"))
                            : a.contains("up_to")    ? "up to " + text_of(a.at("up_to"))
                            : a.contains("at_least") ? text_of(a.at("at_least")) + " or more"
                            : a.contains("any")      ? std::string("any number of other")  // M207 (D-237)
                                                     : std::string("one");
            // M211b (D-244): the TARGET's own conditions hold for these units too (also_problem in
            // rules/record_stratagems.cpp: "One REGIMENT unit and one SQUADRON unit ... that have not been selected to
            // shoot this phase"), and each is of its player's army.
            Json other = main;
            units["side"] = "friendly";
            other["units"] = units;
            const bool single = n == "one" || n == "1";
            if (!single) other["count"] = Json{{"up_to", "?"}};
            std::string part = target_words(other);
            const std::string head = single ? "one " : "up to ? ";
            part = n + " " + part.substr(part.rfind(head, 0) == 0 ? head.size() : 0);
            if (main.contains("units") && main.at("units") == a.at("units")) part = n + (single ? " such unit" : " such units");
            if (a.contains("within_in")) part += " within " + text_of(a.at("within_in")) + "\" of that unit";
            if (visible) part += std::string(a.contains("within_in") ? " and" : "") + " visible to it";
            if (a.value("engaged_with_same", false)) part += " within Engagement Range of an enemy unit that unit is";
            s += ", and " + part;
        }
        return s;
    }
    const Json f = t.value("units", Json::object());
    const bool several = t.contains("count");
    const std::string is = several ? "are " : "is ";
    std::vector<std::string> parts;  // each after "that", joined by "and"
    // M181b (D-199, F6): "TARGET: That enemy unit" (the one that destroyed the WHEN's unit).
    if (t.value("destroyer", false)) return "that " + unit_words(f) + " (the one that destroyed it)";
    if (t.value("targeted", false)) parts.push_back(is + "a target of one or more of those attacks");
    if (t.value("not_selected_to_shoot", false)) {
        parts.push_back(several ? "have not been selected to shoot this phase" : "has not been selected to shoot this phase");
    }
    if (t.value("eligible_to_fight", false)) parts.push_back(is + "eligible to fight");
    // M150 (D-152): Millennia of Experience's and Bringers of Despair's conditions.
    if (t.contains("near_trigger_unit")) parts.push_back(is + "within " + text_of(t.at("near_trigger_unit")) + "\" of that unit");
    if (t.contains("engaged_with")) {
        parts.push_back(is + "within Engagement Range of your " + t.at("engaged_with").get<std::string>());
    }
    if (t.value("unengaged", false)) parts.push_back(is + "not within Engagement Range of one or more enemy units");
    // M162 (D-168): a unit hit by those attacks, a unit that was eligible to fight this phase.
    if (t.value("hit", false)) parts.push_back(several ? "were hit by one or more of those attacks" : "was hit by one or more of those attacks");
    if (t.value("was_eligible_to_fight", false)) parts.push_back(several ? "were eligible to fight this phase" : "was eligible to fight this phase");
    // M161 (D-167, S3).
    if (t.contains("away_in")) parts.push_back(is + "more than " + text_of(t.at("away_in")) + "\" away from all enemy units");
    // M168 (D-174): a unit just destroyed, one that lost wounds to those attacks, one not yet selected to fight.
    if (t.value("just_destroyed", false)) parts.push_back(several ? "were just destroyed" : "was just destroyed");
    if (t.value("charge_target", false)) {  // M174 (D-187, TG1)
        parts.push_back(several ? "were selected as charge targets by that enemy unit"
                                : "was selected as a charge target by that enemy unit");
    }
    if (t.value("wounded", false)) parts.push_back("lost one or more wounds as a result of those attacks");
    if (t.value("lost_models", false)) parts.push_back("lost one or more models to those attacks");  // M175 (D-191, F3)
    if (t.value("fell_back_from", false)) {  // M176 (D-192, F6)
        parts.push_back(std::string(several ? "were" : "was") +
                        " within Engagement Range of that enemy unit at the start of its Fall Back move");
    }
    if (t.value("not_selected_to_fight", false)) {
        parts.push_back(several ? "have not been selected to fight this phase" : "has not been selected to fight this phase");
    }
    std::string conditions;
    for (std::size_t i = 0; i < parts.size(); ++i) conditions += (i == 0 ? " that " : " and ") + parts[i];
    // M165 (D-171): units in Strategic Reserves (Seeded Broods).
    std::string reserves = t.value("in_reserves", false) ? " in Strategic Reserves" : "";
    // M174b (D-189, TP1): a unit embarked within a TRANSPORT (that one, or the one those attacks targeted).
    if (t.contains("embarked")) {
        reserves += t.at("embarked").is_string() ? " embarked within the TRANSPORT those attacks targeted"
                                                 : " embarked within a TRANSPORT";
    }
    if (several) {
        const Json& c = t.at("count");
        if (c.contains("units")) {  // M165 (D-171): up to N of a kind, or one other unit of the TARGET's
            return "one " + unit_words(f) + reserves + conditions + ", or up to " + text_of(c.at("up_to")) + " " +
                   unit_words(c.at("units"), "units") + reserves + conditions;
        }
        if (!c.contains("in_aura")) return "up to " + text_of(c.at("up_to")) + " " + unit_words(f, "units") + conditions;  // M163
        return "up to " + text_of(c.at("up_to")) + " " + unit_words(f, "units") + " within " +
               c.at("in_aura").get<std::string>() + " range" + conditions + ", or one other";
    }
    // M150 (D-152): Overrun's "That TYRANIDS unit" (the unit about to consolidate).
    const bool that_unit = t.value("the_trigger_unit", false) || t.value("about_to_consolidate", false) ||
                           t.value("about_to_pile_in", false);  // M181 (D-198, F1)
    // M168 (D-174, Codex on PR 125): "one HERETIC ASTARTES CHARACTER model in that ... unit" (Eye of the Gods).
    if (t.contains("model")) {
        return "one " + unit_words(t.at("model"), "model") + " in " + (that_unit ? "that " : "one ") + unit_words(f) +
               reserves + conditions;
    }
    return (that_unit ? "that " : "one ") + unit_words(f) + reserves + conditions;
}

// M211b (D-244): a weapon ability a filter names is of its kind whatever its X (has_ability_of_kind in
// rules/record_effects.cpp): "Rapid Fire 1" is any [RAPID FIRE] weapon.
std::string ability_kind(const std::string& ability) {
    const std::size_t cut = ability.find_last_not_of("0123456789D+");
    std::string kind = ability.substr(0, cut == std::string::npos ? ability.size() : cut + 1);
    while (!kind.empty() && kind.back() == ' ') kind.pop_back();
    return upper(kind);
}

std::string weapons_words(const Json& attacks) {
    std::string s = attacks.contains("type") ? attacks.at("type").get<std::string>() + " " : std::string();
    if (attacks.contains("ability") && attacks.at("ability").is_array()) {  // M174b (D-189, WA2): one of several
        std::string list;
        for (const Json& a : attacks.at("ability")) list += (list.empty() ? "[" : "]/[") + ability_kind(a.get<std::string>());
        s += list + "] ";
    } else if (attacks.contains("ability")) {
        s += "[" + ability_kind(attacks.at("ability").get<std::string>()) + "] ";
    }
    if (attacks.value("psychic", false)) s += "[PSYCHIC] ";  // M165 (D-171): Power of the Hive Mind's psychic attacks
    std::string out = "its " + s + "weapons";
    const std::size_t base = out.size();  // M162 (D-168): the words "against" replaces
    // M161 (D-167, G5, G2): weapons by name, and those without an ability.
    if (attacks.contains("weapons")) {
        std::string names;
        for (const Json& n : attacks.at("weapons")) names += (names.empty() ? "" : " or ") + n.get<std::string>();
        out = "its " + names;
    }
    if (attacks.contains("not_weapons")) {  // M174b (D-189, WA2): "Other melee weapons"
        std::string names;
        for (const Json& n : attacks.at("not_weapons")) names += (names.empty() ? "" : " or ") + n.get<std::string>();
        out = "its " + s + "weapons other than its " + names;
    }
    if (attacks.contains("without")) {
        std::string list;
        for (const Json& n : attacks.at("without")) list += (list.empty() ? "" : " or ") + upper(n.get<std::string>());
        out += " (excluding [" + list + "] weapons)";
    }
    if (attacks.value("critical_wound", false)) out += "' attacks that score a Critical Wound";
    // M153 (D-155): the attacks' conditions (Focus of Hatred's target, Eager for Vengeance's fall back).
    if (attacks.contains("target")) {
        // The review of PR 166 (D-195): every condition of the target together, the attack's own ones (a range from
        // this unit, M175's F7; visible to the attacking model, M178's F7; an objective's range, M147) after the unit's.
        Json rest = attacks.at("target");
        std::string where;
        if (rest.contains("within_in")) where += " within " + text_of(rest.at("within_in")) + "\" of this unit";
        if (rest.value("visible", false)) where += (where.empty() ? "" : " and") + std::string(" visible to the attacking model");
        if (rest.contains("within_objective_range")) {
            where += (where.empty() ? "" : " and") + std::string(rest.at("within_objective_range").get<bool>()
                                                                      ? " within range of an objective"
                                                                      : " not within range of an objective");
        }
        for (const char* key : {"within_in", "visible", "within_objective_range"}) rest.erase(key);
        std::string who;
        if (rest.contains("selected") || rest.contains("keywords") || rest.contains("any_keywords") ||
            rest.contains("not_keywords")) {
            who = unit_words(rest, rest.contains("selected") ? "unit" : "units");
        } else if (const std::string st = state_words(rest); !st.empty() || !where.empty()) {
            who = "a unit" + st;  // M162 (D-168)
        }
        if (!who.empty()) out += " against " + who + where;
        if (rest.contains("own") && rest.at("own") == "transport") {  // M209 (D-239, F6): Transport Support
            out += " selected by the TRANSPORT the attacking unit disembarked from this turn";
        }
    }
    // M183 (D-209): D-164's attack conditions on the target (Indomitor Doctrines' "the closest eligible target").
    if (attacks.value("closest", false)) out += " against the closest eligible target";
    if (attacks.value("hidden", false)) out += " against a hidden unit";
    if (attacks.value("fell_back", false)) out += " in a turn in which it Fell Back";
    // M162 (D-168): the attacks' other conditions (D-164's attacker and S > T, a rule on the attacked unit).
    if (attacks.contains("attacker")) {
        const Json& a = attacks.at("attacker");
        const std::string st = state_words(a);
        if (a.contains("keywords") || a.contains("any_keywords")) {
            out += " made by " + a_unit(unit_words(a));
        } else if (!st.empty()) {
            out += " made by a unit" + st;
        }
    }
    if (attacks.value("s_greater_than_t", false)) out += " whose Strength is greater than the target's Toughness";
    // M174 (D-187, CN1): less than, or at most.
    if (attacks.value("s_less_than_t", false)) out += " whose Strength is less than the target's Toughness";
    if (attacks.value("s_at_most_t", false)) out += " whose Strength is not greater than the target's Toughness";
    // M203 (D-233, AT3): within half range, the target's cover, a fixed D.
    if (attacks.value("half_range", false)) out += " within half range";
    if (attacks.contains("cover")) {
        const bool targeting_it = attacks.contains("against") && attacks.at("against") == true;
        const bool cover = attacks.at("cover").get<bool>();
        out += targeting_it ? (cover ? " while it has the benefit of cover" : " while it doesn't have the benefit of cover")
                            : (cover ? " against a target with the benefit of cover"
                                     : " against a target without the benefit of cover");
    }
    if (attacks.contains("damage")) {
        const Json& d = attacks.at("damage");
        out += d.contains("at_most") ? " with a Damage characteristic of " + text_of(d.at("at_most")) + " or less"
                                     : " with a Damage characteristic of " + text_of(d.at("equal"));
    }
    if (attacks.contains("against") && attacks.at("against") == true) {
        const std::string kind = attacks.contains("type") ? attacks.at("type").get<std::string>() + " " : std::string();
        out = kind + "attacks that target it" + out.substr(std::min(base, out.size()));
    } else if (attacks.contains("against")) {  // M203 (D-233, AT3): "closest"
        const std::string kind = attacks.contains("type") ? attacks.at("type").get<std::string>() + " " : std::string();
        out = kind + "attacks made by enemy models for which it is the closest eligible target" +
              out.substr(std::min(base, out.size()));
    }
    return out;
}

// M153 (D-155): a roll's name in a record ("hit" -> "hit roll", "battle_shock" -> "battle-shock test").
std::string roll_words(const std::string& roll) {
    if (roll == "battle_shock") return "battle-shock test";
    if (roll == "surge") return "D6 to determine how far it moves in a surge move";  // M168b (D-175)
    if (roll == "attacks") return "roll to determine the A of a weapon";  // M174b (D-189, RR1)
    return roll + " roll";
}

std::string block_words(const Json& b);

// M160 (D-166): the move types a "move_through" block lists ("Normal, Advance or Fall Back").
std::string move_list_words(const Json& moves) {
    std::string s;
    for (std::size_t i = 0; i < moves.size(); ++i) {
        const std::string m = moves.at(i).get<std::string>();
        const std::string name = m == "normal" ? "Normal" : m == "advance" ? "Advance" : m == "fall_back" ? "Fall Back"
                                                                                                         : "Charge";
        s += (i == 0 ? "" : i + 1 == moves.size() ? " or " : ", ") + name;
    }
    return s;
}

// M160 (D-166): the blocks and steps of reserves, set-up and moves.
std::optional<std::string> move_block_words(const Json& b) {
    if (b.contains("set_up")) {  // R2
        const Json& x = b.at("set_up");
        const bool ds = x.value("deep_strike", false);
        std::string s = ds ? "it can be set up using the Deep Strike ability" : "it can be set up from Reserves";
        if (x.value("your_movement_phase", false)) s = "in your Movement phase, " + s;  // M166 (D-172)
        if (x.value("repositioned", false)) {
            // M181b (D-199, F2): a repositioned unit's arrival (20.02, 20.04), forced or not.
            s = std::string(x.value("must", false) ? "it must be set up from Strategic Reserves"
                                                   : "it can be set up from Strategic Reserves") +
                " in the Reinforcements step of your next Movement phase, even in the first battle round";
        } else if (x.contains("from_round")) {
            s += " in the Reinforcements step of your first, second or third Movement phase";
        }
        if (x.contains("more_than_in")) {
            s += ", anywhere on the battlefield more than " + text_of(x.at("more_than_in")) +
                 "\" horizontally away from all enemy units";
        }
        if (x.contains("round_plus")) {
            s += std::string(x.contains("from_round") || x.contains("more_than_in") ? "; " : ": ") +
                 "for the purposes of setting it up, treat the current battle round number as being one higher than it "
                 "actually is";
        }
        return s;
    }
    if (b.contains("deny_set_up")) {  // R3
        return "enemy units that are set up on the battlefield from Reserves cannot be set up within " +
               text_of(b.at("deny_set_up").at("within_in")) + "\" of it";
    }
    if (b.contains("advance")) {  // M1, M6
        const Json& x = b.at("advance");
        if (x.contains("instead")) {
            return "each time it Advances, do not make an Advance roll for it; instead, until the end of the phase, add " +
                   text_of(x.at("instead")) + "\" to its Move characteristic";
        }
        return std::string("enemy units cannot start or end an Advance move within its range");
    }
    if (b.contains("move_through")) {  // M2
        const Json& x = b.at("move_through");
        std::string what;
        if (x.contains("models")) what = unit_words(x.at("models"), "models");
        if (x.contains("terrain")) {
            const Json& t = x.at("terrain");
            const std::string terrain = t == "all" ? std::string("terrain features")
                                                   : "terrain features " + text_of(t.at("height_at_most")) +
                                                         "\" or less in height";
            what += (what.empty() ? "" : " and ") + terrain;
        }
        std::string s = "each time it makes a " + move_list_words(x.at("moves")) + " move";
        if (!what.empty()) s += ", it can move through " + what;
        if (x.contains("taller")) {
            s += "; it can also move through taller terrain features, and if it does, roll one D6 after it has moved: "
                 "on a 1, it is Battle-shocked";
        }
        if (x.contains("desperate_escape")) s += std::string(what.empty() ? ", " : "; ") + "any Desperate Escape test is automatically passed";
        return s;
    }
    if (b.contains("surge")) {  // M3
        const Json& x = b.at("surge");
        const std::string when_if = x.value("if", std::string("model_destroyed"));
        const std::string cond = when_if == "lost_wound" ? "a model in it lost a wound"
                                 : when_if == "hit"      ? "it was hit"  // M179 (D-196): Driven by Fury
                                                         : "a model in it was destroyed";
        return "in your opponent's Shooting phase, when an enemy unit has shot, if " + cond +
               " as a result of those attacks, it can make a surge move of up to " +
               text_of(x.value("distance", Json("D6"))) + "\" (21.02)";
    }
    if (b.contains("pile_in")) {  // M5
        const Json& x = b.at("pile_in");
        if (x.contains("set")) return "each time it Piles In, its models can move up to " + text_of(x.at("set")) + "\" instead of up to 3\"";
        return "each time it Piles In, its models can move an additional " + text_of(x.at("add")) + "\"";
    }
    if (b.contains("consolidation") && b.at("consolidation").contains("set")) {  // M5
        return "each time it Consolidates, its models can move up to " + text_of(b.at("consolidation").at("set")) +
               "\" instead of up to 3\"";
    }
    if (b.contains("enemy_fall_back")) {  // M6
        const Json& x = b.at("enemy_fall_back");
        std::string s = "each time an enemy " + (x.contains("units") ? unit_words(x.at("units")) : std::string("unit")) +
                        " within Engagement Range of it Falls Back, the models in that unit must take Desperate Escape tests";
        for (const Json& m : x.value("hazard", Json::array())) {
            s += m.contains("add") ? ", adding " + text_of(m.at("add")) : ", subtracting " + text_of(m.at("subtract"));
            if (m.contains("if")) s += " if that unit is " + a_unit(unit_words(m.at("if")));
        }
        return s;
    }
    if (b.contains("to_reserves")) {  // R1
        return std::string(b.at("to_reserves") == "selected" ? "remove the selected units" : "remove it") +
               " from the battlefield and place " + (b.at("to_reserves") == "selected" ? "them" : "it") +
               " into Strategic Reserves (20.02)";
    }
    if (b.contains("remain_stationary")) return std::string("that unit must Remain Stationary instead");  // M6
    if (b.contains("modify")) {  // M1: Advance and Charge rolls
        const Json& m = b.at("modify");
        const std::string value = m.value("value", std::string());
        if (value == "A" && m.contains("per")) {  // M174 (D-187, CN3): Pious Fervour
            std::string w = "its attacks have +" + text_of(m.value("add", Json(1))) + " A for each " +
                            unit_words(m.at("per")) + " within " + text_of(m.at("per").at("within_in")) +
                            "\" of the attacking model";
            if (m.contains("max")) w += " (to a maximum of +" + text_of(m.at("max")) + " A)";
            return w;
        }
        if (value == "charge" && m.contains("per")) {  // M163 (D-169): From All Sides
            std::string w = "add " + text_of(m.value("add", Json(1))) + " to Charge rolls made for it for each other " +
                            unit_words(m.at("per")) + " from your army";
            if (m.contains("max")) w += " (to a maximum of +" + text_of(m.at("max")) + ")";
            return w;
        }
        if (value == "charge" && m.value("against", false)) {  // M163 (D-169): Siegecraft
            std::string w = "each time an enemy unit makes a Charge roll selecting this unit as a target of their charge, "
                            "subtract " + text_of(m.value("subtract", Json(1))) + " from that roll";
            if (m.value("not_cumulative", Json()) == "negative") w += " (not cumulative with its other negative modifiers)";
            return w;
        }
        if ((value == "advance" || (value == "charge" && !m.contains("charge_target")))) {
            const std::string roll = value == "advance" ? "Advance" : "Charge";
            if (m.contains("add")) return "add " + text_of(m.at("add")) + " to " + roll + " rolls made for it";
            if (m.contains("subtract")) return "subtract " + text_of(m.at("subtract")) + " from " + roll + " rolls made for it";
        }
    }
    if (b.contains("ignore_modifiers") && !b.at("ignore_modifiers").contains("attacks")) {  // M1: Siege Crawler
        std::string values;
        const Json& vs = b.at("ignore_modifiers").at("values");
        for (std::size_t i = 0; i < vs.size(); ++i) {
            const std::string v = vs.at(i).get<std::string>();
            const std::string name = v == "M" ? "its Move characteristic" : v == "advance" ? "Advance rolls made for it"
                                     : v == "charge" ? "Charge rolls made for it" : v;
            values += (i == 0 ? "" : i + 1 == vs.size() ? " and " : ", ") + name;
        }
        return "it can ignore any or all modifiers to " + values + " (app 02.02.02)";
    }
    return std::nullopt;
}

// M161 (D-167, S2): a core stratagem's name from its JSON name ("HeroicIntervention" -> "Heroic Intervention").
std::string stratagem_words(const std::string& json_name) {
    for (const core::Stratagem s : core::kAllStratagems) {
        if (core::stratagem_key(s) == json_name) return std::string(core::stratagem_name(s));
    }
    return json_name;
}

// M161 (D-167): grants, cover and eligibility, rules about rules, Fire Overwatch, and securing an objective.
std::optional<std::string> m161_block_words(const Json& b) {
    if (b.contains("no_cover")) return std::string("it cannot have the Benefit of Cover");  // G4
    if (b.contains("ineligible")) {  // G4
        const Json& x = b.at("ineligible");
        const bool shoot = x.value("shoot", false);
        const bool charge = x.value("charge", false);
        return std::string("it is not eligible to ") + (shoot ? "shoot" : "") + (shoot && charge ? " or to " : "") +
               (charge ? "declare a charge" : "");
    }
    if (b.contains("targetable_within")) {  // G4
        const Json& x = b.at("targetable_within");
        std::string s = "it can only be selected as the target of a ranged attack if the attacking model is within " +
                        text_of(x.at("in")) + "\"";
        if (x.contains("lone_operative_in")) {
            s += " (within " + text_of(x.at("lone_operative_in")) + "\" while it has the Lone Operative ability)";
        }
        return s;
    }
    if (b.contains("rider")) {  // G6
        const Json& x = b.at("rider");
        const std::string rule = name_words(x.at("rule").get<std::string>());
        if (x.value("both_options", false)) return "each time it uses " + rule + ", it selects every option";
        if (x.contains("test_add")) return "each time it uses " + rule + ", add " + text_of(x.at("test_add")) + " to its test";
        if (x.value("army", false)) {  // M166 (D-172): on the rule its army uses (Psychic Terror)
            const bool add = x.contains("test_add");
            return "each time your army uses " + rule + ", " + (add ? "add " : "subtract ") +
                   text_of(x.at(add ? "test_add" : "test_subtract")) + (add ? " to" : " from") +
                   " each test it makes";
        }
        if (x.contains("test_subtract")) {
            return "each time it uses " + rule + ", subtract " + text_of(x.at("test_subtract")) + " from its test";
        }
        if (x.value("test_reroll", false)) return "each time it uses " + rule + ", it can re-roll its test";
        if (x.value("test_passed", false)) return "each time it uses " + rule + ", it automatically passes its test";
        if (x.contains("mortal_wounds_add")) {
            return "if it suffers one or more mortal wounds as a result of " + rule + ", add " +
                   text_of(x.at("mortal_wounds_add")) + " to the number of mortal wounds it suffers";
        }
    }
    if (b.contains("always_in_aura")) {  // M166 (D-172): Neuroloids
        return "it is always within " + b.at("always_in_aura").at("rule").get<std::string>() + " Range of your army";
    }
    if (b.contains("lose_rule")) return "it loses the " + b.at("lose_rule").at("rule").get<std::string>() + " ability";  // G6
    if (b.contains("overwatch")) {  // S2
        const Json& x = b.at("overwatch");
        if (x.value("forbidden", false)) return std::string("enemy units cannot use the Fire Overwatch Stratagem to shoot at it");
        return "each time it shoots with the Fire Overwatch Stratagem, its hits are scored on unmodified Hit rolls of " +
               text_of(x.at("hits_on")) + "+";
    }
    if (b.contains("secure") && b.at("secure").value("select", false)) {  // M174 (D-187, OB1): a selection
        const Json& x = b.at("secure");
        std::string w = "select one objective marker";
        if (x.contains("no_units")) w += " that no " + unit_words(x.at("no_units"), "units") + " are within range of";
        if (x.value("controlled", std::string()) == "previous_phase") {
            w += std::string(x.contains("no_units") ? " and" : " that") +
                 " this unit was controlling at the end of the previous phase";
        }
        return w + ": that objective marker is secured (14.03)";
    }
    if (b.contains("secure")) {  // O1
        return std::string("each objective marker you control that it is within range of remains under your control "
                           "until your opponent's Level of Control over it is greater than yours at the end of a phase "
                           "(14.03)");
    }
    if (b.contains("modify") && b.at("modify").value("value", std::string()) == "W") {  // G5
        return "add " + text_of(b.at("modify").at("add")) + " to the Wounds characteristic of its models";
    }
    return std::nullopt;
}

// M168 (D-174): the long tail's blocks and steps.
std::optional<std::string> m168_block_words(const Json& b) {
    if (b.contains("retaliate")) {
        const Json& r = b.at("retaliate");
        const std::string per = r.value("per", std::string("attack_allocated"));
        const std::string kind = r.contains("type") ? r.at("type").get<std::string>() + " " : std::string();
        std::string s = per == "destroys_model"   ? "each time it makes an attack that destroys an enemy " +
                                                      (r.contains("victim") ? unit_words(r.at("victim"), "model") : std::string("model")) +
                                                      ", roll one D6 for it"
                        : per == "enemy_wound_lost" ? "each time an enemy model loses a wound while its unit is within "
                                                      "Engagement Range of it, roll one D6"  // M210 (D-240, LA3)
                        : per == "model_destroyed" ? "each time a model in it is destroyed by an attack, roll one D6 for "
                                                     "the attacking unit"
                                                   : "each time a " + kind + "attack is allocated to a model in it, roll one "
                                                     "D6 for the attacking unit";
        if (r.contains("max_dice")) s += " (at most " + text_of(r.at("max_dice")) + " for each attacking unit)";
        return s + ", once those attacks have been resolved";
    }
    if (b.contains("blast")) return std::string("it is treated as containing fewer than five models for [BLAST] (24.04)");
    if (b.contains("selected_up_to")) {
        const Json& x = b.at("selected_up_to");
        return "it can be selected as your " + name_words(x.at("as").get<std::string>()) + " unit up to " + text_of(x.value("times", Json(2))) +
               " times, instead of once";
    }
    if (b.contains("deadly_demise")) {
        return std::string("that model's Deadly Demise needs no roll: its mortal wounds are inflicted as on a 6 (24.08)");
    }
    if (b.contains("tally")) {
        return "keep a tally of the enemy models destroyed by " + unit_words(b.at("tally").at("destroyed_by"), "models") +
               " during the battle";
    }
    if (b.contains("tally_cp")) {
        const Json& t = b.at("tally_cp");
        return "if the tally is " + text_of(t.at("at_least")) + " or more, you gain " + text_of(t.value("cp", Json(1))) +
               "CP and the tally is reset to 0";
    }
    if (b.contains("surge_move")) {
        return "it can make a surge move of up to " + text_of(b.at("surge_move").value("distance", Json("D6"))) + "\" (21.02)";
    }
    if (b.contains("targets_unengaged")) {  // M210 (D-240, LA3)
        return std::string("enemy units are not considered to be within Engagement Range of it when the targets of ranged "
                           "weapons are selected (04.02)");
    }
    if (b.contains("destroy_model")) {
        const Json& d = b.at("destroy_model");
        const std::string models = unit_words(d.value("models", Json::object()), "model");
        if (d.contains("dice")) {  // M210 (D-240, LA3): the dice a retaliation counted
            return "for each of those dice that is a " + text_of(d.at("on")) + "+, one " + models + " in it is destroyed";
        }
        const Json up_to = d.value("up_to", Json(1));
        std::string s = up_to == "all" ? "select one or more " + models + "s in it" : up_to == 1 ? "select one " + models + " in it"
                                                                                              : "select up to " + text_of(up_to) + " " + models + "s in it";
        if (d.contains("on")) {
            s += "; for each, roll one D6: on a " + text_of(d.at("on")) + "+, that model is destroyed";
        } else {
            s += "; it is destroyed";
        }
        if (d.contains("mortal_wounds")) s += " and the selected unit suffers " + mortal_wounds_words(d.at("mortal_wounds"));
        return s;
    }
    if (b.contains("roll") && b.at("roll").contains("options")) {
        const Json& r = b.at("roll");
        std::string s = "roll " + text_of(r.at("options")) + "D6: each result selects that option of the choice (a duplicate has "
                        "no additional effect)";
        if (r.contains("reroll_if_warlord")) {
            s += "; if " + joined(r.at("reroll_if_warlord"), " or ") + " is your WARLORD, you can re-roll one or more of them";
        }
        return s;
    }
    if (b.contains("heal") && b.at("heal").value("dice", Json()) == "counted") {
        const Json& h = b.at("heal");
        std::string s = "for each of those dice that is a " + text_of(h.at("on")) + "+, it regains 1 lost wound";
        if (h.contains("max")) s += " (to a maximum of " + text_of(h.at("max")) + " wounds)";
        return s + " (app 02.02.04)";
    }
    if (b.contains("select") && b.at("select").is_string()) return std::string("that unit is selected");
    if (b.contains("modify") && b.at("modify").contains("rule") && b.at("modify").contains("add")) {
        const Json& m = b.at("modify");
        return "add " + text_of(m.at("add")) + "\" to its " + m.at("rule").get<std::string>() + " range";
    }
    return std::nullopt;
}

// M168b (D-175): a datasheet file's name in words ("data/units/tyranids/spore_mines_biovore.json" -> "Spore Mines
// Biovore").
std::string datasheet_words(const std::string& path) {
    std::string stem = path.substr(path.find_last_of('/') + 1);
    stem = stem.substr(0, stem.find('.'));
    std::string out;
    bool start = true;
    for (const char c : stem) {
        if (c == '_') {
            out += ' ';
            start = true;
            continue;
        }
        out += start ? static_cast<char>(std::toupper(static_cast<unsigned char>(c))) : c;
        start = false;
    }
    return out;
}

// M168b (D-175): the long tail's blocks and steps, part 2.
std::optional<std::string> m168b_block_words(const Json& b) {
    if (b.contains("if_test")) return std::nullopt;  // the gate's words first (rule_block_words)
    if (b.contains("close_quarters") && !b.at("close_quarters").contains("weapons")) {  // M209 (D-239, F1)
        return std::string("its ranged attacks take no penalty to their hit rolls for being within Engagement Range of "
                           "enemy units");
    }
    if (b.contains("close_quarters")) {
        const Json& x = b.at("close_quarters");
        std::string s = "when making ranged attacks with its " + joined(x.at("weapons"), " or ") +
                        ", it can target enemy units within Engagement Range of it (if no other friendly unit is within "
                        "Engagement Range of that enemy unit)";
        if (x.value("no_hit_penalty", false)) {
            s += "; its ranged attacks take no penalty to their hit rolls for being within Engagement Range of enemy units";
        }
        return s;
    }
    if (b.contains("use_datasheet")) {
        const Json& x = b.at("use_datasheet");
        return "if, at any point, it contains no " + joined(x.at("unless_types"), " or ") + " models, it uses the " +
               datasheet_words(x.at("datasheet").get<std::string>()) + " datasheet";
    }
    if (b.contains("set_back_up")) {
        return "the first time it is destroyed, roll one D6 at the end of the phase: on a " +
               text_of(b.at("set_back_up").at("on")) + "+, set it back up on the battlefield as close as possible to where "
               "it was destroyed and not within Engagement Range of any enemy models, with " +
               (b.at("set_back_up").contains("wounds")  // M176 (D-192, F4)
                    ? text_of(b.at("set_back_up").at("wounds")) + " wounds remaining"
                    : std::string("its full wounds remaining"));
    }
    if (b.contains("surge_options")) {
        return std::string("it can end that surge move as close as possible to the closest objective marker instead of the "
                           "closest enemy unit");
    }
    if (b.contains("start_in_reserves")) {
        // M181d (D-203): {} counts toward the limits (Drop Pod Assault), "uncounted" doesn't (Aerial Seeding)
        if (!b.at("start_in_reserves").contains("uncounted")) return std::string("it must start the battle in Reserves");
        return std::string("it must start the battle in Reserves; neither it nor any unit embarked within it counts "
                           "towards the limits on Reserves units");
    }
    if (b.contains("arrival_disembark")) {
        const Json& x = b.at("arrival_disembark");
        std::string s = "units embarked within it must disembark as soon as it is set up on the battlefield, set up more "
                        "than " + text_of(x.at("more_than_in")) + "\" away from all enemy models";
        if (x.value("no_embark", false)) s += "; once it has been set up on the battlefield, no units can embark within it";
        return s;
    }
    // M173 (D-180): the Combat Doctrines' passive parts.
    if (b.contains("doctrine_active")) {
        const Json& n = b.at("doctrine_active");
        return "the " + doctrine_names(n, "and") + (n.size() > 1 ? " Doctrines are" : " Doctrine is") +
               " active for it in addition to any other combat doctrine";
    }
    if (b.contains("doctrine_never")) {
        const Json& n = b.at("doctrine_never");
        return "the " + doctrine_names(n, "and") + (n.size() > 1 ? " Doctrines" : " Doctrine") + " cannot be active for it";
    }
    if (b.contains("doctrine_extra")) {
        const Json& x = b.at("doctrine_extra");
        if (x.value("one_of", false)) {
            return "you can select the " + doctrine_names(x.at("doctrines"), "or") + " Doctrine one additional time per battle";
        }
        const Json& n = x.at("doctrines");
        return "you can select the " + doctrine_names(n, "and") + (n.size() > 1 ? " Doctrines each" : " Doctrine") +
               " one additional time per battle";
    }
    if (b.contains("marker_removal")) {
        const Json& x = b.at("marker_removal");
        std::string enemy = "an enemy model";
        if (x.contains("not_keywords")) enemy += " (not " + joined(x.at("not_keywords"), " or ") + ")";
        if (x.contains("at")) {  // M207 (D-237): at the end of every phase
            return "at the end of every phase, if " + enemy + " is within " + text_of(x.at("within_in")) + "\" of one of your " +
                   x.at("name").get<std::string>() + "s, that token is removed from the battlefield";
        }
        return "if " + enemy + " ends any kind of move within " + text_of(x.at("within_in")) + "\" of one of your " +
               x.at("name").get<std::string>() + "s, that marker is removed from the battlefield";
    }
    if (b.contains("set_up") && b.at("set_up").contains("marker")) {
        const Json& m = b.at("set_up").at("marker");
        return "in the Reinforcements step of your Movement phase, when you set up a unit from Reserves, you can set it up "
               "wholly within " + text_of(m.at("wholly_within_in")) + "\" of one of your " + m.at("name").get<std::string>() +
               "s and more than " + text_of(m.at("more_than_in")) + "\" horizontally away from all enemy units";
    }
    if (b.contains("hand_written")) {
        const std::string name = b.at("hand_written").get<std::string>();
        if (name == "fortification") {
            return std::string("while an enemy unit is only within Engagement Range of Fortifications from your army, it "
                               "can be targeted by ranged attacks, each such attack not made with a Pistol subtracting 1 "
                               "from its hit roll; its models take no Desperate Escape tests for Falling Back while "
                               "Battle-shocked, except those that will move over enemy models");
        }
        if (name == "malign_cover") {
            return std::string("each time a ranged attack is allocated to a model from your army that is not fully "
                               "visible to every model in the attacking unit because of this Fortification, that model has "
                               "the benefit of cover against that attack (13.08)");
        }
        if (name == "selfless_protector") {  // M181 (D-198, F7)
            return std::string("each time a ranged attack is allocated to an IMPERIAL KNIGHTS model from your army, if "
                               "that model is not fully visible to every model in the attacking unit because of this "
                               "model, that model has the benefit of cover (13.08) and a 4+ invulnerable save against "
                               "that attack");
        }
        if (name == "mortal_thralls") {
            return std::string("while your thralls unit is on the battlefield, each time your opponent would make a wound "
                               "roll for an attack that targets your unit, if your thralls unit is visible to the attacking "
                               "model and an eligible target for that attack, no roll is made: your thralls unit suffers "
                               "mortal wounds equal to that attack's Damage characteristic");
        }
    }
    if (b.contains("destroy_model") && b.at("destroy_model").value("units", Json()) == "selected") {
        const Json& d = b.at("destroy_model");
        std::string s = "one " + unit_words(d.value("models", Json::object()), "model") + " in the selected unit is destroyed";
        if (d.value("silent", false)) s += " (ignoring any rules that are triggered when a model is destroyed)";
        return s;
    }
    if (b.contains("place_unit")) {
        const Json& x = b.at("place_unit");
        std::string s;
        if (x.contains("datasheet")) {
            const Json models = x.value("models", Json());
            const std::string count = models == "per_model" ? "1 model for each model in this unit"
                                      : models.is_null()    ? std::string("its full models")
                                                            : text_of(models) + (models == 1 ? " model" : " models");
            s = "add a new " + upper(datasheet_words(x.at("datasheet").get<std::string>())) + " unit of " + count +
                " to your army and set it up";
        } else if (x.contains("copy")) {
            s = "add a new unit to your army identical to that destroyed unit, at its Starting Strength (any destroyed "
                "CHARACTER units attached to it are not returned)";
        } else if (x.value("again", false)) {
            s = "remove it from the battlefield and set it up again";
        } else {
            s = "set it up on the battlefield";
        }
        if (x.value("reserves", false)) return s + ", in Strategic Reserves";
        std::string where;
        if (x.value("at_destroyed", false)) {
            where = " as close as possible to where that model was destroyed (within Engagement Range only of the units "
                    "it was within Engagement Range of)";
        }
        if (x.contains("within_in")) where += " within " + text_of(x.at("within_in")) + "\" of this model";
        if (x.contains("wholly_within_in")) {
            where += " wholly within " + text_of(x.at("wholly_within_in")) + "\" of this " +
                     (x.value("of", std::string("unit")) == "model" ? "model" : "unit");
        }
        if (x.contains("marker")) {
            const Json& m = x.at("marker");
            where += " wholly within " + text_of(m.at("wholly_within_in")) + "\" of " +
                     (m.value("other", false) ? "another " : "one of your ") + m.at("name").get<std::string>() +
                     (m.value("other", false) ? " you placed" : "s");
        }
        if (x.contains("more_than_in")) {
            where += std::string(where.empty() ? " anywhere on the battlefield" : " and") + " more than " +
                     text_of(x.at("more_than_in")) + "\" horizontally away from all enemy units";
        }
        if (x.value("engage", std::string()) == "trigger") {
            where += " (it can be set up within Engagement Range of the destroyed model's unit, but of no other enemy unit)";
        }
        if (x.value("engage", std::string()) == "selected") {  // M181b (D-199, F4)
            where += " within Engagement Range of the selected unit (and of no other enemy unit)";
        }
        s += where;
        if (x.value("attach", false)) s += "; it attaches to that unit as its Leader (19.01)";
        return s;
    }
    if (b.contains("place_marker") && b.at("place_marker").value("anywhere", false)) {  // M174 (D-187, TK1)
        const Json& x = b.at("place_marker");
        if (x.value("replaces", false)) {  // M210 (D-240, LA4)
            const std::string name = x.at("name").get<std::string>();
            return "if it has no " + name + " on the battlefield, place one for it anywhere on the battlefield; otherwise "
                   "move its " + name + " to anywhere else on the battlefield";
        }
        return "set up one " + x.at("name").get<std::string>() + (x.value("own", false) ? " for this unit" : "") +
               " anywhere on the battlefield" +
               (x.value("outside_opponent_zone", false) ? " that is not in your opponent's deployment zone" : "");
    }
    if (b.contains("place_marker")) {
        const Json& x = b.at("place_marker");
        return "place a circular " + text_of(x.at("diameter_mm")) + "mm " + x.at("name").get<std::string>() +
               " anywhere on the battlefield within " + text_of(x.at("within_in")) + "\" of that unit and more than " +
               text_of(x.at("more_than_in")) + "\" horizontally away from all enemy units";
    }
    if (b.contains("detonate")) {
        const Json& x = b.at("detonate");
        std::string s = "for each model in it within " + text_of(x.at("within_in")) +
                        "\" of one or more enemy units, select one of those units: that model is destroyed, then roll one "
                        "D6: ";
        bool first = true;
        for (const Json& row : x.at("table")) {
            const int from = row.at("from").get<int>();
            const int to = row.at("to").get<int>();
            const std::string n = text_of(row.at("mortal_wounds"));
            s += std::string(first ? "" : "; ") + "on a " +
                 (from == to ? std::to_string(from) : std::to_string(from) + "-" + std::to_string(to)) + ", that unit suffers " +
                 n + (n == "1" ? " mortal wound" : " mortal wounds");
            first = false;
        }
        return s;
    }
    if (b.contains("add_models")) {
        const Json& x = b.at("add_models");
        std::string s = "if it is not destroyed, once the attacking unit has finished making its attacks, roll one D6 for "
                        "that model: on a " + text_of(x.at("on")) + "+, ";
        bool first = true;
        for (const Json& row : x.at("rows")) {
            const int n = row.at("count").get<int>();
            s += std::string(first ? "" : "; ") + "if it was a " + row.at("type").get<std::string>() + ", add " +
                 (n == 1 ? std::string("one ") : std::to_string(n) + " ") + row.at("add").get<std::string>() +
                 (n == 1 ? " model" : " models") + " to it";
            first = false;
        }
        return s;
    }
    if (b.contains("shoot")) {
        return std::string("it can shoot as if it were your Shooting phase, but only at that enemy unit (if it is an "
                           "eligible target)");
    }
    if (b.contains("charge")) {
        return std::string("it can declare a charge as if it were your Charge phase, selecting only that enemy unit as its "
                           "target (if it is an eligible target); it receives no Charge bonus this turn");
    }
    if (b.contains("cancel_attacks")) return std::string("it makes no attacks with its ranged weapons");
    if (b.contains("drop_attacks")) return std::string("that enemy unit cannot target this model this phase");
    if (b.contains("deny_arrival")) {
        const Json& d = b.at("deny_arrival");
        if (d.is_object()) return "roll one D6: on a " + text_of(d.at("on")) + "+, that enemy unit cannot arrive on the battlefield this turn";
        return std::string("that enemy unit cannot arrive on the battlefield this turn");
    }
    if (b.contains("mortal_wounds") && b.at("mortal_wounds").value("dice", Json()) == "counted") {
        return std::string("your thralls unit suffers mortal wounds equal to the Damage characteristics of the attacks whose "
                           "wound rolls were not made");
    }
    if (b.contains("copy_abilities")) {
        return std::string("replace its datasheet abilities with the datasheet abilities of the selected unit's CHARACTER");
    }
    if (b.contains("doctrine") && b.at("doctrine").is_object()) {  // M173 (D-180): the doctrine step
        const Json& d = b.at("doctrine");
        const Json units = d.value("units", Json("subject"));
        const std::string whom = units == "subject" ? "this unit" : units == "trigger" ? "that unit"
                                 : units == "selected"                ? "the selected units"
                                                                      : "each " + unit_words(units);
        const std::string also = d.value("in_addition", false) ? " in addition to any other combat doctrine" : "";
        if (d.value("copy", false)) return "the combat doctrine that rule made active is active for " + whom + also;
        if (d.value("all", false)) {
            return (d.contains("doctrines") ? "the " + doctrine_names(d.at("doctrines"), "and") + " Doctrines" : std::string("every combat doctrine")) +
                   " are active for " + whom + also;
        }
        if (!d.value("select", false) && d.contains("doctrines") && d.at("doctrines").size() == 1) {
            return "the " + doctrine_name(d.at("doctrines").front().get<std::string>()) + " is active for " + whom + also;
        }
        std::string s = d.value("select", false) ? "select one combat doctrine" : "one combat doctrine";
        if (d.contains("doctrines")) s += " (" + doctrine_names(d.at("doctrines"), "or") + ")";
        s += " to be active for " + whom + also;
        if (d.value("select", false)) s += " (each combat doctrine is selected once per battle, unless a rule allows more)";
        return s;
    }
    return std::nullopt;
}

// M174b (D-189): moves, transports, actions and weapons (MV1-MV5, TP1-TP2, AC1, WA1-WA5, RR1, ST1-ST2).
std::optional<std::string> m174b_block_words(const Json& b) {
    if (b.contains("consolidation") && b.at("consolidation").value("objective_mode", false)) {  // MV4
        return std::string("it can select the objective consolidation mode even if it could end its consolidation move "
                           "engaged (12.08)");
    }
    if (b.contains("surge_options") && b.at("surge_options").contains("objective") &&
        b.at("surge_options").at("objective") == "instead") {  // MV1
        return std::string("instead of selecting a surge target, it can select the closest objective marker: each model "
                           "that moves must end its surge move closer to that objective marker");
    }
    if (b.contains("ineligible") && (b.at("ineligible").contains("embark") || b.at("ineligible").contains("fall_back"))) {
        const Json& x = b.at("ineligible");  // MV2, MV5
        std::vector<std::string> what;
        if (x.value("shoot", false)) what.push_back("shoot");
        if (x.value("charge", false)) what.push_back("declare a charge");
        if (x.value("embark", false)) what.push_back("embark within a TRANSPORT");
        std::string s = what.empty() ? std::string() : "it is not eligible to " + what.front();
        for (std::size_t i = 1; i < what.size(); ++i) s += (i + 1 == what.size() ? " or to " : ", to ") + what[i];
        if (x.value("fall_back", false)) s += std::string(s.empty() ? "" : "; ") + "it cannot make a fall-back move";
        return s;
    }
    if (b.contains("eligible") && (b.at("eligible").contains("action") ||
                                   (b.at("eligible").contains("shoot") &&
                                    std::find(b.at("eligible").at("shoot").begin(), b.at("eligible").at("shoot").end(),
                                              Json("action")) != b.at("eligible").at("shoot").end()))) {
        const Json& e = b.at("eligible");  // AC1
        std::string s;
        if (e.contains("action")) {
            std::string what;
            for (const Json& a : e.at("action")) {
                const std::string x = a.get<std::string>();
                const std::string name = x == "advanced" ? "an Advance move made this turn"
                                         : x == "fell_back" ? "a Fall Back move made this turn"
                                         : x == "engaged" ? "being engaged" : "being battle-shocked";
                what += (what.empty() ? "" : " or ") + name;
            }
            s = what + " does not prevent it from being eligible to start an action";
        }
        if (e.contains("shoot")) {
            for (const Json& a : e.at("shoot")) {
                const std::string x = a.get<std::string>();
                const std::string name = x == "action" ? "starting an action" : x == "advanced" ? "Advancing" : "Falling Back";
                s += std::string(s.empty() ? "" : "; ") + name + " does not prevent it from being eligible to shoot";
            }
        }
        if (e.contains("charge")) s += std::string(s.empty() ? "" : "; ") + "it can also declare a charge after moving";
        return s;
    }
    if (b.contains("arrival_disembark") && b.at("arrival_disembark").value("assault", false)) {  // TP1
        return std::string("when it is set up, the units embarked within it must make an assault disembark move (app "
                           "18.06): they can still declare a charge this turn");
    }
    if (b.contains("disembark_within")) {  // TP1
        return std::string("while making that move, each of its models can be set up within the set-up distance of that "
                           "TRANSPORT instead of wholly within it");
    }
    if (b.contains("disembark_mode")) {  // TP1
        const Json& x = b.at("disembark_mode");
        if (x.value("mode", std::string()) == "assault") {
            return std::string("each unit that disembarks from it after it made a Normal move can make an assault "
                               "disembark move (app 18.06): it can still declare a charge this turn");
        }
        return std::string("each unit that disembarks from it after it made an Advance move can make a shock disembark "
                           "move (app 18.07)");
    }
    if (b.contains("no_embark")) return std::string("units cannot embark within it");  // TP2
    if (b.contains("transport_spaces")) {  // TP2
        const Json& x = b.at("transport_spaces");
        const int n = x.at("spaces").get<int>();
        return "each " + unit_words(x.at("models"), "model") + " takes up " +
               (n == 0 ? std::string("no") : std::to_string(n)) + (n == 1 ? " space" : " spaces") +
               " of a TRANSPORT's capacity";
    }
    if (b.contains("embark_as_bodyguard")) {  // TP2
        // M211b (D-244): a leader's (19.01) and a joined Loyal Protector's (D-240), which leads nothing.
        return std::string("while this model is part of an Attached unit, it can embark within any TRANSPORT that its "
                           "Bodyguard unit can embark within");
    }
    if (b.contains("remove")) {  // WA1
        const Json& x = b.at("remove");
        return weapons_words(x.value("attacks", Json::object())) + " do not have [" +
               upper(x.at("weapon_ability").get<std::string>()) + "]";
    }
    if (b.contains("rapid_fire")) {  // WA1
        return weapons_words(b.at("rapid_fire").value("attacks", Json::object())) +
               ": their [RAPID FIRE] attacks benefit from [RAPID FIRE] when targeting units up to that attack's maximum "
               "range";
    }
    if (b.contains("weapon")) {  // WA4
        return "this model has the following weapon: " + b.at("weapon").at("name").get<std::string>();
    }
    if (b.contains("no_stratagems")) {  // ST1
        const Json& x = b.at("no_stratagems");
        if (x.value("all", false)) return std::string("it cannot be targeted by its controlling player's stratagems");
        std::vector<std::string> names;
        for (const Json& n : x.value("core", Json::array())) names.push_back(stratagem_words(n.get<std::string>()));
        for (std::size_t i = 0; i < x.value("wahapedia", Json::array()).size(); ++i) names.push_back("a named stratagem");
        std::string list;
        for (std::size_t i = 0; i < names.size(); ++i) list += (i == 0 ? "" : i + 1 == names.size() ? " or " : ", ") + names[i];
        return "it cannot be targeted with " + list;
    }
    if (b.contains("explosives")) {  // ST2
        return "when it is selected as the target of the Explosives stratagem, it can target an enemy unit visible to "
               "and within " + text_of(b.at("explosives").at("range_in")) + "\" of it that is not engaged with any unit "
               "from your army, instead of one within 8\"";
    }
    if (b.contains("modify") && (b.at("modify").value("value", std::string()) == "R" ||
                                 b.at("modify").value("value", std::string()) == "hazard")) {
        const Json& m = b.at("modify");  // WA3, RR1
        const bool range = m.at("value") == "R";
        const std::string n = m.contains("add") ? "+" + text_of(m.at("add")) : "-" + text_of(m.at("subtract"));
        const std::string whose = weapons_words(m.value("attacks", Json::object()));
        if (range) return whose + " have " + n + "\" Range";
        return n + " to hazard rolls made for " + whose;
    }
    // Steps: a rule's embark and disembark (TP1), its shooting as snap or normal shooting (ST2).
    if (b.contains("embark") && b.at("embark").value("selected", false)) {  // M181b (D-199, F1)
        return std::string("the selected unit embarks within this TRANSPORT") +
               (b.at("embark").value("new_charge_targets", false)
                    ? "; that enemy unit then selects new targets for its charge (11.04)"
                    : "");
    }
    if (b.contains("embark")) {
        return "it embarks within a friendly TRANSPORT it is wholly within " +
               text_of(b.at("embark").at("wholly_within_in")) + "\" of and eligible to embark within";
    }
    if (b.contains("disembark") && b.at("disembark").is_object()) {  // M208 (D-238): Airborne Insertion
        return "each unit embarked within this TRANSPORT can make a disembark move (18.04), one after the other";
    }
    if (b.contains("disembark")) return std::string("it can make a disembark move (18.04)");
    if (b.contains("shoot") && b.at("shoot").is_object() && b.at("shoot").contains("as")) {
        const Json& x = b.at("shoot");
        if (x.at("as") == "normal") {
            return std::string("it can shoot using normal shooting, but only at that enemy unit (if it is an eligible "
                               "target)");
        }
        std::string s = "it can shoot using snap shooting";
        if (x.contains("normal_if")) {
            std::string st = state_words(x.at("normal_if"));
            if (st.rfind(" that ", 0) == 0) st = st.substr(6);
            s += " (or normal shooting if it " + st + ")";
        }
        return s + ", but only at that enemy unit (if it is an eligible target)";
    }
    return std::nullopt;
}

// M188 (D-214): an activation's change (RP2), an activate step (RP1, RP3) and a model selected (SM1).
std::optional<std::string> m188_block_words(const Json& b) {
    // A gate's words first (rule_block_words).
    if (b.contains("if_test") || b.contains("if") || b.contains("unless")) return std::nullopt;
    if (b.contains("on_activation")) {
        const Json& x = b.at("on_activation");
        const std::string each = "each time its " + x.at("name").get<std::string>() + " activate, ";
        if (x.contains("heal")) return each + "it heals an additional " + text_of(x.at("heal")) + " wounds";
        if (x.contains("add")) {
            const int n = x.at("add").get<int>();
            return each + "add " + std::to_string(n) + " to the wounds it heals (" + std::to_string(n) + " additional wound" +
                   (n == 1 ? "" : "s") + ")";
        }
        return each + "you can re-roll the dice to see how many wounds it heals";
    }
    if (b.contains("activate")) {
        const Json& x = b.at("activate");
        const std::string name = x.is_string() ? x.get<std::string>() : x.at("name").get<std::string>();
        std::string s = x.is_object() && x.value("units", std::string()) == "selected"
                            ? "each selected unit's " + name + " activate (each unit with that ability)"
                            : "its " + name + " activate";
        if (x.is_object() && x.contains("add")) {
            const std::string n = text_of(x.at("add"));
            s += x.contains("add_if") ? "; if it is " + a_unit(unit_words(x.at("add_if"))) + ", it heals " + n +
                                            " additional wound" + (n == "1" ? "" : "s")
                                      : "; it heals " + n + " additional wound" + (n == "1" ? "" : "s");
        }
        return s;
    }
    if (b.contains("select_model")) {
        const Json& x = b.at("select_model");
        std::string s = "select one " + unit_words(x.at("units"), "model") + " within " + text_of(x.at("within_in")) +
                        "\" of " + (x.contains("from") ? a_unit(unit_words(x.at("from"), "model")) + " in this unit"
                                                       : std::string("this model"));
        if (x.value("lost_wounds", false)) s += " that has lost wounds";
        return s;
    }
    return std::nullopt;
}

// M203 (D-233): the blocks and steps of its forms.
std::optional<std::string> m203_block_words(const Json& b) {
    if (b.contains("if_test")) return std::nullopt;  // the gate's words first (rule_block_words)
    if (b.contains("modify") && b.at("modify").contains("instead_of")) {  // MD1
        Json rest = b;
        rest.at("modify").erase("instead_of");
        return block_words(rest) + " while it is Battle-shocked, instead of its OC being 0 (01.07)";
    }
    if (b.contains("grant") && b.at("grant").contains("rule")) {  // GR1
        return "its models have the " + b.at("grant").at("rule").get<std::string>() + " ability";
    }
    if (b.contains("close_quarters") && (b.at("close_quarters").value("weapons", Json()) == "all" ||
                                         b.at("close_quarters").contains("abilities") ||
                                         b.at("close_quarters").value("no_hit_penalty", Json()).is_object())) {  // AT4
        const Json& x = b.at("close_quarters");
        std::string weapons = "its " + joined(x.value("weapons", Json::array()), " or ");
        if (x.value("weapons", Json()) == "all") weapons = "its ranged weapons";
        if (x.contains("abilities")) {
            std::string list;
            for (const Json& a : x.at("abilities")) list += (list.empty() ? "[" : "]/[") + upper(a.get<std::string>());
            weapons = "its " + list + "] weapons";
        }
        std::string s = "when making ranged attacks with " + weapons +
                        ", it can target enemy units within Engagement Range of it (if no other friendly unit is within "
                        "Engagement Range of that enemy unit)";
        const Json& p = x.value("no_hit_penalty", Json(false));
        if (p == true || p.is_object()) {
            s += "; its ranged attacks take no penalty to their hit rolls for being within Engagement Range of enemy units";
        }
        if (p.is_object()) {
            std::string list;
            for (const Json& a : p.at("except")) list += (list.empty() ? "[" : "]/[") + upper(a.get<std::string>());
            s += " (except its " + list + "] weapons')";
        }
        return s;
    }
    if (b.contains("screen")) {  // CV1
        const Json& x = b.at("screen");
        const std::string models = x.contains("models") ? unit_words(x.at("models"), "models") : std::string("models");
        const std::string gives = "the benefit of cover";
        if (x.value("self", false)) return "it has " + gives + " against ranged attacks (as 15.10)";
        return x.value("per_model", false)
                   ? "each time a ranged attack targets another friendly unit whose " + models + " are each not fully "
                     "visible to an attacking model past this unit's models, that unit has " + gives + " against it"
                   : "each time a ranged attack targets another friendly unit one or more of whose " + models +
                         " is not fully visible to the attacking model past this unit's models, that unit has " + gives +
                         " against it";
    }
    if (b.contains("half_range")) {  // AT3
        return "the targets of " + weapons_words(b.at("half_range").value("attacks", Json::object())) +
               " are always within half range of them";
    }
    if (b.contains("only_target")) {  // ST3
        const Json& x = b.at("only_target");
        const std::string kind = x.contains("type") ? x.at("type").get<std::string>() + " " : std::string();
        return "its models can only target your " + name_words(x.at("selected").get<std::string>()) + " unit with " + kind +
               "attacks" + (x.value("if_eligible", false) ? " (while it is an eligible target)" : "");
    }
    if (b.contains("shocked_target")) return std::string("you can target it with Stratagems while it is Battle-shocked");
    if (b.contains("shoot") && b.at("shoot").is_object() && b.at("shoot").contains("at")) {  // ST3
        const Json& x = b.at("shoot");
        std::string who = "it";
        if (x.contains("models")) who = "its " + unit_words(x.at("models"), "models");
        std::string with;
        if (x.contains("weapons")) with = " with its " + joined(x.at("weapons"), " or ") + " alone";
        const std::string at = x.at("at") == "selected" ? ", but only at the selected unit (if it is an eligible target)"
                               : x.at("at") == "any"    ? " at any eligible target"
                                                        : ", but only at that enemy unit (if it is an eligible target)";
        // M174b (D-189 section 6): snap or normal shooting, and when a unit can use normal shooting (Codex on PR 204).
        std::string how = " can shoot as if it were your Shooting phase";
        if (x.contains("hits_on_sixes")) {  // M207 (D-237): Counterstrategist
            return who + how + at + "; only an unmodified Hit roll of 6 scores a hit";
        }
        if (x.contains("as")) {
            how = x.at("as") == "normal" ? " can shoot using normal shooting" : " can shoot using snap shooting";
            if (x.at("as") != "normal" && x.contains("normal_if")) {
                std::string st = state_words(x.at("normal_if"));
                if (st.rfind(" that ", 0) == 0) st = st.substr(6);
                how += " (or normal shooting if it " + st + ")";
            }
        }
        return who + how + with + at;
    }
    if (b.contains("redeploy") && b.at("redeploy").value("other", false)) {  // CN5
        Json rest = b;
        rest.at("redeploy").erase("other");
        if (rest.at("redeploy").contains("units")) rest.at("redeploy").at("units")["other"] = true;
        return block_words(rest);
    }
    return std::nullopt;
}

// M202 (D-232): Orders' blocks (OR2-OR4) and the issue_order step.
std::string orders_words(const Json& names, const std::string& joiner) {
    return "the " + joined(names, joiner) + (names.size() > 1 ? " Orders" : " Order");
}
// M211b (D-244): "Vox-relay Beacon tokens" (a name that says token once), "Tunnel Markers".
std::string marker_words(const std::string& name) {
    const auto ends = [&name](const std::string& w) {
        return name.size() >= w.size() && name.compare(name.size() - w.size(), w.size(), w) == 0;
    };
    return ends("oken") || ends("arker") ? name + "s" : name + " tokens";
}
std::string order_count_words(int n) { return std::to_string(n) + (n == 1 ? " Order" : " Orders"); }

std::optional<std::string> order_block_words(const Json& b) {
    if (b.contains("order_allowance")) {
        const Json& a = b.at("order_allowance");
        std::string s = "it can issue " + order_count_words(a.at("count").get<int>()) + " each battle round, each to " +
                        a_unit(unit_words(a.at("units"))) + " from your army within 6\" of it that is not Battle-shocked";
        if (a.contains("only")) s += " (only " + orders_words(a.at("only"), " or ") + ")";
        return s;
    }
    if (b.contains("order_count")) {
        const Json& c = b.at("order_count");
        return "it can issue " + std::to_string(c.at("add").get<int>()) + " additional " +
               (c.at("add").get<int>() == 1 ? "Order" : "Orders") +
               (c.value("command_phase", false) ? " in your Command phase" : " each battle round");
    }
    if (b.contains("order_range")) {
        const Json& r = b.at("order_range");
        std::string s;
        if (r.value("one_officer", false)) {  // M209 (D-239, F4): Mobile Command Vehicle, the TRANSPORT's own
            s = "one OFFICER model embarked within this TRANSPORT can issue Orders, measured from this TRANSPORT,";
        } else if (r.value("embarked", false)) {
            s = "while it is embarked within a TRANSPORT, it can issue Orders, measured from that TRANSPORT's models";
        } else if (r.contains("marker")) {
            s = "it can issue Orders to " + unit_words(r.at("units"), "units") + " within " + text_of(r.at("within_in")) +
                "\" of one of your " + marker_words(r.at("marker").get<std::string>());
        } else if (r.value("regardless", false)) {
            s = "it can issue Orders to " + unit_words(r.at("units"), "units") + " regardless of range";
        } else {
            s = (r.value("next", false) ? std::string("the next Order it issues can be issued to a unit within ")
                                        : std::string("it can issue Orders to units within ")) +
                text_of(r.at("in")) + "\" of it";
        }
        if (r.contains("orders")) s += " (" + orders_words(r.at("orders"), " or ") + " alone)";  // M207 (D-237)
        return s + (r.value("command_phase", false) ? " in your Command phase" : "");
    }
    if (b.contains("order_eligible")) {
        const Json& e = b.at("order_eligible");
        if (e.contains("units") && e.contains("orders")) {
            return "it can issue " + orders_words(e.at("orders"), " and ") + " to " + unit_words(e.at("units"), "units") +
                   " as well";
        }
        if (e.contains("units")) return "it can also issue Orders to " + unit_words(e.at("units"), "units");
        return "it can also issue " + orders_words(e.at("orders"), " and ");
    }
    if (b.contains("order_also")) {
        const Json& a = b.at("order_also");
        std::string s = "after it issues " + (a.contains("orders") ? orders_words(a.at("orders"), " or ") : std::string("an Order"));
        if (a.value("own_unit", false)) s += " to its own unit";
        if (a.contains("if_to")) s += " to " + a_unit(unit_words(a.at("if_to")));
        if (a.value("first_in_phase", false)) s += ", if it is the first Order issued by a unit from your army this Command phase";
        Json units = a.at("units");
        const Json within = units.value("within_in", Json());
        units.erase("within_in");
        // M211b (D-244): its player picks them ("you can select up to two other units"), but for every unit.
        const bool one = a.value("every", false) || text_of(a.value("up_to", Json(0))) == "1";
        s += (a.value("every", false)   ? std::string(", that Order is also issued to every other ")
              : a.value("any", false)   ? std::string(", it can also issue that Order to any number of other ")
              : one                     ? std::string(", it can also issue that Order to 1 other ")
                                        : ", it can also issue that Order to up to " + text_of(a.at("up_to")) + " other ") +
             unit_words(units, one ? "unit" : "units");
        if (!within.is_null()) s += " within " + text_of(within) + "\" of that unit";
        if (a.value("regardless", false)) s += ", regardless of range";
        if (a.contains("eligible")) s += ", whether or not it can issue Orders to them";  // M207 (D-237)
        if (a.value("next", false)) s += " (the next time only)";
        return s;
    }
    if (b.contains("orders_at_once")) {
        return "it can be affected by up to " + text_of(b.at("orders_at_once")) + " different Orders at the same time";
    }
    if (b.contains("order_lasting")) {
        if (b.at("order_lasting").value("battle", false)) return std::string("Orders issued to it affect it until the battle ends");
        return std::string("Orders issued to it do not cease to affect it if it becomes Battle-shocked");
    }
    if (b.contains("order_with")) {
        return "each time it is issued an Order, it is also affected by the " + b.at("order_with").get<std::string>() + " Order";
    }
    if (b.contains("share_orders")) {
        return std::string("each of those units is also affected by every Order that affects the others");
    }
    if (b.contains("issue_order")) {
        const Json& i = b.at("issue_order");
        if (i.value("by", std::string()) == "unit") {
            return std::string("select one Order to affect this unit") +
                   (i.value("in_addition", false) ? " in addition to any other Order affecting it" : "") +
                   ", until the start of your next Command phase";  // M211b (D-244): an Order's own lifetime (OR1)
        }
        const int up_to = i.value("up_to", 0);
        std::string s = "its OFFICER models can issue " + (up_to > 0 ? order_count_words(up_to) : std::string("Orders"));
        if (i.value("to", std::string()) == "trigger") s += " to that unit, regardless of range";
        if (i.value("uncounted", false)) s += " (not counted against the number of Orders they can issue)";
        return s;
    }
    return std::nullopt;
}

// M204 (D-234): death, transports and rolls (SD1, DD1, FD1, EM1, AR1, RS1): the forms' new keys in words.
std::optional<std::string> m204_block_words(const Json& b) {
    // A gate's words first (rule_block_words).
    if (b.contains("if_test") || b.contains("if") || b.contains("unless")) return std::nullopt;
    if (b.contains("deadly_demise") && b.at("deadly_demise").contains("on")) {  // DD1
        const Json& d = b.at("deadly_demise");
        std::string s = d.contains("weapons")
                            ? "each time an attack made with its " + joined(d.at("weapons"), " or ") +
                                  " destroys an enemy model, that model's Deadly Demise"
                            : std::string("its models' Deadly Demise");
        s += " inflicts its mortal wounds on a " + text_of(d.at("on")) + "+ instead of a 6 (24.08)";
        for (const Json& m : d.value("modifiers", Json::array())) {
            s += "; add " + text_of(m.at("add")) + " to that roll for a " + unit_words(m.at("if"));
        }
        return s;
    }
    if (b.contains("shoot_on_death")) {  // SD1
        const Json& x = b.at("shoot_on_death");
        std::string s = "each time a model in it is destroyed by an enemy unit's attacks";
        if (x.contains("phase")) s += " in your opponent's Shooting phase";
        s += ", roll one D6: on a " + text_of(x.at("on")) + "+, do not remove it from play: once the attacking unit has "
             "finished making its attacks, it can shoot";
        if (x.contains("as")) s += " using normal shooting";
        if (x.contains("at")) s += ", only at that attacking unit";
        return s + ", and is then removed from play";
    }
    if (b.contains("set_back_up") && b.at("set_back_up").value("wounds", Json()).is_string()) {
        return "when it is destroyed, roll one D6 at the end of the phase: on a " + text_of(b.at("set_back_up").at("on")) +
               "+, set it back up on the battlefield as close as possible to where it was destroyed and not within "
               "Engagement Range of any enemy units, with " + text_of(b.at("set_back_up").at("wounds")) +
               " wounds remaining";
    }
    if (b.contains("transport_spaces") &&
        (b.at("transport_spaces").contains("firing_deck") || b.at("transport_spaces").contains("as_keywords") ||
         b.at("transport_spaces").contains("transports"))) {  // FD1
        const Json& x = b.at("transport_spaces");
        const int n = x.at("spaces").get<int>();
        std::string s = "while embarked within " +
                        (x.contains("transports") ? std::string("a ") + unit_words(x.at("transports"), "TRANSPORT")
                                                  : std::string("a TRANSPORT")) +
                        ", each " + unit_words(x.at("models"), "model") + " takes up the space of " + std::to_string(n) +
                        (n == 1 ? " model" : " models");
        if (x.contains("as_keywords")) s += ", and can embark as if it were " + joined(x.at("as_keywords"), " ") + " (18.01)";
        if (x.contains("firing_deck")) {
            s += ", and each of its weapons counts as " + text_of(x.at("firing_deck")) + " models' weapons for Firing Deck "
                 "(24.14)";
        }
        return s;
    }
    if (b.contains("modify") && b.at("modify").contains("per") && b.at("modify").at("per").is_object() &&
        b.at("modify").at("per").contains("embarked_models")) {  // FD1
        const Json& m = b.at("modify");
        return "add " + text_of(m.at("add")) + " to its " + text_of(m.at("value")) + " for every " +
               text_of(m.at("per").at("embarked_models")) + " models embarked within it";
    }
    if (b.contains("disembark_after_advance")) {  // EM1
        return std::string("it can disembark from a TRANSPORT after that TRANSPORT has Advanced: it counts as having made a "
                           "Normal move this phase and cannot declare a charge this turn");
    }
    if (b.contains("embark") && b.at("embark").contains("within_in")) {  // EM1
        const Json& x = b.at("embark");
        std::string s = "if every model in it is within " + text_of(x.at("within_in")) + "\" of a friendly " +
                        (x.contains("transports") ? unit_words(x.at("transports"), "TRANSPORT") : std::string("TRANSPORT")) +
                        ", it can embark within it";
        if (x.value("new_charge_targets", false)) s += "; that enemy unit then selects new targets for its charge (11.04)";
        return s;
    }
    if (b.contains("secure") && b.at("secure").value("from", std::string()) == "transport") {  // EM1
        return std::string("each objective marker you control that it (or any TRANSPORT it is embarked within) is within "
                           "range of remains under your control until your opponent's Level of Control over it is greater "
                           "than yours at the end of a phase (14.03)");
    }
    if (b.contains("destroy_model") && b.at("destroy_model").value("deadly_demise", true) == false) {  // DD1
        return "select one " + unit_words(b.at("destroy_model").value("models", Json::object()), "model") +
               " in it; it is destroyed, without its Deadly Demise (24.08)";
    }
    if (b.contains("set_up") && b.at("set_up").contains("edge_in")) {  // RS1
        const Json& x = b.at("set_up");
        std::string s = "when it makes an ingress move, it can be set up wholly within " + text_of(x.at("edge_in")) +
                        "\" of a battlefield edge";
        if (x.contains("more_than_in")) s += " and more than " + text_of(x.at("more_than_in")) + "\" from all enemy units";
        return s + " (20.04)";
    }
    if (b.contains("roll") && b.at("roll").contains("max_successes")) {  // AR1
        const Json& r = b.at("roll");
        const Json& m = r.at("max_successes");
        return "roll one D6 for each " + unit_words(r.at("units")) + ": on a " + text_of(r.at("on")) +
               "+, that unit is selected (at most " +
               (m.is_object() ? text_of(m.at("incursion")) + " in an Incursion battle, " + text_of(m.at("strike_force")) +
                                    " in a Strike Force battle"
                              : text_of(m)) +
               ")";
    }
    if (b.contains("pool") && b.at("pool").value("per", Json()) == "target_model") {  // AR1
        const Json& p = b.at("pool");
        std::string s = "roll one D6 for each model in that unit: for each " + text_of(p.at("on")) +
                        "+, it suffers " + mortal_wounds_words(p.value("mortal_wounds", Json(1)));
        if (p.contains("max_mortal_wounds")) s += " (to a maximum of " + text_of(p.at("max_mortal_wounds")) + ")";
        return s;
    }
    return std::nullopt;
}

// M153 (D-155): the blocks a triggered rule or a passive one has beside the stratagems' (D-150's steps, D-149's re-rolls).
std::optional<std::string> rule_block_words(const Json& b) {
    if (b.contains("if_option")) {  // M164 (D-170): a step done only for one option of the effect's choice
        Json step = b;  // M183 (D-209): first, so no step's own words drop it (Shadow Masters' keep_hidden)
        step.erase("if_option");
        // M211b (D-244): by the option's name where the choice has them (effect_words).
        if (b.at("if_option").is_string()) return "if you selected " + b.at("if_option").get<std::string>() + ", " + block_words(step);
        return "if the rule's choice was option " + text_of(b.at("if_option")) + ", " + block_words(step);
    }
    if (std::optional<std::string> w = m203_block_words(b)) return w;  // M203 (D-233)
    if (std::optional<std::string> w = m204_block_words(b)) return w;  // M204 (D-234)
    if (std::optional<std::string> w = m174b_block_words(b)) return w;  // M174b (D-189)
    if (std::optional<std::string> w = order_block_words(b)) return w;  // M202 (D-232)
    if (std::optional<std::string> w = m188_block_words(b)) return w;   // M188 (D-214)
    // M174 (D-187): psyker levels (PS1), entrenched (TR2), a psychic roll, a feature selected (TR3), kept hidden (HD1), an
    // objective's state (OB1).
    if (b.contains("psyker_level")) return "it has a psyker level of " + text_of(b.at("psyker_level"));
    if (b.contains("psychic_limit")) {
        return std::string("in each battle round, the total psychic level of the psychic abilities it uses can't be "
                           "greater than its psyker level");
    }
    if (b.contains("entrenched")) return std::string("it is entrenched");
    if (b.contains("psychic_roll")) {
        return std::string("make a psychic roll (one D6): on a 1 this unit is battle-shocked; either way the ability's "
                           "effects are resolved");
    }
    if (b.contains("select_feature")) {
        const Json& x = b.at("select_feature");
        return std::string("select one terrain feature") + (x.value("visible", false) ? " visible to this unit" : "") +
               "; while " + a_unit(unit_words(x.at("units"))) + " is within that terrain feature";
    }
    if (b.contains("keep_hidden")) return std::string("those attacks don't stop this unit from being hidden (13.09)");
    if (b.contains("fight_next")) {  // M175 (D-191, F5): 15.12's EFFECT
        return std::string("it has Fights First until the end of the phase and must be the next unit you select to fight");
    }
    if (b.contains("objective_state")) {
        const Json& x = b.at("objective_state");
        const std::string name = x.at("name").get<std::string>();
        return x.value("end", false) ? "that objective marker is no longer " + name
                                     : "each objective marker this unit controls is " + name;
    }
    for (const char* gate : {"if", "unless"}) {  // M158 (D-164): a step done only if (or unless) its unit is one
        if (b.size() < 2 || !b.contains(gate) || !b.at(gate).is_object()) continue;
        Json step = b;
        step.erase(gate);
        return std::string(gate) + " it is " + a_unit(unit_words(b.at(gate))) + ", " + block_words(step);
    }
    if (const std::optional<std::string> m = m168b_block_words(b)) return m;  // M168b (D-175)
    if (const std::optional<std::string> m = m168_block_words(b)) return m;  // M168 (D-174)
    if (const std::optional<std::string> m = move_block_words(b)) return m;  // M160 (D-166)
    if (const std::optional<std::string> m = m161_block_words(b)) return m;  // M161 (D-167)
    if (b.contains("test")) {
        const Json& t = b.at("test");
        const bool shock = t.value("kind", std::string()) == "battle_shock";
        std::string s = t.contains("units") ? measured_unit_words(t.at("units"), from_of(t)) + " takes a " : std::string("it takes a ");
        s += shock ? "Battle-shock test" : "Leadership test";
        for (const Json& m : t.value("modifiers", Json::array())) {
            if (m.contains("subtract")) s += ", subtracting " + text_of(m.at("subtract"));
            if (m.contains("add")) s += ", adding " + text_of(m.at("add"));
            // M183 (D-209): a modifier for some units only ("subtracting 2 if it is a PSYKER unit").
            if (m.contains("if") && m.at("if").is_object()) s += " if it is " + a_unit(unit_words(m.at("if")));
            if (m.contains("within")) {
                const Json& w = m.at("within");
                s += " if it is within " + text_of(w.at("range")) + "\" of " + unit_words(w.at("of"), "model");
            }
        }
        std::string fail;
        for (const Json& f : t.value("fail", Json::array())) fail += (fail.empty() ? "" : ", ") + block_words(f);
        if (!fail.empty()) s += "; if it is failed: " + fail;
        return s;
    }
    if (b.contains("cp")) {
        const Json& c = b.at("cp");
        // M178 (D-195, F5): or "regardless" alone (the use's cost stands, 15.01's once per phase waived).
        if (c.is_object() && (c.contains("stratagem_cost") || c.contains("free") || c.contains("regardless"))) {
            // M161 (D-167, S1, S2): the stratagems it is for, 0CP, regardless of other uses, the opponent's use.
            std::string which = "that Stratagem";
            if (c.contains("stratagems")) {
                which.clear();
                for (const Json& n : c.at("stratagems")) {
                    which += (which.empty() ? "the " : " or the ") + stratagem_words(n.get<std::string>());
                }
                which += " Stratagem";
            }
            if (c.contains("wahapedia")) {  // M177 (D-193, F2): a faction stratagem by its record
                which = c.contains("stratagems") ? which + " or a named Stratagem of your faction"
                                                 : "a named Stratagem of your faction";
            }
            std::string s;
            if (c.value("free", false)) {
                s = "you can use " + which + " for 0 CP";
            } else if (!c.contains("stratagem_cost")) {
                s = "you can use " + which;
            } else {
                const int by = c.at("stratagem_cost").get<int>();
                s = std::string(by < 0 ? "reduce" : "increase") + " " + which + "'s CP cost by " +
                    std::to_string(by < 0 ? -by : by);
            }
            if (c.value("regardless", false)) {
                s += ", even if you have already targeted a different unit with that Stratagem this phase";
            }
            if (c.value("uncounted", false)) {  // M176 (D-192, F10)
                s += ", and that use does not prevent any uses of that Stratagem on other units this phase";
            }
            if (c.value("opponent", false)) s = "when your opponent targets a unit with a Stratagem: " + s;
            if (c.value("any_target", false)) s += ", whichever unit it targets";  // M177 (D-193, F2)
            if (c.contains("marker")) {  // M174 (D-187, TK1): its unit's token
                const Json& m = c.at("marker");
                s = "if this unit's " + m.at("name").get<std::string>() + " is on the battlefield, " + s +
                    ", but it must be set up within " + text_of(m.at("within_in")) + "\" of that token and not within " +
                    text_of(m.at("more_than_in")) + "\" of any enemy models; that token is then removed";
            }
            return s + " (15.01.01)";
        }
        if (c.is_object() && c.contains("multiply")) {  // M167 (D-173): Striding Colossus
            return "each time you target this model with a Stratagem, you must spend " + text_of(c.at("multiply")) +
                   " times that Stratagem's stated CP cost (15.01.01)";
        }
        return "you gain " + text_of(c) + " CP";
    }
    if (b.contains("roll") && b.at("roll").contains("on")) {
        const Json& r = b.at("roll");
        std::string then;
        for (const Json& d : r.value("do", Json::array())) then += (then.empty() ? "" : ", ") + block_words(d);
        // M159 (D-165, K2): one D6 for each unit of a filter.
        std::string each = r.contains("units") && r.at("units").is_object()
                               ? " for each " + unit_words(r.at("units")) : std::string();
        if (r.contains("units") && r.at("units") == "selected") each = " for each selected unit";
        // M181 (D-198, F5): measured from each selected unit, that unit included (Thundershock).
        if (!each.empty() && r.value("from", std::string()) == "selected") {
            each = " for each selected unit and each " + unit_words(r.at("units")) + " of it";
        }
        // M209 (D-239, F3): and its modifiers (D-164's C10: "if" its unit is so, "per" unit so; friendly models near).
        std::string mods;
        for (const Json& m : r.value("modifiers", Json::array())) {
            mods += ", adding " + text_of(m.at("add"));
            if (m.contains("near_models")) {
                const Json& n = m.at("near_models");
                const Json& of = n.at("models");
                std::string who;
                for (const Json& a : of.contains("any_of") ? of.at("any_of") : Json::array({of})) {
                    for (const char* key : {"keywords", "types"}) {
                        if (a.contains(key)) who += (who.empty() ? "" : " or ") + joined(a.at(key), key[0] == 'k' ? " " : " or ");
                    }
                }
                mods += " if one or more friendly " + who + " models are within " + text_of(n.at("within_in")) + "\" of it";
            } else if (m.contains("if")) {
                std::string st = state_words(m.at("if"));
                if (st.rfind(" that ", 0) == 0) st = st.substr(6);
                mods += " if this unit " + st;
            } else if (m.contains("per")) {
                mods += " for each " + unit_words(m.at("per"));
            }
        }
        return "roll one D6" + each + mods + ": on a " + text_of(r.at("on")) + "+, " + then;
    }
    if (b.contains("pool")) {  // M159 (D-165, K1)
        const Json& p = b.at("pool");
        const std::string per = p.value("per", std::string());
        std::string dice = p.contains("dice") ? text_of(p.at("dice")) + "D6"
                           : per == "counted" ? "those dice"
                           : per == "model"   ? "one D6 for each model in this unit"
                           : per == "model_engaged" ? "one D6 for each model in this unit within Engagement Range of that unit"
                                                    : "one D6 for each of this model's remaining wounds";
        std::string s = "roll " + dice + ": for each " + text_of(p.at("on")) + "+, that unit suffers " +
                        mortal_wounds_words(p.value("mortal_wounds", Json(1)));
        if (p.contains("max_mortal_wounds")) s += " (to a maximum of " + text_of(p.at("max_mortal_wounds")) + ")";
        return s;
    }
    if (b.contains("end_battle_shock")) return std::string("that unit is no longer Battle-shocked");  // M159 (D-165)
    if (b.contains("battle_shock_step")) {  // M159 (D-165, T8): 08.03
        const Json& x = b.at("battle_shock_step");
        std::string s = "in the Battle-shock step of your opponent's Command phase, if such an enemy unit is below its "
                        "Starting Strength, it must take a Battle-shock test";
        if (x.contains("subtract")) s += ", subtracting " + text_of(x.at("subtract")) + " from the result";
        if (x.contains("add")) s += ", adding " + text_of(x.at("add")) + " to the result";
        if (x.value("no_other_tests", false)) s += "; it takes no other Battle-shock test in the same phase";
        if (x.value("wounded_single", false)) {  // M168b (D-175): Pall of Despair
            s += " (a unit with a Starting Strength of 1 is below it while it has lost one or more wounds)";
        }
        return s;
    }
    if (b.contains("if_test")) {  // M159 (D-165, K4): a step gated by the effect's test
        const Json& g = b.at("if_test");
        Json step = b;
        step.erase("if_test");
        std::string s = g.value("passed", true) ? "if it is passed" : "if it is failed";
        if (g.contains("result_at_least")) s += " with a result of " + text_of(g.at("result_at_least")) + "+";
        return s + ", " + block_words(step);
    }
    if (b.contains("redeploy")) {
        const Json& r = b.at("redeploy");
        std::string s = "redeploy up to " + text_of(r.at("up_to")) + " " + unit_words(r.at("units"), "units");
        if (r.value("reserves", false)) s += " (they can be placed into strategic reserves)";
        return s + " (app 03.02.03)";
    }
    if (b.contains("reroll")) {
        const Json& r = b.at("reroll");
        const std::string dice = r.value("dice", std::string("any"));
        std::string s = dice == "ones" ? "re-roll " + a_unit(roll_words(r.at("roll").get<std::string>())) + " of 1"
                        : dice == "ones_and_twos"  // M174b (D-189, RR1)
                            ? "re-roll " + roll_words(r.at("roll").get<std::string>()) + "s of 1 and 2"
                        // M183 (D-209): a roll of dice added together is re-rolled whole (app 01.05.02, D-149).
                        : dice == "one" && summed_roll(r.at("roll").get<std::string>())
                            ? "re-roll " + a_unit(roll_words(r.at("roll").get<std::string>())) + " (all of its dice)"
                        : dice == "one" ? "re-roll one die of " + a_unit(roll_words(r.at("roll").get<std::string>()))
                                        : "re-roll " + a_unit(roll_words(r.at("roll").get<std::string>()));
        if (r.contains("attacks")) s += " for " + weapons_words(r.at("attacks"));
        return s;
    }
    if (b.contains("roll_change")) {
        const Json& r = b.at("roll_change");
        const std::string roll = roll_words(r.at("roll").get<std::string>());
        if (r.contains("dice")) return "its " + roll + "s roll " + text_of(r.at("dice"));
        if (r.contains("set")) return "change one die of " + a_unit(roll) + " to " + text_of(r.at("set")) + " (app 01.05.08)";
    }
    if (b.contains("ignore_modifiers")) {
        const Json& i = b.at("ignore_modifiers");
        return weapons_words(i.value("attacks", Json::object())) + " ignore modifiers to " + joined(i.at("values"), " and ") +
               " (app 02.02.02)";
    }
    if (b.contains("cover")) return std::string("it has the benefit of cover (13.08)");
    if (b.contains("grant") && b.at("grant").contains("keyword")) {
        return "its models have the " + b.at("grant").at("keyword").get<std::string>() + " keyword";
    }
    if (b.contains("modify")) {
        const Json& m = b.at("modify");
        if (m.contains("rule")) {  // Synaptic Linchpin: another rule's range
            return "its " + m.at("rule").get<std::string>() + " range is " + text_of(m.value("set", Json(0))) + "\"";
        }
        if (m.contains("charge_target")) {
            return "add " + text_of(m.value("add", Json(1))) + " to its Charge roll if one of its charge targets is " +
                   a_unit(unit_words(m.at("charge_target")));
        }
        const std::string value = m.value("value", std::string("?"));
        if (value == "detection") {  // M162 (D-168): 13.09
            if (m.contains("add")) return "add " + text_of(m.at("add")) + "\" to its detection range (13.09)";
            if (m.contains("subtract")) return "subtract " + text_of(m.at("subtract")) + "\" from its detection range (13.09)";
        }
        if (value == "hit" || value == "wound") {
            const std::string whose = m.contains("attacks") ? " for " + weapons_words(m.at("attacks")) : std::string();
            if (m.contains("add")) return "add " + text_of(m.at("add")) + " to its " + value + " rolls" + whose;
            if (m.contains("subtract")) return "subtract " + text_of(m.at("subtract")) + " from its " + value + " rolls" + whose;
        }
        if (value == "battle_shock_test" || value == "tests") {  // M158 (D-164): a test's result
            const std::string tests = value == "tests" ? "Battle-shock and Leadership tests" : "Battle-shock tests";
            if (m.contains("add")) return "add " + text_of(m.at("add")) + " to its " + tests;
            if (m.contains("subtract")) return "subtract " + text_of(m.at("subtract")) + " from its " + tests;
        }
        if (!m.contains("attacks")) {  // a model's characteristic
            if (m.contains("set")) return "its " + value + " is " + text_of(m.at("set"));
            if (m.contains("add")) return "add " + text_of(m.at("add")) + " to its " + value;
            // M209 (D-239): the bound of a characteristic made worse ("to a minimum of 1") or a save made better.
            const std::string bound = m.contains("bound") ? text_of(m.at("bound")) : std::string();
            if (m.contains("subtract")) {
                return "subtract " + text_of(m.at("subtract")) + " from its " + value +
                       (bound.empty() ? "" : " (to a minimum of " + bound + ")");
            }
            if (m.contains("improve")) {
                return "improve its " + value + " by " + text_of(m.at("improve")) +
                       (bound.empty() ? "" : " (to no better than " + bound + "+)");
            }
            if (m.contains("worsen")) return "worsen its " + value + " by " + text_of(m.at("worsen"));
            // M160 (D-166): a characteristic multiplied or divided (its fractions rounded up, 02.02.01).
            if (m.contains("multiply")) return "multiply its " + value + " by " + text_of(m.at("multiply"));
            if (m.contains("divide")) return "divide its " + value + " by " + text_of(m.at("divide")) + ", rounding up";
        }
    }
    return std::nullopt;
}

std::string block_words(const Json& b) {
    if (const std::optional<std::string> r = rule_block_words(b)) return *r;
    if (b.contains("modify")) {
        const Json& m = b.at("modify");
        const Json attacks = m.value("attacks", Json::object());
        const std::string value = m.value("value", std::string("?"));
        const bool against = attacks.contains("against") && attacks.at("against") == true;
        std::string whose = weapons_words(attacks);
        if (against) {  // M209 (D-239): with the attacks' type, who makes them and the cover they meet
            whose = "each " + (attacks.contains("type") ? attacks.at("type").get<std::string>() + " " : std::string()) + "attack" +
                    (attacks.contains("attacker") ? " made by " + a_unit(unit_words(attacks.at("attacker"))) : std::string()) +
                    " that targets it" + (attacks.value("cover", false) ? " while it has the benefit of cover" : "");
        }
        if ((value == "Sv" || value == "InSv") && attacks.contains("type")) {  // M161 (D-167, G3): saves by attack type
            whose = "its models against " + attacks.at("type").get<std::string>() + " attacks";
        } else if ((value == "Sv" || value == "InSv") && attacks.value("psychic", false)) {
            whose = "its models against Psychic Attacks";  // M183 (D-209): D-187's SaveAgainst, never "its weapons"
        } else if ((value == "Sv" || value == "InSv") && attacks.contains("attacker")) {
            whose = "its models against attacks made by " + a_unit(unit_words(attacks.at("attacker")));
        }
        if ((value == "Sv" || value == "InSv") && attacks.contains("damage")) {  // M203 (D-233, AT3): a fixed D
            const Json& d = attacks.at("damage");
            whose = "its models against attacks with a Damage characteristic of " +
                    text_of(d.contains("at_most") ? d.at("at_most") : d.at("equal")) + (d.contains("at_most") ? " or less" : "");
        }
        if (m.contains("set")) return "the " + value + " of " + whose + " is " + text_of(m.at("set"));
        if (m.contains("worsen")) return "worsen the " + value + " of " + whose + " by " + text_of(m.at("worsen"));
        if (m.contains("improve")) return "improve the " + value + " of " + whose + " by " + text_of(m.at("improve"));
        if (m.contains("add")) {
            // M181 (D-198, F4): an addition's maximum ("to a maximum Damage characteristic of 6").
            return "add " + text_of(m.at("add")) + " to the " + value + " of " + whose +
                   (m.contains("bound") ? " (to a maximum " + value + " of " + text_of(m.at("bound")) + ")" : std::string());
        }
        if (m.contains("subtract")) return "subtract " + text_of(m.at("subtract")) + " from the " + value + " of " + whose;
        // M161 (D-167, G5): D halved ("halve the Damage characteristic of that attack").
        if (m.contains("divide")) {
            return "divide the " + value + " of " + whose + " by " + text_of(m.at("divide")) + ", rounding up";
        }
        if (m.contains("multiply")) return "multiply the " + value + " of " + whose + " by " + text_of(m.at("multiply"));
    }
    if (b.contains("grant")) {
        const Json& g = b.at("grant");
        if (g.contains("weapon_ability")) {
            // M151 (D-153): the attacks it is for (Hyper Adaptations' targets); the review of PR 166 (D-195): every
            // condition of its "attacks" worded as a modify block's are (a target within range, visible, selected or
            // not of some keywords), with the "weapons" filter's type or ability where "attacks" has none.
            Json attacks = g.value("weapons", Json::object());
            if (g.contains("attacks")) {
                for (const auto& [key, value] : g.at("attacks").items()) attacks[key] = value;
            }
            // M211b (D-244): "its Volcano cannon ... has", of one named weapon.
            const bool one = attacks.contains("weapons") && attacks.at("weapons").size() == 1 &&
                             attacks.at("weapons").at(0).get<std::string>().back() != 's';
            return weapons_words(attacks) + (one ? " has [" : " have [") + upper(g.at("weapon_ability").get<std::string>()) + "]";
        }
        if (g.contains("core_ability")) return "its models have " + g.at("core_ability").get<std::string>();
    }
    if (b.contains("critical")) {
        const Json& c = b.at("critical");
        const std::string roll = c.value("roll", std::string("hit"));
        // M165 (D-171): of one kind of attacks (Secure Biomass' melee attacks).
        const Json& a = c.value("attacks", Json::object());
        const std::string kind = a.contains("type") ? a.at("type").get<std::string>() + " " : std::string();
        return std::string(c.value("successful", false) ? "a successful unmodified " : "an unmodified ") + roll +
               " roll of " + text_of(c.at("on")) + "+ for its models' " + kind + "attacks is a critical " + roll;
    }
    if (b.contains("select")) {
        const Json& x = b.at("select");
        std::string s;
        if (x.contains("count") && x.at("count").is_object()) {  // M163 (D-169): by the battle size (25.03)
            const Json& c = x.at("count");
            s = "select up to " + text_of(c.at("incursion")) + " at Incursion, up to " + text_of(c.at("strike_force")) +
                " at Strike Force, " + unit_words(x.at("units"), "units");
        } else if (x.value("count", Json(1)) == "all") {  // M176 (D-192, F5): every unit of the filter
            Json units = x.at("units");
            // M188 (D-214, RP3): every unit in Strategic Reserves (Reanimation Crypts).
            const bool reserves = units.is_object() && units.value("in_reserves", false);
            if (reserves) units.erase("in_reserves");
            // M211b (D-244): the units the rule it follows selected (Engine Speaker, just after Omnissiah's Blessing).
            s = units.is_object() && units.contains("selected")
                    ? "it applies to the unit that rule selected"
                    : "select all " + unit_words(units, "units") + (reserves ? " in Strategic Reserves" : "");
        } else {
            Json units = x.at("units");
            const bool reserves = units.is_object() && units.value("in_reserves", false);  // M179 (D-196, F5)
            if (reserves) units.erase("in_reserves");
            // M181b (D-199, F1): one of that enemy unit's charge targets, eligible to embark within this TRANSPORT.
            const bool charge_targets = units.is_object() && units.value("charge_targets", false);
            const bool embark = units.is_object() && units.value("embark", false);
            if (units.is_object()) {
                units.erase("charge_targets");
                units.erase("embark");
            }
            s = "select " + std::string(x.value("up_to", false) ? "up to " : "") + text_of(x.value("count", Json(1))) + " " +
                measured_unit_words(units, from_of(x)) + (reserves ? " in Strategic Reserves" : "");
            if (charge_targets) s += " that was selected as a target of that charge";
            // M211b (D-244): its own part of the sentence ("not within Engagement Range of any enemy units that can embark").
            if (embark) s += std::string(charge_targets ? " and" : ", if it") + " can embark within this TRANSPORT (18.01)";
        }
        if (x.contains("as")) s += " as your new " + name_words(x.at("as").get<std::string>());
        if (x.value("from", std::string()) == "transport") s += ", measured from the TRANSPORT it is embarked within";  // D-189
        if (x.contains("once_each") && x.at("once_each") == true) {
            s += " that no earlier selection of this rule still holds";  // M164 (D-170)
        } else if (x.contains("once_each")) {  // M168 (D-174): not already selected as that while it holds
            s += " not already selected as your " + name_words(x.value("as", std::string("unit"))) + " unit";
        }
        return s;
    }
    if (b.contains("mortal_wounds")) {
        const Json& m = b.at("mortal_wounds");
        const std::string n = text_of(m.at("dice"));
        return n + (n == "1" ? " mortal wound" : " mortal wounds") +
               // M211b (D-244): the unit the trigger is about too (Spirit Leech), not the rule's own.
               (m.value("units", std::string()) == "selected" || m.value("units", std::string()) == "trigger" ? " on that unit" : "") +
               (m.value("psychic", false) ? " (psychic, 22.03)" : "");
    }
    if (b.contains("roll") && b.at("roll").contains("table")) {
        std::string s = "roll one D6";
        // M211b (D-244): a die for each unit of a filter (ON MY POSITION's "for each enemy unit engaged with your unit"),
        // each result that unit's.
        const bool each = b.at("roll").contains("units") && b.at("roll").at("units").is_object();
        if (each) s += " for each " + measured_unit_words(b.at("roll").at("units"), from_of(b.at("roll")));
        // M181 (D-198, F9): its modifiers ("+2 to that roll if this model was engaged with an enemy WARLORD unit").
        for (const Json& m : b.at("roll").value("modifiers", Json::array())) {
            if (m.contains("if_engaged_with")) {
                s += ", adding " + text_of(m.at("add")) + " if this model was within Engagement Range of " +
                     a_unit(unit_words(m.at("if_engaged_with")));
            }
        }
        s += ": ";
        bool first = true;
        for (const Json& row : b.at("roll").at("table")) {
            const int from = row.at("from").get<int>();
            const int to = row.at("to").get<int>();
            s += (first ? "" : "; ") + (from == to ? std::to_string(from) : std::to_string(from) + "-" + std::to_string(to)) +
                 ": ";
            std::string results;
            for (const Json& d : row.at("do")) {
                results += (results.empty() ? "" : ", ") + block_words(d);
                if (each && d.contains("mortal_wounds") && !d.at("mortal_wounds").contains("units")) results += " on that unit";
            }
            if (row.value("select", false)) results += (results.empty() ? "" : ", ") + std::string("that unit is selected");
            s += results.empty() ? std::string("no effect") : results;
            first = false;
        }
        return s;
    }
    if (b.contains("move")) {  // M150 (D-152): app 03.01.04
        const Json& mv = b.at("move");
        // M175 (D-191, F1): "up_to": "M" is a Normal move (09.05).
        if (mv.value("type", std::string()) == "fall_back") {  // M181b (D-199, F3)
            return "it can make a Fall Back move of up to " + text_of(mv.at("up_to")) + "\"";
        }
        std::string s = mv.at("up_to") == "M" ? std::string("it can make a Normal move")
                                              : "it can make a Normal move of up to " + text_of(mv.at("up_to")) + "\"";
        // M160 (D-166, M4): another distance for some units, a Fall Back move when engaged, an end towards a unit.
        if (mv.contains("instead")) {
            s += ", or up to " + text_of(mv.at("instead").at("up_to")) + "\" if it is " + a_unit(unit_words(mv.at("instead").at("if")));
        }
        if (mv.value("toward", std::string()) == "trigger") s += ", but must end that move as close as possible to that unit";
        if (mv.value("end", std::string()) == "objective_range") s += ", and must end that move within range of an objective";
        if (mv.value("engaged", std::string()) == "fall_back") {
            s = "if it is not within Engagement Range of one or more enemy units, " + s + "; otherwise, it can make a Fall Back move";
        }
        return s;
    }
    if (b.contains("consolidation")) {  // M150 (D-152): Overrun
        const Json& c = b.at("consolidation");
        std::string s;
        if (c.contains("add")) {
            s = "each time it Consolidates, its models can move an additional " + text_of(c.at("add")) + "\"";
            if (c.value("end_engaged", false)) s += " as long as it can end that move within Engagement Range of one or more enemy units";
        }
        if (c.contains("or_normal_move")) {
            const Json& n = c.at("or_normal_move");
            std::string instead = "instead of that Consolidation move it can make a Normal move of up to " +
                                  text_of(n.at("up_to")) + "\" while not within Engagement Range of any enemy units";
            if (n.contains("in_aura")) instead = "if it is within " + n.at("in_aura").get<std::string>() + " range of your army, " + instead;
            s += (s.empty() ? "" : "; ") + instead;
        }
        return s;
    }
    if (b.contains("eligible")) {  // M150 (D-152) / M151 (D-153): 10.02, 11.02
        const Json& e = b.at("eligible");
        std::string s;
        for (const char* what : {"shoot", "charge"}) {
            if (!e.contains(what)) continue;
            std::string moves;
            for (const Json& m : e.at(what)) {
                const std::string move = m.get<std::string>();
                // M163 (D-169): Raid Leader.
                const std::string name = move == "advanced"          ? "Advanced"
                                         : move == "fell_back"       ? "Fell Back"
                                         : move == "rapid_disembark" ? "made a Rapid Disembark (18.04) from a TRANSPORT that "
                                                                       "made a Normal move"
                                                                     : move;
                moves += (moves.empty() ? "" : " or ") + name;
            }
            s += (s.empty() ? "" : "; ") + std::string("it is eligible to ") + what + " in a turn in which it " + moves;
        }
        if (e.contains("disembarking")) {  // M178 (D-195, F1): Aerial Assault's units disembarking from it
            s = "each " + unit_words(e.at("disembarking")) + " disembarking from it: " + s;
        }
        return s;
    }
    if (b.contains("fight_on_death")) {  // M151 (D-153): app 05.04.05
        const Json& f = b.at("fight_on_death");
        const std::string by = f.value("melee", false) ? " by a melee attack" : "";  // M159 (D-165, T13)
        std::string mods;
        for (const Json& m : f.value("modifiers", Json::array())) {
            mods += m.contains("add") ? ", adding " + text_of(m.at("add")) : ", subtracting " + text_of(m.at("subtract"));
            if (m.contains("if") && m.at("if").contains("doctrine")) {  // M175 (D-191, F2)
                mods += " if the " + doctrine_name(m.at("if").at("doctrine").get<std::string>()) + " is active for it";
            } else if (m.contains("if") && m.at("if").contains("near")) {  // M176 (D-192, F7): where it stands
                const std::string w = state_words(m.at("if"));  // " that is within ..." (any near part)
                mods += " if it " + (w.rfind(" that ", 0) == 0 ? w.substr(6) : w);
            } else if (m.contains("if")) {
                mods += " if it is " + a_unit(unit_words(m.at("if")));
            }
        }
        const std::string roll = f.value("roll", true) ? "roll one D6" + mods + ": on a " + text_of(f.at("on")) + "+ "
                                                       : std::string("");
        if (f.value("with_unit", false)) {  // M175 (D-191, F2): it stays until its unit has fought
            return "each time a model in it is destroyed, if it has not been selected to fight this phase, " + roll +
                   "that model is not removed; when this unit has fought, or at the end of the phase (whichever comes "
                   "first), it is removed";
        }
        return "each time a model in it is destroyed" + by + ", if it has not fought this phase, " + roll +
               "it is not removed from play; it can fight after the attacking unit has finished making its attacks, "
               "then it is removed (app 05.04.05)";
    }
    if (b.contains("hand_written")) {  // M151 (D-153): the long tail's rules in core
        const std::string name = b.at("hand_written").get<std::string>();
        if (name == "black_crusade") {
            return "its bolt pistols, boltguns and combi-bolters have [DEVASTATING WOUNDS] until it has inflicted 6 "
                   "wounds this turn with that ability";
        }
        if (name == "bodyguard_lists") {  // M164 (D-170): the Leader sentences already in its datasheet's list
            return "it can also lead the units its sentence names (in its datasheet's Leader list, 19.01)";
        }
        if (name == "core_definition") {  // M165 (D-171): a core ability's own text in a detachment's list (24.09)
            // M211b (D-244): not only core abilities (Designation Force's Signal Flares).
            return "what the ability of that name does, as this detachment's or datasheet's text repeats it (applied for each "
                   "unit that has it)";
        }
        if (name == "rule_listed") {  // M165 (D-171): an ability already on its datasheets
            return "the ability its datasheets already list (applied with them)";
        }
        if (name == "warlord_listed") {  // M166 (D-172): a Warlord restriction the muster checks already make
            // M183 (D-209): the catalogue's Warlord rule says which (Roboute Guilliman's "must", others' "cannot").
            return "this model's Warlord rule (must or cannot be your Warlord), as its catalogue gives it (checked when the "
                   "army is mustered)";
        }
        if (name == "detachment_listed") {  // M168 (D-174): an army rule its detachment's rule of that name applies
            return "applied by the detachment rule of the same name, only in that detachment";
        }
        if (name == "transport_listed") {  // M178 (D-195): a capacity its datasheet's transport block already reads
            return "its transport capacity, as its datasheet gives it (applied by the engine, 18)";
        }
        if (name == "limit_listed") {  // M180 (D-197): an allowance the muster checks' category limits already count
            return "units it lets the army include beyond a category's limit (checked when the army is mustered)";
        }
        if (name == "muster_listed") {  // M181b (D-199): a Muster Armies rule the muster checks already carry
            return "its limits on the army's units, and its DEDICATED TRANSPORTs starting with a unit embarked (checked "
                   "when the army is mustered, 18.01)";
        }
        if (name == "section_listed") {  // M201 (D-231): one of the abilities of a section its datasheet's rule applies
            return "one of the abilities listed in its datasheet's section, applied by the ability that names that "
                   "section";
        }
        if (name == "army_rule_copy") {  // M166 (D-172): a wargear ability that is the army rule of its name
            return "its unit has the army rule of the same name (applied with that rule)";
        }
        if (name == "hive_predators") {
            return "its TYRANIDS models' attacks that score a critical hit against a CHARACTER unit have [PRECISION] "
                   "(app 05.03.02)";
        }
        return name;
    }
    if (b.contains("choose")) {  // M148 (D-150); M151 (D-153): the object form, with the options' names
        const Json& c = b.at("choose");
        const Json& opts = c.is_object() ? c.at("options") : c;
        // M176 (D-192, F3): the objective markers alone.
        if (opts.empty() && c.is_object() && c.value("objectives", false)) return std::string("select one objective marker");
        // M181 (D-198, F10): one option kept under a name, made without a decision (Howling Onslaught).
        if (opts.size() == 1 && opts.at(0).empty() && c.is_object() && c.contains("as") && !c.contains("names") &&
            !c.value("objectives", false)) {
            return "your " + name_words(c.at("as").get<std::string>()) + " holds";
        }
        // M181b (D-199, F5): one to N of its named options.
        std::string s = c.is_object() && c.contains("up_to") ? "select up to " + text_of(c.at("up_to")) + ": "
                                                             : std::string("select one: ");
        for (std::size_t i = 0; i < opts.size(); ++i) {
            std::string option;
            for (const Json& d : opts.at(i)) option += (option.empty() ? "" : ", ") + block_words(d);
            if (c.is_object() && c.contains("names") && i < c.at("names").size()) {
                const std::string name = c.at("names").at(i).get<std::string>();
                option = option.empty() ? name : name + " (" + option + ")";  // M164 (D-170): kept by "as" alone
            }
            s += (i == 0 ? "" : "; ") + option;
        }
        if (c.is_object() && c.value("objectives", false)) s += "; or one objective marker";  // M168 (D-174)
        if (c.is_object() && c.contains("unlike")) {
            std::string unlike = c.at("unlike").get<std::string>();
            std::replace(unlike.begin(), unlike.end(), '_', ' ');
            s += "; not the " + unlike + " already selected";
        }
        return s;
    }
    if (b.contains("heal")) {
        const Json& h = b.at("heal");
        const std::string n = text_of(h.at("dice"));
        if (n == "mortal_wounds") {  // M188 (D-214, HL1): the rule's own unit or model, after that unit's mortal wounds
            return std::string("this unit regains up to as many lost wounds as the mortal wounds that unit suffered (app "
                               "02.02.04)");
        }
        // M159 (D-165, K3): the healing forms.
        const std::string whose = h.contains("units") ? "a model in the selected unit"
                                  : h.contains("models") ? "a " + unit_words(h.at("models"), "model") + " in it"
                                                         : std::string("a model in it");
        if (n == "all") return "each " + whose.substr(2) + " regains all of its lost wounds (app 02.02.04)";
        if (h.value("one_model", false)) return whose + " regains up to " + n + " lost wounds (app 02.02.04)";
        if (h.contains("models") && h.value("return_models", false)) {
            // M209 (D-239): the Tempestus Medi-pack: of a keyword or of some model types.
            if (h.at("models").contains("any_of")) {
                std::string kinds;
                for (const Json& a : h.at("models").at("any_of")) {
                    kinds += (kinds.empty() ? "" : " or ") + joined(a.contains("types") ? a.at("types") : a.at("keywords"), " or ");
                }
                return "up to " + n + " destroyed " + kinds + " models return to it, with full wounds (app 01.02.03)";
            }
            return "up to " + n + " destroyed " + unit_words(h.at("models"), "models") +
                   " return to it, with full wounds (app 01.02.03)";
        }
        if (h.contains("units")) return whose + " regains " + n + " lost wounds (app 02.02.04)";
        if (h.contains("w_at_most")) {  // M168b (D-175): Replenishing Swarms
            return "up to " + n + " destroyed models with a Wounds characteristic of " + text_of(h.at("w_at_most")) +
                   " return to it, with full wounds (app 01.02.03)";
        }
        return h.value("return_models", false)
                   ? "up to " + n + " destroyed models return to each unit, with full wounds (app 01.02.03)"
                   : "it heals " + n + " wounds; once none of its models has lost wounds, a destroyed model (not a "
                                       "CHARACTER) is revived with 1 wound (app 02.02.04)";
    }
    return b.dump();
}

std::string lifetime_words(const std::string& f) {
    if (f == "phase") return "until the end of the phase";
    if (f == "turn") return "until the end of the turn";
    if (f == "battle_round") return "until the end of the battle round";
    if (f == "attacks") return "until the attacking unit has finished making its attacks";
    if (f == "until_your_next_command_phase") return "until the start of your next Command phase";
    if (f == "battle") return "for the rest of the battle";
    // M158 (D-164) lifetimes, first worded in M162 (D-168).
    if (f == "until_your_next_turn") return "until the start of your next turn";
    if (f == "until_your_next_movement_phase") return "until the start of your next Movement phase";
    if (f == "until_your_next_shooting_phase") return "until the start of your next Shooting phase";
    if (f == "until_end_of_your_next_fight_phase") return "until the end of your next Fight phase";
    if (f == "until_end_of_opponents_next_turn") return "until the end of your opponent's next turn";
    if (f == "until_has_shot") return "until it has shot";
    if (f == "until_end_of_opponents_next_movement_phase") {  // M174 (D-187, DU1)
        return "until the end of your opponent's next Movement phase";
    }
    if (f == "fight_move") return "until it has made that move";  // M181 (D-198, F1)
    return f;
}

// `stratagem`: a stratagem's effects, whose own "while" and "when" are worded here (a rule card words them as its WHEN).
std::string effect_words(const Json& effects, const Json& values = Json(), bool stratagem = false) {
    std::string out;
    for (const Json& e : effects) {
        std::string s;
        // M188 (D-214, SM1): a model selected: the heal of the selected unit is that model's.
        const Json steps = e.value("do", Json::array());
        const bool model_selected = std::any_of(steps.begin(), steps.end(), [](const Json& b) { return b.contains("select_model"); });
        // M211b (D-244): the options' names, and a step for each of the units selected together.
        Json names = Json::array();
        bool all_selected = false;
        for (const Json& b : steps) {
            if (b.contains("choose") && b.at("choose").is_object()) names = b.at("choose").value("names", Json::array());
            if (b.contains("select") && b.at("select").is_object()) all_selected = b.at("select").value("count", Json(1)) == "all";
        }
        for (Json b : steps) {
            if (b.contains("if_option") && b.at("if_option").is_number_integer()) {
                const int option = b.at("if_option").get<int>();
                if (option >= 1 && option <= static_cast<int>(names.size())) b["if_option"] = names.at(static_cast<std::size_t>(option - 1));
            }
            if (all_selected && b.contains("test") && b.at("test").value("units", Json()) == "selected") b["test"]["units"] = "each_selected";
            std::string w = block_words(b);
            // M211b (D-244): the rule's own unit's ("Then, your unit suffers 3D3 mortal wounds": ON MY POSITION).
            if (b.contains("mortal_wounds") && b.at("mortal_wounds").is_object() && !b.at("mortal_wounds").contains("units") &&
                b.size() == 1 && w.find("suffers") == std::string::npos) {
                const std::string who = e.value("who", std::string());
                const bool reaction = stratagem && e.contains("when");  // the unit its trigger is about (D-187's reaction)
                w = (who == "trigger" || reaction ? "that unit suffers "
                     : who == "selected"          ? "the selected unit suffers "
                     : b.at("mortal_wounds").value("model", false) ? "this model suffers "
                                                  : "this unit suffers ") + w;
            }
            // M211b (D-244): a modifier for the very models its effect is for says no more (Trench Fighters' REGIMENT ones).
            if (b.contains("fight_on_death") && b.at("fight_on_death").contains("modifiers") && e.contains("models")) {
                Json f = b;
                for (Json& m : f["fight_on_death"]["modifiers"]) {
                    if (m.contains("if") && m.at("if") == e.at("models")) m.erase("if");
                }
                w = block_words(f);
            }
            // M211b (D-244): an additional Order once per battle (Servo-scribes) is no additional Order each battle round.
            if (b.contains("order_count") && e.value("limit", std::string()) == "once_per_battle") {
                if (const std::size_t each = w.find(" each battle round"); each != std::string::npos) w.erase(each, 18);
            }
            if (model_selected && b.contains("heal") && b.at("heal").value("units", std::string()) == "selected") {
                w = "that model regains up to " + text_of(b.at("heal").at("dice")) + " lost wounds (app 02.02.04)";
            }
            if (model_selected && b.contains("grant") && b.at("grant").is_object() && b.at("grant").contains("keyword")) {
                w = "that model has the " + b.at("grant").at("keyword").get<std::string>() + " keyword";
            }
            s += (s.empty() ? "" : "; ") + w;
        }
        if (e.contains("activation")) s = "it activates its " + e.at("activation").get<std::string>() + ": " + s;  // M188
        if (e.contains("if")) s = "if it is within " + e.at("if").at("in_aura").get<std::string>() + " range, " + s;
        // M211b (D-244): a stratagem effect for some of its unit's models only (TRENCH FIGHTERS' REGIMENT models and its
        // others, which read as two dice for each model).
        if (stratagem && e.contains("models") && e.at("models").is_object()) {
            const Json& m = e.at("models");
            const bool others = m.size() == 1 && m.contains("not_keywords");
            s = (others ? "for its models that are not " + joined(m.at("not_keywords"), " or ") : "for its " + unit_words(m, "models")) +
                ": " + s;
        }
        // M183 (D-209): a stratagem effect's own condition on its unit (D-164's "while": "if it is a VEHICLE unit")
        // and its own trigger (Mortis Snares' "each time an enemy unit ... ends a move").
        if (stratagem && e.contains("while") && e.at("while").is_object()) {
            s = "if it is " + a_unit(unit_words(e.at("while"))) + ", " + s;
        }
        if (stratagem && e.contains("when") && !e.at("when").contains("aura")) {
            std::string w = when_words(e.at("when"));
            if (!w.empty()) w[0] = static_cast<char>(std::tolower(static_cast<unsigned char>(w[0])));
            s = w + ": " + s;
        }
        // M168 (D-174): a stratagem's effect for the units within an aura of its unit, and a retaliation's dice.
        if (e.contains("when") && e.at("when").contains("aura") && !e.at("when").at("aura").contains("range")) {
            // M203 (D-233, CN4): an aura of no range (its units wherever they are).
            s = "for each " + unit_words(e.at("when").at("aura").value("units", Json::object())) + ": " + s;
        } else if (e.contains("when") && e.at("when").contains("aura")) {
            const Json& a = e.at("when").at("aura");
            s = "for each " + unit_words(a.value("units", Json::object())) + " within " +
                range_words(a.value("range", Json("?")), values) + "\" of it: " + s;
        }
        if (e.contains("retaliation") && e.at("retaliation").is_object() &&
            e.at("retaliation").value("count", std::string()) == "mortal_thralls") {
            // M168b (D-175): Mortal Thralls' count is the Damage of the wound rolls it replaced.
            s = "once the attacking unit's attacks have been resolved: " + s;
        } else if (e.contains("retaliation")) {
            const Json& r = e.at("retaliation");
            std::string gate;
            if (r.is_object()) {
                gate = " if one or more of those models counted as " + r.value("count", std::string("?")) + " were destroyed";
                if (r.contains("unless")) gate += " and none counted as " + r.at("unless").get<std::string>();
            }
            s = "once those attacks have been resolved" + gate + ": " + s;
        }
        if (e.value("steps", Json()) == "once") s += " (once, for all its targets)";  // M203 (D-233, ST3)
        if (e.contains("replaces")) s += " (instead of " + e.at("replaces").get<std::string>() + ")";
        if (e.contains("overrides")) {  // M168b (D-175): Imperative Dominance
            s += " (instead of any " + e.at("overrides").get<std::string>() + " active for your army, even one already "
                 "selected this battle)";
        }
        const bool once_each_model = std::any_of(steps.begin(), steps.end(), [](const Json& b) {
            return b.contains("select_model") && b.at("select_model").value("once_each", false);
        });
        if (e.contains("for") && once_each_model) {  // M188 (D-214, SM1)
            const std::string f = e.at("for").get<std::string>();
            s += " (each model can only be selected once " +
                 (f == "turn" ? std::string("per turn") : f == "phase" ? std::string("per phase") : lifetime_words(f)) + ")";
        } else if (e.contains("for") && !std::any_of(e.at("do").begin(), e.at("do").end(),
                                              [](const Json& b) { return b.contains("select"); })) {
            s += ", " + lifetime_words(e.at("for").get<std::string>());
            if (e.value("cumulative", false)) s += " (cumulative: each time adds to the last)";  // Codex on PR 121
        } else if (e.contains("for")) {
            s += " (the selection holds " + lifetime_words(e.at("for").get<std::string>()) + ")";
        }
        out += (out.empty() ? "" : ". ") + capitalised(s);
    }
    return out + ".";
}

}  // namespace

std::optional<StratagemCard> stratagem_card(const core::GameState& state, core::Stratagem s) {
    const core::RuleRecord* r = core::faction_stratagem_record(state, s);
    if (r == nullptr || !r->stratagem) return std::nullopt;
    const Json& j = r->json;
    std::string effect = effect_words(j.at("effects"), j.value("values", Json()), true);
    if (j.value("once_per_battle", false)) effect += " You can only use this Stratagem once per battle.";  // M168b (D-175)
    return StratagemCard{core::stratagem_label(state, s), r->stratagem->cp, when_words_with_rounds(j.at("when")),
                         capitalised(target_words(j.at("target"))), effect};
}

std::string stratagem_card_line(const core::GameState& state, core::Stratagem s) {
    const std::optional<StratagemCard> c = stratagem_card(state, s);
    if (!c) return "";
    return c->name + " (" + std::to_string(c->cp) + " CP). WHEN: " + c->when + ". TARGET: " + c->target + ". EFFECT: " +
           c->effect;
}

std::optional<StratagemCard> core_stratagem_card(core::Stratagem s) {
    if (!core::is_core_stratagem(s)) return std::nullopt;
    using S = core::Stratagem;
    const std::string name(core::stratagem_name(s));
    switch (s) {
        case S::CommandReroll:
            return StratagemCard{name, 1, "Any phase, just after you make a roll for a unit from your army",
                                 "That unit or model from your army",
                                 "You re-roll that roll, test or saving throw (15.02; a die is re-rolled only once)."};
        case S::InsaneBravery:
            return StratagemCard{name, 1, "Your Command phase, just before you take a Battle-shock test for a unit",
                                 "That unit from your army",
                                 "It automatically passes that Battle-shock test (15.04; once per battle)."};
        case S::Explosives:
            // M182a (D-201, M183's check): 15.05's TARGET in full.
            return StratagemCard{name, 1, "Your Shooting phase, before a unit is selected to shoot",
                                 "One unengaged EXPLOSIVES or GRENADES unit from your army that is eligible to shoot and "
                                 "didn't Advance this turn",
                                 "One of its EXPLOSIVES or GRENADES models throws at an unengaged enemy unit within 8\" "
                                 "that it can see: roll six D6, each 4+ is a mortal wound (15.05)."};
        case S::CrushingImpact:
            return StratagemCard{name, 1,
                                 "Your Charge phase, just after a MONSTER or VEHICLE unit from your army ends a Charge "
                                 "move",
                                 "That unit",
                                 "One of its models engaged with an enemy unit rolls one D6 per point of its T: each 5+ "
                                 "is a mortal wound on that enemy unit, each 1 one on your unit, at most 6 each (15.06)."};
        case S::RapidIngress:
            return StratagemCard{name, 1, "The end of your opponent's Movement phase",
                                 "One unit from your army in strategic reserves (not AIRCRAFT)",
                                 "It arrives now by an ingress move (15.07; not in the first battle round)."};
        case S::FireOverwatch:
            // M182a (D-201, M183's check): 11th edition's 15.08, not an earlier edition's "just after an enemy unit moves".
            return StratagemCard{name, 1, "The end of your opponent's Movement phase",
                                 "One unengaged unit from your army (not TITANIC)",
                                 "It shoots with snap shooting at one visible enemy unit within 24\": each attack hits "
                                 "only on an unmodified 6, and hit rolls can't be re-rolled (15.08, 15.09)."};
        case S::EpicChallenge:
            return StratagemCard{name, 1, "The Fight phase, just after a unit from your army is selected to fight",
                                 "One CHARACTER model in that unit",
                                 "Its melee weapons have [PRECISION] until the end of the phase (15.03)."};
        case S::Smokescreen:
            return StratagemCard{name, 1, "The start of your opponent's Shooting phase", "One SMOKE unit from your army",
                                 "Until the end of the phase, it has the benefit of cover against ranged attacks, and so "
                                 "has a unit the attacking model can't fully see because of it (15.10)."};
        case S::HeroicIntervention:
            return StratagemCard{name, 1, "The end of your opponent's Charge phase",
                                 "One unengaged unit from your army within 12\" of an enemy unit (a VEHICLE unit only "
                                 "if it is a CHARACTER or WALKER)",
                                 "It declares a charge now: Leap to Defend at an enemy unit that charged this phase, or "
                                 "Into the Fray (+1 CP) at one within 6\", its roll at most 6 (15.11)."};
        case S::Counteroffensive:
            return StratagemCard{name, 2, "The Fight phase, just after an enemy unit has fought",
                                 "One unit from your army that is eligible to fight",
                                 "It gains Fights First until the end of the phase and must be the next unit you select "
                                 "to fight (15.12)."};
        default:
            return std::nullopt;
    }
}

std::optional<StratagemCard> any_stratagem_card(const core::GameState& state, core::Stratagem s) {
    if (core::is_core_stratagem(s)) return core_stratagem_card(s);
    return stratagem_card(state, s);
}

namespace {

std::string who_words(const std::string& who) {
    if (who == "unit") return "this unit";
    if (who == "bearer") return "the bearer";
    if (who == "this_model") return "this model";
    if (who == "leaders") return "the Leaders of its unit";
    if (who == "models") return "its models";
    if (who == "army") return "your army";
    if (who == "trigger") return "the attacking unit";  // M164 (D-170): the unit that targeted the rule's model
    return who;
}

// When an effect acts: its trigger (one of several), its aura (22.01), "while leading" (19.04), its wounds remaining,
// or always.
std::string rule_when_words(const Json& record, const Json& e) {
    if (!e.contains("when")) return "Always";
    const Json& w = e.at("when");
    if (w.contains("aura") && !w.at("aura").contains("range")) {  // M203 (D-233, CN4): no range, wherever they are
        return "Aura (22.01): " + unit_words(w.at("aura").value("units", Json::object()), "units") + ", wherever they are";
    }
    if (w.contains("aura")) {
        const Json& a = w.at("aura");
        const std::string range = range_words(a.value("range", Json("?")), record.value("values", Json()));
        // M162 (D-168): a detachment rule's aura is the army's (from every unit of its side).
        const bool army = record.contains("source") && record.at("source").value("kind", std::string()) == "detachment_rule";
        // M177 (D-193): "from": "unit": every model of the unit the rule's models are in.
        const bool whole = a.contains("from") && a.at("from").is_string();
        const std::string from = army ? (a.contains("from") ? a_unit(unit_words(a.at("from"), "model")) : std::string("a model")) +
                                            " from your army"
                                      : whole               ? std::string("its unit")
                                      : a.contains("from") ? unit_words(a.at("from"), "model") + " of its unit"
                                                           : std::string("its models");
        // M183 (D-209): an aura for some of the units' models only (Ion Aegis' ARMIGER models).
        const std::string models =
            !a.contains("models")   ? std::string()
            : a.at("models").empty() ? std::string(" (for each of their models within range)")
                                     : " (for each of their " + unit_words(a.at("models"), "models") + " within range)";
        return "Aura (22.01): " + unit_words(a.value("units", Json::object()), "units") + " within " + range + "\" of " +
               from + models;
    }
    if (w.contains("while")) {
        const Json& x = w.at("while");
        // M183 (D-209): a leader's rule and a bodyguard's alike ("while this unit is being led", Loyal Henchmen).
        if (x.value("led", false)) return "While this unit is an Attached unit (19.04)";
        if (x.contains("wounds_remaining")) {
            const Json& r = x.at("wounds_remaining");
            return "While this model has " + text_of(r.at("from")) + "-" + text_of(r.at("to")) + " wounds remaining";
        }
    }
    if (w.contains("on")) {
        const Json& on = w.at("on");
        std::string out;
        const Json list = on.is_array() ? on : Json::array({on});
        // M183 (D-209): a unit's own rule with no "units" is about its own unit ("just after this unit is selected to
        // fight", not "a unit").
        const bool army = e.value("who", std::string()) == "army" ||
                          (record.contains("source") && record.at("source").value("kind", std::string()) == "detachment_rule");
        for (const Json& o : list) {
            Json one = w;
            one["on"] = o;
            static const std::vector<std::string> own = {"selected_to_shoot", "selected_to_fight", "selected_to_move",
                                                         "ends_charge_move", "declares_charge", "targets_selected",
                                                         "set_up"};  // M211b (D-244): Precision Drop, Servo-sentry
            if (!army && !one.contains("units") && o.is_string() &&
                std::find(own.begin(), own.end(), o.get<std::string>()) != own.end()) {
                one["units"] = "self";
            }
            std::string part = when_words_with_rounds(one);  // M168b (D-175): its battle rounds and targets too
            // M211b (D-244): what its distances are measured from ("another ASTRA MILITARUM unit within 6\" of this model").
            if (!army) {
                const std::string who = e.value("who", std::string());
                const bool model = (who == "this_model" || who == "bearer") && w.value("from", std::string()) != "unit";
                part = measured_words(part, model ? " of this model" : " of this unit");
            }
            if (!out.empty() && part.rfind("Just ", 0) == 0) part[0] = 'j';  // "...; or just after ..."
            out += (out.empty() ? "" : "; or ") + part;
        }
        if (w.contains("if") && w.at("if").value("wounded", false)) out += ", if it has lost wounds";
        if (w.contains("if") && w.at("if").value("unengaged", false)) out += ", if this unit is not engaged";
        if (w.contains("if") && w.at("if").value("fell_back_from", false)) {  // M179 (D-196, F2)
            out += ", if that unit was within Engagement Range of this unit as its move began";
        }
        if (w.contains("if") && w.at("if").value("embarked", false)) {  // M174b (D-189, TP2)
            out += ", if this unit is embarked within a TRANSPORT";
        }
        if (w.contains("if") && w.at("if").value("on_battlefield", Json()) == "itself") {  // M203 (D-233, CN5)
            out += ", if this unit is on the battlefield (not embarked)";
        } else if (w.contains("if") && w.at("if").value("on_battlefield", Json()) == true) {  // Codex on PR 121 (D-170)
            out += ", if this unit is on the battlefield (or a TRANSPORT it is embarked within is)";
        }
        if (w.contains("if") && w.at("if").contains("unit")) {  // M164 (D-170): a condition on the rule's own unit
            const Json& u = w.at("if").at("unit");
            std::string st = state_words(u);
            if (st.rfind(" that ", 0) == 0) st = st.substr(6);
            // M183 (D-209): a condition of keywords ("if this unit is a WARLORD unit").
            const bool keyed = u.contains("keywords") || u.contains("any_keywords") || u.contains("not_keywords");
            out += keyed || st.empty() ? ", if this unit is " + a_unit(unit_words(u)) : ", if this unit " + st;
        }
        if (w.value("one_or_more", false)) {  // M166 (D-172, Codex on PR 123)
            out += " (once, however many units from your army with this ability)";
        }
        return out;
    }
    return "Always";
}

}  // namespace

std::string order_to_words(const core::GameState& state, std::uint32_t record, std::uint32_t effect) {
    if (!state.army_rules || record >= state.army_rules->records.size()) return {};
    const Json& r = state.army_rules->records[record].json;
    if (!r.contains("effects") || effect >= r.at("effects").size()) return {};
    const Json& e = r.at("effects").at(effect);
    return e.contains("order") && e.contains("to") ? unit_words(e.at("to"), "units") : std::string();
}

RuleCard rule_card(const core::GameState& state, std::uint32_t record, std::uint32_t effect) {
    RuleCard card;
    if (!state.army_rules || record >= state.army_rules->records.size()) return card;
    const core::RuleRecord& r = state.army_rules->records[record];
    card.name = core::record_name(state, record);
    if (!r.json.contains("effects")) return card;  // M168 (D-174): a muster rule alone (Masters of Misdirection)
    const Json& effects = r.json.at("effects");
    if (effect >= effects.size()) return card;
    // M164 (D-170), M211b (D-244): a "chosen" option's name, from the record's choice kept under that name, or another
    // record's (Yarrick's three abilities read Hero of Hades Hive's).
    Json e = effects.at(effect);
    const auto name_option = [&state, record](Json& filter) {
        if (!filter.is_object() || !filter.contains("chosen")) return;
        Json& c = filter.at("chosen");
        const std::vector<core::RuleRecord>& all = state.army_rules->records;
        for (std::size_t i = 0; i < all.size() && !c.contains("name"); ++i) {
            const Json& json = all[i == 0 ? record : i <= record ? i - 1 : i].json;  // its own first
            for (const Json& other : json.value("effects", Json::array())) {
                for (const Json& d : other.value("do", Json::array())) {
                    if (!d.contains("choose") || !d.at("choose").is_object()) continue;
                    const Json& ch = d.at("choose");
                    const auto n = c.at("option").get<std::size_t>();
                    if (ch.value("as", std::string()) == c.at("as").get<std::string>() && ch.contains("names") && n >= 1 &&
                        n <= ch.at("names").size()) {
                        c["name"] = ch.at("names").at(n - 1);
                    }
                }
            }
        }
    };
    if (e.contains("while")) name_option(e.at("while"));
    if (e.contains("when") && e.at("when").is_object() && e.at("when").contains("if") && e.at("when").at("if").is_object() &&
        e.at("when").at("if").contains("unit")) {
        name_option(e.at("when").at("if").at("unit"));
    }
    card.when = rule_when_words(r.json, e);
    if (e.contains("doctrine")) {  // M173 (D-180): a Combat Doctrine's own effect
        card.when = "While the " + doctrine_name(e.at("doctrine").get<std::string>()) + " is active for its unit";
    }
    if (e.contains("order")) {  // M202 (D-232, OR1): an Order's own effect
        card.when = "While the " + e.at("order").get<std::string>() + " Order affects a unit" +
                    (e.contains("to") ? " (it can only be issued to " + unit_words(e.at("to"), "units") + ")" : "");
    }
    // M163 (D-169): the effect's own "while" (D-164: a condition on the rule's unit; an army's on each unit).
    if (e.contains("while") && e.at("while").is_object()) {
        Json w = e.at("while");
        const bool on_battlefield = w.value("on_battlefield", false);
        w.erase("on_battlefield");
        std::string cond;
        if (!w.empty()) {
            const std::string u = unit_words(w, "unit");
            const std::string bare = "unit that ";  // "while its unit is below Half-strength"
            cond = e.value("who", std::string()) == "army" ? "for each " + u
                   : u.rfind(bare, 0) == 0               ? "while its unit " + u.substr(bare.size())
                                                         : "while its unit is " + a_unit(u);
        }
        if (on_battlefield) cond += std::string(cond.empty() ? "" : ", ") + "while it is on the battlefield";
        if (!cond.empty()) card.when = card.when == "Always" ? capitalised(cond) : card.when + ", " + cond;
    }
    if (e.contains("models")) {  // M158 (D-164, W3); M164 (D-170): "armed" models
        const std::string m = "for its " + unit_words(e.at("models"), "models");
        card.when = card.when == "Always" ? capitalised(m) : card.when + ", " + m;
    }
    card.who = who_words(e.value("who", std::string("unit")));
    // M167 (D-173): a selected_to_fight trigger's enemy unit (Mischief Makers), not an attacking unit's target.
    if (e.value("who", std::string()) == "trigger" && e.contains("when") && e.at("when").value("on", Json()) == "selected_to_fight") {
        card.who = "that enemy unit";
    }
    if (e.contains("when") && e.at("when").is_object() && e.at("when").contains("holders")) card.who = "that unit";  // D-244
    card.effect = effect_words(Json::array({e}), r.json.value("values", Json()));
    // M211b (D-244): an Order whose definition holds nothing ("On My Signal") does what the record's rules heard by the units
    // it affects do (a trigger's "holders").
    if (e.contains("order") && e.value("do", Json::array()).empty()) {
        card.effect.clear();
        for (std::uint32_t i = 0; i < effects.size(); ++i) {
            const Json when = effects.at(i).value("when", Json());
            if (!when.is_object() || !when.contains("holders") || when.at("holders").value("order", Json()) != e.at("order")) continue;
            const RuleCard rule = rule_card(state, record, i);
            std::string does = rule.effect;
            if (!does.empty()) does[0] = static_cast<char>(std::tolower(static_cast<unsigned char>(does[0])));
            if (!does.empty() && does.back() == '.' && !rule.limit.empty()) does = does.substr(0, does.size() - 1) + " (" + rule.limit + ").";
            card.effect += (card.effect.empty() ? "" : " ") + rule.when + ": " + does;
        }
    }
    std::string limit = e.value("limit", std::string());
    std::replace(limit.begin(), limit.end(), '_', ' ');
    // Codex on PR 121 (D-170): a limit shared by the army's units with the rule.
    if (!limit.empty() && e.value("limit_for", std::string()) == "army") limit += " for the army";
    if (!limit.empty() && e.value("limit_for", std::string()) == "unit") limit += " per unit";  // M178 (D-195, F8)
    // M178 (D-195, F4): a limit shared with an earlier effect of the rule.
    if (!limit.empty() && e.contains("limit_as")) limit += ", shared with its use " + text_of(e.at("limit_as"));
    card.limit = limit;
    card.optional = e.value("decision", std::string()) == "optional";
    return card;
}

std::string rule_card_line(const RuleCard& card) {
    std::string head = card.name;
    std::string notes = card.optional ? "optional" : "";
    if (!card.limit.empty()) notes += (notes.empty() ? "" : ", ") + card.limit;
    if (!notes.empty()) head += " (" + notes + ")";
    return head + ". WHEN: " + card.when + ". FOR: " + card.who + ". EFFECT: " + card.effect;
}

namespace {

// M182a (D-201): the JSON of the effect's choose step a ChooseRuleOption is about: the running rule's choose step when
// it is this effect's (the n-th "choose" of its "do", as its n-th RecordChoose), else the effect's first. nullptr: none.
const Json* choose_step_json(const core::GameState& state, std::uint32_t record, std::uint32_t effect) {
    if (!state.army_rules || record >= state.army_rules->records.size()) return nullptr;
    const core::RuleRecord& r = state.army_rules->records[record];
    if (!r.json.contains("effects") || effect >= r.json.at("effects").size()) return nullptr;
    const Json& e = r.json.at("effects").at(effect);
    if (!e.contains("do") || !e.at("do").is_array()) return nullptr;
    std::size_t nth = 0;
    if (const core::RuleResolution* res = state.flow.rule_running ? &*state.flow.rule_running : nullptr;
        res != nullptr && res->rule.record == record && res->rule.effect == effect && effect < r.effects.size()) {
        const std::vector<core::RecordStep>& steps = r.effects[effect].steps;
        if (res->step >= steps.size() || !std::holds_alternative<core::RecordChoose>(steps[res->step])) return nullptr;
        for (std::size_t i = 0; i < res->step; ++i) nth += std::holds_alternative<core::RecordChoose>(steps[i]) ? 1 : 0;
    }
    for (const Json& d : e.at("do")) {
        if (!d.is_object() || !d.contains("choose")) continue;
        if (nth == 0) return &d.at("choose");
        --nth;
    }
    return nullptr;
}

// One option of a choose step in words: core's label where it words the option (a named option's "Name (its words)",
// a nameless one's "[LETHAL HITS]": the labels the decision's buttons always had), else the name with its blocks' words
// from block_words, or those words alone for a nameless option (core gives "Option N" for a block it can't word).
std::string choose_option_words(const core::GameState& state, std::uint32_t record, std::uint32_t effect, const Json& c,
                                std::uint32_t option) {
    const std::string label = core::rule_option_label(state, record, effect, option);
    if (c.is_object() && !c.contains("options")) return label;
    const Json& opts = c.is_object() ? c.at("options") : c;
    if (!opts.is_array() || option >= opts.size()) return label;  // an objective marker: core's label
    const bool named = c.is_object() && c.contains("names") && option < c.at("names").size();
    const std::string name = named ? c.at("names").at(option).get<std::string>() : std::string();
    if (label != "Option " + std::to_string(option + 1) && label != name) return label;
    std::string words;
    for (const Json& d : opts.at(option)) words += (words.empty() ? "" : ", ") + block_words(d);
    if (named) return words.empty() ? name : name + " (" + words + ")";
    return words.empty() ? label : words;
}

}  // namespace

std::string rule_option_words(const core::GameState& state, std::uint32_t record, std::uint32_t effect,
                              std::uint32_t option) {
    const Json* c = option == core::kEveryOption ? nullptr : choose_step_json(state, record, effect);
    if (c == nullptr) return core::rule_option_label(state, record, effect, option);
    if ((option & core::kOptionSet) != 0) {
        // M181b (D-199, F5): a set of options ("up to 2"): each held, in the options' order.
        std::string out;
        for (std::uint32_t k = 0; k < 31; ++k) {
            if (core::option_set_holds(option, k)) out += (out.empty() ? "" : " and ") + choose_option_words(state, record, effect, *c, k);
        }
        return out.empty() ? core::rule_option_label(state, record, effect, option) : out;
    }
    return choose_option_words(state, record, effect, *c, option);
}

std::string explosives_tooltip(const core::GameState& state, core::UnitId unit) {
    int range_in = 8;
    if (const core::Unit* thrower = state.find_unit(unit); thrower != nullptr) {
        if (const std::optional<core::RecordExplosivesRange> r = core::record_explosives(state, *thrower)) range_in = r->range_in;
    }
    return "Explosives (15.05): one model of the unit throws at an unengaged enemy unit within " +
           std::to_string(range_in) + "\" that it can see: six D6, each 4+ is a mortal wound. The unit can still shoot "
           "afterwards.";
}

std::string lifetime_text(core::RuleLifetime lifetime) { return lifetime_words(std::string(core::to_string(lifetime))); }

int rule_choice_up_to(const core::GameState& state, std::uint32_t record, std::uint32_t effect) {
    const Json* c = choose_step_json(state, record, effect);
    return c != nullptr && c->is_object() ? c->value("up_to", 0) : 0;
}

bool shoot_step_stratagem_does_nothing(const core::GameState& state, const core::GameAction& action) {
    if (!state.pending || !std::holds_alternative<core::decision::Shoot>(state.pending->kind)) return false;
    const auto* use = std::get_if<core::action::UseStratagem>(&action);
    if (use == nullptr || core::is_core_stratagem(use->stratagem)) return false;
    // M210 (D-240, LA3): CALLOUS SACRIFICE is for the other units' attacks: its unit need not shoot.
    if (const core::RuleRecord* r = core::faction_stratagem_record(state, use->stratagem)) {
        for (const core::RecordEffect& e : r->effects) {
            for (const core::RecordBlock& b : e.blocks) {
                if (std::holds_alternative<core::RecordTargetsUnengaged>(b)) return false;
            }
        }
    }
    return !shooting_type_only_refusal(state, use->unit) && shooter_refusal_text(state, use->unit).has_value();
}

std::vector<DecisionCard> decision_cards(const core::GameState& state) {
    std::vector<DecisionCard> out;
    if (!state.pending || !state.army_rules) return out;  // army rules off: nothing new (D-155)
    const auto add_stratagem = [&](core::Stratagem s, const std::vector<core::GameAction>& legal) {
        for (const DecisionCard& c : out) {
            if (c.stratagem && c.stratagem->name == core::stratagem_label(state, s)) return;
        }
        DecisionCard card;
        card.stratagem = any_stratagem_card(state, s);
        if (!card.stratagem) return;
        for (const core::GameAction& a : legal) {
            const auto* u = std::get_if<core::action::UseStratagem>(&a);
            if (u == nullptr || u->stratagem != s || !u->discount) continue;
            card.discount = core::record_name(state, u->discount->record) + " can make it cheaper (15.01.01)";
            break;
        }
        out.push_back(std::move(card));
    };
    const auto add_rule = [&](std::uint32_t record, std::uint32_t effect) {
        DecisionCard card;
        card.rule = rule_card(state, record, effect);
        if (card.rule->name.empty()) return;
        for (const DecisionCard& c : out) {
            if (c.rule && *c.rule == *card.rule) return;
        }
        out.push_back(std::move(card));
    };
    const core::Side side = state.pending->side;
    if (const std::optional<core::WindowInfo> w = core::window_info(state)) {
        const std::vector<core::GameAction> legal =
            core::records_in_play(state) ? core::legal_actions(state, side) : std::vector<core::GameAction>{};
        for (const core::StratagemOption& o : w->options) add_stratagem(o.stratagem, legal);
        for (const core::GameAction& a : legal) {
            if (const auto* u = std::get_if<core::action::UseRule>(&a)) add_rule(u->record, u->effect);
        }
        return out;
    }
    const core::DecisionKind& k = state.pending->kind;
    if (std::holds_alternative<core::decision::Shoot>(k)) {
        const std::vector<core::GameAction> legal = core::legal_actions(state, side);
        for (const core::GameAction& a : legal) {
            const auto* u = std::get_if<core::action::UseStratagem>(&a);
            if (u == nullptr || shoot_step_stratagem_does_nothing(state, a)) continue;  // D-185 (item 4)
            add_stratagem(u->stratagem, legal);
        }
        return out;
    }
    // A rule's own decision: the running rule's card (D-150's choices and selections, D-151's heals and returns, D-152's
    // moves and redeploys, D-153's fight on death).
    if (state.flow.rule_running && core::records_in_play(state)) {
        const core::RuleResolution& res = *state.flow.rule_running;
        const core::RuleRecord* r = res.rule.record < state.army_rules->records.size()
                                        ? &state.army_rules->records[res.rule.record]
                                        : nullptr;
        if (r != nullptr && r->stratagem) {
            add_stratagem(core::record_stratagem(res.rule.record), {});
        } else {
            add_rule(res.rule.record, res.rule.effect);
        }
    }
    return out;
}

std::vector<EffectChoice> effect_choices(const core::GameState& state, std::optional<core::ModelId> model) {
    std::vector<EffectChoice> out;
    const core::StratagemEffect* e = pending_selection(state);
    if (e == nullptr) return out;
    const std::vector<core::GameAction> legal = core::legal_actions(state, state.pending->side);
    const core::Unit* unit = state.find_unit(e->unit);
    for (const core::Unit& enemy : state.units) {  // unit order
        for (const core::GameAction& a : legal) {  // model order: the first legal model for this enemy unit
            const auto* s = std::get_if<core::action::SelectModelAndEnemy>(&a);
            if (s == nullptr || s->enemy != enemy.id) continue;
            if (model && s->model != *model) continue;  // D-100 (M98): the model chosen on the board
            std::string label = unit_display_name(state, enemy.id) + " (model " + std::to_string(s->model.v);
            if (e->stratagem == core::Stratagem::CrushingImpact && unit != nullptr) {
                for (const core::Model& m : unit->models) {
                    if (m.id != s->model) continue;
                    const int dice = core::effect_dice(state, e->stratagem, *unit, m);
                    label += ", T" + std::to_string(core::toughness(state, *unit, m)) + ": " + std::to_string(dice) + " dice";
                }
            }
            out.push_back(EffectChoice{a, label + ")", enemy.id, s->model});
            break;
        }
    }
    return out;
}

std::optional<std::string> effect_refusal_text(const core::GameState& state, core::UnitId enemy,
                                               std::optional<core::ModelId> model) {
    const core::StratagemEffect* e = pending_selection(state);
    if (e == nullptr) return std::nullopt;
    const core::Unit* unit = state.find_unit(e->unit);
    const core::Unit* target = state.find_unit(enemy);
    if (unit == nullptr || unit->models.empty() || target == nullptr || target->side == unit->side ||
        core::is_destroyed(*target)) {
        return std::nullopt;
    }
    std::optional<core::ModelId> m = model;
    if (!m) {
        // The model closest to the enemy unit (01.04, edge to edge; ties keep the first in unit order).
        std::optional<float> closest;
        for (const core::Model& x : unit->models) {
            const std::optional<float> d = core::model_distance_to_unit(core::pose_of(x), *target);
            if (d && (!closest || *d < *closest)) {
                closest = d;
                m = x.id;
            }
        }
        if (!m) m = unit->models.front().id;
    }
    const core::ValidationResult v =
        core::validate_action(state, state.pending->side, core::action::SelectModelAndEnemy{*m, enemy});
    if (v.ok() || v.reasons.empty()) return std::nullopt;
    return v.reasons.front();
}

std::string effect_headline(const core::GameState& state) {
    const core::StratagemEffect* e = pending_selection(state);
    if (e == nullptr) return "";
    return std::string(core::stratagem_name(e->stratagem)) + ": pick the enemy unit (" +
           std::string(core::stratagem_rule(e->stratagem)) + ")";
}

std::string effect_hint(const core::GameState& state) {
    const core::StratagemEffect* e = pending_selection(state);
    if (e == nullptr) return "";
    if (e->stratagem == core::Stratagem::Explosives) {
        return "One model of " + unit_display_name(state, e->unit) +
               " throws at an unengaged enemy unit within 8\" that it can see: six D6, each 4+ is a mortal wound.";
    }
    return "A model of " + unit_display_name(state, e->unit) +
           " engaged with the enemy unit rolls a D6 per point of its T: each 5+ is a mortal wound on the enemy unit, "
           "each 1 one on your unit (at most 6 each).";
}

StratagemPicks::StratagemPicks(const core::GameState& state) : info_(core::window_info(state)) {
    if (info_ && state.pending && core::records_in_play(state)) {
        // M149 (D-151): the faction stratagems' answers and the 15.01.01 cost changes, each a button worded by
        // action_label; the cards' words for the hint.
        records_ = true;
        legal_ = core::legal_actions(state, state.pending->side);
        for (const core::GameAction& a : legal_) {
            const auto* u = std::get_if<core::action::UseStratagem>(&a);
            if (u == nullptr || (core::is_core_stratagem(u->stratagem) && !u->discount)) continue;
            extra_.push_back(ReactionChoice{a, action_label(state, a), u->unit});
        }
        for (const core::StratagemOption& o : info_->options) {
            if (core::is_core_stratagem(o.stratagem)) continue;
            faction_hint_ += (faction_hint_.empty() ? "" : " ") + stratagem_card_line(state, o.stratagem);
        }
    }
    if (info_ && !info_->rule_options.empty() && state.pending) {
        // M147 (D-149): the engine's UseRule answers, each a button.
        for (const core::GameAction& a : core::legal_actions(state, state.pending->side)) {
            if (std::holds_alternative<core::action::UseRule>(a)) rules_.push_back(RuleChoice{a, action_label(state, a)});
        }
    }
    if (!info_ || info_->whole_roll) return;
    // The only pickable die (a damage or advance roll) is picked already: one click less.
    const auto n = std::count(info_->pickable.begin(), info_->pickable.end(), true);
    if (n == 1) picked_ = static_cast<std::size_t>(std::find(info_->pickable.begin(), info_->pickable.end(), true) -
                                                   info_->pickable.begin());
}

bool StratagemPicks::offers_faction() const {
    return info_ && std::any_of(info_->options.begin(), info_->options.end(), [](const core::StratagemOption& o) {
               return !core::is_core_stratagem(o.stratagem);
           });
}

bool StratagemPicks::offers_core() const {
    return info_ && std::any_of(info_->options.begin(), info_->options.end(), [](const core::StratagemOption& o) {
               return core::is_core_stratagem(o.stratagem);
           });
}

std::vector<ReactionChoice> StratagemPicks::discounted() const {
    std::vector<ReactionChoice> out;
    if (!info_ || reaction_window()) return out;
    for (const ReactionChoice& c : extra_) {
        const auto& u = std::get<core::action::UseStratagem>(c.action);
        if (u.stratagem == core::Stratagem::CommandReroll && !info_->whole_roll && u.die != picked_) continue;
        out.push_back(c);
    }
    return out;
}

bool StratagemPicks::offers(core::Stratagem s) const {
    if (!info_) return false;
    return std::any_of(info_->options.begin(), info_->options.end(),
                       [s](const core::StratagemOption& o) { return o.stratagem == s; });
}

int StratagemPicks::cost(core::Stratagem s) const {
    if (!info_) return 0;
    for (const core::StratagemOption& o : info_->options) {
        if (o.stratagem == s) return o.cost;
    }
    return 0;
}

bool StratagemPicks::pickable(std::size_t die) const {
    if (!info_ || info_->whole_roll) return false;
    if (die < info_->pickable.size() && info_->pickable[die]) return true;
    return std::any_of(info_->rule_options.begin(), info_->rule_options.end(), [die](const core::RuleOption& o) {
        return die < o.pickable.size() && o.pickable[die];
    });
}

void StratagemPicks::pick(std::size_t die) {
    if (!pickable(die)) return;
    picked_ = picked_ == die ? std::nullopt : std::optional<std::size_t>(die);
    picked_by_hand_ = picked_.has_value();
}

void StratagemPicks::click(std::size_t die) {
    if (picked_ == die && !picked_by_hand_) {
        picked_by_hand_ = true;
        return;
    }
    pick(die);
}

std::vector<RollOffer> StratagemPicks::roll_offers() const {
    std::vector<RollOffer> out;
    if (!info_ || reaction_window()) return out;
    const auto face = [this](std::size_t die) {
        return die < info_->faces.size() ? std::to_string(info_->faces[die]) : std::string("die");
    };
    const auto dice_words = [&face](const std::vector<std::size_t>& dice) {
        std::string s;
        for (std::size_t i = 0; i < dice.size(); ++i) {
            s += (i == 0 ? "" : i + 1 == dice.size() ? " and the " : ", the ") + face(dice[i]);
        }
        return s;
    };
    const std::string reroll_what = info_->whole_roll ? "Re-roll the whole roll"
                                    : picked_        ? "Re-roll the " + face(*picked_)
                                                     : std::string();
    if (const auto plain = command_reroll()) {
        out.push_back({*plain, "Command Re-roll", std::to_string(cost(core::Stratagem::CommandReroll)) + " CP", reroll_what,
                       picked_.has_value()});
    }
    for (const ReactionChoice& c : discounted()) {
        // "Command Re-roll (0 CP, Lord of Chaos): re-roll die 2 (a 1)": the price is what its brackets say.
        const auto& u = std::get<core::action::UseStratagem>(c.action);
        const std::size_t open = c.label.find(" (");
        const std::size_t close = c.label.find("):", open == std::string::npos ? 0 : open);
        const bool cut = open != std::string::npos && close != std::string::npos;
        out.push_back({c.action, cut ? c.label.substr(0, open) : c.label,
                       cut ? c.label.substr(open + 2, close - open - 2) : std::string(),
                       u.stratagem == core::Stratagem::CommandReroll ? reroll_what : std::string("Use it"),
                       picked_ && u.die == picked_});
    }
    // A rule's answers on one die wait for that die's pick, unless it is the rule's only answer.
    std::vector<RollOffer> on_other_dice;
    for (const RuleChoice& c : rules_) {
        const auto& use = std::get<core::action::UseRule>(c.action);
        const auto same_rule = [&use](const RuleChoice& x) {
            const auto& o = std::get<core::action::UseRule>(x.action);
            return o.record == use.record && o.effect == use.effect && o.block == use.block;
        };
        const core::RuleOption* option = nullptr;
        for (const core::RuleOption& o : info_->rule_options) {
            if (o.ref == core::RuleBlockRef{use.record, use.effect, use.block}) option = &o;
        }
        const std::size_t colon = c.label.find(": ");
        RollOffer offer{c.action, option != nullptr ? option->name : c.label.substr(0, colon), "", "", false};
        if (option != nullptr && option->limit != core::RuleLimit::None) offer.price = std::string(core::limit_words(option->limit));
        if (option != nullptr && option->set_to) {
            offer.what = "Change the " + dice_words(use.dice) + " to a " + std::to_string(*option->set_to);
        } else if (option != nullptr && option->whole_roll) {
            offer.what = "Re-roll the whole roll";
        } else if (use.dice.size() > 3) {
            offer.what = "Re-roll " + std::to_string(use.dice.size()) + " dice";
        } else {
            offer.what = "Re-roll the " + dice_words(use.dice);
        }
        const bool only = std::count_if(rules_.begin(), rules_.end(), same_rule) == 1;
        const bool picked = picked_ && std::find(use.dice.begin(), use.dice.end(), *picked_) != use.dice.end();
        // Every die of a whole roll is changed with it; several dice re-rolled one by one aren't the picked die's answer.
        offer.on_picked = picked_ && ((picked && use.dice.size() == 1) || (option != nullptr && option->whole_roll));
        if (use.dice.size() != 1 || only || picked) {
            out.push_back(std::move(offer));
        } else {
            on_other_dice.push_back(std::move(offer));
        }
    }
    // Several dice added together are one answer, named by its first die: a pick of another of them shows every answer.
    if (picked_ && out.empty()) out = std::move(on_other_dice);
    std::stable_partition(out.begin(), out.end(), [](const RollOffer& o) { return o.on_picked; });
    return out;
}

bool StratagemPicks::space_uses() const {
    if (!picked_by_hand()) return false;
    const std::vector<RollOffer> offers = roll_offers();
    return !offers.empty() && offers.front().on_picked;
}

bool StratagemPicks::needs_pick() const {
    if (!info_ || reaction_window() || info_->whole_roll || picked_) return false;
    for (std::size_t i = 0; i < info_->faces.size(); ++i) {
        if (pickable(i)) return true;
    }
    return false;
}

bool StratagemPicks::reroll_ready() const {
    if (!offers(core::Stratagem::CommandReroll) || (!info_->whole_roll && !picked_.has_value())) return false;
    // M180 (D-197): with records in play the window can offer Command Re-roll only through a 15.01.01 change that
    // ignores once per phase (Cherub): the plain use is then not legal, and only discounted()'s buttons are.
    if (!records_) return true;
    const core::GameAction plain = core::action::UseStratagem{core::Stratagem::CommandReroll, info_->unit.value(),
                                                              info_->whole_roll ? std::nullopt : picked_};
    return std::find(legal_.begin(), legal_.end(), plain) != legal_.end();
}

std::optional<core::GameAction> StratagemPicks::command_reroll() const {
    if (!reroll_ready()) return std::nullopt;
    return core::action::UseStratagem{core::Stratagem::CommandReroll, info_->unit.value(),
                                      info_->whole_roll ? std::nullopt : picked_};
}

std::optional<core::GameAction> StratagemPicks::insane_bravery() const {
    if (!offers(core::Stratagem::InsaneBravery)) return std::nullopt;
    return core::action::UseStratagem{core::Stratagem::InsaneBravery, info_->unit.value(), std::nullopt};
}

std::string StratagemPicks::reroll_label() const {
    return "Command Re-roll (" + std::to_string(cost(core::Stratagem::CommandReroll)) + " CP)";
}

std::string StratagemPicks::insane_bravery_label() const {
    return "Insane Bravery (" + std::to_string(cost(core::Stratagem::InsaneBravery)) + " CP)";
}

// D-181 (item 3): " - 12 shots, about 2 hits (only 6s hit)": the unit's ranged attacks (each weapon's A, a random A at
// its average), and a sixth of them; the targets' range and visibility are the engine's to check when it shoots.
std::string overwatch_estimate(const core::GameState& state, core::UnitId unit) {
    const core::Unit* u = state.find_unit(unit);
    if (u == nullptr) return "";
    double shots = 0.0;
    for (const core::Model& m : u->models) {
        for (const core::Weapon& w : m.weapons) {
            if (w.profiles.empty() || w.profiles.front().kind != core::WeaponKind::Ranged) continue;
            const core::DiceExpr& a = w.profiles.front().attacks;
            shots += (a.min_value() + a.max_value()) / 2.0;
        }
    }
    if (shots <= 0.0) return " - no ranged weapons";
    const double hits = shots / 6.0;
    char text[96];
    std::snprintf(text, sizeof(text), " - %.0f shots, about %.1f hits (only 6s hit)", shots, hits);
    return text;
}

std::vector<ReactionChoice> StratagemPicks::reactions(const core::GameState& state) const {
    std::vector<ReactionChoice> out;
    if (!reaction_window()) return out;
    // M149 (D-151): with records in play, a core answer the side can't pay without a cost change is not a button.
    const auto offered = [this](const core::GameAction& a) {
        return !records_ || std::find(legal_.begin(), legal_.end(), a) != legal_.end();
    };
    const auto push = [&out, &offered](ReactionChoice c) {
        if (offered(c.action)) out.push_back(std::move(c));
    };
    for (const core::StratagemOption& o : info_->options) {
        if (!core::is_core_stratagem(o.stratagem)) continue;  // M149 (D-151): its answers are extra_'s
        // "Fire Overwatch (1 CP)", or Heroic Intervention's mode: "Leap to Defend (1 CP)".
        const std::string head = (o.mode ? std::string(core::stratagem_mode_name(*o.mode)) : o.name) + " (" +
                                 std::to_string(o.cost) + " CP): ";
        for (const core::UnitId u : o.targets) {
            if (core::selects_model(o.stratagem)) {
                // M112 (D-114): 15.03 Epic Challenge: one answer per CHARACTER model, "Epic Challenge (1 CP): Chaos
                // Lord (3), model 3".
                for (const core::ModelId m : o.models) {
                    push(ReactionChoice{core::action::UseStratagem{o.stratagem, u, std::nullopt, o.mode, m},
                                        head + unit_display_name(state, u) + ", model " + std::to_string(m.v), u});
                }
                continue;
            }
            std::string label = head + unit_display_name(state, u);
            // D-181 (item 3): whether Fire Overwatch is worth it: the unit's ranged shots and the hits to expect.
            if (o.stratagem == core::Stratagem::FireOverwatch) label += overwatch_estimate(state, u);
            push(ReactionChoice{core::action::UseStratagem{o.stratagem, u, std::nullopt, o.mode}, label, u});
        }
    }
    out.insert(out.end(), extra_.begin(), extra_.end());  // M149 (D-151)
    return out;
}

std::string StratagemPicks::decline_label() const {
    if (reaction_window()) return window_decline_label(*info_);  // D-097; M169 (D-176): a rule's use only, "Decline"
    return info_ && info_->timing == core::WindowTiming::BeforeRoll ? "Roll normally" : "Keep the roll";
}

std::string StratagemPicks::headline() const {
    if (!info_) return "";
    if (offers_faction() && !offers_core()) {
        // M149 (D-151): "Use ENDLESS IRE? (15.01)", with the records' triggered rules of the moment.
        std::string names;
        for (const core::StratagemOption& o : info_->options) names += (names.empty() ? "" : ", ") + o.name;
        for (const core::RuleOption& o : info_->rule_options) {
            if (names.find(o.name) == std::string::npos) names += ", " + o.name;
        }
        return "Use " + names + "? (15.01)";
    }
    // D-097 (M96): the windows that follow no roll, by what they offer.
    if (offers(core::Stratagem::CrushingImpact)) return "Crushing Impact? (15.06)";  // D-099 (M97)
    // M110 (D-112): the end of the opponent's Movement phase can offer both 15.08 and 15.07 (one of them is used).
    if (offers(core::Stratagem::FireOverwatch) && offers(core::Stratagem::RapidIngress)) {
        return "Fire Overwatch or Rapid Ingress? (15.08, 15.07)";
    }
    if (offers(core::Stratagem::RapidIngress)) return "Rapid Ingress? (15.07)";
    if (offers(core::Stratagem::FireOverwatch)) return "Fire Overwatch? (15.08)";
    if (offers(core::Stratagem::HeroicIntervention)) return "Heroic Intervention? (15.11)";
    if (offers(core::Stratagem::Counteroffensive)) return "Counteroffensive? (15.12)";
    if (offers(core::Stratagem::EpicChallenge)) return "Epic Challenge? (15.03)";  // M112 (D-114)
    if (offers(core::Stratagem::Smokescreen)) return "Smokescreen? (15.10)";
    if (info_->timing == core::WindowTiming::BeforeRoll) return "Insane Bravery? (15.04)";
    if (!info_->rule_options.empty() && info_->rule_options.front().triggered) {
        // M148 (D-150): the records' triggered rules of this moment.
        std::string names;
        for (const core::RuleOption& o : info_->rule_options) {
            if (names.find(o.name) == std::string::npos) names += (names.empty() ? "" : ", ") + o.name;
        }
        return "Use " + names + "? (D-150)";
    }
    if (info_->options.empty() && !info_->rule_options.empty()) {
        // M147 (D-149): only a record's optional re-roll or roll change.
        const bool set = std::all_of(info_->rule_options.begin(), info_->rule_options.end(),
                                     [](const core::RuleOption& o) { return o.set_to.has_value(); });
        return set ? "Change the roll? (01.05.08)" : "Re-roll? (01.05.02)";
    }
    return "Command Re-roll? (15.02)";
}

std::string StratagemPicks::hint() const {
    if (!info_) return "";
    if (!offers_faction()) return base_hint();
    // M149 (D-151): the faction stratagems' cards, worded from their records (D-135).
    if (!offers_core()) {
        std::string s = "You have " + std::to_string(info_->command_points) + " CP. " + faction_hint_;
        for (const core::RuleOption& o : info_->rule_options) s += " Or " + o.name + ".";
        return s;
    }
    return base_hint() + " Or " + faction_hint_;
}

std::string StratagemPicks::short_hint() const {
    if (!info_) return "";
    if (!offers_faction()) return base_hint();
    const std::string cards = " Each stratagem's card is under the buttons.";
    if (!offers_core()) return "You have " + std::to_string(info_->command_points) + " CP." + cards;
    return base_hint() + cards;
}

std::string StratagemPicks::base_hint() const {
    const std::string cp = std::to_string(info_->command_points) + " CP";
    if (offers(core::Stratagem::CrushingImpact)) {
        return "You have " + cp + ". Crushing Impact: a model of your unit engaged with an enemy unit rolls a D6 per "
               "point of its T: each 5+ is a mortal wound on that enemy unit, each 1 one on your unit (at most 6 each).";
    }
    // M110 (D-112): 15.07 Rapid Ingress.
    const std::string rapid = "Rapid Ingress: one of your units in strategic reserves arrives now by an ingress move "
                              "(wholly within 6\" of a battlefield edge, more than 8\" from every enemy unit, not in the "
                              "opponent's zone before battle round 3; Deep Strike: anywhere more than 8\" away).";
    if (offers(core::Stratagem::FireOverwatch)) {
        return "You have " + cp + ". Fire Overwatch: one of your unengaged units shoots now at one visible enemy unit "
               "within 24\" (snap shooting: only a 6 hits, and it is not critical). On average 1 shot in 6 hits, so it is "
               "worth 1 CP for a unit with many shots; each button says how many." +
               (offers(core::Stratagem::RapidIngress) ? " Or " + rapid : std::string());
    }
    if (offers(core::Stratagem::RapidIngress)) return "You have " + cp + ". " + rapid;
    if (offers(core::Stratagem::HeroicIntervention)) {
        return "You have " + cp + ". Heroic Intervention: one of your units charges now. Leap to Defend: only at an "
               "enemy unit that made a charge move this phase. Into the Fray (+1 CP): at any enemy unit within 6\", "
               "the roll at most 6.";
    }
    if (offers(core::Stratagem::Counteroffensive)) {
        return "You have " + cp + ". Counteroffensive: one of your units eligible to fight gains Fights First until "
               "the end of the phase and must be the next unit you select to fight.";
    }
    if (offers(core::Stratagem::EpicChallenge)) {  // M112 (D-114)
        return "You have " + cp + ". Epic Challenge: the CHARACTER model you pick has [PRECISION] on its melee weapons "
               "until the end of the phase (its attacks can pick out a visible CHARACTER's allocation group).";
    }
    if (offers(core::Stratagem::Smokescreen)) {
        return "You have " + cp + ". Smokescreen: until the end of the phase, attacks at your SMOKE unit, or at a unit "
               "the attacking model can't fully see because of it, give the target the benefit of cover.";
    }
    if (info_->timing == core::WindowTiming::BeforeRoll) {
        return "You have " + cp + ". Insane Bravery passes this battle-shock test with no dice rolled, once per battle.";
    }
    if (!info_->rule_options.empty() && info_->rule_options.front().triggered) {
        // M148 (D-150): "Dark Pacts (once per battle)." Each its button; declining is the first answer.
        std::string s;
        for (const core::RuleOption& o : info_->rule_options) {
            if (!s.empty()) s += " ";
            s += o.name;
            if (o.limit != core::RuleLimit::None) s += " (" + std::string(core::limit_words(o.limit)) + ")";
            s += ".";
        }
        return "You can use: " + s + " Or decline.";
    }
    if (info_->options.empty() && !info_->rule_options.empty()) {
        // M147 (D-149): "Mark of Legend (once per turn): re-roll one die."
        std::string s;
        for (const core::RuleOption& o : info_->rule_options) {
            if (!s.empty()) s += " ";
            s += o.name;
            if (o.limit != core::RuleLimit::None) s += " (" + std::string(core::limit_words(o.limit)) + ")";
            if (o.set_to) {
                s += ": set one die to " + std::to_string(*o.set_to) + ".";
            } else if (o.dice == core::RecordDice::One) {
                s += o.whole_roll ? ": re-roll the whole roll." : ": re-roll one die.";
            } else if (o.dice == core::RecordDice::Ones) {
                s += ": re-roll the 1s.";
            } else {
                s += ": re-roll any of the dice.";
            }
        }
        return s + " A die is re-rolled only once.";
    }
    const std::string rules = info_->rule_options.empty() ? std::string() : " Or use a rule's re-roll (its buttons).";
    if (info_->whole_roll) return "You have " + cp + ". Command Re-roll re-rolls the whole charge roll." + rules;
    return "You have " + cp + ". Click a die to pick the one to re-roll (a die is re-rolled only once)." + rules;
}

}  // namespace wh40k::client
