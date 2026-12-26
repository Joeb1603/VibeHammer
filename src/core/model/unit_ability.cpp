#include "core/model/unit_ability.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <string_view>
#include <type_traits>
#include <utility>

#include "core/data/load_error.hpp"
#include "core/model/unit.hpp"

namespace wh40k::core {

namespace {

using namespace unit_ability;

// Lower-cases ASCII, maps hyphens (also U+2010..U+2013 in UTF-8) to a space and collapses whitespace:
// "Super-Heavy Walker" -> "super heavy walker".
std::string normalise(std::string_view text) {
    std::string out;
    bool pending_space = false;
    auto put = [&](char c) {
        if (c == ' ') {
            pending_space = !out.empty();
            return;
        }
        if (pending_space) {
            out += ' ';
            pending_space = false;
        }
        out += c;
    };
    for (std::size_t i = 0; i < text.size(); ++i) {
        const auto c = static_cast<unsigned char>(text[i]);
        if (c == 0xE2 && i + 2 < text.size() && static_cast<unsigned char>(text[i + 1]) == 0x80) {
            const auto c3 = static_cast<unsigned char>(text[i + 2]);
            if (c3 >= 0x90 && c3 <= 0x93) {
                put(' ');
                i += 2;
                continue;
            }
        }
        if (c == '-' || c == '_' || std::isspace(c) != 0) {
            put(' ');
            continue;
        }
        put(static_cast<char>(std::tolower(c)));
    }
    return out;
}

// The core abilities a name can start with, in their datasheet spelling, and whether their form has an X.
struct BaseName {
    std::string_view display;
    std::string_view normalised;
    bool has_x;
};
constexpr std::array kBaseNames{
    BaseName{"Deadly Demise", "deadly demise", true},
    BaseName{"Deep Strike", "deep strike", false},
    BaseName{"Feel No Pain", "feel no pain", true},
    BaseName{"Fights First", "fights first", false},
    BaseName{"Firing Deck", "firing deck", true},
    BaseName{"Hover", "hover", false},
    BaseName{"Infiltrators", "infiltrators", false},
    BaseName{"Leader", "leader", false},
    BaseName{"Lone Operative", "lone operative", false},  // the X" form is optional (24.24)
    BaseName{"Scouts", "scouts", true},
    BaseName{"Stealth", "stealth", false},
    BaseName{"Support", "support", false},
    BaseName{"Super-Heavy Walker", "super heavy walker", false},
    BaseName{"Damaged", "damaged", true},
};

// A whole positive number ("2", "15"); nullopt otherwise.
std::optional<int> positive_int(std::string_view s) {
    if (s.empty() || s.size() > 3) return std::nullopt;
    int v = 0;
    for (const char c : s) {
        if (std::isdigit(static_cast<unsigned char>(c)) == 0) return std::nullopt;
        v = v * 10 + (c - '0');
    }
    return v > 0 ? std::optional<int>{v} : std::nullopt;
}

// A distance in inches: a number followed by an inch mark ("8\"", and the typographic U+2033 and U+201D).
std::optional<int> inches(std::string_view s) {
    for (const std::string_view mark : {std::string_view{"\""}, std::string_view{"\xE2\x80\xB3"},
                                        std::string_view{"\xE2\x80\x9D"}}) {
        if (s.size() > mark.size() && s.substr(s.size() - mark.size()) == mark) {
            return positive_int(s.substr(0, s.size() - mark.size()));
        }
    }
    return std::nullopt;
}

// M172 (D-179): `s` begins with a word: two letters or more, up to a space or the end.
bool starts_with_word(std::string_view s) {
    const std::string_view first = s.substr(0, s.find(' '));
    return first.size() >= 2 && std::all_of(first.begin(), first.end(), [](char c) {
               return std::isalpha(static_cast<unsigned char>(c)) != 0;
           });
}

// The ability `base` with X `x` (already normalised, empty when the name has none); nullopt when unreadable.
std::optional<UnitAbility> with_x(std::string_view base, std::string_view x) {
    if (base == "deadly demise") {
        std::string upper(x);
        for (char& c : upper) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        try {
            const DiceExpr e = parse_dice_expr(upper);
            if (e.min_value() < 1) return std::nullopt;
            return DeadlyDemise{e};
        } catch (const DataError&) {
            return std::nullopt;
        }
    }
    if (base == "feel no pain") {
        if (x.size() < 2 || x[1] != '+' || x[0] < '2' || x[0] > '6') return std::nullopt;
        FeelNoPain f{x[0] - '0'};
        const std::string_view rest = x.substr(2);
        if (rest.empty()) return f;
        // D-144 follow-up: "X+ against <what>" with <what> mortal wounds, psychic attacks, or both joined by "and" (in
        // either order); anything else is unreadable.
        constexpr std::string_view kAgainst = " against ";
        if (rest.substr(0, kAgainst.size()) != kAgainst) return std::nullopt;
        const std::string_view what = rest.substr(kAgainst.size());
        constexpr std::string_view kMortal = "mortal wounds";
        constexpr std::string_view kPsychic = "psychic attacks";
        if (what == kMortal) {
            f.against_mortal_wounds = true;
        } else if (what == kPsychic) {
            f.against_psychic_attacks = true;
        } else if (what == "mortal wounds and psychic attacks" || what == "psychic attacks and mortal wounds") {
            f.against_mortal_wounds = true;
            f.against_psychic_attacks = true;
        } else {
            return std::nullopt;
        }
        return f;
    }
    if (base == "firing deck") {
        if (const auto v = positive_int(x)) return FiringDeck{*v};
        return std::nullopt;
    }
    if (base == "damaged") {
        if (const auto v = positive_int(x)) return Damaged{*v};
        return std::nullopt;
    }
    if (base == "scouts") {
        if (const auto v = inches(x)) return Scouts{*v};
        return std::nullopt;
    }
    if (base == "lone operative") {
        if (x.empty()) return LoneOperative{};
        if (const auto v = inches(x)) return LoneOperative{*v};
        return std::nullopt;
    }
    if (!x.empty()) return std::nullopt;  // an ability without an X followed by more words
    if (base == "deep strike") return DeepStrike{};
    if (base == "fights first") return FightsFirst{};
    if (base == "hover") return Hover{};
    if (base == "infiltrators") return Infiltrators{};
    if (base == "leader") return Leader{};
    if (base == "stealth") return Stealth{};
    if (base == "support") return Support{};
    if (base == "super heavy walker") return SuperHeavyWalker{};
    return std::nullopt;
}

template <typename T>
constexpr std::string_view display_name() {
    if constexpr (std::is_same_v<T, DeadlyDemise>) return "Deadly Demise";
    else if constexpr (std::is_same_v<T, DeepStrike>) return "Deep Strike";
    else if constexpr (std::is_same_v<T, FeelNoPain>) return "Feel No Pain";
    else if constexpr (std::is_same_v<T, FightsFirst>) return "Fights First";
    else if constexpr (std::is_same_v<T, FiringDeck>) return "Firing Deck";
    else if constexpr (std::is_same_v<T, Hover>) return "Hover";
    else if constexpr (std::is_same_v<T, Infiltrators>) return "Infiltrators";
    else if constexpr (std::is_same_v<T, Leader>) return "Leader";
    else if constexpr (std::is_same_v<T, LoneOperative>) return "Lone Operative";
    else if constexpr (std::is_same_v<T, Scouts>) return "Scouts";
    else if constexpr (std::is_same_v<T, Stealth>) return "Stealth";
    else if constexpr (std::is_same_v<T, Support>) return "Support";
    else if constexpr (std::is_same_v<T, SuperHeavyWalker>) return "Super-Heavy Walker";
    else if constexpr (std::is_same_v<T, Damaged>) return "Damaged";
    else static_assert(sizeof(T) == 0, "unhandled UnitAbility alternative");
}

}  // namespace

std::optional<UnitAbility> parse_unit_ability(std::string_view name) {
    const std::string norm = normalise(name);
    for (const BaseName& b : kBaseNames) {
        const bool exact = norm == b.normalised;
        const bool prefixed = norm.size() > b.normalised.size() + 1 &&
                              norm.compare(0, b.normalised.size(), b.normalised) == 0 &&
                              norm[b.normalised.size()] == ' ';
        if (!exact && !prefixed) continue;
        const std::string_view x = exact ? std::string_view{} : std::string_view{norm}.substr(b.normalised.size() + 1);
        if (exact && b.has_x) return Unknown{std::string(b.display), std::string(name)};  // the X is missing
        // M172 (D-179): a core ability that takes no X followed by a word ("Leader of Astartes", "Support Artillery",
        // "Stealth Drones") is a datasheet's own ability whose name begins with a core ability's, not that ability. A
        // word is two letters or more, so a placeholder ("Lone Operative X\"") stays unreadable.
        if (!b.has_x && starts_with_word(x)) return std::nullopt;
        if (std::optional<UnitAbility> a = with_x(b.normalised, x)) return a;
        return Unknown{std::string(b.display), std::string(name)};
    }
    return std::nullopt;  // a datasheet's own ability
}

std::string to_string(const UnitAbility& ability) {
    return std::visit(
        [](const auto& a) -> std::string {
            using T = std::decay_t<decltype(a)>;
            if constexpr (std::is_same_v<T, Unknown>) {
                return a.text;
            } else {
                std::string s(display_name<T>());
                if constexpr (std::is_same_v<T, DeadlyDemise>) s += " " + core::to_string(a.x);
                if constexpr (std::is_same_v<T, FeelNoPain>) {
                    s += " " + std::to_string(a.x) + "+";
                    if (a.restricted()) {  // D-144 follow-up
                        s += " against ";
                        if (a.against_mortal_wounds) s += "mortal wounds";
                        if (a.against_mortal_wounds && a.against_psychic_attacks) s += " and ";
                        if (a.against_psychic_attacks) s += "psychic attacks";
                    }
                }
                if constexpr (std::is_same_v<T, FiringDeck> || std::is_same_v<T, Damaged>) {
                    s += " " + std::to_string(a.x);
                }
                if constexpr (std::is_same_v<T, Scouts>) s += " " + std::to_string(a.x_in) + "\"";
                if constexpr (std::is_same_v<T, LoneOperative>) {
                    if (a.x_in) s += " " + std::to_string(*a.x_in) + "\"";
                }
                return s;
            }
        },
        ability);
}

std::string_view ability_name(const UnitAbility& ability) {
    return std::visit(
        [](const auto& a) -> std::string_view {
            using T = std::decay_t<decltype(a)>;
            if constexpr (std::is_same_v<T, Unknown>) return a.ability;
            else return display_name<T>();
        },
        ability);
}

std::string_view rule_number(const UnitAbility& ability) {
    const std::string_view name = ability_name(ability);
    constexpr std::array<std::pair<std::string_view, std::string_view>, kBaseNames.size()> kRules{{
        {"Deadly Demise", "24.08"}, {"Deep Strike", "24.09"}, {"Feel No Pain", "24.12"}, {"Fights First", "24.13"},
        {"Firing Deck", "24.14"}, {"Hover", "24.17"}, {"Infiltrators", "24.20"}, {"Leader", "24.22"},
        {"Lone Operative", "24.24"}, {"Scouts", "24.31"}, {"Stealth", "24.33"}, {"Support", "24.34"},
        {"Super-Heavy Walker", "24.35"}, {"Damaged", "24.39"},
    }};
    for (const auto& [n, r] : kRules) {
        if (n == name) return r;
    }
    return "24";
}

bool same_ability(const UnitAbility& a, const UnitAbility& b) { return ability_name(a) == ability_name(b); }

AbilityText make_ability_text(std::string name, std::string text) {
    AbilityText a{std::move(name), std::move(text), std::nullopt};
    a.ability = parse_unit_ability(a.name);
    return a;
}

WH40K_DEFINE_VARIANT_COMPILED_ONCE(UnitAbility, UnitAbilityVariant)

}  // namespace wh40k::core
