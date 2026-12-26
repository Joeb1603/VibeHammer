#pragma once

// Unit core abilities (24.01, 24.02 and the app's 24.01.01; M103, D-105). A datasheet ability whose name is a core
// ability's ("Deadly Demise D6", "Feel No Pain 5+", "Scouts 8\"", "Firing Deck 2", "Lone Operative") is parsed here
// into a typed ability, kept beside its text (AbilityText::ability, model/unit.hpp). The name is the only source: the
// fetch tool writes the X into it from BSData's name modifiers (D-105), so a state's JSON carries nothing new and older
// files read and write as before. Loaded and shown; no core unit ability is applied yet (M104 onwards).

#include <optional>
#include <string>
#include <string_view>
#include <variant>

#include "core/model/dice_expr.hpp"
#include "core/types/compiled_once.hpp"

namespace wh40k::core {

// D-144 follow-up: what a lost wound came from, for a Feel No Pain with a condition: a mortal wound (06.02, and 24.10's
// mortal wounds) or a psychic attack (24.29: an attack with a [PSYCHIC] weapon; 22: a wound a psychic ability inflicts).
// The default is a normal attack's wound that is neither.
struct WoundOrigin {
    bool mortal_wound = false;
    bool psychic_attack = false;
    friend bool operator==(const WoundOrigin&, const WoundOrigin&) = default;
};

namespace unit_ability {
// 24.08 Deadly Demise X: "if this is a random number, roll separately for each unit within 6"".
struct DeadlyDemise {
    DiceExpr x;
    friend bool operator==(const DeadlyDemise&, const DeadlyDemise&) = default;
};
struct DeepStrike {  // 24.09
    friend bool operator==(const DeepStrike&, const DeepStrike&) = default;
};
// 24.12 Feel No Pain X+ (X from 2 to 6). D-144 follow-up: a plain restriction of 24.12, "Feel No Pain X+ against mortal
// wounds", "... against psychic attacks" or "... against mortal wounds and psychic attacks" (the name the fetch tool
// gives BSData's "Feel No Pain 5+*" from the datasheet's own text): the ability applies only to a wound lost to one of
// them (applies_to); with neither flag (the plain form) to every wound.
struct FeelNoPain {
    int x = 0;
    bool against_mortal_wounds = false;
    bool against_psychic_attacks = false;
    [[nodiscard]] bool restricted() const noexcept { return against_mortal_wounds || against_psychic_attacks; }
    [[nodiscard]] bool applies_to(WoundOrigin origin) const noexcept {
        return !restricted() || (against_mortal_wounds && origin.mortal_wound) ||
               (against_psychic_attacks && origin.psychic_attack);
    }
    friend bool operator==(const FeelNoPain&, const FeelNoPain&) = default;
};
struct FightsFirst {  // 24.13
    friend bool operator==(const FightsFirst&, const FightsFirst&) = default;
};
struct FiringDeck {  // 24.14 Firing Deck X
    int x = 0;
    friend bool operator==(const FiringDeck&, const FiringDeck&) = default;
};
struct Hover {  // 24.17
    friend bool operator==(const Hover&, const Hover&) = default;
};
struct Infiltrators {  // 24.20
    friend bool operator==(const Infiltrators&, const Infiltrators&) = default;
};
struct Leader {  // 24.22 (Attached Units, 19)
    friend bool operator==(const Leader&, const Leader&) = default;
};
// 24.24 Lone Operative: within 12", or X" in the form Lone Operative X" (`x_in`; nullopt for the plain form).
struct LoneOperative {
    std::optional<int> x_in;
    [[nodiscard]] int distance_in() const noexcept { return x_in.value_or(12); }
    friend bool operator==(const LoneOperative&, const LoneOperative&) = default;
};
struct Scouts {  // 24.31 Scouts X" (the scout move's maximum distance, 24.32)
    int x_in = 0;
    friend bool operator==(const Scouts&, const Scouts&) = default;
};
struct Stealth {  // 24.33
    friend bool operator==(const Stealth&, const Stealth&) = default;
};
struct Support {  // 24.34 (Attached Units, 19)
    friend bool operator==(const Support&, const Support&) = default;
};
struct SuperHeavyWalker {  // 24.35
    friend bool operator==(const SuperHeavyWalker&, const SuperHeavyWalker&) = default;
};
// The app's 24.39 Damaged X (docs/gdmissions; the PDF's section 24 ends at 24.38): "While a model's remaining wounds are
// equal to or less than X, that model is damaged" (-1 to its hit rolls). BSData links it as a core rule ("Damaged 4");
// a datasheet's own "Damaged: 1-5 Wounds Remaining" profile is not this ability.
struct Damaged {
    int x = 0;
    friend bool operator==(const Damaged&, const Damaged&) = default;
};
// A core ability's name the engine can't read: one that needs an X and has none ("Deadly Demise"), a malformed X
// ("Feel No Pain 5+*", "Scouts 6"), or extra words ("Stealth (Aura)"). `ability` is the core ability it names
// ("Deadly Demise"), `text` the whole name. Shown; a later milestone must refuse it rather than ignore it.
struct Unknown {
    std::string ability;
    std::string text;
    friend bool operator==(const Unknown&, const Unknown&) = default;
};
}  // namespace unit_ability

using UnitAbilityVariant =
    std::variant<unit_ability::DeadlyDemise, unit_ability::DeepStrike, unit_ability::FeelNoPain,
                 unit_ability::FightsFirst, unit_ability::FiringDeck, unit_ability::Hover, unit_ability::Infiltrators,
                 unit_ability::Leader, unit_ability::LoneOperative, unit_ability::Scouts, unit_ability::Stealth,
                 unit_ability::Support, unit_ability::SuperHeavyWalker, unit_ability::Damaged, unit_ability::Unknown>;
// New alternatives are appended at the end.

WH40K_VARIANT_COMPILED_ONCE(UnitAbility, UnitAbilityVariant);

// The core ability a datasheet ability's name names, or nullopt when it names none (a datasheet's own ability:
// "Synapse", "Bolter Discipline", faction rules such as "Combat Doctrines"). Case, hyphens and spacing are ignored
// ("Super-Heavy Walker", "super heavy walker"); the X follows the name after a space. Never throws: a core ability's
// name the engine can't read is unit_ability::Unknown.
[[nodiscard]] std::optional<UnitAbility> parse_unit_ability(std::string_view name);

// The ability as a datasheet writes it: "Deadly Demise D6", "Feel No Pain 5+", "Scouts 8\"", "Lone Operative",
// "Lone Operative 18\"", "Firing Deck 2"; "Feel No Pain 5+ against mortal wounds" (D-144 follow-up, the flags in that
// order: "against mortal wounds and psychic attacks"); an Unknown's text.
[[nodiscard]] std::string to_string(const UnitAbility& ability);

// 24.01.01 (app): "any numbers following the ability are irrelevant when determining if such rules apply": the core
// ability's name without its X ("Deadly Demise" for Deadly Demise D6, and for an Unknown "Deadly Demise").
[[nodiscard]] std::string_view ability_name(const UnitAbility& ability);

// The rule's number: "24.08" for Deadly Demise, "24.39" for Damaged (the app's).
[[nodiscard]] std::string_view rule_number(const UnitAbility& ability);

// 24.01.01 and 24.02: two instances of the same core ability, whatever their numbers ("Feel No Pain 5+" and "Feel No
// Pain 6+" are the same ability, duplicated; an Unknown "Deadly Demise" is Deadly Demise).
[[nodiscard]] bool same_ability(const UnitAbility& a, const UnitAbility& b);

}  // namespace wh40k::core
